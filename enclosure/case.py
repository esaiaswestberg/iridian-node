"""Iridian Node v0.2 enclosure: a tray (bottom) and a lid (top).

Run:  .venv-case/bin/python enclosure/case.py
Writes STEP and STL files to enclosure/out/.

Coordinates (mm): origin at the board centre, X to the right, +Y towards the
XLR (front) edge, Z up with the board's bottom face at Z = 0.
A KiCad position (kx, ky) is at X = kx - 102.5, Y = 85 - ky.
"""
from pathlib import Path
from build123d import *

# ---------------------------------------------------------------- parameters
BOARD_X, BOARD_Y, BOARD_T = 125.0, 90.0, 1.6
CLEAR = 0.4            # gap between board edge and wall
WALL = 3.5
FLOOR = 2.5
ROOF = 2.4
STANDOFF = 4.0         # board bottom above the inside floor (pins reach 2.4)
Z_SPLIT = 3.0          # where tray and lid meet
LIP = 1.5              # height of the overlapping lip
LIP_T = 1.6            # lip thickness (outer half of the wall, on the tray)
LIP_GAP = 0.4
Z_ROOF = 29.5          # inside of the roof (XLR body top is at 26.9)

MOUNT = [(-58.5, 21.5), (58.5, 21.5), (-58.5, -34.0), (58.5, -34.0)]  # board M3 holes

# M3 x 4 x 4.2 knurled brass insert (length 4, outer diameter 4.2)
INSERT_HOLE_D = 4.0
INSERT_HOLE_DEPTH = 5.0
BOSS_D = 8.0

# The board is held by four M3 x 6 screws into the inserts. The lid has no
# screws: four tabs on the tray (PLA or PETG, which can flex) click into
# slots in the lid's side walls.
TAB_Y = [26.0, -30.0]  # tab centres along each side wall
TAB_W = 8.0
TAB_TOP = 9.0          # only 6 mm of tab shows above the joint
TAB_ROOT = -2.0        # the tab is cut free of the tray wall down to here, so it
                       # is long enough to bend gently although little of it shows
TAB_RELIEF = 0.4       # gap behind the tab inside the tray wall
TAB_SLIT = 0.8         # gap either side of a tab
HOOK = 0.9             # how far the hook reaches into the lid's slot
HOOK_Z0, HOOK_Z1 = 6.5, 8.0
HOOK_W = 6.0

# underside mounting inserts (same insert, pressed in from below)
BASE_MOUNT = [(-40, 16), (40, 16), (-40, -16), (40, -16)]   # 80 x 32 mm
FEET = [(-54, 37), (54, 37), (-54, -37), (54, -37)]
FOOT_D, FOOT_H = 10.0, 1.5

XLR_X = [-46 + 23 * i for i in range(5)]
XLR_Z = 14.15          # centre of the round XLR nose above the board's bottom face
XLR_R = 10.85 + 0.5   # nose radius plus clearance
WEB_CUT = 3.6          # half height of the web removed between XLR holes
LATCH_W = 15.0         # recess width (the latch tab is 10 wide)
LATCH_DEPTH = 2.2      # recess depth into the front wall (leaves 1.3 mm)
FRONT_GAP = 0.2        # gap between tray and lid where they meet at the front

# The IN logo, as drawn on the board's silkscreen (mm, centred, 7.7 x 11.2).
LOGO = [[(-3.85, 3.5), (-2.683, 3.5), (-2.683, -3.5), (-3.85, -3.5)], [(-1.517, -3.5), (-1.517, 5.606), (2.683, -1.394), (2.683, 3.5), (3.85, 3.5), (3.85, -5.606), (-0.35, 1.394), (-0.35, -3.5)]]
LOGO_SCALE = 2.0       # 15.4 x 22.4 mm on the lid, strokes 2.4 mm
LOGO_POS = (0.0, -24.0)  # centre, on the flat rear part of the top
LOGO_DEPTH = 0.8

# ---------------------------------------------------------------- derived
IN_X = BOARD_X + 2 * CLEAR
IN_Y = BOARD_Y + 2 * CLEAR
OUT_X = IN_X + 2 * WALL
OUT_Y = IN_Y + 2 * WALL
R_IN = 1.0
R_OUT = R_IN + WALL
Z_FLOOR_IN = -STANDOFF
Z_BOTTOM = Z_FLOOR_IN - FLOOR
Z_LIP = Z_SPLIT + LIP
Z_TOP = Z_ROOF + ROOF


def prism(x, y, r, z0, z1):
    """Rounded rectangle from z0 to z1, centred on the origin."""
    return Pos(0, 0, z0) * extrude(RectangleRounded(x, y, r), z1 - z0)


def cyl(d, z0, z1, x=0, y=0):
    return Pos(x, y, z0) * Cylinder(d / 2, z1 - z0, align=(Align.CENTER, Align.CENTER, Align.MIN))


def box(x0, x1, y0, y1, z0, z1):
    return Pos((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2) * Box(x1 - x0, y1 - y0, z1 - z0)


def openings():
    """Everything cut through the walls, shared by tray and lid."""
    cuts = []
    # front: a round hole for each XLR nose (21.7 mm across). Tray and lid meet
    # on the holes' centre line, so each part carries half of every hole.
    for x in XLR_X:
        cuts.append(Pos(x, 40, XLR_Z) * Rot(-90, 0, 0) * Cylinder(
            XLR_R, 20, align=(Align.CENTER, Align.CENTER, Align.MIN)))
        cuts.append(box(x - 3.0, x + 3.0, 40, 60, XLR_Z, 26.0))   # room for the latch stem
        # recess behind the latch tab so it can be pressed in; open at the top
        # for a fingertip. Leaves WALL - LATCH_DEPTH of wall behind it.
        # It runs straight down into the round hole: a separate floor would
        # leave a knife edge of material between the floor and the hole.
        cuts.append(box(x - LATCH_W / 2, x + LATCH_W / 2, OUT_Y / 2 - LATCH_DEPTH, 60,
                        XLR_Z, Z_TOP + 2))
    # the webs between neighbouring holes would be under 1.5 mm thick near the
    # centre line (too thin to print), so that part is removed: the five holes
    # join into one opening
    cuts.append(box(XLR_X[0], XLR_X[-1], 40, 60, XLR_Z - WEB_CUT, XLR_Z + WEB_CUT))
    # back: RJ45 (flush with the board edge)
    cuts.append(box(-50.0, -33.0, -60, -44, 1.4, 15.8))
    # back: USB-C, sized for the plug's moulding (13 x 7)
    usb = Pos(44.5, -44, 3.25) * Rot(90, 0, 0) * extrude(RectangleRounded(13, 7, 2.5), 16)
    cuts.append(usb)
    # back: mode slide switch, with a shallow finger recess outside
    cuts.append(box(-59.6, -52.4, -60, -44, 0.8, 4.6))
    # (stops at the lid's tongue, so 1.5 mm of wall is left behind it)
    cuts.append(box(-61.0, -50.0, -60, -BOARD_Y / 2 - CLEAR - (WALL - LIP_T - LIP_GAP), 0.0, 6.5))
    return cuts


def tabs():
    """Snap tabs (added to the tray) and the matching cuts (taken from the lid)."""
    add, slits, lid_cut = [], [], []
    xo = OUT_X / 2
    for sx in (1, -1):
        for y in TAB_Y:
            add.append(box(*sorted((sx * (xo - LIP_T), sx * xo)), y - TAB_W / 2, y + TAB_W / 2,
                           Z_SPLIT, TAB_TOP))
            # hook: flat underside (holds the lid), sloped top (lets the lid push past)
            tri = Polygon((xo - LIP_T + 0.01, HOOK_Z0), (xo - LIP_T - HOOK, HOOK_Z0),
                          (xo - LIP_T - HOOK, HOOK_Z0 + 0.4),     # blunt tip, no knife edge
                          (xo - LIP_T + 0.01, HOOK_Z1), align=None)
            hook = Pos(0, y - HOOK_W / 2, 0) * Rot(90, 0, 0) * extrude(tri, HOOK_W)
            add.append(hook if sx == 1 else mirror(hook, Plane.YZ))
            for e in (-1, 1):
                ys = y + e * (TAB_W / 2 + TAB_SLIT / 2)
                slits.append(box(*sorted((sx * (xo - LIP_T - TAB_RELIEF), sx * (xo + 1))),
                                 ys - TAB_SLIT / 2, ys + TAB_SLIT / 2, TAB_ROOT, Z_LIP + 1))
            slits.append(box(*sorted((sx * (xo - LIP_T - TAB_RELIEF), sx * (xo - LIP_T))),
                             y - TAB_W / 2 - TAB_SLIT, y + TAB_W / 2 + TAB_SLIT, TAB_ROOT, Z_SPLIT))
            g = LIP_T + LIP_GAP
            lid_cut.append(box(*sorted((sx * (xo - g), sx * (xo + 1))),
                               y - TAB_W / 2 - 0.3, y + TAB_W / 2 + 0.3, Z_SPLIT - 1, TAB_TOP + 0.3))
            lid_cut.append(box(*sorted((sx * (IN_X / 2 - 1), sx * (xo - g + 0.1))),
                               y - HOOK_W / 2 - 0.5, y + HOOK_W / 2 + 0.5, HOOK_Z0 - 0.1, HOOK_Z1 + 0.3))
    return add, slits, lid_cut


def front_strip(z0, z1):
    """The front wall only (full width), between two heights. At the two ends it
    starts R_IN further back, where the inside corner's rounding begins, so the
    lid is not left with a knife edge there."""
    zone = box(-OUT_X, OUT_X, IN_Y / 2, OUT_Y, z0, z1)
    for sx in (1, -1):
        zone += box(*sorted((sx * IN_X / 2, sx * OUT_X)), IN_Y / 2 - R_IN, OUT_Y, z0, z1)
    return prism(OUT_X, OUT_Y, R_OUT, z0, z1) & zone


def front_cut(z0, z1):
    """What the lid gives up to the tray's front wall, plus the inside corners."""
    zone = box(-OUT_X, OUT_X, IN_Y / 2, OUT_Y, z0, z1)
    for sx in (1, -1):
        zone += box(*sorted((sx * (IN_X / 2 - R_IN), sx * OUT_X)), IN_Y / 2 - R_IN, OUT_Y, z0, z1)
    return zone


def tray():
    p = prism(OUT_X, OUT_Y, R_OUT, Z_BOTTOM, Z_SPLIT)
    p = chamfer(p.edges().group_by(Axis.Z)[0], 1.0)
    p -= prism(IN_X, IN_Y, R_IN, Z_FLOOR_IN, Z_SPLIT + 1)
    # lip: outer half of the wall continues upwards
    p += prism(OUT_X, OUT_Y, R_OUT, Z_SPLIT, Z_LIP) - prism(
        OUT_X - 2 * LIP_T, OUT_Y - 2 * LIP_T, R_OUT - LIP_T, Z_SPLIT - 1, Z_LIP + 1)
    for x, y in MOUNT:                       # board bosses with insert holes
        p += cyl(BOSS_D, Z_FLOOR_IN, 0, x, y)
    for x, y in BASE_MOUNT:                  # underside mounting bosses
        p += cyl(9.0, Z_FLOOR_IN, -0.4, x, y)
    for x, y in FEET:
        p += cyl(FOOT_D, Z_BOTTOM - FOOT_H, Z_BOTTOM, x, y)
    for x, y in MOUNT:
        p -= cyl(INSERT_HOLE_D, -INSERT_HOLE_DEPTH, 1, x, y)
        p -= Pos(x, y, -0.6) * Cone(INSERT_HOLE_D / 2, INSERT_HOLE_D / 2 + 0.6, 0.6,
                                    align=(Align.CENTER, Align.CENTER, Align.MIN))
    for x, y in BASE_MOUNT:
        p -= cyl(INSERT_HOLE_D, Z_BOTTOM - 1, Z_BOTTOM + INSERT_HOLE_DEPTH, x, y)
    p += front_strip(Z_SPLIT, XLR_Z)         # front wall rises to the XLR centre line
    add, slits, _ = tabs()
    for s in slits:
        p -= s
    for a in add:
        p += a
    for c in openings():
        p -= c
    return p


def lid():
    p = prism(OUT_X, OUT_Y, R_OUT, Z_LIP, Z_TOP)
    p = fillet(p.edges().group_by(Axis.Z)[-1], 1.6)
    # inner half of the wall reaches down inside the tray's lip
    t = LIP_T + LIP_GAP
    p += prism(OUT_X - 2 * t, OUT_Y - 2 * t, R_OUT - t, Z_SPLIT, Z_LIP)
    p -= prism(IN_X, IN_Y, R_IN, Z_SPLIT - 1, Z_ROOF)

    add = []
    for x in (-34.5, -11.5, 11.5, 34.5):     # ribs between the five ports
        add.append(box(x - 0.75, x + 0.75, -3, IN_Y / 2, 27.5, Z_ROOF))
    add.append(box(-IN_X / 2, IN_X / 2, -3.75, -2.25, 27.0, Z_ROOF))
    for a in add:
        p += a

    # vent slots high in both side walls
    for i in range(7):
        y = -17 + 5 * i
        p -= box(-OUT_X / 2 - 1, OUT_X / 2 + 1, y - 0.9, y + 0.9, 10, 24)
    # port numbers engraved in the top, above each XLR
    for i, x in enumerate(XLR_X):
        txt = extrude(Text(str(i + 1), 7, font_style=FontStyle.BOLD), 0.8)
        p -= Pos(x, 36, Z_TOP - 0.8) * Rot(0, 0, 180) * txt   # readable from the front
    # the logo, inset in the top; it reads from the front like the port numbers
    for pts in LOGO:
        shape = extrude(Polygon(*[(x * LOGO_SCALE, y * LOGO_SCALE) for x, y in pts], align=None),
                        LOGO_DEPTH + 1)
        p -= Pos(LOGO_POS[0], LOGO_POS[1], Z_TOP - LOGO_DEPTH) * Rot(0, 0, 180) * shape
    p -= front_cut(Z_SPLIT - 1, XLR_Z + FRONT_GAP)
    for c in tabs()[2]:
        p -= c
    for c in openings():
        p -= c
    return p


if __name__ == "__main__":
    out = Path(__file__).parent / "out"
    out.mkdir(exist_ok=True)
    parts = {"iridian-node-case-bottom": tray(), "iridian-node-case-top": lid()}
    for name, part in parts.items():
        solids = part.solids()
        print(f"{name}: {len(solids)} solid(s), volume {part.volume / 1000:.1f} cm3, "
              f"valid={part.is_valid}, size {part.bounding_box().size}")
        export_step(part, str(out / f"{name}.step"))
        export_stl(part, str(out / f"{name}.stl"), tolerance=0.02, angular_tolerance=0.2)
