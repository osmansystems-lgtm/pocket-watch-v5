#!/usr/bin/env python3
"""Generates a colour emoji set for WiMPArabic (RGB565 + 4-bit alpha), to attach to a font with wimp_ar::withEmoji.

usage: python3 gen_emoji.py <emoji-ttf> <pixel-size> <C-name> <out.h> [list.txt]

  emoji-ttf   a colour emoji font, e.g. NotoColorEmoji.ttf (Linux: /usr/share/fonts/truetype/noto/)
  pixel-size  emoji height in pixels; use about the font size + 2 (16 -> 18, 22 -> 24)
  list.txt    optional: the emoji to include, as text (any separators). Default: ~300 common emoji.

Needs Pillow (with FreeType PNG support) and fontTools.
"""
import sys
from PIL import Image, ImageDraw, ImageFont
from fontTools.ttLib import TTFont


def R(a, b):
    return list(range(a, b + 1))


# Common emoji in chat messages (single code point). Edit freely or pass a list file.
DEFAULT = (
    R(0x1F600, 0x1F64F)                       # smileys, cats, gestures (😀 .. 🙏)
    + R(0x1F910, 0x1F92F) + R(0x1F970, 0x1F97A) + [0x1F9D0, 0x1F9D1, 0x1F9E1, 0x1F90D, 0x1F90E, 0x1F971]
    + [0x1F440, 0x1F442, 0x1F443, 0x1F444, 0x1F445] + R(0x1F446, 0x1F450)          # 👀 👆 👇 👈 👉 👊 👋 👌 👍 👎 👏 👐
    + [0x1F4AA, 0x1F590, 0x270B, 0x270C, 0x261D, 0x1F918, 0x1F919, 0x1F91A, 0x1F91B, 0x1F91C, 0x1F91D, 0x1F91E, 0x1F91F, 0x1F932, 0x1FAF6]
    + [0x2764, 0x2763, 0x1F494, 0x1F495, 0x1F496, 0x1F497, 0x1F498, 0x1F499, 0x1F49A, 0x1F49B, 0x1F49C, 0x1F49D, 0x1F49E, 0x1F49F, 0x1F5A4]
    + [0x1F48B, 0x1F48C, 0x1F48D, 0x1F490, 0x1F339, 0x1F338, 0x1F33A, 0x1F33B, 0x1F337, 0x1F340, 0x1F334, 0x1F332]
    + [0x1F525, 0x1F4AF, 0x1F4A5, 0x1F4AB, 0x1F4A6, 0x1F4A8, 0x1F4A4, 0x1F4A9, 0x1F480, 0x1F47B, 0x1F47D, 0x1F916, 0x1F608, 0x1F47F]
    + [0x2728, 0x2B50, 0x1F31F, 0x1F320, 0x2600, 0x1F31E, 0x1F319, 0x1F31B, 0x2601, 0x26C5, 0x1F327, 0x26C8, 0x26A1, 0x2744, 0x1F308, 0x1F30A, 0x1F30D]
    + [0x1F389, 0x1F38A, 0x1F381, 0x1F382, 0x1F388, 0x1F380, 0x1F3C6, 0x1F947, 0x26BD, 0x1F3C0, 0x1F3AE, 0x1F3B5, 0x1F3B6, 0x1F3A7]
    + [0x2615, 0x1F375, 0x1F370, 0x1F36B, 0x1F369, 0x1F355, 0x1F354, 0x1F35E, 0x1F37D, 0x1F374, 0x1F34E, 0x1F34A, 0x1F349, 0x1F353, 0x1F95B, 0x1F964]
    + [0x1F697, 0x1F695, 0x1F68C, 0x2708, 0x1F680, 0x1F3E0, 0x1F3E2, 0x1F3E5, 0x1F54C, 0x1F54B, 0x1F4FF, 0x1F319]
    + [0x1F4F7, 0x1F4F8, 0x1F3A5, 0x1F4F9, 0x1F3A4, 0x1F399, 0x1F4CE, 0x1F4C4, 0x1F4CD, 0x1F464, 0x1F465, 0x1F4DE, 0x260E, 0x1F4F1, 0x1F4BB]
    + [0x1F4E9, 0x1F4E7, 0x1F4AC, 0x1F4AD, 0x1F5E8, 0x1F514, 0x1F515, 0x1F50A, 0x1F507, 0x1F4E2, 0x1F4F2]
    + [0x1F4B0, 0x1F4B5, 0x1F4B8, 0x1F4B3, 0x1F6D2, 0x1F381, 0x1F4E6, 0x1F4DA, 0x1F4D6, 0x270F, 0x1F4DD, 0x1F4C5, 0x1F4C6, 0x23F0, 0x231A, 0x23F3, 0x231B]
    + [0x1F511, 0x1F512, 0x1F513, 0x1F527, 0x1F528, 0x2699, 0x1F4A1, 0x1F50B, 0x1F50C, 0x1F48A, 0x1F489, 0x1F321]
    + [0x2705, 0x2611, 0x2714, 0x274C, 0x274E, 0x2753, 0x2754, 0x2757, 0x2755, 0x203C, 0x2049, 0x26A0, 0x1F6AB, 0x26D4, 0x1F534, 0x1F7E2, 0x1F535, 0x1F7E1, 0x26AA, 0x26AB]
    + [0x27A1, 0x2B05, 0x2B06, 0x2B07, 0x1F51D, 0x1F195, 0x1F197, 0x1F192, 0x1F4CC, 0x1F4CA, 0x1F4C8, 0x1F4C9, 0x267B, 0x2622]
    + [0x1F436, 0x1F431, 0x1F42D, 0x1F430, 0x1F98A, 0x1F43B, 0x1F981, 0x1F42F, 0x1F434, 0x1F42A, 0x1F410, 0x1F411, 0x1F414, 0x1F426, 0x1F98B, 0x1F41D, 0x1F41F]
    + [0x1F476, 0x1F466, 0x1F467, 0x1F468, 0x1F469, 0x1F474, 0x1F475, 0x1F46A, 0x1F46B, 0x1F46C, 0x1F46D, 0x1F64B, 0x1F64C, 0x1F64D, 0x1F64E, 0x1F926, 0x1F937, 0x1F483, 0x1F57A, 0x1F6B6, 0x1F3C3]
    + [0x1F3B2, 0x1F3AF, 0x1F4F8, 0x1F3A8, 0x1F3AC, 0x1F4FA, 0x1F4FB, 0x1F3E1, 0x1F33F, 0x1F341, 0x1F342, 0x1F343, 0x1F30E, 0x1F30F]
)


def key(cp):
    """Same mapping as wimp_ar::emojiKey."""
    if 0x1F000 <= cp <= 0x1FAFF:
        return 0xE000 + (cp - 0x1F000)
    return cp


def main():
    ttf, px, name, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
    if len(sys.argv) > 5:
        text = open(sys.argv[5], encoding="utf-8").read()
        cps = [ord(c) for c in text if ord(c) >= 0x2000 and ord(c) not in (0xFE0F, 0xFE0E, 0x200D)]
    else:
        cps = DEFAULT
    cmap = TTFont(ttf).getBestCmap()
    cps = sorted(set(c for c in cps if c in cmap and key(c) <= 0xFFFF), key=key)

    font = ImageFont.truetype(ttf, 109)          # CBDT colour fonts only render at their native size (109)
    drop = max(1, round(px * 0.12))              # how far the emoji goes below the baseline
    glyphs, colors, alphas = [], [], []
    for cp in cps:
        big = Image.new("RGBA", (160, 160), (0, 0, 0, 0))
        ImageDraw.Draw(big).text((10, 10), chr(cp), font=font, embedded_color=True)
        bb = big.getbbox()
        if not bb:
            continue
        # square box around the glyph, scaled to px x px
        cx, cy = (bb[0] + bb[2]) / 2, (bb[1] + bb[3]) / 2
        side = max(bb[2] - bb[0], bb[3] - bb[1], 128)
        box = (int(cx - side / 2), int(cy - side / 2), int(cx - side / 2) + side, int(cy - side / 2) + side)
        sq = big.crop(box)
        # resize with premultiplied alpha so edges do not get dark halos
        sq = sq.convert("RGBa").resize((px, px), Image.LANCZOS).convert("RGBA")
        tb = sq.getbbox()
        if not tb:
            continue
        sq = sq.crop(tb)
        w, h = sq.size
        off = len(colors)
        for (r, g, b, a) in getattr(sq, "get_flattened_data", sq.getdata)():
            a4 = (a * 15 + 127) // 255
            colors.append(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3) if a4 else 0)
            alphas.append(a4)
        xo = tb[0] + 1
        yo = -(px - drop) + tb[1]
        glyphs.append((key(cp), off, w, h, xo, yo, px + 2, cp))

    if len(alphas) % 2:
        alphas.append(0)
    packed = [(alphas[i] << 4) | alphas[i + 1] for i in range(0, len(alphas), 2)]

    with open(out, "w", encoding="utf-8") as f:
        f.write(f"// Generated by tools/gen_emoji.py from {ttf.split('/')[-1]} at {px}px, {len(glyphs)} emoji. Do not edit.\n")
        f.write("// Emoji artwork: Noto Color Emoji (Apache License 2.0) when generated from that font.\n")
        f.write('#pragma once\n#include "../WiMPArabic.h"\n')
        f.write(f"static const uint16_t {name}_col[] PROGMEM = {{\n")
        for i in range(0, len(colors), 16):
            f.write(",".join(f"0x{c:04X}" for c in colors[i:i + 16]) + ",\n")
        f.write("};\n")
        f.write(f"static const uint8_t {name}_alpha[] PROGMEM = {{\n")
        for i in range(0, len(packed), 24):
            f.write(",".join(f"0x{c:02X}" for c in packed[i:i + 24]) + ",\n")
        f.write("};\n")
        f.write(f"static const wimp_ar::Glyph {name}_gl[] PROGMEM = {{\n")
        for (k, off, w, h, xo, yo, adv, cp) in glyphs:
            f.write(f"  {{0x{k:04X},{off},{w},{h},{xo},{yo},{adv}}},  // {chr(cp)} U+{cp:04X}\n")
        f.write("};\n")
        f.write(f"static const wimp_ar::EmojiSet {name} = {{{name}_gl,{len(glyphs)},{name}_col,{name}_alpha}};\n")
    size = len(colors) * 2 + len(packed) + len(glyphs) * 12
    print(f"{out}: {len(glyphs)} emoji, about {size // 1024} KB of flash")


if __name__ == "__main__":
    main()
