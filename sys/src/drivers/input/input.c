/*
 * M4KK1 4P1 - input.c
 * Description: Unified input event queues backing /dev/input, /dev/kbd,
 *              and /dev/mouse character devices.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdint.h>
#include <input.h>
#include <kernel.h>
#include <string.h>

#define INPUT_RING_CAP 128
#define TOUCH_RING_CAP 64

typedef struct {
	struct m4k_input_event ev[INPUT_RING_CAP];
	uint32_t head;
	uint32_t tail;
} input_ring_t;

typedef struct {
	struct m4k_touch_event ev[TOUCH_RING_CAP];
	uint32_t head;
	uint32_t tail;
	uint32_t coalesced_moves;
} touch_ring_t;

static input_ring_t g_ring_all;
static input_ring_t g_ring_kbd;
static input_ring_t g_ring_mouse;
static touch_ring_t g_ring_touch;
static uint32_t g_input_seq = 0;

void mkrn_input_init(void)
{
	mkrn_memset(&g_ring_all, 0, sizeof(g_ring_all));
	mkrn_memset(&g_ring_kbd, 0, sizeof(g_ring_kbd));
	mkrn_memset(&g_ring_mouse, 0, sizeof(g_ring_mouse));
	mkrn_memset(&g_ring_touch, 0, sizeof(g_ring_touch));
	g_input_seq = 0;
}

static void ring_push(input_ring_t *r, const struct m4k_input_event *e)
{
	uint32_t next = (r->tail + 1u) % INPUT_RING_CAP;
	if (next == r->head) {
		/* Drop oldest event to keep stream fresh */
		r->head = (r->head + 1u) % INPUT_RING_CAP;
	}
	r->ev[r->tail] = *e;
	r->tail = next;
}

static input_ring_t *ring_for_dev(int dev_kind)
{
	if (dev_kind == M4K_INPUT_DEV_KBD)
		return &g_ring_kbd;
	if (dev_kind == M4K_INPUT_DEV_MOUSE)
		return &g_ring_mouse;
	return &g_ring_all;
}

void mkrn_input_push(uint16_t type, uint16_t code, int32_t value, int dev_kind)
{
	struct m4k_input_event e;
	e.tick = ++g_input_seq;
	e.type = type;
	e.code = code;
	e.value = value;

	ring_push(&g_ring_all, &e);
	if (dev_kind == M4K_INPUT_DEV_KBD)
		ring_push(&g_ring_kbd, &e);
	else if (dev_kind == M4K_INPUT_DEV_MOUSE)
		ring_push(&g_ring_mouse, &e);
}

void mkrn_input_push_key(uint16_t code, int pressed)
{
	mkrn_input_push(M4K_EV_KEY, code, pressed ? 1 : 0, M4K_INPUT_DEV_KBD);
}

void mkrn_input_push_mouse(int32_t dx, int32_t dy, int32_t dz, uint8_t buttons)
{
	if (dx != 0)
		mkrn_input_push(M4K_EV_REL, M4K_REL_X, dx, M4K_INPUT_DEV_MOUSE);
	if (dy != 0)
		mkrn_input_push(M4K_EV_REL, M4K_REL_Y, dy, M4K_INPUT_DEV_MOUSE);
	if (dz != 0)
		mkrn_input_push(M4K_EV_REL, M4K_REL_WHEEL, dz, M4K_INPUT_DEV_MOUSE);
	mkrn_input_push(M4K_EV_BTN, 0, (int32_t)buttons, M4K_INPUT_DEV_MOUSE);
}

uint32_t mkrn_input_pending(int dev_kind)
{
	input_ring_t *r = ring_for_dev(dev_kind);
	if (r->tail >= r->head)
		return r->tail - r->head;
	return INPUT_RING_CAP - r->head + r->tail;
}

int mkrn_input_read(int dev_kind, void *buf, uint32_t max_bytes)
{
	if (!buf || max_bytes < sizeof(struct m4k_input_event))
		return 0;
	input_ring_t *r = ring_for_dev(dev_kind);
	uint32_t ev_size = (uint32_t)sizeof(struct m4k_input_event);
	uint32_t max_ev = max_bytes / ev_size;
	struct m4k_input_event *out = (struct m4k_input_event *)buf;
	uint32_t count = 0;

	while (count < max_ev && r->head != r->tail) {
		out[count++] = r->ev[r->head];
		r->head = (r->head + 1u) % INPUT_RING_CAP;
	}
	return (int)(count * ev_size);
}

/**
 * Push a multi-touch event with single-frame TOUCH_MOVE coalescing.
 * When consecutive TOUCH_MOVE packets arrive for the same slot, update the
 * most recent entry in place to keep 60+ FPS gesture responsiveness.
 */
void mkrn_input_push_touch(const struct m4k_touch_event *ev)
{
	if (!ev)
		return;

	if (ev->type == M4K_EVT_TOUCH_MOVE && g_ring_touch.head != g_ring_touch.tail) {
		uint32_t prev = (g_ring_touch.tail + TOUCH_RING_CAP - 1u) % TOUCH_RING_CAP;
		if (g_ring_touch.ev[prev].type == M4K_EVT_TOUCH_MOVE &&
		    g_ring_touch.ev[prev].slot == ev->slot) {
			g_ring_touch.ev[prev] = *ev;
			g_ring_touch.coalesced_moves++;
			return;
		}
	}

	uint32_t next = (g_ring_touch.tail + 1u) % TOUCH_RING_CAP;
	if (next == g_ring_touch.head)
		g_ring_touch.head = (g_ring_touch.head + 1u) % TOUCH_RING_CAP;
	g_ring_touch.ev[g_ring_touch.tail] = *ev;
	g_ring_touch.tail = next;

	/* Mirror coarse touch activity into unified stream */
	mkrn_input_push(M4K_EV_TOUCH, ev->type, (ev->x << 16) | (ev->y & 0xFFFF),
			M4K_INPUT_DEV_ALL);
}

uint32_t mkrn_input_touch_pending(void)
{
	if (g_ring_touch.tail >= g_ring_touch.head)
		return g_ring_touch.tail - g_ring_touch.head;
	return TOUCH_RING_CAP - g_ring_touch.head + g_ring_touch.tail;
}

int mkrn_input_read_touch(struct m4k_touch_event *buf, uint32_t max_events)
{
	if (!buf || max_events == 0)
		return 0;
	uint32_t count = 0;
	while (count < max_events && g_ring_touch.head != g_ring_touch.tail) {
		buf[count++] = g_ring_touch.ev[g_ring_touch.head];
		g_ring_touch.head = (g_ring_touch.head + 1u) % TOUCH_RING_CAP;
	}
	return (int)count;
}
