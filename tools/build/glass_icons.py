"""M4KK1 glass application icons. Bake with Pillow, NumPy and Adwaita Sans."""
import argparse
import math
import os
import re
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = Path(__file__).resolve().parents[2]
FONT = os.getenv("M4K_ICON_FONT", "AdwaitaSans-Regular.ttf")
# Launch order, legacy bitmap slot, transmitted light and glass tint.
CATALOG = """
Turing turing 22eaff 1842dc
Terminal terminal 477584 0a1028
Write write 47cfff 1845d7
Demos demos ffb94d ec462a
Charts charts 60ed98 008681
Notes notes ffe579 f08b0e
Player media ff8394 dc064f
Files folder 72eaff 1471eb
Autonomous autonomous de9eff 6234d3
Calendar cal ff8371 dc264f
Papers papers 56c2ff 2660ca
Calculator calc 687895 1b2236
Cylinder cylinder b1dbe7 495d80
Stacks stacks 778dce 302263
PkgMgr pkgmgr f4c387 af5a1f
Saves saves 60efdd 008389
Mail mail 71e5ff 1364e3
Todo todo 9eea76 0b9a59
Preference gear d2e4f8 596682
Resources sysmon 327974 0e1a32
Disk disk b3cbe7 546482
Clock clock 485778 101426
Vioxide editor 71deed 2055ad
Diff code 7babff 5340dd
QEMU-Forked qemu ffad4b f03939
Init info 78caff 433bdc
Wiretrap net 6df5f2 1566c0
Bench bench 4ceea6 055260
M2ake window b38dff 4020aa
M2ovie movie f570bf 7635cf
M2edium paint ff9c5f d72b76
M2ontagem studio a68aff 4a199e
M2atte matte 44efdf 1464db
M2esh mesh 49ceff 214f96
M2otif motif ffa178 b43073
Albums albums 95e5ff 6058cd
Recorder recorder f86375 790c3b
Fonts fonts e3b5ff 5354cf
Package launchpad 8fc1e9 4b5e9e
"""
ITEMS = [line.split() for line in CATALOG.splitlines() if line]
S = 8
N = 40*S
Y, X = (np.indices((N,N), dtype=np.float32)+.5)/S
U, V = (X-20)/18.6, (Y-19.6)/18.6
DIST = (abs(U)**3.65 + abs(V)**3.65)**(1/3.65)
D = (1-DIST)*18.6
WHITE, NAVY = "ffffff", "122049"


def rgb(h):
    return np.array(list(bytes.fromhex(h)), dtype=np.float32)


def mix(a,b,f):
    return a+(b-a)*np.clip(f,0,1)[...,None]


def glass(top, bottom):
    """Satin enamel. One soft light source, a narrow lip and no hard flare."""
    a,b = rgb(top),rgb(bottom)
    tint = mix(a,b,.48+.46*V+.14*U)
    tint = mix(tint,rgb(WHITE),.085*np.exp(-((V+.74)**2+(U+.42)**2)))
    rim = np.clip(1-D/.48,0,1)
    tint = mix(tint,rgb(WHITE),rim*(.17-.14*V))
    rgba = np.dstack((tint, np.where(D>=0,255,0)))
    return Image.fromarray(np.clip(rgba,0,255).astype("uint8"))


class Glyph:
    def __init__(self, hi, lo):
        self.img = glass(hi,lo)
        self.lo = lo

    def layer(self, fn, color, alpha, depth):
        mask = Image.new("L",(N,N))
        fn(ImageDraw.Draw(mask))
        if depth:
            shadow = mask.filter(ImageFilter.GaussianBlur(.58*S))
            under = Image.new("RGBA",(N,N),"#061440")
            under.putalpha(shadow.point(lambda x: x*.20*alpha/255))
            self.img.alpha_composite(under,(0,round(.60*S)))
        colors = color.split()
        if len(colors)==1:
            face = Image.new("RGBA",(N,N),"#"+color)
        else:
            _,y,_,end = mask.getbbox()
            t = (Y*S-y)/max(1,end-y)
            face = Image.fromarray(mix(rgb(colors[0]),rgb(colors[1]),t).astype('uint8')).convert("RGBA")
        face.putalpha(mask.point(lambda x: x*alpha/255))
        self.img.alpha_composite(face)
        if depth:
            edge = Image.fromarray(np.maximum(0, np.asarray(mask,dtype=int)-
                np.roll(np.asarray(mask,dtype=int),4,axis=0)).astype('uint8'))
            self.img.paste("white",mask=edge.point(lambda x:x*.19))

    def shape(self, kind, box, color=WHITE, alpha=255, depth=True, radius=0, width=0):
        xy = tuple(round(i*S) for i in box)
        def draw(d):
            if kind=="rect":
                d.rounded_rectangle(xy, radius*S, fill=255)
            elif kind=="line":
                d.line(xy,255,round(width*S),joint="curve")
                for x,y in [xy[:2],xy[-2:]]:
                    k=width*S/2
                    d.ellipse((x-k,y-k,x+k,y+k),255)
            elif kind=="oval":
                d.ellipse(xy,fill=None if width else 255,outline=255,width=max(1,round(width*S)))
            else:
                d.polygon(xy,255)
        self.layer(draw,color,alpha,depth)

    def text(self,x,y,s,height,color=WHITE):
        f=ImageFont.truetype(FONT,round(height*S))
        f.set_variation_by_axes([14,740])
        self.layer(lambda d:d.text((x*S,y*S),s,255,font=f,anchor="mm"),color,255,False)

    def finish(self):
        # Keep a translucent perimeter for compositing on each wallpaper.
        out=Image.new("RGBA",(N,N),"#051338")
        mask=self.img.getchannel("A").filter(ImageFilter.GaussianBlur(S*.85))
        out.putalpha(mask.point(lambda x:x*.22))
        result=Image.new("RGBA",(N,N))
        result.alpha_composite(out,(0,S))
        result.alpha_composite(self.img)
        return result


def render(name, slot, hi, lo):
    g=Glyph(hi,lo)
    def r(x,y,w,h,radius=2,c=WHITE,a=255,z=True):
        g.shape("rect",(x,y,x+w,y+h),c,a,z,radius)
    def o(x,y,rad,c=WHITE,a=255,w=0,z=True):
        g.shape("oval",(x-rad,y-rad,x+rad,y+rad),c,a,z,width=w)
    def l(xy,w=2,c=WHITE,a=255,z=True):
        g.shape("line",xy,c,a,z,width=w)
    def p(xy,c=WHITE,a=255,z=True):
        g.shape("poly",xy,c,a,z)
    t=g.text
    frost="ffffff e0f3ff"
    gold="ffe784 ffb335"
    if name=="Turing":
        l([8,14,8,8,32,8,32,31,8,31,8,25,13,25],2.8)
        l([14,14,26,14,26,25,22,25],2.4,"bcfaff")
        o(16,20,4,gold)
    elif name=="Terminal":
        l([9,13,16,20,9,27],2.8,"8ffddd")
        l([20,27,30,27],2.4)
        for x in (9,13,17): o(x,8,.85,WHITE,165,0,False)
    elif name=="Write":
        r(10,7,20,26,2.5,frost)
        for y in (12,16): l([15,y,25,y],1.3,"83b4ec",255,False)
        for y in (10,14,18):r(8,y,4,1.6,.8,"194bb2",230,False)
        t(14,25,"W",15,"1740a6")
        l([29,20,29,29],1.8,"234aaa")
        for y in (20,29):l([26,y,32,y],1.5,"234aaa")
    elif name=="Demos":
        l([20,20,20,31],2.6);l([15,31,25,31],2)
        p([10,8,30,8,33,24,7,24],frost)
        o(23,16,5,"ff9755")
        p([23,10,23,16,29,16],"418af6")
        t(12,21,"D",12,"d9461a")
    elif name=="Charts":
        for x,h,c in [(8,14,"a0f6e2"),(17,21,WHITE),(26,10,gold)]:
            r(x,30-h,6,h,1.7,c)
            g.shape("oval",(x,28.7-h,x+6,31.3-h),WHITE,175,False)
        l([7,32,33,32],1,WHITE,140,False)
    elif name=="Notes":
        r(8,8,21,24,3,"fffefa fff3c6")
        r(13,6,11,4,2,"c88623")
        t(14,20,"N",12,"9e5411")
        l([21,26,31,11],3.8,"fc633a")
        p([18,30,19,25,23,28],NAVY)
        l([12,28,16,28],1.3,"ce8830")
    elif name=="Player":
        r(9,8,8,24,2.5,WHITE)
        r(19,8,13,12,6,"fff0ef")
        r(19,8,6,12,1,"fff0ef",255,False)
        p([21,23,29,27,21,31],"ffdf98")
    elif name=="Files":
        r(5,9,13,10,3,"83d9ff")
        r(5,12,30,19,3,"258ce4")
        r(7,13.5,26,11,2,"f4fdff")
        r(5,16,30,15,3.4,"8be6ff 48bcfb")
        l([9,19,18,19],1.3,WHITE,195,False)
    elif name=="Autonomous":
        p([5,23,13,7,19,7,25,22,19,22,16,14,11,23],"ffffff b3f9ff")
        p([15,17,21,17,24,25,29,16,35,16,27,32,21,32],"ffe2ef fda9da")
        p([15,17,21,17,23,22,19,22],"d8beff",230,False)
    elif name=="Calendar":
        r(6,7,28,26,4,WHITE)
        r(6,7,28,9,3,"c92441",255,False)
        r(6,13,28,3,0,"c92441",255,False)
        for x in (10,28):r(x,5,2,6,1,frost)
        t(20,11,"Jul",8);t(20,24,"27",16,NAVY)
    elif name=="Papers":
        r(14,6,15,17,2,frost)
        for y in (9,12):l([17,y,26,y],1,lo,160,False)
        for x,k,c in ((6,1,"fff4d1"),(34,-1,"ffdc91")):
            p([x,15,x+7*k,13,20,16,20,31,x+7*k,28,x,30],c)
        l([20,16,20,30],1,"ab6e32",170,False)
        p([26,14,29,14,29,23,27.5,21,26,23],"fc624d")
    elif name=="Calculator":
        r(7,7,26,6,2,"b4e5ef")
        for x,y in [(13,19),(27,19),(13,28),(27,28)]:
            r(x-6,y-3.8,12,7.6,2,"ffac45" if x==27 else WHITE,255 if x==27 else 55)
        for path in [[10.8,19,15.2,19],[13,16.8,13,21.2],[25,19,29,19],[11.3,26.3,14.7,29.7],[11.3,29.7,14.7,26.3],[25,26.8,29,26.8],[25,29.2,29,29.2]]:
            l(path,1.4,WHITE,255,False)
    elif name=="Cylinder":
        r(10,10,20,22,5,"ecf7ff aac5e1")
        g.shape("oval",(10,7,30,15),WHITE)
        o(18,11,2,NAVY);l([18,11,24,11],1.6,NAVY)
        r(16,26,8,2,1,"009682")
    elif name=="Stacks":
        for i,c in enumerate(["ff9075","78e4a4","62bfff"]):
            r(7,9+i*8,14+i*6,6,2.2,c)
            o(10,12+i*8,1,WHITE,220,0,False)
    elif name in ("PkgMgr","M2esh","Package"):
        for path,col in [([8,14,20,7,32,14,20,21],WHITE),([8,15,19.5,22,19.5,33,8,26],"ffdfa3" if name=="PkgMgr" else "9cfcff"),([21,22,32,15,32,26,21,33],"ed9d47" if name=="PkgMgr" else "66b1ff")]:
            if name=="M2esh":l(path+path[:2],1.45,col)
            else:p(path,col,235)
        if name=="PkgMgr":
            p([8,14,20,8,32,14,20,20],"88421e")
            p([8,14,5,9,16,4,20,8],"fff6db f8c578")
            p([20,8,32,14,35,10,24,4],"ffeebc e19c4a")
            r(10,20,6,5,.6)
            l([11,22,14,22],.85,"9d6630")
        if name=="Package":t(14,23,"+",10,lo)
        if name=="M2esh":
            for x,y in ((8,14),(20,7),(32,14),(20,21),(20,32)):o(x,y,1.8,WHITE)
    elif name=="Saves":
        o(21,20,11,WHITE,240,2.3)
        p([4,17,16,17,10,24],"baffee")
        l([21,13,21,21,26,24],2.3)
    elif name=="Mail":
        r(7,8,26,24,1,WHITE)
        r(10,11,20,18,.4,"7fcaff ff9593",255,False)
        o(25,16,3,"fff9ad")
        p([10,26,16,17,24,29,10,29],"608fd4 164283")
        p([17,29,25,20,30,26,30,29],"51cef4 2168ac")
        for x in range(10,33,4):
            for y in (8,32):o(x,y,1,lo,200,0,False)
        for x in (7,33):
            for y in range(12,31,4):o(x,y,1,lo,200,0,False)
    elif name=="Todo":
        for x,c in [(10,"ff6666"),(18,"ffda44"),(26,"47d5f7")]:r(x,26,5,7,1,c)
        r(7,7,26,22,5,frost)
        l([12,18,18,24,31,10],3.4,"079963")
        p([25,29,33,21,33,26,30,29],"b4dbcc")
    elif name=="Preference":
        for j in range(8):
            d=j*math.pi/4
            l([20,20,20+12*math.cos(d),20+12*math.sin(d)],5,"ebfaff",245,False)
        o(20,20,10.6,WHITE);o(20,20,7,"4a5a79")
        o(20,20,4,"bfd9ef")
    elif name=="Resources":
        for i in range(5):
            l([8,10+i*5,32,10+i*5],.65,WHITE,65,False)
            l([10+i*5,8,10+i*5,32],.65,WHITE,65,False)
        l([6,22,12,22,16,11,21,29,26,16,29,22,34,22],2.3,"70ffcb")
    elif name=="Disk":
        p([11,9,29,9,34,25,6,25],"faffff 8da9c8")
        r(6,23,28,8,3,"f6fcff 7c91ad")
        r(9,26,13,2,1,NAVY);o(29,27,1.6,"36ffc5")
        g.shape("oval",(14,12,26,20),"7797ba",185,False,width=1.2)
        o(20,16,1.4,"6485a9")
    elif name in ("Clock","Bench"):
        if name=="Clock":
            o(20,20,14,frost)
            for k in range(12):
                d=k*math.pi/6
                o(20+11.6*math.cos(d),20+11.6*math.sin(d),.76,NAVY,200,0,False)
            l([13,16,20,20,25,11],2.1,NAVY)
            l([20,20,27,26],1.1,"fb4731");o(20,20,1.5,"ff7017")
        else:
            for k in range(13):
                d=k*math.pi/9+math.pi*.83
                l([20+10*math.cos(d),23+10*math.sin(d),20+13*math.cos(d),23+13*math.sin(d)],1.9,WHITE if k<10 else "ffb450")
            l([20,23,27,14],2.3);o(20,23,3,frost)
    elif name=="Vioxide":
        r(7,7,22,26,2,frost)
        for y in (13,17,21,25):l([13,y,24,y],1.2,lo,160,False)
        l([16,27,30,10],3.6,gold)
        p([13,31,14,25,18,28],NAVY)
    elif name=="Diff":
        l([8,14,31,14,25,8],2.7)
        l([32,26,9,26,15,32],2.7,"97ffea")
        o(12,14,3,"b2d6ff");o(28,26,3,"43e9bd")
    elif name=="QEMU-Forked":
        o(18,18,10,WHITE,255,2.6)
        p([16,12,24,18,16,24],"ffe78f")
        l([25,25,31,31],3.6,WHITE)
    elif name=="Init":
        o(20,21,10.5,frost,235,3)
        r(16,6,8,9,2,"709afc",255,False)
        l([20,7,20,20],3.2,"e0faff")
    elif name=="Wiretrap":
        for i in (6,11,16):
            l([v for j in range(-10,11) for v in
               (20+math.sin(j*.085)*i,29-math.cos(j*.085)*i)],2.3,"c0fbff" if i==16 else WHITE)
        o(20,29,2.6,"9fffdd")
    elif name=="M2ake":
        for x,y,c in [(8,8,WHITE),(21,8,"ffc0f2"),(8,21,"a5f2ff"),(21,21,"ffe190")]:
            if x==21 and y==8:p([26,5,33,12,26,19,19,12],c)
            else:r(x,y,10,10,2,c,245)
    elif name=="M2ovie":
        r(6,10,28,20,4,"544073 1c1432")
        p([17,14,26,20,17,26],"ffc0e0")
        for i in range(6):
            for y in (12,27):r(8+i*4.3,y,2.6,1.4,.4,WHITE,205,False)
    elif name=="M2edium":
        p([13,23,27,6,33,10,18,27],"fffbd7 f7b764")
        l([14,20,20,25],3,frost)
        p([5,32,10,24,15,22,19,26,16,31],"8afffb")
    elif name=="Recorder":
        r(14,6,12,18,6,WHITE)
        l([10,18,10,22,13,27,20,29,27,27,30,22,30,18],2.2)
        l([20,29,20,33],2.6)
        o(20,12,2.6,"ff4159")
    elif name=="M2ontagem":
        for j,h in enumerate((5,12,21,10,25,16,7)):
            r(7+j*4,20-h/2,2.4,h,1.2,WHITE if j==3 else "7bffe7")
        l([6,35,34,35],1,"ab96ef")
    elif name=="M2atte":
        for x,y,c in [(15,23,"03f4ff"),(25,23,"ff90c8"),(20,15,"ffec68")]:
            o(x,y,8.6,c,204)
        p([20,17,24,23,16,23])
    elif name=="M2otif":
        l([9,28,11,19,15,13,21,10,31,9],2.6)
        l([9,28,9,9,31,9],1.1)
        for x,y in ((9,28),(9,9),(31,9)):r(x-2,y-2,4,4,.6)
        p([18,18,32,22,24,31],"ffdf83")
    elif name=="Albums":
        r(11,6,23,24,3,"ffe0b5",235)
        r(6,12,24,21,3)
        r(8,14,20,15,1,"75c3ff 95eaca")
        p([8,26,15,18,22,26,25,23,28,26,28,29,8,29],"35b591 11708c")
        o(23,18,2.5,gold)
    elif name=="Fonts":
        t(15,19,"A",22);t(27,22,"a",15,"ffdfa3")
        l([8,31,32,31],1.3,WHITE,180,False)
    else:
        raise ValueError(name)
    return g.finish()


def rows(art, n):
    img = art.resize((n,n),Image.Resampling.LANCZOS)
    for y in range(n):
        yield ["0x%02X%02X%02X%02Xu"%(a,r,g,b) if a else "0"
               for r,g,b,a in (img.getpixel((x,y)) for x in range(n))]


def bake(export=None):
    lib=ROOT/"usr/src/lib"
    source=(lib/"icons.c").read_text()
    atlas=["/* Generated by glass_icons.py, 2026. */","#ifndef _M4KK1_GLASS_H_",
           "#define _M4KK1_GLASS_H_", "static const struct musr_glass_icon {",
           "	char name[16];", "	uint32_t pixels[1600];","} musr_glass_icons[] = {"]
    if export:
        board=Image.new("RGB",(960,6*142),"#172337")
        pen=ImageDraw.Draw(board)
        font=ImageFont.truetype(FONT,16)
        export.mkdir(parents=True,exist_ok=True)
    for i,entry in enumerate(ITEMS):
        name,slot,hi,lo=entry
        art=render(*entry)
        if export:
            x,y=(i%7)*137+68,(i//7)*142+4
            tile=art.resize((108,108),Image.Resampling.LANCZOS)
            board.paste(tile,(x-54,y),tile)
            pen.text((x,y+117),name,font=font,fill="white",anchor="mm")
            for n in (32,40,320):
                dest=export/str(n)
                dest.mkdir(exist_ok=True)
                art.resize((n,n),Image.Resampling.LANCZOS).save(dest/(name+".png"))
        atlas.append('	{"'+name+'",{')
        atlas.extend("		"+",".join(row)+"," for row in rows(art,40))
        atlas.append("	}},")
        key="uint32_t icon_"+slot+"[ICON_SIZE * ICON_SIZE] = {"
        if key in source:
            start=source.index(key)+len(key)
            data=["    "+", ".join(row[j:j+8])+"," for row in rows(art,32)
                  for j in range(0,32,8)]
            source=source[:start]+"\n"+"\n".join(data)+source[source.index("\n};",start):]
    if export:
        board.save(export/"icons.png")
    atlas.extend(["};","#endif",""])
    (lib/"ui_glass.h").write_text("\n".join(atlas))
    source=re.sub(r'    /\* (?:2\. Week 2 Folder|8\. Week 2 Hard Drive).*?(?=\n    /\* 3\.|\n})',
                  "",source,flags=re.S)
    source=source.replace("Week 1 application icons by gen_prism_icons.py",
                          "Glass applications by glass_icons.py")
    (lib/"icons.c").write_text(source)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--export",type=Path)
    bake(parser.parse_args().export)
