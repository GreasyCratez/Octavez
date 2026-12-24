"""bent_spec.py - Octavez's BENT page: what goes on the cathedral board (drawn by tools/bent_board.py, the family's shared
board; this file only says what is on this plugin's board).

The board is the octave computer: converter, DSP, the memory with the band filters, the crystal, the output stage. The bends:
  SLIP      a wet finger on the sign tracker's pins     -> the low octaves lose their place and gargle
  CROSS     two address lines swapped                   -> every band plays at a neighbour's loudness
  BIT ROT   data lines lifted one by one                -> the loudness of the bands in ever coarser steps
  REGEN     a bodge wire from the output to the input   -> octaves of octaves of octaves
  BAG       the filter memory's clear line cut          -> the pipes keep blowing
  XTAL      the crystal swapped for a slow one          -> the converter's clock below spec
  STOPS     OCT / QUINT / TIERCE jumper                 -> the +2 fader multiplies by 4, 3 or 5
  BEND      the toggle that switches all of it in (down = the stock pedal)
Cathedral (deep violet-blue) solder mask, bagpipes in the copper, REV GC-111.

Q-Links in COLUMNS (the house direction): the shared bent_board.py draws two rows of four panels, so this file
registers a two-column layout at run time (as other plugins of the family do); bent_board.py stays byte-identical.
"""
import math

from PIL import Image, ImageDraw

import bent_board as bb

# ---- cathedral mask and bagpipes mascot, registered at run time ---------------------------------------------------
bb.MASKS["cathedral"] = dict(sub=(18, 14, 52), pour=(44, 36, 104), hi=(56, 47, 126), hi2=(82, 72, 160), hatch=(76, 66, 154),
                             panel=(12, 9, 34), line=(210, 206, 238), dim=(188, 182, 226), edge=(12, 8, 36), bevel=(76, 66, 150))

_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "bagpipes":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731

    def tube(a, b, w0, w1, rings=(), fill=255):
        """A turned pipe from a to b, w0 .. w1 thick, with collars at the given parts of its length."""
        (ax, ay), (bx, by) = a, b
        n = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / n, (by - ay) / n
        q = lambda t, w: [(ax + ux * n * t - uy * w * g, ay + uy * n * t + ux * w * g) for g in (-.5, .5)]  # noqa: E731
        d.polygon([at(*p) for p in q(0, w0) + q(1, w1)[::-1]], fill=fill)
        for t, w in rings:
            d.line([at(*p) for p in q(t, w)], fill=255, width=bb.PW(6 * s))
            for g in (-.034, .034):
                d.line([at(*p) for p in q(t + g, w0 + 3)], fill=0, width=bb.PW(1.6 * s))

    # three drones over the shoulder, the blowpipe, the chanter; the bag last
    tube((98, 92), (152, -28), 9, 12, ((.38, 16), (.66, 18), (.97, 22)))
    tube((80, 88), (112, -10), 8, 11, ((.42, 15), (.70, 17), (.97, 20)))
    tube((62, 88), (76, 4), 8, 10, ((.45, 14), (.96, 18)))
    tube((38, 98), (-2, 44), 9, 6, ((.55, 13),))
    tube((30, 138), (6, 214), 9, 12, ((.08, 16), (.98, 21)))
    for k in range(5):                                                 # chanter holes
        t = .28 + .13 * k
        cx, cy = 30 - 24 * t, 138 + 76 * t
        d.ellipse([at(cx - 2.4, cy - 2.4), at(cx + 2.4, cy + 2.4)], fill=0)
    bag = [bb.bezier((24, 100), (40, 70), (120, 70), (146, 104)), bb.bezier((146, 104), (168, 136), (120, 172), (76, 166)),
           bb.bezier((76, 166), (40, 162), (14, 150), (24, 100))]
    d.polygon([at(*p) for seg in bag for p in seg], fill=255)
    for k in range(-1, 5):                                             # tartan
        d.line([at(30 + 28 * k, 70), at(62 + 28 * k, 176)], fill=0, width=bb.PW(1.7 * s))
        d.line([at(20, 84 + 22 * k), at(160, 74 + 22 * k)], fill=0, width=bb.PW(1.7 * s))
    d.line([at(*p) for seg in bag for p in seg], fill=255, width=bb.PW(5 * s))
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout --------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts ----------------------------------------------------------------------------------------------------
DSP = (636, 214)
MEM = (636, 404)
XT = (838, 180)


def dsp(d, x, y, w=132, h=132):
    """The square chip in the middle: legs on all four sides, a dot, its print."""
    n = 14
    for k in range(n):
        o = -w / 2 + 10 + k * (w - 20) / (n - 1)
        for a, b in (((x + o, y - h / 2 - 11), (x + o, y - h / 2)), ((x + o, y + h / 2), (x + o, y + h / 2 + 11)),
                     ((x - w / 2 - 11, y + o), (x - w / 2, y + o)), ((x + w / 2, y + o), (x + w / 2 + 11, y + o))):
            d.line(bb.pts([a, b]), fill=(204, 206, 212), width=bb.PW(4))
    d.rounded_rectangle([bb.P(x - w / 2), bb.P(y - h / 2), bb.P(x + w / 2), bb.P(y + h / 2)], radius=bb.P(5), fill=(23, 23, 27), outline=(74, 74, 84), width=bb.PW(1.4))
    d.ellipse([bb.P(x - w / 2 + 10), bb.P(y - h / 2 + 10), bb.P(x - w / 2 + 20), bb.P(y - h / 2 + 20)], fill=(46, 46, 54))
    for k, (t, s) in enumerate((("ORGAN 64", 17), ("u2  u4", 14), ("1/2  1/4", 14), ("76 BANDS", 13))):
        bb.silk_text(d, (x, y - 34 + 24 * k), t, s, fill=(206, 206, 214), anchor="mm")


def parts(d, lyr):
    _ = lyr
    dsp(d, *DSP)
    bb.dip(d, MEM[0], MEM[1], 14, 176, 46, ["BAND MEMORY", "76 x 50 ms"])
    bb.silk_text(d, (DSP[0] - 74, DSP[1] - 98), "IC1  DSP", 13)
    bb.silk_text(d, (MEM[0] + 30, MEM[1] - 54), "IC4 RAM", 13)
    bb.dip(d, 432, 214, 8, 78, 40, ["ADC"])
    bb.silk_text(d, (486, 180), "IC2", 13)
    bb.dip(d, 846, 300, 8, 78, 40, ["DAC"])
    bb.silk_text(d, (868, 341), "IC3", 13)
    bb.crystal(d, *XT, label="24.576")
    bb.silk_text(d, (XT[0] - 28, XT[1] + 18), "XT1", 13)
    bb.ceramic(d, XT[0] - 22, XT[1] - 34, 9, "22p")
    bb.ceramic(d, XT[0] + 24, XT[1] - 34, 9, "22p")
    bb.electrolytic(d, 424, 122, 16, "47u")
    bb.electrolytic(d, 924, 238, 15, "10u")
    bb.film_box(d, 400, 346, 54, 24, "100n")
    # the stops: a three-way jumper
    bb.silk_rect(d, (420, 490, 526, 530))
    for k, t in enumerate(("4", "3", "5")):
        d.rectangle([bb.P(432 + 32 * k), bb.P(500), bb.P(446 + 32 * k), bb.P(520)], fill=(226, 190, 96), outline=(120, 90, 40), width=bb.PW(1))
        bb.silk_text(d, (439 + 32 * k, 544), "x" + t, 14, anchor="mm")
    bb.silk_text(d, (400, 494), "J1", 13)


SPEC = dict(
    mask="cathedral",
    title="OCTAVEZ",
    rev="REV GC-111",
    mascot=("bagpipes", 800, 374, 0.86),
    seed=41,
    top=[
        dict(kind="knob", param="Slip", name="Slip", pad_dx=LPAD, to=(DSP[0] - 78, DSP[1] - 40),
             path=[lpad(0), (380, lpad(0)[1]), (392, 160), (500, 160), (512, 174), (DSP[0] - 78, 174)]),
        dict(kind="knob", param="Cross", name="Cross", pad_dx=LPAD, to=(MEM[0] - 76, MEM[1] - 26),
             path=[lpad(1), (372, lpad(1)[1]), (388, 300), (428, 300), (474, 346), (546, 346), (MEM[0] - 76, 360), (MEM[0] - 76, MEM[1] - 26)]),
        dict(kind="knob", param="Bit Rot", name="Bit Rot", pad_dx=LPAD, to=(MEM[0] - 62, MEM[1] + 26),
             path=[lpad(2), (378, lpad(2)[1]), (392, 446), (550, 446), (MEM[0] - 62, MEM[1] + 26)]),
        dict(kind="knob", param="Regen", name="Regen", pad_dx=LPAD, to=(404, 238),
             path=[lpad(3), (356, lpad(3)[1]), (366, lpad(3)[1] - 14), (366, 262), (380, 248), (404, 238)]),
    ],
    bottom=[
        dict(kind="knob", param="Bag", name="Bag", pad_dx=RPAD, to=(MEM[0] + 76, MEM[1] - 26),
             path=[rpad(0), (930, rpad(0)[1]), (916, 44), (750, 44), (734, 60), (734, 330), (MEM[0] + 76, MEM[1] - 26)]),
        dict(kind="knob", param="Xtal", name="Xtal", pad_dx=RPAD, to=(XT[0] + 30, XT[1]),
             path=[rpad(1), (924, rpad(1)[1]), (916, XT[1]), (XT[0] + 30, XT[1])]),
        dict(kind="seg", param="Stops", name="Stops", options=["OCT", "QUINT", "TIERCE"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(472, 206), (DSP[0] - 78, 206)], [(472, 216), (DSP[0] - 78, 216)], [(472, 226), (DSP[0] - 78, 226)],
        [(DSP[0] + 78, 236), (780, 236), (806, 262), (806, 284)], [(DSP[0] + 78, 246), (772, 246), (796, 270), (796, 290)],
        [(DSP[0] + 78, 196), (790, 196), (806, 180), (XT[0] - 30, 180)],
        [(DSP[0] - 30, 292), (DSP[0] - 30, 372)], [(DSP[0] - 14, 292), (DSP[0] - 14, 372)], [(DSP[0] + 2, 292), (DSP[0] + 2, 372)],
        [(DSP[0] + 18, 292), (DSP[0] + 18, 372)], [(DSP[0] + 34, 292), (DSP[0] + 34, 372)],
        [(590, 430), (590, 494), (574, 510), (526, 510)],
        [(424, 140), (424, 186)],
    ],
    parts=parts,
    tape=[(690, 442, 58, 20, -14, 5), (430, 262, 46, 14, 8, 6)],
    wires=[
        ((816, 324), (760, 520), (470, 500), (410, 240), (240, 200, 40)),                       # REGEN: out -> in
        ((MEM[0] - 50, MEM[1] - 26), (560, 316), (640, 330), (MEM[0] - 22, MEM[1] - 26), (236, 236, 236)),
        ((MEM[0] - 36, MEM[1] - 26), (580, 300), (672, 330), (MEM[0] - 8, MEM[1] - 26), (60, 160, 236)),
    ],
    leads=[((362, 556), (DSP[0] - 78, DSP[1] + 48), 300, 170, (220, 40, 40), 70)],
    glue=[(MEM[0] - 30, MEM[1] - 32, 17, 11)],
    kapton=[(XT[0], XT[1] - 2, 44, 16, 6, 21)],
    sticker=(738, 520),
    notes=[
        (470, 76, "wet finger here", 19, -3),
        (752, 104, "tick slower", 19, 4),
        (470, 304, "swap A2+A3", 19, -4),
        (436, 454, "lift D0 D1 D2", 18, 0),
        (652, 304, "cut CLR!", 19, -5),
        (600, 462, "eat your tail", 18, 0),
        (388, 560, "pull a stop", 18, -3),
    ],
    arrows=[],
    skulls=[(350, 60, 10)],
    stars=[(926, 110), (352, 604), (780, 350)],
    tag=(604, 510),
    legend=(560, 568),
)

PRODUCT = "Octavez"
TABS = ["PEDAL", "BENT"]
ACTIVE = 1
DEMO = {"Slip": (0.35, "35 %"), "Cross": (0.2, "20 %"), "Bit Rot": (0.45, "45 %"), "Regen": (0.6, "60 %"),
        "Bag": (0.5, "50 %"), "Xtal": (0.3, "30 %"), "Stops": (1, ""), "Bend": (1, "")}
