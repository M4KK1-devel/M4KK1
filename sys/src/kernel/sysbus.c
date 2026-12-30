/*
 * M4KK1 4P1 - sysbus.c
 * Description: Kernel-backed System IPC Bus implementation.
 *              Provides topic pub/sub rings, structured notifications,
 *              Now Playing media state/transport + live spectrum feed,
 *              and Bypass fast-transfer staging with VFS copy/move.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <sysbus.h>

#ifdef M4K_HOST_TEST
#include <string.h>
#define SB_MEMCPY  memcpy
#define SB_MEMSET  memset
#define SB_TICKS() (g_host_ticks++)
#define SB_PID()   (1u)
static uint32_t g_host_ticks = 100u;
#else
#include <kernel.h>
#include <process.h>
#include <string.h>
#include <timer.h>
#include <vfs.h>
#define SB_MEMCPY  mkrn_memcpy
#define SB_MEMSET  mkrn_memset
#define SB_TICKS() mkrn_timer_get_ticks()
static uint32_t sb_current_pid(void)
{
	mkrn_process_t *p = mkrn_process_get_current();
	return p ? (uint32_t)p->pid : 0u;
}
#define SB_PID()   sb_current_pid()
#endif

static void sb_strcopy(char *dst, const char *src, uint32_t cap)
{
	uint32_t i = 0;
	if (!dst || cap == 0)
		return;
	if (!src) {
		dst[0] = '\0';
		return;
	}
	while (src[i] && i + 1 < cap) {
		dst[i] = src[i];
		i++;
	}
	dst[i] = '\0';
}

/* ── Topic rings ── */

struct sb_topic_ring {
	struct m4k_bus_msg slots[M4K_BUS_RING_SLOTS];
	uint32_t next_seq;
	uint32_t count;
};

static struct sb_topic_ring g_topics[M4K_BUS_TOPIC_COUNT];

/* ── Notifications ── */

struct sb_notify_slot {
	uint8_t used;
	struct m4k_bus_notification item;
};

static struct sb_notify_slot g_notifies[M4K_NOTIFY_MAX];
static uint32_t g_notify_next_id = 1u;
static uint32_t g_notify_seq = 0u;

/* ── Media / Now Playing ── */

#define SB_MEDIA_CMD_RING 8u

static struct m4k_bus_media_state g_media;
static struct m4k_bus_media_cmd   g_media_cmds[SB_MEDIA_CMD_RING];
static uint32_t g_media_cmd_r = 0u;
static uint32_t g_media_cmd_w = 0u;
static uint32_t g_media_cmd_seq = 1u;

/* ── Bypass Staging ── */

struct sb_bypass_slot {
	uint8_t used;
	struct m4k_bus_bypass_item item;
};

static struct sb_bypass_slot g_bypass[M4K_BYPASS_MAX];
static uint32_t g_bypass_next_id = 1u;
#ifndef M4K_HOST_TEST
static uint8_t g_bypass_xfer_buf[4096];
#endif

void mkrn_sysbus_init(void)
{
	SB_MEMSET(g_topics, 0, sizeof(g_topics));
	SB_MEMSET(g_notifies, 0, sizeof(g_notifies));
	SB_MEMSET(&g_media, 0, sizeof(g_media));
	SB_MEMSET(g_media_cmds, 0, sizeof(g_media_cmds));
	SB_MEMSET(g_bypass, 0, sizeof(g_bypass));
	g_notify_next_id = 1u;
	g_notify_seq = 0u;
	g_media_cmd_r = 0u;
	g_media_cmd_w = 0u;
	g_media_cmd_seq = 1u;
	g_bypass_next_id = 1u;
	g_media.volume = 80u;
}

int mkrn_sysbus_publish(uint32_t topic, uint32_t key,
                        const void *data, uint32_t len, uint32_t flags)
{
	if (topic >= M4K_BUS_TOPIC_COUNT)
		return -1;
	if (len > 0 && !data)
		return -1;
	if (len > M4K_BUS_PAYLOAD_MAX)
		len = M4K_BUS_PAYLOAD_MAX;

	struct sb_topic_ring *r = &g_topics[topic];
	uint32_t seq = ++r->next_seq;
	struct m4k_bus_msg *m = &r->slots[(seq - 1u) % M4K_BUS_RING_SLOTS];

	m->seq = seq;
	m->topic = topic;
	m->key = key;
	m->sender_pid = SB_PID();
	m->ticks = SB_TICKS();
	m->flags = flags;
	m->len = len;
	if (len > 0)
		SB_MEMCPY(m->data, data, len);
	if (len < M4K_BUS_PAYLOAD_MAX)
		m->data[len] = 0;

	if (r->count < M4K_BUS_RING_SLOTS)
		r->count++;
	return (int)seq;
}

int mkrn_sysbus_read(uint32_t topic, uint32_t *cursor_seq,
                     struct m4k_bus_msg *out)
{
	if (topic >= M4K_BUS_TOPIC_COUNT || !out)
		return -1;

	struct sb_topic_ring *r = &g_topics[topic];
	if (r->next_seq == 0 || r->count == 0)
		return 0;

	uint32_t oldest = (r->next_seq > r->count) ?
	                  (r->next_seq - r->count + 1u) : 1u;
	uint32_t target;

	if (!cursor_seq) {
		/* Peek latest message */
		target = r->next_seq;
	} else {
		uint32_t want = *cursor_seq + 1u;
		if (want > r->next_seq)
			return 0; /* caught up */
		if (want < oldest)
			want = oldest; /* fell behind; jump to oldest retained */
		target = want;
		*cursor_seq = target;
	}

	*out = r->slots[(target - 1u) % M4K_BUS_RING_SLOTS];
	return 1;
}

int mkrn_sysbus_query(uint32_t topic, struct m4k_bus_topic_info *out)
{
	if (topic >= M4K_BUS_TOPIC_COUNT || !out)
		return -1;
	out->topic = topic;
	out->latest_seq = g_topics[topic].next_seq;
	out->count = g_topics[topic].count;
	out->capacity = M4K_BUS_RING_SLOTS;
	return 0;
}

/* ── Notifications ── */

int mkrn_sysbus_notify(uint32_t op, void *arg, uint32_t arg2)
{
	if (op == M4K_NOTIFY_OP_SEQ)
		return (int)g_notify_seq;

	if (op == M4K_NOTIFY_OP_POST) {
		const struct m4k_bus_notification *req =
			(const struct m4k_bus_notification *)arg;
		if (!req)
			return -1;

		int slot = -1;
		uint32_t id = req->id;

		/* Upsert if id > 0 and already exists */
		if (id > 0) {
			for (uint32_t i = 0; i < M4K_NOTIFY_MAX; i++) {
				if (g_notifies[i].used && g_notifies[i].item.id == id) {
					slot = (int)i;
					break;
				}
			}
		}

		/* Otherwise find a free slot */
		if (slot < 0) {
			for (uint32_t i = 0; i < M4K_NOTIFY_MAX; i++) {
				if (!g_notifies[i].used) {
					slot = (int)i;
					break;
				}
			}
		}

		/* If full, evict oldest non-persistent slot, else oldest overall */
		if (slot < 0) {
			uint32_t best_ticks = 0xFFFFFFFFu;
			for (uint32_t i = 0; i < M4K_NOTIFY_MAX; i++) {
				if (!(g_notifies[i].item.flags & M4K_NOTIFY_F_PERSISTENT) &&
				    g_notifies[i].item.ticks <= best_ticks) {
					best_ticks = g_notifies[i].item.ticks;
					slot = (int)i;
				}
			}
			if (slot < 0) {
				best_ticks = 0xFFFFFFFFu;
				for (uint32_t i = 0; i < M4K_NOTIFY_MAX; i++) {
					if (g_notifies[i].item.ticks <= best_ticks) {
						best_ticks = g_notifies[i].item.ticks;
						slot = (int)i;
					}
				}
			}
		}

		if (id == 0)
			id = g_notify_next_id++;
		else if (id >= g_notify_next_id)
			g_notify_next_id = id + 1u;

		struct m4k_bus_notification *dst = &g_notifies[slot].item;
		g_notifies[slot].used = 1u;
		dst->id = id;
		dst->flags = req->flags;
		dst->progress = (req->progress > 100u) ? 100u : req->progress;
		dst->ticks = SB_TICKS();
		sb_strcopy(dst->app, req->app, sizeof(dst->app));
		sb_strcopy(dst->title, req->title, sizeof(dst->title));
		sb_strcopy(dst->body, req->body, sizeof(dst->body));
		g_notify_seq++;
		return (int)id;
	}

	if (op == M4K_NOTIFY_OP_DISMISS) {
		uint32_t id = arg2;
		int removed = 0;
		for (uint32_t i = 0; i < M4K_NOTIFY_MAX; i++) {
			if (!g_notifies[i].used)
				continue;
			if (id == 0) {
				if (!(g_notifies[i].item.flags & M4K_NOTIFY_F_PERSISTENT)) {
					g_notifies[i].used = 0u;
					removed++;
				}
			} else if (g_notifies[i].item.id == id) {
				g_notifies[i].used = 0u;
				removed++;
				break;
			}
		}
		if (removed > 0)
			g_notify_seq++;
		return removed;
	}

	if (op == M4K_NOTIFY_OP_LIST) {
		struct m4k_bus_notification *out = (struct m4k_bus_notification *)arg;
		uint32_t max = arg2;
		if (!out || max == 0)
			return -1;
		if (max > M4K_NOTIFY_MAX)
			max = M4K_NOTIFY_MAX;

		/* Collect active indices, newest-first by ticks (tie-break by id) */
		uint8_t picked[M4K_NOTIFY_MAX];
		SB_MEMSET(picked, 0, sizeof(picked));
		uint32_t n = 0;
		while (n < max) {
			int best = -1;
			for (uint32_t i = 0; i < M4K_NOTIFY_MAX; i++) {
				if (!g_notifies[i].used || picked[i])
					continue;
				if (best < 0 ||
				    g_notifies[i].item.ticks > g_notifies[best].item.ticks ||
				    (g_notifies[i].item.ticks == g_notifies[best].item.ticks &&
				     g_notifies[i].item.id > g_notifies[best].item.id)) {
					best = (int)i;
				}
			}
			if (best < 0)
				break;
			picked[best] = 1u;
			out[n++] = g_notifies[best].item;
		}
		return (int)n;
	}

	return -1;
}

/* ── Media / Now Playing ── */

void mkrn_sysbus_media_update_bands(const uint8_t bands[M4K_MEDIA_BANDS])
{
	if (!bands)
		return;
	for (uint32_t i = 0; i < M4K_MEDIA_BANDS; i++) {
		uint8_t v = bands[i];
		g_media.bands[i] = (v > 100u) ? 100u : v;
	}
	g_media.seq++;
}

int mkrn_sysbus_media(uint32_t op, void *arg, uint32_t arg2)
{
	if (op == M4K_MEDIA_OP_SET_STATE) {
		const struct m4k_bus_media_state *in =
			(const struct m4k_bus_media_state *)arg;
		if (!in)
			return -1;
		uint8_t saved_bands[M4K_MEDIA_BANDS];
		int in_has_bands = 0;
		for (uint32_t i = 0; i < M4K_MEDIA_BANDS; i++) {
			saved_bands[i] = g_media.bands[i];
			if (in->bands[i] != 0)
				in_has_bands = 1;
		}
		g_media.active = in->active ? 1u : 0u;
		g_media.playing = in->playing ? 1u : 0u;
		g_media.volume = (in->volume > 100u) ? 100u : in->volume;
		g_media.muted = in->muted ? 1u : 0u;
		g_media.pos_ms = in->pos_ms;
		g_media.dur_ms = in->dur_ms;
		g_media.sample_rate = in->sample_rate;
		g_media.channels = in->channels;
		g_media.owner_pid = SB_PID();
		sb_strcopy(g_media.title, in->title, sizeof(g_media.title));
		sb_strcopy(g_media.artist, in->artist, sizeof(g_media.artist));
		sb_strcopy(g_media.album, in->album, sizeof(g_media.album));
		if (in_has_bands) {
			for (uint32_t i = 0; i < M4K_MEDIA_BANDS; i++)
				g_media.bands[i] = (in->bands[i] > 100u) ? 100u : in->bands[i];
		} else {
			SB_MEMCPY(g_media.bands, saved_bands, sizeof(saved_bands));
		}
		g_media.seq++;
		return (int)g_media.seq;
	}

	if (op == M4K_MEDIA_OP_GET_STATE) {
		struct m4k_bus_media_state *out = (struct m4k_bus_media_state *)arg;
		if (!out)
			return -1;
		*out = g_media;
		return 0;
	}

	if (op == M4K_MEDIA_OP_SEND_CMD) {
		uint32_t cmd = arg2;
		uint32_t cmd_arg = 0;
		if (arg) {
			const struct m4k_bus_media_cmd *c =
				(const struct m4k_bus_media_cmd *)arg;
			cmd = c->cmd;
			cmd_arg = c->arg;
		}
		if (cmd == M4K_MEDIA_CMD_NONE)
			return -1;
		uint32_t next_w = (g_media_cmd_w + 1u) % SB_MEDIA_CMD_RING;
		if (next_w == g_media_cmd_r)
			g_media_cmd_r = (g_media_cmd_r + 1u) % SB_MEDIA_CMD_RING;
		g_media_cmds[g_media_cmd_w].cmd = cmd;
		g_media_cmds[g_media_cmd_w].arg = cmd_arg;
		g_media_cmds[g_media_cmd_w].seq = g_media_cmd_seq++;
		g_media_cmd_w = next_w;
		return (int)(g_media_cmd_seq - 1u);
	}

	if (op == M4K_MEDIA_OP_POLL_CMD) {
		struct m4k_bus_media_cmd *out = (struct m4k_bus_media_cmd *)arg;
		if (!out)
			return -1;
		if (g_media_cmd_r == g_media_cmd_w)
			return 0;
		*out = g_media_cmds[g_media_cmd_r];
		g_media_cmd_r = (g_media_cmd_r + 1u) % SB_MEDIA_CMD_RING;
		return 1;
	}

	return -1;
}

/* ── Bypass Fast-Transfer Staging ── */

int mkrn_sysbus_bypass(uint32_t op, void *arg, uint32_t arg2)
{
	if (op == M4K_BYPASS_OP_CLEAR) {
		SB_MEMSET(g_bypass, 0, sizeof(g_bypass));
		return 0;
	}

	if (op == M4K_BYPASS_OP_REMOVE) {
		uint32_t id = arg2;
		for (uint32_t i = 0; i < M4K_BYPASS_MAX; i++) {
			if (g_bypass[i].used && g_bypass[i].item.id == id) {
				g_bypass[i].used = 0u;
				return 1;
			}
		}
		return 0;
	}

	if (op == M4K_BYPASS_OP_STAGE) {
		const struct m4k_bus_bypass_item *req =
			(const struct m4k_bus_bypass_item *)arg;
		if (!req || !req->src_path[0])
			return -1;

		int slot = -1;
		for (uint32_t i = 0; i < M4K_BYPASS_MAX; i++) {
			if (!g_bypass[i].used) {
				slot = (int)i;
				break;
			}
		}
		if (slot < 0) {
			/* Evict oldest completed slot, else slot 0 */
			slot = 0;
			for (uint32_t i = 0; i < M4K_BYPASS_MAX; i++) {
				if (g_bypass[i].item.state == M4K_BYPASS_ST_DONE) {
					slot = (int)i;
					break;
				}
			}
		}

		struct m4k_bus_bypass_item *dst = &g_bypass[slot].item;
		g_bypass[slot].used = 1u;
		dst->id = g_bypass_next_id++;
		dst->action = (req->action == M4K_BYPASS_ACT_MOVE) ?
		              M4K_BYPASS_ACT_MOVE : M4K_BYPASS_ACT_COPY;
		dst->state = M4K_BYPASS_ST_STAGED;
		dst->size_bytes = req->size_bytes;
		dst->done_bytes = 0u;
		dst->ticks = SB_TICKS();
		sb_strcopy(dst->src_path, req->src_path, sizeof(dst->src_path));
		sb_strcopy(dst->dst_path, req->dst_path, sizeof(dst->dst_path));
		sb_strcopy(dst->mime, req->mime[0] ? req->mime : "application/octet-stream",
		           sizeof(dst->mime));
		return (int)dst->id;
	}

	if (op == M4K_BYPASS_OP_LIST) {
		struct m4k_bus_bypass_item *out = (struct m4k_bus_bypass_item *)arg;
		uint32_t max = arg2;
		if (!out || max == 0)
			return -1;
		if (max > M4K_BYPASS_MAX)
			max = M4K_BYPASS_MAX;
		uint32_t n = 0;
		for (uint32_t i = 0; i < M4K_BYPASS_MAX && n < max; i++) {
			if (g_bypass[i].used)
				out[n++] = g_bypass[i].item;
		}
		return (int)n;
	}

	if (op == M4K_BYPASS_OP_EXEC) {
		uint32_t id = arg2;
		const char *dst_override = (const char *)arg;
		int slot = -1;
		for (uint32_t i = 0; i < M4K_BYPASS_MAX; i++) {
			if (g_bypass[i].used && g_bypass[i].item.id == id) {
				slot = (int)i;
				break;
			}
		}
		if (slot < 0)
			return -1;

		struct m4k_bus_bypass_item *it = &g_bypass[slot].item;
		if (dst_override && dst_override[0])
			sb_strcopy(it->dst_path, dst_override, sizeof(it->dst_path));
		if (!it->src_path[0] || !it->dst_path[0]) {
			it->state = M4K_BYPASS_ST_ERROR;
			return -1;
		}

		it->state = M4K_BYPASS_ST_RUNNING;
		it->done_bytes = 0u;

#ifdef M4K_HOST_TEST
		it->done_bytes = it->size_bytes ? it->size_bytes : 4096u;
		it->size_bytes = it->done_bytes;
		it->state = M4K_BYPASS_ST_DONE;
		return (int)it->done_bytes;
#else
		int sfd = mkrn_vfs_open(it->src_path, M4K_O_RDONLY);
		if (sfd < 0) {
			it->state = M4K_BYPASS_ST_ERROR;
			return -1;
		}
		int dfd = mkrn_vfs_open(it->dst_path,
		                        M4K_O_CREAT | M4K_O_WRONLY | M4K_O_TRUNC);
		if (dfd < 0) {
			mkrn_vfs_close(sfd);
			it->state = M4K_BYPASS_ST_ERROR;
			return -1;
		}

		uint32_t total = 0u;
		int err = 0;
		for (;;) {
			int nr = mkrn_vfs_read(sfd, g_bypass_xfer_buf,
			                       sizeof(g_bypass_xfer_buf));
			if (nr < 0) {
				err = 1;
				break;
			}
			if (nr == 0)
				break;
			int nw = mkrn_vfs_write(dfd, g_bypass_xfer_buf, (uint32_t)nr);
			if (nw != nr) {
				err = 1;
				break;
			}
			total += (uint32_t)nw;
			it->done_bytes = total;
		}
		mkrn_vfs_close(sfd);
		mkrn_vfs_close(dfd);

		if (err) {
			it->state = M4K_BYPASS_ST_ERROR;
			return -1;
		}
		it->size_bytes = total;
		it->done_bytes = total;
		if (it->action == M4K_BYPASS_ACT_MOVE)
			(void)mkrn_vfs_unlink(it->src_path);
		it->state = M4K_BYPASS_ST_DONE;

		/* Publish a compact completion notification to Sys+N */
		{
			struct m4k_bus_notification n;
			SB_MEMSET(&n, 0, sizeof(n));
			n.flags = M4K_NOTIFY_F_PROGRESS | M4K_NOTIFY_F_DONE;
			n.progress = 100u;
			sb_strcopy(n.app, "Bypass", sizeof(n.app));
			sb_strcopy(n.title,
			           (it->action == M4K_BYPASS_ACT_MOVE) ?
			           "Moved via Bypass" : "Copied via Bypass",
			           sizeof(n.title));
			sb_strcopy(n.body, it->dst_path, sizeof(n.body));
			mkrn_sysbus_notify(M4K_NOTIFY_OP_POST, &n, 0);
		}
		return (int)total;
#endif
	}

	return -1;
}
