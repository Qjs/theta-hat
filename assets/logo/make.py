"""Write theta-hat.svg from the outlines of the KaTeX fonts in assets/fonts.

    python3 assets/logo/make.py
    rsvg-convert -w 128 assets/logo/theta-hat.svg | magick - -define bmp:format=bmp4 assets/logo/theta-hat.bmp

The app draws the same logo with the fonts themselves: ui_logo in src/ui/math.c. Keep both alike.
"""
from pathlib import Path
from struct import unpack_from as get

HERE = Path(__file__).parent
SIDE, EM, CORNER, BLUE = 128, 104, 28, "#1b61c9"
# Where KaTeX puts a hat over an italic theta, in em: centred, moved by the skew of the letter
# (0.0833), and raised by the height of the letter (0.6944) less the height of an x (0.4306).
HAT_X, HAT_UP = (0.46944 - 0.5) / 2 + 0.08333, 0.69444 - 0.43056


def glyph(font, char):
    """The contours of a simple glyph as lists of (x, y, on curve), in units of 1/1000 em."""
    b = (HERE.parent / "fonts" / font).read_bytes()
    table = {b[at:at + 4].decode(): get(">I", b, at + 8)[0] for at in range(12, 12 + 16 * get(">H", b, 4)[0], 16)}
    assert get(">H", b, table["head"] + 18)[0] == 1000
    cmap, index = table["cmap"], 0
    for i in range(get(">H", b, cmap + 2)[0]):
        sub = cmap + get(">I", b, cmap + 8 + 8 * i)[0]
        if get(">H", b, sub)[0] != 4:
            continue
        n = get(">H", b, sub + 6)[0]
        for at in range(sub + 14, sub + 14 + n, 2):
            end, start = get(">H", b, at)[0], get(">H", b, at + n + 2)[0]
            if start <= ord(char) <= end:
                delta, far = get(">H", b, at + 2 * n + 2)[0], get(">H", b, at + 3 * n + 2)[0]
                index = ord(char) if not far else get(">H", b, at + 3 * n + 2 + far + 2 * (ord(char) - start))[0]
                index = (index + delta) & 0xFFFF
    assert index, f"{font} has no {char}"
    wide = get(">h", b, table["head"] + 50)[0]
    at = table["glyf"] + (get(">I", b, table["loca"] + 4 * index)[0] if wide else 2 * get(">H", b, table["loca"] + 2 * index)[0])
    count = get(">h", b, at)[0]
    assert count > 0, "only simple glyphs"
    ends = get(f">{count}H", b, at + 10)
    at += 10 + 2 * count
    at += 2 + get(">H", b, at)[0]
    flags = []
    while len(flags) <= ends[-1]:
        flag = b[at]
        times = 1
        at += 1
        if flag & 8:
            times += b[at]
            at += 1
        flags += [flag] * times
    axes = []
    for short, same in ((2, 16), (4, 32)):
        value, values = 0, []
        for flag in flags:
            if flag & short:
                value += b[at] if flag & same else -b[at]
                at += 1
            elif not flag & same:
                value += get(">h", b, at)[0]
                at += 2
            values.append(value)
        axes.append(values)
    points = [(x, y, flag & 1) for x, y, flag in zip(*axes, flags)]
    return [points[a:z + 1] for a, z in zip((0, *(e + 1 for e in ends)), ends)]


def path(contours, dx, dy):
    """An SVG path, with the point (dx, dy) em from the glyph's origin as its own origin."""
    out = []
    for c in contours:
        full = []
        for i, p in enumerate(c):  # put in the points TrueType leaves out, halfway between two controls
            q = c[i - 1]
            if not p[2] and not q[2]:
                full.append(((p[0] + q[0]) / 2, (p[1] + q[1]) / 2, 1))
            full.append(p)
        first = next(i for i, p in enumerate(full) if p[2])
        full = full[first:] + full[:first + 1]
        at = lambda p: f"{(p[0] / 1000 + dx) * EM:.2f} {(dy - p[1] / 1000) * EM:.2f}"
        out.append("M" + at(full[0]))
        i = 1
        while i < len(full):
            if full[i][2]:
                out.append("L" + at(full[i]))
                i += 1
            else:
                out.append(f"Q{at(full[i])} {at(full[i + 1])}")
                i += 2
        out.append("Z")
    return "".join(out)


theta, hat = glyph("KaTeX_Math-Italic.ttf", "\u03b8"), glyph("KaTeX_Main-Regular.ttf", "^")
ink = [(x / 1000, y / 1000) for c in theta for x, y, _ in c] + [(x / 1000 + HAT_X, y / 1000 + HAT_UP) for c in hat for x, y, _ in c]
low, high = [min(p[k] for p in ink) for k in (0, 1)], [max(p[k] for p in ink) for k in (0, 1)]
left, base = SIDE / EM / 2 - (low[0] + high[0]) / 2, SIDE / EM / 2 + (low[1] + high[1]) / 2
print(f"For ui_logo, as parts of the side: em {EM / SIDE:.4f}, theta at {left * EM / SIDE:.4f}, baseline at {base * EM / SIDE:.4f}")
print(f"In em: hat {HAT_X:.4f} right and {HAT_UP:.4f} up; corner {CORNER / SIDE:.4f} of the side")
(HERE / "theta-hat.svg").write_text(
    f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {SIDE} {SIDE}" role="img" aria-label="Theta-hat">'
    f'<rect width="{SIDE}" height="{SIDE}" rx="{CORNER}" fill="{BLUE}"/>'
    f'<path fill="#fff" stroke="#fff" stroke-width="1.5" d="{path(theta, left, base)}{path(hat, left + HAT_X, base - HAT_UP)}"/></svg>\n')
