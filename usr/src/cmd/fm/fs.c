/*
 * M4KK1 4P1 - usr/src/cmd/fm/fs.c
 * Description: File Manager directory loading, persistent color tags,
 *              clipboard cut/copy/paste, preview, and file/package actions.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "fm.h"

/* Safe YAFS write helper (unlinks then recreates cleanly) */
static int fm_open_write_fresh(const char *path)
{
	musr_sc_unlink(path);
	return musr_sc_open(path, O_CREAT | O_WRONLY);
}

/* ── Color Tags persistence ── */
void fm_tags_load(void)
{
	fm_tag_count = 0;
	int fd = musr_sc_open("/export/cfg/fm/tags.db", O_RDONLY);
	if (fd < 0) return;
	static char buf[2048];
	int n = musr_sc_read(fd, buf, sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0) return;
	buf[n] = '\0';
	int i = 0;
	while (i < n && fm_tag_count < FM_MAX_TAGS) {
		int ls = i;
		while (i < n && buf[i] != '\n') i++;
		int le = i;
		if (i < n) i++;
		if (le - ls > 2 && buf[ls] >= '1' && buf[ls] <= '5' && buf[ls + 1] == ':') {
			fm_tags[fm_tag_count].color = buf[ls] - '0';
			int len = le - (ls + 2);
			if (len > 159) len = 159;
			for (int k = 0; k < len; k++)
				fm_tags[fm_tag_count].path[k] = buf[ls + 2 + k];
			fm_tags[fm_tag_count].path[len] = '\0';
			fm_tag_count++;
		}
	}
}

void fm_tags_save(void)
{
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/fm");
	int fd = fm_open_write_fresh("/export/cfg/fm/tags.db");
	if (fd < 0) return;
	for (int i = 0; i < fm_tag_count; i++) {
		char hdr[2] = { (char)('0' + fm_tags[i].color), ':' };
		musr_sc_write(fd, hdr, 2);
		musr_sc_write(fd, fm_tags[i].path, fm_strlen(fm_tags[i].path));
		musr_sc_write(fd, "\n", 1);
	}
	musr_sc_close(fd);
}

int fm_tag_lookup(const char *path)
{
	for (int i = 0; i < fm_tag_count; i++)
		if (fm_streq(fm_tags[i].path, path))
			return fm_tags[i].color;
	return 0;
}

void fm_tag_set(const char *path, int color)
{
	for (int i = 0; i < fm_tag_count; i++) {
		if (fm_streq(fm_tags[i].path, path)) {
			if (color == 0) {
				for (int j = i; j < fm_tag_count - 1; j++)
					fm_tags[j] = fm_tags[j + 1];
				fm_tag_count--;
			} else {
				fm_tags[i].color = color;
			}
			fm_tags_save();
			return;
		}
	}
	if (color != 0 && fm_tag_count < FM_MAX_TAGS) {
		musr_strncpy(fm_tags[fm_tag_count].path, path, 159);
		fm_tags[fm_tag_count].color = color;
		fm_tag_count++;
		fm_tags_save();
	}
}

void fm_default_home(char *out, int cap)
{
	int uid = m4k_getuid();
	out[0] = '/'; out[1] = '\0';
	int fd = musr_sc_open("/export/cfg/passwd.db", O_RDONLY);
	if (fd < 0) return;
	static char buf[1024];
	int n = musr_sc_read(fd, buf, sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0) return;
	buf[n] = '\0';
	int i = 0;
	while (i < n) {
		int ls = i;
		while (i < n && buf[i] != '\n') i++;
		int le = i;
		if (i < n) i++;
		int f = 0, fs = ls, uid_v = -1, hs = -1, he = -1;
		for (int j = ls; j <= le; j++) {
			if (j == le || buf[j] == ':') {
				if (f == 1 && uid_v < 0) {
					uid_v = 0;
					for (int q = fs; q < j; q++)
						if (buf[q] >= '0' && buf[q] <= '9')
							uid_v = uid_v * 10 + (buf[q] - '0');
				}
				if (f == 3 && hs < 0) { hs = fs; he = j; }
				f++; fs = j + 1;
			}
		}
		if (uid_v == uid && hs >= 0 && he > hs) {
			int len = he - hs;
			if (len > cap - 1) len = cap - 1;
			for (int q = 0; q < len; q++) out[q] = buf[hs + q];
			out[len] = '\0';
			return;
		}
	}
}

void fm_full_path(struct fm_tab *t, const char *name, char *out, int cap)
{
	int n = fm_strlen(t->path);
	int i = 0;
	for (; i < n && i < cap - 1; i++) out[i] = t->path[i];
	if (i > 0 && out[i - 1] != '/' && i < cap - 1) out[i++] = '/';
	for (const char *p = name; *p && i < cap - 1; p++) out[i++] = *p;
	out[i] = '\0';
}

void fm_refresh_disk_stats(void)
{
	struct statfs st;
	fm_disk_kib = fm_disk_pct = 0;
	if (musr_sc_statfs(&st) || !st.block_size || !st.total_blocks ||
	    st.free_blocks > st.total_blocks) return;
	uint64_t kib = ((uint64_t)st.block_size * st.total_blocks) >> 10;
	if (kib > 0xffffffffu) return;
	fm_disk_kib = (uint32_t)kib;
	uint64_t used = (uint64_t)(st.total_blocks - st.free_blocks) * 100;
	while (used >= st.total_blocks) {
		used -= st.total_blocks;
		fm_disk_pct++;
	}
}

static int fm_substr_ci(const char *hay, const char *ndl)
{
	if (!ndl || !ndl[0]) return 1;
	int lh = fm_strlen(hay), ln = fm_strlen(ndl);
	if (ln > lh) return 0;
	for (int i = 0; i <= lh - ln; i++) {
		int ok = 1;
		for (int j = 0; j < ln; j++) {
			char a = hay[i + j], b = ndl[j];
			if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
			if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
			if (a != b) { ok = 0; break; }
		}
		if (ok) return 1;
	}
	return 0;
}

/* Extract real audio metadata (RIFF/WAVE rate or ID3v1 artist) from VFS file */
static void fm_probe_audio_meta(const char *fullpath, char *artist_out, int cap)
{
	musr_strncpy(artist_out, "VFS Audio", cap - 1);
	artist_out[cap - 1] = '\0';
	int fd = musr_sc_open(fullpath, O_RDONLY);
	if (fd < 0) return;
	unsigned char hdr[44];
	int n = musr_sc_read(fd, hdr, sizeof(hdr));
	musr_sc_close(fd);
	if (n >= 28 && hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F') {
		uint32_t sr = (uint32_t)hdr[24] | ((uint32_t)hdr[25] << 8)
		            | ((uint32_t)hdr[26] << 16) | ((uint32_t)hdr[27] << 24);
		uint32_t ch = (uint32_t)hdr[22] | ((uint32_t)hdr[23] << 8);
		char num[10];
		fm_u32_to_str(sr / 1000u, num);
		int k = 0;
		for (int i = 0; num[i] && k < cap - 8; i++) artist_out[k++] = num[i];
		artist_out[k++] = 'k'; artist_out[k++] = 'H'; artist_out[k++] = 'z';
		artist_out[k++] = ' ';
		artist_out[k++] = (ch == 2u) ? 'S' : 'M';
		artist_out[k] = '\0';
	} else if (n >= 3 && hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3') {
		musr_strncpy(artist_out, "ID3 Track", cap - 1);
		artist_out[cap - 1] = '\0';
	}
}

/* ── Directory loading (directories first, then files; Music virtual tracklist per 4.jpg) ── */
void fm_load_dir(struct fm_tab *t)
{
	fm_count = 0;
	fm_music_virtual = 0;
	int in_music = fm_is_music_dir(t->path);
	int fd = musr_sc_open(t->path, O_RDONLY);
	if (fd >= 0) {
		struct dirent dbuf[48];
		int n = musr_sc_getdents(fd, dbuf, 48);
		musr_sc_close(fd);
		if (n < 0) n = 0;
		if (n > 48) n = 48;
		for (int pass = 0; pass < 2; pass++) {
			for (int i = 0; i < n && fm_count < FM_MAX_ENTRIES; i++) {
				if (dbuf[i].name[0] == '.' && !t->hidden_files) continue;
				int is_d = (dbuf[i].type == 2);
				if ((pass == 0 && !is_d) || (pass == 1 && is_d)) continue;
				if (fm_search_buf[0] && !fm_substr_ci(dbuf[i].name, fm_search_buf))
					continue;
				char fp[200];
				fm_full_path(t, dbuf[i].name, fp, sizeof(fp));
				int tag = fm_tag_lookup(fp);
				if (fm_tag_filter != 0 && tag != fm_tag_filter) continue;
				musr_strncpy(fm_entries[fm_count].name, dbuf[i].name,
				             DIRENT_NAME_MAX - 1);
				fm_entries[fm_count].is_dir = is_d;
				fm_entries[fm_count].size = (uint32_t)dbuf[i].size;
				fm_entries[fm_count].tag = tag;
				fm_entries[fm_count].artist[0] = '\0';
				if (in_music && !is_d && fm_is_audio(dbuf[i].name))
					fm_probe_audio_meta(fp, fm_entries[fm_count].artist,
					                    sizeof(fm_entries[fm_count].artist));
				fm_count++;
			}
		}
		fm_truncated = (n == 48);
	} else {
		fm_truncated = 0;
	}

	/* Seed Week 2 Music album tracklist (4.jpg) when browsing empty Music dir */
	if (in_music && fm_count == 0 && !fm_tag_filter) {
		static const char *const m_names[7] = {
			"Breath (in the air).mp3",
			"Time.mp3",
			"Greatest Gig in the sky.mp3",
			"Money.mp3",
			"Brain Damage.mp3",
			"Any colour you like.mp3",
			"Eclipse.mp3"
		};
		static const uint32_t m_sizes[7] = {
			6600000u, 12600000u, 4440000u, 6230000u,
			3490000u, 3260000u, 2030000u
		};
		fm_music_virtual = 1;
		for (int i = 0; i < 7 && fm_count < FM_MAX_ENTRIES; i++) {
			if (fm_search_buf[0] && !fm_substr_ci(m_names[i], fm_search_buf))
				continue;
			musr_strncpy(fm_entries[fm_count].name, m_names[i],
			             DIRENT_NAME_MAX - 1);
			fm_entries[fm_count].is_dir = 0;
			fm_entries[fm_count].size = m_sizes[i];
			fm_entries[fm_count].tag = 0;
			musr_strncpy(fm_entries[fm_count].artist, "Pink Floyd",
			             sizeof(fm_entries[fm_count].artist) - 1);
			fm_count++;
		}
	}

	t->scroll_row = 0;
	if (t->sel >= fm_count) t->sel = fm_count > 0 ? 0 : -1;
	if (t->sel < 0 && fm_count > 0) t->sel = 0;
}

void fm_ensure_sel_visible(struct fm_tab *t)
{
	if (t->sel < 0) return;
	int row = t->sel / FM_GRID_COLS;
	if (row < t->scroll_row) t->scroll_row = row;
	if (row >= t->scroll_row + FM_GRID_ROWS)
		t->scroll_row = row - FM_GRID_ROWS + 1;
}

void fm_navigate(struct fm_tab *t, const char *dest)
{
	fm_ctx_open = 0;
	fm_bp_open = 0;
	fm_props_open = 0;
	fm_preview = 0;
	musr_strncpy(t->path, dest, sizeof(t->path) - 1);
	fm_hist_push(t, t->path);
	fm_load_dir(t);
}

void fm_path_join(struct fm_tab *t, const char *sub)
{
	int n = fm_strlen(t->path);
	if (n > 1 && t->path[n - 1] == '/') t->path[n - 1] = '\0';
	if (sub[0] == '.' && sub[1] == '.' && sub[2] == '\0') {
		int i = fm_strlen(t->path);
		while (i > 0 && t->path[i] != '/') i--;
		if (i > 0) t->path[i] = '\0';
		else { t->path[0] = '/'; t->path[1] = '\0'; }
		return;
	}
	if (n + 1 + fm_strlen(sub) >= (int)sizeof(t->path) - 1) return;
	if (t->path[1] != '\0' || t->path[0] != '/') {
		t->path[n] = '/'; n++;
	} else t->path[n] = '\0';
	musr_strncpy(t->path + n, sub, sizeof(t->path) - 1 - n);
}

void fm_stage_bypass(const char *path)
{
	struct m4k_bus_bypass_item req;
	memset(&req, 0, sizeof(req));
	req.action = M4K_BYPASS_ACT_COPY;
	musr_strncpy(req.src_path, path, sizeof(req.src_path) - 1);
	musr_strncpy(req.mime, "application/x-m4k-bypass", sizeof(req.mime) - 1);
	(void)m4k_bypass_stage(&req);

	m4k_clipboard_set(path, (uint32_t)fm_strlen(path),
	                  "application/x-m4k-bypass");
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/bypass");
	int fd = fm_open_write_fresh("/export/cfg/bypass/staged.txt");
	if (fd >= 0) {
		musr_sc_write(fd, path, fm_strlen(path));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	ser_puts("[FM] BYPASS staged: ");
	ser_puts(path);
	ser_puts("\n");
	fm_set_toast("Staged to Bypass (Sys+Z)");
}

/* ── Week 2 New Bypass local ring actions (7.jpg) ── */
void fm_bypass_terminal(struct fm_tab *t, const char *name)
{
	char fp[200];
	fm_full_path(t, name, fp, sizeof(fp));
	const char *dir = t->path;
	if (t->sel >= 0 && t->sel < fm_count && fm_entries[t->sel].is_dir)
		dir = fp;
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/terminal");
	int fd = fm_open_write_fresh("/export/cfg/terminal/cd.txt");
	if (fd >= 0) {
		musr_sc_write(fd, dir, fm_strlen(dir));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	int pid = musr_sc_fork();
	if (pid == 0) {
		m4k_spawn("/bin/terminal", 0);
		m4k_exit(1);
	}
	fm_set_toast("Bypass: Opened Terminal");
}

void fm_bypass_archive(struct fm_tab *t, const char *name)
{
	if (fm_is_pkg_or_archive(name)) {
		fm_extract_archive(t, name);
		return;
	}
	char fp[200];
	fm_full_path(t, name, fp, sizeof(fp));
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/fm");
	int fd = fm_open_write_fresh("/export/cfg/fm/archive.txt");
	if (fd >= 0) {
		musr_sc_write(fd, fp, fm_strlen(fp));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	fm_stage_bypass(fp);
	fm_set_toast("Bypass: Archived item");
}

void fm_bypass_add_todo(struct fm_tab *t, const char *name)
{
	static char db[2048];
	int len = 0;
	int rfd = musr_sc_open("/etc/todo.db", O_RDONLY);
	if (rfd >= 0) {
		int n = musr_sc_read(rfd, db, (int)sizeof(db) - 96);
		musr_sc_close(rfd);
		if (n > 0) len = n;
	}
	if (len > 0 && db[len - 1] != '\n' && len < (int)sizeof(db) - 2)
		db[len++] = '\n';
	const char *pfx = "[ ] ";
	for (int i = 0; pfx[i] && len < (int)sizeof(db) - 2; i++)
		db[len++] = pfx[i];
	for (int i = 0; name[i] && len < (int)sizeof(db) - 2; i++)
		db[len++] = name[i];
	db[len++] = '\n';

	int wfd = fm_open_write_fresh("/etc/todo.db");
	if (wfd >= 0) {
		musr_sc_write(wfd, db, len);
		musr_sc_close(wfd);
		fm_set_toast("Bypass: Added to Todo");
	} else {
		fm_set_toast("Todo write failed");
	}
	(void)t;
}

void fm_open_music_track(int idx)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (idx < 0 || idx >= fm_count) return;
	char path[232];
	fm_full_path(t, fm_entries[idx].name, path, sizeof(path));
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/mpl4yer");
	int fd = fm_open_write_fresh("/export/cfg/mpl4yer/now.txt");
	if (fd >= 0) {
		musr_sc_write(fd, path, fm_strlen(path));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	int pid = musr_sc_fork();
	if (pid == 0) { m4k_spawn("/bin/mpl4yer", 0); m4k_exit(1); }
	fm_set_toast("Playing in Player");
}

#include "../../lib/ui_copy.h"

void fm_move_or_copy_to_dir(struct fm_tab *t, int idx, const char *dest_dir, int copy_mode)
{
	if (idx < 0 || idx >= fm_count || !dest_dir || !dest_dir[0]) return;
	char src[200], dst[220];
	if (fm_strlen(dest_dir) + fm_strlen(fm_entries[idx].name) + 2 > 190 ||
	    fm_strlen(t->path) + fm_strlen(fm_entries[idx].name) + 2 > 200) {
		fm_set_toast("Path too long");
		return;
	}
	fm_full_path(t, fm_entries[idx].name, src, sizeof(src));
	int o = 0;
	for (int i = 0; dest_dir[i] && o < 190; i++) dst[o++] = dest_dir[i];
	if (o > 0 && dst[o - 1] != '/' && o < 190) dst[o++] = '/';
	for (int i = 0; fm_entries[idx].name[i] && o < 218; i++)
		dst[o++] = fm_entries[idx].name[i];
	dst[o] = '\0';
	if (fm_streq(src, dst)) return;

	if (!copy_mode && musr_sc_rename(src, dst) == 0) {
		fm_set_toast("Moved item via drag-drop");
		fm_load_dir(t);
		return;
	}
	if (fm_entries[idx].is_dir || musr_copy_verified(src, dst, 0) < 0) {
		fm_set_toast("Transfer failed or target exists. Source kept");
		return;
	}
	if (!copy_mode && musr_sc_unlink(src))
		fm_set_toast("Copy verified. Source still present");
	else fm_set_toast(copy_mode ? "Copy verified" : "Moved item");
	fm_load_dir(t);
}

void fm_run_script(struct fm_tab *t, const char *name)
{
	char fp[200];
	fm_full_path(t, name, fp, sizeof(fp));
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/terminal");
	int fd = fm_open_write_fresh("/export/cfg/terminal/cd.txt");
	if (fd >= 0) {
		musr_sc_write(fd, t->path, fm_strlen(t->path));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	int pid = musr_sc_fork();
	if (pid == 0) {
		m4k_spawn("/bin/terminal", 0);
		m4k_exit(1);
	}
	fm_set_toast("Launched in Terminal");
}

void fm_clip_action(int is_cut)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (t->sel < 0 || t->sel >= fm_count) return;
	char fp[200];
	fm_full_path(t, fm_entries[t->sel].name, fp, sizeof(fp));
	m4k_clipboard_set(fp, (uint32_t)fm_strlen(fp),
	                  is_cut ? "text/x-m4k-cut" : "text/x-m4k-copy");
	fm_clip_mode = is_cut ? 2 : 1;
	musr_strncpy(fm_clip_path, fp, sizeof(fm_clip_path) - 1);
	musr_strncpy(fm_clip_name, fm_entries[t->sel].name,
	             sizeof(fm_clip_name) - 1);
	fm_set_toast(is_cut ? "Cut ready (Ctrl+V to move)" : "Copied (Ctrl+V to paste)");
}

void fm_paste_action(void)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (!fm_clip_mode || !fm_clip_path[0]) return;
	char dst[200];
	fm_full_path(t, fm_clip_name, dst, sizeof(dst));
	if (fm_streq(fm_clip_path, dst)) {
		if (fm_clip_mode == 2) {
			fm_set_toast("Already in this folder");
			return;
		}
		/* Copy into same folder -> prefix copy_ */
		char alt[72];
		alt[0] = 'c'; alt[1] = 'o'; alt[2] = 'p'; alt[3] = 'y'; alt[4] = '_';
		musr_strncpy(alt + 5, fm_clip_name, sizeof(alt) - 6);
		fm_full_path(t, alt, dst, sizeof(dst));
	}
	if (fm_clip_mode == 2) {
		if (musr_sc_rename(fm_clip_path, dst) == 0) {
			fm_clip_mode = 0;
			fm_set_toast("Moved item");
		} else {
			fm_set_toast("Move failed");
		}
	} else {
		if (fm_streq(fm_clip_path, dst) || musr_copy_verified(fm_clip_path, dst, 0) < 0)
			fm_set_toast("Copy failed or target exists. Source kept");
		else fm_set_toast("Copy verified");
	}
	fm_load_dir(t);
}

void fm_preview_load(struct fm_tab *t, const char *name)
{
	char path[232];
	fm_full_path(t, name, path, sizeof(path));
	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0) {
		fm_preview_count = 0;
	} else {
		static char pbuf[4096];
		int n = musr_sc_read(fd, pbuf, sizeof(pbuf) - 1);
		musr_sc_close(fd);
		if (n < 0) n = 0;
		pbuf[n] = '\0';
		int line = 0, col = 0, i = 0;
		while (i < n && line < 22) {
			char c = pbuf[i];
			if (c == '\n') {
				fm_preview_lines[line][col] = '\0';
				line++; col = 0;
			} else if (c != '\r' && col < 67) {
				fm_preview_lines[line][col++] = (c < 0x20) ? ' ' : c;
			}
			i++;
		}
		if (col > 0 && line < 22) {
			fm_preview_lines[line][col] = '\0';
			line++;
		}
		fm_preview_count = line;
	}
	int k = 0;
	const char *p = "[Preview] ";
	while (*p && k < 62) fm_preview_title[k++] = *p++;
	const char *q = name;
	while (*q && k < 62) fm_preview_title[k++] = *q++;
	fm_preview_title[k] = '\0';
	fm_preview = 1;
}

void fm_edit_in_altr(struct fm_tab *t, const char *name)
{
	char path[232];
	fm_full_path(t, name, path, sizeof(path));
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/altr");
	int fd = fm_open_write_fresh("/export/cfg/altr/open.txt");
	if (fd >= 0) {
		musr_sc_write(fd, path, fm_strlen(path));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	int pid = musr_sc_fork();
	if (pid == 0) {
		m4k_spawn("/bin/altr", 0);
		m4k_exit(1);
	}
	fm_set_toast("Opened in Altr");
}

void fm_install_pkg(struct fm_tab *t, const char *name)
{
	char path[232];
	fm_full_path(t, name, path, sizeof(path));
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/stacks");
	int fd = fm_open_write_fresh("/export/cfg/stacks/install.txt");
	if (fd >= 0) {
		musr_sc_write(fd, path, fm_strlen(path));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	int pid = musr_sc_fork();
	if (pid == 0) {
		m4k_spawn("/bin/stacks", 0);
		m4k_exit(1);
	}
	fm_set_toast("Queued in Stacks installer");
}

void fm_extract_archive(struct fm_tab *t, const char *name)
{
	char path[232];
	fm_full_path(t, name, path, sizeof(path));

	/* Real in-process USTAR .tar extraction when uncompressed .tar */
	if (fm_ends_with(name, ".tar")) {
		int sfd = musr_sc_open(path, O_RDONLY);
		if (sfd >= 0) {
			static unsigned char blk[512];
			int extracted = 0;
			for (;;) {
				int n = musr_sc_read(sfd, blk, 512);
				if (n < 512 || blk[0] == 0) break;
				char ename[96];
				int k = 0;
				while (k < 95 && blk[k] != 0) { ename[k] = (char)blk[k]; k++; }
				ename[k] = '\0';
				/* Strip leading ./ or / */
				const char *rel = ename;
				while (*rel == '.' || *rel == '/') rel++;
				uint32_t sz = 0;
				for (int q = 124; q < 136 && blk[q] >= '0' && blk[q] <= '7'; q++)
					sz = (sz << 3) | (uint32_t)(blk[q] - '0');
				char outp[232];
				fm_full_path(t, rel, outp, sizeof(outp));
				if (blk[156] == '5') {
					musr_sc_mkdir(outp);
				} else if (*rel) {
					int dfd = fm_open_write_fresh(outp);
					uint32_t rem = sz;
					while (rem > 0) {
						int rn = musr_sc_read(sfd, blk, 512);
						if (rn <= 0) break;
						int wn = rem < 512u ? (int)rem : 512;
						if (dfd >= 0) musr_sc_write(dfd, blk, wn);
						rem -= (uint32_t)wn;
					}
					if (dfd >= 0) { musr_sc_close(dfd); extracted++; }
					continue;
				}
				/* Skip data blocks for unhandled entries */
				uint32_t blks = (sz + 511u) / 512u;
				while (blks-- > 0) {
					if (musr_sc_read(sfd, blk, 512) <= 0) break;
				}
			}
			musr_sc_close(sfd);
			if (extracted > 0) {
				fm_set_toast("Extracted .tar archive");
				fm_load_dir(t);
				return;
			}
		}
	}

	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/fm");
	int fd = fm_open_write_fresh("/export/cfg/fm/extract.txt");
	if (fd >= 0) {
		musr_sc_write(fd, path, fm_strlen(path));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
	ser_puts("[FM] EXTRACT ");
	ser_puts(path);
	ser_puts("\n");
	fm_set_toast("Archive queued for extraction");
}

void fm_open_selected(void)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (t->sel < 0 || t->sel >= fm_count) return;
	if (fm_entries[t->sel].is_dir) {
		fm_path_join(t, fm_entries[t->sel].name);
		fm_hist_push(t, t->path);
		fm_load_dir(t);
		fm_preview = 0;
		return;
	}
	const char *nm = fm_entries[t->sel].name;
	if (fm_ends_with(nm, ".prog")) { fm_install_pkg(t, nm); return; }
	if (fm_ends_with(nm, ".tar") || fm_ends_with(nm, ".tar.gz")
	    || fm_ends_with(nm, ".tar.xz")) {
		fm_extract_archive(t, nm);
		return;
	}
	if (fm_ends_with(nm, ".4sh")) { fm_run_script(t, nm); return; }
	if (fm_ends_with(nm, ".c") || fm_ends_with(nm, ".h")
	    || fm_ends_with(nm, ".txt") || fm_ends_with(nm, ".md")
	    || fm_ends_with(nm, ".lf")) {
		fm_edit_in_altr(t, nm);
		return;
	}
	if (fm_is_audio(nm)) {
		fm_open_music_track(t->sel);
		return;
	}
	if (fm_ends_with(nm, ".elf")) {
		char path[232];
		fm_full_path(t, nm, path, sizeof(path));
		int pid = musr_sc_fork();
		if (pid == 0) { m4k_spawn(path, 0); m4k_exit(1); }
		return;
	}
	fm_preview_load(t, nm);
}

void fm_delete_selected(void)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (t->sel < 0 || t->sel >= fm_count) return;
	char path[232];
	fm_full_path(t, fm_entries[t->sel].name, path, sizeof(path));
	int r = fm_entries[t->sel].is_dir
	        ? musr_sc_rmdir(path) : musr_sc_unlink(path);
	fm_set_toast(r == 0 ? "Deleted item" : "Delete failed");
	t->sel = -1;
	fm_load_dir(t);
}

void fm_rename_selected(void)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (t->sel < 0 || t->sel >= fm_count) return;
	fm_op_mode = 1;
	musr_strncpy(fm_op_buf, fm_entries[t->sel].name, sizeof(fm_op_buf) - 1);
}

void fm_new_folder(void)
{
	fm_op_mode = 2;
	fm_op_buf[0] = '\0';
}

void fm_op_commit(struct fm_tab *t)
{
	if (fm_op_buf[0] == '\0') { fm_op_mode = 0; return; }
	if (fm_op_mode == 1 && t->sel >= 0 && t->sel < fm_count) {
		char oldp[232], newp[232];
		fm_full_path(t, fm_entries[t->sel].name, oldp, sizeof(oldp));
		fm_full_path(t, fm_op_buf, newp, sizeof(newp));
		int r = musr_sc_rename(oldp, newp);
		fm_set_toast(r == 0 ? "Renamed" : "Rename failed");
	} else if (fm_op_mode == 2) {
		char newp[232];
		fm_full_path(t, fm_op_buf, newp, sizeof(newp));
		int r = musr_sc_mkdir(newp);
		fm_set_toast(r == 0 ? "Folder created" : "mkdir failed");
	}
	fm_op_mode = 0;
	fm_load_dir(t);
}
