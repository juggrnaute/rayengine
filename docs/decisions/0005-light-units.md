# 0005: Light units: relative, with fixed exposure

Status: **accepted** (2026-10-14)

## Context

Lights and the sky (`docs/plans/lights-and-sky.md`) bring a sun, lamps and an environment that
must agree on brightness. HDRP and Unreal offer physical units: the sun about 100,000 lux, a lamp
some hundreds of lumens, and an exposure (often automatic) to bring the image into range. That is
how light really behaves, so a torch at noon really does almost nothing: in HDRP, local lights
wash out next to the sun. the author's HDRP workaround was auto exposure off, exposure fixed low and the
sun's intensity turned far down: relative units by hand. Today the engine's brightness is relative
already (the fog test's light panel is 25, its torches 60).

Hard to reverse: every scene, material and light file stores intensities in these units.

## Decision

Relative units, with exposure fixed (0 by default; auto exposure later, optional):
- A light's Intensity is a plain number on the same scale as emissive materials. The sun's is
  what a surface facing it receives; its default makes a sunlit white wall bright without blowing
  out, so torches still show beside it. The artist chooses the ratios.
- What should agree physically does: the procedural sky is computed by a physical atmosphere and
  scaled by the sun's intensity; an HDRI's sky and sun keep their own ratio, with an Intensity
  (and normalising on import) to bring it into range.

## Consequences

- No exposure tuning for every scene; torches, lamps and the sun can share a frame by choice.
- HDRIs and the procedural sky need one Intensity each rather than matching by hand, the
  procedural sky not even that (it follows the sun).
- **Physical values later** stay possible (the author wants them): one scale factor (lux for the sun,
  lumens for lamps, nits for emission) and an exposure in EV, as a mode; the relationships that
  matter are physical already. Scenes made in relative units would keep working under a default
  scale.
