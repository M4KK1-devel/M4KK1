/*
 * M4KK1 4P1 - clipboard.c
 * Description: Kernel-backed cross-application clipboard (pure text + MIME).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <clipboard.h>
#include <kernel.h>
#include <string.h>

static uint8_t  g_clip_buf[M4K_CLIP_MAX_BYTES];
static uint32_t g_clip_len = 0;
static uint32_t g_clip_seq = 0;
static char     g_clip_mime[M4K_CLIP_MIME_MAX] = "text/plain";

void mkrn_clipboard_init(void)
{
	g_clip_len = 0;
	g_clip_seq = 0;
	mkrn_strncpy(g_clip_mime, "text/plain", sizeof(g_clip_mime) - 1);
	g_clip_mime[sizeof(g_clip_mime) - 1] = '\0';
}

int mkrn_clipboard_set(const void *data, uint32_t len, const char *mime)
{
	if (len > 0 && !data)
		return -1;
	if (len > M4K_CLIP_MAX_BYTES)
		len = M4K_CLIP_MAX_BYTES;
	if (len > 0)
		mkrn_memcpy(g_clip_buf, data, len);
	g_clip_len = len;
	g_clip_seq++;

	if (mime && mime[0]) {
		mkrn_strncpy(g_clip_mime, mime, sizeof(g_clip_mime) - 1);
		g_clip_mime[sizeof(g_clip_mime) - 1] = '\0';
	} else {
		mkrn_strncpy(g_clip_mime, "text/plain", sizeof(g_clip_mime) - 1);
		g_clip_mime[sizeof(g_clip_mime) - 1] = '\0';
	}
	return (int)len;
}

int mkrn_clipboard_get(void *buf, uint32_t maxlen,
                       char *mime_out, uint32_t mime_cap)
{
	if (mime_out && mime_cap > 0) {
		mkrn_strncpy(mime_out, g_clip_mime, mime_cap - 1);
		mime_out[mime_cap - 1] = '\0';
	}
	if (!buf || maxlen == 0)
		return (int)g_clip_len;
	uint32_t n = g_clip_len;
	if (n > maxlen)
		n = maxlen;
	if (n > 0)
		mkrn_memcpy(buf, g_clip_buf, n);
	return (int)n;
}

int mkrn_clipboard_info(struct m4k_clipboard_info *out)
{
	if (!out)
		return -1;
	out->length = g_clip_len;
	out->seq = g_clip_seq;
	mkrn_strncpy(out->mime, g_clip_mime, sizeof(out->mime) - 1);
	out->mime[sizeof(out->mime) - 1] = '\0';
	return 0;
}
