# Game projects and assets

How a game project is laid out on disk, and how the engine keeps track of its files. Decision
record: [`decisions/0002-project-folder-and-asset-ids.md`](decisions/0002-project-folder-and-asset-ids.md).

## The project folder

A game project is a folder of its own, separate from the engine's source code and its install. Make one in the editor with File > New Project (or
`RayEngine --new-project <folder>`); open one with File > Open Project or Open Recent (or
`RayEngine --project <folder>`). Another project opens in a fresh copy of the editor; the recent list is kept in the user's settings folder (`%LOCALAPPDATA%\RayEngine`). A new project starts with something to work from: its materials in `Materials` (`M_Standard`, a
Standard-shader material at its defaults; `M_Mirror`, Standard with Roughness 0 and Metallic 1;
`M_Glass`, Transparent; `M_Translucent`, Translucent; `M_Cloth`, Cloth, a pale curtain; `M_Eye`, Eye, for the engine's Sphere (an eye model: Sphere Mapping off); `M_Grass`, Grass, grass that moves in the Wind;
`M_Decal`, Decal, what Hierarchy > Create > Decal puts on;
`M_Emissive`, Standard with white Emission) and one scene, `Scenes/SampleScene.scene`, open, of five
plain objects, Empties with their components, as Hierarchy > Create makes them: **Atmosphere** (the
Sky, its Clouds, the Fog and Wind, at their defaults, and a Surface Effect with the Weather shader, which
changes nothing while its Wetness and Snow are 0; Create > Atmosphere makes the same), **Post
Processing** (Exposure, Tone Mapping and Bloom, at their defaults; the other post effects go on it;
Create > Post Processing), **Sphere** (the engine's sphere, a Static Mesh with `M_Glass` in its
Materials and a Sphere Collider, at the origin), **Sun** (a Directional Light just above the horizon:
a sunset, rotation 1.5, 160, 0) and **Water** (an Ocean on the Water shader at its defaults). There
are no models or prefabs: the cube and sphere are the engine's own (below), and a prefab is yours to
make from any object when you want one (drag it from the Hierarchy into the Explorer).

**The engine's own meshes**: a 1 m **Cube** (from 0 to 1 m on every axis: its pivot on a corner, so
cubes snap and scale from an edge; one material slot, "Cube") and a 1 m **Sphere** (its pivot at its
centre, since 2026-11-18; one slot, "Sphere"), in the engine's `assets/meshes` folder, not in your project. Every
project lists them in the Explorer under **Engine > Meshes**, with the same identity in every project,
read-only: drag one onto a Static Mesh's Mesh, or make one with Hierarchy > Create > Cube or Sphere.
Their materials are set on the object (its Materials), not on the mesh. A built game packs them in
when a scene uses them, as any mesh. A light is an Empty with a light component: Hierarchy > Create >
Directional Light (rotate it to aim it: it shines along its forward, the blue arrow's opposite);
Point and Spot lights the same way (Add Component > Point Light or Spot Light, on a group or on a
lamp's prefab, so every lamp placed brings its light). Opening a project without `--open` opens the scene that was open last time
(remembered in `UserSettings/LastScene.txt`), else the project's first scene, else a new
SampleScene. A new scene (that one, or Explorer > Create > Scene) starts with an Atmosphere, Post
Processing and a Sun, as a new project's does. There is no asset preview any more (2026-10-12): a project always has a scene
open.

```
MyGame/
  Project.json   project settings
  Assets/        your files: meshes, textures, materials, scenes, prefabs, code
  Cache/         data the engine derives from Assets/ (safe to delete: made again)
  UserSettings/  your editor panel layout and last open scene (personal: not committed)
  .gitignore     keeps Cache/ and UserSettings/ out of git
  AGENTS.md      notes for a coding agent working on the project (docs/code.md, "Working with a
                 coding agent"); its last section, this machine's paths, is kept current by the editor
```

- **The project's code** is in `Assets/` too: every `.cpp` and `.h` file there is built into its library. The guide
  is `docs/code.md`.
- **`Assets/` is the project.** Everything in it is versioned in the project's own git
  repository (run `git init` in the project folder). Organise it into subfolders however you like.
- **`UserSettings/` is yours alone.** The editor remembers your panel layout there. Projects made
  before the editor existed don't list it in `.gitignore`; add `/UserSettings/` to it.
- **`Cache/` is disposable.** The engine rebuilds it from `Assets/` whenever it's missing or out
  of date. Never edit it, never commit it; deleting it is always safe (the next start is slower).
- The engine never stores project files in its own folders, and the engine's build contains no
  project content.

### `Project.json`

```json
{
  "name" : "MyGame",
  "alwaysLoaded" : [ "91d2..." ],
  "gameIcon" : "5be0...",
  "gameName" : "My Game",
  "graphics" : { "display" : "Fullscreen", "resolution" : "Performance", ... },
  "audio" : { "buses" : { "Voice" : { "compress" : true, ... } }, "ownBuses" : [ { "name" : "Footsteps", "feeds" : "Effects" } ] },
  "front" : "+Z",
  "navigation" : true,
  "navigationAgents" : [ { "name" : "Humanoid", "radius" : 0.3, "height" : 1.8, "stepHeight" : 0.3, "maxSlope" : 45 } ],
  "savedWith" : "0.1.1234",
  "scenes" : [ "6f1c...", "a03b..." ],
  "version" : 1
}
```

- `name`: shown in the window title.
- `savedWith`: the version of the engine that last saved the project (since 2026-11-26; Help > About
  RayEngine shows yours). A record only: nothing is checked against it, and it changes whenever a
  newer engine saves the project. (`version` is the file's own layout, not the engine's.)
- `scenes`: **the game's scenes**, by GUID, in order (since 2026-10-26; set in the editor's File >
  Build Settings). The game opens on the first; code loads the others by name with
  `ray::Scene::Load` (`docs/code.md`). A scene not listed isn't part of the game. With none listed
  (a project made before), playing in the editor can load any scene in the project. A new project
  lists its SampleScene.
- `alwaysLoaded`: prefabs, by GUID, made once when the game starts and kept through every scene
  load (since 2026-10-26; File > Build Settings > Always Loaded): the game's singletons, such as
  a game manager. Left out when there are none.
- `gameName`, `gameIcon`: the built game's name (its program's file name and window title) and
  icon (a picture asset, by GUID), from File > Build Settings > Game (since 2026-10-27). Left out
  when not set: the project's name and the engine's icon.
- `graphics`: the game's graphics settings the first time a player starts it (File > Build Settings >
  Graphics, since 2026-10-27): `display` (`Fullscreen`, `Windowed`), `vsync`, `resolution`
  (`Native`, `Quality`, `Balanced`, `Performance`), `bounces` (0 to 4: how many times light bounces; 0 is direct light only), `lightPicking`
  (2, 4, 8, 16 or 32, 8 by default: how many lights each pixel weighs up), `fogQuality`
  (`Low` to `Ultra`: every Fog whose Quality is `Global` follows it), `textureQuality` (`Full`, `Half`,
  `Quarter`: the textures' size in video memory). Left out while they're the
  engine's defaults (full screen, vsync, Balanced, 3 bounces, light picking 8, High fog). A
  `smokeDetail` written before 2026-11-02 is ignored: the smoke is always at its finest now.
- `navigation`: `true` when the project uses navigation (View > Navigation > Use Navigation: the
  editor's view and the game's meshes at Play); left out while off, as in a new project.
- `navigationAgents`: the sizes of things that walk (View > Navigation, since 2026-11-23): each a
  `name`, `radius`, `height` and `stepHeight` in metres and `maxSlope` in degrees, and optionally
  `maxWaterDepth` (metres: the deepest water it walks through; left out: any depth); each gets a
  navigation mesh of its own. Left out while there's just the default, one Humanoid (0.3, 1.8, 0.3,
  45: a Character's defaults).
- `audio`: the game's mixing (File > Build Settings > Audio, since 2026-11-17): `buses` (by the six's
  names: `volume` (what a player starts with, 0 to 1), `compress`, `threshold`, `ratio`, `attack`, `release`, `makeup`; `duckedBy`, `duckTo`,
  `duckAttack`, `duckRelease`), `ownBuses` (each `name`, `feeds` and the same settings), `limiter`,
  `limiterCeiling`, `musicCrossfade`. Only what differs from the defaults is written; left out when
  nothing does.
- `front`: `"+Z"`: the project's scenes and prefabs are made for objects facing +Z (decision 0017,
  2026-10-28: a model faces where its object faces, a Camera looks and a light shines along +Z, an
  object's right is -X, a positive X tilt aims down). A project without it was made before: the
  first time it's opened, every Camera, Directional Light and Spot Light in its scenes and prefabs is
  turned half round (rotation x, y, z becomes -x, y + 180, -z: the same way, now along +Z), the files
  are written back, this is set, and the Console lists what was turned. Meshes don't move.
- `version`: the file format version. An engine refuses files from a newer version instead of
  guessing. Project settings will live here as they appear; fields the engine doesn't know are
  ignored (and kept when the editor writes the file).


## Add-ons
*(2026-12-22, decision 0028.)* An add-on is something another person made for your project to use: shaders,
materials, prefabs, components and systems, together in one folder. It goes into the project's Assets, so each project
has its own, and whoever gets the project gets them too.

- **To install one**: drop its folder or its `.zip` file anywhere on the editor. A window says what it is, who
  made it, its license, and **whether it has code**; nothing is in the project until you press **Install**. Code
  runs on your computer as any program does, so install an add-on with code only if you trust its author.
- **Then it's a folder like any other**, `Assets/<its name>`: drag its prefabs into the scene, pick its shaders and
  materials, move it, change it, delete it. Its components are in Add Component once the code has built.
- **To update it**: drop the newer one on the editor. It goes over the old one wherever you moved that, and everything
  that used it still does. A file only you changed is kept as you have it, and so is anything you added to the folder. A
  file that you changed and the new version changed too becomes the new version's: the window lists those first, and
  yours is in the Recycle Bin with the rest of the old version. It also lists the code files that are new or changed.
- **A built game** has the add-on assets its scenes use, and the code of every add-on in the project. The credits
  name each add-on's author and license.

**What stops an install**: a file the project already has from somewhere else (it says which), something else in Assets
with the add-on's name, or a link in place of a file.

**Copying an add-on's folder in some other way** (Just Copy, or by hand in Windows) isn't the same: Just Copy gives its files new
identities, so its prefabs lose its materials.

### Making one

Put a file called `Addon.json` in a folder of your project's Assets, and that folder is an add-on:

```json
{
  "id": "5d0c2a7be14f4c0f9a3b6d8e7f102938",
  "name": "Swamp Kit",
  "author": "Moss & Stone",
  "version": "1.2",
  "license": "CC BY",
  "link": "https://example.com/swamp",
  "description": "Mud, reeds and glowing gas.",
  "engine": "0.1.1300"
}
```

| Field | What it is |
| --- | --- |
| `id` | 32 letters and digits (0-9, a-f) you make up once and never change: it's how an update is recognised |
| `name` | also the folder it's installed to |
| `author`, `version`, `license` | shown before installing; the author and license go in games' credits |
| `link` | its web page. Optional |
| `description` | a line about it. Optional |
| `engine` | the oldest RayEngine it works with; an older one warns. Optional |
| `credit` | `false` where the license doesn't require credit: left out of a game whose credits are set to only the required ones. Optional |

- **Share it** as a `.zip` of the folder. **Keep the `.meta` files in it**: they are the identities its own prefabs
  and materials point at.
- **Only point at its own files and the engine's.** A material that uses a texture from elsewhere in your project has none in
  anyone else's.
- Its code is compiled together with the project's and every other add-on's, so give components, systems and shaders names
  nobody else would pick ("SwampGas", not "Gas").

## Naming (2026-10-16)

A convention for your own assets, which the engine suggests but doesn't impose: its own starting
content is named plainly (the engine's `Cube.fbx` and `Sphere.fbx`, a new project's Settings, Sphere, Sun and Water).
AAA prefixes for raw assets, a category prefix for prefabs:

| What | Convention | Example |
| --- | --- | --- |
| Mesh file (FBX, glTF) | `SM_` (static mesh; `SK_` skinned, later) | `SM_Rock_01a.fbx` |
| Prefab | its kind: `Prop_` (static scenery), `Foliage_`, `Light_`, later `Character_`, `Vehicle_`, `Weapon_`, `FX_`; `Settings` as it is | `Prop_Rock_01a.prefab`, `Light_Sun.prefab` |
| Material | `M_` | `M_Rock_01a` |
| Texture | `T_` and the map: `_BC` base colour, `_N` normal, `_ORM`, `_E` emission, `_H` height | `T_Rock_01a_BC` |
| Project shader | none, or `S_` | `S_MossyRock` |
| Scene | none | `Canyon.scene` |

A mesh and the prefab placing it have different names, so the Explorer never shows two assets
called the same. The number is a different model, the letter a variation of it (`Rock_01a`,
`Rock_01b`, `Rock_02a`). The prefix names a category, not an ECS archetype: an archetype is an
entity's exact set of components and changes when one is added (a rock with or without a light
is two). The engine may later check a category (a `Light_` prefab without a light), and the
planned automatic material setup (spec 03) matches `T_Rock_01a_BC` to `M_Rock_01a`.
## Sidecar files and GUIDs

Every file in `Assets/` gets a small sidecar next to it, named after it plus `.meta`:

```
Assets/Rocks/SM_Rock.fbx
Assets/Rocks/SM_Rock.fbx.meta
```

```json
{
  "guid" : "3f2a9c1e7b4d4e0f9a8b6c5d4e3f2a1b",
  "version" : 1
}
```

The GUID is the asset's permanent identity: 32 random hex characters. Everything that points at
an asset (a prefab's mesh, a material's textures) stores the GUID, never the file name, so
renaming or moving files never breaks anything. **Commit sidecars together with their assets.**

A mesh's sidecar also holds its material assignments (see "Materials" below). It can also
hold optional provenance, for artists who want to record it: author, source, license, tools used,
whether generative AI was involved. Never required or checked. The engine keeps any fields it
doesn't know about.

### What happens when you...

| You do this | The engine |
| --- | --- |
| Drop a new file into `Assets/` | Creates its sidecar with a new GUID. |
| Re-export a file in place | Keeps the GUID and re-imports it. |
| Edit a sidecar by hand (a material assignment) | Picks the change up live. |
| Rename or move a file in Explorer, leaving the sidecar behind | Moves the sidecar along; the GUID is kept. Works even if the engine was closed at the time (it recognises the file by its contents). |
| Rename or move a file together with its sidecar (`git mv`, or both by hand) | Keeps the GUID. |
| Copy a file together with its sidecar | Gives the copy a new GUID; the original keeps its own. |
| Copy a file without its sidecar | Treats the copy as a new asset. |
| Delete a file | Leaves its sidecar in place (with a warning), so restoring the file (`git checkout`, undo in Explorer) brings back the same GUID. Delete the sidecar yourself once the asset is gone for good. |
| Break a sidecar (a git merge conflict, a typo) | Never overwrites it. The asset is skipped, with a warning naming the file, and picked up as soon as the sidecar is fixed. |
| Delete a sidecar | Gives the asset a new GUID the next time the engine starts. Anything that referenced the old GUID loses it, so don't. |
| Copy in a pack made for another engine (its own `.meta` files beside each file) | Sets each of those aside as `<file>.meta~` (ignored, kept for the Import Assistant) and writes its own. The pack's `.prefab` files are kept as plain files, never opened as prefabs. |

### Files the engine ignores

Sidecars themselves, hidden files and folders (names starting with `.`), temporary and backup
files (names ending in `~` or `.tmp`, so another engine's set-aside sidecars, `.meta~`, too), and
anything inside a folder whose name ends in `~` (a common convention for folders an engine should
skip).

### A material per surface, in the modelling program

Give each kind of surface its own material in Blender (or any modelling program) before exporting, even
a plain placeholder: `Wood`, `Metal`, `Glass`. Each becomes a slot, assigned once in the engine (and
filled in by the Import Assistant when a material of that name is in the pack), as game engines
generally expect. A file whose pieces all share one material comes in with one slot for all of them;
to give its pieces different materials anyway, the Import Assistant's **Parts** makes each piece a part of
the prefab with Materials of its own (`docs/editor.md`, "Import Assistant").

### Packs made for another engine

Store packs often come with another engine's files: a sidecar (`.meta`) beside every file, material
files (`.mat`) and prefabs (`.prefab`). They're text, and say for sure which textures make each
material and which material goes in each slot of each mesh (a mesh's slots are often named only
"Material #27"). The **Import Assistant** (`docs/editor.md`) reads them: its materials come from the
pack's material files (base colour, normal, a packed metallic-and-smoothness map with the right
channels, height, emission; tint, metallic, smoothness, cutout and see-through as numbers), its mesh
slots from the pack's prefabs, marked sure, with names filling in only what they don't say (and a
texture a material file names but the pack no longer has: the one named for that material, a guess). Not read
(yet): detail maps, and prefabs made of other prefabs (a whole room built from pieces). Once read, Tidy
offers these files to the Recycle Bin. Copied in with **Just Copy**, the files work as they are and
the Assistant can still read them later (right-click the folder > Import Assets...).

### Mesh files that link their textures

A mesh file can name its materials' pictures itself: FBX files often do (each material's base colour,
normal, specular, roughness, metalness, emission and opacity pictures), and glTF files always say
(base colour, normal, a combined roughness-and-metalness map, emission). The **Import Assistant** reads
these links too, as surely as a material file: each of the file's materials becomes one material with
its pictures wired in, and each mesh slot gets its own, marked sure ("the mesh file's own material").

- **Finding the pictures.** A link names its picture as the maker's computer had it
  (`C:/Users/them/Textures/Door_BaseColor.dds`, or `Textures\Door_BaseColor.dds` beside the mesh
  file). The Assistant looks beside the mesh file as written first, then for the file name anywhere in
  the pack (the one sharing most of the link's folders, when several match), then for the same name
  with another extension (a pack whose `.tga` files were saved again as `.png`). A link it can't find
  is left out, and the rest of that material still comes in.
- **Which maps.** Base colour, normal and emission as they are. A combined roughness-and-metalness map:
  roughness from green, metalness from blue. A specular picture whose channels differ (occlusion,
  roughness and metalness, as the Bistro and Zero-Day scenes ship them) fills roughness and
  metalness the same way, as a guess; a grey or tinted specular colour, the older workflow, isn't read.
  An opacity picture goes in the material's **Opacity Map** and makes it Cutout (left out where it's solid all over). A cut-out material
  named for hair, lashes, brows or a beard gets the **Hair Simple** shader.
- **Materials without pictures.** Once a file links any picture the pack has, all its materials come
  in, those without pictures (a light bulb, ice) by their colour, metalness and roughness. A file
  linking none says nothing for sure, and names decide, as before.
- **How light passes.** Cut out where the base colour has clear pixels. Glass by name only (`glass`,
  `window`, `crystal`, `lens`: a mesh file's material names its part, so "ToffeeJar_Label" isn't glass);
  plants by name, as without links.
- **What it couldn't follow** is said in the Console when the scan finishes, one line per mesh file:
  how many links weren't found in the pack (with the first one, as the file names it) and how many
  point at pictures it can't read.
- **Pictures packed inside the mesh file** (many FBX files, and nearly every `.glb`) are unpacked first,
  into a folder beside it (`Door.glb` makes `Door Textures`), then wired in like any others. They keep the
  names the file gives them; one with none is named by its material and map (`Door_BaseColor.png`). A
  picture the pack already has as a file isn't written twice. The Assistant says how many it unpacked.
  Kinds the engine can't read (WebP, PSD) stay inside, and the Console says how many. The mesh file itself
  isn't changed, so it keeps its size.
- **Copied in without the Assistant**, a mesh file with pictures inside comes in plain, and the Console says
  so: right-click its folder > **Import Assets...** unpacks them and makes its materials then.
- **Still by hand:** the **Skin** and **Eye** shaders for a character, and **Flip Green** on a normal map made
  the other way up.

### Where an asset came from (each file's `"source"`)

Each file's sidecar can say where the file came from, under `"source"`: the name of what it came in,
author, link, license, whether attribution is required and its text, and whether it was made with
generative AI (and which tool). Made by you: Author "Own work". Kept in the file's own sidecar, it
goes wherever the file goes, and one folder can hold files from different places (a Music folder of
tracks from three composers).

- **The Import Assistant** writes its Source page into every file of the pack at Finish (the drafts it
  made too).
- **Record Source... / Edit Source...** in the Inspector's License section: on a file, that file's; on a
  folder, every file under it, saying how many first (and, when some have another source, offering to
  write only the files with none).
- **Files dropped into a folder** whose files all share one source are offered it (**Use It**, **Edit
  First**, **Not Now**). Never given without asking: a license handed to the wrong file is worse than
  none.
- **Missing ones show**: the Explorer puts an amber dot on each mesh, texture, sound, font and colour
  lookup with no source, and the number of them on each folder holding some (View > Show Missing
  Sources turns the dots off). Code, scenes, prefabs, materials, shaders and themes are made in the
  project and never asked for one.
- **File > License Report** lists every source, the files with the same one together, and the files with
  none; **every game build writes `Credits.txt`** beside the game from it (only the assets the game
  uses). `docs/editor.md`, "License report and credits".

(Until 2026-11-20 a folder's `Source.json` covered every file under it. A project that still has one is
converted when it opens: each file under the folder without a source of its own gets it, then the
`Source.json` is removed.)

### Asset types

Recognised by extension: meshes (`.fbx`, `.gltf`, `.glb`, `.hair`), textures (`.png`, `.tga`, `.jpg`,
`.jpeg`, `.exr`, `.dds`), materials (`.material`) and colour lookups (`.cube`: a grade made in an image
editor or grading program, for the Colour Lookup post effect; see "Post effects") and fonts (`.ttf`,
`.otf`, for the game UI's Text: `docs/editor.md`, "Game UI") and themes (`.theme`, the game UI's named
values: `docs/editor.md`, "A Theme: shared colours, numbers and fonts") and code (`.cpp`, `.h`, `.hpp`, `.inl`: `docs/code.md`). Other files (a `.gltf`'s `.bin` buffers, notes) get
sidecars and are tracked, but nothing imports them. A heightmap (terrain T1) is any texture (an `.exr`'s
first channel as floats; one outside 0 to 1, in metres say, brought into 0 to 1 by its lowest and
highest, since 2026-11-16), or a `.raw` or `.r16` file (16-bit, PC byte order, square, as
Gaea and other terrain tools export): a Terrain's height step points at it by GUID and reads it itself, so
re-exporting it updates the terrain.

**Sounds** (`.wav`, `.ogg`, `.flac`, `.mp3`) are Sound
assets. The Inspector shows a sound's format, length, channels, sample rate and size, with a **Play**
button to hear it as the game plays it (Stop while it plays). Keep sounds in the project as WAV (or
whatever you have): **a game build compresses them** (below), so a sound is compressed once, at the
end, from the best copy, never Ogg to Ogg. A sound placed in the world is heard in mono from its
place, so mono is half the size for the same result (Force Mono, below). A game's pack holds the
sounds its scenes and prefabs play (a Sound Source's sound, a code component's sound field), each
as prepared and compressed (below), not compressed again by the pack, so one can be read a part at a
time.

**What's worked out on the audio** (since 2026-11-18), once, in the background, into `Cache/Sounds`
(the source file never changes); the editor plays that copy as soon as it's made (the source until
then, a second or two), so what you hear is what the game plays:
- **the DC offset** is always taken off (a cheap microphone's off-centre recording: lost headroom, a
  click where it starts and stops);
- **Trim Silence** (off by default) cuts the dead air quieter than -60 dB from the start and the
  end, 5 ms kept each side, so a one-shot starts the moment it's played. With it on, Loop Start and
  Loop End count from the trimmed start;
- **Force Mono** (off) mixes the channels into one: half the memory and size;
- **Sample Rate** (As Recorded, 44,100, 32,000 or 22,050 Hz; never raised): 22,050 is half the memory
  of 44,100, losing the treble above 11 kHz (unheard in rumbles, engines, wind).

**Compress** (on for every sound by default): a game build packs the sound as **Ogg Vorbis**, about
a tenth of the WAV's size, decoded as it plays (a little of the sound thread's time: about 1% of a
core for each stereo sound playing, none of the frame's). Off: plain 16-bit audio, nothing to decode,
for a short sound played dozens of times at once. Every compressed sound uses the project's
**Compression Quality** (Build Settings > Audio, 0 to 10, Vorbis's scale; 5 by default: about 160
kbit/s for stereo, the same as the WAV to nearly everyone; 3, about 112, for a smaller game). Each
sound is compressed once a version and quality (`Cache/Sounds/<guid>-<hash>-q5.ogg`), so the next
build reuses it; the build summary counts them and shows the sounds' size and what it was as WAV.
The Inspector's **In the Game** row says how a built game holds it ("Ogg Vorbis, mono, 22050 Hz"). A sound's
**Loading** (its Inspector; an import setting kept in its sidecar, `"import": { "loading": "Stream" }`)
says how the game reads it: **Always Load** (the default, for every sound: no automatic choice) reads
it into memory when a scene whose Sound Sources play it starts (or the first time code plays it) and
keeps it, so it starts at once every time (effects, footsteps, the UI); **Stream** reads it a little
at a time while it plays, never held (music, ambience, dialogue: little memory, a moment to start, a
disk read each play). Stats shows how many play, how many are streamed, and the files held.

**Normalize** (a sound's Inspector; since 2026-11-18) plays it at its bus's **Loudness Target**
(Build Settings > Audio; -18 LUFS for every bus by default), whatever it was recorded at: each
sound's loudness is measured once in the background (integrated loudness in LUFS, as ITU-R BS.1770
defines it and broadcast and game audio use it: pauses left out; of the sound as prepared), kept in `Cache/Sounds`, and the
sound turned up or down by the difference (at most 12 dB up, 24 down) through the volume it has
anyway: no cost while playing. Off by default: a sound plays as recorded. The Inspector shows every
sound's loudness and peak. Until it's measured (seconds), a Normalize sound plays as recorded. A
game's pack holds each Normalize sound's measure (made then if missing). The Inspector's Play
plays it without Normalize. **Loop Start** and **Loop End** (seconds) make a looping play go from the
start, then loop between them: an intro heard once (0, 0: the whole sound loops). All of a sound's
import settings are kept in its sidecar under `"import"` (`{ "loading": "Stream", "normalize": true,
"loopStart": 4.2, "trimSilence": true, "forceMono": true, "sampleRate": 22050, "compress": false }`,
defaults left out) and are undoable.

## Live changes

While the engine runs it checks `Assets/` twice a second, listing the folder on another thread so the
frame doesn't wait for it (only what changed is handled on the main one). A new or changed file is picked up
once it has stopped changing for one check, so a half-written export is never read (so a change
made by another program shows up half a second to a second later). Changes the editor makes
itself (Explorer rename, move, duplicate, delete, files dropped in, Create Prefab) are finished
when it makes them, so they are taken in the same frame, without that wait (the author noticed the
delay, 2026-10-11). Importing a new or changed mesh then takes as long as reading the file (the
mesh cache makes later starts fast). The console logs every change:

```
Assets: added Rocks/SM_Rock.fbx (mesh, GUID 3f2a9c1e...)
Assets: renamed Rocks/SM_Rock.fbx -> Rocks/SM_Boulder.fbx (mesh, GUID 3f2a9c1e... kept)
```

Checking means re-listing the folder, which is fine for thousands of files. If it gets slow on
big projects, Windows' change notifications can replace it without changing anything else.

`Cache/AssetHashes.json` remembers each file's size, date and a hash of its contents between runs.
That's how renames made while the engine was closed keep their GUIDs, and why unchanged files
aren't re-read at startup.

## Meshes

`.fbx`, `.gltf` and `.glb` files in `Assets/` are imported as meshes (FBX with ufbx, glTF with
cgltf).

- Hair as strands: a `.hair` file (Cem Yuksel's format) is a mesh too, with one slot, **Hair**, for a material on the **Hair**
  shader. Every strand becomes a thin tube of three sides, as thick as the file says (0.07 mm where it says nothing). The file's up is z, turned to ours;
  its units are taken as metres, so scale the object if the hair was made in others. At most 6 million triangles: about
  60,000 strands of 16 pieces. Past that, strands are left out evenly and the rest drawn thicker, and the Console says how many.
- Hair as cards: flat strips with strands painted on them, as most downloaded characters have. An ordinary mesh, for a material on the
  **Hair Simple** shader with Surface set to Cutout.
- **One file, one mesh.** Every object in the file is merged into a single mesh, with each
  object's position, rotation and scale baked in. Name files after what they are (`SM_Rock.fbx`)
  and keep one asset per file. (Keeping a model's object hierarchy can come later if kits need it.)
- **Axes and units are converted** to the world convention below, whatever the file was exported
  with: a Blender FBX (Z-up) arrives upright, and centimetres become metres. glTF is already in
  the engine's convention.
- **Material slots** are the file's own materials, in file order, named as in the file. Each slot
  starts with the colours the file gives it (base colour, metallic, roughness, emission) until a
  material asset is assigned to it (see "Materials"). Triangles with no material get a slot
  called `Default`.
- Imported: triangles, normals (flat ones are made if the file has none), the first set of
  texture coordinates, and (since 2026-10-28) skeletons, skinning and animations: below. Not imported
  (yet): vertex colours, the file's own tangents (the engine makes its own), cameras,
  lights, lines and points.
- **Skeletons and animations** (animation A1). A rigged file (a character from Mixamo or a store)
  keeps its skeleton (its bones, with whatever names and extra bones it has, a root bone added in
  Blender included) and each vertex's bones and weights (its four strongest, made to sum to 1);
  objects in the file hanging under a bone without a skin (a helmet on a head) follow that bone. Its
  animations become **clips**, each bone sampled 30 times a second, named as in the file (a take
  named "mixamo.com" or "Take 001" gets the file's name instead). A file with only animations (a
  "Run.fbx" downloaded without the character) imports as clips only: nothing to draw, so a prefab
  using it as a Static Mesh shows nothing. The sidecar lists the clips with a GUID each (`"clips": {
  "Run": "9b1c..." }`), made the first time, so a clip keeps its identity when the file moves.
  **Split objects** (`"import": { "splitObjects": true }`) lists the file's objects the same way
  (`"objects": { "Barrel": "4f2a..." }`): each a mesh asset of its own, its path in the asset list the
  file's and its name, `Meshes/Props.fbx>Barrel` (`>` can't be in a Windows file name), taken out of the
  file at its own origin when read. A game build packs the file once for all its objects. The
  mesh Inspector shows the skeleton (bones, skinned or not) and the clips (length, frames). A
  character stands in its bind pose (as the file was made, often arms out) until an **Animator**
  plays a clip on it ("Animating a character" below). The first import after this change (A1)
  imports every mesh again (the importer's version changed), once.
- **The mesh cache** keeps each imported mesh in `Cache/Meshes/<guid>.mesh`, so an unchanged file
  isn't parsed again on the next start. A cached mesh is only used if the source file's bytes and
  the importer version match; otherwise the file is imported again.
- **The micromap cache** keeps the opacity micromaps of Cutout leaves (docs/shaders.md, "Cutout") in
  `Cache/Micromaps/`, one file per mesh part, named from what it was made of: the opacity texture's
  content (the hash the asset database keeps of its bytes), the Alpha Clip and the part's texture
  coordinates; a game finds them in its pack the same way, without the picture. So a scene's leaves are worked out once,
  not every time it opens; change any of those and they're worked out again. Old files aren't
  cleaned up yet (they're small: a forest's leaves are a few MB); deleting the folder is safe.
- **Only the prefabs a scene uses** have their meshes, ray tracing structures and textures on the
  graphics card, in the editor and in a built game alike: those it places, and those it names in a
  field (a Prefab field of the project's components, a Particle Emitter's Prefab, a Terrain's grass
  and trees), and in turn whatever those prefabs place or name. A prefab in the project that the
  scene neither places nor names costs nothing; opening another scene (or a game loading one) lets
  the last one's go. In the editor, placing one the scene doesn't use yet loads it then (a short
  pause, about as long as an override edit). A game that spawns a prefab must name it somewhere in
  the scene (a Prefab field of a component on something in it): one it doesn't name pauses the game
  while it loads, and the Console says which and how to fix it.
- **Textures on the graphics card** stay loaded while a scene is open (whatever draws them: materials,
  the sky, the clouds, particles' flipbooks); opening another scene lets them all go and loads what the
  new one draws (shared ones read again from their compressed copies, which is quick). Stats > Memory >
  Textures lists what's loaded now.
- **DDS textures** (`.dds`, as many game assets and research scenes ship them) are read as plain
  colour, then compressed again like any picture: their own mips and blocks aren't kept. Read: BC1
  (DXT1), BC2 (DXT3), BC3 (DXT5), BC4, BC5 (a normal map's two channels: its blue is made again from
  them, so it reads as an ordinary normal map), BC7, and plain 8-bit RGBA, BGRA and RGB pixels; the
  biggest picture only, and a cube map's or an array's first face. Not read: BC6H (light beyond 0 to
  1) and the signed formats; such a file is listed as a texture but says it can't be read. Re-compressing
  an already compressed picture loses a little more detail; Resize Files can't write DDS (Max Size in
  its Import Settings does the same job without touching the file).
- **The texture cache** keeps each picture texture (PNG, JPG, TGA, DDS) compressed for the GPU in
  `Cache/Textures/<guid>-<hash>-<version>-<use>.dds` (since 2026-10-27): BC7 with its smaller copies
  (mips) made ahead, a quarter of the GPU memory of the plain picture, and loaded without decoding
  it. The editor makes each one in the background the first time something draws it (on half the
  computer's processor threads; roughly three seconds for a 2048 x 2048 picture on 8 threads), drawing the
  plain picture until then, and swaps them in when they're done (the Console says how many and how
  long). Change a picture and it's compressed again. A copy is made for each way the texture is used, the
  moment something draws it that way: colour (mips averaged as light), a normal map (mips averaged as
  directions and made unit length again, so distant bumps don't turn flat and too shiny; and
  compressed as closely as BC7 goes, without the step that makes colour and data textures pack
  smaller in a game: on a polished surface that step showed as a grid of dots in a light's
  reflection) or data
  (roughness, height: averaged as numbers). A picture assigned to a Normal Map slot gets its normal
  map copy then, whatever it was used as before; until it's made, another copy (or the picture) is
  drawn. On disk a compressed texture is about the size of a PNG (BC7 saves GPU memory and loading,
  not disk space); its blocks are made more like their neighbours where that costs little, so a game's
  pack, which compresses each file, shrinks them by half to two thirds on game art and an eighth on a
  noisy photo (the picture a little less close: the difference is hard to see; compressing takes about
  2.7 times as long). HDR pictures (`.exr`, read since 2026-11-16) stay as they are: full 32-bit floats, 16 bytes a pixel on the graphics card (a 4096 x 4096 one is 256 MB; Texture Quality doesn't make them smaller). EXR files saved with DWAA, DWAB or B44 compression can't be read (the Console says so): save them with ZIP, PIZ or none. View > Debug >
  **Compressed Textures** off draws the plain pictures, to compare. Deleting the folder is safe.
- **Packed maps** (since 2026-11-18): a material's (or a Terrain layer's) Roughness Map, Metallic
  Map and Height Map are packed by the engine into one texture of its own,
  `Cache/Textures/packed-<hash>-<version>.dds`: roughness in red, metallic in green, height in alpha
  (where BC7 keeps it most apart, so parallax doesn't band), each from the channel its slot picks
  and inverted where it asks, after its texture's import settings. One texture read instead of two
  or three, and a third of the GPU memory. A metallic map that is one value everywhere (an ORM's
  black metallic) is left out and the value used as the material's Metallic (on a terrain layer,
  only a black one: a layer's metallic is 0 without a map); a map left alone (roughness from an ORM
  whose metallic is black, or a plain roughness map) goes into a one-channel texture (BC4), at half
  BC7's memory. Where each map went is kept beside it (`packed-...json`). Made in the background like the compressed copies, the first time the
  material is drawn; until then it reads its maps one by one, as it looks the same. Change a source
  or a slot's channel and it's packed again (the name follows the sources' content and channels;
  materials packing the same maps share one). Maps from one texture are packed too (an ORM's unused
  occlusion is dropped). Sources of different sizes are stretched to the largest. A
  game's pack holds the packed textures (its materials' and its scenes' and prefabs' terrain
  layers'), made then if missing, and leaves out a texture it uses only through packed maps (the build
  says how many): its own copy would never be loaded. A texture used anywhere else too (another
  material's colour, a heightmap) is kept. Stats > Memory > Textures names a packed texture by what
  its sources' paths share and what's in it (`Packages/Rock/T_Rock (packed: Roughness, Metallic,
  Height)`). View > Debug > **Packed Textures** off reads them one by one, to compare.
- A Terrain layer's **Roughness Map**, **Metallic Map** and **Height Map** have a **Channel** and
  **Invert** under them once set, as a material's; an ORM or Mask Map put in Roughness Map or
  Metallic Map fills both. Without a Roughness Map a layer is 0.8 rough; without a Metallic Map, not
  metal.
- **Import settings** (a texture's Inspector; since 2026-11-18): **Flip Green** reads its green the
  other way up (a normal map made green-down, the DirectX style common in store assets; any
  texture), and **Max Size** (None, 16384 down to 256) halves it until its longer side fits. Kept in
  its sidecar under `"import"` (`{ "flipGreen": true, "maxSize": 2048 }`, left out at the defaults),
  applied when its compressed copies and the packed textures it goes into are made; the file never
  changes. Changing one makes them again in the background (their names follow the settings); the
  plain picture drawn meanwhile is as the file is. A game's asset table carries them. A sidecar
  edited outside the editor is read when the project opens.
- **Live re-import:** save over a mesh file and the engine re-imports it within about a second.
  A file that fails to import is skipped with a message saying why; the others stay.

### The preview (until step 4)

There are no scene files yet, so opening a project shows every mesh in `Assets/`, in path order,
standing side by side on a grey floor, lit by a large light panel above them. Adding, removing,
renaming or re-exporting a mesh rebuilds the row; the camera stays where it is. Step 4 replaces
this with real scenes.

## Materials

A material is a small text file in `Assets/` (by convention `M_<Name>.material`) naming a
surface shader and its values for that shader's properties (`docs/shaders.md`). Make one with
Explorer > Create > Material (it uses Standard) and edit it in the Inspector (click it in the
Explorer): pick the shader, then its properties. Every change is saved to the file at once and
undoable. The file is plain text, so it can also be written by hand, like this (format version 2,
step S2 of the master shaders):

```json
{
  "properties" : 
  {
    "BaseColor" : 
    [
      1.0,
      1.0,
      1.0
    ],
    "BaseColorMap" : "3f2a9c1e7b4d4e0f9a8b6c5d4e3f2a1b",
    "Metallic" : 0.0,
    "Roughness" : 0.5
  },
  "shader" : "a4ee46f5419c42d494a2393cafcc37ab",
  "surface" : "Opaque",
  "alphaClip" : 0.5,
  "copies" : 8,
  "version" : 2
}
```

- **`shader`** is the shader's GUID: `a4ee46f5419c42d494a2393cafcc37ab` is the library's Standard,
  the only shader so far (each shader's header gives its own). A shader
  the engine doesn't have draws as Standard, with a warning.
- **`surface`**: `"Opaque"` (the default, and what files from before step S4a read as) or
  `"Cutout"`: holes where the shader's Opacity is below **`alphaClip`** (0 to 1, default 0.5).
  Cutout needs a shader with an Opacity (`docs/shaders.md`, "Cutout"); with one that hasn't, the
  material draws opaque, with a warning.
- **`copies`** (Deform D3; 1 to 32, default 8): for a shader with a Deform function, how many bent
  copies of each mesh with the material its instances share (`docs/shaders.md`, "Moving
  vertices"); written in every material, read only for such shaders. A mesh with several deforming
  materials uses the first one's.
- **`perInstance`** (Deform D5; `true` or `false`, default `false`, written only when `true`): for
  a shader with a Deform function, each instance gets its own moving copy instead of sharing
  `copies` of them (water tiles whose waves must meet; `docs/shaders.md`, "Moving vertices").
- **`properties`** by the names the shader's header uses (hover a property in the Inspector to see
  its name). A number, `true`/`false`, a colour `[r, g, b]`, or a texture's GUID (from its `.meta`
  file; `""` none). A single-value map (Roughness Map, Metallic Map, Height Map) reading another
  channel than red, or inverted, is `{ "texture": GUID, "channel": "G", "invert": true }` (channels
  `"R"`, `"G"`, `"B"`, `"A"`; `invert` left out is false). A property left out uses the shader's default, so a new material's
  `properties` is empty. Values for properties the shader doesn't have are kept (switching shader
  and back loses nothing) and ignored.
- **Values multiply their textures** in the library's shaders (the glTF rule): Standard's base
  colour map by `BaseColor`, the emission map by `Emission` times `EmissionStrength`. With no
  texture, the value is used alone. So with a texture, set the value to 1 (white) to use the map as
  painted. Roughness and Metallic are the exception: a Roughness Map or Metallic Map replaces its
  number (greyed out in the Inspector while a map is set).
- **Standard's texture slots:**

  | Property | Holds | Colour space |
  | --- | --- | --- |
  | `BaseColorMap` | base colour | sRGB |
  | `RoughnessMap` | roughness, from the channel picked (red by default; an ORM's green) | linear |
  | `MetallicMap` | metallic, from the channel picked (an ORM's blue, a Mask Map's red) | linear |
  | `HeightMap` | height, white the surface (parallax), from the channel picked | linear |
  | `NormalMap` | normal map | linear |
  | `EmissionMap` | emission colour | sRGB |

  (Each shader's header says which of its textures are colour, sRGB, and which data, linear.)
  A texture whose name says it's packed fills the slots it holds when it's put in either: one named
  with `ORM` or `ARM` (`Rock_ORM.png`) sets Roughness Map to its green and Metallic Map to its blue;
  one named `MaskMap` sets Metallic Map to its red and Roughness Map to its alpha, inverted (it's
  smoothness). A map named with `Smoothness` or `Gloss` put in Roughness Map is inverted. The other
  slot is filled only if it's empty. An ORM's occlusion (red) isn't used: the path tracer finds
  occlusion itself.
  **When importing a pack**, a map named `Specular` whose channels hold different pictures (or that
  is one flat colour with unequal channels, or nearly one colour with red high and blue all or nothing,
  as a shiny floor's is) is read as this same layout, occlusion red, roughness
  green, metalness blue: the metal-rough map some packs call Specular (the Bistro and Zero-Day
  scenes', as their READMEs say). A grey or tinted Specular, the older specular-colour map, still
  isn't read.
- **Version 1 files** (before S2: `baseColor`, `roughness`, `metallic`, `emissive`,
  `emissiveStrength`, `baseColorTexture`, `normalTexture`, `emissiveTexture`; an `ormTexture` is dropped) read as
  Standard with the same values, nothing lost. The engine writes version 2 the next time it saves
  the material (the old keys go; anything else in the file stays).
- Saving a material or texture updates the view live.
- **Colours are linear** in the file (what the shader multiplies by, as glTF). The Inspector shows
  and picks them as they look on screen (sRGB): a mid grey picked as 128 is stored as about 0.216.

### Assigning materials to a mesh

Click the mesh in the Explorer: the Inspector lists its material slots, each with a material field
(step 8b). The assignments are kept in the mesh's sidecar, which can also be edited by hand. The
first time a mesh is imported, the engine lists its material slots there with empty values:

```json
{
  "guid" : "...",
  "materials" : 
  {
    "Bark" : "",
    "Leaves" : "8c1d..."
  },
  "version" : 1
}
```

Put a material's GUID (from its `.meta` file) next to a slot name and save; the mesh updates
within a second. An empty slot uses the colours the mesh file itself defines. A GUID that doesn't
point at a material gives a warning in the console and falls back to the file's colours.

### Automatic setup (later)

Setting materials up from texture names (`T_Rock_BC` into `M_Rock`, `SM_Rock` getting `M_Rock`)
was tried in step 3c and taken out: real asset names vary too much (`Mesh_Rock_01a`) for fixed
naming rules to be reliable. It will come back in a more forgiving form, probably as an editor
action that suggests assignments for the artist to confirm.

## Prefabs and scenes

The file format is in [`decisions/0003-scene-and-prefab-files.md`](decisions/0003-scene-and-prefab-files.md).
In short: a **prefab** (`.prefab`) lists its entities (a root, and children with their placement
relative to their parent) and their components with default values; a **scene** (`.scene`) has
one line per placed instance, holding where it is, what it is inside (if anything) and only what
it changes. Both are assets with `.meta` sidecars, so they can be renamed and moved freely.

Since step 7:
- **Children:** a prefab's entities after the root name a `parent`. Every instance gets them as
  its **parts** (a wall's bricks and torch), listed under it in the Hierarchy.
- **Nested prefabs:** an entity with `"prefab"` brings in a whole other prefab (a Wall's Torch),
  and holds only what the Wall changes in it. A value comes from the most specific level that sets
  it: the scene's instance, then the Wall, then the Torch.
- **Variants:** a prefab whose root is an instance of another (Torch Blue is a Torch with a blue
  flame). Editing Torch reaches Torch Blue and every instance of both, except what each changes.
- **Instances inside instances:** a scene line with `"parent"` sits inside another line, or a part
  of one; its placement is relative to it. Moving the parent moves it.
- **Group**, the engine's built-in empty prefab (`"prefab" : "builtin:Group"`, no file in Assets):
  a transform for organising a scene, an empty object.
- **Overrides, added and removed components** point at things by **address**: IDs joined by `/`,
  `5e7a91c0/MaterialSlots#88c0` being "the Materials of the torch nested as 5e7a91c0".
- **Swapping a nested prefab** on one instance: `"overrides" : { "5e7a91c0" : { "prefab" : "<GUID>" } }`
  puts another prefab where the nested one was (the Inspector's Prefab field on the part does it).
  Prefab files can do the same in a nested entity's or a variant's `overrides`.
- Files that use none of this keep `"version" : 1` and don't change; the others are version 2.

Until the editor (step 6), these commands do what its buttons will:

```powershell
RayEngine.exe --project <folder> --create-prefabs                  # a prefab next to every mesh that has none
RayEngine.exe --project <folder> --create-scene Scenes/Test.scene  # a scene placing every prefab once; opens it
RayEngine.exe --project <folder> --create-scene Scenes/Field.scene --scatter 100000
                                                                   # 100,000 instances at random spots; opens it
RayEngine.exe --project <folder> --open Scenes/Test.scene          # open a scene
```

`--scatter` spreads the instances over a square field on the ground, taking the project's prefabs
in turn, each turned about the vertical and sized between 0.8 and 1.2. The field is about one
prefab-width between neighbours, so 100,000 rocks a metre wide make a field roughly 600 m across.
It uses the same random seed every time, so two runs (or two machines) compare like for like.

Without `--open`, the project opens its last scene (see "The project folder"). While a scene is open,
saving any prefab, mesh, material or texture updates it **in place**: the prefabs change and every
instance follows without being recreated, which takes milliseconds even at 100,000 instances (the
console and the stats panel say how long). Saving the scene file itself reloads the whole scene,
which takes a second or two at that size.

**Editing by hand** (until the inspector):

- **More instances:** copy a line in the scene file, give it a new `id` (any 8 hex characters not
  used in that scene, like `0000000a`) and a different `position`.
- **Change every instance:** edit the prefab file. For example, give it its own materials by adding
  a line to its `components`, with a tag of your choosing that is unique in the file:
  `"MaterialSlots#a1b2" : { "Material.001" : "<material GUID>" }` (slot names are listed in the
  mesh's `.meta`). Every instance updates, except fields an instance overrides.
- **Change one instance:** add `"overrides"` to its line, naming the prefab's component by its ID:
  `"overrides" : { "MaterialSlots#a1b2" : { "Material.001" : "<another material GUID>" } }`.
  Delete the field (or the whole `overrides`) to revert.
- A `MaterialSlots` entry on a prefab or instance wins over the mesh's `.meta` for that slot;
  slots it doesn't mention keep what the `.meta` says (`{}` sets none: all from the `.meta`).
- **A Static Mesh is drawn only with a Materials component** (`MaterialSlots`, 2026-10-12),
  so a prefab with only `StaticMesh#...` is an invisible
  mesh (for invisible walls, once colliders exist), and the Console says so when it loads. Prefabs
  made with Create Prefab have both; an older one made with only a Static Mesh shows again after
  adding `"MaterialSlots#a1b2" : {}` to its components.

**Rules the engine follows** (from the spec, tested in `tests/PrefabTests.cpp`):

- Editing a prefab reaches every instance, except the fields an instance overrides (cases A to C).
- An override covers one field: the rest of that component still follows the prefab.
- Deleting a component from a prefab removes the overrides on it from instances (case F), with a
  warning; the scene file loses them on its next save.
- An instance whose prefab is missing stays in the scene (not drawn), with a warning, and nothing
  about it is lost when the scene is saved.
- Instances of one prefab share storage; a material override puts an instance in a second table
  for that combination. Storage grows with prefabs and override combinations, not instance count.
- A plain instance stores only its transform, its ID, its prefab and its rotation as written:
  152 bytes of components, about 290 bytes in all with the ECS's bookkeeping (measured in
  `tests/ScaleTests.cpp`). Overrides, unknown fields and a missing prefab's path go in a separate
  component that only instances using them carry.

Prefabs are edited in the editor's prefab edit mode (step 8a; double-click a prefab in the
Explorer, see `docs/editor.md`); hand edits of the file still update live. Not yet: lights or
other components besides `StaticMesh` and `MaterialSlots`. A scene holds only what was placed in it
(2026-10-11): the floor and light panel of the asset preview were added to scenes too
until then; now a scene is lit by its own emissive meshes (an empty or unlit scene is dark, since
there is no sky light yet).

### Making a prefab from the scene

Build something in the scene (a Group with things inside it, or an instance you've changed) and
drag its Hierarchy row into the Explorer: `<name>.prefab` appears in the folder you drop it on,
and the row becomes an instance of it with nothing overridden. A Group becomes an original prefab
(its added components on the root, what was inside it as children). For an instance of a prefab
the editor asks (step 8a): **Original** makes a new prefab of its own with the
instance's changes baked in (its nested prefabs stay nested), **Variant** makes a variant of that
prefab with the instance's changes as the variant's.

### Making and editing a prefab on its own (step 8a)

Explorer > right-click a folder > Create > Prefab makes an empty `New Prefab.prefab` (a root with
no components). Double-click a prefab to open it in prefab edit mode: only the prefab is shown,
on a grey floor under a light panel (neither is saved), and everything changed there is the
prefab's, for every instance. With Auto Save (on by default) each edit is written to
the file at once. Deleting a component or child that instances or other prefabs override takes
those overrides away; the Console says how many, in how many scenes and prefabs, and undo brings
them back (the open scene's at once; other files lose them only when next saved).

**Component order.** A prefab's components are listed in the order the file's `"componentOrder"`
gives (dragging headers in prefab mode sets it). Without it, the default: Static Mesh, Materials,
then the rest by ID. The field is written only when the order differs from the default.

### Trying nested prefabs

`tools/make-nested-sample.ps1` writes a set of nested prefabs
into a project made with `--new-project`: a **Torch** (a stick with a Flame child), its variant
**Torch Blue**, a **Wall** with a Torch nested in it (the Wall makes its torch's flame smaller), a
**Floor**, three materials, and `Scenes/NestedTest.scene` placing them, with one wall whose torch
the scene turns blue and a Group "Walls" holding two walls. The flames are emissive, so the scene
is lit. It never overwrites anything.

```powershell
cd C:\Users\you\dev\rayengine
.\build\bin\RayEngine.exe --new-project C:\Users\you\dev\NestedTest   # close it again
powershell -ExecutionPolicy Bypass -File tools\make-nested-sample.ps1 -Project C:\Users\you\dev\NestedTest
.\build\bin\RayEngine.exe --project C:\Users\you\dev\NestedTest --open Scenes/NestedTest.scene
```

Then edit `Assets/Prefabs/Torch.prefab` in a text editor and save, with the engine open:
- Change the Flame's `"scale" : 0.14` to `0.3`: the standalone torch's flame grows; the wall
  torches keep the Wall's 0.1 and Torch Blue keeps its 0.2 (spec cases A and B).
- Change `M_Flame`'s colour, or give the Flame another material: every torch changes except the
  blue ones (case C, and the variant).
- Copy the Stick entity, give it a new `id` (8 hex characters) and another `position`: it appears
  on every torch, inside walls too (case D).

And in the editor: open a wall's arrow in the Hierarchy, select its Torch, and drop
`Prefabs/Torch Blue.prefab` on the Inspector's Prefab field (or pick it with the dot): that wall's
torch becomes a Torch Blue, the others stay. Right-click the field > Revert to Prefab Value to swap
it back. (The Stick and the Flame are plain children of the Torch, not prefabs of their own, so
they have no Prefab field.)

### Value components: Fog (the fog spike)

Components made of plain settings. The first is **Fog** (called Height Fog until 2026-10-14; still `"HeightFog#<tag>"` in files, so older ones read): put it on a prefab (Add Component in prefab mode) or on any instance (a Group named
"Fog", say), and the renderer uses the first one that is switched on and drawn. Its fields, all
written out when the component is added:

| Field | Meaning | Default |
| --- | --- | --- |
| `enabled` | on or off | `true` |
| `attenuationDistance` | metres you can see through it below `baseHeight` (smaller is thicker) | `50` |
| `baseHeight` | below this height the fog is at its thickest | `0` |
| `maximumHeight` | above this, almost none left (about 2% of the base thickness) | `50` (20 before 2026-10-18) |
| `albedo` | its colour, linear `[r, g, b]` | `[1, 1, 1]` |
| `anisotropy` | -1 back, 0 even, towards 1 forward scattering (shafts glow towards lights) | `0.6` |
| `maxDistance` | metres from the camera the fog is lit by the scene's lights; beyond, it only hides | `128` |
| `quality` | how finely the lit fog is computed: `"Global"` (the game's graphics settings' Fog Quality, since 2026-10-31), or this fog's own: `"Low"` (16 px cells, 64 slices), `"Medium"` (8 px, 64), `"High"` (8 px, 128), `"Ultra"` (4 px, 128) or `"Custom"` (saved by name); the presets take one light sample per cell per frame | `"Global"` |
| `cellSize` | Custom only: screen pixels per fog cell, across (4 to 32) | `8` |
| `sliceCount` | Custom only: fog cells in depth, camera to `maxDistance` (16 to 256) | `64` |
| `raysPerCell` | Custom only: light samples per cell per frame (1 to 16; more for moving or flickering lights) | `4` |
| `shader`, `shader.<Name>` | a Volume shader that shapes the fog, by GUID, and its settings (the shader guide, "Volume shaders"); `""` for none: even fog | `""` |

Missing or unreadable fields use their defaults (with a warning); fields this engine doesn't know
are kept. (Files without `quality`, such as those written before the quality settings, get High, the
default. A `quality` name this engine doesn't know reads as High too.) The reference path tracer
(View menu, or `--mode reference`) shows the fog as true volumetric fog, for comparison (fog
plan F3). Overrides work as for any field (`"overrides" : { "HeightFog#0f0f" : { "anisotropy" :
0.3 } }`). Since step F2 of the fog spike the fog is lit by the scene's emissive surfaces, with shadows (light shafts), within `maxDistance`; beyond it, it only dims. The reference path tracer gets fog in F3.

### Trying the fog

```powershell
.\build\bin\RayEngine.exe --new-project C:\Users\you\dev\FogTest --create-fog-sample
```

makes a project with the starter cube and `Scenes/FogTest.scene`: a closed 10 x 4 x 10 m room (the
cube scaled into a floor, walls, ceiling and a pillar) with a doorway in its south wall, a bright
light panel 3 m outside the doorway, and a `Fog` instance (`Prefabs/Fog.prefab`, Max Distance
32 m so the lit fog's slices are spent on the room). The shafts read best from the side, looking
across the doorway; facing the door they point at you and show as a glow. It also makes
`Scenes/FogTorches.scene`: the same room with 30 small orange torches (`Prefabs/FogTorch.prefab`,
12 cm cubes) along the west, east and north walls, many small lights next to the big panel (fog
plan F4b). For an existing project made with `--new-project`, use
`--project <folder> --create-fog-sample`: it makes whichever of the two scenes is missing.

### Trying glass

```powershell
.\build\bin\RayEngine.exe --project C:\Users\you\dev\FogTest --create-glass-sample
```

adds `Scenes/GlassTest.scene` to a project made with `--new-project` (master shaders S5a): a row
of Transparent things in front of a red, white and blue striped wall, under a light panel: a clear
glass sphere (a lens: the stripes upside down), a frosted one, a green glass block, a block of
water with a red cube in it, and a small diamond; at the sides, a solid glass pane 2 cm thick and
a Thin pane made of one quad (`Models/Model_Quad.fbx`), which should look nearly the same. It adds
`Models/Model_Sphere.fbx` (1 m across, pivot at the bottom); materials and prefabs go in
`Materials/GlassTest/` and `Prefabs/GlassTest/`. **Path Tracing (reference)** is the truth;
the real-time view (S5b) should match it closely for the smooth glass (the lens image, the
colours, the panes), with plain coloured shadows where the reference focuses light (caustics),
and the frosted sphere showing the same image blurred (S5c).

### Post effects

How the renderer's light becomes the picture on screen, each a value component like Fog: put them
on the Settings prefab (Add Component in prefab mode) or any instance. As with Fog, the first one of
each kind that's on and drawn counts (a second is reported in the Console). Both renderers go through
them, so the reference and real time are compared alike. A new project's Settings has Exposure, Tone
Mapping and Bloom; add the others with Add Component. The colour grading components change nothing
at their defaults; the lens effects show at theirs. Their cost shows in the Stats panel's **Post
effects** rows.

- **Exposure**: how bright the picture is, in stops. **Mode** Fixed (as set) or Automatic: measured
  from the picture every frame (its brightness, the darkest 40% and brightest 5% of pixels left out),
  so a cave and a sunny field both look right; it adapts over a moment (**Adapt to Light** quicker
  than **Adapt to Dark**, as eyes do) within **Minimum** and **Maximum**, and **Exposure** is added
  to what's measured. Opening a scene starts it afresh. Costs a few hundredths of a millisecond.
- **Tone Mapping**: the curve from light to the screen: AgX (the default), Neutral, ACES, None,
  Reinhard.
- **Bloom**: bright light glowing into its surroundings. **Lens Dirt**: a picture of smudges and
  dust (dark, with lighter specks), stretched over the screen, which the glow lights up where bright
  things are; **Lens Dirt Intensity** how strongly. **Halation**: a tight reddish fringe just outside
  the brightest edges (the sun, a bright sky against a dark dune, a lamp), as film gives when light
  bounces off its back and exposes its red layer again; only light brighter than white makes it.
  **Halation Colour**: red to orange, as film's. It works with the Bloom's Intensity at 0 too.
- Colour grading, all worked into one small table (32 x 32 x 32) when a setting changes, so each pixel
  pays one lookup however many are used (the table takes well under a tenth of a millisecond to
  make):
  - **White Balance**: **Temperature** (warmer above 0, cooler below) and **Tint** (more magenta
    above 0, greener below).
  - **Colour Adjustments**: **Contrast** (around middle grey), **Colour Filter** (multiplies the
    light), **Hue Shift** (degrees around the colour wheel) and **Saturation** (-100: black and white).
  - **Channel Mixer**: how much of the light's red, green and blue makes each of the red, green and
    blue shown (`[1, 0, 0]`, `[0, 1, 0]`, `[0, 0, 1]`: as it is).
  - **Lift Gamma Gain**: three colours tinting the darks (Lift), the middle (Gamma) and the brights
    (Gain), white for none, each with an offset that brightens or darkens that part.
  - **Shadows Midtones Highlights**: three colours, each with an offset in stops, for the dark part
    of the picture (below about 30% brightness on screen), the middle and the bright part (above about
    55%).
  - **Split Toning**: the darks and the brights each leaning towards a colour (middle grey for none),
    **Balance** moving where one gives way to the other.
  - **Colour Lookup**: a `.cube` table from an image editor or grading program (3D, 0 to 1, up to 64
    a side; a 1D table or another range is refused with the reason in the Console), **Contribution**
    how much of it. **Input**: what the table expects. Screen Colours (most looks made for video,
    Rec709): applied to the finished picture, after the other grading. Film Log (Cineon): print film
    emulations (Kodak 2383 and the like, and tables named "Cineon" or "log") take film scanned to log;
    the light is given to them that way and the table stands in for the tone curve (its output read as
    a video picture), the grading after the tone curve still applied after it. A table that looks far
    too dark and contrasty wants Film Log.
  The grading before the tone curve (white balance, filter, mixer, contrast, hue, saturation) works
  on the light; the rest on the screen's colours after it.
- Lens effects, each a few instructions at the end:
  - **Vignette**: the edges and corners darken (**Intensity**, **Smoothness**), towards **Colour**.
  - **Chromatic Aberration**: colour fringes towards the edges.
  - **Film Grain**: fine noise, new every frame (**Intensity**, **Size** in pixels, **Response**: how
    much less grain the bright parts get).
  - **Lens Distortion**: straight lines bowing outward (above 0) or inward (below); **Scale** above 1
    zooms in to hide the stretched edges.
- **Aspect Ratio**: the picture's shape: **Shape** 2.20 : 1 (70 mm film), 2.39 : 1 (today's wide
  cinema), 1.85 : 1, 16 : 9, 4 : 3 or Custom. Wider than the screen leaves black bars above and below,
  narrower at the sides. The view is the whole screen's with the bars laid over it (cropped), so
  nothing moves when you switch it on. A game draws only the picture: 2.20 : 1 on a 16 : 9 screen is
  about a fifth fewer pixels, so a little faster. The editor's Scene view draws the whole picture
  with the bars over it, dimmed while editing (you can still click under them), black while playing.
- **Heat Haze**: the far scene shimmering, as air over hot ground bends light: **Intensity**, from
  **Start Distance** to **Full Distance** (metres; strongest from there on), **Size** of the ripples
  and **Speed**. The sky itself stays still; the ground's edge against it wobbles. Only the real-time
  renderer has it (it reads each pixel's distance). A few hundredths of a millisecond.
- **Lens Flare** (2026-11-17): the sun's flare, as a camera lens makes it. **Ghosts** (0 to 8):
  faint shapes of the lens's iris along a line from the sun through the screen's middle and out the
  other side, swinging round as the view turns (each its own size, strength and coating colour);
  a **Glow** round the sun; a **Starburst** of thin rays from it. **Intensity** (0.1 by default: a
  photograph's is faint), **Ghost Size**, **Blades** (the iris: 0 round, 5 to 9 a polygon with that many
  sides, 9 by default, nearly round, as a modern lens's; 6, the hexagons of older lenses; the rays come
  from the same blades: 18 for 9), **Starburst** (0.5 by default), **Coating Colour** (how tinted the ghosts are: greens,
  purples, ambers), **Colour Fringe** (red and blue edges), **Tint**. It fades as the sun goes behind
  trees, rocks or hills (64 points over the sun's disc in the renderer's distances, eased over a tenth of
  a second so branches passing don't flicker it), as the sun leaves the picture (gone a tenth of the
  picture past the edge), and with the sun's strength (none at night). Only the sun flares: lamps and
  fires don't (a real lens barely flares from a light that dim). Clouds don't cover it yet, and the
  reference path tracer doesn't draw it (it has no distances). The lens dirt lights up with it. Cost:
  a few hundredths of a millisecond (Stats: "Post effects: sun flare" for the cover; the drawing is in
  the last step). (A flare made from the screen's bright light was tried first and taken out: blurry.)
- **Depth of Field**: what's nearer or further than the focus blurred, as a camera lens does: **Focus**
  Manual (sharp at **Focus Distance**, in metres) or Centre (sharp on whatever is in the middle of the
  screen, the focus following it at **Focus Speed**); **Aperture** (the f-number: lower blurs more),
  **Focal Length** (millimetres, as on a full-frame camera: longer blurs more; the view's width stays
  the camera's field of view), **Max Blur** (the largest blur, in percent of the screen's height) and
  **Quality** (Low, Medium, High: 16, 32 or 64 neighbours gathered per pixel). It blurs the finished
  picture by each pixel's distance (at half size), not by tracing rays through a lens, so the edge of a
  blurred thing in front of a sharp one is approximate. Costs about 0.2 to 0.4 ms at 1440p on Medium
  (High about twice that): the Stats panel's **Post effects: depth of field**. Only the real-time
  renderer has it (the reference view isn't blurred), and debug views aren't.

#### Recipe: a wide 70 mm film look

For an epic, wide film look (a desert at midday, say), on the Settings prefab:
1. **Aspect Ratio**, Shape 2.20 : 1.
2. **Bloom**: Halation 0.3 to 0.6; Intensity a little lower than usual (0.05).
3. **Film Grain**: Intensity 0.05 to 0.1, Size 1, Response 0.9 or more: 70 mm's grain is very fine.
4. **Vignette**: Intensity 0.15 to 0.2, Smoothness 0.6 or more.
5. **White Balance**: Temperature 10 to 20 for warm sunlight; **Colour Adjustments**: Saturation 10 to
   20, Contrast 5 to 10. Or, instead, a print film emulation `.cube` (a Kodak 2383 one) in a **Colour
   Lookup**, Input Film Log (Cineon), Contribution 1: it brings its own contrast and colour, so leave
   the others at their defaults. (A table made for video input: Input Screen Colours.)
6. **Heat Haze** over hot ground: Intensity 0.2 to 0.4, Start Distance 30, Full Distance 500.
7. Leave Chromatic Aberration and Lens Distortion off: the lenses those films used were very clean.

### Animating a character

A skinned mesh (a rigged character, "Meshes" above) moves when an **Animator** plays one of its clips
(animation A2). Make a prefab from the character's file as from any mesh (Explorer: right-click >
Create Prefab), place it, and **Add Component > Animator** on it (or on an object above it: an
Animator plays on the skinned meshes of its object and of everything under it).

- **Clip**: the animation. The picker lists every clip in the project's mesh files, the character's
  own and those in files of animations only (hover one for its file and length); dropping a mesh file
  from the Explorer on the field takes its first clip. A clip plays on the character it was made for,
  on any skeleton rigged the same way (its bones of the same names, exactly or ignoring letter case and
  a prefix such as `mixamorig:`), and on any other humanoid ("Humanoids" below). Bones the clip
  doesn't move keep their rest pose; the Console says once which bones those are, so a twisted
  character can be explained.
- **Speed** (1 as made, negative backwards) and **Loop** (off: it stops on its last frame).
- **Mode** (animation A3), in the editor and in Play alike:
  - **Play Clip**: plays the clip. In Play (and a built game) from its start, until game code plays
    something else (`docs/code.md`, "Animator"). While editing, the rest pose (as the file was made)
    unless **Animate in Editor** is on: then it plays while you edit too (idle characters stay alive
    while you set the scene).
  - **Hold Pose**: the clip held at **Moment** (seconds into it), in the editor and in Play: place a
    character in a pose (sitting on a chair, leaning on a wall, lying on the ground) and see it while
    you move it, without playing the game. It stays so in Play until game code plays something.
- **Animated** (on the **Static Mesh**, shown only for a skinned mesh): on (the default), the Animator
  moves the mesh live, each placement with its own copy (below). Off, it's a still mesh: bent once,
  when the scene's meshes are made, into the pose an Animator above it holds (Hold Pose), else its rest
  pose; every placement in the same pose shares one copy and it costs nothing each frame (a Mesh
  Collider still has the mesh as imported, for now: give a posed figure a Box or Capsule). For set dressing frozen in a pose (a crowd seated in a stand, figures
  lying on a battlefield): no baking by hand, no extra files; change the Moment or the clip and it's
  bent again a moment after you stop dragging. Fine posing is quicker with Animated on (it follows the
  slider live); untick it when done. An Animator playing a clip above a still mesh doesn't move it
  (the Console says so once). Can be overridden per instance (one guard of a prefab frozen as a statue).

**Root Motion** (animation A6c, on the Animator, for Play Clip): a clip that travels by itself (a
vault, a roll, a lunge, a walk exported moving forward) normally springs back to where it started each
time round. **Off** (the default) plays it so. **Move the Object** takes the travel out of the pose
(it plays in place) and moves the Animator's object by it instead, along the ground, turning it too:
through its **Character** when it or an object above it has one, so walls and slopes stop it, else its
Transform. **Report Only** takes it out of the pose and moves nothing: game code reads it and moves the
character itself (`docs/code.md`, "Root motion"). The travel is the root bone's (a humanoid's hips,
else the skeleton's first bone) along the ground and its turn about up; its height stays in the pose.
In the editor a clip with Root Motion on plays in place. A few more samples of the clip a frame per
character with it on (the Stats panel's Animation row).

**Events** (animation A6b): named moments in a clip, for game code to act on ("Footstep" at 0.4 s and
0.9 s of a walk; "Hit" where a swing lands; "Release" where a throw lets go). Click the clip's file in
the Explorer; in the Inspector, under **Animations**, open the clip. Its **timeline**: click or drag
along it, and every character in the scene whose Animator plays that clip shows that moment (while
editing), so you can find the frame the foot touches down. **Add Event** puts one there (named as the
last one, so a second footstep is one click); each event below has its name, its time (drag or type)
and **Here** (move it to the moment chosen); right-click one to remove it. Saved in the file's sidecar
(`"events": { "Walk": [ { "name": "Footstep", "time": 0.4 } ] }`) at once, undoable. While playing, an
Animator fires an event as its clip passes it (round a loop too, and backwards), and game code asks
`Fired("Footstep")` (`docs/code.md`, "Animator"). A blend fires the events of the clip that weighs
most (a walk and a run blended step once, not twice); a layer fires its own while it counts. Nothing
fires while editing. Costs nothing for clips without events.

**Humanoids** (animation A5): a clip made for one human figure plays on another, though its bones are
named differently (a store's animation pack on your own character) and it is taller, shorter or stands
differently (arms hanging down or held out). Nothing to set up for the usual rigs: when a file is
imported, its bones are matched by their names to a list of body parts (hips, spine, chest, neck,
head, shoulders, upper and lower arms, hands, upper and lower legs, feet, toes, and three joints of
each finger). Names as Mixamo, Blender's Rigify, and most exporters give them are recognised: `Left`
and `Right`, `_l`/`_r`, `.L`/`.R` and `L `/`R ` mark the side; `UpLeg`, `thigh`, `calf`, `shin`,
`clavicle`, `ForeArm` and the like the part; the spine bones between the hips and the neck are taken
in order.

- **The file's Inspector** (click the file in the Explorer) has a **Humanoid** section: how many
  parts were found, and each part's bone. A figure needs hips, spine, head, both arms (upper, lower,
  hand) and both legs (upper, lower, foot) to count as a humanoid; the others are used when there.
  When one is missing or wrong, pick its bone from the list (searchable); **None** takes a part
  away. What you pick is kept in the file's sidecar (`"humanoid": { "Head": "DEF-spine.006" }`),
  so it survives re-importing; right-click a part and **Guess Again** (or **Guess All Again**)
  forgets it. Undoable. Fingers fold under **Fingers**. The same goes for a file of animations
  only: its skeleton is matched the same way.
- **When it's used**: when both the clip's file and the character are humanoids and aren't the same
  rig (every body part's bone found in the other under the same name, as Mixamo's figures and their
  animation files are). The same rig plays by bone
  names, exactly as made. When only one of the two is a humanoid, the clip plays by bone names, and
  the Console says once which parts are missing and where to pick them.
- **How**: each body part turns as the clip's part turns from its own standing pose, so a clip made
  on a figure with its arms hanging down still holds them where it means to on a figure built with
  its arms out. The hips move as far as the clip's, scaled by how long the legs are against the
  clip's figure's (a short character's run doesn't slide). Then the feet are put where the clip's
  feet are, scaled the same way from the hips, the knees bending in the way they already bend, so
  planted feet stay planted. Bones that aren't body parts (twist bones, a cape, a tail) keep their
  standing pose.
- **Limits**: both figures should face the same way and stand on the ground in their files (as
  exported figures almost always do). No joint limits: a clip that bends an elbow backwards does so on
  every figure. Twist bones don't share the forearm's twist. The hands aren't kept on what they hold
  (two-handed props on figures of different sizes may drift apart). Costs a little more than playing
  by names: a few matrix multiplies per body part, per character, per frame its pose changes.

**Moving a face** (blend shapes): a blend shape is a pose the character's artist made of part of the mesh:
a smile, an open jaw, a closed eye. They're imported from FBX (blend shapes, morphs) and glTF (morph
targets) with their names; the mesh file's Inspector says how many it has.
- **From a clip**: a clip that has them (a face capture, an animated head) moves them whenever the
  Animator plays it, with nothing to set. Names written differently for the same shape match
  (`Jaw_Open` and `jawOpen`; `mouthSmileLeft` and `Mouth_Smile_L`), so a clip made for one head often
  works on another. Clips fade and blend their shapes as they do their bones. A layer moves the face if
  it has no mask or its mask includes the head.
- **By hand**: **Add Component > Blend Shapes** on the character, or on an object above it, gives a slider
  for each shape, 0 to 1. What a clip does is added to it.
- **From code**: `ray::BlendShapes` (`docs/code.md`, "Blend Shapes").
- The mesh has to be **Animated** (on its Static Mesh; on by default). A head with no skeleton works too.
- Things on a **Socket** follow the bone, not the face: strand lashes on the head's bone stay open when
  the eye closes. Where one shape goes through others on its way (an in-between), only the last is
  imported, and the Console says so.
- It costs memory, by how many points each shape moves: about 4 MB on the graphics card for a head of
  14,000 points with 152 shapes, 67 MB for a very detailed character with 270. A face holding still costs
  no time.

**Sockets** (animation A4): things held on bones (a sword in a hand, a torch, a hat). Make an Empty
under the character (in the scene, or in its prefab so every copy has it), **Add Component > Socket**,
and pick its **Bone** from the skeleton's list; or click **Add Socket...** under the Static Mesh of a
skinned mesh, which does both (an Empty named after the bone, "RightHand Socket"). The Empty now
follows the bone every frame (in a held pose in the editor, and while playing), and its Transform is
its offset from the bone: move and turn it with the gizmo to set the grip. Whatever hangs under it
follows. The skeleton is the skinned mesh on the object the socket hangs under, else the first one
below that object (a character whose model is a child). A still mesh's sockets (Animated off) hold
its held pose. The bone's place and turn are followed, not its scale (a file in centimetres scaled
down in its root bone would otherwise shrink what the socket holds). A Socket on a bone the skeleton
hasn't is an ordinary child (the Console says so once). Each costs a few matrix multiplies a frame.

How it's drawn: each placed Animated character gets its own copy of its vertices (and of its ray tracing
structure), moved on the GPU by its bones every frame its pose changes, so its shadow, reflections and
bounce light move with it, and the renderer's reuse of earlier frames (motion vectors) follows each vertex. A character
holding still (Hold Pose, the rest pose, an Animator switched off) costs nothing once settled. The cost shows in
the Stats panel's **Skinning** and **Skinning refit** rows (with **TLAS build**), and its "Characters"
line counts them; **View > Debug > Measurements > Freeze Characters** holds every pose, to compare.
Limits: up to 256 placed copies of one character get poses of their own (more share them); up to 1,024
bones a skeleton; a material's Deform (wind) doesn't run on a skinned mesh.

### Terrain (terrain T1)

A **Terrain** component (Hierarchy > Create > Terrain, or Add Component > Terrain) is the engine's own heightmap terrain. It lies from its entity's position along +X and +Z (its rotation and
scale don't apply). Its fields:

| Field | Meaning | Default |
| --- | --- | --- |
| `enabled` | on or off | `true` |
| `width`, `length` | metres along X and Z | `1000`, `1000` |
| `height` | metres from the lowest point (the entity's height) to the highest (a heightmap's white) | `600` |
| `heightResolution` | samples along each side, saved by name: `"129"` to `"4097"` | `"1025"` (1 m apart over 1 km; 513 until 2026-10-18) |
| `splatResolution`, `detailResolution` | for layer rules, and grass painting (T7b) | `"512"`, `"1024"` |
| `detailDistance` | metres from the camera grass grows to (T7) | `300` (80 until 2026-10-18) |
| `grassThinFrom`, `grassMaxWiden` | past Thin From, grass thins as the square of the distance and each clump widens (not taller) to cover, up to Widen Up To times; 1 turns it off | `100`, `3` |
| `trees` | tree types (below: "Trees"; T6b) | `[]` |
| `grass` | grass types, each `{ "id", "enabled", "name", "prefab", "density", "seed", "minScale", "maxScale", "followSlope", "rules" }` (below: "Grass") | `[]` |
| `heightSteps` | the height, in steps from the bottom, each `{ "id", "type", ... }` (below: "Height steps") | `[]` (flat) |
| `layers` | the ground's materials, bottom first, each `{ "id", "name", "color", "normal", "roughness", "metallic", "height", "weight", "rules", "tiling", "heightBlend", "parallaxDepth" }`, plus `"<map>Channel"` (`"Red"`, `"Green"`, `"Blue"`, `"Alpha"`) and `"<map>Invert"` for roughness, metallic and height, the channel each is read from (`rules`: below, "Layer rules") | one, `"Ground"` |
| `shader`, `shader.<Property>` | the Terrain shader (or a copy) and its settings (decision 0006) | Terrain |
| `data` | its hand edits' file (sculpting, T2), given by the engine with the first stroke; not shown | `""` |

- A heightmap is stretched over the whole terrain and lies as the image does in the editor's Top
  view (1: +Z up the screen; the world is right-handed, so +X runs to the left): its top edge along
  the far side, the way the editor's camera first looks (+Z). Weight maps and Map rule images lie the
  same way. (Until 2026-11-03 its top edge was along -Z, as the Top view had -Z up then.) A heightmap of fewer pixels than the resolution is read smoothly between its pixels.
- The first layer covers everything; each layer after it covers the ones before where its Weight
  Map is white (how they blend: `docs/shaders.md`, "Terrain shaders"). Layers and Height steps are
  lists: in the Inspector each entry is a foldout with Up, Down and Remove, and "Add Layer" or
  "Add Step" below the list's name. A list is overridden as a whole: an instance that changes one
  layer holds its own copy of the list. Each entry keeps an `id` that never changes, so later
  steps' painting and rules point at a layer however the list is reordered.
- The terrain's tiles (64 by 64 squares, each its own mesh, at full detail) are the engine's, never
  saved; clicking the ground selects the Terrain. A change of its height steps or Height, or a
  re-exported heightmap, rewrites them in place: live while a setting is dragged (up to about 8
  times a second, less often if making them takes longer), and on terrains of 2049 samples a side
  or more, or whose shader deforms, once the change has held still for a moment; a re-exported
  heightmap is read once it has been still for half a second (so it isn't read half-written). A
  change of size or resolution makes them again a moment after it settles; a layer's numbers or
  the shader's settings change in place.

#### Height steps (terrain T1, T3)

The height is built from the steps in order, the list's first entry first (the bottom of the
stack): each meets the height so far
by its **Blend**, and the result is kept between 0 and the terrain's Height. Sculpting (T2) lies on
top of all of them as a change in metres, so changing a step later keeps the sculpting (a
flattened patch follows the ground's new shape rather than staying level). Every step has an
`id`, a `type`, and the fields of its type (the others are kept, unused, so switching type back
loses nothing):

| Type | Fields | What it does |
| --- | --- | --- |
| `Heightmap` | `blend`, `texture`, `strength`, `offset` | an imported image's grey levels: white reaches `strength` x Height, plus `offset` metres |
| `Noise` | `blend`, `style` (`Fractal`, `Ridged`, `Billow`), `seed` (0 to 99999), `size` (metres across the largest features, default 400), `octaves` (1 to 12, default 6), `roughness` (0 to 1, default 0.5), `warp` (0 to 1), `noiseStrength` (default 1), `offset` | hills or mountains made from the seed: spread from 0 to `noiseStrength` twentieths of the Height (the ends eased in, never cut flat), plus `offset`. (Before 2026-11-03 a noise step had `strength` in whole Heights; such a step is read as it was, `noiseStrength` 20 times it.) |
| `Terraces` | `spacing` (metres, default 20), `sharpness` (0 to 1, default 0.7), `amount` (0 to 1, default 1) | cuts the height so far into steps: flat treads `spacing` apart, risers whose steepness is `sharpness` |

- `blend`: `Add` (the default) raises the height so far, `Subtract` lowers it, `Max` keeps the
  higher of the two (peaks rising out of a plain), `Min` the lower (cutting tops off).
- Noise is laid out in metres from the terrain's corner, so it keeps its shape when the resolution
  changes, and the same seed makes the same ground on any machine (to the eye; compilers may
  differ in the last digit). It starts from each terrain's own corner: moving a terrain carries its
  ground with it, and two neighbouring terrains with the same seed repeat rather than join.
  Octaves finer than two height samples apart are left out. **Fractal** is rolling hills,
  **Ridged** sharp crests with valleys between, **Billow** rounded lumps with creases; **Warp**
  pushes the noise around by noise of its own (folded, eroded-looking shapes).
- Cost: made on the CPU, on all its cores; measured on 2 cores, a 513 terrain with one 6-octave
  noise step takes about 28 ms (41 ms warped), a 2049 one about 0.45 s (0.65 s). Each further
  noise step costs about the same again. Results aren't cached on disk yet (decision 0007 plans the
  `Cache/` folder), so opening the scene makes them again.
- A heightmap with colour is read from its first channel (red), not as grey (since T4; a grey
  image, the usual kind, reads the same either way).
- A step type this engine doesn't know (a newer engine's) is kept and left out, with a warning.

#### Layer rules (terrain T4, decision 0008)

Where each layer after the first covers the ones below it is worked out from the ground: its
**Weight Map** (if it has one) and its **Rules**, a list of filters read top to bottom. Each filter
reads one input at each spot, counts fully inside its range (`min` to `max`), fades to nothing over
`fade` outside it, and meets the filters above it by its `combine`:

    "rules": [
      { "id": "a1", "input": "Slope", "min": 30, "max": 90, "fade": 5, "combine": "Multiply", "strength": 1 },
      { "id": "b2", "input": "Noise", "min": 0.5, "max": 1, "fade": 0.1, "combine": "Multiply",
        "style": "Fractal", "size": 20, "seed": 7, "octaves": 4 }
    ]

| `input` | Reads | Units | Extra fields |
| --- | --- | --- | --- |
| `Height` | the ground's height above the Terrain's position | metres | |
| `Slope` | how steep | degrees, 0 flat to 90 sheer | |
| `Direction` | the way the slope faces (downhill) | degrees: 0 towards -Z (a heightmap's top), 90 +X, 180 +Z, 270 -X; a range may wrap (315 to 45) | |
| `Curvature` | hollows (-1: gullies, creases) to ridges (1: crests, edges) | -1 to 1 | `size`: metres it's measured over |
| `Noise` | the same noise as height steps | 0 to 1 | `style`, `size`, `seed`, `octaves` |
| `Map` | an image stretched over the terrain as a heightmap is | 0 (black) to 1 (white) | `map`: the texture |

- Every filter also has `invert` (everything outside the range instead), `strength` (0 to 1: how
  much it counts) and `combine`: `Multiply` (and; the default), `Max` (or), `Min`, `Add`,
  `Subtract`. The first filter starts the result.
- The first layer covers everywhere. A later layer with no rules and no Weight Map covers nothing
  (adding a layer doesn't hide the ones below until it's given a rule). A Weight Map, when set, is
  the first filter, as it is (white covers, grey partly), and the rules meet it by their `combine`.
- Direction on flat ground passes (flat ground faces no way); the rule takes hold as the slope
  rises past a few degrees.
- A filter that can't be read (an `input` this engine doesn't know, a newer one's; a `Map` without
  its image) is left out, as if it weren't there, with a warning; a layer left with none covers
  nothing. A first filter with `strength` under 1 blends towards "everywhere".
- Images (Weight Maps, `Map` filters) are read from their first channel (red, or grey): PNG, TGA,
  JPG, BMP or EXR. DDS isn't read here yet.
- Curvature's `size` is at most 500 m (a brush re-works the weights that far around it; Noise's
  `size` has no such limit).
- The weights are worked out on the CPU at the Terrain's **Splat Resolution** (512 a side by
  default) and sent to the GPU as one small texture per layer (R8, with mipmaps: about 350 KB a
  layer at 512). They follow the ground live: sculpting re-works the layers that read the ground
  (Height, Slope, Direction, Curvature) under the brush, a step change all of them; editing a rule
  re-works its terrain (throttled while dragging, as height steps are). A Weight Map is read at the
  Splat Resolution too, so detail finer than that is lost (raise Splat Resolution for it).
- **Sculpting** (T2, `docs/editor.md`, "Sculpting a terrain") is saved, with the scene, in the
  terrain's **data file** beside it: `Scenes/Island.scene` keeps them in
  `Scenes/Island.scene.terrain/<data>.bin` (decision 0007). The folder is the engine's: no
  sidecars, nothing imported from it, and renaming, moving, duplicating, copying or deleting the
  scene in the Explorer does the same to its folder. Commit it with the scene. A file holds only the
  squares of 64 by 64 height samples that were sculpted, each as a change in metres per sample on
  top of the height steps (so a heightmap re-exported later keeps the sculpting on top), as 32-bit
  floats: about 16 KB per sculpted square, 1 MB for a whole 513 terrain. Written when the scene is
  saved (to a temporary file, then renamed over the old one); until then sculpting lives in memory,
  and opening another scene without saving drops it. Files that no Terrain in the scene names any
  more (a deleted terrain's, the old data of a terrain that got its own) are removed on save, not
  before: undoing the delete before saving brings the terrain back whole, and so does undoing it
  after a save (its edits are still in memory; the next save writes its file back). A duplicate's
  shared file stays while any Terrain names it.
- **Copy on write**: a duplicated Terrain keeps the same `data` as its original until either is
  sculpted; the first stroke gives the sculpted one a new `data` and a copy of the edits. A missing
  data file is said in the Console (the terrain shows its height steps alone) and isn't written
  over until the terrain is sculpted.
- **Grass painting** (T7b, `docs/editor.md`, "Sculpting a terrain", Grass) is kept the same way as
  layer painting (below), under the name `grass:<id>`, at the Detail Resolution: a change from -1 to
  1 added to the grass type's rules (4 MB in memory per painted type at 1024).
- **Layer painting** (T4b, `docs/editor.md`, "Sculpting a terrain", Paint) is saved in the same
  data file: per layer (by its `id`, so reordering layers keeps it), only the squares of 64 by 64
  weight texels painted, one byte per texel: 4 KB per painted square, 256 KB for a whole layer at
  512. It is a change from -1 to 1 added to the weight the layer's rules give, so editing the rules
  later keeps the painting on top. Painted at the Splat Resolution; changing it reads the painting
  between texels (softening it a little each time it's changed back and forth). A deleted layer's
  painting stays in the file (undoing the delete brings it back). A layer written without an `id`
  (by hand, or an older file) is read as `entry` and its place (`entry2`), and the Inspector writes
  that id with the list's first edit, so its painting stays with it. In memory a painted layer is a
  float per texel (1 MB at 512, 16 MB at 2048). A stroke re-blends and sends to the GPU only the
  texels under the brush (each mip level's part), so painting costs the same at any Splat
  Resolution.
- Changing Heightmap Resolution keeps the sculpting: it is read between samples at the new
  resolution (and saved at it once sculpted again).
- Not yet: a Terrain inside a prefab file keeping its own data (sculpting is done in the scene:
  an instance's first stroke makes `data` an override on it, with the file beside the scene);
  pasting a sculpted Terrain into another scene doesn't carry its data file yet.
- `--create-terrain-sample` (in a project made with `--new-project`) makes
  `Scenes/TerrainTest.scene`: a 1 km Terrain centred on the origin, from a heightmap the engine
  makes (`Textures/TerrainTest/T_TerrainTest_Height.r16`: hills round a valley, mountains on the
  -Z side), with grass, dirt, rock and snow layers whose textures and weight maps the engine makes
  too (plain noise: test content, not art).

#### Trees (terrain T6b, decision 0010)

Each entry of a Terrain's `trees` (`{ "id", "enabled", "name", "prefab", "spacing", "seed",
"minScale", "maxScale", "followSlope", "rules" }`) names a prefab and stands it, at most once, in
every **Spacing**-sized square of the terrain where its rules say (default 10 m; no rules:
everywhere). Each square's spot is fixed by the type's `id`, `seed` and the square, so rules,
sculpting and painting decide only whether a tree stands there (and its height with the ground);
Spacing or Seed pick new spots. `followSlope` is 0 by default (trees stand upright). Every tree is
drawn at any distance. Not saved: worked out like grass. Trees placed and erased by hand (T6c,
`docs/editor.md`, Trees mode) are saved in the terrain's data file, per tree type: a placed tree's
spot, size and turn (its height follows the ground); an erased one as its Spacing square (so
changing Spacing or Seed erases other trees).

#### Grass (terrain T7, decision 0009)

Each entry of a Terrain's `grass` names a prefab for *what* grows and gives the rules for *where*:

| Field | Meaning | Default |
| --- | --- | --- |
| `enabled` | whether it grows (off keeps its settings) | `true` |
| `prefab` | a prefab's GUID: every Static Mesh in it with Materials (nested prefabs too, switched-off ones left out), placed as in the prefab | `""` (grows nothing) |
| `density` | clumps per square metre where the rules say 1 (0 to 100) | `2` |
| `seed` | another scatter with the same density (mixed with the type's `id`, so two types never share spots) | `0` |
| `minScale`, `maxScale` | each clump's size, picked between them | `0.8`, `1.2` |
| `followSlope` | 0 upright, 1 leaning with the ground's normal | `0.5` |
| `rules` | the layer rules' filters (above), plus `Layer` | `[]`: everywhere |

- `Layer` reads 0 to 1, how much of a terrain layer *shows* at each spot: its weight (rules and
  painting) with every layer above it taken off. Its `layer` field holds the layer's `id`; a layer
  that's gone reads 0 (nothing grows by that filter). Only grass (later trees) has it: a layer
  reading a layer could loop.
- Where clumps grow isn't saved: worked out in 16 m tiles around the camera from a hash of the
  type's `id`, its `seed`, the tile and each spot's number, so the same spot always grows the same
  clump on every machine (to the eye) and a brush only changes the tiles it touches. Raising
  `density` adds clumps without moving the others.
- A grass mesh's Per Instance material shares its Copies instead (a copy per clump would be tens of
  thousands).
- The prefab is read from the project's prefabs (so editing it updates the grass); grass doesn't
  make the prefab show in the Hierarchy or count as placed.

## World convention

Y-up, right-handed, 1 unit = 1 metre: X right, Y up, +Z towards the viewer (so "forward" is −Z).
The same as glTF and Donut; many other tools and engines use Y-up too, some with Z the other way (left-handed). FBX files are
converted to this on import.
