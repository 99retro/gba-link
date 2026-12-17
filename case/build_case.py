# GBA Link case (YD-ESP32-S3 / "YD-ESP32-23 2022-V1.3") - runs INSIDE Blender (1 unit = 1 mm).
# The board, every clearance, the rails and the snap latch are those of the PS1 Link and SC64 Link
# cases (github.com/99retro/sc64-link, case/, printed and fitted). What is new here: half of a GBA link
# cable is soldered into the board (GPIO 11, 12, 13 and GND), so the left wall is a cable channel with a
# zig-zag strain relief and a round exit in the antenna end, and the lid has a wire channel underneath.
#   VARIANT = "buttons"   a GBA's face: the D-pad, a screen, A and B, as raised pixel caps
#             "mark"      the project's mark alone (tools/pixel_art.py, the same grid as brand/logo-mark.svg)
# Run by make_all.py, which sets VARIANT. Base = tray with dovetail rails, lid = flat plate that
# slides in from the USB end (face printed up).
# Axes: x across (J1 header, the 3V3/5V side, at x < 0), y along (USB end face at y=0, antenna end at
# y=L), z up (z=0 = underside of the base).
import bpy, bmesh, math, os
from mathutils import Vector

HERE = globals().get("HERE") or os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "docs", "case")        # what the project hands out
VARIANT = globals().get("VARIANT", "buttons")
import sys; sys.dont_write_bytecode = True; sys.path.insert(0, os.path.join(HERE, "..", "tools"))

# ---- board (same numbers as the SC64 / PS1 Link cases; YD-ESP32-S3-Metric.pdf drawing + photos) ----
PCB_W, PCB_L, PCB_T = 27.94, 57.15, 1.6      # official drawing; the seller's photos agree (28 x 57.1)
ANT_OVER = 6.35                               # module overhang at the antenna end: 63.5 total
MOD_W, MOD_L, MOD_H = 18.0, 25.5, 3.1         # ESP32-S3-WROOM-1 datasheet
USB_X, USB_W, USB_D, USB_H = 5.93, 8.94, 7.35, 3.26   # socket centres +-5.93 from the centreline
USB_OUT = 0.3                                 # sockets stick out past the PCB edge
LED_X, LED_Y = -5.15, 18.4                    # WS2812 centre: from the centreline (J1 side), from the USB edge
TALLEST = 3.26                                # tallest part above the PCB (USB-C shell)
# headers (drawing): rows 25.40 apart, 1.27 in from each long edge; pin 22 (GND) 1.91 from the USB edge,
# pitch 2.54. J1 from the antenna end: 3V3 3V3 RST 4 5 6 7 15 16 17 18 8 3 46 9 10 11 12 13 14 5V GND
# (Espressif DevKitC-1 v1.1 user guide, same order on the YD board).
PIN_X = -12.70
PIN_Y = lambda n: 1.905 + (22 - n) * 2.54     # J1 pin n, from the USB edge of the PCB
WIRED = {"GND": 22, "GPIO13 (SI)": 19, "GPIO12 (SD)": 18, "GPIO11 (SC)": 17}
WIRE_UP = 4.0        # envelope above the PCB top at each wired pin: solder blob + wire bent over

# ---- case (as the siblings) ------------------------------------------------------------------
C_SIDE = 0.38        # PCB clearance per side (width)
C_FRONT = 0.5        # PCB front edge to the inside of the USB end wall
C_REAR = 0.4         # PCB rear edge to the stop posts
C_ANT = 1.1          # antenna tip to the inside of the end wall
WALL, FLOOR, LID_T = 2.0, 1.6, 2.0
GAP_UNDER = 1.6      # under the PCB
GAP_OVER = 3.7       # PCB top to lid underside (TALLEST + 0.44): the lid holds the board down
R_USB, R_ANT = 2.0, 8.0
LEDGE_W = 1.8
DOVE = 0.6
C_LID = 0.10
LID_FRONT = 3.0
PLUG_W, PLUG_H = 13.0, 7.5
LOGO_H = 1.0
LABEL_D = 0.4
VENT_LID = [59.0, 60.6, 62.2, 63.8]
VENT_SIDE = [46 + 2.0 * i for i in range(8)]   # right wall only (the left one is the cable channel)
ARM_L, ARM_W, SLIT = 14.0, 1.6, 0.8
ENGAGE = 0.6
PRELOAD = 0.05
TOOTH_Y = 4.5
T_RET, T_IN = 45, 22
BUMP = ENGAGE + C_LID
LED_HOLE = 2.5

# ---- new: the cable --------------------------------------------------------------------------
CABLE = 4.0          # GBA link cable, outer diameter (3.5..4 measured on such cables; 4.0 is the design value)
HOLE = 4.3           # round exit in the antenna end: 0.15 mm per side
CH_W = 4.4           # cable channel width (0.2 per side)
DIV = 1.2            # divider between the channel and the board
RIB_P, RIB_R = 1.2, 1.5          # zig-zag ribs: reach into the channel, radius of their round nose
RIBS = [(30.0, -1), (38.0, 1), (46.0, -1)]   # y, side (-1 outer wall, +1 divider)
Y_DIV0 = 22.0        # the divider starts here; ahead of it the wires cross from the channel to the pins
WSLOT = (-14.6, -10.8, 0.8)      # wire channel in the lid underside: x0, x1, depth (over the J1 pins)

HW_IN = PCB_W / 2 + C_SIDE                    # half width of the board bay
XR = HW_IN + WALL                             # right outside face
XL = -(HW_IN + DIV + CH_W + WALL)             # left outside face (the channel side)
XG0, XG1 = XL + WALL, -HW_IN - DIV            # channel x
XGC = (XG0 + XG1) / 2
L = WALL + C_FRONT + PCB_L + ANT_OVER + C_ANT + WALL
Y_PCB0 = WALL + C_FRONT; Y_PCB1 = Y_PCB0 + PCB_L; Y_ANT = Y_PCB1 + ANT_OVER
Z_PCB0 = FLOOR + GAP_UNDER; Z_PCB1 = Z_PCB0 + PCB_T
ZC = Z_PCB1 + GAP_OVER                        # lid underside
ZTOP = ZC + LID_T
Z_GF = ZC - 0.3 - HOLE                        # channel floor = bottom of the exit hole
Z_HC = Z_GF + HOLE / 2                        # exit hole centre (its top 0.3 under the lid)
Z_USB = Z_PCB1 + USB_H / 2
SLOT_HW = USB_X + PLUG_W / 2
SLOT_Z0 = Z_USB - PLUG_H / 2
RAIL0 = WALL - 0.65
RAIL1 = RAIL0 + DOVE
NSEG = 24
XC = (XL + XR) / 2                            # centre of the lid face

# ---- helpers -------------------------------------------------------------------------------
col = bpy.data.collections.get("gba_link_" + VARIANT)
if col:
    for o in list(col.objects): bpy.data.objects.remove(o, do_unlink=True)
else:
    col = bpy.data.collections.new("gba_link_" + VARIANT); bpy.context.scene.collection.children.link(col)
bpy.context.scene.unit_settings.system = "METRIC"; bpy.context.scene.unit_settings.scale_length = 0.001
bpy.context.scene.unit_settings.length_unit = "MILLIMETERS"

def outline(off, ext=False):
    """Plan outline offset inwards by `off`. ext=True: runs out past the USB end (open end of the rails)."""
    y0 = (-6.0 if ext else 0.0) + off; y1 = L - off; xr = XR - off; xl = XL + off
    r0 = max((0 if ext else R_USB) - off, 0.02); r1 = max(R_ANT - off, 0.02)
    pts = []
    for cx, cy, r, a0 in ((xr - r0, y0 + r0, r0, -90), (xr - r1, y1 - r1, r1, 0), (xl + r1, y1 - r1, r1, 90), (xl + r0, y0 + r0, r0, 180)):
        for i in range(NSEG + 1):
            a = math.radians(a0 + 90 * i / NSEG); pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts

def xedge(s, off):
    """x of the outline offset `off` inwards, on the right (s=1) or the left (s=-1) side."""
    return XR - off if s > 0 else XL + off

def obj_from_bm(name, bm):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); col.objects.link(o); return o

def loft(name, rings, f=lambda a, b, c: (a, b, c)):
    """rings = [(z, pts)], same point count each -> closed solid; f maps (x, y, z) if the axis is not z."""
    bm = bmesh.new(); vs = [[bm.verts.new(f(x, y, z)) for x, y in pts] for z, pts in rings]
    n = len(vs[0]); bm.faces.new(reversed(vs[0])); bm.faces.new(vs[-1])
    for a, b in zip(vs, vs[1:]):
        for i in range(n): bm.faces.new((a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]))
    return obj_from_bm(name, bm)

def prism(name, pts, z0, z1): return loft(name, [(z0, pts), (z1, pts)])
def box(name, x0, x1, y0, y1, z0, z1): return prism(name, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], z0, z1)
circle = lambda cx, cy, r, n=48: [(cx + r * math.cos(2 * math.pi * i / n), cy + r * math.sin(2 * math.pi * i / n)) for i in range(n)]
def cyl_y(name, cx, cz, r, y0, y1):
    """A cylinder along y (circle drawn in x, z)."""
    return loft(name, [(y0, circle(cx, cz, r)), (y1, circle(cx, cz, r))], lambda a, b, c: (a, c, b))

def boolean(a, b, op, keep=False):
    m = a.modifiers.new("b", "BOOLEAN"); m.operation = op; m.object = b; m.solver = "EXACT"
    bpy.context.view_layer.update()
    me = bpy.data.meshes.new_from_object(a.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    a.modifiers.remove(m); old = a.data; a.data = me; me.name = a.name
    bpy.data.meshes.remove(old)
    if not keep: bpy.data.objects.remove(b, do_unlink=True)
    return a
cut = lambda a, b: boolean(a, b, "DIFFERENCE")
add = lambda a, b: boolean(a, b, "UNION")

def rrect(x0, x1, y0, y1, r, n=12):
    pts = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n); pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts

def mend(cells, taken=()):
    """Two blocks that meet only at a corner get a third (one no other colour holds): a solid must not hang by a point."""
    cells = set(cells); again = True
    while again:
        again = False
        for i, j in list(cells):
            for a, b in ((1, 1), (1, -1)):
                if (i + a, j + b) in cells and (i + a, j) not in cells and (i, j + b) not in cells:
                    for c in ((i + a, j), (i, j + b)):
                        if c not in taken:
                            cells.add(c); again = True; break
    return cells

def block_solid(name, cells, place, z0, z1):
    """Blocks of a pixel grid -> one closed solid; place maps a grid corner to case x, y."""
    bm = bmesh.new(); seen = {}
    def v(i, j, z):
        k = (i, j, z)
        if k not in seen: seen[k] = bm.verts.new((*place(i, j), z))
        return seen[k]
    for i, j in cells:
        bm.faces.new((v(i, j, z0), v(i + 1, j, z0), v(i + 1, j + 1, z0), v(i, j + 1, z0)))
        bm.faces.new((v(i, j, z1), v(i + 1, j, z1), v(i + 1, j + 1, z1), v(i, j + 1, z1)))
        for (di, dj), (a, b) in (((0, -1), ((i, j), (i + 1, j))), ((1, 0), ((i + 1, j), (i + 1, j + 1))), ((0, 1), ((i + 1, j + 1), (i, j + 1))), ((-1, 0), ((i, j + 1), (i, j)))):
            if (i + di, j + dj) not in cells:
                bm.faces.new((v(*a, z0), v(*b, z0), v(*b, z1), v(*a, z1)))
    return obj_from_bm(name, bm)

def copy(o, name):
    t = o.copy(); t.data = o.data.copy(); t.name = name; col.objects.link(t); return t

# ---- base ----------------------------------------------------------------------------------
base = loft("base", [(0, outline(0.8)), (0.8, outline(0)), (ZTOP - 0.4, outline(0)), (ZTOP, outline(0.4))])
cut(base, prism("cav", outline(WALL), FLOOR, ZC + 0.01))                                    # board bay + channel
cut(base, loft("rail", [(ZC, outline(RAIL0, True)), (ZC + DOVE, outline(RAIL1, True)), (ZTOP + 1, outline(RAIL1, True))]))
cut(base, box("slot", -SLOT_HW, SLOT_HW, -1, WALL + 0.01, SLOT_Z0, ZC + 0.01))               # USB bay (one wide slot)
for s in (-1, 1):
    x0, x1 = sorted((s * (HW_IN - LEDGE_W), s * (HW_IN + 0.01)))
    add(base, box("ledge", x0, x1, WALL - 0.01, Y_PCB1 - 0.6, FLOOR - 0.1, Z_PCB0))         # PCB rests here
    x0, x1 = sorted((s * (HW_IN - 2.0), s * (HW_IN + 0.01)))
    add(base, box("stop", x0, x1, Y_PCB1 + C_REAR, Y_PCB1 + C_REAR + 2.0, FLOOR - 0.1, Z_PCB1 + 1.0))   # rear stop posts
    xr = xedge(s, RAIL1)                                                                     # snap notch in the rail
    d = ENGAGE + 0.15; y0 = TOOTH_Y + C_LID + PRELOAD; y1 = y0 + d / math.tan(math.radians(T_RET))
    y2 = y1 + 0.8; y3 = y2 + d / math.tan(math.radians(T_IN))
    cut(base, prism("notch", [(xr - s * 0.01, y0 - 0.01), (xr + s * d, y1), (xr + s * d, y2), (xr - s * 0.01, y3 + 0.03)][::s], ZC + DOVE - 0.1, ZTOP + 1))
for y in VENT_SIDE:                                                                          # side air vents (right wall)
    cut(base, box("vent", HW_IN + 0.01, XR + 1, y, y + 0.9, FLOOR, FLOOR + 6.0))

# cable channel: the floor under it, the divider, the exit; the zig-zag ribs are added after the fit check
fill = prism("fill", outline(WALL - 0.01), FLOOR - 0.1, Z_GF)
boolean(fill, box("keep", XL - 1, -HW_IN + 0.01, -1, L + 1, -1, ZC + 1), "INTERSECT")
add(base, fill)
add(base, box("divider", XG1, -HW_IN + 0.01, Y_DIV0, L - WALL + 0.01, FLOOR - 0.1, ZC - 0.2))
cut(base, cyl_y("exit", XGC, Z_HC, HOLE / 2, L - 12.0, L + 1.0))
ribs = []
for y, side in RIBS:
    face = XG0 if side < 0 else XG1
    rib = prism("rib", circle(face - side * (RIB_P - RIB_R), y, RIB_R), Z_GF - 0.1, ZC - 0.2)
    ribs.append(boolean(rib, box("k", XG0 - 0.5, XG1 + 0.5, 0, L, 0, ZC), "INTERSECT"))     # not into the board bay

# ---- lid -----------------------------------------------------------------------------------
o0 = RAIL0 + C_LID; o1 = RAIL1 + C_LID
lid = loft("lid", [(ZC, outline(o0 + 0.2, True)), (ZC + 0.2, outline(o0 + 0.2, True)), (ZC + DOVE, outline(o1, True)), (ZTOP - 0.3, outline(o1, True)), (ZTOP, outline(o1 + 0.3, True))])
cut(lid, box("front", -40, 40, -10, LID_FRONT, ZC - 1, ZTOP + 1))
for s in (-1, 1):
    xl = xedge(s, o1)
    t1 = TOOTH_Y + BUMP / math.tan(math.radians(T_RET)); t2 = t1 + 0.6; t3 = t2 + BUMP / math.tan(math.radians(T_IN))
    add(lid, prism("tooth", [(xl - s * 0.01, TOOTH_Y), (xl + s * BUMP, t1), (xl + s * BUMP, t2), (xl - s * 0.01, t3)][::s], ZC + DOVE, ZTOP - 0.3))
    xa, xb = sorted((xedge(s, o1 + ARM_W + SLIT), xedge(s, o1 + ARM_W)))                     # slit -> flexible arm
    ye = LID_FRONT + ARM_L; r = SLIT / 2; xm = (xa + xb) / 2
    slit = [(xa, LID_FRONT - 1), (xb, LID_FRONT - 1)] + [(xm + r * math.cos(math.radians(a)), ye + r * math.sin(math.radians(a))) for a in range(0, 181, 15)]
    cut(lid, prism("slit", slit, ZC - 1, ZTOP + 1))
# wire channel underneath, the whole length: the lid slides in over the soldered pins
cut(lid, box("wires", WSLOT[0], WSLOT[1], LID_FRONT - 1, L + 1, ZC - 1, ZC + WSLOT[2]))
LED = (LED_X, Y_PCB0 + LED_Y)
cut(lid, prism("led", circle(*LED, LED_HOLE / 2, 36), ZC - 1, ZTOP + 1))                    # light hole over the RGB LED
for y in VENT_LID: cut(lid, box("vent", XC - 8.5, XC + 8.5, y, y + 0.7, ZC - 1, ZTOP + 1))   # air vents over the antenna
Y_FREE0 = LED[1] + LED_HOLE / 2 + 1.5             # the face stops 1.5 mm short of the light hole...
Y_FREE1 = VENT_LID[0] - 1.5                       # ...and of the vents

# ---- the face (raised blocks, one body per colour) ---------------------------------------------
# Grids read with the USB end on the right: a grid column runs towards the USB end (-y), a row downwards (-x).
pieces = {}                                       # colour -> solid
if VARIANT == "buttons":
    PX = 0.8
    place = lambda i, j: (XC - j * PX, Y_FREE1 + 0.3 - i * PX)     # grid origin: top of the face, far left
    disc = lambda ci, cj, d: {(ci + a, cj + b) for a in range(d) for b in range(d) if (a + 0.5 - d / 2) ** 2 + (b + 0.5 - d / 2) ** 2 <= (d / 2) ** 2}
    dpad = {(i, j) for i in range(2, 14) for j in range(-6, 6) if 6 <= i < 10 or -2 <= j < 2}
    ab = disc(56, -9, 9) | disc(49, 0, 9)                          # A up and right, B down and left, as on a GBA
    SCREEN = (-9.0, 3.4, 24.2, 42.6, 1.0)                           # x0, x1, y0, y1, corner radius (3:2)
    cut(lid, prism("screen", rrect(*SCREEN), ZTOP - LABEL_D, ZTOP + 1))                     # the screen is a recess...
    pieces["dpad"] = block_solid("logo_dpad", dpad, place, ZTOP, ZTOP + LOGO_H)
    pieces["ab"] = block_solid("logo_ab", ab, place, ZTOP, ZTOP + LOGO_H)
    pieces["screen"] = prism("logo_screen", rrect(*SCREEN), ZTOP - LABEL_D, ZTOP)           # ...filled flush in its colour
    whole = [(dpad | ab, place, ZTOP)]                # one colour: the keys stand, the screen stays a recess
    cells_xy = [place(i + 0.5, j + 0.5) for i, j in dpad | ab]
    LOGO_W = LOGO_T = 0
else:
    # the project's mark (tools/pixel_art.py, MARK): a GBA from the front, Wi-Fi waves over its link port.
    # Three colours stand up; bezel, screen, pad and port (d s p k) stay open, so the lid's dark shows there.
    import pixel_art
    PX = 1.0
    GROUPS = {"body": "b", "pink": "acw", "light": "l"}
    grid = [r for r in pixel_art.MARK if set(r) != {"."}]
    GH, GW = len(grid), len(grid[0])
    blocks = {k: {(i, j) for j, row in enumerate(grid) for i, c in enumerate(row) if c in v} for k, v in GROUPS.items()}
    YC = (Y_FREE0 + Y_FREE1) / 2
    place = lambda i, j: (XC + (GH / 2 - j) * PX, YC - (i - GW / 2) * PX)
    LABEL = (XC - GH / 2 * PX - 1.5, XC + GH / 2 * PX + 1.5, Y_FREE0 - 1.2, Y_FREE1 + 0.9, 2.2)
    cut(lid, prism("label", rrect(*LABEL), ZTOP - LABEL_D, ZTOP + 1))                       # label recess for the mark
    for k, cells in blocks.items():
        pieces[k] = block_solid("logo_" + k, mend(cells, set().union(*(v for n, v in blocks.items() if n != k))), place, ZTOP - LABEL_D, ZTOP + LOGO_H)
    whole = [(mend(set().union(*blocks.values())), place, ZTOP - LABEL_D)]
    cells_xy = [place(i + 0.5, j + 0.5) for v in blocks.values() for i, j in v]
    LOGO_W, LOGO_T = GW * PX, GH * PX
span_y = (min(y for _, y in cells_xy) - PX / 2, max(y for _, y in cells_xy) + PX / 2)
span_x = (min(x for x, _ in cells_xy) - PX / 2, max(x for x, _ in cells_xy) + PX / 2)
led_gap = min(math.hypot(x - LED[0], y - LED[1]) for x, y in cells_xy) - PX * 0.71 - LED_HOLE / 2
assert led_gap > 0.5, ("face too close to the light hole", led_gap)
assert span_y[0] > LID_FRONT + 1 and span_y[1] <= Y_FREE1 + 0.5, ("face off the lid", span_y)
assert span_x[0] > xedge(-1, o1 + ARM_W + SLIT) + 1 and span_x[1] < xedge(1, o1 + ARM_W + SLIT) - 1, ("face over the arms", span_x)

# ---- board mock-up, wiring and cable (fit check + renders only) ----------------------------------
board = box("board", -PCB_W / 2, PCB_W / 2, Y_PCB0, Y_PCB1, Z_PCB0, Z_PCB1)
add(board, box("m", -MOD_W / 2, MOD_W / 2, Y_ANT - MOD_L, Y_ANT, Z_PCB1 - 0.01, Z_PCB1 + 0.8))
add(board, box("m", -MOD_W / 2 + 0.5, MOD_W / 2 - 0.5, Y_ANT - MOD_L + 0.8, Y_ANT - 6.4, Z_PCB1, Z_PCB1 + MOD_H))
for s in (-1, 1):
    add(board, box("u", s * USB_X - USB_W / 2, s * USB_X + USB_W / 2, Y_PCB0 - USB_OUT, Y_PCB0 - USB_OUT + USB_D, Z_PCB1 - 0.01, Z_PCB1 + USB_H))
add(board, box("led", LED[0] - 2.5, LED[0] + 2.5, LED[1] - 2.5, LED[1] + 2.5, Z_PCB1 - 0.01, Z_PCB1 + 1.6))      # WS2812
for yb in (28.35, 33.75):                                                                                       # BOOT, RST
    add(board, box("btn", 5.2 - 2.0, 5.2 + 2.0, Y_PCB0 + yb - 1.5, Y_PCB0 + yb + 1.5, Z_PCB1 - 0.01, Z_PCB1 + 2.5))
wiring = None                                     # what stands on the wired pins: 2 x 2 mm, WIRE_UP tall
for n in WIRED.values():
    w = box("w", PIN_X - 1.0, PIN_X + 1.0, Y_PCB0 + PIN_Y(n) - 1.0, Y_PCB0 + PIN_Y(n) + 1.0, Z_PCB1 - 0.01, Z_PCB1 + WIRE_UP)
    wiring = w if wiring is None else add(wiring, w)
wiring.name = "wiring"
cable = cyl_y("cable", XGC, Z_GF + 0.05 + CABLE / 2, CABLE / 2, Y_DIV0 - 2.0, L + 25.0)       # the jacket, straight

# ---- checks --------------------------------------------------------------------------------
def stats(o):
    bm = bmesh.new(); bm.from_mesh(o.data)
    r = (bm.calc_volume(), sum(1 for e in bm.edges if not e.is_manifold)); bm.free(); return r
def overlap(a, b, dy=0.0):
    t = copy(a, "t"); u = copy(b, "u")
    for v in u.data.vertices: v.co.y -= dy
    boolean(t, u, "INTERSECT"); v = abs(stats(t)[0]) if len(t.data.polygons) else 0.0
    bpy.data.objects.remove(t, do_unlink=True); return v
def bb(o):
    c = [o.matrix_world @ v.co for v in o.data.vertices]
    return [(round(min(p[i] for p in c), 2), round(max(p[i] for p in c), 2)) for i in range(3)]

rep = []
P = lambda *a: rep.append(" ".join(str(x) for x in a))
SLIDE = (0, 1, 2, 3, 5, 8, 20, 40, 60, 70)
P(f"outer size        {XR-XL:.2f} x {L:.2f} x {ZTOP:.2f} mm (+{LOGO_H} raised face)")
P(f"board bay         {2*HW_IN:.2f} x {L-2*WALL:.2f} mm, floor->lid {ZC-FLOOR:.2f} mm; cable channel beside it on the J1 side")
P(f"board             {PCB_W} x {PCB_L} PCB, {PCB_L+ANT_OVER:.2f} with antenna, {PCB_T}+{TALLEST} tall")
P(f"clearance width   {C_SIDE} per side | front {C_FRONT} (socket face {C_FRONT-USB_OUT:.2f}) | rear stop {C_REAR} | antenna tip {L-WALL-Y_ANT:.2f}")
P(f"clearance height  under PCB {GAP_UNDER} | above tallest part {GAP_OVER-TALLEST:.2f} (the lid holds the board down, as on the siblings)")
P(f"walls             side {WALL} | floor {FLOOR} | lid {LID_T} ({LID_T-WSLOT[2]:.1f} over the wire channel)")
P(f"USB bay           {2*SLOT_HW:.2f} wide x {ZC-SLOT_Z0:.2f} (open above), z {SLOT_Z0:.2f}..open; socket centres x=+-{USB_X}, z={Z_USB:.2f}")
P(f"wired pins        J1 at x={PIN_X}: " + ", ".join(f"{k} pin {n} y={Y_PCB0+PIN_Y(n):.2f}" for k, n in WIRED.items()))
P(f"  headroom        PCB top to lid over the pins {ZC+WSLOT[2]-Z_PCB1:.2f} mm (wire channel x {WSLOT[0]}..{WSLOT[1]}, the lid's whole length); "
  f"elsewhere {GAP_OVER:.2f}")
P(f"cable channel     x {XG0:.2f}..{XG1:.2f} ({CH_W} wide), floor z {Z_GF:.2f}, from the USB end wall to the antenna end; divider {DIV} from y {Y_DIV0}")
P(f"  exit            round, dia {HOLE} through the antenna end, centre x={XGC:.2f} z={Z_HC:.2f} (cable {CABLE}: {(HOLE-CABLE)/2:.2f} per side, "
  f"{ZC-Z_GF-CABLE-0.05:.2f} under the lid)")
P(f"  strain relief   {len(RIBS)} ribs at y {', '.join(str(y) for y, _ in RIBS)}, alternate sides, reach {RIB_P} -> the cable snakes "
  f"{RIB_P-(CH_W-CABLE)/2:.2f} mm sideways at each; the lid keeps it from lifting out")
P(f"lid               top face {xedge(1, o1)-xedge(-1, o1):.2f} x {L-o1-LID_FRONT:.2f}, slides in from the USB end, clearance {C_LID}/side")
P(f"variant           {VARIANT}")
P(f"face              x {span_x[0]:.2f}..{span_x[1]:.2f}, y {span_y[0]:.2f}..{span_y[1]:.2f}, block {PX} mm, {LOGO_H} mm proud; "
  f"{led_gap:.2f} mm clear of the light hole" + (f"; mark {LOGO_W:.1f} x {LOGO_T:.1f}" if LOGO_W else ""))
for o in (base, lid, board, wiring, cable, *ribs, *pieces.values()):
    v, nm = stats(o); P(f"mesh {o.name.split('.')[0]:12s} volume {v/1000:7.3f} cm3  non-manifold edges {nm}  bbox {bb(o)}")
P(f"overlap base/lid    {overlap(base, lid):.4f} mm3")
P(f"overlap base/board  {overlap(base, board):.4f} mm3")
P(f"overlap lid/board   {overlap(lid, board):.4f} mm3")
P(f"overlap base/wiring {overlap(base, wiring):.4f} mm3")
P(f"overlap lid/wiring  {overlap(lid, wiring):.4f} mm3 seated; sliding: " + ", ".join(f"{d} {overlap(wiring, lid, d):.3f}" for d in SLIDE))
P(f"overlap base/cable  {overlap(base, cable):.4f} mm3 (base without ribs: channel and exit are clear for a straight 4.0 cable)")
P(f"overlap lid/cable   {overlap(lid, cable):.4f} mm3 seated; sliding: " + ", ".join(f"{d} {overlap(cable, lid, d):.3f}" for d in SLIDE))
P(f"overlap ribs/cable  {sum(overlap(r, cable) for r in ribs):.1f} mm3 (wanted: that is the zig-zag the cable bends around)")
P(f"overlap base/face   {sum(overlap(base, p) for p in pieces.values()):.4f} mm3")
ps = list(pieces.values())
P(f"overlap face/face   {sum(overlap(a, b) for i, a in enumerate(ps) for b in ps[i + 1:]):.4f} mm3 (colour bodies do not overlap)")
for r in ribs: add(base, r)
v, nm = stats(base); P(f"mesh base+ribs     volume {v/1000:7.3f} cm3  non-manifold edges {nm}")
P(f"overlap base/lid with ribs {overlap(base, lid):.4f} mm3")
P("lid slide check   interference mm3 with the lid pulled out by: " + ", ".join(f"{d} mm {overlap(base, lid, d):.3f}" for d in SLIDE))
P("                  (only the two teeth touch, over the last ~8 mm of travel - the arms flex there; ~0 when seated = click)")
open(os.path.join(HERE, f"fit_check_{VARIANT}.txt"), "w").write("\n".join(rep) + "\n")
print("\n".join(rep))

# ---- export (print orientation: base as modelled, lid underside on the bed) --------------------
def export(name, objs):
    bm = bmesh.new()
    for o, ox, oz in objs:
        t = bmesh.new(); t.from_mesh(o.data); bmesh.ops.translate(t, verts=t.verts, vec=(ox, 0, oz))
        me = bpy.data.meshes.new("t"); t.to_mesh(me); t.free(); bm.from_mesh(me); bpy.data.meshes.remove(me)
    tmp = obj_from_bm("tmp_export", bm)
    for o in bpy.context.view_layer.objects: o.select_set(False)
    tmp.select_set(True); bpy.context.view_layer.objects.active = tmp
    bpy.ops.wm.stl_export(filepath=os.path.join(OUT, name), export_selected_objects=True, global_scale=1.0, forward_axis="Y", up_axis="Z")
    r = bb(tmp); bpy.data.objects.remove(tmp, do_unlink=True); print("export", name, r)

lid_full = copy(lid, "lid_full")
for cells, pl, z0 in whole: add(lid_full, block_solid("t", cells, pl, z0 - 0.2, ZTOP + LOGO_H))
assert stats(lid_full)[1] == 0, "lid+face union is not manifold"
DX = XR - XL + 6
os.makedirs(os.path.join(OUT, "multicolour", VARIANT), exist_ok=True)
if VARIANT == "buttons": export("base.stl", [(base, 0, 0)])             # the base is the same for every lid
export(f"lid-{VARIANT}.stl", [(lid_full, 0, -ZC)])                      # lid + raised face in one piece
# multi-colour set: the same frame for every piece, so that a slicer can assemble them
export(f"multicolour/{VARIANT}/base.stl", [(base, -DX, 0)])
export(f"multicolour/{VARIANT}/lid.stl", [(lid, 0, -ZC)])
for c, p in pieces.items(): export(f"multicolour/{VARIANT}/logo-{c}.stl", [(p, 0, -ZC)])
bpy.data.objects.remove(lid_full, do_unlink=True)
