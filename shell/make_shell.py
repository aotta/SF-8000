#!/usr/bin/env python3
"""
SF-8000 shell (PCB v0.5) - two printable halves in the style of the Sega SC-3000 /
SG-1000 cartridges, with the same outer size, split line and screw posts as the
SD-1000 shell (108 x 82 x 21 mm, posts on the two Sega holes).

Openings: OLED window, microSD slot (with fingertip notch), USB-C of the WeAct module
in the top end, the two LEDs, serial connector J3 on the side.

Output: sf8000_bottom.stl, sf8000_top.stl (top already turned upside down for printing),
preview images. Every measure is a parameter below: change it and run again
(python3 make_shell.py). Needs numpy, scipy, scikit-image, pillow, matplotlib.

Coordinates of the shell (mm): X along the insertion (+X = edge connector, open end),
Y across (+Y = side of the microSD and of the serial port), Z up (0 = back face,
21 = front face with the display). PCB coordinates (KiCad, px/py) are converted with
X = py - 67.13, Y = px - 108.5: the two Sega holes (82 / 135, 71.13) end up at
X = 4, Y = -/+26.5, like on the SD-1000.
"""
import os, sys
import numpy as np
from scipy import ndimage
from skimage import measure
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
RES = 0.2                      # voxel size (mm): 0.2 for printing, 0.4 for quick tries

# ------------------------------------------------------------------ parameters
L0, L1 = -54.0, 54.0           # outer length (X): closed end, open end (Sega size, 108 mm)
W = 41.0                       # half width (Y)
H = 21.0                       # total thickness
R_EDGE = 1.8                   # rounding of the outer edges
WALL = 1.5                     # side walls
END_WALL = 2.0                 # closed end wall
FLOOR = 1.7                    # back plate
ROOF = 1.5                     # front plate
SPLIT_LO, SPLIT_HI = 9.0, 10.5 # overlap of the two halves (tongue and groove)
GAP = 0.15                     # clearance between the halves

PCB_SHIFT = 3.9                # PCB moved towards the closed end, so the gold fingers end 1 mm inside the shell
def pcb_x(py): return py - 67.13 - PCB_SHIFT
def pcb_y(px): return px - 108.5

PCB_BOT = 7.7                  # PCB rests on the back half at this height
PCB_T = 1.6
PCB_TOP = PCB_BOT + PCB_T      # 9.3

POSTS = [(pcb_x(71.13), pcb_y(82.0)), (pcb_x(71.13), pcb_y(135.0))]
POST_OD_BASE, POST_OD_PIN, POST_OD_TOP = 9.0, 6.0, 9.0   # PCB holes are 6.35
SCREW_HOLE, SCREW_HEAD, SCREW_HEAD_DEPTH, PILOT = 2.4, 4.8, 1.6, 1.9
# front bosses: brass heat-set insert M2 (OD ~3.5, length 4) + M2 x 12 screw from the back.
# INSERT = False: plain pilot hole for a self-tapping screw (wears out after some openings)
INSERT, INSERT_D, INSERT_L = True, 3.2, 4.5
COUNTERSUNK = True             # 90 deg countersink for flat-head screws (M2 DIN 965 / ISO 10642, head 3.8 mm)
CSK_D = 4.2                    # countersink diameter at the back face
BOSS_FILLET = 3.0              # flare where the boss meets the front plate
GUSSET_T, GUSSET_L = 1.6, 7.0  # ribs around each boss (+ a full rib to the side wall)

# components (from the v0.5 layout)
USB_Y = pcb_y(105.2)                      # WeAct module centre: USB-C in the middle of its top edge
USB_Z = PCB_TOP + 2.5 + 1.2 + 1.6         # spacers 2.5 mm, module PCB 1.2, half of the receptacle
USB_W, USB_H = 13.0, 7.4                  # opening for the plug (overmold ~12 x 6.5)
LED_DX, LED_DY = -0.3, 0.9                # holes moved from the footprint: +X = towards the centre, +Y = towards the microSD side
LEDS = [(pcb_x(24.2) + LED_DX, pcb_y(127.8) + LED_DY), (pcb_x(31.0) + LED_DX, pcb_y(127.8) + LED_DY)]
LED_D = 3.4
OLED_CX, OLED_CY = pcb_x(39.33), pcb_y(78.0)     # centre of the visible area of the 0.91" OLED
OLED_WX, OLED_WY = 26.0, 9.0              # window (active area 22.4 x 5.6)
SD_CX = pcb_x(45.6)                       # microSD card centre (inserted from +Y side)
SD_W, SD_Z0, SD_Z1 = 16.5, PCB_TOP - 2.0, PCB_TOP + 3.5
SD_NOTCH_W, SD_NOTCH_Z = 13.0, PCB_TOP + 6.0   # squared fingertip notch above the card
J3_X0, J3_X1 = pcb_x(23.0) - 4.3, pcb_x(23.0 + 5 * 2.54) + 1.8   # 6 pins, horizontal
J3_Z0, J3_Z1 = PCB_TOP - 1.3, PCB_TOP + 6.0
SD_X0 = J3_X1 + 1.5                         # keep a 1.5 mm pillar between the serial and microSD openings
SERIAL_SLOT = True
LIP_X0, LIP_X1 = pcb_x(105.73), pcb_x(107.33)              # partition ("membrane") where the gold fingers start: hides the inside
SPLIT_FRONT = 9.6                         # in front of the partition the halves meet flat (no tongue in the way)
TEXT = "SF-8000"
SUBTEXT = "ULTIMATE CONTROL STATION"
TEXT_DEPTH = 0.6
FONT = next((f for f in (os.path.join(HERE, "segoeuib.ttf"), "C:/Windows/Fonts/segoeuib.ttf",
                          "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf") if os.path.exists(f)), None)
RIBS = True                               # grip ribs on the side, like the Sega shells

# ------------------------------------------------------------------ SDF helpers
class Grid:
    def __init__(self, z0, z1):
        self.x = np.arange(L0 - 2, L1 + 4, RES, dtype=np.float32)
        self.y = np.arange(-W - 2, W + 2, RES, dtype=np.float32)
        self.z = np.arange(z0, z1, RES, dtype=np.float32)
        self.X = self.x[:, None, None]; self.Y = self.y[None, :, None]; self.Z = self.z[None, None, :]
        self.shape = (len(self.x), len(self.y), len(self.z))

def box(g, x0, x1, y0, y1, z0, z1):
    cx, cy, cz = (x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2
    hx, hy, hz = (x1 - x0) / 2, (y1 - y0) / 2, (z1 - z0) / 2
    qx = np.abs(g.X - cx) - hx; qy = np.abs(g.Y - cy) - hy; qz = np.abs(g.Z - cz) - hz
    out = np.sqrt(np.maximum(qx, 0) ** 2 + np.maximum(qy, 0) ** 2 + np.maximum(qz, 0) ** 2)
    ins = np.minimum(np.maximum(np.maximum(qx, qy), qz), 0)
    return (out + ins).astype(np.float32)

def roundbox(g, x0, x1, y0, y1, z0, z1, r):
    cx, cy, cz = (x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2
    qx = np.abs(g.X - cx) - ((x1 - x0) / 2 - r)
    qy = np.abs(g.Y - cy) - ((y1 - y0) / 2 - r)
    qz = np.abs(g.Z - cz) - ((z1 - z0) / 2 - r)
    out = np.sqrt(np.maximum(qx, 0) ** 2 + np.maximum(qy, 0) ** 2 + np.maximum(qz, 0) ** 2)
    ins = np.minimum(np.maximum(np.maximum(qx, qy), qz), 0)
    return (out + ins - r).astype(np.float32)

def cyl_z(g, cx, cy, r, z0, z1):
    d = np.sqrt((g.X - cx) ** 2 + (g.Y - cy) ** 2) - r
    dz = np.abs(g.Z - (z0 + z1) / 2) - (z1 - z0) / 2
    return (np.sqrt(np.maximum(d, 0) ** 2 + np.maximum(dz, 0) ** 2) + np.minimum(np.maximum(d, dz), 0)).astype(np.float32)

def cyl_y(g, cx, cz, r, y0, y1):
    d = np.sqrt((g.X - cx) ** 2 + (g.Z - cz) ** 2) - r
    dy = np.abs(g.Y - (y0 + y1) / 2) - (y1 - y0) / 2
    return (np.sqrt(np.maximum(d, 0) ** 2 + np.maximum(dy, 0) ** 2) + np.minimum(np.maximum(d, dy), 0)).astype(np.float32)

def rounded_slot_x(g, x0, x1, ycen, w, zc, h, r):          # opening through the closed end
    return roundbox(g, x0, x1, ycen - w / 2, ycen + w / 2, zc - h / 2, zc + h / 2, r)

U = np.minimum
def D(a, b): return np.maximum(a, -b)
def I(a, b): return np.maximum(a, b)

def text_sdf(g, z0, z1):
    """Engraved text on the front face: 2D distance field of the rendered text, extruded."""
    ppm = 20                                   # pixels per mm
    xs, ys = (L0, -6.0), (-W, W)
    img = Image.new('L', (int((ys[1] - ys[0]) * ppm), int((xs[1] - xs[0]) * ppm)), 0)
    d = ImageDraw.Draw(img)
    def put(txt, size_mm, x_centre):
        f = ImageFont.truetype(FONT, int(size_mm * ppm))
        bb = d.textbbox((0, 0), txt, font=f)
        tw, th = bb[2] - bb[0], bb[3] - bb[1]
        cx = (TEXT_Y0 - ys[0]) * ppm
        cy = (x_centre - xs[0]) * ppm
        d.text((cx - tw / 2 - bb[0], cy - th / 2 - bb[1]), txt, font=f, fill=255)
    put(TEXT, 8.5, -38.5)
    put(SUBTEXT, 2.6, -31.0)
    # image rows = X (closed end at the top), columns = Y; the text reads along Y
    m = np.array(img) > 127
    inside = ndimage.distance_transform_edt(m) / ppm
    outside = ndimage.distance_transform_edt(~m) / ppm
    sd2 = (outside - inside).astype(np.float32)        # rows: X, cols: Y
    # seen from the front with the closed end up: rows = X (down), columns = Y (right)
    xi = (g.x - xs[0]) * ppm
    yi = (g.y - ys[0]) * ppm
    XI, YI = np.meshgrid(xi, yi, indexing='ij')
    s = ndimage.map_coordinates(sd2, [XI, YI], order=1, mode='constant', cval=10.0)[:, :, None]
    dz = np.abs(g.Z - (z0 + z1) / 2) - (z1 - z0) / 2
    return np.maximum(s, dz).astype(np.float32)

TEXT_Y0 = -4.0                  # text shifted towards -Y (away from the LEDs)

# ------------------------------------------------------------------ the shell
def body(g):
    outer = roundbox(g, L0, L1 + 10, -W, W, 0, H, R_EDGE)
    outer = I(outer, box(g, L0 - 5, L1, -W - 5, W + 5, -5, H + 5))        # open end cut flat
    cavity = box(g, L0 + END_WALL, L1 + 10, -W + WALL, W - WALL, FLOOR, H - ROOF)
    s = D(outer, cavity)
    # chamfers at the open end (front and back), like the SD-1000
    s = D(s, I(box(g, L1 - 2.0, L1 + 5, -W - 5, W + 5, H - 0.6, H + 5),
               (g.Z - (H - 0.6)) - (g.X - (L1 - 2.0)) * 0.3))
    s = D(s, I(box(g, L1 - 2.0, L1 + 5, -W - 5, W + 5, -5, 0.6),
               (0.6 - g.Z) - (g.X - (L1 - 2.0)) * 0.3))
    return s, outer

def ribs(g):
    r = None
    for x in np.arange(-47.0, -9.0, 4.0):
        b = box(g, x, x + 2.0, -W - 0.6, -W + 0.5, 1.5, H - 1.5)
        r = b if r is None else U(r, b)
    return r

def bottom_half():
    g = Grid(-0.5, SPLIT_HI + 2.5)
    s, outer = body(g)
    if RIBS: s = U(s, ribs(g))
    # bottom = everything below SPLIT_LO + the outer band of the wall up to SPLIT_HI
    keep = U(g.Z - SPLIT_LO + 0 * g.X, I(g.Z - SPLIT_HI + 0 * g.X, -(outer + 0.8)))
    keep = np.where(g.X + 0 * g.Y + 0 * g.Z > LIP_X1, g.Z - SPLIT_FRONT + 0 * g.X + 0 * g.Y, keep).astype(np.float32)
    s = I(s, keep)
    # PCB supports: ledges along the sides (they stop at the partition: the space in front of it
    # is for the SC-3000 connector), partition under the PCB, posts
    s = U(s, box(g, pcb_x(20.6), LIP_X1, -W + WALL - 0.2, pcb_y(72.04) + 1.15, FLOOR - 0.2, PCB_BOT))
    s = U(s, box(g, pcb_x(20.6), LIP_X1, pcb_y(144.04) - 1.15, W - WALL + 0.2, FLOOR - 0.2, PCB_BOT))
    s = U(s, box(g, LIP_X0, LIP_X1, -W + WALL - 0.2, W - WALL + 0.2, FLOOR - 0.2, PCB_BOT))
    # partition beside the PCB edges, up to the PCB top
    s = U(s, box(g, LIP_X0, LIP_X1, -W + WALL - 0.2, pcb_y(72.04) - 0.3, PCB_BOT - 0.1, PCB_TOP))
    s = U(s, box(g, LIP_X0, LIP_X1, pcb_y(144.04) + 0.3, W - WALL + 0.2, PCB_BOT - 0.1, PCB_TOP))
    for (px, py) in POSTS:
        s = U(s, cyl_z(g, px, py, POST_OD_BASE / 2, FLOOR - 0.2, PCB_BOT))
        s = U(s, cyl_z(g, px, py, POST_OD_PIN / 2, PCB_BOT - 0.5, PCB_TOP - 0.1))
        s = D(s, cyl_z(g, px, py, SCREW_HOLE / 2, -1, PCB_TOP + 1))
        if COUNTERSUNK:
            rr = np.sqrt((g.X - px) ** 2 + (g.Y - py) ** 2)
            csk = (rr - (CSK_D / 2 - g.Z)) * 0.707                  # 90 deg cone, apex upwards
            s = D(s, np.maximum(csk, -1 - g.Z + 0 * rr).astype(np.float32))
        else:
            s = D(s, cyl_z(g, px, py, SCREW_HEAD / 2, -1, SCREW_HEAD_DEPTH))
    s = D(s, side_openings(g))
    return g, s

def top_half():
    g = Grid(SPLIT_LO - 1.0, H + 0.6)
    s, outer = body(g)
    if RIBS: s = U(s, ribs(g))
    # top = everything above SPLIT_HI + the inner part of the wall down to SPLIT_LO (+ clearance)
    keep = U(SPLIT_HI - g.Z + 0 * g.X, I((SPLIT_LO + GAP) - g.Z + 0 * g.X, outer + 0.8 + GAP))
    keep = np.where(g.X + 0 * g.Y + 0 * g.Z > LIP_X1, (SPLIT_FRONT + GAP) - g.Z + 0 * g.X + 0 * g.Y, keep).astype(np.float32)
    s = I(s, keep)
    # front lip over the PCB just before the edge connector
    s = U(s, box(g, LIP_X0, LIP_X1, -W + WALL - 0.2, W - WALL + 0.2, PCB_TOP + GAP, H - ROOF + 0.2))
    # bosses that press the PCB and take the screws
    for (px, py) in POSTS:
        s = U(s, boss(g, px, py))
    for (px, py) in POSTS:
        if INSERT:
            s = D(s, cyl_z(g, px, py, INSERT_D / 2, PCB_TOP - 1, PCB_TOP + GAP + INSERT_L))
            s = D(s, cyl_z(g, px, py, 1.1, PCB_TOP - 1, H - ROOF - 1.2))     # room for the screw tip
        else:
            s = D(s, cyl_z(g, px, py, PILOT / 2, PCB_TOP - 1, H - ROOF - 1.2))
    # openings
    s = D(s, rounded_slot_x(g, L0 - 3, L0 + END_WALL + 0.5, USB_Y, USB_W, USB_Z, USB_H, 2.2))
    for (lx, ly) in LEDS:
        s = D(s, cyl_z(g, lx, ly, LED_D / 2, H - ROOF - 1, H + 1))
    s = D(s, box(g, OLED_CX - OLED_WX / 2, OLED_CX + OLED_WX / 2, OLED_CY - OLED_WY / 2, OLED_CY + OLED_WY / 2, H - ROOF - 1, H + 1))
    s = D(s, roundbox(g, OLED_CX - OLED_WX / 2 - 1.2, OLED_CX + OLED_WX / 2 + 1.2,
                      OLED_CY - OLED_WY / 2 - 1.2, OLED_CY + OLED_WY / 2 + 1.2, H - 0.6, H + 2, 0.5))
    s = D(s, side_openings(g))
    s = D(s, text_sdf(g, H - TEXT_DEPTH, H + 1))
    return g, s

def boss(g, px, py):
    """Front boss reinforced against the twist of the screw: flared base, four gussets
    and a full-height rib to the nearest side wall, so the load is spread over a large area
    of the front plate instead of the ring of a single layer."""
    z0, z1 = PCB_TOP + GAP, H - ROOF + 0.2
    r0 = POST_OD_TOP / 2
    b = cyl_z(g, px, py, r0, z0, z1)
    # flare (cone) at the front plate
    zf = H - ROOF - BOSS_FILLET
    rr = np.sqrt((g.X - px) ** 2 + (g.Y - py) ** 2)
    rad = r0 + np.clip((g.Z - zf) / BOSS_FILLET, 0, 1) * BOSS_FILLET
    cone = np.maximum((rr - rad) * 0.7, np.maximum(zf - g.Z, g.Z - z1))
    b = U(b, cone.astype(np.float32))
    # gussets along +X / -X and towards the centre: triangles from the boss bottom to the plate
    for dx, dy in ((1, 0), (-1, 0), (0, -np.sign(py))):
        if dx:
            x0, x1 = (px, px + r0 + GUSSET_L) if dx > 0 else (px - r0 - GUSSET_L, px)
            gb = box(g, x0, x1, py - GUSSET_T / 2, py + GUSSET_T / 2, z0, z1)
            dist = np.abs(g.X - px) - r0
        else:
            y0, y1 = (py, py + dy * (r0 + GUSSET_L))
            gb = box(g, px - GUSSET_T / 2, px + GUSSET_T / 2, min(y0, y1), max(y0, y1), z0, z1)
            dist = np.abs(g.Y - py) - r0
        slope = (z1 - z0) / GUSSET_L
        cut = (z0 + np.clip(dist, 0, None) * slope) - g.Z          # below the sloping edge: removed
        b = U(b, np.maximum(gb, cut * 0.6).astype(np.float32))
    # full rib to the side wall (outside the PCB components)
    yw = np.sign(py) * (W - WALL + 0.2)
    b = U(b, box(g, px - GUSSET_T / 2, px + GUSSET_T / 2, min(py, yw), max(py, yw), z0, z1))
    return b

def side_openings(g):
    o = box(g, SD_X0, SD_X0 + SD_W, W - WALL - 1.0, W + 2, SD_Z0, SD_Z1)
    o = U(o, roundbox(g, max(SD_CX - SD_NOTCH_W / 2, SD_X0 + 0.5), SD_CX + SD_NOTCH_W / 2, W - WALL - 2.0, W + 3,
                      SD_Z0, SD_NOTCH_Z, 1.0))
    if SERIAL_SLOT:
        o = U(o, box(g, J3_X0, J3_X1, W - WALL - 1.0, W + 2, J3_Z0, J3_Z1))
    return o

# ------------------------------------------------------------------ mesh output
def mesh(g, s, flip=False):
    s = np.pad(s, 1, constant_values=1.0)
    v, f, _, _ = measure.marching_cubes(s, 0.0, spacing=(RES, RES, RES))
    v = v - RES + np.array([g.x[0], g.y[0], g.z[0]])
    if flip:                                  # rotate 180 deg about X: front face on the bed
        v = np.c_[v[:, 0], -v[:, 1], H - v[:, 2]]
    else:
        f = f
    return v.astype(np.float32), f

def write_stl(path, v, f):
    t = v[f]
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    n /= (np.linalg.norm(n, axis=1, keepdims=True) + 1e-12)
    rec = np.zeros(len(f), dtype=[('n', '<3f4'), ('v', '<9f4'), ('a', '<u2')])
    rec['n'] = n; rec['v'] = t.reshape(-1, 9)
    with open(path, 'wb') as fh:
        fh.write(b'SF-8000 shell'.ljust(80, b' '))
        fh.write(np.uint32(len(f)).tobytes()); fh.write(rec.tobytes())

if __name__ == '__main__':
    if len(sys.argv) > 1: RES = float(sys.argv[1])
    out = HERE
    gb, sb = bottom_half()
    vb, fb = mesh(gb, sb)
    write_stl(os.path.join(out, 'sf8000_bottom.stl'), vb, fb)
    np.save('/tmp/sf8000_bottom_sdf.npy', sb)
    gt, st = top_half()
    vt, ft = mesh(gt, st)
    vt2, ft2 = mesh(gt, st, flip=True)
    write_stl(os.path.join(out, 'sf8000_top.stl'), vt2, ft2)
    print('bottom: %d triangles, top: %d triangles' % (len(fb), len(ft)))
