# Decision 0014: one component per environment feature; its shaders choose simple or realistic

Status: **accepted** by the author, 2026-10-21 (proposed by Claude the same day: "Correct. Agreed on all
points").

## Context

2026-10-21, wanting the sky, clouds and water to look "ultra realistic ... really blow stock
HDRP and unreal assets out of the water, especially the water with realistic waves crashing against
the shore", and asking whether realistic water should replace the current one or be a new shader:
"If possible I'd like to keep everything user facing easy to understand eventually. ... There's only
one Sky component, one Clouds, one Water. But within those you can choose between simple or complex
shaders ... And users can of course author their own shaders for each." Decision 0006 already has
the Sky and Water hold a Shader and its settings; Clouds (K4a) followed it. The realistic versions
need engine systems a shader can't be: a volume renderer for clouds, a wave simulation, shore
fields, living foam and in-water scattering for water.

## Decision

1. **One component per environment feature**: Sky, Clouds, Water (and later ones the same way).
   No second component for a fancier version.
2. **Its Shader dropdown chooses simple or realistic** (and the project's own shaders). The
   library's, named noun first so each family sorts together (2026-10-21):
   - **Sky Atmosphere**, **Sky Gradient** (as now);
   - **Cloud Layer** (K4a), **Cloud Volumetric** (K4b);
   - Amended 2026-10-23 ("the current "Cloud Layer" shader should be renamed to "Clouds Simple"
     and volumetric clouds will just become "Clouds". could you make sure the shader files are renamed
     accordingly too"): **Clouds Simple** (the noise layer, `library/CloudsSimple.surface.hlsl`, same
     GUID, so projects keep it) and **Clouds** (the volumetric clouds, K4b), as Water Simple and Water.
   - **Water Simple** (today's Water, renamed when Water Realistic arrives; same GUID, so nothing
     breaks), **Water Realistic** (the simulated water: `docs/plans/water.md`, "Realism").
   - Amended 2026-10-21 (the author, once it worked: "Rename Water Realistic to just Water"): the
     simulated water is **Water**, the one a new Water component starts on; the hand-set one is
     **Water Simple** (a Water saved without a shader stays on it). Kept, for now, for what the
     simulated water can't do yet: several waters with waves of their own (it simulates one sea a
     scene), waves set by hand, and cost (2026-10-21: "we should leave in water simple ... it
     costs 1ms less").
3. **Engine features are opted into by flags on the [Shader] line**, as `atmosphere` already is
   (Sky Atmosphere gets the engine's air): `volumetric` (the Clouds component renders a volume,
   the shader its density), and a flag for the simulated water (the engine runs the wave
   simulation and shore systems and hands the shader their results; named with the water research).
   A project's own shaders use the same flags.
4. **A setting that doesn't apply isn't shown**: component settings only some shaders use (a
   simulated water's wind fetch) appear only with such a shader (the Inspector's shown-when), so
   no visible slider silently does nothing.
5. **Switching keeps every setting**, for switching back (as decision 0006).
6. **Shaders shape and colour; the engine renders.** A project can write its own cloud density or
   water surface look, not its own volume renderer or wave solver; the guides say so plainly.

## Consequences

Users meet three components with plain dropdowns; the realistic options cost what they cost only
when chosen (each documents its cost). Engine systems are shared: Water Simple can pick up pieces
of the realistic water (living foam) where they help. Names are only labels (shaders are stored by
GUID), so any can be renamed later without breaking a scene.
