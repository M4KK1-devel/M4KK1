/*
 * M4KK1 4P1 - sys/src/include/m4k_ramfs64.h
 * Description: Architecture-independent USTAR initrd parser and minimal
 *              writable RAM filesystem + FD table for 64-bit kernels
 *              (amd64, aarch64, riscv64).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_M4K_RAMFS64_H_
#define _M4KK1_M4K_RAMFS64_H_

#include "m4k_abi64.h"

#define M4K_RFS_MAX_FILES   32
#define M4K_RFS_MAX_FDS     16
#define M4K_RFS_NAME_MAX    56
#define M4K_RFS_WR_SLOTS    8
#define M4K_RFS_WR_BUF_SZ   4096

struct m4k_rfs_file {
	m4k_u8  in_use;
	m4k_u8  is_dir;
	m4k_u8  writable;
	m4k_u8  pad;
	char    path[M4K_RFS_NAME_MAX];
	m4k_u8 *data;
	m4k_u32 size;
	m4k_u32 cap;
};

struct m4k_rfs_fd {
	m4k_u8  in_use;
	m4k_u8  flags;
	m4k_u16 file_idx;
	m4k_u32 offset;
};

struct m4k_ramfs64 {
	struct m4k_rfs_file files[M4K_RFS_MAX_FILES];
	struct m4k_rfs_fd   fds[M4K_RFS_MAX_FDS];
	m4k_u8  wr_pool[M4K_RFS_WR_SLOTS][M4K_RFS_WR_BUF_SZ];
	m4k_u32 wr_used;
};

static inline int m4k_rfs_streq(const char *a, const char *b)
{
	while (*a && *b) {
		if (*a != *b)
			return 0;
		a++;
		b++;
	}
	return *a == *b;
}

static inline void m4k_rfs_copy_norm(char *dst, const char *src, m4k_u32 max)
{
	m4k_u32 i = 0;
	if (src[0] == '.' && src[1] == '/')
		src += 2;
	if (src[0] != '/' && i + 1 < max)
		dst[i++] = '/';
	while (*src && i + 1 < max)
		dst[i++] = *src++;
	while (i > 1 && dst[i - 1] == '/')
		i--;
	dst[i] = '\0';
}

static inline m4k_u64 m4k_rfs_parse_octal(const m4k_u8 *p, int n)
{
	m4k_u64 v = 0;
	for (int i = 0; i < n; i++) {
		if (p[i] == 0 || p[i] == ' ')
			break;
		if (p[i] >= '0' && p[i] <= '7')
			v = (v << 3) | (m4k_u64)(p[i] - '0');
	}
	return v;
}

static inline void m4k_rfs_init(struct m4k_ramfs64 *fs)
{
	for (int i = 0; i < M4K_RFS_MAX_FILES; i++)
		fs->files[i].in_use = 0;
	for (int i = 0; i < M4K_RFS_MAX_FDS; i++)
		fs->fds[i].in_use = 0;
	fs->wr_used = 0;
}

static inline int m4k_rfs_find(struct m4k_ramfs64 *fs, const char *path)
{
	char norm[M4K_RFS_NAME_MAX];
	m4k_rfs_copy_norm(norm, path, sizeof(norm));
	for (int i = 0; i < M4K_RFS_MAX_FILES; i++) {
		if (fs->files[i].in_use && m4k_rfs_streq(fs->files[i].path, norm))
			return i;
	}
	return -1;
}

/**
 * Parse a USTAR tar archive in memory and register all regular files/dirs.
 * Returns number of files loaded.
 */
static inline int m4k_rfs_mount_tar(struct m4k_ramfs64 *fs,
                                    const m4k_u8 *tar, m4k_u64 tar_len)
{
	int count = 0;
	m4k_u64 off = 0;
	while (off + 512ULL <= tar_len) {
		const m4k_u8 *hdr = tar + off;
		int zero = 1;
		for (int i = 0; i < 512; i++) {
			if (hdr[i] != 0) {
				zero = 0;
				break;
			}
		}
		if (zero)
			break;
		m4k_u64 fsz = m4k_rfs_parse_octal(hdr + 124, 12);
		m4k_u8 typeflag = hdr[156];
		if (off + 512ULL + fsz > tar_len)
			break;
		if (typeflag == '0' || typeflag == '\0' || typeflag == '5') {
			for (int i = 0; i < M4K_RFS_MAX_FILES; i++) {
				if (!fs->files[i].in_use) {
					fs->files[i].in_use = 1;
					fs->files[i].is_dir = (typeflag == '5') ? 1 : 0;
					fs->files[i].writable = 0;
					m4k_rfs_copy_norm(fs->files[i].path,
					                  (const char *)hdr,
					                  M4K_RFS_NAME_MAX);
					fs->files[i].data = (m4k_u8 *)(unsigned long)(tar + off + 512ULL);
					fs->files[i].size = (m4k_u32)fsz;
					fs->files[i].cap = (m4k_u32)fsz;
					count++;
					break;
				}
			}
		}
		m4k_u64 adv = 512ULL + ((fsz + 511ULL) & ~511ULL);
		off += adv;
	}
	return count;
}

static inline m4k_i64 m4k_rfs_open(struct m4k_ramfs64 *fs,
                                   const char *path, m4k_u64 flags)
{
	int idx = m4k_rfs_find(fs, path);
	if (idx < 0) {
		if (!(flags & M4K64_O_CREAT))
			return M4K64_ENOENT;
		if (fs->wr_used >= M4K_RFS_WR_SLOTS)
			return M4K64_ENOSPC;
		for (int i = 0; i < M4K_RFS_MAX_FILES; i++) {
			if (!fs->files[i].in_use) {
				idx = i;
				fs->files[i].in_use = 1;
				fs->files[i].is_dir = 0;
				fs->files[i].writable = 1;
				m4k_rfs_copy_norm(fs->files[i].path, path, M4K_RFS_NAME_MAX);
				fs->files[i].data = fs->wr_pool[fs->wr_used++];
				fs->files[i].size = 0;
				fs->files[i].cap = M4K_RFS_WR_BUF_SZ;
				break;
			}
		}
		if (idx < 0)
			return M4K64_ENOSPC;
	} else if ((flags & M4K64_O_TRUNC) && fs->files[idx].writable) {
		fs->files[idx].size = 0;
	}

	/* FDs 0, 1, 2 are reserved for stdin/stdout/stderr; files start at 3 */
	for (int f = 3; f < M4K_RFS_MAX_FDS; f++) {
		if (!fs->fds[f].in_use) {
			fs->fds[f].in_use = 1;
			fs->fds[f].flags = (m4k_u8)(flags & 0xFF);
			fs->fds[f].file_idx = (m4k_u16)idx;
			fs->fds[f].offset = 0;
			return (m4k_i64)f;
		}
	}
	return M4K64_EMFILE;
}

static inline m4k_i64 m4k_rfs_read(struct m4k_ramfs64 *fs, int fd,
                                   m4k_u8 *buf, m4k_u64 len)
{
	if (fd < 3 || fd >= M4K_RFS_MAX_FDS || !fs->fds[fd].in_use)
		return M4K64_EBADF;
	struct m4k_rfs_file *f = &fs->files[fs->fds[fd].file_idx];
	if (fs->fds[fd].offset >= f->size)
		return 0;
	m4k_u32 avail = f->size - fs->fds[fd].offset;
	m4k_u32 n = (len < (m4k_u64)avail) ? (m4k_u32)len : avail;
	for (m4k_u32 i = 0; i < n; i++)
		buf[i] = f->data[fs->fds[fd].offset + i];
	fs->fds[fd].offset += n;
	return (m4k_i64)n;
}

static inline m4k_i64 m4k_rfs_write(struct m4k_ramfs64 *fs, int fd,
                                    const m4k_u8 *buf, m4k_u64 len)
{
	if (fd < 3 || fd >= M4K_RFS_MAX_FDS || !fs->fds[fd].in_use)
		return M4K64_EBADF;
	struct m4k_rfs_file *f = &fs->files[fs->fds[fd].file_idx];
	if (!f->writable)
		return M4K64_EACCES;
	m4k_u32 off = fs->fds[fd].offset;
	if (off >= f->cap)
		return M4K64_ENOSPC;
	m4k_u32 room = f->cap - off;
	m4k_u32 n = (len < (m4k_u64)room) ? (m4k_u32)len : room;
	for (m4k_u32 i = 0; i < n; i++)
		f->data[off + i] = buf[i];
	fs->fds[fd].offset = off + n;
	if (fs->fds[fd].offset > f->size)
		f->size = fs->fds[fd].offset;
	return (m4k_i64)n;
}

static inline m4k_i64 m4k_rfs_close(struct m4k_ramfs64 *fs, int fd)
{
	if (fd < 3 || fd >= M4K_RFS_MAX_FDS || !fs->fds[fd].in_use)
		return M4K64_EBADF;
	fs->fds[fd].in_use = 0;
	return 0;
}

static inline m4k_i64 m4k_rfs_stat(struct m4k_ramfs64 *fs, const char *path,
                                   struct m4k64_stat *st)
{
	int idx = m4k_rfs_find(fs, path);
	if (idx < 0)
		return M4K64_ENOENT;
	st->size = fs->files[idx].size;
	st->mode = fs->files[idx].writable ? 0644U : 0555U;
	st->type = fs->files[idx].is_dir ? M4K64_DT_DIR : M4K64_DT_REG;
	st->reserved = 0;
	return 0;
}

static inline m4k_i64 m4k_rfs_getdents(struct m4k_ramfs64 *fs,
                                       struct m4k64_dirent *out, m4k_u64 max)
{
	m4k_u64 n = 0;
	for (int i = 0; i < M4K_RFS_MAX_FILES && n < max; i++) {
		if (!fs->files[i].in_use)
			continue;
		out[n].type = fs->files[i].is_dir ? M4K64_DT_DIR : M4K64_DT_REG;
		out[n].size = fs->files[i].size;
		int j = 0;
		while (fs->files[i].path[j] && j + 1 < M4K_RFS_NAME_MAX) {
			out[n].name[j] = fs->files[i].path[j];
			j++;
		}
		out[n].name[j] = '\0';
		n++;
	}
	return (m4k_i64)n;
}

#endif /* _M4KK1_M4K_RAMFS64_H_ */
