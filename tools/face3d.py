"""Octavez's PEDAL page as a stomp3d scene: the octave box and our control deck on the butcher-block desk, in the flat page's
own positions. make_skin.py --scene exports it, tools/stomp3d/bake.py bakes it into tools/chassis/.
MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

from PIL import Image, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import gc_mark  # noqa: E402
import skin  # noqa: E402
import wordmark  # noqa: E402

SEMI = os.path.join(HERE, "fonts", "Montserrat-SemiBold.ttf")
K = stomp3d.K

FACE = (10, 6, 716, 616)            # the pedal
DECK = (760, 6, 510, 616)           # our control deck
PANEL = (34, 28, 704, 600)          # the red field (x0, y0, x1, y1)

# the pinstriped cells, left to right: x edges, top and bottom
CELL_X = (50, 377, 456, 628, 699)
CELL_Y = (96, 364)
FADER_X = (95, 159, 223, 287, 351)  # DRY, -2, -1, +1, +2
FX_X = (482, 535.5, 589)             # ATTACK, FILTER, DETUNE
TRAVEL = (145, 298)                 # cap centre at 100 and at 0
SLOT = (120, 322)
BTN_X = (CELL_X[1] + CELL_X[2]) / 2
DRYFX = dict(led=122, key=172, name=212)
QKEY = dict(led=246, key=296, name=336)
LAMP_X, LAMP_Y0, LAMP_DY = 681, 178, 23.6
BIG = (667, 100, 98)                # the corner knob: x, y, diameter
WORD_Y, WORD_W = 387, 556
SUB_Y = 468
STOMP_Y, STOMPS = 524, (136, 602)
LED_X = (246, 492)
LED_Y = 508
NAME_Y = 584

COLS = (840, 956.5, 1073.5, 1190)   # the deck's four columns
ROWS = (112, 243, 374, 505)
DECK_KNOB, NAME_DY, WIN_DY, WIN_W, WIN_H = 62, 47, 73, 92, 26
DECK_FRAME_Y = (60, 604)

WHITE = (244, 242, 235)
SHELL, SHELL_LO = (226, 224, 215), (208, 205, 195)
RED, RED_DOT = (150, 41, 38), (120, 28, 27)
INK = (122, 32, 30)                 # the same red, for print on the bare shell
NAMES = (("-2 OCT", "-1 OCT", "+1 OCT", "+2 OCT"), ("DRY OUT", "ATTACK", "FILTER", "DETUNE"),
         ("DRY FX", "Q", "WIDTH", "LEVEL"), ("DRIVE", "TIGHT", "TILT", "ENGAGE"))


def bow(x0, x1, y, rise, n=40):
    """A cell's top (rise > 0) or bottom edge: a shallow arc, as on the real face."""
    return [(x0 + (x1 - x0) * i / n, y - rise * (1 - (2 * i / n - 1) ** 2)) for i in range(n + 1)]


def cell(d, x0, x1, y0, y1, rise, colour, width):
    d.line(bow(x0, x1, y0, rise), fill=colour, width=width)
    d.line(bow(x0, x1, y1, -rise), fill=colour, width=width)


def upright(pr, x, y, s, size, fill, track):
    """A word that reads bottom to top. Each letter is registered on its own (as stomp3d's arc_text does): the gate takes a
    box's width across its diagonal, which the perspective falsifies for a tall narrow box."""
    pr.text((x, y), s, SEMI, size, fill, track=track, angle=90, check=False)
    f = ImageFont.truetype(SEMI, int(round(size * K)))
    ws = [f.getlength(c) / K for c in s]
    at = y + (sum(ws) + track * (len(s) - 1)) / 2
    for c, w in zip(s, ws):
        b = f.getbbox(c)
        if c != " ":
            pr.note(c, (x - size * .36, at - b[2] / K + .5, x + size * .36, at - b[0] / K - .5), size, fill)   # .5: neighbours in one word are not "crowded"
        at -= w + track


def organ(pr, cx, base, s=1.0):
    """Our own little print: five organ pipes, each one a stack of records seen from the side."""
    with pr.layer() as d:
        for i, h in enumerate((30, 40, 50, 40, 30)):
            x, w = cx + (i - 2) * 21 * s, 15 * s
            n = int(h * s / 3.7)
            for k in range(n):
                y = base - 9 * s - k * 3.7 * s
                if k in (1, 2):                                                # the pipe's mouth
                    for q in (-1, 1):
                        d.line([(x + q * w / 2, y), (x + q * w * .22, y)], fill=WHITE + (255,), width=2.3 * s, caps=False)
                    continue
                d.line([(x - w / 2, y), (x + w / 2, y)], fill=WHITE + (255,), width=2.3 * s, caps=False)
            d.polygon([(x - w / 2 + 1, base - 7 * s), (x + w / 2 - 1, base - 7 * s), (x + 1.6 * s, base), (x - 1.6 * s, base)], fill=WHITE + (255,))
    pr.note("record organ", (cx - 51 * s, base - 58 * s, cx + 51 * s, base), None, WHITE)


def pedal_print(pr):
    x0, y0, x1, y1 = PANEL
    pr.d.rounded_rectangle([x0, y0, x1, y1], radius=20, fill=RED + (255,))
    with pr.layer(opacity=.42) as d:                                           # the faint dot screen in the red
        for j, y in enumerate(range(y0 + 7, y1 - 5, 8)):
            for x in range(x0 + 7 + 4 * (j % 2), x1 - 5, 8):
                d.ellipse([x - 1.7, y - 1.7, x + 1.7, y + 1.7], fill=RED_DOT + (255,))
    d = pr.d
    # ---- the staff lines: nine of them, broken where the fader names stand ---------------------------------------
    names = list(zip(FADER_X, ("DRY OUTPUT", "-2 OCTAVES", "-1 OCTAVE", "+1 OCTAVE", "+2 OCTAVES"))) + list(zip(FX_X, ("ATTACK", "LP FILTER", "DETUNE")))
    size = 17.5
    dx = lambda x: 27 if x in FX_X else -29                                    # as on the real face: right of the slots in EFFECTS
    mid = (TRAVEL[0] + TRAVEL[1]) / 2
    for xa, xb in ((CELL_X[0], CELL_X[1]), (CELL_X[2], CELL_X[3])):
        for k in range(9):
            y = mid - 84 + 21 * k
            gaps = [(x + dx(x) - 11, x + dx(x) + 11) for x, n in names if xa < x < xb and abs(y - mid) < stomp3d.text_width(SEMI, 175, n, 9) / 20 + 5]
            a = xa
            for g0, g1 in sorted(gaps) + [(xb, xb)]:
                if g0 > a:
                    d.line([(a, y), (g0, y)], fill=WHITE, width=1.5, caps=False)
                a = max(a, g1)
    for x, n in names:
        upright(pr, x + dx(x), mid, n, size, WHITE, 1.4)
    # ---- the frame: bowed cells, the button column and the lamp column with round ends ---------------------------
    ya, yb = CELL_Y
    cell(d, CELL_X[0], CELL_X[1], ya, yb, 7, WHITE, 2.4)
    cell(d, CELL_X[2], CELL_X[3], ya, yb, 5, WHITE, 2.4)
    d.line([(CELL_X[0], ya), (CELL_X[0], yb)], fill=WHITE, width=2.4)
    for a, b, top, bot, r in ((CELL_X[1], CELL_X[2], ya - 7, yb + 8, 22), (CELL_X[3], CELL_X[4], ya + 20, yb + 14, 20)):
        d.rounded_rectangle([a, top, b, bot], radius=r, outline=WHITE + (255,), width=2.4)
    pr.text(((CELL_X[0] + CELL_X[1]) / 2, 345), "VOICE MIX", SEMI, 18.5, WHITE, track=1.6)
    pr.text(((CELL_X[2] + CELL_X[3]) / 2, 345), "EFFECTS", SEMI, 18.5, WHITE, track=1.6)
    pr.text((BTN_X, DRYFX["name"]), "DRY FX", SEMI, 17.5, WHITE, track=-.2)
    pr.text((BTN_X, QKEY["name"]), "Q", SEMI, 18.5, WHITE)
    # ---- the lamp column: the output level in 6 dB steps ---------------------------------------------------------
    for k, t in enumerate(("+12", "+6", "0", "-6", "-12", "-18", "-24", "-30")):
        pr.text((LAMP_X - 13, LAMP_Y0 + k * LAMP_DY), t, SEMI, 17, WHITE, track=-.6, anchor="rm")
    # ---- our name, its line, the record organ, our mark ----------------------------------------------------------
    m = wordmark.mask(WORD_W * K)
    art = Image.new("RGBA", m.size, WHITE + (255,))
    art.putalpha(m)
    cx = (PANEL[0] + PANEL[2]) / 2
    pr.paste(art, cx - WORD_W / 2, WORD_Y)
    pr.note("Octavez wordmark", (cx - WORD_W / 2, WORD_Y, cx + WORD_W / 2, WORD_Y + m.height / K), None, WHITE)
    pr.text((cx, SUB_Y), "OCTAVE PIPES FOR ANYTHING", SEMI, 18.5, WHITE, track=9.2)
    organ(pr, cx, 540)
    pr.mark(gc_mark, cx, 568, 104, WHITE)
    for x, t in zip(STOMPS, ("STEREO", "BYPASS")):
        pr.text((x, NAME_Y), t, SEMI, 18, WHITE, track=1.2)
    upright(pr, 50, 432, "OUTPUT", 17.5, WHITE, .8)
    upright(pr, 688, 432, "INPUT", 17.5, WHITE, .8)
    # power socket sign: 9V, ring, centre dot
    pr.text((cx - 16, 60), "9V", SEMI, 17.5, WHITE, anchor="rm")
    d.ellipse([cx - 10, 50, cx + 10, 70], outline=WHITE + (255,), width=2)
    d.ellipse([cx - 4, 56, cx + 4, 64], fill=WHITE + (255,))
    for a, b in ((cx - 13, cx - 10), (cx + 10, cx + 17)):
        d.line([(a, 60), (b, 60)], fill=WHITE, width=2)
    pr.text((cx + 25, 60), "+", SEMI, 18, WHITE)


def deck_print(pr):
    """The deck: the bare shell, the pedal's bowed pinstripes in its red, four columns."""
    d = pr.d
    x0, x1 = DECK[0], DECK[0] + DECK[2]
    mid = (x0 + x1) / 2
    pr.text((mid, 35), "CONTROL DECK", SEMI, 19, INK, track=7, bold=.25)
    for s in (-1, 1):
        d.line([(mid + s * 122, 35), (mid + s * 224, 35)], fill=INK, width=2.0)
    ya, yb = DECK_FRAME_Y
    half = (COLS[1] - COLS[0]) / 2
    edges = [COLS[0] - half + 1] + [(a + b) / 2 for a, b in zip(COLS, COLS[1:])] + [COLS[3] + half - 1]
    for a, b in zip(edges, edges[1:]):
        cell(d, a, b, ya, yb, 5, INK, 2.0)
    for x in edges:                                                            # corners only: the Q-Link frames need the room between
        d.line([(x, ya), (x, ya + 7)], fill=INK, width=2.0)
        d.line([(x, yb), (x, yb - 6)], fill=INK, width=2.0)
    for c, col in enumerate(NAMES):
        for r, n in enumerate(col):
            pr.text((COLS[c], ROWS[r] + NAME_DY), n, SEMI, 18, INK, track=.7, bold=.25)


def build(widgets):
    sc = stomp3d.Scene(
        slabs=[dict(id="face", rect=list(FACE), height=.95, radius=34, color=SHELL, color2=SHELL_LO, finish="satin", bevel=.13,
                    jacks=[[-1, 432], [1, 432]]),
               dict(id="deck", rect=list(DECK), height=.46, radius=28, color=SHELL, color2=SHELL_LO, finish="satin", bevel=.10)],
        styles={"big": dict(shape="pot", height=.50, skirt=(226, 224, 216), cap_color=(236, 234, 227), rough=.26, coat=.5),
                "deck": dict(shape="dome", height=.29, skirt=(128, 32, 29), cap_color=(236, 234, 227), cap=.72, flutes=48)})
    pr = sc.print
    pedal_print(pr)
    deck_print(pr)
    skin.scene(sc, widgets, SEMI, window=(18, 13, 13), rim=(96, 84, 78), key=(238, 236, 229))
    return sc


def lamp_y(k):
    return LAMP_Y0 + k * LAMP_DY


assert math.isclose(FADER_X[1] - FADER_X[0], 64)
