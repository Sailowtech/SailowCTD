"""Dimensions of the casing (mm), shared by make_parts.py and build_assembly.py.

Z is the axis of the tube, z = 0 its bottom end (probe side), X is the
direction normal to the boards. CHECK = estimate, measure the real part.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
PARTS = os.path.join(HERE, "..", "parts")
PRINT = os.path.join(HERE, "..", "..", "print")
ASSEMBLY = os.path.join(HERE, "..", "CTD_assembly.FCStd")

# Blue Robotics 2" enclosure
TUBE_LEN, TUBE_OD, TUBE_ID = 300.0, 58.0, 49.5      # ID +/-1.5, 48.0 at worst
BORE_D, BORE_LEN = 51.25, 16.0      # ends of the tube
CAP_T = 21.5            # total thickness of the cap
CAP_PLUG = 15.7         # part inside the tube, up to the shoulder
CAP_OUT = CAP_T - CAP_PLUG
CAP_PLUG_D, CAP_CAVITY_D = 50.93, 46.0
HOLE_R = 14.1           # circle of the four M10 holes
THREAD_D, THREAD_LEN = 10.0, 20.0
BAR30_D, BAR30_LEN = 18.0, 16.1
VENT_D, VENT_LEN = 18.0, 25.0
PEN_D, PEN_LEN = 18.0, 25.0         # CHECK: WetLink M10
BLANK_D, BLANK_LEN = 18.0, 16.0     # CHECK

# Boards
PCB_T = 1.6
MAIN_L, EXT_L = 110.0, 66.0
MAIN_Z = 48.0           # its lower end, leaves room for the wires
MAIN_END = MAIN_Z + MAIN_L
EXT_Z = 35.0            # the boards share headers, 57 mm apart in KiCad
BOARD_GAP = 11.0        # CHECK: header + socket (8.5 + 2.5)
TERMINAL_H = 10.0       # CHECK: height of the TE 282834 terminal blocks
STACK_X, STACK_Y = -11.3, -20.2     # its back face and its left edge

# EZO circuits, on a printed tray in front of the main board
TRAY_X, TRAY_T = 1.5, 2.5           # back of the tray, thickness
CARRIER = (32.0, 42.0)              # Atlas isolated carrier board gen 2 (EZO-EC)
CARRIER_HOLES = (24.0, 34.0)
CARRIER_Y, CARRIER_Z = -5.0, 103.0  # its axis, its lower edge (SMA side up)
CARRIER_X = TRAY_X + TRAY_T + 3.0   # its back face
EZO_SIZE = (13.97, 20.16)           # bare EZO circuit (EZO-RTD)
RTD_Y, RTD_Z = 11.2, 72.0           # its axis, its lower edge
RTD_X = 9.0             # back of its shelf, in front of the extension board
DO_X, DO_Z = -13.1, 20.9            # bare EZO-DO on the spine of the chassis, below the main board:
                                    # its back (pins forward), its lower edge

# Battery: two protected 18650 cells in series, in a holder MPD BK-18650-PC4
CELL_D, CELL_LEN = 18.4, 68.5       # CHECK: XTAR 2600 mAh, 68.5 to 69.5 mm
HOLDER_LEN, HOLDER_W, HOLDER_H = 77.7, 40.2, 21.6
HOLDER_PLAY = 1.0
HOLDER_X = -9.7         # its back: centred, leaves room for the pins and the ties
BATTERY_Z = MAIN_END + 20.0        # room for the angled SMA plug

# Probes: diameter, length, cradle (one of 285, 345, 45, 105, 165 degrees)
EC = (12.0, 145.5, 105)
TEMPERATURE = (6.0, 100.0, 165)     # CHECK
OXYGEN = (12.0, 120.0, 285)         # Atlas lab grade, from its datasheet
OXYGEN_HEAD = (16.0, 36.2)          # its wider end, on the cable side
PROBE_TIP = -28.0       # just above the end of the penetrators
OXYGEN_TIP = -20.0      # higher: both rings must hold the thin part
