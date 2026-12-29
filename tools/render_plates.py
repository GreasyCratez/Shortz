"""Shortz's panel, rendered in Blender (Cycles): the opened toy keyboard.

    python tools/panel_paint.py
    blender -b -P tools/render_plates.py -- --all [--draft]
    blender -b -P tools/render_plates.py -- --page SHORTZ [--page PATCH ...]

Writes tools/chassis/plate_<page>.png, platelit_<page>.png (switches on, keys down) and pointer.json. The normal build never runs
Blender; the plates are checked in. Scene helpers from our Ladderz bake. All geometry is original.
"""
import json
import math
import random
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import panel_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
RUN_ALL = "--all" in ARGS
PAGES_TO_RENDER = G.PAGES if RUN_ALL else [b for a, b in zip(ARGS, ARGS[1:]) if a == "--page"]
OUT = TOOLS / "chassis"
T = math.radians(G.TILT)
ST, CT = math.sin(T), math.cos(T)
Z = G.PANEL_Z
EXPOSURE = 0.0


def wx(px):
    return (px - G.W / 2.0) / G.PPU


def wy(py, z):
    return ((G.H / 2.0 - py) / G.PPU - z * ST) / CT


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


def setup_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 48 if DRAFT else 192
    scene.cycles.use_denoising = True
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
            if any(dev.type == backend for dev in prefs.devices):
                for dev in prefs.devices:
                    dev.use = dev.type == backend
                scene.cycles.device = "GPU"
                break
        except (TypeError, RuntimeError):
            continue
    scene.render.resolution_x, scene.render.resolution_y = G.W, G.H
    scene.render.resolution_percentage = 100
    scene.render.image_settings.color_mode = "RGB"
    scene.world = bpy.data.worlds.new("Warm studio")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.18, 0.17, 0.19, 1)
    scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.55
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = EXPOSURE
    return scene


def material(name, color, metal=0.0, rough=0.4, coat=0.0, spec=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.10
    if spec is not None:
        p.inputs["Specular IOR Level"].default_value = spec
    return m


def grain(m, scale, strength):
    nt = m.node_tree
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = scale
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = 0.01
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], nt.nodes["Principled BSDF"].inputs["Normal"])
    return m


def projected(m, picture, x0, y0, w, h, z, top_only=None, emit=0.0):
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (G.PPU / w, G.PPU * CT / h, 1)
    mp.inputs["Location"].default_value = ((G.W / 2.0 - x0) / w, 1.0 - (G.H / 2.0 - y0) / h + z * ST * G.PPU / h, 0)
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(str(OUT / picture))
    tex.extension = "EXTEND"
    tex.interpolation = "Cubic"
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
    out = tex.outputs["Color"]
    if top_only is not None:
        sep = nt.nodes.new("ShaderNodeSeparateXYZ")
        top = nt.nodes.new("ShaderNodeMapRange")
        top.inputs["From Min"].default_value, top.inputs["From Max"].default_value = 0.55, 0.90
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.inputs["A"].default_value = (*top_only, 1)
        nt.links.new(geo.outputs["Normal"], sep.inputs["Vector"])
        nt.links.new(sep.outputs["Z"], top.inputs["Value"])
        nt.links.new(top.outputs["Result"], mix.inputs["Factor"])
        nt.links.new(out, mix.inputs["B"])
        out = mix.outputs["Result"]
    nt.links.new(out, bsdf.inputs["Base Color"])
    if emit:
        nt.links.new(out, bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = emit
    return m


def finish(o, name, mat, bevel=0.0, segments=4):
    o.name = name
    o.data.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Rolled edge", "BEVEL")
        mod.width, mod.segments = bevel, segments
        normal = o.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return o


def box(name, loc, dims, mat, bevel=0.03, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def slab(name, x0, y0, x1, y1, z1, h, mat, bevel=0.03, segments=4):
    ya, yb = wy(y0, z1), wy(y1, z1)
    return box(name, (wx((x0 + x1) / 2.0), (ya + yb) / 2.0, z1 - h / 2.0),
               ((x1 - x0) / G.PPU, ya - yb, h), mat, bevel, segments)


def lathe(scene, name, x, y, z0, profile, mat, flutes=0, depth=0.0, seg=200):
    bm = bmesh.new()
    loops = []
    for zf, rf, kw in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            g = (0.5 - 0.5 * math.cos(flutes * a)) ** 1.6 if flutes else 0.0
            r = rf * (1.0 - depth * kw * g)
            loop.append(bm.verts.new((r * math.cos(a), r * math.sin(a), zf)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    bm.faces.new(loops[-1])
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    scene.collection.objects.link(o)
    me.materials.append(mat)
    return o




def shell(scene, poly, mat):
    """The cream shell with the jagged opening cut out of it."""
    bm = bmesh.new()
    def ring(pts):
        vs = [bm.verts.new((wx(x), wy(y, Z), Z)) for x, y in pts]
        return [bm.edges.new((vs[i], vs[(i + 1) % len(vs)])) for i in range(len(vs))]
    edges = ring([(-60, -60), (G.W + 60, -60), (G.W + 60, G.H + 90), (-60, G.H + 90)]) + ring(poly)
    bmesh.ops.triangle_fill(bm, edges=edges, use_beauty=True, use_dissolve=False)
    ext = bmesh.ops.extrude_face_region(bm, geom=list(bm.faces))
    bmesh.ops.translate(bm, vec=(0, 0, -0.14), verts=[v for v in ext["geom"] if isinstance(v, bmesh.types.BMVert)])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new("Shell")
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new("Shell", me)
    scene.collection.objects.link(o)
    me.materials.append(mat)
    mod = o.modifiers.new("Edge", "BEVEL")
    mod.width, mod.segments, mod.limit_method, mod.angle_limit = 0.018, 2, "ANGLE", math.radians(40)
    return o


def tube(scene, pts, radius, mat):
    """A wire through panel points (px, py, height)."""
    cu = bpy.data.curves.new("Wire", "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = radius
    cu.bevel_resolution = 5
    sp = cu.splines.new("BEZIER")
    sp.bezier_points.add(len(pts) - 1)
    for b, (px, py, z) in zip(sp.bezier_points, pts):
        b.co = (wx(px), wy(py, z), z)
        b.handle_left_type = b.handle_right_type = "AUTO"
    o = bpy.data.objects.new("Wire", cu)
    scene.collection.objects.link(o)
    cu.materials.append(mat)
    return o


def render_page(page_name, lit=False):
    scene = setup_scene()
    plastics = {}

    def plastic(c, rough=0.3, emit=0.0):
        key = (c, rough, emit)
        if key not in plastics:
            m = material("Plastic %d %d %d" % c, srgb(c), 0.0, rough, 0.25, 0.45)
            if emit:
                p = m.node_tree.nodes["Principled BSDF"]
                p.inputs["Emission Color"].default_value = (*srgb(c), 1)
                p.inputs["Emission Strength"].default_value = emit
            plastics[key] = m
        return plastics[key]

    nickel = material("Nickel", (0.66, 0.66, 0.64), 1.0, 0.28)
    brass = material("Brass", (0.56, 0.40, 0.14), 1.0, 0.34)
    black = material("Black", (0.008, 0.008, 0.009), 0.0, 0.32, 0.2, 0.5)
    dark = material("Slot", (0.002, 0.002, 0.003), 0.0, 0.8)
    glass = material("Glass", (0.003, 0.012, 0.008), 0.0, 0.3, 0.0, 0.12)
    solder = material("Solder", (0.62, 0.64, 0.66), 1.0, 0.22)

    def disc(name, px, py, z, profile, mat, seg=64, flutes=0, depth=0.0):
        return lathe(scene, name, wx(px), wy(py, z), z, profile, mat, flutes=flutes, depth=depth, seg=seg)

    def screw(px, py, z=Z, r=0.085):
        disc("Screw", px, py, z, [(0, r, 0), (0.02, r, 0), (0.038, 0.8 * r, 0), (0.042, 0.01, 0)], nickel, 32)
        x, y = wx(px), wy(py, z)
        for turn in (0, 90):
            b = box("Cross", (x, y, z + 0.042), (1.25 * r, 0.2 * r, 0.012), dark, 0)
            b.rotation_euler = (0, 0, math.radians(turn + 27))

    R, KH = G.KNOB_R, G.KNOB_H

    def knob(px, py, colour):
        h = KH
        disc("Skirt", px, py, BZ, [(0, 0.98 * R, 0), (0.05 * h, R, 0), (0.22 * h, 0.96 * R, 0), (0.26 * h, 0.80 * R, 0)], black, 96)
        disc("Grip", px, py, BZ, [(0.22 * h, 0.80 * R, 1), (0.92 * h, 0.74 * R, 1), (1.0 * h, 0.68 * R, 0.3), (1.03 * h, 0.58 * R, 0), (1.04 * h, 0.01 * R, 0)],
             plastic(colour, 0.33), 240, flutes=18, depth=0.11)

    def window(q):
        x0, y0, x1, y1 = q
        slab("Glass", x0, y0, x1, y1, BZ + 0.020, 0.03, glass, 0)
        b = 3
        for a in ((x0 - b, y0 - b, x1 + b, y0), (x0 - b, y1, x1 + b, y1 + b), (x0 - b, y0, x0, y1), (x1, y0, x1 + b, y1)):
            slab("Bezel", *a, BZ + 0.05, 0.06, black, 0.010, 3)

    def toggle(px, py):
        """A bat toggle, thrown down when off and up when lit, with its own little lamp."""
        tx, ly = px - 20, py
        disc("Nut", tx, ly, BZ, [(0, 0.16, 0), (0.04, 0.16, 0), (0.05, 0.15, 0), (0.05, 0.10, 0)], nickel, 6)
        disc("Bush", tx, ly, BZ, [(0.04, 0.095, 0), (0.09, 0.095, 0), (0.105, 0.08, 0), (0.105, 0.01, 0)], nickel, 40)
        bat = disc("Bat", tx, ly, BZ + 0.08, [(0, 0.035, 0), (0.10, 0.045, 0), (0.24, 0.072, 0), (0.29, 0.066, 0), (0.31, 0.01, 0)], nickel, 40)
        bat.rotation_euler = (math.radians(-38 if lit else 38), 0, 0)
        disc("Lamp seat", px + 26, ly, BZ, [(0, 0.13, 0), (0.05, 0.13, 0), (0.065, 0.11, 0), (0.05, 0.085, 0)], nickel, 48)
        led = plastic((110, 255, 90), 0.15, 1.6) if lit else plastic((34, 66, 36), 0.12)
        disc("LED", px + 26, ly, BZ, [(0.04, 0.085, 0), (0.09, 0.08, 0), (0.12, 0.055, 0), (0.135, 0.01, 0)], led, 40)

    def key(q, colour, emit=0.0):
        x0, y0, x1, y1 = q
        top = Z + (0.05 if lit else 0.13)
        slab("Key well", x0 - 3, y0 - 3, x1 + 3, y1 + 4, Z + 0.006, 0.02, dark, 0)
        slab("Key", x0, y0, x1, y1, top, top - Z + 0.02, plastic(colour, 0.34, emit if lit else 0.0), 0.04, 5)

    BZ = G.BOARD_Z
    face = projected(material("Shell", srgb(G.CREAM), 0.0, 0.40, 0.15, 0.35), G.plate(page_name, "print"), 0, 0, G.W, G.H, Z, top_only=srgb(G.CREAM))
    board = projected(material("Board", srgb(G.BOARD), 0.0, 0.46, 0.2, 0.3), G.plate(page_name, "print"), 0, 0, G.W, G.H, BZ, top_only=srgb(G.BOARD))
    shell(scene, G.cutout(page_name), face)
    slab("Board", 20, 50, G.W - 20 if page_name != "SHORTZ" else 876, G.H + 20, BZ, 0.1, board, 0)
    slab("Under", -100, -100, G.W + 100, G.H + 120, 0.10, 0.3, dark, 0)

    for sx, sy in ((14, 14), (G.W - 14, 14), (14, G.H - 16), (G.W - 14, G.H - 16)):
        screw(sx, sy)
    # header lamps (dark: the lit state is drawn by the skin)
    for lx in G.LAMP_X:
        disc("Seat", lx, G.LAMP_Y, Z, [(0, 0.135, 0), (0.04, 0.135, 0), (0.055, 0.115, 0), (0.04, 0.095, 0)], nickel, 48)
        disc("Dome", lx, G.LAMP_Y, Z, [(0.03, 0.095, 0), (0.08, 0.09, 0), (0.115, 0.06, 0), (0.13, 0.01, 0)], plastic((70, 26, 22), 0.1), 40)

    # small chips soldered in the free corners of the board
    def dip(px, py, w, h):
        slab("Chip", px - w / 2, py - h / 2, px + w / 2, py + h / 2, BZ + 0.09, 0.08, black, 0.012, 2)
        for k in range(int(w // 9)):
            x = px - w / 2 + 6 + 9 * k
            for y in (py - h / 2 - 3, py + h / 2 + 3):
                slab("Leg", x - 2, y - 3, x + 2, y + 3, BZ + 0.03, 0.03, solder, 0)

    rnd = random.Random(sum(map(ord, page_name)) + 5)
    cols = G.columns(page_name)
    # coloured wires: along the top and bottom of the board and down between columns, solder at the ends
    spans = []
    for n in range(6):
        x = rnd.uniform(600 if page_name == "PATCH" else 60, (640 if page_name == "SHORTZ" else 1000))
        spans.append([(x, 612, BZ), (x + rnd.uniform(20, 70), 626, BZ + 0.16), (x + rnd.uniform(90, 190), 611, BZ)])
    for c in range(1, len(cols)):
        x = cols[c][1][0] - 3
        y = rnd.uniform(100, 420)
        spans.append([(x - 3, y, BZ), (x + rnd.uniform(5, 14), y + 45, BZ + 0.09), (x - rnd.uniform(5, 14), y + 105, BZ + 0.09), (x + 2, y + rnd.uniform(140, 190), BZ)])
    for i, pts in enumerate(spans):
        col_ = G.WIRES[(i + len(page_name)) % len(G.WIRES)]
        tube(scene, pts, 0.026, plastic(col_, 0.35))
        for px, py, z in (pts[0], pts[-1]):
            disc("Solder", px, py, BZ, [(0, 0.062, 0), (0.025, 0.05, 0), (0.055, 0.022, 0), (0.06, 0.005, 0)], solder, 32)

    for c in range(1, len(cols)):
        if page_name != "SHORTZ":
            dip(cols[c][1][0] - 3, 82 if c % 2 else 86, 40, 16)
    for c, (_, _, items) in enumerate(cols):
        for i, cell in items:
            p = G.parts(cell)
            if G.kind(i) == "switch":
                toggle(p["knob"][0], p["knob"][1] + 6)
                window(p["window"])
            else:
                knob(p["knob"][0], p["knob"][1] + 3, G.CAPS[c % 4])
                window(p["window"])

    if page_name == "SHORTZ":
        x0, y0, x1, y1 = G.PAD
        slab("Pad bed", x0 - 10, y0 - 10, x1 + 10, y1 + 10, Z + 0.02, 0.05, black, 0.03, 4)
        mid = (x0 + x1) / 2
        slab("Spine L", x0, y0, x0 + 16, y1, Z + 0.055, 0.05, brass, 0.012, 3)
        slab("Spine R", x1 - 16, y0, x1, y1, Z + 0.055, 0.05, brass, 0.012, 3)
        for n in range(8):
            y = y0 + 6 + n * (y1 - y0 - 12) / 8
            slab("Finger L", x0 + 10, y, x1 - 40, y + 13, Z + 0.052, 0.045, brass, 0.012, 3)
            slab("Finger R", x0 + 40, y + 18, x1 - 10, y + 31, Z + 0.052, 0.045, brass, 0.012, 3)
        for sx, sy in ((x0 - 3, y0 - 3), (x1 + 3, y0 - 3), (x0 - 3, y1 + 3), (x1 + 3, y1 + 3)):
            screw(sx, sy, Z + 0.02, 0.05)
        # the arcade button
        x0, y0, x1, y1 = G.ZAP_BOX
        cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
        disc("Ring", cx, cy, Z, [(0, 0.66, 0), (0.07, 0.65, 0), (0.12, 0.60, 0), (0.12, 0.53, 0), (0.05, 0.50, 0)], nickel, 96)
        drop = 0.07 if lit else 0.0
        disc("Button", cx, cy, Z - drop, [(0.04, 0.50, 0), (0.17, 0.49, 0), (0.24, 0.43, 0), (0.285, 0.25, 0), (0.30, 0.01, 0)],
             plastic((214, 30, 28), 0.18, 0.55 if lit else 0.0), 96)
        for pid, label, q in G.ACTION_KEYS:
            key(q, {"HEAL": (60, 150, 92), "RESET": (48, 48, 54), "UNDO": (48, 90, 170), "HOLD": (214, 140, 30)}[label], 0.5)
        for pid, label, q in G.LOCK_KEYS:
            key(q, (240, 160, 40) if lit else (96, 90, 82), 0.6)
    if page_name == "PATCH":
        x0, y0, x1, y1 = G.FIELD
        for o, y in enumerate(G.OUT_Y):
            disc("Nut", G.OUT_X, y, BZ, [(0, 0.19, 0), (0.035, 0.19, 0), (0.045, 0.175, 0), (0.045, 0.13, 0)], nickel, 6)
            disc("Collar", G.OUT_X, y, BZ, [(0.03, 0.14, 0), (0.08, 0.14, 0), (0.09, 0.12, 0), (0.06, 0.09, 0)], plastic(G.WIRES[o], 0.3), 48)
            disc("Hole", G.OUT_X, y, BZ, [(0.05, 0.09, 0), (0.065, 0.09, 0), (0.065, 0.01, 0)], dark, 40)
        for y in G.IN_Y:
            disc("Nut", G.IN_X, y, BZ, [(0, 0.19, 0), (0.035, 0.19, 0), (0.045, 0.175, 0), (0.045, 0.13, 0)], nickel, 6)
            disc("Ring", G.IN_X, y, BZ, [(0.03, 0.14, 0), (0.08, 0.14, 0), (0.09, 0.12, 0), (0.06, 0.09, 0)], nickel, 48)
            disc("Hole", G.IN_X, y, BZ, [(0.05, 0.09, 0), (0.065, 0.09, 0), (0.065, 0.01, 0)], dark, 40)

    def area(name, loc, power, color, size, height, aim=(0, 0, 0.3)):
        bpy.ops.object.light_add(type="AREA", location=loc)
        o = bpy.context.object
        o.name = name
        o.rotation_euler = (Vector(aim) - o.location).to_track_quat("-Z", "Y").to_euler()
        o.data.energy, o.data.color = power, color
        o.data.shape = "RECTANGLE"
        o.data.size, o.data.size_y = size, height

    area("Key softbox", (-8, 6, 15), 1200, (1.0, 0.97, 0.92), 9, 6)
    area("Front fill", (2, -12, 9), 420, (1.0, 0.98, 0.96), 14, 4)
    area("Right edge", (12, 2, 7), 260, (0.90, 0.95, 1.0), 4, 8)
    area("Back strip", (0, 10, 7), 240, (1.0, 0.95, 0.88), 13, 1.2)

    bpy.ops.object.camera_add(location=(0, -ST * 40, CT * 40), rotation=(T, 0, 0))
    cam = bpy.context.object
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = G.W / G.PPU
    cam.data.clip_end = 500
    scene.camera = cam

    # where the white line of a knob runs, as (radius, height) in screen pixels before the tilt
    (OUT / "pointer.json").write_text(json.dumps(dict(r0=round(0.16 * R * G.PPU, 2), r1=round(0.62 * R * G.PPU, 2), z=round(1.04 * KH * G.PPU, 2),
                                                     lift=round((BZ - Z) * G.PPU, 2)), indent=1) + "\n")
    scene.render.filepath = str(OUT / G.plate(page_name, ("draft" if DRAFT else "plate") + ("lit" if lit else "")))
    bpy.ops.render.render(write_still=True)


def has_keys(page):
    return page == "SHORTZ" or any(G.kind(i) == "switch" for _, _, items in G.columns(page) for i, _ in items)


for pname in PAGES_TO_RENDER:
    print("Rendering 3D plate:", pname, flush=True)
    render_page(pname)
    if has_keys(pname):
        render_page(pname, True)
