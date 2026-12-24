"""Routes of the cables: HARNESSES[name] = [(wire, colour, diameter, bend, points)].

Points are in the assembly (Z = axis of the tube), corners are rounded with
the radius "bend". Indicative routes: leave slack when cutting real wires.
"""
import math

import Part
from FreeCAD import Vector

import params as p
import part_shapes as pp

RED, BLACK, YELLOW = (0.85, 0.10, 0.10), (0.10, 0.10, 0.10), (0.95, 0.80, 0.10)
GREEN, BLUE, WHITE = (0.10, 0.60, 0.25), (0.15, 0.35, 0.85), (0.92, 0.92, 0.92)
JACKET, ORANGE = (0.22, 0.22, 0.25), (0.95, 0.45, 0.10)

WIRE, CABLE = 1.2, 5.0      # CHECK: outside diameters
PEN_IN = p.THREAD_LEN - p.CAP_OUT           # inner end of a penetrator
PEN_OUT = -p.CAP_OUT - p.PEN_LEN            # outer end
MAIN_END = p.BOARD_Z + p.STACK_L            # upper end of the main board
EZO = (3.0, 11.0, -7.0, 7.0, 108.0, 128.5)  # EZO-EC circuit, CHECK: no support yet
FUSE = (-13.4, 3.2, 193.0, 215.0)           # x, y, lower and upper ends
FUSE_D = 5.6
SWITCH_ANGLE = 225


def polar(r, a, z):
    return r * math.cos(math.radians(a)), r * math.sin(math.radians(a)), z


def outside(probe, down):
    """From the top of a probe, over, down along the tube, up in its penetrator."""
    def route(penetrator):
        d, length, a = probe
        r, top = pp.probe_axis(d), p.PROBE_TIP + length
        return [polar(r, a, top), polar(r, a, top + 30), polar(45, down, top + 30), polar(45, down, -60),
                polar(p.HOLE_R, penetrator, -60), polar(p.HOLE_R, penetrator, PEN_OUT)]
    return route


def main_y(kx):
    return p.STACK_Y + kx       # KiCad x -> y in the assembly


front, back = -7.6, -13.5       # x of the connectors of the main board
low = MAIN_END - p.MAIN_L + 1.0             # their mouth, at its lower end
pin_lo = p.BATTERY_Z + (p.HOLDER_LEN + p.HOLDER_PLAY) / 2 - 36.25
pin_hi = pin_lo + 72.5
xp, yp = p.HOLDER_X - 0.7, 9.9              # pins of the battery holder
sx, sy, _ = polar(p.HOLE_R, SWITCH_ANGLE, 0)
switch_in = p.TUBE_LEN + p.CAP_OUT - p.THREAD_LEN
fx, fy, f0, f1 = FUSE

HARNESSES = {
    "battery": [
        ("series link", ORANGE, WIRE, 2, [(xp, -yp, pin_hi), (xp - 1.3, -yp, pin_hi), (xp - 1.3, yp, pin_hi), (xp, yp, pin_hi)]),
        ("+ to fuse", RED, WIRE, 2, [(xp, yp, pin_lo), (xp - 2.6, yp, pin_lo), (fx, fy, pin_lo + 6), (fx, fy, f0)]),
        ("+ fuse to switch", RED, WIRE, 4, [(fx, fy, f1), (fx, fy, 266), (sx - 1.5, sy + 1.5, 272), (sx - 1.5, sy + 1.5, switch_in)]),
        ("+ switch to board", RED, WIRE, 4, [
            (sx + 1.5, sy - 1.5, switch_in), (sx + 1.5, sy - 1.5, 268), (fx, -1.5, 260), (fx, -1.5, 166.5),
            (-6.6, main_y(5.8), 164), (-6.6, main_y(5.8), MAIN_END - 0.6)]),
        ("- to board", BLACK, WIRE, 2, [
            (xp, -yp, pin_lo), (xp - 2.6, -yp, pin_lo), (fx, -4.2, 171), (fx, -4.2, 164.5),
            (-6.6, main_y(3.2), 162), (-6.6, main_y(3.2), MAIN_END - 0.6)]),
    ],
    "oxygen": [
        ("cable", JACKET, CABLE, 14, outside(p.OXYGEN, 326)(315)),
        ("sheath", JACKET, CABLE, 3, [polar(p.HOLE_R, 315, PEN_IN), polar(p.HOLE_R, 315, 19)]),
        ("V+", RED, WIRE, 3, [(9, -9, 19), (9, -9, 23), (front, main_y(10.6), 27), (front, main_y(10.6), low)]),
        ("GND", BLACK, WIRE, 3, [(9, -11, 19), (9, -11, 21), (front, main_y(15.6), 25), (front, main_y(15.6), low)]),
        ("CTD TX", GREEN, WIRE, 2, [(11, -11, 19), (11, -11, 23), (7, main_y(2.9), 29), (7, main_y(2.9), 35.8)]),
        ("CTD RX", WHITE, WIRE, 2, [(11, -9, 19), (11, -9, 24), (7, main_y(5.4), 30), (7, main_y(5.4), 35.8)]),
    ],
    "conductivity": [
        ("cable", JACKET, CABLE, 14, outside(p.EC, 145)(135)),
        ("coax", JACKET, 3.0, 5, [polar(p.HOLE_R, 135, PEN_IN), polar(p.HOLE_R, 135, 17), (-8, 8, 20), (16, 9, 30), (16, 9, 98),
                                  (7, 3, 102), (7, 3, EZO[4])]),
        ("3.3 V", RED, WIRE, 2, [(7, -5, EZO[4]), (7, -5, 104.5), (16, -5, 101.5), (16, -5, 31), (-4, -11, 31),
                                 (-4, -11, 41), (back, main_y(8.4), 42), (back, main_y(8.4), low)]),
        ("GND", BLACK, WIRE, 2, [(7, -3, EZO[4]), (7, -3, 104.5), (16, -3, 101.5), (16, -3, 31), (-3, -2, 31),
                                 (-3, 0, 41), (back, main_y(14.6), 42), (back, main_y(14.6), low)]),
        ("GPIO_1", GREEN, WIRE, 2, [(7, -1, EZO[4]), (7, -1, 104.5), (16, -1, 101.5), (16, -1, 33.4), (-4, 13, 33.4),
                                    (-4, 15, 41), (back, main_y(35.3), 42), (back, main_y(35.3), low)]),
        ("GPIO_2", BLUE, WIRE, 2, [(7, 0.6, EZO[4]), (7, 0.6, 104.5), (16, 1, 101.5), (16, 1, 31), (-4, 9, 31),
                                   (-4, 9, 41), (back, main_y(34.0), 42), (back, main_y(34.0), low)]),
    ],
    "temperature": [
        ("cable", JACKET, CABLE, 14, outside(p.TEMPERATURE, 208)(225)),
        ("free end", JACKET, 3.0, 3, [polar(p.HOLE_R, 225, PEN_IN), polar(p.HOLE_R, 225, 18), (-3.5, -8, 20)]),
    ],
    "bar30": [
        (wire, colour, WIRE, 2, [(10 + dx, 10 + dy, PEN_IN), (10 + dx, 10 + dy, 16 + 1.7 * i), (17, y + 3, 25 + 1.7 * i),
                                 (17, y, 32 + 1.7 * i), (17, y, z), (11.6, main_y(4.5), z)])
        for i, (wire, colour, dx, dy, y, z) in enumerate((
            ("GND", BLACK, 0.9, -0.9, -12.8, 72.9), ("3.3 V", RED, 0.9, 0.9, -11.2, 75.4),
            ("SDA", WHITE, -0.9, -0.9, -9.6, 78.0), ("SCL", GREEN, -0.9, 0.9, -8.0, 80.5)))
    ],
}


def tube(points, d, bend):
    """Round wire along the points. Returns (solid, smallest radius, length)."""
    pts = [Vector(*q) for q in points]
    edges, start, smallest = [], pts[0], bend
    for a, b, c in zip(pts, pts[1:], pts[2:]):
        u, v = (a - b).normalize(), (c - b).normalize()
        half = u.getAngle(v) / 2
        if half > math.pi / 2 - 1e-4:
            continue
        room = min((b - a).Length, (c - b).Length) * 0.499
        t = min(bend / math.tan(half), room)
        r = t * math.tan(half)
        smallest = min(smallest, r)
        p1, p2 = b + u * t, b + v * t
        middle = b + (u + v).normalize() * (r / math.sin(half) - r)
        if (p1 - start).Length > 1e-6:
            edges.append(Part.makeLine(start, p1))
        edges.append(Part.Arc(p1, middle, p2).toShape())
        start = p2
    edges.append(Part.makeLine(start, pts[-1]))
    path = Part.Wire(edges)
    ring = Part.Wire(Part.makeCircle(d / 2, pts[0], pts[1] - pts[0]))
    s = path.makePipeShell([ring], True, False)
    if s.ShapeType != "Solid":
        s = Part.Solid(s)
    if s.Volume < 0:
        s.reverse()
    if not s.isValid():
        raise RuntimeError("invalid cable")
    return s, smallest, path.Length


def switch():
    """M10 switch, simplified. CHECK: size, and depth inside the enclosure."""
    return pp.cyl(9, -10, 0).fuse(pp.cyl(6, -18, -9)).fuse(pp.cyl(p.THREAD_D / 2, 0, p.THREAD_LEN)).removeSplitter()


def fuse():
    x, y, z0, z1 = FUSE
    return pp.cyl(FUSE_D / 2, z0, z1, x, y)
