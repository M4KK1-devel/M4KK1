/*
 * M4KK1 4P1 - uaccess.h
 * Description: Safe access to user memory from the kernel.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Every range is first validated against the current address space's
 * VMAs (mkrn_pb_check_user) and only then touched.  The page-fault
 * path backs these up: a kernel dereference of a wild user pointer
 * inside a syscall unwinds the syscall with -EFAULT instead of
 * halting (idt.asm m4k_syscall_recover), so callers that skip the
 * check still fail safely.
 */

#pragma once

#include <stdint.h>
#include <kernel.h>

/* 0 when [usrc, usrc+len) is a valid, accessible user range for the
 * current process, -M4K_EFAULT otherwise. */
int mkrn_copy_from_user(void *dst, const void *usrc, uint32_t len);
int mkrn_copy_to_user(void *udst, const void *src, uint32_t len);
/* Copies at most `maxlen - 1` bytes and NUL-terminates; stops at the
 * user string's NUL.  Returns the copied length, or -M4K_EFAULT. */
int mkrn_strncpy_from_user(char *dst, const void *usrc, uint32_t maxlen);
/* Validate a user pointer without touching it. */
int mkrn_user_range_ok(const void *uptr, uint32_t len);
