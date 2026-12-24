"""Write every part of the casing as its own STEP file in ../parts, and the
STL files of the printed parts in casing/print.

Overwrites the parts it generates (not the boards nor the Blue Robotics
files): run it after a change in params.py or part_shapes.py, then run
build_assembly.py. From a terminal: freecadcmd make_parts.py
"""
import math
import os
import sys

import MeshPart
import Part
from FreeCAD import Rotation, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
for m in ("params", "part_shapes", "cables"):
    sys.modules.pop(m, None)
import params as p  # noqa: E402
import part_shapes as pp  # noqa: E402
import cables  # noqa: E402


def write(name, shape):
    if not shape.isValid():
        raise RuntimeError(name + ": invalid shape")
    shape.exportStep(os.path.join(p.PARTS, name + ".step"))
    print("%s.step" % name)


def write_printed(name, shape, rotation=None):
    if len(shape.Solids) != 1:
        raise RuntimeError("%s: %d separate bodies" % (name, len(shape.Solids)))
    write(name, shape)
    mesh = MeshPart.meshFromShape(Shape=pp.for_print(shape, rotation), LinearDeflection=0.05, AngularDeflection=0.2)
    if not mesh.isSolid():
        raise RuntimeError(name + ": open mesh")
    mesh.write(os.path.join(p.PRINT, name + ".stl"))


def fitting(d, length):
    """Screwed in an M10 hole. z = 0 is the face against the cap, thread up."""
    return pp.cyl(d / 2, -length, 0).fuse(pp.cyl(p.THREAD_D / 2, 0, p.THREAD_LEN))


def board_boxes(boxes, board_len):
    """Connectors that have no 3D model: (x0, x1, y0, y1, h0, h1), x and y as
    in KiCad, h above the front of the board. Origin: back of the PCB, left
    edge, lower end."""
    return Part.makeCompound([
        pp.box(p.PCB_T + h0, p.PCB_T + h1, x0, x1, board_len - y1, board_len - y0)
        for x0, x1, y0, y1, h0, h1 in boxes])


os.makedirs(p.PARTS, exist_ok=True)
os.makedirs(p.PRINT, exist_ok=True)

# ----------------------------------------------------------- printed parts
bat0 = p.BATTERY_Z


def main_hole(kx, ky, kind):
    """Mounting hole of the main board, from its position in KiCad."""
    return p.STACK_Y + kx, p.MAIN_END - ky, kind


holes = [main_hole(36.0, 93.5, "tap"), main_hole(13.0, 79.5, "insert"), main_hole(16.5, 22.5, "insert")]
chassis = pp.chassis(p.CAP_PLUG, p.STACK_X, holes,
    bat0, bat0 + p.HOLDER_LEN + p.HOLDER_PLAY, p.HOLDER_X, p.EZO_SIZE, (p.DO_X, p.DO_Z))
chassis.translate(Vector(0, 0, -p.CAP_PLUG))        # z = 0: face against the cap
write_printed("chassis", chassis, pp.ON_ITS_BACK)
write_printed("board_spacer", pp.spacer(0, p.BOARD_GAP, 0, 0), pp.ON_ITS_BACK)
write_printed("ezo_tray", pp.ezo_tray(
    p.STACK_X + p.PCB_T, p.MAIN_END, holes[2][:2], p.TRAY_X, p.TRAY_T, p.CARRIER, p.CARRIER_HOLES,
    (p.CARRIER_Y, p.CARRIER_Z), p.EZO_SIZE, (p.RTD_Y, p.RTD_Z, p.RTD_X)), pp.ON_ITS_BACK)
write("probe_ring_aluminium", pp.probe_ring())       # to be machined, twice

# ------------------------------------------- bought parts, simplified shapes
write("bar30_sensor", fitting(p.BAR30_D, p.BAR30_LEN))
write("penetrator_M10", fitting(p.PEN_D, p.PEN_LEN))
write("vent_plug_M10", fitting(p.VENT_D, p.VENT_LEN))
write("blank_plug_M10", fitting(p.BLANK_D, p.BLANK_LEN))
write("battery_holder_2x18650", pp.battery_holder(
    p.HOLDER_LEN, p.HOLDER_W, p.HOLDER_H, p.CELL_D, p.CELL_LEN))
write("battery_cell_18650", pp.cyl(p.CELL_D / 2, 0, p.CELL_LEN))
for name, (d, length, _) in (("probe_conductivity", p.EC), ("probe_temperature", p.TEMPERATURE)):
    write(name, pp.cyl(d / 2, 0, length))           # z = 0: tip

d, length, _ = p.OXYGEN
write("probe_oxygen", pp.cyl(d / 2, 0, length).fuse(
    pp.cyl(p.OXYGEN_HEAD[0] / 2, length - p.OXYGEN_HEAD[1], length)))

T = p.TERMINAL_H
write("extension_board_terminals", board_boxes([
    (1.4, 14.5, 58.8, 65.2, 0, T), (32.8, 39.2, 34.9, 55.7, 0, T),
    (16.3, 39.6, 58.8, 65.2, 0, T), (0.9, 7.4, 43.9, 57.1, 0, T)], p.EXT_L))
write("main_board_modules", board_boxes([
    (0.8, 8.2, 0.7, 13.3, 0, 6.1),                  # battery connector
    (31.5, 39.5, 5.5, 13.5, 0, 1.0),                # ISP1807
    (20.7, 38.3, 19.7, 42.7, 2.5, 9.7)], p.MAIN_L))  # RTC module, CHECK

# Simplified enclosure, for those who do not have the Blue Robotics files.
# Same origins as them: tube along -X, cap from its inner face (z = 0) outwards
tube = pp.cyl(p.TUBE_OD / 2, 0, p.TUBE_LEN).cut(pp.cyl(p.TUBE_ID / 2, -1, p.TUBE_LEN + 1).multiFuse([
    pp.cyl(p.BORE_D / 2, -1, p.BORE_LEN), pp.cyl(p.BORE_D / 2, p.TUBE_LEN - p.BORE_LEN, p.TUBE_LEN + 1)]))
tube.rotate(Vector(), Vector(0, 1, 0), -90)
write("simplified_tube", tube)
cap = pp.cyl(p.CAP_PLUG_D / 2, 0, p.CAP_PLUG).fuse(pp.cyl(p.TUBE_OD / 2, p.CAP_PLUG, p.CAP_T))
cap = cap.cut(pp.cyl(p.CAP_CAVITY_D / 2, -1, p.CAP_PLUG).multiFuse([
    pp.cyl(p.THREAD_D / 2, -1, p.CAP_T + 1, p.HOLE_R * math.cos(math.radians(a)),
           p.HOLE_R * math.sin(math.radians(a))) for a in (0, 90, 180, 270)]))
write("simplified_cap", cap)

# ------------------------------------------------------------------- wiring
write("switch_M10", cables.switch())
write("fuse", cables.fuse())
write("ezo_ec_carrier", pp.carrier_board(p.CARRIER, p.CARRIER_HOLES, p.EZO_SIZE))
write("ezo_rtd_circuit", pp.ezo_circuit(*p.EZO_SIZE))
write("ezo_do_circuit", pp.ezo_circuit(*p.EZO_SIZE))
write("sma_plug", cables.sma_plug())
write("jst_gh_plug", cables.jst_plug())
for name, wires in cables.HARNESSES.items():
    solids = []
    for wire, _, d, bend, points in wires:
        solid, radius, length = cables.tube(points, d, bend)
        solids.append(solid)
        print("  %-13s %-18s bend %4.1f mm  length %4.0f mm" % (name, wire, radius, length))
    write("cable_" + name, Part.makeCompound(solids))
