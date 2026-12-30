/*
 * M4KK1 4P1 - ahci.h
 * Description: PCI AHCI/SATA controller discovery interface (class 01:06).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>

#define M4K_AHCI_MAX_CONTROLLERS 4

typedef struct mkrn_ahci_ctrl {
    bool     present;
    uint8_t  bus;
    uint8_t  slot;
    uint8_t  func;
    uint16_t vendor_id;
    uint16_t device_id;
    uint32_t abar;      /* BAR5 MMIO base */
    uint8_t  irq_line;
    char     name[12];  /* "sata0".."sata3" */
} mkrn_ahci_ctrl_t;

int mkrn_ahci_init(void);
int mkrn_ahci_count(void);
const mkrn_ahci_ctrl_t *mkrn_ahci_get(int idx);
