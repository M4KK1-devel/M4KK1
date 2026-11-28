/*
 * M4KK1 4P1 - glob.c
 * Description: shell pathname expansion (wildcards)
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * m4sh expanded $VARS but never touched wildcards: `ls *.c` passed the
 * literal string "*.c" to ls, which then reported a missing file.  On a
 * system where every command lives in one directory that is the
 * difference between a shell you can work in and one you cannot.
 *
 * Expansion happens on the raw command line, before tokenisation, so
 * quoting can suppress it: a word that contains a quote or a backslash
 * is copied through untouched and tokenise_quoted() strips the quotes
 * as usual afterwards.  That gives `ls '*'`, `ls \*` and `ls "*"` the
 * literal meaning they must have, at the cost of `ls "a"*` not
 * expanding — a trade that keeps the rule explicable in one sentence.
 */

#include "../m4sh.h"

#define GLOB_MAX_MATCHES 48
#define GLOB_NAME_MAX    256
#define GLOB_DIRLIST_MAX 1024
/* How many times the directory part itself may be re-expanded.  Each
 * level costs another GLOB_MAX_MATCHES * GLOB_NAME_MAX frame (12 KB),
 * and the ring-3 stack is 64 KB, so 2 is the ceiling: it covers
 * "* / * / x" but not pathological patterns. */
#define GLOB_MAX_DEPTH   2

/**
 * glob_match - match one path component against a pattern
 * @pat:  pattern, may contain '*', '?' and '[...]'
 * @name: candidate name
 *
 * Return: 1 on match, 0 otherwise.
 *
 * Backtracking over '*' only: every other metacharacter consumes
 * exactly one character, so a single remembered star position is
 * enough.  This is the classic linear-space algorithm and needs no
 * recursion (the kernel stack of a ring-3 shell is still small).
 */
int musr_glob_match(const char *pat, const char *name)
{
    const char *star_pat = 0;
    const char *star_name = 0;

    while (*name) {
        if (*pat == '*') {
            /* Collapse runs of '*' and remember where to retry. */
            while (*pat == '*')
                pat++;
            if (!*pat)
                return 1;
            star_pat = pat;
            star_name = name;
            continue;
        }
        if (*pat == '?') {
            pat++;
            name++;
            continue;
        }
        if (*pat == '[') {
            const char *q = pat + 1;
            int negate = 0;
            int hit = 0;
            if (*q == '!' || *q == '^') {
                negate = 1;
                q++;
            }
            while (*q && *q != ']') {
                if (q[1] == '-' && q[2] && q[2] != ']') {
                    if ((unsigned char)*name >= (unsigned char)q[0]
                        && (unsigned char)*name <= (unsigned char)q[2])
                        hit = 1;
                    q += 3;
                } else {
                    if (*name == *q)
                        hit = 1;
                    q++;
                }
            }
            if (*q == ']') {
                if (hit == negate) {
                    /* No match: fall back to the last star, if any. */
                    if (!star_pat)
                        return 0;
                    pat = star_pat;
                    name = ++star_name;
                    continue;
                }
                pat = q + 1;
                name++;
                continue;
            }
            /* Unterminated '[': treat it as a literal. */
            if (*pat != *name) {
                if (!star_pat)
                    return 0;
                pat = star_pat;
                name = ++star_name;
                continue;
            }
            pat++;
            name++;
            continue;
        }
        if (*pat != *name) {
            if (!star_pat)
                return 0;
            pat = star_pat;
            name = ++star_name;
            continue;
        }
        pat++;
        name++;
    }
    while (*pat == '*')
        pat++;
    return *pat == 0;
}

static int glob_has_meta(const char *s)
{
    while (*s) {
        if (*s == '*' || *s == '?' || *s == '[')
            return 1;
        s++;
    }
    return 0;
}

/* Append one matched path to the output, escaping spaces so that the
 * result survives the later re-tokenisation as a single word. */
static int glob_emit(char *out, int osize, int *pos, const char *s)
{
    if (*pos > 0) {
        if (*pos + 1 >= osize)
            return -1;
        out[(*pos)++] = ' ';
    }
    while (*s) {
        if (*s == ' ') {
            if (*pos + 2 >= osize)
                return -1;
            out[(*pos)++] = '\\';
        } else if (*pos + 1 >= osize) {
            return -1;
        }
        out[(*pos)++] = *s++;
    }
    out[*pos] = '\0';
    return 0;
}

/* Directory order on YAFS is btree order (a 16-bit name hash), which
 * looks random to a human.  A shell must hand commands a sorted list —
 * `cat *.txt` and `ls *` are only reproducible that way. */
static void glob_sort(char **v, int n)
{
    int i, j;
    for (i = 1; i < n; i++) {
        char *key = v[i];
        j = i - 1;
        while (j >= 0 && musr_strcmp(v[j], key) > 0) {
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = key;
    }
}

static int glob_expand_d(const char *word, char *out, int osize, int depth);

/**
 * musr_glob_expand - expand one word against the filesystem
 * @word:  raw word from the command line
 * @out:   output buffer (space-separated, sorted matches)
 * @osize: size of @out
 *
 * Return: 1 if @word was a wildcard with at least one match (and @out
 *         holds the expansion), 0 if the caller should use @word as-is.
 */
int musr_glob_expand(const char *word, char *out, int osize)
{
    return glob_expand_d(word, out, osize, 0);
}

/**
 * glob_collect - append the matches of @pat found in one directory
 * @dname:       directory as the user spelled it ("" = current one)
 * @pat:         pattern for one path component
 * @trail_slash: the original word ended in '/', so only directories
 *               qualify and the slash is re-attached to each result
 * @store:       backing storage for the returned names
 * @names:       in/out vector of matched paths
 * @pn:          in/out count
 *
 * Results are spelled the way the user typed the directory, so a
 * relative pattern yields relative matches.
 */
static void glob_collect(const char *dname, const char *pat,
                         int trail_slash,
                         char (*store)[GLOB_NAME_MAX], char **names,
                         int *pn)
{
    char absdir[GLOB_NAME_MAX * 2];
    char full[GLOB_NAME_MAX * 2];
    struct dirent de;
    int fd;

    /* The VFS does not resolve relative paths for us (every command
     * goes through cwd_to_abs), so "" has to be spelled out. */
    cwd_to_abs(dname, absdir, (int)sizeof(absdir));
    fd = musr_sc_open(absdir, O_RDONLY);
    if (fd < 0)
        return;
    while (*pn < GLOB_MAX_MATCHES
           && musr_sc_getdents(fd, &de, 1) > 0) {
        if (de.name[0] == '.'
            && (de.name[1] == '\0'
                || (de.name[1] == '.' && de.name[2] == '\0')))
            continue;
        /* A hidden file only matches a pattern that starts with '.'. */
        if (de.name[0] == '.' && pat[0] != '.')
            continue;
        if (!musr_glob_match(pat, de.name))
            continue;
        if (trail_slash && de.type != 2)
            continue;
        if (musr_strlen(dname) + musr_strlen(de.name) + 3
            >= (int)sizeof(full))
            continue;
        musr_strncpy(full, dname, sizeof(full));
        if (*dname && musr_strcmp(dname, "/") != 0)
            musr_strcat(full, "/");
        musr_strcat(full, de.name);
        if (trail_slash)
            musr_strcat(full, "/");
        musr_strncpy(store[*pn], full, GLOB_NAME_MAX);
        names[*pn] = store[*pn];
        (*pn)++;
    }
    musr_sc_close(fd);
}

/**
 * glob_expand_d - worker for musr_glob_expand, with a recursion depth
 * @word:  word or (at depth > 0) a space-separated directory list
 * @out:   output buffer
 * @osize: size of @out
 * @depth: 0 for the user's word, +1 each time the directory part itself
 *         contains wildcards ("* / * / x" needs two levels)
 *
 * Return: 1 on at least one match, 0 otherwise.
 *
 * Only the last component is matched here.  When the part before the
 * final '/' still has metacharacters it is expanded by a recursive call
 * and the tail component is then matched inside each resulting
 * directory.  That is what makes a star-star pattern with a slash in
 * the middle work, without a full component-at-a-time path walker (and
 * without the scratch space such a walker would need).
 */
static int glob_expand_d(const char *word, char *out, int osize, int depth)
{
    char dir[GLOB_NAME_MAX];
    char trimmed[GLOB_NAME_MAX];
    char dirlist[GLOB_DIRLIST_MAX];
    char pat[GLOB_NAME_MAX];
    char *names[GLOB_MAX_MATCHES];
    /* On the stack, not in BSS: m4shg has under 3 KB of headroom before
     * it runs into sprach's load address, so any new static array has to
     * be paid for out of the frame instead. */
    char store[GLOB_MAX_MATCHES][GLOB_NAME_MAX];
    int nnames = 0;
    int dirlen = 0;
    int pos = 0;
    int trail_slash = 0;
    int have_list = 0;
    int wlen;
    const char *p;
    int i;

    if (!word || !*word)
        return 0;
    if (depth > GLOB_MAX_DEPTH)
        return 0;
    /* Quoting anywhere in the word suppresses expansion. */
    for (p = word; *p; p++)
        if (*p == '\'' || *p == '"' || *p == '\\')
            return 0;
    if (!glob_has_meta(word))
        return 0;

    /* A trailing slash means "directories only", as in the idiom where
     * a star is followed by one.  Strip it before matching and put it
     * back on every result, otherwise the last component is empty and
     * nothing can match. */
    wlen = musr_strlen(word);
    while (wlen > 1 && word[wlen - 1] == '/') {
        trail_slash = 1;
        wlen--;
    }
    if (wlen >= GLOB_NAME_MAX)
        return 0;
    for (int k = 0; k < wlen; k++)
        trimmed[k] = word[k];
    trimmed[wlen] = '\0';
    /* Work on the copy, never on the caller's string: word may be a
     * literal, and the caller owns it. */
    word = trimmed;

    /* Split at the last '/': the tail is the pattern, the head is the
     * directory to walk.  No '/' means the current directory, which is
     * spelled "" so the expansion keeps the bare name the user typed. */
    p = word;
    {
        const char *slash = 0;
        const char *q;
        for (q = word; *q; q++)
            if (*q == '/')
                slash = q;
        if (slash) {
            dirlen = (int)(slash - word);
            if (dirlen == 0) {
                musr_strncpy(dir, "/", sizeof(dir));
            } else {
                if (dirlen >= GLOB_NAME_MAX)
                    return 0;
                for (i = 0; i < dirlen; i++)
                    dir[i] = word[i];
                dir[dirlen] = '\0';
            }
            p = slash + 1;
        } else {
            dir[0] = '\0';
            dirlen = -1;
        }
    }
    if (musr_strlen(p) >= GLOB_NAME_MAX)
        return 0;
    musr_strncpy(pat, p, sizeof(pat));
    if (!*pat)
        return 0;

    /* The directory part may itself be a wildcard ("*" in a pattern like
     * star slash star). Expand it first, then match the tail inside each
     * hit.  dirlist holds them space-separated in the caller's spelling,
     * so the final results look like the pattern the user typed. */
    if (dirlen >= 0 && glob_has_meta(dir)) {
        if (!glob_expand_d(dir, dirlist, (int)sizeof(dirlist), depth + 1))
            return 0;
        have_list = 1;
    }

    if (dirlen < 0) {
        /* No directory part: match the tail against the current
         * directory and emit bare names, so `ls *.txt` prints "a.txt"
         * rather than "./a.txt". */
        glob_collect("", pat, trail_slash, store, names, &nnames);
    } else if (!have_list) {
        glob_collect(dir, pat, trail_slash, store, names, &nnames);
    } else {
        /* Walk the expanded directory list.  "\ " is the escape
         * glob_emit put in front of a real space inside a name. */
        int dpos = 0;

        while (dirlist[dpos]) {
            char dspell[GLOB_NAME_MAX];
            int k = 0;

            while (dirlist[dpos] && dirlist[dpos] != ' ') {
                if (dirlist[dpos] == '\\' && dirlist[dpos + 1] == ' ') {
                    if (k < GLOB_NAME_MAX - 1)
                        dspell[k++] = ' ';
                    dpos += 2;
                    continue;
                }
                if (k < GLOB_NAME_MAX - 1)
                    dspell[k++] = dirlist[dpos];
                dpos++;
            }
            dspell[k] = '\0';
            while (dirlist[dpos] == ' ')
                dpos++;
            glob_collect(dspell, pat, trail_slash, store, names, &nnames);
        }
    }

    if (nnames == 0)
        return 0;

    glob_sort((char **)names, nnames);

    for (i = 0; i < nnames; i++)
        if (glob_emit(out, osize, &pos, names[i]) < 0)
            return 0;
    return 1;
}

/**
 * musr_glob_line - expand every wildcard word of a command line
 * @in:    command line (quotes still present)
 * @out:   expanded line
 * @osize: size of @out
 *
 * Return: 1 if anything expanded, 0 if @out is a plain copy.
 *
 * Words are delimited on unquoted blanks only, so `echo "a b" *` keeps
 * the quoted pair together while expanding the star.
 */
int musr_glob_line(const char *in, char *out, int osize)
{
    char word[512];
    char exp[1024];
    int pos = 0;
    int changed = 0;
    int in_single = 0;
    int in_double = 0;

    if (!in || !out || osize <= 0)
        return 0;

    while (*in) {
        int wl = 0;
        while (*in == ' ' || *in == '\t')
            in++;
        if (!*in)
            break;
        while (*in && (wl < (int)sizeof(word) - 1)) {
            char c = *in;
            if (c == '\'' && !in_double)
                in_single = !in_single;
            else if (c == '"' && !in_single)
                in_double = !in_double;
            else if ((c == ' ' || c == '\t') && !in_single && !in_double)
                break;
            word[wl++] = c;
            in++;
        }
        word[wl] = '\0';

        if (musr_glob_expand(word, exp, (int)sizeof(exp))) {
            int need = (int)musr_strlen(exp);
            if (pos + need + 2 >= osize)
                break;
            if (pos > 0)
                out[pos++] = ' ';
            musr_strncpy(out + pos, exp, (size_t)(osize - pos));
            pos += need;
            changed = 1;
        } else {
            if (pos + wl + 2 >= osize)
                break;
            if (pos > 0)
                out[pos++] = ' ';
            musr_strncpy(out + pos, word, (size_t)(osize - pos));
            pos += wl;
        }
        out[pos] = '\0';
    }
    out[pos] = '\0';
    return changed;
}
