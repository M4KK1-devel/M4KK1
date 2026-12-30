/* M4KK1 4P1 bounded screen damage, 2026-12 */
#ifndef _M4KK1_DAMAGE_H_
#define _M4KK1_DAMAGE_H_
#include "mkrn_rect.h"

#define MKRN_DAMAGE_LIMIT 64
struct mkrn_damage {
	unsigned count;
	struct mkrn_rect rects[MKRN_DAMAGE_LIMIT];
};

static inline uint32_t mkrn_damage_area(struct mkrn_rect r) {
	return (uint32_t)(r.right - r.left) * (uint32_t)(r.bottom - r.top);
}

/** Clip half-open screen rectangles. Bound both overdraw and storage.
 * Restart after each merge since the expanded box may absorb earlier boxes. */
static inline void mkrn_damage_add(struct mkrn_damage *set, struct mkrn_rect r,
				  int width, int height) {
	struct mkrn_rect screen = {0, 0, width, height};
	mkrn_rect_intersect(&r, &screen);
	if (r.left >= r.right || r.top >= r.bottom)
		return;
	for (unsigned i = 0; i < set->count;) {
		struct mkrn_rect a = set->rects[i], box = a;
		mkrn_rect_union(&box, &r);
		if (mkrn_damage_area(box) <= mkrn_damage_area(a) + mkrn_damage_area(r)) {
			r = box;
			set->rects[i] = set->rects[--set->count];
			i = 0;
		} else {
			i++;
		}
	}
	if (set->count == MKRN_DAMAGE_LIMIT) {
		while (set->count)
			mkrn_rect_union(&r, &set->rects[--set->count]);
	}
	set->rects[set->count++] = r;
}
#endif
