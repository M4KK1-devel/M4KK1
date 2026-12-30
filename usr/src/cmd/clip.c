/*
 * M4KK1 4P1 - clip.c
 * Description: System clipboard CLI utility (clip set/get/info/clear).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

void musr_cmd_clip(int argc, char **argv)
{
	if (argc < 2) {
		out_puts("usage: clip set <text...> | get | info | clear\n");
		return;
	}
	if (musr_strcmp(argv[1], "clear") == 0) {
		m4k_clipboard_set("", 0, "text/plain");
		return;
	}
	if (musr_strcmp(argv[1], "info") == 0) {
		struct m4k_clip_info ci;
		if (m4k_clipboard_info(&ci) != 0) {
			out_puts("clip: info failed\n");
			return;
		}
		out_puts("mime=");
		out_puts(ci.mime);
		out_puts(" len=");
		print_u32(ci.length);
		out_puts(" seq=");
		print_u32(ci.seq);
		out_puts("\n");
		return;
	}
	if (musr_strcmp(argv[1], "get") == 0) {
		static char buf[1024];
		int n = m4k_clipboard_get(buf, sizeof(buf) - 1, 0, 0);
		if (n > 0) {
			buf[n] = '\0';
			out_puts(buf);
			if (buf[n - 1] != '\n')
				out_puts("\n");
		}
		return;
	}
	if (musr_strcmp(argv[1], "set") == 0) {
		static char buf[1024];
		int pos = 0;
		for (int i = 2; i < argc; i++) {
			if (i > 2 && pos < (int)sizeof(buf) - 1)
				buf[pos++] = ' ';
			const char *s = argv[i];
			while (*s && pos < (int)sizeof(buf) - 1)
				buf[pos++] = *s++;
		}
		buf[pos] = '\0';
		m4k_clipboard_set(buf, (uint32_t)pos, "text/plain");
		return;
	}
	out_puts("clip: unknown subcommand\n");
}
