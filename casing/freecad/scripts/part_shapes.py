"""Parts designed for the CTD casing, called by make_parts.py: the chassis and
the EZO tray are 3D-printed, the probe ring is turned and
milled in aluminium.

Every function returns a shape placed in the assembly (Z = axis of the tube,
z = 0 = bottom end of the tube). Everything is in mm.
"""
import math

import Part
from FreeCAD import Rotation, Vector

X, Y, Z = Vector(1, 0, 0), Vector(0, 1, 0), Vector(0, 0, 1)

# ------------------------------------------------------------------ chassis
CH_R = 23.5             # outside radius: goes in the narrowest tube (48.0 mm)
CH_BACK, CH_FACE = -21.0, -17.0     # back and front faces of the spine (x)
CH_HALF_W = 14.0
CAP_SCREW_R = 21.5      # M3 threaded holes on the inner face of the cap
INSERT_D, INSERT_L = 4.0, 6.0       # M3 heat-set insert
M3_CLEAR, M3_TAP = 3.4, 2.5         # clearance, screw straight in the plastic

# -------------------------------------------------------------- probe rings
# Aluminium 6061-T6: turned ring, five slots with an 8 mm end mill, one saw cut
RING_RI, RING_RO = 30.0, 37.0       # 1 mm of rubber around the 58.0 +/- 0.5 mm tube
RING_H = 12.0
SLOT_W, SLOT_DEPTH = 8.0, 3.0
RING_GAP = 3.0
GAP_ANGLE = 225.0                   # side of the locking cord: no probe there
CRADLES = (285.0, 345.0, 45.0, 105.0, 165.0)


def cyl(r, z0, z1, x=0.0, y=0.0):
    return Part.makeCylinder(r, z1 - z0, Vector(x, y, z0))


def box(x0, x1, y0, y1, z0, z1):
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, Vector(x0, y0, z0))


def around(shape, angle):
    s = shape.copy()
    s.rotate(Vector(), Z, angle)
    return s


def chassis(cap_face, x_board, holes, bat_z0, bat_z1, x_bat, ezo, ezo_at):
    """One part screwed on the bottom cap: holds the boards and the battery.

    cap_face: z of the inner face of the cap
    x_board: x of the back face of the main board
    holes: [(y, z, kind)] mounting holes of the main board
    bat_z0, bat_z1, x_bat: ends and back face of the battery holder
    ezo, ezo_at: size of the bare EZO-DO circuit, x of its back and z of its
        lower edge. It lies in a pocket on the spine, pins forward.
    """
    foot_t, shelf = 5.0, 2.5
    top = bat_z1 + 3.7
    add = [cyl(CH_R, cap_face, cap_face + foot_t).cut(cyl(18.5, cap_face - 1, cap_face + foot_t + 1)),
           box(CH_BACK, CH_FACE, -CH_HALF_W, CH_HALF_W, cap_face, top)]
    for a in (0, 90, 270):      # material around the three screws
        add.append(around(box(16.5, CH_R, -5, 5, cap_face, cap_face + foot_t), a))
    for y in (-CH_HALF_W, CH_HALF_W - 3):       # ribs between foot and spine
        z = cap_face + foot_t - 0.1
        tri = Part.makePolygon([Vector(CH_FACE - 1, y, z), Vector(-8, y, z),
                                Vector(CH_FACE - 1, y, z + 14), Vector(CH_FACE - 1, y, z)])
        add.append(Part.Face(tri).extrude(Vector(0, 3, 0)))
    for z0 in (bat_z0 - 3.5, bat_z1 + 0.5):     # end stops of the battery
        plate = cyl(CH_R, z0, z0 + 3.2)
        plate = plate.cut(box(15, 30, -6, 6, z0 - 1, z0 + 5))
        for y in (-20.5, 20.5):
            plate = plate.cut(cyl(4, z0 - 1, z0 + 5, 4, y))
        add.append(plate)
    for y0, y1 in ((-CH_HALF_W, -CH_HALF_W + 3), (CH_HALF_W - 3, CH_HALF_W)):
        # rails under the holder: its pins and the wires go between them
        add.append(box(CH_FACE - 1, x_bat, y0, y1, bat_z0 - 1, bat_z1 + 1))
    for y, z, kind in holes:
        add.append(Part.makeCylinder(4.0 if kind == "insert" else 3.25, x_board - CH_FACE + 1,
                                     Vector(CH_FACE - 1, y, z), X))
        if abs(y) > CH_HALF_W - 4:      # boss on the edge of the spine: tie it in
            y0, y1 = sorted((y, math.copysign(8.0, y)))
            add.append(box(CH_FACE - 1, x_board - 2.0, y0, y1, z - 3.25, z + 3.25))
    ex, ez = ezo_at
    half, ledge = ezo[0] / 2 + 0.2, ex - 1.6        # ledge: under the edges of the PCB
    for i in (-1, 1):
        y0, y1 = sorted((i * 5.0, i * (half + 1.2)))
        add.append(box(CH_FACE - 1, ledge, y0, y1, ez - 1.2, ez + ezo[1] + 0.2))
        y0, y1 = sorted((i * half, i * (half + 1.2)))
        add.append(box(CH_FACE - 1, ex + 1.0, y0, y1, ez - 1.2, ez + ezo[1] + 0.2))
    add.append(box(CH_FACE - 1, ex + 1.0, -half - 1.2, half + 1.2, ez - 1.4, ez - 0.2))
    s = add[0].multiFuse(add[1:])

    sub = []
    z = ez + ezo[1] / 2                             # cable tie around the circuit and the spine
    sub.append(box(CH_BACK - 1, CH_BACK + 1.8, -10.2, 10.2, z - 1.8, z + 1.8))
    for i in (-1, 1):
        y0, y1 = sorted((i * half, i * 10.2))
        sub.append(box(CH_BACK - 1, 0, y0, y1, z - 1.8, z + 1.8))
    for a in (0, 90, 270):
        x, y = CAP_SCREW_R * math.cos(math.radians(a)), CAP_SCREW_R * math.sin(math.radians(a))
        sub += [cyl(M3_CLEAR / 2, cap_face - 1, cap_face + foot_t + 1, x, y),
                cyl(3.0, cap_face + shelf, cap_face + foot_t + 1, x, y)]
    for y, z, kind in holes:
        at = Vector(x_board, y, z)
        if kind == "insert":
            sub += [Part.makeCylinder(INSERT_D / 2, INSERT_L, at, -X), Part.makeCylinder(1.6, 9.0, at, -X)]
        else:
            sub.append(Part.makeCylinder(M3_TAP / 2, 8.0, at, -X))
    span = bat_z1 - bat_z0
    for z in (bat_z0 + 0.25 * span, bat_z0 + 0.75 * span):  # two cable ties
        for y in (-10, 7):
            sub.append(box(CH_BACK - 1, CH_FACE + 1, y, y + 3, z - 3, z + 3))
        sub.append(box(CH_BACK - 1, CH_BACK + 1.8, -10, 10, z - 3, z + 3))
        sub.append(box(CH_FACE, x_bat + 1, -20, 20, z - 3, z + 3))      # through the rails
    # wires behind the holder, from the switch on the top cap down to the board
    sub.append(box(CH_FACE, x_bat, -6, 6, bat_z0 - 5, bat_z1 + 5))
    s = s.cut(sub[0].multiFuse(sub[1:]))
    # inside the tube, and a flat back so that it prints lying on the bed
    s = s.common(cyl(CH_R, cap_face, top)).common(box(CH_BACK, 40, -40, 40, cap_face, top))
    return s.removeSplitter()


def battery_holder(length, width, height, cell_d, cell_len):
    """MPD BK-18650-PC4, simplified: back at x = 0, lower end at z = 0."""
    s = box(0, height, -width / 2, width / 2, 0, length)
    end, y = (length - cell_len) / 2, width / 2 - 1.0 - cell_d / 2
    sub = [box(2 + cell_d / 2, height + 1, -width / 2 - 1, width / 2 + 1, 12, length - 12)]
    for side in (-1, 1):
        sub += [cyl(cell_d / 2 + 0.1, end - 0.1, length - end + 0.1, 2.1 + cell_d / 2, side * y),
                box(2 + cell_d / 2, height + 1, side * y - cell_d / 2, side * y + cell_d / 2,
                    end - 0.1, length - end + 0.1)]
    return s.cut(sub[0].multiFuse(sub[1:])).removeSplitter()


def spacer(x0, length, y, z):
    """Between the two boards, on the screw that goes through both."""
    p = Vector(x0, y, z)
    return Part.makeCylinder(3.0, length, p, X).cut(Part.makeCylinder(M3_CLEAR / 2, length, p, X))


def ezo_tray(x_board, board_end, hole, x, t, carrier, carrier_holes, carrier_at, ezo, ezo_at):
    """In front of the main board, above the extension board. One M3 x 20
    countersunk screw, and a lip on the end of the board that stops it turning.
    Carries the isolated carrier board of the EZO-EC (with its own screws) and
    the bare EZO-RTD circuit (in a pocket, with a cable tie).

    x_board, board_end: front face and upper end of the main board
    hole: (y, z) of its upper mounting hole
    x, t: back face and thickness of the tray
    carrier_at: (y of the axis, z of the lower edge); ezo_at: the same and x
    """
    cy, cz = carrier_at
    ey, ez, ex = ezo_at
    left, right, front, shelf = ey - ezo[0] / 2 - 1.0, ey + ezo[0] / 2 + 1.0, x + t, ex + t
    s = [box(x, front, cy - 15.5, 11.5, cz, cz + carrier[1]),
         box(x, front, 5, right, cz - 0.8, cz + 12),
         box(x, shelf, 11.6, right, cz - 0.8, cz + 3.2),        # step up to the shelf
         box(ex, shelf, 11.6, right, ez, cz + 3.2),
         box(ex, shelf, left, right, ez - 1.0, ez + ezo[1] + 1.0),
         box(shelf - 0.5, shelf + 1.2, left, right, ez - 1.0, ez + ezo[1] + 1.0),
         box(x, front, -6, 8, cz + carrier[1] - 1, board_end + 2.7),
         box(x_board - 2.6, front, -6, 8, board_end + 0.2, board_end + 2.7)]
    y, z = hole
    s.append(Part.makeCylinder(3.0, x + 0.5 - x_board, Vector(x_board, y, z), X))
    pads = [(cy + i * carrier_holes[0] / 2, cz + carrier[1] / 2 + j * carrier_holes[1] / 2)
            for i in (-1, 1) for j in (-1, 1)]
    s += [Part.makeCylinder(3.0, t + 3.0, Vector(x, a, b), X) for a, b in pads]
    s = s[0].multiFuse(s[1:])

    sub = [box(shelf, shelf + 5, ey - ezo[0] / 2 - 0.2, ey + ezo[0] / 2 + 0.2, ez - 0.2, ez + ezo[1] + 0.2)]
    for b in (ez + 1.2, ez + ezo[1] - 1.2):         # its two rows of pins
        sub.append(box(ex - 1, shelf + 1, ey - 4.5, ey + 4.5, b - 1.8, b + 1.8))
    middle = ez + ezo[1] / 2                        # notches for the cable tie
    for a, b in ((left - 1, left + 0.6), (right - 0.6, right + 1)):
        sub.append(box(ex - 1, shelf + 5, a, b, middle - 1.8, middle + 1.8))
    sub += [Part.makeCylinder(M3_CLEAR / 2, 40, Vector(x_board - 1, y, z), X),
            Part.makeCone(M3_CLEAR / 2, 3.2, 1.7, Vector(front - 1.7, y, z), X),
            Part.makeCylinder(3.2, 5, Vector(front, y, z), X)]
    sub += [Part.makeCylinder(M3_TAP / 2, t + 5, Vector(x - 1, a, b), X) for a, b in pads]
    return s.cut(sub[0].multiFuse(sub[1:])).removeSplitter()


def ezo_circuit(width, length):
    """Bare EZO circuit: back at x = 0, centred on y, lower edge at z = 0."""
    s = [box(0, 1.6, -width / 2, width / 2, 0, length), box(1.6, 3.4, -4, 4, 6, 14)]
    for z in (1.2, length - 1.2):
        s += [box(-6, 0, y - 0.3, y + 0.3, z - 0.3, z + 0.3) for y in (-2.54, 0, 2.54)]
    return Part.makeCompound([s[0].fuse(s[1])] + s[2:])


def carrier_board(size, holes, ezo):
    """Atlas isolated carrier board gen 2 with its EZO circuit, simplified:
    back at x = 0, centred on y, lower edge at z = 0, SMA connector down."""
    w, h = size
    pcb = box(0, 1.6, -w / 2, w / 2, 0, h)
    for i in (-1, 1):
        for j in (-1, 1):
            pcb = pcb.cut(Part.makeCylinder(1.5, 2, Vector(-0.1, i * holes[0] / 2, h / 2 + j * holes[1] / 2), X))
    top = ezo_circuit(*ezo).Solids[0]
    top.translate(Vector(8.6, 0, (h - ezo[1]) / 2))
    s = [pcb, top, box(-1.0, 6.0, -5, 5, -1.7, 0), cyl(3.1, -14.2, -1.7, 2.3)]
    s += [box(1.6, 8.6, -3.8, 3.8, z, z + 2.5) for z in (h / 2 - 10.1, h / 2 + 7.6)]
    s += [box(1.6, 4.1, -6.4, 6.4, h - 5, h - 2.5)]
    s += [box(2.5, 3.1, y - 0.3, y + 0.3, h - 2.5, h + 6) for y in (-5.08, -2.54, 0, 2.54, 5.08)]
    return Part.makeCompound(s)


def probe_axis(d):
    """Distance from the axis of the tube to the axis of a probe of diameter d
    lying in a slot: on its edges, or on its floor if the probe is thin."""
    r, half = d / 2, SLOT_W / 2
    floor = RING_RO - SLOT_DEPTH
    if r <= half:
        return floor + r
    edge = math.sqrt(RING_RO ** 2 - half ** 2)
    return max(floor + r, edge + math.sqrt(r * r - half * half))


def probe_ring():
    """Split ring with identical slots for any round probe from 5 mm up. One
    hose clamp around the probes holds them and closes the ring on the tube."""
    s = cyl(RING_RO, 0, RING_H).cut(cyl(RING_RI, -1, RING_H + 1))
    cuts = [around(box(RING_RO - SLOT_DEPTH, RING_RO + 5, -SLOT_W / 2, SLOT_W / 2, -1, RING_H + 1), a)
            for a in CRADLES]
    cuts.append(around(box(RING_RI - 5, RING_RO + 5, -RING_GAP / 2, RING_GAP / 2, -1, RING_H + 1), GAP_ANGLE))
    return s.cut(cuts[0].multiFuse(cuts[1:])).removeSplitter()


def for_print(shape, rotation=None):
    """Copy of the shape as it lies on the bed of the printer."""
    s = shape.copy()
    if rotation:
        s.Placement.Rotation = rotation
    b = s.BoundBox
    s.translate(Vector(-b.Center.x, -b.Center.y, -b.ZMin))
    return s


ON_ITS_BACK = Rotation(Y, -90)
