# RayEngine

RayEngine is an open source path tracing game engine that runs on Windows, Mac, and Linux and on NVIDIA, AMD, Intel, and Apple GPUs. It includes sky and clouds, volumetric fog, water, glass, skin, hair, cloth, procedural terrain, foliage, particles, and post processing effects.

BEFORE YOU START: RAYENGINE REQUIRES AN UP TO DATE GPU DRIVER AND FOR NVIDIA USERS, RAYENGINE REQUIRES A DEVELOPER PREVIEW DRIVER. PLEASE REVIEW THE REQUIREMENTS BELOW, AND ENSURE YOUR GPU DRIVER IS COMPATIBLE. IF YOUR DRIVER IS OUT OF DATE, RAYENGINE MAY NOT START, OR FEATURES MAY NOT WORK PROPERLY.

## Requirements

RayEngine runs on **Windows** (DirectX 12, or Vulkan), **Linux** (Vulkan) and **Mac** (Metal). Linux and Mac support are
new: they have been built and tested, but have not yet run on many real machines, so please report how it goes.

### Windows

- Windows 10/11, x64
- A GPU with hardware ray tracing and **a driver with Shader Model 6.10**. The engine uses its matrix
  operations (LinAlg, for its own denoiser), shader execution reordering (SER) and opacity micromaps
  (OMM, DirectX ray tracing 1.2); it says so when it starts if the driver lacks them. Drivers with
  Shader Model 6.10 (December 2026):
  - AMD: [AMD Software: Agility SDK Retail Edition 26.20.12.04](https://www.amd.com/en/resources/support-articles/release-notes/RN-RAD-MS-AGILITY-SDK-26-20-12-04.html)
    (Radeon RX 7000 and 9000; the matrix operations on the RX 9000 only).
  - Intel: [Intel Graphics Beta Feature Driver 32.0.101.9261](https://www.intel.com/content/www/us/en/download/934191/Intel-Graphics-Beta-Feature-Driver.html)
    (Arc B-Series, Arc A-Series, and Core Ultra processors with Arc graphics; the matrix operations on the Arc B-Series
    and the newer Core processors only).
  - NVIDIA: so far only a developer driver, [635.05](https://developer.nvidia.com/downloads/assets/secure/geforce-drivers/635.05_gameready_win11_win10-dch_64bit_international.exe),
    which needs a free NVIDIA Developer Program account to download (every RTX GPU); NVIDIA's regular Game Ready and
    Studio drivers don't have it yet.

  Microsoft keeps the list of drivers and which GPUs have each feature on its
  [Agility SDK 1.621 and Shader Model 6.10 page](https://devblogs.microsoft.com/directx/agility-sdk-1-621-retail-and-shader-model-6-10/).
- An internet connection the first time the build is set up: it downloads Microsoft's DirectX 12
  runtime (the D3D12 Agility SDK) into the build folder, and the build copies it to `bin/D3D12/`.
- Visual Studio 2026 (Community is fine) with the "Desktop development with C++" workload
- Git for Windows

### Linux

- 64-bit Linux with glibc 2.38 or later (Ubuntu 24.04, Fedora 39 or later).
- A GPU with hardware ray tracing and a Vulkan driver that offers it (ray tracing pipelines and ray queries).
- RayDenoiser, the built-in denoiser, also needs **cooperative matrices**: NVIDIA's driver has them, and so does
  Mesa's for AMD Radeon RX 7000 and 9000. RayDenoiser's network has been run on Linux on an AMD card (RX 7000
  generation, Mesa's driver). Without cooperative matrices the engine runs, but the picture stays noisy.
- DLSS on Linux: **Install** in the editor's Graphics Settings, as on Windows, on an NVIDIA RTX card with NVIDIA's own driver, 580 or
  newer. Run on an RTX 5050 laptop (driver 595). AMD FSR 3.1 comes with the engine.
- For the editor's folder picker: zenity, or kdialog on KDE (most desktops have one). Without it, you type the path.
- The engine opens its window through X11; on a Wayland desktop it runs through XWayland.

### Mac

- A Mac with an **M3 chip or newer**, and **macOS 26** or later.
- The denoiser is Apple's MetalFX, part of macOS. There is no DLSS or RayDenoiser on a Mac.
- Only to write a game's code: Apple's compiler (`xcode-select --install` in Terminal) and CMake (cmake.org, or
  Homebrew's).

macOS stops the first start, because RayEngine isn't registered with Apple (that takes a paid account):
1. Unzip the download and move **RayEngine** to your **Applications** folder.
2. Open it. macOS says it can't check it: press **Done**.
3. Open **System Settings > Privacy & Security**, scroll down to the message about RayEngine, press **Open Anyway**, and
   confirm. It opens normally from then on; each new version you download asks once more.

## Setting up a new machine

1. Install **Git for Windows**.
2. Install **Visual Studio 2026** (Community is fine) with the **Desktop development with C++**
   workload, and make sure these are ticked in its details panel:
   - MSVC build tools for x64/x86 (latest)
   - Windows 11 SDK (latest)
   - **C++ CMake tools for Windows** (provides the CMake used below)
3. Update the GPU driver.

The CMake path below assumes the Community edition; for Professional or Enterprise, replace
`Community` in the path.

## Build (Windows)

Use the CMake that ships with Visual Studio. Other CMake builds (for example MinGW's) can fail
to download dependencies with SSL errors.

```powershell
git clone --recursive https://github.com/juggrnaute/rayengine
cd rayengine

$cmake = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake -S . -B build -G "Visual Studio 18 2026" -A x64
& $cmake --build build --config Release --target RayEngine
& $cmake --build build --config Release --target RayPlayer   # the player (games without the editor)
```

The first configure downloads the DirectX Shader Compiler and a few small dependencies (kept in
`build\_deps`), so it needs an internet connection. The first build also builds the DLSS plugin
(`plugins\dlss`, into `build\_dlss-plugin`), which downloads NVIDIA's Streamline SDK (about 280 MB) for
its MIT libraries, which ship beside the plugin; NVIDIA's DLSS library itself is never bundled (the editor's Install step fetches it
for a user who accepts NVIDIA's licence). To build with none of it: add `-DRAYENGINE_BUNDLE_DLSS_PLUGIN=OFF`
to the first command. The program and its compiled shaders end up in `build\bin`.

## Build (Linux)

Ubuntu 24.04 shown; other distributions need the same packages under their own names.

```bash
sudo apt install build-essential cmake ninja-build git \
    libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev

git clone --recursive https://github.com/juggrnaute/rayengine
cd rayengine

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGLFW_BUILD_WAYLAND=OFF
ninja -C build RayEngine RayPlayer
```

As on Windows, the first configure downloads the DirectX Shader Compiler and a few small dependencies, so it
needs an internet connection. Everything ends up in `build/bin`. To run:

```bash
build/bin/RayEngine                                   # the editor
build/bin/RayEngine --project ~/Games/MyGame          # open a project
build/bin/RayPlayer --project ~/Games/MyGame          # play a game without the editor
```

Writing a game's code on Linux needs a C++20 compiler and CMake, with Ninja or Make.

## Build (Mac)

Install these once:
1. **Xcode 26** from the App Store. Open it once to finish its setup, then get its Metal toolchain, in Terminal:
   `xcodebuild -downloadComponent MetalToolchain`
2. **CMake and Ninja**: `brew install cmake ninja` (with [Homebrew](https://brew.sh)).
3. The **[Vulkan SDK](https://vulkan.lunarg.com)** for macOS, for its shader compiler (DXC). The engine doesn't run on Vulkan here.
4. Apple's **[Metal Shader Converter](https://developer.apple.com/metal/shader-converter/)**: a free download from Apple. Its
   installer puts it in `/usr/local`, where the build finds it. It isn't in this repository: its licence is Apple's own.

Then:

```bash
git clone --recursive https://github.com/juggrnaute/rayengine
cd rayengine

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build RayEngine RayPlayer
```

The first configure downloads a few small dependencies, so it needs an internet connection. Everything ends up in
`build/bin`. To run:

```bash
build/bin/RayEngine                                   # the editor
build/bin/RayEngine --project ~/Games/MyGame          # open a project
build/bin/RayPlayer --project ~/Games/MyGame          # play a game without the editor
```

A copy you built yourself starts without the Open Anyway steps.

## A build to share

One zip with only what someone needs to use the engine: the editor, the player, their shaders and docs. Not the tests, nor
anything else a build folder collects. Whoever gets it needs none of the build tools above.

### On Windows

```powershell
& $cmake --build build --config Release --target PACKAGE
```

writes `build\package\RayEngine-<date>.zip`: the editor, the player, the compiled shaders, the reference page, the
built-in content, `LICENSE.txt` and `NOTICE.txt` (RayEngine's licence: see License below), `README.txt` (for testers: what it
needs and how to start; `docs/legal/package-readme.txt`, its drivers kept in step with Requirements above), the licences, `plugins\` with the DLSS plugin and Streamline's libraries, and what compiling a
project's shaders and building its code need on a machine that never built the engine: `tools\` (the shader build
tool and Microsoft's shader compiler) and `source\` (the sources of the passes a project's shaders are compiled
into and what they include, Donut's shader headers, the engine's public headers and the project-code CMake file;
RayDenoiser and every other pass ship compiled only), with RayDenoiser's network, `raydenoiser.rdnn`, beside
`RayEngine.exe` (the build copies it there from `assets\raydenoiser`). Building a project's code there also needs
Visual Studio's C++ workload installed; the editor finds it and says so if it's missing. One thing it leaves out on
purpose: **NVIDIA's DLSS library**, even when it is installed in your own `build\bin\plugins`: whoever gets the zip
sees the editor's Install button and accepts NVIDIA's licence themselves.

### On Linux

After building (above):

```bash
ninja -C build package
```

writes `build/package/RayEngine-Linux-<date>.zip`: one folder with the same things as on Windows (the DLSS plugin is our half alone, with nothing of NVIDIA's), and its
own `README.txt` (`docs/legal/package-readme-linux.txt`). Unzip it anywhere and run `./RayEngine` in it. It runs on systems
with the same glibc as the machine that built it, or later.

### On a Mac

After building (above):

```bash
ninja -C build package-app
open -R build/package/RayEngine.app     # shows it in Finder
```

writes `build/package/RayEngine.app`, to drag to Applications, and `build/package/RayEngine-Mac-<date>.zip`, the same app to
give to others (`cmake/PackageMac.cmake`). Everything is inside the app, with Apple's shader converter exactly as Apple made
it and Apple's licence and acknowledgements. It is signed without an Apple account, so whoever downloads it does the Open
Anyway steps under Requirements. It stops, and says why, with a version of Apple's converter whose licence nobody has read
yet, or if the app would name your own folders.

**The documentation** is one page: in the editor, **Help > Documentation**; in the repository, `docs/reference.html`
(open it in a browser: GitHub shows the file's HTML, not the page). It starts with what the engine is and a first
hour with it, then every guide, the API and every component.

## Working on the engine

If you cloned without `--recursive`, run `git submodule update --init --recursive` first.

**Faster builds while working on the engine** (2026-11-01):
- Every engine C++ file is compiled side by side, as many at once as the CPU has cores (`/MP`).
- Without the player: configure once with `-DRAYENGINE_EDITOR_BUILDS_PLAYER=OFF` and building
  `RayEngine` no longer builds `RayPlayer` (about 10 s less a build). File > Build Game then copies
  whatever player was built last, so build `RayPlayer` before building a game you'll hand out.
- DirectX 12 only: a second build folder configured with `-DDONUT_WITH_VULKAN=OFF` compiles every
  shader once instead of twice (DirectX 12 and Vulkan), so a change to a shared shader rebuilds in
  about half the time. A game built from it has no Vulkan fallback: build games you hand out from
  the usual folder.
- To see where a build's time goes: add `-- /m /clp:PerformanceSummary` to the build command.

## Run

```powershell
build\bin\RayEngine.exe                       # the editor; with no project, File > New Project or Open Project
build\bin\RayEngine.exe --project C:\Users\you\Games\MyGame --headless --frames 64 --output render.png
build\bin\RayEngine.exe --project C:\Users\you\Games\MyGame --mode reference   # start in the reference path tracer
build\bin\RayEngine.exe --help
```

## Measuring against the reference

To check real time against the reference path tracer, render both headless from the same camera
and compare the linear light (a `.pfm` file: floats before exposure and tone mapping, so nothing is
clipped). `--test-still` stops time, so moving clouds and materials match the reference, which never
advances it. `--headless-window` opens a small window, for a denoiser plugin that won't start
without one; plain `--headless` runs without it.

```powershell
# The reference: 8192 frames from one camera
build\bin\RayEngine.exe --project C:\Users\you\Games\MyGame --open Scenes/Room.scene --test-still --camera 2.4,1.6,2.6,-1.5,0.8,-2 --headless --mode reference --frames 8192 --output C:\Measure\room_ref.pfm
# Real time at Performance: the last 16 of 512 frames, every 16th (to see flicker and swimming)
build\bin\RayEngine.exe --project C:\Users\you\Games\MyGame --open Scenes/Room.scene --test-still --camera 2.4,1.6,2.6,-1.5,0.8,-2 --headless-window --resolution performance --frames 512 --output-last 16 --output-every 16 --output C:\Measure\room.pfm
```

For a moving camera, add `--camera-to x,y,z,tx,ty,tz --move-frames 40`: the camera goes from
`--camera` to there and back, 40 frames each way, landing on the same place at the same frame in
every run. A reference for one of those frames: the same options with `--mode reference --move-at <frame>`.

To score a denoiser over a whole camera path, against what the real-time renderer itself converges to:
`--capture` and `--capture-targets`, then `tools/capture/score.py` (`docs/capture.md`).

## Playing a game outside the editor

`RayPlayer.exe`, beside the editor, plays a project's game on its own: no editor, full screen, a
splash while it loads, then the first scene in File > Build Settings with your code running.

```powershell
build\bin\RayPlayer.exe --project C:\Users\you\Games\MyGame              # full screen
build\bin\RayPlayer.exe --project C:\Users\you\Games\MyGame --windowed   # in a window
```

- The engine shows no menu of its own: no pause menu, no settings page. The game's code decides
  (`ray::Game::Quit()`, `ray::Graphics`: `docs/code.md`); a game without either closes with Alt+F4.
  Switching to another window pauses the game and frees the mouse; coming back carries on.
- It plays the project folder as the editor left it: the code the editor last built (open the
  project in the editor once after changing code) and the shaders it last compiled. It never
  compiles shaders itself: a shader changed since (or the other graphics API than the editor's)
  draws as Standard until they're compiled again, by opening the project in the editor, or for
  both DirectX 12 and Vulkan at once with
  `build\bin\RayEngine.exe --project <folder> --compile-shaders` (no window; says what it did). A
  game you can hand to someone: File > Build Game ("Building a game" below).
- Its graphics settings (full screen or windowed, vsync, resolution, bounces, fog
  quality) are the game's defaults (File > Build Settings > Graphics) the first time, then whatever
  the game's code last set (`ray::Graphics::Set`), kept per game in
  `%LOCALAPPDATA%\<Game name>\Settings.json`. `--windowed` and `--quality native` (or `quality`,
  `balanced`, `performance`) change them for one run.
- `--api vulkan` for Vulkan (or `--api dx12`); `--width`/`--height` for the window's size with
  `--windowed`. Without `--api`, it starts on DirectX 12, and on Vulkan where DirectX 12 can't run
  the engine (no device, or a graphics driver too old for its shaders); the log says which.
- `--debug` turns on the graphics API's own checks; `--gpu-validation` (DirectX 12) also checks,
  on the GPU, every texture and buffer the shaders read (several times slower: for finding a fault,
  not for playing). With either on DirectX 12, the driver's messages go to the Console and the log
  file, each once (and again every 100 times it repeats).

## Building a game

**File > Build Settings** (in the editor) names the game, gives it an icon, and builds it into a
folder you can copy to another Windows PC and play: double-click the game's
program. **File > Build Game** builds again into the same folder. From a terminal, the same build:

```powershell
build\bin\RayEngine.exe --project C:\Users\you\Games\MyGame --build-game D:\Builds\MyGame
```

(Building the editor's `RayEngine` target builds `RayPlayer.exe` too: the build copies it.)

On a Mac the game is one app, `<Game name>.app`, with everything below inside it, its own icon, and the graphics
libraries it needs (Apple's shader converter among them, with its licence in `licenses/`). It needs an M3 or newer and
macOS 26. It isn't registered with Apple: on another Mac its first start takes the Open Anyway steps under Requirements.

The folder holds:
- `<Game name>.exe`: the player (`RayPlayer.exe`) renamed to the game's name, with its icon. Started
  with nothing on its command line, it plays the `Game.raypack` beside it.
- `Game.raypack`: the game's data in one file: **only what the game uses**, its scenes (those in
  Build Settings) and every asset they name, and what those name in turn (prefabs, meshes,
  materials, textures; an Animator's clip brings the file it's in, as does a clip your code names in
  quotes, `Play("Run")`), with the always-loaded prefabs and every shader; meshes in their imported
  form (never the source FBX or glTF), pictures as compressed textures (BC7, made now where the
  editor hasn't yet: the first build after many new textures takes longer; a picture a terrain reads
  itself, a heightmap or a rule's image, is packed too), the Cutout leaves' micromaps, shaders compiled for
  DirectX 12 and Vulkan, and the asset table. Not the code's source or `UserSettings/`. An asset only your
  code names by its path isn't found; a scene loaded by name must be in Build Settings anyway. Each
  file is compressed (zstd) where that makes it smaller: compressed textures are made to compress
  well, trading a little closeness to the picture for a pack half to two thirds smaller on game art
  (a noisy photo, about an eighth). The build's summary gives the size before and after, and where it goes (textures, meshes,
  shaders, terrain, micromaps, the rest). A
  file in the pack changed by hand is refused when read.
- `Code.dll`: the project's code, built for the game (into `Cache\Code\Game`, apart from the
  editor's own build).
- The engine's files the player needs: its DLLs (the Visual C++ runtime), `D3D12\`, `raydenoiser.rdnn` (RayDenoiser's network), `plugins\` (an installed denoiser plugin, if any),
  `shaders\`, `assets\fonts\`, and `licenses\`, the notices that must travel with the engine.
  Not the editor, nor what only the editor uses: DirectX 12's debug layer, the reference path
  tracer's shaders, the editor's picking and outline shaders.
- `Credits.txt`: the game's credits: its assets' and the software the engine is built on (`THIRD_PARTY.md`
  says what each licence asks of a game).
- `Game.raypack` holds each scene's terrain data too (sculpting, paint, trees).

Started by double-clicking, neither a game nor the editor opens a console window (Windows 11
24H2 or later); their messages go to a log file instead: a game's in
`%LOCALAPPDATA%\<Game name>\<Game name>.log`, the editor's in `%LOCALAPPDATA%\RayEngine\Logs\Editor.log`
(Help > Show Log File), each with the run before's beside it (`-previous.log`) and any crash report.
Started from a terminal, they print there as before.

A game has no reference path tracer (the editor's View > Reference Path Tracer for checking the real-time
picture): its first start would take a minute or more longer for it. The first start on a graphics
card (and after a driver update) still waits while the driver prepares the game's shaders, a minute
or more; the splash says so and counts the seconds. Later starts are quick.

It takes a while the first time (about a minute or more for each graphics API's shaders; then only
what changed). A game can be built into an empty folder, a new one, or one a game was built into
before (its files are replaced); a folder with other files in it is refused, so a build never
deletes anything it didn't write. `RayPlayer.exe --pack <file>` still plays a pack wherever it is
(`RayEngine.exe --project <folder> --write-pack <file>` writes one alone).

## Game projects

A game is its own folder, outside the engine's source, with your files in `Assets/`:

```powershell
build\bin\RayEngine.exe --new-project C:\Users\you\Games\MyGame   # creates it, then opens it
build\bin\RayEngine.exe --project C:\Users\you\Games\MyGame
```

Every file in `Assets/` gets a `.meta` sidecar holding its GUID; commit those with your files.
The engine watches `Assets/` while it runs and logs what changes. See
[`docs/assets.md`](docs/assets.md) for the layout and what happens on rename, copy and delete.
Opening a project shows every mesh in `Assets/` standing in a row on a grey floor under a light
panel; re-export a mesh and it updates in place. Scenes and prefabs:

```powershell
build\bin\RayEngine.exe --project <folder> --create-prefabs --create-scene Scenes/Test.scene
build\bin\RayEngine.exe --project <folder> --open Scenes/Test.scene
build\bin\RayEngine.exe --new-project <folder> --create-fog-sample     # the fog test scenes (docs/assets.md)
build\bin\RayEngine.exe --project <folder> --create-glass-sample      # the glass test scene (docs/assets.md)
build\bin\RayEngine.exe --project <folder> --create-physics-sample    # crates, balls and a ramp: press Play
build\bin\RayEngine.exe --project <folder> --create-scene Scenes/Field.scene --scatter 100000
```

See [`docs/assets.md`](docs/assets.md#prefabs-and-scenes) for editing them by hand until the editor
exists. Materials are
`.material` files, assigned in each mesh's `.meta` (see [`docs/assets.md`](docs/assets.md#materials)).

A project's gameplay is C++, in `.cpp` and `.h` files anywhere in its `Assets/` folder: components (data on objects) and
systems (code run every frame while playing). **Create > Component** in the Explorer makes one; the editor builds the
code when the project opens and whenever a file is saved. The guide is
[`docs/code.md`](docs/code.md).

## The editor

The window is the editor: **Hierarchy** on the left (every instance in the
open scene), the **Scene** in the middle, the **Inspector** on the right (the selected instance),
**Console** and **Explorer** (the project's assets) below; **Stats** over the Scene (its toolbar's
Stats button). Drag a panel's tab to dock it
somewhere else, or into a tab group; the layout is remembered per project (in `UserSettings/`).
View > Reset Panel Layout brings back the default. Double-click the Scene tab (or Shift+Space) to
maximize it. The full guide is [`docs/editor.md`](docs/editor.md). Everything (the editor, writing
code and its API, every component, assets, shaders) is on one page, `docs/reference.html`: in the
editor, Help > Documentation.

Scene panel controls:
- hold the **right mouse button** and move to look around;
- **middle mouse** drag to pan; **Alt + left mouse** drag to orbit; **scroll wheel** (or
  **Alt + right mouse** drag) to zoom;
- **click** an instance to select it (it gets an orange outline), **Ctrl+click** to add or remove
  one, **Shift+click** to add; click empty space to deselect; **drag a box** from empty space to
  select everything it touches (Shift adds, Ctrl takes away); **F** frames the selection (or the
  whole scene);
- in the Hierarchy, click, Ctrl+click and Shift+click (a range) select too; double-click frames;
- drags (camera or number fields) keep going past the edge of the screen;
- **W** move, **E** rotate, **R** scale the selection with a gizmo (**Q** hides it); **Z** puts the
  handle at the active object's pivot or the selection's centre, **X** turns it local or global;
  hold **Ctrl** while dragging to snap (0.25 m, 15 degrees, 0.1 scale). The same choices are
  buttons at the top of the Scene panel.

In the Explorer, double-click a scene to open it; right-click an asset > Show in Explorer to find
it in Windows, > Rename (F2), > Duplicate (Ctrl+D), or > Delete (or press Delete) to send it and its
`.meta` to the Recycle Bin, after a prompt. Right-click a mesh > Create Prefab to make it placeable: everything in a scene is a prefab instance, so dropping a mesh into the Hierarchy or
Scene is refused with a message saying so.

**Ctrl+Z** undoes and **Ctrl+Y** (or Ctrl+Shift+Z) redoes everything, selection included; one
drag (gizmo or field) is one undo step. The Inspector shows the selected instance's Transform and
its prefab's components: drag or type into Position, Rotation and Scale; pick a mesh or material
with a field's picker button, or drop one from the Explorer onto it. A changed value overrides the
prefab for that instance only and is marked with a blue bar and a bold label; hover it to see the
prefab's value, right-click it (or the component's header) to revert.

**Ctrl+S** saves the scene (File > Save). The title shows an asterisk while there are unsaved
changes, and closing the window or opening another scene asks first (Save, Don't Save, Cancel).
A scene file changed by another program reloads, unless you have unsaved changes: then the
Console says so and yours are kept.

Messages (asset changes, errors, which mode is active) show in the Console, and also print in the
PowerShell window the engine was started from.

Render modes, switched with the number keys while the mouse is over the Scene panel, or in the
View menu:
- **1, reference path tracer** (`--mode reference`): brute-force, all bounces of light,
  with the same diffuse-plus-glossy materials as the real-time modes. Noisy at first, it keeps
  refining while the camera is still. This is the ground truth to compare reflections against.
- **2, Real time** (`--mode realtime`, default): the real-time renderer. Direct
  light plus bounce light (Stats' Direct light and Bounce light rows). Each frame stands on its own (no
  accumulation), so it stays usable while moving. RayDenoiser, the engine's own denoiser, cleans up the
  remaining noise where it can run (its network file beside the program and a graphics driver with Shader Model
  6.10); press **N** to toggle the denoiser and see the raw signal (`--no-denoiser` starts with
  it off). A denoiser plugin, where one is installed (a library in `plugins\` beside the program), can denoise instead
  (**Edit > Graphics Settings > Denoiser**; `--no-denoiser-plugin` never loads it). On a Mac the denoiser is Apple's MetalFX, built in. Where neither can run, the picture stays noisy. The Console says at startup whether a plugin
  can run on this machine, and `--denoiser-log` asks it for its own detailed log if it can't. With it
  on, View > Debug > Debug Views' reflection and diffuse views show the noisy light.
- **3, Real time, direct light only** (`--mode realtime-direct`): direct light alone, for comparison.

Mirror-like surfaces (smooth and metallic) are rendered by following the reflection and lighting
what the mirror shows directly ("primary surface replacement"), which keeps reflections clean.
Press **P** to switch it off and compare (`--no-mirrors` starts with it off).

View > Debug > Debug Views (with the editor started with `--developer-menus`) picks a view that shows one part of the image at a time in the real-time modes:
reflections (after or before the denoiser), diffuse light, reflection distance and roughness.
They help find out where noise comes from. `--view reflections` (and so on) picks one for
headless renders.

The denoiser builds up its result over a few frames, so right after the camera moves or the mode
changes the image can look soft or grainy for a moment. For headless renders of the real-time
modes, render at least 30 frames (`--frames 30`) so it has settled.


## What this downloads

The editor and games made with it download nothing on their own: nothing at start, no update checks, no telemetry.
Everything fetched from the internet, in full:

| What | From | When |
|---|---|---|
| NVIDIA's DLSS library and its licence | NVIDIA's own repository on GitHub, a fixed version, each file checked against a SHA-256 | Only when you press **Install** on the DLSS plugin in the editor and accept NVIDIA's terms |
| On Linux, with that: the part of NVIDIA's SDK that DLSS is started through, and mold, an open source linker (MIT) | NVIDIA's repository and mold's, both on GitHub, fixed versions, each checked against a SHA-256 | The same **Install**; both are used once, on your computer, and deleted |
| Streamline (the Windows DLSS plugin is built against it) | NVIDIA's releases on GitHub | While building from source on Windows |
| FSR 3.1 (Windows: AMD's libraries; Linux: the source ours is built from) | AMD's FidelityFX SDK on GitHub, a fixed commit, each file checked against a SHA-256 | While building from source |
| The shader compiler (DXC) and the Direct3D 12 Agility SDK | Microsoft, on GitHub and NuGet | While building from source |
| The libraries under `external/` | Their own repositories, as git submodules at fixed commits (one of them, Donut, fetches a few libraries of its own) | When you clone |

The editor also listens on `127.0.0.1` (this machine only) for AI agents, when that is switched on. The addresses
ending in `example.invalid` or `example.com` in `tests/` are placeholders that lead nowhere: the tests check the
plugin installer with a stand-in for downloading, and fetch nothing.

## Contact

Questions, bug reports and feedback: **rayengine@proton.me**. It's a personal project, so there are no support
guarantees, but every message is read.

## License

RayEngine is licensed under the [Apache License 2.0](LICENSE): free to use, change and share, in games you sell
too, keeping the licence and the [`NOTICE`](NOTICE) with it. A game made with RayEngine is yours, under your own terms;
the engine's parts in it carry RayEngine's licence and notices in its `licenses` folder (a game build puts them there).
RayDenoiser's network was trained from Intel Open Image Denoise's weights, also Apache 2.0. The engine ships nothing
under a vendor's proprietary licence: the DLSS plugin beside it is our own code with NVIDIA's MIT Streamline
libraries, and NVIDIA's DLSS library is installed by the user, under NVIDIA's terms. See
[`THIRD_PARTY.md`](THIRD_PARTY.md).
