/*
 * M4KK1 4P1 - mdm.c
 * Description: M4KK1 Display Manager - Graphical Login
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "../lib/libgui.h"
#include "../lib/ui_apple.h"

/* Global variables required by m4sh.h functions */
int out_fd = 1;
char cwd[256] = "/";

/* Login form dimensions */
#define FORM_WIDTH      400
#define FORM_HEIGHT     300
#define FORM_X          200
#define FORM_Y          150

#define INPUT_WIDTH     300
#define INPUT_HEIGHT    30
#define INPUT_X         250
#define USERNAME_Y      220
#define PASSWORD_Y      270

#define BUTTON_WIDTH    100
#define BUTTON_HEIGHT   35
#define BUTTON_X        350
#define BUTTON_Y        330

#define TITLE_X         350
#define TITLE_Y         170

/* Input field state */
#define FIELD_USERNAME  0
#define FIELD_PASSWORD  1

#ifdef M4K_TEST_AUTOLOGIN
/* Debug milestone counter in MDM's own .bss (loaded at a fixed
 * address); read via QEMU physical memory dump.  Serial dies once
 * MDM touches the framebuffer. */
volatile uint32_t g_mdm_milestone = 0xDEAD0000;
#define MDM_MILESTONE(c) (g_mdm_milestone = 0xDEAD0000u | (c))
#else
#define MDM_MILESTONE(c) ((void)0)
#endif

static char username[64] = "";
static char password[64] = "";
static int current_field = FIELD_USERNAME;
static int login_button_pressed = 0;

/* Red error line shown after a failed attempt (cleared on typing).
 * NOTE: PCC is a single-pass compiler — these must precede their
 * first use in draw_login_form(). */
static int login_failed = 0;

/* 1 while a desktop session (copland child) is running */
static int session_active = 0;

#define ERRMSG_X 250
#define ERRMSG_Y 375

/* Cached passwd entry from last successful lookup */
static passwd_entry_t cached_entry;
static int cached_entry_valid = 0;

/* Draw the login form */
static void draw_login_form(void) {
    /* Unified system wallpaper (blue gradient 0x000044→0x0066FF) */
    gui_draw_wallpaper();
    
    /* One rounded card.  The old form was a white rectangle with a
     * grey rectangle inset by 2 px -- a bevelled panel faking depth on
     * a screen that already has a wallpaper behind it.  The card is
     * opaque on purpose: libgui has no alpha, and a fake translucent
     * card (pre-blended per scanline) would need the text baked with a
     * per-row background, which the 8x16 kernel font cannot do. */
    gui_fill_round(FORM_X, FORM_Y, FORM_WIDTH, FORM_HEIGHT,
                   UA_R_POPUP, UA_WINDOW_BG);

    /* Draw title */
    gui_draw_text(TITLE_X, TITLE_Y, "M4KK1 Login", UA_LABEL, UA_WINDOW_BG);

    /* Draw username field */
    gui_draw_text(INPUT_X, USERNAME_Y - 20, "Username:", UA_LABEL2, UA_WINDOW_BG);
    gui_draw_input_box(INPUT_X, USERNAME_Y, INPUT_WIDTH, INPUT_HEIGHT, 
                       username, current_field == FIELD_USERNAME);
    
    /* Draw password field */
    gui_draw_text(INPUT_X, PASSWORD_Y - 20, "Password:", UA_LABEL2, UA_WINDOW_BG);
    
    /* Mask password with asterisks */
    char masked[64] = "";
    int len = musr_strlen(password);
    for (int i = 0; i < len && i < 63; i++) {
        masked[i] = '*';
    }
    masked[len] = '\0';
    
    gui_draw_input_box(INPUT_X, PASSWORD_Y, INPUT_WIDTH, INPUT_HEIGHT,
                       masked, current_field == FIELD_PASSWORD);
    
    /* Draw login button */
    gui_draw_button(BUTTON_X, BUTTON_Y, BUTTON_WIDTH, BUTTON_HEIGHT,
                    "Log In", login_button_pressed);

    /* Red error message after failed login */
    if (login_failed)
        gui_draw_text(ERRMSG_X, ERRMSG_Y, "Login failed!",
                      UA_RED, UA_WINDOW_BG);

    /* First-boot hint.
     *
     * The initial password is generated at first boot and printed to
     * the text console, which the graphical session cannot show and
     * which scrolls away.  boot.c now also writes it to
     * /export/cfg/firstboot.txt; point at it, otherwise a first-time
     * user has no way to know an account was ever created. */
    gui_draw_text(216, 405,
                  "First boot: see /export/cfg/firstboot.txt",
                  UA_LABEL3, UA_WINDOW_BG);

    /* Present to screen */
    gui_flip();
}

/* Cached passwd entry: declared above draw_login_form (single-pass
 * compiler ordering). */

/* Authenticate user via passwd.db */
static int authenticate_user(void) {
    cached_entry_valid = 0;

    /* Look up user in passwd.db */
    if (musr_getpwnam(username, &cached_entry) != 0) {
        return -1;  /* User not found */
    }

    /* Verify password against stored hash */
    if (musr_verify_password(password, cached_entry.password_hash) == 0) {
        return -1;  /* Wrong password */
    }

    cached_entry_valid = 1;
    return 0;  /* Success */
}

/* Launch the desktop after successful login: fork a child that
 * becomes Copland (which spawns Sprach itself); MDM then WAITS for
 * the session to end (Copland exits when the WM requests shutdown or
 * dies) and returns to the caller, which redraws the login form. */
static int session_copland_pid = -1;

static void launch_desktop(void) {
    if (!cached_entry_valid)
        return;

    /* Set user identity (inherited by the Copland child) */
    m4k_setuid(cached_entry.uid);
    m4k_setgid(cached_entry.gid);
    m4k_chdir(cached_entry.home);

    /* Register session */
    m4k_register_session("tty0", m4k_getpid(), username);

    ser_puts("[MDM] login OK for '");
    ser_puts(username);
    ser_puts("', starting desktop (Copland+Sprach)...\n");

    int pid = musr_sc_fork();
    if (pid == 0) {
        int r = m4k_spawn("/bin/copland", 0);
        ser_puts("[MDM] copland spawn failed (ret=");
        print_u32((uint32_t)(r < 0 ? -r : r));
        ser_puts(")\n");
        m4k_exit(1);
    }
    if (pid < 0) {
        ser_puts("[MDM] fork failed\n");
        return;
    }
    session_copland_pid = pid;

#ifdef M4K_TEST_AUTOLOGIN
    /* Test builds only: the autologin session has no interactive
     * login, so spawn a serial m4sh alongside the desktop for
     * headless shell verification (QMP keyboard -> serial).  It
     * shares the session credentials and dies with the session. */
    {
        int sp = musr_sc_fork();
        if (sp == 0) {
            int r = m4k_spawn("/bin/m4sht", 0);
            (void)r;
            m4k_exit(1);
        }
    }
#endif

    /* Wait for the desktop session to end (non-blocking poll loop) */
    for (;;) {
        int st;
        int r = m4k_waitpid(pid, &st, 1 /* WNOHANG */);
        if (r == pid || r < 0)
            break;   /* copland exited: session over */
        for (volatile int i = 0; i < 2000000; i++);
    }
    session_copland_pid = -1;
    ser_puts("[MDM] desktop session ended, back to login screen\n");
}

/* Handle keyboard input */
static void handle_keyboard(void) {
    struct m4k_keyboard_event ev;
    
    if (gui_get_keyboard_event(&ev) > 0) {
        char ch = ev.ascii_char;
        
        if (ch == '\t') {
            /* Tab: switch fields.
             *
             * The focus ring is part of the drawn form, so changing
             * current_field alone left the screen untouched until the
             * next character arrived -- measured as 0 changed pixels
             * across a Tab press.  Repaint immediately. */
            current_field = (current_field == FIELD_USERNAME) ? 
                           FIELD_PASSWORD : FIELD_USERNAME;
            login_failed = 0;
            draw_login_form();
        } else if (ch == '\r' || ch == '\n') {
            /* Enter: try login */
            if (authenticate_user() == 0) {
                login_failed = 0;
                session_active = 1;   /* exit event loop after launch */
                launch_desktop();
                password[0] = '\0';
            } else {
                /* Login failed: red hint, clear password */
                login_failed = 1;
                password[0] = '\0';
            }
            draw_login_form();
        } else if (ch == '\b' || ch == 0x7F) {
            /* Backspace: delete last character */
            login_failed = 0;
            char *field = (current_field == FIELD_USERNAME) ? username : password;
            int len = musr_strlen(field);
            if (len > 0) {
                field[len - 1] = '\0';
                draw_login_form();
            }
        } else if (ch >= 0x20 && ch < 0x7F) {
            /* Printable character: add to current field.
             *
             * But NOT when a modifier chord produced it: the keyboard
             * driver stopped rewriting Ctrl+<letter> into control codes
             * (it used to drop them entirely, which broke every Ctrl
             * shortcut in the desktop), so Ctrl+C now arrives as 'c'
             * with MOD_CTRL set.  A login field must ignore those
             * instead of quietly inserting the letter. */
            if (ev.modifiers & (0x02u | 0x04u))
                return;
            login_failed = 0;
            char *field = (current_field == FIELD_USERNAME) ? username : password;
            int len = musr_strlen(field);
            if (len < 63) {
                field[len] = ch;
                field[len + 1] = '\0';
                draw_login_form();
            }
        }
    }
}

/* Draw mouse cursor */
static void draw_mouse_cursor(int x, int y) {
    /* 简单的箭头光标 */
    static const uint8_t cursor_pattern[] = {
        0x80, 0xC0, 0xE0, 0xF0, 0xF8, 0xFC, 0xFE, 0xFF,
        0xF8, 0xDC, 0xCC, 0x86, 0x06, 0x03, 0x03, 0x01
    };
    
    for (int row = 0; row < 16; row++) {
        for (int col = 0; col < 8; col++) {
            if (cursor_pattern[row] & (0x80 >> col)) {
                /* 绘制黑色像素 */
                gui_draw_rect(x + col, y + row, 1, 1, 0x000000);
            }
        }
    }
}

/* Handle mouse input */
static void handle_mouse(void) {
    struct m4k_mouse_event ev;
    static int mouse_x = 400, mouse_y = 300;
    
    if (gui_get_mouse_event(&ev) > 0) {
        mouse_x += ev.dx;
        mouse_y += ev.dy;
        
        /* Clamp to screen bounds */
        if (mouse_x < 0) mouse_x = 0;
        if (mouse_x >= 800) mouse_x = 799;
        if (mouse_y < 0) mouse_y = 0;
        if (mouse_y >= 600) mouse_y = 599;
        
        /* Check button press */
        if (ev.buttons & 1) {
            if (gui_point_in_rect(mouse_x, mouse_y, 
                                  BUTTON_X, BUTTON_Y, BUTTON_WIDTH, BUTTON_HEIGHT)) {
                login_button_pressed = 1;
                draw_login_form();
                
                /* Try login */
                if (authenticate_user() == 0) {
                    login_failed = 0;
                    session_active = 1;
                    launch_desktop();
                    password[0] = '\0';
                } else {
                    login_failed = 1;
                    password[0] = '\0';
                }
                
                login_button_pressed = 0;
                draw_login_form();
            }
            
            /* Check field clicks */
            if (gui_point_in_rect(mouse_x, mouse_y,
                                  INPUT_X, USERNAME_Y, INPUT_WIDTH, INPUT_HEIGHT)) {
                current_field = FIELD_USERNAME;
                draw_login_form();
            }
            if (gui_point_in_rect(mouse_x, mouse_y,
                                  INPUT_X, PASSWORD_Y, INPUT_WIDTH, INPUT_HEIGHT)) {
                current_field = FIELD_PASSWORD;
                draw_login_form();
            }
        }
    }
    
    /* 绘制鼠标光标 */
    draw_mouse_cursor(mouse_x, mouse_y);
}

/* Main entry point */
void _start(void) {
    ser_puts("[MDM] Starting M4KK1 Display Manager...\n");

    /* Session loop: draw login form → run event loop → (on success)
     * wait for the desktop session → back to the login form. */
    for (;;) {
        MDM_MILESTONE(0xA0);   /* session loop entered */
        username[0] = '\0';
        password[0] = '\0';
        current_field = FIELD_USERNAME;
        login_failed = 0;
        session_active = 0;

        MDM_MILESTONE(0xA1);   /* about to draw login form */
        draw_login_form();
        MDM_MILESTONE(1);      /* form drawn */
        ser_puts("[MDM] Login form drawn, entering event loop\n");

#ifdef M4K_TEST_AUTOLOGIN
        /* Test builds only: headless QEMU has no working keyboard
         * injection (no IRQ1 reaches the guest), so bypass the
         * interactive login and enter the session directly. */
        MDM_MILESTONE(1);
        ser_puts("[MDM] TEST_AUTOLOGIN: skipping interactive login\n");
        MDM_MILESTONE(2);
        musr_strncpy(username, "root", sizeof(username) - 1);
        /* Shared fixed test credential (see m4sh.h).  Only compiled under
         * M4K_TEST_AUTOLOGIN; production builds never contain it. */
        musr_strncpy(password, M4K_TEST_AUTOLOGIN_PW, sizeof(password) - 1);
        if (authenticate_user() == 0) {
            MDM_MILESTONE(3);
            session_active = 1;
            launch_desktop();
        } else {
            MDM_MILESTONE(4);
            ser_puts("[MDM] TEST_AUTOLOGIN failed\n");
            for (;;)
                ;
        }
        continue;
#endif

        while (!session_active) {
            handle_keyboard();
            handle_mouse();

            /* Small delay to prevent busy-waiting */
            for (volatile int i = 0; i < 100000; i++);
        }

        /* Session ran and ended (launch_desktop blocks until Copland
         * exits); loop back to a fresh login form. */
    }
}
