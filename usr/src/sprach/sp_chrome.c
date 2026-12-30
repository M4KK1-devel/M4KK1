/*
 * M4KK1 4P1 - usr/src/sprach/sp_chrome.c
 * Description: Sprach window manager module (sp_chrome.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"

/* ── Application catalog ──
 *
 * See struct sprach_appdef in sprach.h.  Widths are the surface width
 * each client requests on creation and MUST stay unique: that is how
 * a newly appeared surface is identified.  When a client is resized
 * (maximised) the width stops matching, which is why the app id is
 * bound to the slot once, at discovery, and kept until the slot dies
 * (ga_slot_app[] below).
 *
 * Terminal is listed with w=TERM_WIN_W but addr=0: it has its own
 * mailbox protocol (term_mailbox) and its own chrome path, so the WM
 * only uses its entry for the dock/title. */
const struct sprach_appdef sp_catalog[] = {
    /* name          path                width  addr        magic        icon          docked */
    { "Terminal",   "/bin/terminal",      680, 0,          0,           SP_ICON_TERM,   1 },
    { "Files",      "/bin/fm",            560, 0,          0,           SP_ICON_FOLDER, 1 },
    { "Vioxide",    "/bin/altr",          640, 0x04041000u, 0x414C5431u, SP_ICON_DOC,    1 },
    { "Settings",   "/bin/pref",          440, 0x0404C000u, 0x50524631u, SP_ICON_GEAR,   1 },
    { "Monitor",    "/bin/sysmon",        460, 0x04048000u, 0x53594D31u, SP_ICON_CHART,  1 },
    { "Calculator", "/bin/calcg",         416, 0x04042000u, 0x43414C31u, SP_ICON_CALC,   1 },
    { "Logs",       "/bin/logview",       420, 0x04044000u, 0x4C475631u, SP_ICON_LIST,   1 },
    { "Clock",      "/bin/clock",         268, 0x04043000u, 0x434C4B31u, SP_ICON_CLOCK,  0 },
    { "System Info","/bin/info",          380, 0x04045000u, 0x494E4631u, SP_ICON_INFO,   0 },
    { "Calendar",   "/bin/cal",           360, 0x0404A000u, 0x434C3200u, SP_ICON_CALC,   0 },
    { "Disk",       "/bin/disk",          424, 0x0404B000u, 0x44534B31u, SP_ICON_CHART,  0 },
    { "Player",     "/bin/mpl4yer",       430, 0x04049000u, 0x4D503100u, SP_ICON_LIST,   0 },
    { "Backup",     "/bin/backup",        400, 0x04047000u, 0x424B5031u, SP_ICON_DOC,    0 },
    { "Mission",    "/bin/automission",   340, 0x04046000u, 0x414D5331u, SP_ICON_DOC,    0 },
    { "UI Kit",     "/bin/uikit_demo",    428, 0x0404D000u, 0x554B4954u, SP_ICON_DOC,    0 },
    /* 2026-12 Manuscript Tier I / II / III / IV ecosystem apps */
    { "Stacks",     "/bin/stacks",        544, 0x0404E000u, 0x53544B31u, SP_ICON_GEAR,   0 },
    { "Autonomous", "/bin/autonomous",    484, 0x0404F000u, 0x41555431u, SP_ICON_GEAR,   0 },
    { "Saves",      "/bin/saves",         512, 0x04050000u, 0x53415631u, SP_ICON_DOC,    0 },
    { "Todo",       "/bin/todog",         392, 0x04051000u, 0x544F4431u, SP_ICON_LIST,   0 },
    { "PkgMgr",     "/bin/pkgmgr_gui",    520, 0x04052000u, 0x504B4731u, SP_ICON_GEAR,   0 },
    { "Mail",       "/bin/mail",          504, 0x04053000u, 0x4D414931u, SP_ICON_DOC,    0 },
    { "Extras",     "/bin/extras",        492, 0x04054000u, 0x45585431u, SP_ICON_DOC,    0 },
    { "Office",     "/bin/office",        580, 0x04055000u, 0x4F464631u, SP_ICON_DOC,    0 },
    { "Turing",     "/bin/turing",        600, 0x04056000u, 0x54555231u, SP_ICON_INFO,   0 },
    /* Week 2 Manuscript new apps (1.jpg / 11.jpg) */
    { "QEMU-Forked","/bin/qemu_gui",      612, 0x04058000u, 0x51454D31u, SP_ICON_GEAR,   0 },
    { "Init",       "/bin/init_guide",    476, 0x04059000u, 0x494E4931u, SP_ICON_INFO,   0 },
    { "Wiretrap",   "/bin/wiretrap_gui",  532, 0x0405A000u, 0x57545231u, SP_ICON_CHART,  0 },
    { "Bench",      "/bin/bench_gui",     468, 0x0405B000u, 0x424E4331u, SP_ICON_CHART,  0 },
    { "M2 Studio",  "/bin/m2_suite_gui",  592, 0x0405C000u, 0x4D325331u, SP_ICON_DOC,    0 },
    { "Diff",       "/bin/diff_gui",      524, 0x0405D000u, 0x44494631u, SP_ICON_DOC,    0 },
};
const int sp_catalog_n =
    (int)(sizeof(sp_catalog) / sizeof(sp_catalog[0]));

/* Sticky slot → catalog binding.
 *
 * Dispatch used to re-match on the surface WIDTH every keystroke, so a
 * window that was maximised (or otherwise resized) stopped receiving
 * keyboard input entirely, and the failure was silent.  Bind once at
 * discovery, keep until the slot is freed. */
int16_t ga_slot_app[COPLAND_MAX_SURFACES];
int ga_bind_ready;

void sprach_ga_bind_reset(void)
{
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        ga_slot_app[i] = -1;
    ga_bind_ready = 1;
}

void sprach_ga_bind_slot(int slot, int w)
{
    if (!ga_bind_ready)
        sprach_ga_bind_reset();
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return;
    if (ga_slot_app[slot] >= 0)
        return;
    for (int i = 0; i < sp_catalog_n; i++)
        if (sp_catalog[i].w == w) {
            ga_slot_app[slot] = (int16_t)i;
            return;
        }
}

/* Width lookup used only before the registry has seen a surface
 * (first keypress racing the adoption pass). */
int sprach_app_for_width(int w)
{
    for (int i = 0; i < sp_catalog_n; i++)
        if (sp_catalog[i].w == w)
            return i;
    return -1;
}

/* Boot-time sanity: duplicate widths would make discovery
 * ambiguous.  Prints the offenders instead of failing the boot. */
void sprach_app_catalog_check(void)
{
    for (int i = 0; i < sp_catalog_n; i++)
        for (int j = i + 1; j < sp_catalog_n; j++)
            if (sp_catalog[i].w == sp_catalog[j].w) {
                ser_puts("[SPRACH] WARN duplicate app width ");
                print_u32((uint32_t)sp_catalog[i].w);
                ser_puts(" (");
                ser_puts(sp_catalog[i].name);
                ser_puts("/");
                ser_puts(sp_catalog[j].name);
                ser_puts(")\n");
            }
}

/* ── Pointer delivery to guiapp clients ──
 *
 * One shared cell (see ga_mouse() in guiapp.h): the focused client
 * polls it and sees the newest press/release.  Window-local
 * coordinates, so a client never needs to know where it sits. */
#define GA_MOUSE_ADDR 0x04030000u
struct sprach_ga_mouse {
    volatile uint32_t seq;        /* +0x00 */
    volatile int32_t  x, y;       /* +0x04, +0x08 */
    volatile uint32_t buttons;    /* +0x0C */
    volatile int32_t  dz;         /* +0x10 */
    volatile uint32_t wheel_seq;  /* +0x14 */
    volatile int32_t  wheel_acc;  /* +0x18 */
    volatile uint32_t target_buf; /* +0x1C */
};

void sprach_ga_mouse_post(int lx, int ly, uint32_t buttons)
{
    volatile struct sprach_ga_mouse *m =
        (volatile struct sprach_ga_mouse *)GA_MOUSE_ADDR;
    m->x = lx;
    m->y = ly;
    m->buttons = buttons;
    m->seq++;
}

void sprach_ga_wheel_post(int lx, int ly, int dz, uint32_t target_buf)
{
    volatile struct sprach_ga_mouse *m =
        (volatile struct sprach_ga_mouse *)GA_MOUSE_ADDR;
    if (dz == 0)
        return;
    m->x = lx;
    m->y = ly;
    m->dz = dz;
    if (m->target_buf != target_buf) {
        m->target_buf = target_buf;
        m->wheel_acc = dz;
    } else {
        m->wheel_acc += dz;
    }
    m->wheel_seq++;
}

int sprach_wait_slot(struct sprach_ctx *ctx, int before)
{
    int guard = 0;
    for (;;) {
        m4k_yield(); /* Waiting for Copland must not drain input. */
        if (++guard > 200000)
            return -1;
        int after = 0;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (ctx->shm->surfaces[i].in_use)
                after++;
        if (after > before)
            return 0;
    }
}

/* ── Window creation ── */

int sprach_create_window(struct sprach_ctx *ctx, int idx, int x, int y,
                         uint32_t title, uint32_t body)
{
	/* Stacking sessions need no private demo surfaces. Reserve the
	 * normal and resize buffers together before publishing a window. */
	if (idx < 0 || idx >= SPRACH_WINDOW_COUNT)
		return -1;
	if (!sprach_bufs[idx])
		sprach_bufs[idx] = m4k_surface_pixels(SPRACH_WIN_W, SPRACH_WIN_H);
	if (!maximize_bufs[idx])
		maximize_bufs[idx] = m4k_surface_pixels(SCREEN_W, SCREEN_H);
	if (!sprach_bufs[idx] || !maximize_bufs[idx]) {
		ser_puts("[SPRACH] window surface allocation failed\n");
		return -1;
	}
    struct sprach_window *w = &ctx->wins[idx];

    w->slot = -1;
    w->x = x;
    w->y = y;
    w->w = SPRACH_WIN_W;
    w->h = SPRACH_WIN_H;
    w->normal_x = x;
    w->normal_y = y;
    w->normal_w = SPRACH_WIN_W;
    w->normal_h = SPRACH_WIN_H;
    w->title = title;
    w->body = body;
    w->buf = sprach_bufs[idx];
    w->hidden = 0;
    w->maximized = 0;
    w->btn_clicked = 0;
    w->click_tick = 0;
    w->desktop = ctx->desktop_idx;

    /* Short title shown in the taskbar button */
    static const char *win_titles[SPRACH_WINDOW_COUNT] = {
        "Win 1", "Win 2", "Win 3"
    };
    w->title_str = (idx >= 0 && idx < SPRACH_WINDOW_COUNT)
                       ? win_titles[idx] : "Window";

    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;

    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         x, y, w->w, w->h, (int32_t)body,
                         COPLAND_SURF_VISIBLE) != 0)
        return -1;

    if (sprach_wait_slot(ctx, before) != 0)
        return -1;

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            w->slot = i;
            ctx->shm->surfaces[i].buffer_ptr = (uint32_t)(uintptr_t)w->buf;
            ctx->shm->dirty = 1;
            return 0;
        }
    }
    return -1;
}

/* ── Window painting (into pixel buffer, NOT to framebuffer) ── */

static void sp_draw_circle(struct sprach_window *w, int cx, int cy,
                            int r, uint32_t c)
{
#ifdef USE_ZIG_DRAW
    zsp_draw_circle(w->buf, w->w, w->h, cx, cy, r, c);
#else
    /* Per-row span fill: the old loop pushed every pixel through
     * sp_buf_px's bounds check (r^2 calls for one button).  Here
     * each scanline costs one clip check plus one contiguous fill;
     * the half-width is derived by walking dx while dx^2 fits the
     * remaining radius (buttons are small — this stays cheaper
     * than linking a sqrt). */
    for (int dy = -r; dy <= r; dy++) {
        int yy = cy + dy;
        if (yy < 0 || yy >= w->h)
            continue;
        int rem = r * r - dy * dy;
        int dx = 0;
        while ((dx + 1) * (dx + 1) <= rem)
            dx++;
        int x0 = cx - dx;
        int x1 = cx + dx + 1;
        if (x0 < 0)
            x0 = 0;
        if (x1 > w->w)
            x1 = w->w;
        if (x0 < x1)
            musr_fill32(w->buf + (size_t)yy * w->w + x0,
                        (size_t)(x1 - x0), c);
    }
#endif
}

void sprach_paint_window(struct sprach_ctx *ctx, struct sprach_window *w){
    int is_max = w->maximized;
    int cw = is_max ? SCREEN_W : w->w;
    int ch = is_max ? WORK_AREA_H : w->h;
    int one_frame = (ctx->tick - w->click_tick <= 1) ? 1 : 0;
    int pw, bx, by, r, i;

    /* Body: macOS window white. */
    sp_buf_fill(w, MAC_WIN_BG);

    /* Title bar: Week 2 minimal frosted bar + monochrome three-dot controls (o o o) */
    (void)r;
    ua_aqua_titlebar(w->buf, w->w, w->h, 0, 0, cw, SPRACH_TITLE_H);
    for (i = 0; i < 3; i++) {
        int cx = MAC_TL_X0 + i * MAC_TL_GAP;
        uint32_t fill = (one_frame && w->btn_clicked == i + 1)
                        ? 0x00606670u : UA_WINDOW_BG;
        sp_disc(w->buf, w->w, w->h, cx, MAC_TL_Y, MAC_TL_R, fill, UA_LABEL2);
    }

    /* Progress bar (tick-driven) */
    pw = (int)((ctx->tick * 3) % (uint32_t)(cw - 24));
    sp_buf_rect(w, 12, ch - 20, pw, 8, MAC_ACCENT);

    /* Bouncing dot */
    bx = (int)((ctx->tick * 5 + (uint32_t)(w->slot + 1) * 37)
               % (uint32_t)(cw - 24)) + 12;
    by = (int)((ctx->tick * 7 + (uint32_t)(w->slot + 1) * 53)
               % (uint32_t)(ch - 44)) + SPRACH_TITLE_H + 8;
    sp_buf_rect(w, bx, by, 6, 6, MAC_DOT);

    /* Rounded outer edge — honors Appearance (/etc/m4kk1.conf) hot-link + glass sheen. */
    {
        int is_act = (ctx->active >= 0 && ctx->active < SPRACH_WINDOW_COUNT &&
                      &ctx->wins[ctx->active] == w);
        int wrad = (ctx->ap_radius >= 0 && ctx->ap_radius <= 16)
                       ? ctx->ap_radius : MAC_RADIUS;
        uint32_t edge = is_act ? ctx->ap_active_border : ctx->ap_inactive_border;
        if (!edge)
            edge = MAC_WIN_EDGE;
        if (cw > wrad * 2 + 2)
            ua_span(w->buf, w->w, w->h, wrad, 1, cw - wrad * 2,
                    0x00FFFFFFu, ua_theme_id() ? 32 : 165);
        mac_stroke_round(w->buf, w->w, w->h, 0, 0, cw, ch, wrad, edge);
    }

    if (one_frame)
        w->btn_clicked = 0;
}

/* ── Layout commit: push MOVE commands for all surfaces ── */

void sprach_commit_layout(struct sprach_ctx *ctx)
{
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        struct sprach_window *w = &ctx->wins[i];
        if (w->slot < 0 || w->hidden)
            continue;
        if (sprach_anim_active(ctx, i))
            continue;   /* gliding: anim_tick owns the position */
        copland_cmd_push(ctx->shm, COPLAND_CMD_MOVE_SURFACE,
                         w->slot, w->x, w->y, 0, 0, 0);
    }
    /* Taskbar: always at bottom */
    if (ctx->taskbar_slot >= 0)
        copland_cmd_push(ctx->shm, COPLAND_CMD_MOVE_SURFACE,
                         ctx->taskbar_slot, 0, SCREEN_H - TASKBAR_H, 0, 0, 0);
    /* Menubar: always at top */
    if (ctx->menubar_slot >= 0)
        copland_cmd_push(ctx->shm, COPLAND_CMD_MOVE_SURFACE,
                         ctx->menubar_slot, 0, 0, 0, 0, 0);
}

/* ── Taskbar (bottom) ── */

/* ── New-protocol WM bootstrap (phase 3) ──
 *
 * Connects through the connection table, wins the WM identity by
 * binding copland_compositor first, then creates the chrome
 * surfaces (menubar + taskbar) with buffers covering the existing
 * static pixel buffers.  On failure the caller falls back to the
 * legacy shm surfaces (graceful degradation, not a boot failure). */
int sprach_proto_connect(void)
{
    uint32_t eo, ep, ea;
    uint32_t id_reg;

    /* The connection is published in the shared window (it used to be
     * a static in BSS, unreadable from Copland's address space under
     * passby).  NULL means the table is missing or full ("new
     * protocol unavailable, legacy surfaces"). */
    sp_conn = cp_client_connect((uint32_t)m4k_getpid());
    if (!sp_conn)
        return -1;
    cp_objmap_init(&sp_map);

    /* registry */
    id_reg = cp_objmap_new_id(&sp_map);
    sp_req(CP_ID_DISPLAY, CP_DISPLAY_GET_REGISTRY);
    cp_put_u32(&sp_mb, id_reg);
    sp_send(CP_ID_DISPLAY, CP_DISPLAY_GET_REGISTRY);
    if (!sp_wait_evt(id_reg, CP_REGISTRY_GLOBAL, 4000))
        return -1;
    while (sp_evt_pop(&eo, &ep, &ea) > 0)
        ;   /* drain remaining globals */

    /* bind compositor FIRST: claims the WM privilege (spec §15) */
    sp_id_comp = cp_objmap_new_id(&sp_map);
    sp_req(2, CP_REGISTRY_BIND);
    cp_put_u32(&sp_mb, CP_IF_COMPOSITOR);
    cp_put_u32(&sp_mb, sp_id_comp);
    sp_send(2, CP_REGISTRY_BIND);

    /* bind shm + wait for the format event */
    sp_id_shm = cp_objmap_new_id(&sp_map);
    sp_req(2, CP_REGISTRY_BIND);
    cp_put_u32(&sp_mb, CP_IF_SHM);
    cp_put_u32(&sp_mb, sp_id_shm);
    sp_send(2, CP_REGISTRY_BIND);
    if (!sp_wait_evt(sp_id_shm, CP_SHM_FORMAT, 4000))
        return -1;
    while (sp_evt_pop(&eo, &ep, &ea) > 0)
        ;

    return 0;
}

/* Create one chrome surface on the new protocol:
 * pool + buffer + surface + set_position + attach + damage + commit.
 * buf points at the caller's static pixel store (must stay alive).
 * Returns 0 on success; the surface id lands in *surf_out. */
int sprach_proto_chrome(uint32_t *surf_out, uint32_t *buf_out,
                               uint32_t buf_addr, int32_t sx, int32_t sy,
                               int32_t w, int32_t h)
{
    /* The pool is created once and resized per chrome surface to
     * cover [0, accumulated size); buffers address it by offset.
     * v1 keeps it simple: one pool spanning both chrome buffers,
     * created with the final size on the first call. */
    static uint32_t pool_created;
    uint32_t id_surf, id_buf;

    if (!pool_created) {
        /* Pool covers both chrome pixel stores: taskbar_buf then
         * menubar_buf.  Both are carved out of one surface-arena
         * slot (see sprach_alloc_surfaces), so the span is
         * contiguous.  Size = distance from taskbar_buf start to
         * menubar_buf end. */
        uint32_t base = (uint32_t)(uintptr_t)taskbar_buf;
        uint32_t end = (uint32_t)(uintptr_t)menubar_buf
                     + SCREEN_W * MENUBAR_H * 4;
#ifdef SPRACH_POOL_DEBUG
        ser_puts("[SPRACH] pool base=0x");
        print_u32(base);
        ser_puts(" end=0x");
        print_u32(end);
        ser_puts("\n");
#endif
        sp_id_pool = cp_objmap_new_id(&sp_map);
        sp_req(sp_id_shm, CP_SHM_CREATE_POOL);
        cp_put_u32(&sp_mb, sp_id_pool);
        cp_put_u32(&sp_mb, base);
        cp_put_i32(&sp_mb, (int32_t)(end - base));
        sp_send(sp_id_shm, CP_SHM_CREATE_POOL);
        pool_created = 1;
    }

    id_buf = cp_objmap_new_id(&sp_map);
    sp_req(sp_id_pool, CP_POOL_CREATE_BUFFER);
    cp_put_u32(&sp_mb, id_buf);
    cp_put_i32(&sp_mb, buf_addr - (uint32_t)(uintptr_t)taskbar_buf);
    cp_put_i32(&sp_mb, w);
    cp_put_i32(&sp_mb, h);
    cp_put_i32(&sp_mb, w * 4);
    cp_put_i32(&sp_mb, 0);   /* xrgb8888 */
    sp_send(sp_id_pool, CP_POOL_CREATE_BUFFER);
    *buf_out = id_buf;

    id_surf = cp_objmap_new_id(&sp_map);
    sp_req(sp_id_comp, CP_COMPOSITOR_CREATE_SURFACE);
    cp_put_u32(&sp_mb, id_surf);
    sp_send(sp_id_comp, CP_COMPOSITOR_CREATE_SURFACE);

    /* WM privilege: place the surface before first commit */
    sp_req(id_surf, CP_SURFACE_SET_POSITION);
    cp_put_i32(&sp_mb, sx);
    cp_put_i32(&sp_mb, sy);
    sp_send(id_surf, CP_SURFACE_SET_POSITION);

    sp_req(id_surf, CP_SURFACE_ATTACH);
    cp_put_u32(&sp_mb, id_buf);
    sp_send(id_surf, CP_SURFACE_ATTACH);

    sp_req(id_surf, CP_SURFACE_DAMAGE);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, w);
    cp_put_i32(&sp_mb, h);
    sp_send(id_surf, CP_SURFACE_DAMAGE);

    sp_req(id_surf, CP_SURFACE_COMMIT);
    sp_send(id_surf, CP_SURFACE_COMMIT);
    *surf_out = id_surf;
    return 0;
}

/* Push one full-surface damage+commit for a chrome surface. */
void sprach_proto_repaint(uint32_t surf, int32_t w, int32_t h)
{
    sp_req(surf, CP_SURFACE_DAMAGE);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, w);
    cp_put_i32(&sp_mb, h);
    sp_send(surf, CP_SURFACE_DAMAGE);
    sp_req(surf, CP_SURFACE_COMMIT);
    sp_send(surf, CP_SURFACE_COMMIT);
}

int sprach_create_taskbar(struct sprach_ctx *ctx)
{
    ctx->taskbar_slot = -1;
    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;

    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         0, SCREEN_H - TASKBAR_H, SCREEN_W, TASKBAR_H,
                         (int32_t)SPRACH_COL_TASKBAR_BG,
                         COPLAND_SURF_VISIBLE |
                         COPLAND_SURF_CHROME) != 0)
        return -1;

    if (sprach_wait_slot(ctx, before) != 0)
        return -1;

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->taskbar_slot = i;
            ctx->shm->surfaces[i].buffer_ptr = (uint32_t)(uintptr_t)taskbar_buf;
            return 0;
        }
    }
    return -1;
}


/* ── Dock (bottom strip) ──────────────────────────────────────────
 *
 * Entry model, in order:
 *   [0]              Launchpad overlay
 *   [1 .. P]         pinned launchers (sp_catalog[] entries whose
 *                    `docked` flag is set), always present
 *   [P+1 ..]         running client windows that are not already
 *                    represented by a pinned icon
 *
 * Pinned icons never move: whether an app is running only changes the
 * indicator dot under it.  The previous dock shifted every icon right
 * as windows appeared, so a control was never in the same place twice
 * and muscle memory could not form.  Running state comes from the
 * client registry, not from the modal `wins[]` array (empty since the
 * demo windows were removed from boot). */



int sprach_dock_entries(struct sprach_ctx *ctx,
                               struct dock_entry *out, int max)
{
    int n = 0;

    out[n].kind = DOCK_LP;
    out[n].cat = -1;
    out[n].client = -1;
    n++;

    for (int i = 0; i < sp_catalog_n && n < max; i++) {
        if (!sp_catalog[i].docked)
            continue;
        out[n].kind = DOCK_PIN;
        out[n].cat = i;
        out[n].client = -1;
        n++;
    }

    for (int i = 0; i < SPRACH_CLIENT_MAX && n < max; i++) {
        struct sprach_client *c = &ctx->clients[i];
        if (c->slot < 0)
            continue;
        /* a pinned app is represented by its pinned icon */
        if (c->app >= 0 && c->app < sp_catalog_n &&
            sp_catalog[c->app].docked)
            continue;
        out[n].kind = DOCK_WIN;
        out[n].cat = -1;
        out[n].client = i;
        n++;
    }
    return n;
}

/* Is this catalog app running right now? */
static int sprach_app_running(struct sprach_ctx *ctx, int cat)
{
    if (cat < 0 || cat >= sp_catalog_n)
        return 0;
    if (sp_catalog[cat].w == TERM_WIN_W)
        return ctx->term_slot >= 0;
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
        if (ctx->clients[i].slot >= 0 && ctx->clients[i].app == cat)
            return 1;
    return 0;
}

/* ── App icons: blitted from the procedural squircle set (icons.c) ──
 * One art source for dock, launchpad, desktop and the file manager.
 * The old per-kind pixel painters (and the PNG asset set behind
 * icons_data) predated the design language: square plates, hard 90s
 * palettes, glyphs that did not match the windows they launch. */

/* 32x32 ARGB blit with true 8-bit anti-aliased alpha compositing. */
void sp_blit_bitmap(uint32_t *buf, int bw, int bh, int x, int y,
                           const uint32_t *ic)
{
    ua_blit_argb32(buf, bw, bh, x, y, ic);
}

/* Exact name match over tiny lowercase literals; asset names are
 * path basenames from the static catalog, so short strings only. */
int sp_name_is(const char *a, const char *b)
{
    int i;
    for (i = 0; a[i] && b[i]; i++)
        if (a[i] != b[i])
            return 0;
    return a[i] == b[i];
}

/* Basename override: the dock catalog and the launchpad /bin scan
 * name the same programs, so a program gets one face everywhere.
 * NULL when the name is not in the table. */
uint32_t *sp_icon_for_name(const char *asset)
{
    if (!asset || !asset[0])
        return (uint32_t *)0;
    if (sp_name_is(asset, "altr"))
        return icon_editor;
    if (sp_name_is(asset, "clock"))
        return icon_clock;
    if (sp_name_is(asset, "info"))
        return icon_info;
    if (sp_name_is(asset, "logview"))
        return icon_list;
    if (sp_name_is(asset, "backup") || sp_name_is(asset, "saves"))
        return icon_stacks;
    if (sp_name_is(asset, "automission") || sp_name_is(asset, "autonomous"))
        return icon_autonomous;
    if (sp_name_is(asset, "pkgmgr") || sp_name_is(asset, "pkgmgr_gui"))
        return icon_pkgmgr;
    if (sp_name_is(asset, "todo") || sp_name_is(asset, "todog"))
        return icon_todo;
    if (sp_name_is(asset, "turing"))
        return icon_turing;
    if (sp_name_is(asset, "papers") || sp_name_is(asset, "extras"))
        return icon_papers;
    if (sp_name_is(asset, "cylinder"))
        return icon_cylinder;
    if (sp_name_is(asset, "stacks"))
        return icon_stacks;
    if (sp_name_is(asset, "write") || sp_name_is(asset, "office"))
        return icon_write;
    if (sp_name_is(asset, "demos"))
        return icon_demos;
    if (sp_name_is(asset, "charts"))
        return icon_charts;
    if (sp_name_is(asset, "notes"))
        return icon_notes;
    if (sp_name_is(asset, "mail"))
        return icon_mail;
    if (sp_name_is(asset, "uikit_demo"))
        return icon_file;
    if (sp_name_is(asset, "terminal") || sp_name_is(asset, "m4sh") ||
        sp_name_is(asset, "m4shg"))
        return icon_terminal;
    if (sp_name_is(asset, "fm"))
        return icon_folder;
    if (sp_name_is(asset, "pref"))
        return icon_gear;
    if (sp_name_is(asset, "sysmon"))
        return icon_sysmon;
    if (sp_name_is(asset, "calcg"))
        return icon_calc;
    if (sp_name_is(asset, "cal"))
        return icon_cal;
    if (sp_name_is(asset, "disk"))
        return icon_disk;
    if (sp_name_is(asset, "mpl4yer"))
        return icon_media;
    if (sp_name_is(asset, "pcc") || sp_name_is(asset, "m4as") ||
        sp_name_is(asset, "m4ld"))
        return icon_code;
    return (uint32_t *)0;
}

/* Resolve one app icon: basename override first (so "altr" gets the
 * editor plate and "clock" the clock face even when the generic
 * kind is DOC), then the kind table, then the generic window.  NOTE:
 * kind is an SP_ICON_* value; LP_ICON_* has different numbering and
 * must be translated before it reaches this switch. */
static uint32_t *sp_icon_for(const char *asset, int kind)
{
    uint32_t *named = sp_icon_for_name(asset);
    if (named)
        return named;
    switch (kind) {
    case SP_ICON_TERM:   return icon_terminal;
    case SP_ICON_FOLDER: return icon_folder;
    case SP_ICON_DOC:    return icon_file;
    case SP_ICON_GEAR:   return icon_gear;
    case SP_ICON_CHART:  return icon_sysmon;
    case SP_ICON_CALC:   return icon_calc;
    case SP_ICON_CLOCK:  return icon_clock;
    case SP_ICON_LIST:   return icon_list;
    case SP_ICON_INFO:   return icon_info;
    default:             return icon_window;
    }
}

void sp_icon_kind(uint32_t *buf, int bw, int bh, int x, int y,
                         int kind, const char *asset)
{
    sp_blit_bitmap(buf, bw, bh, x, y, sp_icon_for(asset, kind));
}

/* ── Dock geometry ──
 *
 * The dock is a FLOATING capsule, not a full-width bar.  The surface
 * still covers the 48-px band (a surface is the smallest thing this
 * compositor can move), but everything outside the capsule is painted
 * with the wallpaper colour for that scanline, so the band reads as
 * empty desktop with a single object floating in it.
 *
 * This is what replaces the old "light grey strip across the whole
 * bottom of the screen", which was the most dated element on the
 * desktop: a bar that touched both screen edges cannot be a floating
 * object, and an object is what makes a desktop feel spatial. */
#define DOCK_CAP_H    40
#define DOCK_CAP_Y    ((TASKBAR_H - DOCK_CAP_H) / 2)

static int sprach_dock_cap_w(int n)
{
    int w;

    if (n <= 0)
        return 0;
    w = (n - 1) * DOCK_ICON_PITCH + DOCK_ICON_SIZE + 2 * DOCK_PAD;
    if (w > SCREEN_W - 16)
        w = SCREEN_W - 16;
    return w;
}

static int sprach_dock_cap_x(int n)
{
    return (SCREEN_W - sprach_dock_cap_w(n)) / 2;
}

static int sprach_dock_x(int idx, int n)
{
    return sprach_dock_cap_x(n) + DOCK_PAD + idx * DOCK_ICON_PITCH;
}

/* ── Bottom band (2026-12-04 manuscript: permanent Dock DELETED) ──────
 * The permanent Dock was removed on 12.4 and replaced by the dynamic
 * Alt+Tab bottom pill bar:
 *   - Hidden (pure wallpaper) when Alt+Tab is inactive, when no apps
 *     are running, or when a fullscreen window is active.
 *   - Expands horizontally with the number of running apps when Alt+Tab
 *     is triggered, highlighting the selected entry. */
void sprach_draw_taskbar(struct sprach_ctx *ctx)
{
    int band_y = SCREEN_H - TASKBAR_H;
    int row;

    /* Always start with clean wallpaper (Dock removed per 12.4 spec). */
    if (ctx->mobile_mode) {
        for (row = 0; row < TASKBAR_H; row++)
            musr_fill32(&taskbar_buf[row * SCREEN_W], (size_t)SCREEN_W, 0x000D1420u);
    } else if (shm_wallpaper_theme() == 0) {
        sp_prism_paint(taskbar_buf, SCREEN_W, TASKBAR_H, band_y);
    } else {
        for (row = 0; row < TASKBAR_H; row++)
            ua_span(taskbar_buf, SCREEN_W, TASKBAR_H, 0, row, SCREEN_W,
                    sp_wall_at(band_y + row), 255);
    }

    /* Mobile Shell bottom home gesture pill (when Alt+Tab pill is closed). */
    if (ctx->mobile_mode && !ctx->alt_open) {
        int gx = (SCREEN_W - 116) / 2;
        ua_fill_round_a(taskbar_buf, SCREEN_W, TASKBAR_H,
                        MOB_VIEW_X, 0, MOB_VIEW_W, TASKBAR_H, 0, 0x00121C2Cu, 220);
        ua_fill_round_a(taskbar_buf, SCREEN_W, TASKBAR_H,
                        gx, (TASKBAR_H - 5) / 2, 116, 5, 2, 0x00E2E8F0u, 220);
        return;
    }

    /* Only draw the expanding bottom pill bar while Alt+Tab is open
     * and there is at least one running window (and not fullscreen). */
    if (!ctx->alt_open || ctx->alt_n <= 0 || ctx->term_maximized)
        return;

    int n = ctx->alt_n;
    int cap_w = sprach_dock_cap_w(n);
    int cap_x = sprach_dock_cap_x(n);
    int icon_y = DOCK_CAP_Y + (DOCK_CAP_H - DOCK_ICON_SIZE) / 2;

    /* Shadow rings */
    for (row = 4; row >= 1; row--)
        ua_fill_round_a(taskbar_buf, SCREEN_W, TASKBAR_H,
                        cap_x - row, DOCK_CAP_Y - row + 2,
                        cap_w + row * 2, DOCK_CAP_H + row * 2,
                        UA_R_DOCK + row, 0x00000000, 14);

    /* Translucent pill capsule */
    for (row = 0; row < DOCK_CAP_H; row++) {
        int ins = (ua_edge16(UA_R_DOCK, row, DOCK_CAP_H)+8)>>4;
        uint32_t tint = sp_material(band_y + DOCK_CAP_Y + row,
                                    UA_MAT_BAR, UA_OP_BAR);
        if (row == 0)
            tint = ua_blend(tint, 0x00FFFFFFu, 110);
        else if (row == DOCK_CAP_H - 1)
            tint = ua_blend(tint, 0x00000000u, 26);
        ua_span(taskbar_buf, SCREEN_W, TASKBAR_H,
                cap_x + ins, DOCK_CAP_Y + row, cap_w - 2 * ins, tint, 255);
    }

    for (int i = 0; i < n; i++) {
        int bx = sprach_dock_x(i, n);
        int selected = (i == ctx->alt_sel);
        int slot = ctx->alt_slot[i];
        int kind = SP_ICON_DOC;
        const char *asset = 0;

        if (slot == -1) {
            kind = SP_ICON_TERM;
            asset = "terminal";
        } else {
            struct sprach_client *c = sprach_client_by_slot(ctx, slot);
            if (c && c->app >= 0 && c->app < sp_catalog_n) {
                kind = sp_catalog[c->app].icon;
                asset = sp_catalog[c->app].path + 5;
            }
        }

        if (selected) {
            ua_fill_round_a(taskbar_buf, SCREEN_W, TASKBAR_H,
                            bx - 5, icon_y - 4,
                            DOCK_ICON_SIZE + 10, DOCK_ICON_SIZE + 8,
                            UA_R_CARD, UA_BLUE, 64);
            ua_stroke_round(taskbar_buf, SCREEN_W, TASKBAR_H,
                            bx - 5, icon_y - 4,
                            DOCK_ICON_SIZE + 10, DOCK_ICON_SIZE + 8,
                            UA_R_CARD, UA_BLUE_TINT2);
        }

        sp_icon_kind(taskbar_buf, SCREEN_W, TASKBAR_H, bx,
                     selected ? icon_y - 2 : icon_y, kind, asset);

        if (selected) {
            ua_fill_round(taskbar_buf, SCREEN_W, TASKBAR_H,
                          bx + DOCK_ICON_SIZE / 2 - 4,
                          DOCK_CAP_Y + DOCK_CAP_H - 5, 8, 3, 1, UA_BLUE);
        }
    }
}

/* Bottom pill hit-test: active ONLY while Alt+Tab pill is visible. */
int sprach_dock_hit(struct sprach_ctx *ctx, int mx, int my)
{
    int n, ly, cap_w, cap_x;

    if (!ctx->alt_open || ctx->alt_n <= 0 || ctx->term_maximized)
        return -1;
    if (my < SCREEN_H - TASKBAR_H || my >= SCREEN_H)
        return -1;

    ly = my - (SCREEN_H - TASKBAR_H);
    if (ly < DOCK_CAP_Y || ly >= DOCK_CAP_Y + DOCK_CAP_H)
        return -1;

    n = ctx->alt_n;
    cap_w = sprach_dock_cap_w(n);
    cap_x = sprach_dock_cap_x(n);
    if (mx < cap_x || mx >= cap_x + cap_w)
        return -1;

    for (int i = 0; i < n; i++) {
        int bx = sprach_dock_x(i, n);
        if (mx >= bx - 6 && mx < bx + DOCK_ICON_SIZE + 6)
            return i;
    }
    return -1;
}

/* ── Menubar hover label ──
 * The hovered app's name is shown in the MENUBAR, next to the system
 * name — the macOS model, where the menubar describes what is in
 * front.  A floating tooltip would need a surface of its own above
 * the dock band; a name in the bar costs nothing, never overlaps the
 * icon it describes, and is where a Mac user already looks.
 *
 * Returns 1 when the hovered entry changed since the bar was last
 * painted, i.e. the bar must be redrawn this tick.  Both the title
 * area and the menubar's own material band are on the same surface,
 * so a single repaint covers it. */
static int sprach_mb_hover_zone_now(struct sprach_ctx *ctx)
{
    if (ctx->mouse_y < 0 || ctx->mouse_y >= MENUBAR_H)
        return -1;
    if (ctx->mobile_mode) {
        if (ctx->mouse_x >= MOB_VIEW_X && ctx->mouse_x < MOB_VIEW_X + MOB_VIEW_W)
            return 20;
        return -1;
    }
    if (ctx->mouse_x >= 4 && ctx->mouse_x < 36)
        return 0;
    {
        int clock_x0 = SCREEN_W - SP_CLOCK_ZONE;
        int tray_x0 = clock_x0 - TRAY_W - 6;
        if (ctx->mouse_x >= tray_x0 && ctx->mouse_x < SCREEN_W)
            return 10;
    }
    {
        int nmb = sprach_mb_title_count(ctx);
        for (int m = 0; m < nmb; m++) {
            int tx = sprach_mb_title_x(ctx, m);
            if (ctx->mouse_x >= tx - 7 &&
                ctx->mouse_x < tx + sprach_mb_title_w(ctx, m) + 7)
                return m + 1;
        }
    }
    return -1;
}

int sprach_menubar_hover_dirty(struct sprach_ctx *ctx)
{
    int fhash = (focus_fg_slot & 0xFFFF) ^ ((ctx->active & 0xFF) << 16) ^
                ((ctx->desktop_idx & 0xF) << 24) ^ ((ctx->mobile_mode & 1) << 28);
    int hz = sprach_mb_hover_zone_now(ctx);
    int dirty = 0;
    if (ctx->dock_hover != ctx->menu_hover_painted) {
        ctx->menu_hover_painted = ctx->dock_hover;
        dirty = 1;
    }
    if (fhash != ctx->focus_mb_painted) {
        ctx->focus_mb_painted = fhash;
        dirty = 1;
    }
    if (hz != ctx->mb_hover_zone) {
        ctx->mb_hover_zone = hz;
        dirty = 1;
    }
    return dirty;
}

/* ── Taskbar invalidation ──
 * Returns 1 when the dock buffer must be repainted: window set or
 * active-window state changed.  Lets the main loop skip the fill+icon
 * pass on the vast majority of frames.  active is used EXACTLY as
 * stored (window index, or -1 = terminal focused). */

int sprach_taskbar_dirty(struct sprach_ctx *ctx)
{
    int dirty = (ctx->active != ctx->last_tbar_active);

    uint32_t wstate = 0;
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot >= 0)
            wstate |= (1u << (i * 2));
        if (ctx->wins[i].hidden)
            wstate |= (1u << (i * 2 + 1));
    }
    if (ctx->term_slot >= 0)
        wstate |= (1u << 16);
    /* Client registry: the dock paints one icon per unpinned client,
     * so a window appearing/disappearing must repaint it.  Riding the
     * clients_state hash keeps this to one compare. */
    wstate ^= ctx->clients_state;
    dirty |= (wstate != ctx->last_tbar_win);

    /* Dock hover state (taskbar-hover-preview): repaint whenever the
     * hovered entry changes so the highlight plate + title tooltip
     * follow the cursor; dock_hover_painted mirrors what the buffer
     * was last painted with. */
    dirty |= (ctx->dock_hover != ctx->dock_hover_painted);
    if (dirty) {
        ctx->last_tbar_active = ctx->active;
        ctx->last_tbar_win = wstate;
        ctx->dock_hover_painted = ctx->dock_hover;
    }
    return dirty;
}

/* Focus change must also repaint the dock: the front-most window gets
 * the wider indicator dot.  focus_fg_slot is the only state that
 * tracks it, so fold it into the same cache. */

/* ── Top Menubar (Mac OS style) ── */

/* ── Menubar dropdowns ────────────────────────────────────────────
 *
 * "File Edit View Window Help" used to be painted text with no
 * hit-test whatsoever: five words that looked interactive and did
 * nothing.  Three of them are gone (there is no document model to put
 * behind File/Edit/View yet) and the remaining three are real menus
 * over state this WM actually owns: window actions, virtual desktops,
 * and help/about.
 *
 * All three share one surface.  Opening a different menu moves and
 * resizes it instead of allocating a second slot -- COPLAND_MAX_SURFACES
 * is small and the clock popup, launchpad, context menu, app panel and
 * app menu already compete for slots. */
uint32_t *mbmenu_buf;

const char *mb_titles[SPRACH_MBMENU_COUNT] = {
    "Desktop", "Files", "Window", ""
};

/* Week 2 Global Application Menubar definitions (3.jpg):
 * [|V|] <AppName> <Menu1> <Menu2> [<Menu3>] */
struct sp_app_menu_spec {
    const char *app;
    int count;
    const char *titles[SPRACH_MBMENU_COUNT];
};

static const struct sp_app_menu_spec sp_global_menus[] = {
    { "Desktop",    3, { "Desktop",    "Files",     "Window",  ""      } },
    { "Player",     3, { "Player",     "Play",      "Files",   ""      } },
    { "Files",      3, { "Files",      "View",      "About",   ""      } },
    { "Vioxide",    4, { "Vioxide",    "File",      "Build",   "Debug" } },
    { "Autonomous", 4, { "Autonomous", "Schedules", "Nodes",   "About" } },
    { "Office",     3, { "Office",     "Files",     "Window",  ""      } },
    { "M2 Studio",  4, { "M2ontagem",  "Files",     "Actions", "Nodes" } },
    { "QEMU-Forked",3, { "QEMU",       "Machines",  "Devices", ""      } },
    { "Wiretrap",   3, { "Wiretrap",   "Capture",   "Filter",  ""      } },
    { "Bench",      3, { "Bench",      "Tests",     "Export",  ""      } },
    { "Init",       3, { "Init",       "Guide",     "About",   ""      } },
    { "Turing",     3, { "Turing",     "Tabs",      "History", ""      } },
    { "Terminal",   3, { "Terminal",   "Shell",     "Window",  ""      } },
    { "Settings",   3, { "Settings",   "View",      "Window",  ""      } },
    { "Disk",       3, { "Disk",       "Partition", "Blocks",  ""      } },
    { "Saves",      3, { "Saves",      "Snapshots", "Settings",""      } },
    { "Calendar",   3, { "Calendar",   "View",      "Event",   ""      } },
    { "Calculator", 3, { "Calculator", "Mode",      "Edit",    ""      } },
    { "Stacks",     3, { "Stacks",     "Queue",     "Packages",""      } },
    { "Diff",       3, { "Diff",       "Files",     "Compare", ""      } },
};

static const char *sprach_front_name(struct sprach_ctx *ctx);

static const struct sp_app_menu_spec *sprach_mb_spec(struct sprach_ctx *ctx)
{
    const char *fn = sprach_front_name(ctx);
    unsigned n = (unsigned)(sizeof(sp_global_menus) / sizeof(sp_global_menus[0]));
    for (unsigned i = 0; i < n; i++) {
        if (sp_name_is(fn, sp_global_menus[i].app))
            return &sp_global_menus[i];
    }
    return 0;
}

int sprach_mb_title_count(struct sprach_ctx *ctx)
{
    const struct sp_app_menu_spec *sp = sprach_mb_spec(ctx);
    return sp ? sp->count : 3;
}

const char *sprach_mb_title(struct sprach_ctx *ctx, int idx)
{
    const struct sp_app_menu_spec *sp = sprach_mb_spec(ctx);
    if (idx < 0 || idx >= SPRACH_MBMENU_COUNT)
        return "";
    if (sp)
        return sp->titles[idx];
    if (idx == 0)
        return sprach_front_name(ctx);
    if (idx == 1)
        return "Files";
    if (idx == 2)
        return "Window";
    return "";
}

static const char *mb_win_items[3] = {
    "Minimize", "Zoom", "Close"
};

static const char *mb_file_items[4] = {
    "New Terminal", "Open Files", "New Document", "Launchpad"
};

/* Client windows (guiapp/fm/etc.) own fixed-size pixel buffers, so the
 * WM cannot resize their surface without making the compositor blit
 * past the end of the buffer.  "Zoom" is therefore not offered when
 * one of them has the focus: the menu shows Minimize and Close only,
 * and both indices shift by one.  A grabbable-but-dead item would be
 * worse than a shorter menu. */
int mb_win_is_client(struct sprach_ctx *ctx)
{
    if (ctx->active >= 0)
        return 0;                        /* a WM-owned window wins */
    if (ctx->term_slot >= 0 && focus_fg_slot < 0)
        return 0;                        /* the terminal has the focus */
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
        if (ctx->clients[i].slot >= 0 &&
            ctx->clients[i].slot == focus_fg_slot)
            return 1;
    return 0;
}

/* Map a menu index to its action slot, honouring the shortened client
 * menu: 0=minimize 1=zoom 2=close normally, but 0=minimize 1=close
 * when a client window is focused. */
int mb_win_action(int mi, int client_mode)
{
    if (!client_mode)
        return mi;
    return (mi == 0) ? 0 : 2;
}

/* Name of whatever the WM currently has in front, for the menubar's
 * context slot.  Two window models have to be consulted: the WM-owned
 * demo windows in wins[] (tracked by ctx->active) and the standalone
 * clients -- guiapp apps, fm and the terminal -- which the WM only
 * knows by surface slot, matched against focus_fg_slot.  Reading
 * ctx->active alone reported "Desktop" for every client window, i.e.
 * for every app a user actually opens. */
static const char *sprach_front_name(struct sprach_ctx *ctx)
{
    int i;

    if (ctx->active >= 0 && ctx->active < SPRACH_WINDOW_COUNT &&
        ctx->wins[ctx->active].slot >= 0 &&
        !ctx->wins[ctx->active].hidden &&
        ctx->wins[ctx->active].title_str)
        return ctx->wins[ctx->active].title_str;

    for (i = 0; i < SPRACH_CLIENT_MAX; i++) {
        if (ctx->clients[i].slot >= 0 &&
            ctx->clients[i].slot == focus_fg_slot && ctx->clients[i].title)
            return ctx->clients[i].title;
    }

    if (ctx->term_slot >= 0 && focus_fg_slot == ctx->term_slot)
        return "Terminal";

    return "Desktop";
}

static const char *mb_desk_items[SPRACH_DESKTOPS + 1] = {
    "Desktop 1", "Desktop 2", "Desktop 3", "Desktop 4", "Show Desktop"
};

int sprach_mb_count(struct sprach_ctx *ctx, int idx)
{
    /* Slot 1 = AppName/Desktop menu, Slot 2 = Files/App action,
     * Slot 3 = Window/App action, Slot 4 = Extra/About */
    if (idx == 1)
        return SPRACH_DESKTOPS + 1;
    if (idx == 2)
        return 4;
    if (idx == 3)
        return mb_win_is_client(ctx) ? 2 : 3;
    if (idx == 4)
        return 2;
    return 0;
}

static const char *sprach_mb_item(struct sprach_ctx *ctx, int idx, int mi)
{
    if (idx == 1)
        return (mi >= 0 && mi < SPRACH_DESKTOPS + 1) ? mb_desk_items[mi] : 0;
    if (idx == 2)
        return (mi >= 0 && mi < 4) ? mb_file_items[mi] : 0;
    if (idx == 3) {
        if (mb_win_is_client(ctx))
            return (mi == 0) ? mb_win_items[0]
                 : (mi == 1) ? mb_win_items[2] : 0;
        return (mi >= 0 && mi < 3) ? mb_win_items[mi] : 0;
    }
    if (idx == 4)
        return (mi == 0) ? "About This App" : (mi == 1 ? "Launchpad" : 0);
    return 0;
}

int sprach_mb_item_enabled(struct sprach_ctx *ctx, int idx, int mi)
{
    (void)mi;
    if (idx != 3)
        return 1;
    if (mb_win_is_client(ctx))
        return 1;
    if (ctx->active >= 0)
        return 1;
    if (ctx->term_slot >= 0)
        return 1;
    return 0;
}

int sprach_mb_title_w(struct sprach_ctx *ctx, int idx)
{
    const char *t = sprach_mb_title(ctx, idx);
    return sp_text_width(t, idx == 0);
}

/* Title x, computed with the same arithmetic as the paint loop so the
 * hit box and the glyphs can never drift apart. */
int sprach_mb_title_x(struct sprach_ctx *ctx, int idx)
{
    /* Exact HTML-faithful global menubar layout (3.jpg):
     * [|V|]  <BoldApp>  <Menu1>  <Menu2>  [<Menu3>] */
    int mx = 42;
    int i;

    for (i = 0; i < idx; i++)
        mx += sprach_mb_title_w(ctx, i) + 16;
    return mx;
}


/* ── Popup exclusivity ─────────────────────────────────────────────
 *
 * The menubar owns four independent popups (brand menu, Window /
 * Desktop / Help dropdown, tray+clock panel, Preferences panel).  Each
 * one used to open without closing the others, so clicking "Window"
 * while the brand menu was down left both on screen, one covering the
 * other, and a tray panel could sit underneath a dropdown.  Only one
 * may be open at a time; every open path calls this first with the
 * popup it is about to show.
 *
 * The ids below are also passed to sprach_dismiss_popups(), so "keep"
 * and "open" always name the same thing. */


/* Filled disc (defined with the popup painters below); the menubar pager
 * and the clock face both need it before that point. */

/* Paint the open dropdown into mbmenu_buf and publish it. */
void sprach_draw_mbmenu(struct sprach_ctx *ctx)
{
    int n = ctx->mbmenu_n;
    int h;
    int i;

    if (ctx->mbmenu_slot < 0 || ctx->mbmenu_open < 1)
        return;

    int mh = MBMENU_PAD * 2 + MBMENU_ITEM_H * MBMENU_MAX_ITEMS;
    h = MBMENU_PAD * 2 + n * MBMENU_ITEM_H;
    sp_aqua_draw_menu_bg(mbmenu_buf, MBMENU_W, h);

    for (i = 0; i < n; i++) {
        int iy = MBMENU_PAD + i * MBMENU_ITEM_H;
        int ok = sprach_mb_item_enabled(ctx, ctx->mbmenu_open, i);
        int sel = ok && (i == ctx->mbmenu_hover);

        if (sel)
            sp_aqua_draw_menu_sel(mbmenu_buf, MBMENU_W, mh,
                                  4, iy, MBMENU_W - 8, MBMENU_ITEM_H - 1);
        sp_draw_str(mbmenu_buf, MBMENU_W, mh,
                    10, iy + 7, sprach_mb_item(ctx, ctx->mbmenu_open, i),
                    sel ? UA_LABEL_ON_BLUE
                        : (ok ? UA_LABEL : UA_LABEL3));
    }

    {
        struct copland_surface *s = &ctx->shm->surfaces[ctx->mbmenu_slot];
        s->x = ctx->mbmenu_x;
        s->y = MENUBAR_H;
        s->w = MBMENU_W;
        s->h = h;
        s->flags |= COPLAND_SURF_VISIBLE;
        sprach_raise_surface(ctx, ctx->mbmenu_slot);
    }
    ctx->shm->dirty = 1;
}

int sprach_create_menubar(struct sprach_ctx *ctx)
{
    ctx->menubar_slot = -1;
    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;

    /* Created AFTER taskbar → gets a higher slot → composited on top */
    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         0, 0, SCREEN_W, MENUBAR_H,
                         (int32_t)SPRACH_COL_MENUBAR_BG,
                         COPLAND_SURF_VISIBLE |
                         COPLAND_SURF_CHROME) != 0)
        return -1;

    if (sprach_wait_slot(ctx, before) != 0)
        return -1;

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->menubar_slot = i;
            ctx->shm->surfaces[i].buffer_ptr = (uint32_t)(uintptr_t)menubar_buf;
            return 0;
        }
    }
    return -1;
}

/* Left: bold "M4KK1" brand, center: "Desktop N" (multi-desktop
 * reserved), right: HH:MM:SS clock (repainted once per second by the
 * main loop; see menu_last_second).  Clicking the clock area toggles
 * a popup clock window (see sprach_handle_click / clock_open). */
void sprach_draw_menubar(struct sprach_ctx *ctx){
    int i;
    int epoch;
    int total_sec;
    int hours, minutes, seconds;
    int dark = (int)ua_theme_id();
    uint32_t ink = dark ? 0x00F3F4F6u : 0x00111827u;
    uint32_t ink2 = dark ? 0x009CA3AFu : 0x004B5563u;
    uint32_t pill_hi = dark ? 0x002D3342u : 0x00DDE3ECu;
    int ty = (MENUBAR_H - 7) / 2;

    /* HTML-faithful 30px frosted-glass menubar (cached in RAM) */
    sp_aqua_paint_menubar_bg(menubar_buf, SCREEN_W, MENUBAR_H);

    {
        static int mb_rtc_epoch = -1;
        static uint32_t mb_rtc_ms = 0;
        uint32_t mb_now_ms = musr_sc_uptime();
        if (mb_rtc_epoch < 0 || (mb_now_ms - mb_rtc_ms) >= 30000u) {
            mb_rtc_epoch = musr_sc_time();
            if (mb_rtc_epoch < 0)
                mb_rtc_epoch = 0;
            mb_rtc_ms = mb_now_ms;
        }
        epoch = mb_rtc_epoch + (int)((mb_now_ms - mb_rtc_ms) / 1000u);
    }
    total_sec = epoch % 86400;
    hours = total_sec / 3600;
    minutes = (total_sec % 3600) / 60;
    seconds = total_sec % 60;

    /* ── M4KK1 Mobile Shell Status Bar (form_factor=mobile / Sys+M) ── */
    if (ctx->mobile_mode) {
        char hm[6];
        hm[0] = '0' + (char)(hours / 10);
        hm[1] = '0' + (char)(hours % 10);
        hm[2] = ':';
        hm[3] = '0' + (char)(minutes / 10);
        hm[4] = '0' + (char)(minutes % 10);
        hm[5] = '\0';

        /* Left: HH:MM + 1:1.25:1 |V| brand + Mobile badge */
        sp_draw_str_bold(menubar_buf, SCREEN_W, MENUBAR_H, 14, ty, hm, ink);
        sp_brand_mark(menubar_buf, SCREEN_W, MENUBAR_H, 52, (MENUBAR_H - 12) / 2, ink);
        ua_fill_round_a(menubar_buf, SCREEN_W, MENUBAR_H, 76, 5, 92, MENUBAR_H - 10, 6,
                        0x000EA5E9u, dark ? 52 : 34);
        sp_draw_str_bold(menubar_buf, SCREEN_W, MENUBAR_H, 84, ty, "M4KK1 Mobile",
                         dark ? 0x007DD3FCu : 0x000369A1u);

        /* Center: Dynamic Island capsule with desktop dots + cyan live pulse */
        {
            int ix = (SCREEN_W - 116) / 2;
            ua_fill_round(menubar_buf, SCREEN_W, MENUBAR_H, ix, 6, 116, 18, 9, 0x000F172Au);
            ua_stroke_round(menubar_buf, SCREEN_W, MENUBAR_H, ix, 6, 116, 18, 9, 0x00334155u);
            ua_disc(menubar_buf, SCREEN_W, MENUBAR_H, ix + 13, 15, 3, 0x0014B8A6u, 0x002DD4BFu);
            for (i = 0; i < SPRACH_DESKTOPS; i++) {
                int cx = ix + 34 + i * 16;
                sp_disc(menubar_buf, SCREEN_W, MENUBAR_H, cx, 15, 3,
                        i == ctx->desktop_idx ? 0x0038BDF8u : 0x00334155u,
                        i == ctx->desktop_idx ? 0x007DD3FCu : 0x00475569u);
            }
        }

        /* Right: 4 signal bars + Wi-Fi + color-coded Battery + Quick Control */
        {
            int rx = SCREEN_W - 108;
            for (int b = 0; b < 4; b++) {
                int bh = 4 + b * 2;
                sp_rect(menubar_buf, SCREEN_W, MENUBAR_H,
                        rx + b * 4, (MENUBAR_H + 10) / 2 - bh, 2, bh, ink);
            }
            sp_icon_network(menubar_buf, SCREEN_W, MENUBAR_H,
                            rx + 22, (MENUBAR_H - 14) / 2, ink, 1);
            if (ctx->bat_state) sp_icon_battery(menubar_buf, SCREEN_W, MENUBAR_H,
                            rx + 44, (MENUBAR_H - 14) / 2,
                            ctx->bat_pct,
                            ctx->bat_state);
            if (ctx->clock_open)
                ua_fill_round(menubar_buf, SCREEN_W, MENUBAR_H,
                              SCREEN_W - 34, 4, 24, MENUBAR_H - 8, 5, pill_hi);
            sp_icon_control_center(menubar_buf, SCREEN_W, MENUBAR_H,
                                   SCREEN_W - 30, (MENUBAR_H - 16) / 2, ink);
        }
        if (!sp_proto_ready && ctx->menubar_slot >= 0) {
            struct copland_surface *ms = &ctx->shm->surfaces[ctx->menubar_slot];
            ms->dmg_x = 0; ms->dmg_y = 0; ms->dmg_w = SCREEN_W; ms->dmg_h = MENUBAR_H;
        }
        return;
    }

    /* Left: [|V|] (exact 1:1.25:1) inside crisp rounded 22px pill button */
    if (ctx->menu_open || ctx->mb_hover_zone == 0)
        ua_fill_round(menubar_buf, SCREEN_W, MENUBAR_H, 6, 4, 28, MENUBAR_H - 8, 6, pill_hi);
    sp_brand_mark(menubar_buf, SCREEN_W, MENUBAR_H, 12,
                  (MENUBAR_H - 12) / 2, ink);

    /* Left: Dynamic active app name (bold) + app-specific menu items */
    {
        int nmb = sprach_mb_title_count(ctx);
        for (i = 0; i < nmb; i++) {
            const char *ttl = sprach_mb_title(ctx, i);
            int mx = sprach_mb_title_x(ctx, i);
            int mw = sprach_mb_title_w(ctx, i);
            int open = (ctx->mbmenu_open == i + 1);
            int hov = (ctx->mb_hover_zone == i + 1);

            if (open || hov)
                ua_fill_round(menubar_buf, SCREEN_W, MENUBAR_H,
                              mx - 7, 4, mw + 14, MENUBAR_H - 8, 6, pill_hi);
            if (i == 0)
                sp_draw_str_bold(menubar_buf, SCREEN_W, MENUBAR_H, mx, ty, ttl, ink);
            else
                sp_draw_str(menubar_buf, SCREEN_W, MENUBAR_H, mx, ty, ttl, ink);
        }
    }

    /* Center: 4 virtual desktop dots (active solid ink, inactive crisp ring) */
    {
        if (SPRACH_DESKTOPS > 1) {
            int gap = 8, r = 3;
            int total = SPRACH_DESKTOPS * (2 * r) +
                        (SPRACH_DESKTOPS - 1) * gap;
            int px = (SCREEN_W - total) / 2;
            int py = MENUBAR_H / 2;
            uint32_t ring_bg = menubar_buf[py * SCREEN_W + px];

            for (i = 0; i < SPRACH_DESKTOPS; i++) {
                int cx = px + i * (2 * r + gap) + r;

                if (i == ctx->desktop_idx)
                    sp_disc(menubar_buf, SCREEN_W, MENUBAR_H, cx, py, r,
                            ink, ink);
                else
                    sp_disc(menubar_buf, SCREEN_W, MENUBAR_H, cx, py, r,
                            ring_bg, ink2);
            }
        }
    }

    /* Right: [Quick Control sliders icon]  HH:MM:SS, Mon DD */
    {
        static const char *mon_abbr[12] = {
            "Jan", "Feb", "Mar", "Apr", "May", "Jun",
            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
        };
        int days = epoch / 86400;
        int year = 1970, month = 1;
        static const int dim[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
        for (;;) {
            int leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
            int ylen = leap ? 366 : 365;
            if (days >= ylen) { days -= ylen; year++; continue; }
            int md = dim[month - 1] + ((month == 2 && leap) ? 1 : 0);
            if (days >= md) { days -= md; month++; continue; }
            break;
        }
        int day = days + 1;
        const char *ms = mon_abbr[(month >= 1 && month <= 12) ? (month - 1) : 0];
        char dt_str[20];
        dt_str[0]  = '0' + (char)(hours / 10);
        dt_str[1]  = '0' + (char)(hours % 10);
        dt_str[2]  = ':';
        dt_str[3]  = '0' + (char)(minutes / 10);
        dt_str[4]  = '0' + (char)(minutes % 10);
        dt_str[5]  = ':';
        dt_str[6]  = '0' + (char)(seconds / 10);
        dt_str[7]  = '0' + (char)(seconds % 10);
        dt_str[8]  = ',';
        dt_str[9]  = ' ';
        dt_str[10] = ms[0];
        dt_str[11] = ms[1];
        dt_str[12] = ms[2];
        dt_str[13] = ' ';
        dt_str[14] = (day >= 10) ? (char)('0' + day / 10) : ' ';
        dt_str[15] = '0' + (char)(day % 10);
        dt_str[16] = '\0';

        int tx = SCREEN_W - SP_CLOCK_ZONE;
        int tray_x = tx - TRAY_W - 4;
        if (ctx->clock_open || ctx->mb_hover_zone == 10)
            ua_fill_round(menubar_buf, SCREEN_W, MENUBAR_H,
                          tray_x - 2, 4, TRAY_W, MENUBAR_H - 8, 6, pill_hi);
        sp_draw_str(menubar_buf, SCREEN_W, MENUBAR_H, SCREEN_W - 11 - sp_text_width(dt_str, 0), ty, dt_str, ink);

        {
            static uint32_t mb_pwr_ms = 0;
            static int mb_pwr_init = 0;
            uint32_t pnow = musr_sc_uptime();
            if (!mb_pwr_init || (pnow - mb_pwr_ms) >= 5000u) {
                struct m4k_power_info pwr;
                mb_pwr_init = 1;
                mb_pwr_ms = pnow;
                if (m4k_power_get_info(&pwr) == 0) {
                    if (!pwr.battery_present) {
                        ctx->bat_state = 0;
                        ctx->bat_pct = 0;
                    } else {
                        ctx->bat_pct = (int)pwr.battery_pct;
                        if (pwr.battery_state == M4K_BAT_CHARGING)
                            ctx->bat_state = 2;
                        else if (pwr.battery_state == M4K_BAT_LOW_POWER || pwr.low_power_mode)
                            ctx->bat_state = 3;
                        else if (pwr.battery_pct <= 20)
                            ctx->bat_state = 4;
                        else
                            ctx->bat_state = 1;
                    }
                }
            }
            sp_icon_control_center(menubar_buf, SCREEN_W, MENUBAR_H,
                                   tray_x + 2, (MENUBAR_H - 16) / 2, ink);
            if (ctx->notify_n > 0 || m4k_notify_seq() > 0)
                ua_disc(menubar_buf, SCREEN_W, MENUBAR_H,
                        tray_x + 17, 8, 2, 0x000284C7u, 0x000284C7u);
        }
    }
    if (!sp_proto_ready && ctx->menubar_slot >= 0) {
        struct copland_surface *ms = &ctx->shm->surfaces[ctx->menubar_slot];
        ms->dmg_x = 0; ms->dmg_y = 0; ms->dmg_w = SCREEN_W; ms->dmg_h = MENUBAR_H;
    }
}
