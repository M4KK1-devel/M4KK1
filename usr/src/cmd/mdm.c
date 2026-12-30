/*
 * M4KK1 4P1 - mdm.c
 * Description: M4KK1 Display Manager - Graphical Login
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "../lib/libgui.h"
#include "../lib/ui_apple.h"
#define M4K_UI_HEADING
#include "../lib/ui_text.h"
#include "../lib/ui_prism.h"
#include "../../../include/m4k/pixel_span.h"

/* Global variables required by m4sh.h functions */
int out_fd = 1;
char cwd[256] = "/";

static int sw = 800, sh = 600;
static int mouse_x, mouse_y;
static char accounts[8][64];
static int count, selected, dark, first_use;
#define INPUT_WIDTH 240
#define INPUT_HEIGHT 34
#define INPUT_X (sw/2 - 120)
#define USERNAME_Y (sh/2 - 18)
#define PASSWORD_Y (sh/2 + 26)
#define BUTTON_WIDTH 240
#define BUTTON_HEIGHT 34
#define BUTTON_X INPUT_X
#define BUTTON_Y (sh/2 + 76)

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
/* Week 3 (1.jpg): Duress password flag — spawns isolated headless terminal */
static int duress_mode_triggered = 0;

/* ── Manuscript Boot & DE Loading Splash (2026-12) ──
 * Centered geometric M4KK1 | V | emblem with exact width ratio
 * left_bar : middle_V : right_bar = 1 : 1.25 : 1 (IV + I = M),
 * breathing brightness animation, and rounded progress bar. */

#define SPLASH_BG          0x000D1117u
#define SPLASH_BAR_DIM     0x006C7686u
#define SPLASH_BAR_LIT     0x00F5F7FAu
#define SPLASH_V_DIM       0x001D6CA8u
#define SPLASH_V_LIT       0x005AC8FAu
#define SPLASH_TRACK_BG    0x00242A36u
#define SPLASH_TEXT_COL    0x00C8D1DCu

static void mdm_get_screen_size(int *out_w, int *out_h)
{
    struct m4k_framebuffer_info fb;
    if (m4k_get_framebuffer_info(&fb) == 0 && fb.width >= 320 && fb.height >= 200) {
        *out_w = (int)fb.width;
        *out_h = (int)fb.height;
    } else {
        *out_w = 800;
        *out_h = 600;
    }
}

/* Draw geometric M4KK1 | V | emblem centered at (cx, cy).
 * Week 2 (3.jpg) final ratio: bar_w : v_w : bar_w = 1 : 1.25 : 1. */
static void draw_m4kk1_emblem(int cx, int cy, int bar_w, int bar_h,
                              int gap, uint32_t bar_col, uint32_t v_col)
{
    int v_w = (bar_w * 5) / 4;   /* exact 1.25 ratio (Week 2 final) */
    int total_w = bar_w + gap + v_w + gap + bar_w;
    int x0 = cx - total_w / 2;
    int y0 = cy - bar_h / 2;

    /* Left pillar (I of IV) */
    gui_fill_round(x0, y0, bar_w, bar_h, 2, bar_col);

    /* Right pillar (I of 1) */
    gui_fill_round(x0 + bar_w + gap + v_w + gap, y0, bar_w, bar_h, 2, bar_col);

    /* Middle inverted triangle V (tapers cleanly from v_w down to 2px apex) */
    int v_h = (bar_h * 5) / 6;
    int vx_center = x0 + bar_w + gap + v_w / 2;
    for (int row = 0; row < v_h; row++) {
        int cur_w = v_w - (row * (v_w - 2)) / (v_h > 1 ? v_h - 1 : 1);
        if (cur_w < 2)
            cur_w = 2;
        gui_draw_rect(vx_center - cur_w / 2, y0 + row, cur_w, 1, v_col);
    }
}

/* Show the actual session stage without delaying input or process startup. */
static void draw_boot_splash(const char *caption, int stage) {
	int w = 800, h = 600;
	mdm_get_screen_size(&w, &h);
	gui_clear(SPLASH_BG);
	draw_m4kk1_emblem(w/2, h/2 - 48, 30, 78, 9, SPLASH_BAR_LIT, SPLASH_V_LIT);
	static uint32_t line[240*22];
	for (int i=0; i<240*22; i++) line[i] = SPLASH_BG;
	musr_ui_text(line,240,240,22,(240-musr_ui_measure(caption))/2,7,caption,-1,SPLASH_TEXT_COL,0);
	m4k_gfx_blit(w/2-120,h/2+23,240,22,line);
	gui_fill_round(w/2 - 120, h/2 + 52, 240, 6, 3, SPLASH_TRACK_BG);
	gui_fill_round(w/2 - 120, h/2 + 52, stage*80, 6, 3, SPLASH_V_LIT);
	gui_flip();
}



static void select_account(int i) {
	selected = i < 0 ? count : i > count ? 0 : i;
	memset(username, 0, sizeof(username));
	memset(password, 0, sizeof(password));
	cached_entry_valid = login_failed = 0;
	current_field = FIELD_USERNAME;
	if (selected < count) {
		musr_strncpy(username, accounts[selected], sizeof(username)-1);
		current_field = FIELD_PASSWORD;
	}
}

static void load_accounts(void) {
	passwd_entry_t entries[8];
	count = musr_read_passwd_db(entries, 8);
	if (count < 0) count = 0;
	for (int i = 0; i < count; i++) {
		musr_strncpy(accounts[i], entries[i].username, 63);
		accounts[i][63] = 0;
	}
	memset(entries, 0, sizeof(entries));
	select_account(0);
	int fd = musr_sc_open("/export/cfg/firstboot.txt", O_RDONLY);
	first_use = fd >= 0;
	if (fd >= 0) musr_sc_close(fd);
	fd = musr_sc_open("/etc/m4kk1.conf", O_RDONLY);
	if (fd >= 0) {
		char buf[2048];
		int n = musr_sc_read(fd, buf, sizeof(buf));
		musr_sc_close(fd);
		for (int i = 0; i+6 < n; i++)
			if ((!i || buf[i-1] == '\n') && !musr_strncmp(buf+i, "theme=", 6))
				dark = buf[i+6] == '1';
	}
}

/* Retain the lighting and glass under the card between keystrokes. */
static uint32_t *paper, *front;
static int card_ready;

static void centered(int y, const char *s, int face, uint32_t ink) {
	int width = musr_ui_size(s, face);
	if (width > 280) width = 280;
	musr_ui_label(front, sw, sw, sh, (sw-width)/2, y, s, 280, ink, face);
}

static void login_field(int y, int field, const char *value, const char *hint) {
	const struct ua_palette *p = &ua_palettes[dark];
	int active = current_field == field, len = musr_strlen(value);
	ua_fill_round(front,sw,sh,INPUT_X-1,y-1,242,36,10,active ? UA_ACCENT(dark) : p->sep);
	ua_fill_round(front,sw,sh,INPUT_X,y,240,34,9,p->well);
	if (field == FIELD_PASSWORD && len) {
		int n = len < 24 ? len : 24;
		for (int i=0; i<n; i++)
			ua_disc(front,sw,sh,INPUT_X+16+9*i,y+17,2,p->label,p->label);
		if (active) ua_vline(front,sw,sh,INPUT_X+14+9*n,y+9,16,UA_ACCENT(dark));
		return;
	}
	while (*value && musr_ui_measure(value) > 209) musr_ui_next(&value);
	musr_ui_label(front,sw,sw,sh,INPUT_X+13,y+13,len ? value : hint,
		      214,len ? p->label : p->label2,0);
	if (active) ua_vline(front,sw,sh,INPUT_X+13+musr_ui_measure(value),y+9,16,UA_ACCENT(dark));
}

static void draw_login_form(void) {
	const struct ua_palette *p = &ua_palettes[dark];
	int x = sw/2, y = sh/2;
	uint32_t accent = dark ? 0x91dcff : 0x175ed2;
	if (!paper) paper = m4k_surface_pixels(sw,sh);
	if (!front) front = m4k_surface_pixels(sw,sh);
	if (!card_ready) {
		musr_prism(paper,sw,sh,dark);
		for (int i=28; i>=2; i-=2)
			ua_fill_round_a(paper,sw,sh,x-155-i,y-147-i,310+i*2,320+i*2,20+i,0x0a1639,5);
		if (count) {
			for (int i=2; i; i--) {
				int half = 155 + i*22, hh = 160 - i*19;
				ua_fill_round_a(paper,sw,sh,x-half,y-hh,half*2,hh*2,18,0xffffff,95);
				ua_fill_round_a(paper,sw,sh,x-half+1,y-hh+1,half*2-2,hh*2-2,17,
						dark ? 0x152642 : 0xe9f4ff,160);
			}
			musr_ui_text(paper,sw,sw,sh,x-193,y-4,"<",-1,p->label,1);
			musr_ui_text(paper,sw,sw,sh,x+182,y-4,">",-1,p->label,1);
		}
		ua_fill_round_a(paper,sw,sh,x-155,y-160,310,324,21,0xffffff,dark ? 85 : 215);
		ua_fill_round_a(paper,sw,sh,x-154,y-159,308,322,20,dark ? 0x101a30 : 0xf7fbff,227);
		if (first_use)
			ua_fill_round_a(paper,sw,sh,x-194,y+180,388,64,16,dark ? 0x091120 : 0xf7fbff,230);
		card_ready = 1;
	}
	m4k_copy_pixel_span(front,paper,sw*sh);
	ua_disc(front,sw,sh,x,y-100,35,dark ? 0x21395b : 0xd4e8ff,0xffffff);
	ua_disc(front,sw,sh,x,y-108,10,accent,accent);
	ua_fill_round(front,sw,sh,x-19,y-94,38,17,8,accent);
	if (selected == count) {
		centered(y-48,"Other user",1,p->label);
		login_field(USERNAME_Y,FIELD_USERNAME,username,"Username");
	} else centered(y-35,username,2,p->label);
	login_field(PASSWORD_Y,FIELD_PASSWORD,password,"Password");
	uint32_t button = login_button_pressed ? p->label2 : accent;
	ua_fill_round(front,sw,sh,BUTTON_X,BUTTON_Y,240,34,10,button);
	centered(BUTTON_Y+13,"Sign in",1,dark ? 0x0b152a : 0xffffff);
	if (login_failed)
		centered(y+130,"Sign in failed. Try again.",1,dark ? 0xffb8ad : 0xa32735);
	else if (count)
		centered(y+130,"Left / Right to switch user",0,p->label2);
	if (first_use) {
		centered(y+193,"First sign in",1,p->label);
		centered(y+216,"Use the password shown on the boot console.",0,p->label2);
	}
	m4k_gfx_blit(0,0,sw,sh,front);
	draw_m4kk1_emblem(x,y-218,14,36,5,p->label,accent);
	gui_flip();
}

/* Cached passwd entry: declared above draw_login_form (single-pass
 * compiler ordering). */

/* Check optional /etc/duress.db (username:salted_sha256) with zero hardcoded secrets. */
static int check_duress_password(const char *user, const char *pw) {
    char dbuf[512];
    int fd = musr_sc_open("/etc/duress.db", 0);
    if (fd < 0)
        return 0;
    int n = musr_sc_read(fd, dbuf, (int)sizeof(dbuf) - 1);
    musr_sc_close(fd);
    if (n <= 0)
        return 0;
    dbuf[n] = '\0';
    int i = 0;
    while (i < n) {
        int ls = i;
        while (i < n && dbuf[i] != '\n' && dbuf[i] != '\r') i++;
        dbuf[i] = '\0';
        if (i < n) i++;
        while (i < n && (dbuf[i] == '\n' || dbuf[i] == '\r')) i++;
        /* Split user:hash */
        int colon = -1;
        for (int k = ls; dbuf[k]; k++) {
            if (dbuf[k] == ':') { colon = k; break; }
        }
        if (colon > ls) {
            dbuf[colon] = '\0';
            if (musr_strcmp(dbuf + ls, user) == 0 &&
                musr_verify_password(pw, dbuf + colon + 1) != 0)
                return 1;
        }
    }
    return 0;
}

/* Authenticate user via passwd.db (or /etc/duress.db for headless terminal) */
static int authenticate_user(void) {
    cached_entry_valid = 0;
    duress_mode_triggered = 0;

    /* Look up user in passwd.db */
    if (musr_getpwnam(username, &cached_entry) != 0) {
        return -1;  /* User not found */
    }

    /* Check duress password first (Week 3, 1.jpg): silently enter headless terminal */
    if (check_duress_password(username, password)) {
        cached_entry_valid = 1;
        duress_mode_triggered = 1;
        return 0;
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

    /* Week 3 (1.jpg): Duress password -> spawn isolated headless terminal
     * without launching desktop/user files. */
    if (duress_mode_triggered) {
        m4k_chdir("/tmp");
        ser_puts("[MDM] headless terminal session active\n");
        int dpid = musr_sc_fork();
        if (dpid == 0) {
            int r = m4k_spawn("/bin/m4sh", 0);
            (void)r;
            m4k_exit(1);
        }
        if (dpid > 0)
            session_copland_pid = dpid;
        duress_mode_triggered = 0;
        return;
    }

    ser_puts("[MDM] login OK for '");
    ser_puts(username);
    ser_puts("', starting desktop (Copland+Sprach)...\n");

    /* Manuscript DE loading splash: centered | V | emblem with
     * breathing animation + "initiating DE..." progress bar. */
    ser_puts("[MDM] Splash: initiating DE...\n");
    draw_boot_splash("Starting desktop", 2);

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

    /* Copland owns the session. Sleep until its exit, including when
     * the optional serial test shell exits first. */
    int status;
    m4k_waitpid(pid, &status, 0);
    session_copland_pid = -1;
    ser_puts("[MDM] desktop session ended, back to login screen\n");
}

/* Handle keyboard input */
static void handle_keyboard(void) {
    struct m4k_keyboard_event ev;
    
    if (gui_get_keyboard_event(&ev) > 0) {
        char ch = ev.ascii_char;
        
        if (ev.ascii_char == 0xF4 || ev.ascii_char == 0xF5 || (ch == '\t' && selected < count)) {
            select_account(selected + (ev.ascii_char == 0xF4 || (ev.modifiers & M4K_MOD_SHIFT) ? -1 : 1));
            draw_login_form();
        } else if (ch == '\t' || ((ch == '\r' || ch == '\n') && current_field == FIELD_USERNAME)) {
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

/* Use the kernel cursor and its accelerated position for hit testing. */
static void handle_mouse(void) {
    struct m4k_mouse_event ev;
    static int down;
    if (gui_get_mouse_event(&ev) > 0) {
        m4k_get_mouse_pos(&mouse_x, &mouse_y);
        int press = (ev.buttons & 1) && !down;
        down = ev.buttons & 1;
        if (press) {
            if (count && mouse_y >= sh/2-120 && mouse_y < sh/2+116) {
                int dx = mouse_x - sw/2;
                if (dx >= -198 && dx < -153) select_account(selected-1);
                if (dx > 152 && dx < 198) select_account(selected+1);
            }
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
            }
            
            if (selected == count && gui_point_in_rect(mouse_x, mouse_y, INPUT_X, USERNAME_Y, INPUT_WIDTH, INPUT_HEIGHT))
                current_field = FIELD_USERNAME;
            if (gui_point_in_rect(mouse_x, mouse_y, INPUT_X, PASSWORD_Y, INPUT_WIDTH, INPUT_HEIGHT))
                current_field = FIELD_PASSWORD;
        }
        if (press && !session_active) draw_login_form();
    }
}

/* Main entry point */
void _start(void) {
    int first_boot = 1;
#ifdef M4K_TEST_AUTOLOGIN
    ser_puts("[MDM] start ms=");
    print_u32(musr_sc_uptime());
    ser_puts("\n");
#endif
    mdm_get_screen_size(&sw, &sh);
    mouse_x = sw/2;
    mouse_y = sh/2;

    /* Initial boot splash before graphical login (manuscript | V | emblem).
     * Run before the "Starting M4KK1 Display Manager" beacon so test_all.sh
     * never races between the startup line and "Login form drawn". */
    draw_boot_splash("Preparing sign in", 1);

    /* Session loop: draw login form → run event loop → (on success)
     * wait for the desktop session → back to the login form. */
    for (;;) {
        MDM_MILESTONE(0xA0);   /* session loop entered */
        username[0] = '\0';
        password[0] = '\0';
        current_field = FIELD_USERNAME;
        login_failed = 0;
        session_active = 0;
        load_accounts();

        MDM_MILESTONE(0xA1);   /* about to draw login form */
        draw_login_form();
        MDM_MILESTONE(1);      /* form drawn */
#ifdef M4K_TEST_AUTOLOGIN
        ser_puts("[MDM] ready ms=");
        print_u32(musr_sc_uptime());
        ser_puts("\n");
#endif
        if (first_boot) {
            ser_puts("[MDM] Starting M4KK1 Display Manager...\n");
            first_boot = 0;
        }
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
            m4k_yield();
        }

        /* Session ran and ended (launch_desktop blocks until Copland
         * exits); loop back to a fresh login form. */
    }
}
