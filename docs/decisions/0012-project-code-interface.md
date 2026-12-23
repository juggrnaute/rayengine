# Decision 0012: the project's code interface

Status: **accepted** by the author, 2026-10-19 ("let's move on to G2", after settling its questions:
components and systems first, the frame's time from `ray::Time`). Proposed by Claude the same day.
Built in G2 (branch `gameplay-code`); "As built" at the end records where it differs in detail.

**Changed 2026-12-22** (decision 0028, "just allow code in assets folder instead of it being a separate folder"): code is any
`.cpp` or `.h` in `Assets/`; the CMake file is made in the project's `Cache/Code/Project`. `Code/` below is history.

## Context

Spec 00 ("The project's code") sets out the shape: C++ in a project's `Code/` folder, built into
one library the editor loads and reloads, adding components, systems and behaviours, and seeing
the engine only through public headers. 2026-10-19: he knows MonoBehaviours well and ECS
not at all, and "myself + agents need to know what the engine can do and what methods to call".
So this decides the details that are hard to change once projects depend on them: how code is
built and loaded, what the two ways of writing it look like, what the headers expose, and how
they are documented.

## Decision

**Building and loading**
- A project's code is C++20 in `Code/` (any files and folders under it). The engine provides the
  CMake file; the editor runs it with the same Visual Studio compiler and the same Release
  settings as the engine, and builds `Cache/Code/Code.dll` (`Cache/` is not in version control).
- The editor loads a copy of the library, so it can be rebuilt while loaded (G4 swaps it: built
  2026-10-20, `docs/plans/gameplay.md`). The
  library says which version of the headers it was built against; a mismatch is not loaded, and
  the editor rebuilds it.
- One process: a crash in project code could take the editor down. Calls into the library are
  guarded where Windows allows: an exception or a crash in a system stops that system (logged), the
  others go on. (Saving the scene before Play, first proposed, isn't done: Play never changes the
  saved scene, and an automatic save would write unsaved edits without asking.)

**Components and systems** (2026-10-19: "this is first and foremost an ECS"; behaviours
put off, maybe later)
- A **component** is a plain struct of data on an object; what a MonoBehaviour's public fields
  were. Its listed fields are shown in the Inspector, saved in the scene file and overridable per
  instance, as the engine's own components are. Added with Add Component.
- A **system** is a function run every frame (while playing) over every object that has the
  components it names; what a MonoBehaviour's Update was, run once over all of them instead of
  once per object.
  ```cpp
  struct Spin { float degreesPerSecond = 45.f; };
  RAY_COMPONENT(Spin, degreesPerSecond);

  RAY_SYSTEM(SpinThings, ray::Phase::Gameplay, (ray::Transform& transform, const Spin& spin))
  {
      transform.RotateY(spin.degreesPerSecond * ray::Time::Delta());
  }
  ```
- A one-off thing (the player) is a component on one object and a system that runs on it alone;
  its state is in the component, not hidden in a class, which is what lets saving, undo, rebuilding
  while the editor runs and agents see it with no extra work.
- **Phases** (named points in the frame, in order): `Input`, `Gameplay`, `AfterGameplay` (cameras,
  following); physics adds `Physics` between them when it arrives.
- Behaviours (a class with Start and Update, as MonoBehaviours) can be added later on top of
  components, if one-off things prove clumsy; not part of this decision.

**What the headers expose** (`include/rayengine/`, namespace `ray`; first set, grown on purpose)
- The object: `ray::Object` (a handle to a prefab instance or its part): name, transform (local and
  world, move, rotate), active, components (get, add, remove), parent and children.
- The scene: find objects by name or component, spawn a prefab instance (by asset reference),
  destroy one.
- Time (`Delta`, `Elapsed`), input (keys, mouse, buttons held or pressed this frame), the log
  (`ray::Log`), the camera play mode looks through.
- Not exposed: the renderer and GPU (principle 7), flecs itself, and everything in `src/`. The
  wrapper is thin, but it keeps the contract ours: flecs can change version or be replaced, and the
  names stay plain. (An advanced door to flecs can be added later if a project needs one.)

**Documentation is part of the interface**
- Every declaration in `include/rayengine/` has a comment above it saying what it does, in plain
  words, with units, limits and costs (spec 04, "How docs are written"). The headers are the
  reference: an agent or a person reads them directly.
- `docs/code.md` is the guide: a first component and system step by step (starting from what
  you'd write as a MonoBehaviour), each header in a line, and recipes (move an object, spawn a prefab, read input).
- A test fails when something public has no comment, and the guide's examples are compiled as
  tests, so the docs can't drift from the code.
- Plain words in anything a user reads (the hard rule on other engines' names applies to
  `docs/code.md` and the headers).

## Questions settled

- **The frame's time** is read from `ray::Time::Delta()`, as `Time.deltaTime`, not handed to every
  system (2026-10-19: "otherwise every system has to have it handed in").
- Components and systems first, behaviours later (2026-10-19), so the questions on the
  behaviour's name and where it can go are dropped.

## Consequences

- Projects need Visual Studio (with the C++ workload) to build their code; a project still opens
  and plays without it, its code not loaded.
- A small wrapper over flecs to write and keep documented, in return for a contract that stays
  stable and readable.
- Header changes after projects exist need care: additions are free, changes and removals bump the
  version and come with a note in the guide.

## As built (G2, 2026-10-19)

- **The boundary is a table of plain C functions** (`include/rayengine/detail/Api.h`): the library
  exports one function, `RayCodeLoad` (`cmake/ProjectCodeEntry.cpp`, built into every project's
  library), which takes the engine's table and returns the library's components and systems. The
  public headers are header-only wrappers over the table, so a project's library links nothing of
  the engine's, and nothing but plain C types crosses (strings as `const char*`; exceptions are
  caught on the library's side). `kApiVersion` guards it.
- **Field types**: `float`, `int`, `bool`, `ray::Color` (more later). Components must be trivially
  copyable (checked at compile time); the engine keeps a copy of each description and holds the
  values as the struct's bytes in a flecs component made at run time, read and written by field
  offsets.
- **`ray::Transform` is laid out as the engine's own Transform** (40 bytes, checked on both sides),
  so a system's `ray::Transform&` is the engine's storage, with no copy.
- **Systems run in batches** of objects stored together, one library call per batch; objects
  switched off are skipped. A system that throws stops; a crash in one is caught on Windows (SEH)
  and stops it.
- **Play and Stop**: only the ECS changes while playing. At Play every object with a project
  component gets its own copy (instances share their prefab's otherwise); on Stop each scene
  line's Transform is put back from a copy and every touched line is rebuilt from the document.
  Edits, undo and saving are refused while playing (the scene document must stay as it was).
- **The build**: the editor runs the engine's own CMake and generator (baked in when the engine is
  built) on `Code/`, into `Cache/Code/build`, the library into `Cache/Code/bin`; it loads a copy
  from `Cache/Code/Loaded`. Built every time the project opens, before the prefabs are read.
- **Docs**: `docs/code.md` (the guide), the headers' comments (a test fails on an undocumented
  declaration) and the guide's ```` ```cpp ```` examples compiled in `tests/code` (a test checks they're
  there). The headers and the guide follow the rule on other engines' names (`ShippedTextTests`).
- **Version 2 (G3, 2026-10-20)**: fields `ray::Vec3` and `ray::PrefabRef` (a prefab's GUID as two
  64-bit halves); the table gains spawn, destroy, findAll, children and worldPosition. Spawning
  and destroying are queued during a system (the ECS is deferred then) and done between systems.
- **Version 3 (physics PH4, 2026-10-20)**: `Physics.h` (`ray::Physics::Raycast`, `ray::Physics::Contacts`)
  and `Rigidbody.h` (`Object::GetRigidbody`: velocity, forces, impulses); the table gains raycast,
  hasBody, velocity, setVelocity, push and contacts. A force is turned into an impulse over the
  frame's time on the engine's side. Contacts are a list read by systems, not callbacks into the
  library (it stays plain ECS, and no library code runs inside Jolt's step). `GetRigidbody` rather
  than `Rigidbody()`: a member function named like the class it returns is ill-formed C++.
- **Version 4 (physics PH5, 2026-10-20)**: `Character.h` (`Object::GetCharacter`: `Move`,
  `IsGrounded`, `Velocity`); the table gains hasCharacter, moveCharacter and characterState. The
  Camera needs no calls: the game looks through the switched-on one.
- **Version 18 (engine components in code, 2026-11-08; `docs/plans/engine-components-in-code.md`)**:
  the engine's settings components become structs a project's code uses as its own components
  (`self.Get<ray::PointLight>()`, a system's `ray::PointLight&`), generated from the engine's
  component descriptions (`include/rayengine/EngineComponents.generated.h`); the engine hands out
  copies and writes changes back after each system. `ray::Rigidbody`, `ray::Character`,
  `ray::Animator` and `ray::ParticleEmitter` stop being handles and become such components with
  calls ("personally I prefer the abstract method of getting them with Get<T>");
  `Object::GetRigidbody`, `GetCharacter`, `GetAnimator` and `GetParticleEmitter` are gone, for
  `Get<T>` and the new `GetInChildren<T>` (an Animator on the model under the object that walks);
  `ray::Find<T>()` finds the first object with a component; `Object::SetShaderValue` sets a shader's
  own settings by name. Projects' code using the old calls no longer compiles (a mechanical change:
  the guide's recipes show the new form). The table gains findWith, inChildren and shaderValue.
- **Version 19 (game controllers, 2026-11-09)**: `ray::GamepadButton` and `ray::Input`'s controller
  calls (`Held`, `Pressed` with a button, `LeftStick`, `RightStick`, `LeftTrigger`, `RightTrigger`,
  `GamepadConnected`, each taking a controller number 0 to 3) and `ray::Input::Move`; FrameState gains
  the controllers' state. Nothing removed: projects rebuild, their code unchanged. The buttons are named
  by an Xbox controller's labels ("Xbox seems fine for now"); `ray::GamepadButton`, not a bare
  `Button`, so a UI's buttons can have that name later.

