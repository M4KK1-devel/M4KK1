#!/usr/bin/env python3
"""
M4KK1 4P1 - tools/build/gen_apple_icons.py
Description: Generates OS X 10.9 Mavericks glossy 32x32 ARGB app icons
             (usr/src/lib/icons_apple_data.c) directly from _apple/sf_inline.js
             using 4x supersampled rendering (128x128 -> 32x32 LANCZOS).

Matches the exact visual recipe in _apple/m109.html (.ico glossy plates,
curved upper specular dome, subtle rim & bottom shadow, and crisp SF Symbols).

Run from repo root (in WSL/Linux with rsvg-convert, numpy, Pillow):
    python3 tools/build/gen_apple_icons.py
"""

import io
import os
import re
import subprocess
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SF_JS = os.path.join(REPO_ROOT, "_apple", "sf_inline.js")
OUT_C = os.path.join(REPO_ROOT, "usr", "src", "lib", "icons.c")
SIZE = 32
HI = 128  # 4x supersampling


def load_sf_dict(path):
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    pairs = re.findall(r'"([^"]+)": "(<svg.*?</svg>)"', text)
    return {k: v.replace('\\"', '"') for k, v in pairs}


def hex_rgb(h):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))


def luma(rgb):
    return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]


def render_sf_rgba(svg_str, box_px, color_rgb):
    hex_c = "#%02x%02x%02x" % color_rgb
    svg = svg_str.replace("currentColor", hex_c)
    proc = subprocess.run(
        ["rsvg-convert", "--keep-aspect-ratio", "-w", str(box_px), "-h", str(box_px)],
        input=svg.encode("utf-8"),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=True,
    )
    im = Image.open(io.BytesIO(proc.stdout)).convert("RGBA")
    bbox = im.getbbox()
    if bbox:
        im = im.crop(bbox)
    w, h = im.size
    if w > 0 and h > 0:
        scale = min(box_px / w, box_px / h)
        nw = max(1, int(round(w * scale)))
        nh = max(1, int(round(h * scale)))
        im = im.resize((nw, nh), Image.LANCZOS)
    return im


def make_squircle_mask(size, pad=6, power=4.6):
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    cx = (size - 1) * 0.5
    cy = (size - 1) * 0.5
    rad = (size * 0.5) - pad
    nx = np.abs(x - cx) / rad
    ny = np.abs(y - cy) / rad
    d = (nx ** power + ny ** power) ** (1.0 / power)
    # Anti-aliased coverage over 1.2 hi-res pixels
    cov = np.clip((1.0 - d) * rad * 0.9 + 0.5, 0.0, 1.0)
    return cov, d


def make_mavericks_plate(c1_hex, c2_hex, glyph_im=None, ink_override=None,
                         cal_band=False, m4kk1_logo=False, txt_badge=None):
    c1 = np.array(hex_rgb(c1_hex), dtype=np.float32)
    c2 = np.array(hex_rgb(c2_hex), dtype=np.float32)
    cov, d = make_squircle_mask(HI, pad=7, power=4.5)

    # Soft drop shadow underneath plate (shifted down 4 hi-res px)
    shadow_alpha = np.zeros((HI, HI), dtype=np.float32)
    shadow_alpha[4:, :] = cov[:-4, :] * 0.42
    shadow_img = Image.fromarray((shadow_alpha * 255).astype(np.uint8), "L")
    shadow_img = shadow_img.filter(ImageFilter.GaussianBlur(radius=3.5))
    sh_a = np.asarray(shadow_img, dtype=np.float32) / 255.0

    # Vertical gradient inside plate
    t = np.clip((np.arange(HI, dtype=np.float32) - 7.0) / (HI - 14.0), 0.0, 1.0)[:, None]
    rgb = c1[None, None, :] * (1.0 - t[:, :, None]) + c2[None, None, :] * t[:, :, None]

    # Calendar red header band + crisp white lower sheet
    if cal_band:
        y_idx = np.arange(HI)[:, None]
        is_body = y_idx >= int(HI * 0.36)
        bt = np.clip((y_idx - HI * 0.36) / (HI * 0.60), 0.0, 1.0)
        body_rgb = (252.0 * (1.0 - bt) + 216.0 * bt)[:, :, None] * np.ones((1, HI, 3), dtype=np.float32)
        rgb = np.where(is_body[:, :, None], body_rgb, rgb)
        # Subtle divider line under red header
        sep_y = int(HI * 0.36)
        rgb[sep_y:sep_y + 2, :, :] *= 0.72

    # Curved upper-half glass specular dome (exact _apple/m109.html .ico::before)
    yy, xx = np.mgrid[0:HI, 0:HI].astype(np.float32)
    nx = (xx - HI * 0.5) / (HI * 0.52)
    dome_y = HI * 0.50 - 11.0 * (nx * nx)
    in_dome = np.clip((dome_y - yy) * 0.35 + 0.5, 0.0, 1.0)
    dome_t = np.clip((yy - 8.0) / (HI * 0.44), 0.0, 1.0)
    gloss = in_dome * (0.58 * (1.0 - dome_t) ** 1.35 + 0.05)
    rgb = rgb * (1.0 - gloss[:, :, None]) + 255.0 * gloss[:, :, None]

    # Bottom depth shade (.ico::after)
    bot_t = np.clip((yy - HI * 0.66) / (HI * 0.30), 0.0, 1.0)
    rgb = rgb * (1.0 - 0.22 * bot_t[:, :, None])

    # Crisp 1px top inner specular rim + 1px dark outer hairline border
    border = np.clip((d - 0.945) * 32.0, 0.0, 1.0) * cov
    top_rim = np.clip((0.96 - d) * 40.0, 0.0, 1.0) * np.clip((d - 0.90) * 40.0, 0.0, 1.0) * (yy < HI * 0.52)
    rgb = rgb * (1.0 - top_rim[:, :, None] * 0.45) + 255.0 * (top_rim[:, :, None] * 0.45)
    rgb = rgb * (1.0 - border[:, :, None] * 0.42)

    plate = np.zeros((HI, HI, 4), dtype=np.uint8)
    plate[:, :, :3] = np.clip(rgb, 0, 255).astype(np.uint8)
    plate[:, :, 3] = np.clip(cov * 255.0, 0, 255).astype(np.uint8)

    # Composite plate over drop shadow
    base = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
    sh_rgba = np.zeros((HI, HI, 4), dtype=np.uint8)
    sh_rgba[:, :, 3] = np.clip(sh_a * 255.0, 0, 255).astype(np.uint8)
    base = Image.alpha_composite(base, Image.fromarray(sh_rgba, "RGBA"))
    base = Image.alpha_composite(base, Image.fromarray(plate, "RGBA"))

    # Optional M4KK1 |V| geometric emblem (1 : 0.8 : 1)
    if m4kk1_logo:
        ov = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
        dr = ImageDraw.Draw(ov)
        # Drop shadow first
        for dy, col_bar, col_v in [(3, (0, 0, 0, 110), (0, 0, 0, 110)),
                                   (0, (248, 250, 254, 255), (104, 212, 255, 255))]:
            # bar_w=18, v_w=14 (ratio 0.8), gap=7 -> total = 18+7+14+7+18 = 64
            x0 = (HI - 64) // 2
            y0 = 32 + dy
            dr.rounded_rectangle([x0, y0, x0 + 18, y0 + 62], radius=4, fill=col_bar)
            dr.rounded_rectangle([x0 + 46, y0, x0 + 64, y0 + 62], radius=4, fill=col_bar)
            dr.polygon([(x0 + 24, y0 + 1), (x0 + 40, y0 + 1), (x0 + 32, y0 + 54)], fill=col_v)
        base = Image.alpha_composite(base, ov)

    # Optional Calendar "17" badge
    if cal_band:
        ov = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
        dr = ImageDraw.Draw(ov)
        # Draw crisp "17" in dark slate on white body
        c_ink = (42, 46, 54, 255)
        # "1"
        dr.rounded_rectangle([38, 58, 48, 102], radius=2, fill=c_ink)
        dr.polygon([(38, 58), (48, 58), (32, 68), (32, 74), (38, 70)], fill=c_ink)
        # "7"
        dr.rounded_rectangle([58, 58, 92, 67], radius=2, fill=c_ink)
        dr.polygon([(83, 66), (92, 66), (72, 102), (62, 102)], fill=c_ink)
        base = Image.alpha_composite(base, ov)

    # Optional SF Symbol centered with drop shadow
    if glyph_im is not None:
        light_plate = (luma(hex_rgb(c1_hex)) + luma(hex_rgb(c2_hex))) * 0.5 > 160.0
        sh_col = (255, 255, 255, 165) if light_plate else (0, 0, 0, 125)
        # Create shadow silhouette
        ga = glyph_im.split()[3]
        sh_layer = Image.new("RGBA", glyph_im.size, sh_col[:3] + (0,))
        sh_a_scaled = ga.point(lambda p: (p * sh_col[3]) // 255)
        sh_layer.putalpha(sh_a_scaled)
        gx = (HI - glyph_im.width) // 2
        gy = (HI - glyph_im.height) // 2
        ov = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
        ov.paste(sh_layer, (gx, gy + 3), sh_layer)
        ov.paste(glyph_im, (gx, gy), glyph_im)
        base = Image.alpha_composite(base, ov)

    # Optional crisp letter badge (e.g. "A" for App Store / Packages, "T" for Turing)
    if txt_badge:
        ov = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
        dr = ImageDraw.Draw(ov)
        if txt_badge == "W":
            # Crisp white document lines + blue W accent
            for ry in [42, 56, 70, 84]:
                dr.rounded_rectangle([32, ry, 96, ry + 7], radius=3, fill=(255, 255, 255, 235))
        elif txt_badge == "C":
            # Crisp 2x2 calculator buttons
            dr.rounded_rectangle([30, 28, 98, 46], radius=5, fill=(255, 255, 255, 235))
            cols_c = [(255, 255, 255, 225), (255, 255, 255, 225),
                      (255, 255, 255, 225), (255, 210, 120, 255)]
            coords = [(30, 54), (66, 54), (30, 78), (66, 78)]
            for (bx, by), cc in zip(coords, cols_c):
                dr.rounded_rectangle([bx, by, bx + 30, by + 18], radius=4, fill=cc)
        base = Image.alpha_composite(base, ov)

    return base.resize((SIZE, SIZE), Image.LANCZOS)


def make_folder_icon():
    """Authentic OS X 10.9 Mavericks glossy Aqua blue folder (no square plate)."""
    img = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
    # Back tab shape
    back = Image.new("L", (HI, HI), 0)
    dr = ImageDraw.Draw(back)
    dr.rounded_rectangle([10, 24, 58, 52], radius=8, fill=255)
    dr.rounded_rectangle([10, 34, 118, 108], radius=12, fill=255)

    # Drop shadow
    sh = back.filter(ImageFilter.GaussianBlur(radius=4))
    sh_rgba = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
    sh_rgba.putalpha(sh.point(lambda p: int(p * 0.42)))
    img.paste(sh_rgba, (0, 4), sh_rgba)

    # Back panel gradient (#76bce8 -> #2d74bc)
    yy = np.arange(HI, dtype=np.float32)[:, None]
    t = np.clip((yy - 24.0) / 84.0, 0.0, 1.0)
    brgb = np.zeros((HI, HI, 4), dtype=np.uint8)
    c1 = np.array([132, 198, 242], dtype=np.float32)
    c2 = np.array([44, 112, 184], dtype=np.float32)
    brgb[:, :, :3] = np.clip(c1 * (1 - t[:, :, None]) + c2 * t[:, :, None], 0, 255).astype(np.uint8)
    brgb[:, :, 3] = np.asarray(back)
    img = Image.alpha_composite(img, Image.fromarray(brgb, "RGBA"))

    # Front flap (#a8dffb -> #3d88d6) with bright top lip
    front = Image.new("L", (HI, HI), 0)
    drf = ImageDraw.Draw(front)
    drf.rounded_rectangle([8, 42, 120, 110], radius=12, fill=255)
    tf = np.clip((yy - 42.0) / 68.0, 0.0, 1.0)
    f1 = np.array([178, 224, 252], dtype=np.float32)
    f2 = np.array([56, 132, 212], dtype=np.float32)
    frgb = f1 * (1 - tf[:, :, None]) + f2 * tf[:, :, None]
    # Glossy upper sheen
    sheen = np.clip((72.0 - yy) / 30.0, 0.0, 1.0) * 0.36
    frgb = frgb * (1 - sheen[:, :, None]) + 255.0 * sheen[:, :, None]
    # Bright 2px specular lip at top of front flap
    frgb[43:46, 14:114, :] = np.minimum(255.0, frgb[43:46, 14:114, :] * 0.5 + 128.0)
    fa = np.asarray(front)
    # Subtle outline
    f_arr = np.zeros((HI, HI, 4), dtype=np.uint8)
    f_arr[:, :, :3] = np.clip(frgb, 0, 255).astype(np.uint8)
    f_arr[:, :, 3] = fa
    img = Image.alpha_composite(img, Image.fromarray(f_arr, "RGBA"))

    return img.resize((SIZE, SIZE), Image.LANCZOS)


def make_document_icon(sf_svg=None, accent_rgb=(61, 132, 214), text_lines=True, code_style=False):
    """Realistic OS X 10.9 Mavericks glossy paper document with dog-ear corner."""
    img = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
    page = Image.new("L", (HI, HI), 0)
    dr = ImageDraw.Draw(page)
    # Page polygon with cut top-right corner
    poly = [(24, 12), (82, 12), (104, 34), (104, 114), (24, 114)]
    dr.polygon(poly, fill=255)

    # Drop shadow
    sh = page.filter(ImageFilter.GaussianBlur(radius=4))
    sh_rgba = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
    sh_rgba.putalpha(sh.point(lambda p: int(p * 0.42)))
    img.paste(sh_rgba, (0, 4), sh_rgba)

    # Subtle paper gradient (#ffffff -> #e2e6ec)
    yy = np.arange(HI, dtype=np.float32)[:, None]
    t = np.clip((yy - 12.0) / 102.0, 0.0, 1.0)
    prgb = np.zeros((HI, HI, 4), dtype=np.uint8)
    c1 = np.array([253, 254, 255], dtype=np.float32)
    c2 = np.array([220, 225, 232], dtype=np.float32)
    prgb[:, :, :3] = np.clip(c1 * (1 - t[:, :, None]) + c2 * t[:, :, None], 0, 255).astype(np.uint8)
    prgb[:, :, 3] = np.asarray(page)
    img = Image.alpha_composite(img, Image.fromarray(prgb, "RGBA"))

    ov = Image.new("RGBA", (HI, HI), (0, 0, 0, 0))
    dro = ImageDraw.Draw(ov)
    # Crisp page outline
    dro.line(poly + [poly[0]], fill=(140, 148, 160, 220), width=3)
    # Dog-ear fold triangle
    dro.polygon([(82, 12), (104, 34), (82, 34)], fill=(210, 216, 224, 255), outline=(145, 152, 162, 220))

    if code_style:
        # Green/blue syntax lines + < > accent
        dro.rounded_rectangle([36, 44, 72, 51], radius=3, fill=(46, 174, 88, 255))
        dro.rounded_rectangle([44, 58, 88, 65], radius=3, fill=(58, 130, 214, 255))
        dro.rounded_rectangle([44, 72, 78, 79], radius=3, fill=(130, 142, 156, 255))
        dro.rounded_rectangle([36, 86, 86, 93], radius=3, fill=(224, 120, 48, 255))
    elif text_lines:
        dro.rounded_rectangle([36, 42, 74, 49], radius=3, fill=accent_rgb + (230,))
        for ry, rw in [(56, 56), (70, 50), (84, 56), (98, 38)]:
            dro.rounded_rectangle([36, ry, 36 + rw, ry + 6], radius=3, fill=(166, 174, 184, 255))

    img = Image.alpha_composite(img, ov)
    if sf_svg is not None:
        g = render_sf_rgba(sf_svg, 44, accent_rgb)
        img.paste(g, ((HI - g.width) // 2, 46), g)
    return img.resize((SIZE, SIZE), Image.LANCZOS)


def img_to_argb(im):
    px = im.load()
    out = []
    for y in range(SIZE):
        for x in range(SIZE):
            r, g, b, a = px[x, y]
            out.append((a << 24) | (r << 16) | (g << 8) | b)
    return out


def main():
    sf = load_sf_dict(SF_JS)

    def sf_plate(c1, c2, sf_key, ink=None, box=68):
        if ink is None:
            light = (luma(hex_rgb(c1)) + luma(hex_rgb(c2))) * 0.5 > 188.0
            ink_rgb = (54, 64, 76) if light else (255, 255, 255)
        else:
            ink_rgb = hex_rgb(ink)
        g = render_sf_rgba(sf[sf_key], box, ink_rgb) if sf_key else None
        return make_mavericks_plate(c1, c2, glyph_im=g)

    # All 32 icons exported by usr/src/lib/icons.h
    icons = [
        ("icon_folder",     make_folder_icon()),
        ("icon_file",       make_document_icon(accent_rgb=(130, 140, 152), text_lines=True)),
        ("icon_text",       make_document_icon(accent_rgb=(47, 118, 207), text_lines=True)),
        ("icon_code",       make_document_icon(code_style=True)),
        ("icon_terminal",   sf_plate("#4e5258", "#15171a", "apple.terminal", box=66)),
        ("icon_gear",       sf_plate("#d2d8df", "#6d757f", "gearshape.fill", ink="#3a424c", box=72)),
        ("icon_launchpad",  sf_plate("#b7c2ce", "#495563", "square.grid.2x2.fill", box=64)),
        ("icon_window",     sf_plate("#8fc8f2", "#1e6bb0", "rectangle.on.rectangle", box=66)),
        ("icon_error",      sf_plate("#ff8a80", "#c62828", "xmark", box=62)),
        ("icon_cal",        make_mavericks_plate("#fa7a70", "#ad1717", cal_band=True)),
        ("icon_calc",       make_mavericks_plate("#ffc46b", "#dc6210", txt_badge="C")),
        ("icon_disk",       sf_plate("#e8eef4", "#96a4b2", "externaldrive.fill", ink="#4a5562", box=66)),
        ("icon_media",      sf_plate("#ffa6ba", "#dc2652", "music.note", box=66)),
        ("icon_sysmon",     sf_plate("#8ce2cc", "#16846c", "timer", box=68)),
        ("icon_clock",      sf_plate("#a6d4f8", "#2764a8", "clock", box=70)),
        ("icon_info",       sf_plate("#8fd6f2", "#17629f", "desktopcomputer", box=66)),
        ("icon_list",       sf_plate("#c7cfd8", "#58626e", "slider.horizontal.3", box=64)),
        ("icon_editor",     sf_plate("#aedcf2", "#286ca8", "square.and.pencil", box=66)),
        ("icon_net",        sf_plate("#8fd6f2", "#15629f", "globe.americas.fill", box=68)),
        ("icon_m4kk1",      make_mavericks_plate("#1e445c", "#0a1c2a", m4kk1_logo=True)),
        ("icon_turing",     sf_plate("#7fd2f2", "#1a64a8", "globe.americas.fill", box=68)),
        ("icon_papers",     sf_plate("#ffbf94", "#df5329", "book.pages", box=66)),
        ("icon_autonomous", sf_plate("#b8d0e8", "#3a6ea8", "command", box=64)),
        ("icon_cylinder",   sf_plate("#a9e8c8", "#258856", "internaldrive.fill", box=64)),
        ("icon_stacks",     sf_plate("#b8c8e2", "#3a568a", "rectangle.stack", box=66)),
        ("icon_write",      sf_plate("#8ec6f2", "#2668b4", "rectangle.and.pencil.and.ellipsis", box=66)),
        ("icon_demos",      sf_plate("#ffd28a", "#e47224", "display", box=66)),
        ("icon_charts",     sf_plate("#94e4a4", "#1d8c3a", "slider.horizontal.3", box=64)),
        ("icon_notes",      sf_plate("#ffe89c", "#dfa400", "square.and.pencil", ink="#5a4208", box=64)),
        ("icon_pkgmgr",     sf_plate("#8fc8f2", "#1567a8", "app.dashed", box=66)),
        ("icon_mail",       sf_plate("#a6d4f8", "#2a6cb2", "envelope.fill", box=66)),
        ("icon_todo",       sf_plate("#9ae8ae", "#1c8c38", "checkmark", box=62)),
    ]

    with open(OUT_C, "w", newline="\n", encoding="utf-8") as f:
        f.write(
            "/*\n"
            " * M4KK1 4P1 - usr/src/lib/icons.c  [GENERATED - do not edit by hand]\n"
            " * Description: 32x32 ARGB OS X 10.9 Mavericks glossy icons rasterized\n"
            " *              from _apple/sf_inline.js via tools/build/gen_apple_icons.py.\n"
            " *\n"
            " * Alpha convention: true 8-bit alpha in 0xAARRGGBB (0x00=transparent,\n"
            " * 0xFF=opaque) for smooth anti-aliased blending over any wallpaper.\n"
            " *\n"
            " * Copyright (c) 2026 Yaku Makki\n"
            " * SPDX-License-Identifier: 4P1-Custom\n"
            " */\n"
            "#include \"m4sh.h\"\n"
            "#include \"icons.h\"\n\n"
        )
        for name, im in icons:
            px = img_to_argb(im)
            f.write("uint32_t %s[ICON_SIZE * ICON_SIZE] = {\n" % name)
            for y in range(SIZE):
                row = ", ".join("0x%08Xu" % p for p in px[y * SIZE:(y + 1) * SIZE])
                f.write("    %s%s\n" % (row, "," if y < SIZE - 1 else ""))
            f.write("};\n\n")
        f.write("void icons_init(void)\n{\n    /* Pre-baked Mavericks ARGB icons; nothing to initialize. */\n}\n")

    print("generated %s (%d Mavericks 32x32 ARGB icons)" % (OUT_C, len(icons)))

    if len(sys.argv) > 1 and sys.argv[1] == "--preview":
        out_png = sys.argv[2]
        cols = 8
        rows = (len(icons) + cols - 1) // cols
        cell = 80
        # Mavericks ocean teal backdrop so we can inspect alpha blending & gloss!
        sheet = Image.new("RGBA", (cols * cell, rows * cell), (16, 66, 88, 255))
        for idx, (_, im) in enumerate(icons):
            big = im.resize((64, 64), Image.NEAREST)
            cx = (idx % cols) * cell + (cell - 64) // 2
            cy = (idx // cols) * cell + (cell - 64) // 2
            sheet.paste(big, (cx, cy), big)
        sheet.save(out_png)
        print("preview saved:", out_png)


if __name__ == "__main__":
    main()
