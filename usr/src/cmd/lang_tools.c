/*
 * ==== LANG_TOOLS — Python, Node.js, and Language Runtime Manager ====
 * M4KK1 4P1 - usr/src/cmd/lang_tools.c
 * Description: Tier III language runtimes & toolchain manager for m4sh:
 *   - python [-V | --version | -c <code> | <file.py>]
 *       Real lightweight freestanding Python-subset interpreter:
 *       int/string variables, arithmetic (+,-,*,/,//,%,parens), comparisons,
 *       len()/int()/str(), print(...), if/elif/else, for i in range(...), while.
 *   - node [-v | --version | -e <code> | <file.js>]
 *       Real lightweight freestanding JS-subset interpreter:
 *       let/var/const, arithmetic & string concat, console.log(...),
 *       if/else, for/while loops.
 *   - lang [list | info <rt> | run <rt> [args...]]
 *       Language runtime manager integrated with pkgmgr & ccf covering
 *       CCF, Python, Node.js, OpenJDK, OpenJRE, Go, Rust, Zig, Swift.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

void musr_cmd_ccf(int ac, char **av);

/* ── Shared lightweight interpreter value & symbol table ── */
#define LT_MAX_VARS   32
#define LT_STR_MAX    128
#define LT_SRC_MAX    8192
#define LT_MAX_LINES  160

#define LT_VAL_INT    0
#define LT_VAL_STR    1

struct lt_val {
    int type;
    int32_t ival;
    char sval[LT_STR_MAX];
};

struct lt_var {
    int used;
    char name[28];
    struct lt_val val;
};

static struct lt_var lt_vars[LT_MAX_VARS];
static char lt_src[LT_SRC_MAX];
static int lt_err = 0;

static void lt_reset(void)
{
    memset(lt_vars, 0, sizeof(lt_vars));
    lt_err = 0;
}

static void lt_itoa(int32_t v, char *out)
{
    char tmp[16];
    int neg = v < 0;
    uint32_t uv = neg ? (uint32_t)(-v) : (uint32_t)v;
    int i = 0;
    do { tmp[i++] = (char)('0' + (uv % 10)); uv /= 10; } while (uv);
    int o = 0;
    if (neg) out[o++] = '-';
    while (i > 0) out[o++] = tmp[--i];
    out[o] = '\0';
}

static struct lt_val *lt_get_var(const char *name)
{
    for (int i = 0; i < LT_MAX_VARS; i++)
        if (lt_vars[i].used && musr_strcmp(lt_vars[i].name, name) == 0)
            return &lt_vars[i].val;
    return NULL;
}

static void lt_set_var(const char *name, const struct lt_val *v)
{
    for (int i = 0; i < LT_MAX_VARS; i++) {
        if (lt_vars[i].used && musr_strcmp(lt_vars[i].name, name) == 0) {
            lt_vars[i].val = *v;
            return;
        }
    }
    for (int i = 0; i < LT_MAX_VARS; i++) {
        if (!lt_vars[i].used) {
            lt_vars[i].used = 1;
            musr_strncpy(lt_vars[i].name, name, sizeof(lt_vars[i].name) - 1);
            lt_vars[i].name[sizeof(lt_vars[i].name) - 1] = '\0';
            lt_vars[i].val = *v;
            return;
        }
    }
}

static int lt_is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int lt_is_alnum(char c)
{
    return lt_is_alpha(c) || (c >= '0' && c <= '9');
}

static void lt_skip_ws(const char **p)
{
    while (**p == ' ' || **p == '\t') (*p)++;
}

static void lt_to_str(const struct lt_val *v, char *out, int cap)
{
    if (v->type == LT_VAL_STR) {
        musr_strncpy(out, v->sval, (size_t)(cap - 1));
        out[cap - 1] = '\0';
    } else {
        char nb[20];
        lt_itoa(v->ival, nb);
        musr_strncpy(out, nb, (size_t)(cap - 1));
        out[cap - 1] = '\0';
    }
}

/* ── Recursive-descent expression evaluator (shared by Python & JS) ── */
static struct lt_val lt_eval_expr(const char **p);

static struct lt_val lt_eval_atom(const char **p)
{
    struct lt_val r;
    memset(&r, 0, sizeof(r));
    lt_skip_ws(p);

    if (**p == '(') {
        (*p)++;
        r = lt_eval_expr(p);
        lt_skip_ws(p);
        if (**p == ')') (*p)++;
        return r;
    }

    if (**p == '-' || **p == '+') {
        char op = *(*p)++;
        r = lt_eval_atom(p);
        if (op == '-' && r.type == LT_VAL_INT)
            r.ival = -r.ival;
        return r;
    }

    if (**p == '"' || **p == '\'') {
        char q = *(*p)++;
        r.type = LT_VAL_STR;
        int o = 0;
        while (**p && **p != q && o < LT_STR_MAX - 1) {
            if (**p == '\\' && (*p)[1]) {
                (*p)++;
                if (**p == 'n') r.sval[o++] = '\n';
                else if (**p == 't') r.sval[o++] = '\t';
                else r.sval[o++] = **p;
                (*p)++;
            } else {
                r.sval[o++] = *(*p)++;
            }
        }
        r.sval[o] = '\0';
        if (**p == q) (*p)++;
        return r;
    }

    if (**p >= '0' && **p <= '9') {
        int32_t v = 0;
        while (**p >= '0' && **p <= '9') {
            v = v * 10 + (*(*p)++ - '0');
        }
        r.type = LT_VAL_INT;
        r.ival = v;
        return r;
    }

    if (lt_is_alpha(**p)) {
        char id[32];
        int n = 0;
        while (lt_is_alnum(**p) && n < 31)
            id[n++] = *(*p)++;
        id[n] = '\0';
        if (musr_strcmp(id, "True") == 0 || musr_strcmp(id, "true") == 0) {
            r.type = LT_VAL_INT; r.ival = 1; return r;
        }
        if (musr_strcmp(id, "False") == 0 || musr_strcmp(id, "false") == 0) {
            r.type = LT_VAL_INT; r.ival = 0; return r;
        }
        lt_skip_ws(p);
        if (**p == '(') {
            (*p)++;
            struct lt_val arg = lt_eval_expr(p);
            lt_skip_ws(p);
            if (**p == ')') (*p)++;
            if (musr_strcmp(id, "len") == 0) {
                r.type = LT_VAL_INT;
                r.ival = (arg.type == LT_VAL_STR) ? musr_strlen(arg.sval) : 0;
                return r;
            }
            if (musr_strcmp(id, "int") == 0) {
                r.type = LT_VAL_INT;
                r.ival = (arg.type == LT_VAL_STR) ? musr_atoi(arg.sval) : arg.ival;
                return r;
            }
            if (musr_strcmp(id, "str") == 0) {
                r.type = LT_VAL_STR;
                lt_to_str(&arg, r.sval, LT_STR_MAX);
                return r;
            }
            return arg;
        }
        struct lt_val *v = lt_get_var(id);
        if (v) return *v;
        r.type = LT_VAL_INT;
        r.ival = 0;
        return r;
    }
    return r;
}

static struct lt_val lt_eval_mul(const char **p)
{
    struct lt_val lhs = lt_eval_atom(p);
    for (;;) {
        lt_skip_ws(p);
        if (**p == '*' || **p == '/' || **p == '%') {
            char op = *(*p)++;
            if (op == '/' && **p == '/') (*p)++; /* Python // */
            struct lt_val rhs = lt_eval_atom(p);
            if (op == '*') {
                if (lhs.type == LT_VAL_STR && rhs.type == LT_VAL_INT) {
                    char tmp[LT_STR_MAX];
                    tmp[0] = '\0';
                    int cnt = rhs.ival;
                    if (cnt < 0) cnt = 0;
                    if (cnt > 32) cnt = 32;
                    for (int i = 0; i < cnt; i++)
                        musr_strncat(tmp, lhs.sval,
                                     (size_t)(LT_STR_MAX - 1 - musr_strlen(tmp)));
                    musr_strncpy(lhs.sval, tmp, LT_STR_MAX - 1);
                } else {
                    lhs.type = LT_VAL_INT;
                    lhs.ival *= rhs.ival;
                }
            } else if (op == '/') {
                lhs.type = LT_VAL_INT;
                lhs.ival = (rhs.ival != 0) ? (lhs.ival / rhs.ival) : 0;
            } else {
                lhs.type = LT_VAL_INT;
                lhs.ival = (rhs.ival != 0) ? (lhs.ival % rhs.ival) : 0;
            }
        } else {
            break;
        }
    }
    return lhs;
}

static struct lt_val lt_eval_add(const char **p)
{
    struct lt_val lhs = lt_eval_mul(p);
    for (;;) {
        lt_skip_ws(p);
        if (**p == '+' || **p == '-') {
            char op = *(*p)++;
            struct lt_val rhs = lt_eval_mul(p);
            if (op == '+' && (lhs.type == LT_VAL_STR || rhs.type == LT_VAL_STR)) {
                char a[LT_STR_MAX], b[LT_STR_MAX];
                lt_to_str(&lhs, a, LT_STR_MAX);
                lt_to_str(&rhs, b, LT_STR_MAX);
                lhs.type = LT_VAL_STR;
                musr_strncpy(lhs.sval, a, LT_STR_MAX - 1);
                lhs.sval[LT_STR_MAX - 1] = '\0';
                musr_strncat(lhs.sval, b,
                             (size_t)(LT_STR_MAX - 1 - musr_strlen(lhs.sval)));
            } else if (op == '+') {
                lhs.type = LT_VAL_INT;
                lhs.ival += rhs.ival;
            } else {
                lhs.type = LT_VAL_INT;
                lhs.ival -= rhs.ival;
            }
        } else {
            break;
        }
    }
    return lhs;
}

static struct lt_val lt_eval_expr(const char **p)
{
    struct lt_val lhs = lt_eval_add(p);
    lt_skip_ws(p);
    int cmp = 0;
    if ((*p)[0] == '=' && (*p)[1] == '=') {
        cmp = 1; *p += ((*p)[2] == '=') ? 3 : 2;
    } else if ((*p)[0] == '!' && (*p)[1] == '=') {
        cmp = 2; *p += ((*p)[2] == '=') ? 3 : 2;
    } else if ((*p)[0] == '<' && (*p)[1] == '=') {
        cmp = 3; *p += 2;
    } else if ((*p)[0] == '>' && (*p)[1] == '=') {
        cmp = 4; *p += 2;
    } else if ((*p)[0] == '<') {
        cmp = 5; *p += 1;
    } else if ((*p)[0] == '>') {
        cmp = 6; *p += 1;
    }
    if (cmp) {
        struct lt_val rhs = lt_eval_add(p);
        int res = 0;
        if (lhs.type == LT_VAL_STR && rhs.type == LT_VAL_STR) {
            int d = musr_strcmp(lhs.sval, rhs.sval);
            if (cmp == 1) res = (d == 0);
            else if (cmp == 2) res = (d != 0);
            else if (cmp == 3) res = (d <= 0);
            else if (cmp == 4) res = (d >= 0);
            else if (cmp == 5) res = (d < 0);
            else res = (d > 0);
        } else {
            if (cmp == 1) res = (lhs.ival == rhs.ival);
            else if (cmp == 2) res = (lhs.ival != rhs.ival);
            else if (cmp == 3) res = (lhs.ival <= rhs.ival);
            else if (cmp == 4) res = (lhs.ival >= rhs.ival);
            else if (cmp == 5) res = (lhs.ival < rhs.ival);
            else res = (lhs.ival > rhs.ival);
        }
        lhs.type = LT_VAL_INT;
        lhs.ival = res;
    }
    return lhs;
}

static int lt_truthy(const struct lt_val *v)
{
    if (v->type == LT_VAL_STR)
        return v->sval[0] != '\0';
    return v->ival != 0;
}

static void lt_print_arglist(const char *p)
{
    int first = 1;
    while (*p && *p != ')') {
        lt_skip_ws(&p);
        if (*p == ')') break;
        if (!first) out_putc(' ');
        struct lt_val v = lt_eval_expr(&p);
        char buf[LT_STR_MAX];
        lt_to_str(&v, buf, sizeof(buf));
        out_puts(buf);
        first = 0;
        lt_skip_ws(&p);
        if (*p == ',') p++;
    }
    out_putc('\n');
}

static int lt_load_file(const char *arg, char *out, int cap)
{
    char abs[256];
    cwd_to_abs(arg, abs, (int)sizeof(abs));
    int fd = musr_sc_open(abs, O_RDONLY);
    if (fd < 0) return -1;
    int n = musr_sc_read(fd, out, cap - 1);
    musr_sc_close(fd);
    if (n < 0) return -1;
    out[n] = '\0';
    return n;
}

/* ══════════════════════ PYTHON SUBSET INTERPRETER ══════════════════════ */
struct py_line {
    int indent;
    char text[160];
};
static struct py_line py_lines[LT_MAX_LINES];
static int py_nlines = 0;

static void py_split_lines(const char *src)
{
    py_nlines = 0;
    const char *p = src;
    while (*p && py_nlines < LT_MAX_LINES) {
        int ind = 0;
        while (*p == ' ' || *p == '\t') {
            ind += (*p == '\t') ? 4 : 1;
            p++;
        }
        char buf[160];
        int n = 0;
        int in_q = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (!in_q && (*p == '"' || *p == '\'')) in_q = *p;
            else if (in_q && *p == in_q) in_q = 0;
            if (!in_q && *p == '#') {
                while (*p && *p != '\n' && *p != '\r') p++;
                break;
            }
            if (n < 159) buf[n++] = *p;
            p++;
        }
        while (n > 0 && (buf[n - 1] == ' ' || buf[n - 1] == '\t')) n--;
        buf[n] = '\0';
        while (*p == '\n' || *p == '\r') p++;
        if (n > 0) {
            py_lines[py_nlines].indent = ind;
            musr_strncpy(py_lines[py_nlines].text, buf, 159);
            py_lines[py_nlines].text[159] = '\0';
            py_nlines++;
        }
    }
}

static int py_block_end(int start, int parent_indent)
{
    int i = start;
    while (i < py_nlines && py_lines[i].indent > parent_indent)
        i++;
    return i;
}

static void py_exec_range(int start, int end, int depth)
{
    if (depth > 16 || lt_err) return;
    int i = start;
    while (i < end && !lt_err) {
        const char *line = py_lines[i].text;
        int ind = py_lines[i].indent;

        if (musr_strpref(line, "print(")) {
            lt_print_arglist(line + 6);
            i++;
            continue;
        }

        if (musr_strpref(line, "if ")) {
            const char *p = line + 3;
            struct lt_val cond = lt_eval_expr(&p);
            int bend = py_block_end(i + 1, ind);
            int taken = 0;
            if (lt_truthy(&cond)) {
                py_exec_range(i + 1, bend, depth + 1);
                taken = 1;
            }
            i = bend;
            while (i < end && py_lines[i].indent == ind) {
                if (musr_strpref(py_lines[i].text, "elif ")) {
                    int eend = py_block_end(i + 1, ind);
                    if (!taken) {
                        const char *ep = py_lines[i].text + 5;
                        struct lt_val ec = lt_eval_expr(&ep);
                        if (lt_truthy(&ec)) {
                            py_exec_range(i + 1, eend, depth + 1);
                            taken = 1;
                        }
                    }
                    i = eend;
                } else if (musr_strpref(py_lines[i].text, "else:")) {
                    int eend = py_block_end(i + 1, ind);
                    if (!taken)
                        py_exec_range(i + 1, eend, depth + 1);
                    i = eend;
                    break;
                } else {
                    break;
                }
            }
            continue;
        }

        if (musr_strpref(line, "for ")) {
            const char *p = line + 4;
            lt_skip_ws(&p);
            char var[28];
            int vn = 0;
            while (lt_is_alnum(*p) && vn < 27) var[vn++] = *p++;
            var[vn] = '\0';
            lt_skip_ws(&p);
            int bend = py_block_end(i + 1, ind);
            if (musr_strpref(p, "in ")) {
                p += 3;
                lt_skip_ws(&p);
                if (musr_strpref(p, "range(")) {
                    p += 6;
                    struct lt_val a = lt_eval_expr(&p);
                    int32_t r_start = 0, r_stop = a.ival, r_step = 1;
                    lt_skip_ws(&p);
                    if (*p == ',') {
                        p++;
                        r_start = a.ival;
                        struct lt_val b = lt_eval_expr(&p);
                        r_stop = b.ival;
                        lt_skip_ws(&p);
                        if (*p == ',') {
                            p++;
                            struct lt_val c = lt_eval_expr(&p);
                            r_step = c.ival;
                        }
                    }
                    if (r_step == 0) r_step = 1;
                    int guard = 0;
                    for (int32_t v = r_start;
                         (r_step > 0 ? v < r_stop : v > r_stop) && guard < 10000;
                         v += r_step, guard++) {
                        struct lt_val iv;
                        iv.type = LT_VAL_INT;
                        iv.ival = v;
                        iv.sval[0] = '\0';
                        lt_set_var(var, &iv);
                        py_exec_range(i + 1, bend, depth + 1);
                    }
                }
            }
            i = bend;
            continue;
        }

        if (musr_strpref(line, "while ")) {
            int bend = py_block_end(i + 1, ind);
            int guard = 0;
            while (guard++ < 10000 && !lt_err) {
                const char *p = line + 6;
                struct lt_val cond = lt_eval_expr(&p);
                if (!lt_truthy(&cond)) break;
                py_exec_range(i + 1, bend, depth + 1);
            }
            i = bend;
            continue;
        }

        /* Variable assignment: name = expr  or  name += expr */
        const char *p = line;
        if (lt_is_alpha(*p)) {
            char var[28];
            int vn = 0;
            while (lt_is_alnum(*p) && vn < 27) var[vn++] = *p++;
            var[vn] = '\0';
            lt_skip_ws(&p);
            if (*p == '=' && p[1] != '=') {
                p++;
                struct lt_val v = lt_eval_expr(&p);
                lt_set_var(var, &v);
            } else if ((p[0] == '+' || p[0] == '-') && p[1] == '=') {
                char op = p[0];
                p += 2;
                struct lt_val rhs = lt_eval_expr(&p);
                struct lt_val *cur = lt_get_var(var);
                struct lt_val nv;
                nv.type = LT_VAL_INT;
                nv.ival = (cur ? cur->ival : 0) + (op == '+' ? rhs.ival : -rhs.ival);
                nv.sval[0] = '\0';
                lt_set_var(var, &nv);
            }
        }
        i++;
    }
}

/**
 * musr_cmd_python - Lightweight freestanding Python-subset interpreter
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_python(int ac, char **av)
{
    if (ac < 2 || musr_strcmp(av[1], "-h") == 0 ||
        musr_strcmp(av[1], "--help") == 0) {
        out_puts("Usage: python [-V | --version | -c <code> | <file.py>]\n");
        out_puts("M4KK1 freestanding Python-subset runtime (vars, expr, print, if, for range, while)\n");
        return;
    }
    if (musr_strcmp(av[1], "--version") == 0 || musr_strcmp(av[1], "-V") == 0) {
        out_puts("Python 3.12.0 (M4KK1-mini freestanding)\n");
        return;
    }

    lt_reset();
    if (musr_strcmp(av[1], "-c") == 0) {
        if (ac < 3) {
            out_puts("python: -c requires code string\n");
            musr_cmd_status = 1;
            return;
        }
        /* Support ';' separated one-liners too */
        int o = 0;
        for (int i = 2; i < ac && o < LT_SRC_MAX - 2; i++) {
            if (i > 2) lt_src[o++] = ' ';
            const char *s = av[i];
            int in_q = 0;
            while (*s && o < LT_SRC_MAX - 2) {
                if (!in_q && (*s == '"' || *s == '\'')) in_q = *s;
                else if (in_q && *s == in_q) in_q = 0;
                if (!in_q && *s == ';') {
                    lt_src[o++] = '\n';
                    s++;
                    continue;
                }
                if (*s == '\\' && s[1] == 'n') {
                    lt_src[o++] = '\n';
                    s += 2;
                    continue;
                }
                lt_src[o++] = *s++;
            }
        }
        lt_src[o] = '\0';
    } else {
        if (lt_load_file(av[1], lt_src, LT_SRC_MAX) < 0) {
            out_puts("python: cannot open ");
            out_puts(av[1]);
            out_putc('\n');
            musr_cmd_status = 1;
            return;
        }
    }

    py_split_lines(lt_src);
    py_exec_range(0, py_nlines, 0);
    musr_cmd_status = lt_err ? 1 : 0;
}

/* ══════════════════════ NODE.JS SUBSET INTERPRETER ══════════════════════ */
static void js_skip_all(const char **p)
{
    for (;;) {
        while (**p == ' ' || **p == '\t' || **p == '\n' || **p == '\r' || **p == ';')
            (*p)++;
        if ((*p)[0] == '/' && (*p)[1] == '/') {
            while (**p && **p != '\n') (*p)++;
            continue;
        }
        if ((*p)[0] == '/' && (*p)[1] == '*') {
            *p += 2;
            while (**p && !((*p)[0] == '*' && (*p)[1] == '/')) (*p)++;
            if (**p) *p += 2;
            continue;
        }
        break;
    }
}

static void js_skip_block(const char **p)
{
    js_skip_all(p);
    if (**p == '{') {
        int depth = 1;
        (*p)++;
        while (**p && depth > 0) {
            if (**p == '{') depth++;
            else if (**p == '}') depth--;
            (*p)++;
        }
    } else {
        while (**p && **p != ';' && **p != '\n') (*p)++;
        if (**p == ';') (*p)++;
    }
}

static void js_exec_stmt(const char **p, int depth);

static void js_exec_block(const char **p, int depth)
{
    js_skip_all(p);
    if (**p == '{') {
        (*p)++;
        while (**p && !lt_err) {
            js_skip_all(p);
            if (**p == '}' || !**p) {
                if (**p == '}') (*p)++;
                break;
            }
            js_exec_stmt(p, depth + 1);
        }
    } else {
        js_exec_stmt(p, depth + 1);
    }
}

static void js_exec_stmt(const char **p, int depth)
{
    if (depth > 16 || lt_err) return;
    js_skip_all(p);
    if (!**p || **p == '}') return;

    if (musr_strpref(*p, "console.log(")) {
        *p += 12;
        lt_print_arglist(*p);
        int par = 1;
        while (**p && par > 0) {
            if (**p == '(') par++;
            else if (**p == ')') par--;
            (*p)++;
        }
        return;
    }

    if (musr_strpref(*p, "if") && !lt_is_alnum((*p)[2])) {
        *p += 2;
        js_skip_all(p);
        if (**p == '(') (*p)++;
        struct lt_val cond = lt_eval_expr(p);
        while (**p && **p != ')') (*p)++;
        if (**p == ')') (*p)++;
        if (lt_truthy(&cond)) {
            js_exec_block(p, depth + 1);
            js_skip_all(p);
            if (musr_strpref(*p, "else") && !lt_is_alnum((*p)[4])) {
                *p += 4;
                js_skip_block(p);
            }
        } else {
            js_skip_block(p);
            js_skip_all(p);
            if (musr_strpref(*p, "else") && !lt_is_alnum((*p)[4])) {
                *p += 4;
                js_exec_block(p, depth + 1);
            }
        }
        return;
    }

    if (musr_strpref(*p, "while") && !lt_is_alnum((*p)[5])) {
        *p += 5;
        js_skip_all(p);
        if (**p == '(') (*p)++;
        const char *cond_pos = *p;
        while (**p && **p != ')') (*p)++;
        if (**p == ')') (*p)++;
        const char *body_pos = *p;
        int guard = 0;
        while (guard++ < 10000 && !lt_err) {
            const char *cp = cond_pos;
            struct lt_val c = lt_eval_expr(&cp);
            if (!lt_truthy(&c)) break;
            const char *bp = body_pos;
            js_exec_block(&bp, depth + 1);
        }
        *p = body_pos;
        js_skip_block(p);
        return;
    }

    if (musr_strpref(*p, "for") && !lt_is_alnum((*p)[3])) {
        *p += 3;
        js_skip_all(p);
        if (**p == '(') (*p)++;
        js_exec_stmt(p, depth + 1);
        js_skip_all(p);
        const char *cond_pos = *p;
        while (**p && **p != ';') (*p)++;
        if (**p == ';') (*p)++;
        const char *step_pos = *p;
        while (**p && **p != ')') (*p)++;
        if (**p == ')') (*p)++;
        const char *body_pos = *p;
        int guard = 0;
        while (guard++ < 10000 && !lt_err) {
            const char *cp = cond_pos;
            struct lt_val c = lt_eval_expr(&cp);
            if (!lt_truthy(&c)) break;
            const char *bp = body_pos;
            js_exec_block(&bp, depth + 1);
            const char *sp = step_pos;
            js_exec_stmt(&sp, depth + 1);
        }
        *p = body_pos;
        js_skip_block(p);
        return;
    }

    /* Optional let / var / const prefix */
    if ((musr_strpref(*p, "let ") || musr_strpref(*p, "var ")) &&
        !lt_is_alnum((*p)[3])) {
        *p += 4;
    } else if (musr_strpref(*p, "const ") && !lt_is_alnum((*p)[5])) {
        *p += 6;
    }

    lt_skip_ws(p);
    if (lt_is_alpha(**p)) {
        char var[28];
        int vn = 0;
        while (lt_is_alnum(**p) && vn < 27) var[vn++] = *(*p)++;
        var[vn] = '\0';
        lt_skip_ws(p);
        if ((*p)[0] == '+' && (*p)[1] == '+') {
            *p += 2;
            struct lt_val *cur = lt_get_var(var);
            struct lt_val nv;
            nv.type = LT_VAL_INT;
            nv.ival = (cur ? cur->ival : 0) + 1;
            nv.sval[0] = '\0';
            lt_set_var(var, &nv);
            return;
        }
        if ((*p)[0] == '-' && (*p)[1] == '-') {
            *p += 2;
            struct lt_val *cur = lt_get_var(var);
            struct lt_val nv;
            nv.type = LT_VAL_INT;
            nv.ival = (cur ? cur->ival : 0) - 1;
            nv.sval[0] = '\0';
            lt_set_var(var, &nv);
            return;
        }
        if (**p == '=' && (*p)[1] != '=') {
            (*p)++;
            struct lt_val v = lt_eval_expr(p);
            lt_set_var(var, &v);
            return;
        }
        if (((*p)[0] == '+' || (*p)[0] == '-') && (*p)[1] == '=') {
            char op = (*p)[0];
            *p += 2;
            struct lt_val rhs = lt_eval_expr(p);
            struct lt_val *cur = lt_get_var(var);
            struct lt_val nv;
            nv.type = LT_VAL_INT;
            nv.ival = (cur ? cur->ival : 0) + (op == '+' ? rhs.ival : -rhs.ival);
            nv.sval[0] = '\0';
            lt_set_var(var, &nv);
            return;
        }
    }
    /* Skip unrecognized token to next separator */
    while (**p && **p != ';' && **p != '\n' && **p != '}')
        (*p)++;
}

/**
 * musr_cmd_node - Lightweight freestanding JavaScript-subset interpreter
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_node(int ac, char **av)
{
    if (ac < 2 || musr_strcmp(av[1], "-h") == 0 ||
        musr_strcmp(av[1], "--help") == 0) {
        out_puts("Usage: node [-v | --version | -e <code> | <file.js>]\n");
        out_puts("M4KK1 freestanding JS-subset runtime (let/var/const, console.log, if/for/while)\n");
        return;
    }
    if (musr_strcmp(av[1], "--version") == 0 || musr_strcmp(av[1], "-v") == 0) {
        out_puts("v20.11.0 (M4KK1-mini freestanding)\n");
        return;
    }

    lt_reset();
    if (musr_strcmp(av[1], "-e") == 0) {
        if (ac < 3) {
            out_puts("node: -e requires code string\n");
            musr_cmd_status = 1;
            return;
        }
        int o = 0;
        for (int i = 2; i < ac && o < LT_SRC_MAX - 2; i++) {
            if (i > 2) lt_src[o++] = ' ';
            const char *s = av[i];
            while (*s && o < LT_SRC_MAX - 2) lt_src[o++] = *s++;
        }
        lt_src[o] = '\0';
    } else {
        if (lt_load_file(av[1], lt_src, LT_SRC_MAX) < 0) {
            out_puts("node: cannot open ");
            out_puts(av[1]);
            out_putc('\n');
            musr_cmd_status = 1;
            return;
        }
    }

    const char *p = lt_src;
    while (*p && !lt_err) {
        js_skip_all(&p);
        if (!*p) break;
        const char *before = p;
        js_exec_stmt(&p, 0);
        if (p == before && *p) p++;
    }
    musr_cmd_status = lt_err ? 1 : 0;
}

/* ══════════════════════ LANG RUNTIME MANAGER ══════════════════════ */
struct lang_rt_info {
    const char *name;
    const char *kind;
    const char *version;
    const char *status;
    const char *bin_path;
    const char *note;
};

static const struct lang_rt_info lang_catalog[] = {
    { "ccf",     "Compiler",    "0.1.0",  "native",  "/bin/pcc",
      "Compiler Collection Forked (wraps /bin/pcc, emits ELF/.prog/.lf)" },
    { "python",  "Interpreter", "3.12.0", "native",  "builtin:python",
      "Built-in freestanding Python-subset runtime in m4sh" },
    { "nodejs",  "Interpreter", "20.11",  "native",  "builtin:node",
      "Built-in freestanding JavaScript-subset runtime in m4sh" },
    { "openjdk", "JDK/JVM",     "21-lts", "pkgmgr",  "/bin/javac",
      "Requires amd64 userland + JVM port (installable via pkgmgr -i openjdk)" },
    { "openjre", "JRE/JVM",     "21-lts", "pkgmgr",  "/bin/java",
      "Requires amd64 userland + JVM port (installable via pkgmgr -i openjre)" },
    { "go",      "Compiler",    "1.23",   "pkgmgr",  "/bin/go",
      "Cross-target toolchain package (installable via pkgmgr -i go)" },
    { "rust",    "Compiler",    "1.82",   "pkgmgr",  "/bin/rustc",
      "Cross-target LLVM toolchain package (installable via pkgmgr -i rust)" },
    { "zig",     "Compiler",    "0.13.0", "pkgmgr",  "/bin/zig",
      "Host Zig already builds M4KK1 spr_draw/mgl; native port via pkgmgr" },
    { "swift",   "Compiler",    "6.0",    "pkgmgr",  "/bin/swift",
      "Cross-target toolchain package (installable via pkgmgr -i swift)" },
    { NULL, NULL, NULL, NULL, NULL, NULL }
};

static int lang_check_file_exists(const char *path)
{
    if (!path || path[0] != '/') return 0;
    int fd = musr_sc_open(path, O_RDONLY);
    if (fd >= 0) {
        musr_sc_close(fd);
        return 1;
    }
    return 0;
}

static int lang_in_pkgmgr_db(const char *name)
{
    int fd = musr_sc_open("/etc/pkgmgr.db", O_RDONLY);
    if (fd < 0) return 0;
    static char db[2048];
    int n = musr_sc_read(fd, db, (int)sizeof(db) - 1);
    musr_sc_close(fd);
    if (n <= 0) return 0;
    db[n] = '\0';
    int nl = musr_strlen(name);
    for (int i = 0; i + nl <= n; i++) {
        if ((i == 0 || db[i - 1] == '\n') &&
            musr_strncmp(db + i, name, nl) == 0 &&
            (db[i + nl] == ' ' || db[i + nl] == '\n' || db[i + nl] == '\0'))
            return 1;
    }
    return 0;
}

/**
 * musr_cmd_lang - Language runtime & toolchain manager
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_lang(int ac, char **av)
{
    if (ac < 2 || musr_strcmp(av[1], "list") == 0) {
        out_puts("RUNTIME   KIND         VER      STATUS          LOCATION\n");
        out_puts("----------------------------------------------------------------\n");
        for (int i = 0; lang_catalog[i].name; i++) {
            const struct lang_rt_info *rt = &lang_catalog[i];
            const char *st = rt->status;
            if (musr_strcmp(st, "native") == 0 && rt->bin_path[0] == '/') {
                st = lang_check_file_exists(rt->bin_path) ? "native (ready)" : "missing";
            } else if (musr_strcmp(st, "native") == 0) {
                st = "native (ready)";
            } else if (lang_check_file_exists(rt->bin_path)) {
                st = "installed";
            } else if (lang_in_pkgmgr_db(rt->name)) {
                st = "queued (pkgmgr)";
            } else {
                st = "cross/roadmap";
            }
            out_puts(rt->name);
            int pad = 10 - musr_strlen(rt->name);
            while (pad-- > 0) out_putc(' ');
            out_puts(rt->kind);
            pad = 13 - musr_strlen(rt->kind);
            while (pad-- > 0) out_putc(' ');
            out_puts(rt->version);
            pad = 9 - musr_strlen(rt->version);
            while (pad-- > 0) out_putc(' ');
            out_puts(st);
            pad = 16 - musr_strlen(st);
            while (pad-- > 0) out_putc(' ');
            out_puts(rt->bin_path);
            out_putc('\n');
        }
        return;
    }

    if (musr_strcmp(av[1], "info") == 0 && ac >= 3) {
        for (int i = 0; lang_catalog[i].name; i++) {
            const struct lang_rt_info *rt = &lang_catalog[i];
            if (musr_strcmp(rt->name, av[2]) == 0 ||
                (musr_strcmp(av[2], "node") == 0 && musr_strcmp(rt->name, "nodejs") == 0)) {
                out_puts("Runtime:  "); out_puts(rt->name); out_putc('\n');
                out_puts("Kind:     "); out_puts(rt->kind); out_putc('\n');
                out_puts("Version:  "); out_puts(rt->version); out_putc('\n');
                out_puts("Binary:   "); out_puts(rt->bin_path); out_putc('\n');
                out_puts("Details:  "); out_puts(rt->note); out_putc('\n');
                return;
            }
        }
        out_puts("lang: unknown runtime: ");
        out_puts(av[2]);
        out_putc('\n');
        musr_cmd_status = 1;
        return;
    }

    if (musr_strcmp(av[1], "run") == 0 && ac >= 3) {
        const char *rt = av[2];
        if (musr_strcmp(rt, "python") == 0) {
            musr_cmd_python(ac - 2, av + 2);
            return;
        }
        if (musr_strcmp(rt, "node") == 0 || musr_strcmp(rt, "nodejs") == 0) {
            musr_cmd_node(ac - 2, av + 2);
            return;
        }
        if (musr_strcmp(rt, "ccf") == 0 || musr_strcmp(rt, "c") == 0) {
            musr_cmd_ccf(ac - 2, av + 2);
            return;
        }
        for (int i = 0; lang_catalog[i].name; i++) {
            if (musr_strcmp(lang_catalog[i].name, rt) == 0) {
                if (lang_check_file_exists(lang_catalog[i].bin_path)) {
                    out_puts("lang: launching ");
                    out_puts(lang_catalog[i].bin_path);
                    out_putc('\n');
                    int pid = musr_sc_fork();
                    if (pid == 0) {
                        m4k_spawn(lang_catalog[i].bin_path, 0);
                        m4k_exit(127);
                    }
                    int st = 0;
                    if (pid > 0) musr_sc_waitpid(pid, &st, 0);
                    musr_cmd_status = st;
                    return;
                }
                out_puts("lang: ");
                out_puts(rt);
                out_puts(" is not natively installed in this i386 image.\n");
                out_puts("Status: ");
                out_puts(lang_catalog[i].note);
                out_putc('\n');
                out_puts("Available native in-OS runtimes today: ccf (/bin/pcc), python, node.\n");
                out_puts("Queue package via: pkgmgr -i ");
                out_puts(rt);
                out_putc('\n');
                musr_cmd_status = 1;
                return;
            }
        }
        out_puts("lang: unknown runtime: ");
        out_puts(rt);
        out_putc('\n');
        musr_cmd_status = 1;
        return;
    }

    out_puts("Usage: lang [list | info <runtime> | run <runtime> [args...]]\n");
    out_puts("Runtimes: ccf, python, nodejs, openjdk, openjre, go, rust, zig, swift\n");
}
