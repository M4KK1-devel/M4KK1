/*
 * M4KK1 4P1 - usr/src/cmd/pref_gui/pref.h
 * Description: Week 2 (12-16.jpg) 5-group System Preferences shared contract
 *              (main.c, storage.c, draw.c, input.c) with /etc/m4kk1.conf
 *              persistence and live Appearance/Wallpaper/Sound/Network hooks.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_PREF_H_
#define _M4KK1_PREF_H_

#include "guiapp.h"
#include "../lib/libcopland.h"
#include "../lib/sf_symbols.h"

/* Contract width unique per GUI app (440 x 340, resizable to 640 x 480) */
#define PF_W            440
#define PF_H            340
#define PF_TAB_W        138
#define PF_MB_ADDR      0x0404C000u
#define PF_MB_MAGIC     0x50524631u   /* "PRF1" */

#define PF_ITEMS        21
#define PF_NSTATIC      6
#define PF_NDYN_BUILTIN 3
#define PF_MAX_M4V      4
#define PF_M4KK1_CONF   "/etc/m4kk1.conf"

/* Sidebar item indices (exact 12.jpg 5-group order) */
#define PF_IT_USER      0
#define PF_IT_CONFIG    1
#define PF_IT_APPEAR    2
#define PF_IT_QCTRL     3
#define PF_IT_NOTIFY    4
#define PF_IT_SEARCH    5
#define PF_IT_REGION    6
#define PF_IT_DATETIME  7
#define PF_IT_NET       8
#define PF_IT_BT        9
#define PF_IT_PROXY     10
#define PF_IT_POWER     11
#define PF_IT_DISPLAY   12
#define PF_IT_MOUSE     13
#define PF_IT_WACOM     14
#define PF_IT_PRINTER   15
#define PF_IT_DEV       16
#define PF_IT_SSH       17
#define PF_IT_PRIVACY   18
#define PF_IT_DETAIL    19
#define PF_IT_MACHINE   20

struct pf_wall_stop {
	uint32_t top;
	uint32_t bot;
};

struct pf_nav_item {
	const char *label;
	int group; /* 0..4 */
};

/* All Week 2 persisted settings (/etc/m4kk1.conf) */
struct pf_m4k_cfg {
	/* Appearance (15.jpg) */
	int round_radius;      /* 0, 4, 8, 12 */
	int gaps_in;           /* 2, 4, 8 */
	int dynamic_opacity;   /* 0/1 */
	int blur_passes;       /* 0..4 */
	int vibrancy;          /* 0/1 */
	int blur_xray;         /* 0/1 */
	int anim_speed;        /* 0=Off, 1=Fast, 2=Normal, 3=Smooth */

	/* Detail Preference (13.jpg) */
	int scheduler;         /* 0=LNN+EEVDF, 1=CFS, 2=RT */
	int preempt;           /* 0=None, 1=Voluntary, 2=Preempt */
	int tickless_idle;     /* 0/1 */
	int huge_pages;        /* 0/1 */
	int cow_cache;         /* 0/1 */
	int yafs_compress;     /* 0=LZ4, 1=Zstd, 2=M-Compress */
	int block_size;        /* 0=4K, 1=8K, 2=16K */
	int log_level;         /* 0=INFO, 1=ERROR, 2=WARNING, 3=DEBUG, 4=VERBOSE */
	int kasan;             /* 0/1 */
	int dirty_merge;       /* 0/1 */
	int aa_engine;         /* 0=SIMD, 1=CNN, 2=Transformer */
	int aa_scale;          /* 0=None, 1=2x, 2=4x, 3=8x */
	int lazy_render;       /* 0/1 */
	int cap_audit;         /* 0/1 */
	int update_branch;     /* 0=main, 1=ahead, 2=lts */

	/* Privacy & Invisible (14.jpg) */
	int onion_routing;     /* 0=Off, 1=Tor-Circuit, 2=obfs4, 3=Shadowsocks */
	int dns_proto;         /* 0=None, 1=DoH, 2=DoT */
	int dns_leak_prot;     /* 0/1 */
	int kill_switch;       /* 0/1 */
	int mac_random;        /* 0/1 */
	int tcp_ts_obf;        /* 0/1 */
	int anti_inject;       /* 0/1 */
	int no_handle_scan;    /* 0/1 */
	int strict_wx;         /* 0/1 */
	int bypass_integrity;  /* 0/1 */
	int syscall_ratelimit; /* 0/1 */
	int ipc_eavesdrop;     /* 0/1 */
	int zero_telemetry;    /* 0/1 */
	int port_lockdown;     /* 0/1 */
	int cap_prompt;        /* 0/1 */
	int invisible_mode;    /* 0/1 */

	/* Developer & Automation (16.jpg) */
	int compiler;          /* 0=CCF, 1=Clangd(Legacy) */
	int debugger;          /* 0=MDB, 1=GDB(Legacy), 2=Valkyrie(Legacy) */
	int opt_level;         /* 0=-O0, 1=-O1, 2=-O2, 3=-O3, 4=-Of */
	int target_arch;       /* 0=x86-64, 1=x86-64-v3, 2=RISC-V 64, 3=AArch64, 4=i386 */
	int live_target;       /* 0=Ring 0, 1=Ring 3, 2=Full */
	int live_strategy;     /* 0=Adding, 1=Replace */
	int auto_daemon;       /* 0=Always On, 1=Idle, 2=Disable */
	int ssh_enabled;       /* 0/1 */
	int net_mount_enabled; /* Week 3 (5.jpg): SSH Mount Connection (Plan 9 import) */
	int net_mount_verify;  /* Week 3 (5.jpg): --verify-req root confirmation */
	int bt_enabled;        /* 0/1 */
	int proxy_mode;        /* 0=Off, 1=HTTP, 2=SOCKS5 */
	int power_prof;        /* 0=Balanced, 1=Perf, 2=Eco */
};

/* Shared globals (defined in main.c) */
extern struct ga_app app;
extern int tab;                /* 0..PF_ITEMS-1 */
extern int nav_scroll;         /* sidebar top visible item */
extern int pane_scroll;        /* right pane scroll offset (rows) */
extern int wp_theme;
extern char wp_dyn_name[48];
extern int ui_dark;
extern int mouse_speed;
extern int sound_vol;
extern int sound_mute;
extern char account_name[16];
extern char input_tmp[16];
extern uint32_t anim_tick;
extern char pf_status[64];

extern struct pf_m4k_cfg cfg;

extern char m4v_files[PF_MAX_M4V][32];
extern int m4v_count;

extern uint32_t st_total_kb;
extern uint32_t st_used_kb;
extern uint32_t st_free_kb;
extern uint32_t st_prog_kb;
extern uint32_t st_dl_kb;
extern uint32_t st_files_kb;
extern uint32_t ram_total_kb;
extern uint32_t ram_used_kb;
extern char mount_src[32];

extern uint32_t net_up;
extern uint32_t net_ip;
extern uint32_t net_mask;
extern uint32_t net_gw;

extern int rename_mode;
extern int rename_len;

extern const struct pf_nav_item nav_items[PF_ITEMS];
extern const struct pf_wall_stop pf_wall[PF_NSTATIC];
extern const char *const dyn_labels[PF_NDYN_BUILTIN];
extern const char *const dyn_keys[PF_NDYN_BUILTIN];

/* Storage, config, network, and audio helpers (storage.c) */
void pf_copy_str(char *dst, int cap, const char *src);
void pf_append(char *dst, int cap, const char *src);
void pf_fmt_size(uint32_t kb, char *out, int cap);
void pf_fmt_short_ratio(uint32_t used_kb, uint32_t tot_kb, char *out, int cap);
void pf_ip_str(uint32_t ip, char *out);
void conf_write(const char *key, const char *val);
int  conf_read(const char *key, char *out, int max);
void m4kk1_conf_defaults(void);
void m4kk1_conf_load(void);
void m4kk1_conf_save(void);
void scan_wallpapers(void);
void poll_storage(void);
void poll_network(void);
void load_all(void);
void apply_wallpaper(void);
void apply_ui_theme(void);
void play_test_chime(void);

/* Rendering (draw.c) */
void pf_render(void);

/* Input handling (input.c) */
void pf_click(int lx, int ly);
int  pf_wheel(int lx, int ly, int dz);
void pf_handle_key(int ch, int *dirty);

#endif /* _M4KK1_PREF_H_ */
