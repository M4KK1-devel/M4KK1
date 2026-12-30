/*
 * ==== ALTR2 main.c — surface claim + event loop ====
 * M4KK1 4P1 - usr/src/cmd/altr/main.c
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "altr.h"
#include "../../lib/ui_apple.h"

static volatile struct al_mailbox *al_mb =
    (volatile struct al_mailbox *)AL_MB_ADDR;

void altr_load(const char *path)
{
    struct al_doc *d = al_doc_open(path);
    if (d)
        S.cur_doc = (int)(d - S.docs);
}

/* Consume View Source handoff (/tmp/.m4_altr_open containing "path:line") */
static int altr_poll_open_handoff(void)
{
    int fd = musr_sc_open("/tmp/.m4_altr_open", O_RDONLY);
    if (fd < 0)
        return 0;
    char buf[160];
    int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
    musr_sc_close(fd);
    musr_sc_unlink("/tmp/.m4_altr_open");
    if (n <= 0)
        return 0;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
        n--;
    buf[n] = '\0';
    if (n == 0)
        return 0;

    int line_no = 0;
    int colon = -1;
    for (int i = n - 1; i >= 0; i--) {
        if (buf[i] == ':') {
            colon = i;
            break;
        }
        if (buf[i] < '0' || buf[i] > '9')
            break;
    }
    if (colon > 0) {
        line_no = musr_atoi(buf + colon + 1);
        buf[colon] = '\0';
    }
    altr_load(buf);
    struct al_doc *d = al_cur();
    if (d && line_no > 0) {
        int ln = line_no - 1;
        if (ln >= d->nlines)
            ln = d->nlines > 0 ? d->nlines - 1 : 0;
        d->cur_line = ln;
        d->cur_col = 0;
        al_scroll(d);
    }
    ser_puts("[ALTR2] View Source opened: ");
    ser_puts(buf);
    ser_puts("\n");
    return 1;
}

void altr_save_cur(void)
{
    struct al_doc *d = al_cur();
    if (!d) return;
    if (!d->path[0]) {
        musr_strncpy(S.status, "no file name (Ctrl+O: open <path>)",
                     sizeof(S.status) - 1);
        S.status_col = C_MSG_ERR;
        return;
    }
    if (al_save(d, d->path) == 0) {
        musr_strncpy(S.status, "saved", sizeof(S.status) - 1);
        S.status_col = C_MSG_OK;
        ser_puts("[ALTR2] saved ");
        ser_puts(d->path);
        ser_puts("\n");
    } else {
        musr_strncpy(S.status, "save failed", sizeof(S.status) - 1);
        S.status_col = C_MSG_ERR;
    }
}

/* Give the surface back on the way out.
 *
 * An app that just calls m4k_exit() leaves its surface allocated and
 * VISIBLE: Copland keeps compositing stale pixels, so a closed editor
 * stays on screen looking frozen (the WM's close path sets
 * COPLAND_SURF_CLOSED and the reaper destroys it, but a self-initiated
 * exit goes around the WM entirely).  Same contract clock_gui follows. */
static void altr_release_surface(void)
{
    struct copland_shm *shm = copland_shm_get();

    if (!shm)
        return;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        /* Match by buffer, not by the slot cached at startup: raise
         * relocates surfaces, and destroying somebody else's window on
         * exit would be far worse than leaking our own. */
        if (!shm->surfaces[i].in_use ||
            shm->surfaces[i].buffer_ptr != (uint32_t)(uintptr_t)al_buf)
            continue;
        if (copland_cmd_push(shm, COPLAND_CMD_DESTROY_SURFACE, i,
                             0, 0, 0, 0, 0) != 0) {
            shm->surfaces[i].in_use = 0;
            if (shm->surface_count > 0)
                shm->surface_count--;
        }
        shm->dirty = 1;
        return;
    }
}

/* Does any buffer hold edits that are not on disk? */
int altr_any_dirty(void)
{
    for (int i = 0; i < AL_MAX_DOCS; i++)
        if (S.docs[i].in_use && S.docs[i].dirty)
            return 1;
    return 0;
}

void altr_confirm_open(int kind, int doc)
{
    S.confirm_kind = kind;
    S.confirm_doc = doc;
}

/* Finish whatever the prompt was gating.  Called only after the buffer
 * is known to be safe (saved or explicitly discarded). */
static void altr_confirm_proceed(void)
{
    int kind = S.confirm_kind;
    int doc = S.confirm_doc;

    S.confirm_kind = 0;
    if (kind == 2) {
        al_doc_close(doc);
        musr_strncpy(S.status, "tab closed", sizeof(S.status) - 1);
        S.status_col = C_MSG_OK;
        return;
    }
    S.docs[doc].dirty = 0;
    ser_puts("[ALTR2] exit\n");
    altr_release_surface();
    m4k_exit(0);
}

/* Keyboard-only prompt, matching the rest of this editor (it never took
 * pointer input).  Returns 1 when the key belonged to the dialog. */
int altr_confirm_key(unsigned char ch)
{
    struct al_doc *d;
    int keep;

    if (!S.confirm_kind)
        return 0;
    d = &S.docs[S.confirm_doc];
    if (!d->in_use) {
        S.confirm_kind = 0;
        return 1;
    }
    if (ch == 's' || ch == 'S' || ch == 0x0D || ch == 0x0A) {
        /* Save first; a failure (e.g. an Untitled buffer with no path)
         * must NOT close the dialog, or the edits are gone anyway. */
        keep = S.cur_doc;
        S.cur_doc = S.confirm_doc;
        altr_save_cur();
        S.cur_doc = keep;
        if (d->dirty) {
            musr_strncpy(S.status, "save failed - pick a path with Ctrl+O",
                         sizeof(S.status) - 1);
            S.status_col = C_MSG_ERR;
            return 1;
        }
        altr_confirm_proceed();
        return 1;
    }
    if (ch == 'd' || ch == 'D' || ch == 'n' || ch == 'N') {
        altr_confirm_proceed();
        return 1;
    }
    if (ch == 0x1B || ch == 'c' || ch == 'C') {
        S.confirm_kind = 0;
        musr_strncpy(S.status, "canceled", sizeof(S.status) - 1);
        S.status_col = C_MSG_OK;
        return 1;
    }
    return 1;      /* swallow everything else while modal */
}

void altr_quit(void)
{
    if (!S.confirm_kind && altr_any_dirty()) {
        /* Ask about the buffer that actually has edits, not whichever
         * tab happens to be focused. */
        for (int i = 0; i < AL_MAX_DOCS; i++)
            if (S.docs[i].in_use && S.docs[i].dirty) {
                altr_confirm_open(1, i);
                return;
            }
    }
    ser_puts("[ALTR2] exit\n");
    altr_release_surface();
    m4k_exit(0);
}

/* The WM sets CLOSED on a traffic-light click.  A CONFIRM_CLOSE client
 * must acknowledge it by clearing the bit (otherwise Sprach reaps the
 * surface after 60 frames) and show its own prompt.  Returns 1 when a
 * prompt was opened and the caller should repaint. */
static int altr_handle_close_request(struct copland_shm *shm, int *slot)
{
    struct copland_surface *sf = NULL;

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (shm->surfaces[i].in_use &&
            shm->surfaces[i].buffer_ptr == (uint32_t)(uintptr_t)al_buf) {
            sf = &shm->surfaces[i];
            *slot = i;
            break;
        }
    }
    if (!sf || !(sf->flags & COPLAND_SURF_CLOSED))
        return 0;

    sf->flags &= ~COPLAND_SURF_CLOSED;
    sf->flags |= COPLAND_SURF_VISIBLE;
    shm->dirty = 1;
    if (S.confirm_kind)
        return 0;                    /* prompt already up: ignore repeats */

    for (int i = 0; i < AL_MAX_DOCS; i++)
        if (S.docs[i].in_use && S.docs[i].dirty) {
            ser_puts("[ALTR2] WM close -> unsaved changes\n");
            altr_confirm_open(1, i);
            return 1;
        }
    altr_quit();                     /* no edits: same path as Ctrl+Q */
    return 0;
}

void _start(void)
{
    ser_puts("[ALTR2] editor starting\n");
    al_buf = m4k_surface_pixels(AL2_W, AL2_H);

    struct copland_shm *shm = copland_shm_get();
    if (!shm || shm->magic != COPLAND_SHM_MAGIC) {
        ser_puts("[ALTR2] copland not ready\n");
        m4k_exit(1);
    }

    /* mailbox (protocol-stable: 0x620000 / "ALT1") */
    al_mb->magic = AL_MB_MAGIC;
    al_mb->write_idx = 0;
    al_mb->read_idx = 0;

    /* initial state (Vioxide v11de) */
    S.sidebar_open = 1;
    S.minimap_on = 1;
    S.focus = FOC_EDITOR;
    S.mode = MODE_NORMAL;
    S.open_sel = 0;
    S.palette_sel = 0;
    S.cur_doc = -1;
    v11de_init();
    al_doc_new();                     /* scratch document */
    tree_reload();
    draw_all();                       /* pre-paint before publishing surface */

    /* surface (width 640 = sprach dispatch key) */
    if (copland_cmd_push(shm, COPLAND_CMD_CREATE_SURFACE,
                         80, 40, AL2_W, AL2_H, (int32_t)C_TITLE_BG,
                         COPLAND_SURF_VISIBLE) != 0) {
        ser_puts("[ALTR2] cmd ring full\n");
        m4k_exit(1);
    }

    int guard = 0;
    int slot = -1;
    while (guard++ < 200000) {
        m4k_yield();
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (shm->surfaces[i].in_use &&
                !shm->surfaces[i].buffer_ptr &&
                shm->surfaces[i].w == AL2_W) {
                slot = i;
                break;
            }
        if (slot >= 0) break;
    }
    if (slot < 0) {
        ser_puts("[ALTR2] surface allocation timeout\n");
        m4k_exit(1);
    }
    shm->surfaces[slot].buffer_ptr = (uint32_t)(uintptr_t)al_buf;
    /* Same window geometry as every other surface: rounded corners
     * and a drop shadow, so altr reads as a window of this system and
     * not as a rectangle pasted on top of one. */
    shm->surfaces[slot].radius = UA_R_WINDOW;
    shm->surfaces[slot].shadow = 6;
    /* The traffic light is a real close request now.  Ask Sprach to
     * leave the window and the keyboard focus with us until the
     * unsaved-changes prompt has been answered. */
    shm->surfaces[slot].flags |= COPLAND_SURF_CONFIRM_CLOSE;
    musr_strncpy(shm->surfaces[slot].src_file, "usr/src/cmd/altr/main.c",
                 sizeof(shm->surfaces[slot].src_file) - 1);
    shm->surfaces[slot].src_line = 204u;
    (void)altr_poll_open_handoff();
    ser_puts("[ALTR2] surface ready\n");

    int need_render = 1;
    int handoff_tick = 0;
    uint32_t mouse_seen = 0;
    uint32_t prev_btn = 0;
    uint32_t wheel_seen_seq = 0;
    int32_t  wheel_seen_acc = 0;
    uint32_t wheel_seen_buf = 0;
    int      wheel_inited = 0;
    volatile uint32_t *mcell = (volatile uint32_t *)0x04030000u;
    for (;;) {
        if (++handoff_tick >= 15) {
            handoff_tick = 0;
            if (altr_poll_open_handoff())
                need_render = 1;
        }
        if (altr_handle_close_request(shm, &slot))
            need_render = 1;
        if (!copland_client_alive(shm, &slot, (uint32_t)(uintptr_t)al_buf))
            m4k_exit(0);   /* surface gone / close not mediated */

        /* Shared pointer + wheel event cell (GA_MOUSE_ADDR, guiapp.h ABI) */
        uint32_t my_buf = (uint32_t)(uintptr_t)al_buf;
        uint32_t tbuf = mcell[7];
        if (mcell[0] != mouse_seen) {
            mouse_seen = mcell[0];
            int32_t mx = (int32_t)mcell[1];
            int32_t my = (int32_t)mcell[2];
            uint32_t mbtn = mcell[3];
            if ((mbtn & 1u) && !(prev_btn & 1u)) {
                if (!tbuf || tbuf == my_buf) {
                    if (v11de_click((int)mx, (int)my))
                        need_render = 1;
                }
            }
            prev_btn = mbtn;
        }
        {
            uint32_t wseq = mcell[5];
            int32_t  wacc = (int32_t)mcell[6];
            if (!wheel_inited) {
                wheel_seen_seq = wseq;
                wheel_seen_acc = wacc;
                wheel_seen_buf = tbuf;
                wheel_inited = 1;
            } else if (tbuf && tbuf != my_buf) {
                wheel_seen_buf = 0u;
            } else if (wseq != wheel_seen_seq) {
                int32_t wdz = (wheel_seen_buf == tbuf && tbuf != 0u)
                              ? (wacc - wheel_seen_acc) : wacc;
                wheel_seen_seq = wseq;
                wheel_seen_acc = wacc;
                wheel_seen_buf = tbuf;
                if (wdz != 0 && v11de_wheel((int)(int32_t)mcell[1],
                                            (int)(int32_t)mcell[2], (int)wdz))
                    need_render = 1;
            }
        }

        while (al_mb->read_idx != al_mb->write_idx) {
            unsigned char ch = al_mb->buf[al_mb->read_idx];
            al_mb->read_idx = (al_mb->read_idx + 1) % AL_MB_SIZE;
            al_key(ch);
            need_render = 1;
        }

        if (need_render) {
            draw_all();
            shm->surfaces[slot].dmg_x = shm->surfaces[slot].x;
            shm->surfaces[slot].dmg_y = shm->surfaces[slot].y;
            shm->surfaces[slot].dmg_w = shm->surfaces[slot].w;
            shm->surfaces[slot].dmg_h = shm->surfaces[slot].h;
            shm->dirty = 1;
            need_render = 0;
        } else {
            m4k_sleep(30);
        }
    }
}
