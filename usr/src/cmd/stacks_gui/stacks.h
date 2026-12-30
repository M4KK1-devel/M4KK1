/*
 * M4KK1 4P1 - usr/src/cmd/stacks_gui/stacks.h
 * Description: Shared contract for the modular Stacks OS & App Installer
 *              (main.c, crypto.c, install.c, draw.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_STACKS_H_
#define _M4KK1_STACKS_H_

#include "guiapp.h"
#include "../lib/libcopland.h"

/* Contract constants (must match sprach.c sp_catalog) */
#define ST_W            544
#define ST_H            390
#define ST_MB_ADDR      0x0404E000u
#define ST_MB_MAGIC     0x53544B31u   /* "STK1" */

/* Layout geometry */
#define ST_MODE_Y       GA_TITLE_H
#define ST_MODE_H       26
#define ST_BODY_Y       (ST_MODE_Y + ST_MODE_H)
#define ST_SIDE_W       146
#define ST_FOOT_H       42
#define ST_FOOT_Y       (ST_H - ST_FOOT_H)
#define ST_PANE_X       (ST_SIDE_W + 12)
#define ST_PANE_W       (ST_W - ST_PANE_X - 12)

#define ST_WIZ_STEPS    8
#define ST_MAX_LANGS    5
#define ST_MAX_LOCS     6
#define ST_MAX_KEYMAPS  5
#define ST_MAX_MIRRORS  4
#define ST_MAX_PKGS     8
#define ST_MAX_QUEUE    8
#define ST_MAX_DONE     12

struct st_buf {
	char *data;
	int len;
	int cap;
};

struct st_lang_def {
	const char *label;
	const char *code;
};

struct st_loc_def {
	const char *region;
	const char *tz_id;
	const char *offset;
	int map_x;
	int map_y;
};

struct st_kbd_def {
	const char *label;
	const char *code;
	const char *row1;
};

struct st_prepkg {
	const char *name;
	const char *pkg_id;
	int selected;
};

struct st_qitem {
	char name[24];
	int size_mb;
};

/* Shared globals (defined in main.c) */
extern struct ga_app app;
extern const char *wiz_step_names[ST_WIZ_STEPS];
extern const struct st_lang_def st_langs[ST_MAX_LANGS];
extern const struct st_loc_def st_locs[ST_MAX_LOCS];
extern const struct st_kbd_def st_keymaps[ST_MAX_KEYMAPS];
extern const char *st_mirrors[ST_MAX_MIRRORS];
extern struct st_prepkg st_prep[ST_MAX_PKGS];

extern char cur_app_name[24];
extern int cur_app_size_mb;
extern int cur_app_pct;
extern int cur_app_active;
extern int queue_running;
extern struct st_qitem sched_q[ST_MAX_QUEUE];
extern int sched_n;
extern int sched_scroll;
extern struct st_qitem done_q[ST_MAX_DONE];
extern int done_n;
extern int done_scroll;
extern int completed_total;
extern char queue_status[64];

extern int mode_tab;
extern int wiz_step;
extern int sel_lang;
extern int sel_loc;
extern int sel_kbd;
extern char kbd_test[32];

extern struct mount_entry mounts[MOUNT_MAX];
extern int n_mounts;
extern struct statfs root_stat;
extern int have_statfs;
extern int part_mode;
extern int encrypt_on;
extern char crypt_key[32];
extern int crypt_focus;

extern uint32_t net_up, net_ip, net_mask, net_gw;
extern int sel_mirror;
extern char hostname_str[28];
extern int host_focus;

extern char usr_name[28];
extern char usr_gecos[32];
extern char usr_pass[34];
extern char usr_conf[34];
extern int usr_admin;
extern int usr_focus;
extern int usr_saved;
extern char usr_msg[64];
extern int usr_msg_err;

extern int install_pct;
extern int install_done;
extern int already_installed;
extern char install_log[64];
extern int verified_cfg;
extern int verified_pwd;

/* crypto.c: string buffer, VFS helpers, SHA-256 & passwd.db persistence */
void sb_init(struct st_buf *b, char *mem, int cap);
void sb_putc(struct st_buf *b, char c);
void sb_puts(struct st_buf *b, const char *s);
void sb_put_u32(struct st_buf *b, uint32_t v);
void sb_put_ip(struct st_buf *b, uint32_t ip);
int  st_write_file(const char *path, const char *data, int len);
int  st_file_exists(const char *path);
void st_ensure_dir(const char *path);
void st_make_salted_hash(const char *password, char *out);
void st_gen_random_pw(char *out, int len);
int  persist_user_account(const char *uname, const char *gecos,
                          const char *pw, int is_admin);
int  validate_and_save_user(int allow_autogen);

/* install.c: storage/net probes, real YAFS OS install & App Queue */
void probe_storage(void);
void probe_network(void);
void init_app_queue(void);
void append_pkgmgr_db(const char *pkg_name, const char *src);
void install_stage(int pct, const char *msg);
void run_real_install(void);
void queue_finish_current(void);
void queue_run_prog(void);
void queue_add_extra(void);

/* draw.c: wizard & app-queue rendering */
void render(void);

#endif /* _M4KK1_STACKS_H_ */
