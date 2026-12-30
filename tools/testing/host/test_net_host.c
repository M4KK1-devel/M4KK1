/*
 * M4KK1 4P1 - test_net_host.c
 * Description: Host white-box unit tests for DNS wire-format encoding/decoding
 *              and socket address helpers. Compiles sys/src/net/dns.c directly.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>

#define M4K_HOST_TEST 1
#include "dns.h"
#include "socket.h"

static int g_pass = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL at line %d: %s\n", __LINE__, #cond); \
		return 1; \
	} \
	g_pass++; \
} while (0)

int main(void)
{
	/* 1. Socket byte-order helpers */
	CHECK(m4k_htons(0x1234u) == 0x3412u);
	CHECK(m4k_ntohs(m4k_htons(8080u)) == 8080u);
	CHECK(m4k_htonl(0x0A00020Fu) == 0x0F02000Au);
	CHECK(m4k_ntohl(m4k_htonl(0x7F000001u)) == 0x7F000001u);

	/* 2. DNS query builder: "example.com" */
	uint8_t q[512];
	int qlen = mkrn_dns_build_query("example.com", 0xBEEFu, q, sizeof(q));
	CHECK(qlen == 29);
	CHECK(q[0] == 0xBE && q[1] == 0xEF);       /* txid */
	CHECK(q[2] == 0x01 && q[3] == 0x00);       /* RD=1 */
	CHECK(q[4] == 0x00 && q[5] == 0x01);       /* QDCOUNT=1 */
	CHECK(q[12] == 7 && memcmp(q + 13, "example", 7) == 0);
	CHECK(q[20] == 3 && memcmp(q + 21, "com", 3) == 0);
	CHECK(q[24] == 0);                         /* root */
	CHECK(q[25] == 0 && q[26] == 1);           /* TYPE=A */
	CHECK(q[27] == 0 && q[28] == 1);           /* CLASS=IN */

	/* 3. DNS query builder: invalid inputs rejected */
	CHECK(mkrn_dns_build_query("", 1, q, sizeof(q)) < 0);
	CHECK(mkrn_dns_build_query(".bad", 1, q, sizeof(q)) < 0);
	CHECK(mkrn_dns_build_query("a..b", 1, q, sizeof(q)) < 0);
	CHECK(mkrn_dns_build_query("example.com", 1, q, 16) < 0);

	/* 4. DNS response parser: compressed name pointer (0xC0 0x0C) + A record */
	static const uint8_t resp_ok[] = {
		0xBE, 0xEF, 0x81, 0x80, /* txid, QR=1 RD=1 RA=1 RCODE=0 */
		0x00, 0x01, 0x00, 0x01, /* QD=1, AN=1 */
		0x00, 0x00, 0x00, 0x00,
		/* Question: example.com IN A */
		7, 'e','x','a','m','p','l','e', 3, 'c','o','m', 0,
		0x00, 0x01, 0x00, 0x01,
		/* Answer: ptr to 0x0C, TYPE A, CLASS IN, TTL=60, RDLEN=4, 93.184.216.34 */
		0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01,
		0x00, 0x00, 0x00, 0x3C, 0x00, 0x04,
		93, 184, 216, 34
	};
	uint32_t ip = 0;
	CHECK(mkrn_dns_parse_response(resp_ok, sizeof(resp_ok), 0xBEEFu, &ip) == 0);
	CHECK(ip == ((93u << 24) | (184u << 16) | (216u << 8) | 34u));

	/* 5. TXID mismatch rejected */
	CHECK(mkrn_dns_parse_response(resp_ok, sizeof(resp_ok), 0x1234u, &ip) < 0);

	/* 6. CNAME record followed by A record: skips CNAME, extracts A */
	static const uint8_t resp_cname[] = {
		0x11, 0x22, 0x81, 0x80,
		0x00, 0x01, 0x00, 0x02, /* QD=1, AN=2 */
		0x00, 0x00, 0x00, 0x00,
		3, 'w','w','w', 1, 'x', 0, 0x00, 0x01, 0x00, 0x01,
		/* RR1: CNAME (type 5), rdlen 3 */
		0xC0, 0x0C, 0x00, 0x05, 0x00, 0x01,
		0x00, 0x00, 0x00, 0x10, 0x00, 0x03,
		1, 'a', 0,
		/* RR2: A (type 1), 10.0.2.2 */
		0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01,
		0x00, 0x00, 0x00, 0x10, 0x00, 0x04,
		10, 0, 2, 2
	};
	ip = 0;
	CHECK(mkrn_dns_parse_response(resp_cname, sizeof(resp_cname), 0x1122u, &ip) == 0);
	CHECK(ip == 0x0A000202u);

	/* 7. NXDOMAIN (RCODE=3) and truncated packets rejected */
	uint8_t bad[sizeof(resp_ok)];
	memcpy(bad, resp_ok, sizeof(resp_ok));
	bad[3] = 0x83; /* RCODE = 3 */
	CHECK(mkrn_dns_parse_response(bad, sizeof(bad), 0xBEEFu, &ip) < 0);
	CHECK(mkrn_dns_parse_response(resp_ok, 10, 0xBEEFu, &ip) < 0);
	CHECK(mkrn_dns_parse_response(resp_ok, sizeof(resp_ok) - 2, 0xBEEFu, &ip) < 0);

	printf("test_net_host: %d assertions passed\n", g_pass);
	return 0;
}
