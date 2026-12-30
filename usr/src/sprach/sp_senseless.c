/* M4KK1 4P1 · Senseless display and local control broker, 2026-12-30. */
#include "sprach_int.h"
#include "../lib/senseless.h"

static uint32_t suspended[SPRACH_CLIENT_MAX], suspended_term;
static int debug_on;
static int suspended_owner[SPRACH_CLIENT_MAX];
static uint32_t debug_start;

static uint32_t *phone_frame;
static int docked, resume_display, panel_theme;

/** Return the routing state without polling PCI on each frame. */
int sp_sl_external(void) {
	return docked;
}

/** Suspend scanout before the lock screen or phone becomes interactive. */
static void sl_undock(void) {
	if (!docked)
		return;
	m4k_display_route(M4K_DISPLAY_UNDOCK, 0);
	docked = 0;
	sp_sl_lock();
	ser_puts("[SL] external blank\n");
}

/** Locking transfers the single input seat back to the internal panel. */
void sp_sl_blank(void) {
	resume_display = docked;
	sl_undock();
	sp_sl_lock();
}

/** The external display must be present before leaving the phone launcher. */
int sp_sl_dock(struct sprach_ctx *ctx) {
	if (ctx->lp_open && ctx->overlay_mode == OVERLAY_LOCK)
		return -2;
	if (docked)
		return 0;
	if (m4k_display_route(M4K_DISPLAY_QUERY, 0) <= 0) {
		sprach_notify(ctx, "Senseless", "Connect an external display");
		return -4;
	}
	if (!phone_frame)
		phone_frame = (uint32_t *)m4k_surface_alloc(SCREEN_W * SCREEN_H * 4u);
	if (phone_frame) {
		sp_sl_refresh();
		sp_sl_home(phone_frame);
		if (m4k_display_route(M4K_DISPLAY_DOCK, phone_frame) == 0) {
			docked = 1;
			panel_theme = ua_theme_id();
			sprach_set_mobile_mode(ctx, 0);
			sprach_desktop_paint(ctx);
			ctx->shm->dirty = 1;
			ser_puts("[SL] external desktop active\n");
			return 0;
		}
	}
	sprach_notify(ctx, "Senseless", "Display setup failed");
	return -4;
}

/** Hide desktop clients by stable buffer identity. Preserve their positions. */
void sp_sl_mode(struct sprach_ctx *ctx, int phone) {
	if (phone) {
		sl_undock();
		sp_sl_refresh();
		suspended_term = ctx->term_hidden ? 0 : ctx->term_buf;
		if (ctx->term_slot >= 0 && suspended_term) {
			ctx->term_hidden = 1;
			ctx->shm->surfaces[ctx->term_slot].flags &= ~COPLAND_SURF_VISIBLE;
		}
	} else if (suspended_term && suspended_term == ctx->term_buf && ctx->term_slot >= 0) {
		ctx->term_hidden = 0;
		if (ctx->term_desktop == ctx->desktop_idx)
			ctx->shm->surfaces[ctx->term_slot].flags |= COPLAND_SURF_VISIBLE;
	}
	for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
		struct sprach_client *c = &ctx->clients[i];
		if (phone) {
			suspended[i] = c->slot >= 0 && !c->hidden ? c->buf : 0;
			suspended_owner[i] = c->owner_pid;
		}
		if (c->slot < 0 || !suspended[i] || c->buf != suspended[i] ||
		    c->owner_pid != suspended_owner[i])
			continue;
		c->hidden = phone;
		if (phone)
			ctx->shm->surfaces[c->slot].flags &= ~COPLAND_SURF_VISIBLE;
		else if (c->desktop == ctx->desktop_idx)
			ctx->shm->surfaces[c->slot].flags |= COPLAND_SURF_VISIBLE;
	}
	sprach_focus_fallback(ctx);
}

/** Only a local system chord can grant a short debugging lease. */
void sp_sl_debug(struct sprach_ctx *ctx) {
	debug_on = !debug_on;
	debug_start = musr_sc_uptime();
	sprach_notify(ctx, "Senseless", debug_on ? "tweak-chain enabled for 5 min" : "tweak-chain off");
	ser_puts(debug_on ? "[SL] debug on\n" : "[SL] debug off\n");
}

/** Drop authorization immediately on lock or detach. */
void sp_sl_lock(void) {
	debug_on = 0;
}

/** Dispatch only the documented navigation operations. */
static int sl_nav(struct sprach_ctx *ctx, const char *key) {
	if (sp_name_is(key, "apps"))
		sprach_overlay_open(ctx, OVERLAY_LAUNCHPAD);
	else if (sp_name_is(key, "bypass"))
		sprach_overlay_open(ctx, OVERLAY_BYPASS);
	else if (sp_name_is(key, "control"))
		sprach_clock_popup_open(ctx, 1, SCREEN_W - CLOCK_POP_W - 8);
	else if (sp_name_is(key, "back")) {
		if (ctx->lp_open)
			sprach_overlay_close(ctx);
		else if (ctx->alt_open)
			sprach_alt_close(ctx);
		else
			sprach_dismiss_popups(ctx, POP_KEEP_NONE);
	} else if (sp_name_is(key, "next"))
		sprach_alt_tab(ctx, 0);
	else
		return -3;
	return 0;
}

/** Local commands never accept raw executable paths or keyboard text. */
static int sl_apply(struct sprach_ctx *ctx, struct sl_packet *p) {
	if (p->name[SL_ID-1])
		return -3;
	if (ctx->lp_open && ctx->overlay_mode == OVERLAY_LOCK)
		return -2;
	if (p->op >= SL_INSPECT && !debug_on)
		return -2;
	switch (p->op) {
	case SL_STATUS:
	case SL_INSPECT:
		break;
	case SL_PHONE:
		sprach_set_mobile_mode(ctx, 1);
		break;
	case SL_DESK:
		return sp_sl_dock(ctx);
	case SL_LAUNCH:
		if (ctx->mobile_mode && sp_sl_dock(ctx))
			return -4;
		return sp_launch_named(ctx, p->name);
	case SL_REFRESH:
		if (docked) {
			sp_sl_refresh();
			panel_theme = -1;
		}
		if (ctx->mobile_mode) {
			sp_sl_refresh();
			sprach_desktop_paint(ctx);
		}
		break;
	case SL_DETACH:
		sp_sl_lock();
		break;
	case SL_KEY:
		return sl_nav(ctx, p->name);
	case SL_TAP: {
		if (p->x >= SCREEN_W || p->y >= SCREEN_H || ctx->btn_was_down ||
		    ctx->btn2_was_down || ctx->client_drag_slot >= 0 || ctx->term_drag)
			return -3;
		int x = ctx->mouse_x, y = ctx->mouse_y;
		ctx->mouse_x = p->x;
		ctx->mouse_y = p->y;
		sprach_handle_click(ctx);
		ctx->client_drag_slot = ctx->client_resize_slot = -1;
		ctx->drag_win = ctx->resize_win = -1;
		ctx->term_drag = 0;
		ctx->mouse_x = x;
		ctx->mouse_y = y;
		break;
	}
	default:
		return -3;
	}
	return 0;
}

/** Drain a bounded number of messages. Never replay requests from prior boots. */
void sp_sl_poll(struct sprach_ctx *ctx, uint32_t now) {
	static uint32_t cursor, last;
	static int ready;
	struct m4k_bus_msg msg;
	if (!ready) {
		struct m4k_bus_topic_info info;
		if (m4k_bus_query(M4K_BUS_TOPIC_SENSELESS, &info) < 0)
			return;
		cursor = info.latest_seq;
		ready = 1;
	}
	if (debug_on && now - debug_start >= SL_DEBUG_MS)
		sp_sl_lock();
	if (now - last < 25u)
		return;
	last = now;
	if (resume_display && !(ctx->lp_open && ctx->overlay_mode == OVERLAY_LOCK)) {
		resume_display = 0;
		sp_sl_dock(ctx);
	}
	if (docked && panel_theme != (int)ua_theme_id()) {
		sp_sl_home(phone_frame);
		m4k_display_route(M4K_DISPLAY_PHONE_FRAME, phone_frame);
		panel_theme = ua_theme_id();
	}
	for (int i = 0; i < 4; i++) {
		if (m4k_bus_read(M4K_BUS_TOPIC_SENSELESS, &cursor, &msg) != 1)
			break;
		if (msg.key != SL_REQUEST || msg.len != sizeof(struct sl_packet))
			continue;
		struct sl_packet p;
		memcpy(&p, msg.data, sizeof(p));
		if (musr_sc_uptime() - p.time >= SL_TTL)
			continue;
		p.request = msg.seq;
		p.result = sl_apply(ctx, &p);
		p.mobile = ctx->mobile_mode;
		p.debug = debug_on;
		p.desktop = ctx->desktop_idx;
		p.width = SCREEN_W;
		p.height = SCREEN_H;
		p.windows = ctx->term_slot >= 0;
		for (int j = 0; j < SPRACH_CLIENT_MAX; j++)
			p.windows += ctx->clients[j].slot >= 0;
		m4k_bus_publish(M4K_BUS_TOPIC_SENSELESS, SL_REPLY, &p, sizeof(p), 0);
		ser_puts("[SL] op=");
		print_u32(p.op);
		ser_puts(p.result ? " rejected\n" : " ok\n");
	}
}
