/*
 * M4KK1 4P1 - yafs_test.c
 * Description: YAFS test harness — ramdisk-backed
 *              B+Tree test for QEMU.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <console.h>
#include <memory.h>
#include <yafs.h>
#include <yafs_btree.h>
#include <ata.h>

/* ── Backing store ──
 *
 * The root filesystem used to live in a 16 MB RAM window at 0x2000000,
 * which meant every "saved" file vanished on reboot.  Now the same
 * block interface is served by an ATA PIO partition when a disk is
 * present (QEMU -drive, or a real machine), and only falls back to the
 * RAM window when there is no disk at all (ISO-only boot).
 *
 * Layout: partition LBA range from the MBR, 8 sectors (4096 B) per
 * YAFS block, so block N lives at partition_start + N*8.
 */
#define RAMDISK_BASE_BLOCKS 4096u
#define RAMDISK_EXT_SLOTS   8u
#define RAMDISK_SLOT_BLOCKS 1024u /* 4 MiB per buddy slab */
#define RAMDISK_BLOCKS      (RAMDISK_BASE_BLOCKS + RAMDISK_EXT_SLOTS * RAMDISK_SLOT_BLOCKS)
#define RAMDISK_SIZE        (RAMDISK_BASE_BLOCKS * YAFS_BTREE_BLOCK_SIZE)
#define RAMDISK_ADDR        0x2000000u
#define SECTORS_PER_BLOCK (YAFS_BTREE_BLOCK_SIZE / 512)

static uint8_t *const ramdisk = (uint8_t *const)RAMDISK_ADDR;
static uint8_t *ramdisk_ext[RAMDISK_EXT_SLOTS];

static uint8_t *ramdisk_blk_ptr(uint64_t u64Lba, bool alloc)
{
    if (u64Lba < RAMDISK_BASE_BLOCKS)
        return ramdisk + u64Lba * YAFS_BTREE_BLOCK_SIZE;
    uint32_t ext_idx = (uint32_t)(u64Lba - RAMDISK_BASE_BLOCKS);
    uint32_t slot = ext_idx >> 10;
    uint32_t off  = ext_idx & (RAMDISK_SLOT_BLOCKS - 1u);
    if (slot >= RAMDISK_EXT_SLOTS)
        return NULL;
    if (!ramdisk_ext[slot]) {
        if (!alloc)
            return NULL;
        ramdisk_ext[slot] = (uint8_t *)mkrn_memory_alloc_page(RAMDISK_SLOT_BLOCKS);
        if (!ramdisk_ext[slot])
            return NULL;
        mkrn_memset(ramdisk_ext[slot], 0,
                    RAMDISK_SLOT_BLOCKS * YAFS_BTREE_BLOCK_SIZE);
    }
    return ramdisk_ext[slot] + (uint64_t)off * YAFS_BTREE_BLOCK_SIZE;
}

int mkrn_yafs_dev_read(uint64_t u64Lba, void *pBuf);
int mkrn_yafs_dev_write(uint64_t u64Lba, const void *pBuf);

static int      dev_drive  = -1;              /* -1 = RAM window     */
static uint64_t dev_base   = 0;               /* partition start LBA */
static uint32_t dev_blocks = RAMDISK_BLOCKS;

uint64_t next_free_block = 3;
uint64_t total_allocated = 0;

/* ── 4 MiB Write-Through 4 KiB Block LRU Cache (256 sets × 4 ways) ── */
#define YAFS_CACHE_SETS 256u
#define YAFS_CACHE_WAYS 4u
#define YAFS_CACHE_SLOTS (YAFS_CACHE_SETS * YAFS_CACHE_WAYS)

static uint8_t  (*yafs_cache_data)[YAFS_BTREE_BLOCK_SIZE] = NULL;
static uint64_t yafs_cache_tag[YAFS_CACHE_SLOTS];
static uint32_t yafs_cache_lru[YAFS_CACHE_SLOTS];
static uint8_t  yafs_cache_valid[YAFS_CACHE_SLOTS];
static uint32_t yafs_cache_clock = 1;

static uint64_t yafs_cache_hits = 0;
static uint64_t yafs_cache_misses = 0;
static uint64_t yafs_cache_writes = 0;

static void
yafs_cache_reset(void)
{
    mkrn_memset(yafs_cache_valid, 0, sizeof(yafs_cache_valid));
    mkrn_memset(yafs_cache_lru, 0, sizeof(yafs_cache_lru));
    yafs_cache_clock = 1;
    yafs_cache_hits = 0;
    yafs_cache_misses = 0;
    yafs_cache_writes = 0;
}

static int
yafs_cache_find(uint64_t blk)
{
    if (!yafs_cache_data)
        return -1;
    uint32_t base = (uint32_t)(blk & (YAFS_CACHE_SETS - 1u)) * YAFS_CACHE_WAYS;
    for (uint32_t w = 0; w < YAFS_CACHE_WAYS; w++) {
        uint32_t idx = base + w;
        if (yafs_cache_valid[idx] && yafs_cache_tag[idx] == blk)
            return (int)idx;
    }
    return -1;
}

static int
yafs_cache_pick_slot(uint64_t blk)
{
    uint32_t base = (uint32_t)(blk & (YAFS_CACHE_SETS - 1u)) * YAFS_CACHE_WAYS;
    uint32_t best = base;
    uint32_t best_lru = 0xFFFFFFFFu;
    for (uint32_t w = 0; w < YAFS_CACHE_WAYS; w++) {
        uint32_t idx = base + w;
        if (!yafs_cache_valid[idx])
            return (int)idx;
        if (yafs_cache_tag[idx] == blk)
            return (int)idx;
        if (yafs_cache_lru[idx] < best_lru) {
            best_lru = yafs_cache_lru[idx];
            best = idx;
        }
    }
    return (int)best;
}

void
mkrn_yafs_dev_get_stats(int *persistent, uint32_t *total_blocks,
                        uint32_t *used_blocks, uint64_t *hits,
                        uint64_t *misses, uint64_t *writes)
{
    if (persistent)
        *persistent = (dev_drive >= 0) ? 1 : 0;
    if (total_blocks)
        *total_blocks = dev_blocks;
    if (used_blocks)
        *used_blocks = (uint32_t)next_free_block;
    if (hits)
        *hits = yafs_cache_hits;
    if (misses)
        *misses = yafs_cache_misses;
    if (writes)
        *writes = yafs_cache_writes;
}

/* ── YAFS CoW Root-Pointer Snapshots (max 16) + M-Compress ── */
#define YAFS_MAX_SNAPS 16

typedef struct {
    bool     valid;
    uint64_t root_tree;
    uint64_t blocks_used;
    char     label[24];
} yafs_snap_t;

static yafs_snap_t yafs_snaps[YAFS_MAX_SNAPS];
static int yafs_snap_cnt = 0;

int
mkrn_yafs_snap_count(void)
{
    return yafs_snap_cnt;
}

int
mkrn_yafs_snap_create(const char *label)
{
    extern uint64_t root_yafs_tree;
    int slot = yafs_snap_cnt < YAFS_MAX_SNAPS ? yafs_snap_cnt++ : (YAFS_MAX_SNAPS - 1);
    yafs_snaps[slot].valid = true;
    yafs_snaps[slot].root_tree = root_yafs_tree;
    yafs_snaps[slot].blocks_used = next_free_block;
    if (label && label[0]) {
        mkrn_strncpy(yafs_snaps[slot].label, label, sizeof(yafs_snaps[slot].label) - 1);
        yafs_snaps[slot].label[sizeof(yafs_snaps[slot].label) - 1] = '\0';
    } else {
        mkrn_strncpy(yafs_snaps[slot].label, "snap", sizeof(yafs_snaps[slot].label) - 1);
        yafs_snaps[slot].label[sizeof(yafs_snaps[slot].label) - 1] = '\0';
    }
    return slot;
}

int
mkrn_yafs_snap_restore(int idx)
{
    extern uint64_t root_yafs_tree;
    if (idx < 0 || idx >= yafs_snap_cnt || !yafs_snaps[idx].valid)
        return -1;
    if (yafs_snaps[idx].root_tree == 0)
        return -1;
    root_yafs_tree = yafs_snaps[idx].root_tree;
    mkrn_yafs_dev_set_root(root_yafs_tree);
    return 0;
}

static bool     yafs_tx_active = false;
static uint64_t yafs_tx_saved_root = 0;
static uint64_t yafs_tx_saved_next_blk = 0;

int
mkrn_yafs_tx_begin(void)
{
    extern uint64_t root_yafs_tree;
    if (yafs_tx_active)
        return -1;
    yafs_tx_saved_root = root_yafs_tree;
    yafs_tx_saved_next_blk = next_free_block;
    yafs_tx_active = true;
    return 0;
}

int
mkrn_yafs_tx_commit(void)
{
    extern uint64_t root_yafs_tree;
    if (!yafs_tx_active)
        return -1;
    yafs_tx_active = false;
    mkrn_yafs_dev_set_root(root_yafs_tree);
    return 0;
}

int
mkrn_yafs_tx_abort(void)
{
    extern uint64_t root_yafs_tree;
    if (!yafs_tx_active)
        return -1;
    root_yafs_tree = yafs_tx_saved_root;
    next_free_block = yafs_tx_saved_next_blk;
    yafs_tx_active = false;
    mkrn_yafs_dev_set_root(root_yafs_tree);
    return 0;
}

int
mkrn_mcompress(const uint8_t *src, uint32_t src_len,
               uint8_t *dst, uint32_t dst_cap)
{
    uint32_t i = 0, o = 0;
    while (i < src_len) {
        uint8_t b = src[i];
        uint32_t run = 1;
        while (i + run < src_len && src[i + run] == b && run < 255u)
            run++;
        if (o + 2u > dst_cap)
            return -1;
        dst[o++] = (uint8_t)run;
        dst[o++] = b;
        i += run;
    }
    return (int)o;
}

int
mkrn_mdecompress(const uint8_t *src, uint32_t src_len,
                 uint8_t *dst, uint32_t dst_cap)
{
    uint32_t i = 0, o = 0;
    while (i + 1u < src_len) {
        uint32_t run = src[i++];
        uint8_t b = src[i++];
        if (o + run > dst_cap)
            return -1;
        for (uint32_t k = 0; k < run; k++)
            dst[o++] = b;
    }
    return (int)o;
}

/**
 * mkrn_yafs_dev_init - attach the root filesystem backing store
 *
 * Picks the first MBR or GPT partition large enough to hold a filesystem.
 * Returns 0 when a disk is in use, -1 when falling back to RAM.
 */
int
mkrn_yafs_dev_init(void)
{
    yafs_cache_reset();
    if (!yafs_cache_data) {
        yafs_cache_data =
            (uint8_t (*)[YAFS_BTREE_BLOCK_SIZE])mkrn_memory_alloc_page(
                YAFS_CACHE_SLOTS);
    }

    for (uint8_t d = 0; d < M4K_ATA_MAX_DRIVES; d++) {
        const mkrn_ata_drive_t *drv = mkrn_ata_get_drive(d);
        if (!drv || !drv->present)
            continue;
        mkrn_partition_t parts[M4K_MAX_PARTITIONS];
        int n = mkrn_ata_get_partitions(d, parts, M4K_MAX_PARTITIONS);
        if (n <= 0)
            continue;
        for (int i = 0; i < n; i++) {
            if (!parts[i].valid)
                continue;
            uint64_t blocks64 = parts[i].lba_count / SECTORS_PER_BLOCK;
            if (blocks64 < 64)
                continue;
            if (blocks64 > 0xFFFFFFFFULL)
                blocks64 = 0xFFFFFFFFULL;
            dev_drive  = (int)d;
            dev_base   = parts[i].lba_start;
            dev_blocks = (uint32_t)blocks64;
            mkrn_console_write("   YAFS backing store: ATA ");
            mkrn_console_write(drv->name);
            mkrn_console_write(" part");
            mkrn_console_write_dec((uint32_t)parts[i].index);
            mkrn_console_write(" (");
            mkrn_console_write(parts[i].scheme == M4K_PART_SCHEME_GPT
                               ? "GPT" : "MBR");
            mkrn_console_write("), ");
            mkrn_console_write_dec(dev_blocks);
            mkrn_console_write(" blocks + 4MiB LRU cache\n");
            return 0;
        }
    }
    return -1;
}

int mkrn_yafs_dev_is_persistent(void) { return dev_drive >= 0; }
uint32_t mkrn_yafs_dev_block_count(void) { return dev_blocks; }

/* Keep the on-disk allocation watermark current.
 *
 * Only fields inside the first 512 bytes change (magic at 0,
 * blocks_used at 32), so this rewrites ONE sector rather than the whole
 * 4 KiB block.  Rewriting the block cost 16 sectors per allocation and
 * made first-boot provisioning (≈1600 blocks) take minutes in QEMU;
 * one sector keeps the guarantee — a block is never handed out twice
 * after a reboot — at a fraction of the I/O. */
static void
persist_alloc_state(void)
{
    if (dev_drive < 0)
        return;

    uint8_t sec[512];
    uint64_t sb_lba = dev_base;
    if (mkrn_ata_read_sectors64((uint8_t)dev_drive, sb_lba, 1, sec) != 0)
        return;

    struct yafs_superblock *s = (struct yafs_superblock *)sec;
    if (s->magic != YAFS_MAGIC)
        return;                          /* not formatted yet */

    s->blocks_used = next_free_block;
    if (mkrn_ata_write_sectors64((uint8_t)dev_drive, sb_lba, 1, sec) == 0) {
        int slot = yafs_cache_find(0);
        if (slot >= 0)
            mkrn_memcpy(yafs_cache_data[slot], sec, 512);
    }
}

void
mkrn_yafs_dev_sync(void)
{
    if (dev_drive < 0)
        return;

    /* Static 4 KiB block buffer, NOT a struct yafs_superblock local:
     * the block interface moves YAFS_BTREE_BLOCK_SIZE bytes and the
     * struct is smaller, so reading into it overruns adjacent statics
     * (it silently turned dev_base into a garbage LBA). */
    static uint8_t blk[YAFS_BTREE_BLOCK_SIZE];
    if (mkrn_yafs_dev_read(0, blk) != 0)
        return;
    struct yafs_superblock *sb = (struct yafs_superblock *)blk;
    if (sb->magic != YAFS_MAGIC)
        return;
    sb->blocks_used = next_free_block;
    mkrn_yafs_dev_write(0, blk);
    mkrn_yafs_dev_write(1, blk);
    (void)mkrn_ata_flush();
}

/* Persist the live btree root.  Root splits are frequent while the
 * filesystem is being provisioned, and each one moves the root to a
 * fresh LBA; the superblock written at format time is stale by the end
 * of boot (observed: a reboot mounted a tree whose "root" node had long
 * been demoted to a leaf, so every lookup failed). */
void
mkrn_yafs_dev_set_root(uint64_t root)
{
    if (dev_drive < 0)
        return;
    /* Defer superblock root publication while a transaction is active
     * so uncommitted writes never become durable before tx_commit(). */
    if (yafs_tx_active)
        return;

    static uint8_t blk[YAFS_BTREE_BLOCK_SIZE];
    if (mkrn_yafs_dev_read(0, blk) != 0)
        return;
    struct yafs_superblock *sb = (struct yafs_superblock *)blk;
    if (sb->magic != YAFS_MAGIC)
        return;
    sb->root_tree_addr = root;
    sb->blocks_used = next_free_block;
    if (mkrn_yafs_dev_write(0, blk) != 0 || mkrn_yafs_dev_write(1, blk) != 0) {
        mkrn_console_write("YAFS DEV: ERROR persisting superblock root\n");
        return;
    }
    (void)mkrn_ata_flush();
}

/* ── Device-level read/write round-trip test ──
 *
 * Runs before the filesystem exists, so an ATA fault is reported as
 * "the disk is broken" instead of surfacing later as a mysterious
 * B+tree corruption.  Uses a high block range that provisioning will
 * never reach on a small image. */
int
mkrn_yafs_dev_selftest(void)
{
    static uint8_t wbuf[YAFS_BTREE_BLOCK_SIZE];
    static uint8_t rbuf[YAFS_BTREE_BLOCK_SIZE];

    if (dev_drive < 0) {
        mkrn_console_write("YAFS DEV: ramdisk (no persistence)\n");
        return 0;
    }

    uint64_t base = 64;   /* first 64 blocks: provisioning never runs here */
    int fails = 0;

    for (uint32_t i = 0; i < 32; i++) {
        mkrn_memset(wbuf, 0, sizeof(wbuf));
        for (uint32_t k = 0; k < sizeof(wbuf); k += 4) {
            uint32_t v = 0xA5000000u | (i << 8) | k;
            mkrn_memcpy(wbuf + k, &v, 4);
        }
        if (mkrn_yafs_dev_write(base + i, wbuf) != 0) {
            mkrn_console_write("YAFS DEV: write failed at ");
            mkrn_console_write_dec((uint32_t)(base + i));
            mkrn_console_write("\n");
            fails++;
            break;
        }
    }

    for (uint32_t i = 0; i < 32 && fails == 0; i++) {
        if (mkrn_yafs_dev_read(base + i, rbuf) != 0) {
            mkrn_console_write("YAFS DEV: read failed at ");
            mkrn_console_write_dec((uint32_t)(base + i));
            mkrn_console_write("\n");
            fails++;
            break;
        }
        for (uint32_t k = 0; k < sizeof(rbuf); k += 4) {
            uint32_t v = 0xA5000000u | (i << 8) | k;
            uint32_t got;
            mkrn_memcpy(&got, rbuf + k, 4);
            if (got != v) {
                mkrn_console_write("YAFS DEV: mismatch blk=");
                mkrn_console_write_dec(i);
                mkrn_console_write(" off=");
                mkrn_console_write_dec(k);
                mkrn_console_write("\n");
                fails++;
                break;
            }
        }
    }

    mkrn_console_write(fails == 0 ? "YAFS DEV: 32-block round-trip OK\n"
                                  : "YAFS DEV: round-trip FAILED\n");
    return fails;
}

int
mkrn_yafs_dev_read(uint64_t u64Lba, void *pBuf)
{
    if (u64Lba >= dev_blocks)
        return -1;

    if (dev_drive >= 0) {
        int slot = yafs_cache_find(u64Lba);
        if (slot >= 0) {
            yafs_cache_hits++;
            yafs_cache_lru[slot] = yafs_cache_clock++;
            mkrn_memcpy(pBuf, yafs_cache_data[slot], YAFS_BTREE_BLOCK_SIZE);
            return 0;
        }
        yafs_cache_misses++;
        uint64_t sec = dev_base + u64Lba * SECTORS_PER_BLOCK;
        if (mkrn_ata_read_sectors64((uint8_t)dev_drive, sec,
                                    SECTORS_PER_BLOCK, pBuf) != 0)
            return -1;
        if (yafs_cache_data) {
            slot = yafs_cache_pick_slot(u64Lba);
            mkrn_memcpy(yafs_cache_data[slot], pBuf, YAFS_BTREE_BLOCK_SIZE);
            yafs_cache_tag[slot] = u64Lba;
            yafs_cache_valid[slot] = 1;
            yafs_cache_lru[slot] = yafs_cache_clock++;
        }
        return 0;
    }

    uint8_t *rp = ramdisk_blk_ptr(u64Lba, false);
    if (!rp) {
        mkrn_memset(pBuf, 0, YAFS_BTREE_BLOCK_SIZE);
        return 0;
    }
    mkrn_memcpy(pBuf, rp, YAFS_BTREE_BLOCK_SIZE);
    return 0;
}

int
mkrn_yafs_dev_write(uint64_t u64Lba, const void *pBuf)
{
    if (u64Lba >= dev_blocks)
        return -1;

    if (dev_drive >= 0) {
        uint64_t sec = dev_base + u64Lba * SECTORS_PER_BLOCK;
        int rc = mkrn_ata_write_sectors64((uint8_t)dev_drive, sec,
                                          SECTORS_PER_BLOCK, pBuf);
        if (rc != 0) {
            static int shown;
            if (shown < 3) {
                shown++;
                mkrn_console_write("YAFS: ATA write failed blk=");
                mkrn_console_write_dec((uint32_t)u64Lba);
                mkrn_console_write(" sec=");
                mkrn_console_write_dec((uint32_t)sec);
                mkrn_console_write(" rc=");
                mkrn_console_write_dec((uint32_t)(-rc));
                mkrn_console_write("\n");
            }
            return -1;
        }
        if (yafs_cache_data) {
            int slot = yafs_cache_pick_slot(u64Lba);
            mkrn_memcpy(yafs_cache_data[slot], pBuf, YAFS_BTREE_BLOCK_SIZE);
            yafs_cache_tag[slot] = u64Lba;
            yafs_cache_valid[slot] = 1;
            yafs_cache_lru[slot] = yafs_cache_clock++;
            yafs_cache_writes++;
        }
        return 0;
    }

    uint8_t *wp = ramdisk_blk_ptr(u64Lba, true);
    if (!wp)
        return -1;
    mkrn_memcpy(wp, pBuf, YAFS_BTREE_BLOCK_SIZE);
    return 0;
}

#define YAFS_FREE_STACK_CAP 512u
static uint64_t yafs_free_stack[YAFS_FREE_STACK_CAP];
static uint32_t yafs_free_top = 0;

uint64_t
mkrn_yafs_dev_alloc_block(void)
{
    uint64_t u64Blk = 0;
    /* Reuse freed blocks when no snapshot or active transaction pins old
     * physical blocks (R2-04). */
    if (yafs_free_top > 0 && yafs_snap_cnt == 0 && !yafs_tx_active) {
        u64Blk = yafs_free_stack[--yafs_free_top];
        static uint8_t zero_blk[YAFS_BTREE_BLOCK_SIZE];
        mkrn_memset(zero_blk, 0, sizeof(zero_blk));
        (void)mkrn_yafs_dev_write(u64Blk, zero_blk);
        total_allocated++;
        return u64Blk;
    }

    if (next_free_block >= dev_blocks)
        return 0;
    u64Blk = next_free_block++;

    if (dev_drive < 0) {
        /* lazy zeroing: fresh blocks are handed out clean (format
         * only zeroes the metadata head) */
        uint8_t *zp = ramdisk_blk_ptr(u64Blk, true);
        if (!zp)
            return 0;
        mkrn_memset(zp, 0, YAFS_BTREE_BLOCK_SIZE);
    } else if ((u64Blk & 7u) == 0u) {
        /* Disk: the partition is zero-filled by mkdisk.sh / format and
         * blocks are allocated monotonically, so a zero-write per block
         * buys nothing and cost 8 of every 10 sectors on first boot.
         * Journal the watermark every 8 blocks; mkrn_yafs_dev_sync()
         * closes the gap at every write() and at the end of boot. */
        persist_alloc_state();
    }

    total_allocated++;
    return u64Blk;
}

void
mkrn_yafs_dev_free_block(uint64_t u64Lba)
{
    if (total_allocated > 0)
        total_allocated--;
    if (u64Lba >= 4 && u64Lba < dev_blocks && yafs_free_top < YAFS_FREE_STACK_CAP) {
        for (uint32_t i = 0; i < yafs_free_top; i++) {
            if (yafs_free_stack[i] == u64Lba)
                return;
        }
        yafs_free_stack[yafs_free_top++] = u64Lba;
    }
}

static void
yafs_test_format(void)
{
    /* Zero only the metadata head (superblocks + first b-tree
     * blocks).  Data blocks are zeroed on first allocation in
     * mkrn_yafs_dev_alloc_block(), so no 16MB memset at boot. */
    if (dev_drive < 0)
        mkrn_memset(ramdisk, 0, 4 * YAFS_BTREE_BLOCK_SIZE);
    else {
        static uint8_t zero[YAFS_BTREE_BLOCK_SIZE];
        for (uint64_t b = 0; b < 4; b++)
            mkrn_yafs_dev_write(b, zero);
    }

    struct yafs_superblock sb;
    mkrn_memset(&sb, 0, sizeof(sb));
    sb.magic = YAFS_MAGIC;
    sb.version = YAFS_SUPERBLOCK_VERSION;
    sb.block_size = YAFS_BTREE_BLOCK_SIZE;
    sb.total_blocks = dev_blocks;
    sb.blocks_used = 3;
    sb.root_tree_addr = 0;
    sb.snapshot_tree_addr = 0;
    sb.free_tree_addr = 0;
    sb.sb_backup_addr = 1;
    sb.state_flags = YAFS_STATE_CLEAN;

    /* Write through a full-block buffer: the struct is smaller than a
     * block, so passing &sb directly made the device layer read 4 KiB
     * from beyond it (stack garbage landed in the on-disk padding). */
    static uint8_t blk[YAFS_BTREE_BLOCK_SIZE];
    mkrn_memset(blk, 0, sizeof(blk));
    mkrn_memcpy(blk, &sb, sizeof(sb));
    mkrn_yafs_dev_write(0, blk);
    mkrn_yafs_dev_write(1, blk);

    mkrn_console_write("  YAFS formatted: ");
    mkrn_console_write_dec(dev_blocks);
    mkrn_console_write(" blocks, ");
    mkrn_console_write_dec(dev_blocks * YAFS_BTREE_BLOCK_SIZE / 1024);
    mkrn_console_write(dev_drive >= 0 ? " KB on ATA disk\n"
                                      : " KB ramdisk\n");
}

struct walk_print_ctx {
    uint32_t count;
};

static int
walk_print(uint64_t u64Key, yafs_entry_t value,
           void *pCtx)
{
    struct walk_print_ctx *pW =
        (struct walk_print_ctx *)pCtx;
    uint64_t u64Tag = mkrn_yafs_key_tag(u64Key);
    uint64_t u64K = mkrn_yafs_key_value(u64Key);
    char tChar = '?';
    if (u64Tag == YAFS_KS_INODE)
        tChar = 'I';
    else if (u64Tag == YAFS_KS_DIR_ENTRY)
        tChar = 'D';
    else if (u64Tag == YAFS_KS_EXTENT)
        tChar = 'E';
    else if (u64Tag == YAFS_KS_SNAPSHOT)
        tChar = 'S';

    mkrn_console_write("    [");
    mkrn_console_write_dec(pW->count);
    mkrn_console_write("] tag=");
    mkrn_console_write_hex(u64Tag);
    mkrn_console_write(" (");
    mkrn_console_write(&tChar);
    mkrn_console_write(") key=0x");
    mkrn_console_write_hex(u64K);
    mkrn_console_write(" val=0x");
    mkrn_console_write_hex(value);
    mkrn_console_write("\n");

    pW->count++;
    return 0;
}

void
mkrn_yafs_test(void)
{
    mkrn_console_write(
        "\n=== YAFS B+Tree Test ===\n");

    yafs_test_format();

    next_free_block = 3;
    total_allocated = 0;

    uint64_t u64Root = 0;
    bool bInserted = false;

    mkrn_console_write(
        "  Inserting test entries...\n");

    uint64_t u64Key1 = mkrn_yafs_make_key(
        YAFS_KS_DIR_ENTRY,
        (1ULL << 16)
            | (mkrn_yafs_name_hash("hello") & 0xFFFF));
    mkrn_yafs_btree_insert(&u64Root, u64Key1, 100,
                           &bInserted);
    mkrn_console_write(
        "    Insert dir 1/hello -> inode 100: ");
    mkrn_console_write(bInserted ? "CREATED"
                                 : "UPDATED");
    mkrn_console_write("\n");

    uint64_t u64Key2 = mkrn_yafs_make_key(
        YAFS_KS_DIR_ENTRY,
        (1ULL << 16)
            | (mkrn_yafs_name_hash("world") & 0xFFFF));
    mkrn_yafs_btree_insert(&u64Root, u64Key2, 200,
                           &bInserted);
    mkrn_console_write(
        "    Insert dir 1/world -> inode 200: ");
    mkrn_console_write(bInserted ? "CREATED"
                                 : "UPDATED");
    mkrn_console_write("\n");

    uint64_t u64Key3 = mkrn_yafs_make_key(
        YAFS_KS_DIR_ENTRY,
        (1ULL << 16)
            | (mkrn_yafs_name_hash("test") & 0xFFFF));
    mkrn_yafs_btree_insert(&u64Root, u64Key3, 300,
                           &bInserted);
    mkrn_console_write(
        "    Insert dir 1/test -> inode 300: ");
    mkrn_console_write(bInserted ? "CREATED"
                                 : "UPDATED");
    mkrn_console_write("\n");

    uint64_t u64InodeKey = mkrn_yafs_make_key(
        YAFS_KS_INODE, 1);
    mkrn_yafs_btree_insert(&u64Root, u64InodeKey,
                           0xABC0, &bInserted);
    mkrn_console_write(
        "    Insert inode 1 -> LBA 0xABC0: ");
    mkrn_console_write(bInserted ? "CREATED"
                                 : "UPDATED");
    mkrn_console_write("\n");

    uint64_t u64ExtKey = mkrn_yafs_make_key(
        YAFS_KS_EXTENT, (1ULL << 16) | 0);
    yafs_entry_t extVal =
        mkrn_yafs_extent_pack(500, 16);
    mkrn_yafs_btree_insert(&u64Root, u64ExtKey,
                           extVal, &bInserted);
    mkrn_console_write(
        "    Insert extent 1/0 -> LBA=500 len=16: ");
    mkrn_console_write(bInserted ? "CREATED"
                                 : "UPDATED");
    mkrn_console_write("\n");

    mkrn_console_write("  Lookup tests...\n");
    yafs_entry_t val;

    int ok = mkrn_yafs_btree_lookup(u64Root, u64Key1,
                                    &val);
    mkrn_console_write(
        "    Lookup dir/hello: ");
    if (ok == 0) {
        mkrn_console_write("FOUND val=");
        mkrn_console_write_dec(val);
    } else {
        mkrn_console_write("NOT FOUND");
    }
    mkrn_console_write("\n");

    ok = mkrn_yafs_btree_lookup(u64Root, u64Key2,
                                &val);
    mkrn_console_write(
        "    Lookup dir/world: ");
    if (ok == 0) {
        mkrn_console_write("FOUND val=");
        mkrn_console_write_dec(val);
    } else {
        mkrn_console_write("NOT FOUND");
    }
    mkrn_console_write("\n");

    ok = mkrn_yafs_btree_lookup(u64Root, u64Key3,
                                &val);
    mkrn_console_write(
        "    Lookup dir/test: ");
    if (ok == 0) {
        mkrn_console_write("FOUND val=");
        mkrn_console_write_dec(val);
    } else {
        mkrn_console_write("NOT FOUND");
    }
    mkrn_console_write("\n");

    uint64_t u64NotAKey = mkrn_yafs_make_key(
        YAFS_KS_DIR_ENTRY,
        (1ULL << 16)
            | (mkrn_yafs_name_hash("nope")
               & 0xFFFF));
    ok = mkrn_yafs_btree_lookup(u64Root, u64NotAKey,
                                &val);
    mkrn_console_write(
        "    Lookup dir/nope (should be missing): ");
    mkrn_console_write(
        ok == 0 ? "FOUND (ERROR)"
                : "not found (OK)");
    mkrn_console_write("\n");

    mkrn_console_write(
        "  Tree walk (all entries):\n");
    struct walk_print_ctx wctx = { .count = 0 };
    mkrn_yafs_btree_walk(u64Root, 0, walk_print,
                         &wctx);
    mkrn_console_write("  Total entries: ");
    mkrn_console_write_dec(wctx.count);
    mkrn_console_write("\n");

    mkrn_yafs_btree_insert(&u64Root, u64Key1, 999,
                           &bInserted);
    mkrn_console_write(
        "  Update dir/hello -> 999: ");
    mkrn_console_write(bInserted ? "CREATED"
                                 : "UPDATED");
    mkrn_console_write("\n");
    mkrn_yafs_btree_lookup(u64Root, u64Key1, &val);
    mkrn_console_write(
        "    Verifying: val=");
    mkrn_console_write_dec(val);
    mkrn_console_write(
        val == 999 ? " (correct)" : " (WRONG!)");
    mkrn_console_write("\n");

    bool bDeleted = false;
    mkrn_yafs_btree_delete(&u64Root, u64Key2,
                           &bDeleted);
    mkrn_console_write(
        "  Delete dir/world: ");
    mkrn_console_write(
        bDeleted ? "DELETED" : "not found");
    mkrn_console_write("\n");
    ok = mkrn_yafs_btree_lookup(u64Root, u64Key2,
                                &val);
    mkrn_console_write(
        "    Verifying deleted: ");
    mkrn_console_write(
        ok == 0 ? "STILL EXISTS (ERROR)"
                : "gone (OK)");
    mkrn_console_write("\n");

    mkrn_console_write(
        "  Final tree walk (after update + delete):\n");
    wctx.count = 0;
    mkrn_yafs_btree_walk(u64Root, 0, walk_print,
                         &wctx);
    mkrn_console_write("  Total entries: ");
    mkrn_console_write_dec(wctx.count);
    mkrn_console_write("\n");

    mkrn_console_write("  Blocks allocated: ");
    mkrn_console_write_dec(next_free_block - 3);
    mkrn_console_write("\n");
    mkrn_console_write("  Root LBA: 0x");
    mkrn_console_write_hex(u64Root);
    mkrn_console_write("\n");

    {
        bool bDummy;
        mkrn_yafs_btree_delete(&u64Root, u64Key1,
                               &bDummy);
        mkrn_yafs_btree_delete(&u64Root, u64Key3,
                               &bDummy);
        mkrn_yafs_btree_delete(&u64Root, u64InodeKey,
                               &bDummy);
        mkrn_yafs_btree_delete(&u64Root, u64ExtKey,
                               &bDummy);
    }

    /* Full-block buffer: the struct is smaller than 4 KiB, so reading
     * straight into it smashes the stack (observed: #TS right here). */
    static uint8_t blk[YAFS_BTREE_BLOCK_SIZE];
    mkrn_yafs_dev_read(0, blk);
    struct yafs_superblock *sb = (struct yafs_superblock *)blk;
    sb->root_tree_addr = u64Root;
    mkrn_yafs_dev_write(0, blk);
    mkrn_yafs_dev_write(1, blk);

    mkrn_console_write(
        "=== YAFS Test Complete ===\n");
}
