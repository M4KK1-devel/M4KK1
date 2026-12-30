/*
 * M4KK1 4P1 - dns.h
 * Description: Minimal DNS stub resolver (RFC 1035 A-record queries over UDP).
 *              Pure wire-format builder/parser is shared with host unit tests.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_DNS_H_
#define _M4KK1_DNS_H_

#include <stdint.h>

#define M4K_DNS_PORT            53
#define M4K_DNS_DEFAULT_SERVER  0x0A000203u  /* 10.0.2.3 (QEMU SLIRP DNS) */
#define M4K_DNS_MAX_NAME        253
#define M4K_DNS_MAX_PACKET      512

#define M4K_DNS_TYPE_A          1
#define M4K_DNS_CLASS_IN        1

/* Wire-format helpers (pure C, no kernel dependencies) */

/**
 * mkrn_dns_build_query - Encode a standard recursive A-record DNS query.
 * @hostname: NUL-terminated domain name (e.g. "example.com")
 * @txid:     16-bit transaction ID (host byte order)
 * @out:      output buffer
 * @out_cap:  size of @out in bytes (recommended >= 512)
 *
 * Return: encoded packet length in bytes (> 0), or -1 on error.
 */
int mkrn_dns_build_query(const char *hostname, uint16_t txid,
                         uint8_t *out, uint32_t out_cap);

/**
 * mkrn_dns_parse_response - Parse a DNS response packet for an IPv4 A record.
 * @pkt:           raw UDP payload
 * @len:           payload length in bytes
 * @expected_txid: transaction ID to match (0 = skip check)
 * @out_ip:        receives resolved IPv4 address in host byte order
 *
 * Return: 0 on success, -1 if malformed / error RCODE / no A record found.
 */
int mkrn_dns_parse_response(const uint8_t *pkt, uint32_t len,
                            uint16_t expected_txid, uint32_t *out_ip);

#ifndef M4K_HOST_TEST
void     mkrn_dns_init(void);
void     mkrn_dns_set_server(uint32_t ip_host_order);
uint32_t mkrn_dns_get_server(void);

/**
 * mkrn_dns_resolve - Resolve a hostname (or literal IPv4) to host-order IPv4.
 * @hostname:   domain name, "localhost", or dotted-quad IPv4
 * @timeout_ms: timeout in milliseconds (0 -> default 3000)
 *
 * Return: IPv4 address in host byte order, or 0 on failure.
 */
uint32_t mkrn_dns_resolve(const char *hostname, uint32_t timeout_ms);
#endif

#endif /* _M4KK1_DNS_H_ */
