/*
 * M4KK1 4P1 - true.c
 * Description: true command - do nothing, successfully
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/**
 * musr_cmd_true - exit successfully, ignoring all arguments
 * @ac: argument count
 * @av: argument vector
 */
void musr_cmd_true(int ac, char **av)
{
    (void)ac;
    (void)av;
    musr_cmd_status = 0;
}
