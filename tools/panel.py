"""The one contract of Shortz: parameter list (order and ids are permanent once released), pages and Q-Link columns,
and src/sz_params.h for the engine. tools/make_skin.py imports it.

    python tools/panel.py        writes src/sz_params.h and refreshes plugin.json
"""
import json
import pathlib

VERSION = "0.1.0"
UID = "Shtz"
DESCRIPTION = (
    "Circuit bent synthesizer: eight small digital sound chips (square and noise, four operator FM, wavetable, phase distortion, "
    "speech, toy sample ROM, plucked string, additive) on one board, two at a time, up to six voices. Seventeen bends act on the "
    "chips themselves: clock, address and data lines, loops, supply starve, crash, feedback and more, with a touch contact plate, "
    "an eight way patch bay, a 16 step bend sequencer and ZAP and HEAL keys."
)
root = pathlib.Path(__file__).resolve().parents[1]

CHIPS = ["Pulse", "Oper", "Table", "Phase", "Talk", "Rom", "Pluck", "Add"]
# The two knobs of each chip: what they are called in the read-out.
KNOBS = [("Duty", "Noise"), ("Index", "Ratio"), ("Wave", "Sweep"), ("Warp", "Fall"), ("Word", "Speed"), ("Sound", "Grain"), ("Damp", "Pick"), ("Tilt", "Odd")]
MIXES = ["Mix", "Ring", "Cross FM", "Swap", "Fight"]
VOICES = ["Mono", "4 Voices", "6 Voices"]
ADDRM = ["Stuck Low", "Stuck High", "Crossed"]
DATAM = ["AND", "OR", "XOR", "Swap"]
TAPTO = ["Address", "Clock", "Data"]
RATES = ["1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"]
FTYPES = ["Low", "Band", "High"]
ETIMES = ["1/16", "1/8", "1/8 D", "1/4", "1/4 D", "1/2"]
SOURCES = ["Blink", "Chip A", "Chip B", "Noise", "Envelope", "Key", "Steps", "Finger"]
INPUTS = ["Off", "Clock", "Address", "Data", "Loop", "Supply", "Tune A", "Tune B", "Filter"]

# The bends: (id, name, default amount, lo, hi, section). Order is permanent: the step sequencer stores bend numbers.
BENDS = [("clock", "Clock", 0, -100, 100, "clock"), ("drift", "Drift", 0, 0, 100, "clock"),
         ("addr", "Address", 0, 0, 100, "lines"), ("data", "Data", 0, 0, 100, "lines"), ("dac", "Ladder", 0, 0, 100, "lines"),
         ("csel", "Chip Sel", 0, 0, 100, "lines"), ("sync", "Sync Short", 0, 0, 100, "lines"), ("taps", "Noise Taps", 0, 0, 100, "lines"),
         ("loop", "Loop", 0, 0, 100, "memory"), ("refr", "Refresh", 0, 0, 100, "memory"), ("rot", "Rot", 0, 0, 100, "memory"),
         ("crash", "Crash", 40, 0, 100, "memory"), ("starve", "Starve", 0, 0, 100, "power"), ("hum", "Hum", 0, 0, 100, "power"),
         ("stick", "Env Stick", 0, 0, 100, "power"), ("scram", "Scramble", 0, 0, 100, "power"), ("tap", "Tap", 0, 0, 100, "power")]
BEND_NAMES = [b[1] for b in BENDS]
STEPBENDS = ["-"] + BEND_NAMES
SECTIONS = ["clock", "lines", "memory", "power", "patch"]

pages = {}
params = []     # (id, name, default, lo, hi, unit, kind, choices, decimals)
cols = []
slots = []


def page(label):
    global cols
    cols = pages.setdefault(label, [])


def col(caption):
    global slots
    slots = []
    cols.append((caption, slots))


def add(pid, name, val, lo=0, hi=100, unit="%", kind="float", choices=None, dec=0, place=True):
    if place:
        slots.append(len(params))
    params.append((pid, name, val, lo, hi, unit, kind, choices, dec))


def choice(pid, name, opts, index=0, place=True):
    add(pid, name, index, 0, len(opts) - 1, "", "choice", opts, place=place)


def flag(pid, name, on=0, place=True):
    add(pid, name, on, 0, 1, "", "bool", place=place)


def put(*ids):
    """Controls declared elsewhere, placed in the current column."""
    index = [p[0] for p in params]
    slots.extend(index.index(i) for i in ids)


# ---- declaration (parameter order), then the pages ----------------------------------------------------------------------
page("_decl")
col("_")
add("volume", "Volume", -6.0, -40, 6, "dB", dec=1)
add("damage", "Damage", 100, 0, 100)
for s, t in (("a", "A"), ("b", "B")):
    choice(s + "chip", t + " Chip", CHIPS, 0 if s == "a" else 2)
    add(s + "tune", t + " Tune", 0, -24, 24, "st", "int")
    add(s + "lvl", t + " Level", 80 if s == "a" else 0)
    add(s + "k1", t + " Knob 1", 50)
    add(s + "k2", t + " Knob 2", 25)
choice("mix", "Mix Mode", MIXES)
add("mixamt", "Mix Amount", 40)
choice("voices", "Voices", VOICES, 2)
add("glide", "Glide", 0, 0, 100)
add("brange", "Bend Range", 2, 0, 24, "st", "int")
add("seed", "Seed", 7, 1, 999, "", "int")
flag("intune", "In Tune", 1)
for b, name, val, lo, hi, _ in BENDS:
    flag(b + "_on", name + " On", 0 if b == "crash" else 1)
    add(b, name, val, lo, hi)
choice("addrm", "Addr Mode", ADDRM, 0)
choice("datam", "Data Mode", DATAM, 2)
add("lstart", "Loop Start", 20)
choice("tapto", "Tap To", TAPTO, 0)
add("heal_t", "Heal Time", 3.0, 0.5, 10, "s", dec=1)
add("cx", "Contact X", 0, 0, 100)
add("cy", "Contact Y", 0, 0, 100)
add("cdepth", "Contact Depth", 60)
flag("latch", "Hold Contact")
for k, n in (("zap", "Zap"), ("heal", "Heal"), ("reset", "Reset"), ("undo", "Undo")):
    flag("k_" + k, n)
for s in SECTIONS:
    flag("lock_" + s, "Lock " + s.title())
for i, s in enumerate(SOURCES):
    choice("p%d_to" % (i + 1), s + " To", INPUTS)
for i, s in enumerate(SOURCES):
    add("p%d_amt" % (i + 1), s + " Depth", 60, -100, 100)
flag("steps", "Steps On")
choice("srate", "Step Rate", RATES, 3)
add("slen", "Step Length", 16, 1, 16, "", "int")
for i in range(16):
    choice("s%d_bend" % (i + 1), "Step %d Bend" % (i + 1), STEPBENDS)
for i in range(16):
    add("s%d_amt" % (i + 1), "Step %d" % (i + 1), 60)
add("cutoff", "Cutoff", 14000, 30, 18000, "Hz", "log")
add("reso", "Resonance", 12)
choice("ftype", "Filter", FTYPES)
add("fenv", "Env Amount", 0, -100, 100)
add("att", "Attack", 3, 1, 5000, "ms", "log", dec=1)
add("dec", "Decay", 600, 1, 8000, "ms", "log", dec=1)
add("sus", "Sustain", 70)
add("rel", "Release", 250, 1, 8000, "ms", "log", dec=1)
choice("etime", "Echo Time", ETIMES, 2)
add("efb", "Echo Feed", 35, 0, 90)
add("emix", "Echo Mix", 0)
add("rsize", "Room Size", 40)
add("rmix", "Room Mix", 8)
add("cone", "Cone", 20)
add("width", "Width", 40)
SOUND = len(params)

# Display parameters, after the sound. Not on a Q-Link, not automatable; Shortz.cpp sets them.
for n, lab in enumerate(["Clock", "Lines", "Memory", "Power", "Patch", "Crash", "Supply", "Step"]):
    add("lamp%d" % n, lab + " Lamp", 0, 0, 1, "")

ID = {p[0]: i for i, p in enumerate(params)}
del pages["_decl"]

# ---- pages ---------------------------------------------------------------------------------------------------------------
page("SHORTZ")
col("BOARD"); put("damage", "clock", "starve", "tap")
col("CHIP A"); put("achip", "ak1", "ak2", "cutoff")
col("CHIP B"); put("bchip", "bk1", "bk2", "mix")
col("CONTACTS"); put("cx", "cy", "cdepth", "volume")

page("CHIPS")
col("CHIP A"); put("achip", "atune", "ak1", "ak2")
col("CHIP B"); put("bchip", "btune", "bk1", "bk2")
col("TOGETHER"); put("alvl", "blvl", "mix", "mixamt")
col("KEYS"); put("voices", "glide", "brange", "seed")


def bendcol(a, b):
    put(a + "_on", a, b + "_on", b)


page("BENDS 1")
col("CLOCK"); bendcol("clock", "drift")
col("BUS"); bendcol("addr", "data")
col("CONVERTER"); bendcol("dac", "csel")
col("WIRES"); bendcol("sync", "taps")

page("BENDS 2")
col("MEMORY"); bendcol("loop", "refr")
col("FAILURE"); bendcol("rot", "crash")
col("POWER"); bendcol("starve", "hum")
col("LOGIC"); bendcol("stick", "scram")

page("BENDS 3")
col("FEEDBACK"); put("tap_on", "tap", "tapto", "intune")
col("HOW"); put("addrm", "datam", "lstart", "heal_t")
col("SEQUENCE"); put("steps", "srate", "slen", "damage")
col("CONTACT"); put("cx", "cy", "cdepth", "volume")

page("PATCH")
col("CABLE 1-4"); put(*["p%d_to" % i for i in range(1, 5)])
col("CABLE 5-8"); put(*["p%d_to" % i for i in range(5, 9)])
col("DEPTH 1-4"); put(*["p%d_amt" % i for i in range(1, 5)])
col("DEPTH 5-8"); put(*["p%d_amt" % i for i in range(5, 9)])

for tab, first in (("STEPS 1-8", 1), ("STEPS 9-16", 9)):
    page(tab)
    for half in (0, 4):
        n = first + half
        col("AMOUNT %d-%d" % (n, n + 3)); put(*["s%d_amt" % i for i in range(n, n + 4)])
        col("BEND %d-%d" % (n, n + 3)); put(*["s%d_bend" % i for i in range(n, n + 4)])

page("OUT")
col("FILTER"); put("cutoff", "reso", "ftype", "fenv")
col("ENVELOPE"); put("att", "dec", "sus", "rel")
col("ECHO"); put("etime", "efb", "emix", "cone")
col("ROOM"); put("rsize", "rmix", "width", "volume")

TABS = [("SHORTZ", 0, 0), ("CHIPS", 1, 0), ("BENDS 1", 2, 0), ("BENDS 2", 2, 1), ("BENDS 3", 2, 2), ("PATCH", 3, 0),
        ("STEPS 1-8", 4, 0), ("STEPS 9-16", 4, 1), ("OUT", 5, 0)]
KEYS = ["k_zap", "k_heal", "k_reset", "k_undo"]


def generate():
    path = root / "plugin.json"
    p = json.loads(path.read_text(encoding="utf-8"))
    p.update(name="Shortz", manufacturer="GreasyCratez", author="GreasyCratez", kind="instrument", version=VERSION, uid=UID, category="Synth",
             license="MIT", url="https://greasy.wtf/cratez", description=DESCRIPTION)
    path.write_text(json.dumps(p, indent=2) + "\n", encoding="utf-8")
    assert len(ID) == len(params) and len({q[1] for q in params}) == len(params), "names must be unique"
    src = ["// Written by tools/panel.py: do not edit. The order and the ids are permanent.", "#pragma once",
           '#include "mpc_plugin.h"', "#include <array>", "namespace sz {",
           "enum Param { " + ", ".join("p_" + a[0] for a in params) + ", Count };",
           "constexpr int kSound = %d, kChips = %d, kBends = %d, kSections = %d, kSources = %d, kInputs = %d, kLamps = 8;" % (
               SOUND, len(CHIPS), len(BENDS), len(SECTIONS), len(SOURCES), len(INPUTS)),
           "enum Bend { " + ", ".join("b_" + b[0] for b in BENDS) + " };",
           "constexpr int kBendSection[kBends] = {" + ", ".join(str(SECTIONS.index(b[5])) for b in BENDS) + "};",
           "constexpr int kBendOnParam[kBends] = {" + ", ".join("p_%s_on" % b[0] for b in BENDS) + "};",
           "constexpr int kBendParam[kBends] = {" + ", ".join("p_%s" % b[0] for b in BENDS) + "};",
           "constexpr const char* kKnobName[kChips][2] = {" + ", ".join('{"%s","%s"}' % k for k in KNOBS) + "};",
           "typedef std::array<float, Count> Patch;",
           "inline mpc::Param descriptor(int i) {", "    switch (i) {"]
    for i, (pid, name, v, lo, hi, u, k, c, dec) in enumerate(params):
        a = '%s,%s,%s,""' % (lo, hi, v)
        if k in ("float", "log"):
            a += ",%d" % dec
        if k == "bool":
            a = "true" if v else "false"
        if k == "choice":
            a = "{" + ",".join(json.dumps(t) for t in c) + "}," + str(v)
        src.append('    case %d: return mpc::%sParam("%s","%s",%s);' % (i, k, pid, name, a))
    src += ["    default: return {};", "    }", "}",
            "constexpr const char* kUnit[] = {" + ",".join('"%s"' % p[5] for p in params) + "};",
            "constexpr int kDecimals[] = {" + ",".join("%d" % p[8] for p in params) + "};", "}"]
    (root / "src/sz_params.h").write_text("\n".join(src) + "\n", encoding="utf-8")
    # every sound control is on a page
    used = {i for t, _, _ in TABS for _, c in pages[t] for i in c}
    missing = [q[0] for i, q in enumerate(params[:SOUND]) if i not in used and q[0] not in KEYS and not q[0].startswith("lock_") and q[0] != "latch"]
    assert not missing, "on no page: %s" % missing
    for t, _, _ in TABS:
        for c in pages[t]:
            assert len(c[1]) == 4, (t, c[0])
    print("panel: %d parameters (%d sound + %d display), %d pages" % (len(params), SOUND, len(params) - SOUND, len(TABS)))


if __name__ == "__main__":
    generate()
