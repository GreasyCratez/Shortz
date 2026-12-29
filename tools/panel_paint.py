"""The flat print of Shortz's pages: shell, green board with its copper, the white silkscreen, scales, tape labels.

    python tools/panel_paint.py      writes tools/chassis/print_<page>.png (3 x screen pixels)
"""
import math
import os
import random
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gc_mark  # noqa: E402
import panel  # noqa: E402
import panel_geom as G  # noqa: E402

S = 3


def font(size, kind="semi"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf",
            "black": "TitilliumWeb-Black.ttf", "bold": "TitilliumWeb-Bold.ttf"}[kind]
    return ImageFont.truetype(os.path.join(HERE, "fonts", name), int(round(size * S)))


def text(d, x, y, s, size, fill=G.SILK, anchor="mm", kind="semi"):
    f = font(size, kind)
    d.text((x * S, y * S), s, font=f, fill=fill, anchor=anchor)
    return f.getlength(s) / S


def P(pts):
    return [(x * S, y * S) for x, y in pts]


NAMES = {"achip": "CHIP", "bchip": "CHIP", "atune": "TUNE", "btune": "TUNE", "alvl": "LEVEL A", "blvl": "LEVEL B", "mix": "MIX MODE", "mixamt": "MIX AMOUNT",
         "brange": "BEND RANGE", "clock_on": "CLOCK", "drift_on": "DRIFT", "addr_on": "ADDRESS", "data_on": "DATA", "dac_on": "LADDER", "csel_on": "CHIP SEL",
         "sync_on": "SYNC SHORT", "taps_on": "NOISE TAPS", "loop_on": "LOOP", "refr_on": "REFRESH", "rot_on": "ROT", "crash_on": "CRASH", "starve_on": "STARVE",
         "hum_on": "HUM", "stick_on": "ENV STICK", "scram_on": "SCRAMBLE", "tap_on": "TAP", "intune": "IN TUNE", "steps": "STEPS", "tapto": "TAP TO",
         "addrm": "ADDR MODE", "datam": "DATA MODE", "lstart": "LOOP START", "heal_t": "HEAL TIME", "srate": "STEP RATE", "slen": "LENGTH", "cx": "CONTACT X",
         "cy": "CONTACT Y", "cdepth": "SKIN DEPTH", "damage": "DAMAGE", "cutoff": "CUTOFF", "reso": "RESONANCE", "ftype": "FILTER", "fenv": "ENV AMOUNT",
         "etime": "ECHO TIME", "efb": "ECHO FEED", "emix": "ECHO MIX", "rsize": "ROOM SIZE", "rmix": "ROOM MIX", "cone": "TOY CONE", "att": "ATTACK",
         "dec": "DECAY", "sus": "SUSTAIN", "rel": "RELEASE"}


def name_of(i, page):
    pid, name = panel.params[i][:2]
    if pid in ("ak1", "bk1"):
        return "KNOB 1"
    if pid in ("ak2", "bk2"):
        return "KNOB 2"
    if pid.startswith("p") and pid.endswith("_to"):
        return panel.SOURCES[int(pid[1]) - 1].upper()
    if pid.startswith("p") and pid.endswith("_amt"):
        return panel.SOURCES[int(pid[1]) - 1].upper()
    if pid.startswith("s") and pid.endswith(("_bend", "_amt")):
        return "STEP %d" % int(pid[1:pid.index("_")])
    return NAMES.get(pid, name.upper())


def board_art(d, page, poly):
    """Copper runs, pads and vias, only between and around the controls."""
    r = random.Random(len(page) * 31 + sum(map(ord, page)))
    d.polygon(P(poly), fill=G.BOARD)
    mask = Image.new("L", (G.W * S, G.H * S), 0)
    ImageDraw.Draw(mask).polygon(P(poly), fill=255)
    lay = Image.new("RGB", (G.W * S, G.H * S), G.BOARD)
    e = ImageDraw.Draw(lay)
    for _ in range(230):
        x, y = r.randrange(30, G.W - 30), r.randrange(60, G.H)
        pts = [(x, y)]
        for _ in range(3):
            step = r.choice((20, 32, 48, 70))
            dx, dy = r.choice(((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, 1)))
            x, y = x + dx * step, y + dy * step
            pts.append((x, y))
        lane = r.choice((0, 5))
        for off in (0, lane) if lane else (0,):
            e.line(P([(a + off, b + off) for a, b in pts]), fill=(30, 108, 78), width=2 * S, joint="curve")
        for a, b in (pts[0], pts[-1]):
            e.ellipse(P([(a - 4, b - 4), (a + 4, b + 4)]), fill=(96, 158, 118))
            e.ellipse(P([(a - 1.5, b - 1.5), (a + 1.5, b + 1.5)]), fill=(8, 40, 30))
    d._image.paste(lay, (0, 0), mask)


def scale(d, x, y, bipolar):
    r = G.KNOB_R * G.PPU
    for i in range(11):
        a = math.radians(-G.SWEEP / 2 + G.SWEEP * i / 10)
        big = i in (0, 10) or (bipolar and i == 5)
        d.line(P([(x + q * math.sin(a), y - q * math.cos(a) * 0.97) for q in (r + 3, r + (9 if big else 6))]),
               fill=(255, 190, 80) if bipolar and i == 5 else G.SILK, width=int((2.4 if big else 1.4) * S))


def tape(d, cx, cy, s, colour, w=None, size=19):
    w = w or font(size, "bold").getlength(s) / S + 22
    r = random.Random(sum(map(ord, s)))
    skew = r.uniform(-1.6, 1.6)
    d.polygon(P([(cx - w / 2, cy - 13 + skew), (cx + w / 2, cy - 13 - skew), (cx + w / 2, cy + 13 - skew), (cx - w / 2, cy + 13 + skew)]), fill=colour)
    d.line(P([(cx - w / 2 + 2, cy - 11 + skew), (cx + w / 2 - 2, cy - 11 - skew)]), fill=tuple(min(255, c + 60) for c in colour), width=S)
    text(d, cx + 1, cy + 1.5, s, size, (0, 0, 0), "mm", "bold")
    text(d, cx, cy, s, size, (250, 250, 250), "mm", "bold")


def plate_behind(d, x0, y0, x1, y1):
    """A darker field of solder mask under a column, so print stays readable over the copper."""
    d.rounded_rectangle(P([(x0, y0), (x1, y1)]), 9 * S, fill=(11, 70, 52), outline=(78, 140, 104), width=int(1.4 * S))


def page_print(page):
    rng = np.random.default_rng(3)
    speck = (rng.random((G.H * S // 2, G.W * S // 2)) - 0.5) * 9
    speck = np.asarray(Image.fromarray((speck + 128).astype(np.uint8)).resize((G.W * S, G.H * S), Image.BILINEAR), np.float32) - 128
    cream = np.clip(np.array(G.CREAM, np.float32)[None, None] + speck[..., None], 0, 255).astype(np.uint8)
    im = Image.fromarray(cream)
    d = ImageDraw.Draw(im)
    board_art(d, page, G.cutout(page))

    # header: the mark, the name, the page, the lamps
    gc_mark.stamp(im, 30 * S, int((30 - 104 / gc_mark.ASPECT / 2) * S), 104 * S, G.INK)
    x = 150 + text(d, 150, 29, "SHORTZ", 34, G.RED, "lm", "black") + 16
    x += text(d, x, 31, G.SUBTITLE[page], 21, G.INK, "lm", "medium")
    assert x < 690, "header collides on " + page
    for lx, n in zip(G.LAMP_X, G.LAMP_NAMES):
        text(d, lx, 47, n, 17, G.INK)

    cols = G.columns(page)
    for c, (caption, (x0, y0, x1, y1), items) in enumerate(cols):
        low = y1
        chip_title = page == "SHORTZ" and caption.startswith("CHIP")
        if not chip_title:                                                # the chip picture covers those
            tape(d, (x0 + x1) / 2, y0 + 17, caption, G.TAPE[page], size=19)
        for i, cell in items:
            p = G.parts(cell)
            nm = name_of(i, page)
            nx, ny = p["name"]
            assert font(19, "semi").getlength(nm) / S < cell[2] - cell[0] - 4, "name too wide: %s on %s" % (nm, page)
            w = font(19, "semi").getlength(nm) / S + 16
            plate_behind(d, nx - w / 2, ny - 6, nx + w / 2, ny + 17)
            text(d, nx, ny + 6, nm, 19)
            if G.kind(i) == "knob":
                k = panel.params[i]
                scale(d, p["knob"][0], p["knob"][1] + 3, k[3] < 0)

    if page == "SHORTZ":
        x0, y0, x1, y1 = G.PLATE_FRAME
        text(d, (x0 + x1) / 2, y0 + 8, "BODY CONTACTS", 20, G.INK, "mm", "bold")
        text(d, G.LOCK_TITLE[0], G.LOCK_TITLE[1], "ZAP LEAVES LOCKED PARTS ALONE", 17, G.INK)
        d.rectangle(P([(878, 556), (1244, 558)]), fill=G.RED)
    if page == "PATCH":
        x0, y0, x1, y1 = G.FIELD
        plate_behind(d, x0, y0, x1, y1)
        tape(d, G.OUT_X - 40, y0 + 22, "FROM", G.TAPE[page])
        tape(d, G.IN_X + 46, y0 + 22, "TO", G.TAPE[page])
        for o, (y, n) in enumerate(zip(G.OUT_Y, panel.SOURCES)):
            text(d, G.OUT_X - 30, y, n.upper(), 19, G.SILK, "rm")
            d.ellipse(P([(G.OUT_X - 23, y - 23), (G.OUT_X + 23, y + 23)]), outline=G.WIRES[o], width=4 * S)
        for y, n in zip(G.IN_Y, panel.INPUTS[1:]):
            text(d, G.IN_X + 30, y, n.upper(), 19, G.SILK, "lm")
            d.ellipse(P([(G.IN_X - 23, y - 23), (G.IN_X + 23, y + 23)]), outline=G.SILK, width=int(2.4 * S))
    # the board's own lettering, on the shell's lower edge of the header
    text(d, 726, 47, "REV GC-170", 17, G.INK, "mm", "medium")
    return im


def main():
    os.makedirs(G.CHASSIS, exist_ok=True)
    for page in G.PAGES:
        page_print(page).save(os.path.join(G.CHASSIS, G.plate(page, "print")))
        print("print", page)


if __name__ == "__main__":
    main()
