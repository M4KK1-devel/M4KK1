/*
 * M4KK1 4P1 - usr/src/cmd/office_gui/office.h
 * Description: Shared contract for the modular 4-mode Tier III Office Suite
 *              (Write, Demos, Charts, Notes).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_OFFICE_H_
#define _M4KK1_OFFICE_H_

#include "guiapp.h"
#include "../lib/libcopland.h"

#define OFF_W          580
#define OFF_H          400
#define OFF_MB_ADDR    0x04055000u
#define OFF_MB_MAGIC   0x4F464631u   /* "OFF1" */

#define MODE_WRITE     0
#define MODE_DEMOS     1
#define MODE_CHARTS    2
#define MODE_NOTES     3

extern struct ga_app off_app;
extern int off_cur_mode;
extern char off_status_msg[64];

void off_set_status(const char *s);
void off_draw_str2_clip(int x, int y, const char *s, int max_chars, uint32_t c);

/* Write module (write.c) */
void wr_init_default(void);
int  wr_load(void);
void wr_save(void);
void wr_render(void);
void wr_click(int lx, int ly);
void wr_key(int ch);

/* Demos module (demos.c) */
extern int dm_present;
void dm_init_default(void);
void dm_render(void);
int  dm_click(int lx, int ly);
int  dm_key(int ch);

/* Charts module (charts.c) */
extern int ch_editing;
void ch_init_default(void);
void ch_save_csv(void);
void ch_render(void);
void ch_click(int lx, int ly);
int  ch_key(int ch);

/* Notes module (notes.c) */
void nt_load_all(void);
void nt_save_cur(void);
void nt_render(void);
void nt_click(int lx, int ly);
void nt_key(int ch);

#endif /* _M4KK1_OFFICE_H_ */
