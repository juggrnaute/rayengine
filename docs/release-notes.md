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

**2027-01-01**
- **Mac**: the editor's menus are in the menu bar at the top of the screen, as in other Mac programs, and no longer take a row of the window. About is in the application's own menu, and Quit there closes the editor.
- **RayDenoiser**: a new network, with truer brightness and colour and less tint, most of all indoors and wherever bounced light does most of the lighting. It takes a little longer: about 0.1 ms at Performance and 0.3 ms at Native on an RTX 5050 laptop. Among the scenes it was trained on are Intel's Sponza, Amazon Lumberyard Bistro and Mike Winkelmann's Zero-Day (all CC BY); their credits are in the licenses folder.

**2026-12-31**
- **Glass**: with a denoiser plugin such as DLSS, less noise in bottles and glasses near lamps: what their far side reflects of a lamp is denoised with the rest of the picture.
- **Reference**: in a scene without a Fog the Reference no longer starts again about twice a second; it keeps adding up until it's clean.

**2026-12-30**
- **Normal maps**: some `.dds` normal maps (those that store only red and green, as many downloaded scenes do) looked far too bumpy until the editor had made its own copy of them, the first time a scene opened. They look right from the start.
- **DLSS on Linux**: **Install DLSS Ray Reconstruction...** is now in the Linux editor too, under Edit > Graphics Settings > Denoiser. As on Windows, NVIDIA's files are downloaded from NVIDIA once you accept its licence.
- **Denoiser plugins**: the plugin contract is version 4; a plugin made for version 3 needs building again.
- **Linux**: the editor and games start much sooner from the second start on: what the graphics card makes of the engine's shaders is now kept between starts. The first start, and the first after a driver update, still makes them.
- **Linux**: fixed a crash on closing the editor.
- **Running out of graphics memory**: where Vulkan has no memory left for the picture, the Console says so and the engine goes on, instead of crashing.
- **Importing**: textures packed inside an FBX or `.glb` file are unpacked by the Import Assistant and wired into the materials it makes, so these models no longer come in plain grey. Copied in without the Assistant, such a file says in the Console what to do.
- **Importing**: the cut-out maps of older FBX materials are read, so a character's hair cards and lashes come in cut out rather than solid.

**2026-12-29**
- **Blend shapes**: faces move. Blend shapes (morphs) come in from FBX and glTF files, and an animation that has them, such as a face capture, now moves the face as well as the body. The new **Blend Shapes** component gives each one a slider, and `ray::BlendShapes` sets them from the game's code. Each mesh file is imported afresh the first time it's used.
- **RayDenoiser**: faster (on an RTX 5050 laptop, about 0.8 ms a frame at 1080p Performance and 4 ms at Native), with the same picture.
- **RayDenoiser**: the same on Vulkan, which Linux uses, on NVIDIA cards.

**2026-12-27**
- **RayDenoiser**: the insides of moving shadows are calmer.

**2026-12-26**
- **RayDenoiser**: on a still view, faint imprints left where an object or a shadow was now clear much sooner, edges included; patches in dim, indirect light no longer jump now and then.

**2026-12-25**
- **Camera Path**: **Quality** beside Record. **Final** films each picture path traced with no denoiser, held still while up to 4096 samples a pixel add up, for clean hair, leaves, mist and reflections. It takes seconds to minutes a picture. Depth of field, heat haze and the surf's spray aren't in it yet.
- **Camera Path**: a game being filmed waits properly between pictures, so code that counts frames rather than time keeps the film's pace.

**2026-12-23**
- **Camera Path**: film your scene. Lay out a camera move with a few keys (**View > Camera Path**, or **Create > Camera Path**), watch it, then press **Record**: the video plays smoothly however slowly your machine makes it. MP4 on Windows and Mac, numbered pictures on Linux, up to 3840 x 2160 at 24, 30 or 60 a second. It films the scene as you're editing it, or the game while it plays. No sound yet.
- **Particles**: fixed emitters using each other's shader settings (size, colour, brightness), or none, so some particles looked wrong or didn't show. It came in with 0.1.10.
- **Volumes**: a Volume's glow now lights what's round it, with shadows, flickering and moving as its shader does (**Lights the Scene** turns it off). The shader guide has a flame to paste, with smoke lit from inside.
- **Volumes**: a new component, **Volume**: a box of mist, smoke or glow anywhere in the scene, filled by a volume shader and lit and shadowed like everything else (**Create > Volume**). It uses the same shaders as the Fog, with cells down to a couple of centimetres. The shader guide has two to paste: swamp mist and a portal.
- **Hair Simple**: a new shader in the library for hair cards, the flat strips most downloaded characters have for hair, lashes and beards. It has real hair's two highlights, light coming through from behind, and the same natural colors as the Hair shader. Shaders of your own get it with `model HairSimple`.
- **Opacity Map**: Standard, Translucent, Cloth and Hair Simple take a separate picture for where a Cutout material is solid. Without one they read the Base Color Map's alpha, as before.
- **Import**: an opacity picture now goes in its material's Opacity Map and makes the material Cutout, and cut-out materials named for hair, lashes, brows or beards get Hair Simple.

**2026-12-22**
- **Hair**: strands of hair, from `.hair` files, with a new **Hair** shader in the library: highlights, glow with the light behind it, and colour from the pigment real hair has, from white through blond and ginger to black. It works in real time and in the Reference. The first time a scene has hair, it looks plain until its shader is ready, in the background.
- **Shaders**: **Skin**, a new shader in the library, for skin, wax and marble: light goes in, wanders under the surface and comes out somewhere else, so an ear glows with the sun behind it. Shaders of your own get it with `model Skin` and `o.scatterDistance`. It works in real time and in the Reference. The first time a scene has skin, it looks plain until its shader is ready, in the background.
- **Project code**: code lives in Assets with everything else. Every `.cpp` and `.h` file there is built, in any folder, and **Create > Component** is in every folder's right-click menu. The separate Code folder is gone, and so is its CMake file: move an older project's `.cpp` and `.h` files from `Code` into `Assets` (the Console reminds you). New projects start with no code.
- **Add-ons**: what someone else made for RayEngine can go into your project as one folder: shaders, materials, prefabs and code together. Drop its folder or .zip on the editor. You see who made it, its license and whether it has code before anything is copied, and an update keeps what you changed where it can. "Add-ons" in the assets guide has how to make one.
- **Import**: files dropped on the Explorer that include C++ code say so before they're copied, as code in Assets is built and run.
- **Shaders**: a fog shader of your own (`model Volume`) shows in the scene and in games. Only the engine's Mist did; one from the project was compiled and then left out. The holes in a project's own cut-out materials let light through into the fog, too.
- **Projects**: a new project's Materials folder has two more to try: **M_Cloth**, a pale curtain, and **M_Eye**, a hazel eye for the engine's Sphere.
- **Shaders**: Eye has **Sphere Mapping**, on by default, which keeps the iris round on a plain sphere. An eye model, whose texture is laid out for an eye, needs it off.
- **Shaders**: **Eye**, a new shader in the library: a whole eyeball from one mesh, with a wet cornea and an iris that lies behind it, bending as you look across it. The iris is drawn from two colours or from a picture, and the pupil opens and closes.
- **Shaders**: **Cloth**, a new shader in the library, for cotton, wool, denim, felt and velvet: the soft light fibres catch at the edges instead of a plastic-looking reflection, a repeating Weave Map for the threads, and light coming through thin fabric. Shaders of your own get it with `model Cloth` and `o.sheen`.
- **Shaders**: the fog can have a shape. The Fog component has a **Shader**: **Mist**, the engine's, gathers the fog into drifting patches with clearer air between, lit and shadowed like the rest. Or write your own: a shader file with `model Volume` says how thick the air is at each point, its colour and its glow, and the engine lights and draws it. With None (the default) the fog looks and costs as before. The shader guide's new chapter, "Volume shaders", has three to start from.

**2026-12-21**
- **Project code**: rays on the graphics card, by the hundred: the game's code can send a compute shader a list (`ray::ComputePass::Write`), and its `TraceScene` now says which object a ray hit, passes through one you name (whoever is looking), and can pass through leaves and glass. `ray::Object::ShaderId` and `FromShaderId` name objects to a shader and back. A new recipe in both guides: guards that see the player. Projects' code is built again when they open.
- **Shaders**: any shader can read a compute shader's buffers with `ComputeBuffer(Name, index)`, as `ComputeTexture` reads its textures.
- **Mac**: RayEngine for Mac is now an app (still early). It needs an M3 chip or newer and macOS 26. macOS stops its first start: allow it in System Settings > Privacy & Security > Open Anyway (Getting Started says how).
- **Build Game**: on a Mac, a built game is one app with its own icon and everything it needs inside. On another Mac its first start has to be allowed in the same way.
- **Project code**: on a Mac, an editor opened from Finder finds CMake where Homebrew or CMake's own app put it, and says what to install when it isn't there.
- **Performance**: on a Mac, bounce light is faster: 14 to 18% off its time in a large street scene on an M3 Max. The picture is the same.
- **Import Assistant**: prefabs it made can be dragged into the scene as soon as it finishes. Sometimes they were refused ("the scene doesn't know this prefab") until the scene was opened again.
- **Explorer**: a prefab made with Create > Prefab can be dragged into the scene at once. It was refused until the scene was opened again.
- **Editor**: on a Mac, the engine's icon shows in the Dock, and Control+click in a playing game is a left click with Control held, not a right click.
- **Denoiser**: on a Mac (still early, and only built from source), the picture is denoised by MetalFX, Apple's denoiser, which is part of macOS 26: nothing to install, on from the start in the editor and in games, at every Resolution.
- **Project code**: `ray::ComputePass`: the game's code can set a compute shader's settings while playing (`SetValue`, `SetColor`), start it afresh (`Restart`) and read back what it wrote (`ReadBack`: a texture's or a buffer's numbers, a few frames later, without the picture ever waiting). A new recipe in the code guide: the player leaves ripples in the pool, and a boat floats on them. Projects' code is built again when they open.
- **Shaders**: a compute pass now starts afresh at Play and Stop, and one switched off keeps what it made. A setting changed while playing no longer runs its `once` kernels again. The shader guide's ripples recipe works on any flat pool, whatever its mesh's texture coordinates (on the engine's plane it showed ten times over); copy both its shaders again.
- **Shaders**: compute passes can run at three points of the frame (the Compute Pass's new **When**): before anything is drawn, before the post effects (the denoised light, which a pass can read and change) or after them (the finished picture). Kernels can see what the camera sees at each pixel (`FrameSurfaceAt`) and trace rays into the scene (`TraceScene`). The shader guide has a second recipe: a scanner pulse that sweeps out from an object, lighting only what it can see.
- **Shaders**: compute shaders of your own. A shader file with `model Compute` lists kernels that run on the graphics card every frame before anything is drawn, on textures and buffers the engine makes and keeps for it, so a simulation carries on from frame to frame. A **Compute Pass** component runs it, and every other shader reads its textures with `ComputeTexture(Name)`. The shader guide's "Compute shaders" has a complete recipe: ripples on a pool. Each pass has its own Stats row, and View > Debug > Measurements > **No Compute Passes** turns them off to compare.
- **Project code**: in the engine's own components, the list of a setting's choices ("One of: 0 Global, 1 1 ...") no longer starts with a stray comma.
- **Editor**: on Linux, menus, tips and messages now say Trash, where deleted files go there, not Recycle Bin.
- **Editor**: on a Mac (still early, and only built from source), deleted assets go to the Trash, shortcuts use Cmd, the system's folder panel opens, files open in their Mac programs and show in Finder, Stats shows memory, and a crash is written to the log.

**2026-12-20**
- **Stats**: a line at the top says what draws the picture: the graphics API (DirectX 12 or Vulkan) and the graphics card, maker and name (for example "DirectX 12, NVIDIA GeForce RTX 4070 SUPER"). Measurements' saved stats carry both too.
- **RayDenoiser**: a shadow clears at once when the object casting it is switched off or pulled away, where it left a speckled imprint or its edge for a second or two. RayDenoiser now notices a change of light over a still surface within a couple of frames.
- **RayDenoiser**: an object switched on no longer shows what was behind it through itself for two or three seconds, and one switched off no longer lingers. Each still pixel now checks that its own ray still finds what it found before, where it used to ask only whether anything had been moving.
- **RayDenoiser**: an object standing on the ground no longer leaves stripes of speckle where its foot was when it is moved or dragged away.
- **RayDenoiser**: an object that starts to move, or is dragged in the editor, no longer leaves its outline behind on a plain wall or floor, with a line for every step of the drag. A still pixel kept its past where nothing had been moving the frame before, which was also true of the ground an object had just left.
- **RayDenoiser**: a moving object leaves a much fainter trail of thin lines behind it on a smooth, lamp-lit surface. The ground it uncovers each frame now starts its average a few frames later, once the object is clear of it; the strip just behind a moving object is a little grainier for those frames.
- **Editor**: Edit > Graphics Settings is always tall enough for all its rows, so the bottom ones are no longer cut off.
- **Graphics settings**: **Light Picking** (2, 4, 8, 16 or 32; 8 by default, the picture as before): how many of the scene's lights each pixel weighs up before it picks one to be lit by. Lower is faster and noisier, and small lights among many can look dimmer; higher is cleaner where there are many lights. In a scene with few lights it may not make any difference. In Edit > Graphics Settings, Build Settings > Graphics, `ray::Graphics` for a game's code, and the Pause Menu recipe's settings page. Photos use 32.
- **Frosted glass**: a lamp or the sky reflected in frosted glass is now blurred by the glass itself, however near or far the things behind the pane are. Before, the reflection was blurred along with whatever showed through the glass, so a lamp's soft reflection had a piece cut out of it wherever something stood just behind the pane. It is a second blur, so frosted glass costs somewhat more; the Stats panel's Frosted glass line shows it. View > Debug > Measurements > Frosted Glass's Reflection Blurred With the Glass brings back the old way, to compare.
- **Frosted glass**: something bright in front of frosted glass, such as a lamp hanging before a frosted window, no longer speckles the glass round and below it, shimmering even with the camera still. The blur now takes little from pixels near the glass's edge, which also held a little of the lamp's light. View > Debug > Measurements > Frosted Glass Blurs Its Edges In brings back the old way, and Frosted Glass Not Blurred shows what the blur is given.
- **RayDenoiser**: on Linux, RayDenoiser's network can run on AMD cards with matrix units (Radeon RX 7000 and 9000) with Mesa's driver, the one most systems come with. It has been run on Linux on an AMD card (RX 7000 generation). Not with AMD's own Vulkan driver (Windows), whose matrices are reported to give wrong results: use DirectX 12 there.
- **Lighting**: with Vulkan, the shaders and ray tracing pipelines now tell the graphics driver that cut-out leaves carry opacity micromaps, which Vulkan requires. It may make scenes with many leaves cheaper (not yet measured). Starting with `--vulkan-undeclared-micromaps` leaves it out, to compare.
- **RayDenoiser**: the faint rings left in a lamp's smooth falloff are gone. The picture's light reaches its network rounded to 8 bits; a little randomness is now added before the rounding, so the steps average away over frames instead of standing as rings. `--raydenoiser-input-dither off` brings back the old way, to compare.
- **RayDenoiser**: a scene lit by a lamp in the dark no longer turns pink or red at some views. With more than half the picture nearly black, its exposure took the picture for far darker than its lit part and brightened it out of the network's range; now the picture's average brightness sets a floor. Scenes lit throughout don't change. `--raydenoiser-exposure-floor 0` brings back the old way, to compare.
- **RayDenoiser**: `--raydenoiser-watch <layer>` writes to the log what a layer of its network reads against the range it rounds in: for telling why a layer fails in a scene, with its exposure's numbers and how much of its 8-bit range the network's input uses.
- **Linux**: a crash writes a report to the log file and the terminal: what happened and where, with function names (and line numbers, in a copy built on the machine).
- **Linux**: deleted assets go to the desktop's Trash, where the file manager can restore them, instead of being gone for good. If one can't go there, nothing is deleted and the Console says why.
- **Linux**: Open Project, New Project, Build Settings and Import Assets use the desktop's folder picker (needs zenity, or kdialog on KDE; most desktops have one).
- **Linux**: a project's code builds where only Make is installed, not Ninja.
- **Windows and Linux**: an error from the window system (for example a mouse pointer theme without one of the shapes the editor uses) is a warning in the Console; it used to close the editor or the game at once.
- **FSR**: on Linux too, AMD FSR 3.1 enlarges RayDenoiser's picture, and at Native smooths its edges (anti-aliasing). AMD ships no library for Linux, so the engine's is built from AMD's source; it gave the same picture as AMD's Windows library in a test. Not yet tried on a graphics card under Linux.
- **Editor**: the tooltip of **Enlarging**, which says whether FSR 3.1 can run, shows on it again (with FSR on, it was on **FSR sharpening**), and says that it works at Native too.
- **FSR**: with Vulkan on Windows, AMD FSR 3.1 enlarges RayDenoiser's picture, and at Native smooths its edges (anti-aliasing), as it already did with DirectX 12 (**Enlarging** in the graphics settings; it is the default). A built game carries AMD's Vulkan library too, about 9 MB more.

**2026-12-19**
- **Lighting**: with Vulkan on NVIDIA cards, bounce light's rays are regrouped by what they hit before they are shaded, as they already were with DirectX 12: much cheaper bounce light.
- **Stats**: with Vulkan, the video memory in use and how much there is show at the top of the Memory list, as they already did with DirectX 12.
- **Post effects**: with Vulkan, one of bloom's steps no longer reads the picture it is writing, which some graphics drivers could have drawn wrong.
- **RayDenoiser**: no more rings in a light's smooth falloff (seen in a scene lit by one lamp): the network's last layers read the picture's light at its own, finer step, at no cost in time. `--raydenoiser-joined-input` brings back the old way, to compare.
- **RayDenoiser**: `--raydenoiser-half-layers` runs only the named layers of its network in half precision, and the log lists the layers: for finding which 8-bit layers cause banding or a colour shift in a scene.
- **DLSS**: quitting the editor or a game after using the DLSS plugin no longer causes a fault inside NVIDIA's Streamline library, which left a crash file in `C:\ProgramData\NVIDIA\Streamline` each time. Changing the window size or resolution mode with DLSS on no longer keeps the graphics memory of every earlier size until you quit.
- **Scenes**: with Vulkan, opening another scene no longer crashes when the two together have more than about a thousand meshes and textures (one large terrain is over half that by itself). DirectX 12 was never affected.
- **RayDenoiser**: on Linux, RayDenoiser's network can run on graphics cards whose Vulkan driver offers cooperative matrices with 32-lane subgroups (NVIDIA's do). Not yet tried on a Linux machine.
- **Plugins**: installing a denoiser plugin's files on Linux takes them out of a zip archive with bsdtar or unzip.
- **Lighting**: with Vulkan, cut-out leaves and other alpha-tested surfaces use opacity micromaps where the graphics driver has them, as they already did with DirectX 12.
- **Lighting**: bounce light through windows and other glass is cheaper. Light passing through glass no longer works out the glass's Height Map and Normal Map (what the camera sees through and on the glass keeps them), and glass that doesn't glow no longer works out its glow. Light through patterned or bumpy glass is a little smoother.

**2026-12-18**
- **Lighting**: bounce light holds less while it traces its rays, so more of the graphics card's threads can work at once: faster, most at high resolutions.
- **RayDenoiser**: still foliage settles. Leaves and grass smaller than a pixel stayed grainy in a still view, worse with distance and at lower resolutions: the denoiser took the camera's sub-pixel jitter landing on a different leaf for something being uncovered, and started that pixel's history again every frame. A pixel that is still, with nothing around it moving, now keeps its history. Shadows in still views ghost less too. Something that appears or vanishes without moving may take a little longer to settle.
- **Editor**: Freeze Wind holds plants' whole-plant sway as well as their bending; before, frozen grass and trees still swayed a little, which also kept the denoiser from settling on still foliage.
- **RayDenoiser**: swaying plants no longer count as moving objects for its shadow rule, so foliage in a tree's shade stays calm in wind instead of grainy below Native; real moving objects still count. Dappled shadows under swaying trees can trail slightly.

**2026-12-17**
- **RayDenoiser**: last frame's picture is moved to where each pixel is now in the same pass that blends it in, so nothing is handed between its passes. A little faster; the picture is the same.
- **RayDenoiser**: its finished picture is kept in half precision, as everything after it reads it, so the denoiser's last step and the enlarging read and write half as much for it. The picture is the same.
- **RayDenoiser**: the debug view of where history is trusted, and the editor's RayDenoiser check, read the network's input correctly again after this morning's change to it.
- **RayDenoiser**: packing its network's input moves fewer bytes: each pixel's depth kept in a small buffer of its own for the next frame, and the network's input written a byte a value, as the network reads it.
- **Rendering**: the camera's pass is faster on every surface that can carry a decal: the decals' code is in each surface's shader once instead of twice. The picture is the same.

**2026-12-16**
- **Rendering**: the camera's pass is faster: its rays are no longer regrouped by what they hit before shading, which cost more than it saved for them (about 0.3 to 0.4 ms at Native on an RTX 4070 Super). Bounce light's rays still are. The picture is the same.
- **Stats**: bounce light is one row, right after Direct light (its part "PT: new paths" only repeated it).
- **Rendering**: each pixel's direct light is picked in a pass of its own after the camera's, so the camera's pass carries less. Stats shows it as its own row, Primary rays, light picking. The picture is the same.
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
