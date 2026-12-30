/*
 * M4KK1 4P1 - sysbus.h
 * Description: Kernel-backed System IPC Bus contract:
 *              - Generic topic pub/sub ring (Autonomous, Control, Updates, ...)
 *              - Structured Notification Center store (upsert + progress)
 *              - Now Playing media state + live spectrum + transport commands
 *              - Bypass fast-transfer staging & kernel-assisted copy/move
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_SYSBUS_H_
#define _M4KK1_SYSBUS_H_

#include <stdint.h>

/* ── Generic topic channels ── */

#define M4K_BUS_TOPIC_SENSELESS  4u
#define M4K_BUS_TOPIC_GENERIC     0u
#define M4K_BUS_TOPIC_AUTONOMOUS  1u
#define M4K_BUS_TOPIC_CONTROL     2u
#define M4K_BUS_TOPIC_UPDATES     3u
#define M4K_BUS_TOPIC_COUNT       5u

#define M4K_BUS_RING_SLOTS        16u
#define M4K_BUS_PAYLOAD_MAX       256u

struct m4k_bus_msg {
	uint32_t seq;
	uint32_t topic;
	uint32_t key;
	uint32_t sender_pid;
	uint32_t ticks;
	uint32_t flags;
	uint32_t len;
	uint8_t  data[M4K_BUS_PAYLOAD_MAX];
};

struct m4k_bus_topic_info {
	uint32_t topic;
	uint32_t latest_seq;
	uint32_t count;
	uint32_t capacity;
};

/* Autonomous status card payload (published on M4K_BUS_TOPIC_AUTONOMOUS) */
struct m4k_bus_auto_status {
	uint32_t active_count;
	uint32_t working_count;
	uint32_t total_runs;
	uint32_t last_ticks;
	uint32_t next_ticks;
	char     summary[64];
	char     next_label[48];
};

/* ── Structured Notifications (Sys+N) ── */

#define M4K_NOTIFY_MAX            16u
#define M4K_NOTIFY_OP_POST        0u
#define M4K_NOTIFY_OP_DISMISS     1u
#define M4K_NOTIFY_OP_LIST        2u
#define M4K_NOTIFY_OP_SEQ         3u

#define M4K_NOTIFY_F_PROGRESS     0x00000001u
#define M4K_NOTIFY_F_PERSISTENT   0x00000002u
#define M4K_NOTIFY_F_URGENT       0x00000004u
#define M4K_NOTIFY_F_DONE         0x00000008u

struct m4k_bus_notification {
	uint32_t id;          /* 0 on POST = auto-assign; >0 = upsert matching id */
	uint32_t flags;       /* M4K_NOTIFY_F_* */
	uint32_t progress;    /* 0..100 when M4K_NOTIFY_F_PROGRESS is set */
	uint32_t ticks;       /* kernel tick timestamp */
	char     app[24];
	char     title[48];
	char     body[96];
};

/* ── Media / Now Playing (Player <-> Sprach Notification Center) ── */

#define M4K_MEDIA_OP_SET_STATE    0u
#define M4K_MEDIA_OP_GET_STATE    1u
#define M4K_MEDIA_OP_SEND_CMD     2u
#define M4K_MEDIA_OP_POLL_CMD     3u

#define M4K_MEDIA_CMD_NONE        0u
#define M4K_MEDIA_CMD_PLAY        1u
#define M4K_MEDIA_CMD_PAUSE       2u
#define M4K_MEDIA_CMD_TOGGLE      3u
#define M4K_MEDIA_CMD_NEXT        4u
#define M4K_MEDIA_CMD_PREV        5u
#define M4K_MEDIA_CMD_STOP        6u
#define M4K_MEDIA_CMD_SEEK_MS     7u
#define M4K_MEDIA_CMD_SET_VOL     8u

#define M4K_MEDIA_BANDS           16u

struct m4k_bus_media_state {
	uint32_t active;      /* 1 = player registered / track loaded */
	uint32_t playing;     /* 1 = actively playing */
	uint32_t volume;      /* 0..100 */
	uint32_t muted;       /* 0/1 */
	uint32_t pos_ms;
	uint32_t dur_ms;
	uint32_t sample_rate;
	uint32_t channels;
	uint32_t seq;
	uint32_t owner_pid;
	char     title[64];
	char     artist[48];
	char     album[48];
	uint8_t  bands[M4K_MEDIA_BANDS];  /* 0..100 live spectrum bars */
};

struct m4k_bus_media_cmd {
	uint32_t cmd;         /* M4K_MEDIA_CMD_* */
	uint32_t arg;         /* seek_ms or volume 0..100 */
	uint32_t seq;
};

/* ── Bypass Fast-Transfer Staging (Sys+Z) ── */

#define M4K_BYPASS_MAX            8u
#define M4K_BYPASS_OP_STAGE       0u
#define M4K_BYPASS_OP_LIST        1u
#define M4K_BYPASS_OP_EXEC        2u
#define M4K_BYPASS_OP_REMOVE      3u
#define M4K_BYPASS_OP_CLEAR       4u

#define M4K_BYPASS_ACT_COPY       0u
#define M4K_BYPASS_ACT_MOVE       1u

#define M4K_BYPASS_ST_STAGED      0u
#define M4K_BYPASS_ST_RUNNING     1u
#define M4K_BYPASS_ST_DONE        2u
#define M4K_BYPASS_ST_ERROR       3u

struct m4k_bus_bypass_item {
	uint32_t id;
	uint32_t action;      /* M4K_BYPASS_ACT_* */
	uint32_t state;       /* M4K_BYPASS_ST_* */
	uint32_t size_bytes;
	uint32_t done_bytes;
	uint32_t ticks;
	char     src_path[128];
	char     dst_path[128];
	char     mime[32];
};

/* ── Kernel API ── */

void mkrn_sysbus_init(void);

int  mkrn_sysbus_publish(uint32_t topic, uint32_t key,
                         const void *data, uint32_t len, uint32_t flags);
int  mkrn_sysbus_read(uint32_t topic, uint32_t *cursor_seq,
                      struct m4k_bus_msg *out);
int  mkrn_sysbus_query(uint32_t topic, struct m4k_bus_topic_info *out);

int  mkrn_sysbus_notify(uint32_t op, void *arg, uint32_t arg2);
int  mkrn_sysbus_media(uint32_t op, void *arg, uint32_t arg2);
int  mkrn_sysbus_bypass(uint32_t op, void *arg, uint32_t arg2);

/* Kernel-internal helper: audio driver feeds live 16-band spectrum */
void mkrn_sysbus_media_update_bands(const uint8_t bands[M4K_MEDIA_BANDS]);

#endif /* _M4KK1_SYSBUS_H_ */
