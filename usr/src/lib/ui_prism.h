/* M4KK1 4P1 desktop. Shaded folds in normalized coordinates, 2026-12-30.
 * All interpolation runs on integers, once per wallpaper or theme change. */
#ifndef _M4KK1_UI_PRISM_H_
#define _M4KK1_UI_PRISM_H_

struct musr_fold {
	int y[4];
	int depth;
	uint32_t light[3][3], dark[3][3];
};

/* Each cubic edge has three horizontal lighting samples at the rim,
 * midtone and base. The far edges cross beyond the sides of the screen. */
static const struct musr_fold musr_folds[] = {
	{{0,0,0,0}, 820,
	 {{0x8dcafa,0xb8ccff,0xe5dcff},{0xdaf4ff,0xffeff0,0xffc5aa},{0x8fb6f4,0xf4a8ce,0xff7a91}},
	 {{0x091736,0x11102d,0x2e1c54},{0x143c70,0x493d92,0xac487a},{0x273e7f,0xa05bb5,0xe95e89}}},
	{{746,100,923,-205}, 475,
	 {{0xa7eaff,0xfff4ff,0xfffbec},{0x70c4ff,0xe6bff4,0xff958d},{0x606aed,0x8c6ada,0xdd4b82}},
	 {{0x2775bb,0xd0a1ff,0xffc1b9},{0x204180,0x9351b3,0xc23769},{0x10255b,0x3c2572,0x51104b}}},
	{{540,910,54,272}, 420,
	 {{0xe5fcff,0xeeedff,0xffd9ec},{0x8bd9ff,0xbaabff,0xfd8aa6},{0x4474de,0x734be4,0xb33195}},
	 {{0x70f2ff,0xa69afa,0xf38fc7},{0x2779bc,0x613fbd,0xb03597},{0x142760,0x2a1361,0x561866}}},
	{{265,984,906,235}, 430,
	 {{0xebffff,0xe3fcff,0xffe6fd},{0x38cdfd,0x73a6ff,0xbf80f8},{0x2450ce,0x3044d4,0x6e34c4}},
	 {{0xb3fff6,0x6acfff,0xe9bdff},{0x0bb2d5,0x196adb,0x913ad6},{0x033a78,0x152479,0x401072}}},
	{{367,1041,617,546}, 425,
	 {{0xb0ffff,0xb3eaff,0xc6aaff},{0x22bfe8,0x487cff,0x7150ed},{0x15499c,0x142593,0x352182}},
	 {{0x30e8ee,0x5cbbff,0xaf87ff},{0x006391,0x184ec3,0x5525ac},{0x051335,0x0a1045,0x180f43}}},
	{{987,360,1149,684}, 390,
	 {{0x89fff5,0x8be8ff,0xb496ff},{0x09b4df,0x2867eb,0x6f47df},{0x153f98,0x1a3182,0x282279}},
	 {{0x38d5eb,0x398fff,0x8052ed},{0x0e4983,0x162ea1,0x32247e},{0x031833,0x070e38,0x0a0a26}}},
	{{865,444,1055,928}, 347,
	 {{0xaafff5,0x55d4fd,0x9e87ff},{0x01a0ce,0x2464de,0x5538bd},{0x17529c,0x193680,0x241659}},
	 {{0x1ebfd0,0x449bff,0x7c45ec},{0x0e4065,0x102774,0x221369},{0x041121,0x050a25,0x0f0a2c}}}
};

static inline int musr_fold_mix(int a, int b, int t) {
	return a + ((b-a)*t >> 12);
}

/** Paint successive, anti-aliased Bezier edges by column. */
static void musr_prism(uint32_t *pixels, int w, int h, int dark) {
	if (!pixels || w <= 0 || h <= 0) return;
	int scale = 1048576 / h;
	for (int x = 0; x < w; x++) {
		int t = x*4096/w, u = (t & 2047) >> 3;
		int index = t >> 11;
		/* Keep each boundary pixel for edge mixing. Everything below
		 * the following fold is opaque and can be skipped. */
		int sy_at[sizeof(musr_folds)/sizeof(musr_folds[0]) + 1];
		int n = (int)(sizeof(musr_folds)/sizeof(musr_folds[0]));
		sy_at[n] = h*256;
		for (int f = 0; f < n; f++) {
			const struct musr_fold *fold = musr_folds + f;
			const int *q = fold->y;
			int a = musr_fold_mix(q[0]*256, q[1]*256, t);
			int b = musr_fold_mix(q[1]*256, q[2]*256, t);
			int c = musr_fold_mix(q[2]*256, q[3]*256, t);
			int top = musr_fold_mix(musr_fold_mix(a,b,t), musr_fold_mix(b,c,t), t);
			sy_at[f] = (top*h) >> 10;
		}
		for (int f = 0; f < n; f++) {
			const struct musr_fold *fold = musr_folds + f;
			int sy = sy_at[f], stop = (sy_at[f+1] >> 8) + 1;
			if (stop > h) stop = h;
			int y0 = sy < 0 ? 0 : sy >> 8;
			const uint32_t (*colors)[3] = dark ? fold->dark : fold->light;
			uint32_t col[3];
			for (int k=0; k<3; k++)
				col[k] = ua_lerp(colors[k][index], colors[k][index+1], u);
			int step = scale * 256 / fold->depth;
			int offset = ((y0*256 - sy + 128)*step)>>8;
			for (int y = y0; y < stop; y++, offset += step) {
				int z = offset < 0 ? 0 : offset >> 10;
				uint32_t color = z < 74 ? ua_lerp(col[0], col[1], z*255/74) :
					z < 256 ? ua_lerp(col[1], col[2], (z-74)*255/182) : col[2];
				uint32_t *p = pixels + y*w + x;
				if (y == y0 && sy > 0) color = ua_blend(*p, color, 255-(sy&255));
				*p = color;
			}
		}
	}
}
#endif
