#!/usr/bin/env python3
"""Octavez skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL   the octave box (eight touch faders, two four-step buttons with their lamps, the corner knob with its lamp
          column, two footswitches) and our control deck: four Q-Link columns of four.
  BENT    the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir>]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import json
import os
import shutil
import sys

from PIL import ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, button_data, knob_overlay_data,  # noqa: E402
                    menu_overlay_data, overlay_component)
import bent_board  # noqa: E402
import bent_spec   # noqa: E402
import face3d as F  # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
CH = None
VALUE_COL = (255, 226, 196)
BGC = "ff121214"
R = "%d %d %d %d"

PARAMS = ["Level", "Dry Output", "-2 Oct", "-1 Oct", "+1 Oct", "+2 Oct", "Dry FX", "Q", "Attack", "LP Filter", "Detune", "Engage",
          "Width", "Tight", "Tilt", "Drive", "Stereo", "Slip", "Cross", "Bit Rot", "Regen", "Bag", "Xtal", "Stops", "Bend"]
P = {n: i for i, n in enumerate(PARAMS)}
CHOICES = {"Dry FX": ["Off", "Attack", "Atk+Filter", "All"], "Q": ["Off", "Low", "Mid", "High"], "Stereo": ["Mono", "Stereo"],
           "Stops": ["OCT", "QUINT", "TIERCE"]}
BOOLS = ["Engage", "Bend"]

# Q-Link columns of the PEDAL page, top to bottom (column A = the most played)
COLUMNS = [["-2 Oct", "-1 Oct", "+1 Oct", "+2 Oct"], ["Dry Output", "Attack", "LP Filter", "Detune"],
           ["Dry FX", "Q", "Width", "Level"], ["Drive", "Tight", "Tilt", "Engage"]]

DEMO = {"Level": 30 / 42, "Dry Output": .62, "-2 Oct": .34, "-1 Oct": .50, "+1 Oct": .58, "+2 Oct": .40, "Dry FX": 1 / 3, "Q": 2 / 3,
        "Attack": .30, "LP Filter": .84, "Detune": .36, "Engage": 1, "Width": .40, "Tight": .20, "Tilt": .5, "Drive": .18, "Stereo": 0}
DEMO_TEXT = {"Level": "+0.0 dB", "Dry Output": "-3.3 dB", "-2 Oct": "-13.7 dB", "-1 Oct": "-7.0 dB", "+1 Oct": "-4.5 dB", "+2 Oct": "-10.9 dB",
             "Dry FX": "Attack", "Q": "Mid", "Attack": "88 ms", "LP Filter": "7.7 kHz", "Detune": "7.7 ct", "Width": "40 %", "Tight": "29 Hz",
             "Tilt": "Flat", "Drive": "18 %"}
LAMP_AMBER = (255, 150, 30)
LAMP_OFF = (74, 40, 22)
BIG_R = .82                         # the corner knob's pointer, in radii: it stays inside its touch box
BIG_HIT = 86                        # that box is smaller than the cap, or it would cover the top of the DETUNE fader


def H(name):
    return "Parameter %d" % P[name]


# ------------------------------------------------------------------------------------------------------------------
# Layout table (FLAT page positions; tools/face3d.py builds the 3D scene from it)
# ------------------------------------------------------------------------------------------------------------------
def face_widgets():
    wg = []
    # the lamp column under the corner knob: +12 .. -30 dB, one lit at a time (frame k of 8 = 6 dB steps from the bottom)
    for k in range(8):
        wg.append(dict(kind="led", param="Level", id="lamp %d" % k, cx=F.LAMP_X, cy=F.lamp_y(k), r=6.0, glow_box=23, colors=[LAMP_AMBER], off=LAMP_OFF,
                       order=tuple(1 if f == 7 - k else 0 for f in range(8)), strip="lamp_%d.png" % k, frames=8))
    wg.append(dict(kind="led", param="Dry FX", cx=F.BTN_X, cy=F.DRYFX["led"], r=9.5, colors=[(255, 52, 40), (80, 235, 90), (255, 132, 22)], off=(66, 34, 28),
                   strip="led_dryfx.png", frames=4))
    wg.append(dict(kind="led", param="Q", cx=F.BTN_X, cy=F.QKEY["led"], r=9.5, colors=[(120, 56, 12), (186, 92, 16), (255, 140, 26)], off=(66, 34, 28),
                   strip="led_q.png", frames=4))
    for x, p in zip(F.LED_X, ("Stereo", "Engage")):
        wg.append(dict(kind="led", param=p, cx=x, cy=F.LED_Y, r=10.5, colors=[(255, 78, 40)], off=(74, 26, 20), strip="led_%s.png" % p.lower(), frames=2))
    for x, p in list(zip(F.FADER_X, PARAMS[1:6])) + list(zip(F.FX_X, PARAMS[8:11])):
        wg.append(dict(kind="fader", param=p, cx=x, y0=F.TRAVEL[0], y1=F.TRAVEL[1], w=34, h=34, cw=50, min_w=48, color=(238, 236, 229), line=(255, 255, 255),
                       shape="peg", slot=F.SLOT, slot_rim=(236, 232, 222), frames=64))
    wg.append(dict(kind="knob", param="Level", id="big level", cx=F.BIG[0], cy=F.BIG[1], wy=None, size=F.BIG[2], hit=BIG_HIT, style="big"))
    for x, p in zip(F.STOMPS, ("Stereo", "Engage")):
        wg.append(dict(kind="stomp", param=p, cx=x, cy=F.STOMP_Y, size=74))

    for c, col in enumerate(COLUMNS):
        for r, p in enumerate(col):
            if p == "Engage":
                wg.append(dict(kind="button", param=p, id="deck engage", cx=F.COLS[c], cy=F.ROWS[r] + 6, w=92, h=52, sizes=[20], text="OFF", text_on="ON",
                               lit=(226, 70, 48), color=(60, 52, 50), ink=(238, 236, 228), ink_on=(255, 250, 240), off="key_engage_off.png", on="key_engage_on.png",
                               pad=9, pad_y=10))
            else:
                wg.append(dict(kind="knob", param=p, id="deck " + p, cx=F.COLS[c], cy=F.ROWS[r], wy=F.ROWS[r] + F.WIN_DY, size=F.DECK_KNOB, style="deck",
                               ww=F.WIN_W, wh=F.WIN_H, overlay="menu overlay" if p in CHOICES else "knob overlay"))
    return wg


def buttons_extra(sc):
    """The two white push buttons: picture only, the taps are taken by step_entries()."""
    for b in (F.DRYFX, F.QKEY):
        sc.key("white %d" % b["key"], F.BTN_X, b["key"], (240, 238, 232), (255, 255, 255), d=50)


def step_entries():
    """A tap on a white button steps its parameter on, round and round: four invisible buttons in one place, each there only
    while the parameter stands on the step before its own."""
    out = []
    for p, b in (("Dry FX", F.DRYFX), ("Q", F.QKEY)):
        n = len(CHOICES[p])
        box = CH.rect(F.BTN_X - 37, b["led"] - 17, 74, b["key"] + 27 - b["led"] + 17)
        for k in range(n):
            out.append(entry("%s step %d" % (p, k), "Button", button_data("clear.png", "clear.png", (k + 1) % n, n), R % tuple(box), "No", "Hide", "Always",
                             remap=[("Data", H(p))], invalidating=["IndexedEnabling/%d/%d/%s" % (k, n, H(p))]))
    return out


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
def column_rect(face, params):
    """A Q-Link frame round one deck column: its touch cells plus 2 px, all four of one height."""
    b = [w.get("cell") or w["box"] for w in face if w["param"] in params and w["cx"] > F.DECK[0]]
    if "Engage" in params:
        b.append(engage_area(face))
    x0, y0 = min(v[0] for v in b) - 2, min(v[1] for v in b) - 2
    x1, y1 = max(v[0] + v[2] for v in b) + 2, max(v[1] + v[3] for v in b) + 2
    return "%d %d %d %d" % (x0, y0, x1 - x0, y1 - y0)


def engage_area(face):
    """The whole ENGAGE cell takes the tap, its word included: as big as the knob cells beside it."""
    level = next(w["cell"] for w in face if w.get("id") == "deck Level")
    key = next(w["box"] for w in face if w.get("id") == "deck engage")
    return [key[0] + (key[2] - level[2]) // 2, level[1], level[2], level[3]]


def build_tui(face, cell_defs):
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    defs.append(("menu overlay", overlay_component("MenuOverlay", menu_overlay_data(), BGC)))
    children = [entry("engage area", "Button", button_data("clear.png", "clear.png", 1, 1), R % tuple(engage_area(face)), "No", "Hide", "Always",
                      remap=[("Data", H("Engage"))])]                          # first, so the key on it keeps its own presses
    children += [skin.entry_for(w, H, [("Data", H(w["param"]))]) for w in face]
    children += step_entries()
    rects = [column_rect(face, c) for c in COLUMNS]
    tabs = [obj(("version", 1), ("tabName", "PEDAL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children, BGC, bg_image="bg_pedal.png")),
                ("qlinkBoundsData", rects))]
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, BGC, bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    replacements = [obj(("key", H(n)), ("value", ["Atk+Flt" if v == "Atk+Filter" else v for v in c])) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page)), rects


def build_qlinks():
    def qmap(cols):
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(COLUMNS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(bent_spec.qlink_columns(bent_spec.SPEC))))]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", qmap(COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
def render_preview(bg, face, assets, qrect=None, demo=None, text=None):
    d_ = dict(DEMO, **(demo or {}))
    t_ = dict(DEMO_TEXT, **(text or {}))
    im = bg.convert("RGBA")
    f = ImageFont.truetype(os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf"), 22)
    for w in face:
        skin.preview(im, w, assets, lambda p: float(d_.get(p, 0)), t_.get(w["param"], ""), f, VALUE_COL)
    if qrect:
        d = ImageDraw.Draw(im)
        x, y, w_, h = map(int, qrect.split())
        d.rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        sys.exit("make_skin: the plugin's parameters are %s, the skin expects %s" % (names, PARAMS))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and [c.upper() for c in p["choices"]] != [c.upper() for c in CHOICES[p["name"]]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    a = ap.parse_args()
    check_params(a.params)
    if a.scene:
        sc = F.build(face_widgets())
        buttons_extra(sc)
        sc.export(a.scene)
        return
    global CH
    CH = stomp3d.Chassis(CHASSIS)
    face = skin.place(CH, face_widgets())
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    skin.save_parts(CH, face, save, {"big": dict(color=(150, 40, 36), width=5.6, edge=(150, 40, 36, 90), r1=BIG_R, size=BIG_HIT),
                                     "deck": dict(color=(120, 28, 26), width=4.6, edge=(120, 28, 26, 90))}, F.SEMI)
    bg = CH.background()
    bg.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    tui, rects = build_tui(face, dict(skin.defs(face, VALUE_COL)))
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(tui) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")

    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        far = {"Dry Output": 1, "-2 Oct": 0, "-1 Oct": 1, "+1 Oct": 0, "+2 Oct": 1, "Attack": 1, "LP Filter": 0, "Detune": 1, "Dry FX": 1, "Q": 1,
               "Engage": 0, "Stereo": 1, "Level": 0, "Width": 1, "Drive": 1, "Tight": 0, "Tilt": 1}
        for name, q, demo in (("PEDAL (clean)", None, None), ("PEDAL", rects[0], None), ("PEDAL (column D, off, stereo)", rects[3], far)):
            render_preview(bg, face, assets, q, demo).convert("RGB").save(os.path.join(a.preview, "Octavez - %s.png" % name))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Octavez - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
