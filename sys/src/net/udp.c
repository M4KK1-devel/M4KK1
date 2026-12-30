/*
 * M4KK1 4P1 - udp.c
 * Description: IPv4 UDP transport layer: endpoint table, checksum,
 *              ephemeral port assignment, datagram TX and RX demux.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdint.h>
#include "kernel.h"
#include "net.h"
#include "net_impl.h"

#define UDP_MAX_ENDPOINTS  16
#define UDP_RX_QUEUE       6
#define UDP_MAX_PAYLOAD    1472

typedef struct {
	uint32_t src_ip;
	uint16_t src_port;
	uint16_t len;
	uint8_t  data[UDP_MAX_PAYLOAD];
} udp_dgram_t;

typedef struct {
	uint8_t     used;
	uint16_t    local_port;
	uint8_t     rx_head;
	uint8_t     rx_tail;
	udp_dgram_t rx[UDP_RX_QUEUE];
} udp_ep_t;

static udp_ep_t udp_eps[UDP_MAX_ENDPOINTS];
static uint16_t udp_next_ephemeral = 49152;

void mkrn_udp_init(void)
{
	for (int i = 0; i < UDP_MAX_ENDPOINTS; i++) {
		udp_eps[i].used = 0;
		udp_eps[i].local_port = 0;
		udp_eps[i].rx_head = 0;
		udp_eps[i].rx_tail = 0;
	}
	udp_next_ephemeral = 49152;
}

static uint16_t udp_alloc_port(void)
{
	for (int tries = 0; tries < 16384; tries++) {
		uint16_t p = udp_next_ephemeral++;
		if (udp_next_ephemeral < 49152)
			udp_next_ephemeral = 49152;
		int clash = 0;
		for (int i = 0; i < UDP_MAX_ENDPOINTS; i++) {
			if (udp_eps[i].used && udp_eps[i].local_port == p) {
				clash = 1;
				break;
			}
		}
		if (!clash)
			return p;
	}
	return 0;
}

static uint16_t udp_checksum(uint32_t src_net, uint32_t dst_net,
                             const uint8_t *udp_pkt, uint16_t udp_len)
{
	uint32_t sum = 0;
	const uint16_t *w = (const uint16_t *)udp_pkt;
	for (uint16_t i = 0; i < udp_len / 2; i++)
		sum += w[i];
	if (udp_len & 1)
		sum += udp_pkt[udp_len - 1];
	sum += (src_net >> 16) & 0xFFFFu;
	sum += src_net & 0xFFFFu;
	sum += (dst_net >> 16) & 0xFFFFu;
	sum += dst_net & 0xFFFFu;
	sum += (uint32_t)M4K_IP_PROTOCOL_UDP << 8;
	sum += (uint32_t)htons(udp_len);
	while (sum >> 16)
		sum = (sum & 0xFFFFu) + (sum >> 16);
	uint16_t res = (uint16_t)(~sum);
	return res == 0 ? 0xFFFFu : res;
}

int mkrn_udp_open(void)
{
	for (int i = 0; i < UDP_MAX_ENDPOINTS; i++) {
		if (!udp_eps[i].used) {
			udp_eps[i].used = 1;
			udp_eps[i].local_port = 0;
			udp_eps[i].rx_head = 0;
			udp_eps[i].rx_tail = 0;
			return i;
		}
	}
	return -1;
}

int mkrn_udp_bind(int id, u16 port)
{
	if (id < 0 || id >= UDP_MAX_ENDPOINTS || !udp_eps[id].used)
		return -1;
	if (port == 0) {
		port = udp_alloc_port();
		if (port == 0)
			return -1;
	} else {
		for (int i = 0; i < UDP_MAX_ENDPOINTS; i++) {
			if (i != id && udp_eps[i].used && udp_eps[i].local_port == port)
				return -1;
		}
	}
	udp_eps[id].local_port = port;
	return 0;
}

int mkrn_udp_close(int id)
{
	if (id < 0 || id >= UDP_MAX_ENDPOINTS || !udp_eps[id].used)
		return -1;
	udp_eps[id].used = 0;
	udp_eps[id].local_port = 0;
	udp_eps[id].rx_head = 0;
	udp_eps[id].rx_tail = 0;
	return 0;
}

int mkrn_udp_send(u32 src_ip, u16 src_port, u32 dst_ip, u16 dst_port,
                  u8 *data, u16 len)
{
	static u8 pkt[8 + UDP_MAX_PAYLOAD];
	if (len > UDP_MAX_PAYLOAD)
		return -1;
	if (len > 0 && !data)
		return -1;

	u16 total = (u16)(8u + len);
	mkrn_udp_header_t *h = (mkrn_udp_header_t *)pkt;
	h->src_port = htons(src_port);
	h->dst_port = htons(dst_port);
	h->length = htons(total);
	h->checksum = 0;
	for (u16 i = 0; i < len; i++)
		pkt[8 + i] = data[i];

	u32 sip = src_ip ? src_ip : ((dst_ip == 0x7F000001u) ? 0x7F000001u : mkrn_net_get_ip());
	h->checksum = udp_checksum(htonl(sip), htonl(dst_ip), pkt, total);

	if (mkrn_net_send_packet(dst_ip, M4K_IP_PROTOCOL_UDP, pkt, total) < 0)
		return -1;
	return (int)len;
}

int mkrn_udp_sendto(int id, u32 dst_ip, u16 dst_port, const u8 *data, u16 len)
{
	if (id < 0 || id >= UDP_MAX_ENDPOINTS || !udp_eps[id].used)
		return -1;
	if (udp_eps[id].local_port == 0) {
		u16 ep = udp_alloc_port();
		if (ep == 0)
			return -1;
		udp_eps[id].local_port = ep;
	}
	u32 sip = (dst_ip == 0x7F000001u) ? 0x7F000001u : mkrn_net_get_ip();
	return mkrn_udp_send(sip, udp_eps[id].local_port, dst_ip, dst_port,
	                     (u8 *)(uintptr_t)data, len);
}

int mkrn_udp_recvfrom(int id, u8 *buf, u16 maxlen, u32 *src_ip, u16 *src_port)
{
	if (id < 0 || id >= UDP_MAX_ENDPOINTS || !udp_eps[id].used)
		return -1;
	udp_ep_t *ep = &udp_eps[id];
	if (ep->rx_head == ep->rx_tail)
		return 0;
	udp_dgram_t *dg = &ep->rx[ep->rx_head];
	u16 n = dg->len > maxlen ? maxlen : dg->len;
	if (buf && n > 0) {
		for (u16 i = 0; i < n; i++)
			buf[i] = dg->data[i];
	}
	if (src_ip)
		*src_ip = dg->src_ip;
	if (src_port)
		*src_port = dg->src_port;
	ep->rx_head = (uint8_t)((ep->rx_head + 1u) % UDP_RX_QUEUE);
	return (int)n;
}

void mkrn_udp_handle_packet(u8 *packet, u16 len, u32 src_ip, u32 dst_ip)
{
	(void)dst_ip;
	if (!packet || len < 8)
		return;
	mkrn_udp_header_t *h = (mkrn_udp_header_t *)packet;
	u16 src_port = ntohs(h->src_port);
	u16 dst_port = ntohs(h->dst_port);
	u16 ulen = ntohs(h->length);
	if (ulen < 8 || ulen > len)
		return;
	u16 plen = (u16)(ulen - 8u);
	if (plen > UDP_MAX_PAYLOAD)
		plen = UDP_MAX_PAYLOAD;

	for (int i = 0; i < UDP_MAX_ENDPOINTS; i++) {
		udp_ep_t *ep = &udp_eps[i];
		if (!ep->used || ep->local_port != dst_port)
			continue;
		uint8_t next = (uint8_t)((ep->rx_tail + 1u) % UDP_RX_QUEUE);
		if (next == ep->rx_head)
			return; /* queue full, drop */
		udp_dgram_t *dg = &ep->rx[ep->rx_tail];
		dg->src_ip = src_ip;
		dg->src_port = src_port;
		dg->len = plen;
		for (u16 k = 0; k < plen; k++)
			dg->data[k] = packet[8 + k];
		ep->rx_tail = next;
		return;
	}
}
