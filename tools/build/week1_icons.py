"""Week 1 / 7773B2C2. Native 40-unit icon artwork, rendered at 8x."""
from PIL import Image, ImageDraw, ImageFilter, ImageColor, ImageFont
from pathlib import Path
import argparse
import os

S = 8
SIZE = (40*S,)*2
WHITE = "#ffffff"
INK = "#162741"
STEEL = "#54688b"


class Art:
    def __init__(self):
        self.img = Image.new("RGBA", SIZE)

    def paint(self, kind, coords, color, radius=0, horizontal=False):
        mask = Image.new("L", SIZE)
        d = ImageDraw.Draw(mask)
        xy = tuple(round(x*S) for x in coords)
        if kind == "rect":
            d.rounded_rectangle(xy, radius*S, 255)
        else:
            getattr(d, kind)(xy, fill=255)
        colors = color.split()
        if len(colors) == 1:
            self.img.paste(color, mask=mask)
            return
        stops = list(map(ImageColor.getrgb, colors))
        axis = xy[0 if horizontal else 1::2]
        ramp = Image.new("RGB", (1, SIZE[1]))
        for i in range(SIZE[1]):
            t = min(1, max(0, (i-min(axis))/(max(axis)-min(axis))))*(len(stops)-1)
            k = min(int(t), len(stops)-2)
            ramp.putpixel((0,i), tuple(round(a+(b-a)*(t-k))
                                        for a,b in zip(stops[k],stops[k+1])))
        if horizontal:
            ramp = ramp.transpose(Image.Transpose.TRANSPOSE)
        self.img.paste(ramp.resize(SIZE), mask=mask)

    def rect(self, box, r, c, horiz=False):
        self.paint("rect", box, c, r, horiz)

    def oval(self, box, c):
        self.paint("ellipse", box, c)

    def poly(self, points, c):
        self.paint("polygon", points, c)

    def line(self, points, c, w=1):
        ImageDraw.Draw(self.img).line(tuple(round(x*S) for x in points),
                                      fill=c, width=round(w*S), joint="curve")

    def text(self, x, y, label, height, color):
        face = ImageFont.truetype(str(FONT), round(height*S))
        face.set_variation_by_axes([14, 760])
        ImageDraw.Draw(self.img).text((x*S,y*S), label, font=face,
                                     fill=color, anchor="mm")

    def finish(self):
        alpha = self.img.getchannel("A").filter(ImageFilter.GaussianBlur(S))
        shade = Image.new("RGBA", SIZE, "#071636")
        shade.putalpha(alpha.point(lambda a: a//2))
        result = Image.new("RGBA", SIZE)
        result.alpha_composite(shade, (0,S))
        result.alpha_composite(self.img)
        return result


def render(name):
    a = Art()
    r, p, l, o, t = a.rect, a.poly, a.line, a.oval, a.text
    silver = "#6b7f9e #fafdff #9babca #536485 #c9d6eb"
    if name == "terminal":
        r((2,2,38,38),7,"#fcffff #7283a6 #344361")
        r((3,3,37,36),6,"#8b9bb2 #142032")
        r((4,4,36,35),5,"#283e54 #091322 #142b37")
        l((8,10,16,16,8,22),"#99ffdf",2.8)
        r((20,20,30,22),.7,"#caffed")
        l((8,5,32,5),"#698599",.6)
    elif name == "folder":
        r((2,5,20,16),3,"#80dcff #1d65c7")
        r((2,8,38,34),4,"#458fe5 #174897")
        r((4,10,36,23),2,"#d6efff #a5cbec")
        r((4,12,36,21),2,WHITE)
        r((1,13,39,36),4,"#aaeaff #0757b3")
        r((1.7,14,38.3,35),3.6,"#7de4ff #39b6fc #1c7fe6")
        l((5,14,35,14),"#d6ffff",.8)
    elif name == "turing":
        # Square labyrinth, open left edge and central point.
        for w,c in [(6,"#124484"),(4.8,"#359cff"),(2,"#99f8ff")]:
            l((5,12,5,5,35,5,35,35,5,35,5,28,12,28,12,30,27,30,27,11,12,11,12,15),c,w)
        o((14,16,23,25),"#d66711 #a2430b")
        o((14.5,16,22.5,24),"#fff4a5 #ff9324 #fa5123")
    elif name == "papers":
        r((2,2,38,38),8,"#8fd5ff #3573cc #203f87")
        p((16,6,29,6,33,10,33,27,16,27),"#fffaf5 #c7d1df")
        p((29,6,29,11,33,10),"#879aba")
        for y in (9,11,13):
            l((19,y,27,y),STEEL,.8)
        for y,c in [(3,"#192e59"),(2,"#fabb63"),(1,"#a5846b"),(0,"#fff8d9 #fffbef #dbb98f")]:
            for x,d in [(5,1),(35,-1)]:
                p((x,16+y,x+8*d,14+y,20,17+y,20,31+y,x+8*d,28+y,x,30+y),c)
        l((20,17,20,31),"#93613e")
    elif name == "autonomous":
        p((2,21,12,2,21,2,29,24,20,24,16,12,10,23),"#1053ad")
        p((1,20,11,2,18,2,26,22,19,22,15,10,8,20),"#a0ffff #17c5ed #3272e6")
        p((11,16,20,16,25,28,31,16,39,16,29,38,21,38),"#6825a2")
        p((10,16,17,16,24,29,30,16,36,16,27,36,20,36),"#ffc5fc #cb77ff #6c49ea")
        l((11,16,17,16,24,29),"#ffe9ff",.8)
    elif name == "cylinder":
        o((7,27,33,37),"#b3cde4 #536684")
        r((7,8,33,32),0,silver,True)
        o((7,2,33,13),"#f9ffff #9fb0c6")
        o((9,3,31,12),"#91a1b7 #ecf5ff")
        o((13,5,20,9),INK)
        r((18,6,26,8),.6,INK)
        o((18,26,22,30),"#065156 #7fffd7")
    elif name == "media":
        r((5,3,17,37),2,"#ffac9e #fb3669 #a1206f")
        r((19,3,36,17),7,"#ffe2ae #ff8159 #ed2d57")
        r((19,3,25,17),1,"#ffe2ae #ff8159 #ed2d57")
        l((20,4,29,4,33,5),"#fff5df",.7)
        l((6,6,6,33),"#ffdfd4",.9)
    elif name == "stacks":
        for i,c in enumerate(("#ffd991 #ed4939","#eaff84 #36b267","#94ecff #2774ef")):
            y = 4+11*i
            r((2,y,20+i*9,y+10),3,INK)
            r((2,y,20+i*9,y+8.7),3,c)
            l((5,y+1,17+i*9,y+1),WHITE,.6)
    elif name in ("write","notes"):
        r((7,4,34,37),2,"#a4bad6 #496591")
        r((6,3,33,35),2,"#fffefa #e4efff")
        for y in (11,15,19,23,27):
            l((11,y,28,y),"#adc5df",.7)
        if name=="write":
            for y in (7,11,15,19,23):
                r((4,y,9,y+2),.7,STEEL)
            t(12,28,"W",18,"#165dc0")
            t(31,19,"I",18,INK)
            for y in (12,26):
                l((27,y,35,y),INK,2)
        else:
            r((12,1,28,6),2,silver)
            t(9,20,"N",16,"#cd5625")
            p((19,29,21,23,33,5,38,8,25,27),"#ff9d23 #ffd771")
            l((24,26,36,8),"#ac5214",1.4)
            l((19,29,22,31,25,29,29,31),INK,.9)
    elif name == "demos":
        o((13,33,29,38),silver)
        r((19,16,23,36),.5,silver,True)
        p((7,3,32,3,39,23,1,23),"#ffc492 #b84014")
        p((8,5,31,5,36,20,4,20),"#fffcef #ffdeb1")
        for y in (9,12,15):
            l((10,y,17,y),STEEL,1.2)
        o((20,7,31,18),"#ffaf4d #e45232")
        p((25,7,25,13,31,13,30,9),"#28aaff")
        t(8,26,"D",17,"#ff852b")
    elif name=="charts":
        for x,y,c in [(10,3,"#086a68 #89f9ae #20bb85 #066363"),(22,16,"#157ca1 #71eef4 #22b2cc #134c91")]:
            for k in range(32,y,-5):
                r((x,k-4,x+16,k+3),1,c,True)
                o((x,k-6,x+16,k-1),"#e5ffff #63c4bd")
                o((x,k-5,x+16,k),"#a8e3da #32939d")
            o((x,k-6,x+16,k-1),"#ecffff #71e2d3")
        t(8,20,"C",18,"#f8ffef")
    elif name=="pkgmgr":
        p((3,13,16,8,36,10,24,16),"#562e21")
        p((3,13,24,16,24,37,3,33),"#ffe2ab #d0904e")
        p((24,16,36,10,36,30,24,37),"#b97137 #864521")
        p((3,13,1,7,13,2,16,8),"#fff2dc #d59354")
        p((24,16,36,10,30,3,16,8),"#ffdda4 #bd7338")
        l((14,15,14,35),"#af6830")
        r((6,21,13,30),.4,"#fff6e5")
        for y in (23,24.5,27,28):
            l((7,y,12,y),INK,.7)
    elif name=="cal":
        r((3,5,37,37),6,"#fffefb #98a4bc")
        r((3,4,37,35),5,"#ffffff #e2e7ed #ffffff")
        r((3,4,37,16),4,"#ff8673 #e3293f")
        r((3,11,37,16),0,"#f5484c #d91933")
        for x in (8,29):
            r((x,1,x+3,9),1.5,silver,True)
        t(20,10,"Jul",9,WHITE)
        t(20,25,"27",18,INK)
    elif name=="mail":
        r((3,4,37,36),0,"#fff9de")
        for i in range(4,37,3):
            for j in (3,37):
                o((i-1,j-2,i+1,j),"#00000000")
                o((j-1,i-1,j+1,i+1),"#00000000")
        r((6,7,34,33),0,"#3970d6 #ffb688 #f3625a")
        o((24,10,30,16),"#fff5ac")
        p((6,28,16,14,28,33,6,33),"#689cd9 #11366b")
        p((15,33,27,20,34,27,34,33),"#2f6c93 #0f2456")
    elif name=="todo":
        for x,c in [(6,"#f75d4c"),(16,"#ffbe38"),(26,"#43bc97")]:
            r((x,27,x+8,37),1,c)
        r((3,4,37,32),5,"#fff #90a8ab")
        r((3,3,37,30),5,"#fff #e6f4f3")
        l((10,16,17,23,34,6),"#136c64",5)
        l((10,15,17,22,34,5),"#26d388",4)
        p((27,30,37,21,36,27,33,30),"#859db7")
    else:
        raise ValueError(name)
    return a.finish()

LABELS = dict(Terminal="terminal", Files="folder", Turing="turing", Papers="papers",
              Autonomous="autonomous", Cylinder="cylinder", Player="media", Stacks="stacks",
              Write="write", Demos="demos", Charts="charts", Notes="notes", PkgMgr="pkgmgr",
              Calendar="cal", Mail="mail", Todo="todo")
FONT = Path(os.environ.get("M4K_ICON_FONT", "AdwaitaSans-Regular.ttf"))


def pixels(image, n):
    img = image.resize((n,n), Image.Resampling.LANCZOS)
    for y in range(n):
        yield ["0x%02X%02X%02X%02Xu" % (a,r,g,b) if a else "0x00000000u"
               for r,g,b,a in (img.getpixel((x,y)) for x in range(n))]


def generate(lib):
    """Keep legacy 32px surfaces and the 40px shell in sync."""
    source = lib/"icons.c"
    text = source.read_text()
    header = ["/* Week 1. Generated by gen_prism_icons.py. */",
              "#ifndef _M4KK1_WEEK1_H_", "#define _M4KK1_WEEK1_H_",
              "static const struct musr_week_icon {",
              "\tchar name[16];", "\tuint32_t pixels[1600];", "} musr_week_icons[] = {"]
    for label,name in LABELS.items():
        art = render(name)
        rows = ["    "+", ".join(row[i:i+8])+"," for row in pixels(art,32)
                for i in range(0,32,8)]
        key = "uint32_t icon_"+name+"[ICON_SIZE * ICON_SIZE] = {"
        start = text.index(key)+len(key)
        text = text[:start]+"\n"+"\n".join(rows)+text[text.index("\n};",start):]
        if name not in ("folder","turing"):
            header.append('\t{"'+label+'",{')
            header.extend("\t\t"+",".join(row)+"," for row in pixels(art,40))
            header.append("\t}},")
    header.extend(["};","#endif",""])
    (lib/"ui_week1.h").write_text("\n".join(header))
    text = text.replace(" * Description: 32x32 ARGB OS X 10.9 Mavericks glossy icons rasterized",
                        " * Week 1 application icons by gen_prism_icons.py. Remaining artwork")
    source.write_text(text)

def export(directory):
    """Export transparent artwork plus a labelled proof, without changing the OS."""
    board = Image.new("RGB", (720, 676), "#19273e")
    pen = ImageDraw.Draw(board)
    captions = ImageFont.truetype(str(FONT), 17)
    for index, (label, name) in enumerate(LABELS.items()):
        art = render(name)
        for n in (32, 40, 320):
            dest = directory / str(n)
            dest.mkdir(parents=True, exist_ok=True)
            art.resize((n,n), Image.Resampling.LANCZOS).save(dest / (label+".png"))
        x, y = index % 4 * 180 + 90, index // 4 * 169 + 13
        icon = art.resize((120,120), Image.Resampling.LANCZOS)
        board.paste(icon, (x-60,y), icon)
        pen.text((x,y+133), label, font=captions, fill="white", anchor="mm")
    board.save(directory / "icons.png")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="Directory for preview and PNG exports")
    export(parser.parse_args().output)
