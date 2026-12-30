/*
 * M4KK1 4P1 - ata.h
 * Description: ATA/IDE PIO driver interface (primary + secondary
 *              channels, LBA48/LBA28, ATAPI skip, MBR + GPT).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>

/* ATA sector size in bytes */
#define M4K_ATA_SECTOR_SIZE     512

/* Drive indices (primary master/slave, secondary master/slave) */
#define M4K_ATA_MASTER          0
#define M4K_ATA_SLAVE           1
#define M4K_ATA_SEC_MASTER      2
#define M4K_ATA_SEC_SLAVE       3
#define M4K_ATA_MAX_DRIVES      4

/* Primary channel I/O ports (legacy ISA) */
#define M4K_ATA_PRIMARY_DATA        0x1F0
#define M4K_ATA_PRIMARY_ERROR       0x1F1
#define M4K_ATA_PRIMARY_FEATURES    0x1F1
#define M4K_ATA_PRIMARY_SECCOUNT    0x1F2
#define M4K_ATA_PRIMARY_LBA_LO      0x1F3
#define M4K_ATA_PRIMARY_LBA_MID     0x1F4
#define M4K_ATA_PRIMARY_LBA_HI      0x1F5
#define M4K_ATA_PRIMARY_DRIVE_HEAD  0x1F6
#define M4K_ATA_PRIMARY_STATUS      0x1F7
#define M4K_ATA_PRIMARY_COMMAND     0x1F7
#define M4K_ATA_PRIMARY_ALTSTATUS   0x3F6
#define M4K_ATA_PRIMARY_CONTROL     0x3F6

/* Secondary channel I/O ports (legacy ISA) */
#define M4K_ATA_SECONDARY_DATA      0x170
#define M4K_ATA_SECONDARY_CONTROL   0x376

/* Status register bits */
#define M4K_ATA_SR_ERR      0x01
#define M4K_ATA_SR_IDX      0x02
#define M4K_ATA_SR_CORR     0x04
#define M4K_ATA_SR_DRQ      0x08
#define M4K_ATA_SR_SRV      0x10
#define M4K_ATA_SR_DF       0x20
#define M4K_ATA_SR_RDY      0x40
#define M4K_ATA_SR_BSY      0x80

/* ATA commands */
#define M4K_ATA_CMD_READ_PIO        0x20
#define M4K_ATA_CMD_READ_PIO_EXT    0x24
#define M4K_ATA_CMD_WRITE_PIO       0x30
#define M4K_ATA_CMD_WRITE_PIO_EXT   0x34
#define M4K_ATA_CMD_FLUSH_CACHE     0xE7
#define M4K_ATA_CMD_FLUSH_CACHE_EXT 0xEA
#define M4K_ATA_CMD_IDENTIFY        0xEC

/* MBR / GPT constants */
#define M4K_MBR_SIGNATURE       0xAA55
#define M4K_MBR_PART_OFFSET     446
#define M4K_MBR_PART_SIZE       16
#define M4K_MBR_MAX_PARTS       4
#define M4K_MBR_TYPE_GPT_PROT   0xEE
#define M4K_GPT_MAX_PARTS       16
#define M4K_MAX_PARTITIONS      16

#define M4K_PART_SCHEME_MBR     1
#define M4K_PART_SCHEME_GPT     2

typedef struct mkrn_ata_drive {
    bool     present;
    bool     lba28;
    bool     lba48;
    bool     is_atapi;
    uint8_t  index;
    uint8_t  channel;       /* 0 = primary, 1 = secondary */
    uint8_t  slave;         /* 0 = master, 1 = slave */
    uint64_t sectors;
    char     name[8];       /* "hda", "hdb", "hdc", "hdd" */
    char     model[41];
    char     serial[21];
    uint64_t reads;
    uint64_t writes;
    uint64_t errors;
    uint64_t bytes_read;
    uint64_t bytes_written;
} mkrn_ata_drive_t;

typedef struct mkrn_mbr_partition {
    uint8_t  status;
    uint8_t  type;
    uint32_t lba_start;
    uint32_t lba_count;
    bool     valid;
} mkrn_mbr_partition_t;

typedef struct mkrn_partition {
    bool     valid;
    uint8_t  scheme;        /* M4K_PART_SCHEME_MBR or GPT */
    uint8_t  index;         /* 1-based partition number */
    uint8_t  type;          /* MBR type byte (0xEE for GPT) */
    uint64_t lba_start;
    uint64_t lba_count;
    char     name[37];      /* GPT UTF-16LE label -> ASCII */
} mkrn_partition_t;

int mkrn_ata_init(void);
int mkrn_ata_wait_bsy(uint32_t timeout);
int mkrn_ata_wait_drq(uint32_t timeout);

int mkrn_ata_read_sectors(uint8_t drive, uint32_t lba,
                          uint32_t count, void *buf);
int mkrn_ata_write_sectors(uint8_t drive, uint32_t lba,
                           uint32_t count, const void *buf);

int mkrn_ata_read_sectors64(uint8_t drive, uint64_t lba,
                            uint32_t count, void *buf);
int mkrn_ata_write_sectors64(uint8_t drive, uint64_t lba,
                             uint32_t count, const void *buf);

const mkrn_ata_drive_t *mkrn_ata_get_drive(uint8_t drive);
uint64_t mkrn_ata_get_sectors(uint8_t drive);
int mkrn_ata_flush(void);
int mkrn_ata_flush_drive(uint8_t drive);

int mkrn_ata_read_mbr(uint8_t drive, mkrn_mbr_partition_t *parts);
int mkrn_ata_read_gpt(uint8_t drive, mkrn_partition_t *parts, int max_parts);
int mkrn_ata_get_partitions(uint8_t drive, mkrn_partition_t *parts, int max_parts);
