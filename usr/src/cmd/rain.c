/*
 * M4KK1 4P1 - rain.c
 * Description: rain command - Matrix-style digital rain in the terminal.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* ------------------------------ tunables ------------------------------ */

#define RAIN_FRAME_MS   30   /* milliseconds between frames */
#define RAIN_MIN_SPEED   1   /* rows per frame, slowest drop */
#define RAIN_MAX_SPEED   5   /* rows per frame, fastest drop */
#define RAIN_TAIL_LEN    6   /* cells drawn above each head */
#define RAIN_MAX_DROPS 128   /* static pool - m4sh has no malloc */

/* The character grid mirrors usr/src/cmd/terminal.c: TERM_COLS x TERM_ROWS
 * (85 x 28) at 8x16 pixels.  The bottom row is the terminal's live status
 * line, so the rain stays above it. */
#define RAIN_COLS       85
#define RAIN_ROWS       27

/* -------------------------------- types ------------------------------- */

struct rain_drop {
    int  iCol;    /* column, 0-based */
    int  iRow;    /* head row, 0-based; grows as the drop falls */
    int  iSpeed;  /* rows advanced per frame */
    char cHead;   /* glyph drawn at the head */
};

/* -------------------------------- state ------------------------------- */

static struct rain_drop s_drops[RAIN_MAX_DROPS];
static int      s_nDrops;
static uint32_t s_u32Seed = 0x9E3779B9u;

/* ------------------------------ prototypes ---------------------------- */

static int  musr_rain_rand(int iMin, int iMax);
static const char *musr_rain_head_colour(int iSpeed);
static int  musr_rain_put(char *pBuf, int iPos, const char *szText);
static int  musr_rain_goto(char *pBuf, int iPos, int iRow, int iCol);
static void musr_rain_drop_make(struct rain_drop *pDrop);
static void musr_rain_drop_fall(struct rain_drop *pDrop);
static void musr_rain_drop_draw(const struct rain_drop *pDrop);
static int  musr_rain_drop_count(void);
static void musr_rain_begin(void);
static void musr_rain_end(void);
static void musr_rain_usage(void);

/* =============================== helpers ============================== */

/**
 * musr_rain_rand - Uniform pseudo-random integer on [iMin, iMax]
 * @iMin: inclusive lower bound
 * @iMax: inclusive upper bound
 *
 * m4sh links no libc, so a small LCG stands in for rand().
 *
 * Return: the pseudo-random value.
 */
static int musr_rain_rand(int iMin, int iMax)
{
    s_u32Seed = s_u32Seed * 1103515245u + 12345u;
    if (iMax <= iMin)
        return iMin;
    return iMin + (int)((s_u32Seed >> 16) % (uint32_t)(iMax - iMin + 1));
}

/**
 * musr_rain_head_colour - ANSI foreground escape for a drop head
 * @iSpeed: rows per frame for the drop
 *
 * Return: a static escape string; fast drops run hotter than slow ones.
 */
static const char *musr_rain_head_colour(int iSpeed)
{
    if (iSpeed >= 5)
        return "\x1B[97m";   /* bright white */
    if (iSpeed >= 3)
        return "\x1B[96m";   /* bright cyan */
    return "\x1B[92m";       /* bright green */
}

/**
 * musr_rain_put - Append a NUL-terminated string into a frame buffer
 * @pBuf: destination buffer
 * @iPos: current write offset
 * @szText: string to append
 *
 * Return: the new write offset.
 */
static int musr_rain_put(char *pBuf, int iPos, const char *szText)
{
    while (*szText)
        pBuf[iPos++] = *szText++;
    return iPos;
}

/**
 * musr_rain_goto - Append a "cursor to (row, col)" escape
 * @pBuf: destination buffer
 * @iPos: current write offset
 * @iRow: 1-based row
 * @iCol: 1-based column
 *
 * Rows and columns are at most two digits, so the digits are emitted
 * directly rather than pulling in a number formatter.
 *
 * Return: the new write offset.
 */
static int musr_rain_goto(char *pBuf, int iPos, int iRow, int iCol)
{
    if (iRow < 1)
        iRow = 1;
    if (iCol < 1)
        iCol = 1;
    if (iRow > 99)
        iRow = 99;
    if (iCol > 99)
        iCol = 99;

    pBuf[iPos++] = 0x1B;
    pBuf[iPos++] = '[';
    if (iRow >= 10)
        pBuf[iPos++] = (char)('0' + iRow / 10);
    pBuf[iPos++] = (char)('0' + iRow % 10);
    pBuf[iPos++] = ';';
    if (iCol >= 10)
        pBuf[iPos++] = (char)('0' + iCol / 10);
    pBuf[iPos++] = (char)('0' + iCol % 10);
    pBuf[iPos++] = 'H';
    return iPos;
}

/* ================================ drops =============================== */

/**
 * musr_rain_drop_make - Place one drop at a random position
 * @pDrop: drop to initialise
 *
 * Return: void
 */
static void musr_rain_drop_make(struct rain_drop *pDrop)
{
    int iMid;

    pDrop->iCol   = musr_rain_rand(0, RAIN_COLS - 1);
    pDrop->iRow   = musr_rain_rand(0, RAIN_ROWS - 1);
    pDrop->iSpeed = musr_rain_rand(RAIN_MIN_SPEED, RAIN_MAX_SPEED);

    iMid = (RAIN_MIN_SPEED + RAIN_MAX_SPEED) / 2;
    pDrop->cHead = (pDrop->iSpeed <= iMid) ? '|' : ':';
}

/**
 * musr_rain_drop_fall - Advance one drop by a single frame
 * @pDrop: drop to advance
 *
 * A drop that runs off the bottom re-enters from just above the top edge,
 * so the column keeps raining without a full-screen reset.
 *
 * Return: void
 */
static void musr_rain_drop_fall(struct rain_drop *pDrop)
{
    pDrop->iRow += pDrop->iSpeed;

    if (pDrop->iRow >= RAIN_ROWS)
        pDrop->iRow = -musr_rain_rand(0, RAIN_TAIL_LEN * pDrop->iSpeed);
}

/**
 * musr_rain_drop_draw - Paint one drop head and its tail
 * @pDrop: drop to paint
 *
 * The whole drop is emitted with a single write.  ncurses redrew the frame
 * from scratch, but here the terminal is driven with ANSI escapes, so one
 * buffer per drop keeps the syscall count down.
 *
 * Return: void
 */
static void musr_rain_drop_draw(const struct rain_drop *pDrop)
{
    char szBuf[RAIN_TAIL_LEN * 20 + 24];
    int  iPos = 0;
    int  iOld;
    int  k;

    /* Erase the topmost tail cell: the drop has already moved past it. */
    iOld = pDrop->iRow - RAIN_TAIL_LEN * pDrop->iSpeed;
    if (iOld >= 0 && iOld < RAIN_ROWS) {
        iPos = musr_rain_goto(szBuf, iPos, iOld + 1, pDrop->iCol + 1);
        szBuf[iPos++] = ' ';
    }

    for (k = 0; k < RAIN_TAIL_LEN; k++) {
        int iRow = pDrop->iRow - k * pDrop->iSpeed;

        if (iRow < 0 || iRow >= RAIN_ROWS)
            continue;

        iPos = musr_rain_goto(szBuf, iPos, iRow + 1, pDrop->iCol + 1);
        iPos = musr_rain_put(szBuf, iPos,
                             (k == 0) ? musr_rain_head_colour(pDrop->iSpeed)
                                      : "\x1B[32m");
        szBuf[iPos++] = (k == 0) ? pDrop->cHead : '.';
    }

    iPos = musr_rain_put(szBuf, iPos, "\x1B[0m");
    szBuf[iPos] = '\0';
    ser_puts(szBuf);
}

/**
 * musr_rain_drop_count - How many drops this terminal gets
 *
 * Return: the drop count, always within [1, RAIN_MAX_DROPS].
 */
static int musr_rain_drop_count(void)
{
    int n = RAIN_COLS * 3 / 4;   /* roughly one per column, a little sparser */

    if (n < 1)
        n = 1;
    if (n > RAIN_MAX_DROPS)
        n = RAIN_MAX_DROPS;
    return n;
}

/* ============================== screen ================================ */

/**
 * musr_rain_begin - Enter the rain screen and seed the drops
 *
 * Return: void
 */
static void musr_rain_begin(void)
{
    int i;

    /* Seed from the pid: the command must still look different on every
     * run, and m4sh has no srand() to lean on. */
    s_u32Seed = (uint32_t)musr_sc_getpid() * 2654435761u + 12345u;

    s_nDrops = musr_rain_drop_count();
    for (i = 0; i < s_nDrops; i++)
        musr_rain_drop_make(&s_drops[i]);

    ser_puts("\x1B[2J");     /* clear the screen */
    ser_puts("\x1B[H");      /* cursor home */
    ser_puts("\x1B[?25l");   /* hide the cursor */
}

/**
 * musr_rain_end - Leave the rain screen and restore the terminal
 *
 * Return: void
 */
static void musr_rain_end(void)
{
    ser_puts("\x1B[0m");     /* default colours */
    ser_puts("\x1B[2J");     /* clear the screen */
    ser_puts("\x1B[H");      /* cursor home */
    ser_puts("\x1B[?25h");   /* show the cursor again */
}

/**
 * musr_rain_usage - Explain the command
 *
 * Return: void
 */
static void musr_rain_usage(void)
{
    out_puts(" Usage: rain\n");
    out_puts("No arguments supported yet. It's just rain, after all.\n");
    out_puts("Hit 'q' (or Esc) to exit.\n");
}

/**
 * musr_cmd_rain - Matrix-style digital rain in the terminal
 * @ac: argument count
 * @av: argument vector
 *
 * Runs until 'q' or Esc is pressed.  The terminal is 85x28 characters (see
 * terminal.c); its bottom row is the live status line and is left alone.
 *
 * Return: void
 */
void musr_cmd_rain(int ac, char **av)
{
    (void)av;

    if (ac != 1) {
        musr_rain_usage();
        return;
    }

    musr_rain_begin();

    for (;;) {
        int i;
        int iKey;

        for (i = 0; i < s_nDrops; i++) {
            musr_rain_drop_fall(&s_drops[i]);
            musr_rain_drop_draw(&s_drops[i]);
        }

        iKey = ser_getc();
        if (iKey == 'q' || iKey == 'Q' || iKey == 27)
            break;

        m4k_sleep(RAIN_FRAME_MS);
    }

    musr_rain_end();
}
