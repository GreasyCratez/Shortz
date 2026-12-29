"""Where everything sits on Shortz's nine pages, in final screen pixels (1280 x 628).

The print (panel_paint.py), the Blender bake (render_plates.py) and the skin (make_skin.py) all read this file.
The instrument: an 80s toy keyboard opened by force. Cream ABS shell, a jagged cut-out showing the green board, coloured knobs,
toggle switches, a big red ZAP button and brass contact plates. Original drawing.
"""
import math
import os
import random

import panel

W, H = 1280, 628
PPU = 100.0
TILT = 15.0
CT = math.cos(math.radians(TILT))
ST = math.sin(math.radians(TILT))
PANEL_Z = 0.42                    # top of the shell
BOARD_Z = 0.36                    # top of the green board, inside the cut-out
CHASSIS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "chassis")

KNOB_R = 0.31                     # knob radius and height, in units of PPU pixels
KNOB_H = 0.22
SWEEP = 270.0
ROW0, PITCH, CELL_H = 96, 130, 126
COL_TOP, COL_BOT = 62, 620

CREAM = (226, 214, 184)
BOARD = (14, 84, 62)              # malachite
COPPER = (58, 146, 104)
SILK = (244, 246, 236)
INK = (38, 30, 26)
RED = (200, 42, 34)
TAPE = {"SHORTZ": (176, 36, 34), "CHIPS": (30, 70, 150), "BENDS 1": (34, 34, 36), "BENDS 2": (34, 34, 36), "BENDS 3": (34, 34, 36),
        "PATCH": (132, 52, 120), "STEPS 1-8": (190, 96, 20), "STEPS 9-16": (190, 96, 20), "OUT": (20, 104, 112)}
CAPS = [(206, 52, 40), (36, 96, 188), (232, 128, 24), (40, 40, 44)]           # knob caps, by column
WIRES = [(214, 62, 46), (232, 122, 44), (238, 196, 56), (86, 172, 96), (64, 164, 190), (90, 118, 220), (170, 100, 200), (232, 226, 208)]
LCD_TEXT = (190, 255, 196)

PAGES = [t[0] for t in panel.TABS]
SUBTITLE = {"SHORTZ": "circuit bent keyboard", "CHIPS": "the two sockets", "BENDS 1": "clock, bus, converter, wires", "BENDS 2": "memory, failure, power, logic",
            "BENDS 3": "feedback, how they act, sequence", "PATCH": "eight outputs, eight inputs", "STEPS 1-8": "one bend per step",
            "STEPS 9-16": "one bend per step", "OUT": "filter, envelope, speaker, echo"}


def columns_x(page):
    if page == "SHORTZ":
        return 40, 200, 6
    if page == "PATCH":
        return 556, 168, 4
    return 42, 294, 6


def cell_rect(page, c, r):
    x0, w, gap = columns_x(page)
    x = x0 + (w + gap) * c
    return (x + 3, ROW0 + PITCH * r, x + w - 3, ROW0 + PITCH * r + CELL_H)


def parts(cell):
    """Knob centre, name centre and the read-out glass of a cell."""
    x0, y0, x1, y1 = cell
    cx = (x0 + x1) // 2
    half = min(x1 - x0 - 10, 156) // 2
    return dict(knob=(cx, y0 + 58), name=(cx, y0 + 13), window=(cx - half, y0 + 93, cx + half, y0 + 124))


def columns(page):
    """[(caption, frame rectangle, [(parameter index, cell rectangle)])]."""
    x0, w, gap = columns_x(page)
    out = []
    for c, (caption, ids) in enumerate(panel.pages[page]):
        x = x0 + (w + gap) * c
        out.append((caption, (x, COL_TOP, x + w, COL_BOT), [(i, cell_rect(page, c, r)) for r, i in enumerate(ids)]))
    return out


def kind(i):
    k = panel.params[i][6]
    return "switch" if k == "bool" else "knob"


# ---- SHORTZ's right side ---------------------------------------------------------------------------------------------
PLATE_FRAME = (878, 62, 1242, 384)
PAD = (900, 96, 1220, 366)                                   # the brass contact field
PAD_TOUCH = (884, 88, 1228, 380)                             # wider than the brass, so a slide never reads "lifted"
ZAP_BOX = (880, 392, 1036, 530)
ACTION_KEYS = [("k_heal", "HEAL", (1046, 396, 1140, 458)), ("k_reset", "RESET", (1148, 396, 1242, 458)),
               ("k_undo", "UNDO", (1046, 466, 1140, 528)), ("latch", "HOLD", (1148, 466, 1242, 528))]
LOCK_KEYS = [("lock_%s" % s.lower(), s, (880 + 73 * i, 566, 949 + 73 * i, 618)) for i, s in enumerate(["clock", "lines", "memory", "power", "patch"])]
LOCK_TITLE = (1061, 549)

# ---- PATCH's left side -----------------------------------------------------------------------------------------------
FIELD = (38, 62, 548, 620)
OUT_X, IN_X = 168, 420
OUT_Y = [128 + 66 * i for i in range(8)]
IN_Y = [128 + 66 * i for i in range(8)]


def cable_points(o, i, n=40):
    """The sagging cable from output o to input i (0-based, Off not counted)."""
    x0, y0, x1, y1 = OUT_X, OUT_Y[o], IN_X, IN_Y[i]
    sag = 34 + 5 * ((o * 3 + i) % 4)
    pts = []
    for k in range(n + 1):
        t = k / n
        x = x0 + (x1 - x0) * t
        y = y0 + (y1 - y0) * t + sag * 4 * t * (1 - t)
        pts.append((x, min(H - 9, y)))
    return pts


# ---- header ----------------------------------------------------------------------------------------------------------
LAMP_NAMES = ["CLOCK", "LINES", "MEM", "POWER", "PATCH", "CRASH", "VOLTS", "STEP"]
LAMP_X = [800 + 58 * i for i in range(8)]
LAMP_Y = 22


def cutout(page):
    """The jagged opening in the shell, as a polygon. Deterministic."""
    r = random.Random(sum(map(ord, page)))
    x0, y0, x1, y1 = (30, 58, 868, 625) if page == "SHORTZ" else (30, 58, 1250, 625)
    pts = []
    for ax, ay, bx, by in ((x0, y0, x1, y0), (x1, y0, x1, y1), (x1, y1, x0, y1), (x0, y1, x0, y0)):
        length = math.hypot(bx - ax, by - ay)
        n = max(2, int(length / 26))
        nx, ny = (by - ay) / length, -(bx - ax) / length           # outwards
        for k in range(n):
            t = k / n
            j = r.uniform(-1.0, 5.0) if k else 0.0
            pts.append((ax + (bx - ax) * t + nx * j, ay + (by - ay) * t + ny * j))
    return pts


def plate(page, kind_="plate"):
    return "%s_%s.png" % (kind_, page.lower().replace(" ", "").replace("-", "_"))
