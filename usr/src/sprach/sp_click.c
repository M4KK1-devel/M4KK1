/*
 * M4KK1 4P1 - usr/src/sprach/sp_click.c
 * Description: Sprach window manager module (sp_click.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"
#include <m4k_version.h>

/* ── Click handling ──
 *
 * Fired once per button press edge (the event loop edge-triggers this).
 * Hit-test order: taskbar buttons → terminal chrome → window chrome
 * (topmost first). */

void sprach_handle_click(struct sprach_ctx *ctx)
{
    int hit = 0;

    /* A click on the toast is the way into the history: dismiss the
     * transient copy and open the list where the notice can actually be
     * read.  Checked first — the toast floats above everything. */
    if (ctx->toast_open && ctx->toast_slot >= 0) {
        struct copland_surface *ts = &ctx->shm->surfaces[ctx->toast_slot];
        if (ctx->mouse_x >= (int)ts->x &&
            ctx->mouse_x < (int)ts->x + TOAST_W &&
            ctx->mouse_y >= (int)ts->y &&
            ctx->mouse_y < (int)ts->y + TOAST_H) {
            sprach_toast_hide(ctx);
            sprach_clock_popup_open(ctx, 4, SCREEN_W - CLOCK_POP_W - 8);
            return;
        }
    }

    /* Any click dismisses the Alt+Tab plate before it can land on the
     * surface underneath (the plate is purely informational; the
     * focus change already happened when the chord fired). */
    if (ctx->alt_open)
        sprach_alt_close(ctx);

    /* Click-outside-to-dismiss for the menubar dropdown.  Doing this
     * first keeps every other hit-test unaffected: a click inside the
     * dropdown falls through to the item handler below, anything else
     * closes the menu and then behaves normally. */
    if (ctx->mbmenu_open && ctx->mbmenu_slot >= 0) {
        int inside = ctx->mouse_x >= ctx->mbmenu_x &&
                     ctx->mouse_x < ctx->mbmenu_x + MBMENU_W &&
                     ctx->mouse_y >= MENUBAR_H &&
                     ctx->mouse_y < MENUBAR_H + MBMENU_PAD * 2 +
                                     ctx->mbmenu_n * MBMENU_ITEM_H;
        if (!inside)
            sprach_mbmenu_close(ctx);
    }

            /* ── Menubar hit-test (Week 2 Global Menubar + Mobile Status Bar) ── */
            if (ctx->mouse_y < MENUBAR_H) {
                if (ctx->mobile_mode) {
                    /* Mobile Status Bar: left |V| toggles app menu / desktop,
                     * center/right pulls down Unified Control Center centered in phone. */
                    if (ctx->mouse_x >= 44 && ctx->mouse_x < 172) {
                        sprach_set_mobile_mode(ctx, 0);
                    } else if (ctx->clock_open && ctx->tray_mode == 1) {
                        sprach_clock_popup_close(ctx);
                    } else {
                        sprach_clock_popup_open(ctx, 1,
                                                MOB_VIEW_X + (MOB_VIEW_W - CLOCK_POP_W) / 2);
                    }
                    hit = 1;
                }
                /* Right side: Quick Control icon + Clock (3.jpg & 8.jpg) */
                int clock_x0 = SCREEN_W - SP_CLOCK_ZONE;
                int tray_x0 = clock_x0 - TRAY_W - 6;
                if (!hit && ctx->mouse_x >= tray_x0 && ctx->mouse_x < clock_x0) {
                    if (ctx->clock_open && ctx->tray_mode == 1)
                        sprach_clock_popup_close(ctx);
                    else
                        sprach_clock_popup_open(ctx, 1,
                                                SCREEN_W - CLOCK_POP_W - 8);
                    ser_puts("[SPRACH] unified quick control panel\n");
                    hit = 1;
                }
                if (!hit && ctx->mouse_x >= clock_x0) {
                    if (ctx->clock_open && ctx->tray_mode == 1)
                        sprach_clock_popup_close(ctx);
                    else
                        sprach_clock_popup_open(ctx, 1,
                                                SCREEN_W - CLOCK_POP_W - 8);
                    ser_puts(ctx->clock_open
                        ? "[SPRACH] unified panel open\n"
                        : "[SPRACH] unified panel closed\n");
                    hit = 1;
                }

                /* Geometric |V| brand emblem -> toggle system menu dropdown. */
                if (!hit && ctx->mouse_x >= 4 &&
                    ctx->mouse_x < 36) {
                    sprach_app_menu_toggle(ctx, !ctx->menu_open);
                    sprach_draw_menubar(ctx);
                    hit = 1;
                }

                /* Center 4 virtual desktop dots (direct click switches desktop). */
                if (!hit && SPRACH_DESKTOPS > 1) {
                    int gap = 8, r = 3;
                    int total = SPRACH_DESKTOPS * (2 * r) +
                                (SPRACH_DESKTOPS - 1) * gap;
                    int px = (SCREEN_W - total) / 2;
                    if (ctx->mouse_x >= px - 6 &&
                        ctx->mouse_x < px + total + 6) {
                        int d = (ctx->mouse_x - px) / (2 * r + gap);
                        if (d < 0) d = 0;
                        if (d >= SPRACH_DESKTOPS) d = SPRACH_DESKTOPS - 1;
                        sprach_switch_desktop(ctx, d);
                        hit = 1;
                    }
                }

                /* Global App Menubar titles (3.jpg). */
                if (!hit) {
                    int m, nmb = sprach_mb_title_count(ctx);
                    for (m = 0; m < nmb; m++) {
                        int tx = sprach_mb_title_x(ctx, m);
                        if (ctx->mouse_x >= tx - 7 &&
                            ctx->mouse_x < tx + sprach_mb_title_w(ctx, m) + 7) {
                            sprach_mbmenu_open_at(ctx, m + 1);
                            hit = 1;
                            break;
                        }
                    }
                }
            }

            /* Menubar dropdown items (below the bar). */
            if (!hit && ctx->mbmenu_open && ctx->mbmenu_slot >= 0 &&
                ctx->mouse_x >= ctx->mbmenu_x &&
                ctx->mouse_x < ctx->mbmenu_x + MBMENU_W &&
                ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < MENUBAR_H + MBMENU_PAD * 2 +
                                ctx->mbmenu_n * MBMENU_ITEM_H) {
                int mi = (ctx->mouse_y - MENUBAR_H - MBMENU_PAD) /
                         MBMENU_ITEM_H;
                if (mi >= 0 && mi < ctx->mbmenu_n)
                    sprach_mbmenu_activate(ctx, mi);
                hit = 1;
            }

            /* Clock popup BODY hit-test (below the menubar — outside
             * the y<MENUBAR_H block; inside it this was dead code:
             * popup y >= MENUBAR_H contradicts the enclosing guard). */
            if (!hit && ctx->clock_open && ctx->clock_slot >= 0 &&
                ctx->mouse_x >= ctx->clock_x &&
                ctx->mouse_x < ctx->clock_x + CLOCK_POP_W &&
                ctx->mouse_y >= ctx->clock_y &&
                ctx->mouse_y < ctx->clock_y +
                    (int)ctx->shm->surfaces[ctx->clock_slot].h) {
                /* Settings swatches: apply the clicked theme and
                 * force a full repaint (wallpaper + chrome).
                 * Bluetooth panel: clicking the radio line toggles
                 * the software radio state. */
                int lx = ctx->mouse_x - ctx->clock_x;
                int ly = ctx->mouse_y - ctx->clock_y;
                if (ctx->tray_mode == 3) {
                    if (ly >= 24 && ly < 40) {
                        ctx->bt_on = !ctx->bt_on;
                        sprach_cfg_save(ctx);
                        sprach_draw_menubar(ctx);
                        sprach_draw_clock_popup(ctx);
                        ser_puts(ctx->bt_on
                            ? "[SPRACH] bluetooth radio ON\n"
                            : "[SPRACH] bluetooth radio OFF\n");
                    }
                    hit = 1;
                } else if (ctx->tray_mode == 1 || ctx->tray_mode == 4) {
                    /* Week 2 Unified Quick Control + Notification + Now Playing panel (8.jpg) */
                    int track_w = CLOCK_POP_W - 20;
                    if (ly >= 33 && ly < 53) {
                        /* Brightness slider */
                        int v = (lx - 10) * 100 / (track_w > 0 ? track_w : 1);
                        if (v < 10) v = 10;
                        if (v > 100) v = 100;
                        ctx->brightness = (int)m4k_brightness_set((uint32_t)v);
                        sprach_draw_clock_popup(ctx);
                    } else if (ly >= 58 && ly < 78) {
                        /* Sound slider */
                        int v = (lx - 10) * 100 / (track_w > 0 ? track_w : 1);
                        if (v < 0) v = 0;
                        if (v > 100) v = 100;
                        ctx->vol_level = v;
                        (void)m4k_audio_set_vol((uint32_t)v, (uint32_t)v);
                        (void)m4k_audio_set_mute(v == 0);
                        (void)m4k_media_send_cmd(M4K_MEDIA_CMD_SET_VOL, (uint32_t)v);
                        sprach_cfg_save(ctx);
                        sprach_draw_clock_popup(ctx);
                    } else if (ly >= 84 && ly < 108) {
                        if (lx >= 10 && lx < 146) {
                            sprach_notify(ctx, "WLAN", "eth0 active (10.0.2.15)");
                            sprach_draw_clock_popup(ctx);
                        } else if (lx >= 152 && lx < 180) {
                            sprach_clock_popup_close(ctx);
                            sprach_take_screenshot(ctx);
                        } else if (lx >= 185 && lx < 213) {
                            sprach_clock_popup_close(ctx);
                            sprach_overlay_open(ctx, OVERLAY_BYPASS);
                        } else if (lx >= 218 && lx < 246) {
                            shm_set_ui_theme(shm_ui_theme() ? COPLAND_THEME_LIGHT
                                                            : COPLAND_THEME_DARK);
                            sprach_draw_menubar(ctx);
                            sprach_draw_taskbar(ctx);
                            sprach_draw_clock_popup(ctx);
                        }
                    } else if (ly >= 114 && ly < 138) {
                        if (lx >= 10 && lx < 178) {
                            struct m4k_power_set_req preq;
                            memset(&preq, 0, sizeof(preq));
                            ctx->bt_on = !ctx->bt_on;
                            preq.mask = M4K_PWR_SET_BT;
                            preq.bt_enabled = ctx->bt_on ? 1u : 0u;
                            (void)m4k_power_set_state(&preq);
                            sprach_cfg_save(ctx);
                            sprach_draw_clock_popup(ctx);
                        } else if (lx >= 184 && lx < 246) {
                            ctx->dnd_on = !ctx->dnd_on;
                            sprach_draw_clock_popup(ctx);
                        }
                    } else if (ly >= 144 && ly < 170) {
                        if (lx >= 10 && lx < 90) {
                            sprach_clock_popup_close(ctx);
                            sprach_app_panel_toggle(ctx, 1, APP_PANEL_SESSIONS);
                        } else if (lx >= 95 && lx < 123) {
                            /* Sleep */
                            sprach_clock_popup_close(ctx);
                            (void)m4k_power_sleep(200u);
                            sprach_overlay_open(ctx, OVERLAY_LOCK);
                        } else if (lx >= 126 && lx < 154) {
                            /* Lock */
                            sprach_clock_popup_close(ctx);
                            sprach_overlay_open(ctx, OVERLAY_LOCK);
                        } else if (lx >= 157 && lx < 185) {
                            sprach_notify(ctx, "System Update", "Update service unavailable");
                        } else if (lx >= 188 && lx < 216) {
                            /* Reboot */
                            m4k_power_reboot();
                        } else if (lx >= 219 && lx < 247) {
                            /* Shutdown */
                            m4k_power_shutdown();
                        }
                    } else if (ly >= 380 && ly < 462) {
                        /* Mini Now Playing controls */
                        struct m4k_bus_media_state media;
                        if (ly >= 430 && !m4k_media_get_state(&media) && media.active) {
                            if (lx >= 16 && lx < 54) {
                                sprach_clock_popup_close(ctx);
                                int pid = musr_sc_fork();
                                if (pid == 0) {
                                    m4k_spawn("/bin/mpl4yer", 0);
                                    m4k_exit(1);
                                }
                            } else if (lx >= 60 && lx < 100) {
                                (void)m4k_media_send_cmd(M4K_MEDIA_CMD_PREV, 0u);
                            } else if (lx >= 104 && lx < 148) {
                                ctx->np_playing = !ctx->np_playing;
                                (void)m4k_media_send_cmd(M4K_MEDIA_CMD_TOGGLE, 0u);
                            } else if (lx >= 152 && lx < 194) {
                                (void)m4k_media_send_cmd(M4K_MEDIA_CMD_NEXT, 0u);
                            } else if (lx >= 200 && lx < 240) {
                                ctx->vol_level = ctx->vol_level > 0 ? 0 : 50;
                                (void)m4k_audio_set_vol((uint32_t)ctx->vol_level,
                                                        (uint32_t)ctx->vol_level);
                                (void)m4k_audio_set_mute(ctx->vol_level == 0);
                            }
                            sprach_draw_clock_popup(ctx);
                        }
                    }
                    hit = 1;
                } else {
                    hit = 1;   /* swallow clicks inside the popup */
                }
            } else if (!hit && ctx->clock_open) {
                /* Click-outside-to-dismiss, same rule the menubar
                 * dropdown has always followed.  The `!hit` guard is
                 * essential: opening the popup from the menubar glyph
                 * sets hit=1, and without it this branch closed the
                 * popup in the very click that opened it. */
                sprach_clock_popup_close(ctx);
            }

            /* App-menu items (when the dropdown is open) — also moved
             * out of the y<MENUBAR_H block (items are BELOW it). */
            if (!hit && ctx->menu_open && ctx->menu_slot >= 0 &&
                ctx->mouse_x >= APP_MENU_X &&
                ctx->mouse_x < APP_MENU_X + APP_MENU_W &&
                ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < MENUBAR_H + APP_MENU_H) {
                int item = (ctx->mouse_y - MENUBAR_H) / APP_MENU_ITEM_H;
                if (item >= 0 && item < APP_MENU_ITEMS)
                    sprach_app_menu_activate(ctx, item);
                hit = 1;
            }

            /* Menubar dropdowns: a click anywhere outside them
             * dismisses them.  Neither the brand menu nor the
             * Window/Desktop/Help dropdown had this branch, so both
             * stayed on screen after a click on the desktop -- the one
             * behaviour a menu absolutely has to get right.  The click
             * is swallowed (hit = 1) rather than falling through to
             * whatever sits underneath: dismissing a menu must not also
             * press the thing behind it, same as macOS. */
            if (!hit && (ctx->menu_open || ctx->mbmenu_open)) {
                sprach_dismiss_popups(ctx, POP_KEEP_NONE);
                hit = 1;
            }

            /* About/Preferences panel: clicks inside either hit a
             * control (Preferences rows) or are swallowed; clicks
             * anywhere else close it (click-outside-to-dismiss). */
            if (!hit && ctx->panel_open && ctx->panel_slot >= 0) {
                int px = ctx->shm->surfaces[ctx->panel_slot].x;
                int py = ctx->shm->surfaces[ctx->panel_slot].y;
                if (ctx->mouse_x >= px &&
                    ctx->mouse_x < px + APP_PANEL_W &&
                    ctx->mouse_y >= py &&
                    ctx->mouse_y < py + APP_PANEL_H) {
                    if (ctx->panel_mode == APP_PANEL_ABOUT) {
                        int alx = ctx->mouse_x - px;
                        int aly = ctx->mouse_y - py;
                        if (alx >= 52 && alx < 188) {
                            if (aly >= 98 && aly < 118) {
                                /* Copy version (8.jpg) */
                                static const char ver_clip[] = "M4KK1 " M4K_VERSION_LABEL;
                                m4k_clipboard_set(ver_clip, sizeof(ver_clip) - 1,
                                                  "text/plain");
                                sprach_notify(ctx, "About M4KK1",
                                              "Copied: " M4K_VERSION_LABEL);
                            } else if (aly >= 124 && aly < 144) {
                                sprach_app_panel_toggle(ctx, 0, 0);
                                sprach_notify(ctx, "System Update", "Update service unavailable");
                            } else if (aly >= 150 && aly < 170) {
                                /* More info -> /bin/info */
                                sprach_app_panel_toggle(ctx, 0, 0);
                                int pid = musr_sc_fork();
                                if (pid == 0) {
                                    m4k_spawn("/bin/info", 0);
                                    m4k_exit(1);
                                }
                            }
                        }
                    } else if (ctx->panel_mode == APP_PANEL_PREFS)
                        sprach_prefs_click(ctx, ctx->mouse_x - px,
                                           ctx->mouse_y - py);
                    else if (ctx->panel_mode == APP_PANEL_SESSIONS)
                        sprach_sessions_click(ctx, ctx->mouse_x - px,
                                              ctx->mouse_y - py);
                    hit = 1;
                } else {
                    sprach_app_panel_toggle(ctx, 0, 0);
                    hit = 1;
                }
            }

            /* Launchpad overlay hit-test (covers the work area) */
            if (!hit && ctx->lp_open && ctx->lp_slot >= 0 &&
                ctx->mouse_x >= 0 && ctx->mouse_x < SCREEN_W &&
                ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < MENUBAR_H + LP_H) {
                sprach_launchpad_activate(ctx);
                hit = 1;
            }

            /* Mobile Shell bottom gesture pill -> Coverflow App Switcher / Launchpad */
            if (!hit && ctx->mobile_mode && !ctx->alt_open &&
                ctx->mouse_y >= SCREEN_H - TASKBAR_H &&
                ctx->mouse_y < SCREEN_H &&
                ctx->mouse_x >= MOB_VIEW_X &&
                ctx->mouse_x < MOB_VIEW_X + MOB_VIEW_W) {
                int slots[SPRACH_CLIENT_MAX + 1];
                int n = sprach_alt_entries(ctx, slots, SPRACH_CLIENT_MAX + 1);
                sprach_overlay_open(ctx, n > 0 ? OVERLAY_COVERFLOW : OVERLAY_LAUNCHPAD);
                hit = 1;
            }

            /* Alt+Tab bottom pill bar hit-test (active only while Alt+Tab open) */
            if (!hit && ctx->alt_open &&
                ctx->mouse_y >= SCREEN_H - TASKBAR_H &&
                ctx->mouse_y < SCREEN_H) {
                int de = sprach_dock_hit(ctx, ctx->mouse_x, ctx->mouse_y);
                if (de >= 0 && de < ctx->alt_n) {
                    int target_slot = ctx->alt_slot[de];
                    sprach_alt_close(ctx);
                    sprach_overlay_focus_slot(ctx, target_slot);
                    hit = 1;
                }
            }

            /* Terminal window chrome hit-test (client window; typically
             * topmost when raised) */
            if (!hit && ctx->term_slot >= 0 && !ctx->term_hidden) {
                struct copland_surface *ts =
                    &ctx->shm->surfaces[ctx->term_slot];
                if (ctx->mouse_x >= ts->x &&
                    ctx->mouse_x < ts->x + ts->w &&
                    ctx->mouse_y >= ts->y &&
                    ctx->mouse_y < ts->y + TERM_TITLE_H) {
                    sprach_handle_terminal_click(ctx, ts->x, ts->y,
                                                 ts->w, ts->h,
                                                 ctx->mouse_x - ts->x,
                                                 ctx->mouse_y - ts->y);
                    hit = 1;
                } else if (!ctx->term_maximized &&
                           (ts->flags & COPLAND_SURF_RESIZABLE) &&
                           ctx->mouse_x >= ts->x + ts->w - 14 &&
                           ctx->mouse_x < ts->x + ts->w &&
                           ctx->mouse_y >= ts->y + ts->h - 14 &&
                           ctx->mouse_y < ts->y + ts->h) {
                    ctx->client_resize_slot = ctx->term_slot;
                    ctx->client_resize_dw = (ts->x + ts->w) - ctx->mouse_x;
                    ctx->client_resize_dh = (ts->y + ts->h) - ctx->mouse_y;
                    ser_puts("[SPRACH] TERM RESIZE START\n");
                    hit = 1;
                }
            }

            /* Window chrome hit-test (topmost window first) */
            if (!hit) {
                for (int i = SPRACH_WINDOW_COUNT - 1; i >= 0; i--) {
                    struct sprach_window *w = &ctx->wins[i];
                    if (w->slot < 0 || w->hidden)
                        continue;
                    int cw = w->maximized ? SCREEN_W : w->w;
                    int ch = w->maximized ? WORK_AREA_H : w->h;

                    /* Resize grip: bottom-right 16×16 corner plus the right / bottom edge strips of a
                     * non-maximized window, checked BEFORE the title
                     * bar so a grip always wins over a drag.  The left
                     * edge strip and the two top corners are grips too;
                     * the middle of the top edge is not, so the title
                     * bar keeps its move drag. */
                    if (!w->maximized &&
                        ctx->mouse_x >= w->x - 1 &&
                        ctx->mouse_x < w->x + cw + 1 &&
                        ctx->mouse_y >= w->y - 1 &&
                        ctx->mouse_y < w->y + ch + 1) {
                        int lx_e = ctx->mouse_x < w->x + 16;
                        int rx_e = ctx->mouse_x >= w->x + cw - 16;
                        int ty_e = ctx->mouse_y < w->y + 16;
                        int by_e = ctx->mouse_y >= w->y + ch - 16;
                        int axis = -1;
                        if (ty_e && (lx_e || rx_e))
                            axis = lx_e ? 5 : 6;   /* top corners */
                        else if (ctx->mouse_y >= w->y + SPRACH_TITLE_H &&
                                 lx_e)
                            axis = by_e ? 7 : 3;   /* left / bottom-left */
                        else if (ctx->mouse_y >= w->y + SPRACH_TITLE_H &&
                                 (rx_e || by_e))
                            axis = (rx_e && by_e) ? 0 : (rx_e ? 1 : 2);
                        if (axis >= 0) {
                            ctx->resize_win = i;
                            ctx->resize_axis = axis;
                            ctx->resize_dw =
                                w->x + w->w - ctx->mouse_x;
                            ctx->resize_dh =
                                w->y + w->h - ctx->mouse_y;
                            ctx->resize_dl = ctx->mouse_x - w->x;
                            ctx->resize_dt = ctx->mouse_y - w->y;
                            ctx->active = i;
                            sprach_raise_window(ctx, i);
                            ser_puts("[SPRACH] RESIZE START\n");
                            hit = 1;
                            break;
                        }
                    }

                    if (ctx->mouse_x >= w->x && ctx->mouse_x < w->x + cw &&
                        ctx->mouse_y >= w->y && ctx->mouse_y < w->y + SPRACH_TITLE_H) {
                        int lx = ctx->mouse_x - w->x;
                        int ly = ctx->mouse_y - w->y;

                        /* Close */
                        if (sprach_ctrl_hit(lx, ly, CTRL_CLOSE_X)) {
                            sprach_win_close(ctx, i);
                            hit = 1;
                            break;
                        }
                        /* Minimize */
                        if (sprach_ctrl_hit(lx, ly, CTRL_MIN_X)) {
                            sprach_win_minimize(ctx, i);
                            hit = 1;
                            break;
                        }
                        /* Maximize / Restore */
                        if (sprach_ctrl_hit(lx, ly, CTRL_MAX_X)) {
                            sprach_win_toggle_max(ctx, i);
                            hit = 1;
                            break;
                        }
                        /* Title bar click → raise */
                        /* Double-click on the title bar toggles
                         * maximize/restore (the classic desktop
                         * idiom).  The latch is per-window and
                         * tick-based, so clicking another window in
                         * between resets the pair. */
                        if (ctx->last_title_win == i &&
                            ctx->tick - ctx->last_title_tick <= 25) {
                            ctx->last_title_win = -1;
                            sprach_win_toggle_max(ctx, i);
                            hit = 1;
                            break;
                        }
                        ctx->last_title_win = i;
                        ctx->last_title_tick = ctx->tick;

                        if (ctx->active != i) {
                            ser_puts("[SPRACH] FOCUS CLICK window ");
                            print_u32((uint32_t)i);
                            ser_puts("\n");
                        }
                        ctx->active = i;
                        sprach_raise_window(ctx, i);
                        /* ...and start a title-bar drag (unless
                         * maximized: dragging a maximized window is
                         * ambiguous — keep it pinned). */
                        if (!w->maximized) {
                            ctx->drag_win = i;
                            ctx->drag_dx = ctx->mouse_x - w->x;
                            ctx->drag_dy = ctx->mouse_y - w->y;
                            ser_puts("[SPRACH] DRAG START\n");
                        }
                        hit = 1;
                        break;
                    }
                }
            }

            /* Foreign client windows (fm / guiapp suite / altr2):
             * non-client-area policy.  Hit-test TOP-MOST first — the
             * top-most non-chrome surface is the only foreign window a
             * click can legitimately land on.  Title-bar band (top 18
             * px, guiapp convention GA_TITLE_H): click = focus+raise
             * (LOG "FOCUS CLICK app"); the red close box (12x12 at
             * w-15..w-3, 3..15 — same geometry ga_chrome draws) asks
             * the client to exit: clear VISIBLE, the client's main
             * loop sees it and quits, freeing its own surface.
             * altr2 (640x460, no close box) only gets focus+raise. */
            if (!hit) {
                int top = -1;
                for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
                    if (ctx->shm->surfaces[i].in_use &&
                        i != ctx->taskbar_slot && i != ctx->menubar_slot)
                        top = i;
                if (top >= 0 && top != ctx->term_slot &&
                    top != ctx->clock_slot && top != ctx->menu_slot &&
                    top != ctx->lp_slot && top != desk_slot &&
                    !sprach_slot_is_ours(ctx, top)) {
                    struct copland_surface *fs = &ctx->shm->surfaces[top];
                    int lx = ctx->mouse_x - (int)fs->x;
                    int ly = ctx->mouse_y - (int)fs->y;
                    if (lx >= 0 && lx < (int)fs->w &&
                        ly >= 0 && ly < (int)fs->h) {
                        int is_ga = 0, has_close = 1;
                        int gapp = ga_slot_app[top];
                        if (gapp < 0)
                            gapp = sprach_app_for_width((int)fs->w);
                        if (gapp >= 0)
                            is_ga = 1;   /* every ga window has traffic lights,
                                          * including altr (CONFIRM_CLOSE) */
                        if (fs->w == FM_SURF_W)
                            is_ga = 1;
                        /* Traffic lights (Apple chrome, top-left).
                         * The old hit box was "the whole top-right
                         * 20 px", which matched the old red box in
                         * the old titlebar; the bar is now light with
                         * close / minimise / zoom on the left, so the
                         * hit geometry follows the dots and the rest
                         * of the titlebar drags.  altr paints the same
                         * dots and opts into CONFIRM_CLOSE so its own
                         * unsaved-changes prompt can intercept this. */
                        if (is_ga && ly < UA_TITLE_H) {
                            if (has_close && lx >= 4 && lx < 24) {
                                struct sprach_client *cc =
                                    sprach_client_by_slot(ctx, top);
                                int closed_now = 1;
                                ser_puts("[SPRACH] APP CLOSE (ask client to exit)\n");
                                if (cc) {
                                    closed_now = sprach_client_close(ctx, cc);
                                } else {
                                    fs->flags &= ~COPLAND_SURF_VISIBLE;
                                    fs->flags |= COPLAND_SURF_CLOSED;
                                    ctx->shm->dirty = 1;
                                }
                                /* Hand focus to the next window NOW for
                                 * an immediate close.  A CONFIRM_CLOSE
                                 * client keeps its window and its key
                                 * mailbox until it has answered the
                                 * prompt. */
                                if (closed_now) {
                                    focus_fg_slot = -1;
                                    sprach_focus_fallback(ctx);
                                }
                            } else if (has_close && lx >= 23 && lx < 37) {
                                /* Yellow: minimise.  Real behaviour —
                                 * the surface goes invisible and the
                                 * dock keeps a running dot. */
                                struct sprach_client *mc =
                                    sprach_client_by_slot(ctx, top);
                                if (mc)
                                    sprach_client_minimize(ctx, mc);
                            } else if (has_close && lx >= 39 && lx < 53) {
                                /* Green: zoom.  Client buffers are
                                 * fixed-size, so "fill the screen"
                                 * would read past a client's pixels;
                                 * zoom therefore re-centres the
                                 * window in the work area, which is
                                 * the classic non-resizable-window
                                 * behaviour.  Documented in
                                 * ui-apple-design.md §5. */
                                fs->x = (SCREEN_W - (int)fs->w) / 2;
                                fs->y = WORK_AREA_Y +
                                        (WORK_AREA_H - (int)fs->h) / 2;
                                sprach_desktop_paint(ctx);
                                ctx->shm->dirty = 1;
                                ser_puts("[SPRACH] APP ZOOM (recentre)\n");
                            } else {
                                ser_puts("[SPRACH] FOCUS CLICK app ");
                                print_u32((uint32_t)fs->w);
                                ser_puts("x");
                                print_u32((uint32_t)fs->h);
                                ser_puts("\n");
                                sprach_focus_foreign(ctx, top);
                                top = focus_fg_slot;
                                if (top < 0)
                                    return;
                                ctx->client_drag_slot = top;
                                ctx->client_drag_dx = lx;
                                ctx->client_drag_dy = ly;
                                ser_puts("[SPRACH] CLIENT DRAG START\n");
                            }
                            hit = 1;
                        } else if ((fs->flags & COPLAND_SURF_RESIZABLE) &&
                                   lx >= (int)fs->w - 14 && ly >= (int)fs->h - 14) {
                            /* M2: Bottom-right 14x14 corner resize grip */
                            sprach_focus_foreign(ctx, top);
                            top = focus_fg_slot;
                            if (top < 0)
                                return;
                            fs = &ctx->shm->surfaces[top];
                            ctx->client_resize_slot = top;
                            ctx->client_resize_dw = ((int)fs->x + (int)fs->w) - ctx->mouse_x;
                            ctx->client_resize_dh = ((int)fs->y + (int)fs->h) - ctx->mouse_y;
                            ser_puts("[SPRACH] CLIENT RESIZE START\n");
                            hit = 1;
                        }
                    }
                }
            }

            /* FM client window: forward the click (window-local) into
             * the FM mailbox.  Double click = two presses within 25
             * ticks (~0.5 s) inside the FM surface. */
            if (!hit) {
                int top = -1;
                for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
                    if (ctx->shm->surfaces[i].in_use &&
                        i != ctx->taskbar_slot && i != ctx->menubar_slot)
                        top = i;
                if (top >= 0 && ctx->shm->surfaces[top].w == FM_SURF_W &&
                    top != ctx->term_slot && top != ctx->clock_slot &&
                    top != ctx->menu_slot && top != ctx->lp_slot) {
                    struct copland_surface *fs = &ctx->shm->surfaces[top];
                    int lx = ctx->mouse_x - (int)fs->x;
                    int ly = ctx->mouse_y - (int)fs->y;
                    if (lx >= 0 && lx < (int)fs->w &&
                        ly >= 0 && ly < (int)fs->h) {
                        static uint32_t last_fm_click_tick = 0;
                        static int last_fm_click_x = -99, last_fm_click_y = -99;
                        int dbl = (ctx->tick - last_fm_click_tick <= 25) &&
                                  (lx > last_fm_click_x - 6 &&
                                   lx < last_fm_click_x + 6) &&
                                  (ly > last_fm_click_y - 6 &&
                                   ly < last_fm_click_y + 6);
                        last_fm_click_tick = ctx->tick;
                        last_fm_click_x = lx;
                        last_fm_click_y = ly;
                        volatile struct sprach_fm_mailbox *mb =
                            (volatile struct sprach_fm_mailbox *)
                                FM_MAILBOX_BASE;
                        if (mb->magic == FM_MAILBOX_MAGIC) {
                            unsigned char code = dbl ? 0xF2 : 0xF1;
                            for (int b = 0; b < 3; b++) {
                                unsigned char v = b == 0 ? code
                                              : (b == 1 ? (unsigned char)lx
                                                        : (unsigned char)ly);
                                uint32_t next =
                                    (mb->write_idx + 1) % FM_MAILBOX_SIZE;
                                if (next == mb->read_idx)
                                    break;   /* ring full */
                                mb->buf[mb->write_idx] = v;
                                mb->write_idx = next;
                            }
                        }
                        hit = 1;
                    }
                }
            }

            /* Desktop icon hit-test: LAST resort — only clicks that
             * fell through every panel, menu, window and client
             * surface reach the desktop icons (they sit on the
             * wallpaper, under all floating chrome). */
            if (!hit && ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < SCREEN_H - TASKBAR_H) {
                hit = sprach_desktop_click(ctx);
            }
}
