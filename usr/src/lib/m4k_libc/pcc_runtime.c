/*
 * M4KK1 PCC Runtime Library
 * pcc_runtime.c - Compiler runtime support functions
 */

#include <stdint.h>

/* Unsigned 64-bit division/modulo via binary long division.
 * Does NOT emit any 64-bit '/' or '%' instructions, so PCC/GCC
 * will never generate self-recursive calls to __udivdi3/__umoddi3. */
static uint64_t udivmod64(uint64_t num, uint64_t den, uint64_t *rem_out) {
    if (den == 0) {
        if (rem_out) *rem_out = 0;
        return 0;
    }
    uint64_t q = 0;
    uint64_t r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((num >> i) & 1ULL);
        if (r >= den) {
            r -= den;
            q |= (1ULL << i);
        }
    }
    if (rem_out) *rem_out = r;
    return q;
}

/* 64-bit division support */
int64_t __divdi3(int64_t a, int64_t b) {
    int neg = 0;
    uint64_t ua, ub;
    if (a < 0) { neg = !neg; ua = (uint64_t)(-(a + 1)) + 1ULL; }
    else { ua = (uint64_t)a; }
    if (b < 0) { neg = !neg; ub = (uint64_t)(-(b + 1)) + 1ULL; }
    else { ub = (uint64_t)b; }
    uint64_t uq = udivmod64(ua, ub, (uint64_t *)0);
    return neg ? -(int64_t)uq : (int64_t)uq;
}

int64_t __moddi3(int64_t a, int64_t b) {
    int neg = (a < 0);
    uint64_t ua = (a < 0) ? ((uint64_t)(-(a + 1)) + 1ULL) : (uint64_t)a;
    uint64_t ub = (b < 0) ? ((uint64_t)(-(b + 1)) + 1ULL) : (uint64_t)b;
    uint64_t ur = 0;
    udivmod64(ua, ub, &ur);
    return neg ? -(int64_t)ur : (int64_t)ur;
}

uint64_t __udivdi3(uint64_t a, uint64_t b) {
    return udivmod64(a, b, (uint64_t *)0);
}

uint64_t __umoddi3(uint64_t a, uint64_t b) {
    uint64_t r = 0;
    udivmod64(a, b, &r);
    return r;
}

/* 64-bit multiplication support */
int64_t __muldi3(int64_t a, int64_t b) {
    uint64_t ua = (uint64_t)a;
    uint64_t ub = (uint64_t)b;
    uint64_t res = 0;
    while (ub) {
        if (ub & 1ULL) res += ua;
        ua <<= 1;
        ub >>= 1;
    }
    return (int64_t)res;
}

/* Division and modulo */
void __divmoddi4(int64_t a, int64_t b, int64_t *q, int64_t *r) {
    int neg_q = (a < 0) ^ (b < 0);
    int neg_r = (a < 0);
    uint64_t ua = (a < 0) ? ((uint64_t)(-(a + 1)) + 1ULL) : (uint64_t)a;
    uint64_t ub = (b < 0) ? ((uint64_t)(-(b + 1)) + 1ULL) : (uint64_t)b;
    uint64_t ur = 0;
    uint64_t uq = udivmod64(ua, ub, &ur);
    if (q) *q = neg_q ? -(int64_t)uq : (int64_t)uq;
    if (r) *r = neg_r ? -(int64_t)ur : (int64_t)ur;
}

/* Shift operations */
int64_t __ashldi3(int64_t a, int b) {
    return a << b;
}

int64_t __ashrdi3(int64_t a, int b) {
    return a >> b;
}

uint64_t __lshrdi3(uint64_t a, int b) {
    return a >> b;
}

/* Comparison operations */
int __cmpdi2(int64_t a, int64_t b) {
    if (a < b) return 0;
    if (a > b) return 2;
    return 1;
}

int __ucmpdi2(uint64_t a, uint64_t b) {
    if (a < b) return 0;
    if (a > b) return 2;
    return 1;
}

/* Floating point support */
double __floatdidf(int64_t a) {
    return (double)a;
}

float __floatdisf(int64_t a) {
    return (float)a;
}

int64_t __fixdfdi(double a) {
    return (int64_t)a;
}

int64_t __fixsfdi(float a) {
    return (int64_t)a;
}

uint64_t __fixunsdfdi(double a) {
    return (uint64_t)a;
}

uint64_t __fixunssfdi(float a) {
    return (uint64_t)a;
}
