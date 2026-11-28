/*
 * M4KK1 4P1 - false.c
 * Description: false command - do nothing, unsuccessfully
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/**
 * musr_cmd_false - exit with status 1, ignoring all arguments
 * @ac: argument count
 * @av: argument vector
 *
 * Exists so that `while false; do ...` and `x || y` are testable; a
 * shell whose every command "succeeds" cannot express either.
 */
void musr_cmd_false(int ac, char **av)
{
    (void)ac;
    (void)av;
    musr_cmd_status = 1;
}
