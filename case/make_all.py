# Builds the two lids of the GBA Link case and the base, writes the STL files into docs/case/ and renders
# the pictures (WebP when cwebp is on the PATH). Needs Blender (4 or 5), nothing else:
#     Blender -b -P case/make_all.py
import bpy, math, os, shutil, subprocess
from mathutils import Vector
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "docs", "case")
D = bpy.data; sc = bpy.context.scene
for o in list(D.objects): D.objects.remove(o, do_unlink=True)
SRC = open(os.path.join(HERE, "build_case.py")).read()
srgb = lambda h: tuple(((int(h[i:i + 2], 16) / 255 + 0.055) / 1.055) ** 2.4 if int(h[i:i + 2], 16) / 255 > 0.04045 else int(h[i:i + 2], 16) / 255 / 12.92 for i in (1, 3, 5))
def mat(name, rgb, rough=0.5, metal=0.0):
    m = D.materials.get(name) or D.materials.new(name); m.use_nodes = True
    b = next(n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    b.inputs["Base Color"].default_value = (*rgb, 1); b.inputs["Roughness"].default_value = rough; b.inputs["Metallic"].default_value = metal
    m.diffuse_color = (*rgb, 1); return m
def paint(o, *mats):
    o.data.materials.clear()
    for m in mats: o.data.materials.append(m)

# variant -> case colour, colour of each face body, position across the picture
# (the palette of tools/pixel_art.py: the AGB's indigo, the dark bezel, the fuchsia, the screen's blues)
LOOK = {"buttons": ("#4b3f9e", {"dpad": "#22203a", "ab": "#c43a7c", "screen": "#3c4a78"}, -24.0),
        "mark": ("#1d1b2c", {"body": "#4b3f9e", "pink": "#c43a7c", "light": "#8fb8de"}, 24.0)}
SETS = {}
for v, (case, face, dx) in LOOK.items():
    ns = {"VARIANT": v, "HERE": HERE, "__name__": "build"}
    exec(compile(SRC, "build_case.py", "exec"), ns)
    cm = mat("case_" + v, srgb(case), 0.42 if v != "mark" else 0.33)
    top = [ns["lid"], *ns["pieces"].values()]
    for o in (ns["base"], ns["lid"]): paint(o, cm)
    for c, o in ns["pieces"].items(): paint(o, mat(f"face_{v}_{c}", srgb(face[c]), 0.5))
    board = ns["board"]; paint(board, mat("pcb", (0.01, 0.01, 0.012), 0.4), mat("metal", (0.45, 0.45, 0.47), 0.4, 1.0))
    zpcb = min(p.co.z for p in board.data.vertices) + 1.6
    for p in board.data.polygons: p.material_index = 1 if p.center.z > zpcb + 0.05 else 0
    cable = ns["cable"]; paint(cable, mat("cable", srgb("#9a9aa6"), 0.55))
    ns["wiring"].hide_render = True
    for o in (ns["base"], board, cable, *top): o.location.x = dx; o.name = f"{v}_{o.name.split('.')[0]}"
    SETS[v] = {"base": ns["base"], "top": top, "board": board, "cable": cable, "dx": dx}
    print("built", v)

bpy.ops.mesh.primitive_plane_add(size=4000, location=(0, 35, -0.01)); fl = bpy.context.object; fl.name = "floor"
paint(fl, mat("floor", srgb("#23254f"), 0.85))
cam = D.objects.new("cam", D.cameras.new("cam")); sc.collection.objects.link(cam); sc.camera = cam
cam.data.lens = 85; cam.data.clip_start = 1; cam.data.clip_end = 5000
def light(name, kind, energy, direction, **kw):
    l = D.objects.new(name, D.lights.new(name, kind)); l.data.energy = energy
    for k, val in kw.items(): setattr(l.data, k, val)
    l.rotation_euler = Vector(direction).to_track_quat("Z", "Y").to_euler(); sc.collection.objects.link(l); return l
light("sun", "SUN", 1.9, (-0.8, -0.5, 1.0), angle=math.radians(8))
light("fill", "SUN", 0.45, (0.9, -0.2, 0.6), angle=math.radians(30))
light("rim", "SUN", 1.0, (1.0, 0.7, 0.12), angle=math.radians(40))
light("side", "SUN", 0.9, (-0.5, -1.0, 0.12), angle=math.radians(40))
w = sc.world or D.worlds.new("w"); sc.world = w; w.use_nodes = True
bg = next(n for n in w.node_tree.nodes if n.type == "BACKGROUND"); bg.inputs[0].default_value = (1, 1, 1, 1); bg.inputs[1].default_value = 0.28
try: sc.render.engine = "BLENDER_EEVEE"
except TypeError as e: print(e)
sc.view_settings.view_transform = "Standard"

shots = []
def shot(name, eye_dir, dist, target, res=(1800, 1200), explode=None, only=None):
    for v, s in SETS.items():
        hide = only is not None and v not in only
        z = 16.0 if explode and v in explode else 0.0
        for o in s["top"]: o.location.z = z; o.hide_render = hide
        s["board"].location.z = z * 0.45; s["cable"].location.z = z * 0.45
        for o in (s["board"], s["cable"], s["base"]): o.hide_render = hide
    sc.render.resolution_x, sc.render.resolution_y, sc.render.resolution_percentage = *res, 100
    t = Vector(target); cam.location = t + Vector(eye_dir).normalized() * dist
    cam.rotation_euler = (t - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.render.filepath = os.path.join(OUT, name); bpy.ops.render.render(write_still=True); shots.append(name); print("render", name)

shot("render-all.png", (-0.55, -1.0, 1.05), 380, (-2.8, 42, 3))
shot("render-top.png", (-0.001, -0.02, 1.0), 400, (-2.8, 44, 5), res=(1800, 1200))
for v, s in SETS.items():
    shot(f"render-{v}.png", (-1.0, -0.45, 0.95), 240, (s["dx"] - 2.8, 40, 4), res=(1600, 1200), only=(v,), explode=(v,))
for s in SETS.values():
    for o in s["top"]: o.location.z = 0; o.hide_render = False
    for o in (s["board"], s["cable"]): o.location.z = 0; o.hide_render = False
    s["base"].hide_render = False
if shutil.which("cwebp"):                       # the pictures the README shows are WebP
    for n in shots:
        p = os.path.join(OUT, n)
        subprocess.run(["cwebp", "-quiet", "-q", "82", "-resize", "1200", "0", p, "-o", p[:-4] + ".webp"], check=True)
        os.remove(p)
print("done")
