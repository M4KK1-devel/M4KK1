/*
 * M4KK1 4P1 - clipboard.h
 * Description: System-wide clipboard service contract (text + MIME tag).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_CLIPBOARD_H_
#define _M4KK1_CLIPBOARD_H_

#include <stdint.h>

#define M4K_CLIP_MAX_BYTES 8192
#define M4K_CLIP_MIME_MAX  32

struct m4k_clipboard_info {
	uint32_t length;
	uint32_t seq;
	char     mime[M4K_CLIP_MIME_MAX];
};

void mkrn_clipboard_init(void);
int  mkrn_clipboard_set(const void *data, uint32_t len, const char *mime);
int  mkrn_clipboard_get(void *buf, uint32_t maxlen,
                        char *mime_out, uint32_t mime_cap);
int  mkrn_clipboard_info(struct m4k_clipboard_info *out);

#endif /* _M4KK1_CLIPBOARD_H_ */
