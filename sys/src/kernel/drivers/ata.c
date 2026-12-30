/*
 * M4KK1 4P1 - ata.c
 * Description: ATA/IDE PIO driver — Primary + Secondary channels (up to 4
 *              drives), ATAPI safe detection/skip, LBA48 with LBA28 fallback,
 *              per-drive telemetry, and MBR + GPT partition parsing.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "ata.h"
#include <console.h>
#include <kernel.h>
#include <string.h>

typedef struct {
    uint16_t base;
    uint16_t ctrl;
    uint32_t write_batches;
} ata_channel_t;

static ata_channel_t ata_channels[2] = {
    { M4K_ATA_PRIMARY_DATA,   M4K_ATA_PRIMARY_CONTROL,   0 },
    { M4K_ATA_SECONDARY_DATA, M4K_ATA_SECONDARY_CONTROL, 0 }
};

static mkrn_ata_drive_t ata_drives[M4K_ATA_MAX_DRIVES];
static bool ata_initialized = false;

/* Register offsets relative to channel base */
#define REG_DATA      0
#define REG_ERROR     1
#define REG_SECCOUNT  2
#define REG_LBA_LO    3
#define REG_LBA_MID   4
#define REG_LBA_HI    5
#define REG_DRV_HEAD  6
#define REG_STATUS    7
#define REG_COMMAND   7

/* ── I/O port helpers ── */

static inline void
outb(uint16_t port, uint8_t val)
{
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t
inb(uint16_t port)
{
    uint8_t val;
    __asm__ volatile("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void
insw(uint16_t port, void *buf, uint32_t count)
{
    __asm__ volatile("rep insw"
                     : "+D"(buf), "+c"(count)
                     : "d"(port)
                     : "memory");
}

static inline void
outsw(uint16_t port, const void *buf, uint32_t count)
{
    __asm__ volatile("rep outsw"
                     : "+S"(buf), "+c"(count)
                     : "d"(port)
                     : "memory");
}

static inline uint16_t
ch_base(uint8_t ch)
{
    return ata_channels[ch & 1u].base;
}

static inline uint16_t
ch_ctrl(uint8_t ch)
{
    return ata_channels[ch & 1u].ctrl;
}

static void
ata_delay_400ns_ch(uint8_t ch)
{
    uint16_t ctrl = ch_ctrl(ch);
    (void)inb(ctrl);
    (void)inb(ctrl);
    (void)inb(ctrl);
    (void)inb(ctrl);
}

static int
ata_wait_bsy_ch(uint8_t ch, uint32_t timeout)
{
    uint16_t ctrl = ch_ctrl(ch);
    while (timeout > 0) {
        if (!(inb(ctrl) & M4K_ATA_SR_BSY))
            return 0;
        ata_delay_400ns_ch(ch);
        timeout--;
    }
    return -1;
}

static int
ata_wait_drq_ch(uint8_t ch, uint32_t timeout)
{
    uint16_t ctrl = ch_ctrl(ch);
    while (timeout > 0) {
        uint8_t st = inb(ctrl);
        if (st & (M4K_ATA_SR_ERR | M4K_ATA_SR_DF))
            return -1;
        if (!(st & M4K_ATA_SR_BSY) && (st & M4K_ATA_SR_DRQ))
            return 0;
        ata_delay_400ns_ch(ch);
        timeout--;
    }
    return -1;
}

int
mkrn_ata_wait_bsy(uint32_t timeout)
{
    return ata_wait_bsy_ch(0, timeout);
}

int
mkrn_ata_wait_drq(uint32_t timeout)
{
    return ata_wait_drq_ch(0, timeout);
}

static void
ata_soft_reset_ch(uint8_t ch)
{
    uint16_t ctrl = ch_ctrl(ch);
    outb(ctrl, 0x04);    /* SRST */
    ata_delay_400ns_ch(ch);
    ata_delay_400ns_ch(ch);
    outb(ctrl, 0x02);    /* release SRST, keep nIEN set (polling) */
    ata_delay_400ns_ch(ch);
    (void)ata_wait_bsy_ch(ch, 1000000);
}

static void
ata_select_drive(uint8_t ch, uint8_t slave)
{
    outb((uint16_t)(ch_base(ch) + REG_DRV_HEAD),
         (uint8_t)(0xA0u | ((slave & 1u) << 4)));
    ata_delay_400ns_ch(ch);
}

static void
ata_decode_ident_str(const uint16_t *ident, int word_start,
                     int chars, char *out)
{
    for (int i = 0; i < chars; i += 2) {
        uint16_t w = ident[word_start + i / 2];
        out[i] = (char)(w >> 8);
        out[i + 1] = (char)(w & 0xFF);
    }
    out[chars] = '\0';
    for (int i = chars - 1; i >= 0; i--) {
        if (out[i] == ' ' || out[i] == '\0')
            out[i] = '\0';
        else
            break;
    }
}

static int
ata_identify(uint8_t index, mkrn_ata_drive_t *drv)
{
    uint8_t ch = (uint8_t)(index >> 1);
    uint8_t slave = (uint8_t)(index & 1u);
    uint16_t base = ch_base(ch);

    drv->index = index;
    drv->channel = ch;
    drv->slave = slave;
    drv->name[0] = 'h';
    drv->name[1] = 'd';
    drv->name[2] = (char)('a' + index);
    drv->name[3] = '\0';

    /* Floating bus check: 0xFF means no controller/channel attached */
    if (inb((uint16_t)(base + REG_STATUS)) == 0xFF)
        return -1;

    ata_select_drive(ch, slave);

    outb((uint16_t)(base + REG_SECCOUNT), 0);
    outb((uint16_t)(base + REG_LBA_LO), 0);
    outb((uint16_t)(base + REG_LBA_MID), 0);
    outb((uint16_t)(base + REG_LBA_HI), 0);
    outb((uint16_t)(base + REG_COMMAND), M4K_ATA_CMD_IDENTIFY);
    ata_delay_400ns_ch(ch);

    uint8_t st = inb((uint16_t)(base + REG_STATUS));
    if (st == 0 || st == 0xFF)
        return -1;

    if (ata_wait_bsy_ch(ch, 100000) != 0)
        return -1;

    /* Check ATAPI / non-ATA signatures BEFORE waiting for DRQ */
    uint8_t mid = inb((uint16_t)(base + REG_LBA_MID));
    uint8_t hi = inb((uint16_t)(base + REG_LBA_HI));
    if ((mid == 0x14 && hi == 0xEB) || (mid == 0x69 && hi == 0x96)) {
        drv->is_atapi = true;
        return -1;
    }
    if (mid != 0 || hi != 0)
        return -1;

    if (ata_wait_drq_ch(ch, 100000) != 0)
        return -1;

    uint16_t ident[256];
    insw((uint16_t)(base + REG_DATA), ident, 256);

    drv->present = true;
    drv->lba28 = true;

    /* Word 83 bit 10 indicates 48-bit LBA support */
    uint64_t lba28_sec = (uint64_t)ident[60] | ((uint64_t)ident[61] << 16);
    if ((ident[83] & (1u << 10)) != 0) {
        uint64_t lba48_sec = (uint64_t)ident[100]
                           | ((uint64_t)ident[101] << 16)
                           | ((uint64_t)ident[102] << 32)
                           | ((uint64_t)ident[103] << 48);
        if (lba48_sec > 0) {
            drv->lba48 = true;
            drv->sectors = lba48_sec;
        } else {
            drv->lba48 = false;
            drv->sectors = lba28_sec;
        }
    } else {
        drv->lba48 = false;
        drv->sectors = lba28_sec;
    }

    ata_decode_ident_str(ident, 27, 40, drv->model);
    ata_decode_ident_str(ident, 10, 20, drv->serial);
    return 0;
}

static void
ata_issue_lba(uint8_t ch, uint8_t slave, bool use_lba48,
              uint64_t lba, uint32_t batch, uint8_t cmd)
{
    uint16_t base = ch_base(ch);
    if (use_lba48) {
        uint16_t cnt = (batch == 65536u) ? 0u : (uint16_t)batch;
        outb((uint16_t)(base + REG_DRV_HEAD),
             (uint8_t)(0x40u | ((slave & 1u) << 4)));
        ata_delay_400ns_ch(ch);
        /* High bytes first */
        outb((uint16_t)(base + REG_SECCOUNT), (uint8_t)((cnt >> 8) & 0xFF));
        outb((uint16_t)(base + REG_LBA_LO),   (uint8_t)((lba >> 24) & 0xFF));
        outb((uint16_t)(base + REG_LBA_MID),  (uint8_t)((lba >> 32) & 0xFF));
        outb((uint16_t)(base + REG_LBA_HI),   (uint8_t)((lba >> 40) & 0xFF));
        /* Low bytes */
        outb((uint16_t)(base + REG_SECCOUNT), (uint8_t)(cnt & 0xFF));
        outb((uint16_t)(base + REG_LBA_LO),   (uint8_t)(lba & 0xFF));
        outb((uint16_t)(base + REG_LBA_MID),  (uint8_t)((lba >> 8) & 0xFF));
        outb((uint16_t)(base + REG_LBA_HI),   (uint8_t)((lba >> 16) & 0xFF));
    } else {
        uint8_t cnt = (batch == 256u) ? 0u : (uint8_t)batch;
        outb((uint16_t)(base + REG_SECCOUNT), cnt);
        outb((uint16_t)(base + REG_LBA_LO),   (uint8_t)(lba & 0xFF));
        outb((uint16_t)(base + REG_LBA_MID),  (uint8_t)((lba >> 8) & 0xFF));
        outb((uint16_t)(base + REG_LBA_HI),   (uint8_t)((lba >> 16) & 0xFF));
        outb((uint16_t)(base + REG_DRV_HEAD),
             (uint8_t)(0xE0u | ((slave & 1u) << 4)
                       | (uint8_t)((lba >> 24) & 0x0Fu)));
    }
    outb((uint16_t)(base + REG_COMMAND), cmd);
    ata_delay_400ns_ch(ch);
}

int
mkrn_ata_read_sectors64(uint8_t drive, uint64_t lba,
                        uint32_t count, void *buf)
{
    if (drive >= M4K_ATA_MAX_DRIVES || !ata_drives[drive].present)
        return -1;
    if (count == 0 || buf == NULL)
        return -1;

    mkrn_ata_drive_t *drv = &ata_drives[drive];
    if (drv->sectors > 0 && (lba >= drv->sectors ||
                             count > drv->sectors - lba))
        return -1;

    bool use_lba48 = drv->lba48 && (lba > 0x0FFFFFFFULL ||
                                    count > 256u ||
                                    lba + count > 0x0FFFFFFFULL);
    uint8_t cmd = use_lba48 ? M4K_ATA_CMD_READ_PIO_EXT
                            : M4K_ATA_CMD_READ_PIO;
    if (!use_lba48 && (lba > 0x0FFFFFFFULL || count > 0x0FFFFFFFULL - lba))
        return -1;

    uint16_t base = ch_base(drv->channel);
    uint8_t *out = (uint8_t *)buf;
    uint32_t done = 0;

    while (done < count) {
        uint32_t batch = count - done;
        if (batch > 256u)
            batch = 256u;
        uint64_t batch_lba = lba + done;
        int tries = 0;

    retry_read:
        if (++tries > 3) {
            drv->errors++;
            return -1;
        }
        if (ata_wait_bsy_ch(drv->channel, 1000000) != 0) {
            ata_soft_reset_ch(drv->channel);
            goto retry_read;
        }
        ata_issue_lba(drv->channel, drv->slave, use_lba48,
                      batch_lba, batch, cmd);

        for (uint32_t i = 0; i < batch; i++) {
            if (ata_wait_drq_ch(drv->channel, 1000000) != 0) {
                ata_soft_reset_ch(drv->channel);
                goto retry_read;
            }
            insw((uint16_t)(base + REG_DATA),
                 out + (done + i) * M4K_ATA_SECTOR_SIZE, 256);
        }
        done += batch;
    }

    drv->reads += count;
    drv->bytes_read += (uint64_t)count * M4K_ATA_SECTOR_SIZE;
    return 0;
}

int
mkrn_ata_read_sectors(uint8_t drive, uint32_t lba,
                      uint32_t count, void *buf)
{
    return mkrn_ata_read_sectors64(drive, (uint64_t)lba, count, buf);
}

int
mkrn_ata_write_sectors64(uint8_t drive, uint64_t lba,
                         uint32_t count, const void *buf)
{
    if (drive >= M4K_ATA_MAX_DRIVES || !ata_drives[drive].present)
        return -1;
    if (count == 0 || buf == NULL)
        return -1;

    mkrn_ata_drive_t *drv = &ata_drives[drive];
    if (drv->sectors > 0 && (lba >= drv->sectors ||
                             count > drv->sectors - lba))
        return -1;

    bool use_lba48 = drv->lba48 && (lba > 0x0FFFFFFFULL ||
                                    count > 256u ||
                                    lba + count > 0x0FFFFFFFULL);
    uint8_t cmd = use_lba48 ? M4K_ATA_CMD_WRITE_PIO_EXT
                            : M4K_ATA_CMD_WRITE_PIO;
    if (!use_lba48 && (lba > 0x0FFFFFFFULL || count > 0x0FFFFFFFULL - lba))
        return -1;

    uint16_t base = ch_base(drv->channel);
    const uint8_t *in = (const uint8_t *)buf;
    uint32_t done = 0;

    while (done < count) {
        uint32_t batch = count - done;
        if (batch > 256u)
            batch = 256u;
        uint64_t batch_lba = lba + done;
        int tries = 0;

    retry_write:
        if (++tries > 3) {
            drv->errors++;
            return -1;
        }
        if (ata_wait_bsy_ch(drv->channel, 1000000) != 0) {
            ata_soft_reset_ch(drv->channel);
            goto retry_write;
        }
        ata_issue_lba(drv->channel, drv->slave, use_lba48,
                      batch_lba, batch, cmd);

        for (uint32_t i = 0; i < batch; i++) {
            if (ata_wait_drq_ch(drv->channel, 1000000) != 0) {
                ata_soft_reset_ch(drv->channel);
                goto retry_write;
            }
            outsw((uint16_t)(base + REG_DATA),
                  in + (done + i) * M4K_ATA_SECTOR_SIZE, 256);
        }

        ata_channels[drv->channel].write_batches++;
        if ((ata_channels[drv->channel].write_batches & 0x0Fu) == 0u) {
            uint8_t fcmd = drv->lba48 ? M4K_ATA_CMD_FLUSH_CACHE_EXT
                                      : M4K_ATA_CMD_FLUSH_CACHE;
            outb((uint16_t)(base + REG_COMMAND), fcmd);
            if (ata_wait_bsy_ch(drv->channel, 1000000) != 0) {
                ata_soft_reset_ch(drv->channel);
                goto retry_write;
            }
        }
        done += batch;
    }

    drv->writes += count;
    drv->bytes_written += (uint64_t)count * M4K_ATA_SECTOR_SIZE;
    return 0;
}

int
mkrn_ata_write_sectors(uint8_t drive, uint32_t lba,
                       uint32_t count, const void *buf)
{
    return mkrn_ata_write_sectors64(drive, (uint64_t)lba, count, buf);
}

int
mkrn_ata_flush_drive(uint8_t drive)
{
    if (!ata_initialized || drive >= M4K_ATA_MAX_DRIVES ||
        !ata_drives[drive].present)
        return -1;

    mkrn_ata_drive_t *drv = &ata_drives[drive];
    uint16_t base = ch_base(drv->channel);
    ata_select_drive(drv->channel, drv->slave);
    uint8_t fcmd = drv->lba48 ? M4K_ATA_CMD_FLUSH_CACHE_EXT
                              : M4K_ATA_CMD_FLUSH_CACHE;
    outb((uint16_t)(base + REG_COMMAND), fcmd);
    if (ata_wait_bsy_ch(drv->channel, 1000000) != 0) {
        ata_soft_reset_ch(drv->channel);
        drv->errors++;
        return -1;
    }
    return 0;
}

int
mkrn_ata_flush(void)
{
    if (!ata_initialized)
        return -1;
    int rc = 0;
    for (uint8_t d = 0; d < M4K_ATA_MAX_DRIVES; d++) {
        if (ata_drives[d].present) {
            if (mkrn_ata_flush_drive(d) != 0)
                rc = -1;
        }
    }
    return rc;
}

const mkrn_ata_drive_t *
mkrn_ata_get_drive(uint8_t drive)
{
    if (drive >= M4K_ATA_MAX_DRIVES)
        return NULL;
    return &ata_drives[drive];
}

uint64_t
mkrn_ata_get_sectors(uint8_t drive)
{
    if (drive >= M4K_ATA_MAX_DRIVES || !ata_drives[drive].present)
        return 0;
    return ata_drives[drive].sectors;
}

static uint32_t
read_le32(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static uint64_t
read_le64(const uint8_t *p)
{
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4) << 32);
}

int
mkrn_ata_read_mbr(uint8_t drive, mkrn_mbr_partition_t *parts)
{
    if (parts == NULL)
        return -1;
    mkrn_memset(parts, 0, sizeof(mkrn_mbr_partition_t) * M4K_MBR_MAX_PARTS);

    uint8_t sector[M4K_ATA_SECTOR_SIZE];
    if (mkrn_ata_read_sectors(drive, 0, 1, sector) != 0)
        return -1;

    uint16_t sig = (uint16_t)(sector[510] | (sector[511] << 8));
    if (sig != M4K_MBR_SIGNATURE)
        return 0;

    int valid = 0;
    for (int i = 0; i < M4K_MBR_MAX_PARTS; i++) {
        const uint8_t *e = sector + M4K_MBR_PART_OFFSET + i * M4K_MBR_PART_SIZE;
        uint8_t type = e[4];
        if (type == 0)
            continue;
        parts[i].status = e[0];
        parts[i].type = type;
        parts[i].lba_start = read_le32(e + 8);
        parts[i].lba_count = read_le32(e + 12);
        parts[i].valid = true;
        valid++;
    }
    return valid;
}

int
mkrn_ata_read_gpt(uint8_t drive, mkrn_partition_t *parts, int max_parts)
{
    if (parts == NULL || max_parts <= 0)
        return -1;
    mkrn_memset(parts, 0, sizeof(mkrn_partition_t) * (uint32_t)max_parts);

    uint8_t hdr[M4K_ATA_SECTOR_SIZE];
    if (mkrn_ata_read_sectors(drive, 1, 1, hdr) != 0)
        return -1;

    /* Signature must be "EFI PART" */
    if (hdr[0] != 'E' || hdr[1] != 'F' || hdr[2] != 'I' || hdr[3] != ' ' ||
        hdr[4] != 'P' || hdr[5] != 'A' || hdr[6] != 'R' || hdr[7] != 'T')
        return 0;

    uint64_t entry_lba = read_le64(hdr + 72);
    uint32_t num_entries = read_le32(hdr + 80);
    uint32_t entry_size = read_le32(hdr + 84);
    if (entry_size < 128 || entry_size > M4K_ATA_SECTOR_SIZE ||
        num_entries == 0)
        return 0;
    if (num_entries > 128)
        num_entries = 128;

    uint8_t sec[M4K_ATA_SECTOR_SIZE];
    uint64_t loaded_lba = 0xFFFFFFFFFFFFFFFFULL;
    uint32_t per_sec = M4K_ATA_SECTOR_SIZE / entry_size;
    int found = 0;

    for (uint32_t i = 0; i < num_entries && found < max_parts; i++) {
        uint64_t lba = entry_lba + (i / per_sec);
        uint32_t off = (i % per_sec) * entry_size;
        if (lba != loaded_lba) {
            if (mkrn_ata_read_sectors64(drive, lba, 1, sec) != 0)
                return found > 0 ? found : -1;
            loaded_lba = lba;
        }
        const uint8_t *e = sec + off;
        /* Empty entry has all-zero Type GUID (bytes 0..15) */
        bool empty = true;
        for (int b = 0; b < 16; b++) {
            if (e[b] != 0) {
                empty = false;
                break;
            }
        }
        if (empty)
            continue;

        uint64_t first_lba = read_le64(e + 32);
        uint64_t last_lba = read_le64(e + 40);
        if (last_lba < first_lba)
            continue;

        mkrn_partition_t *p = &parts[found];
        p->valid = true;
        p->scheme = M4K_PART_SCHEME_GPT;
        p->index = (uint8_t)(i + 1);
        p->type = M4K_MBR_TYPE_GPT_PROT;
        p->lba_start = first_lba;
        p->lba_count = last_lba - first_lba + 1;

        /* Decode UTF-16LE name (bytes 56..127 -> up to 36 ASCII chars) */
        int k = 0;
        for (int u = 0; u < 36; u++) {
            uint8_t lo = e[56 + u * 2];
            uint8_t hi = e[56 + u * 2 + 1];
            if (lo == 0 && hi == 0)
                break;
            p->name[k++] = (hi == 0 && lo >= 32 && lo < 127) ? (char)lo : '?';
        }
        p->name[k] = '\0';
        found++;
    }
    return found;
}

int
mkrn_ata_get_partitions(uint8_t drive, mkrn_partition_t *parts, int max_parts)
{
    if (parts == NULL || max_parts <= 0)
        return -1;
    mkrn_memset(parts, 0, sizeof(mkrn_partition_t) * (uint32_t)max_parts);

    mkrn_mbr_partition_t mbr[M4K_MBR_MAX_PARTS];
    int n = mkrn_ata_read_mbr(drive, mbr);
    if (n <= 0)
        return n;

    /* Detect Protective MBR -> parse real GPT table */
    for (int i = 0; i < M4K_MBR_MAX_PARTS; i++) {
        if (mbr[i].valid && mbr[i].type == M4K_MBR_TYPE_GPT_PROT) {
            int gn = mkrn_ata_read_gpt(drive, parts, max_parts);
            if (gn > 0)
                return gn;
        }
    }

    int out = 0;
    for (int i = 0; i < M4K_MBR_MAX_PARTS && out < max_parts; i++) {
        if (!mbr[i].valid)
            continue;
        parts[out].valid = true;
        parts[out].scheme = M4K_PART_SCHEME_MBR;
        parts[out].index = (uint8_t)(i + 1);
        parts[out].type = mbr[i].type;
        parts[out].lba_start = mbr[i].lba_start;
        parts[out].lba_count = mbr[i].lba_count;
        parts[out].name[0] = '\0';
        out++;
    }
    return out;
}

int
mkrn_ata_init(void)
{
    mkrn_memset(ata_drives, 0, sizeof(ata_drives));
    ata_channels[0].write_batches = 0;
    ata_channels[1].write_batches = 0;

    mkrn_console_write("[ATA] Probing primary + secondary IDE channels...\n");

    /* Polling driver: set nIEN (bit 1) on both channels. */
    outb(M4K_ATA_PRIMARY_CONTROL, 0x02);
    ata_delay_400ns_ch(0);
    if (inb(M4K_ATA_SECONDARY_DATA + REG_STATUS) != 0xFF) {
        outb(M4K_ATA_SECONDARY_CONTROL, 0x02);
        ata_delay_400ns_ch(1);
    }

    int detected = 0;
    for (uint8_t d = 0; d < M4K_ATA_MAX_DRIVES; d++) {
        if (ata_identify(d, &ata_drives[d]) == 0) {
            detected++;
            mkrn_console_write("[ATA] ");
            if (d == M4K_ATA_MASTER)
                mkrn_console_write("Master");
            else if (d == M4K_ATA_SLAVE)
                mkrn_console_write("Slave");
            else
                mkrn_console_write(ata_drives[d].name);
            mkrn_console_write(" drive detected: ");
            mkrn_console_write_dec((uint32_t)(ata_drives[d].sectors / 2048));
            mkrn_console_write("MB (");
            mkrn_console_write(ata_drives[d].lba48 ? "LBA48" : "LBA28");
            mkrn_console_write(")\n");
            if (ata_drives[d].model[0] != '\0') {
                mkrn_console_write("[ATA]   Model: ");
                mkrn_console_write(ata_drives[d].model);
                mkrn_console_write("\n");
            }
        }
    }

    if (detected == 0)
        mkrn_console_write("[ATA] No ATA drives detected.\n");

    /* Parse partition table (GPT or MBR) for primary master */
    ata_initialized = true;
    if (ata_drives[M4K_ATA_MASTER].present) {
        mkrn_partition_t parts[M4K_MAX_PARTITIONS];
        int n = mkrn_ata_get_partitions(M4K_ATA_MASTER, parts,
                                        M4K_MAX_PARTITIONS);
        if (n > 0) {
            mkrn_console_write(parts[0].scheme == M4K_PART_SCHEME_GPT
                               ? "[ATA] GPT: " : "[ATA] MBR: ");
            mkrn_console_write_dec((uint32_t)n);
            mkrn_console_write(" partition(s) found\n");
            for (int i = 0; i < n; i++) {
                mkrn_console_write("[ATA]   part");
                mkrn_console_write_dec((uint32_t)parts[i].index);
                mkrn_console_write(": type=0x");
                mkrn_console_write_hex(parts[i].type);
                mkrn_console_write(" lba=");
                mkrn_console_write_dec((uint32_t)parts[i].lba_start);
                mkrn_console_write(" size=");
                mkrn_console_write_dec((uint32_t)parts[i].lba_count);
                mkrn_console_write(" sectors\n");
            }
        }
    }
    return detected;
}
