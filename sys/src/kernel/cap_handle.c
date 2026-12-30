/*
 * M4KK1 4P1 - cap_handle.c
 * Description: Week 3 (1.jpg, 2.jpg) absolute capability handle manager and
 *              per-process /lib .4df driver/library namespace.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <cap_handle.h>
#include <string.h>

static struct m4k_cap_handle g_handles[M4K_HANDLE_MAX];
static struct m4k_libns_binding g_libns[M4K_LIBNS_MAX];
static uint32_t g_next_handle_id = 0x1000u;

/**
 * Initialize capability handle table and per-process /lib .4df namespace.
 */
void mkrn_cap_handle_init(void)
{
	mkrn_memset(g_handles, 0, sizeof(g_handles));
	mkrn_memset(g_libns, 0, sizeof(g_libns));
	g_next_handle_id = 0x1000u;

	/* Seed baseline global .4df driver bindings (pid 0 = default view) */
	mkrn_libns_bind(0u, "Camera.4df", "/lib/drivers/Camera.4df");
	mkrn_libns_bind(0u, "Note.4df", "/lib/schemas/Note.4df");
	mkrn_libns_bind(0u, "NetMount.4df", "/lib/drivers/NetMount.4df");
}

/**
 * Grant a new capability handle owned by owner_pid for target with rights.
 * Returns handle_id (>0) on success, -1 if table full or invalid args.
 */
int mkrn_handle_grant(uint32_t owner_pid, uint32_t rights, const char *target)
{
	if (!target || rights == M4K_CAP_NONE)
		return -1;
	for (int i = 0; i < M4K_HANDLE_MAX; i++) {
		if (!g_handles[i].active) {
			g_handles[i].active = 1;
			g_handles[i].handle_id = ++g_next_handle_id;
			g_handles[i].owner_pid = owner_pid;
			g_handles[i].rights = rights;
			g_handles[i].rev = 1u;
			mkrn_strncpy(g_handles[i].target, target,
				     sizeof(g_handles[i].target) - 1);
			g_handles[i].target[sizeof(g_handles[i].target) - 1] = '\0';
			return (int)g_handles[i].handle_id;
		}
	}
	return -1;
}

/**
 * Verify that caller_pid holds req_right on handle_id (absolute ownership).
 * Returns 0 on allow, -1 on deny.
 */
int mkrn_handle_check(uint32_t handle_id, uint32_t caller_pid, uint32_t req_right)
{
	for (int i = 0; i < M4K_HANDLE_MAX; i++) {
		if (g_handles[i].active && g_handles[i].handle_id == handle_id) {
			if (g_handles[i].owner_pid != caller_pid && caller_pid != 0u)
				return -1;
			if ((g_handles[i].rights & req_right) != req_right)
				return -1;
			return 0;
		}
	}
	return -1;
}

/**
 * Revoke handle_id (only owner_pid or kernel/root pid 0 may revoke).
 * Returns 0 on success, -1 on failure.
 */
int mkrn_handle_revoke(uint32_t handle_id, uint32_t caller_pid)
{
	for (int i = 0; i < M4K_HANDLE_MAX; i++) {
		if (g_handles[i].active && g_handles[i].handle_id == handle_id) {
			if (g_handles[i].owner_pid != caller_pid && caller_pid != 0u)
				return -1;
			g_handles[i].active = 0;
			g_handles[i].rights = M4K_CAP_NONE;
			return 0;
		}
	}
	return -1;
}

/**
 * Bind a .4df driver/library under /lib for a specific pid (or pid=0 default).
 * Different processes may see different .4df targets under /lib (week3/2.jpg).
 */
int mkrn_libns_bind(uint32_t pid, const char *name_4df, const char *target_path)
{
	if (!name_4df || !target_path)
		return -1;
	/* Update existing binding for (pid, name_4df) in place */
	for (int i = 0; i < M4K_LIBNS_MAX; i++) {
		if (g_libns[i].active && g_libns[i].pid == pid &&
		    strcmp(g_libns[i].name_4df, name_4df) == 0) {
			mkrn_strncpy(g_libns[i].path, target_path,
				     sizeof(g_libns[i].path) - 1);
			g_libns[i].path[sizeof(g_libns[i].path) - 1] = '\0';
			g_libns[i].generation++;
			return 0;
		}
	}
	for (int i = 0; i < M4K_LIBNS_MAX; i++) {
		if (!g_libns[i].active) {
			g_libns[i].active = 1;
			g_libns[i].pid = pid;
			g_libns[i].generation = 1u;
			mkrn_strncpy(g_libns[i].name_4df, name_4df,
				     sizeof(g_libns[i].name_4df) - 1);
			g_libns[i].name_4df[sizeof(g_libns[i].name_4df) - 1] = '\0';
			mkrn_strncpy(g_libns[i].path, target_path,
				     sizeof(g_libns[i].path) - 1);
			g_libns[i].path[sizeof(g_libns[i].path) - 1] = '\0';
			return 0;
		}
	}
	return -1;
}

/**
 * Resolve a .4df driver/library for pid: checks per-process binding first,
 * then falls back to global pid=0 binding.
 */
int mkrn_libns_resolve(uint32_t pid, const char *name_4df, char *out_path, int cap)
{
	if (!name_4df || !out_path || cap < 2)
		return -1;
	for (int pass = 0; pass < 2; pass++) {
		uint32_t want = (pass == 0) ? pid : 0u;
		for (int i = 0; i < M4K_LIBNS_MAX; i++) {
			if (g_libns[i].active && g_libns[i].pid == want &&
			    strcmp(g_libns[i].name_4df, name_4df) == 0) {
				mkrn_strncpy(out_path, g_libns[i].path, (size_t)(cap - 1));
				out_path[cap - 1] = '\0';
				return (int)g_libns[i].generation;
			}
		}
		if (pid == 0u)
			break;
	}
	return -1;
}

/**
 * Hot-reload all active bindings for name_4df without rebooting the kernel.
 * Returns number of reloaded bindings.
 */
int mkrn_libns_reload(const char *name_4df)
{
	if (!name_4df)
		return -1;
	int reloaded = 0;
	for (int i = 0; i < M4K_LIBNS_MAX; i++) {
		if (g_libns[i].active && strcmp(g_libns[i].name_4df, name_4df) == 0) {
			g_libns[i].generation++;
			reloaded++;
		}
	}
	return reloaded;
}

static void cap_append_str(char *dst, int cap, int *pos, const char *s)
{
	while (*s && *pos < cap - 1)
		dst[(*pos)++] = *s++;
	dst[*pos] = '\0';
}

static void cap_append_u32(char *dst, int cap, int *pos, uint32_t v)
{
	char tmp[16];
	int n = 0;
	if (v == 0) {
		tmp[n++] = '0';
	} else {
		while (v > 0 && n < 15) {
			tmp[n++] = (char)('0' + (v % 10u));
			v /= 10u;
		}
	}
	while (n > 0 && *pos < cap - 1)
		dst[(*pos)++] = tmp[--n];
	dst[*pos] = '\0';
}

/**
 * Format active capability handles and /lib .4df bindings for /proc/handles.
 */
int mkrn_handle_format_proc(char *out, int cap)
{
	if (!out || cap < 32)
		return 0;
	int pos = 0;
	cap_append_str(out, cap, &pos, "# M4KK1 Absolute Capability Handles & /lib .4df Namespace\n");
	for (int i = 0; i < M4K_HANDLE_MAX; i++) {
		if (!g_handles[i].active)
			continue;
		cap_append_str(out, cap, &pos, "HANDLE id=");
		cap_append_u32(out, cap, &pos, g_handles[i].handle_id);
		cap_append_str(out, cap, &pos, " pid=");
		cap_append_u32(out, cap, &pos, g_handles[i].owner_pid);
		cap_append_str(out, cap, &pos, " rights=");
		cap_append_u32(out, cap, &pos, g_handles[i].rights);
		cap_append_str(out, cap, &pos, " target=");
		cap_append_str(out, cap, &pos, g_handles[i].target);
		cap_append_str(out, cap, &pos, "\n");
	}
	for (int i = 0; i < M4K_LIBNS_MAX; i++) {
		if (!g_libns[i].active)
			continue;
		cap_append_str(out, cap, &pos, "LIBNS pid=");
		cap_append_u32(out, cap, &pos, g_libns[i].pid);
		cap_append_str(out, cap, &pos, " gen=");
		cap_append_u32(out, cap, &pos, g_libns[i].generation);
		cap_append_str(out, cap, &pos, " name=");
		cap_append_str(out, cap, &pos, g_libns[i].name_4df);
		cap_append_str(out, cap, &pos, " -> ");
		cap_append_str(out, cap, &pos, g_libns[i].path);
		cap_append_str(out, cap, &pos, "\n");
	}
	return pos;
}
