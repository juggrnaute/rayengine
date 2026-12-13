# Decision 0011: the D3D12 Agility SDK and Shader Model 6.9

Status: **accepted** by the author, 2026-10-19 ("there's no reason to keep around an old runtime
really, is there?"; proposed by Claude the same day with the first opacity micromap PR,
performance P4, branch `dxr12-runtime`).

## Context

the author's forest (terrain T6b, 2026-10-19) costs about 6.7 ms over the bare terrain, and his
measurement with View > Test > Bounce Rays See Cutouts as Solid put cutout alpha at 30 to 45% of
the bounce light's extra time. Opacity micromaps tell the GPU ahead of time which parts of each
leaf triangle are solid or empty, so a ray only runs the material's opacity test at the edges.
2026-10-19: "go ahead with micromaps".

In DirectX 12 micromaps are DXR 1.2. Windows' built-in D3D12 runtime doesn't have it yet; it comes
with the **D3D12 Agility SDK** (Microsoft's redistributable runtime, version 1.619 and later), and
ray queries need **Shader Model 6.9** to use it (`RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS`). That is
hard to undo once projects' surface shaders are compiled for it, and it raises what the engine
needs from a user's driver.

## Decision

- The Windows build downloads the Agility SDK 1.619.6 from NuGet when the build is set up
  (Donut's `FetchAgilitySDK.cmake`, into the build folder; nothing under `external/` changes) and
  copies its two DLLs to `bin/D3D12/`; `main.cpp` tells D3D12 to load them from there.
- Every shader, the engine's and a project's surface shaders, is compiled for Shader Model 6.9,
  and every ray query and the ray tracing pipeline allow micromaps. Without micromaps in a
  structure the flag changes nothing.
- The shader compiler is DXC 1.9.2602 or later (`cmake/FetchDxc.cmake`): 1.8 compiles Shader
  Model 6.9 only as a preview, which the released runtime refuses (the author's first run, 2026-10-19:
  "Failed to create a compute pipeline state object").
- A change of compiler version or shader model compiles every shader again, the engine's (when
  the build is set up) and a project's (`Cache/Shaders/`), by a `toolchain.txt` note beside them
  (2026-10-19: "automatic sounds good"; otherwise switching between a branch on the old
  compiler and one on the new loads the wrong shaders). Costs nothing while the compiler stays.
- The engine checks for Shader Model 6.9 when it starts (`src/render/DeviceCheck`) and stops with a
  plain message asking for a driver update (NVIDIA: 2026 drivers). Micromaps themselves are used
  only where the GPU reports them (logged at start); elsewhere cutouts trace as before.
- Vulkan (the Linux compile check) is unchanged in behaviour: SPIR-V has no shader models.

## Consequences

- A user needs a 2026 GPU driver. Older drivers can't run the engine at all (not only without
  micromaps), because the shaders are 6.9. Every RTX GPU has such a driver.
- The first build after this needs the internet once (NuGet).
- DXC 1.8 and 1.9 have a bug that crashed the ReSTIR PT shaders from Shader Model 6.6 up; a one-line
  workaround is in `shaders/lighting/PathTracer.hlsli` (commented). A similar crash could come back
  with other edits there; compiling with the shader check catches it.

## Alternatives considered

- **Two sets of shaders, 6.5 without micromaps and 6.9 with:** keeps old drivers working, but
  doubles shader compiles (the engine's and every project's surface shaders) for a driver users
  can update for free.
- **Vulkan's micromaps (VK_EXT_opacity_micromap):** the engine runs D3D12 on Windows (DLSS Ray
  Reconstruction, the stats); switching APIs is far bigger than this.
- **No micromaps:** keep paying for cutout alpha on every ray; tree LODs and fewer trees are the
  other levers, and they don't overlap with this one.
