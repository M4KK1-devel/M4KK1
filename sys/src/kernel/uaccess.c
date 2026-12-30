/*
 * M4KK1 4P1 - uaccess.c
 * Description: Safe access to user memory from the kernel.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "uaccess.h"
#include "passby.h"
#include "paging.h"
#include <string.h>

int mkrn_user_range_ok(const void *uptr, uint32_t len)
{
    return mkrn_pb_check_user(mkrn_pb_current(), (uint32_t)uptr, len)
               ? 0 : -(int)M4K_EFAULT;
}

int mkrn_copy_from_user(void *dst, const void *usrc, uint32_t len)
{
    if (len == 0)
        return 0;
    if (!mkrn_pb_check_user(mkrn_pb_current(), (uint32_t)usrc, len))
        return -(int)M4K_EFAULT;
    mkrn_memcpy(dst, usrc, len);
    return 0;
}

int mkrn_copy_to_user(void *udst, const void *src, uint32_t len)
{
    if (len == 0)
        return 0;
    if (!mkrn_pb_check_user(mkrn_pb_current(), (uint32_t)udst, len))
        return -(int)M4K_EFAULT;
    mkrn_memcpy(udst, src, len);
    return 0;
}

int mkrn_strncpy_from_user(char *dst, const void *usrc, uint32_t maxlen)
{
    if (maxlen == 0)
        return 0;
    if (!mkrn_pb_check_user(mkrn_pb_current(), (uint32_t)usrc, 1))
        return -(int)M4K_EFAULT;
    const char *s = (const char *)usrc;
    uint32_t n = 0;
    while (n + 1 < maxlen) {
        char c = *s;
        dst[n++] = c;
        if (c == '\0')
            return (int)n - 1;
        s++;
        /* Crossing into a new page: validate it before touching. */
        if (((uint32_t)(uintptr_t)s & 0xFFFu) == 0
            && !mkrn_pb_check_user(mkrn_pb_current(), (uint32_t)(uintptr_t)s, 1))
            return -(int)M4K_EFAULT;
    }
    dst[n] = '\0';
    return (int)n;
}
