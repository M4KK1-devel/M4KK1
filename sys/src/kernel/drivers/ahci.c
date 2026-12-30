/*
 * M4KK1 4P1 - ahci.c
 * Description: PCI AHCI/SATA controller probe (class 0x01 / subclass 0x06).
 *              Clean no-op when no AHCI controller is present.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "ahci.h"
#include "pci.h"
#include <console.h>
#include <string.h>

static mkrn_ahci_ctrl_t ahci_ctrls[M4K_AHCI_MAX_CONTROLLERS];
static int ahci_ctrl_count = 0;

int
mkrn_ahci_init(void)
{
    mkrn_memset(ahci_ctrls, 0, sizeof(ahci_ctrls));
    ahci_ctrl_count = 0;

    int total = mkrn_pci_get_device_count();
    if (total <= 0) {
        mkrn_pci_scan_bus();
        total = mkrn_pci_get_device_count();
    }

    for (int i = 0; i < total && ahci_ctrl_count < M4K_AHCI_MAX_CONTROLLERS; i++) {
        const mkrn_pci_device_t *pdev = mkrn_pci_get_device(i);
        if (!pdev)
            continue;
        if (pdev->class_code != M4K_PCI_CLASS_STORAGE || pdev->subclass != 0x06)
            continue;

        mkrn_ahci_ctrl_t *c = &ahci_ctrls[ahci_ctrl_count];
        c->present = true;
        c->bus = pdev->bus;
        c->slot = pdev->slot;
        c->func = pdev->func;
        c->vendor_id = pdev->vendor_id;
        c->device_id = pdev->device_id;
        c->abar = pdev->bar[5] & ~0x0Fu;
        c->irq_line = pdev->irq_line;
        c->name[0] = 's'; c->name[1] = 'a'; c->name[2] = 't';
        c->name[3] = 'a'; c->name[4] = (char)('0' + ahci_ctrl_count);
        c->name[5] = '\0';

        mkrn_console_write("[AHCI] Controller ");
        mkrn_console_write(c->name);
        mkrn_console_write(" detected vid=0x");
        mkrn_console_write_hex(c->vendor_id);
        mkrn_console_write(" did=0x");
        mkrn_console_write_hex(c->device_id);
        mkrn_console_write(" abar=0x");
        mkrn_console_write_hex(c->abar);
        mkrn_console_write("\n");
        ahci_ctrl_count++;
    }
    return ahci_ctrl_count;
}

int
mkrn_ahci_count(void)
{
    return ahci_ctrl_count;
}

const mkrn_ahci_ctrl_t *
mkrn_ahci_get(int idx)
{
    if (idx < 0 || idx >= ahci_ctrl_count)
        return NULL;
    return &ahci_ctrls[idx];
}
