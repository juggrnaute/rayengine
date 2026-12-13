# Capturing frames for measuring denoisers and training one

The engine can save a camera path's frames as a denoiser receives them, and then make each
frame's **target**: the same moment held still and added up over many frames, the picture the
real-time renderer converges to. Scoring a denoiser's picture against the targets measures it
with numbers: DLSS-RR's, RayDenoiser's, or another denoiser trained on these files
(the first step of training RayDenoiser). The targets are the real-time renderer's own, not the
reference path tracer's: the two differ on purpose (the real-time renderer clamps, its fog lights
nothing), and a denoiser should learn the real-time renderer's picture.

## Two runs

Both run without the editor, on the same camera path, at the same size.

**1. The sequence** (`--capture <folder>`): the camera along a path, the clock running, the
denoiser on, as a game runs. From frame `--capture-skip` on (32 by default, so the renderer's
history has settled), each frame is saved as `inputs_00000.raycap`, `inputs_00001.raycap` and on:

```
RayEngine.exe --project D:\Games\MyGame --open Scenes/Beach.scene --headless-window ^
  --width 1920 --height 1080 --resolution performance ^
  --camera 0,2,0,0,2,10 --camera-to 20,3,5,25,2,15 --move-frames 200 ^
  --frames 232 --capture D:\Captures\beach
```

`--headless-window` lets a denoiser plugin run (DLSS-RR's needs a window); `--no-denoiser-plugin` captures without one. The camera moves from `--camera` to `--camera-to` (each six numbers: where
it is, then a point it looks at) over `--move-frames` frames and back; `--frames` is how many in
all, the first `--capture-skip` not saved.

**2. The targets** (`--capture-targets <folder>`): for every inputs file without one, the camera and
the clock put back at that frame's moment and held, 32 frames to settle, then `--capture-accumulate`
frames (1,000 by default) added up into `target_00000.raycap` and on. Always at native resolution
with no denoiser, the camera's jitter on so edges are smooth, whatever else is asked:

```
RayEngine.exe --project D:\Games\MyGame --open Scenes/Beach.scene ^
  --width 1920 --height 1080 --capture-targets D:\Captures\beach
```

Give it the same `--width` and `--height` as the first run. Each target logs how long it took and
how long is left. A run stopped half way picks up where it left off (targets already made are
skipped). Two captures of the same path (DLSS-RR's and RayDenoiser's, say) share their targets: make them
once.

## Scoring

```
python tools\capture\score.py D:\Captures\beach
python tools\capture\score.py D:\Captures\beach-other --targets D:\Captures\beach --csv other.csv
```

Needs Python 3 with NumPy and zstandard (`pip install numpy zstandard`). Per frame, on the light
before exposure and tone mapping:

- **error**: the relative mean squared error against the target (each pixel's squared difference
  over the target's brightness squared plus 0.01). Lower is better.
- **flicker**: how much the picture changes from the last frame where the target doesn't, over
  the target's mean: the moving part of the error (swimming, shimmer, boiling). Lower is better.
- **brightness**: the picture's mean over the target's; 1 is right.

It prints the averages and the worst frame; `--csv` writes every frame's numbers.

**How many frames a target needs** (measured 2026-11-27, the author's benchmark view, DLSS-RR at
Performance, the same five frames): against 200-frame targets, error 0.037, flicker 0.022; against
1,000-frame targets, 0.040 and 0.019, brightness the same. A target's own grain makes the error look
smaller (it inflates the target's brightness squared, which the error divides by) and the flicker
larger (its grain changes from frame to frame). So: 200 frames for training data and for comparing
denoisers with each other (each is distorted alike); 1,000 for a small evaluation set whose numbers
are reported, never trained on. A 1,000-frame target took 61 s on the laptop's RTX 5050.

## The files

One file per frame, `.raycap`: a short JSON header (the frame's number, the clock, the camera's place
and direction, its jitter, the sizes, the scene) and its images, each compressed on its own with
zstd (`--capture-level 0`: stored as they are; 1 to 19: zstd's level, 3 by default). Read them from
Python with `tools/capture/raycap.py`:

```python
import raycap
frame = raycap.read(r"D:\Captures\beach\inputs_00000.raycap")
frame.names()
light = frame.image("noisy_diffuse")     # float32, height x width x 4
```

An inputs file's images (at the size rendered, except `output`):

| Name | What it holds |
|---|---|
| `noisy_diffuse`, `noisy_specular` | the noisy light, each divided by the surface's reflectance; w: how far its first bounce went |
| `camera_light` | light that isn't noisy, added after denoising: emission, the sky, what mirrors and water show |
| `view_z` | distance along the view, metres |
| `motion` | how far each pixel moved since the last frame, pixels |
| `output` | the picture shown, at the output size: what the score compares |
| `dlss_*` | with DLSS-RR: what it was handed that the rows above don't hold (colour, both albedos, specular hit distance, the fog layer) |

A target file holds one image, `target`: half floats, RGB, at the output size.

**Size and time** (first measured on the laptop's RTX 5050, 2026-11-27, 1080p output at
Performance): an inputs file about 15 MB and a target 18 MB before both were slimmed (targets now
half floats, DLSS-RR's duplicates of our images left out: expected about 15 to 18 MB a frame
together, to measure again). So a first data set of 10,000 frames is around 170 GB: a dedicated
drive, not the system disk. A target took about 10 seconds for 200 frames on the 5050 (about
50 s for 1,000); the fewest frames that score the same as 1,000 is the setting to find.

## Limits

- **Things with a memory of their own aren't put back**: water's wakes, particles and the ocean's
  spray follow their own state, not the clock, so a target may not match its frame where they are.
  Capture scenes without them, or score with that in mind.
- The camera path is the straight line there and back for now; recorded paths flown in the editor
  are next.
- The renderer's own history (the fog's grid) settles over the 32 frames before each target; a
  scene that takes longer to settle needs a longer wait (a constant in `src/capture/Capture.cpp`).
