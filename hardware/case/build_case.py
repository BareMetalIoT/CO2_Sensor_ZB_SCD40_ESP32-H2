# Parametric build of the CO2-Sensor case (FreeCAD 1.1, Part workbench).
#
# Run inside FreeCAD:  exec(open(r".../hardware/case/build_case.py").read())
# It (re)creates the objects Shell and BackCover in the document labelled
# "CO2-Sensor_Case" and exports STEP + STL next to this file.
#
# Coordinates are those of ../CO2-Sensor_simplified.step (all values in mm):
#   ESP32-H2 SuperMini PCB  X -1.40..16.60  Y -4.25..19.35  Z 0..1.16 (components on +Z)
#   USB-C receptacle        X  3.13..12.07  Y -6.22..1.73   Z 1.29..4.53
#   WS2812-2020             X  5.74..7.94   Y  2.73..4.73   top Z 2.02
#   RST button (GND side)   X  0.62..5.63   Y  2.58..5.58   top Z 3.08
#   BOOT button             X  9.47..14.48  Y  2.58..5.58   top Z 3.08
#   SCD40 breakout PCB      X -1.91..20.30  Y -3.68..9.53   Z -4.05..-2.54
#   SCD40 sensor (faces -Z) X  8.16..18.26  Y -2.13..7.97   Z -10.42..-4.11
#   2-pin header (GND/3V3)  pins at X 0, Y 0 / 2.54, Z -8.89..3.05
#
# Use: upright, USB-C at the bottom (-Y), LED/buttons in front (+Z),
# back cover (-Z) in front of the sensor. Print both parts in white PETG,
# Shell front-face down, BackCover outer-face down. No supports needed.

import FreeCAD as App
import Part
import os

V = App.Vector

# ---------------------------------------------------------------- parameters
CLR = 0.20                      # PCB to wall clearance
CX0, CX1 = -1.91 - CLR, 20.30 + CLR     # cavity X (SCD breakout is the widest)
CY0, CY1 = -4.25 - CLR, 19.35 + CLR     # cavity Y (ESP board length)
CZ0 = -13.40                    # cavity back plane = cover inner face (3 mm air behind the sensor at -10.42)
CZ1 = 4.85                      # front wall inner face (USB-C top 4.53 + 0.32)
WALL = 1.6
FRONT = 1.6
BACK = 1.6
OX0, OX1 = CX0 - WALL, CX1 + WALL
OY0 = -6.30                     # bottom outer face: USB-C face (-6.22) only 0.08 recessed
OY1 = CY1 + WALL
OZ0, OZ1 = CZ0 - BACK, CZ1 + FRONT
R_VERT = 2.0                    # vertical outer edge radius
R_FACE = 1.0                    # front / back outer edge radius

ESP_TOP = 1.16                  # ESP PCB component side
# Soldered pins in the left pad column (X ~ 0): GND, 3V3 (header to the SCD40), GPIO12 SDA, GPIO11 SCL.
# Their solder joints / pin tips sit under the left rib, so the rib is cut away there.
USED_PIN_Y = [-0.01, 2.53, 10.15, 12.69]
RIB_NOTCH_HALF = 1.30           # half length of each cutout (pad +-0.64 plus solder); neighbours merge
ESP_BOT = 0.0                   # ESP PCB back side
SCD_BACK = -4.05                # SCD breakout back side (sensor side)

LED_C = (6.84, 3.73)
LED_TOP = 2.02
LED_WINDOW = 0.40               # remaining wall thickness over the LED
LED_ID, LED_OD = 2.6, 4.0       # light sleeve
LED_POCKET_D = 3.2              # thinned window diameter in the front wall

BTN = {"RST": (3.125, 4.08), "BOOT": (11.975, 4.08)}
BTN_TOP = 3.08
BTN_HOLE = 2.5
BTN_OD = 4.1
SLEEVE_GAP = 0.30               # sleeve end to component top

KEEPOUT = 0.30                  # sleeves are trimmed by component boxes grown by this
COMPONENTS = [                  # (x0, y0, z0, x1, y1, z1) on the ESP front side
    (0.62, 2.58, 1.15, 5.63, 5.58, 3.08),     # RST button
    (9.47, 2.58, 1.15, 14.48, 5.58, 3.08),    # BOOT button
    (5.74, 2.73, 1.16, 7.94, 4.73, 2.02),     # WS2812
    (8.22, 2.93, 1.16, 9.02, 3.53, 1.39),     # 0201 resistors next to LED
    (3.00, -6.22, 0.06, 12.20, 1.73, 4.53),   # USB-C
    (-0.32, -0.32, 1.16, 0.32, 2.86, 3.05),   # header pins above ESP
    (7.31, 5.73, 1.15, 9.52, 6.34, 1.39),     # 0201 parts below LED
]

USB_SLOT = (3.13 - 0.20, 12.07 + 0.20, 4.53 + 0.20)   # x0, x1, z top (open to the back)
TAB_CLR = 0.15

LIP_H, LIP_T, LIP_CLR = 2.0, 1.2, 0.15
SNAP_Z = CZ0 + 1.0
SNAP_R_BUMP, SNAP_R_GROOVE = 0.35, 0.50     # bump reaches 0.20 into the wall, sits free in the groove

SLIT_W = 1.2                    # all slits run along Z (vertical when printed) with round ends
SLIT_Z = (CZ0 + 2.4, 3.5)       # bottom wall slits (start just above the cover lip)
BOTTOM_SLITS = [-1.0, 1.1, 13.9, 16.1, 18.3]
TAB_SLITS = [4.3, 6.5, 8.7, 10.9]   # in the cover tab below USB-C, same 2.2 mm pitch
TAB_SLIT_Z = (CZ0 + 2.4, 0.0)       # leaves a 1 mm bar at the tab top
SIDE_SLITS_Y =[13.0, 15.2, 17.4]   # chimney outlets at the top of the left and right walls
SIDE_SLIT_Z = (CZ0 + 2.4, 0.6)          # below the ESP board edge and its front rib
# no vents in the back cover: the case is wall mounted

# sunken "CO2" (subscript 2) on the front, above the buttons
TEXT_FONT = r"C:/Windows/Fonts/arialbd.ttf"
TEXT_SIZE = 8.6                 # font size of "CO" -> text block about 20 mm wide
TEXT_SUB_SCALE = 0.6            # size of the subscript "2"
TEXT_SUB_DROP = 0.25            # subscript baseline drop, fraction of TEXT_SIZE
TEXT_DEPTH = 0.6
TEXT_CENTER = (9.2, 13.4)       # X = case centre; Y between button holes and top edge

# keyholes for steel nails: shank 1.9 mm, head 3.8 mm (+0.5 / +0.8 mm print clearance)
KEY_X = [1.2, 17.2]             # symmetric about the case centre X 9.2, 16 mm apart
KEY_Y0, KEY_Y1 = 11.0, 15.6     # head entry (bottom) .. hanging position; travel = KEY_HEAD_D,
                                # so the head ends up fully behind the lip
KEY_HEAD_D = 4.6                # entry hole and head pocket (head 3.8)
KEY_SLOT_W = 2.4                # slot for the nail shank (1.9)
KEY_LIP = 0.8                   # cover material between wall and head
KEY_POCKET = 1.0                # pocket depth for the nail head
KEY_THROUGH = True              # pocket open into the case (the head sits in the 3 mm air gap)
KEY_CAP = 0.6                   # only if not KEY_THROUGH: closes the pocket towards the inside
KEY_BOSS = 6.8                  # only if not KEY_THROUGH: boss width (inside the case)

SCD_POSTS = [(6.5, -2.6, 2.0), (6.5, 8.5, 2.0), (19.45, -2.6, 1.6), (19.45, 8.5, 1.6)]
ESP_POSTS = [(4.7, 11.4, 2.2), (12.0, 11.4, 2.2), (4.7, 18.2, 2.2), (12.0, 18.2, 2.2)]  # clear of the keyholes


def box(x0, y0, z0, x1, y1, z1):
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, V(x0, y0, z0))


def cyl_z(x, y, d, z0, z1):
    return Part.makeCylinder(d / 2.0, z1 - z0, V(x, y, z0))


def slit(axis, u, z0, z1, n0, n1, w=SLIT_W):
    """Slot through a wall, long along Z with semicircular ends (no supports needed).
    axis 'y': wall normal is Y, u is the X centre; axis 'x': wall normal is X, u is the Y centre."""
    r = w / 2.0
    if axis == "y":
        d, p = V(0, 1, 0), (lambda z: V(u, n0, z))
        b = box(u - r, n0, z0 + r, u + r, n1, z1 - r)
    else:
        d, p = V(1, 0, 0), (lambda z: V(n0, u, z))
        b = box(n0, u - r, z0 + r, n1, u + r, z1 - r)
    ends = [Part.makeCylinder(r, n1 - n0, p(z), d) for z in (z0 + r, z1 - r)]
    return fuse([b] + ends)


def fuse(shapes):
    s = shapes[0]
    for t in shapes[1:]:
        s = s.fuse(t)
    return s


def rounded_block(z0, z1, face_z):
    """Outer block with rounded vertical edges and rounded edges on the face at face_z."""
    b = box(OX0, OY0, z0, OX1, OY1, z1)
    vert = [e for e in b.Edges if abs(e.Vertexes[0].Point.z - e.Vertexes[1].Point.z) > 1e-6]
    b = b.makeFillet(R_VERT, vert)
    face = [f for f in b.Faces if abs(f.CenterOfMass.z - face_z) < 1e-6 and f.Surface.__class__.__name__ == "Plane"][0]
    return b.makeFillet(R_FACE, face.Edges)


def keepout():
    k = KEEPOUT
    return fuse([box(a - k, b - k, c - k, d + k, e + k, f + k) for a, b, c, d, e, f in COMPONENTS])


def build_shell():
    shell = rounded_block(CZ0, OZ1, OZ1).cut(box(CX0, CY0, CZ0 - 1, CX1, CY1, CZ1))

    # ribs from the front wall onto the ESP board edges (X location by the walls,
    # Z location by these ribs; the back cover presses the boards against them)
    left = box(CX0, -4.0, ESP_TOP, -0.55, 19.1, CZ1 + 0.01)
    for y in USED_PIN_Y:            # clear the soldered pins
        left = left.cut(box(CX0 - 1, y - RIB_NOTCH_HALF, ESP_TOP - 1, 0, y + RIB_NOTCH_HALF, CZ1 + 0.02))
    ribs = [left, box(15.80, -4.0, ESP_TOP, 17.0, 19.1, CZ1 + 0.01)]

    # sleeves (trimmed by the component keep-out)
    lx, ly = LED_C
    sleeves = [cyl_z(lx, ly, LED_OD, LED_TOP + SLEEVE_GAP, CZ1 + 0.01)]
    for x, y in BTN.values():
        sleeves.append(cyl_z(x, y, BTN_OD, BTN_TOP + SLEEVE_GAP, CZ1 + 0.01))
    sleeves = fuse(sleeves).cut(keepout())

    shell = fuse([shell] + ribs + [sleeves])

    # LED light path: sleeve bore + pocket leaving LED_WINDOW at the front
    shell = shell.cut(cyl_z(lx, ly, LED_ID, 0, OZ1 - LED_WINDOW))
    shell = shell.cut(cyl_z(lx, ly, LED_POCKET_D, CZ1 - 0.01, OZ1 - LED_WINDOW))

    # button holes through sleeve and front wall, 0.4 mm chamfer outside
    for x, y in BTN.values():
        shell = shell.cut(cyl_z(x, y, BTN_HOLE, 0, OZ1 + 1))
        cone = Part.makeCone(BTN_HOLE / 2.0, BTN_HOLE / 2.0 + 0.5, 0.5, V(x, y, OZ1 - 0.5))
        shell = shell.cut(cone)

    shell = shell.cut(text_solid())

    # USB-C slot, open towards the back so the stack slides in; the cover tab closes it
    sx0, sx1, sz1 = USB_SLOT
    shell = shell.cut(box(sx0, OY0 - 1, CZ0 - 1, sx1, CY0 + 0.01, sz1))

    # chimney slits top and bottom
    for x in BOTTOM_SLITS:
        shell = shell.cut(slit("y", x, SLIT_Z[0], SLIT_Z[1], OY0 - 1, CY0 + 0.01))
    for y in SIDE_SLITS_Y:
        shell = shell.cut(slit("x", y, SIDE_SLIT_Z[0], SIDE_SLIT_Z[1], OX0 - 1, CX0 + 0.01))
        shell = shell.cut(slit("x", y, SIDE_SLIT_Z[0], SIDE_SLIT_Z[1], CX1 - 0.01, OX1 + 1))

    # snap grooves in the side walls
    for x in (CX0, CX1):
        g = Part.makeCylinder(SNAP_R_GROOVE, 10.0, V(x, 3.0, SNAP_Z), V(0, 1, 0))
        shell = shell.cut(g)

    # pry notch at the top rim
    shell = shell.cut(box(7.5, CY1 - 0.01, CZ0 - 1, 11.5, OY1 + 1, CZ0 + 0.8))
    return shell.removeSplitter()


def build_cover():
    cover = rounded_block(OZ0, CZ0, OZ0)

    # lip inside the shell walls
    lx0, lx1 = CX0 + LIP_CLR, CX1 - LIP_CLR
    ly0, ly1 = CY0 + LIP_CLR, CY1 - LIP_CLR
    lip = box(lx0, ly0, CZ0 - 0.01, lx1, ly1, CZ0 + LIP_H).cut(
        box(lx0 + LIP_T, ly0 + LIP_T, CZ0 - 1, lx1 - LIP_T, ly1 - LIP_T, CZ0 + LIP_H + 1))
    parts = [cover, lip]

    # snap bumps on the lip sides
    for x in (lx0, lx1):
        parts.append(Part.makeCylinder(SNAP_R_BUMP, 8.0, V(x, 4.0, SNAP_Z), V(0, 1, 0)))

    # tab that closes the USB slot below the receptacle
    sx0, sx1, _ = USB_SLOT
    parts.append(box(sx0 + TAB_CLR, OY0, CZ0 - 0.01, sx1 - TAB_CLR, CY0 + LIP_CLR + 0.01, 1.29 - 0.25))

    # posts pressing the stack against the front ribs
    for x, y, d in SCD_POSTS:
        parts.append(cyl_z(x, y, d, CZ0 - 0.01, SCD_BACK))
    for x, y, d in ESP_POSTS:
        parts.append(cyl_z(x, y, d, CZ0 - 0.01, ESP_BOT))
    # bosses inside the cover that close the keyhole head pockets
    zp0 = OZ0 + KEY_LIP
    zp1 = zp0 + KEY_POCKET
    zb = zp1 + KEY_CAP
    r = KEY_BOSS / 2.0
    if KEY_THROUGH:
        zp1 = CZ0 + 0.01                                  # pocket runs through the plate
    else:
        for x in KEY_X:
            boss = slot_xy(x, KEY_Y0, KEY_Y1, KEY_BOSS, CZ0 - 0.01, zb)
            parts.append(boss.common(box(lx0, ly0, CZ0 - 1, lx1, ly1, zb + 1)))   # stay inside the lip
    cover = fuse(parts)

    # chimney slits in the tab (continue the bottom wall slits)
    for x in TAB_SLITS:
        cover = cover.cut(slit("y", x, TAB_SLIT_Z[0], TAB_SLIT_Z[1], OY0 - 1, CY0 + LIP_CLR + 0.1))

    # keyholes: entry hole + shank slot through the lip, head pocket behind it
    for x in KEY_X:
        cover = cover.cut(cyl_z(x, KEY_Y0, KEY_HEAD_D, OZ0 - 1, zp1))
        cover = cover.cut(slot_xy(x, KEY_Y0, KEY_Y1, KEY_SLOT_W, OZ0 - 1, zp0 + 0.01))
        cover = cover.cut(slot_xy(x, KEY_Y0, KEY_Y1, KEY_HEAD_D, zp0, zp1))
        # chamfer the entry so the nail head finds it
        cover = cover.cut(Part.makeCone(KEY_HEAD_D / 2.0 + 0.4, KEY_HEAD_D / 2.0, 0.4, V(x, KEY_Y0, OZ0)))
    return cover.removeSplitter()


def _text_faces(s, size, x, y):
    fdir, fname = os.path.split(TEXT_FONT)
    faces = []
    for glyph in Part.makeWireString(s, fdir + "/", fname, size, 0):
        if glyph:
            f = Part.Face(glyph, "Part::FaceMakerBullseye")
            f.translate(V(x, y, 0))
            faces.append(f)
    return faces


def text_solid():
    """'CO' + subscript '2', engraved TEXT_DEPTH into the front face, centred on TEXT_CENTER."""
    co = _text_faces("CO", TEXT_SIZE, 0, 0)
    x2 = max(f.BoundBox.XMax for f in co) + 0.4
    two = _text_faces("2", TEXT_SIZE * TEXT_SUB_SCALE, x2, -TEXT_SIZE * TEXT_SUB_DROP)
    comp = Part.Compound(co + two)
    bb = comp.BoundBox
    comp.translate(V(TEXT_CENTER[0] - bb.Center.x, TEXT_CENTER[1] - bb.Center.y, OZ1 - TEXT_DEPTH))
    return Part.Compound([f.extrude(V(0, 0, TEXT_DEPTH + 1)) for f in comp.Faces])


def print_orient(name, shape):
    """Copy of a part in print orientation for the STL: Shell front face down,
    BackCover outer face down; centred in XY, standing on Z = 0."""
    s = shape.copy()
    if name == "Shell":
        s.rotate(V(0, 0, 0), V(1, 0, 0), 180)
    bb = s.BoundBox
    s.translate(V(-bb.Center.x, -bb.Center.y, -bb.ZMin))
    return s


def slot_xy(x, y0, y1, w, z0, z1):
    """Stadium in the XY plane, long along Y, extruded along Z."""
    r = w / 2.0
    return fuse([box(x - r, y0, z0, x + r, y1, z1), cyl_z(x, y0, w, z0, z1), cyl_z(x, y1, w, z0, z1)])


def build(doc_label="CO2-Sensor_Case", export=True):
    docs = [d for d in App.listDocuments().values() if d.Label == doc_label]
    doc = docs[0] if docs else App.newDocument(doc_label)
    out = {}
    for name, fn, color in (("Shell", build_shell, (0.95, 0.95, 0.92)),
                            ("BackCover", build_cover, (0.85, 0.88, 0.95))):
        shape = fn()
        obj = doc.getObject(name) or doc.addObject("Part::Feature", name)
        obj.Shape = shape
        if App.GuiUp:
            obj.ViewObject.ShapeColor = color
        out[name] = obj
    doc.recompute()
    if export:
        import Import, MeshPart, Mesh
        here = os.path.dirname(doc.FileName) if doc.FileName else os.getcwd()
        for name, obj in out.items():
            Import.export([obj], os.path.join(here, "CO2-Sensor_%s.step" % name))
            m = MeshPart.meshFromShape(Shape=print_orient(name, obj.Shape), LinearDeflection=0.01, AngularDeflection=0.1, Relative=False)
            m.write(os.path.join(here, "CO2-Sensor_%s.stl" % name))
    return out


if __name__ in ("__main__", "builtins") or True:
    build()
