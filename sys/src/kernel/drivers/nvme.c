/*
 * M4KK1 4P1 - nvme.c
 * Description: PCI NVMe controller probe (class 0x01 / subclass 0x08).
 *              Clean no-op when no NVMe controller is present.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "nvme.h"
#include "pci.h"
#include <console.h>
#include <string.h>

static mkrn_nvme_ctrl_t nvme_ctrls[M4K_NVME_MAX_CONTROLLERS];
static int nvme_ctrl_count = 0;

int
mkrn_nvme_init(void)
{
    mkrn_memset(nvme_ctrls, 0, sizeof(nvme_ctrls));
    nvme_ctrl_count = 0;

    int total = mkrn_pci_get_device_count();
    if (total <= 0) {
        mkrn_pci_scan_bus();
        total = mkrn_pci_get_device_count();
    }

    for (int i = 0; i < total && nvme_ctrl_count < M4K_NVME_MAX_CONTROLLERS; i++) {
        const mkrn_pci_device_t *pdev = mkrn_pci_get_device(i);
        if (!pdev)
            continue;
        if (pdev->class_code != M4K_PCI_CLASS_STORAGE || pdev->subclass != 0x08)
            continue;

        mkrn_nvme_ctrl_t *c = &nvme_ctrls[nvme_ctrl_count];
        c->present = true;
        c->bus = pdev->bus;
        c->slot = pdev->slot;
        c->func = pdev->func;
        c->vendor_id = pdev->vendor_id;
        c->device_id = pdev->device_id;
        c->bar0 = pdev->bar[0] & ~0x0Fu;
        c->irq_line = pdev->irq_line;
        c->name[0] = 'n'; c->name[1] = 'v'; c->name[2] = 'm';
        c->name[3] = 'e'; c->name[4] = (char)('0' + nvme_ctrl_count);
        c->name[5] = '\0';

        mkrn_console_write("[NVMe] Controller ");
        mkrn_console_write(c->name);
        mkrn_console_write(" detected vid=0x");
        mkrn_console_write_hex(c->vendor_id);
        mkrn_console_write(" did=0x");
        mkrn_console_write_hex(c->device_id);
        mkrn_console_write(" bar0=0x");
        mkrn_console_write_hex(c->bar0);
        mkrn_console_write("\n");
        nvme_ctrl_count++;
    }
    return nvme_ctrl_count;
}

int
mkrn_nvme_count(void)
{
    return nvme_ctrl_count;
}

const mkrn_nvme_ctrl_t *
mkrn_nvme_get(int idx)
{
    if (idx < 0 || idx >= nvme_ctrl_count)
        return NULL;
    return &nvme_ctrls[idx];
}
