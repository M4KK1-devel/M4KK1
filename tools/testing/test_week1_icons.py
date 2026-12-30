"""Check the Week 1 shell assets against the 32px and 40px rasters."""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/"tools/build"))
import week1_icons as icons
import glass_icons as current


def read_array(source, prefix):
    body = source.split(prefix, 1)[1].split("}", 1)[0]
    return [int(v.strip().rstrip("u"), 0) for v in body.split(",") if v.strip()]


def main():
    lib = ROOT/"usr/src/lib"
    legacy = (lib/"icons.c").read_text()
    symbols = (lib/"ui_symbols.h").read_text()
    week = (lib/"ui_week1.h").read_text()
    shell = (ROOT/"usr/src/sprach/sp_overlays.c").read_text()
    atlas = (lib/"ui_glass.h").read_text()
    names = [name for name, *_ in current.ITEMS]
    assert len(set(names)) == len(names) and names[-1] == "Package"
    assert names[:-1] == re.findall(r'lp_add_entry\("([^"]+)"', shell)
    assert set(icons.LABELS).issubset(names)
    slots = 0
    masks = set()
    for item in current.ITEMS:
        label, slot, *_ = item
        art = current.render(*item)
        for n in (32, 40):
            key = "icon_"+slot+"[ICON_SIZE * ICON_SIZE] = {"
            if n == 32:
                if key not in legacy:
                    continue
                data = read_array(legacy, key)
                slots += 1
            else:
                data = read_array(atlas, '{"'+label+'",{')
                masks.add(tuple(data))
            expected = [int(px.rstrip("u"), 0) for row in current.rows(art,n) for px in row]
            assert data == expected and len(data) == n*n, (label,n)
            assert any(0 < px >> 24 < 255 for px in data), (label,n)
    assert len(masks) == len(names)
    print(f"PASS: {len(names)-1} applications + package fallback, {slots} legacy slots")
    # The original Week 1 artwork remains available as a 40px reference.
    for label, name in icons.LABELS.items():
        assert 'lp_add_entry("'+label+'"' in shell, label
        art = icons.render(name)
        source = symbols if name in ("turing", "folder") else week
        key = "ui_"+name+"[1600] = {" if source is symbols else '{"'+label+'",{'
        data = read_array(source, key)
        assert data == [int(px[:-1], 16) for row in icons.pixels(art,40) for px in row], label
    print("PASS: Week 1 reference artwork")


if __name__ == "__main__":
    main()
