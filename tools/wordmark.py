"""wordmark.py - "OCTAVEZ" in our own wide, square-shouldered capitals: six solid letters and an outlined Z. No font file.
MIT, (c) 2026 GreasyCratez."""
from PIL import Image, ImageChops, ImageDraw, ImageFilter

H = 60.0                                   # design height; V / T = the thick upright and the thin level strokes
V, T = 23.0, 14.0
GAP = 10.0
WIDTHS = {"O": 92.0, "C": 88.0, "T": 84.0, "A": 94.0, "V": 100.0, "E": 84.0, "Z": 98.0}
WORD = "OCTAVEZ"
TOTAL = sum(WIDTHS[c] for c in WORD) + GAP * (len(WORD) - 1)
SSAA = 4


def _o(rr, poly, x, w):
    rr(x, 0, x + w, H, 17, 255)
    rr(x + V, T, x + w - V, H - T, 6, 0)


def _c(rr, poly, x, w):
    _o(rr, poly, x, w)
    rr(x + w - V - 7, 23, x + w + 2, H - 23, 0, 0)


def _t(rr, poly, x, w):
    rr(x, 0, x + w, T + 1, 3, 255)
    rr(x + (w - V) / 2, 0, x + (w + V) / 2, H, 2, 255)


def _a(rr, poly, x, w):
    rr(x, 0, x + w, H, 17, 255, (True, True, False, False))
    rr(x + V, T, x + w - V, 29, 5, 0)
    rr(x + V, 29 + T - 2, x + w - V, H + 2, 3, 0)


def _v(rr, poly, x, w):
    mid = x + w / 2
    poly([(x, 0), (x + V + 3, 0), (mid, H - 22), (x + w - V - 3, 0), (x + w, 0), (mid + 17, H), (mid - 17, H)], 255)


def _e(rr, poly, x, w):
    rr(x, 0, x + w, H, 9, 255, (True, False, False, True))
    rr(x + V, T, x + w + 2, 23, 3, 0, (True, False, False, True))
    rr(x + V, 23 + T, x + w + 2, H - T, 3, 0, (True, False, False, True))
    rr(x + w - 6, 23, x + w + 2, 23 + T, 0, 0)


def _z(rr, poly, x, w):
    """Solid here; mask() turns it into an outline."""
    cut = 0.47 * w                              # how far the slanted stroke reaches along the level ones
    poly([(x, 0), (x + w, 0), (x + w, T + 5), (x + cut, H - T), (x + w, H - T), (x + w, H), (x, H), (x, H - T - 5), (x + w - cut, T), (x, T)], 255)


def mask(width):
    """The word as an "L" mask `width` px wide."""
    s = width * SSAA / TOTAL
    im = Image.new("L", (int(round(TOTAL * s)), int(round(H * s))), 0)
    d = ImageDraw.Draw(im)

    def rr(x0, y0, x1, y1, r, fill, corners=(True, True, True, True)):
        d.rounded_rectangle([x0 * s, y0 * s, x1 * s - 1, y1 * s - 1], radius=r * s, fill=fill, corners=corners)

    def poly(pts, fill):
        d.polygon([(a * s, b * s) for a, b in pts], fill=fill)

    x = 0.0
    for c in WORD:
        if c == "Z":                                                    # the last letter is a line drawing
            body = Image.new("L", im.size, 0)
            d = ImageDraw.Draw(body)
            _z(rr, poly, x, WIDTHS[c])
            pad = int(4 * s)                                            # room round it, or the picture's own edge is not cut
            big = Image.new("L", (im.width + 2 * pad, im.height + 2 * pad), 0)
            big.paste(body, (pad, pad))
            thin = big.filter(ImageFilter.MinFilter(2 * int(round(2.4 * s)) + 1)).crop((pad, pad, pad + im.width, pad + im.height))
            im.paste(ImageChops.subtract(body, thin), (0, 0), body)
            break
        {"O": _o, "C": _c, "T": _t, "A": _a, "V": _v, "E": _e}[c](rr, poly, x, WIDTHS[c])
        x += WIDTHS[c] + GAP
    return im.resize((int(width), int(round(H * width / TOTAL))), Image.LANCZOS)
