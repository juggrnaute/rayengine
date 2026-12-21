# Decision 0023: the Mac by a Metal backend for NVRHI, ported from NRI's

Status: **accepted** by the author, 2026-12-20 ("put it on the record that the metal backend ported from NRI, inside NVRHI
(your idea 2, with 3 as a fallback) is the plan for mac"). A plan: nothing is built, and no Mac has run any of it.

## Context

The engine draws through NVRHI, which has DirectX and Vulkan backends and none for Metal. Vulkan on a Mac goes through
MoltenVK or KosmicKrisp, and neither has ray tracing (2026-12-20), which a path-tracing-first engine can't do without.
NRI, NVIDIA's lower-level interface (MIT), gained a native Metal 4 backend in October 2026 with ray tracing pipelines,
any-hit shaders, ray queries and acceleration structures, through Apple's Metal Shader Converter (read from its source,
not run). `docs/plans/mac.md` has the account and the numbers.

## Decision

1. **macOS support is a Metal backend for NVRHI, ported from NRI's Metal backend** (rewritten into NVRHI's shape, NRI's
   copyright notice kept on what is taken). Windows and Linux are untouched by it.
2. **The fallback is an NVRHI backend on top of NRI, for the Mac only**, if the port proves slower than hoped.
3. **Replacing NVRHI with NRI is rejected**: about 3,100 call sites and Donut, at the risk of two working platforms.
4. **On the Mac the denoiser is MetalFX alone**, as a denoiser plugin. RayDenoiser isn't ported there for now.
5. **No backend work starts before** Apple's shader converter has been run on Windows over the engine's DirectX
   shaders, and there is a Mac an agent can build and run on.

## Consequences

- A backend of about 10,000 lines that is ours to maintain, on a platform nobody on the project owns a machine for.
- Macs before the M3 are out (ray tracing in NRI's backend needs Apple's "Apple9" GPU family), and macOS 26 is the floor.
- No opacity micromaps or shader execution reordering there; the Vulkan path already runs without them.
- If KosmicKrisp gains ray tracing first, this decision is worth revisiting: the Linux path would carry most of it.
