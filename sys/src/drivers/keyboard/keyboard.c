/*
 * M4KK1 4P1 - keyboard.c
 * Description: PS/2 keyboard driver — scancode
 *              processing, keymap lookup, LED control.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "keyboard.h"
#include "../../include/console.h"
#include "../../include/kernel.h"
#include "../../include/idt.h"
#include "../../include/input.h"
#include <stdint.h>
#include <stdbool.h>
#include "../../include/string.h"

/* PIC 中断屏蔽控制 */
extern void pic_unmask_irq(uint32_t irq_num);

#define KEYBOARD_DATA_PORT      0x60
#define KEYBOARD_STATUS_PORT    0x64
#define KEYBOARD_COMMAND_PORT   0x64

#define KEYBOARD_CMD_DISABLE    0xAD
#define KEYBOARD_CMD_ENABLE     0xAE
#define KEYBOARD_CMD_READ       0xD0
#define KEYBOARD_CMD_WRITE      0xD1
#define KEYBOARD_CMD_SELF_TEST  0xAA
#define KEYBOARD_CMD_INTERFACE_TEST 0xAB

#define KEYBOARD_ACK            0xFA
#define KEYBOARD_RESEND         0xFE
#define KEYBOARD_TEST_OK        0x55

#define KEYBOARD_STATUS_OBF     0x01
#define KEYBOARD_STATUS_IBF     0x02
#define KEYBOARD_STATUS_SYS     0x04
#define KEYBOARD_STATUS_CMD     0x08
#define KEYBOARD_STATUS_LOCK    0x10
#define KEYBOARD_STATUS_MIN     0x20
#define KEYBOARD_STATUS_TO      0x40
#define KEYBOARD_STATUS_PAR     0x80

#define KEYBOARD_LED_SCROLL     0x01
#define KEYBOARD_LED_NUM        0x02
#define KEYBOARD_LED_CAPS       0x04

#define KEYBOARD_MOD_SHIFT      0x0001
#define KEYBOARD_MOD_CTRL       0x0002
#define KEYBOARD_MOD_ALT        0x0004
#define KEYBOARD_MOD_SUPER      0x0008
#define KEYBOARD_MOD_CAPS       0x0100
#define KEYBOARD_MOD_NUM        0x0200
#define KEYBOARD_MOD_SCROLL     0x0400

#define SCANCODE_SET_1          1
#define SCANCODE_SET_2          2
#define SCANCODE_SET_3          3
#define KEYBOARD_BUFFER_SIZE    256

typedef struct {
    bool     initialized;
    uint8_t  scancode_set;
    uint8_t  led_status;
    bool     extended_mode;
    uint8_t  buffer[KEYBOARD_BUFFER_SIZE];
    /* Modifier state AT THE MOMENT THE KEY WAS DECODED, one byte per
     * queued character.  Sampling the live state at dequeue time was
     * wrong: an injected chord or a fast typist releases Ctrl before
     * the consumer ever pops the event, so Ctrl+Q arrived with
     * modifiers == 0 and every Ctrl shortcut in the desktop looked
     * dead.  The state has to travel with the key. */
    uint8_t  buffer_mods[KEYBOARD_BUFFER_SIZE];
    uint32_t buffer_head;
    uint32_t buffer_tail;
    uint8_t  last_mods;      /* mods of the last char dequeued */
    bool     shift_pressed;
    bool     ctrl_pressed;
    bool     alt_pressed;
    bool     super_pressed;
    bool     caps_lock;
    bool     num_lock;
    bool     scroll_lock;
} keyboard_state_t;

static keyboard_state_t keyboard_state;

static const char keymap_lower[128] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8',
    '9', '0', '-', '=', '\b', '\t', 'q', 'w', 'e',
    'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']',
    '\n', 0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k',
    'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ',
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '-', 0, 0, 0, '+', 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

static const char keymap_upper[128] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*',
    '(', ')', '_', '+', '\b', '\t', 'Q', 'W', 'E',
    'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}',
    '\n', 0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K',
    'L', ':', '"', '~', 0, '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ',
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '-', 0, 0, 0, '+', 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

static inline void
outb(uint16_t u16Port, uint8_t u8Value)
{
    __asm__ volatile("outb %0, %1"
                     :
                     : "a"(u8Value), "Nd"(u16Port));
}

static inline uint8_t
inb(uint16_t u16Port)
{
    uint8_t u8Value;
    __asm__ volatile("inb %1, %0"
                     : "=a"(u8Value)
                     : "Nd"(u16Port));
    return u8Value;
}

static bool
keyboard_wait_ready(void)
{
    uint32_t u32Timeout = 100000;
    while (u32Timeout--) {
        uint8_t u8Status =
            inb(KEYBOARD_STATUS_PORT);
        if (!(u8Status & KEYBOARD_STATUS_IBF))
            return true;
    }
    return false;
}

static bool
keyboard_send_data(uint8_t u8Data)
{
    if (!keyboard_wait_ready())
        return false;
    outb(KEYBOARD_DATA_PORT, u8Data);
    return true;
}

static uint8_t
keyboard_read_data(void)
{
    uint32_t timeout = 100000;
    while ((inb(KEYBOARD_STATUS_PORT) & KEYBOARD_STATUS_OBF) == 0) {
        if (--timeout == 0) return 0;  // 超时返回0
    }
    return inb(KEYBOARD_DATA_PORT);
}

static uint8_t
keyboard_wait_response(void)
{
    uint32_t u32Timeout = 100000;
    while (u32Timeout--) {
        if (inb(KEYBOARD_STATUS_PORT)
            & KEYBOARD_STATUS_OBF)
            return inb(KEYBOARD_DATA_PORT);
    }
    return 0;
}

static void
keyboard_set_leds(uint8_t u8Leds)
{
    if (keyboard_send_data(0xED)) {
        uint8_t u8Resp = keyboard_wait_response();
        if (u8Resp == KEYBOARD_ACK)
            keyboard_send_data(u8Leds);
    }
}

void
mkrn_keyboard_handler(void)
{
    uint8_t u8Scancode = keyboard_read_data();
    uint8_t u8KeyCode = 0;
    bool bPressed = true;

    if (u8Scancode == 0xE0) {
        keyboard_state.extended_mode = true;
        return;
    }

    if (u8Scancode & 0x80) {
        bPressed = false;
        u8Scancode &= 0x7F;
    }

    if (keyboard_state.extended_mode) {
        u8KeyCode = u8Scancode + 128;
        keyboard_state.extended_mode = false;
    } else {
        u8KeyCode = u8Scancode;
    }

    mkrn_input_push_key(u8KeyCode, bPressed ? 1 : 0);

    switch (u8KeyCode) {
    case 0x2A:
    case 0x36:
        keyboard_state.shift_pressed = bPressed;
        break;
    case 0x1D:
        keyboard_state.ctrl_pressed = bPressed;
        break;
    case 0x38:   /* set-1 left Alt */
    case 0x64:   /* set-2 right Alt (extended) */
        keyboard_state.alt_pressed = bPressed;
        break;
    case 0xDB:   /* E0 5B: left Super (Windows) key (0x5B + 128) */
    case 0xDC:   /* E0 5C: right Super (Windows) key (0x5C + 128) */
        keyboard_state.super_pressed = bPressed;
        break;
    case 0x3A:
        if (!bPressed) {
            keyboard_state.caps_lock =
                !keyboard_state.caps_lock;
            keyboard_set_leds(
                (keyboard_state.caps_lock
                     ? KEYBOARD_LED_CAPS
                     : 0)
                | (keyboard_state.num_lock
                       ? KEYBOARD_LED_NUM
                       : 0)
                | (keyboard_state.scroll_lock
                       ? KEYBOARD_LED_SCROLL
                       : 0));
        }
        break;
    case 0x45:
        if (!bPressed) {
            keyboard_state.num_lock =
                !keyboard_state.num_lock;
            keyboard_set_leds(
                (keyboard_state.caps_lock
                     ? KEYBOARD_LED_CAPS
                     : 0)
                | (keyboard_state.num_lock
                       ? KEYBOARD_LED_NUM
                       : 0)
                | (keyboard_state.scroll_lock
                       ? KEYBOARD_LED_SCROLL
                       : 0));
        }
        break;
    case 0x46:
        if (!bPressed) {
            keyboard_state.scroll_lock =
                !keyboard_state.scroll_lock;
            keyboard_set_leds(
                (keyboard_state.caps_lock
                     ? KEYBOARD_LED_CAPS
                     : 0)
                | (keyboard_state.num_lock
                       ? KEYBOARD_LED_NUM
                       : 0)
                | (keyboard_state.scroll_lock
                       ? KEYBOARD_LED_SCROLL
                       : 0));
        }
        break;
    }

    if (u8KeyCode >= 128) {
        /* E0-extended keys that the desktop needs: PageUp / PageDown
         * (terminal scrollback).  Push private control codes into the
         * ASCII buffer so m4k_get_keyboard_event() delivers them;
         * 0x01/0x02 never collide with printable ASCII or Ctrl+C.
         * Alt+Left / Alt+Right (FM Back/Forward) map to 0x1C/0x1D in
         * the same namespace — HMP sendkey cannot latch Alt onto an
         * arrow, so the whole chord is translated at the source. */
        if (bPressed) {
            uint8_t ext = u8Scancode;   /* base code, no make/break bit */
            char ch = 0;
            if (ext == 0x49)      ch = 0x01;   /* PageUp   */
            else if (ext == 0x51) ch = 0x02;   /* PageDown */
            else if (ext == 0x4B && keyboard_state.alt_pressed)
                ch = 0x1C;   /* Alt+Left  → FM Back    */
            else if (ext == 0x4D && keyboard_state.alt_pressed)
                ch = 0x1D;   /* Alt+Right → FM Forward */
            else if (ext == 0x4B) ch = (char)0xF4;
            else if (ext == 0x4D) ch = (char)0xF5;
            else if (ext == 0x48) ch = (char)0xF6;
            else if (ext == 0x50) ch = (char)0xF7;
            if (ch) {
                uint32_t u32NextTail =
                    (keyboard_state.buffer_tail + 1)
                    % KEYBOARD_BUFFER_SIZE;
                if (u32NextTail
                    != keyboard_state.buffer_head)
                {
                    keyboard_state.buffer
                        [keyboard_state.buffer_tail] = ch;
                    keyboard_state.buffer_mods
                        [keyboard_state.buffer_tail] =
                        (uint8_t)(mkrn_keyboard_get_modifiers() & 0xFFu);
                    keyboard_state.buffer_tail =
                        u32NextTail;
                }
            }
        }
        return;
    }

    char ch = 0;
    if (keyboard_state.shift_pressed
        ^ keyboard_state.caps_lock)
        ch = keymap_upper[u8KeyCode];
    else
        ch = keymap_lower[u8KeyCode];

    /* Push ONLY on make (press).  Key release used to push the same
     * char again, doubling every keystroke ("root" became "rrooott")
     * and toggling two-state handlers (Tab switched fields twice and
     * landed back where it started). */
    if (ch != 0 && bPressed) {
        /* WM chord shortcuts: HMP sendkey cannot latch Alt/Ctrl onto
         * a second key (guest sees the bare key), so the kernel maps
         * the whole chord to one private code at the source.  Same
         * pattern as PageUp/PageDown = 0x01/0x02 above; 0x03..0x05
         * never collide with printable ASCII or Ctrl+C. */
        if (keyboard_state.alt_pressed) {
            if (ch == '\t' && keyboard_state.ctrl_pressed)
                ch = 0x0F;   /* Alt+Ctrl+Tab → Mission/Desktop overview */
            else if (ch == '\t')
                ch = 0x03;   /* Alt+Tab  → bottom pill window switcher */
        } else if (keyboard_state.shift_pressed &&
                   !keyboard_state.ctrl_pressed &&
                   !keyboard_state.super_pressed) {
            if (ch == '\t')
                ch = 0x06;   /* Shift+Tab → rmenu kbd cycle back */
        } else if (keyboard_state.super_pressed &&
                   !keyboard_state.ctrl_pressed) {
            /* 2026-12 manuscript Sys(=Super) global shortcut table:
             * every allowed Sys chord travels with KEYBOARD_MOD_SUPER
             * (0x08) set in buffer_mods[] so Sprach intercepts them
             * before any focused client sees them; unknown Sys+<key>
             * chords are suppressed here so they never leak text. */
            if (ch == 'd')
                ch = 0x04;   /* Sys+D       → show desktop        */
            else if (ch == 'D')
                ch = 0x07;   /* Sys+Shift+D → preview desktop     */
            else if (ch == 'e')
                ch = 0x05;   /* Sys+E       → file manager        */
            else if (ch == '\t')
                ch = 0x0E;   /* Sys+Tab     → Coverflow switcher  */
            else if (ch == ' ')
                ch = 0x0F;   /* Sys+Space   → Desktop overview    */
            else if (ch == 'l' || ch == 'L')
                ch = 'l';    /* Sys+L       → lock screen         */
            else if (ch == 'n' || ch == 'N')
                ch = 'n';    /* Sys+N       → notification centre */
            else if (ch == 'r' || ch == 'R')
                ch = 'r';    /* Sys+R       → launchpad (7x4)     */
            else if (keyboard_state.shift_pressed && (ch == 's' || ch == 'S'))
                ch = 's';    /* Sys+Shift+S toggles local Senseless debugging */
            else if (ch == 'm' || ch == 'M')
                ch = 'm';
#ifdef M4K_SELFTEST
            else if (ch == 'U')
                ch = 'U';
#endif
            else if (ch == 'z' || ch == 'Z')
                ch = 'z';    /* Sys+Z       → bypass overlay      */
            else
                ch = 0;      /* no Super+<x> typing leaks */
        }
        /* Ctrl+letter is NOT translated here any more.
         *
         * The old note claimed m4k_get_keyboard_event() samples the
         * modifier state at dequeue time, so the driver "had to"
         * translate Ctrl into control codes at IRQ time — and it
         * translated only t/w/l/h, mapping every other Ctrl+<letter>
         * to 0 (thrown away, never queued).  Net effect: Ctrl+S,
         * Ctrl+Q, Ctrl+F, Ctrl+N, Ctrl+O, Ctrl+B, Ctrl+P, Ctrl+M in the
         * editor, Ctrl+C in the shell, and every other chord in the
         * desktop were dead — they could not even reach the WM.
         *
         * The modifier byte now rides along with each queued character
         * (buffer_mods[]), so consumers get the real state and every
         * one of them already translates it: sprach_ga_key(), the
         * terminal forward path and the fm forward path all do
         * `if (mods & CTRL) ch = ch - 'a' + 1`.  Raw letters therefore
         * preserve Ctrl+C as SIGINT and Ctrl+Q as 0x11 simultaneously.
         */
        else if (keyboard_state.ctrl_pressed && ch >= 'a' && ch <= 'z') {
            /* leave ch as typed; mods carries CTRL */
        }
    }
    if (ch != 0 && bPressed) {
        uint32_t u32NextTail =
            (keyboard_state.buffer_tail + 1)
            % KEYBOARD_BUFFER_SIZE;
        if (u32NextTail
            != keyboard_state.buffer_head)
        {
            keyboard_state.buffer
                [keyboard_state.buffer_tail] = ch;
            keyboard_state.buffer_mods
                [keyboard_state.buffer_tail] =
                (uint8_t)(mkrn_keyboard_get_modifiers() & 0xFFu);
            keyboard_state.buffer_tail =
                u32NextTail;
        }
    }
}

char
mkrn_keyboard_get_char(void)
{
    if (keyboard_state.buffer_head
        == keyboard_state.buffer_tail)
        return 0;

    char ch =
        keyboard_state.buffer
            [keyboard_state.buffer_head];
    /* Remember the modifier state that was captured when this key was
     * decoded; the consumer reads it right after this call. */
    keyboard_state.last_mods =
        keyboard_state.buffer_mods
            [keyboard_state.buffer_head];
    keyboard_state.buffer_head =
        (keyboard_state.buffer_head + 1)
        % KEYBOARD_BUFFER_SIZE;
    return ch;
}

char
mkrn_keyboard_poll_char_raw(void)
{
    if (!(inb(KEYBOARD_STATUS_PORT) & KEYBOARD_STATUS_OBF))
        return 0;
    uint8_t sc = inb(KEYBOARD_DATA_PORT);
    if (sc == 0xE0 || sc == 0xE1 || (sc & 0x80u))
        return 0;
    return keymap_lower[sc];
}

/* Modifier byte of the character most recently returned by
 * mkrn_keyboard_get_char().  Paired with it by design: the state has to
 * be the one captured at decode time, not whatever the keys look like
 * now. */
uint32_t
mkrn_keyboard_last_mods(void)
{
    return keyboard_state.last_mods;
}

bool
mkrn_keyboard_has_char(void)
{
    return keyboard_state.buffer_head
           != keyboard_state.buffer_tail;
}

void
mkrn_kbd_init(void)
{
    M4K_LOG_INFO("Initializing keyboard driver...");

    mkrn_memset(&keyboard_state, 0, sizeof(keyboard_state));
    keyboard_state.scancode_set = SCANCODE_SET_1;
    keyboard_state.num_lock = true;
    keyboard_state.buffer_head = 0;
    keyboard_state.buffer_tail = 0;

    /* 清空输出缓冲区 */
    uint32_t timeout = 100;
    while ((inb(KEYBOARD_STATUS_PORT) & KEYBOARD_STATUS_OBF) && timeout--)
        inb(KEYBOARD_DATA_PORT);

    /* 注册中断处理程序 */
    mkrn_idt_register_handler(0x21, (mkrn_int_handler_t)mkrn_keyboard_handler);

    /* 取消屏蔽 IRQ1 */
    pic_unmask_irq(1);

    keyboard_state.initialized = true;
    M4K_LOG_INFO("Keyboard driver initialized");
}

bool
mkrn_keyboard_is_initialized(void)
{
    return keyboard_state.initialized;
}

uint32_t
mkrn_keyboard_get_modifiers(void)
{
    uint32_t u32Mods = 0;
    if (keyboard_state.shift_pressed)
        u32Mods |= KEYBOARD_MOD_SHIFT;
    if (keyboard_state.ctrl_pressed)
        u32Mods |= KEYBOARD_MOD_CTRL;
    if (keyboard_state.alt_pressed)
        u32Mods |= KEYBOARD_MOD_ALT;
    if (keyboard_state.super_pressed)
        u32Mods |= KEYBOARD_MOD_SUPER;
    if (keyboard_state.caps_lock)
        u32Mods |= KEYBOARD_MOD_CAPS;
    if (keyboard_state.num_lock)
        u32Mods |= KEYBOARD_MOD_NUM;
    if (keyboard_state.scroll_lock)
        u32Mods |= KEYBOARD_MOD_SCROLL;
    return u32Mods;
}
