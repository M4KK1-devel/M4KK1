/*
 * M4KK1 4P1 - regex.h
 * Description: Regular expression engine header
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#pragma once

#include <stdint.h>

#define REGEX_MAX_GROUPS 10
/* 96 nodes, not 256.  Each node carries a 256-byte character-class
 * table, so the arena is ~296 bytes per node: at 256 the object was
 * 76 KB — larger than the 64 KB ring-3 stack (M4K_STACK_SIZE).  A
 * regex_t local therefore grew the frame straight through the stack
 * base and into whatever the allocator had put below it; for m4sh that
 * is its own BSS, which is how `sed` ended up overwriting `cwd`.  96
 * keeps the object near 28 KB, inside the stack, and still holds far
 * more than any shell pattern needs. */
#define REGEX_MAX_NODES 96

typedef struct {
    int start;
    int end;
} regex_match_t;

typedef struct {
    regex_match_t groups[REGEX_MAX_GROUPS];
    int num_groups;
} regex_result_t;

typedef struct regex_node {
    int type;
    int ch;
    struct regex_node *next;
    struct regex_node *child;
    int min_rep;
    int max_rep;
    int greedy;
    int group_id;
    int negated;
    char char_class[256];
} regex_node_t;

typedef struct {
    regex_node_t nodes[REGEX_MAX_NODES];
    int node_count;
    regex_node_t *root;
} regex_t;

int regex_compile(regex_t *re, const char *pattern);
int regex_match(regex_t *re, const char *text, regex_result_t *result);
int regex_search(regex_t *re, const char *text, regex_result_t *result);
void regex_free(regex_t *re);
