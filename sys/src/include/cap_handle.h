/*
 * M4KK1 4P1 - cap_handle.h
 * Description: Week 3 (1.jpg, 2.jpg) absolute capability handle manager and
 *              per-process /lib .4df driver/library namespace.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_CAP_HANDLE_H_
#define _M4KK1_CAP_HANDLE_H_

#include <stdint.h>

#define M4K_CAP_NONE         0x0000u
#define M4K_CAP_DEVICE       0x0001u
#define M4K_CAP_DRIVER_4DF   0x0002u
#define M4K_CAP_PROC_PATCH   0x0004u /* Live process insert/patch */
#define M4K_CAP_WIDGET_SPLIT 0x0008u /* Process widget/control split */
#define M4K_CAP_NET_MOUNT    0x0010u /* Plan 9 import-style --net-mount */
#define M4K_CAP_ALL          0x001Fu

#define M4K_HANDLE_MAX       64
#define M4K_LIBNS_MAX        32

struct m4k_cap_handle {
	uint32_t handle_id;
	uint32_t owner_pid;
	uint32_t rights;
	uint32_t rev;
	int      active;
	char     target[48];
};

struct m4k_libns_binding {
	uint32_t pid;          /* 0 = global default; >0 = per-process /lib view */
	uint32_t generation;   /* incremented on hot-reload without reboot */
	int      active;
	char     name_4df[32]; /* e.g. "Camera.4df" */
	char     path[64];     /* backing .4df or .4sh resolved target */
};

void mkrn_cap_handle_init(void);

/* Absolute handle lifecycle */
int  mkrn_handle_grant(uint32_t owner_pid, uint32_t rights, const char *target);
int  mkrn_handle_check(uint32_t handle_id, uint32_t caller_pid, uint32_t req_right);
int  mkrn_handle_revoke(uint32_t handle_id, uint32_t caller_pid);
int  mkrn_handle_format_proc(char *out, int cap);

/* Per-process /lib .4df driver namespace (no-reboot reload) */
int  mkrn_libns_bind(uint32_t pid, const char *name_4df, const char *target_path);
int  mkrn_libns_resolve(uint32_t pid, const char *name_4df, char *out_path, int cap);
int  mkrn_libns_reload(const char *name_4df);

#endif /* _M4KK1_CAP_HANDLE_H_ */
