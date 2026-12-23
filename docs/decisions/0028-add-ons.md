# Decision 0028: add-ons, first version

Status: **agreed**, 2026-12-22, in its simpler form ("Everything in Assets", below: the author's idea), and **built** the same day (branch
`addons-in-assets`). The first design, a read-only `Addons/` folder, was built and dropped (branch `add-ons`); "The questions" and
"Proposed" are its record.

## The questions

1. ~~Where do add-ons live in a project?~~ **A folder of their own**, `Addons/`, beside `Assets/` and `Code/` (2026-12-22:
   "Addons probably need an addon folder").
2. **Can a project change an add-on's files?** Recommended: no, they're read-only like the engine's library, and Copy to
   Assets makes your own. Then an update can replace the whole folder without losing anyone's work.
3. **What is the first one?** 2026-12-22: "something that cant be done in engine or would be too heavy for it?"
   Suggested: **Living Mist**, ground mist that swirls and closes behind whoever walks through it. A small fluid simulation
   (Stam, "Stable Fluids", 1999) in a compute shader, read by a Volume shader on the Fog, a component for what stirs it, and a
   prefab: one of each thing an add-on can hold, and all of it works in the engine today. Too particular, and too costly, to
   be every game's. **Second: Steam Audio**, which tests what the first can't: an add-on that brings an outside library.

## What there is already

- Shaders, components, systems and prefabs all work from files in a project; nothing needs registering.
- Every asset has an identity (its `.meta` file's GUID), which prefabs and materials point at.
- The engine's own library is already "content from elsewhere, read-only, Copy to Assets": an add-on is the same idea.
- Credits: the project already records who made what, and a game's credits list it.

What stops a plain folder from working today: copying files in through the editor gives them **new identities**, so an
add-on's prefab would lose its own materials and meshes; and `Code/` is one folder, so an add-on's code has to be mixed
into yours.

## Proposed

An add-on is a folder:

```
Addons/
  Swamp Kit/
    Addon.json      name, author, version, licence, the engine version it needs, a line about it
    Assets/         shaders, materials, prefabs, textures, with their .meta files
    Code/           components and systems (.cpp and .h), built with the project's
    README.md
```

- **To install one**: drop the folder or its `.zip` on the editor. Before anything is copied, a window says who made it, its
  licence, and **whether it holds code**. Code runs on your machine with your rights: a stranger's add-on with code deserves the same care as
  any program, and the window says so in those words.
- **Identities are kept.** If one is already in the project, from the same add-on, that's an update; from anything else, the
  install stops and says which file.
- **In the Explorer**: a section of its own beside Engine, read-only, Copy to Assets on everything.
- **Code**: built into the project's library with yours, from source. No compiled add-ons: they would need one per system
  and per engine version.
- **To remove one**: the folder goes to the Recycle Bin, after a list of the scenes and prefabs that use it.
- **To make one**: right-click a folder in Assets > Make an Add-on: checks that everything it points at is inside it, asks for the
  name and licence, writes the `.zip`.
- **A built game** takes in what its scenes use, as with any asset, and the author is in the credits.

## Not in the first version

Add-ons that need other add-ons, a shop or a list to browse, editor panels, importers (spec 05 has those two after this).

## Hard to change later

The folder's layout, `Addon.json`'s fields and `Addons/`'s place: once people share add-ons, those are fixed. That's why
this is a question and not a branch.

## The second kind: add-ons for the editor (proposed 2026-12-22; later)

**Not soon** (2026-12-22, after merging the first kind: "I dont need USD immediately. not a priority").

2026-12-22, asked whether USD could come this way: "The main reason for addons is to allow things like usd support which would
bloat the base engine." The first version can't: what it holds is assets and game code, and importing happens in the editor.

- **They go into the editor, once, for every project** (as the DLSS plugin does), not into a project. What one imports
  becomes ordinary assets, so a project opens without it and a game never has it.
- **The same door**: dropped on the editor, the same window, the same `Addon.json`; what's in it decides where it goes.
- **An importer contract**: a file in; meshes, materials and warnings out (`MeshData`'s shape), plain C, with a version from the
  first day, like the denoiser plugin's (`include/rayengine/DenoiserPlugin.h`).
- **Ready-built, one library per system** (Windows, Linux, Mac): unlike game code, nobody should have to compile USD's library.
  The Mac's must be signed.
- **USD first**: #638's reader, moved out of the engine. Then editor tools (spec 05).
- **Before building**: this layout, to the author.

His worry about the first kind, the same day: "I worry now that this might be clunky. And overlaps with the asset importer too." The answer
given: one door (anything dropped on the editor), two jobs: the Import Assistant makes materials and prefabs out of raw files, an
add-on is finished and stays whole so it can be updated. Code stays out of `Assets/` so that none arrives unnoticed. He tries it, then
decides whether the first kind is merged; the window and `Addon.json` serve the second kind either way.

## Everything in Assets (as built)

2026-12-22: "Wouldn't it be cleaner to just allow code in assets folder instead of it being a separate folder and then have
addons import into assets too?" Then: "backward compatibility isn't needed if it brings tech debt. Engine is in alpha", "make sure
create - component still works for in assets folder in explorer", and "no need for that spin example script in the starter project".

- **Code is any `.cpp` or `.h` in `Assets/`** (`AssetType::Code`), a `.meta` file beside each like any asset. The CMake file is made in the
  project's `Cache/Code/Project` at every build, with the list of files (`play/CodeBuild`). The asset database says when a code
  file changed; the editor no longer lists a folder of its own twice a second. A project with a `Code/` folder gets one Console
  line; nothing else knows about it. New projects have no code.
- **An add-on is a folder of Assets with an `Addon.json`**, installed to `Assets/<name>`, its files' GUIDs kept. Moved or changed like
  anything else.
- **An update is told by the `id`** and goes over the add-on where it is now, file by file against what was installed
  (`.addon-files.json` in the folder: each file's hash): changed here only, kept; changed in both, the update's, listed first and the
  old one recycled; added here, kept.
- **What the read-only folder protected against** is the window's job: it says when there is code (an ordinary pack dropped on the
  Explorer too, even with "Always just copy").
- **Checked before anything reaches the project**, in `Cache/AddonInstall`: GUIDs the project has from elsewhere, links, names Windows can't have.

**Not built**: a check that an add-on points at nothing outside itself; a license's own text in a game's `licenses` folder (the credits
name the license and the author; MIT asks for its text too, so an add-on's author has to say so for now).
