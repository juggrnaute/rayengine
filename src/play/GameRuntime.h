// RayEngine - play mode's running game (gameplay plan G2, decision 0012): runs the project's
// systems every frame over the scene's objects, answers the library's calls (the EngineApi), and
// puts back on Stop everything the game changed. No GPU, so it is tested.
//
// Only the ECS changes while playing; the scene document (what is saved) doesn't. The editor
// refuses edits while playing, so on Stop the document still holds the scene as it was:
// - each scene line's Transform is put back from a copy taken at Play (a line's position and
//   scale are read from its Transform when saving, so they must come back exactly);
// - every line the game touched (moved it or a part, or holds a project component) has its parts
//   and components rebuilt from the document (SceneDocument::ReapplyInstance), which drops the
//   copies of project components the game was given.
// At Play every object with a project component gets its own copy of it (instances otherwise
// share their prefab's, so changing one would change them all).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "play/PlacedDecals.h"
#include "navigation/NavCrowd.h"
#include "navigation/NavWorld.h"
#include "physics/PhysicsWorld.h"
#include "play/Gamepads.h"
#include "play/EngineComponentsHeader.h"
#include "play/GameCode.h"
#include "play/GameCamera.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/Components.h"
#include "scene/Flecs.h"

#include <json/json.h>

#include <rayengine/detail/Api.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    class SceneWorld;

    // The keyboard and mouse as the editor saw them this frame (by ray::Key and ray::MouseButton).
    struct PlayInput
    {
        uint8_t keysHeld[256] = {};
        uint8_t keysPressed[256] = {};
        uint8_t buttonsHeld[8] = {};
        uint8_t buttonsPressed[8] = {};
        float mouseX = 0.f, mouseY = 0.f;
        float scroll = 0.f;
        bool captured = false;
        // Where the pointer is over the game's picture, 0 to 1 across and down (below 0: not over it;
        // the engine turns it into pixels of the picture).
        float pointerU = -1.f, pointerV = -1.f;
        // Game controllers (play/Gamepads): theirs whether or not the mouse is captured (they can't
        // be typing into a panel).
        GamepadFrame pads;
        // UI U6b, for a Text Field: the characters typed this frame and the editing keys (with the
        // system's key repeat), the modifiers held, and the clipboard's text when Paste was pressed.
        uint32_t typed[32] = {};
        uint8_t typedCount = 0;
        uint16_t textKeys = 0;      // kTextKey... bits
        char pasted[256] = {};
    };
    inline constexpr uint16_t kTextKeyLeft = 1, kTextKeyRight = 2, kTextKeyHome = 4, kTextKeyEnd = 8, kTextKeyBackspace = 16,
                              kTextKeyDelete = 32, kTextKeyEnter = 64, kTextKeyEscape = 128, kTextKeySelectAll = 256, kTextKeyCopy = 512,
                              kTextKeyCut = 1024, kTextKeyPaste = 2048, kTextKeyShift = 4096, kTextKeyWord = 8192;

    class GameRuntime
    {
    public:
        // How fast the game's time runs (ray::Time::SetScale): what the engine's own animation and particles follow.
        [[nodiscard]] float TimeScale() const { return Playing() ? m_timeScale : 1.f; }
        GameRuntime();
        ~GameRuntime();
        GameRuntime(const GameRuntime&) = delete;
        GameRuntime& operator=(const GameRuntime&) = delete;

        // The table handed to the library when it loads (GameCode::Load). Its calls reach this runtime.
        [[nodiscard]] const detail::EngineApi* Api() const { return &m_api; }
        // How the game wants the cursor (ray::Input::SetCursor): locked (hidden, held) or free. Free
        // as each Play starts; the editor and the player follow it.
        [[nodiscard]] bool CursorLocked() const { return m_cursorLocked; }
        // The size of the game's picture in pixels (for ray::Input::Pointer), and how much of the camera's view it
        // shows top to bottom (below 1: an Aspect Ratio's bars above and below crop it; ray::Picture).
        void SetPictureSize(float width, float height, float heightShown = 1.f)
        {
            m_pictureWidth = width, m_pictureHeight = height, m_pictureHeightShown = heightShown;
        }

        // ---- Debug drawing from code (gameplay G8, ray::Debug) ----
        // What the game's code asked to draw, kept until its time is up (0 seconds: until the next frame's systems).
        // Only kept when switched on (the editor: its Scene panel draws them); off, the calls do nothing (game builds).
        struct DebugLine
        {
            donut::math::float3 from, to, colour;
            double until = 0.0;
        };
        struct DebugText
        {
            donut::math::float3 at, colour;
            std::string text;
            double until = 0.0;
        };
        void SetDebugDrawing(bool on) { m_debugDrawing = on; }
        [[nodiscard]] const std::vector<DebugLine>& DebugLines() const { return m_debugLines; }
        [[nodiscard]] const std::vector<DebugText>& DebugTexts() const { return m_debugTexts; }
        // Most kept at once, each kind (more are dropped, with a warning once a Play).
        static constexpr size_t kMostDebugLines = 200000;

        // Play: takes the copies Stop restores from and readies the systems. `code` may be null or
        // not loaded (nothing runs; Stop still restores).
        void Begin(SceneDocument& document, SceneWorld& world, const GameCode* code);
        // One frame: time and input, then every system, phase by phase.
        void Tick(float seconds, const PlayInput& input);
        // UI U5b, before Tick: every List (a UiList on a Scroll View in `drawn`) given the rows that
        // are in view now: made, reused for other items or removed, each placed and told its index.
        void UpdateLists(const struct UiDrawList& drawn);
        // Stop: everything the game changed put back.
        void End();
        [[nodiscard]] bool Playing() const { return m_gameOn; }

        // ---- Loading another scene (game builds GB1) ----
        // Which scene a name means (Viewer: the game's scenes, project/GameScenes.h): its path in
        // Assets, or empty with `error` saying why. Set before Begin; without it, no scene loads.
        using SceneFinder = std::function<std::string(const std::string& name, std::string& error)>;
        void SetSceneFinder(SceneFinder finder) { m_findScene = std::move(finder); }
        // The scene the game asked for this frame (ray::Scene::Load: the last asked wins), taken.
        [[nodiscard]] std::string TakeSceneRequest() { return std::exchange(m_sceneRequest, {}); }
        // The scene it's playing goes, the game goes on: what the game changed in it put back (as Stop
        // does), its systems' queries and physics with it; time, the frame count and the systems
        // stopped by errors are the game's and stay. Then EnterScene with the next scene.
        void LeaveScene();
        void EnterScene(SceneDocument& document, SceneWorld& world);
        // Between LeaveScene and EnterScene.
        [[nodiscard]] bool BetweenScenes() const { return m_gameOn && m_document == nullptr; }
        // The same for a scene's GUID (a ray::SceneRef field).
        using SceneIdFinder = std::function<std::string(const Guid& scene, std::string& error)>;
        void SetSceneIdFinder(SceneIdFinder finder) { m_findSceneById = std::move(finder); }

        // ---- What lives for the whole game (game builds GB1) ----
        // Always-loaded prefabs (File > Build Settings): one instance of each made when the game
        // starts, before the first scene's systems run, and carried into every scene loaded after,
        // as the game left it (its parts' placements and their project components' values). How a
        // project makes its singletons: a game manager. Set before Begin.
        void SetAlwaysLoaded(std::vector<Guid> prefabs) { m_alwaysLoaded = std::move(prefabs); }
        // The always-loaded objects in the scene being played (their scene lines).
        [[nodiscard]] std::vector<flecs::entity> KeptObjects() const;
        // ray::Game::Get<T>: the game's one value of a project component, by name (null if no such
        // component); kept through scene loads, gone at End.
        void* GameData(const std::string& component);

        // ---- Saving and loading (ray::Save, RAY_SAVED, the Saved component; docs/plans/save-load.md) ----
        // Where the save slots are written (the player's folder for the game, or the editor's for it). Set
        // before Begin; without it, nothing is written.
        void SetSaveFolder(std::filesystem::path folder) { m_saveFolder = std::move(folder); }
        // The GUID of the scene playing (each scene's remembered state is kept by it). Without it, scenes
        // aren't remembered.
        using SceneIdNow = std::function<Guid()>;
        void SetSceneIdNow(SceneIdNow now) { m_sceneIdNow = std::move(now); }
        // The game as a save holds it, now (what Save::Write writes).
        [[nodiscard]] Json::Value SaveState();

        // ---- The Inspector while playing (2026-11-25) ----
        // The editor changing the running game: only its copy, as the game's own code changes it, so Stop
        // puts all of it back with the rest. Nothing here touches the scene (what is saved).
        // Whether a field can be changed while playing: every field of a project's component but an Object
        // field, and of the engine's components those a project's code can change (EngineFieldLive: not a
        // Collider's shape, say, which physics makes when Play starts).
        [[nodiscard]] static bool CanEditField(const std::string& type, const std::string& field);
        // The field's value on the running object, as files would hold it; false if it has none.
        [[nodiscard]] bool LiveField(flecs::entity entity, const std::string& type, const std::string& field, Json::Value& out) const;
        // Sets it (false: not playing, no such field on the object, or one that can't be changed).
        bool EditField(flecs::entity entity, const std::string& type, const std::string& field, const Json::Value& value);
        // The object's own placement (relative to what it hangs under) as the game has it now. Its rotation
        // as the angles last given here or the scene's, while they still give its rotation (so typing 370
        // shows 370); worked out from the rotation once the game has turned it.
        [[nodiscard]] SceneDocument::Placement LivePlacement(flecs::entity entity) const;
        // Moves it there (a body with it, as when the game's code sets its Transform).
        void EditPlacement(flecs::entity entity, const SceneDocument::Placement& placement);

        // ---- Graphics settings and quitting (game builds GB5) ----
        // ray::Graphics::Get and Set, and ray::Game::Quit, answered by the program (Viewer): without
        // them Get gives the defaults, Set and Quit do nothing.
        using GraphicsGetter = std::function<detail::GraphicsData()>;
        using GraphicsSetter = std::function<void(const detail::GraphicsData&)>;
        // `defaults`: the game's (Build Settings); `chose`: the player has settings of their own.
        using GraphicsChosen = std::function<bool()>;
        void SetGraphicsHooks(GraphicsGetter get, GraphicsSetter set, GraphicsGetter defaults = {}, GraphicsChosen chose = {})
        {
            m_getGraphics = std::move(get);
            m_setGraphics = std::move(set);
            m_graphicsDefaults = std::move(defaults);
            m_playerChose = std::move(chose);
        }
        // Photo mode: ray::Graphics::TakePhoto and TakingPhoto, answered by the program (Viewer::StartPhoto).
        void SetPhotoHooks(std::function<bool()> take, std::function<bool()> taking)
        {
            m_takePhoto = std::move(take);
            m_takingPhoto = std::move(taking);
        }
        // Animation A3: ray::Animator's clips by name, answered by the program (Viewer). `find`: a clip's
        // GUID from its name (Animator.h says how clips are named), `nearClip` the Animator's own clip (its
        // file's clips first); "" with `error`. `info`: a clip's name and length; false if unknown.
        struct ClipHooks
        {
            std::function<std::string(const std::string& name, const std::string& nearClip, std::string& error)> find;
            std::function<bool(const std::string& guid, std::string& name, float& seconds)> info;
        };
        void SetClipHooks(ClipHooks hooks) { m_clips = std::move(hooks); }
        // Sound (S1b): playing a sound asset (its number, 0 if it couldn't), stopping one, whether one
        // plays. The game's sounds are stopped when it ends.
        struct SoundHooks
        {
            // A sound played once on `bus` (SoundSystem's kBusMusic, ...): at `point` (3 floats; heard full
            // within `nearDistance`, silent past `farDistance`), or, with no point, the same everywhere.
            std::function<uint32_t(const Guid& sound, int bus, float volume, const float* point, float nearDistance, float farDistance,
                std::string& error)> play;
            std::function<void(uint32_t sound)> stop;
            std::function<bool(uint32_t sound)> playing;
            // S2: an object's Sound Source played, stopped, faded; whether it plays.
            std::function<void(flecs::entity entity, int what, float a, float b)> source;
            std::function<bool(flecs::entity entity)> sourcePlaying;
            // S3: a bus's volume (what 0), fade (1: to `a` over `b` seconds), muffling (2: to `a` over `b`),
            // pause (3: `a` not 0); and where each is now. Music: `sound` played as the music, crossfading
            // over `fade` seconds (a null sound: the music stops, fading out).
            std::function<void(int bus, int what, float a, float b)> bus;
            std::function<float(int bus, int what)> busValue;
            std::function<uint32_t(const Guid& sound, float fade, std::string& error)> music;
            // A bus by its name, the project's own included (-1: none). Without it, the six only.
            std::function<int(const std::string& name)> busOf;
        };
        void SetSoundHooks(SoundHooks hooks) { m_soundHooks = std::move(hooks); }
        // Compute Passes (decision 0024, Phase 3), answered by the program (Viewer), which runs them. `read`:
        // `resource` asked for, the newest copy arrived put in `out` (false: none yet, or, with `error`, no
        // such thing). `restart`: cleared before it next runs. `write`: a buffer's first elements, before it
        // next runs (false, with `error`: no such buffer, or they don't fit).
        struct ComputeHooks
        {
            std::function<bool(flecs::entity entity, const char* resource, detail::ComputeReadData& out, std::string& error)> read;
            std::function<void(flecs::entity entity)> restart;
            std::function<bool(flecs::entity entity, const char* buffer, const void* data, uint32_t count, uint32_t elementBytes, std::string& error)> write;
        };
        void SetComputeHooks(ComputeHooks hooks) { m_computeHooks = std::move(hooks); }
        // The settings a Sky, Clouds, Water or Particle Emitter shader has (the Inspector's), for code
        // setting them by name (ray::Object::SetShaderValue). Without it, any name is taken.
        void SetShaderFields(ShaderFieldSpecs fields) { m_shaderFields = std::move(fields); }

        // The game asked to end (ray::Game::Quit) this frame, taken.
        [[nodiscard]] bool TakeQuitRequest() { return std::exchange(m_quitRequest, false); }

        // Systems stopped by an error this play (their names).
        [[nodiscard]] const std::vector<std::string>& StoppedSystems() const { return m_stoppedNames; }
        // How many objects each system ran on last frame (by the library's order), for the Stats panel later.
        [[nodiscard]] const std::vector<uint32_t>& LastCounts() const { return m_counts; }
        // Each system's time last frame, milliseconds (its run, what it changed written back, the
        // objects it spawned and destroyed), in the same order; and its name. For the Stats panel's rows
        // under Game code (2026-11-09: Game code at 39 ms with nothing to say why).
        [[nodiscard]] const std::vector<double>& LastTimes() const { return m_times; }
        // Milliseconds the last Tick gave navigation's build on this thread (0 once built: the Stats' Navigation row).
        [[nodiscard]] double LastNavigationMs() const { return m_navigationMs; }
        [[nodiscard]] std::string SystemName(size_t index) const
        {
            return index < m_systems.size() && m_systems[index].system ? m_systems[index].system->name : std::string();
        }
        // Physics while playing (its last frame's numbers for the Stats panel).
        [[nodiscard]] const PhysicsWorld& Physics() const { return m_physics; }
        // Animation A6c: an animation's travel added to a Character's next step; false if it has none.
        bool AddCharacterMotion(flecs::entity_t entity, const donut::math::float3& distance) { return m_physics.AddCharacterMotion(entity, distance); }
        // Where physics finds meshes and terrain heights (physics PH3); set before Begin.
        void SetPhysicsSources(PhysicsSources sources) { m_physics.SetSources(std::move(sources)); }

        // AI navigation (docs/plans/navigation.md, N1): a navigation mesh for each agent type, built at
        // Play from the fixed colliders and terrain, in the background, nearest the focus (the camera)
        // first.
        void SetNavAgentTypes(std::vector<NavAgentType> types) { m_navTypes = std::move(types); }
        void SetNavigationFocus(const donut::math::float3& focus) { m_navFocus = focus; }
        [[nodiscard]] const NavWorld& Navigation() const { return m_navigation; }
        // Every tile built now (tests; a scene that needs its paths at once).
        void FinishNavigation();

    private:
        struct RunningSystem
        {
            const GameCode::System* system = nullptr;
            ecs_query_t* query = nullptr;
            std::vector<int> termOf;            // per parameter: its query term (-1: none, the object)
            std::vector<uint32_t> sizes;        // per parameter: one value's size
            std::vector<const EngineComponentType*> engine;   // per parameter: an engine component's type (else null)
            bool writesTransform = false;
            int transformParam = -1;            // the ray::Transform& parameter it may change (-1: none)
            bool stopped = false;
        };
        void RunSystem(RunningSystem& running, uint32_t& count);

        // The engine's components as a project's code sees them (docs/plans/engine-components-in-code.md):
        // copies it reads and changes, filled from the component's values when first asked for in a
        // frame, written back (WriteBackEngineCopies) after each system.
        struct EngineCopy
        {
            flecs::entity_t entity = 0;
            const EngineComponentType* type = nullptr;
            std::vector<uint8_t> data;      // what the code sees and changes
            std::vector<uint8_t> before;    // as last filled or written back
        };
        // The copy of `type` on `entity` for this frame (made and filled when first asked for); null if
        // it has none.
        EngineCopy* EngineCopyOf(flecs::entity entity, const EngineComponentType& type);
        // The struct's bytes from the component's values; false if it has none.
        bool FillEngineCopy(flecs::entity entity, const EngineComponentType& type, uint8_t* out) const;
        // Each copy changed since filled: its changed fields checked and written to its component.
        void WriteBackEngineCopies();
        // Gives `entity`'s engine component these values while playing, keeping what the engine itself
        // changes on it meanwhile (a Particle Emitter's emitting) and telling physics of a Rigidbody's.
        void SetEngineValues(flecs::entity entity, const ValueType& type, const Json::Value& fields);
        // (LivePlacement's: the angles EditPlacement was given, and the rotation they made.)
        struct EditedAngles
        {
            donut::math::float3 degrees;
            donut::math::quat rotation;
        };
        std::unordered_map<flecs::entity_t, EditedAngles> m_editedAngles;
        void WarnOnce(const std::string& key, const std::string& text);
        // Whether `entity` has a component of this type (a project's or the engine's, "engine:PointLight").
        bool HasComponentNamed(flecs::entity entity, const char* type) const;
        std::map<std::pair<flecs::entity_t, const EngineComponentType*>, std::unique_ptr<EngineCopy>> m_engineCopies;
        std::unordered_set<std::string> m_onceWarnings;   // (each said once a play)
        ShaderFieldSpecs m_shaderFields;
        // Project components' ids in this world by name, for Get<T> (a lookup by name cost more than
        // the rest of Get, 2026-11-08); emptied with a new world or the components changing.
        struct ProjectIds
        {
            const void* world = nullptr;
            uint64_t generation = 0;
            flecs::entity_t removed = 0;
            std::unordered_map<std::string, flecs::entity_t> ids;
            std::unordered_map<const char*, flecs::entity_t> byPointer;
        };
        mutable ProjectIds m_projectIds;
        flecs::entity_t CachedProjectId(const char* name) const;
        void Touch(flecs::entity entity);
        [[nodiscard]] flecs::entity Entity(uint64_t id) const;

        // The EngineApi's calls.
        static void ApiLog(void* engine, int level, const char* text);
        static int ApiAlive(void* engine, uint64_t object);
        static const char* ApiName(void* engine, uint64_t object);
        static int ApiGetTransform(void* engine, uint64_t object, void* transform);
        static void ApiSetTransform(void* engine, uint64_t object, const void* transform);
        static void* ApiComponent(void* engine, uint64_t object, const char* type, int write);
        static int ApiAddComponent(void* engine, uint64_t object, const char* type, const void* bytes, uint32_t size);
        static int ApiRemoveComponent(void* engine, uint64_t object, const char* type);
        static uint64_t ApiFind(void* engine, const char* name);
        static uint64_t ApiParent(void* engine, uint64_t object);
        static uint64_t ApiSpawn(void* engine, const uint64_t* prefabGuid, const void* transform);
        static void ApiDestroy(void* engine, uint64_t object);
        static uint64_t ApiPlaceDecal(void* engine, const uint64_t* prefabGuid, const float* point, const float* normal,
            float turnDegrees, float scale, float seconds, float fadeSeconds);
        static void ApiSetMostDecals(void* engine, int most);
        static uint64_t ApiSpawnUnder(void* engine, const uint64_t* prefabGuid, const void* transform, uint64_t parent);
        static uint32_t ApiFindAll(void* engine, const char* type, uint64_t* out, uint32_t max);
        static uint32_t ApiChildren(void* engine, uint64_t object, uint64_t* out, uint32_t max);
        static int ApiWorldPosition(void* engine, uint64_t object, float* xyz);
        static int ApiGetWorldTransform(void* engine, uint64_t object, void* transform);
        static void ApiSetWorldTransform(void* engine, uint64_t object, const void* transform);
        static int ApiRaycast(void* engine, const float* from, const float* direction, float maxDistance, detail::RayHitData* out);
        static int ApiRaycastFiltered(void* engine, const float* from, const float* direction, float maxDistance,
            const detail::QueryFilterData* filter, detail::RayHitData* out);
        static int ApiSphereCast(void* engine, const float* from, const float* direction, float radius, float maxDistance,
            const detail::QueryFilterData* filter, detail::RayHitData* out);
        static uint32_t ApiOverlap(void* engine, int shape, const float* center, const float* size, const float* rotation,
            const detail::QueryFilterData* filter, uint64_t* out, uint32_t max);
        // A query's filter from the code's (ray::QueryFilter), worked out for the physics world.
        PhysicsWorld::QueryFilter QueryFilterFrom(const detail::QueryFilterData* filter);
        static int ApiHasBody(void* engine, uint64_t object);
        static int ApiVelocity(void* engine, uint64_t object, float* xyz);
        static void ApiSetVelocity(void* engine, uint64_t object, const float* xyz);
        static void ApiPush(void* engine, uint64_t object, const float* xyz, int mode);
        static uint32_t ApiContacts(void* engine, detail::ContactData* out, uint32_t max);
        static int ApiHasCharacter(void* engine, uint64_t object);
        static void ApiMoveCharacter(void* engine, uint64_t object, const float* velocity);
        static int ApiCharacterState(void* engine, uint64_t object, float* velocity, int* grounded);
        static int ApiLoadScene(void* engine, const char* name);
        static int ApiLoadSceneById(void* engine, const uint64_t* guid);
        static void* ApiGameData(void* engine, const char* type);
        static void ApiGetGraphics(void* engine, detail::GraphicsData* out);
        static void ApiSetGraphics(void* engine, const detail::GraphicsData* settings);
        static int ApiTakePhoto(void* engine);
        static int ApiTakingPhoto(void* engine);
        static int ApiScreenRay(void* engine, const float* pixel, float* from, float* direction);
        static int ApiWorldToScreen(void* engine, const float* point, float* pixel);
        const NavMesh* NavMeshOf(const char* type) const;
        static int ApiNavState(void* engine, const char* type);
        static uint32_t ApiNavFindPath(void* engine, const char* type, const float* from, const float* to, float* points, uint32_t max, int* complete);
        static int ApiNavNearest(void* engine, const char* type, const float* at, float reach, float* out);
        static int ApiNavRandomPoint(void* engine, const char* type, const float* center, float radius, uint64_t seed, float* out);
        static void ApiDebugLine(void* engine, const float* from, const float* to, const float* colour, float seconds);
        static void ApiDebugText(void* engine, const float* at, const char* text, const float* colour, float seconds);
        static void ApiQuit(void* engine);
        static void ApiGraphicsDefaults(void* engine, detail::GraphicsData* out);
        static int ApiPlayerChoseGraphics(void* engine);
        static uint64_t ApiFindAnimator(void* engine, uint64_t object);
        static int ApiAnimatorPlay(void* engine, uint64_t animator, uint32_t layer, const char* name, const uint64_t* guid, float fade);
        static int ApiAnimatorBlend(void* engine, uint64_t animator, uint32_t layer, const char* const* names, const uint64_t* guids,
            const float* at, uint32_t count, int twoD, float value, float valueY, float fade, float valueSeconds);
        static void ApiAnimatorSet(void* engine, uint64_t animator, uint32_t layer, int what, float value);
        static int ApiAnimatorState(void* engine, uint64_t animator, uint32_t layer, detail::AnimatorData* out);
        static void ApiAnimatorWeight(void* engine, uint64_t animator, uint32_t layer, float weight, float seconds);
        static int ApiAnimatorMask(void* engine, uint64_t animator, uint32_t layer, uint32_t parts, const char* bone);
        static int ApiAnimatorFired(void* engine, uint64_t animator, uint32_t layer, const char* name);
        // Particles P5: a Particle Emitter's game code calls (ray::ParticleEmitter).
        static uint64_t ApiFindParticleEmitter(void* engine, uint64_t object);
        static void ApiParticleSet(void* engine, uint64_t emitter, int what, float value);
        static float ApiParticleGet(void* engine, uint64_t emitter, int what);
        static void ApiSetCursor(void* engine, int locked);
        static void ApiSetActive(void* engine, uint64_t object, int active);
        static void ApiSetTimeScale(void* engine, float scale);
        static int ApiIsActive(void* engine, uint64_t object);
        // Object fields (UI U3b): every copy of a project component with them that hasn't yet, finds the
        // objects its files name (ObjectFieldNotes) and holds their IDs. Before the systems each frame
        // (cheap when there's nothing new: the objects loaded, spawned, or a scene entered).
        void ResolveObjectFields();
        static uint32_t ApiUiState(void* engine, uint64_t object);
        static uint32_t ApiPlaySound(void* engine, const uint64_t* soundGuid, float volume);
        static void ApiStopSound(void* engine, uint32_t sound);
        static int ApiSoundPlaying(void* engine, uint32_t sound);
        static uint32_t PlaySoundOn(GameRuntime* self, const uint64_t* soundGuid, int bus, float volume, const float* point, float nearDistance,
            float farDistance, const char* caller);
        int BusOf(const char* name, const char* caller);
        static uint32_t ApiPlaySoundOn(void* engine, const uint64_t* soundGuid, const char* bus, float volume, const float* point, float nearDistance, float farDistance);
        static void ApiBusCall(void* engine, const char* bus, int what, float a, float b);
        static float ApiBusValue(void* engine, const char* bus, int what);
        static uint32_t ApiPlayMusic(void* engine, const uint64_t* soundGuid, float fade);
        static uint32_t ApiPlaySoundAt(void* engine, const uint64_t* soundGuid, const float* point, float volume, float nearDistance, float farDistance);
        static void ApiSoundSourceCall(void* engine, uint64_t object, int what, float a, float b);
        static int ApiSoundSourcePlaying(void* engine, uint64_t object);
        static int ApiAnimatorRootMotion(void* engine, uint64_t animator, float* out);
        static uint64_t ApiFindWith(void* engine, const char* type);
        static uint64_t ApiInChildren(void* engine, uint64_t object, const char* type);
        static int ApiShaderValue(void* engine, uint64_t object, const char* component, const char* property, float* value, int write);
        static int ApiComputeRead(void* engine, uint64_t object, const char* resource, detail::ComputeReadData* out);
        static void ApiComputeRestart(void* engine, uint64_t object);
        static int ApiComputeWrite(void* engine, uint64_t object, const char* buffer, const void* data, uint32_t count, uint32_t elementBytes);
        static uint32_t ApiShaderId(void* engine, uint64_t object);
        static uint64_t ApiObjectOfShaderId(void* engine, uint32_t id);
        static int ApiBlendShapes(void* engine, uint64_t object, const char* const* names, float* values, uint32_t count, int write);
        static int ApiShaderColour(void* engine, uint64_t object, const char* component, const char* property, float* rgb, int write);
        static int ShaderSetting(void* engine, uint64_t object, const char* component, const char* property, float* value, int write, bool colour);
        // An Animator's playback (made from its component if it has none yet); null if no Animator.
        AnimatorPlayback* Playback(uint64_t object);
        // Its base (layer 0) or a layer (A6: 1 to kAnimatorLayers, made when first asked for); null (a
        // bad layer said once) if none.
        AnimatorTrack* Track(uint64_t object, uint32_t layer, const char* call);
        // A clip's GUID, by name or by its two halves; "" (said once in the Console) if none.
        std::string ClipGuid(const char* name, const uint64_t* guid, const std::string& nearClip, const char* call);
        // The length of what a playback plays (a blend: its cycle).
        float PlaybackLength(const AnimatorTrack& playback) const;
        ClipHooks m_clips;
        SoundHooks m_soundHooks;
        ComputeHooks m_computeHooks;
        std::vector<uint32_t> m_gameSounds;   // started by the game's code: stopped when it ends
        std::unordered_set<std::string> m_soundWarned;   // (a sound that couldn't play: said once)
        std::unordered_set<std::string> m_clipErrors;   // (each said once a play)
        void SpawnKept();
        void CaptureKept();
        // An always-loaded object as the game left it: each part (by its key in the prefab, "" the
        // root) with its placement and its own project components' values.
        struct KeptPart
        {
            std::string key;
            Transform transform;
            std::vector<std::pair<std::string, std::vector<uint8_t>>> components;
        };
        struct KeptObject
        {
            Guid prefab;
            std::vector<KeptPart> parts;
        };
        std::vector<Guid> m_alwaysLoaded;
        std::vector<flecs::entity_t> m_kept;            // their scene lines in the scene being played
        std::vector<KeptObject> m_keptStates;           // as the last scene left them
        // Saving (GameSaves.cpp): how each scene visited was left, by its GUID; a save read by Save::Load, put
        // in when the next scene enters; whether the scene playing was new; destroyed lines not to remember.
        std::filesystem::path m_saveFolder;
        SceneIdNow m_sceneIdNow;
        std::map<std::string, Json::Value> m_sceneMemory;
        std::optional<Json::Value> m_loading;
        bool m_firstVisit = true;
        bool m_forgetPlaying = false;
        std::unordered_set<std::string> m_destroyedForgotten;
        Json::Value ObjectState(flecs::entity entity) const;
        void SetObjectState(flecs::entity entity, const Json::Value& state);
        Json::Value CaptureScene() const;
        std::vector<flecs::entity> SavedEntities() const;
        void RememberScene();       // the scene playing, as it's left (LeaveScene)
        void PutBackRemembered();   // on entering: a loaded save's game data and kept objects, the scene as left
        static int ApiSaveWrite(void* engine, const char* slot);
        static int ApiSaveLoad(void* engine, const char* slot);
        static int ApiSaveExists(void* engine, const char* slot);
        static int ApiSaveDelete(void* engine, const char* slot);
        static uint32_t ApiSaveList(void* engine, detail::SaveSlotData* out, uint32_t max);
        static void ApiForgetScene(void* engine, const uint64_t* guid);
        static int ApiFirstVisit(void* engine);
        static uint32_t ApiSceneId(void* engine, uint64_t object, char* out, uint32_t max);
        static uint64_t ApiFindBySceneId(void* engine, const char* id);
        bool m_keptCaptured = false;                    // (a scene left: made from m_keptStates, not afresh)
        std::map<std::string, std::vector<uint8_t>> m_gameData;
        SceneIdFinder m_findSceneById;
        GraphicsGetter m_getGraphics;
        GraphicsSetter m_setGraphics;
        GraphicsGetter m_graphicsDefaults;
        GraphicsChosen m_playerChose;
        std::function<bool()> m_takePhoto, m_takingPhoto;
        bool m_quitRequest = false;

        // Spawning and destroying (gameplay G3), asked for during a system (the ECS is deferred
        // then) and done after it: spawned objects are scene lines added to the document, taken
        // away on Stop; destroyed scene lines are kept as snapshots and put back on Stop.
        void ApplySpawnsAndDestroys();
        struct PendingSpawn
        {
            uint64_t handle = 0;                // what Spawn returned (kPendingBit and a count)
            Guid prefab;
            Transform transform;
            uint64_t parent = 0;                // (UI U5b) the object it goes under: a handle, 0 for the top level
        };
        static constexpr uint64_t kPendingBit = 1ull << 63;
        std::vector<PendingSpawn> m_pendingSpawns;
        // UI U5b: each List's rows, made and reused here (UpdateLists): the object, and the item it shows.
        struct ListRows
        {
            std::vector<std::pair<flecs::entity_t, int>> rows;
        };
        std::map<flecs::entity_t, ListRows> m_lists;
        // Decals D5: the decals the game placed (ray::Decals::Place): aged, faded and removed here.
        void TickPlacedDecals();
        // Navigation N3: the scene's Nav Agents walked a frame (before the physics step, which moves their Characters).
        struct NavWalker
        {
            int type = -1;          // which agent type's crowd
            int agent = -1;         // its handle there
            float fallSpeed = 0.f;  // a Character's falling, metres a second (it doesn't fall on its own)
            bool seen = false;
        };
        void TickNavAgents();
        void EndNavAgents();
        void SetWorldTransformOf(flecs::entity entity, const Transform& wanted);
        std::vector<std::unique_ptr<NavCrowd>> m_navCrowds;                       // one for each agent type
        std::unordered_map<flecs::entity_t, NavWalker> m_navWalkers;
        std::unordered_map<flecs::entity_t, donut::math::float3> m_navAsked;    // destinations given before its walker was made
        static int ApiNavAgentSetDestination(void* engine, uint64_t object, const float* to);
        static void ApiNavAgentStop(void* engine, uint64_t object);
        static int ApiNavAgentState(void* engine, uint64_t object, float* velocity, float* remaining, uint32_t* flags);

    public:
        // Each walking Nav Agent's path ahead (its next corners), for the editor's View > Navigation.
        void NavAgentPaths(std::vector<std::vector<donut::math::float3>>& out) const;

    private:
        PlacedDecals m_placedDecals;
        uint32_t m_turnSeed = 0x9E3779B9u;   // (Place's random turns)
        std::vector<uint64_t> m_pendingDestroys;
        std::unordered_map<uint64_t, flecs::entity_t> m_spawnedHandles;   // Spawn's handle -> the line made
        std::unordered_set<flecs::entity_t> m_spawned;                    // lines spawned, still there
        std::vector<std::vector<SceneDocument::Snapshot>> m_destroyed;    // destroyed lines, parents first, in the order destroyed
        uint64_t m_spawnCount = 0;
        PhysicsWorld m_physics;
        NavWorld m_navigation;
        std::vector<NavAgentType> m_navTypes = DefaultNavAgentTypes();
        donut::math::float3 m_navFocus = { 0.f, 0.f, 0.f };
        double m_navAgentsMs = 0.0;   // this frame's Nav Agents (in the Stats' Navigation row)
        NavWorld::Gather NavGather() const;

        bool m_gameOn = false;                  // between Begin and End (across scene loads)
        const GameCode* m_code = nullptr;
        SceneFinder m_findScene;
        std::string m_sceneRequest;             // a path in Assets: the scene to load after this frame
        detail::EngineApi m_api{};
        detail::FrameState m_frame{};
        SceneDocument* m_document = nullptr;
        SceneWorld* m_world = nullptr;
        flecs::entity_t m_transformId = 0, m_engineMadeId = 0;   // (this world's: Entity's checks)
        bool m_cursorLocked = false;
        float m_timeScale = 1.f;   // the game's time scale (ray::Time::SetScale), 1 as Play starts
        std::unordered_map<flecs::entity_t, bool> m_activeBefore;   // switched on or off by the game: how each was (Stop)
        float m_pictureWidth = 0.f, m_pictureHeight = 0.f, m_pictureHeightShown = 1.f;
        bool m_debugDrawing = false;
        bool m_debugWarned = false;
        double m_debugClock = 0.0;   // (real seconds since Play: a paused game's lines still time out)
        std::vector<DebugLine> m_debugLines;
        std::vector<DebugText> m_debugTexts;
        // The camera the game looks through, found once a frame (ray::Picture).
        flecs::entity_t m_viewCamera = 0;
        uint64_t m_viewCameraFrame = UINT64_MAX;
        bool GameViewNow(GameView& view);
        std::vector<RunningSystem> m_systems;
        std::unordered_map<flecs::entity_t, Transform> m_lineTransforms;             // the scene lines' Transforms at Play
        std::unordered_set<flecs::entity_t> m_touched;                              // lines to rebuild on Stop
        // Components the game took off that the objects' prefabs give them (Object::Remove): each marked as
        // removed, the mark itself taken away on Stop (the scene's own removals are put back by the rebuild).
        std::vector<std::pair<flecs::entity_t, flecs::entity_t>> m_removedByGame;
        std::vector<std::pair<flecs::entity_t, flecs::entity_t>> m_toOwn;   // (object, component) found sharing a prefab's component mid-play: own it after the frame
        std::vector<std::string> m_stoppedNames;
        std::vector<uint32_t> m_counts;
        std::vector<double> m_times;
        double m_navigationMs = 0.0;
        std::string m_nameBuffer;
    };
}
