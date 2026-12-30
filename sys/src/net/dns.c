/*
 * M4KK1 4P1 - dns.c
 * Description: RFC 1035 DNS stub resolver (A-record queries over UDP).
 *              Wire-format encoding/decoding is self-contained so host
 *              white-box tests compile the exact same code.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdint.h>
#include "dns.h"

#ifndef M4K_HOST_TEST
#include "kernel.h"
#include "net.h"
#include "net_impl.h"
#endif

static uint16_t dns_be16(const uint8_t *p)
{
	return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void dns_put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)((v >> 8) & 0xFFu);
	p[1] = (uint8_t)(v & 0xFFu);
}

int mkrn_dns_build_query(const char *hostname, uint16_t txid,
                         uint8_t *out, uint32_t out_cap)
{
	if (!hostname || !hostname[0] || !out || out_cap < 18)
		return -1;

	/* Header (12 bytes): standard recursive query, QDCOUNT=1 */
	dns_put16(out + 0, txid);
	dns_put16(out + 2, 0x0100u); /* RD=1 */
	dns_put16(out + 4, 1u);      /* QDCOUNT */
	dns_put16(out + 6, 0u);      /* ANCOUNT */
	dns_put16(out + 8, 0u);      /* NSCOUNT */
	dns_put16(out + 10, 0u);     /* ARCOUNT */

	uint32_t pos = 12;
	const char *p = hostname;
	uint32_t total_name = 0;

	while (*p) {
		if (*p == '.') {
			/* Reject leading dot or empty consecutive labels */
			return -1;
		}
		const char *start = p;
		while (*p && *p != '.')
			p++;
		uint32_t llen = (uint32_t)(p - start);
		if (llen == 0 || llen > 63)
			return -1;
		total_name += llen + 1u;
		if (total_name > M4K_DNS_MAX_NAME)
			return -1;
		if (pos + 1u + llen + 5u > out_cap)
			return -1;
		out[pos++] = (uint8_t)llen;
		for (uint32_t i = 0; i < llen; i++)
			out[pos++] = (uint8_t)start[i];
		if (*p == '.') {
			p++;
			if (*p == '\0')
				break; /* trailing dot allowed */
		}
	}

	if (pos + 5u > out_cap)
		return -1;
	out[pos++] = 0; /* root label */
	dns_put16(out + pos, M4K_DNS_TYPE_A);
	pos += 2;
	dns_put16(out + pos, M4K_DNS_CLASS_IN);
	pos += 2;

	return (int)pos;
}

/* Skip a DNS domain name starting at *pos, handling label compression. */
static int dns_skip_name(const uint8_t *pkt, uint32_t len, uint32_t *pos)
{
	uint32_t p = *pos;
	uint32_t steps = 0;

	while (p < len && steps < 128) {
		uint8_t c = pkt[p];
		if (c == 0) {
			*pos = p + 1u;
			return 0;
		}
		if ((c & 0xC0u) == 0xC0u) {
			if (p + 2u > len)
				return -1;
			*pos = p + 2u;
			return 0;
		}
		if ((c & 0xC0u) != 0)
			return -1; /* invalid label bits */
		p += 1u + (uint32_t)c;
		steps++;
	}
	return -1;
}

int mkrn_dns_parse_response(const uint8_t *pkt, uint32_t len,
                            uint16_t expected_txid, uint32_t *out_ip)
{
	if (!pkt || !out_ip || len < 12)
		return -1;

	uint16_t txid = dns_be16(pkt + 0);
	uint16_t flags = dns_be16(pkt + 2);
	uint16_t qdcount = dns_be16(pkt + 4);
	uint16_t ancount = dns_be16(pkt + 6);

	if (expected_txid != 0 && txid != expected_txid)
		return -1;
	if ((flags & 0x8000u) == 0)
		return -1; /* not a response (QR=0) */
	if ((flags & 0x000Fu) != 0)
		return -1; /* non-zero RCODE */
	if (ancount == 0)
		return -1;

	uint32_t pos = 12;
	for (uint16_t i = 0; i < qdcount; i++) {
		if (dns_skip_name(pkt, len, &pos) != 0)
			return -1;
		if (pos + 4u > len)
			return -1;
		pos += 4u; /* QTYPE + QCLASS */
	}

	for (uint16_t i = 0; i < ancount; i++) {
		if (dns_skip_name(pkt, len, &pos) != 0)
			return -1;
		if (pos + 10u > len)
			return -1;
		uint16_t rtype = dns_be16(pkt + pos);
		uint16_t rclass = dns_be16(pkt + pos + 2);
		/* TTL is 4 bytes at pos + 4 */
		uint16_t rdlen = dns_be16(pkt + pos + 8);
		pos += 10u;
		if (pos + rdlen > len)
			return -1;
		if (rtype == M4K_DNS_TYPE_A && rclass == M4K_DNS_CLASS_IN
		    && rdlen == 4u) {
			*out_ip = ((uint32_t)pkt[pos] << 24)
				| ((uint32_t)pkt[pos + 1] << 16)
				| ((uint32_t)pkt[pos + 2] << 8)
				| ((uint32_t)pkt[pos + 3]);
			return 0;
		}
		pos += rdlen;
	}

	return -1;
}

#ifndef M4K_HOST_TEST

static uint32_t g_dns_server = M4K_DNS_DEFAULT_SERVER;
static uint16_t g_dns_txid = 0x4D01;

void mkrn_dns_init(void)
{
	g_dns_server = M4K_DNS_DEFAULT_SERVER;
	g_dns_txid = 0x4D01;
}

void mkrn_dns_set_server(uint32_t ip_host_order)
{
	g_dns_server = ip_host_order;
}

uint32_t mkrn_dns_get_server(void)
{
	return g_dns_server;
}

static int dns_streq_ci(const char *a, const char *b)
{
	while (*a && *b) {
		char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
		char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
		if (ca != cb)
			return 0;
		a++;
		b++;
	}
	return *a == '\0' && *b == '\0';
}

uint32_t mkrn_dns_resolve(const char *hostname, uint32_t timeout_ms)
{
	if (!hostname || !hostname[0])
		return 0;

	/* Literal dotted-quad IPv4 short-circuit */
	uint32_t lit = mkrn_net_string_to_ip(hostname);
	if (lit != 0)
		return lit;

	/* Localhost short-circuit */
	if (dns_streq_ci(hostname, "localhost")
	    || dns_streq_ci(hostname, "localhost.localdomain"))
		return 0x7F000001u;

	int ep = mkrn_udp_open();
	if (ep < 0)
		return 0;
	if (mkrn_udp_bind(ep, 0) < 0) {
		mkrn_udp_close(ep);
		return 0;
	}

	static uint8_t qbuf[M4K_DNS_MAX_PACKET];
	static uint8_t rbuf[M4K_DNS_MAX_PACKET];

	uint16_t txid = ++g_dns_txid;
	if (txid == 0)
		txid = ++g_dns_txid;

	int qlen = mkrn_dns_build_query(hostname, txid, qbuf, sizeof(qbuf));
	if (qlen < 0) {
		mkrn_udp_close(ep);
		return 0;
	}

	if (timeout_ms == 0)
		timeout_ms = 3000;

	uint32_t waited = 0;
	int since_send = 5; /* send immediately on first loop */
	uint32_t resolved = 0;

	while (waited < timeout_ms) {
		if (since_send >= 5) {
			(void)mkrn_udp_sendto(ep, g_dns_server, M4K_DNS_PORT,
			                      qbuf, (u16)qlen);
			since_send = 0;
		}
		since_send++;

		mkrn_net_poll();

		u32 sip = 0;
		u16 sport = 0;
		int rlen = mkrn_udp_recvfrom(ep, rbuf, sizeof(rbuf), &sip, &sport);
		if (rlen > 0) {
			uint32_t ip = 0;
			if (mkrn_dns_parse_response(rbuf, (uint32_t)rlen, txid, &ip) == 0) {
				resolved = ip;
				break;
			}
		}

		for (volatile int d = 0; d < 100000; d++)
			;
		waited++;
	}

	mkrn_udp_close(ep);
	return resolved;
}

#endif /* !M4K_HOST_TEST */
