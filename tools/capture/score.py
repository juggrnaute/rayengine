"""RayEngine - score a captured sequence's pictures against its targets (docs/capture.md).

    python score.py <capture folder> [--targets <folder>] [--csv scores.csv]

Each inputs_NNNNN.raycap holds "output", the picture the denoiser (DLSS-RR, NRD, ...) made that
frame; each target_NNNNN.raycap holds "target", the same moment added up over many frames. Two
captures of the same camera path share targets: make them once, and point --targets at that folder.

Per frame, on the RGB light (before exposure and tone mapping):
  error      relative mean squared error: mean of (out - target)^2 / (target^2 + 0.01). Lower is better.
  flicker    how much the picture changes from the last frame where the target doesn't: mean of
             |(out - out_prev) - (target - target_prev)| over the target's mean. The motion part of
             the error (swimming, shimmer, boiling); lower is better. Not for the first frame.
  brightness the picture's mean over the target's: 1 is right.
Prints the averages; --csv writes every frame's numbers.
"""

import argparse
import glob
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import raycap  # noqa: E402


def rgb(image):
    return np.nan_to_num(image[..., :3].astype(np.float64), nan=0.0, posinf=0.0, neginf=0.0)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("capture", help="the folder with inputs_*.raycap")
    parser.add_argument("--targets", help="the folder with target_*.raycap (default: the capture's)")
    parser.add_argument("--csv", help="write every frame's numbers here")
    args = parser.parse_args()
    targets = args.targets or args.capture

    rows = []
    missing = []
    previous = None
    for path in sorted(glob.glob(os.path.join(args.capture, "inputs_*.raycap"))):
        frame = raycap.read(path, images={"output"})
        number = frame.header["frame"]
        target_path = os.path.join(targets, f"target_{number:05d}.raycap")
        if not os.path.exists(target_path):
            missing.append(number)
            previous = None
            continue
        out = rgb(frame.image("output"))
        target = rgb(raycap.read(target_path).image("target"))
        if out.shape != target.shape:
            print(f"frame {number}: picture {out.shape[:2]}, target {target.shape[:2]}: give both runs the same size; skipped")
            previous = None
            continue
        error = float(np.mean((out - target) ** 2 / (target ** 2 + 0.01)))
        brightness = float(out.mean() / max(target.mean(), 1e-9))
        flicker = None
        if previous is not None and previous[0] == number - 1:
            change = (out - previous[1]) - (target - previous[2])
            flicker = float(np.mean(np.abs(change)) / max(target.mean(), 1e-9))
        rows.append((number, error, flicker, brightness))
        previous = (number, out, target)

    if missing:
        print(f"{len(missing)} frames have no target in {targets} (frames {missing[0]} to {missing[-1]}): skipped")
    if not rows:
        print("Nothing to score: no frames with targets.")
        return 1
    errors = [r[1] for r in rows]
    flickers = [r[2] for r in rows if r[2] is not None]
    brightness = [r[3] for r in rows]
    print(f"{len(rows)} frames scored")
    print(f"  error      {np.mean(errors):.5f}  (worst frame {max(errors):.5f})")
    if flickers:
        print(f"  flicker    {np.mean(flickers):.5f}  (worst frame {max(flickers):.5f})")
    print(f"  brightness {np.mean(brightness):.4f}")
    if args.csv:
        with open(args.csv, "w") as f:
            f.write("frame,error,flicker,brightness\n")
            for number, e, fl, b in rows:
                f.write(f"{number},{e:.6f},{'' if fl is None else f'{fl:.6f}'},{b:.5f}\n")
        print(f"Every frame's numbers: {args.csv}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
