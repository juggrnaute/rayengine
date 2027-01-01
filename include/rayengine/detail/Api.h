// RayEngine - how a project's code library and the engine talk (decision 0012). Not for gameplay
// code to use directly: the headers one folder up wrap it. Plain C types only, so the library and
// the engine agree on them whatever each was compiled with.
//
// The library lists what it adds (components, systems) in two chains built as it loads (the
// RAY_COMPONENT and RAY_SYSTEM macros add to them); the engine reads them through RayCodeLoad
// (cmake/ProjectCodeEntry.cpp) and hands the library a table of functions to call back.
// Bump kApiVersion whenever any of this changes: a library built against another version is not
// loaded, and the editor builds it again.
#pragma once

#include <cstdint>

namespace ray::detail
{
    inline constexpr uint32_t kApiVersion = 51;   // 51: ray::BlendShapes (blendShapes). 50: ComputePass::Write, objects in shaders (computeWrite, shaderId, objectOfShaderId). 49: ray::ComputePass (computeRead, computeRestart). 48: lightPicking in GraphicsData. 47: shaderColour (Object::SetShaderColor). 46: GraphicsData without bounceLight (Bounces 0 is that). 2: Vec3 and prefab fields; spawning, destroying, finding (gameplay G3). 3: physics (PH4). 4: the Character (PH5). 5: loading scenes (game builds GB1). 6: text and scene fields, game data. 7: graphics settings, quitting (GB5). 8: the Animator, clip fields (animation A3). 9: the Animator's layers (A6). 10: animation events (A6b). 11: root motion (A6c). 12: 2D blends, blend value smoothing (A6d). 13: Smoke Detail, Fog Quality followed rather than a cap (particles P3). 14: Particle Emitters (particles P5). 15: no Smoke Detail (the smoke always at its finest; 2026-11-02). 16: bounce light's reuse in the graphics settings (2026-11-05). 17: and out again (a debug switch; 2026-11-07). 18: the engine's components as structs (Get<ray::PointLight>), Find, GetInChildren, shader values; the Rigidbody, Character, Animator and Particle Emitter handles become them 19: game controllers (ray::GamepadButton, the sticks and triggers, Input::Move). 20: Resolution Scale in the graphics settings. 21: the game's cursor (ray::Input::SetCursor, Pointer) and UI controls (ray::Button, Toggle, Slider: UI U3a). 22: object fields (ray::Object and ray::Ref<T> in RAY_COMPONENT), Object::SetActive, a control's focus (UI U3b). 23: the game's time scale (ray::Time::SetScale: a pause menu, UI U4c). 41: the picture (ray::Picture: a ray from a pixel, a point to a pixel, the picture's size) and debug drawing (ray::Debug). 42: saving and loading (RAY_SAVED, ray::Save, the Saved component). 43: an object's scene ID (Object::SceneId, FindBySceneId). 44: navigation (N2). 45: Nav Agents (N3).

    // A component field's type.
    enum class FieldType : uint32_t
    {
        Float = 0,
        Int = 1,
        Bool = 2,
        Color = 3,
        Vec3 = 4,
        Prefab = 5,                 // ray::PrefabRef: a prefab's GUID (two 64-bit halves)
        Text = 6,                   // ray::Text: 64 bytes, a zero-ended UTF-8 text
        Scene = 7,                  // ray::SceneRef: a scene's GUID (two 64-bit halves)
        Clip = 8,                   // ray::ClipRef: an animation clip's GUID (two 64-bit halves)
        Object = 9,                 // ray::Object (or ray::Ref<T>): an object's ID (64 bits; 0 none), set in the Inspector
        Sound = 10,                 // ray::SoundRef: a sound's GUID (two 64-bit halves) (version 31)
    };

    struct FieldDesc
    {
        const char* name;
        FieldType type;
        uint32_t offset;
        // Version 22: an Object field's component (a ray::Ref<T>: the Inspector takes only objects with
        // a T); null for any object.
        const char* component;
    };

    struct ComponentDesc
    {
        const char* name;           // the struct's name: in files and the Inspector
        uint32_t size;
        uint32_t alignment;
        const void* defaults;       // a default-made value (size bytes)
        const FieldDesc* fields;
        uint32_t fieldCount;
        ComponentDesc* next;
    };

    // Version 42: RAY_SAVED's list, a component's fields a save keeps (its state: may include fields the
    // Inspector doesn't list).
    struct SavedDesc
    {
        const char* component;      // the component's struct name
        const FieldDesc* fields;
        uint32_t fieldCount;
        SavedDesc* next;
    };

    // Version 42: a save slot (ray::Save::List).
    struct SaveSlotData
    {
        char name[64];              // zero-ended
        int64_t written;            // seconds since 1970 (UTC)
    };

    // Version 49: what a Compute Pass wrote, arrived on the CPU (ray::ComputeRead): `height` rows of
    // `width` texels of `channels` numbers of `kind`, with nothing between them. `data` good until the
    // frame is drawn.
    enum ComputeKind : uint32_t
    {
        kComputeFloat = 0,
        kComputeHalf = 1,           // 16-bit floats
        kComputeByte = 2,           // 8 bits for 0 to 1
        kComputeUint = 3,
        kComputeInt = 4,
    };
    struct ComputeReadData
    {
        const void* data = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t channels = 0;
        uint32_t kind = 0;
    };

    // What a system asks for, one entry per parameter.
    enum class ParamType : uint32_t
    {
        Component = 0,              // a project component (`component` names it)
        Transform = 1,              // ray::Transform
        Object = 2,                 // ray::Object: the object itself
    };

    struct ParamDesc
    {
        ParamType type;
        const char* component;
        uint32_t write;             // 1: a non-const reference (the system changes it)
    };

    // Runs a system on `count` objects: `columns[i]` is parameter i's values, one after another
    // (ignored for Object), `objects` the objects' IDs. Returns 0, or 1 if it threw (the message
    // was logged).
    using SystemRun = int (*)(void* const* columns, const uint64_t* objects, uint32_t count);

    struct SystemDesc
    {
        const char* name;
        uint32_t phase;             // ray::Phase
        const ParamDesc* params;
        uint32_t paramCount;
        SystemRun run;
        const char* file;           // where it's written, for messages
        uint32_t line;
        SystemDesc* next;
    };

    // What happened this frame: time and input. Filled by the engine before systems run.
    struct FrameState
    {
        float delta;                // seconds since the last frame (0 on the first)
        double elapsed;             // seconds since Play
        uint64_t frame;             // frames since Play (0 the first)
        uint8_t keysHeld[256];      // by ray::Key
        uint8_t keysPressed[256];   // went down this frame
        uint8_t buttonsHeld[8];     // by ray::MouseButton
        uint8_t buttonsPressed[8];
        float mouseX, mouseY;       // the mouse's movement this frame, pixels
        float scroll;               // scroll wheel steps this frame
        uint32_t inputCaptured;     // 1: the game has the mouse and keys (0: the editor's panels do)
        uint32_t padsConnected;         // bit n: game controller n is there
        uint8_t padHeld[4][16];         // by controller, then ray::GamepadButton
        uint8_t padPressed[4][16];      // went down this frame
        float padAxes[4][6];            // left stick x, y (up +), right stick x, y (-1 to 1), left and right trigger (0 to 1)
        // Version 21: where the pointer is over the game's picture, pixels from its top-left (-1, -1:
        // not over it), and how the game has the cursor (1: locked, 0: free; ray::Input::SetCursor).
        float pointerX, pointerY;
        uint32_t cursorLocked;
        // Version 23 (UI U4c): the frame's seconds before the time scale (delta is these times it), and
        // the scale (ray::Time::SetScale; 1 as Play starts).
        float realDelta;
        float timeScale;
        // Version 41: the game's picture, in pixels (what pointerX and pointerY are in; 0 before it's drawn).
        float pictureWidth, pictureHeight;
    };

    // Physics PH4: what a ray hit, and two objects that started or stopped touching.
    struct RayHitData
    {
        uint64_t object;
        float point[3];
        float normal[3];
        float distance;
    };
    // Version 40: which Colliders a physics query looks at (ray::QueryFilter): `ignore` and what's under it
    // passed over; only objects with (or under one with) the component named `onlyWith`, none with `skipWith`
    // (null: no such choice); triggers if `triggers` is 1.
    struct QueryFilterData
    {
        uint64_t ignore;
        const char* onlyWith;
        const char* skipWith;
        uint32_t triggers;
    };
    struct ContactData
    {
        uint64_t a, b;
        uint32_t began;             // 1: started touching, 0: stopped
        uint32_t trigger;           // 1: one of them is a trigger
    };

    // Game builds GB5: the graphics settings (ray::GraphicsSettings), each a plain number.
    struct GraphicsData
    {
        uint32_t display;           // 0 full screen, 1 windowed
        uint32_t vsync;             // 1: on
        uint32_t resolution;        // 0 Native, 1 Quality, 2 Balanced, 3 Performance
        uint32_t bounces;           // 0 to 4; 0: direct light only (version 46: no bounceLight beside it)
        uint32_t fogQuality;        // 0 Low, 1 Medium, 2 High, 3 Ultra
        uint32_t resolutionScale;   // version 20: 50 to 100, the picture's percentage of the window
        uint32_t textureQuality;    // version 30: 0 Full, 1 Half, 2 Quarter
        uint32_t lightPicking;      // version 48: Light Picking, 2 to 32
    };

    // Animation A3: what an Animator plays (ray::Animator's Time, Length and the like).
    struct AnimatorData
    {
        float time;                 // seconds into what plays
        float length;               // its length (a blend: its cycle's)
        float speed;                // game code's speed (times the component's)
        uint32_t playing;           // 1: still going (looping, or not at its end yet; not a held pose)
        char clip[64];              // its name ("" none; a blend: the clip that weighs most)
        float weight;               // a layer's weight now (the base: 1)
    };

    struct EngineApi
    {
        uint32_t version;
        void* engine;               // passed back to every call
        const FrameState* frame;
        void (*log)(void* engine, int level, const char* text);   // level: 0 info, 1 warning, 2 error
        int (*alive)(void* engine, uint64_t object);
        // The text is the engine's, valid until the next call.
        const char* (*name)(void* engine, uint64_t object);
        int (*getTransform)(void* engine, uint64_t object, void* transform);
        void (*setTransform)(void* engine, uint64_t object, const void* transform);
        // The object's component of that type (null if it has none); `write`: about to change it.
        void* (*component)(void* engine, uint64_t object, const char* type, int write);
        uint64_t (*find)(void* engine, const char* name);   // 0: none
        uint64_t (*parent)(void* engine, uint64_t object);  // 0: none
        // Gameplay G3. Spawning and destroying are done after the running system finishes (the
        // spawned object's ID is good at once, its object from the next system on).
        uint64_t (*spawn)(void* engine, const uint64_t* prefabGuid, const void* transform);   // 0: no such prefab
        void (*destroy)(void* engine, uint64_t object);
        // Objects with a component (`type`), or the object's children: how many there are; up to `max`
        // written to `out`.
        uint32_t (*findAll)(void* engine, const char* type, uint64_t* out, uint32_t max);
        uint32_t (*children)(void* engine, uint64_t object, uint64_t* out, uint32_t max);
        int (*worldPosition)(void* engine, uint64_t object, float* xyz);
        // Physics PH4. raycast: 1 if it hit (`out` filled). velocity: 1 if the object has a
        // Rigidbody's body. push: `mode` 0 a force (newtons, over this frame), 1 an impulse.
        // contacts: how many there are this frame; up to `max` written to `out`.
        int (*raycast)(void* engine, const float* from, const float* direction, float maxDistance, RayHitData* out);
        int (*hasBody)(void* engine, uint64_t object);
        int (*velocity)(void* engine, uint64_t object, float* xyz);
        void (*setVelocity)(void* engine, uint64_t object, const float* xyz);
        void (*push)(void* engine, uint64_t object, const float* xyz, int mode);
        uint32_t (*contacts)(void* engine, ContactData* out, uint32_t max);
        // Physics PH5. characterState: 1 if the object has a Character (`velocity` and `grounded` filled).
        int (*hasCharacter)(void* engine, uint64_t object);
        void (*moveCharacter)(void* engine, uint64_t object, const float* velocity);
        int (*characterState)(void* engine, uint64_t object, float* velocity, int* grounded);
        // Game builds GB1: another of the game's scenes, loaded at the end of the frame. 1 if there's
        // such a scene (else 0, with the reason logged).
        int (*loadScene)(void* engine, const char* name);
        // Version 6. loadSceneById: as loadScene, by the scene's GUID (ray::SceneRef). gameData: the
        // game's one value of a component type (`type`), made from its defaults on first use, kept
        // through scene loads until Stop; null if there's no such component.
        int (*loadSceneById)(void* engine, const uint64_t* guid);
        void* (*gameData)(void* engine, const char* type);
        // Version 7 (game builds GB5). The graphics settings now; changing them (applied at once, and
        // remembered for the player's next start); ending the game (in the editor: Stop).
        void (*getGraphics)(void* engine, GraphicsData* out);
        void (*setGraphics)(void* engine, const GraphicsData* settings);
        void (*quit)(void* engine);
        // The game's defaults (File > Build Settings > Graphics); 1 if this player has settings of
        // their own (saved from an earlier run, or set this run).
        void (*graphicsDefaults)(void* engine, GraphicsData* out);
        int (*playerChoseGraphics)(void* engine);
        // Version 8 (animation A3). findAnimator: the object holding the Animator that `object` asks
        // for (the object itself, else the first below it), 0 none. animatorPlay: a clip by name (or
        // `guid`, two halves, when name is null), faded over in `fade` seconds (0 at once); 1 if found.
        // animatorBlend: `count` clips by name (or `guids`, two halves each) at `at`, by `value`; 1 if
        // all found. animatorSet: `what` 0 speed, 1 time. animatorState: 1 if it has an Animator.
        // Version 9 (A6): each takes the layer (0 the base, 1 to 8 layers over it). animatorWeight: a
        // layer's weight, reached over `seconds`. animatorMask: a layer's bones, body parts (BodyMask's
        // bits) and a bone with everything below it (null none); 0 on the base.
        uint64_t (*findAnimator)(void* engine, uint64_t object);
        int (*animatorPlay)(void* engine, uint64_t animator, uint32_t layer, const char* name, const uint64_t* guid, float fade);
        // Version 12 (A6d): animatorBlend's `twoD` (1: `at` holds x, y for each clip, and `valueY` is the
        // second value) and `valueSeconds` (the values eased there over that time; 0 at once).
        int (*animatorBlend)(void* engine, uint64_t animator, uint32_t layer, const char* const* names, const uint64_t* guids,
            const float* at, uint32_t count, int twoD, float value, float valueY, float fade, float valueSeconds);
        void (*animatorSet)(void* engine, uint64_t animator, uint32_t layer, int what, float value);
        int (*animatorState)(void* engine, uint64_t animator, uint32_t layer, AnimatorData* out);
        void (*animatorWeight)(void* engine, uint64_t animator, uint32_t layer, float weight, float seconds);
        int (*animatorMask)(void* engine, uint64_t animator, uint32_t layer, uint32_t parts, const char* bone);
        // Version 10 (A6b). animatorFired: how many times the event `name` fired on that layer in the
        // Animator's last step (0 none).
        int (*animatorFired)(void* engine, uint64_t animator, uint32_t layer, const char* name);
        // Version 11 (A6c). animatorRootMotion: the clip's travel in the last step, `out` x, y, z (metres,
        // in the world) and the turn (degrees about up); 0 if no Animator.
        int (*animatorRootMotion)(void* engine, uint64_t animator, float* out);
        // Version 14 (particles P5). findParticleEmitter: the object holding the Particle Emitter that
        // `object` asks for (the object itself, else the first below it), 0 none. particleSet: `what`
        // 0 giving off (1) or not (0; the living ones live on), 1 Rate, 2 a burst of `value` now (below
        // 0: its Burst), 3 switched on (1) or off (0: its particles gone). particleGet: `what` 0 giving
        // off, 1 Rate, 2 switched on; 0 without an emitter.
        uint64_t (*findParticleEmitter)(void* engine, uint64_t object);
        void (*particleSet)(void* engine, uint64_t emitter, int what, float value);
        float (*particleGet)(void* engine, uint64_t emitter, int what);
        // Version 18: the first object with a component of this type (0: none); the object itself or
        // the first below it with one; a shader setting of its Sky, Clouds or Water (write 1: set).
        uint64_t (*findWith)(void* engine, const char* type);
        uint64_t (*inChildren)(void* engine, uint64_t object, const char* type);
        int (*shaderValue)(void* engine, uint64_t object, const char* component, const char* property, float* value, int write);
        // Version 21 (UI U3a). setCursor: 1 locked (hidden, held: the mouse turns things), 0 free (shown,
        // moving: menus, a strategy game). uiState: a UI control's state this frame, bits: 1 hovered,
        // 2 held, 4 clicked, 8 changed (a Toggle flipped, a Slider moved by the player), 16 focused (by the
        // keys or a controller, version 22); 0 not a control.
        void (*setCursor)(void* engine, int locked);
        uint32_t (*uiState)(void* engine, uint64_t object);
        // Version 22 (UI U3b). setActive: switches the object on (1) or off (0), with everything under
        // it; isActive: 1 if it's on itself (whatever is above it), 0 if off or gone.
        void (*setActive)(void* engine, uint64_t object, int active);
        int (*isActive)(void* engine, uint64_t object);
        // Version 23 (UI U4c). setTimeScale: how fast the game's time runs from the next frame (0 paused,
        // 1 as made; at least 0).
        void (*setTimeScale)(void* engine, float scale);
        // Version 24 (decals D5). placeDecal: an instance of the prefab at `point` (3 floats), facing
        // into the surface whose `normal` (3 floats) points away from it, turned `turnDegrees` about
        // that (below 0: a random turn), `scale` times its size, lasting `seconds` (0 or less: until
        // destroyed) with the last `fadeSeconds` fading out; made as spawn's are (0: no such prefab).
        // setMostDecals: the most placed decals at once (the oldest removed first).
        uint64_t (*placeDecal)(void* engine, const uint64_t* prefabGuid, const float* point, const float* normal,
            float turnDegrees, float scale, float seconds, float fadeSeconds);
        void (*setMostDecals)(void* engine, int most);
        // Version 26 (UI U5b). spawnUnder: as spawn, under `parent` (an object, or one just spawned),
        // its transform then from the parent's (0: no such prefab, or no such parent).
        uint64_t (*spawnUnder)(void* engine, const uint64_t* prefabGuid, const void* transform, uint64_t parent);
        // Version 31 (sound S1b). playSound: the sound once, not placed anywhere, at `volume` (0 to 1 and a
        // little above); its number (0: it couldn't: no such sound, or not a sound). stopSound: stops one.
        // soundPlaying: 1 while it plays.
        uint32_t (*playSound)(void* engine, const uint64_t* soundGuid, float volume);
        void (*stopSound)(void* engine, uint32_t sound);
        int (*soundPlaying)(void* engine, uint32_t sound);
        // Version 32 (sound S2). playSoundAt: as playSound, heard from `point` (3 floats), full volume within
        // `nearDistance` metres, silent past `farDistance`. soundSourceCall: an object's Sound Source; what
        // 0 plays it (fading in over `a` seconds; below 0: its Fade In), 1 stops it (fading out over `a`;
        // below 0: its Fade Out), 2 fades it to `a` of its volume over `b` seconds. soundSourcePlaying: 1
        // while it plays.
        uint32_t (*playSoundAt)(void* engine, const uint64_t* soundGuid, const float* point, float volume, float nearDistance, float farDistance);
        void (*soundSourceCall)(void* engine, uint64_t object, int what, float a, float b);
        int (*soundSourcePlaying)(void* engine, uint64_t object);
        // Version 33 (sound S3). playSoundOn: a sound on the bus named `bus` ("Effects"), at `point` (3 floats)
        // or, with none, the same everywhere. busCall: on the bus named `bus`, what 0 sets its volume to
        // `a`, 1 fades it to `a` of that over `b` seconds, 2 muffles it to `a` (0 to 1) over `b` seconds, 3
        // pauses it (`a` not 0) or resumes it. busValue: where each of those is now (3: 1 if paused).
        // playMusic: `soundGuid` as the music, crossfading over `fade` seconds (below 0: 1 second); null:
        // the music stops, fading out.
        uint32_t (*playSoundOn)(void* engine, const uint64_t* soundGuid, const char* bus, float volume, const float* point, float nearDistance, float farDistance);
        void (*busCall)(void* engine, const char* bus, int what, float a, float b);
        float (*busValue)(void* engine, const char* bus, int what);
        uint32_t (*playMusic)(void* engine, const uint64_t* soundGuid, float fade);
        // Version 37 (photo mode). takePhoto: starts a photo, as View > Take Photo does (1; 0: one is being taken
        // already). takingPhoto: 1 while one settles (the game held still).
        int (*takePhoto)(void* engine);
        int (*takingPhoto)(void* engine);
        // Version 38 (gameplay G5). addComponent: a project component put on the object, `size` bytes copied
        // from `bytes` (one it had replaced), from the next system on (1; 0: no such object or component, one of
        // the engine's, or the size isn't the engine's: code older than the engine's list). removeComponent:
        // taken off, its own or its prefab's, from the next system on (1; 0: it had none).
        int (*addComponent)(void* engine, uint64_t object, const char* type, const void* bytes, uint32_t size);
        int (*removeComponent)(void* engine, uint64_t object, const char* type);
        // Version 39 (gameplay G6). getWorldTransform: where the object is in the world now, a Transform (its
        // position, rotation and scale through its parents; moves made this frame included); 0 if it's gone.
        // setWorldTransform: moved there in the world, its own Transform worked out from its parent's.
        int (*getWorldTransform)(void* engine, uint64_t object, void* transform);
        void (*setWorldTransform)(void* engine, uint64_t object, const void* transform);
        // Version 40 (gameplay G7). raycastFiltered: raycast with a filter. sphereCast: a ball of `radius` swept
        // along the ray (its distance the centre's travel). overlap: the objects whose Colliders overlap a ball
        // (`shape` 0, `size[0]` its radius) or a box (`shape` 1, `size` its half sizes, turned by `rotation`, w x y
        // z, or none); how many there are, the first `max` written to `out`.
        int (*raycastFiltered)(void* engine, const float* from, const float* direction, float maxDistance, const QueryFilterData* filter,
            RayHitData* out);
        int (*sphereCast)(void* engine, const float* from, const float* direction, float radius, float maxDistance,
            const QueryFilterData* filter, RayHitData* out);
        uint32_t (*overlap)(void* engine, int shape, const float* center, const float* size, const float* rotation,
            const QueryFilterData* filter, uint64_t* out, uint32_t max);
        // Version 41. screenRay: the ray from the game's camera through `pixel` (x, y from the picture's top-left),
        // `from` and `direction` (a length of 1) filled; 0 with no camera or no picture yet. worldToScreen: where the
        // world `point` lands in the picture, `pixel` filled; 0 if it's behind the camera (or no camera). debugLine:
        // a line from `from` to `to` drawn over the picture in the editor's Scene panel, `colour` r, g, b, for
        // `seconds` (0: this frame only); nothing in game builds. debugText: the same, a text at `at`.
        int (*screenRay)(void* engine, const float* pixel, float* from, float* direction);
        int (*worldToScreen)(void* engine, const float* point, float* pixel);
        void (*debugLine)(void* engine, const float* from, const float* to, const float* colour, float seconds);
        void (*debugText)(void* engine, const float* at, const char* text, const float* colour, float seconds);
        // Version 42 (saving). saveWrite: the game written to `slot` now (1, else 0 with the reason logged).
        // saveLoad: `slot` read now and loaded at the end of the frame (its scene, then what the save holds; 1,
        // else 0). saveExists, saveDelete by slot. saveList: up to `max` slots, newest first; how many there are.
        // forgetScene: a scene's remembered state dropped (`guid` null: the one playing). firstVisit: 1 if the
        // scene playing wasn't remembered when it was entered.
        int (*saveWrite)(void* engine, const char* slot);
        int (*saveLoad)(void* engine, const char* slot);
        int (*saveExists)(void* engine, const char* slot);
        int (*saveDelete)(void* engine, const char* slot);
        uint32_t (*saveList)(void* engine, SaveSlotData* out, uint32_t max);
        void (*forgetScene)(void* engine, const uint64_t* guid);
        int (*firstVisit)(void* engine);
        // Version 43. sceneId: the object's ID in its scene file (a part's: its path of IDs), written to `out`
        // (zero-ended, at most `max` bytes with the zero); its length, 0 for none (spawned while playing).
        // findBySceneId: the object with that scene ID now, 0 if none.
        uint32_t (*sceneId)(void* engine, uint64_t object, char* out, uint32_t max);
        uint64_t (*findBySceneId)(void* engine, const char* id);
        // Version 44 (navigation N2). `type`: an agent type's name; null or "": the project's first. navState: 1
        // its mesh is built, 0 still building, -1 none (navigation off, or no such type). navFindPath: the corners
        // of the path from `from` to `to` (3 floats each, at most `max`), how many; `complete` 1 if it ends at
        // `to`. navNearest: the walkable point nearest `at` within `reach` metres. navRandomPoint: a walkable
        // point within `radius` of `center`, picked by `seed`.
        int (*navState)(void* engine, const char* type);
        uint32_t (*navFindPath)(void* engine, const char* type, const float* from, const float* to, float* points, uint32_t max, int* complete);
        int (*navNearest)(void* engine, const char* type, const float* at, float reach, float* out);
        int (*navRandomPoint)(void* engine, const char* type, const float* center, float radius, uint64_t seed, float* out);
        // Version 45 (navigation N3): an object's Nav Agent. navAgentSetDestination: 1 if it took `to` (0: no Nav
        // Agent, navigation off, or no walkable ground near `to`). navAgentStop: stands still, no destination.
        // navAgentState: 1 if the object has a Nav Agent that walks; `velocity` (3 floats: how it wants to move
        // this frame), `remaining` (metres still to walk, about) and `flags` (1 has a destination, 2 arrived,
        // 4 moving, 8 its destination can't be reached) filled.
        int (*navAgentSetDestination)(void* engine, uint64_t object, const float* to);
        void (*navAgentStop)(void* engine, uint64_t object);
        int (*navAgentState)(void* engine, uint64_t object, float* velocity, float* remaining, uint32_t* flags);
        // Version 47. shaderColour: as shaderValue, for a colour setting of the component's shader:
        // `rgb` three numbers (linear), read into or set from. 0: no such component or colour setting.
        int (*shaderColour)(void* engine, uint64_t object, const char* component, const char* property, float* rgb, int write);
        // Version 49 (decision 0024, Phase 3): an object's Compute Pass. computeRead: its texture or buffer
        // `resource` asked for this frame, and the newest copy that has arrived put in `out` (1; 0: none yet,
        // or no such thing). computeRestart: cleared and started afresh before it next runs.
        int (*computeRead)(void* engine, uint64_t object, const char* resource, ComputeReadData* out);
        void (*computeRestart)(void* engine, uint64_t object);
        // Version 50: `count` elements of `elementBytes` for the start of its buffer `buffer`, before its
        // kernels next run (0: no such buffer, or they don't fit). shaderId: the object as a shader names it
        // (SceneHit.object), 0 for none; objectOfShaderId: back again, 0 if it's gone.
        int (*computeWrite)(void* engine, uint64_t object, const char* buffer, const void* data, uint32_t count, uint32_t elementBytes);
        uint32_t (*shaderId)(void* engine, uint64_t object);
        uint64_t (*objectOfShaderId)(void* engine, uint32_t id);
        // Version 51: an object's Blend Shapes: `count` shapes' weights by name, set from `values` (write 1)
        // or read into them. 0: no such component, or a name its mesh doesn't have (the others are done).
        int (*blendShapes)(void* engine, uint64_t object, const char* const* names, float* values, uint32_t count, int write);
    };

    // What RayCodeLoad returns.
    struct Module
    {
        uint32_t version;
        const ComponentDesc* components;
        const SystemDesc* systems;
        const SavedDesc* saved;     // version 42
    };

    // The chains (one per library: inline variables are one per program or library), and the
    // engine's table once loaded.
    inline ComponentDesc* g_components = nullptr;
    inline SavedDesc* g_saved = nullptr;
    inline SystemDesc* g_systems = nullptr;
    inline const EngineApi* g_api = nullptr;
}

// The entry point's name, and how the library makes it visible to the engine.
#define RAY_CODE_ENTRY "RayCodeLoad"
#if defined(_WIN32)
#define RAY_CODE_EXPORT extern "C" __declspec(dllexport)
#else
#define RAY_CODE_EXPORT extern "C" __attribute__((visibility("default")))
#endif
