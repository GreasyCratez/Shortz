#!/usr/bin/env python3
"""Turns every Q-Linked parameter of the real library while keys are played (the shared qlink_check plays no notes).
Run after tools/build_all.py:  python tools/qlink_notes.py [parameter name or index ...]"""
import json, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE.parents[1] / "tools"))
sys.path.insert(0, str(HERE / "tools"))
import build as sdk_build

exe = HERE / "build" / "qlink_notes.exe"
subprocess.run(sdk_build.find_zig(None) + ["c++", "-O2", "-std=c++17", "-I", str(HERE.parents[1] / "framework"),
               str(HERE / "tools" / "qlink_notes.cpp"), "-o", str(exe)], check=True)
params = json.loads((HERE / "build" / "params.json").read_text(encoding="utf8"))["params"]
by = {p["name"]: p for p in params}
used = {v for page in json.loads((HERE / "skins" / "Q-Links.json").read_text(encoding="utf8"))["Screen Mode Q-Links"]["map"]
        for v in page["Q-Links"].values() if v >= 0}

import panel  # noqa: E402

ALLOW = {}
IDS = [p[0] for p in panel.params]


def value(pid, v):
    """'12=0.5': a number from 0 to 1, or the text of a choice."""
    p = params[IDS.index(pid)]
    return "%d=%.5f" % (p["index"], p["choices"].index(v) / (len(p["choices"]) - 1) if isinstance(v, str) else v)


def around(pid):
    """What has to be set before this parameter can be heard."""
    two = {"blvl": 0.8}
    if pid in ("btune", "bk1", "bk2", "bchip"):
        return two
    if pid in ("mix", "mixamt"):
        return dict(two, mix="Ring") if pid == "mixamt" else two
    if pid.endswith("_on") and pid[:-3] in IDS:
        w = {pid[:-3]: 0.8}
        return dict(w, blvl=0.8) if pid[:-3] in ("data", "csel") else w
    m = re.match(r"s(\d+)_(bend|amt)$", pid)
    if m:
        other = {"s%s_amt" % m[1]: 0.9} if m[2] == "bend" else {"s%s_bend" % m[1]: "Starve"}
        return dict(other, steps=1.0)
    if pid in ("steps", "srate", "slen"):
        w = {"s%d_bend" % i: "Starve" for i in (1, 6, 11)}
        w.update({"s%d_amt" % i: 0.9 for i in (1, 6, 11)})
        w["steps"] = 1.0
        w.pop(pid, None)
        return w
    m = re.match(r"p(\d)_(to|amt)$", pid)
    if m:
        w = dict(two, cx=0.8, cy=0.2, cdepth=0.0)
        w.update({"p%s_amt" % m[1]: 0.95} if m[2] == "to" else {"p%s_to" % m[1]: "Tune A"})
        return w
    table = {"data": two, "csel": two, "seed": {"addr": 0.6}, "lstart": {"loop": 0.6}, "addrm": {"addr": 0.7}, "datam": {"data": 0.8, "blvl": 0.8},
             "tapto": {"tap": 0.7}, "heal_t": {"crash_on": 1.0, "crash": 0.6}, "crash": {"crash_on": 1.0, "heal_t": 0.0}, "intune": {"clock": 0.3},
             "cdepth": {"cx": 0.9, "cy": 0.6}, "damage": {"clock": 0.3, "starve": 0.6}, "reso": {"cutoff": 0.5}, "ftype": {"cutoff": 0.5},
             "fenv": {"cutoff": 0.4}, "etime": {"emix": 0.8}, "efb": {"emix": 0.8}, "rsize": {"rmix": 0.8}, "glide": {"voices": "Mono"}}
    return table.get(pid, {})


def job(p):
    r = subprocess.run([str(exe), str(HERE / "build" / "native" / "shortz.dll"), str(p["index"])] +
                       [value(k, v) for k, v in around(IDS[p["index"]]).items()], capture_output=True, text=True)
    return r.returncode, r.stdout.strip() or "LOOK  %s: no answer (exit %d)" % (p["name"], r.returncode)


todo = [p for p in params if p["index"] in used and (len(sys.argv) < 2 or p["name"] in sys.argv[1:] or str(p["index"]) in sys.argv[1:])]
look = 0
with ThreadPoolExecutor(2) as pool:
    for code, text in pool.map(job, todo):
        why = ALLOW.get(next((k for k in ALLOW if " %s " % k in text), "")) if "NOWHERE" not in text else None
        print(text + (" (allowed: %s)" % why if code and why else ""), flush=True)
        look += code != 0 and not why
print("qlink_notes: %d of %d to look at" % (look, len(todo)))
sys.exit(1 if look else 0)
