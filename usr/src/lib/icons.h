/*
 * M4KK1 4P1 - icons.h
 * Description: 32x32 ARGB icon set declarations
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef ICONS_H
#define ICONS_H

#define ICON_SIZE 32

extern uint32_t icon_folder[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_file[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_text[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_code[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_terminal[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_gear[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_launchpad[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_window[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_error[ICON_SIZE * ICON_SIZE];

/* Application silhouettes.  Before these existed, calendar / calculator /
 * disk utility / media player / system monitor all fell through to
 * icon_file, so the desktop read as five identical white sheets. */
extern uint32_t icon_cal[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_calc[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_disk[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_media[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_sysmon[ICON_SIZE * ICON_SIZE];

/* App-identity icons: the procedural replacements for the old PNG
 * assets of the same programs, so dock / launchpad / desktop / file
 * manager all show one art set. */
extern uint32_t icon_clock[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_info[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_list[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_editor[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_net[ICON_SIZE * ICON_SIZE];

/* 2026-12 manuscript system emblem & ecosystem icons */
extern uint32_t icon_m4kk1[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_turing[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_papers[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_autonomous[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_cylinder[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_stacks[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_write[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_demos[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_charts[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_notes[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_pkgmgr[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_mail[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_todo[ICON_SIZE * ICON_SIZE];

/* Week 2 common file format & drive icons (4.jpg) */
extern uint32_t icon_archive[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_markdown[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_iso[ICON_SIZE * ICON_SIZE];
extern uint32_t icon_audio[ICON_SIZE * ICON_SIZE];

void icons_init(void);

#endif /* ICONS_H */
