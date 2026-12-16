# Release Notes

What changed in each version of RayEngine, newest first.

**Reading a version number.** `0.1.1234` is *major.minor.build*. The first two are set by hand when a
batch of work deserves a new number. The third counts every change ever merged into the engine, so
it only goes up, and two copies with the same number are the same engine. (A copy built from a
shallow copy of the repository can't count them, and says so in place of a number.) A copy built from work
that isn't merged yet says so: `0.1.1234 (stars, a1b2c3d)` names the branch and the exact change it
was built from. Your copy's number is in **Help > About RayEngine** and on the first line of the
Console and the log file. A project's file (`Project.json`) records the number of the engine
that last saved it, as `savedWith`.

## 0.1

### Changes

**2026-12-16**
- **RayDenoiser**: the shadows of moving objects no longer trail on a still view. The renderer marks the pixels whose light was stopped by something that moved, and RayDenoiser keeps very little of the past there for a few frames. The strip under and just behind a moving shadow is a little grainier while it passes.
- **Rendering**: each pixel's light is checked for shadow once a frame, not twice. The picture is the same.
- **RayDenoiser**: lighting that changes settles in a few frames again on a still view (the sun moving, lights and glowing objects switching on or off): where a short average of the picture and the long one disagree, less of the long one is kept for a few frames.

**2026-12-15**
- **RayDenoiser**: removed the short average that sped up changes of light (added 2026-12-14) and the test for moving shadows (added earlier this day). On a still view a moving sun, a light switched on or a moving shadow again takes a second or two to settle. A replacement is being worked on.
- **RayDenoiser**: the shadows of moving objects and moving lights leave less of a trail: where the light over a small patch of pixels changes, the picture there starts afresh in the same frame.

**2026-12-14**
- **RayDenoiser**: glass objects that move no longer leave a ghost of themselves behind (a glass ball over water).
- **RayDenoiser**: the shadows of moving objects follow them far more closely: the network now decides itself how much of the past to keep.
- **RayDenoiser**: lighting that changes settles in a few frames instead of a second or two on a still view: the sun moving, lights and glowing objects switching on or off, and the shadows of moving objects.
- **RayDenoiser**: objects that move no longer leave a trail in their colour along their outline (a glowing cube over water, grass against the sky).

### Initial release

What the engine can do in its first release. Everything here is in the guides beside this page.

**Rendering**
- One renderer, a path tracer, in real time: direct light from every light and glowing surface,
  bounce light, reflections, glass and water, all from traced rays. No baking, no light limits.
- A reference path tracer (View > Reference Path Tracer): the slow, exact version of the same
  picture, to check the real-time one against.
- RayDenoiser, the engine's own denoiser: a trained network cleans each frame, a blend over frames steadies it, and
  AMD FidelityFX Super Resolution 3.1 enlarges it (or RayDenoiser's own enlarging). It ships with the editor and with
  every game. It needs a graphics driver with Shader Model 6.10 (see the README).
- Another maker's denoiser as a plugin: on Windows, Edit > Graphics Settings > Denoiser > **Install DLSS Ray
  Reconstruction...** downloads NVIDIA's DLSS library from NVIDIA under NVIDIA's own licence, which you accept
  yourself. The contract a plugin implements is `include/rayengine/DenoiserPlugin.h` (plain C).
- Light picking of the engine's own, with a light tree for scenes with hundreds of lights.
- Lights: Directional, Point and Spot, with colour temperature; emissive materials light the scene.
- Post effects: exposure (automatic or fixed), tone mapping, bloom, colour adjustments, colour
  lookups, depth of field, lens flare, vignette, chromatic aberration, film grain, and full-screen
  shaders of your own.
- Photo mode: a picture at the highest quality (Shift+F9).

**Sky, weather and air**
- A physically based sky that follows the sun, with stars; sky shaders of your own.
- Clouds: a flat layer or volumetric ones, drifting with the wind and shadowing the ground.
- Volumetric fog lit by every light, seen correctly in mirrors and through glass.
- Wind that sways trees and grass.
- Surface effects: one look over every surface at once. The library's Weather: wet ground, puddles
  and snow.

**Water**
- A simulated ocean: swell and wind waves, foam, light inside the water, caustics on the bottom.
- Shores: waves that feel the bottom, break and run up the beach; spray; wet sand.
- Wakes behind what moves through the water.

**World building**
- Prefabs, nested as deep as you like, with overrides and variants; edit one and every copy follows.
- Scenes of many thousands of objects; a scatter brush.
- Terrain: sculpting, painted layers, trees and grass.
- Decals. Particles: sparks, flames, smoke, dust, rain and snow, lit by the scene.
- Mesh import (glTF and FBX) with an import assistant that reads the files' own material links, so packs such as
  Bistro and Zero-Day come in with every material wired; textures as PNG, TGA, JPG or DDS; materials from a library
  of surface shaders; surface shaders of your own, and a sample sky to copy (Black Hole).

**Making a game**
- Game code in C++: your own components and systems, rebuilt and reloaded from the editor, with
  recipes to start from (a first-person and a third-person player, day and night, weather, a pause
  menu with settings).
- Physics: colliders, rigid bodies and characters. Navigation for AI characters.
- Skeletal animation with blending.
- Game UI: screens built in the editor, themes, keyboard and controller focus.
- Sound: positioned and plain sounds, buses, a mixer.
- Saving and loading a game.
- Game builds: a folder with the game, its content packed, credits written for you; graphics
  settings a player can change.
- Sharing the editor: a packaged editor runs on another machine as one built from source does, compiling a project's
  shaders and building its code there.

**The editor**
- Hierarchy, Inspector, Explorer and Console; undo for everything; gizmos with snapping.
- Stats: where every millisecond of the frame and every megabyte goes.
- Play in the editor, with the Inspector showing and changing the running game.
- A license report for the assets a project uses.
- AI agents: the editor answers agents over MCP (Help > Connect an Agent), which can read and
  change scenes, move the view and take pictures to check their own work.
- A version number in Help > About and first in the Console; a project records the engine that last saved it.

**A measurement at this version.** The Terrain benchmark scene, on a laptop with an NVIDIA RTX 5050 at 80% scale: a frame
takes **2.97 ms at Performance, 4.01 ms at Balanced (the default), 5.41 ms at Quality and
11.93 ms at Native** with RayDenoiser (with DLSS Ray Reconstruction installed instead: 2.77, 3.37, 4.15 and 8.00 ms).
