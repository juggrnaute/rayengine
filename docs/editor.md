# The editor

This is the guide to the editor: its panels, tools and controls, what each does, and its settings,
defaults and limits. Writing the project's code is covered in `docs/code.md`; projects, assets,
prefabs and scenes in `docs/assets.md`; writing surface shaders in `docs/shaders.md`.

**On a Mac**, hold **Cmd** wherever this guide says Ctrl, and **Option** for Alt; the menus show it so. The
**delete** key deletes (no Fn needed), Control+click is a right click (in a playing game, a left click), and what goes to the Recycle Bin here goes
to the Trash, where Finder can put it back. In the fly camera and in a game, Ctrl means the Control key itself.

The menus (File, Edit, View, Help) are in the Mac's menu bar at the top of the screen, not in the window. **About RayEngine** and
**Quit** are in the application's own menu, beside the Apple menu. The editor waits while one of these menus is open, a playing
game too.

## Layout

- The editor opens **maximized**. The window title reads "RayEngine - <project> - <scene>", with
  an asterisk while the scene has unsaved changes.
- Docked panels: **Hierarchy** left, **Scene** centre, **Inspector** right, and **one panel below
  with Explorer and Console as tabs** (Explorer in front). Drag a tab to
  rearrange. The layout is saved per project in `UserSettings/EditorLayout.ini` (personal, not
  shared through version control). When a new version of the editor changes the default layout,
  saved layouts are replaced by the new default once. **View > Reset Panel Layout** restores the
  default.
- Console and Explorer can't be closed.
- **Display scaling**: the editor (and a game) draws at the screen's own pixels whatever Windows'
  display scale (125%, 150%): text is sharp, and the Scene's picture is the panel's real size in
  pixels. At 125% that's about 56% more pixels than at 100% for the same panel, so the GPU's times
  are higher than they were before 2026-11-09, when Windows stretched a smaller picture.
- **Stats** is over the Scene view: the **Stats** button at the right end of the Scene's toolbar
  shows it in the view's top right corner (and hides it), so it's there with the Scene maximized
  and while playing: the frame's time and frame rate, the rendered size, what renders it (under the
  renderer's line: the graphics API, **DirectX 12** or **Vulkan**, and the graphics card, its maker
  first, e.g. **DirectX 12, NVIDIA GeForce RTX 4070 SUPER**), the frame's whole **GPU**
  and **CPU** time (one line under it: the GPU's from its first pass to its last, the CPU's making
  the frame up to handing it over) with the video memory (**VRAM**) and the computer's memory
  (**RAM**) the engine uses beside them (each part of the top lines at a fixed place, so they don't
  shift as the numbers change), GPU and CPU timings (the GPU's end with **In no row above**: what
  the rows don't hold of the GPU's total, the work between the timed passes; the Denoiser (plugin)
  row, with a denoiser plugin installed and chosen, has two parts, **Plugin: its images (ours)**, the engine's pass making what the plugin works from,
  with the fog in front of each pixel, and **Plugin: its work**, the plugin itself; on a Mac the row is Denoiser (MetalFX), with the same two parts), memory, the scene; while playing,
  physics (a row of the CPU timings) and **Game code** (the project's systems, and what they changed
  in the engine's components put back; physics not included), with a row under it for each system
  taking a hundredth of a millisecond or more, by name, and one for the engine's own work between
  them: the slow system shows itself. Scrolls when taller than the view. Remembered per project
  with the layout.
  The CPU timings are grouped the same way (2026-11-16): **Game** (Game code with its systems, physics,
  animation, the game's UI), **Scene** (world transforms, the GPU scene's instance list and uploads, the
  light list), **Rendering** (recording the frame) and **Editor** (watching the project's files).
  The GPU timings are grouped: **Rendering** (primary rays and G-buffer, direct light, bounce light, the
  reflection layer, the denoiser, composite, frosted glass, post effects, the light tables),
  **Geometry** (TLAS build, Deform, Deform refit, Lean), **Sky and Clouds**, **Fog**, **Water**
  (ocean waves, foam, shore, swash, spray, caustics), **Particles** (simulate, draw) and **Editor**
  (selection outline); a timing
  no group claims yet shows under **Other**. Each group's row shows its total (the timings measured
  lately; a part shown indented under its pass isn't counted twice) and folds open or closed with a
  click: folded when the editor starts, and staying as you left them whether the Scene is maximized
  or not (2026-11-03). Each time sits beside its name, right-aligned. The names' column is as
  wide as its widest name and stays that wide for two seconds after that row goes, so the times don't
  jump sideways as rows that are timed only some frames come and go (2026-11-17).
  **Memory** lists what the engine has on the graphics card, by what it's for: **Textures** (each
  texture by its file, with its format and size), **Meshes** (vertices and indices, and the moving
  copies of meshes that deform or are skinned), **Ray tracing structures** (each mesh's BLAS, the
  scene's TLAS, opacity micromaps: their arrays estimated from their data, as the graphics API isn't asked), **Scene** (the instance list and materials' properties), the
  **Real-time renderer** (its G-buffers, lighting and reservoirs), **Denoiser** (a denoiser plugin's inputs
  and output, at full size only while it denoises; the plugin's own working memory is in Not counted), **Fog and smoke**, **Sky and clouds**, **Water**, **Terrain** (layer weight maps,
  sculptable tiles), **Particles**, **Post effects**, the **Reference path tracer** and the
  **Editor**'s own. Each folds open, as the GPU groups do (folded when the editor starts, kept as you
  left them with the Scene maximized or not), listing its parts biggest first (the first 40, the rest
  summed). Below them: **Counted** (their sum), **Of it, screen-sized images** (images the size of
  the view, of what's rendered or of the window, or half of one: they grow with the window and the
  resolution) and **Not counted** (the driver's total less the list: what the driver and a denoiser plugin keep
  for themselves, the shaders, and anything the list doesn't know of yet). Sizes are the graphics
  API's own for each image and buffer (alignment included), worked out twice a second: no cost to the
  frame. Buffers the CPU writes or reads (uploads, readbacks) are in the computer's memory and not
  listed. The video memory's figures are Windows' on DirectX 12 and the graphics driver's on Vulkan (nearly every driver
  gives them), read twice a second there.
  The **Scene** section's storage tables (how the entities are grouped in memory, for finding many
  small groups) fold under one line, closed at first. While the game plays sounds, the Scene section
  shows "Sound: N playing (M streamed), K files held, size": sounds over 2 MB are streamed, the
  others' files held in memory after their first play. Under the instance count, "TLAS, last
  second: N built, M refitted" says how the ray tracing structure over every instance was updated:
  a refit (fitting its boxes to where things are now) costs about a fifth of a build (laying it out
  again). With builds, a second line says what they were for: **moves** (instances moved: up to
  how many a frame, how many of them were jumps such as grass appearing at its Detail Distance as
  the camera travels, and the farthest any went), **changes** (placed, added, removed, sculpted),
  **solid particles**, or the measurement switch. Hover it for the same.
- **Double-click the Scene tab** to maximize it over the whole window; double-click its title bar,
  press **Shift+Space** or **Esc** to restore it. The other panels keep their places.
- A floating panel can't be dragged so far that its title bar leaves the window: there is always
  something to grab.
- Panels move only by their title bar or tab, so a drag in the Scene never moves the panel.
- The mouse cursor shows what will happen: resize arrows on panel edges, a text cursor in fields.

## Look

- Dark, **neutral greys** (no blue or warm tint), so the UI doesn't skew colour judgement in the
  viewport. One **blue accent** for UI selection, focus and override markers.
- **Mute**, beside Play in the Scene panel's bar: nothing is heard (the game's sounds play on, silent;
  the Inspector's sound preview too). Remembered between sessions. With no audio device, the editor
  runs silent and the Console says why.
- The **selection outline in the Scene is orange**. It hugs the selected objects' visible
  silhouettes at any rotation (one ray per pixel finds which instance each pixel shows; glass that
  isn't itself selected is looked through, so an object behind a window is outlined where it shows
  through it). It costs
  about as much as the renderer's primary rays, and only while something is selected. It is always
  on.
- Rows in the Hierarchy, Explorer, Console and Stats alternate between two dark greys.
- Font: Inter (Regular, SemiBold for headers and names), sized for the display's scale.

## Scene panel controls

With an **Aspect Ratio** component on (the Settings prefab: a wide 2.20 : 1 picture, say), the Scene
view shows its bars over the picture: dimmed while editing, so what's under them can still be clicked
and moved, black while playing. The game itself draws only what's between them (`docs/assets.md`,
"Post effects").

| Action | Input |
| --- | --- |
| Look around | hold right mouse and move |
| Pan | middle mouse drag |
| Orbit | Alt + left mouse drag |
| Zoom | scroll wheel, or Alt + right mouse drag |
| Frame selection (or everything) | F (something that draws nothing, such as a light or an empty Empty: a metre around where it is) |
| Select | click; Ctrl+click adds or removes; Shift+click adds; click empty space to deselect. A click selects the instance placed in the scene (a wall); clicking it again selects the part under the cursor (its torch) |
| Box select | left drag from empty space: everything whose bounds overlap the box, updated live while dragging (one undo step); Shift adds, Ctrl takes away |
| Tools | Q view (no gizmo), W move, E rotate, R scale; also the buttons at the top left. The gizmo's arrows always point along each axis's + side (blue: +Z, an object's forward in Local), never turned round towards the camera (2026-11-03) |
| Set views | **1** Top (looking down, forwards (+Z) up the screen), **2** Front (looking forwards, along +Z, as objects face), **3** Right (at objects' right side, -X, looking along +X), **4** the isometric angle (from behind and to the right, 35 degrees down): the camera turns to look at its pivot from there, as far away as before. Also View > Camera. A scene opens with the camera behind its content, looking forwards (+Z) (2026-11-03: forward is +Z in the editor's views too, as for objects; decision 0017) |
| Isometric (no perspective) | **5**, or View > Camera > Isometric: parallel lines stay parallel (a very narrow lens from far back, so clicking, gizmos and both renderers work as ever; grass and the sea stay as detailed as at the usual distance). Depth of field and heat haze are left out while it's on; Play uses the game's Camera as ever |
| Look through a Camera | **6**, View > Camera > Look Through Camera, or **Look Through** at the top of the Inspector when a Camera is selected (with **Align with View** beside it): the Scene view goes where the selected Camera is (with none selected, the one the game looks through; a selected prefab with a Camera inside, that one), looking along it with its Field of View, and follows it while you edit its Transform or Field of View: for composing a shot. Moving the view in any way (look, orbit, pan, zoom, F, the set views, flying), or 6 again, leaves it: the view's own Field of View comes back, and the camera stays where it was moved to. Not while playing (the game looks through its own) (2026-11-03) |
| Align with View | **Ctrl+Shift+F**, View > Camera > Align with View, or the **Align with View** button under a Camera's fields: the selected object (one; a Camera, say) moves to where the Scene view is and turns to look the way it looks (its front, +Z, along the view; level, no roll; its scale kept). No question first: Ctrl+Z puts it back (one step), and the Console says what moved. Not while playing, nor from the isometric view (5) (2026-11-04) |
| Screenshot | **F9** (anywhere, playing and flying too), or View > Take Screenshot: the Scene view as rendered, without the selection outline or the editor's drawings, saved as a PNG in your Pictures folder under `RayEngine` (not in the project), named after the project and the time (`NamingTest 2026-11-04 13-05-09.png`). A notice over the Scene's bottom-left corner (maximized too) says so for a few seconds (held while the mouse is over it), with **Show in Folder**; the Console has the full path (2026-11-04) |
| Photo | **Shift+F9** (anywhere, playing too), or View > Take Photo (since 2026-11-21; 2026-11-20: "a screenshot at max resolution/quality levels"): every quality setting raised for a moment (Native resolution, Resolution Scale 100, 4 bounces, Fog Ultra, Texture Quality Full), the view held still (a game being played paused: its code, physics and animation wait) while the light settles, at least 48 frames and a second (longer while textures are read again for Full), then saved as a screenshot is, named `<project> Photo <date and time>.png`, and the settings put back. "Taking a photo: hold still" with a bar over the Scene's bottom-left corner meanwhile, then the same notice as a screenshot's. A game's code takes one with `ray::Graphics::TakePhoto()` (`docs/code.md`, "Take a photo"): a built game's go in a Pictures folder named after the game. The game's UI isn't in them. Costs nothing until taken |
| Shaders compiling or loading | A line over the Scene's bottom-right corner while the project's shaders compile ("Compiling shaders (0:42)"; "the Reference's too: a few minutes" when it's in the compile) and then load ("Loading the new shaders: the graphics driver is building them", the editor still working with the old ones until they switch in), with the time so far (2026-11-04: a long wait shouldn't look like a crash) |
| Fly | the Fly button or **G**: fly the camera with the mouse and WASD ("Fly tool" below); G again or Esc stops, the camera stays where it flew to |
| Handle position / rotation | Z: the active object's pivot, or the selection's centre; X: local or global |
| Snap while dragging a gizmo | hold Ctrl: 0.25 m, 15 degrees, 0.1 scale steps |
| Reference path tracer | View > Reference Path Tracer (a checkbox; the editor only, so nobody expects it in a game): ticked, the truth to compare against; unticked, the real-time renderer a game runs (its bounce light Edit > Graphics Settings > Bounces). In a project with shaders of its own, ticking it the first time compiles it for them in the background, a few minutes (the Console says so; the line over the Scene shows the time so far); meanwhile it runs, their materials drawn as Standard in it. When a frame of the Reference Path Tracer would take over 0.1 s (volumetric clouds can), it traces only one pixel in each 2 x 2, 4 x 4, 8 x 8 or 16 x 16 block a frame (and starts at 4 x 4 when you switch to it, until it has timed a frame); changing how many it traces doesn't start the picture over, so the editor stays usable: the picture starts blocky and sharpens, and settles to the same image, just over more frames |
| Denoiser | Edit > Graphics Settings > Denoiser: None, RayDenoiser, and an installed denoiser plugin by its name. An installed plugin is the default where it can run, else RayDenoiser; a choice that can't run is greyed out, its tooltip says why. On a Mac: None or MetalFX |
| Delete the selection | Delete, with the Scene focused (also in the Hierarchy, Edit > Delete, or right-click a Hierarchy row) |
| Copy, paste instances | Ctrl+C, Ctrl+V (Scene focused, or the Hierarchy; also Edit and right-click menus): pastes copies of what was copied, as it was then, selected |
| Duplicate the selection | Ctrl+D, with the Scene focused (also in the Hierarchy, or Edit > Duplicate): the copies are selected |
| Select everything | Ctrl+A (also in the Hierarchy: there, everything the search matches) |
| Switch the selection off or on | Alt+Shift+A (also Edit > Toggle Active) |
| Give an instance a material | drag a material from the Explorer onto it: the part under the cursor gets it |
| Place a prefab | drag it from the Explorer into the Scene (on the surface under the cursor) or the Hierarchy (at the origin; onto a row, inside that instance at its pivot) |
| Create Empty | Ctrl+Shift+N, from any panel except while typing; also the Hierarchy's right-click menu |
| Undo / redo | Ctrl+Z / Ctrl+Y or Ctrl+Shift+Z (everything, selection included) |
| Save | Ctrl+S (File > Save) |

Mirrors and the selection outline are always on; they aren't in the View menu. The Scene panel
shows no hint text over a scene: the table above is the reference.

Holding the right mouse button doesn't fly with WASD: flying is the **Fly tool**. Any drag (the
camera, or a number field) hides the cursor and keeps going past the screen's edge; the cursor
comes back where the drag started.

**Opening a project** shows a loading screen: the project's name, what it's doing (preparing the
renderer's shaders and pipelines, reading the assets, compiling the project's shaders, loading the
scene: meshes, textures, terrain), a progress bar and the Console's latest lines, a step a frame.
Loading carries on behind another window. Preparing the renderer runs in the background, the window
still responding, with how long it has taken: the graphics driver prepares the renderer's shaders
the first time (and after a shader or driver change), which can take minutes. The other steps still
hold the window while they run (loading the scene, the longest, most of all: a big scene can show
Windows' "Not responding" for a while).
If opening fails, the editor closes (the Console's messages say why).

**In the background** (another window in front, or the editor minimized) the editor draws nothing
and waits for input, waking at most 20 times a second (file watching, imports and shader builds
carry on at that pace); any click or key wakes it at once. The Scene view doesn't update while the
editor is in the background.

**Edit > Graphics Settings** (2026-11-01) sets this computer's speed against quality in the
editor, all in one place: the editor's own (the Denoiser), then every setting a game's graphics
settings have (`ray::Graphics`, `docs/code.md`), in the same order, in a table of three columns: the setting, its choice (hover a choice for
what it does and costs), and what it **costs now** (the Stats panel's timing for it, averaged over
the last second, and its video memory). They're remembered on this machine (per project, with the
panel layout) and not saved in the scene; what players start with is File > Build Settings >
Graphics. The window can be docked beside the Scene (whether it's open is remembered too). While playing, a game that sets its own (`ray::Graphics::Set`) has them until Stop (the
choices are greyed out).
- **Denoiser**: **None** (the raw, noisy image), **RayDenoiser** (the engine's own: a trained network run on the graphics
  card's matrix units) or, where one is installed, a **denoiser plugin** by its own name (a library in the `plugins` folder beside the
  program, whose maker's files you install under its maker's terms; its tooltip says whether it can run here). On Windows and Linux the editor comes with
  one plugin not yet installed, for NVIDIA's DLSS Ray Reconstruction: **Install DLSS Ray Reconstruction...** under the list opens a window
  with what installing means and a button to read NVIDIA's licence; once you tick that you accept it, **Download and install** fetches
  NVIDIA's DLSS library from NVIDIA's own repository (about 46 MB), checks them, and puts them in `plugins`. (On Linux it also fetches a small open source tool that puts NVIDIA's library together, and deletes it again.) Restart the editor to use it. Until
  then nothing of it runs or is listed, and games are built without it. Once installed, **Uninstall DLSS Ray Reconstruction** in the same
  place removes the downloaded files the next time the editor starts (**Keep it** undoes the request before then). The editor starts with an installed plugin where it can run, else RayDenoiser where it runs; where
  neither can, the picture stays noisy (the list's tooltips say why). In
  the editor only, not remembered between runs: a game takes a plugin shipped with it where that can run, else RayDenoiser where it runs.
  On a Mac the denoiser is **MetalFX**, Apple's, which is part of macOS 26 and later: there is nothing to install, it is on from the start in the
  editor and in games, and it works at every Resolution. Plugins aren't used there, and RayDenoiser can't run.
  RayDenoiser needs a driver with Shader Model 6.10 and its network: a `.rdnn` file, `raydenoiser.rdnn` beside the
  program or one given with `--raydenoiser <file>` (made from a trained network by `tools/denoiser/export_engine.py`;
  a newer network is a new file, nothing to rebuild). Below Native (Resolution) its picture is enlarged to the view
  (**Enlarging**, below). A network trained on the jittered samples goes through the enlarging at Native too, at the
  same size: its picture moves with each frame's jitter, so it's gathered back into place and anti-aliased. Its tooltip names the network loaded, or why it can't run. A network trained for 8 bits runs in 8 bits where the
  driver lists the 8-bit tiles (the tooltip says how many layers); `--raydenoiser-half` runs it in half precision
  instead, to compare; `--raydenoiser-joined-input` rounds the network's input at a coarser step where it joins the
  last layers, as before 2026-12-19 (rings in smooth light: for comparing the picture and the time);
  `--raydenoiser-watch dec_conv1b` (or `all`, for every layer) writes to the log, about once a second, what that layer reads against the range it
  rounds to 8 bits in (the largest value, the share above the range and so cut off, the share too small to survive the
  rounding, the channels cut off most), with the exposure's numbers (the picture's median and mean brightness, the
  scale) and how much of its 8-bit range the network's input uses: for telling why a layer fails in a scene;
  `--raydenoiser-input-dither off` rounds its network's input to 8 bits plainly, as before 2026-12-20 (faint rings in a
  lamp's smooth falloff); as it runs, a random part of a step, another each pixel and frame, is added to the frame's
  light first, so the steps become fine noise that averages away (`all`: to every channel), to compare;
  `--raydenoiser-exposure-floor 0.25` sets the share of the frame's mean brightness that its exposure is worked out
  from at the least (0.15 unless given; `0`: none, as before 2026-12-20, when a frame more than half dark got an
  enormous scale and turned pink or red);
  `--raydenoiser-half-layers enc_conv0,dec_conv0` only the layers named (the log's "RayDenoiser's
  layers" line lists them, each with its size and precision), to find which 8-bit layers band or shift colour in a scene. It costs about 6.3 ms at 960 x 540
  on an RTX 5050 laptop GPU; the Stats panel shows it as **Denoiser (RayDenoiser)**, with its four parts (inputs and
  exposure, packing, network, picture).
  With RayDenoiser chosen, its checks and tuning are under the list, folded into **Development checks** (closed by default, and shown only when the editor is started with
  `--developer-menus`; they're for development): **Show where history is trusted** (white where
  last frame's picture is used: for a network that blends, the share the blend keeps; else the trust it's given), **Check: no history**, **Check: no memory**, **Check: exposure frozen**, **Check: plain depth test**, **Check: depth test, half must agree**,
  **Check: depth test, trust by share**,
  **Check: blend in linear light**, **Check: sharper history fetch** (last frame's picture moved into place with a cubic, untrained),
  **Check: network blind to its history** (each frame's estimate from that frame alone, the history kept only by the blend; always on for networks trained that way),
  **Check: unfused passes** (the exposure and the network's input are made straight from the renderer's images; this brings back the pass that copied them into a buffer first, about 0.1 ms slower, to compare: the picture shouldn't change),
  **Check: no short average** (RayDenoiser keeps a short average of the last few frames beside its long one; where the two are further apart than the picture's own frame-to-frame wobble, the light there has changed, and it keeps less of the long one for a few frames, so a light or a shadow that changes settles quickly; this turns that off, to compare; **Short average** beside it picks how many frames the short one covers and over how many a pixel's usual noise is measured, the first being the default and the others the older rules, used only with **Check: summed surprise** off, and **Short average's band** how far apart the two may sit, while they are being tuned),
  **Check: summed surprise** (added to the short average, for changes of light on a still view too faint for it to catch: each frame, how far the new light lands from what was expected, against the pixel's usual noise, is added up; noise cancels out and a change keeps growing until the old light is let go; **Calm** is slower to let go and less likely to jump, **Quick**, the default, the reverse; only on pixels that aren't moving),
  **Check: inside moving shadows** (how much of the past is kept deep inside a moving object's shadow, once the light has been stopped there for more than 6 frames: **8 frames**, the default, 4, 16, or half a frame, the old way; more is calmer, and slower to follow the light bounced into it; a frame in which a pixel looked at another light, the sky among them, changes nothing),
  **Check: depths from the full inputs** (each pixel's depth, for next frame's test of whether the history still belongs to the same surface, read from last frame's large buffer of inputs instead of the small buffer of its own, as before, to compare the packing's time in Stats; the same picture),
  **Check: network input as halves** (the network's input written at twice the precision, as before, instead of a byte a value rounded exactly as the network's first layer rounds it on reading, to compare the packing's and the network's time in Stats; should look the same, though one later layer that reads the input again rounds it a second time),
  **Check: network kernel** (which version of the code runs the network: the quickest for each layer, the default; the older one; or a faster one in each of its three shapes, for every layer, as it is or with its sums read straight from the registers, where the card allows it (the log says; else the default runs); the picture is the same, the network's time in Stats may not be),
  **Check: light coupling** (the broad brightness and colour of the light taken from the noisy light itself, and only its detail from RayDenoiser's network, so the network's own broad errors go; As the network was trained, On or Off: a network trained this way needs it, and the one the engine ships was, so for it it's on, and looks wrong without; its small passes are a row of their own in Stats, and the rest is in the packing and the picture),
  **Check: still pixels use the depth tests (the old way)** (RayDenoiser drops a pixel's history where its depth doesn't match last frame's, which is how it tells that something was uncovered; a still pixel, with nothing around it moving last frame either, keeps its history whatever the depths say, because foliage smaller than a pixel failed the test every frame with nothing moving and stayed grainy; this puts the tests back for those pixels, to compare),
  **Check: still pixels ask only what was moving (the old way)** (a still pixel keeps its history past the depth test where nothing has changed; RayDenoiser asks its own ray: the camera's jitter repeats, so with the view still each pixel's ray is the one it cast a round of the jitter ago, and nothing has changed along it only if it finds the same depth, so an object switched on or off, or one that starts to move or is dragged, starts afresh at once; this asks only what was moving last frame, as before, to compare),
  **Check: uncovered pixels start their average at once (the old way)** (a wall is a little brighter right beside an object close in front of it, and that strip is what a moving object uncovers each frame; RayDenoiser keeps next to nothing there for as many frames as **Moving caster's mark lasts**, so the average starts once the object is clear, and the ground an object's foot leaves, which the depth test can't tell from the object, starts afresh too; this turns both off, as before, to compare),
  **Check: trust view shows the still count** (with Show where history is trusted on: how many frames running each pixel has counted as still, black at none to white at 100; where something set the count back this frame, a colour says what: red the depth test, magenta no matching pixel where the history is fetched, blue the pixel counted as moving, green the short average, orange the summed surprise, cyan the moving-caster rule, pink the inside of a moving shadow, yellow off the screen),
  **Check: history moved while packing (the old way)** (RayDenoiser moves last frame's picture to where each pixel is now in the same pass that blends it in, so nothing is handed between its passes; this moves it while packing the network's input, as before, to compare the packing's and the picture's time in Stats; the picture is the same),
  **Check: no moving-caster rule** (the renderer tells RayDenoiser, pixel by pixel, where the light was stopped by an object that moved this frame; there a shadow is arriving, crossing or has just left, and very little of the past is kept for a few frames, so a moving object's shadow doesn't trail; this turns that off, to compare; **Moving caster's mark lasts** and **Moving caster keeps** beside it set how many frames a pixel stays marked and how much of the past it keeps meanwhile, while they are being tuned; objects that only bend, like grass in wind, don't count),
  **Check: no keep when still** (a network that blends keeps more of last frame's picture the longer a pixel hasn't moved, up to about 200 frames averaged, and falls back the moment it moves: it calms a still view's slow crawl in dim bounce light, and a light changing over still pixels lags as long; this turns it off, to compare),
  **Check: the other keep** (a network that blends keeps a share of last frame's picture: its own, learned choice, as the network the engine ships makes, or, for a network trained with it, a simple rule, a running average of the pixel's history; this swaps to the other one, to compare) and **Check: glass keeps old history (the old way)** (glass and water hand RayDenoiser the depth of what is behind them, so it is also told how far the first glass is, and starts a pixel afresh where glass arrives or leaves; this turns that off, as before 2026-12-14, when a glass ball moving over water left a ghost of itself; to compare),
  **Check: uncovered pixels keep old history (the old way)** (where something moves away and uncovers what was behind it, those pixels start afresh; this lets them take the moving object's history again, as before 2026-12-14, leaving a trail in its colour along its outline; to compare),
  **Check: history at the jitter's shift (the old way)** (a network trained on the jittered samples: last frame's
  picture fetched shifted by the jitter's change, as before 2026-12-13, smoothing a still view's history every frame;
  to compare; off by default), **Check: water's reflection over the seabed (the old way)** (where water or glass is
  seen first, its reflection is divided out with what the water reflects as well as the surface under it; this divides
  by the surface under it alone, as before 2026-12-13, when the reflection read far too bright and trees in front of it
  glowed; to compare; off by default), **Check: fine detail from this frame** (a network that blends: the picture takes only the broad, blurred part of the light from the blend over frames, the fine part from this frame's estimate; crisper below Native, with a fine grain untrained; always on for networks trained that way) and **Check: fine detail, wider** (the same, the blend's part blurred twice as wide),
  **Check: enlarge the blended picture** (below Native, a network trained on the
  jittered samples: its picture after its own blend goes to the enlarging, on by default; off, its estimate before the
  blend, which flickers), **Check: enlarging's
  jitter** (the samples placed as the network was trained, at the pixel centres, or with FSR's jitter
  flipped) (each part of its loop switched off or held back, to see which one calms the flicker or the
  ghosting) and **Check: hold** (a fixed share of last frame's picture
  kept after it, in place of a blending network's own share, up to 0.99; 0 off), **History age cap** (a network that reads its history's age: the age held to 1 to 32 frames,
  32 off, 25 by default: above it worms lock into dim floors), and **Enlarging's history** (RayDenoiser's own enlarging: how many frames it keeps itself,
  1 to 32, 16 by default; fewer ghosts less in motion), and **Enlarging** (how the picture is enlarged to the view and its edges
  smoothed over frames; at Native too, at the same size, as the anti-aliasing, with a network trained on the jittered samples,
  which the engine's is: **AMD FSR 3.1** by default,
  AMD's FidelityFX Super Resolution 3.1, a separate upscaler that ghosts much less in motion and ignores Enlarging's
  history; a little slower, about 0.4 ms at Performance on an RTX 5050 laptop, its Stats row "RayDenoiser: enlarging (FSR
  3.1)"; its tooltip says why when it can't run, and then RayDenoiser's own is used; or
  **RayDenoiser's own**), with **FSR sharpening** under it while FSR is chosen (0 to 1, 1 by default; 0 off). For development; not saved.
- **Display** and **Vsync**: the built game's only (shown with what it starts with). The editor draws
  in its window without vsync, to show the frame time.
- **Resolution Scale**: 50% to 100% (100% by default, in steps of 5): the picture is made at that
  share of the Scene view's width and height (a game: the screen's) and stretched to fill it. The
  biggest performance setting: every pass, the lighting included, has fewer pixels (75% is about
  56% of them), and the picture goes softer; the game's UI is drawn afterwards at full size, so it
  stays sharp. Works with any denoiser. Costs now: the picture's size, and the stretch's time.
- **Resolution**: the upscaler's mode, of Resolution Scale's picture: how many pixels are rendered,
  the lighting included, before the denoiser rebuilds the full picture.
  **Native** (rendered at the picture's size, the denoiser smoothing edges),
  **Quality** (67% of the width and height, 44% of the pixels), **Balanced** (58%, 34%; the
  default) or **Performance** (50%, 25%): rendered that much smaller and enlarged by the denoiser. Costs
  now: the size rendered and the whole frame's time. Needs a denoiser that enlarges (the Denoiser) and the real-time
  renderer; otherwise it stays at Native and the other choices are greyed out (the choice is kept
  for when one is back). The fog's grid follows the rendered size (fewer, larger cells: cheaper,
  a little blockier in light shafts).
- **Bounces** 0 to 4 (3 by default): how many times light bounces between surfaces on its way to
  the surface you see. **One of the most expensive settings**: each bounce costs about as much
  again (around a millisecond each on a mid-range card; the row shows Bounce light's time now). **0**
  is no bounce light at all: direct light only (the Direct light row alone), much the cheapest, and places no
  light shines on directly go dark. Outdoors most bounce light comes from the first one or two;
  deep crevices and rooms lit only by bounced light darken with fewer. While View > Reference Path
  Tracer is on it sets that one's bounces. `--bounces` on the command line wins over it (then shown
  greyed out). (Until 2026-11-25 this was a Bounce Light checkbox and Bounces 1 to 4, each number
  one bounce fewer than it said: the old 4 is today's 3, the old 1 was no bounce light.)
- **Light Picking**: 2, 4, 8, 16 or 32 (8 by default; a slider of five stops): how many of the scene's lights each pixel
  weighs up before it picks one to be lit by. More is cleaner and slower: in a hall of 200 lights at about
  1920 x 1000 on an RTX 4070 SUPER, 16 cost 0.4 ms more than 8 and 32 1.2 ms more. **Below 8, small lights among many can come
  out dimmer**, not only noisier: they are picked rarely, and the denoiser loses some of the rare bright
  samples. Check a scene's lights at the lowest setting your game offers. It only changes the frame time
  and how accurate the light is in scenes with many lights; in a scene with few lights it may not make any
  difference. The sun and the sky don't follow it; bounce light has **Bounces**, and fog its own quality. The row shows
  the time of Stats' **Primary rays, light picking** now (part of what it takes: reflections pick lights too).
- **Fog Quality**: **Low**, **Medium**, **High** (the default) or **Ultra**, for every Fog whose
  Quality is **Global** (its default; a Fog given a Quality of its own keeps it). Each choice's
  tooltip gives the fog grid's video memory at the size being rendered now: at 1920 x 1080
  rendered, about 30 MB (Low), 110 MB (Medium), 225 MB (High) and 900 MB (Ultra); a third of that at
  Balanced. Frame time: Low about a quarter of Medium's, Medium about half High's, Ultra about four
  times High's. Costs now: the Stats panel's Fog group and the grid's memory.
- **Texture Quality**: **Full** (the default), **Half** or **Quarter**: how big the textures are in
  video memory. Each step halves every texture's width and height, so the textures take a quarter
  of the memory at Half and a sixteenth at Quarter, and look softer up close. Textures 256 pixels and
  under, and the game's UI pictures, are never made smaller. It doesn't change the frame time,
  unless the textures didn't fit in the video memory: then the frame rate collapses, and this is
  the setting that brings it back (the top of the Stats panel shows the video memory in use; its
  Memory section, the Textures' share). Changing it reads every texture again, a short pause, then
  the picture settles. It works on the compressed copies (`docs/assets.md`, "The cache"): a
  texture still being compressed in the background shows whole until its copy is made, and so does
  everything with View > Debug > Compressed Textures off.
- **Use the Game's Defaults** sets these to what a player starts with, to see the game as they will;
  **Make These the Game's Defaults** makes what a player starts with these (display and vsync kept;
  saved in `Project.json`).

The View menu has no renderer or quality settings of its own any more (2026-11-01): **View >
Reference Path Tracer** (a checkbox: the editor's reference, never in a game), the Camera views,
**Debug** (debug views and measuring switches) and the panels. Stats's second line names the
bounces in use.

**View > Debug** (shown only when the editor is started with `--developer-menus`: it's for engine development)
holds **Debug Views** (one part of the image at a time) and **Measurements**:
switches for measuring, never remembered between runs (so none is left on by mistake).
- **Debug Views > Plugin motion** and **Plugin normals**: what a denoiser plugin is told about each
  pixel, as colour (only while it's the denoiser). Motion: grey where still, red and green for how
  far the pixel moved across and up the screen since the last frame, magenta where it has no
  history. Normals: which way the surface faces, darker the rougher. Where something seen through
  glass or in a mirror shows a colour unlike what's beside it, the plugin is being told something wrong
  there.
- **Freeze Wind** holds everything the wind moves (trees, grass) still in the pose it has (water's
  waves go on): with Stats' Bounce light rows moving, frozen and at Wind 0, it tells whether moving
  leaves cost bounce light or only their swayed shape does.
- **Bend Swaying Copies Every Frame**: every shared swaying copy bent every frame, to compare. Normally
  each is bent every other frame, half of them each frame (about a third of Stats' Deform and half of
  Deform refit saved; nothing to see). Water's waves and animated characters are bent every frame
  either way.
- **Sway Everywhere**: trees, grass and other leaning things sway at any distance, ignoring the
  Wind's Sway Distance. Stats' Lean row with it on, against off, is what Sway Distance saves.
- **Stream Grass in Steps**: while the camera travels, grass and trees come and go four times a
  second instead of every frame. The ray tracing structure is then built far less often (Stats' TLAS
  build row and the TLAS line under Scene), but the far edge of the grass visibly steps.
- **Leaves Stop Bounce Light**: bounce light's paths take leaves (Translucent surfaces) as letting no
  light through, bouncing off them instead of passing to the other side; the camera's view of leaves
  is unchanged. Compare the Bounce light rows and the light under the canopy.
- **Random First Bounces**: bounce light's first bounce from independent random numbers, as before
  2026-11-06, instead of numbers spread evenly over neighbouring pixels and frames. Random numbers
  clump, which shows as slowly moving blotches (swimming) in dim, bounce-lit areas; the even ones
  calm them, at no measurable cost (under 0.1 ms on an RTX 5050 Laptop). Compare those areas and
  Stats' `Bounce light` row.
- **Rebuild the TLAS Every Frame**: while only trees and grass sway (or meshes deform) and nothing is
  placed or moved, the scene's ray tracing structure (its TLAS) is refitted to the new shapes, not
  built again; this switch builds it every frame, as before. Compare Stats' **TLAS refit** and
  **TLAS build** rows, and Memory's Not counted (a build needs more scratch memory).
- **TLAS Built for Tracing**: the ray tracing structure is normally built for speed of building
  (Stats' **TLAS build**, most frames while flying over grass, costs less). This builds it for speed
  of tracing instead: the build costs more, every ray perhaps a little less (the **Rendering**
  rows). Compare both, flying, with it on and off. Switching it makes the structure again, one
  short hitch.
- **Freeze Characters** holds every animated character's pose (nothing is skinned on the GPU), so
  Stats' Skinning, Skinning refit and TLAS build rows with it on and off show what animating costs.
- **Plain Bounce Materials** gives bounce light's hits a plain grey surface instead of their
  materials' shaders, so Stats' Bounce light times with it on and off show what shading
  costs. It looks wrong on purpose.
- **Never Stop Bounce Paths Early** turns off the bounce light's early stopping, to compare its cost
  and noise.
- **Bounce Rays See Cutouts as Solid** makes bounce light take leaf cards and other Cutout surfaces
  as solid (no alpha check; shadows and the camera stay exact), to see what cutout alpha costs.
- **Bounce Rays Ask Cutout Materials**: bounce light normally settles the soft edges of leaves
  from their opacity micromaps, accurate to a few texels, without running the leaf material. This
  switch runs the material there instead, as before, to compare the cost and the look. Shadows the
  camera sees and the camera's own rays are always exact.
- **No Opacity Micromaps**: Cutout surfaces traced without their micromaps, to compare.
- **Don't Reorder Rays**: bounce light's rays (and the camera's, with Camera's Rays Reordered),
  through their ray tracing pipelines, are normally regrouped by what they hit before its shader
  runs, so rays meeting the same material are shaded together (Shader Execution Reordering;
  on Vulkan bounce light's only, where the driver can: NVIDIA's). This switch turns that off, to compare Stats' "Bounce light" row. Looks
  the same.
- **Camera's Rays Reordered**: the camera's rays are regrouped by what they hit too, as bounce
  light's always are (as before 2026-12-16). Camera rays mostly meet the same material already, so
  the regrouping cost more than it saved (0.3 to 0.4 ms of "Primary rays, G-buffer" at Native on an
  RTX 4070 Super). Looks the same.
- **Camera's Pass Through a Compute Shader**: the camera's pass (Stats' "Primary rays, G-buffer")
  normally goes through a ray tracing pipeline, each material's shader on its own (made at start; the
  Console says how long). This switch runs it through one compute shader holding every material's
  shader, as before, to compare that row. Looks the same.
- **Bounce Light Through Compute Shaders**: bounce light's paths (Stats' "Bounce light")
  normally go through a ray tracing pipeline, each
  material's shader on its own (made at start, about half a second; the Console says how long).
  This switch runs them through a compute shader holding every material's shader, as before, to
  compare that row. Looks the same. (Where the GPU or driver can't make the pipeline, the compute
  shaders run anyway, and the Console says so.) On a Mac it's on when the editor starts, as the
  compute shader is faster there.
- **Reference Through a Compute Shader**: the Reference Path Tracer normally traces through a ray
  tracing pipeline (each material's shader compiled on its own); this switch uses one compute
  shader holding them all, as before, to compare Stats' Path tracing row (it reads "reference,
  pipeline" while the pipeline runs). Looks the same. Also `--rt-compute` at start.
- *These three compute shaders* are made only when one of these switches turns them on (or the GPU
  can't make the pipeline), not at start: the first time, the view waits a moment for them, and a
  project with shaders of its own has them compiled in then (the Console says so; until it's done,
  the project's materials draw as Standard in them). The startup trim, 2026-11-01: `docs/shaders.md`.
- **Bounce Rays Trace Glass Twice**: bounce light crossing water or glass normally keeps what each
  crossing lets through from its one ray; this switch traces a second ray to work it out, as
  before, to compare Stats' Bounce light time. Looks the same either way.
- **No Particles**: Particle Emitters neither simulated nor drawn, to compare the frame time with
  and without them (the Stats panel's Particles rows show their own two passes). Off when the editor
  starts.
- **Fog Without Sky Light**: the fog near the camera (out to its Max Distance) lit only by the sun
  and lamps, as before 2026-10-24, not by the sky: compare the Stats panel's "Fog: light" row with
  it on and off to see what the sky's light costs (one more ray per sample). Looks wrong on purpose
  under cloud. Off when the editor starts.
- **Fog Sky Light, Single Bounce**: the fog near the camera takes the sky's light as before
  2026-11-13: from above only, dimmed by all the fog on the way. Thick fog then comes out much darker
  than past its Max Distance and than the Reference Path Tracer, a line that follows the camera: on to
  compare. Normally the near fog takes the sky's light as the far fog does (the sky's light all round
  through Anisotropy, from its average and which way it leans, smooth, so no clouds show in the fog;
  dimmed only by what the fog absorbs: light the fog
  scatters off the way mostly arrives anyway, by more scattering), worked out without rays; its rays
  only find how much of the sky each place sees (trees, roofs, caves), smoothed over more frames than
  light, so it doesn't crawl. Costs the same. Off when the editor starts.
- **Fog Sky Light, Per Ray**: the near fog's sky light one random ray at a time, from all round (as
  for a few hours on 2026-11-13): as bright, but grainy, worst in spray over the surf. On to compare
  the grain. Off when the editor starts.
- **Cloud Light at Every Step**: the clouds' picture of the sky works their light out at every step of
  its march, as before 2026-10-24 (now every other step, and kept once a cloud is mostly opaque):
  compare the "Sky and clouds: panorama" row with it on and off to see what that saves. Looks the
  same. Off when the editor starts.
- **Clouds Without Fine Near Steps**: the clouds' picture of the sky steps near the camera as
  coarsely as far off, as before 2026-10-25: inside cloud a quarter of its long step (up to 50 m)
  instead of at most 0.3% of the distance, and through clear sky its long step (up to 200 m)
  instead of at most 2%. Compare the "Sky and clouds: panorama" row with it on and off to see what
  the fine steps cost. Near clouds' edges turn grainy. Off when the editor starts.
- **Cloud Redraw Without Filling In**: the clouds' picture of the sky redrawn as before 2026-10-26.
  It is redrawn a share at a time (one texel in 8 x 8 a frame); right after the sun moves or a
  cloud setting changes, the texels not yet redrawn now take the new look from the nearest ones
  that are (a little soft for a moment instead of a grid of dots), and a sun moved more than a
  degree redraws one texel in 4 x 4 a frame for 16 frames, as an edit does. With this on, neither:
  compare the "Sky and clouds: panorama" row with it on and off while dragging the sun to see what
  they cost. Off when the editor starts.
- **Clouds Without the Cover Map**: the volumetric clouds' shader works out where its clouds are
  at every step of the march, as before the cover map (2026-10-24): compare the Stats panel's Sky
  and Clouds rows with it on and off to see what the map saves. Looks the same, apart from a little
  more small cloud near the horizon with the map. Off when the editor starts.
- Under **Reflection layer**: **Reflections See the Water**: the reflections on water and glass
  meet the water itself too, as before 2026-11-10 (normally they pass through every Water's
  surface, so the sea never reflects its own next waves: about a fifth of the Reflection layer's
  time looking out over the sea, and hardly visible). Compare the Stats panel's Reflection layer
  rows with it on and off. **Fog Lights Hidden Cells Too**: the fog's grid lights
  every cell, those behind what the camera sees too (normally skipped, from the tile depths); the
  picture shouldn't change at all with it: a check on the skipping. **Far Fog Summed for Every Pixel**: the fog past its Max
  Distance and its Sun Glow, over the sky, have the sun's light summed along every pixel's ray, as
  before 2026-11-13; normally the sums are worked out at every fourth pixel each way and read
  between (the same picture; the "Plugin: its images (ours)" row with it on and off). **Far Fog Without Its Light**: a measurement, wrong on purpose: the fog
  past its Max Distance (over the sky, far water and hills) and its Sun Glow give no light, so the
  far haze goes dark; compare the Stats panel's "Plugin: its images (ours)" row with it on and off for
  what working that light out for every pixel costs. **Mirror Fog at Fixed Points**: the fog seen in a mirror lit at the
  same six points along the reflection every frame, as before 2026-11-13 (the sun's shafts in the
  mirror blotchy); normally, with a denoiser plugin, the points shift each frame and its
  smoothing over frames makes shafts of them, at the same cost. **Plugin Sees the Floor Under Water**: a denoiser
  plugin is told, for shallow water and glass, about the floor seen through it (its
  position, motion, normal and roughness), as before 2026-11-11; normally, where the water mostly
  reflects, about the water's own mirror-like surface. Compare the water while moving (a denoiser
  plugin only). **Fog Behind Glass Without the Sky**: the fog in front of things seen
  through glass or in a mirror worked out as before 2026-11-11, lit by the sun alone (trees through a
  window looked clear beside the hazy ones seen directly). Normally, through a flat pane, the fog is
  the same as beside the glass, and in a mirror it has the sky's light too.
  **Frosted Sky Blurred Widest**: the sky seen through frosted glass is
  blurred as wide as the blur goes, as before 2026-11-12 (through slightly rough glass, vertical
  streaks where it met the far trees); normally as blurred as far scenery is. **Skin Drawn Plain**: skin's own light isn't worked
  out, so skin draws as a plain surface of the same colour (the Skin light row in Stats is what it costs, there only while the scene has
  a material on the Skin model). **Hair Drawn Plain**: the same for hair (the Hair light row). **Hair's Light Stops After 4 Strands**:
  real time follows light through 4 strands of hair instead of up to 20, which is cheaper, and too dark in fair hair. **Sky and Deep Water Held
  Still**: the sky's motion, and that of water or glass with nothing behind it, read as none, as before 2026-12-13
  (with RayDenoiser, a deep sea's waves and the sun's glint smeared as the camera moved); normally the sky moves as
  a direction and such water as its surface. **Frosted Glass's Width
  Each Frame**: how wide frosted glass blurs each pixel, and whether a pixel is frosted at all, taken
  from each frame alone, as before 2026-12-13 (with the camera still, the panes' edges shimmered);
  normally steadied over the frames a still camera holds. **Frosted Glass Not Blurred**: frosted glass's blur isn't run, so the glass shows what's behind it
  sharp: the picture the blur would read, for telling a fault in the blur from one in what it is given (wrong on
  purpose). **Frosted Glass's Reflection Blurred With the Glass**: what frosted glass reflects (a lamp, the sky) is
  blurred together with what's seen through the glass, as before 2026-12-20 (as wide as that is far behind the
  glass, so a lamp's reflection was cut out where something stood just behind the pane); normally the reflection is
  blurred on its own, as wide as the glass spreads it. **Frosted Glass Blurs Its Edges In**: frosted glass's
  blur reads every frosted pixel, those at the glass's edge too, as before 2026-12-20 (something bright in front of
  the glass, such as a lamp, spread into the glass around it as a shimmering halo); normally the blur reads a pixel
  the less the nearer it is to the glass's edge. **Water in Mirrors
  Picked at Random**: water or glass seen in a
  mirror reflects or lets through at random each frame, as before 2026-11-11 (speckled); normally its
  reflection is lit fully, as the water's seen directly. **Window Keeps Its Reflection**: water seen through a window keeps a
  reflection picked at random each frame, as before 2026-11-11 (speckled); normally, where the water
  reflects more than the window does, the water's reflection is the fully lit one and the window
  keeps only the sky and glow it reflects (also where the glass bends the view on the way, as water seen
  through the sides of a glass block). **Sky Through Glass Moves With It**: sky seen through any
  glass is told to a denoiser plugin as lying on the glass, as before 2026-11-11 (through a
  window, the edges of trees against the sky broke up while moving); normally only water reflecting
  most of the pixel, or the sea, is treated so. **Water's Reflection Unlifted**: the water's reflection follows its fine
  waves' tilt alone, as before 2026-11-11; on the backs of waves that can point under the surface,
  and shows as black dashes that change every frame (the noise on the water when moving). Normally
  it is lifted to just above the surface, showing the low sky as the next wave would. Same cost
  either way. The row's parts show under it: **Layer: mirror rays** (the reflections
  traced, and what they hit worked out) and **Layer: shade** (the light
  on what they hit). Two more split **Layer: mirror rays** (each wrong on purpose):
  **Reflections Not Traced** (every reflection shows the sky: the drop is the rays and what they
  hit) and **Plain Sky in Reflections** (the sky's colour alone, without the clouds, the fog's glow,
  particles, smoke and lights: the drop is that work). With both on, what's left is the pass itself.
  **Reflected Light With Extra Rays**: where a reflection hits something, the first try at the light
  on it traces two rays of its own, as before 2026-11-10 (one along the surface's shine, one checking
  the light chosen, through the same trees and grass the reflection crossed). Normally neither: the
  light is still checked when shading, and the look hardly changes (about 2.5 ms by a wooded shore on
  the laptop).
- Under **Primary rays, G-buffer**, four switches split the camera's pass where it looks at water
  (compare that Stats row with each on and off; each looks wrong on purpose):
  - **Light Picking** (a submenu): how each pixel's candidate lights are picked. **By Power**, the
    default: each candidate straight from the lights' power table. **Light Tree**
    (research): a walk down a tree over the lights that favours lights near each
    surface; the same picture on average, less grain where there are many lights, for more work per
    pixel (the Primary rays row) and a **Light tree** row on frames when lights move; it uses 72
    bytes of memory a light while on. How many lights from the list each pixel tries: **As the
    Graphics Setting** (the default: Edit > Graphics Settings > Light Picking's), or **32**, **16**, **8**, **4** or **2
    Candidates** in its place (about 0.05 ms each past 8 By Power in a full-HD view). Also
    `--light-picking power|tree` and `--light-candidates <n>`.
  - **Direct Light's BRDF Ray from Every Surface**, **Direct Light Without Its BRDF Ray**,
    **Direct Light With Its First Shadow Ray**, **Direct Light's First Rays Ask the Leaves**:
    the camera's pass picks each pixel's direct light too. For every pixel that sees a surface it
    traces the camera's ray and, from surfaces smooth enough to
    show a sharp reflection (roughness under 0.3, or a clear coat), one more the way the surface
    reflects, to find the sky or a glowing surface there; on cut-out leaves its rays take the
    leaf's edge from its opacity micromap. The first switch traces the reflecting ray from rough
    surfaces too, as before 2026-11-13 (about 0.9 ms more of the Primary rays row on an RTX 5050);
    the second from none (a measurement); the third has the picking pass trace a shadow ray to the
    light picked as well, as before 2026-12-16 (the pass that lights the pixel always traces one: the
    same picture for one more ray a lit pixel, and RayDenoiser's moving-caster rule stops working);
    the fourth asks the leaves' materials
    instead of their micromaps (about 0.15 ms more).
  - **No Surface Effect**: a measurement: the scene's Surface Effect (a Surface Effect component; the
    shader guide, "Surface effects") isn't run. Its cost is the difference in the rows that shade
    surfaces (Primary rays, Bounce light): it has no row of its own.
  - **No Sky Detail**: a measurement: the Sky shader's detail (Sky Atmosphere's stars; the shader guide,
    "Small things in the sky") isn't run. Its cost is the difference in the rows whose rays see the sky
    (Primary rays; Layer: shade for reflections): it has no row of its own. Nothing to see with Stars at 0.
  - **No Post Shader**: a measurement: the project's own full-screen effect (a Post Shader
    component; the shader guide, "Post shaders") isn't run. The "Post shader" row with it on and off.
  - **No Volumes** and **No Volume Shadows**: measurements: Volumes aren't filled, lit or drawn; or are, but no longer
    shadow surfaces.
  - **No Fog Shader**: a measurement: the Fog's own Shader (the shader guide, "Volume shaders") isn't run: the
    even fog. The "Fog: its shader" row, and "Fog: light (froxel grid)", with it on and off.
  - **No Compute Passes**: a measurement: the project's own GPU work (Compute Pass components; the shader
    guide, "Compute shaders") isn't run; what they last made stays as it was. Their "Compute:" rows with it
    on and off.
  - **No UI on Textures**: a measurement: Screens that show on a texture aren't drawn into it (the
    texture's own picture shows). The "UI on textures" row, and the light they give, on and off.
  - **No Decals**: a measurement: no decals are drawn. The Primary rays row with it on and off:
    what the scene's decals cost.
  - **Camera's Pass Picks Lights Itself**: as before 2026-12-16, the camera's pass picks each pixel's
    direct light itself instead of a pass of its own after it (Stats: **Primary rays, light picking**).
    The same picture; compare the two Primary rays rows together with it on and off.
  - **Camera Ray and Material Only**: a measurement, wrong on purpose: the camera's pass only traces
    the camera's ray and runs the surface's material (no mirrors or glass followed, no light picked:
    no direct light, nothing in mirrors or through glass). It runs a separate, smaller program, so
    the Primary rays row shows what a lean camera pass would cost. Not with Camera's Pass Through a
    Compute Shader.
  - **Camera Rays Take Everything as Solid**, **Nothing Seen Past Water and Glass**: two
    measurements, wrong on purpose, for what a pixel behind water or glass costs the camera's pass.
    The first: the camera's rays don't ask any surface whether it's solid where they cross it
    (cut-out leaves show as whole cards; water and glass are asked too, though the answer is always
    yes). The second: the view isn't followed through water or glass (only the sky past them). The
    Primary rays row with each, the screen filled with water or glass. **First Water or Glass Ends
    the Pixel** (the pixel ends where the camera's ray meets water or glass, as sky: what's left
    over a screen of sky is the ray finding the water) and **Water Without Its Look for Ground in
    Contact** (no short ray for ground touching the surface where the view goes in; a dark line
    can show along a shore): two more of the same kind.
  - **Camera Rays Settle Leaf Edges from Micromaps**: a measurement: the camera's rays take a
    cut-out leaf's edge as solid or empty from its opacity micromap, as bounce light's rays do,
    instead of asking the material at every point on an edge (edges a few texels coarser). The
    Primary rays row with it on and off: what exact leaf edges cost the camera.
  - **No Reflections on Water and Glass**: what water and glass mirror isn't traced or shaded.
  - **No Lamps in the First Glass's Reflection**, **No Lamps in Later Glass's Reflection** (glass seen through other glass or in a
    mirror) and **No Lamps Where Glass Turns the View Back** (as inside a thick bottle): lamps left out of one kind of reflection
    each, to find which makes the bright specks in curved glass: stand still and count them with one on at a time.
  - **Lamps in Glass Behind Glass**: the brightest a lamp may show in one frame where glass behind other glass, or in a mirror,
    reflects it (a bottle's far side): no limit (the default), 4, 1 (about a white wall in full light) or a quarter.
    **Not Denoised (as before)** gives them to a denoiser plugin in the layer it doesn't denoise, with the rest of what glass
    reflects: compare the noise in curved glass near lamps. No difference with RayDenoiser.
  - **No Light Inside Water**: no sunlight or skylight scattered by the water towards the camera
    (nor the sun ray that checks it).
  - **Plain Surfaces Under Water and Glass**: what's seen through them (the seabed) is plain grey,
    its material's shader not run.
  - **Camera Sees Surfaces as Light Rays Do**: the camera's hits skip the detail shaders keep for
    the camera: water is flat (its mesh's normal), without shore waves or foam; other materials'
    camera-only detail is skipped too.
  - **Water Without Shore Features**: the water the camera sees has no shore waves, swash or
    curling lips (and the bottom no caustics).
  - **Shore Map Blended Plainly**: a measurement: the waves near a shore read the shore map blended in
    straight lines between its 50 cm cells, as before 2026-11-26, not smoothly (crests in straight
    pieces with kinks, slabs of water lifted at the waterline). The mesh too, not only what the camera
    sees. Smooth blending is four texture reads for one: compare the Deform and Primary rays rows.
  - **Water's Edge As Before**: the thin water on a beach keeps water's look right to its edge, a
    hard line, as before 2026-11-24 (now it fades out as it thins, unevenly along the beach).
  - **Shore Foam As Before**: breaking waves make foam all the way in to the sand, as before
    2026-11-24, even over the thin water running up the beach (where it arrived ahead of the water's
    edge). For comparing the two; costs nothing either way.
  - **Water Without Foam**: the water the camera sees has no foam.
  - **Caustics With Every Ray** (under Caustics): the net of sunlight on the shallow bottom made from
    every ray, as before 2026-11-10 (normally half of them, each carrying twice the light: the author
    couldn't see a difference): compare the **Caustics** row, and the net.
  - **Water Waves Read Evenly**: the waves the camera sees smoothed by one width either way, as
    before 2026-11-13 (normally along the view by the rendered pixel's whole length and across it by
    its width: a pixel covers a long, thin sliver of water). With it on, a band of aliasing swims on
    the sea while the camera rises or falls. **Water Ripples Smoothed x2** and **x4** (both: eight
    times): a diagnostic, the ripples read over a wider footprint.
  - **Flat Water**: the water the camera sees is shaded flat (its mesh still moves). With Water
    Without Foam too, that's the water's whole shading; what Camera Sees Surfaces as Light Rays Do
    saves beyond it is the terrain's and other materials' camera detail.
  - **Sun Glitter Without Its Shadow Ray**: the sun's glitter on water is drawn as if nothing blocked
    the sun (no ray checks it). For finding a fault: if the glitter's colour changes with it on, that
    ray is what changes it.
- **Lights Seen in Mirrors**: Point and Spot Lights' spheres (their Radius) and particles' lights
  shown as glowing balls in mirrors and sharp reflections, as the renderer models them. Off by default
  (a fire's particle lights showed as a bunch of circles); either way the lights light what's
  reflected. Real time only (the Reference renderer still shows them). Off when the editor starts.
- **Show Foam and Whitewater**: the water's foam cover is drawn green and its whitewater roll red,
  the redder the thicker it covers, where the camera sees them: a check of where they are, since
  they can be subtle in their own white. Off when the editor starts.
- **Ocean Detail**: **High** (as before 2026-11-10: every ring of the Ocean's moving water at the
  same detail, 10 cm squares round the camera to 80 cm by 128 m out), **Medium** (the two outer
  rings, 32 to 128 m out, half the squares across: about a third fewer vertices to move and refit
  each frame) or **Low**, the default since 2026-11-10 (every ring past the nearest coarser: about
  55% fewer; the author saw no difference, about 0.3 ms less Deform and refit on his laptop). Compare the
  Stats panel's Geometry rows (Deform, Deform refit) and the waves' outline against the sky and the
  shore's waves a little way out. The scene is made again when it changes. A debug choice, not a
  graphics setting; not remembered between sessions.
- **Cloud Redraw** (volumetric clouds only; in View > Quality until 2026-10-26): **Every Second**
  or **Every Two Seconds** (the default since 2026-11-10, games too): how often the volumetric clouds' picture of the sky is redrawn
  (a share each frame). Every two seconds halves its cost (the Stats panel's "Sky and clouds:
  panorama" row); drifting clouds catch up half as often, which can blur those overhead a little.
  After an edit, or the sun moved more than a degree, the sky still answers at once. Remembered between sessions.
- **Find Bad Pixels**: each frame the sky without clouds, the cloud panorama, the sky with clouds
  (what lights the scene), the sky's average, the real-time renderer's camera pass (the light it
  saw itself, and what water and glass in front reflect) and the image before bloom are checked for values a
  picture should never hold (not a number, infinite, or brighter than 50,000), and the Console says,
  in that order, which had them, how many, the first one's pixel and the brightest value: the first
  named is where they started, the rest had them passed on. A few such pixels can turn the whole
  view white (bloom spreads them; the lighting passes them on). Said again when that changes, else
  every five seconds while they last. Costs a read of each of those textures while on (well under a
  millisecond). Off when the editor starts.
- **Noise Meter** (also the **Noise** button beside **Stats** in the Scene's toolbar, there only with
  `--developer-menus`): the real-time renderer's signal to noise, live, for a still view, over the Scene's
  top left corner. **Frames**: how many were measured. **Raw light SNR**: the diffuse
  light alone, without textures or reflections; a second sample a pixel gives +3 dB. **Input SNR**: the picture the denoiser is handed. **Output SNR**: the
  picture it gives back, before the post effects. **Gain**: the difference, so everything the denoiser does, its network and its
  memory of earlier frames together. In decibels: higher is cleaner, +3 dB is half the noise power. Both compare each frame with the one before it, so they
  measure what flickers: a blotch that hardly moves reads as clean in the output. It starts again whenever the camera, the sun, an
  object, or a lighting or denoiser setting changes, and leaves out the 32 frames after. After editing a material press **Start Again**.
  Wind, water, clouds and animation in view count as noise, so stop them first. Pixels showing the sky don't count. Costs GPU
  time while it's shown (none when hidden, though it keeps its memory: 32 bytes a rendered pixel and 64 a screen pixel, 200 MB at 1080p Native);
  its own time isn't a row of its own in Stats.
- **Compressed Textures**: textures drawn from their compressed copies (BC7, `docs/assets.md`, "The
  texture cache"): a quarter of the GPU memory. Off draws the plain pictures, to compare the look
  and the frame time. On when the editor starts.
- **Packed Textures**: each material's Roughness, Metallic and Height Maps packed by the engine into
  one texture (`docs/assets.md`, "Packed maps"), where they come from two textures or more. Off reads
  each from its own texture, to compare the frame time (Stats: Primary rays, G-buffer, and the PT
  rows) and the memory. Needs Compressed Textures. On when the editor starts.
- **Show All Colliders** (see "Physics").
- Stats shows Bounce light's part (new paths) indented under the total.

## Fly tool

**Fly** in the Scene toolbar, after Scale, or **G**: the mouse is captured and flies the camera,
through everything (no collision). Use it for building a scene as well as for looking around.

| Action | Input |
| --- | --- |
| Look | move the mouse (it is captured: no cursor, no button held) |
| Fly forward, back, sideways | W, S, A, D (or the arrow keys). Forward follows the view: look up and W climbs |
| Straight up, straight down | Space or E; Ctrl or Q |
| Faster | hold Shift (four times) |
| Flying speed | scroll wheel, a quarter faster or slower a step (0.5 to 200 m/s; starts at 5, kept until the editor closes). No text over the Scene while flying (2026-11-03) |
| Stop flying | Esc or G: the cursor comes back at the Scene's centre, the camera stays where it flew to, and the tool chosen before (Move, say) is back |

- While flying there are no gizmos and no editing keys; the selection outline stays. The window
  losing focus also stops it.
- Starting and stopping ease in over about a tenth of a second, the same at any frame rate; a hitch
  (a long frame) never flings the camera more than a quarter second's travel.

## The project's code

The project's code (`docs/code.md`) is its `.cpp` and `.h` files, anywhere in Assets.
- **Create > Component**, in any folder's right-click menu, asks for a name and makes `<Name>.cpp` there, a component
  and its system ready to fill in.
- Right-click a code file, or Assets: **Open in Visual Studio** (all the project's code, with the engine's headers set
  up) and **Build Code** (by hand; the Console shows the build's messages, and a build that works is loaded at once).

A code file's Inspector says whether the code is loaded and what it has ("Loaded: 3 components, 2
systems"). The code is built every time the project opens, before the scene loads (the loading
screen says "Building the project's code"; if that build fails, the last one that worked is used),
and again whenever a code file is saved.

A project's components show in the Inspector like the engine's: numbers, switches, colours and
positions as usual; a prefab or scene field (`ray::PrefabRef`, `ray::SceneRef`) as a picker, which
also takes a prefab or scene dragged from the Explorer (Delete or Backspace on a selected field sets
None); a text field (`ray::Text`) as a text box holding up to 63 bytes, applied when typing ends; an
object field (`ray::Object`, `ray::Ref<Type>`) as a box naming the object (None, or "(missing)" when
it's gone): drag an object from the Hierarchy onto it (a `Ref<Type>` field refuses one without that
component, and the Console says why; a file dragged from the Explorer, a prefab too, is refused with a
Console line saying a prefab goes in a `ray::PrefabRef` field), click it to show the object in the Hierarchy (the rows above it open, the list scrolls to it and its row flashes for a moment, as a prefab or material field's file does in the Explorer; the selection stays where it is), Delete to clear
it, right-click for None or Revert. Inside a prefab, a field pointing at one of its own parts points
at each copy's own part.

## Physics

**Add Component > Collider**: the shape an object collides with while playing.
- **Shape**: Box, Sphere, Capsule, Mesh (the object's own Static Mesh, exactly; on a moving
  Rigidbody its outer hull, without hollows), or **Convex** (the mesh's outer hull, without hollows,
  moving or not: cheaper than Mesh and close for rounded props such as a barrel or a rock; the
  Import Assistant's usual guess for props).
- **Collision Mesh** (Mesh only): a simpler mesh of its own to collide with instead, such as a
  low-poly copy of a detailed rock; None: the Static Mesh.
- **Size** (the box's width, height and depth, metres), **Radius**, **Height** (the capsule's, end
  to end).
- **Offset**: the shape's centre from the pivot. The starter cube's pivot is on a corner, so its
  collider wants Offset 0.5, 0.5, 0.5, which a new project's Cube prefab already has.
- **Is Trigger**: things pass through.
- All in the object's own directions and scaled with it. A Collider alone is fixed in place.

**Add Component > Rigidbody**: it moves.
- **Motion**: Moving (gravity, pushes, collisions) or Moved By Code (goes where its Transform says,
  pushing moving things: lifts, doors).
- **Mass** (kg), **Friction**, **Bounciness**, **Damping**.
- It needs a Collider on the same object.

**Add Component > Character**: a capsule that walks, for a player or anyone moved by the project's
code (`docs/code.md`, "A first-person player"). Its pivot is at its feet.
- **Height**, **Radius**, **Step Height** (the highest step it walks up; also how far down it
  follows the ground), **Max Slope** (degrees), **Push Strength** (newtons at most it pushes
  Rigidbodies with).
- It's not a Rigidbody and needs no Collider (one beside it is left out, with a Console note). The
  Scene panel draws its capsule like a Collider's.

**Add Component > Nav Agent** (Physics): walks its object to wherever the project's code says
(`ray::NavAgent::SetDestination`; `docs/code.md`, "An enemy that finds its way"), finding the way
over the walkable ground (View > Navigation, which must have **Use Navigation** on), keeping the path
as the destination moves, and steering round other Nav Agents and round Rigidbodies and Characters in
its way. Only while playing.
- **Agent Type**: one of the project's agent types by name (empty: the first): the size it walks as.
- **Speed** (m/s at most), **Acceleration** (how quickly it gets up to speed, slows and turns a
  corner; low, it drifts wide), **Stopping Distance** (how near its destination counts as there).
- **Turn Sharpness**: how quickly it turns to face the way it walks (10: half of any turn in about
  0.07 s; 0: it doesn't turn its object).
- **Avoid Others**: steers round other Nav Agents, and round Rigidbodies and Characters standing in
  its way (a crate, a barrel, the player); off: walks its path as if alone. It steers round such
  things, it doesn't plan round them: a doorway a crate blocks stays blocked (make the thing a
  Collider without a Rigidbody and the ground is worked out round it instead). The nearest 64 within
  8 m of the type's agents count; one low enough to step over, or overhead, doesn't.
- **Drive Character**: on, it moves the object itself: through its **Character** when it has one
  (so it falls, climbs steps and stops at walls as any Character does), else by placing it on the
  ground along its path. Off, it only works out the way, and code moves the object
  (`DesiredVelocity`).
- At most 256 Nav Agents of each agent type walk at once.

**Add Component > Compute Pass** (Effects): GPU work of the project's own, run every frame: its **When**
picks the point (**Before Rendering**, the default; **Before Post**, on the denoised light; **After Post**,
on the finished picture), its **Shader** is one of the project's Compute shaders (`model Compute`), whose
settings show under it. Every one that is on runs, in the order they were added; switched off, it keeps
what it made. The shader guide's "Compute shaders" has complete ones (ripples on a pool, a scanner pulse).

**Add Component > Saved** (Gameplay): what a game's save keeps of the object besides its components'
`RAY_SAVED` fields (kept on every object, with or without this; `docs/code.md`, "Saving and loading").
- **Position**: where it stands, its turn and size (the player, a pushed crate). On by default.
- **Remember When Left**: off, the object is as the scene has it on every visit (an enemy that comes
  back, destroyed or not); on, leaving the scene and coming back finds it as it was left.

**Add Component > Camera**: while playing, the game looks through the switched-on Camera, from its
object along its forward (+Z), with its **Field Of View** (degrees, top to bottom; 60 by default).
Put it on the player's head. Without one, play keeps the editor's view; with several on, the Console
says which is used. Its roll isn't followed (the view stays level). There is no near-plane setting:
the path tracer has no near plane. While editing, **Look Through** (or **6**) shows the Scene view
from it, to compose the shot (above, the Scene view's controls).

Physics runs only while playing (60 steps a second; Stop puts everything back). Stats
shows a "Physics" row in its CPU timings while playing: the steps' time, how many steps this
frame, bodies, moving ones. A test scene: `--create-physics-sample` (crates, balls, a ramp).

Every **Terrain** is solid while playing, no Collider needed: its ground exactly as drawn,
sculpting included. Its **trees** are solid too where the tree type's prefab has a Collider (a
Capsule round the trunk is the usual choice): every tree on the terrain, not only the ones drawn
near the camera, at the tree's place, turn and size. A trigger Collider on a tree prefab is left
out for now (the Console says so). The Console's line at Play counts the tree colliders and the
time.

**Seeing colliders**: the selected objects' Colliders (and their parts') are drawn as green
wireframes in the Scene panel while editing (not while playing), exactly as they collide; triggers are fainter. A
Mesh or Convex collider on its object's own drawn mesh shows that object's outline in green dashes,
drawn as the selection outline is, just outside it, whatever its size (every triangle's edge was too
busy; 2026-11-20); on an invisible mesh, its triangles' edges (past 20,000, see below); one on another mesh
than its object's, that mesh's bounds as a dashed box with a label ("Mesh collider: 64826
triangles"), so it isn't taken for a Box collider. The green outline costs the selection outline's
pass (Stats: Selection outline) while it shows. An invisible mesh (a Static Mesh with no Materials:
collision only, not drawn) has no outline in the picture to find: past 20,000 triangles its
silhouette is drawn as green lines instead, worked out each frame it shows (about 3 ms at a million
triangles, on the CPU; past a million, its bounds as a dashed box). **View > Debug >
Show All Colliders** draws every one (not remembered).

A Collider alone can be moved too (by the project's code, or a moving parent): its body follows,
but it doesn't push what it meets. One moved every frame gets a Console note suggesting a Rigidbody
set to Moved By Code.

## Sound

**Hierarchy > Create > Sound Source** makes an Empty with one (under Camera in the menu).
**Add Component > Audio > Sound Source**: plays a Sound asset from its object while playing, and
moves with it. **Sound** (the file: drag one from the Explorer), **Volume** (1 as recorded, up to 2),
**Bus** (the volume it's mixed under: Music, Ambience, Effects, Voice, UI, or **The Project's**: one of the project's own buses, named in **Own Bus**, from
Build Settings > Audio; Effects by default; the
game's code turns a whole bus up, down, muffled or paused at once), **Pitch** (1 as recorded, 2 an octave
up and twice as fast), **Pitch Variation** (each play a random
amount up or down, up to this share of an octave: footsteps that don't sound copied), **Loop**,
**Play on Start** (plays as the game starts, or when its object is spawned or switched on; off, it
waits for the game's code), **In the World** (on: heard from its place, louder near, quieter far, from
the left or the right; off: the same everywhere, for music and the UI), **Near** and **Far** (metres:
full volume inside Near, silent past Far; drawn as two blue spheres around the selected object, Far
the fainter), **Falloff** (Natural: as sound is in the open air, about half as loud at twice Near;
Linear: a straight line from Near to Far), **Fade In** and **Fade Out** (seconds; 0, the default,
starts and stops at once, with a few milliseconds' ramp so it doesn't click). Switching it or its object
off, or destroying it, stops it, fading out over Fade Out. Changing Volume, Pitch, Near or Far while
playing is heard at once.

**Add Component > Audio > Sound Listener**: sounds are heard from this object (facing its +Z) in
place of the camera, while it's on. For a third-person game, on the character: a sound beside the
character is heard beside the player, not from the camera behind. With several, the first made.

Stats shows a **Sound** row under Game in its CPU timings while playing: following every Sound
Source each frame (a few hundredths of a millisecond for dozens). Mixing runs on its own thread.

### The Audio Mixer

**View > Audio Mixer** (sound S3c; "Mixer" until 2026-11-19): every bus as a strip while the game plays, to mix by ear while testing.
Each strip: the bus's name, its **meter** (the level coming out of it, green to -6 dB, yellow to 0,
red over; a white line holds the loudest of the last second), its **fader** in decibels (0 as set, -6
half the signal, "off" at the bottom; it catches at 0 dB as it passes, and a double-click puts it back
there), how much its compressor (or Master's limiter) is turning it
down right now (orange, in dB), **M** (mute: it and everything feeding it silent) and **S** (solo: only
soloed buses heard, with what feeds them and what they feed), and **Set as Default**: the fader's volume
becomes the bus's Volume in Build Settings > Audio (at most 100%: what a player hears before they
change it); greyed while it's the default already. Right-click a fader: **Back to 0 dB** and **Set as
Default** again. (2026-11-17, found a button labelled just "Default" read as "reset": hence
the full label.) Nothing on it is saved into the game: Stop puts
the faders, mutes and solos back. While not playing it's greyed out.

### Navigation

**View > Navigation** (AI navigation N1): where things can walk. **Use Navigation** (top of the
window, off in a new project, saved in Project.json as `"navigation": true`): whether the project uses
navigation at all. Off, nothing is built, neither the view here nor the game's at Play, and nothing is
spent on it; the window shows only the switch. Turn it on when something in the game walks by itself
(it can't be changed while playing). With it on, while the window is open, the
**walkable ground** of the agent type chosen in **Show** is drawn over the Scene panel within 60 m of
the camera: faint blue polygons, outlined. It's worked out from the scene's **Colliders** (without a
Rigidbody, and not triggers) and **Terrains** (their ground and their trees): what a character
stands on. Under it, how far it has got: "Near the camera: 9 of 9 tiles built, 412 polygons".

- **Outside Play** it's a view near the camera: the 16 m squares (tiles) within 80 m are built,
  more as the camera moves; it's made again a second after any collider or terrain stops moving
  (moving one, its mesh shows the old ground until then).
- **While playing** it's the game's own, built at Play over the whole scene, the tiles nearest the
  camera first, in the background (a millisecond a frame of the editor's own time, the rest on other
  threads, until it's all built; a 1 km terrain takes a few seconds).
- **Water**: by default water doesn't stop anything: the ground under a Water is walkable like any
  other (a Water has no Collider, so nothing walks on its surface). An agent type's **Water** column
  (its Max Water Depth, "any" by default) changes that for the type: set to 0.5 m, say, its mesh
  stops where a Water is deeper than that (an Ocean's level everywhere, a Plane's within its
  rectangle), so its paths wade the shallows and go round the deep.
- **A changing world**: while playing, a Collider (without a Rigidbody) that appears, goes or is
  moved has the ground under it worked out again, only the tiles it touches, in the background (a
  door opened by switching its object off, a wall spawned, a bridge put in place): a fraction of a
  second later paths go that way, or stop going. Agents keep walking meanwhile. One moved every
  frame is followed a fraction of a second behind, at a steady cost on other threads: for something
  that keeps moving, a Rigidbody set to Moved By Code is better (agents go round it; no rebuilding). Only inside the box
  the scene's colliders filled when Play started: something spawned far outside it isn't walked on.
- **Nav Agents**: while playing, each Nav Agent's path ahead is drawn in yellow over the Scene
  panel, a dot where its next stretch ends.
- **From code**: `ray::NavAgent`, `ray::Navigation::FindPath` and the rest (`docs/code.md`, "An enemy that finds its
  way").
- **Stats** shows a **Navigation** row under Game in its CPU timings: the editor's own share of
  building the mesh (at most about 1 ms a frame while it builds; outside Play also checking colliders
  for changes, and a fresh view's setup, which can take longer for a frame on a big terrain), and,
  while playing, the Nav Agents (their paths, their steering, finding what's in their way). The
  building on other threads isn't in it. Nothing once built with no Nav Agents.

**Agent Types**: the sizes of things that walk, saved in the project (Project.json's
`navigationAgents`). Each gets a navigation mesh of its own, since a wolf fits where a giant doesn't:
**Name**, **Radius** (how close to a wall its middle comes), **Height** (the headroom it needs),
**Step** (the highest step or kerb it walks up), **Slope** (the steepest ground, in degrees) and
**Water** (the deepest water it walks through; "any", the default: water doesn't stop it). Match
them to the Character component of whatever uses the type. A project starts with one, **Humanoid**
(0.3 m, 1.8 m, 0.3 m, 45°: a Character's defaults). **Add Agent Type** adds one; **x** removes one (a
project keeps at least one). Each type adds its build time and memory. Numbers apply when let go.

## Animation

**Add Component > Animator** (animation A2): plays an animation clip on the skinned meshes (rigged
characters) of its object and of everything under it. `docs/assets.md`, "Animating a character", has
the details.
- **Clip**: click the circle for a list of every clip in the project's mesh files (type to search;
  hover one for its file and length), or drop a mesh file from the Explorer on the field for its first
  clip. Clicking the field shows the clip's file in the Explorer. A large file never imported isn't
  listed until it is: select it in the Explorer once.
- **Speed**, **Loop**.
- **Root Motion** (Play Clip): **Off**, **Move the Object** (the clip's travel moves the object,
  through its Character when it has one) or **Report Only** (game code moves it); `docs/assets.md`.
- **Mode**: **Play Clip** (plays it in Play; with **Animate in Editor**, while you edit too; else the
  rest pose shows while editing) or **Hold Pose** (held at **Moment**, seconds into the clip, in the
  editor and in Play: for placing a character sitting or leaning).
- Game code changes what plays while playing (`docs/code.md`, "Animate a character by how it moves").

**Static Mesh > Animated** (a skinned mesh only; the row isn't shown for other meshes): on, the
Animator moves the mesh; off, it's a still mesh in its Animator's held pose (or its rest pose),
shared by every placement in that pose and free each frame. Changing the held pose of a still mesh
bends it again a moment after you stop changing it.

**Add Component > Socket** (animation A4) on an Empty under a character: its **Bone** (a searchable
list of the skeleton's bones) is what it follows; its Transform is the offset from the bone, so move
and turn it with the gizmo to set the grip, and put a sword or a torch under it. Under the Static
Mesh of a skinned mesh, **Add Socket...** makes the Empty with its Socket in one step (one undo).
Stats' Characters line counts the sockets.

**Add Component > Blend Shapes**, on a character or an object above it: a slider for each of its mesh's
blend shapes (a smile, an open jaw, a closed eye), 0 none to 1 all, in groups by the first word of their
names; with more than 30, all but the first group start folded. The face moves as you drag, in the editor
and in Play, and what the Animator's clip does to it is added. **Enabled** switches the sliders off
together. Each is overridden per instance, as any field. Its Static Mesh has to be **Animated**.
`docs/assets.md`, "Moving a face".

The mesh Inspector (select the file in the Explorer) lists how many **Blend Shapes** a file has, its bones and clips with their
lengths (and how many events each has); open a clip for its **events** (animation A6b): a timeline to
click or drag along (each character in the scene playing the clip shows that moment, while editing;
the line under it says how many, or to place one), **Add Event** at that moment, and each event's name,
time and **Here** (move it to the moment chosen; right-click to remove). Saved in the sidecar at once,
undoable; `docs/assets.md`, "Events". Then and its **Humanoid** section (animation A5) which bone is each body part, so clips made for
other human figures play on it: a line saying how many parts were found (or, in amber, which needed
parts are missing), then each part with a searchable list of the file's bones (**None** takes it away;
a needed part without a bone shows red and "None (needed)"). A part picked by hand has its label marked
as an override; right-click it for **Guess Again**, or **Guess All Again** above the list. Fingers
fold under **Fingers**. Saved in the file's sidecar at once; undoable. `docs/assets.md`, "Humanoids". Stats shows a **Characters** line (skinned copies, those posed, those skinned last frame and
their vertices), the CPU row **Animation** (every pose worked out, retargeting included) and the GPU
rows **Skinning** and **Skinning refit**. **View > Debug > Measurements >
Freeze Characters** holds every pose (nothing skinned), to compare those rows.

## Particles

**Add Component > Particle Emitter**, or **Create > Particle Emitter** (particles P1, P2a): small
sprites the object gives off, simulated on the GPU: sparks, flames, embers, magic, and lit ones
(dust, ash) that take the scene's light. They play in the
editor all the time (not only in Play), and in Play.
- **Scaled with its object** (since 2026-11-19): the object's Scale (its own and its parents')
  scales the whole effect, so a campfire scaled 2 is the same fire twice the size. Radius, Speed,
  Gravity, Turbulence and the particles' size are multiplied by it; Rate, Lifetime, Spread and the
  look stay, so it moves in the same time, just further. A non-uniform scale scales it evenly by its
  average (the cube root of X times Y times Z). The fields show the values at scale 1.
- **The emitter's own fields: how many and how they move.** **Rate** (particles a second);
  **Burst** (how many at once when the emitter starts: switched on, the scene starting to play, or the
  camera coming within Max Distance; on top of Rate, so Rate 0 for a burst alone) and **Burst Every**
  (seconds between bursts; 0: only the one when it starts); **Burst At Start** (on by default; off:
  no burst when it starts, only every Burst Every seconds after, and when game code asks with
  `Burst()`, Burst then being that burst's size and the room kept for it: an explosion fired by
  code is Rate 0, Burst 40, Burst At Start off); **Lifetime** (seconds each lives) and **Lifetime Variety**; **Radius** (they start anywhere within
  it of the object's position); **Speed** and **Speed Variety**, along the object's up axis (its
  green arrow: turn the object to aim them) within **Spread** degrees of it (0 a jet, 180 every way);
  **Gravity** (1 falls as a stone does, negative rises: flames), **Drag** (how quickly the air slows
  them), **Wind** (how quickly the scene's Wind carries them, gusts included), **Turbulence**
  (wandering, as if pushed about by swirling air); **Move With Emitter** (0 to 1: how much the living
  particles move along when the object moves. 0, the default: they stay where they were born, so a
  moving emitter leaves a trail: sparks, smoke, dust. 1: they keep their place beside it, a carried
  torch's flame. About 0.8: they lag a little, as a flame bends back when it's carried at a run. Its
  turning isn't followed, only its moving); **Max Distance** (metres: further from the camera the
  emitter is neither simulated nor drawn and costs nothing; it fades out over the last fifth). A torch:
  the flame on one emitter with Particles Sharp's **Torch Flame** preset (Move With Emitter 0.8, a short
  life, lighting the scene), the sparks on another with **Sparks** (Move With Emitter 0), so they trail.
- **Lights** (P2b): whether its glow lights the scene, with shadows (the ground round a fire, the
  logs, the fog). **None** (the default): it only glows. **One for the Emitter**: one light at the
  middle of its glowing particles, as bright as all of them together, as wide as they're spread, and
  flickering as they do; steady for the denoiser, the cheapest and least noisy. **One per Particle**:
  each glowing particle its own light, up to **Max Lights** (with more alive, every few particles one
  stands for the rest), the truest flicker and shadows but busier for the denoiser: compare the two
  by eye. **Light Strength**: 1 as bright as the particles look, more or less to taste. The Flames
  preset is One for the Emitter: a campfire needs no Light of its own. The lights are small spheres
  in the light list as Point Lights are, so bounce light, the fog and reflections see them too.
- **Its Shader: how each looks.** **Particles Sharp** (or a copy of yours) with its settings below:
  **Start Color** and **End Color** over its life, **Brightness** (on the same scale as an emissive
  material's Emission Strength, so bright ones bloom), **Start Size**, **End Size** and **Size
  Variety** (metres across), **Fade In** and **Fade Out** (shares of its life), **Flicker**,
  **Stretch** (fast ones are drawn out along their movement into streaks: the seconds of movement a
  streak covers) and **Softness** (a hard disc to a soft blob). **Lit Color** (black by default: it
  only glows) is the colour it takes from the light around it: the sun, the sky and lamps, with
  their shadows, so dust drifting out of a sunbeam goes dark; **Covers** is how much it hides what's
  behind it (0 only adds light, as fire does; 1 hides it, as ash does); **Forward Scattering** makes
  it shine when you look towards the light through it. **Preset**: **Default** (a new emitter as it
  starts), **Sparks**, **Flames**, **Embers**, **Dust Motes**, **Ash**, **Rain**, **Snow** set the look and the emitter's
  numbers together (Rain and Snow: turn the emitter upside down, Rotation X 180, and put it a dozen metres up; streaks
  thinner than about 3 cm vanish at a low rendering resolution). A campfire: three emitters on one object (or three Empties under it), Flames,
  Sparks and Embers. **Flipbook** (P5): drag a texture onto it for a picture instead of the round shape
  (a flame, a smoke puff, an explosion): a sheet of frames, **Columns** across and **Rows** down, played
  left to right then top to bottom, blended between frames. Its colour is multiplied by the particle's
  colour and Brightness (a white or grey sheet takes them as they are; a coloured one keeps its colours
  with Start and End Color white), its alpha is the shape. **Frame Rate** 0 plays the sheet once over
  each particle's life (a puff that grows and fades); above 0, that many frames a second, round again,
  each particle at its own frame with **Random Start**. **Rotation Variety** turns each picture at
  random (0: all upright, for flames). Softness and Stretch's round shape don't apply to a picture (a
  streak stretches it). Mirrors, glass and water show the picture too, facing what sees it.
- **Particles Soft** (P3), the other Shader: smoke, steam, dust clouds. Its particles aren't drawn as
  sprites but added to the fog as soft balls of smoke, thickest at the middle (**Density**: about 1
  lets you see through a metre of it, 10 hides what's behind half a metre), in their **Color**,
  growing from **Start Size** to **End Size**, fading in and out (**Fade In**, **Fade Out**). The
  fog's passes light them with every light (the sun, the sky, lamps, the flames' lights), shadow them
  by themselves (a plume's underside and far side dark) and draw them, with or without a Fog in the
  scene. Presets: **Default**, **Campfire Smoke**, **Steam**, **Dust Cloud**. The smoke is held in
  a volume of its own round where the smoke's emitters' particles can get (followed through their
  lifetime: up the plume and down the scene's Wind), with each axis's cells sized on their own: 96
  cells a side, about 10 to 25 cm a cell round one campfire, coarser the
  further apart the emitters are. It's drawn per pixel, each pixel's ray stepped through it about a
  cell at a time (at most 64 steps) up to what it shows, each pixel starting at its own place so
  the steps show as fine grain the denoiser smooths, not bands. Its light comes from the fog's grid
  (about 8 pixels across), so light and shadow inside it are soft.
  All the smoke in view shares one volume: about 20 MB of video memory, once, however many smoke
  emitters there are. Only within the grid's
  reach: a Fog's Max Distance (with no Fog, as far as the emitter needs, up to 150 m). A campfire: add a
  fourth emitter with Campfire Smoke; the sparks dim as they rise through it.
- **Particles Solid** (P4), the third Shader: debris, pebbles, leaves, chunks. Each particle is a copy
  of the mesh of the emitter's **Prefab** (drag a prefab onto the field; its first mesh, with its
  materials, is used), in the scene for real: lit, shadowed, seen in mirrors and through glass and
  water, and in the Reference renderer, as any object. **Size** (1: as the mesh is modelled), **Size
  Variety**, **Spin** (degrees a second; each piece turns about an axis of its own), **Shrink Out**
  (the share of its life, at the end, over which a piece shrinks away rather than vanishing),
  **Bounce** (0 stops dead, 0.8 a rubber ball) and **Friction** (0 skids on, 1 stops sliding at once).
  Pieces hit what's solid in the scene (the ground, rocks, buildings; not glass, water or cut-out
  leaves, nor each other), bounce, slide and settle where they come to rest (lying there, turned as
  they landed, until their Lifetime ends). Moving objects don't push them yet. Presets: **Default**,
  **Debris**, **Debris Burst** (a burst of 40 every 3 seconds), **Falling Leaves**. Up to 512 alive at once per emitter (Rate x Lifetime past that:
  fewer). Without a Prefab the emitter gives off nothing. Not yet: pieces from several meshes or a
  prefab's other meshes.
  Choosing another prefab, or another Rate or Lifetime that changes how many it keeps, makes the
  scene's instance list again (as adding an object does: a short pause in a very big scene).
- **What they are and aren't yet**: drawn over the finished image, before
  the post effects (so they bloom, and exposure and grading apply), hidden behind surfaces (and behind a mirror: one behind it stays hidden by it, 2026-11-01) and fading
  where they meet one, and dimmed by the fog and smoke in front of them. Lit ones take their light from the fog's grid (the same light the fog shows,
  worked out for the cells they're in, with or without a Fog in the scene; beyond the grid's reach
  the sun and the sky without shadows). Glowing ones light the scene through their Lights (above).
  Sharp ones cast no shadows; smoke shadows itself, the fog, and the ground and objects under it
  (the sun's light and the other lights' and the sky's dimmed through it, soft as the smoke is). Sharp ones show in mirrors, mirror-smooth surfaces and through glass and water (P6;
  Particles Sharp's **Reflected**, on by default: off, an emitter's particles are only seen directly,
  and cost nothing there); smoke shows in mirrors, mirror-smooth surfaces and glass and water's
  reflections too (2026-11-02), lit as the smoke the camera sees,
  and through glass and water, against a surface or the sky beyond (2026-11-03).
  **In the Reference renderer** (View > Reference Path Tracer) the particles stand still where they
  were (as moving materials do: no time passes there, so the picture can add up) and are traced for
  real: sharp ones seen as on screen (from the camera, and the Reflected ones in mirrors and through
  glass and water), their glow added, a lit one's colour lit by the sun and the lights with shadows
  and by bounce light, where real time takes the fog's grid's light; their Lights light the scene as
  in real time; solid ones are meshes in the scene as always; smoke (soft particles) is a medium the
  light goes through for real: scattering in it by its colour, lit and shadowed by everything,
  shadowing itself, the fog and the ground.
  The debug views don't draw particles.
- **Cost**: Stats' **Particles** group: **Particles (simulate)**, **Particles (draw)** and, with
  sharp emitters, **Particles (mirror shapes)** (their boxes for mirror rays; the rays' own cost is in
  Primary rays, G-buffer and Reflection layer, on the pixels showing a mirror, glass or water: View >
  Debug > Measurements > Particles Not in Mirrors to compare, smoke in mirrors included: its march
  along mirror rays, in the **Composite** row for mirrors and the **Reflection layer** row for glass,
  water and smooth surfaces, only where the reflection crosses the smoke's box). Each emitter
  keeps Rate x Lifetime particles alive; up to 262,144 in all (an emitter that doesn't fit isn't
  drawn, and the Console says so); one emitter up to 65,536. Large, overlapping sprites cost the
  most to draw (each covers many pixels). Lit particles add **Particles (mark fog cells)** and the
  fog's own rows (Fog: light and the rest): with a Fog in the scene, only the cells they're in that
  the fog skipped; with none, the fog's passes run for them alone (lighting only their cells, out to
  150 m). Emitters that only glow (Lit Color black) never start them. Emitters with Lights add
  **Particles (lights)** (writing their lights and the light list's power table each frame) and a
  little to every lighting pass per light. Soft particles add **Particles (smoke into fog)** (adding
  each puff to the cells of the smoke's volume it covers: big puffs in a small volume cost the most) and
  the march through it in the **Composite** row (only pixels whose ray crosses the smoke's box) and, like lit ones, the fog's rows; the fog's light pass also
  works out the smoke's shadow for every light sample (a few looks into the grid each) while there
  is smoke. **View > Debug > Measurements >
  No Particles** turns them all off to compare the frame time. Solid emitters add **Particles
  (solid)** (placing their pieces in the scene) and, while there are any, the **TLAS build** every
  frame (the scene's ray-tracing structure built again with them in it), and each piece costs about
  what a small object does in every ray pass; **No Solid Particles** (same menu) leaves them out of
  the scene to compare. Smoke's shadows on surfaces cost every light ray that crosses the smoke's
  box a few looks into it (in **Direct light**, **Bounce light** and **Reflection layer**; rays that miss
  the box only a box test); **No Smoke Shadows** (same menu) turns them off to compare.

## Game UI

A game's UI (its HUD, its menus) is made of objects, like the rest of the scene: in the Hierarchy,
with components in the Inspector, saved in the scene or in prefabs, undone with Ctrl+Z.

- **Hierarchy > Create > UI**: **Screen** makes the root of a UI (an Empty with a **Screen**);
  **Panel** and **Image** make an element (a **Rect** and a **Panel**, or a **Rect** and an
  **Image**, 300 by 200 points in the middle), **Text** one with a **Rect** at Fit and a **Text**
  saying "Text"; **Button**, **Toggle**, **Slider** and **Progress Bar** make a working control (a
  Button with its Panel and its words on it, "Button"; a Toggle a small rounded box; a Slider wide
  enough to grab; a Progress Bar an empty rounded bar); **Scroll View** makes a box whose contents
  scroll (a Panel 400 by 300 that stacks what's put under it in a column); all under the selected element or Screen; with none
  selected, under the scene's first Screen, or a new Screen made first (then two undo steps).
- **A Screen on a surface: a TV, a sign, a terminal.** A Screen's **Shows On** is **The Picture**
  (over the finished picture: a HUD, a menu) or **A Texture**. On a texture, the Screen is drawn
  into a texture that materials use, so it is part of the world: lit, shadowed, reflected, seen
  through glass, and with the texture as a material's **Emission Map** it glows and lights the room
  as any emissive surface does. To set one up: pick any texture asset as the Screen's **Texture**,
  and put the same texture in a material's **Base Color Map** (a printed sign) or **Emission Map**
  with an Emission colour and strength (a TV); put that material on a mesh. While the Screen is
  hidden or switched off, the texture's own picture shows (a TV that is off: make it a black or
  "no signal" image). **Width** and **Height**: the pixels it is drawn at (1024 by 576 at first;
  about 3 MB; match the shape of the surface's texture coordinates, or it shows stretched). The
  layout is still 1080 points tall, so text sized for a HUD is small on it: size a TV's text as if
  the TV filled the screen. **Background**: what is behind its elements (a texture has no
  see-through). **Redraw**: When It Changes (drawn again only on frames where what it shows
  changed: free while still), Every Frame, or So Many Times a Second (when it changed, no more
  often than that: a readout that ticks). Limits: the player can't click it (no pointer reaches
  it); colour slots only (not a normal or roughness map); a light's worth of it is one brightness
  a triangle, so a TV lights the room with its average colour, not its pattern; from very close
  it is as sharp as its pixels (on-picture UI is sharp at any size); a fast-changing one can
  smear for a few frames as the picture settles; several Screens on one texture are drawn
  together, at the first one's size. In the UI view every Screen shows, to be laid out there. Cost:
  the "UI on textures" row on the frames one is drawn again, nothing on the others (View > Debug >
  Measurements > No UI on Textures compares).
- **A Screen** lays out everything under it with a **Rect** over the whole screen, which is always
  1080 **points** tall and as wide as the screen's shape makes it (1920 at 16:9, 2560 at 21:9): a UI
  made at one resolution looks the same at another, and what's pinned to an edge keeps to it on an
  ultrawide. Its **Order** says which Screen draws on top. Switch a Screen off to hide all of it, an
  element to hide it and everything in it.
- **A Rect** sets an element's size, per axis: **Fixed** (a number of points), **Fit** (as big as
  what's in it: its children, or its picture at a point a pixel) or **Fill** (the room its parent
  leaves; in a row, shared by **Fill Weight**). Where it sits: **Pin Across** (Left, Centre, Right,
  or Stretch between both edges) and **Pin Down** (Top, Middle, Bottom, Stretch), each with its
  distance in from the pinned edge (**X**, **Y**; **Right** and **Bottom** for Stretch's other
  edge). An element can **Stack Children** in a **Row** or a **Column**, with a **Gap**, **Padding**,
  **Align** (Start, Centre, End, Spread) and **Align Across** (Start, Centre, End, Stretch), and
  **Wrap** onto more rows (an inventory grid). A stacked child is placed by the stack, unless it has
  **Ignore Parent's Stack** (a badge on a button's corner). Lower in the Hierarchy draws on top.
- **A Panel** is a rectangle: **Colour**, **Opacity**, **Corner Radius**, a **Border** inside its
  edge, a soft **Shadow** (Size, Offset down, Opacity). **An Image** is a picture (a texture asset):
  **Tint**, **Opacity**, **Keep Shape** (as big as fits at its own shape, or stretched to the Rect).
- **The controls** work while playing, with the pointer (the cursor free: `docs/code.md`, "The game UI
  from code"); code reads what the player did. Each is drawn with its element's Panel (its box), and
  everything under it goes with it (a Button's words fade and shrink with it):
  - **Button**: lighter while the pointer is over it (**Hover Lighten**), darker and a little
    smaller while pressed (**Press Darken**, **Press Scale**); a click is letting go over it after
    pressing on it. **Interactable** off: it can't be pressed and fades to **Disabled Opacity**.
  - **Toggle**: **On** shows a filled square in its box (**Mark Colour**); a click flips it.
  - **Slider**: **Value** from **Minimum** (left) to **Maximum** (right), **Whole Numbers** if
    asked; a thin track across its middle (**Track Colour**, **Track Thickness**) filled up to a
    round handle (**Fill Colour**, **Handle Colour**, **Handle Size**). Press anywhere on it and drag;
    it follows the pointer until let go, wherever the pointer goes.
  - **Progress Bar**: its Panel the empty bar, filled **Value** (0 to 1) of the way in its
    **Direction** (**Fill Colour**). Set from code.
  - **Scroll View**: its children are its contents (stack them in its Rect, usually a Column);
    where they are bigger than its Rect they scroll, and what is outside its Rect isn't drawn (cut
    at its Panel's rounded corners, inside its border). **Direction**: Up and Down, Left and Right,
    or Both. **Position** is how far it is scrolled, in points; drag it while editing to look
    through the contents (the UI view shows them cut as in play). While playing: the mouse wheel
    over it (**Wheel Speed**, points a step), dragging its bar's handle (or pressing the bar beside
    it), the right stick, Page Up and Page Down (most of a view), Home and End. **Movement**:
    Glide (it eases to where it was sent, in about a tenth of a second) or Jump. **At Its Ends**:
    Spring (pushed past an end it stretches a little and eases back, about a third of a second) or Stop. **Scrollbar**:
    Always, When Needed (only when the contents don't fit), While Scrolling (it fades out a moment
    after) or Never; **Bar Thickness**, **Bar Colour**, **Handle Colour**. Moving focus with the
    keys or a controller to a control out of sight scrolls it into view; holding a direction keeps
    stepping (below). A control scrolled out of
    sight can't be hovered or clicked. One Scroll View can sit inside another: the wheel scrolls
    the innermost one under the pointer that has somewhere to go. Rows out of sight aren't drawn
    and their words aren't laid out; they are still placed each frame, so a list of many hundreds
    of rows costs layout time (the Stats panel's UI rows); long lists made cheap come with the
    next UI step.
  - **Text Field** (Create > UI > Text Field: a Panel, a Text and the field): a line the player
    types into while playing. What is typed shows in the font, size and colour of the **Text** on
    the same object (that Text's own words aren't shown), inside the Rect's Padding X, in the middle
    of the box with the Text's Align Down at Middle. **Text**: what it holds. **Placeholder**: shown
    faint while it holds nothing. **Max Length** (up to 63; plain letters count one each, accented
    ones two, other scripts up to four). **Takes**: Anything, Whole Number or Number.
    **Selection Colour**. Typing starts with a click on it (the caret goes where clicked; drag to
    select) or with Enter or A while it has focus (all of it selected, so typing replaces it), and
    ends with Enter (code sees it Submitted), Esc (what it held is put back) or a click elsewhere
    (what was typed is kept). While typing: the arrows, Home and End move the caret, with Ctrl a
    word at a time, with Shift selecting; Backspace and Delete; Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V. A
    text longer than the box scrolls to keep the caret in sight. While a field is typed into, the
    game's code doesn't see the keyboard. One line only; no typing with a controller (there is no
    on-screen keyboard); languages typed through an input method window (Chinese, Japanese, Korean)
    aren't supported yet.
  - **Follow in World** (Add Component, on any element under a Screen): the element, with all
    under it, is moved each frame to where a place in the world shows in the picture: a name or a
    health bar over a character, a prompt over a door, a marker for where to go. **Follows**: the
    object it stays over (drag one in); empty, it stays over **Position**, which code sets.
    **Offset**: metres added along the world's axes (0, 2, 0: over a head). **Sits On Its**
    Bottom, Centre or Top: which part of the element is put on the place. **Out of the Picture**:
    Hide, or Stay at the Edge (it waits at the picture's edge on the side to turn towards, behind
    the camera too, **Edge Margin** points in). **Hide Beyond**: hidden further than this from the
    camera (0: never), fading over the **Fade Over** metres before it. It is flat UI over the
    picture: not lit, the same size at any distance, and not hidden by a wall in front of the
    place. Its Rect gives its size; where the Rect puts it only matters in the UI view, which has
    no camera and shows it where it is laid out, to be edited (give it Ignore Parent's Stack under
    a stacking parent). In the Scene view and in play it follows. Hidden, it can't be clicked. The
    cost is a few multiplications an element; hundreds are fine.
  - **List** (Create > UI > List makes a Scroll View with one): a long list whose rows are made
    only while in view. **Row Prefab**: what each row is (a prefab with a Rect at its top).
    **Row Height** and **Gap**: every row is the same height, which is what lets the rows out of
    view not exist. **Count**: how many items; the game's code sets it and fills each row in
    (`docs/code.md`, "A long list"). While editing it shows no rows (they are made while playing);
    its scrollbar shows how long it will be at its Count. A list of 10,000 costs what a list of 15
    does. Each row is placed across the list, inside its padding, out of the stack. A **List Row**
    is what the List puts on each row (which item it shows): nothing to add by hand.
  - Toggles and Sliders are lighter while hovered and darker while pressed too, and fade when not
    interactable. Every change of look eases over a tenth of a second (a Toggle's mark grows in as it
    fades in; the focus ring fades), except pressing, which shows at once. The pointer reaches the topmost thing drawn under it: a Panel over a Button hides
    the Button from it; a Rect with nothing drawn (a Stack) lets it through.
  - **Keys and controllers**, while the cursor is free: the arrows, the d-pad or a flick of the left
    stick move focus to the nearest control that way (the first press picks the top-left one); Enter
    or A clicks a Button or flips a Toggle, and it looks pressed while the key is down; a focused Slider moves a tenth of its range with left and
    right (one step with Whole Numbers). The focused control is lighter, with a light ring round it,
    until the pointer moves; clicking a control focuses it. Focus stays on the topmost Screen that has
    controls.
- **A Text** is words, drawn over the element's Panel and Image: **Text** (a box as tall as its lines,
  3 to 12 then it scrolls; Enter starts a new line; saved as you type, the whole edit one undo step), **Font** (a `.ttf` or `.otf` file in the project, or None for Inter, the
  engine's own), **Size** (the font's height in points), **Colour**, **Opacity**, **Align** (Left,
  Centre, Right: each line across the Rect), **Align Down** (Top, Middle, Bottom: the text down a
  taller Rect), **Wrap** (broken into lines at spaces to fit the Rect's width; off, one line for each
  line typed) and **Line Spacing**. With the Rect's size at **Fit** it is as big as its text (wrapped,
  as wide as its parent allows, then taller); at Fixed, text that doesn't fit runs past its edge.
  Letters are drawn from distance shapes, so text stays sharp at any size and on any screen: big
  titles too. Any language the font has letters for is placed by the font's own rules (kerning,
  joined letters); right-to-left text isn't laid out right to left yet. A font that can't be read is
  said once in the Console and drawn in Inter instead.
  - **Marks** inside the text style part of it: `<b>bold</b>`, `<i>italic</i>`,
    `<color=#ffcc00>a colour</color>` (`#rgb`, `#rgba`, `#rrggbb` or `#rrggbbaa`; `colour` works
    too), `<size=48>points</size>` or `<size=150%>times its Size</size>`, and `<br>` for a new line.
    They nest, and work in capitals too; anything else in angle brackets (`a < b`) is drawn as
    written. Bold and italic are made from any font (the letters thickened, or slanted), so no bold
    font file is needed. A line with bigger letters is as tall as they are.
  - **Shrink to Fit**: smaller until it fits its Rect (with Wrap, broken into lines first), never
    below **Smallest Size** (past that it runs past the Rect). For a Rect of a set size; at Fit the
    Rect grows to the text instead.
  - **Outline** (points; 0 none) and **Outline Colour**: a line round every letter, at most 8% of the
    text's size.
  - **Shadow**: a soft copy of the text behind it (its outline too), in **Shadow Colour** and
    **Shadow Opacity**, moved **Shadow Across** and **Shadow Down** (points), its edge spread over
    **Shadow Softness** (up to about a fifth of the text's size, less any outline).
  - Each Text is laid out again only when its words, font, size or Rect change: a HUD that doesn't
    change costs next to nothing a frame.
- UI objects have no **Transform** in the Inspector and no gizmo in the Scene: their Rect places them.

### A Theme: shared colours, numbers and fonts

A **Theme** (Explorer > right-click > **Create > Theme**: a `.theme` file) is a short list of **named
values**: colours (Accent, Button, Control, Panel, Border, Text, Mark, Track), numbers (Body Size,
Button Text Size, Title Size, Corners) and fonts (Body Font). A new Theme's values are exactly what
Create > UI makes, so choosing it on a control just made changes nothing until you restyle the Theme. Any colour, number or font field of a UI
component (a Panel's Colour, a Slider's Fill Colour, a Text's Font or Size) can be **linked** to one.

**The Theme list** at the top of the Inspector, on any object with UI components of its own (a Button, a
Toggle, a Slider, a Text, a Panel), is the quick way: **None** (the default: its own values) or a Theme
from the project. Choosing a Theme links every one of the object's fields that has a place in it:
a Panel's Colour to **Button** on a Button, **Control** on a Toggle or Progress Bar, **Panel** on its
own; Border Colour to **Border**; Corner Radius to **Corners** on a control (a Panel on its own keeps its
corners); Text's Colour and Font to **Text** and **Body Font**, its Size to **Button Text Size** on a
Button, **Body Size** otherwise; a Toggle's Mark to **Mark**; a Slider's Track, Fill and Handle to
**Track**, **Accent**, **Mark**; a Progress Bar's Fill to **Accent** (a Theme without one of them leaves
that field as it is; renaming a value keeps it in its place). One undo step.
**None** unlinks them all, keeping the values. It themes only that object's own components: a menu's
parent doesn't theme what's inside it, each object chooses for itself. The list shows **Mixed** when the
fields are linked to more than one Theme, or only some of them are.

One field on its own: right-click it > **Link to Theme** > the theme > the value (for a value outside
those places: a red Warning on one label). A linked field shows the value's
name in a box instead of its own editor; it follows the Theme, so changing Accent in the Theme changes
every field linked to it, in every prefab and scene, at once. Click the box to open the Theme; its dot
picks another value; right-click > **Unlink (keep the value)** makes the field its own again, keeping
the value it showed.

- **What looks alike goes in a prefab, what's shared across kinds in the Theme.** A "Primary Button"
  is a prefab (edit it, every copy changes); the accent colour its Panel, the Sliders' fill and the
  headers' text all use is a Theme value.
- In the Theme's Inspector: each value's editor; right-click a name to **Rename** it (links keep
  pointing at it) or **Remove** it (fields linked to it keep the value they had); **+ Colour**, **+
  Number**, **+ Font** add one. Each change is one undo step.
- A link is saved beside the field in the scene or prefab (`"colour@theme": "<theme GUID>/<value id>"`);
  an instance can link a field its prefab doesn't, or unlink one its prefab links. A number is kept to
  the field's range (Title Size linked to an Opacity reads as 1). A value removed, or a Theme deleted:
  the field uses its own value.
- While playing, code that sets a linked field keeps what it set until Stop.
- Costs nothing while the game runs: a link is read when the scene loads and when the Theme changes.
- **Where the UI shows**: in a game, and in the editor while playing; while editing, only in the **UI
  view** (U), which is the one switch for it. Looking through a Camera shows the plain shot; press U while
  looking through it to see the shot with its UI over it.

### The UI view

**U**, **UI** in the Scene toolbar (after Scatter), or **Arrange in the UI View** at the top of the
Inspector when a UI object is selected, shows the Screens laid out for a screen
shape inside the Scene panel, the rest dimmed: pick the shape next to the button (16:9, 16:10, 21:9,
32:9, 4:3). U again, or the button, goes back to the scene.

| Do | How |
| --- | --- |
| Select an element | click it (the topmost under the cursor); Shift+click adds or takes away; click empty space for none |
| Move it | drag it: its pins' distances change (an element pinned to the right keeps to the right). Its edges and centre snap to its parent's and its neighbours' within 6 pixels, a pink line showing which; hold **Alt** not to snap |
| Resize it | drag one of the selected element's eight handles: its size becomes Fixed at what you drag it to; hold **Shift** to keep its shape (a corner: the further pull wins; an edge: the other way follows, about the middle) |

An element placed by its parent's stack can't be dragged (a note says so): reorder it in the
Hierarchy, or tick its Rect's Ignore Parent's Stack. Its handles still resize it. Every drag is one
undo step, an edit of the Rect's fields like the Inspector's (an override on an instance of a prefab).

## Play mode

**Play** in the middle of the Scene panel's toolbar, or **Ctrl+P** from anywhere, plays the scene
in the Scene panel (there is no separate game view): the project's systems run every frame
(`docs/code.md`). The game is seen through its switched-on Camera ("Physics" above), or without one
through the editor's camera as it was. Play mode doesn't fly the camera: the Fly tool does that.
The scene can't be saved while playing (the game's changes, its singletons, would be saved into it);
closing the editor while playing stops the game first, so the unsaved-changes prompt's **Save** saves
the scene as it was before Play.

| Action | Input |
| --- | --- |
| Give the game the keys and mouse | the cursor free (as play starts): click the Scene (keys while it has focus, the mouse while the pointer is over it); locked by the game: Play takes them, and after Esc a click in the Scene |
| Work in the editor while playing | the cursor free: click another panel; locked: Esc first |
| Stop | Ctrl+P or the Stop button |

- **The cursor is the game's** (`ray::Input::SetCursor`, `docs/code.md`): free as play starts, the
  pointer shown and moving over the Scene (menus; a game played with a pointer), or locked, hidden
  and held for looking around, as the Fly tool has it. A game that looks with the mouse locks it as
  it starts. With it free, Esc is the game's too (its own pause menu).

- While playing, the Scene panel has an accent-coloured frame (and no text over it: 2026-11-03); the tool buttons are greyed out, and
  there are no gizmos, no selection outline, no brushes and no Scene editing keys (Delete, F,
  Q/W/E/R and the rest). While the game has the keys, every key goes to it; only Ctrl+P reaches
  the editor.
- **What the game's code draws** to show what it does (`ray::Debug`: lines, spheres, boxes and words,
  `docs/code.md`) is drawn over the Scene panel while playing, on top of everything, and goes on Stop.
  A game build draws none of it.
- An **Aspect Ratio**'s bars aren't part of the game's picture: the pointer over a bar isn't over the
  picture (`ray::Input::Pointer` gives { -1, -1 }, and the game's UI isn't hovered), and pixels count from
  the picture's own top-left.
- **Game controllers** are the game's the whole time it plays, the mouse captured or not (they
  can't type into a panel), so you can play with a controller and still click around the editor.
  Plug one in at any time; nothing to set up.
- **Code with errors**: while the project's code doesn't build, its errors are only listed in the
  Console (no box to click away while writing it); pressing Play then says the code has errors and
  doesn't start (2026-11-03). Play starts once a build succeeds.
- **Stop puts back everything the project's code changed**: every object where it was, every
  component as the scene has it. The game changes only the running copy, never the scene itself
  (what is saved).
- **The Inspector changes the running game while playing** (since 2026-11-25), never the scene:
  select an object in the Hierarchy and change its **Transform** (drag or type its Position, Rotation
  and Scale: it moves in the game, a Rigidbody or Character with it) or a component's fields, and the
  game goes on with the new values. **Stop puts every one of these changes back**, with everything
  the game itself changed; there is no undo step for them. To keep a value, note it (or right-click >
  **Copy Value**), press Stop, and set it again (**Paste Value**).
  - It shows **what the game has now**: a value the game's code changes is seen changing.
  - **What can be changed**: every field of a project's component except an object reference, and of
    the engine's components the fields a project's code can change (`docs/code.md`, "The engine's
    components"): a light's Intensity and Colour, Fog, Post Effects, a Particle Emitter's settings, a
    Rigidbody's Mass. **Greyed out** (the scene's: press Stop first): assets (a mesh, materials,
    textures, a shader and its settings), lists, fields linked to a Theme, a Collider's and a
    Character's shape and an Animator's fields (made when Play starts), the name, the Active
    checkbox, the prefab, Add Component, and the header menus (Remove, Revert, Paste Values).
  - With several selected, a change goes to each, from where the game has each now.
  - The Scene's gizmos stay off while playing (the Scene panel is the game's screen: its clicks are
    the game's); move things with the Transform's numbers.
- **The scene itself can't be edited while playing**: creating, deleting, renaming, undo, redo and
  saving are refused with a note in the Console ("press Stop first"). Selecting, the Hierarchy's
  tree, the Explorer and the Console still work.
- Objects the game spawns show in the Hierarchy while playing, and objects it destroys leave it;
  Stop puts the Hierarchy back as it was.
- **The game can load another of its scenes** (`ray::Scene::Load` in its code, `docs/code.md`):
  the Scene panel switches to it and the game goes on there; the Hierarchy shows it. Stop goes
  back to the scene you pressed Play in, with its unsaved changes, terrain sculpting, undo history
  and the editor's camera as they were. Which scenes it can load: File > Build Settings ("Build
  Settings" below).
- Play is greyed out with no scene open and in prefab edit mode; opening a prefab stops play.
  Opening another scene waits for Stop (the Console says so). The window losing focus (Alt+Tab)
  frees the mouse.

## Build Settings

**File > Build Settings...** has five tabs (since 2026-11-19): **Build** (the game's Name and Icon, the
folder and Build Game), **Scenes**, **Always Loaded**, **Graphics** and **Audio**, each described below.

The **Scenes** tab lists **the game's scenes**, in order: the game opens on the first
("opens first"), and its code loads the others by name, `ray::Scene::Load("Cave")`. Saved in the
project's `Project.json` at once (`docs/assets.md`); not part of the scene's undo history.

- **Drag scenes from the Explorer** onto the list to add them, or **Add Open Scene**. Each row:
  its number, its name (the file's, which `Load` uses) and path, **Up**, **Down**, **Remove**.
- A scene listed but deleted shows as **Missing**; remove it.
- Two listed scenes with the same name: a warning (`Load` takes the first; load the other by its
  path in Assets, `"Old/Cave"`).
- With no scenes listed (a project made before 2026-10-26), playing in the editor can load any
  scene in the project. A new project starts with its SampleScene listed.
- **Always Loaded** (its tab): prefabs made once when the game starts, and whenever Play is
  pressed in the editor (whatever scene is open), kept through every scene load and never placed
  in a scene. **This is how to make a singleton**: a game manager, music, a fader (`docs/code.md`,
  "A game manager"). Drag prefabs onto it from the Explorer; Up, Down and Remove as above. While
  playing they show in the Hierarchy; Stop takes them away.
- **Playing the game outside the editor**: `RayPlayer.exe --project <folder>` (beside the
  editor; README, "Playing a game outside the editor") opens on the first scene here, with the
  always-loaded prefabs, full screen.
- **Build** tab, first the game's **Name** (its program's file name, `<Name>.exe`, and its window's title;
  empty: the project's name) and **Icon** (drag a PNG, JPG, TGA or BMP picture from the Explorer;
  square and at least 256 x 256 pixels looks best; **Clear** goes back to the engine's icon).
  Saved in `Project.json`. Then **Credits**: which assets the game's credits name, **Every asset
  license** (the default) or **Only those asking for attribution**, and **Report...** (File > License
  Report). See "License report and credits".
- **Graphics** (its tab): the game's graphics settings the first time a player starts it: **Display** (Full
  screen or Windowed), **Vsync**, **Resolution Scale** (50% to 100%), **Resolution** (Native, Quality,
  Balanced, Performance), **Bounces** (0 to 4; 0 is direct light only), **Light Picking** (2 to 32 in five stops), **Fog Quality** (for every Fog whose Quality is Global) and **Texture Quality**
  (Full, Half, Quarter: the textures' size in video memory); their
  tooltips give the memory each takes. After that,
  the player's own: the game's code changes them with `ray::Graphics::Set` (`docs/code.md`, "Settings
  keys, and quitting"); the engine shows no settings menu or pause menu of its own in a game.
  Saved in `Project.json` (`graphics`).
- **Audio** (its tab; sound S3b): how the game's sound is mixed, heard at once (while playing too, so a
  compressor can be set by ear). Saved in `Project.json` (`audio`).
  - **Music Crossfade**: seconds `ray::Sound::PlayMusic` takes from one track to the next when the code
    gives none (1 by default; StopMusic's fade too).
  - **Compression Quality** (0 to 10, 5 by default): the Ogg Vorbis quality of every sound a built
    game compresses (each sound's Compress). 5 is about 160 kbit/s for stereo; 3, about 112, for a
    smaller game (`docs/assets.md`, Sounds).
  - **Limiter** (on, by default) and its **Ceiling** (-1 dB): on Master, nothing goes out louder than
    the ceiling however many loud sounds play at once, so the mix never clips. Peaks are turned down
    the instant they'd pass it and let back up over a tenth of a second.
  - **Each bus** (Master, Music, Ambience, Effects, Voice, UI, then the project's own), folded under
    its name, with what it does beside it: its **Volume** (what a player starts with, 100% unless set,
    with its dB beside; after that the player's own, `ray::Sound::SetBusVolume`, remembered), its
    **Loudness Target** (LUFS, -40 to -6, -18 by default: where its sounds marked Normalize play), a **Compressor** (on: **Threshold** in dB, **Ratio**,
    **Attack** and **Release** in milliseconds, **Makeup** in dB; above the threshold the level rises
    only 1/ratio as fast, evening out voices recorded on different microphones) and **Ducked By**
    (another bus: while anything plays on it, this one drops to **Duck To**, in dB, over **Duck Down**
    seconds, and comes back over **Duck Back**: Music ducked by Voice drops under dialogue, with no
    code).
  - **Add Bus**: a bus of the project's own (**Name**, and **Feeds**: which of the six it plays into,
    so it's also turned up, down, faded and paused with that one: Footsteps into Effects). Code names
    it by its name; a Sound Source picks it with Bus: The Project's and its Own Bus. **Remove Bus**
    under it. Renaming one carries any duck by it along; its sounds playing stop.
  - Cost: on the mixing thread, not the frame: each bus's compressor and limiter a few multiplications
    a sample, about one more sound playing.
- **Build**: the **Folder** to build the game into (**Browse...**; remembered for you on this
  computer, in `UserSettings/GameBuild.txt`; at first a folder beside the project, "<project>
  Build") and **Build Game**. The build runs in the background, the editor usable meanwhile, its
  messages in the box below; then **Play** starts the built game and **Show in Explorer** shows its
  folder. On a Mac the game is one app, `<Game name>.app`. The README's "Building a game" lists what the folder holds. Build Game waits while the
  editor compiles shaders, needs at least one scene in the list, and refuses a folder inside the
  project or one with other files in it (a folder built into before is fine). With unsaved changes
  it says so (the game gets the files as last saved) and offers **Save**.
- While the shaders compile, the box says how far each graphics API has got, every tenth, with the
  seconds so far.
- **File > Build Game** builds again into that folder, opening Build Settings to show it.
- Later: scenes in a faster binary form in the pack, if measuring
  shows they matter.

## Gizmos

- Axis colours: X red, Y green, Z blue.
- A drag moves, turns or scales **every selected instance**, from where each was when the drag
  began: moving shifts them all by the same amount; rotating turns them about the handle (each also
  turns in place); scaling multiplies each one's own scale and spreads their positions from the
  handle. One drag is one undo step, named after the tool ("Rotate 3 instances").
- The handle sits at the active (last selected) instance's pivot, or with Z at the centre of the
  selection's bounds. Local (X toggles) turns it like the active instance; the scale handle is
  always local.
- Rotation stays in the Euler degrees the scene file holds, picking among equivalent angles the one
  nearest to what the instance had, so values keep counting past 180 rather than flipping.
- While the mouse is on a handle, clicks go to the gizmo rather than selecting.
- Moving is smooth even with many instances selected: only the instances that moved are updated on
  the GPU, the renderer keeps its history (no restart of the renderer's history or the denoiser), and moving
  surfaces have motion vectors. Exception: an override that changes a mesh or material redraws the
  scene's render meshes, which restarts history once.
- **Surface snapping**: hold **Ctrl+Shift while dragging the move handle** and the handle's point
  (the active instance's pivot, or the selection's centre with Z) goes onto the surface under the
  cursor; the rest of the selection keeps its place relative to it. The ray traces what is drawn
  (the renderer's own acceleration structure), so it needs no colliders, and it passes through the
  selection itself. Let go of the keys to go back to the ordinary drag. One undo step, as any move.
- Not yet available: V vertex snapping; a grid and grid snapping; snap increments in a settings
  window.

## Scatter brush

Paints prefabs onto surfaces: rocks, plants, debris. **B**, or the Scene toolbar's **Scatter**
button, switches it on; Q, W, E or R go back to the other tools. Its settings are in the **Scatter**
panel, which opens as a tab beside the Inspector while the brush is on.
- **Left-drag in the Scene paints**: a circle shows the brush on the surface under the cursor (its
  size on screen follows the distance). Each dab sends 96 rays through the circle and places
  instances where they meet surfaces, **filling the circle up to the Density** (instances per
  square metre) and keeping them at least **Spacing** apart, so painting over a full spot adds
  nothing, and holding still fills a spot. Rays that land on instances of the brush's own prefabs
  are skipped (no rocks on rocks). Camera controls (right, middle, Alt) work as usual.
- **Shift+drag erases**: instances of the listed prefabs (only those) inside the circle go. The
  circle turns red.
- **Prefabs**: drop prefabs from the Explorer on the panel's list, or **Add Prefab...**; each
  instance is one of them, picked at random; **x** takes one off.
- **Radius** (also [ and ]), **Density**, **Spacing**, **Scale** (a random size between two
  values), **Random Turn** (about the up axis) and **Align to Surface** (up along the surface's
  normal, so rocks on a slope lean with it; off: upright).
- **Where they go**: into the selected Empty, if an Empty is selected when the stroke starts (the
  panel says where); otherwise the top level. Select an Empty (Ctrl+Shift+N makes one) to keep a
  scatter together.
- **Each stroke is one undo step**, paint and erase alike; redo brings back the same instances.
- Not in prefab edit mode (the scene only). The settings last until the editor closes.
- Not yet available: weights per prefab, painting along a normal limit (no rocks on cliffs), a
  falloff, and saving brush presets.

## Switching and moving terrain and water

Switching a **Terrain** or **Water** on or off (its checkbox, or the object's active checkbox), or
moving a Terrain or an Ocean up and down (the gizmo, or its Position Y), takes effect at once, while
you drag: its tiles are hidden, shown or moved, nothing is made again. One switched off keeps its place
on the graphics card, ready to show. Changing a Terrain's size or resolution, or a Water's Mode, Shader,
or a Plane's place, turn or size, makes its tiles again (a second or two, once the change has held for
a quarter of a second). Grass and trees fill in from the camera outwards, a few each frame, so the
editor stays smooth while they appear.

## Sculpting a terrain

The terrain tools are in the **Terrain** component in the Inspector (one Terrain selected; not in
prefab edit mode). A row of modes above its fields, **Sculpt**, **Paint**, **Grass** and **Trees**
("Trees" below), picks one and switches the brush on. In Sculpt mode a second row picks its tool
(Raise / Lower, Smooth, Flatten, Set Height; Sculpt comes back to the last one used). Clicking the
lit button again, pressing Q, W, E or R, or selecting something else switches it off.
- **Raise / Lower**: the ground rises under the brush, most in the middle; **Shift** lowers it (the
  circle turns red). At Strength 1 it moves a quarter of the brush's radius a second.
- **Smooth**: each point moves towards the average of its neighbours (bumps and creases soften).
- **Flatten**: the ground is pulled towards the height under the brush where the stroke began.
- **Set Height**: the ground is pulled towards **Height** (metres above the Terrain's position).
- **Paint**: paints the chosen **Layer** by hand, on top of its rules. Painting a layer raises it
  and lowers the layers above it, so it shows under the brush even where a layer above would cover
  it (painting the first layer only lowers the others). **Shift** paints the layer away (the circle
  turns red); **Ctrl** takes every layer's painting back towards none, the rules alone (the circle
  turns grey). At Strength 1 a layer is painted fully in about half a second. The layer is kept by
  its `id`, so reordering the Layers list keeps it chosen and keeps its painting. Painting needs at
  least two layers. It is as fine as the Splat Resolution (half a metre at 2048 over 1 km). Only the
  painted layers' weight textures are sent to the GPU again; the rules aren't re-run. Saved in the
  terrain's data file, as sculpting is.
- **Grass**: paints the chosen **Grass** type's density by hand, on top of its rules: more grass
  under the brush, up to its Density (even where its rules say none); **Shift** less (none at full
  strength, even where its rules say everywhere); **Ctrl** back to the rules alone. Kept by the
  type's `id`. As fine as the Terrain's **Detail Resolution** (1 m at 1024 over 1 km). The grass
  under the brush grows again as you paint. Saved in the terrain's data file, as sculpting is.
- **Brush Size** (the radius, 0.5 to 500 m; also [ and ]), **Strength** (how fast, while held),
  **Falloff** (how much of the radius softens towards the edge: 0 a hard edge, 1 soft from the
  middle). They last until the editor closes.
- **Left-drag in the Scene sculpts**: a circle lies on the ground under the cursor; the brush works
  every frame while held, by the time held (so it feels the same at any frame rate). Camera
  controls (right, middle, Alt) work as usual. The ground under the cursor is found on the CPU from
  the terrain's heights, so the brush never waits for the GPU.
- **Each stroke is one undo step.** Only the tiles under the brush are rebuilt (their vertices and
  ray tracing structures), between frames.
- The sculpting is a change on top of the terrain's height steps: changing a step or its heightmap
  later keeps the sculpting on top. It is saved with the scene (Ctrl+S), in the terrain's data file
  beside it (`docs/assets.md`, "Terrain").
- A terrain's first stroke gives it data of its own (its `data` field is set, in the same undo
  step), and so does the first stroke on a duplicate: sculpting one terrain never changes another.
- Not yet available: a brush shape from a texture, a pressure-sensitive pen, a smoothing paint
  tool.

## Trees

A Terrain's **Trees** list is edited like its Grass. Each tree type has:
- **Enabled**, a **Name**
- a **Prefab** (your tree, with Tree Bark and Tree Leaves to sway)
- a **Spacing** (metres between trees where the rules say fully yes: the terrain is cut into
  squares this size, each holding at most one tree)
- a **Seed**, **Min** and **Max Scale**, **Follow Slope** (0 upright, the default)
- **Rules** (as grass's, with Layer).

Every tree stands at any distance (shadows and outlines far away). A tree's spot never moves when
rules change or the ground is sculpted; the rules only decide whether it stands. Changing Spacing or
Seed picks new spots. Stats shows "Terrain trees: N standing, M instances kept".

**Trees mode**, beside Sculpt, Paint and Grass: pick a **Tree** type and drag in the Scene.
- **Drag** places trees of that type under the brush, wherever (rules or not), each at least most of
  its Spacing from every other tree; held longer (and at higher Strength) the brush fills in. A
  click places one or two (a small brush places one).
- **Shift** erases the trees under the brush, the rules' and the placed: an erased rule tree stays
  gone whatever the rules do later (it's that type's square that is erased: changing Spacing or
  Seed erases other trees instead).
- **Ctrl** takes the circle back to the rules alone (erased trees return, placed ones go).
- A stroke is one undo step; saved in the terrain's data file with its sculpting and painting.
  Placed trees follow the ground when it's sculpted.

## Grass and Detail Distance

A Terrain's **Grass** list is edited like its Layers: **Add Grass**, then each entry is a foldout
with Up, Down and Remove. A grass type has:
- **Enabled** (off removes its clumps, keeping its settings: to compare, or to see its cost; off
  costs nothing, as if the type weren't there)
- a **Name**
- a **Prefab** (drop one from the Explorer, or pick it: every mesh in it with its Materials grows,
  wind and all)
- a **Density** in clumps per square metre where its rules say fully yes
- a **Seed** (**New** picks another scatter)
- **Min** and **Max Scale**
- **Follow Slope** (0 upright, 1 leaning with the ground)
- **Rules**: the same filters as a layer's plus **Layer**, whose Layer field lists the terrain's
  layers by name (kept by id, so renaming or reordering layers keeps it). A type with no rules
  grows everywhere.

The Terrain's **Detail Distance** (300 m) is how far from the camera grass grows; it thins over the
last 30%. Past **Thin From** (100 m) it thins as the square of the distance, each clump widening
(never taller) to keep the ground covered, up to **Widen Up To** (3x); so far grass costs a
fraction of near grass (Widen Up To 1 turns that off).

- Changes show as you drag (rules and numbers remake the grass at most ten times a second);
  choosing another prefab, or adding, removing or reordering types, uploads the scene again.
- Sculpting, a height step change and painting a layer that a Layer rule reads regrow the grass
  where they changed.
- Clicking a clump selects its Terrain. The grass is the engine's, never saved; only the fields
  are.
- The instances are kept as the camera moves (shown ones moved, hidden ones scaled to nothing).
  Adding or removing them rebuilds the GPU scene's whole list (a hitch of 20 ms or more in a large
  field), so a type keeps half again as many as it uses: when it needs more, it grows to that, and
  only when more than twice as many are kept as show for two seconds (back from a long Detail
  Distance) are the extra removed, again keeping half again as many. A type switched off
  (or with no prefab) has all of its instances removed at once.
- Clumps and trees are placed straight into the ray tracing list, not through their objects'
  Transforms (about a tenth of the CPU time: 15,000 in about 1 ms).
- While the camera travels, clumps come and go every frame at the far, thinned edge. Each change
  makes the ray tracing structure be built again (Stats: TLAS build, about 1.5 ms in a large grass
  field) instead of refitted, so while you fly it's built most frames. View > Debug > Measurements >
  Stream Grass in Steps updates them four times a second instead: far fewer builds, but the edge
  visibly steps.
- Cost: without thinning, about π x Detail Distance² x Density clumps per type (80 m at 2 /m²:
  about 40,000), each one a ray tracing instance. Only clumps nearer than the Wind's **Sway
  Distance** (60 m) lean with the wind, which keeps Stats' Lean row small however far grass grows. Stats shows
  "Terrain grass: N clumps showing, M instances kept". A terrain keeps at most 3 million clumps;
  past that the grass ends short of the Detail Distance, with a warning in the Console.

## Hierarchy

- **A tree**: the top-level instances in the scene file's order. A row with children has an arrow,
  **closed by default** (so 100,000 walls are still 100,000 rows); open, it lists the prefab's own
  parts first (a wall's torch, in the prefab's order), then the instances placed inside it in the
  scene. Click the arrow (or Right and Left with the row selected) to open or close; selecting
  something in the Scene opens the rows above it and scrolls to it. An instance hung under a prefab
  instance by the scene (a banner on a wall) shows a faint "+" after its name, marking it as added;
  an Empty's contents don't.
- **Icons**: each row starts with the icon of its first component (in the Inspector's order) that
  has one, white on an Empty and blue on a prefab instance (whose name is blue too):
  - Static Mesh a wireframe box, Camera a video camera;
  - Directional Light a sun, Point Light a light bulb, Spot Light a flashlight;
  - Sky, Clouds, Fog and Wind (the Atmosphere group) all a cloud (one object usually holds them all), and so a Volume, Water waves, Terrain a
    mountain;
  - Particle Emitter a flame, Decal a sticker; Sound Source a speaker, Sound Listener an ear;
  - every post effect sliders, every UI component a screen with a pointer;
  - Character a person, Animator a clapperboard, Socket a plug, Blend Shapes a person;
  - your own code's components a code file.
  
  Materials, Collider and Rigidbody have none: they're never alone on an object, so what's with them
  shows (a Static Mesh's box). An Empty's components are listed Static Mesh and Materials first, as
  a prefab's are. A prefab instance doesn't count its Static Mesh; with nothing else it shows the
  prefab icon (stacked boxes), as prefabs do in the Explorer. An Empty with only a Transform shows a
  group (a dashed frame round two boxes) when things hang under it, else a frame's corners (a
  marker: a spawn point, a pivot). Adding or removing a component changes the icon at once.
- **Text colour**: prefab instances and their parts in light prefab blue, Empties white, instances
  of a missing prefab yellow; a selected row's text is white; switched-off rows are the same colour,
  dimmed. Prefab files in the Explorer are the same blue (white while selected; 2026-11-03:
  names in colour rather than preview pictures, which would need thousands of cached images).
- **Parts of a prefab** (the wall's torch) can be selected, inspected, overridden, moved and
  switched off, but not deleted, duplicated or moved out of their instance: those menu items are
  greyed and the Delete key says so in the Console. Their tooltip says so too.
- **Drag rows onto a row to put them inside it**: a box shows on the row; they keep their place in
  the world. The top or bottom quarter of a row puts them beside it instead, as siblings at that
  spot (a line shows where), which for top-level rows is the reordering below. Dragged onto empty
  space below the rows, they go back to the top level, last. Something can't go inside itself or
  what's under it (the Console says why). A prefab dragged from the Explorer onto a row is placed
  inside that instance, at its pivot.
- **Create** (right-click the Hierarchy, a row or empty space, or Edit > Create): **Directional
  Light**, **Point Light**, **Spot Light**, **Water**, **Particle Emitter** and **Terrain** make an Empty named after it,
  with that component added at its defaults (one undo step; at the world's origin, selected; a Terrain
  at -500, 0, -500, so its kilometre is centred on the origin, as its position is its corner): a
  scene line of its own, not a prefab file. **Camera** makes one with a Camera component where the
  Scene view's camera is, looking the same way (level), so it sees what you see (its Field of View is
  the Camera's own, 60 at first).
- **Create > Cube**, **Create > Sphere** and **Create > Plane**: an Empty with the engine's 1 m cube
  (its pivot on a corner), sphere (its pivot at its centre) or plane (10 m square, facing up, its pivot
  at its centre; seen from below it shows its underside, as every surface does: nothing is one-sided; its texture repeats once a metre, as the cube's) as its Static Mesh, `M_Standard` in its Materials (when
  the project has one; else the slot is empty, and it isn't drawn until a material is picked) and a
  Collider to match (Box, Sphere; the plane a thin Box just under its surface), at the world's origin, one undo step. Plain objects, not prefabs:
  drag one into the Explorer to make a prefab of it. **Create > Material Preview**: the sphere with a
  **Material Preview** component: selected, the Inspector shows the material in its Materials itself
  (shader, textures, settings) above its components, to change there; for a scene of materials side by
  side (the Import Assistant's preview uses it for every material). **Create > Atmosphere**: an Empty with the scene's
  air, as a new project's scene has it (the Sky, Clouds, Fog and Wind, at their defaults, and a Surface Effect with the Weather shader, which changes nothing while its Wetness and Snow are 0). **Create >
  Post Processing**: an Empty with how the camera sees it (Exposure, Tone Mapping and Bloom, at their
  defaults; the other post effects are added to it). Two objects, not one (until 2026-11-18, one
  Settings), so the world's settings and the camera's are found apart.
- **Create > Camera Path**, or **View > Camera Path** (2026-12-23): films the scene. The camera goes smoothly through a few **keys**, and
  the film is made one picture at a time, each exactly 1/24, 1/30 or 1/60 s of the scene's time after the last, so it plays
  smoothly however slowly this machine makes it.
  - **Laying it out:** fly to a view and press **Add Key**: the key is where the view is, at the marker's time, or 2 s after the last key when
    there's one at the marker. Keys are objects under the path with a **Camera Key** (**Time**, **Field of View**): select one in the
    strip, the Hierarchy or by its small camera in the Scene view, and move it with the gizmos or **Align with View**
    (Ctrl+Shift+F). Ctrl+Z undoes any of it, and the path is saved with the scene. Two keys in the same place hold the camera still
    between them. Different Fields of View zoom. The camera is always level.
  - **The strip:** drag a key along it to change its time (steps of 0.05 s; with Ctrl, 0.01 s), click one to go there, drag anywhere else to
    move the marker. **Preview** plays it. **Through the Path** shows the Scene view from it; moving the view leaves it.
  - **Record** films it into your Videos folder (Movies on a Mac), under RayEngine, with the graphics settings as they are: set
    the denoiser, Resolution and the rest first. The light settles at the first key before the first picture. **Stop** ends it early and keeps
    what's there. The editor can stay in the background.
  - **Quality** (beside Record, and in the settings): **As Played** is the picture a game shows, denoised. **Final** (2026-12-25) holds each
    moment still while the Reference Path Tracer adds up **Samples** for every pixel (64, 256, 1024 or 4096), with no denoiser: for hair,
    leaves, mist and reflections. It's far slower, from seconds to minutes a picture: 10 seconds at 24 a second is 240 pictures. Try a move with
    64, then film it with more: four times the samples halve the grain. In a project with shaders of its own, the first Final film
    compiles them for the Reference first, a few minutes. Resolution and Resolution Scale don't count (every pixel is traced); Bounces does.
    **Not in it:** depth of field, heat haze, the surf's spray, and Compute Passes set to run before the post effects.
  - **The path's settings** (press **Settings**): **Size** (1280 x 720 to 3840 x 2160, and 1080 x 1920 upright), **Frame Rate** (24, 30, 60), **Save
    As** (**Video**: an MP4, on Windows and Mac; **Pictures**: numbered PNGs without any loss, and always these on Linux) and **Ease
    Ends** (starts and stops gently).
  - **Filming the game:** press Play, then Record: the game runs at the film's pace, seen from the path.
  - **Limits:** no sound; the game's UI is left out; with the Reference Path Tracer on, only Final; a big Size needs the video memory a screen
    that size would.
- **Create > Volume** (2026-12-23): an Empty with a **Volume** component: a box of mist, smoke or glow, filled by its **Shader** (the
  engine's Mist to start with; the shader guide, "Volume shaders"). Position, Rotation and Scale are the box's.
  - **Color** and **Density** (per metre: at 0.5 you see about 2 m into it), **Edge Fade** (how far in from its sides it thins away),
    **Detail** (cells along its longest side: 48, 96 or 128), **Max Distance**, and **Lights the Scene** (on: a shader's glow
    lights what's round it, with shadows; off: it's only seen). Under them the Inspector says how big the
    box is and how big its cells are, and when they're too coarse to show shapes.
  - **Seeing the box:** every Volume in the Scene view has a faint purple outline; click an edge of it to select it. Selected, it's
    brighter, with a dashed inner box where Edge Fade ends and it's at full strength. No outlines while playing, in screenshots or
    in built games.
  - At most 8 show at once, those in view first and then the nearest; the Console says when there are more.
  - View > Debug > Measurements > **No Volumes** and **No Volume Shadows** switch them off to compare. Their shaders' cost is the Stats
    row "Volumes (their shaders)"; making their glow into lights, "Volumes (lights)"; drawing them is in Composite.
- **Create > Decal**: an Empty with a **Decal** component: a box that puts its material on the
  surfaces inside it (dirt, grime, a stain, a painted mark), along the way the object faces (its
  +Z). The project's `M_Decal` is on it when the project has one (a new project does); otherwise
  pick a material on a Decal shader in its Inspector (make one: Explorer > Create > Material, then
  its Shader to **Decal**). Move and turn it so a surface is inside the box; selected, the box
  shows in the Scene view in amber, with an arrow the way it projects. Its fields: **Material**;
  **Size** (metres: width, height, and depth, how far it reaches in front of and behind the object;
  1 by 1 by 0.5 at first; keep the depth small so it doesn't reach things behind a wall, and scale
  the object to size it too); **Opacity** (over the material's own); **Angle Fade** (75 degrees at
  first: surfaces turned further than that from facing the decal take none of it, fading out a
  little before, so a decal on a wall's face doesn't smear down the side of the wall's end; 90:
  every surface in the box takes it); **Priority** (where decals overlap, the higher is on top; the
  same Priority, the one later in the scene). A decal material's Inspector reads like a
  Standard material's. Its **Surface** is **Blend** (the Base Color Map's alpha blends the decal in
  softly, as painted: stains, grime) or **Cutout** (the decal is solid where the alpha is at least
  **Alpha Clip**, 0.5 at first, and absent below it, with a crisp edge: for a map made as a cutout,
  whose alpha is often uneven inside its shape and shows speckled when blended); they cost the same.
  The library's Decal shader has Standard's properties by the same names, so a texture set made for
  a Standard material goes on as it is: **Base Color Map** (its alpha is the decal's shape; with no
  map, a soft round patch) and **Base Color**; **Occlusion Roughness Metallic**, or **Roughness**
  and **Metallic** without it; **Normal Map** with **Normal Strength** (a dent, a seam, a crack);
  **Emission**, **Emission Strength** and **Emission Map** (a glowing mark: it shows bright to the
  camera and lights nothing round it: for light, use a mesh with an emissive material). And what only a decal needs, so one shader makes a
  stain, a wet patch, a dent or a glow: **Amount**; **Edge Fade** towards the box's sides (0 at
  first); **Color Amount** (0: the surface keeps its colour); **Roughness Amount** (0 at first; a
  puddle: a low Roughness, the amount up, Color Amount down). With an Occlusion Roughness Metallic
  map, its roughness and metallic replace the surface's in full.
  **From a game's code:** `ray::Decals::Place` puts a prefab with a Decal on a surface while
  playing (a bullet hole, a footprint), with a lifetime and a fade (`docs/code.md`, "Leave a mark
  on a surface").
  **The quick way to place one:** drag a material on a Decal shader from the Explorer onto a surface
  in the Scene view. A Decal is made where you drop it, facing into the surface (its top towards
  the sky on a wall), with that material, selected, one undo step. Each drop is turned by a random
  angle about the way it projects, so the same grime dropped again and again doesn't repeat; hold
  **Shift** while dropping for no turn (a sign, a marking). (A material on any other shader
  dropped on a mesh is given to that part of the mesh, as before.) Ctrl+D copies a decal exactly.
  What decals do so far, and their limits:
  - The camera sees them, with what it sees in mirrors and through glass and water. Bounce light and
    blurry reflections see the surface without them.
  - They change the surface's colour, roughness, normal and glow (over a metal, the decal's colour
    is a non-metal's). A glowing decal shows bright but doesn't light other things: for light, use a mesh with an emissive material.
  - Water and glass don't take decals.
  - At most 8 decals are drawn over one point (the ones on top, by Priority). A decal reaching
    over more than 64 of the 2 m cells surfaces find decals from (a stripe 200 m long) is "large":
    at most 8 large ones are drawn. About 7,000 decals fit in a scene; past what fits none are
    drawn, and the Console says so.
  - Cost: a surface with no decal near pays one small read; under a decal, about its material's
    texture reads. In the Stats panel's Primary rays row; View > Debug > Measurements > **No
    Decals** switches them off to compare. The Stats panel's Scene section counts them.
- **Create > Recipes**: five of the code guide's recipes (`docs/code.md`), done for you: **HUD**,
  **Pause Menu** (with its settings page), **First Person Player**, **Third Person Player** and
  **Weather** (since 2026-11-26: a Weather object with its Rain, Snow and Lightning under it, each
  dragged into its field; its **Atmosphere** is filled in with the scene's object that has Clouds,
  which also needs a Surface Effect, Fog and Wind; with none, drag yours in). Each
  does the recipe's steps: it writes the recipe's code into the project's `Assets/Code` folder (a file of that name already there is kept as it is), waits while the
  code builds (the Console says so; the item is greyed meanwhile), then makes the recipe's objects in
  the scene, as plain Empties with their components (no prefab: drag the top one into the Explorer to
  make one if you want), every field the recipe says to drag in already filled, all one undo step:
  the menus at the origin, the players where the Scene view looks. Used again, the code is already in,
  so it's immediate. What's left to do by hand: the **HUD**'s **Player** (drag the player in,
  and give it a **Player Stats**); the **Third Person Player**'s model (your character's prefab,
  under it) and its **Idle** and **Run** clips. The third-person player also makes a **Player
  Camera** at the top of the Hierarchy (the recipe's camera, not under the player, which turns),
  unless the scene has one. Until the model is in, the player is invisible: it walks and the camera
  follows, but there is nothing to see of it. If the project's code already has some of a recipe's components but not
  all, it does nothing and says so (adding the code again would define them twice); if the code
  doesn't build, the Console has the errors. Not in prefab mode, nor while playing.
- **Create > Empty**, or Ctrl+Shift+N: a top-level "Empty" ("Empty 1", "Empty 2" when taken) at the
  world's origin, selected, its name ready to type. An Empty is the engine's built-in empty prefab:
  just a transform, used as a folder (drag instances onto it). Scene files store it as
  `builtin:Group`, and some messages call it a Group. Its components and name are its own, so it
  shows no blue override bar in the Hierarchy and its components no "+ Added". It draws nothing, so
  it is selected from the Hierarchy; its gizmo moves everything in it, F frames its contents, and
  switching it off hides them. What is inside an Empty is stored in the scene file (each instance
  inside names its Empty), so Empties share nothing with each other.
- **Click empty space** below the rows to select nothing.
- **Drag a row into the Explorer to make a prefab from it**: dropped on a folder (or a file, meaning
  its folder; Assets elsewhere), it writes `<name>.prefab` (numbered when taken), and the row
  becomes an instance of it, with the same ID, place and parent, and nothing overridden. An Empty
  becomes an original prefab: its added components become the prefab's own, and what is inside it
  becomes the prefab's children (nested prefabs, keeping their placements, names, switched-off state
  and changes; an Empty inside becomes an empty child). For an instance of a prefab, a question
  comes first: **Original Prefab** (a copy of that prefab with the instance's changes, no longer
  linked to it) or **Prefab Variant** (based on it, keeps following it, holds the instance's
  changes). Several selected: one prefab each. Undo brings the rows back; the prefab file stays. A
  part can't be dragged out on its own.
- **Rename** any row: F2, right-click > Rename (in place: Enter keeps, Esc cancels), or the
  Inspector's name field. An empty name goes back to the prefab's name. Renaming a part is an
  override on its instance.
- **Deleting** an instance deletes what is inside it too, and the undo step says how many ("Delete
  1 instance and 40 children"). **Ctrl+D, Ctrl+C and Ctrl+V** copy what is inside as well, placed
  inside the copies.
- **While searching**, matches show as one flat list.
- **View > Group Hierarchy by Prefab** (off by default; remembered per project with the layout)
  shows the rows **grouped by prefab** instead: every scene line (those inside Empties included,
  Empties under "Empty") in its prefab's group, no tree and no parts; dropping on a row puts things
  inside it, dropping between rows means nothing. Grouped, there is one header per prefab with its
  name (bold) and how many instances it has, sorted by name; instances of a missing prefab are in a
  yellow group at the end. Click a header (or its arrow) to close or open it; closed groups are
  remembered until the editor closes. Inside a group, instances keep the scene file's order. Only
  visible rows are drawn (fine at 100,000: rebuilding the rows after instances are added or removed
  takes about 40 ms there, and only then).
- Each row shows the instance's name; **hover it for its ID** (instances of one prefab share a name;
  the ID is what the Console's messages and the scene file use).
- **An instance that overrides anything of its prefab has the Inspector's blue bar** at its row's
  left edge. Rows keep a small margin so the bar never covers the first letter.
- **Drag rows to reorder them**: a blue line at a row's top or bottom edge shows where they go; with
  several selected, all of them move, keeping their order. It changes the scene file's order. One
  undo step. New and pasted instances still go to the end.
- **A switched-off instance is greyed.**
- **Search** box at the top: matches instance names, prefab names and IDs, ignoring case. Groups
  without a match are hidden, the others open showing only the matches ("3 of 120"), whether or not
  they were closed. About 8 ms per keystroke at 100,000.
- Alternating row shades (two dark greys) for readability. A selected row stays blue under the
  mouse (no grey hover over a selection).
- Click selects (on letting go: dragging a row leaves the selection, and the Inspector, as they
  were, so it can be dropped on an object field); Ctrl+click toggles; **Shift+click selects a range from the anchor**: the anchor is
  the last plain or Ctrl click and stays put, so click A, Shift+click 5 rows down, then Shift+click
  5 more selects all 10. A range covers the rows shown: instances in closed groups or hidden by the
  search are left out. Double-click frames. Selecting in the Scene opens the active instance's group
  and scrolls to it.
- **Placing**: drag a prefab from the Explorer onto the Hierarchy: one instance at the world's
  origin, added at the end of the scene file, and selected. Dropping a mesh (on the Hierarchy or
  the Scene) is refused with a box saying how to make a prefab from it, and a Console line (the author,
  2026-11-16: errors go to the Console, but here a box is better). **Everything in the Hierarchy is a prefab
  instance**: there are no loose meshes or plain objects; a mesh becomes placeable by making a
  prefab from it (Explorer > Create Prefab).
- **Keys while the Hierarchy has focus**: **Up and Down** step through the rows shown (Shift extends
  the range from the anchor; the list scrolls along); **Ctrl+A** selects every instance the search
  matches (all of them without a search, closed groups included); **Ctrl+D** duplicates the
  selection: each copy has its original's placement, name and overrides, goes to the end of its
  group, and the copies become the selection (one undo step); **Delete**. While typing in the search
  box, these keys go to the text.
- **Deleting**: Delete with the Hierarchy focused, right-click a row > Delete (the row is selected
  first if it wasn't), or Edit > Delete. One undo step for the whole selection ("Delete 3
  instances"); undo brings each back exactly, overrides and place in the file included, and selects
  them again. Deleting 100,000 takes about 0.1 s, its undo about 0.15 s.

## Inspector

- **License** (last, greyed, for a selected object's prefab and for any asset or folder): where it came
  from, as its sidecar records it (`docs/assets.md`, "Where an asset came from"): the license and
  author, the name of what it came in (a link: the folder its license file is in, else its own, shown in
  the Explorer), attribution if required, and whether it was made with generative AI; **Open** with a
  license file in its folder or one above it, and **Source page** with its link. **Edit Source...**
  opens the Import Assistant's Source fields in a window of their own, saved into the file's sidecar:
  for a wrong license, or a generative AI answer learnt later. An asset with no source says so, with
  **Record Source...**. A folder shows the source all its files share; when they don't share one, how
  many have one and how many different ones, with **Record Source...** for all of them. On a folder,
  the window says how many files it writes first; when some have another source it says how many, and
  **Only the N with none** keeps theirs.
- **Prefab**: an asset field. **Click it to show the prefab in the Explorer** (selected and
  flashed). **Pick another prefab with the dot, or drop one from the Explorer on it, to swap the
  prefab** of every selected instance: each keeps its ID, placement, name, active state and place in
  the file, moves to the new prefab's group in the Hierarchy, and keeps its overrides where the new
  prefab has the same kind of component (a material override follows to the new prefab's
  Materials); overrides of components it lacks are left out, and the Console says how many (undo
  brings them back). One undo step. With several prefabs selected, it shows "-".
- **An Empty** shows "Empty (built in)" instead of the Prefab field: it has no file to show or swap.
  **A part** (a wall's torch) shows "Part of" its instance; everything it changes is stored on its
  instance. **A part that is a nested prefab** (the Wall's Torch) also shows its Prefab field, which
  works like the instance's own: click to find it in the Explorer, pick or drop another prefab to
  **swap it on this instance** (this wall's Torch becomes a Lantern). The swap is an override (blue
  bar, the prefab's own on hover; right-click > Revert to Prefab Value). Overrides of the old part's
  own components follow to the new one by type; other changes inside it are left out, and instances
  placed inside it move to the top level where they stood (the Console says how many; undo brings
  everything back). A plain child of a prefab (the Torch's Flame, or the Stick in the sample) isn't
  a prefab of its own, so it has no Prefab field: make it a prefab and nest it to make it
  swappable.
- **Open Prefab**, under the Prefab field (also on a nested prefab part), opens it in prefab edit
  mode.
- **Overrides** (beside Open Prefab, one instance selected; also in its Hierarchy row's right-click
  menu; since 2026-11-19), each one undo step:
  - **Apply All to Prefab** (the Hierarchy's **Apply Overrides to Prefab**): everything the instance
    changes (fields, components added and removed, its parts' changes, nested prefabs swapped, and
    what's placed inside it) becomes the prefab's: its file is written, and every instance of it in
    every scene has the changes (where another instance overrides the same field, its own value
    stays). The instance's place, name and parent stay its own; it then changes nothing. On a
    variant's instance, the variant's file. Undo puts the file and the instance back.
  - **Revert All** (the Hierarchy's **Revert All Overrides**): the instance's changes gone, the
    prefab's values again; what's placed inside it stays.
  - **Unpack Prefab**: the instance becomes plain objects that no longer follow the prefab: an Empty
    (named as the instance was, or its prefab) with the prefab root's components, the prefab's own
    objects as Empties under it with theirs, and each prefab nested in it an instance of its own
    prefab with the changes it had (one level: prefabs inside stay prefabs). It looks the same; what
    was placed inside it stays where it was. A variant's instance becomes an instance of the prefab
    it's a variant of, with the variant's changes.
- **The name is editable** (Enter or clicking elsewhere renames, Esc puts it back); an empty name
  goes back to the prefab's.
- **A Sky's, Clouds', Water's or Particle Emitter's Shader**: a dropdown of the shaders that fit (sky shaders; clouds
  shaders, Clouds first; Water, Water Simple and copies; Particles Sharp and copies), the component's own first; under it, that shader's settings as the component's own
  fields (sliders, colours, switches, texture slots, from the shader's header), each overridable,
  reverted and undone like any field. Switching shader keeps every setting for switching back.
  A setting the shader isn't using right now is greyed out, saying why on hover (the Water's Wind
  Speed and Wind Direction while Scene Wind is on; a value a texture sets). A shader can group its
  settings under headings that fold (the Clouds shader's five layers): click a heading to fold or
  unfold what's under it; some start folded. The headings are indented under their component, so
  they don't read as components of their own. A heading can carry a checkbox that switches its
  section on or off (each cloud layer's Enabled; hover it for what it does); while off, the
  settings under it are greyed out but kept. Materials' settings fold the same way. Hover a
  setting for what it does (shaders describe their own). A shader with presets (Clouds: Fair
  Weather, Broken Deck, Overcast and more) shows a **Preset** list under the Shader field: choosing
  one sets all its settings at once (one undo step), to adjust from there. A particles shader's
  presets (Particles Sharp: Sparks, Flames, Embers) set the emitter's own numbers too (Rate, Speed,
  Gravity and the rest), so one choice gives the whole effect. The volumetric clouds
  redraw their whole sky within a few frames of an edit, so sliders answer at once (they cost a few
  times more for those frames).
- **A part's Transform is marked when it differs from its prefab**, as any overridden field: the
  blue bar and bold label on Position, Rotation or Scale, "Overridden" on the header, the prefab's
  value on hover, and right-click > Revert to Prefab Value (a row) or Revert (the header). An
  instance's own placement is never an override (it is the point of placing it).
- **Reordering components**: drag a component's header onto another in prefab edit mode; a
  prefab's components are reordered only in the prefab, never on an instance. The order is saved in
  the prefab file (`componentOrder`, only when it differs from the default: Static Mesh, Materials,
  then the rest by name). On an instance the headers can't be dragged.
- The selected instance's **active checkbox** (off means switched off, not drawn; with several
  selected and some off, it shows as mixed and a click switches all on) and its name (bold). The
  instance's ID is in the Hierarchy row's tooltip.
- **Several selected** (from the Scene or the Hierarchy): the header reads "12 instances" (and how
  many different prefabs, if more than one); the Transform, then **only the components every
  selected instance has** (a rock and a lamp that both draw a mesh show Static Mesh, not the rock's
  Material Slots), and in those only the fields they all have (material slots their meshes share).
  If something was left out, the list ends with "Some components are hidden: not every selected
  instance has them."
- **Edits go to every selected instance** as one undo step: asset fields and reverts (each instance
  against its own prefab), and Transform numbers. A number or asset the selected instances don't
  share shows **"-"** until it is set. Setting one Transform number (say position Y) sets it on all
  and each keeps its others (its own X and Z). Clicking a "-" number starts typing from the active
  instance's value; Enter without typing changes nothing; dragging it starts from the active
  instance's value too. An override marker on a field or header means at least one selected
  instance overrides it; its tooltip says when the instances' values or their prefabs' values
  differ.
- What the selection shows is worked out again only when the selection, the instances or their
  overrides change: with all 100,000 selected that takes about 16 ms (each prefab is looked at
  once; only instances with overrides individually), plus about 20 ms for the Transform's mixed
  values, which is redone while a Transform number is being dragged.
- Each component is a **collapsible block with a bold header**, open by default: Transform (the
  instance's own placement), then the prefab's components (Static Mesh, Material Slots, and the
  rest). Rows are "label | value".
- Vectors show **X / Y / Z** labels. Drag a field to change it (one drag is one undo step), or
  **click it once to type** (Enter or clicking elsewhere keeps the value, Esc puts the old one back).
- **Asset fields** (a mesh, a material): the asset's name in a box and a picker button (the dot)
  that lists every asset of the right kind by name, its folder dimmed beside it (the full path on
  hover; the search box matches the whole path). Or drag the asset from the Explorer
  onto the box. **Clicking the box shows the asset in the Explorer** (its folders open, it is
  selected and flashes yellow for a moment: a "ping"). The Explorer's tab comes to the front but the
  Inspector keeps keyboard focus, and the clicked field stays selected (a blue outline): **Delete or
  Backspace sets it to None** on every selected instance, one undo step. A mesh of None draws
  nothing; a material slot of None uses the mesh's own assignment. A click elsewhere in the
  Inspector unselects the field. Esc or a click outside closes the picker. **Up and Down** move a
  highlight through the picker's list while typing in its search box, **Enter** picks it (any
  dropdown too, such as Shader or Surface: while its list is open, the arrows move and Enter picks).
  While the Import Assistant has drafts, a material or texture picker shows **Only <pack>** (ticked):
  just the pack being imported; untick it for the whole project. Material slots list
  every slot of the mesh (from its sidecar), not just those the prefab sets; "None" means the mesh's
  own assignment.
- **Overrides are marked**: a blue bar at the left edge and a bold label on each overridden field,
  and an "Overridden" tag on the component's header. **Hover** a field to see the asset's full path
  and, when overridden, the prefab's value.
- **Right-click a field** (or its label): Revert to Prefab Value, Copy GUID. **Right-click a
  component's header:** Revert (every overridden field of it). Choosing the prefab's own value in
  the picker removes the override rather than storing a copy.
- Every edit can be undone and redone, marks the scene unsaved, and goes in the scene file as a
  per-field override.
- **A Static Mesh is drawn only with Materials**: a Static Mesh alone is an invisible mesh (for
  invisible walls, with a Collider), and the Inspector says so under the components ("Not drawn:
  ... Add Component > Materials to show it"). Prefabs made with Create Prefab have both.
- **Components fold**: a click on a component's header folds it open or closed. A prefab's
  components start folded the first time you select it (one alone, besides Transform, starts open: a
  Terrain made with Add, say), and each prefab keeps them as you left them while the editor runs
  (Transform starts open) (2026-11-03).
- **Add Component**, the button at the bottom of the Inspector: a menu of the component types that
  exist (Static Mesh, Materials, Fog, Directional Light (the sun), Point Light, Spot Light, and the
  others in this guide, such as Collider, Rigidbody, Character and Camera); a type every selected
  instance already has is greyed. They're in groups, each under a grey header, in this order:
  **Rendering** (Static Mesh, Materials, Camera), **Lights**, **Atmosphere** (Sky, Clouds, Fog,
  Wind), **Environment** (Water, Terrain), **Effects** (Particle Emitter, Decal, Volume), **Post Processing** (in the order the
  effects run), **Physics** (Collider, Rigidbody, Character), **Animation** (Animator, Socket, Blend Shapes) and
  **UI**, then **Project**: the components the project's own code makes (`docs/code.md`); the list scrolls. A **Search** field at its top takes typing at once: only the names
  holding what's typed show (any case), as one list with each one's group in grey on its right, and
  **Enter** adds the first (2026-11-03; groups 2026-11-16). On an instance, adding is a change like an override: the
  component shows a **"+ Added"** tag and the blue bar on its header, and its values are the
  instance's own. One undo step for the whole selection.
- **Value components** (Fog; Directional, Point and Spot Lights): numbers drag (or click to type),
  colours open the colour picker (picked as they look on screen, stored linear, as material
  colours), switches are checkboxes, choices are a drop-down list (each pick one undo step), counts
  drag in whole steps. Hovering a label says what the setting does. Overrides are marked and
  revertable as any field's; one drag (or the colour picker held) is one undo step. Some fields show
  only while another has a value: Fog's **Cell Size**, **Slice Count** and **Rays per Cell** appear
  when **Quality** is Custom (with several instances selected, when any of them is); hidden, they
  keep their values.
- **A light's Temperature** (Directional, Point and Spot Lights), in Kelvin, as lighting is
  specified: 1,900 a candle, 2,700 a household bulb, 4,000 an office, 5,500 to 6,500 daylight,
  10,000 and up a clear blue sky. 6,500 (the default) is white, the light as its **Colour** alone;
  **Colour** tints on top, as a coloured gel in front of a lamp. Only the hue changes, never the
  brightness. Materials whose shader glows have the same as **Emission Temperature**.
- **List fields** (such as a Terrain's **Layers** and **Height** steps): the list's row shows how
  many entries and an **Add Layer** (or **Add Step**) button; each entry below is a foldout ("Layer
  2: Rock", open by default while there are four or fewer) with **Up**, **Down** and **Remove**, and
  its own fields under it (names type in and apply when you leave the box; numbers drag; textures
  are asset fields: drop one from the Explorer, use the picker, right-click > Clear). Every change
  is one undo step (a drag one for the whole drag) and overrides the list as a whole: an instance
  that changes a layer keeps its own copy of the list, and right-clicking the list's name reverts it
  to the prefab's. With several instances whose lists differ, it says so and offers only the
  revert.
- **Lists inside entries** (such as each layer's **Rules**): shown inside the entry's foldout, one
  level in, with their own count, **Add Rule** (asking which input), Up, Down and Remove. Picking a
  rule's Input sets its Min, Max and Fade to a range that suits it (Slope 30 to 90 degrees, Height
  100 to 1000 m); everything after that is yours. A change inside is a change to the whole list
  (one undo step; overridden with it).
- **Entries of several types** (such as a Height step: a Heightmap, Noise or Terraces): **Add Step**
  asks which; each entry shows only its type's fields (changing its Type keeps the others' values,
  hidden). A Noise step's **Seed** has a **New** button beside it: a seed picked at random, one undo
  step. Dragging a step's number reshapes the terrain as you drag.
- **Remove Component**: right-click a component's header > Remove Component. An added one simply
  goes. A prefab's component **stays listed, greyed, tagged "Removed"**, with a **Restore** button
  (also in the header's menu) that brings back the prefab's values. Overrides on it go with it; the
  Console says how many, and undo brings them back.
- **Copy Values and Paste Values** (a component's header's right-click menu; since 2026-11-19): Copy
  Values takes every field as this object has it; Paste Values puts them on the same kind of
  component of the selected objects (one undo step; a value equal to an object's prefab's removes
  its override rather than storing a copy). Fields the other lacks (a material slot its mesh
  doesn't have) are skipped. Greyed for another kind of component (it says which was copied).
  The **Transform** has them too (since 2026-11-25): position, rotation and scale together.
- **Copy Value and Paste Value** (a field's right-click menu, and a Transform row's; since
  2026-11-25): one field's value onto another field of the same kind, on this component or any
  other: a number onto a number, a colour onto a colour, a material onto a material, a Transform's
  Position onto a component's three numbers (or its own Scale). On every selected object; one undo
  step; Ctrl+Z takes it back. A choice, a shader, a list, a bone or an object reference only pastes
  into the field of the same name (its values are that field's own). Greyed where the copied value
  doesn't fit.
- An asset selected in the Explorer shows in the Inspector: see "Asset Inspector".

## Saving

- **Ctrl+S** (File > Save) writes the open scene to its file. Edits live in the editor until saved;
  the window title shows an asterisk while the scene differs from its file (undoing back to the
  saved state clears it).
- Closing the window (X, Alt+F4, File > Exit) or opening another scene with unsaved changes asks
  first: **Save**, **Don't Save**, **Cancel**. Save is the highlighted default (Enter); Esc cancels.
- Dialogs dim the editor behind them.
- The engine's own save isn't mistaken for an outside edit (the file watcher sees the change; the
  engine recognises its own text and doesn't reload).
- A scene file changed by another program (a text editor, git) reloads, unless you have unsaved
  changes: then it isn't reloaded and the Console says how to choose (Save to keep yours, or
  Explorer > right-click the scene > Reopen Scene > Don't Save to take the file's).
- Deleting a prefab reloads the scene from scratch; unsaved changes are kept through that (the undo
  history starts over, still marked unsaved).
- In prefab edit mode Ctrl+S saves the open prefab instead (with Auto Save off; with it on, every
  edit is already written). Prefab files changed by another program still update live.

## Projects

- **File > New Project...**: a name and a location (**Browse...** picks a folder); **Create** makes
  the folder with a sample scene (a cube, a Standard material, and Settings with the fog) and opens
  it.
- **File > Open Project...**: the system's folder picker (on Linux, zenity's or kdialog's; without
  either, you type the path); choose the project's folder (the
  one with `Project.json`). **Open Recent** lists the last ten.
- Opening another project **restarts the editor on it**: unsaved changes are asked about first
  (Cancel stays), then this window closes and a fresh one opens the other project, once the first has
  finished closing (it hands over its log file, console and graphics card; a slow driver can take
  several seconds to let go of the card). Closing the black console window (when started from a
  terminal or Visual Studio) quits at once, unsaved changes lost, as Windows would anyway.
- Started without a project, the editor shows a **start screen** over the empty view: New Project,
  Open Project, and the recent projects. (There is no built-in test scene.)

## License report and credits

**File > License Report...** (since 2026-11-21; 2026-11-20: "license report + automatically
generated credits screen ... that's a must have for a demo") shows where the project's assets came from,
from the source in each file's sidecar (`docs/assets.md`, "Where an asset came from"):

- **Only what the game uses** (on by default): the assets the game's scenes and always-loaded prefabs
  use, as a build packs them, so a placeholder cut from the game isn't counted. Off: every asset in the
  project. **Refresh** reads it again (it reads every sidecar, and the game's scenes).
- The counts: files and sources, then, where there are any, the files **with no source recorded**
  (amber, listed at the bottom: click one to show it in the Explorer and Inspector), licenses marked
  **Not sure**, those asking for attribution, and the generative AI answers (Yes, Unknown, not
  answered).
- A row per source, the files with exactly the same record together (so a pack is one row): its name,
  author (Own work for the team's), license, attribution, generative AI and how many files; open a row
  for its link and its files.
- **Copy Credits** copies the game's credits as a build writes them.

**Every game build writes the credits** (File > Build Game), always: `Credits.txt` beside the game, and
the same in its pack. In them: the game's name; **Assets**, one line per source of the assets the game
uses (its attribution text when it has one, else its name, author, license and link; the team's own
work left out); **Denoiser plugin**, only in a game built with one installed: the notice its maker asks for, in its maker's words; and **Software**, everything the engine is built on, with each one's
license (their full texts are in the game's `licenses` folder). File > Build Settings, **Credits**,
chooses **Every asset license** or **Only those asking for attribution**. The build's summary says how
many sources it credited, and how many of the used files have none (they can't be credited).

**In the game**: a **Text** with a **Credits** component (Add Component > UI > Credits) shows them,
filled in by the engine, in a built game from its pack and in the editor worked out from the project
(the first time it's shown takes a moment: it reads the game's scenes). Put it in a **Scroll View** to
scroll. The pause menu recipe (Hierarchy > Create > Recipes > Pause Menu) has a **Credits** page made
this way (`docs/code.md`, "A pause menu").

## Explorer

The asset browser.
- A tab beside the Console showing everything in the project's `Assets/` folder as a tree (folders
  first), with each file's kind at the right and a search box.
- **Search by type** (since 2026-11-19): the menu left of the search box (**All Types**, Scenes,
  Prefabs, Materials, Textures, Meshes, Sounds, Scripts, Text, Shaders, Themes, Fonts) lists only that
  kind, flat, with the search box's words too. Typing `t:prefab` (or `t:sound`, `t:mesh`, `t:code`,
  plurals too) in the search box does the same: `t:prefab rock` lists the prefabs with "rock" in their
  path. Words are found anywhere in the path, all of them, case ignored.
- **Icons** (since 2026-11-18): each row starts with its kind's icon, in its colour: scene (a
  snowy mountain, coral), prefab (stacked boxes, blue as prefab names are), material (a sphere with a
  shine), texture (a picture), mesh (a wireframe box; a figure for a file with animations), sound (a
  speaker), script (a file with code brackets: `.cpp`, `.h`), text (a page: `.txt`, `.md`, `.json`,
  licences), shader (a square with sparkles), folder (white; shaded inside when it holds something; code files too),
  theme (a palette), font (a T). A file the
  engine doesn't use and isn't text or code has none. The asset Inspector shows the same icon before
  the asset's name. The icons are Lucide's (ISC licence, in the licenses folder) and two drawn in
  their style; `tools/icons/make_icons.py` turns them into lines the editor draws, sharp at any UI
  scale.
- **Missing sources** (since 2026-11-21): a small amber dot at the right of each mesh, texture, sound,
  font or colour lookup with no source recorded (where it came from, its license: `docs/assets.md`), and
  on each folder holding some, with how many under it. Hover it for what to do: select the file, or the
  folder for all of them, and **Record Source...** in the Inspector. Code, scenes, prefabs, materials,
  shaders and themes never get one (made in the project). **View > Show Missing Sources** turns the
  dots off (remembered). Counted again each second from the asset list: no cost per frame worth
  measuring.
- Double-click a scene (or right-click > Open Scene) to open it. The open scene is marked. Opening
  takes two steps. First any meshes not yet in the project's Cache are imported in the background,
  with **Opening <scene>...** and a count over the Scene view, the old scene still drawn and the
  editor answering (edits to the old scene are refused meanwhile: it's about to go). Then the scene's
  textures are read and it goes onto the graphics card in one go, while the editor can't redraw: on a
  laptop about two seconds for a big scene. The Console's "Scene: ... ready in N ms" line, and Stats' **Loaded in**
  (hover it), say where that time went: reading the scene and its meshes, meshes and textures to the
  graphics card (opacity micromaps among them), and the ray-tracing structures.
- Moving and renaming assets changes nothing in the Scene, so it's instant (everything refers to
  assets by GUID). Deleting or changing a mesh, material or texture redraws only if the Scene shows
  it. Deleting a prefab loads the scene again; adding a mesh, material or texture uploads the
  Scene's meshes again (a second or two in a big scene).
- **Double-click a prefab** to open it in prefab edit mode.
- **Double-click any other asset to open it in the program Windows uses for it** (an image in the
  image viewer, a material in the text editor). Shaders (`.surface.hlsl`) open in the text editor
  (Notepad when Windows has nothing set for `.hlsl`).
- **Create > Shader**: a copy of Standard to start from, its name ready to type; the shader's name
  in the Shader list follows its file name (on rename and duplicate too). Saving a shader compiles
  it (`docs/shaders.md`, "Hot reload and errors").
- **Code files** (`.cpp`, `.h`) are assets like the rest: moved, renamed, duplicated and deleted the same way.
  Double-click opens one (in the program Windows uses for it: Visual Studio once it's set up). **Create >
  Component** makes one. See "The project's code".
- **Add-ons**: drop an add-on's folder or `.zip` anywhere on the editor to install or update it (`docs/assets.md`,
  "Add-ons"). A window says who made it, its license and whether it has code before anything is copied. It goes into a
  folder of its own in Assets, whose Inspector says what it is.
- **Engine > Meshes**, below Assets: the engine's own Cube and Sphere, the same in every project,
  read-only (no rename, move, duplicate or delete; their right-click menu says so). Drag one onto a
  Static Mesh's Mesh; set its materials on the object (its Materials), not on the mesh.
- **Engine > Shaders**, below Assets: the engine's own shaders, read-only. Click one to see it in
  the Inspector (its properties, **Open (read-only)**, **Copy to Assets**); double-click reads one;
  right-click > **Copy to Assets** puts your own copy in `Assets/Shaders/`.
- **Drag files in from Windows Explorer**: a small **Import** popup asks first: **Just Copy** (copied
  into the folder under the mouse, as before) or **Open Import Assistant** (copied into
  `Assets/Packages/`, then the Assistant opens on them: see "Import Assistant"); **Always just copy**
  stops asking (File > **Ask When Files Are Dropped** turns it back on). With C++ code among the files it always
  asks, and says so: code in Assets is built and run. **Into a folder whose files all
  share one source** (`docs/assets.md`, "Where an asset came from"), the popup offers it instead: "The
  files already in this folder share a source: Ruins Kit, CC BY. Is it theirs too?" **Use It** (copied
  in with it), **Edit First** (copied in, then the source window, filled in with it, to change before
  saving), **Not Now** (copied in with none), or **Open the Import Assistant instead**. Never given
  without asking. Copied files are selected and
  imported as any new file. A name already taken gets a number ("T_Bark 1.png"). Folders come with
  everything in them. A `.meta` that comes along gets a new GUID (it belonged to another project or
  to this one's original); one written by another engine is set aside as `.meta~` (see
  `docs/assets.md`, "Packs made for another engine"). Dropped anywhere else in the editor, the
  Console says to drop them on the Explorer. **Dropping files into the project folder in Windows
  Explorer** instead (the editor open or not) shows a notice at the top of the Explorer: "N new
  files in X, no source recorded", with **Import Assistant...** and **Dismiss**.
- **Ctrl+C and Ctrl+V** (also in the right-click menu): copies of the copied assets go into the
  selected folder, or the selected file's folder (Assets with nothing selected), under their own
  names, numbered if taken ("M_Rock 1" when pasted next to the original); their `.meta` files get
  new GUIDs, keeping their settings.
- **Create > Prefab**: an empty "New Prefab" (a root with no components; numbered if taken),
  selected with its name ready to type; double-click opens it in prefab edit mode to build it.
- **Create > Material**: a "New Material" with the standard material's defaults (numbered if
  taken), selected and shown in the Inspector, its name ready to type.
- **Create > Theme**: a "New Theme" with a plain dark look's named values (Game UI, "A Theme"),
  selected and shown in the Inspector, its name ready to type.
- **Create > Scene** (same right-click menus as Create > Folder): a "New Scene" (numbered if
  taken) holding what a new project's scene starts with: an **Atmosphere** (Sky, Clouds, Fog, Wind, and a Surface Effect with the Weather shader, dry and without snow, so it changes nothing until raised),
  **Post Processing** and a **Sun** (a Directional Light, low over the horizon), so there's nothing to
  hunt for. Selected with its name ready to type, not opened (double-click opens it).
- **Create > Folder** (right-click a folder, a file, "Assets" or empty space): a "New Folder"
  (numbered if taken) inside the folder, next to the file, or in Assets, with its name ready to
  type. Empty folders show in the tree.
- **Clicking an asset shows it in the Inspector**: see "Asset Inspector". **A click selects when
  it's released, not pressed**, so pressing on a texture to drag it onto a material's slot leaves
  the material in the Inspector.
- **Clicking empty space in the Explorer selects nothing**, and an asset shown in the Inspector goes
  with it.
- **Searches ignore case** everywhere (the Explorer, the Hierarchy, the asset pickers of fields, the
  Console).
- What the Explorer does to files shows at once: its own changes skip the file watcher's
  half-second settle wait (see `docs/assets.md`, "Live changes").
- **Drag assets onto a folder (or "Assets") to move them**, with their `.meta` files, so GUIDs and
  everything pointing at them stay. Several selected: all move. A name already taken there is
  refused; the open scene can't be moved (open another first).
- Right-click a texture, several, or a folder > **Resize Files...**: every texture there bigger than
  the size picked (4096 to 256, its longer side) made smaller, permanently: the full-size files go to
  the Recycle Bin together; shape, format, channels, sidecar and GUID kept (16-bit pictures left as
  they are). On a worker; the Console says when it's done. To keep the files, set **Max Size** in a
  texture's Inspector instead.
- Right-click a TGA or BMP texture, several, or a folder > **Convert to PNG...**: rewritten as PNG,
  losslessly (the same pixels and channels, usually a third to a half of the size on disk), each
  keeping its GUID (its sidecar renamed with it), the originals to the Recycle Bin. EXR files are left
  (they hold more than 8 bits a channel), and JPGs too (re-saving would only lose). A built game's size
  doesn't change: it ships compressed copies, not the pictures.
- Right-click a mesh > **Create Prefab**: a prefab next to it, named after it (numbered if taken),
  with Static Mesh and **Material Slots** (every slot of the mesh, with the material its sidecar
  assigns, or "None"), so instances can override materials right away. The mesh is imported first
  if it hasn't been, so its slots are known. The slots copy the sidecar's assignments at that
  moment: changing the mesh's sidecar later doesn't change the prefab's slots.
- **A prefab's name is its file's name**: renaming or duplicating it in the Explorer rewrites the
  name in the file too, and if the file says otherwise (renamed outside the editor), the file name
  wins.
- **Drag a material onto an instance in the Scene**: the material goes to the material slot of the
  part of the mesh under the cursor, as an override on that instance (one undo step). It needs the
  prefab to have a Material Slots component (Create Prefab adds one; otherwise the Console says so).
  Dropping a material on nothing or on the Hierarchy just explains where to drop it.
- **Selecting several**: Ctrl+click adds or removes, Shift+click selects the rows from the anchor
  (as in the Hierarchy); right-clicking inside the selection keeps it, so the menu acts on all of
  them. Delete and Duplicate act on every selected asset (one prompt for all; a file inside a
  selected folder goes with the folder); Rename on the one clicked last. **Up and Down** step
  through the rows shown, Shift extends.
- **Drag a prefab into the Scene**: **it follows the cursor, sitting on the surface under it, until
  you let go** (it shows in the Hierarchy meanwhile). The cursor's ray passes through the prefab
  itself, so it never lands on itself. With nothing under the cursor, it sits where the ray meets
  the ground plane (height 0), or 10 m in front looking at the sky. Dragging back out of the Scene
  (or letting go elsewhere) takes it away. Into the **Hierarchy**: at the world's origin. Either way
  it is selected and is one undo step ("Place Rock"). Meshes and other files are refused with a
  message.
- Right-click a file or folder > **Show in Explorer**: a Windows Explorer window opens with it
  selected.
- A selected row stays blue under the mouse (no grey hover), as in the Hierarchy.
- **Rename**: right-click > Rename, or F2: the name becomes editable in place (without its
  extension). Enter or clicking elsewhere renames; Esc keeps the old name. The `.meta` moves with
  it, so the GUID (and everything using the asset) stays.
- **Duplicate**: right-click > Duplicate, or Ctrl+D: a copy next to it, numbered ("M_Rock 1", then
  "M_Rock 2"). The copy's `.meta` keeps its settings (a mesh's material assignments) with a new
  GUID. A duplicated folder's assets still point at the originals where they point at each other
  (not yet remapped to the copies).
- **Delete**: right-click > Delete, or the Delete key with an asset or folder selected. A prompt
  asks first; **Delete is highlighted and Enter deletes**, Esc cancels. Several selected: one prompt
  listing them. Dropping a prefab into the Scene or the Hierarchy gives that panel the keys, so Delete
  straight after deletes what was just placed, not the asset still selected here (2026-11-18).
  The asset and its `.meta` go to the Recycle Bin (on Linux, the desktop's Trash; so does everything
  this guide says goes to the Recycle Bin), so a mistake can be restored there
  (then it comes back with its GUID). The open scene can't be deleted; instances of a deleted prefab
  stay in scenes as placeholders.
- Not yet available: thumbnails and an icon view.

## Import Assistant

Turns a folder of bought or downloaded files (a store pack, a single model with its textures) into
materials and prefabs ready to place, and records where they came from. It guesses, then shows its
guesses as **drafts** on the real meshes in a temporary **preview scene**, where you look and fix
anything in the Inspector; **nothing is permanent until Finish**, **Cancel** removes the drafts, and
files it would delete go to the Recycle Bin. Open it by dropping files on the Explorer (the Import
popup), **File > Import Assets...** (choose a folder), right-click a folder > **Import Assets...**, or
the Explorer's notice for files copied in from outside. It opens at the bottom of the Hierarchy and
stays there until Finish or Cancel import (below). Copying the files in, reading the pack (pictures looked at,
every mesh measured, on every core), making the drafts and Finish each run in the background with a
progress bar; a big pack takes a few seconds to each.

Each guess is marked **sure** (two kinds of evidence agree, or the pack's own files say so),
**guess** (one does: check it) or **none** (left for you).

**First, the source** (and names), then **Make drafts and preview**:

- **Asset name** (the pack's folder becomes `Assets/Packages/<Asset name> - <Author>` at Finish),
  **Author**, **Made by me** (sets Author to Own work), **Source link**, **License** and **Requires
  attribution** with its **Attribution text**, and **Made with generative AI** (Yes, No or Unknown, and
  **Which tool**): no default, so nothing is marked No by accident, and **Finish** stays off until it's
  answered. License files found in the pack are listed (kept). Saved into every file's sidecar at
  Finish; a pack whose files already share a source (imported before) starts filled in from it.
- **Material name prefix** (`M_` by default, not doubled when a name already starts with it; empty for
  none) and **Prefab name prefix** (none by default; `Prop_`, say).

**Make drafts and preview** writes every material into the pack's `Materials` folder and every prefab
(one per mesh, named after it) into `Prefabs`, sets the meshes' slots and Pivot, loads the drafts'
textures and meshes in the background (the panel shows how many; the editor stays responsive), and opens
**Import Preview (Temporary)**: a scene (its name says it goes at Finish) with a sphere for each material in the front rows, then every prefab laid out in rows on a floor (shortest first, so the camera framing one sees over those in front), under a high sun, its fog thinned to a kilometre so nothing is hazy. (A scene with unsaved changes asks to save first, as opening any scene does.)
How the guesses are made:

- **Materials**: a pack made for another engine has its own material files: the materials come from
  them (textures, tint, metallic, smoothness, cutout, see-through), marked sure. Cutout only when its base
  colour picture has pixels the clip removes: packs often leave clipping switched on for an opaque
  picture, and such a material comes in Opaque (its reason says so). Where a material file
  names a texture the pack no longer has (deleted, or saved again as "Door_MaskMap 1"), the one named
  for that material is taken instead, as a guess. Likewise a material pointing at a shared texture
  while one named for it sits unused (WoodRough03 at Wood01.png, with WoodRough03.png there): its own
  is taken, as a guess that names the file the pack said, and the pack's tint is dropped. Otherwise
  textures that share a name make a material, each map's kind guessed from its name and checked
  against the picture (normal maps are bluish, roughness grey).
- **Prefabs**: a pack's own prefabs say which material goes in each slot (sure); names fill in the
  rest. A **Collider** guessed from its shape (None, Box, Convex or Mesh: a box when it fills its
  bounding box, Mesh when it's big or hollow, Convex otherwise).

**Then review.** **Import Preview (Temporary)** is an ordinary scene, and the Hierarchy and Inspector
work in it exactly as anywhere else (2026-11-22: "the hierarchy should look and act identical. no
special rules ... this is simply a temporary scene - nothing more"). It's sorted under Empties: the
materials' spheres under **Materials**, each named after its material and with a **Material Preview** (so
selecting one shows the material itself in the Inspector, to change; its row has the material icon,
and dragged onto a material field or onto a mesh in the Scene it gives its material, as the file dragged
from the Explorer would), and the prefabs under **Prefabs**,
a file split into several under an Empty named after the file. F frames what's selected, as usual.

- **In the preview, an instance is its prefab** (2026-11-22: "it really needs to be foolproof"):
  every change made to a draft's instance, however it's made (the Inspector, a material dropped on it in
  the Scene or on a field, a dropdown), is written into the draft prefab's file as soon as it's let go of,
  and the instance keeps nothing of its own. There is nothing to apply and nothing that can be left
  behind: what the preview shows is what's kept at Finish. One undo step takes back both the file and the
  instance. Prefab mode on a draft edits the same file. Where each instance stands in the preview stays
  the preview's own.
- **The Import Assistant sits at the Hierarchy's bottom** from the moment an import starts, behind a
  divider (drag it to resize; double-click it to fold the Assistant to one line), with no closing it:
  **Cancel import** is the way out (2026-11-22). First its Source fields: **Make drafts and
  preview** stays off until **License** and **Made with generative AI** are answered (each says so in
  yellow until it is). While an import is
  open, no other scene can be opened (a notice says to finish or cancel first): a draft placed in
  another scene would be left missing by Cancel. In the preview nothing can be dropped inside a draft (a prefab
  or a material's sphere) in the Hierarchy: it would become part of that prefab; before or after one is
  fine. Nor can a draft be deleted from the preview (or Prefabs and Materials, which hold them): a
  notice says to untick **Keep at Finish** under Selected to leave one out. Once the drafts are made: its top line, the pack, how
  many drafts are left **to check** (a guess that isn't sure, or a slot left empty); below, the tabs **Selected**, **Source**, **Textures**
  and **Tidy**, each scrolling on its own (selecting a draft shows Selected):
  - **Selected**: the import's decisions for what's selected in the preview (a draft's instance, a part of
    one, or a material's sphere), not the asset itself (that's the Inspector): what was guessed and why,
    with how sure; a prefab's triangles and graphics memory (over a million triangles or about 100 MB is
    warned about) and **Pivot** (**As authored**, or **Bottom centre**: the middle of its bottom, so it
    stands on what it's placed on; a mesh import setting, the file untouched; a Box collider is fitted
    again and the preview moved so it stands on the floor); **Keep at Finish** (unticked, it goes to the
    Recycle Bin then; a prefab using a material left out is left with that slot empty); **Looks right**,
    which takes it off the list to check; and **edited** once you've changed it (also off the list).
  - **Source**, **Textures** and **Tidy**, the other tabs.
  - **Cancel import** and, on its own at the far right, **Finish**.
- A mesh file holding several objects is always **one prefab** to begin with (its objects joined into one
  mesh, one Materials row per material): never split by a guess (2026-11-22: "I'd prefer if the
  importer always defaults to one behavior"). Selected, such a prefab says how many objects its file
  holds, with the other two of **Join into one prefab**, **Split into N prefabs** (a prefab per object, the
  pack's own prefabs naming them and their materials, sure, where it has them) and **Parts: one prefab, a
  part each**: one prefab for the file, an Empty with each object a part of it where the file placed it,
  each part with its own mesh, Materials and Collider (a desk with a wooden top and metal knobs when every
  piece has the file's one material, a door that opens). Pivot isn't offered for Parts (the parts stay
  where the file put them). The choice: that file's prefab drafts made again (the old to the Recycle Bin,
  keeping the materials set on them by hand, by object and slot, or by slot name alone where every old
  one agreed; every other draft and every material as it is), the preview reloaded at once.
- The pack's own prefabs, read for a file of several objects: each object's materials from the prefab that
  draws it come first, then the file's own remaps by slot name (2026-11-21: objects sharing one slot name
  each keep their own).
- **Textures**: how big each texture needs to be. **Set texel density** (off by default: every texture
  left as it is, at its full size, the controls below greyed) turns it on. **Texel density (px/m)** is the target, 1024 by
  default (its tooltip lists typical ones: about 256 for top-down games, 512 for open worlds, 1024 for
  detailed third person, 1024 to 2048 for first person close-ups, 2048 and up for hero assets). Each
  texture's row: its size, its **px/m** (pixels per metre on the meshes its materials' prefabs put it
  on, where it's stretched most; "-" on no prefab's mesh), and **Use**: **As it is**, or a smaller size,
  the suggested one (the smallest that still meets the target, never below 256) picked at first.
  Changing the target suggests every size again. Above the list, how much graphics memory the sizes
  save. Applied at Finish one of two ways: **Limit size (keeps the file)**, the default, sets each
  texture's **Max Size** (Import Settings: what the game and the graphics card use; changed back any
  time); **Resize the files (permanent)** makes the files themselves smaller, the full-size ones to
  the Recycle Bin (the pack's source link is beside it, to get them again). Each channel is resized on
  its own, so a packed map's don't mix; the format, channels, sidecar and GUID stay; 16-bit pictures
  (heightmaps) are left as they are. Measured from the guesses: a texture picked in the Inspector
  since isn't listed. **Convert N TGA and BMP files to PNG** (when the pack has any; off by default):
  at Finish, rewritten as PNG losslessly, as Explorer > Convert to PNG... does.
- **Tidy**: files nothing will use, grouped: **made for another engine** (its prefabs, materials and
  sidecars, read already), **not needed** (occlusion maps: the path tracer works occlusion out
  itself), **duplicates** (smaller copies of a texture) ticked; **not sure** (a texture no material
  uses) unticked. At Finish, ticked ones go to the Recycle Bin. Never offered: license files, meshes,
  sounds; and a texture a kept material uses at Finish is kept whatever is ticked (one picked in the
  Inspector too). **Sort the folder** (on) moves every file by what it is into `Meshes`, `Textures`,
  `Sounds` and `Other` (license files at the top), beside the drafts' `Materials` and `Prefabs`; safe,
  since assets are found by GUID. The pack's old folders, left empty or holding only sidecars, are
  removed (to the Recycle Bin).

Until **Made with generative AI** is answered, a red line above **Finish** says so, with **Go to
Source**. **Finish** keeps the drafts (all but those left out), does Tidy, sorts the folder, writes the source,
removes the preview scene, and opens your scene again; the Console says what it did. **Cancel import**
sends the drafts and the preview scene to the Recycle Bin, puts the meshes' slots and Pivot back as they
were, and opens your scene again. Files the Assistant copied in itself (dropped on the Explorer, **Open
Import Assistant**) go to the Recycle Bin too, the drafts with them; a folder it was opened on (**File >
Import Assets...**, a folder's right-click) stays as it was. Closing the panel before the drafts (its X,
or **Cancel**) does the same. The panel can't be closed while
there are drafts (Finish or Cancel says what happens to them).

**An import left half way.** The Assistant writes down where it is in the pack's folder (`Import.json~`,
which the asset list doesn't show) from the moment its files are copied in or its drafts made, until
Finish or Cancel. If the editor closes (or stops) before then, the top of the Explorer shows **Import of <folder> left
unfinished** the next time the project opens:
- **Resume** opens the Assistant on it again: the pack is read again (a progress bar, as the first time),
  then its drafts are taken up as they are, edits made to them since included, with what you'd marked
  Looks right, left out, given a Pivot or ticked in Tidy, and the preview opens. Nothing is drafted
  twice. Left before the drafts, it opens on the Source page as you'd filled it in.
- **Cancel Import** does what Cancel would have: the drafts and the preview scene to the Recycle Bin, the
  meshes' slots and Pivot put back, and the whole folder to the Recycle Bin if the Assistant copied it in.

Once **Finish** starts, there's nothing to take up: if the editor stops during it, the folder may be
sorted half way, but every file in it still works as it is.

## Prefab edit mode

Editing a prefab on its own, with Auto Save, on a grey floor under a light panel around the prefab.

- **Opening:** double-click a prefab in the Explorer; right-click an instance (or a part that is a
  nested prefab) in the Hierarchy > Open Prefab; or the Inspector's **Open Prefab** button under the
  Prefab field (also on a nested prefab part). From inside prefab edit mode, opening a nested prefab
  goes one level deeper.
- **What you see:** the Scene panel shows only the prefab (one instance of it at the origin) on a
  grey floor under a light panel, which fit the prefab, are never saved, and exist only in prefab
  edit mode (scenes have no light of their own yet). The open scene stays loaded but hidden; the
  camera comes back to where it was when you leave. The Hierarchy shows the prefab (its root, open)
  and says "Prefab mode: <path>".
- **The breadcrumb bar** over the Scene view: **<** goes back one level, **Scene** back to the
  scene, and the way in ("Scene > Wall > Torch"; click an outer one to go back to it). On the right,
  **Auto Save** (on by default, remembered while the editor runs): every edit is written to the
  prefab file at once and every instance in the scene updates. Turned off, a **Save** button
  appears, the prefab's name gets an asterisk while it has unsaved edits, Ctrl+S saves it, and
  leaving asks Save / Don't Save / Cancel (opening another prefab or scene asks you to save first).
- **Editing works as on an instance**, with every tool (gizmos, the Inspector's fields, Add and
  Remove Component, materials dropped on parts, nested prefab swaps, renaming, switching parts off,
  placing prefabs and Create Empty inside it): when each gesture ends (a drag released, a field
  left), what changed becomes the prefab's own (one undo step, named "Edit <prefab>"). A change to
  the prefab's own entities becomes their value; a change inside a nested prefab (the Wall's Torch's
  flame) becomes the prefab's override of it (blue in the scene's instances' tooltips as "set in
  Wall"); a swapped nested prefab becomes that entity's prefab. Anything placed in the Scene or the
  Hierarchy goes inside the prefab (an Empty becomes an empty child).
- **The prefab's own children** (not what a nested prefab brings, which is changed through
  overrides as on an instance) can be **deleted** (Delete), **duplicated** (Ctrl+D) and **moved**
  (drag rows onto another row; they keep their place in the world). Deleting something that
  instances or other prefabs override says how many overrides go, across every scene and prefab in
  the project ("Removes 37 overrides in 12 scenes and prefabs"), in the Console; undo brings it all
  back, the overrides in the open scene included.
- **Reorder components**: drag a component's header onto another in the Inspector, on the prefab's
  own entities (a nested prefab's order is its own prefab's business). Saved in the prefab file;
  every instance shows the new order. It can't be done on an instance.
- **The root** is the prefab itself: its name is the file's (rename it in the Explorer) and where it
  sits is each instance's own, so both are read-only here and it has no gizmo.
- **Undo** in prefab edit mode has its own history (the scene's waits until you leave). Going to
  another level starts that level's history afresh; with Auto Save, every step is in the file
  already.
- **Leaving:** the scene's selection and history come back. If a deletion took overrides from the
  scene's instances, the scene shows unsaved changes (save it to keep that).
- Not yet available: showing the scene faded around the prefab while editing it; prefab edit mode's
  own lighting settings.

## Asset Inspector

Clicking an asset in the Explorer (or moving to it with the arrow keys) shows it in the Inspector,
each kind its own way.
- **Selecting an asset deselects the scene's instances** (one undo step). Selecting in the scene
  again (the Scene panel or the Hierarchy) brings the Inspector back to the scene; clicking empty
  space there clears both. Clicking an asset field in the Inspector only pings the asset in the
  Explorer; it doesn't switch the Inspector to it.
- The header gives the asset's name, kind and path; with several assets selected it says it shows
  the one clicked last.
- **Material:**
  - Its **Shader**. The Shader list holds the engine's library: Standard, Transparent, Translucent,
    in that order (`docs/shaders.md`).
  - Its **Surface**: Opaque, or Cutout when the shader has an Opacity, with its **Alpha Clip**
    slider. On a Decal shader: Blend or Cutout (the Decal component, above).
  - **Ignore Surface Effect** (a checkbox, on every surface's material but water's and glass's, since
    2026-11-26): the scene's Surface Effect (one look on every surface at once: rain, snow;
    `docs/shaders.md`, "Surface effects") leaves this material alone. For what's under
    cover or shouldn't change. Does nothing in a scene without a Surface Effect.
  - **Per Instance** and **Copies**, for a shader with a Deform function. Copies is a slider applied
    when let go, since each change rebuilds the meshes' bent copies. Per Instance is a checkbox
    giving each instance its own copy, which greys Copies out.
  - Then that shader's properties under a header named after it, built from the shader's header: a
    texture slot per texture, a colour picker per colour, a slider for a number with a short range
    (a drag field otherwise), a checkbox per toggle, in the header's order and with its labels.
    Hovering a property shows its name in the shader's code.
  - Switching shader keeps the values the two share by name; the others stay in the file for
    switching back. A material whose shader is missing shows "Missing (drawn as Standard)".
  - Texture slots work like any asset field (the dot picks, a texture dropped from the Explorer
    goes in, a click pings it, Delete clears a clicked one).
  - **Single-value maps** (Roughness Map, Metallic Map, Height Map) show a **Channel** (Red, Green,
    Blue, Alpha) and an **Invert** checkbox under the slot once a texture is set: which channel of the
    texture holds the value, and whether to read it the other way up (a smoothness map as
    roughness). A texture named as an ORM or ARM put in Roughness Map or Metallic Map fills both
    (green and blue); one named as a Mask Map, metallic from red and roughness from alpha, inverted.
    The other slot is filled only if it's empty (or held the texture this one did). One undo step.
  - **Colours are picked as they look on screen (sRGB) and stored linear**, the glTF rule. A colour
    field (here and in components) shows red, green and blue (0 to 255) and a swatch; the swatch
    opens the picker: a square and hue bar, then R/G/B, then H/S/V (hue in degrees 0 to 360,
    saturation and value 0 to 100), then hexadecimal.
  - **Every change is written to the `.material` file at once** (as prefab edit mode's Auto Save)
    and every instance using it updates live; a drag is one undo step; Ctrl+Z writes the earlier
    values back. Material edits never mark the scene unsaved (the scene file doesn't hold them). The
    Console stays quiet about the editor's own writes.
- **Mesh:** vertices, triangles, size and file size ("Animations only" for a file of animations),
  its skeleton (bones, and whether it's skinned) and its **Animations** (each clip's length and
  frames), when it has them, its **Humanoid** body parts (with a skeleton: "Animation" above), and its **material slots**, each with the
  mesh's own material for it (stored in the mesh's sidecar; None means the mesh file's colours).
  These are the mesh's defaults: a prefab's Materials component, or an instance's override, wins
  over them. Undoable. Its **Import Settings**: **Pivot**, **As authored** (the default: the origin
  where the file has it) or **Bottom centre** (moved to the middle of the mesh's bottom, worked out
  from its bounding box, so it stands on what it's placed on and scales from there). Applied when the
  mesh is read, never to the file; undoable. Changing it on a mesh already placed moves those placed
  copies (each keeps its position, the mesh shifts around it), and a Box collider fitted to the old
  pivot doesn't follow (Mesh and Convex colliders do). Animated (skinned) meshes are left as they are.
  **Split objects** (offered when the file holds two or more objects, a sheet of props): each object
  becomes a mesh of its own, listed under the file in the Explorer (indented, by its name), at its own
  origin (where its node was in the file), with only its own material slots (as the modelling program
  shows that object) and the file's materials in them; Pivot applies to each object.
  Below it, the objects' names and **Create a Prefab for Each** (beside the file, named after them).
  The file is untouched, and re-exporting it updates every object; off again, they leave the asset list
  (the sidecar keeps their GUIDs, so on again gives the same ones). Not for skinned meshes. An object's
  own Inspector says it's one of its file's, its Import Settings being the file's; in the Explorer it
  can't be renamed, moved or deleted on its own (right-click: **Create Prefab**, **Copy Path**).
- **Texture:** its picture (on a checkerboard, as wide as the panel; shown as the file is, the way
  an image viewer shows it), size, format and file size, and its import settings: **Flip Green**
  (green read the other way up: a DirectX-style, green-down normal map) and **Max Size** (None,
  16384 down to 256: halved until its longer side fits; the Compression row shows the memory at
  that size). Applied to its compressed copies and the packed textures it's in, which are made again
  in the background; the file never changes. Undoable. Its colour space is set by the slot it's
  used in (sRGB as a base colour or emissive map, linear as a roughness, metallic, height or normal map), so there's
  nothing to set. **Compression**: BC7 with its mips and what that takes on the GPU (a quarter of
  the plain picture), or that it's made in the background the first time something draws it, or
  "None" for HDR pictures, which are drawn as they are; **Compressed copies**: one for each way the
  texture is used (colour, normal map, data), with each file's size (`docs/assets.md`, "The texture
  cache"). With View > Debug > Compressed Textures off, it says the plain picture is drawn. There
  are no compression settings to choose.
- **Colour lookup** (`.cube`): what it is and where it's used (a Colour Lookup component's Lookup).
- **Shader:** whether it compiled ("Compiling...", "Compiled", or what's wrong, with lines), its
  name and shading model, its properties, and **Open in Text Editor**.
- **Prefab:** an **Open Prefab** button (or double-click it), whether it's a variant and of what,
  its root's components with their values (read-only), and what's inside it (nested prefabs in
  prefab blue). Its contents are edited in prefab edit mode.
- **Sound:** **Play** (Stop while it plays) and where it is, its format, length, channels, sample
  rate and file size, and its import settings: **Loading**: **Always Load** (the default: read into
  memory as a scene that plays it starts, and kept; it starts at once) or **Stream** (read a little
  at a time while it plays: music, ambience, dialogue); its **Loudness** (measured once: LUFS and
  peak); **Normalize** (played at its bus's Loudness Target, Build Settings > Audio; off by default;
  the gain on Effects shown beside it); **Loop Start** and **Loop End** (seconds: an intro heard once,
  then the loop); **Trim Silence**, **Force Mono** and **Sample Rate** (worked out once on the audio;
  Play plays the result); **Compress** (on by default: Ogg Vorbis in a built game); and **In the
  Game**, how a built game holds it. Kept in its sidecar; undoable (`docs/assets.md`, Sounds).
- **Folder, scene, other files:** what they are and where.
- Not yet available: a material preview sphere; editing several materials at once.

## Console

- Everything the engine logs, from the start of the run; also printed in the terminal.
- Info in the normal text colour, **warnings yellow, errors red**; identical lines in a row are
  counted, not repeated. Filters per level, a search box, **Clear**. Follows new messages while
  scrolled to the bottom.
- **Copy** copies the lines shown (the level filters and the search apply: untick Info and Warnings
  to copy only the errors), one a line, ready to paste. Right-click a line for **Copy**: that line
  alone.
- Rows alternate shades, as in the Hierarchy, the Explorer and Stats.
- **Errors go only here** (and the log file), never a box to click away: a game's error every frame
  would otherwise bring one a frame. The first error while playing brings the Console's tab to the
  front, without taking the keys from the game. The one box left is the editor failing to open a
  project, which closes it (the errors shown in the box).

## Help

- **Help > Documentation** opens the reference page in your web browser: this guide, writing code
  and its API, every component, assets and shaders.
- **Help > Connect an Agent** lets an AI agent work with the open project (see "Agents").
- **Help > Show Log File** shows the file every message of this run goes to
  (`%LOCALAPPDATA%\RayEngine\Logs\Editor.log`, on Linux `~/.config/rayengine/Logs/Editor.log`; the run before's is `Editor-previous.log`), with any
  crash report and its crash dump beside it: what to send when something goes wrong. Double-clicked,
  the editor opens no console window (Windows 11 24H2 or later), so this is where its messages are;
  started from a terminal, they print there too.
- **Help > About RayEngine** shows the editor's version (as `0.1.1234`; a copy built from work not
  yet merged adds the branch and the change it came from; the Console's first line says the same;
  what changed in each: [Release Notes](release-notes.md)), an installed denoiser plugin's name, and the software Ray
  Engine is built on with each one's licence; **Show Licence Files** opens the `licenses` folder
  beside the editor, with every licence's full text. Every game built with RayEngine carries the
  same folder (File > Build Game copies it). **Denoiser plugins**: the engine ships no other maker's
  denoiser. One you install (its files in the `plugins` folder beside the program) is its maker's software under its
  maker's terms, which you accept by installing it: its name shows here (not its maker's notice or marks: the editor
  shows none), File > Build Game copies the `plugins` folder
  into the game, the game's `Credits.txt` carries the notice, and the game's splash shows the plugin's line where its
  maker asks for one (File > Build Settings, **Splash**, shown while a plugin is installed: **Show the denoiser plugin's
  line**, on by default; off, the splash shows nothing of the plugin and you show what its maker asks in your own way). **If you ship a game with a plugin**, what its maker's licence asks of a released game (credits, a
  mark on the splash, telling the maker before a commercial release) is yours to meet; the plugin supplies the wording
  it proposes, nothing more.

## Agents

An AI agent that speaks MCP (the Model Context Protocol), such as Claude Code, can connect to the
editor and work on the open project: read the scene's objects and their components, the selection,
the assets, every component's fields, the Console, whether the game is playing, and a picture of
the Scene view; and change the scene as you would: place prefabs, create objects, move them, set
fields, add and remove components, rename, switch on and off, delete; make prefabs and materials;
press Play and Stop. It's **off until you switch it on**, for each project on each computer:

1. **Help > Connect an Agent**, then tick **Let agents connect to this project**. The window shows
   the address the editor listens at (`http://127.0.0.1:39150/mcp` by default; change **Port** if
   another program uses it) and the Console says so too.
2. Add the editor to your agent once. For Claude Code, the window shows the command and a **Copy**
   button: `claude mcp add --transport http rayengine http://127.0.0.1:39150/mcp`, run in a
   terminal. For the **Claude desktop app**, click **Add to the Claude Desktop App** (Windows and
   macOS), then quit the desktop app fully (its tray icon too) and start it again. The desktop app
   starts its tools as programs it talks to over their input and output rather than at an address, so
   it starts this editor's program as a small bridge (`RayEngine --mcp-bridge 39150`) that passes each
   message on to the editor you have open; nothing else of the engine loads. The button writes that
   into the desktop app's config file, the one its Settings > Desktop app > Edit config opens (on Windows
   `%LOCALAPPDATA%\Claude-Data\claude_<letters>\claude_desktop_config.json`, or
   `%APPDATA%\Claude\claude_desktop_config.json` on older installs; its tooltip names the file),
   keeping everything else in it, and leaves the file alone if it isn't valid JSON. The window also
   shows the line to add by hand, with **Copy**. Add it again if you move the engine or change the
   **Port**. While the editor is closed or the box is unticked, the desktop app's requests are answered
   with what to do. **To check it's working**: in the desktop app, Settings > Desktop app >
   Extensions > Manage should list rayengine as running; if it says it failed, the editor wasn't open
   with the box ticked when the app started (open the project, then restart the app). Other agents:
   add an MCP server of the HTTP kind at the address.
3. When an agent connects, the Console says which, and an **Agent** button appears in the Scene
   view's toolbar (beside **Stats**), lit for a moment each time the agent asks something. Hover it
   for what it did last; click it to open the window.

The window lists **What agents did**, newest first: each thing an agent asked, when, and with what.
Changes are coloured, and refusals are red (hover one for why). Tick **Only let them look** to let
agents read the scene, the assets and the Console and take pictures while refusing every change
(placing, editing, Play, building, files); the agent is told you allow only looking, and asked not
to make the change another way. **Its limit:** it governs what agents ask the editor. A coding agent
that can also write files in the project's folder (Claude Code can) could still edit them directly;
what it may do there is set in the agent's own permissions. **Stop
Agents** stops listening at once (it unticks the first box).

Only programs on this computer can connect (the editor listens on `127.0.0.1`), and requests from
web pages are refused. Every change an agent makes is one undo step, named "Agent: ..." in **Edit >
Undo** (and listed in the Console), so you can take any of it back. Scene edits wait while the game
is playing, as yours do, and an agent can't change a prefab in prefab mode. Nothing is written to
disk until you save: when an agent asks to save, the editor asks you (**Save** or **Don't Save**).
An agent can make new prefabs and materials (new files, never over existing ones; making a prefab
from an object is an undo step, the file stays); when it asks to delete assets, the editor shows
its Delete prompt, saying an agent asks (Enter doesn't answer it: click **Delete** or **Cancel**).
Unticking the box disconnects agents at once. The choice and the port are remembered with the project's layout
(`UserSettings/EditorLayout.ini`).

What an agent can ask (its tools): `get_scene` (the objects as the Hierarchy lists them, each with
its id), `get_object` (one object as the Inspector shows it), `get_selection`, `list_assets`,
`list_clips` (every animation clip, as `"<file>#<clip>"`, which `set_field` takes for an Animator's
Clip), `get_components_reference`, `get_console`, `get_state` (the scene, playing or not, the code, the
frame's time, whether you allow changes) and `capture_scene_view` (a picture of the Scene, no wider than 1024 pixels unless it
asks); for where the Scene looks from (since 2026-11-26), `get_view` (the camera's position and the
way it faces), `set_view` (a position and a point to look at) and `frame_objects` (the objects
named, or the whole scene, in view, as F does), none of which change the scene, and the last two
refused while playing (the game's camera is the view then); to change things, `place_prefab`, `create_object`, `set_transform`, `set_field`,
`add_component`, `remove_component`, `rename`, `set_active`, `delete_objects` and `select`;
`play`, `build_code` and `save_scene` (which asks you); and for files, `create_prefab` (a prefab
from an object, which becomes an instance of it), `create_material` (a Standard material with the
values given) and `delete_assets` (which asks you). And `do_steps` (since 2026-11-26): up to 50 of
the others in one call, run in order, stopping at the first that fails. A step can name an object an
earlier step made: `"$1"` where an id goes is the id step 1's result gave (make an object, then set
its fields, in one call). A picture taken as a step shows the scene as the steps before it left it; when a later step
fails, the pictures already taken still reach the agent (the result's first line says where it stopped).
An agent's app may ask you to
approve every call it makes (the Claude desktop app does); with `do_steps`, setting a dozen fields
and taking a picture is one thing to approve, not thirteen, and the request lists every step.

**While an agent is using it, the editor keeps drawing** (since 2026-11-26) even when another
window is in front, which it otherwise doesn't (you are often in the agent's app, approving): for 3
seconds after each thing an agent asks. A picture waits for 20 newly drawn frames first (a second at
most), so it shows the scene as the agent just left it. With no agent asking, an editor in the
background draws nothing, as before; minimized it never draws, and an agent's picture is then the
last one drawn.

