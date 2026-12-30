/* Desktop host regression, 2026-12-29. Run in a temporary directory. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>

#define musr_strlen strlen
#define musr_strcmp strcmp
#define musr_sc_getpid getpid
#define musr_sc_close close
#define musr_sc_open(path, flags) open(path, flags, 0600)
#define musr_sc_unlink unlink
static int fault, writes, damaged;
static int musr_sc_read(int f, char *p, int n) {
	int r = read(f, p, n > 137 ? 137 : n);
	if (fault == 2 && writes > 0 && r > 0 && n <= 512 && !damaged) { p[0] ^= 1; damaged = 1; }
	return r;
}
static int musr_sc_write(int f, const char *p, int n) {
	if (fault == 1 && writes > 2) return -1;
	writes++;
	return write(f, p, n > 37 ? 37 : n);
}
static int musr_sc_rename(const char *from, const char *to) {
	if (fault == 3 && !strncmp(from, ".m4k-", 5)) return -1;
	if (access(to, F_OK) == 0) return -1;
	return rename(from, to);
}
#include "../../usr/src/lib/ui_copy.h"
#define M4K_UI_MONO
#define M4K_UI_HEADING
#include "../../usr/src/lib/ui_text.h"

static void test_copy(void) {
	char dir[] = "/tmp/m4k-copy-XXXXXX";
	assert(mkdtemp(dir) && !chdir(dir));
	int fd = open("source", O_CREAT|O_WRONLY, 0600);
	unsigned char data[9131];
	for (unsigned i = 0; i < sizeof(data); i++) data[i] = i * 17;
	assert(write(fd, data, sizeof(data)) == sizeof(data));
	close(fd);
	fd = open("target", O_CREAT|O_WRONLY, 0600);
	assert(write(fd, "old", 3) == 3);
	close(fd);
	assert(musr_copy_verified("source", "target", 0) < 0);
	assert(musr_copy_verified("source", "source", 1) < 0);
	for (fault = 1; fault <= 3; fault++) {
		writes = 0;
		assert(musr_copy_verified("source", "target", 1) < 0);
		fd = open("target", O_RDONLY);
		char old[4];
		assert(read(fd, old, sizeof(old)) == 3 && !memcmp(old, "old", 3));
		close(fd);
	}
	fault = 0;
	assert(musr_copy_verified("source", "target", 1) == sizeof(data));
	assert(musr_copy_equal("source", "target", sizeof(data)));
	assert(!unlink("target") && !unlink("source"));
	assert(!chdir("/") && !rmdir(dir));
}

static void test_text(void) {
	uint32_t pixels[18*16];
	assert(musr_ui_measure("A\xe6\x96\x87Z") == musr_ui_measure("AZ") + 12);
	assert(musr_ui_measure("WWW") > 2 * musr_ui_measure("iii"));
	assert(musr_ui_measure("Files") > 20 && musr_ui_measure("Files") < 40);
	assert(musr_ui_glyph(0x6587) && !musr_ui_glyph(0x10ffff));
	assert(musr_ui_measure("\xf0\x9f\x8c\x80") == 12);
	assert(musr_ui_measure("\xe6\x96") == musr_ui_measure("??"));
	uint32_t dots[18*16] = {0};
	memset(pixels, 0, sizeof(pixels));
	int limit = musr_ui_measure("...");
	musr_ui_label(pixels,18,18,16,0,4,"WWWW",limit,0xffffff,0);
	musr_ui_label(dots,18,18,16,0,4,"...",limit,0xffffff,0);
	assert(!memcmp(pixels,dots,sizeof(pixels)));
	int intermediate = 0;
	for (int i=0; i<18*16; ++i) {
		if (i%18 >= limit) assert(!pixels[i]);
		if (pixels[i] && pixels[i] != 0xffffff) intermediate++;
	}
	assert(intermediate);
	assert(musr_ui_size("Desktop",2) > musr_ui_size("Desktop",1));
	assert(sizeof(ui_mono[0]) == 8*16/2);
	for (int y = -10; y < 20; y++)
		for (int x = -16; x < 20; x++) {
			memset(pixels, 0, sizeof(pixels));
			musr_ui_text(pixels, 18, 15, 16, x, y, "A\xe6\x96\x87Z!", 3, 0xffffff, 1);
			for (int i = 0; i < 16; i++)
				for (int j = 15; j < 18; j++) assert(!pixels[18*i+j]);
		}
}
int main(void) {
	test_copy();
	test_text();
	puts("PASS: checked transfers, rollback, UTF-8, clipping and stride");
	return 0;
}
