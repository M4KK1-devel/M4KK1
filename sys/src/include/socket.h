/*
 * M4KK1 4P1 - socket.h
 * Description: BSD-style socket abstraction contract (AF_INET, TCP/UDP).
 *              Shared between kernel net/socket.c, syscall_net.c,
 *              selftest.c, and host white-box tests.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_SOCKET_H_
#define _M4KK1_SOCKET_H_

#include <stdint.h>

/* Address families */
#define M4K_AF_INET           2

/* Socket types */
#define M4K_SOCK_STREAM       1
#define M4K_SOCK_DGRAM        2

/* Protocols */
#define M4K_IPPROTO_IP        0
#define M4K_IPPROTO_TCP       6
#define M4K_IPPROTO_UDP       17

/* Special IPv4 addresses (host byte order) */
#define M4K_INADDR_ANY        0x00000000u
#define M4K_INADDR_LOOPBACK   0x7F000001u
#define M4K_INADDR_BROADCAST  0xFFFFFFFFu

/* Shutdown modes */
#define M4K_SHUT_RD           0
#define M4K_SHUT_WR           1
#define M4K_SHUT_RDWR         2

/* Socket flags */
#define M4K_MSG_DONTWAIT      0x40

/* Socket limits */
#define M4K_MAX_SOCKETS       16
#define M4K_SOCK_FD_BASE      100

/* Internet socket address (sin_port and sin_addr in network byte order) */
struct m4k_sockaddr_in {
	uint16_t sin_family;
	uint16_t sin_port;
	uint32_t sin_addr;
	uint8_t  sin_zero[8];
};

static inline uint16_t m4k_htons(uint16_t v)
{
	return (uint16_t)((v << 8) | (v >> 8));
}

static inline uint16_t m4k_ntohs(uint16_t v)
{
	return (uint16_t)((v << 8) | (v >> 8));
}

static inline uint32_t m4k_htonl(uint32_t v)
{
	return ((v & 0xFFu) << 24)
		| ((v & 0xFF00u) << 8)
		| ((v >> 8) & 0xFF00u)
		| ((v >> 24) & 0xFFu);
}

static inline uint32_t m4k_ntohl(uint32_t v)
{
	return m4k_htonl(v);
}

#ifndef M4K_HOST_TEST
/* Kernel socket layer API (sys/src/net/socket.c) */
void mkrn_sock_init(void);
int  mkrn_sock_create(int domain, int type, int proto);
int  mkrn_sock_bind(int sockfd, const struct m4k_sockaddr_in *addr, uint32_t addrlen);
int  mkrn_sock_listen(int sockfd, int backlog);
int  mkrn_sock_accept(int sockfd, struct m4k_sockaddr_in *addr, uint32_t *addrlen);
int  mkrn_sock_connect(int sockfd, const struct m4k_sockaddr_in *addr, uint32_t addrlen);
int  mkrn_sock_send(int sockfd, const void *buf, uint32_t len, uint32_t flags);
int  mkrn_sock_recv(int sockfd, void *buf, uint32_t len, uint32_t flags);
int  mkrn_sock_sendto(int sockfd, const void *buf, uint32_t len, uint32_t flags,
                      const struct m4k_sockaddr_in *dest);
int  mkrn_sock_recvfrom(int sockfd, void *buf, uint32_t len, uint32_t flags,
                        struct m4k_sockaddr_in *src);
int  mkrn_sock_shutdown(int sockfd, int how);
int  mkrn_sock_close(int sockfd);
#endif

#endif /* _M4KK1_SOCKET_H_ */
