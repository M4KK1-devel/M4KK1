/* 4P1 Copland shared glyph cache, 2026. */
#ifndef _M4KK1_UI_CACHE_H_
#define _M4KK1_UI_CACHE_H_
#include "../../../sys/src/include/m4k_layout.h"

struct musr_ui_cache {
	uint8_t body[95][128];
	uint8_t strong[95][128];
	uint8_t heading[95][264];
	uint8_t wide[1024][72];
};
typedef char musr_ui_cache_fits[
	sizeof(struct musr_ui_cache) <= M4K_LAYOUT_GLYPHS_END - M4K_LAYOUT_GLYPHS ? 1 : -1];
#define MUSR_UI_CACHE ((struct musr_ui_cache *)M4K_LAYOUT_GLYPHS)
#endif
