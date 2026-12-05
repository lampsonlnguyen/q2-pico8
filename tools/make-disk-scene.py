#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the disk-insert scene (assets/slot-pc.q2s) from a rendered clip of a home computer.

    python3 tools/make-disk-scene.py render.gif assets/slot-pc.q2s [--preview dir]

After Pocket Boy's tools/make-slot-scene.py (github.com/lampsonlnguyen/q2-boy), whose scene
format it writes: the clip is a home computer seen from the front on a light backdrop, its
floppy shown on the monitor in the first frame. From that frame:
  plate   the computer, keyboard and cable cut out of the backdrop (the floppy on the screen and
          the makers' marks blanked), its shadow kept as a darkening, scaled to the Q2's 375x320
          view; the player draws the backdrop in the Q2 Pod theme's colours;
  disk    a 3.5" floppy, drawn (front with the rectangle each game's label goes in, and back),
          as large as the render's;
  places  where the disk waits (on the screen), the drive's slot it goes into lying down, the
          monitor's screen (lit with the game once the disk is in) and its power light.

File layout (little-endian), Pocket Boy's Q2S2:
  "Q2S2", u16 width, u16 height, u32 size, zlib(plate RGBA8888),
  u16 cart_w, u16 cart_h, u32 size, zlib(cart RGBA8888),
  u16 label x, y, w, h (in the cart), i16 seated x, y, u16 slot_y, u16 hover_y,
  u16 light x, y, w, h, u32 extras (flags), then by flag:
  1, u16 screen x, y, w, h;  4, u32 size, zlib(the cart's back, cart_w x cart_h RGBA8888);
  8, u16 bay x0, y0, x1, y1 (the slot it goes into lying down);  16, u32 light colour (RGB).
"""
import argparse
import os
import struct
import zlib

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

VIEW_W, VIEW_H = 375, 320

# In the first frame's pixels.
PC = dict(
    frame=0,
    blank=[(272, 80, 366, 181),         # the floppy shown on the screen
           (242, 194, 272, 203),        # the monitor's badge
           (229, 244, 260, 253),        # the drive's badge
           (226, 269, 268, 276)],       # the keyboard's lettering
    disk=(277, 84, 361, 176),           # the floppy on the screen: where it waits, and its size
    screen=(261, 66, 379, 184),         # the square of the screen a game's picture lights
    bay=(274, 248, 366, 252),           # the drive's slot
    light=(388, 195, 401, 203),         # the monitor's power light
    light_rgb=0x7cff4a,                 # green
    backdrop=222,
    scale=0.85, foot=314,
)


def fill_rows(img, mask):
    out = img.copy()
    for y in range(img.shape[0]):
        xs = np.where(mask[y])[0]
        good = np.where(~mask[y])[0]
        if len(xs) and len(good) >= 2:
            for c in range(3):
                out[y, xs, c] = np.interp(xs, good, img[y, good, c])
    return out


def draw_floppy(w, h, back=False):
    """A 3.5" floppy, drawn 4x and scaled down: a near-black shell with a bevelled corner, the
    label across its upper part (front) or the metal hub (back), the sliding metal shutter at the
    foot, and the write-protect window. Returns RGBA (float) and, for the front, the label box."""
    k = 4
    W, H = w * k, h * k
    im = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    shell, edge, lit = (38, 39, 44), (18, 18, 22), (58, 59, 66)
    bevel = int(W * 0.07)
    corner = [(0, 0), (W - 1 - bevel, 0), (W - 1, bevel), (W - 1, H - 1), (0, H - 1)]
    if back:   # turned round, the bevel is on the other side
        corner = [(bevel, 0), (W - 1, 0), (W - 1, H - 1), (0, H - 1), (0, bevel)]
    d.polygon(corner, fill=edge)
    inset = [(x + (k if x < W / 2 else -k), y + (k if y < H / 2 else -k)) for x, y in corner]
    d.polygon(inset, fill=shell)
    d.line([(2 * k, 2 * k), (W - bevel - 2 * k, 2 * k)] if not back else
           [(bevel + 2 * k, 2 * k), (W - 2 * k, 2 * k)], fill=lit, width=k)
    # the shutter: brushed metal, its window, the recess it slides in
    sx0, sx1, sy0 = int(W * 0.26), int(W * 0.74), int(H * 0.66)
    d.rectangle([int(W * 0.2), sy0 - k, int(W * 0.8), H - 1 - k], fill=(28, 28, 32))
    for y in range(sy0, H - 2 * k):
        t = (y - sy0) / max(1, H - 2 * k - sy0)
        g = int(196 - 40 * t)
        d.line([(sx0, y), (sx1, y)], fill=(g, g, g + 6))
    wx0, wx1 = int(W * 0.40), int(W * 0.52)
    d.rectangle([wx0, sy0 + 3 * k, wx1, H - 4 * k], fill=(24, 24, 28))
    d.rectangle([sx0, sy0, sx1, sy0 + k], fill=(220, 220, 226))
    # the write-protect window by a lower corner
    px = int(W * 0.08) if not back else int(W * 0.86)
    d.rectangle([px, int(H * 0.86), px + int(W * 0.06), int(H * 0.92)], fill=(12, 12, 14))
    label = None
    if back:   # the hub
        cx, cy, r = W // 2, int(H * 0.42), int(W * 0.14)
        d.ellipse([cx - r - k, cy - r - k, cx + r + k, cy + r + k], fill=(24, 24, 28))
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(170, 170, 176))
        d.ellipse([cx - r // 3, cy - r // 3, cx + r // 3, cy + r // 3], fill=(60, 60, 66))
        d.rectangle([cx + r // 3, cy - r // 2, cx + r // 3 + r // 3, cy - r // 6], fill=(60, 60, 66))
    else:      # the label's place, a little sunk
        lx0, lx1, ly0, ly1 = int(W * 0.12), int(W * 0.88), int(H * 0.05), int(H * 0.58)
        d.rectangle([lx0 - k, ly0 - k, lx1 + k, ly1 + k], fill=edge)
        d.rectangle([lx0, ly0, lx1, ly1], fill=(230, 230, 234))
        label = (round(lx0 / k), round(ly0 / k), round((lx1 - lx0) / k), round((ly1 - ly0) / k))
    small = im.resize((w, h), Image.LANCZOS)
    return np.asarray(small).astype(np.float32), label


def scaled(rgba, size):
    cover = rgba[..., 3] / 255
    pre = [np.asarray(Image.fromarray((rgba[..., i] * cover).astype(np.float32), 'F').resize(size, Image.LANCZOS))
           for i in range(3)]
    al = np.clip(np.asarray(Image.fromarray(rgba[..., 3].astype(np.float32), 'F').resize(size, Image.LANCZOS)), 0, 255)
    rgb = np.stack(pre, -1) / np.maximum(al[..., None] / 255, 1e-3)
    return np.dstack([np.clip(rgb, 0, 255), al])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('input')
    ap.add_argument('output')
    ap.add_argument('--preview')
    a = ap.parse_args()
    cfg = PC
    im = Image.open(a.input)
    im.seek(cfg['frame'])
    src = np.asarray(im.convert('RGB')).astype(np.float32)
    H, W, _ = src.shape
    for x0, y0, x1, y1 in cfg['blank']:
        box = src[y0:y1, x0:x1]
        m = np.zeros(box.shape[:2], bool)
        m[1:-1, 2:-2] = True
        src[y0:y1, x0:x1] = fill_rows(box, m)

    # The backdrop: backdrop-bright and reachable from the frame's edges; everything else of any
    # size (computer, keyboard, cable) is the plate.
    lum = src.mean(2)
    lab_b, _ = ndimage.label(lum >= cfg['backdrop'])
    edge = np.unique(np.concatenate([lab_b[0], lab_b[-1], lab_b[:, 0], lab_b[:, -1]]))
    backdrop = np.isin(lab_b, edge[edge > 0])
    solid = ndimage.binary_fill_holes(~backdrop)
    lab, n = ndimage.label(solid)
    sizes = ndimage.sum(solid, lab, range(1, n + 1))
    keep = [i + 1 for i, s in enumerate(sizes) if s >= 150]
    pc = np.isin(lab, keep)
    # pieces touching the frame's edge are the backdrop's dim corners
    for i in keep:
        ys, xs = np.where(lab == i)
        if xs.min() == 0 or xs.max() == W - 1 or ys.min() == 0 or ys.max() == H - 1:
            pc &= lab != i
    w = ndimage.gaussian_filter(backdrop.astype(np.float32), 12)
    bg = ndimage.gaussian_filter(np.where(backdrop, lum, 0), 12) / np.maximum(w, 1e-3)
    inner = ndimage.binary_erosion(pc, iterations=1)
    shadow = np.clip((bg - lum) / np.maximum(bg, 1), 0, 1) * 1.4
    shadow = ndimage.gaussian_filter(np.where(pc, 0, shadow), 2)
    shadow[shadow < 0.04] = 0
    shadow = np.minimum(shadow, 0.7)
    plate = np.zeros((H, W, 4), np.float32)
    plate[inner, :3] = src[inner]
    plate[inner, 3] = 255
    plate[~inner, 3] = shadow[~inner] * 255

    s = cfg['scale']
    ox = VIEW_W / 2 - (W / 2) * s
    oy = cfg['foot'] - pc.nonzero()[0].max() * s
    def vx(x): return round(x * s + ox)
    def vy(y): return round(y * s + oy)
    big = scaled(plate, (round(W * s), round(H * s)))
    plate_out = np.zeros((VIEW_H, VIEW_W, 4), np.float32)
    px, py = round(ox), round(oy)
    for y in range(VIEW_H):
        sy = y - py
        if 0 <= sy < big.shape[0]:
            x_lo, x_hi = max(0, px), min(VIEW_W, px + big.shape[1])
            plate_out[y, x_lo:x_hi] = big[sy, x_lo - px:x_hi - px]

    dx0, dy0, dx1, dy1 = cfg['disk']
    cw, ch = round((dx1 - dx0) * s), round((dy1 - dy0) * s)
    front, label = draw_floppy(cw, ch)
    back, _ = draw_floppy(cw, ch, back=True)
    bx0, by0, bx1, by1 = cfg['bay']
    # It waits on the screen, and goes in centred on the slot.
    seat_x = round((vx(bx0) + vx(bx1)) / 2 - cw / 2)
    hover = vy(dy0)
    slot = vy(by0)
    lx0, ly0, lx1, ly1 = cfg['light']
    light = (vx(lx0), vy(ly0), round((lx1 - lx0) * s), round((ly1 - ly0) * s))
    sx0, sy0, sx1, sy1 = cfg['screen']
    screen = (vx(sx0), vy(sy0), round((sx1 - sx0) * s), round((sy1 - sy0) * s))

    with open(a.output, 'wb') as f:
        f.write(b'Q2S2' + struct.pack('<HH', VIEW_W, VIEW_H))
        z = zlib.compress(np.rint(plate_out).astype(np.uint8).tobytes(), 9)
        f.write(struct.pack('<I', len(z)) + z)
        f.write(struct.pack('<HH', cw, ch))
        z = zlib.compress(np.rint(front).astype(np.uint8).tobytes(), 9)
        f.write(struct.pack('<I', len(z)) + z)
        f.write(struct.pack('<HHHH', *label))
        f.write(struct.pack('<hhHH', seat_x, slot, slot, hover))
        f.write(struct.pack('<HHHH', *light))
        f.write(struct.pack('<I', 1 | 4 | 8 | 16))
        f.write(struct.pack('<HHHH', *screen))
        z = zlib.compress(np.rint(back).astype(np.uint8).tobytes(), 9)
        f.write(struct.pack('<I', len(z)) + z)
        f.write(struct.pack('<HHHH', vx(bx0), vy(by0), vx(bx1), vy(by1)))
        f.write(struct.pack('<I', cfg['light_rgb']))
    print(f'{a.output}: {os.path.getsize(a.output)} bytes; disk {cw}x{ch}, label {label}, seat_x {seat_x}, '
          f'slot {slot}, hover {hover}, light {light}, screen {screen}, '
          f'bay {(vx(bx0), vy(by0), vx(bx1), vy(by1))}')
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for name, arr in (('plate', plate_out), ('front', front), ('back', back)):
            Image.fromarray(np.rint(arr).astype(np.uint8), 'RGBA').save(os.path.join(a.preview, name + '.png'))


if __name__ == '__main__':
    main()
