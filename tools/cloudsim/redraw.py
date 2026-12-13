# RayEngine - tries out how the cloud panorama is redrawn after the sun or the clouds change
# (sky/CloudPanorama.hlsl, SkyPass::UpdateCloudPanorama), on pictures from `./cloudsim ... dump=file`:
# each picture's pixels stand in for the panorama's texels. Not part of the build.
#   python3 tools/cloudsim/redraw.py out_prefix old.bin new1.bin [new2.bin ...] [after=N]
# The panorama starts as old.bin; each later file is one frame's clouds (a sun dragged: one per
# frame); after=N frames more of the last. Writes out_prefix_<way>_<frame>.png for each way of
# redrawing: "now" (one texel in 8 x 8 a frame), "quick" (1 in 4 x 4 while things change), "fill"
# (8 x 8, the texels not yet redrawn take the new light from the nearest redrawn ones, keeping their
# own shape; edit=1: the shape filled in too, for an edit), "both" (4 x 4 and fill), "truth" (all of it each frame), and how far each is from the truth.
# Copyright (c) 2026 RayEngine contributors.

import sys
import numpy as np
from PIL import Image


def load(path):
    with open(path, 'rb') as f:
        w, h = np.frombuffer(f.read(8), np.int32)
        exposure = np.frombuffer(f.read(4), np.float32)[0]
        data = np.frombuffer(f.read(), np.float32).reshape(h, w, 7)
    return data[..., 0:3].copy(), data[..., 3].copy(), data[..., 4:7].copy(), float(exposure)


def cell(order, step):
    # As ReferenceStepCell (pathtrace/ReferenceSteps.h).
    bits = step.bit_length() - 1
    x = y = 0
    for i in range(bits):
        d = (order >> (2 * (bits - 1 - i))) & 3
        by = d & 1
        bx = ((d >> 1) & 1) ^ by
        x |= bx << i
        y |= by << i
    return x, y


def to_png(light, clear, behind, exposure, path):
    v = (behind * clear[..., None] + light) * exposure
    v = (v * (2.51 * v + 0.03)) / (v * (2.43 * v + 0.59) + 0.14)
    v = np.clip(v, 0, 1) ** (1 / 2.2)
    Image.fromarray((v * 255 + 0.5).astype(np.uint8)).save(path)
    return v


def fill(light, clear, fresh, shape_too=False):
    # Every texel not redrawn since the change: its own shape (how much sky shows) kept, its light the
    # light per unit of cloud of the nearest redrawn texels (inverse square distance, the 4 nearest;
    # fresh: which of each 8 x 8 block's cells are redrawn, the same in every block).
    h, w = clear.shape
    out = light.copy()
    outClear = clear.copy()
    cells = [(fx, fy) for fy in range(8) for fx in range(8) if fresh[fy, fx]]
    for cy in range(8):
        for cx in range(8):
            if fresh[cy, cx]:
                continue
            near = []
            for fx, fy in cells:
                for oy in (-8, 0, 8):
                    for ox in (-8, 0, 8):
                        dx, dy = fx + ox - cx, fy + oy - cy
                        near.append((dx * dx + dy * dy, dx, dy))
            near.sort()
            near = near[:4]
            ys = np.arange(cy, h, 8)
            xs = np.arange(cx, w, 8)
            num = 0.0
            den = 0.0
            for d2, dx, dy in near:
                yy = np.clip(ys + dy, 0, h - 1)
                xx = np.clip(xs + dx, 0, w - 1)
                wgt = 1.0 / d2
                num = num + wgt * light[np.ix_(yy, xx)]
                den = den + wgt * (1.0 - clear[np.ix_(yy, xx)])
            if shape_too:
                # (The clouds themselves changed, an edit: their shape from the redrawn ones too.)
                total = sum(1.0 / d2 for d2, _, _ in near)
                outClear[np.ix_(ys, xs)] = 1.0 - den / total
                out[np.ix_(ys, xs)] = num / total
                continue
            own = 1.0 - clear[np.ix_(ys, xs)]
            ok = den > 1e-3
            new = np.where(ok[..., None], num / np.maximum(den, 1e-3)[..., None] * own[..., None], light[np.ix_(ys, xs)])
            out[np.ix_(ys, xs)] = new
    return out, outClear


def main():
    args = [a for a in sys.argv[1:] if '=' not in a]
    after = int(next((a.split('=')[1] for a in sys.argv[1:] if a.startswith('after=')), 0))
    shots = [int(s) for s in next((a.split('=')[1] for a in sys.argv[1:] if a.startswith('shots=')), '').split(',') if s]
    prefix, old, frames = args[0], load(args[1]), [load(p) for p in args[2:]]
    frames += [frames[-1]] * after
    shape_too = any(a == 'edit=1' for a in sys.argv[1:])   # (edit=1: the clouds changed, not the sun)
    ways = {'now': (8, False), 'quick': (4, False), 'fill': (8, True), 'both': (4, True)}
    state = {k: (old[0].copy(), old[1].copy()) for k in ways}
    turn = {k: 0 for k in ways}
    fresh = {k: np.zeros((8, 8), bool) for k in ways}
    last = None
    for f, (light, clear, behind, exposure) in enumerate(frames):
        changed = last is None or last is not frames[f]   # (another picture: the sun moved, start over)
        last = frames[f]
        for k, (step, filling) in ways.items():
            L, C = state[k]
            if changed:
                fresh[k][:] = False
            if fresh[k].all():
                continue   # (a whole round done: as the engine, it's the truth now but for the march's noise)
            cx, cy = cell(turn[k] % (step * step), step)
            turn[k] += 1
            for oy in range(0, 8, step):
                for ox in range(0, 8, step):
                    fresh[k][cy + oy, cx + ox] = True
            L[cy::step, cx::step] = light[cy::step, cx::step]
            C[cy::step, cx::step] = clear[cy::step, cx::step]
            if filling and not fresh[k].all():
                L[:], C[:] = fill(L, C, fresh[k], shape_too)
        if f + 1 in shots or f == len(frames) - 1:
            truth = to_png(light, clear, behind, exposure, f'{prefix}_truth_{f + 1:03}.png')
            for k in ways:
                v = to_png(state[k][0], state[k][1], behind, exposure, f'{prefix}_{k}_{f + 1:03}.png')
                print(f'frame {f + 1:3} {k:6} mean error {np.abs(v - truth).mean() * 255:5.2f}/255, p99 {np.percentile(np.abs(v - truth), 99) * 255:5.1f}/255')


main()
