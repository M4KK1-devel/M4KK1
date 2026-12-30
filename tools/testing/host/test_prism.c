/* M4KK1 4P1 shared/embedded rendering equivalence, 2026-12-30.
 * The host maps the shared structure to local memory and reads the
 * actual packed masks emitted by the embedded build of this test. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#define M4K_HOST_TEST
#include "usr/src/lib/ui_apple.h"
#include "usr/src/lib/ui_symbols.h"
#include "usr/src/lib/ui_prism.h"
#define M4K_UI_HEADING
#include "usr/src/lib/ui_cache.h"
static struct musr_ui_cache glyphs;
#undef MUSR_UI_CACHE
#define MUSR_UI_CACHE (&glyphs)
#include "usr/src/lib/ui_text.h"
int main(void) {
#ifdef M4K_UI_SHARED
	assert(fread(&glyphs, sizeof(glyphs), 1, stdin) == 1);
#else
	__builtin_memcpy(glyphs.body,ui_body,sizeof ui_body);
	__builtin_memcpy(glyphs.strong,ui_strong,sizeof ui_strong);
	__builtin_memcpy(glyphs.heading,ui_heading,sizeof ui_heading);
	__builtin_memcpy(glyphs.wide,ui_wide,sizeof ui_wide);
	FILE *f = fopen("masks.bin","wb");
	assert(fwrite(&glyphs,sizeof(glyphs),1,f)==1);fclose(f);
#endif
	int widths[] = {800,1024,1280}, heights[] = {600,768,800};
	for(int j=0;j<3;j++) {
		int w=widths[j],h=heights[j];
		uint32_t *p=calloc(w*h,4);
		assert(p);
		for(int mode=0;mode<2;mode++){
			musr_prism(p,w,h,mode);
			for (int i=0;i<3;i++) musr_ui_label(p,w,w,h,20,30+i*24,"M4KK1 Desktop 窗口管理 Hello, world.",380,0xffffff,i);
			for (int i=-40;i<40;i++) {
				ua_stroke_round(p,w,h,i,i,40,22,9,0x222222);
				ua_fill_round_grad(p,w,h,w-i,h-i,45,40,12,0x202020,0x404040,0x0,20);
				musr_ui_icon(p,w,h,i,h-i,ui_folder);
			}
			musr_ui_icon(p,w,h,40,140,ui_turing);
			musr_ui_icon(p,w,h,100,140,ui_drive);
			assert(fwrite(p,4,w*h,stdout) == (size_t)(w*h));
		}
		free(p);
	}
}
