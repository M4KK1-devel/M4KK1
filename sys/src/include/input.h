/*
 * M4KK1 4P1 - input.h
 * Description: Unified input event subsystem contract (/dev/input, /dev/kbd, /dev/mouse).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_INPUT_H_
#define _M4KK1_INPUT_H_

#include <stdint.h>

#define M4K_EV_SYN         0x00
#define M4K_EV_KEY         0x01
#define M4K_EV_REL         0x02
#define M4K_EV_BTN         0x03
#define M4K_EV_TOUCH       0x04

/* Mobile multi-touch event types (mobile-architecture.md §3.1) */
#define M4K_EVT_TOUCH_DOWN   0x10u
#define M4K_EVT_TOUCH_MOVE   0x11u
#define M4K_EVT_TOUCH_UP     0x12u
#define M4K_EVT_TOUCH_CANCEL 0x13u

#define M4K_TOUCH_FLAG_PRIMARY      0x0001u
#define M4K_TOUCH_FLAG_EDGE_GESTURE 0x0002u

#define M4K_REL_X          0x00
#define M4K_REL_Y          0x01
#define M4K_REL_WHEEL      0x08

#define M4K_INPUT_DEV_ALL   0
#define M4K_INPUT_DEV_KBD   1
#define M4K_INPUT_DEV_MOUSE 2
#define M4K_INPUT_DEV_TOUCH 3

struct m4k_input_event {
	uint32_t tick;
	uint16_t type;
	uint16_t code;
	int32_t  value;
};

/* Multi-touch packet for Mobile Shell and VirtIO-Input / HID touch screens */
struct m4k_touch_event {
	uint16_t slot;          /* Touch point ID (0..9) */
	uint16_t type;          /* M4K_EVT_TOUCH_* */
	int32_t  x;             /* Logical screen X */
	int32_t  y;             /* Logical screen Y */
	uint16_t pressure;      /* 0..1024 */
	uint16_t flags;         /* M4K_TOUCH_FLAG_* */
	uint32_t timestamp_ms;  /* Monotonic ms for swipe velocity & long-press */
};

void     mkrn_input_init(void);
void     mkrn_input_push(uint16_t type, uint16_t code, int32_t value, int dev_kind);
void     mkrn_input_push_key(uint16_t code, int pressed);
void     mkrn_input_push_mouse(int32_t dx, int32_t dy, int32_t dz, uint8_t buttons);
void     mkrn_input_push_touch(const struct m4k_touch_event *ev);
int      mkrn_input_read(int dev_kind, void *buf, uint32_t max_bytes);
int      mkrn_input_read_touch(struct m4k_touch_event *buf, uint32_t max_events);
uint32_t mkrn_input_pending(int dev_kind);
uint32_t mkrn_input_touch_pending(void);

#endif /* _M4KK1_INPUT_H_ */
