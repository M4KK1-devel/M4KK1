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

void _start(void)
{
    ser_puts("[ALTR2] editor starting\n");

    struct copland_shm *shm = copland_shm_get();
    if (!shm || shm->magic != COPLAND_SHM_MAGIC) {
        ser_puts("[ALTR2] copland not ready\n");
        m4k_exit(1);
    }

    /* mailbox (protocol-stable: 0x620000 / "ALT1") */
    al_mb->magic = AL_MB_MAGIC;
    al_mb->write_idx = 0;
    al_mb->read_idx = 0;

    /* initial state */
    S.sidebar_open = 1;
    S.minimap_on = 1;
    S.focus = FOC_EDITOR;
    S.mode = MODE_NORMAL;
    S.cur_doc = -1;
    al_doc_new();                     /* scratch document */
    tree_reload();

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
    ser_puts("[ALTR2] surface ready\n");

    int need_render = 1;
    for (;;) {
        if (!copland_client_alive(shm, &slot, (uint32_t)(uintptr_t)al_buf))
            m4k_exit(0);   /* WM closed us */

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
        }
        m4k_yield();
    }
}
