/* M4KK1 4P1 · Shared on-device app catalog, 2026-12-30. */
#ifndef _M4KK1_SL_CATALOG_H_
#define _M4KK1_SL_CATALOG_H_
#include "senseless.h"

/** Enumerate a single shared directory. No application paths come from IPC. */
static int sl_scan(struct sl_app *apps, int phone) {
	struct dirent entry;
	int fd = musr_sc_open(SL_DIR, O_RDONLY);
	if (fd < 0)
		return 0;
	int count = 0, r = 0;
	while (count < SL_LIMIT && (r = musr_sc_getdents(fd, &entry, 1)) > 0) {
		if (sl_app_entry(&apps[count], entry.name, phone))
			count++;
	}
	musr_sc_close(fd);
	return r < 0 ? -1 : count;
}
#endif
