/*
 * M4KK1 4P1 - test_sysbus_host.c
 * Description: Host white-box unit test compiling sys/src/kernel/sysbus.c
 *              directly to verify topics, notifications, media transport,
 *              and Bypass staging invariants.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "sysbus.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name)
{
	if (cond) {
		g_pass++;
	} else {
		fprintf(stderr, "FAIL: %s\n", name);
		g_fail++;
	}
}

int main(void)
{
	mkrn_sysbus_init();

	/* 1. Topic ring wrap & cursor catch-up */
	for (uint32_t i = 1; i <= 20; i++) {
		int s = mkrn_sysbus_publish(M4K_BUS_TOPIC_AUTONOMOUS, i, &i, sizeof(i), 0);
		check(s == (int)i, "topic publish monotonic seq");
	}
	struct m4k_bus_topic_info ti;
	check(mkrn_sysbus_query(M4K_BUS_TOPIC_AUTONOMOUS, &ti) == 0, "topic query ok");
	check(ti.latest_seq == 20u && ti.count == M4K_BUS_RING_SLOTS, "topic ring bounded");
	uint32_t cur = 0;
	struct m4k_bus_msg m;
	check(mkrn_sysbus_read(M4K_BUS_TOPIC_AUTONOMOUS, &cur, &m) == 1, "topic read after wrap");
	check(m.seq == 5u && cur == 5u, "topic cursor jumps to oldest retained");

	/* 2. Notifications upsert, progress clamp, dismiss */
	struct m4k_bus_notification n;
	memset(&n, 0, sizeof(n));
	n.flags = M4K_NOTIFY_F_PROGRESS;
	n.progress = 150u; /* must clamp to 100 */
	strncpy(n.app, "Stacks", sizeof(n.app) - 1);
	strncpy(n.title, "Demos", sizeof(n.title) - 1);
	int id1 = mkrn_sysbus_notify(M4K_NOTIFY_OP_POST, &n, 0);
	check(id1 == 1, "notify auto-id 1");

	struct m4k_bus_notification list[4];
	int cnt = mkrn_sysbus_notify(M4K_NOTIFY_OP_LIST, list, 4);
	check(cnt == 1 && list[0].progress == 100u, "notify clamp to 100");

	n.id = (uint32_t)id1;
	n.progress = 67u;
	int id1b = mkrn_sysbus_notify(M4K_NOTIFY_OP_POST, &n, 0);
	check(id1b == id1, "notify upsert preserves id");
	cnt = mkrn_sysbus_notify(M4K_NOTIFY_OP_LIST, list, 4);
	check(cnt == 1 && list[0].progress == 67u, "notify upsert updates progress");

	check(mkrn_sysbus_notify(M4K_NOTIFY_OP_DISMISS, NULL, (uint32_t)id1) == 1, "notify dismiss");
	check(mkrn_sysbus_notify(M4K_NOTIFY_OP_LIST, list, 4) == 0, "notify empty after dismiss");

	/* 3. Media state + bands + command ring */
	struct m4k_bus_media_state ms, out;
	memset(&ms, 0, sizeof(ms));
	ms.active = 1; ms.playing = 1; ms.volume = 85;
	strncpy(ms.title, "Time", sizeof(ms.title) - 1);
	check(mkrn_sysbus_media(M4K_MEDIA_OP_SET_STATE, &ms, 0) > 0, "media set");
	uint8_t bands[M4K_MEDIA_BANDS];
	for (int i = 0; i < (int)M4K_MEDIA_BANDS; i++) bands[i] = (uint8_t)(i * 6);
	mkrn_sysbus_media_update_bands(bands);
	check(mkrn_sysbus_media(M4K_MEDIA_OP_GET_STATE, &out, 0) == 0, "media get");
	check(out.bands[5] == 30u && strcmp(out.title, "Time") == 0, "media bands & title");

	struct m4k_bus_media_cmd cmd = { M4K_MEDIA_CMD_TOGGLE, 0, 0 }, c_out;
	check(mkrn_sysbus_media(M4K_MEDIA_OP_SEND_CMD, &cmd, M4K_MEDIA_CMD_TOGGLE) > 0, "media send cmd");
	check(mkrn_sysbus_media(M4K_MEDIA_OP_POLL_CMD, &c_out, 0) == 1 &&
	      c_out.cmd == M4K_MEDIA_CMD_TOGGLE, "media poll cmd");
	check(mkrn_sysbus_media(M4K_MEDIA_OP_POLL_CMD, &c_out, 0) == 0, "media poll empty");

	/* 4. Bypass staging + host exec */
	struct m4k_bus_bypass_item bi, blist[4];
	memset(&bi, 0, sizeof(bi));
	bi.action = M4K_BYPASS_ACT_COPY;
	bi.size_bytes = 1234u;
	strncpy(bi.src_path, "/export/a.txt", sizeof(bi.src_path) - 1);
	int bid = mkrn_sysbus_bypass(M4K_BYPASS_OP_STAGE, &bi, 0);
	check(bid == 1, "bypass stage id");
	check(mkrn_sysbus_bypass(M4K_BYPASS_OP_LIST, blist, 4) == 1, "bypass list");
	check(mkrn_sysbus_bypass(M4K_BYPASS_OP_EXEC, (void *)"/export/b.txt", (uint32_t)bid) == 1234,
	      "bypass exec");
	check(mkrn_sysbus_bypass(M4K_BYPASS_OP_CLEAR, NULL, 0) == 0, "bypass clear");

	printf("test_sysbus_host: %d pass, %d fail\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
