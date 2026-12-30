/*
 * M4KK1 4P1 - vfs.c
 * Description: Virtual filesystem layer — YAFS + pipe + ramfs.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "vfs.h"
#include "console.h"
#include "kernel.h"
#include "memory.h"
#include "process.h"
#include "sessions.h"
#include "device_tree.h"
#include "socket.h"
#include <string.h>
#include <yafs.h>
#include <yafs_btree.h>

/* Forward decl: used by mkrn_vfs_open (O_APPEND EOF) well before the
 * definition at the bottom of this file. */
static int read_inode_raw(uint64_t inode_nr, struct yafs_inode_value *iv_out);

#define PIPE_BUF_SIZE 4096
#define MAX_PIPES 32

typedef struct {
    uint8_t  data[PIPE_BUF_SIZE];
    uint32_t read_pos;
    uint32_t write_pos;
    uint32_t bytes;
    bool     in_use;
    bool     read_closed;
    bool     write_closed;
    /* Open descriptors per end.  dup2() copies an fd entry, so one end
     * can be reachable from several descriptors; without a count the
     * first close() marked the end closed while the survivor still
     * pointed at the same buffer.  The shell does exactly that —
     * dup2(fds[0], 0) then close(fds[0]) — which made every pipeline
     * read EOF immediately: "ls /bin | grep m4sh" printed nothing. */
    uint32_t read_refs;
    uint32_t write_refs;
} pipe_buffer_t;

static pipe_buffer_t pipe_buffers[MAX_PIPES];

mkrn_file_ent_t file_table[M4K_VFS_MAX_FILES];
mkrn_file_desc_t fd_table[M4K_VFS_MAX_FDS];
static bool bVfsInitialized = false;
static mkrn_mount_ent_t mount_table[M4K_VFS_MAX_MOUNTS];
static int mount_count;

static struct yafs_mount *pRootYafsMount = NULL;
uint64_t root_yafs_tree = 0;
static uint64_t u64VfsNextIno = 1000;

static int
vfs_scan_max_ino_cb(uint64_t key, yafs_entry_t value, void *ctx)
{
    (void)value;
    uint64_t *pMax = (uint64_t *)ctx;
    uint64_t ino = key & YAFS_KS_VALUE_MASK;
    if (ino > *pMax)
        *pMax = ino;
    return 0;
}

static uint64_t
vfs_alloc_ino(void)
{
    uint64_t u64Ino = u64VfsNextIno;
    if (root_yafs_tree != 0) {
        yafs_entry_t lba_val;
        while (mkrn_yafs_btree_lookup(
                   root_yafs_tree,
                   mkrn_yafs_make_key(YAFS_KS_INODE, u64Ino),
                   &lba_val) == 0) {
            u64Ino++;
        }
    }
    u64VfsNextIno = u64Ino + 1;
    return u64Ino;
}

/* Free-fd search cursor: open() used to scan fd_table[0..4095] from
 * slot 0 on every call, so a shell keeping a few long-lived fds paid
 * a full-table walk per open (4096 in_use probes as a syscall hot
 * path).  The cursor is a *hint* only: the scan still wraps over the
 * whole table, so correctness never depends on it — a stale cursor
 * costs performance, never a missed free slot. */
static uint32_t u32FdSearchStart = 0;

static int vfs_alloc_fd(uint32_t u32MinFd)
{
    for (uint32_t n = 0; n < M4K_VFS_MAX_FDS; n++) {
        uint32_t i = (u32FdSearchStart + n) % M4K_VFS_MAX_FDS;
        if (i < u32MinFd)
            continue;
        if (!fd_table[i].in_use) {
            u32FdSearchStart =
                (i + 1) % M4K_VFS_MAX_FDS;
            return (int)i;
        }
    }
    return -1;
}

extern int mkrn_yafs_readdir(
    uint64_t u64RootTree, uint64_t u64DirInode,
    struct mkrn_vfs_dirent *pBuf, uint32_t u32MaxEntries,
    uint32_t *pOffset);
extern int mkrn_yafs_read_file_data(
    struct yafs_mount *pM, uint64_t u64Inode,
    void *pBuf, uint64_t u64Offset,
    uint32_t u32Size, uint32_t *pRead);
extern int mkrn_yafs_write_file_data(
    struct yafs_mount *pM, uint64_t u64Inode,
    const void *pBuf, uint64_t u64Offset,
    uint32_t u32Size, uint32_t *pWritten);
extern uint64_t mkrn_yafs_dev_alloc_block(void);
extern void mkrn_yafs_dev_free_block(uint64_t u64Lba);
extern int mkrn_yafs_dev_read(uint64_t u64Lba, void *pBuf);
extern int mkrn_yafs_dev_write(
    uint64_t u64Lba, const void *pBuf);
extern uint64_t mkrn_yafs_name_hash(const char *pName);
extern int mkrn_yafs_create_fhs(uint64_t *pRootLba);

/**
 * @brief Initialize the VFS layer.
 * @return 0 on success.
 */
int
mkrn_vfs_init(void)
{
    if (bVfsInitialized)
        return 0;

    mkrn_memset(file_table, 0, sizeof(file_table));
    mkrn_memset(fd_table, 0, sizeof(fd_table));
    mkrn_memset(mount_table, 0, sizeof(mount_table));
    mount_count = 0;

    mkrn_file_ent_t *pRoot = &file_table[0];
    mkrn_strcpy(pRoot->name, "/");
    pRoot->type = M4K_FILE_DIR;
    pRoot->in_use = true;

    bVfsInitialized = true;
    mkrn_console_write(
        "VFS: Initialized ramfs with 128 files, 4096 FDs\n");
    return 0;
}

/**
 * @brief Set the YAFS root mount for VFS operations.
 * @param pM               YAFS mount pointer
 * @param u64RootTreeAddr  root tree LBA
 */
void
mkrn_vfs_set_root_yafs(struct yafs_mount *pM,
                       uint64_t u64RootTreeAddr)
{
    pRootYafsMount = pM;
    root_yafs_tree = u64RootTreeAddr;
    if (u64RootTreeAddr != 0) {
        uint64_t u64MaxIno = 0;
        mkrn_yafs_btree_walk_range(
            u64RootTreeAddr,
            mkrn_yafs_make_key(YAFS_KS_INODE, 0),
            mkrn_yafs_make_key(YAFS_KS_INODE, YAFS_KS_VALUE_MASK),
            vfs_scan_max_ino_cb, &u64MaxIno);
        if (u64MaxIno >= u64VfsNextIno)
            u64VfsNextIno = u64MaxIno + 1;
        if (bVfsInitialized &&
            mkrn_yafs_lookup_path(u64RootTreeAddr, "/") != 0 &&
            mkrn_yafs_lookup_path(u64RootTreeAddr, "/net") == 0) {
            (void)mkrn_vfs_mkdir("/net");
        }
    }
    mkrn_console_write(
        "VFS: YAFS root mounted, tree at LBA 0x");
    mkrn_console_write_hex(u64RootTreeAddr);
    mkrn_console_write("\n");
}

/**
 * @brief Find a file in the ramfs table.
 * @param pName  filename
 * @return file entry pointer or NULL.
 */
mkrn_file_ent_t *
mkrn_vfs_find_file(const char *pName)
{
    if (!pName || !bVfsInitialized)
        return NULL;
    if (pName[0] == '/')
        pName++;
    for (int i = 0; i < M4K_VFS_MAX_FILES; i++) {
        if (file_table[i].in_use
            && mkrn_strcmp(file_table[i].name, pName) == 0)
            return &file_table[i];
    }
    return NULL;
}

/**
 * @brief Create a file in the ramfs table.
 * @param pName  filename
 * @param type   file type
 * @return file entry pointer or NULL.
 */
mkrn_file_ent_t *
mkrn_vfs_create_file(const char *pName, mkrn_file_type_t type)
{
    if (!pName || !bVfsInitialized)
        return NULL;
    if (pName[0] == '/')
        pName++;
    if (mkrn_vfs_find_file(pName))
        return NULL;
    for (int i = 1; i < M4K_VFS_MAX_FILES; i++) {
        if (!file_table[i].in_use) {
            mkrn_strncpy(file_table[i].name, pName,
                    M4K_VFS_MAX_FILENAME - 1);
            file_table[i].name[M4K_VFS_MAX_FILENAME - 1] = '\0';
            file_table[i].type = type;
            file_table[i].data = NULL;
            file_table[i].size = 0;
            file_table[i].capacity = 0;
            file_table[i].in_use = true;
            return &file_table[i];
        }
    }
    return NULL;
}

/**
 * @brief Delete a file from the ramfs table.
 * @param pName  filename
 * @return 0 on success, -1 if not found.
 */
int
mkrn_vfs_delete_file(const char *pName)
{
    mkrn_file_ent_t *pFile = mkrn_vfs_find_file(pName);
    if (!pFile)
        return -1;
    if (pFile->data)
        mkrn_free(pFile->data);
    mkrn_memset(pFile, 0, sizeof(mkrn_file_ent_t));
    return 0;
}

/**
 * @brief Check whether a file descriptor is in use.
 * @param fd  file descriptor number
 * @return 1 if in use, 0 otherwise.
 */
int
mkrn_vfs_fd_in_use(int fd)
{
    if (fd < 0 || fd >= M4K_VFS_MAX_FDS)
        return 0;
    return fd_table[fd].in_use ? 1 : 0;
}

/**
 * @brief Create a pipe.
 * @param fd  output array for read/write FDs [2]
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_pipe(int fd[2])
{
    int pi = -1;
    for (int i = 0; i < MAX_PIPES; i++) {
        if (!pipe_buffers[i].in_use) {
            pi = i;
            break;
        }
    }
    if (pi < 0)
        return -1;
    mkrn_memset(&pipe_buffers[pi], 0, sizeof(pipe_buffer_t));
    pipe_buffers[pi].in_use = true;
    pipe_buffers[pi].read_refs = 1;
    pipe_buffers[pi].write_refs = 1;

    int rfd = vfs_alloc_fd(3);
    int wfd = (rfd >= 0) ? vfs_alloc_fd(3) : -1;
    if (rfd < 0 || wfd < 0) {
        pipe_buffers[pi].in_use = false;
        return -1;
    }
    fd[0] = rfd;
    fd[1] = wfd;

    fd_table[rfd].fd = rfd;
    fd_table[rfd].file = &file_table[0];
    fd_table[rfd].offset = (uint32_t)pi;
    fd_table[rfd].flags = M4K_O_RDONLY;
    fd_table[rfd].in_use = true;
    fd_table[rfd].yafs_inode = 0;

    fd_table[wfd].fd = wfd;
    fd_table[wfd].file = &file_table[0];
    fd_table[wfd].offset = (uint32_t)pi;
    fd_table[wfd].flags = M4K_O_WRONLY;
    fd_table[wfd].in_use = true;
    fd_table[wfd].yafs_inode = 0;
    return 0;
}

/**
 * @brief Duplicate a file descriptor.
 * @param oldfd  existing FD
 * @param newfd  target FD
 * @return newfd on success, -1 on error.
 */
int
mkrn_vfs_dup2(int oldfd, int newfd)
{
    if (oldfd < 0 || oldfd >= M4K_VFS_MAX_FDS
        || newfd < 0 || newfd >= M4K_VFS_MAX_FDS)
        return -1;
    if (!fd_table[oldfd].in_use)
        return -1;
    /* POSIX: dup2(fd, fd) is a no-op that returns fd — closing
     * newfd first would destroy the shared entry. */
    if (oldfd == newfd)
        return newfd;
    if (fd_table[newfd].in_use)
        mkrn_vfs_close(newfd);
    fd_table[newfd] = fd_table[oldfd];
    fd_table[newfd].fd = newfd;
    /* Count the new descriptor against the pipe end it shares. */
    if (fd_table[newfd].file == &file_table[0]
        && fd_table[newfd].yafs_inode == 0)
    {
        int pi = (int)fd_table[newfd].offset;
        if (pi >= 0 && pi < MAX_PIPES
            && pipe_buffers[pi].in_use)
        {
            if (fd_table[newfd].flags & M4K_O_WRONLY) {
                pipe_buffers[pi].write_refs++;
                /* Re-opening a write end revives the pipe: a later
                 * close must not be mistaken for the last one. */
                pipe_buffers[pi].write_closed = false;
            } else {
                pipe_buffers[pi].read_refs++;
                pipe_buffers[pi].read_closed = false;
            }
        }
    }
    return newfd;
}

static int
split_parent_name(const char *pPath, char *pParent,
                   int psize, const char **ppNameOut)
{
    if (!pPath || !*pPath)
        return -1;
    const char *pSlash = NULL;
    const char *p = pPath;
    while (*p) {
        if (*p == '/')
            pSlash = p;
        p++;
    }
    if (!pSlash) {
        *ppNameOut = pPath;
        mkrn_strcpy(pParent, "/");
        return 0;
    }
    *ppNameOut = pSlash + 1;
    int plen = (int)(pSlash - pPath);
    if (plen == 0) {
        mkrn_strcpy(pParent, "/");
        return 0;
    }
    if (plen >= psize)
        return -1;
    int i;
    for (i = 0; i < plen; i++)
        pParent[i] = pPath[i];
    pParent[i] = '\0';
    return 0;
}

/**
 * @brief Create a directory on YAFS.
 * @param pPathname  path to create
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_mkdir(const char *pPathname)
{
    if (!pPathname || !bVfsInitialized
        || root_yafs_tree == 0)
        return -1;
    char parent_path[256];
    const char *pName;
    if (split_parent_name(
            pPathname, parent_path,
            sizeof(parent_path), &pName)
        < 0)
        return -1;
    uint64_t u64Parent = mkrn_yafs_lookup_path(
        root_yafs_tree, parent_path);
    if (u64Parent == 0)
        return -1;
    uint64_t u64Existing = 0;
    if (mkrn_yafs_lookup_name(
            root_yafs_tree, u64Parent, pName, &u64Existing)
        == 0)
        return -1;
    uint64_t u64Ino = vfs_alloc_ino();
    uint64_t u64Dummy;
    if (mkrn_yafs_mkdir(&root_yafs_tree, u64Parent,
                        pName, u64Ino, &u64Dummy)
        < 0)
        return -1;
    return 0;
}

/**
 * @brief Create a symbolic link on YAFS.
 * @param pPathname  path of the link to create
 * @param pTarget    link contents (absolute path)
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_symlink(const char *pPathname, const char *pTarget)
{
    if (!pPathname || !pTarget || !bVfsInitialized
        || root_yafs_tree == 0)
        return -1;
    char parent_path[256];
    const char *pName;
    if (split_parent_name(
            pPathname, parent_path,
            sizeof(parent_path), &pName)
        < 0)
        return -1;
    if (!*pName)
        return -1;
    uint64_t u64Parent = mkrn_yafs_lookup_path(
        root_yafs_tree, parent_path);
    if (u64Parent == 0)
        return -1;
    /* Refuse to clobber: symlink(2) returns EEXIST, and silently
     * replacing an entry here would orphan its inode.  lookup_name
     * rejects a NULL out-parameter, so a real variable has to be
     * supplied — passing NULL made this guard dead code. */
    uint64_t u64Existing = 0;
    if (mkrn_yafs_lookup_name(root_yafs_tree, u64Parent,
                              pName, &u64Existing) == 0)
        return -1;
    return mkrn_yafs_symlink(
        &root_yafs_tree, u64Parent, pName, pTarget,
        vfs_alloc_ino());
}

/**
 * @brief Read the target of a symbolic link.
 * @param pPathname  path of the link
 * @param pBuf       output buffer
 * @param size       buffer size
 * @return length written (no NUL counted), or -1 on error.
 */
int
mkrn_vfs_readlink(const char *pPathname, char *pBuf,
                  uint32_t size)
{
    if (!pPathname || !pBuf || size == 0
        || !bVfsInitialized || root_yafs_tree == 0)
        return -1;
    /* lstat semantics: the *last* component must not be resolved,
     * otherwise lookup_path follows the link and hands back the target's
     * inode (a directory, in the common case), and readlink then fails
     * with "not a symlink" on a path that is one. */
    char parent_path[256];
    const char *pName;
    if (split_parent_name(pPathname, parent_path,
                          sizeof(parent_path), &pName) < 0)
        return -1;
    if (!*pName)
        return -1;
    uint64_t u64Parent = mkrn_yafs_lookup_path(
        root_yafs_tree, parent_path);
    if (u64Parent == 0)
        return -1;
    uint64_t u64Ino = 0;
    if (mkrn_yafs_lookup_name(root_yafs_tree, u64Parent,
                              pName, &u64Ino) != 0)
        return -1;
    return mkrn_yafs_readlink(root_yafs_tree, u64Ino, pBuf,
                              size);
}

/**
 * @brief Unlink a file or directory on YAFS.
 * @param pPathname  path to unlink
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_unlink(const char *pPathname)
{
    if (!pPathname || !bVfsInitialized
        || root_yafs_tree == 0)
        return -1;
    char parent_path[256];
    const char *pName;
    if (split_parent_name(
            pPathname, parent_path,
            sizeof(parent_path), &pName)
        < 0)
        return -1;
    uint64_t u64Parent = mkrn_yafs_lookup_path(
        root_yafs_tree, parent_path);
    if (u64Parent == 0)
        return -1;
    return mkrn_yafs_unlink(
        &root_yafs_tree, u64Parent, pName);
}

/**
 * @brief Remove a directory (alias for unlink).
 */
int
mkrn_vfs_rmdir(const char *pPathname)
{
    return mkrn_vfs_unlink(pPathname);
}

/**
 * @brief Rename a file or directory on YAFS.
 * @param pOldpath  old path
 * @param pNewpath  new path
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_rename(const char *pOldpath,
                const char *pNewpath)
{
    if (!pOldpath || !pNewpath || !bVfsInitialized
        || root_yafs_tree == 0)
        return -1;
    char old_parent[256], new_parent[256];
    const char *pOldName, *pNewName;
    if (split_parent_name(
            pOldpath, old_parent,
            sizeof(old_parent), &pOldName)
        < 0)
        return -1;
    if (split_parent_name(
            pNewpath, new_parent,
            sizeof(new_parent), &pNewName)
        < 0)
        return -1;
    uint64_t u64Op = mkrn_yafs_lookup_path(
        root_yafs_tree, old_parent);
    uint64_t u64Np = mkrn_yafs_lookup_path(
        root_yafs_tree, new_parent);
    if (u64Op == 0 || u64Np == 0)
        return -1;
    /* The COW insert can return an updated tree for an existing key.
     * Keep it private until both directory operations succeed, so an
     * unsuccessful rename cannot replace a sibling on a name collision. */
    uint64_t new_root = root_yafs_tree;
    int result = mkrn_yafs_rename(
        &new_root, u64Op, pOldName, u64Np, pNewName);
    if (!result) {
        root_yafs_tree = new_root;
        /* A package rename may be the last write before reboot. */
        mkrn_yafs_dev_set_root(root_yafs_tree);
    }
    return result;
}

/**
 * @brief Create a regular file on YAFS.
 * @param pPathname  path to create
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_create_file_yafs(const char *pPathname)
{
    if (!pPathname || !bVfsInitialized
        || root_yafs_tree == 0)
        return -1;
    char parent_path[256];
    const char *pName;
    if (split_parent_name(
            pPathname, parent_path,
            sizeof(parent_path), &pName)
        < 0)
        return -1;
    uint64_t u64Parent = mkrn_yafs_lookup_path(
        root_yafs_tree, parent_path);
    if (u64Parent == 0)
        return -1;
    uint64_t u64Existing;
    if (mkrn_yafs_lookup_name(
            root_yafs_tree, u64Parent, pName,
            &u64Existing)
        == 0)
        return -1;
    uint64_t u64Ino = vfs_alloc_ino();
    uint64_t u64Lba = mkrn_yafs_dev_alloc_block();
    if (u64Lba == 0)
        return -1;
    /* Static scratch (see read_inode_raw): same non-reentrancy
     * argument, one shared 4 KB BSS buffer for raw inode blocks. */
    static uint8_t iv_buf[4096];
    mkrn_memset(iv_buf, 0, sizeof(iv_buf));
    struct yafs_inode_value *pIv =
        (struct yafs_inode_value *)iv_buf;
    pIv->file_type = YAFS_FT_REG_FILE;
    pIv->link_count = 1;
    pIv->uid = M4K_UID_ROOT;
    pIv->gid = M4K_GID_ROOT;
    pIv->mode = M4K_IRUSR | M4K_IWUSR | M4K_IRGRP | M4K_IROTH;
    mkrn_strncpy(pIv->name, pName, sizeof(pIv->name) - 1);
    pIv->name[sizeof(pIv->name) - 1] = '\0';
    if (mkrn_yafs_dev_write(u64Lba, iv_buf) != 0)
        return -1;
    bool bInserted;
    uint64_t u64InodeKey = mkrn_yafs_make_key(
        YAFS_KS_INODE, u64Ino);
    if (mkrn_yafs_btree_insert(
            &root_yafs_tree, u64InodeKey, u64Lba,
            &bInserted)
        != 0) {
        mkrn_yafs_dev_free_block(u64Lba);
        return -1;
    }
    uint64_t u64Hash = mkrn_yafs_name_hash(pName);
    uint64_t u64DirKey = mkrn_yafs_make_key(
        YAFS_KS_DIR_ENTRY,
        (u64Parent << 16) | (u64Hash & 0xFFFF));
    if (mkrn_yafs_btree_insert(
            &root_yafs_tree, u64DirKey, u64Ino,
            &bInserted)
        != 0 || !bInserted) {
        /* Roll back the inode-key insert so a failed dir-entry
         * insert doesn't leak the allocated block + orphan key.
         * !bInserted = name-hash collision with a different sibling
         * — proceeding would silently overwrite that entry (data
         * loss), so refuse like create_link does. */
        bool bDeleted;
        mkrn_yafs_btree_delete(
            &root_yafs_tree, u64InodeKey, &bDeleted);
        mkrn_yafs_dev_free_block(u64Lba);
        return -1;
    }
    return 0;
}

/**
 * @brief Open a file (YAFS + ramfs fallback).
 * @param pPathname  file path
 * @param flags      open flags
 * @return file descriptor, or -1 on error.
 */
int
mkrn_vfs_open(const char *pPathname, int flags)
{
    if (!pPathname || !bVfsInitialized)
        return -1;

    /* Basic permission check: non-root cannot access /sys or /boot
     * (exact component match — a bare prefix compare would also
     * reject unrelated names like "/syshello" or "/bootcamp"). */
    mkrn_process_t *pCur = mkrn_process_get_current();
    if (pCur && pCur->euid != M4K_UID_ROOT) {
        if (pPathname[0] == '/'
            && (mkrn_strcmp(pPathname, "/sys") == 0
                || mkrn_strncmp(pPathname, "/sys/", 5) == 0
                || mkrn_strcmp(pPathname, "/boot") == 0
                || mkrn_strncmp(pPathname, "/boot/", 6) == 0)) {
            return -1;
        }
    }

    /* Route /sys/proc/, /proc/disks, /proc/yafs_blocks, /proc/power, /proc/tlb, /proc/handles to ProcFS */
    if (pPathname[0] == '/' &&
        (strncmp(pPathname, "/sys/proc", 9) == 0 ||
         strcmp(pPathname, "/proc/disks") == 0 ||
         strcmp(pPathname, "/proc/yafs_blocks") == 0 ||
         strcmp(pPathname, "/proc/power") == 0 ||
         strcmp(pPathname, "/proc/tlb") == 0 ||
         strcmp(pPathname, "/proc/handles") == 0)) {
        int fd;
        if (mkrn_procfs_open(pPathname, flags, &fd) == 0)
            return fd;
        return -1;
    }

    /* Route /sys/sessions/ to session tracking */
    if (pPathname[0] == '/' && strncmp(pPathname, "/sys/sessions", 13) == 0) {
        int fd;
        if (mkrn_sessions_open(pPathname, flags, &fd) == 0)
            return fd;
        return -1;
    }

    /* Route /device/ to Device Tree */
    if (pPathname[0] == '/' && strncmp(pPathname, "/device", 7) == 0) {
        int fd;
        if (mkrn_device_tree_open(pPathname, flags, &fd) == 0)
            return fd;
        return -1;
    }

    /* Route /dev and /dev/... to DevFS (block device nodes) */
    if (pPathname[0] == '/'
        && (strncmp(pPathname, "/dev/", 5) == 0
            || mkrn_strcmp(pPathname, "/dev") == 0)) {
        int fd;
        if (mkrn_devfs_open(pPathname, flags, &fd) == 0)
            return fd;
        return -1;
    }

    if (root_yafs_tree != 0) {
        bool bIsRoot =
            (pPathname[0] == '/' && pPathname[1] == '\0');
        uint64_t u64Inode =
            bIsRoot
                ? 1
                : mkrn_yafs_lookup_path(
                      root_yafs_tree, pPathname);
        if (u64Inode == 0 && (flags & M4K_O_CREAT)) {
            if (mkrn_vfs_create_file_yafs(pPathname) < 0)
                return -1;
            u64Inode = mkrn_yafs_lookup_path(
                root_yafs_tree, pPathname);
        }
        if (u64Inode == 0)
            return -1;
        /* O_TRUNC on YAFS: the in-memory branch below has always
         * handled it, this branch silently ignored it — an
         * open(f, O_WRONLY|O_TRUNC) then landed writes after/in the
         * middle of the old contents instead of clearing the file. */
        if (flags & M4K_O_TRUNC) {
            extern int mkrn_yafs_truncate_inode(
                uint64_t u64Inode);
            if (mkrn_yafs_truncate_inode(u64Inode) != 0)
                return -1;
        }
        int i = vfs_alloc_fd(0);
        if (i < 0)
            return -1;
        {
            fd_table[i].fd = i;
            fd_table[i].file = &file_table[0];
            /* O_APPEND must start at EOF, not 0 — otherwise every
             * ">>" append overwrites the file head.  The in-memory
             * file branch below got this right; the YAFS branch
             * silently ignored it. */
            fd_table[i].offset = 0;
            if (flags & M4K_O_APPEND) {
                struct yafs_inode_value iv;
                if (read_inode_raw(u64Inode, &iv)
                    == 0)
                    fd_table[i].offset =
                        (uint32_t)iv.size;
            }
            fd_table[i].flags = flags;
            fd_table[i].in_use = true;
            fd_table[i].yafs_inode = u64Inode;
            return i;
        }
    }

    mkrn_file_ent_t *pFile =
        mkrn_vfs_find_file(pPathname);
    if (!pFile) {
        if (flags & M4K_O_CREAT) {
            pFile = mkrn_vfs_create_file(
                pPathname, M4K_FILE_REGULAR);
            if (!pFile)
                return -1;
        } else {
            return -1;
        }
    }
    if (flags & M4K_O_TRUNC) {
        if (pFile->data) {
            mkrn_free(pFile->data);
            pFile->data = NULL;
        }
        pFile->size = 0;
        pFile->capacity = 0;
    }
    int i = vfs_alloc_fd(0);
    if (i < 0)
        return -1;
    fd_table[i].fd = i;
    fd_table[i].file = pFile;
    fd_table[i].offset =
        (flags & M4K_O_APPEND) ? pFile->size : 0;
    fd_table[i].flags = flags;
    fd_table[i].in_use = true;
    fd_table[i].yafs_inode = 0;
    return i;
}

/**
 * @brief Read from a file descriptor.
 * @param fd     file descriptor
 * @param pBuf   destination buffer
 * @param count  bytes to read
 * @return bytes read, or -1 on error.
 */
int
mkrn_vfs_read(int fd, void *pBuf, size_t count)
{
    if (fd < 0 || !bVfsInitialized)
        return -1;

    /* Route special virtual filesystems before normal fd_table bounds
     * check: procfs (1000..1999), sessions (2000+), device_tree (3000+),
     * and devfs live outside [0, M4K_VFS_MAX_FDS) (R2-09, R2-10). */
    if (mkrn_procfs_is_procfs_fd(fd))
        return mkrn_procfs_read(fd, pBuf, (uint32_t)count);

    /* Route sessions reads */
    if (mkrn_sessions_is_sessions_fd(fd))
        return mkrn_sessions_read(fd, pBuf, (uint32_t)count);

    /* Route device tree reads */
    if (mkrn_device_tree_is_dt_fd(fd))
        return mkrn_device_tree_read(fd, pBuf, (uint32_t)count);

    /* Route DevFS reads */
    if (mkrn_devfs_is_devfs_fd(fd))
        return mkrn_devfs_read(fd, pBuf, (uint32_t)count);

    if (fd >= M4K_VFS_MAX_FDS)
        return -1;

    if (fd_table[fd].file == &file_table[0]
        && fd_table[fd].yafs_inode == 0)
    {
        int pi = (int)fd_table[fd].offset;
        if (pi < 0 || pi >= MAX_PIPES
            || !pipe_buffers[pi].in_use)
            return -1;
        pipe_buffer_t *pPb = &pipe_buffers[pi];
        if (pPb->read_closed)
            return -1;
        uint32_t u32Total = 0;
        while (u32Total < count && pPb->bytes > 0) {
            /* Copy in contiguous segments instead of per-byte so a
             * 4 KB pipe read is 1–2 memcpys, not 4096 byte moves. */
            uint32_t u32Seg = PIPE_BUF_SIZE - pPb->read_pos;
            if (u32Seg > pPb->bytes)
                u32Seg = pPb->bytes;
            if (u32Seg > count - u32Total)
                u32Seg = count - u32Total;
            mkrn_memcpy((uint8_t *)pBuf + u32Total,
                   pPb->data + pPb->read_pos, u32Seg);
            pPb->read_pos =
                (pPb->read_pos + u32Seg) % PIPE_BUF_SIZE;
            pPb->bytes -= u32Seg;
            u32Total += u32Seg;
        }
        return (int)u32Total;
    }

    mkrn_file_desc_t *pFdp = &fd_table[fd];
    if (!pFdp->in_use || !pFdp->file)
        return -1;

    if (pFdp->yafs_inode != 0 && root_yafs_tree != 0) {
        uint32_t u32Actual;
        if (mkrn_yafs_read_file_data(
                NULL, pFdp->yafs_inode, pBuf,
                pFdp->offset, (uint32_t)count,
                &u32Actual)
            != 0)
            return -1;
        pFdp->offset += u32Actual;
        return (int)u32Actual;
    }

    mkrn_file_ent_t *pFile = pFdp->file;
    if (pFile->type != M4K_FILE_REGULAR)
        return -1;
    if (pFdp->offset >= pFile->size)
        return 0;
    size_t uAvailable = pFile->size - pFdp->offset;
    size_t uToRead =
        (count < uAvailable) ? count : uAvailable;
    mkrn_memcpy(pBuf, pFile->data + pFdp->offset, uToRead);
    pFdp->offset += (uint32_t)uToRead;
    return (int)uToRead;
}

/**
 * @brief Positional read: does not touch the descriptor's offset.
 *
 * passby (mm/passby.c) reads ELF pages from an open descriptor while
 * the same file may be read through other descriptors; the shared
 * offset must not move under their feet.  Regular (YAFS) files only.
 * @return bytes read, or -1 on error.
 */
int
mkrn_vfs_pread(int fd, void *pBuf, uint32_t count, uint32_t offset)
{
    if (fd < 0 || fd >= M4K_VFS_MAX_FDS || !bVfsInitialized)
        return -1;

    mkrn_file_desc_t *pFdp = &fd_table[fd];
    if (!pFdp->in_use || !pFdp->file)
        return -1;
    if (pFdp->yafs_inode == 0 || root_yafs_tree == 0)
        return -1;

    uint32_t u32Actual = 0;
    if (mkrn_yafs_read_file_data(NULL, pFdp->yafs_inode, pBuf,
                                offset, count, &u32Actual) != 0)
        return -1;
    return (int)u32Actual;
}

/**
 * @brief Write to a file descriptor.
 * @param fd     file descriptor
 * @param pBuf   source buffer
 * @param count  bytes to write
 * @return bytes written, or -1 on error.
 */
int
mkrn_vfs_write(int fd, const void *pBuf, size_t count)
{
    if (fd < 0 || !bVfsInitialized)
        return -1;

    /* Route special virtual filesystems before normal fd_table bounds */
    if (mkrn_procfs_is_procfs_fd(fd))
        return mkrn_procfs_write(fd, pBuf, (uint32_t)count);

    /* Route sessions writes */
    if (mkrn_sessions_is_sessions_fd(fd))
        return mkrn_sessions_write(fd, pBuf, (uint32_t)count);

    /* Route device tree writes */
    if (mkrn_device_tree_is_dt_fd(fd))
        return mkrn_device_tree_write(fd, pBuf, (uint32_t)count);

    /* Route DevFS writes */
    if (mkrn_devfs_is_devfs_fd(fd))
        return mkrn_devfs_write(fd, pBuf, (uint32_t)count);

    if (fd >= M4K_VFS_MAX_FDS)
        return -1;

    if (fd_table[fd].file == &file_table[0]
        && fd_table[fd].yafs_inode == 0)
    {
        int pi = (int)fd_table[fd].offset;
        if (pi < 0 || pi >= MAX_PIPES
            || !pipe_buffers[pi].in_use)
            return -1;
        pipe_buffer_t *pPb = &pipe_buffers[pi];
        if (pPb->write_closed)
            return -1;
        uint32_t u32Total = 0;
        while (u32Total < count
               && pPb->bytes < PIPE_BUF_SIZE)
        {
            /* Contiguous free run: to buffer end, or up to read_pos
             * when the tail wraps — 1–2 memcpys per write. */
            uint32_t u32Seg = PIPE_BUF_SIZE - pPb->write_pos;
            if (u32Seg > PIPE_BUF_SIZE - pPb->bytes)
                u32Seg = PIPE_BUF_SIZE - pPb->bytes;
            if (u32Seg > count - u32Total)
                u32Seg = count - u32Total;
            mkrn_memcpy(pPb->data + pPb->write_pos,
                   (const uint8_t *)pBuf + u32Total, u32Seg);
            pPb->write_pos =
                (pPb->write_pos + u32Seg) % PIPE_BUF_SIZE;
            pPb->bytes += u32Seg;
            u32Total += u32Seg;
        }
        return (int)u32Total;
    }

    mkrn_file_desc_t *pFdp = &fd_table[fd];
    if (!pFdp->in_use || !pFdp->file)
        return -1;

    if (pFdp->yafs_inode != 0 && root_yafs_tree != 0) {
        uint32_t u32Actual;
        if (mkrn_yafs_write_file_data(
                NULL, pFdp->yafs_inode, pBuf,
                pFdp->offset, (uint32_t)count,
                &u32Actual)
            != 0)
            return -1;
        pFdp->offset += u32Actual;
        /* Durable before returning, including the (possibly moved)
         * btree root: the block allocator only journals its watermark
         * every few blocks, and a root split changes the LBA the
         * superblock must point at. */
        mkrn_yafs_dev_set_root(root_yafs_tree);
        return (int)u32Actual;
    }

    mkrn_file_ent_t *pFile = pFdp->file;
    if (pFile->type != M4K_FILE_REGULAR)
        return -1;
    /* offset + count must not wrap: a wrapped u32NewSize skips the
     * capacity growth below and memcpy writes past the heap buffer.
     * The kernel heap cannot back a >4 GB anon file anyway. */
    if (pFdp->offset > UINT32_MAX - (uint32_t)count)
        return -1;
    uint32_t u32NewSize =
        pFdp->offset + (uint32_t)count;
    if (u32NewSize > pFile->capacity) {
        uint32_t u32NewCap =
            pFile->capacity ? pFile->capacity * 2 : 4096;
        while (u32NewCap < u32NewSize)
            u32NewCap *= 2;
        uint8_t *pNewData =
            (uint8_t *)mkrn_alloc(u32NewCap);
        if (!pNewData)
            return -1;
        if (pFile->data) {
            mkrn_memcpy(pNewData, pFile->data, pFile->size);
            mkrn_free(pFile->data);
        }
        pFile->data = pNewData;
        pFile->capacity = u32NewCap;
        /* Zero the extension gap so a seek past EOF does not leak
         * stale kernel-heap bytes into the file on read back. */
        mkrn_memset(pFile->data + pFile->size, 0,
                    pFile->capacity - pFile->size);
    }
    mkrn_memcpy(pFile->data + pFdp->offset, pBuf, count);
    pFdp->offset += (uint32_t)count;
    if (pFdp->offset > pFile->size)
        pFile->size = pFdp->offset;
    return (int)count;
}

/**
 * @brief Close a file descriptor.
 * @param fd  file descriptor to close
 * @return 0 on success, -1 on error.
 */
static int vfs_special_dents_eof_fd = -1;

int
mkrn_vfs_close(int fd)
{
    if (fd < 0 || !bVfsInitialized)
        return -1;

    if (fd == vfs_special_dents_eof_fd)
        vfs_special_dents_eof_fd = -1;

    /* Route special filesystem closes (fds outside fd_table) */
    if (mkrn_procfs_is_procfs_fd(fd))
        return mkrn_procfs_close(fd);
    if (mkrn_sessions_is_sessions_fd(fd))
        return mkrn_sessions_close(fd);
    if (mkrn_device_tree_is_dt_fd(fd))
        return mkrn_device_tree_close(fd);
    if (mkrn_devfs_is_devfs_fd(fd))
        return mkrn_devfs_close(fd);

    if (fd >= M4K_VFS_MAX_FDS)
        return -1;

    if (!fd_table[fd].in_use) {
        /* Release BSD sockets closed via generic VFS close() (R2-11) */
        if (fd >= M4K_SOCK_FD_BASE
            && fd < M4K_SOCK_FD_BASE + M4K_MAX_SOCKETS)
            return mkrn_sock_close(fd);
        return -1;
    }

    /* Pipe teardown: fd_table entries with file == &file_table[0] and
     * yafs_inode == 0 encode the pipe index in `offset` (see
     * mkrn_vfs_pipe).  Mark the closed end and release the slot once
     * BOTH ends are closed — previously nothing ever set these flags,
     * so every pipe leaked its slot forever (MAX_PIPES exhaustion). */
    if (fd_table[fd].file == &file_table[0]
        && fd_table[fd].yafs_inode == 0)
    {
        int pi = (int)fd_table[fd].offset;
        if (pi >= 0 && pi < MAX_PIPES
            && pipe_buffers[pi].in_use)
        {
            pipe_buffer_t *pPb = &pipe_buffers[pi];
            bool bIsWriteEnd =
                (fd_table[fd].flags & M4K_O_WRONLY) != 0;
            bool bIsReadEnd =
                (fd_table[fd].flags & M4K_O_RDONLY) != 0;
            if (!bIsWriteEnd && !bIsReadEnd)
                bIsReadEnd = true; /* RDWR/O_RDWR default: read end */
            if (bIsWriteEnd) {
                if (pPb->write_refs > 0)
                    pPb->write_refs--;
                if (pPb->write_refs == 0)
                    pPb->write_closed = true;
            } else {
                if (pPb->read_refs > 0)
                    pPb->read_refs--;
                if (pPb->read_refs == 0)
                    pPb->read_closed = true;
            }
            if (pPb->read_closed && pPb->write_closed) {
                mkrn_memset(pPb, 0, sizeof(pipe_buffer_t));
            }
        }
    }

    mkrn_memset(&fd_table[fd], 0, sizeof(mkrn_file_desc_t));
    return 0;
}

/**
 * @brief Reposition read/write offset.
 * @param fd      file descriptor
 * @param offset  offset value
 * @param whence  M4K_SEEK_SET, M4K_SEEK_CUR, M4K_SEEK_END
 * @return new offset, or -1 on error.
 */
int
mkrn_vfs_lseek(int fd, int offset, int whence)
{
    if (fd < 0 || fd >= M4K_VFS_MAX_FDS || !bVfsInitialized)
        return -1;

    /* Route DevFS seeks (fds not in fd_table) */
    if (mkrn_devfs_is_devfs_fd(fd))
        return mkrn_devfs_lseek(fd, offset, whence);

    mkrn_file_desc_t *pFdp = &fd_table[fd];
    if (!pFdp->in_use || !pFdp->file)
        return -1;

    /* Pipe fds encode the pipe index in `offset` — seeking would
     * corrupt that encoding and redirect later reads/writes to the
     * wrong pipe.  Reject (ESPIPE-style). */
    if (pFdp->file == &file_table[0] && pFdp->yafs_inode == 0)
        return -1;

    /* YAFS fds: file_table[0] is the ramfs root sentinel whose size is
     * 0, so the generic clamp below forced every seek back to 0.
     * Compute against the inode's real size instead. */
    if (pFdp->yafs_inode != 0 && root_yafs_tree != 0) {
        struct yafs_inode_value iv;
        int64_t base;
        switch (whence) {
        case M4K_SEEK_SET:
            base = 0;
            break;
        case M4K_SEEK_CUR:
            base = (int64_t)pFdp->offset;
            break;
        case M4K_SEEK_END:
            if (read_inode_raw(pFdp->yafs_inode, &iv) != 0)
                return -1;
            base = (int64_t)iv.size;
            break;
        default:
            return -1;
        }
        int64_t new_off = base + offset;
        if (new_off < 0)
            new_off = 0;
        pFdp->offset = (uint32_t)new_off;
        return (int)pFdp->offset;
    }

    int new_offset;
    switch (whence) {
    case M4K_SEEK_SET:
        new_offset = offset;
        break;
    case M4K_SEEK_CUR:
        new_offset = (int)pFdp->offset + offset;
        break;
    case M4K_SEEK_END:
        new_offset = (int)pFdp->file->size + offset;
        break;
    default:
        return -1;
    }
    if (new_offset < 0)
        new_offset = 0;
    if ((uint32_t)new_offset > pFdp->file->size)
        new_offset = (int)pFdp->file->size;
    pFdp->offset = (uint32_t)new_offset;
    return new_offset;
}

/**
 * @brief Mount a filesystem into the mount table.
 * @param pSource  source device
 * @param pTarget  mount point
 * @param pFstype  filesystem type
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_mount(const char *pSource, const char *pTarget,
               const char *pFstype)
{
    if (!pSource || !pTarget || !pFstype)
        return -1;
    for (int i = 0; i < M4K_VFS_MAX_MOUNTS; i++) {
        if (!mount_table[i].mounted) {
            mkrn_strncpy(mount_table[i].source, pSource,
                    M4K_VFS_MAX_FILENAME - 1);
            mount_table[i].source[M4K_VFS_MAX_FILENAME - 1] =
                '\0';
            mkrn_strncpy(mount_table[i].target, pTarget,
                    M4K_VFS_MAX_FILENAME - 1);
            mount_table[i].target[M4K_VFS_MAX_FILENAME - 1] =
                '\0';
            mkrn_strncpy(mount_table[i].fstype, pFstype, 31);
            mount_table[i].fstype[31] = '\0';
            mount_table[i].mounted = true;
            mount_count++;
            return 0;
        }
    }
    return -1;
}

/**
 * @brief Unmount a filesystem.
 * @param pTarget  mount point
 * @return 0 on success, -1 on error.
 */
int
mkrn_vfs_umount(const char *pTarget)
{
    if (!pTarget)
        return -1;
    for (int i = 0; i < M4K_VFS_MAX_MOUNTS; i++) {
        if (mount_table[i].mounted
            && mkrn_strcmp(mount_table[i].target, pTarget)
                   == 0)
        {
            mkrn_memset(&mount_table[i], 0,
                   sizeof(mkrn_mount_ent_t));
            mount_count--;
            return 0;
        }
    }
    return -1;
}

/**
 * @brief Get mount information.
 * @param pBuf  output buffer
 * @param max   max entries to write
 * @return number of entries written.
 */
int
mkrn_vfs_get_mount_info(mkrn_mount_ent_t *pBuf, int max)
{
    if (!pBuf || max <= 0)
        return 0;
    int written = 0;
    for (int i = 0; i < M4K_VFS_MAX_MOUNTS && written < max;
         i++)
    {
        if (mount_table[i].mounted) {
            pBuf[written] = mount_table[i];
            written++;
        }
    }
    return written;
}

/**
 * @brief Get directory entries (YAFS or ramfs fallback).
 * @param fd     directory FD
 * @param pBuf   output dirent buffer
 * @param count  max entries
 * @return number of entries, or -1 on error.
 */
static int read_inode_raw(uint64_t inode_nr,
                         struct yafs_inode_value *iv_out);

int
mkrn_vfs_getdents(int fd, struct mkrn_vfs_dirent *pBuf,
                  uint32_t count)
{
    if (fd < 0 || !bVfsInitialized)
        return -1;

    /* Route special virtual filesystems without indexing fd_table[fd] */
    if (mkrn_procfs_is_procfs_fd(fd)) {
        if (vfs_special_dents_eof_fd == fd)
            return 0;
        int r = mkrn_procfs_getdents(fd, pBuf, count);
        if (r > 0)
            vfs_special_dents_eof_fd = fd;
        return r;
    }

    if (mkrn_device_tree_is_dt_fd(fd)) {
        if (vfs_special_dents_eof_fd == fd)
            return 0;
        int r = mkrn_device_tree_getdents(fd, pBuf, count);
        if (r > 0)
            vfs_special_dents_eof_fd = fd;
        return r;
    }

    if (mkrn_devfs_is_devfs_fd(fd)) {
        if (vfs_special_dents_eof_fd == fd)
            return 0;
        int r = mkrn_devfs_getdents(fd, pBuf, count);
        if (r > 0)
            vfs_special_dents_eof_fd = fd;
        return r;
    }

    if (fd >= M4K_VFS_MAX_FDS)
        return -1;

    if (root_yafs_tree != 0) {
        /* A pipe fd has file == root-sentinel AND yafs_inode == 0 —
         * without this guard getdents on it would silently list the
         * filesystem root (offset happens to hold the pipe index,
         * not a directory context at all). */
        if (fd_table[fd].file == &file_table[0]
            && fd_table[fd].yafs_inode == 0)
            return -1;
        uint64_t u64DirInode = fd_table[fd].yafs_inode;
        if (u64DirInode == 0)
            u64DirInode = 1;

        /* Type check, with symlink following.
         *
         * ENOTDIR: the walk used to run for any inode and simply find no
         * children, so getdents on a regular file returned 0 — the same
         * answer as an empty directory.  Any "is this a directory?"
         * probe built on getdents therefore answered yes for every
         * file.  Report the mismatch instead.
         *
         * SYMLINK: /bin, /home and /root are links (the FHS table makes
         * them so).  Nothing in this VFS resolved them, so `ls /bin`
         * asked the link inode for children and got nothing.  Following
         * one level here is what opendir() is specified to do.
         *
         * The target is read through readlink, not from inode->name:
         * that field belongs to the entry's own name now, which is what
         * makes a listing show "bin" instead of "->/usr/bin". */
        {
            struct yafs_inode_value iv;
            if (read_inode_raw(u64DirInode, &iv) == 0) {
                if (iv.file_type == YAFS_FT_SYMLINK) {
                    char tgt[256];
                    if (mkrn_yafs_readlink(root_yafs_tree,
                                           u64DirInode, tgt,
                                           sizeof(tgt))
                        <= 0)
                        return -1;
                    uint64_t u64Target =
                        mkrn_yafs_lookup_path(root_yafs_tree, tgt);
                    if (u64Target == 0
                        || read_inode_raw(u64Target, &iv) != 0
                        || iv.file_type != YAFS_FT_DIR)
                        return -1;
                    u64DirInode = u64Target;
                } else if (iv.file_type != YAFS_FT_DIR) {
                    return -1;
                }
            }
        }

        /* offset is the readdir cursor here: a directory fd never uses
         * it for read(), so the two meanings cannot collide. */
        return mkrn_yafs_readdir(
            root_yafs_tree, u64DirInode, pBuf, count,
            &fd_table[fd].offset);
    }

    return -1;
}

/* ── chmod/chown/access (§6.12.2) ── */

static int read_inode_raw(uint64_t inode_nr, struct yafs_inode_value *iv_out)
{
    uint64_t key = mkrn_yafs_make_key(YAFS_KS_INODE, inode_nr);
    yafs_entry_t lba_val;
    if (mkrn_yafs_btree_lookup(root_yafs_tree, key, &lba_val) != 0)
        return -1;
    /* Static instead of stack: a 4 KB frame on every inode access
     * puts needless depth on the (finite) kernel stack.  The YAFS
     * data path is non-reentrant (syscall context only). */
    static uint8_t buf[4096];
    if (mkrn_yafs_dev_read(lba_val, buf) != 0)
        return -1;
    mkrn_memcpy(iv_out, buf, sizeof(struct yafs_inode_value));
    return 0;
}

static int write_inode_raw(uint64_t inode_nr, const struct yafs_inode_value *iv)
{
    uint64_t key = mkrn_yafs_make_key(YAFS_KS_INODE, inode_nr);
    yafs_entry_t lba_val;
    if (mkrn_yafs_btree_lookup(root_yafs_tree, key, &lba_val) != 0)
        return -1;
    static uint8_t buf[4096];
    mkrn_memset(buf, 0, sizeof(buf));
    mkrn_memcpy(buf, iv, sizeof(struct yafs_inode_value));
    return mkrn_yafs_dev_write(lba_val, buf);
}

int
mkrn_vfs_chmod(const char *path, uint32_t mode)
{
    if (!path || root_yafs_tree == 0)
        return -1;
    uint64_t inode_nr = mkrn_yafs_lookup_path(root_yafs_tree, path);
    if (inode_nr == 0)
        return -1;
    struct yafs_inode_value iv;
    if (read_inode_raw(inode_nr, &iv) != 0)
        return -1;
    /* Permission check: must be owner or root */
    mkrn_process_t *pCur = mkrn_process_get_current();
    if (pCur && pCur->euid != M4K_UID_ROOT && pCur->euid != iv.uid)
        return -1;
    iv.mode = (iv.mode & ~0xFFFF) | (mode & 0xFFFF);
    return write_inode_raw(inode_nr, &iv);
}

int
mkrn_vfs_chown(const char *path, uint32_t uid, uint32_t gid)
{
    if (!path || root_yafs_tree == 0)
        return -1;
    uint64_t inode_nr = mkrn_yafs_lookup_path(root_yafs_tree, path);
    if (inode_nr == 0)
        return -1;
    /* Only root can chown */
    mkrn_process_t *pCur = mkrn_process_get_current();
    if (pCur && pCur->euid != M4K_UID_ROOT)
        return -1;
    struct yafs_inode_value iv;
    if (read_inode_raw(inode_nr, &iv) != 0)
        return -1;
    iv.uid = uid;
    iv.gid = gid;
    return write_inode_raw(inode_nr, &iv);
}

int
mkrn_vfs_access(const char *path, int mode)
{
    if (!path || root_yafs_tree == 0)
        return -1;
    uint64_t inode_nr = mkrn_yafs_lookup_path(root_yafs_tree, path);
    if (inode_nr == 0)
        return -1;
    struct yafs_inode_value iv;
    if (read_inode_raw(inode_nr, &iv) != 0)
        return -1;
    return mkrn_check_access(&iv, (uint32_t)mode);
}

/* ── Week 3 (1.jpg): Atomic Operations via YAFS CoW Root Snapshot ── */
static int g_vfs_atomic_active = 0;

/**
 * Begin an atomic VFS transaction by capturing the current YAFS btree root
 * block pointer as an instant CoW snapshot.
 */
int mkrn_vfs_atomic_begin(uint32_t *out_snap_root)
{
    if (!out_snap_root || g_vfs_atomic_active)
        return -1;
    *out_snap_root = (uint32_t)root_yafs_tree;
    g_vfs_atomic_active = 1;
    return 0;
}

/**
 * Atomically publish the current YAFS root pointer to the persistent
 * superblock and conclude the transaction.
 */
int mkrn_vfs_atomic_commit(void)
{
    if (!g_vfs_atomic_active)
        return -1;
    if (root_yafs_tree != 0)
        mkrn_yafs_dev_set_root(root_yafs_tree);
    g_vfs_atomic_active = 0;
    return 0;
}

/**
 * Atomically roll back to a previously captured YAFS snapshot root pointer,
 * discarding uncommitted mutations.
 */
int mkrn_vfs_atomic_rollback(uint32_t snap_root)
{
    if (!g_vfs_atomic_active)
        return -1;
    root_yafs_tree = (uint64_t)snap_root;
    if (root_yafs_tree != 0)
        mkrn_yafs_dev_set_root(root_yafs_tree);
    g_vfs_atomic_active = 0;
    return 0;
}



