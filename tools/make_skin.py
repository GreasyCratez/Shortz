"""Shortz's skin: the live parts on top of the rendered keyboard.

    python tools/make_skin.py build/params.json skins --preview docs/skin-preview

The pages are 3D plates baked once with Blender (tools/panel_paint.py, then tools/render_plates.py -> tools/chassis/, checked in).
This script needs only Pillow and writes skins/ (TUI.json, Q-Links.json, PNGs):

  knobs      the plate holds the knob; one film strip holds the white line on its cap
  read-outs  the live value is a Label on the dark glass
  switches   cut from two bakes (bat down, lamp dark / bat up, lamp lit)
  keys       ZAP, HEAL, RESET, UNDO act once; HOLD and the five locks stay down
  contacts   a clear XYPad over the brass plate (ResetOnGestureEnd: X and Y go to 0 when the finger lifts) and a dot under the finger
  patch      64 cable pictures, each shown while its output is plugged into that input
  lamps      8 film strips on display parameters; the two chips in their sockets are film strips on the chip choice

Every page is in vertical Q-Link columns (top knob = top control).
"""
import argparse
import json
import math
import os
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

here = Path(__file__).resolve().parent
sdk = Path(os.getenv("MPC_SDK", here.parents[2]))
sys.path.insert(0, str(sdk / "tools"))
from gen_ui import (  # noqa: E402
    Obj, obj, entry, component_definition as comp, action,
    knob_filmstrip_data, overlay_component, knob_overlay_data, dump_json, button_data,
)
import panel  # noqa: E402
import panel_geom as G  # noqa: E402
from panel_paint import font  # noqa: E402  (3x font: font(size) draws at size*3 pixels)
from PIL import ImageFont  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("params", type=Path)
ap.add_argument("out", type=Path)
ap.add_argument("--preview", type=Path, required=True)
args = ap.parse_args()
for path in (args.out, args.preview):
    path.mkdir(parents=True, exist_ok=True)

P = json.loads(args.params.read_text(encoding="utf-8"))["params"]
assert len(P) == len(panel.params) and all(p["name"] == q[1] for p, q in zip(P, panel.params)), "tools/panel.py and %s disagree" % args.params

ID = panel.ID
CHASSIS = here / "chassis"
PTR = json.loads((CHASSIS / "pointer.json").read_text(encoding="utf-8"))
FOCUS = (255, 196, 60)
KNOB_BOX = 72
FRAMES = 101
VALUE_SIZE = 30
SHOW = {ID["lamp0"]: 1.0, ID["lamp1"]: 1.0, ID["lamp6"]: 1.0, ID["p2_to"]: 7 / 8.0, ID["p5_to"]: 2 / 8.0}


def handle(i): return "Parameter %d" % i
def H(pid): return handle(ID[pid])
def rect(*v): return " ".join(str(int(round(x))) for x in v)
def argb(c): return "ff%02x%02x%02x" % tuple(c[:3])
def norm(i): return SHOW.get(i, P[i]["default"])
def ttf(name, size): return ImageFont.truetype(str(here / "fonts" / name), size)


assets, defs, tabs, links, touch = {}, {}, [], [], []
defs["knob overlay"] = overlay_component("KnobOverlay", knob_overlay_data(False), "ff201c1a")
ACTS = [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", "knob overlay"),
        action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]


def asset(name, make):
    if name not in assets:
        assets[name] = make()
    return name


def strip(frames):
    w, h = frames[0].size
    out = Image.new("RGBA", (w, h * len(frames)))
    for n, f in enumerate(frames):
        out.paste(f, (0, n * h))
    return out


def frame_of(name, frames, v):
    im = assets[name]
    h = im.height // frames
    f = min(frames - 1, max(0, int(round(v * (frames - 1)))))
    return im.crop((0, f * h, im.width, (f + 1) * h))


def value_label(col, size, just="horizontallyCentred"):
    return obj(("version", 1),
               ("textStyle", obj(("version", 1), ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", "SemiBold"), ("height", float(size)))),
                                 ("colour", argb(col)), ("justification", just + " verticallyCentred"), ("case", "Original"))),
               ("type", "Value"), ("handleName", "Data"))


def focus(w, h):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "12ffffff"), ("outlineColour", argb(FOCUS)),
                                       ("backgroundInset", 1.0), ("outlineThickness", 2.0)), rect(0, 0, w, h), "No", "Show", "WhenFocussed")


def film(file, frames):
    return Obj([("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", file), ("numFrames", frames), ("handleName", "Data")])


def picture(name, file, frames, i, x, y, visible=None):
    """A film strip that shows a parameter (no touch)."""
    im = assets[file]
    w, h = im.width, im.height // frames
    kids.append(entry(name, "Image", film(file, frames), rect(x, y, w, h), "No", "Hide" if visible else "Show", "Always",
                      remap=[("Data", handle(i))], invalidating=visible))
    return (frame_of(file, frames, norm(i)), (int(x), int(y)))


def pointer_strip():
    """The knob's white line in the plate's own tilt, on the cap. One strip serves every knob (orthographic camera)."""
    s, n = 6, KNOB_BOX
    c = n * s / 2.0
    frames = []
    for f in range(FRAMES):
        a = math.radians(-G.SWEEP / 2.0 + G.SWEEP * f / (FRAMES - 1))
        at = lambda r, off: (c + s * (r * math.sin(a) + off * math.cos(a)), c + s * (-(r * math.cos(a) - off * math.sin(a)) * G.CT))
        im = Image.new("RGBA", (n * s, n * s), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for w, extra, col in ((7.0, 1.2, (16, 14, 12, 230)), (4.2, 0.0, (255, 255, 250, 255))):
            p0, p1 = PTR["r0"] - extra, PTR["r1"] + extra
            d.polygon([at(p0, -w / 2), at(p1, -w / 2), at(p1, w / 2), at(p0, w / 2)], fill=col)
        frames.append(im.resize((n, n), Image.LANCZOS))
    return strip(frames)


def text_on(im, x, y, s, size, col, name="TitilliumWeb-Bold.ttf", shadow=None, anchor="mm"):
    d = ImageDraw.Draw(im)
    f = ttf(name, size)
    if shadow:
        d.text((x + 1, y + 1), s, font=f, fill=shadow, anchor=anchor)
    d.text((x, y), s, font=f, fill=col, anchor=anchor)


def live_text(q, s):
    text_on(fg, (q[0] + q[2]) / 2, (q[1] + q[3]) / 2, s, 21, G.LCD_TEXT)


def knob_centre(p):
    kx, ky = p["knob"]
    return kx, ky + 3 - (PTR["lift"] + PTR["z"]) * G.ST


def knob_cell(i, q):
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    p = G.parts(q)
    kx, ky = knob_centre(p)
    wx0, wy0, wx1, wy1 = p["window"]
    file = asset("pointer.png", pointer_strip)
    key = "cell %d %d %d" % (w, h, int(ky - y0))
    if key not in defs:
        defs[key] = comp(ACTS, [
            focus(w, h),
            entry("knob", "Knob", knob_filmstrip_data(file, FRAMES), rect(kx - x0 - KNOB_BOX / 2, ky - y0 - KNOB_BOX / 2, KNOB_BOX, KNOB_BOX), "No", "Show", "Always"),
            entry("value", "Label", value_label(G.LCD_TEXT, VALUE_SIZE), rect(wx0 - x0, wy0 - y0, wx1 - wx0, wy1 - wy0), "No", "Show", "Always"),
        ], "00000000")
    kids.append(entry(P[i]["name"], key, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", handle(i))]))
    touch.append((len(tabs), P[i]["name"], x0, y0, w, h))
    s = sample(i)
    assert ttf("TitilliumWeb-Bold.ttf", 21).getlength(s) <= wx1 - wx0 - 4, "value too wide: %s (%s)" % (s, P[i]["name"])
    live_text(p["window"], s)
    fg.alpha_composite(frame_of(file, FRAMES, norm(i)), (int(kx - KNOB_BOX / 2), int(ky - KNOB_BOX / 2)))


def sample(i):
    """Preview only: the engine's value text at the default."""
    pid = panel.params[i][0]
    special = {"ak1": "Duty 29", "ak2": "Noise 25", "bk1": "Wave 8", "bk2": "Sweep 25", "clock": "1.00 x"}
    return special.get(pid, P[i]["display"])


def lit_of(page):
    key = "lit " + page
    if key not in LIT:
        LIT[key] = Image.open(CHASSIS / G.plate(page, "platelit")).convert("RGBA")
    return LIT[key]


LIT = {}


def switch_cell(page, i, q):
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    p = G.parts(q)
    kx, ky = p["knob"]
    wx0, wy0, wx1, wy1 = p["window"]
    box = (kx - 48, ky - 28, kx + 48, ky + 34)
    n = len(tabs)
    on = asset("sw_%d_%d_on.png" % (n, i), lambda: lit_of(page).crop(box))
    off = asset("sw_%d_%d_off.png" % (n, i), lambda: bg.crop(box))
    key = "switch %d %d" % (n, i)
    defs[key] = comp([action("Mouse Down", "Q-Link", "Data", "")], [
        focus(w, h),
        entry("bat", "Button", button_data(on, off, 1, 1), rect(box[0] - x0, box[1] - y0, box[2] - box[0], box[3] - box[1]), "No", "Show", "Always"),
        entry("value", "Label", value_label(G.LCD_TEXT, VALUE_SIZE), rect(wx0 - x0, wy0 - y0, wx1 - wx0, wy1 - wy0), "No", "Show", "Always"),
    ], "00000000")
    kids.append(entry(P[i]["name"], key, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", handle(i))]))
    touch.append((n, P[i]["name"], x0, y0, w, h))
    lit = norm(i) > 0.5
    fg.alpha_composite(assets[on if lit else off], box[:2])
    live_text(p["window"], "On" if lit else "Off")


def label_key(im, label, size, col, dy=0):
    im = im.copy()
    text_on(im, im.width / 2, im.height / 2 + dy, label, size, col, "TitilliumWeb-Black.ttf", (0, 0, 0, 150))
    return im


def button(name, pid, box, label, size, latch_like=True, col=(255, 255, 255)):
    x0, y0, x1, y1 = box
    i = ID[pid]
    crop = (x0 - 4, y0 - 10, x1 + 4, y1 + 4)
    on = asset("key_%s_on.png" % pid, lambda: label_key(lit_of("SHORTZ").crop(crop), label, size, col, 1))
    off = asset("key_%s_off.png" % pid, lambda: label_key(bg.crop(crop), label, size, col, -3))
    cx0, cy0, cx1, cy1 = crop
    kids.append(entry(name, "Button", button_data(on, off, 1, 1), rect(cx0, cy0, cx1 - cx0, cy1 - cy0), "No", "Show", "Always", remap=[("Data", handle(i))]))
    touch.append((len(tabs), name, x0, y0, x1 - x0, y1 - y0))
    fg.alpha_composite(assets[off], crop[:2])


def led(v):
    im = Image.new("RGBA", (32, 32))
    if v > 0:
        glow = Image.new("RGBA", (32, 32))
        ImageDraw.Draw(glow).ellipse((5, 5, 27, 27), fill=(255, 90, 40, int(190 * v)))
        im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(4)))
        d = ImageDraw.Draw(im)
        d.ellipse((9, 9, 23, 23), fill=(255, int(120 + 100 * v), int(60 + 60 * v), int(120 + 135 * v)))
        d.ellipse((12, 11, 17, 15), fill=(255, 250, 230, int(220 * v)))
    return im


def chip_frame(socket, name, w, h):
    s = 3
    im = Image.new("RGBA", (w * s, h * s))
    d = ImageDraw.Draw(im)
    body = (8 * s, 6 * s, (w - 8) * s, (h - 6) * s)
    for k in range(12):
        x = (16 + k * (w - 36) / 11) * s
        d.rectangle((x, 1 * s, x + 6 * s, (h - 1) * s), fill=(188, 190, 196))
    d.rounded_rectangle(body, 4 * s, fill=(24, 24, 28), outline=(70, 70, 78), width=s)
    d.pieslice((2 * s, (h / 2 - 7) * s, 16 * s, (h / 2 + 7) * s), -90, 90, fill=(60, 60, 68))
    f = ttf("TitilliumWeb-Black.ttf", 21 * s)
    d.text((w * s / 2 + 4 * s, h * s / 2 - s), "%s  %s" % (socket, name.upper()), font=f, fill=(240, 240, 228), anchor="mm")
    return im.resize((w, h), Image.LANCZOS)


def shortz_page(page):
    stills = []
    cols = G.columns(page)
    for k, (socket, pid) in enumerate((("A", "achip"), ("B", "bchip"))):
        x0, y0, x1, y1 = cols[1 + k][1]
        f = asset("chip_%s.png" % socket, lambda: strip([chip_frame(socket, n, x1 - x0 - 8, 36) for n in panel.CHIPS]))
        stills.append(picture("chip %s" % socket, f, len(panel.CHIPS), ID[pid], x0 + 4, y0))
    button("Zap", "k_zap", G.ZAP_BOX, "ZAP", 40)
    for pid, label, q in G.ACTION_KEYS:
        button(P[ID[pid]]["name"], pid, q, label, 24)
    for pid, label, q in G.LOCK_KEYS:
        button(P[ID[pid]]["name"], pid, q, "MEM" if label == "memory" else label.upper(), 17)
    # the contacts: a dot under the finger, then the clear pad on top
    x0, y0, x1, y1 = G.PAD_TOUCH

    def dot():
        im = Image.new("RGBA", (56, 56))
        d = ImageDraw.Draw(im)
        d.ellipse((4, 4, 52, 52), fill=(255, 150, 90, 70))
        d.ellipse((14, 14, 42, 42), fill=(255, 205, 150, 190), outline=(255, 255, 255, 255), width=3)
        return im
    file = asset("dot.png", dot)
    kids.append(entry("contact dot", "XYPad", obj(("version", 1), ("xPositionHandle", H("cx")), ("yPositionHandle", H("cy")), ("image", file)),
                      rect(x0, y0, x1 - x0, y1 - y0), "No", "Hide", "Always", invalidating=["RangedEnabling/1/100/101/%s" % H("cx")]))
    clear = asset("clear.png", lambda: Image.new("RGBA", (8, 8)))
    up = "ResetOnGestureEnd/"
    kids.append(entry("contact plate", "XYPad", obj(("version", 1), ("xPositionHandle", up + H("cx")), ("yPositionHandle", up + H("cy")), ("image", clear)),
                      rect(x0, y0, x1 - x0, y1 - y0), "No", "Show", "Always"))
    touch.append((len(tabs), "contact plate", x0, y0, x1 - x0, y1 - y0))
    for im, at in stills:
        fg.alpha_composite(im, at)


def cable(o, i):
    pts = G.cable_points(o, i)
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    box = (int(min(xs)) - 16, int(min(ys)) - 16, int(max(xs)) + 17, int(min(G.H, max(ys) + 14)))
    s = 3
    w, h = box[2] - box[0], box[3] - box[1]
    local = [((x - box[0]) * s, (y - box[1]) * s) for x, y in pts]
    shadow = Image.new("RGBA", (w * s, h * s))
    ImageDraw.Draw(shadow).line([(x + 6 * s, y + 8 * s) for x, y in local], fill=(0, 0, 0, 120), width=8 * s, joint="curve")
    im = shadow.filter(ImageFilter.GaussianBlur(4 * s))
    d = ImageDraw.Draw(im)
    col = G.WIRES[o]
    dark = tuple(int(v * 0.55) for v in col)
    light = tuple(min(255, int(v * 0.5 + 130)) for v in col)
    d.line(local, fill=dark, width=9 * s, joint="curve")
    d.line(local, fill=col, width=6 * s, joint="curve")
    d.line([(x - s, y - 2 * s) for x, y in local], fill=light, width=2 * s, joint="curve")
    for x, y in (local[0], local[-1]):
        d.ellipse((x - 13 * s, y - 14 * s, x + 13 * s, y + 12 * s), fill=dark)
        d.ellipse((x - 11 * s, y - 13 * s, x + 11 * s, y + 9 * s), fill=col)
        d.ellipse((x - 6 * s, y - 9 * s, x + 2 * s, y - 2 * s), fill=light)
    return box, im.resize((w, h), Image.LANCZOS)


def patch_page():
    stills = []
    for o in range(8):
        for i in range(8):
            box, im = cable(o, i)
            f = asset("cable_%d_%d.png" % (o, i), lambda: im)
            p = ID["p%d_to" % (o + 1)]
            kids.append(entry("cable %d %d" % (o, i), "Image", film(f, 1), rect(box[0], box[1], im.width, im.height), "No", "Hide", "Always",
                              remap=[("Data", handle(p))], invalidating=["IndexedEnabling/%d/9/%s" % (i + 1, handle(p))]))
            if int(round(norm(p) * 8)) == i + 1:
                stills.append((im, (box[0], box[1])))
    for im, at in stills:
        fg.alpha_composite(im, at)


def lamps():
    f = asset("led.png", lambda: strip([led(v) for v in (0, 0.45, 0.65, 0.85, 1.0)]))
    for n, x in enumerate(G.LAMP_X):
        im, at = picture("lamp %d" % n, f, 5, ID["lamp%d" % n], x - 16, G.LAMP_Y - 19)
        fg.alpha_composite(im, at)


def begin(name):
    global bg, fg, kids
    bg = Image.open(CHASSIS / G.plate(name)).convert("RGBA")
    assert bg.size == (G.W, G.H)
    fg = Image.new("RGBA", bg.size)
    kids = []


def qmap(groups):
    q = {13 + c - 4 * r: v for c, col in enumerate(groups) for r, v in enumerate(col)}
    return Obj(("Q-Link %d" % n, q.get(n, -1)) for n in range(1, 17))


def build_page(name):
    num = len(tabs)
    _, key, sub = panel.TABS[num]
    assert panel.TABS[num][0] == name
    begin(name)
    lamps()
    groups, boxes = [], []
    for caption, (fx0, fy0, fx1, fy1), col in G.columns(name):
        for i, q in col:
            if G.kind(i) == "switch":
                switch_cell(name, i, q)
            else:
                knob_cell(i, q)
        groups.append([i for i, _ in col])
        top = G.COL_TOP - 1 if name == "SHORTZ" and caption.startswith("CHIP") else G.ROW0 - 3      # these frames take in the chips
        boxes.append(rect(fx0 + 1, top, fx1 - fx0 - 2, G.ROW0 - 3 + G.PITCH * (len(col) - 1) + G.CELL_H + 6 - top))
    if name == "SHORTZ":
        shortz_page(name)
    elif name == "PATCH":
        patch_page()
    file = "page_%d.png" % num
    assets[file] = bg.convert("RGB")
    tabs.append(obj(("version", 1), ("tabName", name), ("fnKeyIndex", key), ("fnKeySubIndex", sub),
                    ("componentDefinition", comp([], kids, argb(G.CREAM), bg_image=file)), ("qlinkBoundsData", boxes)))
    links.append(obj(("Tab", key + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"), ("Q-Links", qmap(groups))))
    im = bg.copy()
    im.alpha_composite(fg)
    stem = "%d-%s" % (num + 1, name)
    im.convert("RGB").save(args.preview / (stem + ".png"))
    d = ImageDraw.Draw(im)
    for b in boxes:
        x, y, w, h = map(int, b.split())
        d.rounded_rectangle((x, y, x + w, y + h), 6, outline=(255, 40, 200), width=2)
    im.convert("RGB").save(args.preview / (stem + " (Q-Link frames).png"))
    if name == "SHORTZ":
        im2 = bg.copy()
        im2.alpha_composite(fg)
        im2.convert("RGB").save(args.params.parent / "page1.png")


for name in G.PAGES:
    build_page(name)

# the Sounds tile's backdrop: board, knobs and the red button, cut from the first page's plate
Image.open(CHASSIS / G.plate("SHORTZ")).convert("RGB").crop((56, 108, 660, 354)).save(args.params.parent / "tile_art.png")
PROGRAM_MODE = [ids for _, ids in panel.pages["SHORTZ"]]

# ---- checks ---------------------------------------------------------------------------------------------------
for a in range(len(touch)):
    for b in range(a + 1, len(touch)):
        ta, na, ax, ay, aw, ah = touch[a]
        tb, nb, bx, by, bw, bh = touch[b]
        if ta == tb and ax < bx + bw and bx < ax + aw and ay < by + bh and by < ay + ah:
            sys.exit("touch areas overlap on page %d: %s / %s" % (ta + 1, na, nb))
placed = {n for _, n, *_ in touch}
missing = [p[1] for p in panel.params[:panel.SOUND] if p[1] not in placed]
assert not missing, "not on any page: %s" % missing
assert len(tabs) == len(panel.TABS)

total = 0
for name, im in assets.items():
    im.save(args.out / name, optimize=True)
    if not name.startswith("page_"):
        total += im.width * im.height * 4
print("skin: %d images, pictures unpack to %.1f MB (pages %.1f MB)" % (len(assets), total / 1e6, len(tabs) * G.W * G.H * 4 / 1e6))

strings = [obj(("key", handle(p["index"])), ("value", p["choices"])) for p in P if p["choices"] and panel.params[p["index"]][6] == "choice"]
info = obj(("version", 1), ("type", "CompleteDescription"))
tui = obj(("version", 1),
          ("componentDefinitions", obj(("version", 2), ("importFiles", []), ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]))),
          ("replacementStrings", strings), ("info", info), ("tabs", tabs))
q = obj(("version", 4), ("info", info), ("Screen Mode Q-Links", obj(("version", 4), ("map", links))), ("Program Mode Q-Links", qmap(PROGRAM_MODE)))
for fn, data in (("TUI", obj(("pageData", tui))), ("Q-Links", q)):
    (args.out / (fn + ".json")).write_text(dump_json(data) + "\n", encoding="utf-8")
