#!/usr/bin/env python3
"""Generates src/dc_pad_art.h: the Dreamcast controller drawn on the
Controller Instructions page in place of the PS2 ctrl_ps2 SLP (56262), plus
one gold outline per control in the style of the original ps2_btn SLP (56263).

Run with any Python that has Pillow:  python3 tools/gen_dc_pad_art.py
Pixels are ARGB4444, blended over the RGB565 framebuffer at runtime."""
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

S = 4               # supersampling
W, H = 256, 168     # design space
OUT_W, OUT_H = 208, 136
GOLD = (255, 214, 64)

# Control order of DC_PAD_* in dc_kcet_hal.c.
CONTROLS = ["R", "A", "B", "X", "Y", "L", "STICK", "DPAD", "START"]


def blank():
    return Image.new("L", (W * S, H * S), 0)


def sc(v):
    return [int(round(a * S)) for a in v]


def ell(m, cx, cy, rx, ry):
    ImageDraw.Draw(m).ellipse(sc((cx - rx, cy - ry, cx + rx, cy + ry)), fill=255)
    return m


def rrect(m, x0, y0, x1, y1, r):
    ImageDraw.Draw(m).rounded_rectangle(sc((x0, y0, x1, y1)), radius=r * S, fill=255)
    return m


def poly(m, pts):
    ImageDraw.Draw(m).polygon([(x * S, y * S) for x, y in pts], fill=255)
    return m


def body_mask():
    m = blank()
    rrect(m, 34, 18, 222, 104, 34)
    ell(m, 60, 108, 36, 50)
    ell(m, 196, 108, 36, 50)
    poly(m, [(40, 70), (216, 70), (196, 140), (160, 112), (96, 112), (60, 140)])
    return m.filter(ImageFilter.GaussianBlur(S * 1.2)).point(lambda v: 255 if v > 128 else 0)


def trig_mask(side):
    cx = 64 if side < 0 else 192
    return rrect(blank(), cx - 34, 8, cx + 34, 40, 14)


def shade(mask, base, light=1.18, dark=0.72, blur=10, off=(-3, -4)):
    sh = mask.filter(ImageFilter.GaussianBlur(S * blur / 4))
    a = ImageChops.offset(sh, int(off[0] * S), int(off[1] * S))
    b = ImageChops.offset(sh, int(-off[0] * S), int(-off[1] * S))
    img = Image.new("RGB", mask.size, base)
    lighter = Image.new("RGB", mask.size, tuple(min(255, int(c * light)) for c in base))
    darker = Image.new("RGB", mask.size, tuple(min(255, int(c * dark)) for c in base))
    hl = ImageChops.subtract(mask, b)
    dk = ImageChops.subtract(mask, a)
    img = Image.composite(lighter, img, hl.filter(ImageFilter.GaussianBlur(S * 1.5)))
    img = Image.composite(darker, img, dk.filter(ImageFilter.GaussianBlur(S * 1.5)))
    return img


FACE = {"Y": ((188, 40), (58, 170, 80)), "X": ((168, 60), (236, 196, 40)),
        "B": ((208, 60), (56, 110, 220)), "A": ((188, 80), (220, 50, 46))}


def control_masks():
    dpad = blank()
    rrect(dpad, 65, 80, 79, 120, 3)
    rrect(dpad, 52, 93, 92, 107, 3)
    masks = {
        "R": trig_mask(1), "L": trig_mask(-1),
        "STICK": ell(blank(), 70, 52, 21, 20),
        "DPAD": dpad.filter(ImageFilter.MaxFilter(9)),
        "START": ell(blank(), 128, 96, 9, 9),
    }
    for k, ((x, y), _) in FACE.items():
        masks[k] = ell(blank(), x, y, 11, 11)
    return masks


def draw_body():
    canvas = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))

    def paste(img, mask):
        nonlocal canvas
        layer = img.convert("RGBA")
        layer.putalpha(mask)
        canvas = Image.alpha_composite(canvas, layer)

    body = body_mask()
    shadow = ImageChops.offset(body, 6 * S, 6 * S).filter(
        ImageFilter.GaussianBlur(S * 4)).point(lambda v: v * 150 // 255)
    paste(Image.new("RGB", body.size, (40, 24, 8)), shadow)
    for side in (-1, 1):
        t = trig_mask(side)
        paste(shade(t, (150, 150, 154), dark=0.55), t)
    paste(shade(body, (214, 214, 210), light=1.12, dark=0.62, blur=14, off=(-4, -5)), body)
    slot = rrect(blank(), 100, 22, 156, 66, 8)
    paste(shade(slot, (70, 70, 76), light=0.7, dark=1.5, off=(-2, -2)), slot)
    vmu = rrect(blank(), 106, 28, 150, 60, 5)
    paste(shade(vmu, (232, 232, 228), light=1.05, dark=0.7, off=(-2, -2)), vmu)
    lcd = rrect(blank(), 113, 33, 143, 51, 2)
    paste(Image.new("RGB", lcd.size, (110, 140, 120)), lcd)
    well = ell(blank(), 70, 52, 21, 20)
    paste(shade(well, (150, 150, 150), light=0.75, dark=1.3, off=(-2, -2)), well)
    stick = ell(blank(), 70, 51, 14, 13)
    paste(shade(stick, (190, 190, 196), light=1.2, dark=0.55, off=(-2, -3)), stick)
    cap = ell(blank(), 70, 50, 8, 7)
    paste(shade(cap, (172, 172, 178), light=0.85, dark=1.15, off=(-1, -1)), cap)
    dp = blank()
    rrect(dp, 65, 80, 79, 120, 3)
    rrect(dp, 52, 93, 92, 107, 3)
    dpw = dp.filter(ImageFilter.MaxFilter(9))
    paste(shade(dpw, (150, 150, 150), light=0.8, dark=1.2, off=(-1, -1)), dpw)
    paste(shade(dp, (70, 70, 76), light=1.6, dark=0.6, off=(-2, -2)), dp)
    stw = ell(blank(), 128, 96, 9, 9)
    paste(shade(stw, (170, 170, 170), light=0.8, dark=1.2, off=(-1, -1)), stw)
    st = poly(blank(), [(124, 90), (124, 102), (134, 96)])
    paste(Image.new("RGB", st.size, (60, 60, 60)), st)
    for k, ((x, y), col) in FACE.items():
        w = ell(blank(), x, y, 11, 11)
        paste(shade(w, (160, 160, 160), light=0.8, dark=1.2, off=(-1, -1)), w)
        m = ell(blank(), x, y, 8.5, 8.5)
        paste(shade(m, col, light=1.35, dark=0.55, off=(-2, -2)), m)
        letter = blank()
        ImageDraw.Draw(letter).text((x * S, y * S), k, fill=255, anchor="mm",
                                    font=ImageFont.load_default(size=10 * S))
        paste(Image.new("RGB", letter.size, (255, 255, 255)), letter)
    return canvas.resize((OUT_W, OUT_H), Image.LANCZOS)


def draw_highlight(mask):
    """ps2_btn style: a bright gold contour with a soft dark rim."""
    outer = mask.filter(ImageFilter.MaxFilter(4 * S + 1))
    ring = ImageChops.subtract(outer, mask.filter(ImageFilter.MaxFilter(S + 1)))
    glow = ring.filter(ImageFilter.GaussianBlur(S * 1.2))
    rim = ImageChops.subtract(outer.filter(ImageFilter.MaxFilter(2 * S + 1)), outer)
    canvas = Image.new("RGBA", mask.size, (0, 0, 0, 0))
    dark = Image.new("RGBA", mask.size, (60, 36, 0, 0))
    dark.putalpha(rim.point(lambda v: v * 120 // 255))
    canvas = Image.alpha_composite(canvas, dark)
    gold = Image.new("RGBA", mask.size, GOLD + (0,))
    gold.putalpha(ImageChops.lighter(glow, ring))
    canvas = Image.alpha_composite(canvas, gold)
    return canvas.resize((OUT_W, OUT_H), Image.LANCZOS)


def argb4444(img):
    out = []
    for r, g, b, a in img.getdata():
        out.append(((a >> 4) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4))
    return out


def emit(name, values, f):
    f.write("static const uint16_t %s[%d] = {\n" % (name, len(values)))
    for i in range(0, len(values), 12):
        f.write("    " + ", ".join("0x%04x" % v for v in values[i:i + 12]) + ",\n")
    f.write("};\n")


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "src", "dc_pad_art.h")
    body = draw_body()
    masks = control_masks()
    highlights = []
    for name in CONTROLS:
        img = draw_highlight(masks[name])
        box = img.getchannel("A").point(lambda v: 255 if v >= 16 else 0).getbbox()
        highlights.append((name, box, img.crop(box)))
    if len(sys.argv) > 2:
        preview = body.copy()
        for _, box, img in highlights:
            preview.alpha_composite(img, box[:2])
        preview.save(sys.argv[2])
    with open(out, "w") as f:
        f.write("/* Generated by tools/gen_dc_pad_art.py; do not edit. */\n")
        f.write("#ifndef AOE2DC_DC_PAD_ART_H\n#define AOE2DC_DC_PAD_ART_H\n\n")
        f.write("#include <stdint.h>\n\n")
        f.write("#define DC_PAD_ART_W %d\n#define DC_PAD_ART_H %d\n" % (OUT_W, OUT_H))
        f.write("#define DC_PAD_ART_CONTROLS %d\n\n" % len(CONTROLS))
        emit("dc_pad_art_body", argb4444(body), f)
        for name, box, img in highlights:
            emit("dc_pad_art_hl_%s" % name.lower(), argb4444(img), f)
        f.write("\ntypedef struct {\n    int x, y, w, h;\n    const uint16_t *px;\n"
                "} dc_pad_art_sprite_t;\n\n")
        f.write("static const dc_pad_art_sprite_t dc_pad_art_highlight[%d] = {\n"
                % len(CONTROLS))
        for name, box, img in highlights:
            f.write("    {%d, %d, %d, %d, dc_pad_art_hl_%s},\n"
                    % (box[0], box[1], img.width, img.height, name.lower()))
        f.write("};\n\n#endif\n")


if __name__ == "__main__":
    main()
