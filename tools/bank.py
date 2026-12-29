"""Factory programs of GreasyCratez Shortz -> src/sz_bank.h.

    python tools/bank.py              writes the bank with the level trims of tools/bank_levels.json (if there is one)
    python tools/bank.py --no-level   writes it without trims (what tests/probe --level measures)

A program is the panel's defaults plus changes. Eight are clean, one per chip; forty are bent. All names and settings are our own.
"""
import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import panel  # noqa: E402

P = {p[0]: p for p in panel.params}


def chips(a, k1=50, k2=25, b=None, bk1=50, bk2=25, bl=70, **more):
    d = {"achip": panel.CHIPS.index(a), "ak1": k1, "ak2": k2}
    if b:
        d.update(bchip=panel.CHIPS.index(b), bk1=bk1, bk2=bk2, blvl=bl)
    d.update(more)
    return d


def env(a, d, s, r):
    return {"att": a, "dec": d, "sus": s, "rel": r}


def mix(name, amt=40):
    return {"mix": panel.MIXES.index(name), "mixamt": amt}


def bend(**kw):
    out = {}
    for k, v in kw.items():
        out[k] = v
        out[k + "_on"] = 1
    return out


def cable(src, dst, amt=50):
    n = panel.SOURCES.index(src) + 1
    return {"p%d_to" % n: panel.INPUTS.index(dst), "p%d_amt" % n: amt}


def steps(rate, *throws):
    d = {"steps": 1, "srate": panel.RATES.index(rate), "slen": len(throws)}
    for i, t in enumerate(throws, 1):
        if t:
            d["s%d_bend" % i] = panel.STEPBENDS.index(t[0])
            d["s%d_amt" % i] = t[1]
    return d


def pr(name, *parts, **kw):
    d = {}
    for p in parts:
        d.update(p)
    d.update(kw)
    return (name, d)


PROGRAMS = [
    # ----- clean: one chip each
    pr("Clean Pulse", chips("Pulse", 20, 0), env(2, 500, 70, 160)),
    pr("Clean Oper", chips("Oper", 45, 35), env(2, 900, 45, 500), rmix=18),
    pr("Clean Table", chips("Table", 45, 20), env(40, 900, 80, 500), rmix=18, width=60),
    pr("Clean Phase", chips("Phase", 70, 30), env(2, 700, 55, 250)),
    pr("Clean Talk", chips("Talk", 0, 30), env(8, 800, 90, 200), rmix=12),
    pr("Clean Toy Flute", chips("Rom", 0, 0), env(10, 800, 90, 250), rmix=20, cone=35),
    pr("Clean Pluck", chips("Pluck", 30, 60), env(1, 3000, 100, 900), rmix=14),
    pr("Clean Organ", chips("Add", 55, 40), env(4, 300, 100, 120), rmix=16),
    # ----- bent: the keyboard that was opened
    pr("Soldered Wrong", chips("Pulse", 30, 0, "Table", 70, 30), bend(addr=45), env(2, 600, 70, 200)),
    pr("Low Battery Lullaby", chips("Rom", 0, 25, "Add", 40, 30, 40), bend(starve=55, drift=14), env(12, 900, 80, 700), rmix=22, cone=60),
    pr("Dying Toy Dog", chips("Rom", 34, 40), bend(starve=82, clock=-18), env(2, 700, 80, 250), cone=55),
    pr("Barking Lines", chips("Rom", 34, 0, "Talk", 60, 40, 50), bend(data=50, scram=40), env(2, 500, 60, 200), datam=2),
    pr("Half Speed Choir", chips("Talk", 66, 15, "Talk", 40, 20, 60), bend(clock=-24), env(120, 900, 90, 900), btune=7, rmix=30, width=80),
    pr("Overclock Lead", chips("Phase", 80, 10, "Pulse", 40, 0, 40), bend(clock=30, tap=18), env(2, 400, 70, 150), voices=0, glide=25, emix=22),
    pr("Crossed Wires Bass", chips("Phase", 85, 40, "Pulse", 10, 0, 50), bend(addr=30), env(2, 500, 55, 120), atune=-12, btune=-12, addrm=2, cutoff=2600, fenv=30, reso=35, voices=0),
    pr("Bus Fight", chips("Oper", 60, 30, "Table", 30, 40), mix("Fight", 70), bend(data=25), env(2, 700, 60, 300)),
    pr("Ring of Solder", chips("Table", 20, 30, "Oper", 30, 55), mix("Ring", 75), bend(refr=35), env(5, 1200, 50, 900), btune=7, rmix=26),
    pr("Cross Talk", chips("Phase", 40, 20, "Add", 70, 30), mix("Cross FM", 45), bend(drift=35), env(2, 900, 60, 500), btune=12, emix=18),
    pr("Every Other Key", chips("Pluck", 40, 80, "Oper", 40, 65, 80), mix("Swap"), bend(csel=20), env(1, 2000, 80, 700), emix=25),
    pr("Stuck Syllable", chips("Talk", 14, 45), bend(loop=55), env(2, 600, 90, 200), lstart=30, emix=20),
    pr("Held Line Harp", chips("Pluck", 25, 90, "Pluck", 45, 40, 60), bend(loop=60, taps=30), env(1, 4000, 100, 1500), btune=12, rmix=24, width=70),
    pr("Broken Music Box", chips("Add", 80, 75, "Pluck", 70, 100, 50), bend(scram=45, rot=35, clock=12), env(1, 900, 0, 900), btune=12, rmix=30, emix=25),
    pr("Rotten Piano", chips("Rom", 67, 10), bend(rot=70, refr=25), env(1, 3000, 70, 500), cone=40, rmix=20),
    pr("Ladder Missing Rungs", chips("Add", 70, 10, "Table", 55, 0, 50), bend(dac=75), env(2, 800, 70, 300)),
    pr("Chip Roulette", chips("Pulse", 45, 0, "Talk", 80, 50, 70), bend(csel=55), env(2, 700, 80, 250), emix=18),
    pr("Sync Shorted", chips("Pulse", 15, 0, "Phase", 60, 0, 50), bend(sync=45), cable("Envelope", "Filter", 40), env(2, 700, 50, 250), cutoff=1800, voices=0, glide=20),
    pr("Sweeping Short", chips("Table", 60, 0), bend(sync=30, tap=25), cable("Blink", "Tune A", 8), env(2, 900, 70, 400), emix=20),
    pr("Metal Noise Garden", chips("Pulse", 50, 70, "Pluck", 20, 100, 60), bend(taps=90, refr=20), env(1, 900, 30, 600), rmix=30, width=80),
    pr("Tap on the Output", chips("Oper", 30, 20), bend(tap=55), env(2, 900, 70, 400), emix=25, efb=55),
    pr("Feedback Clock", chips("Table", 25, 15, "Pulse", 30, 0, 45), bend(tap=45), env(2, 900, 70, 400), tapto=1),
    pr("Mains Hum Organ", chips("Add", 45, 20, "Add", 70, 80, 45), bend(hum=60, starve=20), env(8, 300, 100, 200), btune=12, cone=55, rmix=20),
    pr("Frozen Fingers", chips("Phase", 55, 60, "Oper", 35, 45, 50), bend(stick=65), env(2, 600, 40, 300), rmix=24, emix=16),
    pr("Wrong Note Table", chips("Pulse", 35, 0, "Rom", 67, 20, 60), bend(scram=75), env(1, 700, 40, 250), emix=30, etime=1),
    pr("Crash Toy", chips("Rom", 0, 30, "Pulse", 25, 10, 50), bend(crash=35, data=15), env(2, 600, 80, 200), heal_t=1.4, cone=45),
    pr("Flickering Ghost", chips("Table", 80, 45, "Add", 30, 50, 55), bend(refr=65, drift=25), env(300, 1500, 85, 1800), rmix=40, emix=22, width=90),
    pr("Brownout Drums", chips("Rom", 100, 20), bend(starve=78, rot=25), env(1, 2000, 100, 300), cone=30),
    pr("Toy Drum Short", chips("Rom", 100, 50, "Pulse", 50, 100, 25), bend(addr=40, taps=60), env(1, 500, 40, 120)),
    pr("Kick and Spit", chips("Rom", 100, 0), bend(data=45, clock=-12), env(1, 2000, 100, 200), datam=1),
    pr("Seasick Keys", chips("Add", 60, 30, "Phase", 30, 20, 50), cable("Blink", "Clock", 14), cable("Noise", "Tune B", 6), env(4, 900, 70, 400), emix=15),
    pr("Patched Robot", chips("Talk", 90, 55, "Pulse", 30, 0, 45), cable("Chip B", "Filter", 70), cable("Envelope", "Address", 35), env(2, 500, 80, 200), mixamt=60, cutoff=2200, reso=55),
    pr("Self Modulator", chips("Oper", 25, 50, "Table", 40, 10), cable("Chip A", "Tune B", 35), cable("Chip B", "Address", 30), env(2, 1500, 70, 700), rmix=25),
    pr("Sixteen Shorts", chips("Pulse", 25, 0, "Phase", 75, 50, 60), steps("1/16", ("Address", 70), None, ("Data", 40), ("Clock", 35), None, ("Ladder", 80), None, ("Loop", 55),
                                                                           ("Address", 40), None, ("Tap", 50), None, ("Sync Short", 60), None, ("Clock", 70), ("Noise Taps", 90)), env(2, 400, 50, 120), btune=-12, emix=18),
    pr("Clock Stairs", chips("Table", 35, 20, "Add", 70, 20, 60), steps("1/8", ("Clock", 50), ("Clock", 37), ("Clock", 75), ("Clock", 25), ("Clock", 62), ("Clock", 12), ("Clock", 100), ("Clock", 44)), env(3, 700, 70, 300), rmix=18),
    pr("Stutter Pattern", chips("Talk", 75, 60, "Rom", 67, 10, 50), steps("1/8", ("Loop", 75), None, ("Loop", 40), ("Starve", 90), None, ("Loop", 90), ("Refresh", 80), None), env(2, 900, 90, 200), lstart=45),
    pr("Arcade Funeral", chips("Pulse", 70, 15, "Pulse", 20, 0, 60), bend(clock=-32, hum=20), env(3, 1200, 60, 900), btune=-12, voices=1, emix=30, etime=4, efb=55, cone=50),
    pr("Screaming Board", chips("Phase", 100, 0, "Oper", 80, 70, 70), mix("Ring", 50), bend(tap=70, sync=55, dac=35), env(2, 900, 80, 300), cutoff=7000, reso=45, emix=18),
    pr("Kitchen Sink", chips("Rom", 0, 40, "Table", 90, 60, 60), bend(clock=-10, addr=25, data=20, rot=35, drift=20), cable("Blink", "Loop", 30), env(3, 900, 70, 600), rmix=28, emix=20),
    pr("Heal Me", chips("Talk", 100, 30, "Pluck", 30, 70, 60), bend(crash=25, stick=30, scram=30, refr=30), env(3, 1500, 70, 700), heal_t=2.0, rmix=24),
]


def resolve(d):
    vals = {}
    for q, v in d.items():
        assert q in P, q
        lo, hi = P[q][3], P[q][4]
        assert lo <= v <= hi, (q, v)
        vals[q] = v
    return vals


def main():
    lev = HERE / "bank_levels.json"
    trims = json.loads(lev.read_text()) if lev.exists() and "--no-level" not in sys.argv else {}
    names = [e[0] for e in PROGRAMS]
    assert len(names) == 48 and len(set(names)) == 48 and all(len(n) <= 20 for n in names), (len(names), [n for n in names if len(n) > 20])
    out = ["// Generated by tools/bank.py - do not hand-edit.", "#pragma once", '#include "sz_params.h"', "", "namespace sz {",
           "struct ProgramValue { int id; float v; };", "struct Program { const char* name; const ProgramValue* set; int count; };"]
    rows = []
    for n, (name, d) in enumerate(PROGRAMS):
        try:
            vals = resolve(d)
        except AssertionError as e:
            raise SystemExit("%s: %s" % (name, e))
        vals["volume"] = max(-30.0, min(6.0, round(-6.0 + trims.get(name, 0.0), 1)))
        vals.setdefault("seed", 7 + n * 13)
        out.append("constexpr ProgramValue kSet%d[] = {%s};" % (n, ", ".join("{p_%s, %.3ff}" % (k, v) for k, v in vals.items())))
        rows.append('    {"%s", kSet%d, %d},' % (name, n, len(vals)))
    out += ["constexpr Program kPrograms[] = {"] + rows + ["};", "constexpr int kProgramCount = %d;" % len(rows), "} // namespace sz"]
    (HERE.parent / "src/sz_bank.h").write_text("\n".join(out) + "\n", encoding="utf-8")
    print("bank: %d programs, %d trims" % (len(rows), len(trims)))


if __name__ == "__main__":
    main()
