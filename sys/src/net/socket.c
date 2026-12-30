/*
 * M4KK1 4P1 - socket.c
 * Description: BSD-style socket abstraction layer over TCP (SOCK_STREAM)
 *              and UDP (SOCK_DGRAM) with loopback and e1000 support.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdint.h>
#include "kernel.h"
#include "net.h"
#include "socket.h"

typedef struct {
	uint8_t  used;
	uint8_t  type;        /* M4K_SOCK_STREAM / M4K_SOCK_DGRAM */
	uint8_t  bound;
	uint8_t  connected;
	uint8_t  listening;
	uint8_t  shut_rd;
	uint8_t  shut_wr;
	int      handle;      /* tcp conn id or udp endpoint id, -1 if none */
	uint32_t local_ip;
	uint16_t local_port;
	uint32_t peer_ip;
	uint16_t peer_port;
} mkrn_socket_t;

static mkrn_socket_t g_sockets[M4K_MAX_SOCKETS];

void mkrn_sock_init(void)
{
	for (int i = 0; i < M4K_MAX_SOCKETS; i++) {
		g_sockets[i].used = 0;
		g_sockets[i].handle = -1;
	}
}

static mkrn_socket_t *sock_lookup(int sockfd)
{
	int idx = sockfd - M4K_SOCK_FD_BASE;
	if (idx < 0 || idx >= M4K_MAX_SOCKETS)
		return 0;
	if (!g_sockets[idx].used)
		return 0;
	return &g_sockets[idx];
}

static int sock_alloc_slot(void)
{
	for (int i = 0; i < M4K_MAX_SOCKETS; i++) {
		if (!g_sockets[i].used) {
			g_sockets[i].used = 1;
			g_sockets[i].type = 0;
			g_sockets[i].bound = 0;
			g_sockets[i].connected = 0;
			g_sockets[i].listening = 0;
			g_sockets[i].shut_rd = 0;
			g_sockets[i].shut_wr = 0;
			g_sockets[i].handle = -1;
			g_sockets[i].local_ip = 0;
			g_sockets[i].local_port = 0;
			g_sockets[i].peer_ip = 0;
			g_sockets[i].peer_port = 0;
			return i;
		}
	}
	return -1;
}

int mkrn_sock_create(int domain, int type, int proto)
{
	if (domain != M4K_AF_INET)
		return -1;
	if (type == M4K_SOCK_STREAM) {
		if (proto != 0 && proto != M4K_IPPROTO_TCP)
			return -1;
	} else if (type == M4K_SOCK_DGRAM) {
		if (proto != 0 && proto != M4K_IPPROTO_UDP)
			return -1;
	} else {
		return -1;
	}

	int idx = sock_alloc_slot();
	if (idx < 0)
		return -1;
	g_sockets[idx].type = (uint8_t)type;

	if (type == M4K_SOCK_DGRAM) {
		int ep = mkrn_udp_open();
		if (ep < 0) {
			g_sockets[idx].used = 0;
			return -1;
		}
		g_sockets[idx].handle = ep;
	}
	return M4K_SOCK_FD_BASE + idx;
}

int mkrn_sock_bind(int sockfd, const struct m4k_sockaddr_in *addr,
                   uint32_t addrlen)
{
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || !addr || addrlen < sizeof(struct m4k_sockaddr_in))
		return -1;
	if (addr->sin_family != M4K_AF_INET)
		return -1;

	uint16_t port = m4k_ntohs(addr->sin_port);
	uint32_t ip = m4k_ntohl(addr->sin_addr);

	if (s->type == M4K_SOCK_DGRAM) {
		if (mkrn_udp_bind(s->handle, port) < 0)
			return -1;
	}
	s->local_ip = ip;
	s->local_port = port;
	s->bound = 1;
	return 0;
}

int mkrn_sock_listen(int sockfd, int backlog)
{
	(void)backlog;
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || s->type != M4K_SOCK_STREAM || !s->bound || s->local_port == 0)
		return -1;
	if (s->listening)
		return 0;
	int lid = mkrn_tcp_listen(s->local_port);
	if (lid < 0)
		return -1;
	s->handle = lid;
	s->listening = 1;
	return 0;
}

int mkrn_sock_accept(int sockfd, struct m4k_sockaddr_in *addr,
                     uint32_t *addrlen)
{
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || s->type != M4K_SOCK_STREAM || !s->listening || s->handle < 0)
		return -1;

	u32 pip = 0;
	u16 pport = 0;
	int cid = -1;
	for (int tries = 0; tries < 200; tries++) {
		mkrn_net_poll();
		cid = mkrn_tcp_accept(s->handle, &pip, &pport);
		if (cid >= 0)
			break;
		for (volatile int d = 0; d < 20000; d++)
			;
	}
	if (cid < 0)
		return -1;

	int nidx = sock_alloc_slot();
	if (nidx < 0) {
		mkrn_tcp_close(cid);
		return -1;
	}
	g_sockets[nidx].type = M4K_SOCK_STREAM;
	g_sockets[nidx].bound = 1;
	g_sockets[nidx].connected = 1;
	g_sockets[nidx].handle = cid;
	g_sockets[nidx].local_ip = s->local_ip;
	g_sockets[nidx].local_port = s->local_port;
	g_sockets[nidx].peer_ip = pip;
	g_sockets[nidx].peer_port = pport;

	if (addr && (!addrlen || *addrlen >= sizeof(struct m4k_sockaddr_in))) {
		addr->sin_family = M4K_AF_INET;
		addr->sin_port = m4k_htons(pport);
		addr->sin_addr = m4k_htonl(pip);
		for (int i = 0; i < 8; i++)
			addr->sin_zero[i] = 0;
		if (addrlen)
			*addrlen = sizeof(struct m4k_sockaddr_in);
	}
	return M4K_SOCK_FD_BASE + nidx;
}

int mkrn_sock_connect(int sockfd, const struct m4k_sockaddr_in *addr,
                      uint32_t addrlen)
{
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || !addr || addrlen < sizeof(struct m4k_sockaddr_in))
		return -1;
	if (addr->sin_family != M4K_AF_INET)
		return -1;

	uint32_t rip = m4k_ntohl(addr->sin_addr);
	uint16_t rport = m4k_ntohs(addr->sin_port);

	if (s->type == M4K_SOCK_DGRAM) {
		s->peer_ip = rip;
		s->peer_port = rport;
		s->connected = 1;
		return 0;
	}

	int cid = mkrn_tcp_connect(rip, rport);
	if (cid < 0)
		return -1;

	for (int i = 0; i < 3000; i++) {
		mkrn_net_poll();
		int st = mkrn_tcp_state(cid);
		if (st == 2) { /* TS_ESTABLISHED */
			s->handle = cid;
			s->peer_ip = rip;
			s->peer_port = rport;
			s->connected = 1;
			return 0;
		}
		if (st <= 0)
			break;
		for (volatile int d = 0; d < 100000; d++)
			;
	}
	mkrn_tcp_close(cid);
	return -1;
}

int mkrn_sock_send(int sockfd, const void *buf, uint32_t len, uint32_t flags)
{
	(void)flags;
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || (!buf && len > 0))
		return -1;
	if (s->type == M4K_SOCK_STREAM) {
		if (!s->connected || s->handle < 0)
			return -1;
		return mkrn_tcp_send(s->handle, (const u8 *)buf, (int)len);
	}
	if (!s->connected)
		return -1;
	return mkrn_udp_sendto(s->handle, s->peer_ip, s->peer_port,
	                       (const u8 *)buf, (u16)len);
}

int mkrn_sock_recv(int sockfd, void *buf, uint32_t len, uint32_t flags)
{
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || (!buf && len > 0))
		return -1;
	mkrn_net_poll();
	if (s->type == M4K_SOCK_STREAM) {
		if (s->handle < 0)
			return -1;
		int n = mkrn_tcp_recv(s->handle, (u8 *)buf, (int)len);
		if (n > 0 || (flags & M4K_MSG_DONTWAIT))
			return n;
		for (int i = 0; i < 100; i++) {
			mkrn_net_poll();
			n = mkrn_tcp_recv(s->handle, (u8 *)buf, (int)len);
			if (n != 0)
				return n;
			for (volatile int d = 0; d < 20000; d++)
				;
		}
		return 0;
	}
	return mkrn_udp_recvfrom(s->handle, (u8 *)buf, (u16)len, 0, 0);
}

int mkrn_sock_sendto(int sockfd, const void *buf, uint32_t len, uint32_t flags,
                     const struct m4k_sockaddr_in *dest)
{
	(void)flags;
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || (!buf && len > 0))
		return -1;
	if (s->type == M4K_SOCK_STREAM)
		return mkrn_sock_send(sockfd, buf, len, flags);
	if (!dest || dest->sin_family != M4K_AF_INET)
		return -1;
	return mkrn_udp_sendto(s->handle, m4k_ntohl(dest->sin_addr),
	                       m4k_ntohs(dest->sin_port),
	                       (const u8 *)buf, (u16)len);
}

int mkrn_sock_recvfrom(int sockfd, void *buf, uint32_t len, uint32_t flags,
                       struct m4k_sockaddr_in *src)
{
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s || (!buf && len > 0))
		return -1;
	mkrn_net_poll();
	if (s->type == M4K_SOCK_STREAM)
		return mkrn_sock_recv(sockfd, buf, len, flags);
	u32 sip = 0;
	u16 sport = 0;
	int n = mkrn_udp_recvfrom(s->handle, (u8 *)buf, (u16)len, &sip, &sport);
	if (n == 0 && !(flags & M4K_MSG_DONTWAIT)) {
		for (int i = 0; i < 100; i++) {
			mkrn_net_poll();
			n = mkrn_udp_recvfrom(s->handle, (u8 *)buf, (u16)len,
			                      &sip, &sport);
			if (n != 0)
				break;
			for (volatile int d = 0; d < 20000; d++)
				;
		}
	}
	if (n > 0 && src) {
		src->sin_family = M4K_AF_INET;
		src->sin_addr = m4k_htonl(sip);
		src->sin_port = m4k_htons(sport);
		for (int i = 0; i < 8; i++)
			src->sin_zero[i] = 0;
	}
	return n;
}

int mkrn_sock_shutdown(int sockfd, int how)
{
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s)
		return -1;
	if (how == M4K_SHUT_RD) {
		s->shut_rd = 1;
		return 0;
	}
	if (how == M4K_SHUT_WR) {
		s->shut_wr = 1;
		return 0;
	}
	if (how == M4K_SHUT_RDWR) {
		s->shut_rd = 1;
		s->shut_wr = 1;
		if (s->handle >= 0) {
			if (s->type == M4K_SOCK_STREAM)
				mkrn_tcp_close(s->handle);
			else if (s->type == M4K_SOCK_DGRAM)
				mkrn_udp_close(s->handle);
			s->handle = -1;
		}
		return 0;
	}
	return -1;
}

int mkrn_sock_close(int sockfd)
{
	mkrn_socket_t *s = sock_lookup(sockfd);
	if (!s)
		return -1;
	if (s->handle >= 0) {
		if (s->type == M4K_SOCK_STREAM)
			mkrn_tcp_close(s->handle);
		else if (s->type == M4K_SOCK_DGRAM)
			mkrn_udp_close(s->handle);
	}
	s->used = 0;
	s->handle = -1;
	s->bound = 0;
	s->connected = 0;
	s->listening = 0;
	return 0;
}
