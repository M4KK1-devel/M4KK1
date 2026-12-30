/*
 * M4KK1 4P1 - todo.c
 * Description: Todo manager & source-code TODO scanner
 *              (2026-12 manuscript idea: "Todo 可访问所有源代码中的 TODO").
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define TODO_DB_PATH "/etc/todo.db"
#define TODO_MAX_DEPTH 6

static int todo_scan_hits;

static int todo_has_token(const char *line)
{
	for (int i = 0; line[i] && line[i + 1] && line[i + 2] && line[i + 3]; i++) {
		if (line[i] == 'T' && line[i + 1] == 'O' &&
		    line[i + 2] == 'D' && line[i + 3] == 'O')
			return 1;
	}
	return 0;
}

static int todo_is_source_name(const char *name)
{
	int l = musr_strlen(name);
	if (l >= 2 && name[l - 2] == '.' && (name[l - 1] == 'c' || name[l - 1] == 'h'))
		return 1;
	if (l >= 4 && musr_strcmp(name + l - 4, ".4sh") == 0)
		return 1;
	if (l >= 4 && musr_strcmp(name + l - 4, ".asm") == 0)
		return 1;
	if (l >= 3 && musr_strcmp(name + l - 3, ".md") == 0)
		return 1;
	if (l >= 4 && musr_strcmp(name + l - 4, ".txt") == 0)
		return 1;
	return 0;
}

static void todo_scan_file(const char *path)
{
	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0)
		return;
	static char buf[4096];
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return;
	buf[n] = '\0';

	int lineno = 1;
	int i = 0;
	while (i < n) {
		char line[256];
		int li = 0;
		while (i < n && buf[i] != '\n' && buf[i] != '\r') {
			if (li < (int)sizeof(line) - 1)
				line[li++] = buf[i];
			i++;
		}
		line[li] = '\0';
		while (i < n && (buf[i] == '\n' || buf[i] == '\r'))
			i++;

		if (todo_has_token(line)) {
			out_puts(path);
			out_putc(':');
			print_u32((uint32_t)lineno);
			out_puts(": ");
			const char *p = line;
			while (*p == ' ' || *p == '\t')
				p++;
			out_puts(p);
			out_putc('\n');
			todo_scan_hits++;
		}
		lineno++;
	}
}

static void todo_scan_walk(const char *path, int depth)
{
	struct dirent de;
	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0)
		return;
	int is_dir = (musr_sc_getdents(fd, &de, 1) >= 0);
	musr_sc_close(fd);

	if (!is_dir) {
		if (todo_is_source_name(musr_basename(path)))
			todo_scan_file(path);
		return;
	}
	if (depth >= TODO_MAX_DEPTH)
		return;

	/* Skip pseudo filesystems */
	if (musr_strcmp(path, "/dev") == 0 || musr_strcmp(path, "/sys") == 0 ||
	    musr_strcmp(path, "/bin") == 0)
		return;

	fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0)
		return;
	char child[256];
	for (;;) {
		if (musr_sc_getdents(fd, &de, 1) <= 0)
			break;
		if (de.name[0] == '.' &&
		    (de.name[1] == '\0' || (de.name[1] == '.' && de.name[2] == '\0')))
			continue;
		if (musr_strcmp(path, "/") == 0) {
			child[0] = '/';
			musr_strncpy(child + 1, de.name, sizeof(child) - 2);
		} else {
			musr_path_join(child, (int)sizeof(child), path, de.name);
		}
		todo_scan_walk(child, depth + 1);
	}
	musr_sc_close(fd);
}

static void todo_list_db(void)
{
	int fd = musr_sc_open(TODO_DB_PATH, O_RDONLY);
	if (fd < 0) {
		out_puts("No personal TODO items. Use 'todo add <text>' or 'todo scan [dir]'.\n");
		return;
	}
	static char buf[2048];
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0) {
		out_puts("No personal TODO items.\n");
		return;
	}
	buf[n] = '\0';
	int idx = 1, i = 0;
	while (i < n) {
		int start = i;
		while (i < n && buf[i] != '\n')
			i++;
		if (i > start) {
			out_puts("[");
			print_u32((uint32_t)idx++);
			out_puts("] ");
			for (int k = start; k < i; k++)
				out_putc(buf[k]);
			out_putc('\n');
		}
		if (i < n)
			i++;
	}
}

static int todo_write_all(int fd, const char *p, int len)
{
	int off = 0;
	while (off < len) {
		int w = musr_sc_write(fd, p + off, len - off);
		if (w <= 0)
			return -1;
		off += w;
	}
	return 0;
}

static void todo_add_item(int ac, char **av)
{
	static char buf[1024];
	const char *tmp_path = "/etc/todo.db.tmp";
	musr_sc_unlink(tmp_path);
	int wfd = musr_sc_open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC);
	if (wfd < 0) {
		out_puts("todo: cannot write /etc/todo.db\n");
		musr_cmd_status = 1;
		return;
	}
	int ok = 1;
	int fd = musr_sc_open(TODO_DB_PATH, O_RDONLY);
	if (fd >= 0) {
		for (;;) {
			int r = musr_sc_read(fd, buf, (int)sizeof(buf));
			if (r < 0) { ok = 0; break; }
			if (r == 0) break;
			if (todo_write_all(wfd, buf, r) != 0) { ok = 0; break; }
		}
		musr_sc_close(fd);
	}
	if (ok && todo_write_all(wfd, "[ ] ", 4) != 0) ok = 0;
	for (int i = 2; ok && i < ac; i++) {
		if (i > 2 && todo_write_all(wfd, " ", 1) != 0) { ok = 0; break; }
		if (todo_write_all(wfd, av[i], musr_strlen(av[i])) != 0) { ok = 0; break; }
	}
	if (ok && todo_write_all(wfd, "\n", 1) != 0) ok = 0;
	int c_rc = musr_sc_close(wfd);
	if (!ok || c_rc != 0 || musr_sc_rename(tmp_path, TODO_DB_PATH) != 0) {
		musr_sc_unlink(tmp_path);
		out_puts("todo: failed to update /etc/todo.db (existing items preserved)\n");
		musr_cmd_status = 1;
		return;
	}
	out_puts("todo: added.\n");
}

/**
 * musr_cmd_todo - Personal TODO tracker & source-tree TODO scanner
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_todo(int ac, char **av)
{
	if (ac < 2 || musr_strcmp(av[1], "list") == 0) {
		todo_list_db();
		return;
	}
	if (musr_strcmp(av[1], "--help") == 0 || musr_strcmp(av[1], "-h") == 0) {
		out_puts("Usage: todo [list | add <text> | scan [path] | clear]\n");
		out_puts("Tracks personal TODOs and scans source files (.c/.h/.4sh/.asm/.md) for TODO.\n");
		return;
	}
	if (musr_strcmp(av[1], "add") == 0 && ac >= 3) {
		todo_add_item(ac, av);
		return;
	}
	if (musr_strcmp(av[1], "clear") == 0) {
		int fd = musr_sc_open(TODO_DB_PATH, O_WRONLY | O_CREAT | O_TRUNC);
		if (fd >= 0)
			musr_sc_close(fd);
		out_puts("todo: cleared.\n");
		return;
	}
	if (musr_strcmp(av[1], "scan") == 0) {
		char root[256];
		cwd_to_abs(ac >= 3 ? av[2] : ".", root, (int)sizeof(root));
		todo_scan_hits = 0;
		todo_scan_walk(root, 0);
		out_puts("todo scan: ");
		print_u32((uint32_t)todo_scan_hits);
		out_puts(" TODO(s) found under ");
		out_puts(root);
		out_putc('\n');
		return;
	}
	out_puts("Usage: todo [list | add <text> | scan [path] | clear]\n");
	musr_cmd_status = 1;
}
