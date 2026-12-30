/* M4KK1 4P1 - Sprach host regression tests, 2026-12-29. */
#include <assert.h>
#include <stdlib.h>
#include "../../usr/src/sprach/sprach_int.h"
#include "../../usr/src/lib/senseless.h"

int desk_slot = 0, focus_fg_slot = -1;
int16_t ga_slot_app[COPLAND_MAX_SURFACES];
uint32_t focus_seen_mask;
static int gui, terminal, overlay, files, received, queued;
static struct copland_shm shared;
static struct sprach_ctx wm;

/* Simulate the keyboard queue and client mailboxes without guest syscalls. */
static int next_event(struct m4k_keyboard_event *ev) {
	if (!queued)
		return 0;
	queued--;
	ev->ascii_char = 'x';
	ev->modifiers = 0;
	return 1;
}

#define m4k_get_keyboard_event next_event
#define ser_puts(...) ((void)0)
#define m4k_exit(...) assert(0)
#define sprach_launchpad_key(...) (++overlay)
#define sprach_ga_key(...) (++gui, wm.term_slot < 0)
#define sprach_terminal_key(ctx, key) (terminal++, received = (key))
#define sprach_fm_key(ctx, key) (files++, received = (key), 1)
#define sprach_rmenu_key_nav(...) 0
#define sprach_clock_popup_close(ctx) ((ctx)->clock_open = 0)
#define sp_sl_debug(...) assert(0)
#define sprach_alt_tab(...) assert(0)
#define sprach_show_desktop(...) assert(0)
#define sprach_launch_fm(...) assert(0)
#define sprach_overlay_open(...) assert(0)
#define sprach_overlay_close(...) assert(0)
#define sprach_clock_popup_open(...) assert(0)
#define sprach_set_mobile_mode(...) assert(0)
#define sprach_headless_duress_terminal(...) assert(0)
#define sprach_spawn_terminal(...) assert(0)
#define sprach_switch_desktop(...) assert(0)
#define sprach_dock_activate(...) assert(0)
#define sprach_mbmenu_close(...) assert(0)
#define sprach_app_menu_toggle(...) assert(0)
#define sprach_wmenu_toggle(...) assert(0)
#define sprach_app_panel_toggle(...) assert(0)
#include "../../usr/src/sprach/sp_input.c"
#include "../../usr/src/sprach/sp_stack.c"
#include "../../usr/src/sprach/sprach_mode_stack.c"

/** A consumed event never reaches a second destination. */
static void test_keys(void) {
	wm.term_slot = -1;
	wm.clock_open = 1;
	sp_dispatch_key(&wm, 27, 0);
	assert(!wm.clock_open && !gui && !files);
	sp_dispatch_key(&wm, 27, 0);
	assert(gui == 1 && !files);
	wm.lp_open = 1;
	wm.overlay_mode = OVERLAY_LOCK;
	sp_dispatch_key(&wm, 3, M4K_MOD_ALT);
	sp_dispatch_key(&wm, 'x', 0);
	assert(overlay == 1 && gui == 1);
	wm.lp_open = 0;
	queued = 35;
	assert(sp_poll_keys(&wm) == 32 && queued == 3);
	assert(sp_poll_keys(&wm) == 3 && gui == 36);
	wm.term_slot = 2;
	shared.surfaces[2].in_use = 1;
	shared.surfaces[2].buffer_ptr = 42;
	shared.surfaces[2].flags = COPLAND_SURF_VISIBLE;
	sp_dispatch_key(&wm, 'C', M4K_MOD_CTRL);
	assert(terminal == 1 && received == 3);
	wm.term_desktop = 1;
	sp_dispatch_key(&wm, 'L', M4K_MOD_CTRL);
	assert(terminal == 1 && files == 1 && received == 12);
}

/** Exercise both relocation paths with live menu, focus and switcher state. */
static void test_slots(void) {
	int high = 6;
	wm.clients[0].slot = wm.client_drag_slot = focus_fg_slot = 4;
	wm.mbmenu_slot = 5;
	wm.alt_n = 2;
	wm.alt_slot[0] = 4;
	wm.alt_slot[1] = -1;
	shared.surfaces[4].in_use = shared.surfaces[5].in_use = 1;
	shared.surfaces[4].buffer_ptr = 123;
	shared.surfaces[4].flags = COPLAND_SURF_VISIBLE;
	shared.surfaces[5].buffer_ptr = 321;
	shared.surfaces[5].flags = COPLAND_SURF_VISIBLE | COPLAND_SURF_CHROME;
	assert(sp_front_window(&wm) == 4);
	shared.surfaces[4].flags = 0;
	assert(sp_front_window(&wm) == 2);
	ga_slot_app[4] = 8;
	ga_slot_app[5] = -1;
	wm.sd_surf_mask = 1u << 4;
	sprach_raise_surface(&wm, 4);
	assert(!shared.surfaces[4].in_use && shared.surfaces[high].buffer_ptr == 123);
	assert(focus_fg_slot == high && wm.client_drag_slot == high);
	assert(wm.clients[0].slot == high && wm.alt_slot[0] == high);
	assert(wm.sd_surf_mask == (1u << high) && ga_slot_app[high] == 8);
	/* Fill the suffix so a panel must rotate past multiple clients. */
	for (int i = high + 1; i < COPLAND_MAX_SURFACES; i++) {
		shared.surfaces[i].in_use = 1;
		shared.surfaces[i].buffer_ptr = 1000 + i;
	}
	shared.surfaces[high + 1].flags = COPLAND_SURF_VISIBLE;
	shared.surfaces[high + 2].flags = COPLAND_SURF_VISIBLE;
	assert(sp_front_window(&wm) == high + 2);
	sprach_raise_surface(&wm, 5);
	assert(wm.mbmenu_slot == COPLAND_MAX_SURFACES - 1 && wm.clients[0].slot == 5);
	assert(sp_front_window(&wm) == high + 1);
	assert(shared.surfaces[high + 1].buffer_ptr == 1000 + high + 2);
	assert(wm.alt_slot[0] == 5 && wm.alt_slot[1] == -1);
	assert(wm.client_drag_slot == 5 && focus_fg_slot == 5);
	assert(ga_slot_app[5] == 8 && ga_slot_app[wm.mbmenu_slot] == -1);
	assert(wm.sd_surf_mask == (1u << 5) && shared.surfaces[5].buffer_ptr == 123);
}

/** Verify stable order and slot bindings on dense and sparse stacks. */
static void test_order(void) {
	srand(42);
	for (int n = 0; n < 25000; ++n) {
		memset(&shared, 0, sizeof shared);
		memset(&wm, 0, sizeof wm);
		wm.shm = &shared;
		wm.menubar_slot = 7;
		wm.taskbar_slot = 9;
		int raised = 1 + rand() % (COPLAND_MAX_SURFACES - 1);
		if (raised == 7 || raised == 9)
			raised = 4;
		int order[COPLAND_MAX_SURFACES], size = 0;
		for (int i = 1; i < COPLAND_MAX_SURFACES; i++) {
			if (i == 7 || i == 9)
				continue;
			if (i != raised && (n % 3) && rand() % 3 == 0)
				continue;
			shared.surfaces[i].in_use = 1;
			shared.surfaces[i].buffer_ptr = i;
			wm.clients[i].slot = i;
			ga_slot_app[i] = i;
			if (i != raised)
				order[size++] = i;
		}
		order[size++] = raised;
		sprach_raise_surface(&wm, raised);
		int k = 0;
		for (int i = 1; i < COPLAND_MAX_SURFACES; i++) {
			if (!shared.surfaces[i].in_use)
				continue;
			assert(k < size);
			assert(shared.surfaces[i].buffer_ptr == order[k]);
			assert(wm.clients[order[k]].slot == i);
			assert(ga_slot_app[i] == order[k]);
			k++;
		}
		assert(k == size);
	}
}

/** Validate the visibility boundary, extension and executable table. */
static void test_senseless(void) {
	struct sl_app app;
	assert(sl_app_entry(&app, "Desk.d", 0));
	assert(!sl_app_entry(&app, "Desk.d", 1));
	assert(sl_app_entry(&app, "Dual.u", 1));
	assert(!musr_strcmp(app.path, "/export/apps/Dual.u"));
	assert(!musr_strcmp(app.name, "Dual"));
	assert(!sl_app_entry(&app, "../bad.u", 0));
	assert(!sl_app_entry(&app, ".pending-2", 0));
	assert(!sl_app_entry(&app, "1234567890123.u", 0));
	unsigned char hdr[72] = {'M','4','P','G',64,0,0,0,100,0,0,0,1};
	assert(sl_target(hdr,64) == SL_DESKTOP);
	hdr[4] = 72;
	assert(!sl_target(hdr,72));
	memcpy(hdr+64, "SL01", 4);
	hdr[68] = 3;
	assert(sl_target(hdr,72) == SL_BOTH);
	assert(!sl_target(hdr,71));
	hdr[68] = 2;
	assert(!sl_target(hdr,72));
	hdr[68] = 3;
	hdr[11] = 1;
	assert(!sl_target(hdr,72));
	unsigned char elf[84] = {127,'E','L','F',1,1,1,[16]=2,[18]=3,
		[20]=1,[28]=52,[40]=52,[42]=32,[44]=1};
	assert(sl_elf(elf,84));
	assert(!sl_elf(elf,83));
	elf[18] = 62;
	assert(!sl_elf(elf,84));
}

int main(void) {
	test_senseless();
	wm.shm = &shared;
	sprach_mode_init(&wm);
	sprach_mode_key(&wm, ' ');
	assert(wm.active == -1);
	test_keys();
	test_slots();
	test_order();
	return 0;
}
