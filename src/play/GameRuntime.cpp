// RayEngine - play mode's running game.
// Copyright (c) 2026 RayEngine contributors.

#include "play/GameRuntime.h"
#include "assets/BlendShapes.h"

#include "navigation/NavScene.h"

#include "audio/SoundSystem.h"
#include "play/CrashReport.h"
#include "play/GameCamera.h"

#include "play/ProjectComponents.h"
#include "scene/SoundComponents.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "scene/Animation.h"
#include "scene/SceneDocument.h"
#include "scene/SceneWorld.h"
#include "scene/DecalGrid.h"
#include "scene/UiComponents.h"
#include "ui/UiScene.h"

#include <donut/core/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>

#if defined(_MSC_VER)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace donut;
using namespace donut::math;

namespace ray
{
    // A system's `ray::Transform&` (the public header's) is handed the engine's Transforms as they
    // are stored: the two must be laid out alike (decision 0012; the public one is checked the same
    // way in PublicHeaderTests).
    static_assert(sizeof(Transform) == 40 && offsetof(Transform, position) == 0 && offsetof(Transform, rotation) == 12
            && offsetof(Transform, scale) == 28,
        "the engine's Transform must keep the layout the public ray::Transform has");

    namespace
    {
        // Runs a system's batch, and on Windows catches a crash in it (an access violation) so play
        // stops that system instead of the editor closing; `crash` says what it was and on which line
        // (looked up only when one happens: the __try costs nothing while nothing goes wrong).
        int GuardedRun(detail::SystemRun run, void* const* columns, const uint64_t* objects, uint32_t count, CrashDetails& crash)
        {
#if defined(_MSC_VER)
            __try
            {
                return run(columns, objects, count);
            }
            __except (CrashFilter(GetExceptionInformation(), reinterpret_cast<const void*>(run), crash))
            {
                return 2;
            }
#else
            (void)crash;
            return run(columns, objects, count);
#endif
        }
    }

    GameRuntime::GameRuntime()
    {
        m_api.version = detail::kApiVersion;
        m_api.engine = this;
        m_api.frame = &m_frame;
        m_api.log = &ApiLog;
        m_api.alive = &ApiAlive;
        m_api.name = &ApiName;
        m_api.getTransform = &ApiGetTransform;
        m_api.setTransform = &ApiSetTransform;
        m_api.component = &ApiComponent;
        m_api.addComponent = &ApiAddComponent;
        m_api.removeComponent = &ApiRemoveComponent;
        m_api.find = &ApiFind;
        m_api.parent = &ApiParent;
        m_api.spawn = &ApiSpawn;
        m_api.destroy = &ApiDestroy;
        m_api.findAll = &ApiFindAll;
        m_api.children = &ApiChildren;
        m_api.worldPosition = &ApiWorldPosition;
        m_api.getWorldTransform = &ApiGetWorldTransform;
        m_api.setWorldTransform = &ApiSetWorldTransform;
        m_api.raycast = &ApiRaycast;
        m_api.raycastFiltered = &ApiRaycastFiltered;
        m_api.sphereCast = &ApiSphereCast;
        m_api.overlap = &ApiOverlap;
        m_api.hasBody = &ApiHasBody;
        m_api.velocity = &ApiVelocity;
        m_api.setVelocity = &ApiSetVelocity;
        m_api.push = &ApiPush;
        m_api.contacts = &ApiContacts;
        m_api.hasCharacter = &ApiHasCharacter;
        m_api.moveCharacter = &ApiMoveCharacter;
        m_api.characterState = &ApiCharacterState;
        m_api.loadScene = &ApiLoadScene;
        m_api.loadSceneById = &ApiLoadSceneById;
        m_api.gameData = &ApiGameData;
        m_api.getGraphics = &ApiGetGraphics;
        m_api.setGraphics = &ApiSetGraphics;
        m_api.quit = &ApiQuit;
        m_api.graphicsDefaults = &ApiGraphicsDefaults;
        m_api.playerChoseGraphics = &ApiPlayerChoseGraphics;
        m_api.takePhoto = &ApiTakePhoto;
        m_api.takingPhoto = &ApiTakingPhoto;
        m_api.screenRay = &ApiScreenRay;
        m_api.worldToScreen = &ApiWorldToScreen;
        m_api.debugLine = &ApiDebugLine;
        m_api.debugText = &ApiDebugText;
        m_api.saveWrite = &ApiSaveWrite;
        m_api.saveLoad = &ApiSaveLoad;
        m_api.saveExists = &ApiSaveExists;
        m_api.saveDelete = &ApiSaveDelete;
        m_api.saveList = &ApiSaveList;
        m_api.forgetScene = &ApiForgetScene;
        m_api.firstVisit = &ApiFirstVisit;
        m_api.sceneId = &ApiSceneId;
        m_api.findBySceneId = &ApiFindBySceneId;
        m_api.navState = &ApiNavState;
        m_api.navFindPath = &ApiNavFindPath;
        m_api.navNearest = &ApiNavNearest;
        m_api.navRandomPoint = &ApiNavRandomPoint;
        m_api.navAgentSetDestination = &ApiNavAgentSetDestination;
        m_api.navAgentStop = &ApiNavAgentStop;
        m_api.navAgentState = &ApiNavAgentState;
        m_api.findAnimator = &ApiFindAnimator;
        m_api.animatorPlay = &ApiAnimatorPlay;
        m_api.animatorBlend = &ApiAnimatorBlend;
        m_api.animatorSet = &ApiAnimatorSet;
        m_api.animatorState = &ApiAnimatorState;
        m_api.animatorWeight = &ApiAnimatorWeight;
        m_api.animatorMask = &ApiAnimatorMask;
        m_api.animatorFired = &ApiAnimatorFired;
        m_api.animatorRootMotion = &ApiAnimatorRootMotion;
        m_api.findParticleEmitter = &ApiFindParticleEmitter;
        m_api.findWith = &ApiFindWith;
        m_api.inChildren = &ApiInChildren;
        m_api.shaderValue = &ApiShaderValue;
        m_api.shaderColour = &ApiShaderColour;
        m_api.computeRead = &ApiComputeRead;
        m_api.blendShapes = &ApiBlendShapes;
        m_api.computeRestart = &ApiComputeRestart;
        m_api.computeWrite = &ApiComputeWrite;
        m_api.shaderId = &ApiShaderId;
        m_api.objectOfShaderId = &ApiObjectOfShaderId;
        m_api.particleSet = &ApiParticleSet;
        m_api.particleGet = &ApiParticleGet;
        m_api.setCursor = &ApiSetCursor;
        m_api.setActive = &ApiSetActive;
        m_api.isActive = &ApiIsActive;
        m_api.setTimeScale = &ApiSetTimeScale;
        m_api.placeDecal = &ApiPlaceDecal;
        m_api.setMostDecals = &ApiSetMostDecals;
        m_api.spawnUnder = &ApiSpawnUnder;
        m_api.uiState = &ApiUiState;
        m_api.playSound = &ApiPlaySound;
        m_api.stopSound = &ApiStopSound;
        m_api.soundPlaying = &ApiSoundPlaying;
        m_api.playSoundAt = &ApiPlaySoundAt;
        m_api.soundSourceCall = &ApiSoundSourceCall;
        m_api.soundSourcePlaying = &ApiSoundSourcePlaying;
        m_api.playSoundOn = &ApiPlaySoundOn;
        m_api.busCall = &ApiBusCall;
        m_api.busValue = &ApiBusValue;
        m_api.playMusic = &ApiPlayMusic;
    }

    GameRuntime::~GameRuntime()
    {
        if (Playing())
            End();
    }

    flecs::entity GameRuntime::Entity(uint64_t id) const
    {
        if (!m_world || id == 0)
            return {};
        if (id & kPendingBit)
        {
            // A spawned object's handle: its line once made.
            const auto made = m_spawnedHandles.find(id);
            if (made == m_spawnedHandles.end())
                return {};
            id = made->second;
        }
        // (Its table looked up once and asked three things: every call from a project's code starts here.)
        flecs::world_t* w = m_world->World().c_ptr();
        if (!ecs_is_alive(w, flecs::entity_t(id)))
            return {};
        const ecs_table_t* table = ecs_get_table(w, flecs::entity_t(id));
        if (!table || !ecs_table_has_id(w, table, m_transformId) || ecs_table_has_id(w, table, EcsPrefab)
            || ecs_table_has_id(w, table, m_engineMadeId))
            return {};
        return flecs::entity(m_world->World(), flecs::entity_t(id));
    }

    void GameRuntime::Touch(flecs::entity entity)
    {
        m_touched.insert(SceneDocument::OwnerOf(entity).id());
    }

    void GameRuntime::Begin(SceneDocument& document, SceneWorld& world, const GameCode* code)
    {
        if (Playing())
            End();
        m_gameOn = true;
        m_code = code;
        m_frame = {};
        m_timeScale = 1.f;
        m_cursorLocked = false;   // (free until the game locks it)
        m_stoppedNames.clear();
        m_engineCopies.clear();
        m_onceWarnings.clear();
        m_sceneRequest.clear();
        m_quitRequest = false;
        m_gameData.clear();
        m_keptStates.clear();
        m_keptCaptured = false;
        m_sceneMemory.clear();   // (each Play a new game: no scene remembered)
        m_loading.reset();
        EnterScene(document, world);
    }

    void GameRuntime::EnterScene(SceneDocument& document, SceneWorld& world)
    {
        if (!m_gameOn)
            return;
        if (m_document)
            LeaveScene();
        const GameCode* code = m_code;
        m_document = &document;
        m_world = &world;
        m_projectIds = {};   // (a world can be made where an old one was)
        m_transformId = world.World().component<Transform>().id();
        m_engineMadeId = world.World().component<EngineMade>().id();
        // Object fields found afresh as this scene plays (the last Play's are stale: UI U3b).
        world.World().remove_all(world.World().pair<ObjectFieldsResolved>(flecs::Wildcard));
        m_pendingSpawns.clear();
        m_pendingDestroys.clear();
        m_placedDecals.Clear();
        m_lists.clear();
        m_spawnedHandles.clear();
        m_spawned.clear();
        m_destroyed.clear();
        m_destroyedForgotten.clear();
        m_forgetPlaying = false;
        m_touched.clear();
        m_removedByGame.clear();
        m_toOwn.clear();
        m_lineTransforms.clear();
        for (const flecs::entity& line : document.InstancesInOrder())
            m_lineTransforms[line.id()] = line.get<Transform>();
        // The always-loaded objects (game managers): made before anything runs (given their own
        // copies of project components below, as everything else).
        SpawnKept();
        // Every Animator's playback, made now (systems run deferred, so one made by a system's first
        // call wouldn't be seen by its next): its clip from the start, or held (animation A3).
        {
            std::vector<flecs::entity> animators;
            world.World().each([&](flecs::entity entity, const Animator& animator) {
                if (animator.present && world.InCurrentStage(entity))
                    animators.push_back(entity);
            });
            for (flecs::entity entity : animators)
                entity.set<AnimatorPlayback>(StartPlayback(entity.get<Animator>()));
            m_clipErrors.clear();
        }

        flecs::world_t* w = world.World().c_ptr();
        const flecs::entity_t removedTag = ProjectRemovedTag(w);
        const flecs::entity_t stage = world.World().component<Stage>().id();

        // Every object with a project component gets its own copy (instances share their prefab's).
        for (const ProjectComponent& component : ProjectComponents())
        {
            if (component.retired)
                continue;
            const flecs::entity_t id = ProjectComponentId(w, component.name);
            ecs_query_desc_t desc = {};
            desc.terms[0].id = id;
            desc.terms[0].inout = EcsIn;
            desc.terms[1].id = stage;
            desc.terms[1].oper = EcsNot;
            ecs_query_t* query = ecs_query_init(w, &desc);
            std::vector<flecs::entity_t> shared, owning;
            ecs_iter_t it = ecs_query_iter(w, query);
            while (ecs_query_next(&it))
                for (int32_t i = 0; i < it.count; ++i)
                    (ecs_field_is_self(&it, 0) ? owning : shared).push_back(it.entities[i]);
            ecs_query_fini(query);
            for (flecs::entity_t e : shared)
            {
                const void* base = ecs_get_id(w, e, id);
                if (!base)
                    continue;
                const std::vector<uint8_t> bytes(static_cast<const uint8_t*>(base), static_cast<const uint8_t*>(base) + component.size);
                ecs_set_id(w, e, id, bytes.size(), bytes.data());
                Touch(flecs::entity(world.World(), e));
            }
            for (flecs::entity_t e : owning)
                Touch(flecs::entity(world.World(), e));
        }

        // Each system's query: its components (and Transform), not removed ones, not prefab mode's.
        m_systems.clear();
        if (code && code->Loaded())
            for (const GameCode::System& system : code->Systems())
            {
                RunningSystem running;
                running.system = &system;
                running.stopped = std::find(m_stoppedNames.begin(), m_stoppedNames.end(), system.name) != m_stoppedNames.end();
                ecs_query_desc_t desc = {};
                int terms = 0;
                for (size_t p = 0; p < system.params.size(); ++p)
                {
                    const detail::ParamDesc& param = system.params[p];
                    if (param.type == detail::ParamType::Object)
                    {
                        running.termOf.push_back(-1);
                        running.sizes.push_back(0);
                        running.engine.push_back(nullptr);
                        continue;
                    }
                    flecs::entity_t id = 0;
                    uint32_t size = 0;
                    const EngineComponentType* engine = nullptr;
                    if (param.type == detail::ParamType::Transform)
                    {
                        id = world.World().component<Transform>().id();
                        size = uint32_t(sizeof(Transform));
                        running.writesTransform = running.writesTransform || param.write;
                        if (param.write)
                            running.transformParam = int(p);
                    }
                    else if (system.components[p].rfind("engine:", 0) == 0)
                    {
                        // An engine component (ray::PointLight&): the objects that have it; the code
                        // is handed copies (EngineCopy), written back after the system.
                        engine = FindEngineComponentType(system.components[p].substr(7));
                        id = engine ? EngineComponentId(world.World(), *engine->type) : 0;
                        size = engine ? engine->size : 0;
                    }
                    else
                    {
                        id = ProjectComponentId(w, system.components[p]);
                        size = FindProjectComponent(system.components[p])->size;
                    }
                    running.termOf.push_back(terms);
                    running.sizes.push_back(size);
                    running.engine.resize(running.termOf.size() - 1, nullptr);
                    running.engine.push_back(engine);
                    desc.terms[terms].id = id;
                    desc.terms[terms].inout = param.write ? EcsInOut : EcsIn;
                    ++terms;
                }
                // (A system asking only for the object: every object, by its Transform.)
                if (terms == 0)
                {
                    desc.terms[terms].id = world.World().component<Transform>().id();
                    desc.terms[terms].inout = EcsIn;
                    ++terms;
                }
                const int componentTerms = terms;
                for (size_t p = 0; p < system.params.size(); ++p)
                    if (system.params[p].type == detail::ParamType::Component && !running.engine[p] && terms < FLECS_TERM_COUNT_MAX - 2)
                    {
                        desc.terms[terms].id = ecs_pair(removedTag, ProjectComponentId(w, system.components[p]));
                        desc.terms[terms].oper = EcsNot;
                        desc.terms[terms].src.id = EcsSelf;
                        ++terms;
                    }
                desc.terms[terms].id = stage;
                desc.terms[terms].oper = EcsNot;
                ++terms;
                // (Nor what the engine made to draw things: grass, terrain and ocean tiles.)
                desc.terms[terms].id = world.World().component<EngineMade>().id();
                desc.terms[terms].oper = EcsNot;
                (void)componentTerms;
                running.query = ecs_query_init(w, &desc);
                if (!running.query)
                {
                    log::error("The system %s (%s) couldn't be set up; it won't run.", system.name.c_str(), system.where.c_str());
                    continue;
                }
                m_systems.push_back(std::move(running));
            }
        m_counts.assign(m_systems.size(), 0);
        m_times.assign(m_systems.size(), 0.0);
        // Saving: what a loaded save holds, and how this scene was left (before physics makes its bodies where the
        // objects are).
        PutBackRemembered();
        // Physics: a body for every Collider and a ground for every Terrain (docs/plans/physics.md).
        m_physics.Begin(world);
        for (const std::string& message : m_physics.TakeMessages())
            log::info("%s", message.c_str());
        for (const std::string& warning : m_physics.TakeWarnings())
            log::warning("%s", warning.c_str());
        // Navigation: built over what the physics bodies stand on, a metre of room around it.
        if (float3 min, max; m_physics.FixedBounds(min, max) && !m_navTypes.empty())
        {
            m_navigation.SetWater(NavWatersOf(world));   // (for types with a Max Water Depth: N2)
            m_navigation.Begin(m_navTypes, min - float3(1.f), max + float3(1.f, 3.f, 1.f));
        }
    }

    NavWorld::Gather GameRuntime::NavGather() const
    {
        return [this](const float3& min, const float3& max, std::vector<float3>& out) { m_physics.FixedTriangles(min, max, out); };
    }

    void GameRuntime::FinishNavigation()
    {
        m_navigation.Finish(NavGather());
    }

    void GameRuntime::RunSystem(RunningSystem& running, uint32_t& count)
    {
        const GameCode::System& system = *running.system;
        flecs::world_t* w = m_world->World().c_ptr();
        const size_t params = system.params.size();
        std::vector<uint8_t*> base(params, nullptr);
        std::vector<bool> self(params, true);
        std::vector<void*> columns(params + 1, nullptr);
        std::vector<uint8_t> transformsBefore;
        std::vector<flecs::entity_t> moved;
        std::vector<std::vector<uint8_t>> engineData(params), engineBefore(params);
        int status = 0;
        CrashDetails crash;

        // Whether anything is switched off at all: if nothing is, no object's parents need walking to
        // find out (that walk was over half a simple system's time: the gameplay profile, 2026-11-21).
        const bool anyOff = ecs_count_id(w, m_world->World().component<Inactive>().id()) > 0;
        ecs_defer_begin(w);
        ecs_iter_t it = ecs_query_iter(w, running.query);
        while (ecs_query_next(&it))
        {
            if (status != 0)
                continue;   // (stopped: the rest of the iteration is drained)
            bool allSelf = true;
            bool sharedWrite = false;
            // Engine components (ray::PointLight&): copies of each object's, filled now; an object whose
            // component an instance removed is skipped.
            std::vector<bool> engineOk(size_t(it.count), true);
            // (Switched off, they don't run: no copy made. 2026-11-08: 100 lights switched off
            // still cost 0.14 ms.)
            std::vector<bool> on;
            bool anyEngine = false;
            for (size_t p = 0; p < params; ++p)
                anyEngine = anyEngine || (running.termOf[p] >= 0 && running.engine[p]);
            if (anyEngine)
            {
                on.resize(size_t(it.count));
                for (int32_t i = 0; i < it.count; ++i)
                    on[size_t(i)] = !anyOff || SceneWorld::ActiveInHierarchy(flecs::entity(m_world->World(), it.entities[i]));
            }
            for (size_t p = 0; p < params; ++p)
            {
                const int term = running.termOf[p];
                if (term < 0)
                    continue;
                if (const EngineComponentType* engine = running.engine[p])
                {
                    engineData[p].assign(size_t(it.count) * engine->size, 0);
                    for (int32_t i = 0; i < it.count; ++i)
                        if (!on[size_t(i)])
                            engineOk[size_t(i)] = false;
                        else if (!FillEngineCopy(flecs::entity(m_world->World(), it.entities[i]), *engine, engineData[p].data() + size_t(i) * engine->size))
                            engineOk[size_t(i)] = false;
                    engineBefore[p] = engineData[p];
                    base[p] = engineData[p].data();
                    self[p] = true;
                    continue;
                }
                base[p] = static_cast<uint8_t*>(ecs_field_w_size(&it, running.sizes[p], int8_t(term)));
                self[p] = ecs_field_is_self(&it, int8_t(term));
                allSelf = allSelf && self[p];
                sharedWrite = sharedWrite || (!self[p] && system.params[p].write);
            }
            static_assert(sizeof(ecs_entity_t) == sizeof(uint64_t));
            const uint64_t* objects = reinterpret_cast<const uint64_t*>(it.entities);

            // Objects switched off (or inside something switched off) are skipped.
            auto active = [&](int32_t i) {
                return engineOk[size_t(i)] && (!anyOff || SceneWorld::ActiveInHierarchy(flecs::entity(m_world->World(), it.entities[i])));
            };
            if (sharedWrite)
            {
                // Sharing its prefab's copy of something the system changes: given its own after this
                // frame (changing the prefab's would change every instance).
                for (int32_t i = 0; i < it.count; ++i)
                    for (size_t p = 0; p < params; ++p)
                        if (running.termOf[p] >= 0 && !self[p] && system.params[p].write)
                            m_toOwn.emplace_back(it.entities[i], ProjectComponentId(w, system.components[p]));
                continue;
            }
            int32_t i = 0;
            while (i < it.count && status == 0)
            {
                if (!active(i))
                {
                    ++i;
                    continue;
                }
                int32_t end = i + 1;
                while (end < it.count && allSelf && active(end))
                    ++end;
                for (size_t p = 0; p < params; ++p)
                    columns[p] = running.termOf[p] < 0 ? nullptr : self[p] ? base[p] + size_t(i) * running.sizes[p] : base[p];
                // The Transforms as they were, so only those it really changed count as moved (a
                // system over every object with a Transform marked them all, every frame: the author's
                // terrain scene, 39 ms, 2026-11-09).
                const int tp = running.transformParam;
                const bool checkMoves = running.writesTransform && tp >= 0 && columns[size_t(tp)] && self[size_t(tp)];
                if (checkMoves)
                {
                    const uint8_t* at = static_cast<const uint8_t*>(columns[size_t(tp)]);
                    transformsBefore.assign(at, at + size_t(end - i) * sizeof(Transform));
                }
                status = GuardedRun(system.run, columns.data(), objects + i, uint32_t(end - i), crash);
                count += uint32_t(end - i);
                // What it changed of the engine's components: kept with this frame's copies, written
                // back after the system (WriteBackEngineCopies).
                for (size_t p = 0; p < params; ++p)
                    if (const EngineComponentType* engine = running.engine[p]; engine && system.params[p].write)
                        for (int32_t k = i; k < end; ++k)
                        {
                            const uint8_t* now = engineData[p].data() + size_t(k) * engine->size;
                            const uint8_t* was = engineBefore[p].data() + size_t(k) * engine->size;
                            if (std::memcmp(now, was, engine->size) == 0)
                                continue;
                            auto& copy = m_engineCopies[{ it.entities[k], engine }];
                            if (!copy)
                            {
                                copy = std::make_unique<EngineCopy>();
                                copy->entity = it.entities[k];
                                copy->type = engine;
                                copy->before.assign(was, was + engine->size);
                            }
                            copy->data.assign(now, now + engine->size);
                        }
                if (checkMoves)
                {
                    for (int32_t k = i; k < end; ++k)
                        if (std::memcmp(static_cast<const uint8_t*>(columns[size_t(tp)]) + size_t(k - i) * sizeof(Transform),
                                transformsBefore.data() + size_t(k - i) * sizeof(Transform), sizeof(Transform)) != 0)
                            moved.push_back(it.entities[k]);
                }
                else if (running.writesTransform)
                    for (int32_t k = i; k < end; ++k)
                        moved.push_back(it.entities[k]);
                i = end;
            }
        }
        ecs_defer_end(w);
        WriteBackEngineCopies();

        for (flecs::entity_t e : moved)
        {
            const flecs::entity entity(m_world->World(), e);
            m_world->MarkMoved(entity);
            Touch(entity);
        }
        if (status != 0)
        {
            running.stopped = true;
            m_stoppedNames.push_back(system.name);
            if (status == 2)
                log::error("%s", CrashMessage(system.name, system.where, crash).c_str());
            else
                log::error("The system %s (%s) has stopped; the other systems go on.", system.name.c_str(), system.where.c_str());
        }
    }

    void GameRuntime::Tick(float seconds, const PlayInput& input)
    {
        if (!Playing() || !m_document)
            return;
        m_frame.realDelta = m_frame.frame == 0 ? 0.f : std::clamp(seconds, 0.f, 0.25f);   // (Play's first frame: 0)
        m_frame.timeScale = m_timeScale;
        m_frame.delta = m_frame.realDelta * m_timeScale;   // (the game's time: 0 while paused, UI U4c)
        WriteBackEngineCopies();  // (any changed outside a system)
        m_engineCopies.clear();   // (this frame's engine components are filled afresh when asked for)
        m_frame.elapsed += m_frame.delta;
        std::memcpy(m_frame.keysHeld, input.keysHeld, sizeof m_frame.keysHeld);
        std::memcpy(m_frame.keysPressed, input.keysPressed, sizeof m_frame.keysPressed);
        std::memcpy(m_frame.buttonsHeld, input.buttonsHeld, sizeof m_frame.buttonsHeld);
        std::memcpy(m_frame.buttonsPressed, input.buttonsPressed, sizeof m_frame.buttonsPressed);
        m_frame.mouseX = input.mouseX;
        m_frame.mouseY = input.mouseY;
        m_frame.scroll = input.scroll;
        m_frame.inputCaptured = input.captured ? 1u : 0u;
        const bool over = !m_cursorLocked && input.pointerU >= 0.f && input.pointerV >= 0.f;
        m_frame.pointerX = over ? input.pointerU * m_pictureWidth : -1.f;
        m_frame.pointerY = over ? input.pointerV * m_pictureHeight : -1.f;
        m_frame.pictureWidth = m_pictureWidth;
        m_frame.pictureHeight = m_pictureHeight;
        // Debug drawing whose time is up goes (this frame's own, 0 seconds, lasted until now).
        m_debugClock += m_frame.realDelta > 0.f ? m_frame.realDelta : 1e-6;
        std::erase_if(m_debugLines, [&](const DebugLine& l) { return l.until < m_debugClock; });
        std::erase_if(m_debugTexts, [&](const DebugText& t) { return t.until < m_debugClock; });
        m_frame.cursorLocked = m_cursorLocked ? 1u : 0u;
        static_assert(sizeof m_frame.padHeld == sizeof input.pads.held && sizeof m_frame.padAxes == sizeof input.pads.axes);
        m_frame.padsConnected = input.pads.connected;
        std::memcpy(m_frame.padHeld, input.pads.held, sizeof m_frame.padHeld);
        std::memcpy(m_frame.padPressed, input.pads.pressed, sizeof m_frame.padPressed);
        std::memcpy(m_frame.padAxes, input.pads.axes, sizeof m_frame.padAxes);
        ResolveObjectFields();   // (objects loaded or spawned since: their object fields found)

        for (uint32_t phase = 0; phase <= uint32_t(2); ++phase)
        {
            // Physics between Gameplay and AfterGameplay (what follows things sees where they ended up).
            if (phase == 2)
            {
                const auto navStarted = std::chrono::steady_clock::now();
                TickNavAgents();   // (they move their Characters: before the step)
                m_navAgentsMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - navStarted).count();
                for (flecs::entity_t moved : m_physics.Update(m_frame.delta))
                    Touch(flecs::entity(m_world->World(), moved));
                // Fixed colliders that came, went or moved: the ground's tiles there are built again (N4).
                for (const PhysicsWorld::Box& changed : m_physics.TakeFixedChanges())
                    m_navigation.Changed(changed.min, changed.max);
                for (const std::string& warning : m_physics.TakeWarnings())
                    log::warning("%s", warning.c_str());
            }
            for (size_t s = 0; s < m_systems.size(); ++s)
            {
                RunningSystem& running = m_systems[s];
                if (running.stopped || running.system->phase != phase)
                    continue;
                uint32_t count = 0;
                const auto started = std::chrono::steady_clock::now();
                RunSystem(running, count);
                m_counts[s] = count;
                ApplySpawnsAndDestroys();   // (done between systems: the next one sees them)
                m_times[s] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            }
        }

        TickPlacedDecals();
        // Navigation's tiles, a little at a time (1 ms of this thread's time at most; the building itself on workers).
        m_navigationMs = m_navAgentsMs;   // (the agents' share: their paths, steering and what's in their way)
        m_navAgentsMs = 0.0;
        if (m_navigation.Running() && !m_navigation.Ready())
        {
            const auto started = std::chrono::steady_clock::now();
            m_navigation.Update(m_navFocus, NavGather(), 1.0);
            m_navigationMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        }

        // Objects found sharing a prefab's component that a system changes: their own copy now.
        flecs::world_t* w = m_world->World().c_ptr();
        for (const auto& [e, id] : m_toOwn)
            if (!ecs_owns_id(w, e, id))
                if (const void* base = ecs_get_id(w, e, id))
                {
                    const ecs_size_t size = ecs_get_type_info(w, id)->size;
                    const std::vector<uint8_t> bytes(static_cast<const uint8_t*>(base), static_cast<const uint8_t*>(base) + size);
                    ecs_set_id(w, e, id, size_t(size), bytes.data());
                    Touch(flecs::entity(m_world->World(), e));
                }
        m_toOwn.clear();
        ++m_frame.frame;
    }

    void GameRuntime::End()
    {
        if (!Playing())
            return;
        // The game's sounds stop with it.
        if (m_soundHooks.stop)
            for (const uint32_t sound : m_gameSounds)
                m_soundHooks.stop(sound);
        m_gameSounds.clear();
        m_soundWarned.clear();
        m_debugLines.clear();
        m_debugTexts.clear();
        m_debugClock = 0.0;
        m_debugWarned = false;
        m_viewCameraFrame = UINT64_MAX;
        m_loading.reset();   // (Stop: no save half loaded, no scene remembered)
        LeaveScene();
        m_gameOn = false;
        m_code = nullptr;
        m_sceneRequest.clear();
        m_gameData.clear();
        m_keptStates.clear();
        m_keptCaptured = false;
        m_sceneMemory.clear();
    }

    void GameRuntime::SpawnKept()
    {
        m_kept.clear();
        flecs::world_t* w = m_world->World().c_ptr();
        auto make = [&](const Guid& prefab) -> flecs::entity {
            if (!m_document->Prefab(prefab))
            {
                log::warning("An always-loaded prefab (File > Build Settings) isn't in the project any more (%s).", prefab.ToString().c_str());
                return {};
            }
            const flecs::entity line = m_document->AddInstance(prefab, float3(0.f));
            if (line)
            {
                m_spawned.insert(line.id());   // (taken away when the scene goes, and on Stop)
                m_kept.push_back(line.id());
            }
            return line;
        };
        if (!m_keptCaptured)
        {
            for (const Guid& prefab : m_alwaysLoaded)
                make(prefab);
            return;
        }
        // As the last scene left them (one destroyed by the game stays gone).
        for (const KeptObject& kept : m_keptStates)
        {
            const flecs::entity line = make(kept.prefab);
            if (!line)
                continue;
            std::vector<flecs::entity> parts = { line };
            if (const Parts* list = line.try_get<Parts>())
                for (flecs::entity_t part : list->list)
                    parts.push_back(flecs::entity(m_world->World(), part));
            for (const KeptPart& state : kept.parts)
                for (const flecs::entity& part : parts)
                {
                    if (!part.is_alive() || SceneDocument::PartKey(part) != state.key)
                        continue;
                    m_world->SetTransform(part, state.transform, true);
                    for (const auto& [name, bytes] : state.components)
                        if (const flecs::entity_t id = ProjectComponentId(w, name); id && ecs_get_type_info(w, id)
                            && size_t(ecs_get_type_info(w, id)->size) == bytes.size())
                            ecs_set_id(w, part.id(), id, bytes.size(), bytes.data());
                    break;
                }
        }
    }

    void GameRuntime::CaptureKept()
    {
        if (!m_world)
            return;
        flecs::world_t* w = m_world->World().c_ptr();
        m_keptStates.clear();
        m_keptCaptured = true;
        for (flecs::entity_t id : m_kept)
        {
            const flecs::entity line(m_world->World(), id);
            if (!line.is_alive())
                continue;   // (destroyed by the game: stays gone)
            const InstanceInfo* info = line.try_get<InstanceInfo>();
            KeptObject& kept = m_keptStates.emplace_back();
            kept.prefab = info ? info->prefab : Guid();
            std::vector<flecs::entity> parts = { line };
            if (const Parts* list = line.try_get<Parts>())
                for (flecs::entity_t part : list->list)
                    parts.push_back(flecs::entity(m_world->World(), part));
            for (const flecs::entity& part : parts)
            {
                if (!part.is_alive())
                    continue;
                KeptPart& state = kept.parts.emplace_back();
                state.key = part == line ? std::string() : SceneDocument::PartKey(part);
                state.transform = part.get<Transform>();
                for (const ProjectComponent& component : ProjectComponents())
                {
                    if (component.retired)
                        continue;
                    const flecs::entity_t cid = ProjectComponentId(w, component.name);
                    if (!cid || !ecs_owns_id(w, part.id(), cid))
                        continue;
                    const auto* bytes = static_cast<const uint8_t*>(ecs_get_id(w, part.id(), cid));
                    if (bytes)
                        state.components.emplace_back(component.name, std::vector<uint8_t>(bytes, bytes + component.size));
                }
            }
        }
        m_kept.clear();
    }

    std::vector<flecs::entity> GameRuntime::KeptObjects() const
    {
        std::vector<flecs::entity> out;
        if (!m_world)
            return out;
        for (flecs::entity_t id : m_kept)
            if (const flecs::entity line(m_world->World(), id); line.is_alive())
                out.push_back(line);
        return out;
    }

    void* GameRuntime::GameData(const std::string& component)
    {
        if (!m_gameOn)
            return nullptr;
        if (const auto found = m_gameData.find(component); found != m_gameData.end())
            return found->second.data();
        const ProjectComponent* c = FindProjectComponent(component);
        if (!c || c->retired)
            return nullptr;
        return m_gameData.emplace(component, c->defaults).first->second.data();
    }

    void GameRuntime::LeaveScene()
    {
        if (!m_document)
            return;
        RememberScene();   // (saving: as it's left, before anything is put back)
        CaptureKept();     // (before they go with the scene's spawned objects)
        if (m_loading)
        {
            // A save being loaded: its always-loaded objects and game data, not these (PutBackRemembered).
            m_keptStates.clear();
            m_keptCaptured = false;
            m_gameData.clear();
        }
        for (RunningSystem& running : m_systems)
            if (running.query)
                ecs_query_fini(running.query);
        m_systems.clear();
        m_pendingSpawns.clear();
        m_pendingDestroys.clear();
        m_placedDecals.Clear();
        m_lists.clear();
        EndNavAgents();   // (their crowds walk on its meshes: first)
        m_navigation.End();
        m_physics.End();

        // What the game spawned goes; what it destroyed comes back (the last destroyed first, so a
        // parent is back before a child destroyed earlier; each group parents first).
        for (flecs::entity_t id : m_spawned)
            if (const flecs::entity line(m_world->World(), id); line.is_alive())
                m_document->RemoveInstance(line);
        m_spawned.clear();
        m_spawnedHandles.clear();
        for (auto group = m_destroyed.rbegin(); group != m_destroyed.rend(); ++group)
            for (const SceneDocument::Snapshot& snapshot : *group)
                m_document->RestoreInstance(snapshot);
        m_destroyed.clear();

        // Objects the game switched on or off (Object::SetActive): as they were.
        for (const auto& [id, was] : m_activeBefore)
            if (const flecs::entity e(m_world->World(), id); e.is_alive())
            {
                if (was)
                    e.remove<Inactive>();
                else
                    e.add<Inactive>();
            }
        if (!m_activeBefore.empty())
            m_world->MarkRenderDirty();
        m_activeBefore.clear();

        // Components the game took off: the marks gone, so the rebuild below gives each object what the
        // scene says (marked again where the scene itself removed one).
        for (const auto& [entity, component] : m_removedByGame)
            if (ecs_is_alive(m_world->World().c_ptr(), entity))
                ecs_remove_id(m_world->World().c_ptr(), entity, ecs_pair(m_projectIds.removed, component));
        m_removedByGame.clear();

        // The scene lines the game touched: back where they were, their parts and components as
        // the document has them.
        for (flecs::entity_t id : m_touched)
        {
            const flecs::entity line(m_world->World(), id);
            if (!line.is_alive())
                continue;
            if (const auto it = m_lineTransforms.find(id); it != m_lineTransforms.end())
            {
                const Transform& now = line.get<Transform>();
                const Transform& was = it->second;
                if (std::memcmp(&now, &was, sizeof(Transform)) != 0)
                    m_world->SetTransform(line, was, true);
            }
            m_document->ReapplyInstance(line);
        }
        m_touched.clear();
        m_lineTransforms.clear();
        m_editedAngles.clear();
        m_document = nullptr;
        m_world = nullptr;
    }

    void GameRuntime::ApplySpawnsAndDestroys()
    {
        // Destroyed first (a spawn and a destroy of the same object in one system: it never shows).
        for (uint64_t handle : std::exchange(m_pendingDestroys, {}))
        {
            if (handle & kPendingBit)
            {
                const auto pending = std::find_if(m_pendingSpawns.begin(), m_pendingSpawns.end(),
                    [&](const PendingSpawn& p) { return p.handle == handle; });
                if (pending != m_pendingSpawns.end())
                {
                    m_pendingSpawns.erase(pending);
                    continue;
                }
            }
            const flecs::entity entity = Entity(handle);
            if (!entity)
                continue;
            if (SceneDocument::IsPart(entity))
            {
                log::warning("Destroy: %s is part of %s and can't be removed on its own (switch it off, or destroy %s).",
                    SceneDocument::NameOf(entity).c_str(), SceneDocument::NameOf(SceneDocument::OwnerOf(entity)).c_str(),
                    SceneDocument::NameOf(SceneDocument::OwnerOf(entity)).c_str());
                continue;
            }
            if (m_spawned.erase(entity.id()))
            {
                m_document->RemoveInstance(entity);
                continue;
            }
            // A line of the scene: kept as it was at Play (where it stood: the game may have moved
            // it) with the lines below it, to put back on Stop.
            std::vector<flecs::entity> lines = { entity };
            for (const flecs::entity& below : m_document->Descendants(entity))
                lines.push_back(below);
            if (const Saved* saved = entity.try_get<Saved>(); saved && saved->present && !saved->rememberWhenLeft)
                m_destroyedForgotten.insert(m_document->AddressOf(entity));   // (back on the next visit)
            std::vector<SceneDocument::Snapshot> group;
            for (const flecs::entity& line : lines)
            {
                if (const auto was = m_lineTransforms.find(line.id()); was != m_lineTransforms.end())
                    m_world->SetTransform(line, was->second, true);
                m_spawned.erase(line.id());
                group.push_back(m_document->TakeSnapshot(line));
            }
            m_document->RemoveInstance(entity);
            m_destroyed.push_back(std::move(group));
        }

        for (const PendingSpawn& spawn : std::exchange(m_pendingSpawns, {}))
        {
            if (!m_document->Prefab(spawn.prefab))
                continue;
            float3 position, rotation, scale;
            DecomposeTransform(ToAffine(spawn.transform), float3(0.f), position, rotation, scale);
            std::string under;
            if (spawn.parent != 0)
            {
                // (Its parent may have been spawned just before it, in this same list.)
                const flecs::entity parent = Entity(spawn.parent);
                under = parent ? m_document->AddressOf(parent) : std::string();
                if (under.empty())
                {
                    log::warning("Spawn: the object to put %s under is gone; not made.", spawn.prefab.ToString().c_str());
                    continue;
                }
            }
            const flecs::entity line = m_document->AddInstance(spawn.prefab, spawn.transform.position, rotation, spawn.transform.scale, under);
            if (!line)
                continue;
            m_world->SetTransform(line, spawn.transform, true);   // (the exact rotation, not the degrees' round trip)
            m_spawned.insert(line.id());
            m_spawnedHandles[spawn.handle] = line.id();
        }
    }

    // ---- The library's calls ----

    void GameRuntime::ApiLog(void*, int level, const char* text)
    {
        if (!text)
            return;
        if (level >= 2)
            log::error("%s", text);
        else if (level == 1)
            log::warning("%s", text);
        else
            log::info("%s", text);
    }

    int GameRuntime::ApiAlive(void* engine, uint64_t object)
    {
        return static_cast<GameRuntime*>(engine)->Entity(object) ? 1 : 0;
    }

    const char* GameRuntime::ApiName(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        self->m_nameBuffer = entity ? SceneDocument::NameOf(entity) : std::string();
        return self->m_nameBuffer.c_str();
    }

    int GameRuntime::ApiGetTransform(void* engine, uint64_t object, void* transform)
    {
        const flecs::entity entity = static_cast<GameRuntime*>(engine)->Entity(object);
        if (!entity || !transform)
            return 0;
        std::memcpy(transform, &entity.get<Transform>(), sizeof(Transform));
        return 1;
    }

    void GameRuntime::ApiSetTransform(void* engine, uint64_t object, const void* transform)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !transform)
            return;
        Transform t;
        std::memcpy(&t, transform, sizeof(Transform));
        self->m_world->SetTransform(entity, t);
        self->Touch(entity);
    }

    void* GameRuntime::ApiComponent(void* engine, uint64_t object, const char* type, int write)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !type)
            return nullptr;
        // One of the engine's (ray::PointLight): this frame's copy (docs/plans/engine-components-in-code.md).
        if (std::strncmp(type, "engine:", 7) == 0)
        {
            const EngineComponentType* engineType = FindEngineComponentType(type + 7);
            EngineCopy* copy = engineType ? self->EngineCopyOf(entity, *engineType) : nullptr;
            return copy ? copy->data.data() : nullptr;
        }
        flecs::world_t* w = self->m_world->World().c_ptr();
        const flecs::entity_t id = self->CachedProjectId(type);
        if (!id || !ecs_has_id(w, entity.id(), id) || ecs_has_pair(w, entity.id(), self->m_projectIds.removed, id))
            return nullptr;
        if (!write)
            return const_cast<void*>(ecs_get_id(w, entity.id(), id));
        // About to change it: its own copy (the prefab's is shared by every instance).
        if (!ecs_owns_id(w, entity.id(), id))
        {
            const ecs_size_t size = ecs_get_type_info(w, id)->size;
            const void* base = ecs_get_id(w, entity.id(), id);
            const std::vector<uint8_t> bytes(static_cast<const uint8_t*>(base), static_cast<const uint8_t*>(base) + size);
            ecs_set_id(w, entity.id(), id, size_t(size), bytes.data());
        }
        self->Touch(entity);
        return ecs_get_mut_id(w, entity.id(), id);
    }

    int GameRuntime::ApiAddComponent(void* engine, uint64_t object, const char* type, const void* bytes, uint32_t size)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !type || !bytes)
            return 0;
        if (std::strncmp(type, "engine:", 7) == 0)
        {
            self->WarnOnce(std::string("add:") + type, std::string("Add<") + (type + 7)
                + ">: only the project's own components (RAY_COMPONENT) can be added while playing; give the prefab the engine's "
                  "one, switched off, and switch it on (SetActive) instead.");
            return 0;
        }
        const ProjectComponent* component = FindProjectComponent(type);
        const flecs::entity_t id = self->CachedProjectId(type);
        if (!component || !id || component->size != size)
            return 0;
        flecs::world_t* w = self->m_world->World().c_ptr();
        ecs_set_id(w, entity.id(), id, size, bytes);
        ecs_remove_id(w, entity.id(), ecs_pair(self->m_projectIds.removed, id));   // (taken off before: there again)
        self->Touch(entity);
        return 1;
    }

    int GameRuntime::ApiRemoveComponent(void* engine, uint64_t object, const char* type)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !type || std::strncmp(type, "engine:", 7) == 0)
            return 0;
        const flecs::entity_t id = self->CachedProjectId(type);
        flecs::world_t* w = self->m_world->World().c_ptr();
        const flecs::entity_t removed = self->m_projectIds.removed;
        if (!id || !ecs_has_id(w, entity.id(), id) || ecs_has_pair(w, entity.id(), removed, id))
            return 0;
        const bool own = ecs_owns_id(w, entity.id(), id);
        if (own)
            ecs_remove_id(w, entity.id(), id);
        // Its prefab gives it one too (shared, or under its own copy): marked as removed, as the Inspector's
        // Remove Component does, so the prefab's isn't read instead.
        const flecs::entity_t prefab = ecs_get_target(w, entity.id(), EcsIsA, 0);
        if (!own || (prefab && ecs_has_id(w, prefab, id)))
        {
            ecs_add_id(w, entity.id(), ecs_pair(removed, id));
            self->m_removedByGame.emplace_back(entity.id(), id);
        }
        self->Touch(entity);
        return 1;
    }

    flecs::entity_t GameRuntime::CachedProjectId(const char* name) const
    {
        flecs::world_t* w = m_world->World().c_ptr();
        if (m_projectIds.world != w || m_projectIds.generation != ProjectComponentsGeneration())
        {
            m_projectIds.ids.clear();
            m_projectIds.byPointer.clear();   // (a library loaded again can put its names elsewhere)
            m_projectIds.world = w;
            m_projectIds.generation = ProjectComponentsGeneration();
            m_projectIds.removed = ProjectRemovedTag(w);
        }
        // By the name's own pointer first (each component type's name is one string in the code's library:
        // no string made or hashed per Get), then by its text.
        if (const auto byPointer = m_projectIds.byPointer.find(name); byPointer != m_projectIds.byPointer.end())
            return byPointer->second;
        const auto found = m_projectIds.ids.find(name);
        if (found != m_projectIds.ids.end())
        {
            m_projectIds.byPointer.emplace(name, found->second);
            return found->second;
        }
        const flecs::entity_t id = ProjectComponentId(w, name);
        if (id)
        {
            m_projectIds.ids.emplace(name, id);
            m_projectIds.byPointer.emplace(name, id);
        }
        return id;
    }

    uint32_t GameRuntime::ApiSceneId(void* engine, uint64_t object, char* out, uint32_t max)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !out || max == 0 || self->m_spawned.count(SceneDocument::OwnerOf(entity).id()))
            return 0;   // (spawned while playing: not in the file)
        const std::string id = self->m_document->AddressOf(entity);
        if (id.empty() || id.size() + 1 > max)
            return 0;
        std::memcpy(out, id.data(), id.size());
        out[id.size()] = 0;
        return uint32_t(id.size());
    }

    uint64_t GameRuntime::ApiFindBySceneId(void* engine, const char* id)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_document || !id || !*id)
            return 0;
        const flecs::entity entity = self->m_document->Find(id);
        return entity && !self->m_spawned.count(SceneDocument::OwnerOf(entity).id()) ? entity.id() : 0;
    }

    uint64_t GameRuntime::ApiFind(void* engine, const char* name)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_document || !name)
            return 0;
        const std::string wanted = name;
        // Scene lines in the Hierarchy's order, each followed by its parts.
        for (const flecs::entity& line : self->m_document->InstancesInOrder())
        {
            if (SceneDocument::NameOf(line) == wanted)
                return line.id();
            std::vector<flecs::entity> stack = self->m_document->ChildParts(line);
            while (!stack.empty())
            {
                const flecs::entity part = stack.front();
                stack.erase(stack.begin());
                if (SceneDocument::NameOf(part) == wanted)
                    return part.id();
                const std::vector<flecs::entity> more = self->m_document->ChildParts(part);
                stack.insert(stack.end(), more.begin(), more.end());
            }
        }
        return 0;
    }

    uint64_t GameRuntime::ApiParent(void* engine, uint64_t object)
    {
        const flecs::entity entity = static_cast<GameRuntime*>(engine)->Entity(object);
        if (!entity)
            return 0;
        const flecs::entity parent = SceneWorld::ParentOf(entity);
        return parent ? parent.id() : 0;
    }

    uint64_t GameRuntime::ApiSpawn(void* engine, const uint64_t* prefabGuid, const void* transform)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_document || !prefabGuid)
            return 0;
        PendingSpawn spawn;
        spawn.prefab.high = prefabGuid[0];
        spawn.prefab.low = prefabGuid[1];
        if (!self->m_document->Prefab(spawn.prefab))
        {
            log::warning("Spawn: the prefab %s isn't in the project.", spawn.prefab.ToString().c_str());
            return 0;
        }
        if (transform)
            std::memcpy(&spawn.transform, transform, sizeof(Transform));
        spawn.handle = kPendingBit | ++self->m_spawnCount;
        self->m_pendingSpawns.push_back(spawn);
        return spawn.handle;
    }

    uint64_t GameRuntime::ApiSpawnUnder(void* engine, const uint64_t* prefabGuid, const void* transform, uint64_t parent)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (parent == 0)
            return 0;
        const uint64_t handle = ApiSpawn(engine, prefabGuid, transform);
        if (handle != 0)
            self->m_pendingSpawns.back().parent = parent;
        return handle;
    }

    void GameRuntime::UpdateLists(const UiDrawList& drawn)
    {
        if (!m_document || !m_world)
            return;
        flecs::world& world = m_world->World();
        const float scale = drawn.pixelsPerPoint > 0.f ? drawn.pixelsPerPoint : 1.f;
        // (Fresh for one frame: what was fresh last frame no longer is.)
        for (auto& [listId, list] : m_lists)
            for (auto& [rowId, index] : list.rows)
                if (const flecs::entity row(world, rowId); row.is_alive() && row.has<ListRow>() && row.get<ListRow>().fresh)
                    row.set<ListRow>({ index, false, true });
        std::vector<flecs::entity_t> seen;
        for (const UiScrollArea& area : drawn.scrolls)
        {
            const flecs::entity entity(world, area.entity);
            if (!entity.is_alive() || !entity.has<UiList>())
                continue;
            const UiList list = entity.get<UiList>();
            const std::optional<Guid> prefab = Guid::Parse(list.rowPrefab);
            if (!list.present || !prefab || !m_document->Prefab(*prefab) || !(list.rowHeight > 0.f))
                continue;
            seen.push_back(area.entity);
            const UiRect* rect = entity.try_get<UiRect>();
            const float padX = rect ? std::max(rect->paddingX, 0.f) : 0.f, padY = rect ? std::max(rect->paddingY, 0.f) : 0.f;
            const float pitch = list.rowHeight + std::max(list.gap, 0.f);
            const UiListWindow window = UiListRowsInView(list.count, pitch, area.view.height / scale, area.shownY / scale - padY);

            // The rows it has: the ones still in view keep their item; the rest are free for the items
            // that came into view, and what's left over goes.
            ListRows& rows = m_lists[area.entity];
            std::vector<flecs::entity_t> spare;
            std::vector<char> shown(size_t(window.end - window.first), 0);
            std::vector<std::pair<flecs::entity_t, int>> kept;
            for (const auto& [rowId, index] : rows.rows)
            {
                if (!flecs::entity(world, rowId).is_alive())
                    continue;
                if (index >= window.first && index < window.end && !shown[size_t(index - window.first)])
                {
                    shown[size_t(index - window.first)] = 1;
                    kept.push_back({ rowId, index });
                }
                else
                    spare.push_back(rowId);
            }
            const std::string under = m_document->AddressOf(entity);
            for (int index = window.first; index < window.end; ++index)
            {
                if (shown[size_t(index - window.first)])
                    continue;
                flecs::entity row;
                if (!spare.empty())
                {
                    row = flecs::entity(world, spare.back());
                    spare.pop_back();
                }
                else
                {
                    row = m_document->AddInstance(*prefab, float3(0.f), float3(0.f), float3(1.f), under);
                    if (!row)
                        break;
                    m_spawned.insert(row.id());
                }
                // Where it goes: out of its parent's stack, across the list, at its item's place.
                UiRect place = row.has<UiRect>() ? row.get<UiRect>() : UiRect();
                place.ignoreStack = true;
                place.pinX = uint8_t(UiPin::Stretch), place.x = padX, place.right = padX;
                place.pinY = uint8_t(UiPin::Start), place.y = padY + float(double(index) * pitch);
                place.heightSize = uint8_t(UiSize::Fixed), place.height = list.rowHeight;
                row.set<UiRect>(place);
                row.set<ListRow>({ index, true, true });
                kept.push_back({ row.id(), index });
            }
            for (flecs::entity_t rowId : spare)
            {
                m_spawned.erase(rowId);
                m_document->RemoveInstance(flecs::entity(world, rowId));
            }
            rows.rows = std::move(kept);
        }
        // A List that is gone or hidden: its rows too.
        for (auto it = m_lists.begin(); it != m_lists.end();)
        {
            if (std::find(seen.begin(), seen.end(), it->first) != seen.end())
            {
                ++it;
                continue;
            }
            for (const auto& [rowId, index] : it->second.rows)
                if (const flecs::entity row(world, rowId); row.is_alive())
                {
                    m_spawned.erase(rowId);
                    m_document->RemoveInstance(row);
                }
            it = m_lists.erase(it);
        }
    }

    uint32_t GameRuntime::PlaySoundOn(GameRuntime* self, const uint64_t* soundGuid, int bus, float volume, const float* point,
        float nearDistance, float farDistance, const char* caller)
    {
        if (!soundGuid || !self->m_soundHooks.play || !std::isfinite(volume + nearDistance + farDistance)
            || (point && !std::isfinite(point[0] + point[1] + point[2])))
            return 0;
        Guid guid;
        guid.high = soundGuid[0];
        guid.low = soundGuid[1];
        std::string error;
        const uint32_t sound = self->m_soundHooks.play(guid, bus, std::max(volume, 0.f), point, std::max(nearDistance, 0.f),
            std::max(farDistance, 0.f), error);
        if (!sound)
        {
            if (self->m_soundWarned.insert(guid.ToString()).second)
                log::warning("%s: %s.", caller, error.c_str());
            return 0;
        }
        // (Forget the ones that ended, so the list stays short.)
        auto& sounds = self->m_gameSounds;
        if (sounds.size() > 256 && self->m_soundHooks.playing)
            sounds.erase(std::remove_if(sounds.begin(), sounds.end(), [&](uint32_t s) { return !self->m_soundHooks.playing(s); }), sounds.end());
        sounds.push_back(sound);
        return sound;
    }

    int GameRuntime::BusOf(const char* name, const char* caller)
    {
        const std::string text = name ? name : "";
        const int bus = m_soundHooks.busOf ? m_soundHooks.busOf(text) : SoundBusOf(text);
        if (bus < 0 && m_soundWarned.insert("bus:" + text).second)
            log::warning("%s: there's no bus \"%s\" (the engine's: Master, Music, Ambience, Effects, Voice, UI; the project's own are in "
                         "Build Settings > Audio).", caller, text.c_str());
        return bus;
    }

    uint32_t GameRuntime::ApiPlaySound(void* engine, const uint64_t* soundGuid, float volume)
    {
        return PlaySoundOn(static_cast<GameRuntime*>(engine), soundGuid, kBusEffects, volume, nullptr, 0.f, 0.f, "ray::Sound::Play");
    }

    uint32_t GameRuntime::ApiPlaySoundOn(void* engine, const uint64_t* soundGuid, const char* bus, float volume, const float* point,
        float nearDistance, float farDistance)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const char* caller = point ? "ray::Sound::PlayAt" : "ray::Sound::Play";
        int index = self->BusOf(bus, caller);
        if (index < 0)
            index = kBusEffects;
        return PlaySoundOn(self, soundGuid, index, volume, point, nearDistance, farDistance, caller);
    }

    void GameRuntime::ApiBusCall(void* engine, const char* bus, int what, float a, float b)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        static const char* const kCallers[] = { "ray::Sound::SetBusVolume", "ray::Sound::FadeBus", "ray::Sound::Muffle", "ray::Sound::Pause" };
        if (what < 0 || what > 3 || !std::isfinite(a + b) || !self->m_soundHooks.bus)
            return;
        const int index = self->BusOf(bus, kCallers[what]);
        if (index >= 0)
            self->m_soundHooks.bus(index, what, a, b);
    }

    float GameRuntime::ApiBusValue(void* engine, const char* bus, int what)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const std::string text = bus ? bus : "";
        const int index = self->m_soundHooks.busOf ? self->m_soundHooks.busOf(text) : SoundBusOf(text);
        if (what < 0 || what > 3 || index < 0 || !self->m_soundHooks.busValue)
            return what == 1 || what == 0 ? 1.f : 0.f;
        return self->m_soundHooks.busValue(index, what);
    }

    uint32_t GameRuntime::ApiPlayMusic(void* engine, const uint64_t* soundGuid, float fade)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_soundHooks.music || !std::isfinite(fade))
            return 0;
        Guid guid;
        if (soundGuid)
        {
            guid.high = soundGuid[0];
            guid.low = soundGuid[1];
        }
        std::string error;
        const uint32_t sound = self->m_soundHooks.music(guid, fade, error);
        if (!sound && !guid.IsNull() && self->m_soundWarned.insert(guid.ToString()).second)
            log::warning("ray::Sound::PlayMusic: %s.", error.c_str());
        return sound;
    }

    void GameRuntime::ApiStopSound(void* engine, uint32_t sound)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        // (Only the game's own: never the editor's preview.)
        if (sound && self->m_soundHooks.stop && std::find(self->m_gameSounds.begin(), self->m_gameSounds.end(), sound) != self->m_gameSounds.end())
            self->m_soundHooks.stop(sound);
    }

    int GameRuntime::ApiSoundPlaying(void* engine, uint32_t sound)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        return sound && self->m_soundHooks.playing && self->m_soundHooks.playing(sound) ? 1 : 0;
    }

    uint32_t GameRuntime::ApiPlaySoundAt(void* engine, const uint64_t* soundGuid, const float* point, float volume, float nearDistance, float farDistance)
    {
        return point ? PlaySoundOn(static_cast<GameRuntime*>(engine), soundGuid, kBusEffects, volume, point, nearDistance, farDistance,
                           "ray::Sound::PlayAt")
                     : 0;
    }

    void GameRuntime::ApiSoundSourceCall(void* engine, uint64_t object, int what, float a, float b)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !entity.has<SoundSource>() || !self->m_soundHooks.source || !std::isfinite(a + b) || what < 0 || what > 2)
            return;
        self->m_soundHooks.source(entity, what, a, b);
    }

    int GameRuntime::ApiSoundSourcePlaying(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        return entity && self->m_soundHooks.sourcePlaying && self->m_soundHooks.sourcePlaying(entity) ? 1 : 0;
    }

    uint64_t GameRuntime::ApiPlaceDecal(void* engine, const uint64_t* prefabGuid, const float* point, const float* normal,
        float turnDegrees, float scale, float seconds, float fadeSeconds)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!point || !normal || !std::isfinite(point[0] + point[1] + point[2] + normal[0] + normal[1] + normal[2]))
            return 0;
        // Facing into the surface, turned about that (a random turn: a small generator of its own).
        float turn = turnDegrees;
        if (!(turn >= 0.f))
        {
            self->m_turnSeed = self->m_turnSeed * 1664525u + 1013904223u;
            turn = float(self->m_turnSeed >> 8) * (360.f / 16777216.f);
        }
        Transform transform;
        transform.position = float3(point[0], point[1], point[2]);
        transform.rotation = RotationFromEulerDegrees(
            EulerDegreesFromRotation(DecalAxesOn(float3(normal[0], normal[1], normal[2]), turn), float3(0.f)));
        transform.scale = float3(std::isfinite(scale) && scale > 0.f ? scale : 1.f);
        const uint64_t handle = ApiSpawn(engine, prefabGuid, &transform);
        if (handle == 0)
            return 0;
        for (uint64_t oldest : self->m_placedDecals.Add(handle, seconds, fadeSeconds))
            self->m_pendingDestroys.push_back(oldest);
        return handle;
    }

    void GameRuntime::ApiSetMostDecals(void* engine, int most)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        for (uint64_t oldest : self->m_placedDecals.SetMost(most))
            self->m_pendingDestroys.push_back(oldest);
    }

    void GameRuntime::TickPlacedDecals()
    {
        if (m_placedDecals.Count() == 0)
            return;
        std::vector<PlacedDecals::Fade> fades;
        std::vector<uint64_t> ended;
        // (One placed outside a system is made after the next system: still to come, not gone.)
        const auto alive = [&](uint64_t object) {
            return bool(Entity(object)) || std::any_of(m_pendingSpawns.begin(), m_pendingSpawns.end(),
                [&](const PendingSpawn& pending) { return pending.handle == object; });
        };
        m_placedDecals.Tick(m_frame.delta, alive, fades, ended);
        for (const PlacedDecals::Fade& fade : fades)
        {
            // Every Decal of the instance: on the object, or on the parts under it.
            const flecs::entity object = Entity(fade.object);
            if (!object)
                continue;
            std::vector<flecs::entity> lines = { object };
            for (const flecs::entity& below : m_document->Descendants(object))
                lines.push_back(below);
            for (const flecs::entity& line : lines)
                if (line.has<Decal>())
                    line.set<DecalFade>({ fade.share });
        }
        for (uint64_t object : ended)
            m_pendingDestroys.push_back(object);
        if (!ended.empty())
            ApplySpawnsAndDestroys();
    }

    void GameRuntime::ApiDestroy(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (self->m_document && object)
            self->m_pendingDestroys.push_back(object);
    }

    uint32_t GameRuntime::ApiFindAll(void* engine, const char* type, uint64_t* out, uint32_t max)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_world || !type)
            return 0;
        flecs::world_t* w = self->m_world->World().c_ptr();
        const flecs::entity_t id = ProjectComponentId(w, type);
        if (!id)
            return 0;
        ecs_query_desc_t desc = {};
        desc.terms[0].id = id;
        desc.terms[0].inout = EcsInOutNone;
        desc.terms[1].id = ecs_pair(ProjectRemovedTag(w), id);
        desc.terms[1].oper = EcsNot;
        desc.terms[1].src.id = EcsSelf;
        desc.terms[2].id = self->m_world->World().component<Stage>().id();
        desc.terms[2].oper = EcsNot;
        ecs_query_t* query = ecs_query_init(w, &desc);
        uint32_t count = 0;
        ecs_iter_t it = ecs_query_iter(w, query);
        while (ecs_query_next(&it))
            for (int32_t i = 0; i < it.count; ++i)
            {
                if (out && count < max)
                    out[count] = it.entities[i];
                ++count;
            }
        ecs_query_fini(query);
        return count;
    }

    uint32_t GameRuntime::ApiChildren(void* engine, uint64_t object, uint64_t* out, uint32_t max)
    {
        const flecs::entity entity = static_cast<GameRuntime*>(engine)->Entity(object);
        if (!entity)
            return 0;
        uint32_t count = 0;
        SceneWorld::ForEachChild(entity, [&](flecs::entity child) {
            if (out && count < max)
                out[count] = child.id();
            ++count;
        });
        return count;
    }

    int GameRuntime::ApiWorldPosition(void* engine, uint64_t object, float* xyz)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !xyz)
            return 0;
        // Where it is now, through its parents (moves made this frame, by code or the physics step,
        // included: a camera following the player in AfterGameplay mustn't trail a frame behind it).
        const affine3 world = self->m_document->WorldOf(entity);
        xyz[0] = world.m_translation.x;
        xyz[1] = world.m_translation.y;
        xyz[2] = world.m_translation.z;
        return 1;
    }

    bool GameRuntime::GameViewNow(GameView& view)
    {
        if (!m_world || !m_document)
            return false;
        // Which camera: found once a frame (its query is the cost); where it is: now, moves this frame included.
        if (m_viewCameraFrame != m_frame.frame)
        {
            GameView found;   // (its place is taken below, as it is now)
            m_viewCamera = FindGameView(*m_world, found) ? found.camera : 0;
            m_viewCameraFrame = m_frame.frame;
        }
        const flecs::entity camera = m_viewCamera ? Entity(m_viewCamera) : flecs::entity();
        const GameCamera* settings = camera ? camera.try_get<GameCamera>() : nullptr;
        if (!settings)
            return false;
        view = ViewFrom(m_document->WorldOf(camera), settings->fieldOfView);
        view.camera = camera.id();
        if (m_pictureHeightShown > 0.f && m_pictureHeightShown < 1.f)   // (cropped by bars, as PictureOnScreen does)
            view.fieldOfView = 2.f * degrees(std::atan(std::tan(radians(view.fieldOfView) * 0.5f) * m_pictureHeightShown));
        return true;
    }

    int GameRuntime::ApiScreenRay(void* engine, const float* pixel, float* from, float* direction)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        GameView view;
        float3 origin, way;
        if (!pixel || !from || !direction || !self->GameViewNow(view)
            || !ScreenRayOf(view, float2(self->m_pictureWidth, self->m_pictureHeight), float2(pixel[0], pixel[1]), origin, way))
            return 0;
        from[0] = origin.x, from[1] = origin.y, from[2] = origin.z;
        direction[0] = way.x, direction[1] = way.y, direction[2] = way.z;
        return 1;
    }

    // ---- Navigation (N2): paths from code ----
    const NavMesh* GameRuntime::NavMeshOf(const char* type) const
    {
        if (!m_navigation.Running())
            return nullptr;
        const int index = type && *type ? m_navigation.TypeIndex(type) : 0;
        return index < 0 ? nullptr : m_navigation.Mesh(size_t(index));
    }

    int GameRuntime::ApiNavState(void* engine, const char* type)
    {
        const GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->NavMeshOf(type))
            return -1;
        return self->m_navigation.Ready() ? 1 : 0;
    }

    uint32_t GameRuntime::ApiNavFindPath(void* engine, const char* type, const float* from, const float* to, float* points, uint32_t max, int* complete)
    {
        const GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (complete)
            *complete = 0;
        const NavMesh* mesh = self->NavMeshOf(type);
        if (!mesh || !from || !to)
            return 0;
        std::vector<float3> corners;
        bool whole = false;
        if (!mesh->FindPath(float3(from[0], from[1], from[2]), float3(to[0], to[1], to[2]), corners, &whole))
            return 0;
        if (complete)
            *complete = whole ? 1 : 0;
        for (uint32_t i = 0; points && i < max && i < corners.size(); ++i)
            std::memcpy(points + size_t(i) * 3, &corners[i].x, sizeof(float) * 3);
        return uint32_t(corners.size());
    }

    int GameRuntime::ApiNavNearest(void* engine, const char* type, const float* at, float reach, float* out)
    {
        const GameRuntime* self = static_cast<GameRuntime*>(engine);
        const NavMesh* mesh = self->NavMeshOf(type);
        float3 found;
        if (!mesh || !at || !out || !mesh->NearestPoint(float3(at[0], at[1], at[2]), std::max(reach, 0.01f), std::max(reach, 0.01f), found))
            return 0;
        std::memcpy(out, &found.x, sizeof(float) * 3);
        return 1;
    }

    int GameRuntime::ApiNavRandomPoint(void* engine, const char* type, const float* center, float radius, uint64_t seed, float* out)
    {
        const GameRuntime* self = static_cast<GameRuntime*>(engine);
        const NavMesh* mesh = self->NavMeshOf(type);
        if (!mesh || !center || !out)
            return 0;
        // (The game's own random numbers choose: one of them seeds as many as the pick needs. xorshift64*.)
        uint64_t state = seed | 1u;
        const auto random = [&state] {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            return float((state * 2685821657736338717ull) >> 40) * (1.f / 16777216.f);
        };
        float3 found;
        if (!mesh->RandomPointNear(float3(center[0], center[1], center[2]), std::max(radius, 0.f), random, found))
            return 0;
        std::memcpy(out, &found.x, sizeof(float) * 3);
        return 1;
    }

    // ---- Navigation (N3): Nav Agents ----
    void GameRuntime::TickNavAgents()
    {
        if (!m_navigation.Running() || !m_world || !m_document)
            return;
        // A crowd for each agent type, on its mesh.
        if (m_navCrowds.size() != m_navigation.Types().size())
        {
            m_navCrowds.clear();    // (not what was asked of agents before their first frame: m_navAsked)
            m_navWalkers.clear();
            for (size_t i = 0; i < m_navigation.Types().size(); ++i)
            {
                auto crowd = std::make_unique<NavCrowd>();
                if (!crowd->Begin(*m_navigation.Mesh(i)))
                    log::warning("Navigation: the agents of type %s couldn't be set up; they won't walk.", m_navigation.Types()[i].name.c_str());
                m_navCrowds.push_back(std::move(crowd));
            }
        }
        // Each Nav Agent in the scene has a walker in its type's crowd, told where its object stands.
        for (auto& [id, walker] : m_navWalkers)
            walker.seen = false;
        struct Walking
        {
            flecs::entity entity;
            NavAgent settings;
            Transform placed;
        };
        std::vector<Walking> walking;
        m_world->World().each([&](flecs::entity entity, const NavAgent& agent) {
            if (!agent.present || !m_world->InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            Walking w{ entity, agent, {} };
            decomposeAffine(m_document->WorldOf(entity), &w.placed.position, &w.placed.rotation, &w.placed.scale);
            walking.push_back(w);
        });
        for (const Walking& w : walking)
        {
            int type = w.settings.agentType.empty() ? 0 : m_navigation.TypeIndex(w.settings.agentType);
            if (type < 0)
                type = 0;   // (no such type: the first, rather than standing still)
            NavCrowd& crowd = *m_navCrowds[size_t(type)];
            if (!crowd.Running())
                continue;
            NavCrowdSettings settings;
            settings.speed = w.settings.speed;
            settings.acceleration = w.settings.acceleration;
            settings.stoppingDistance = w.settings.stoppingDistance;
            settings.avoidOthers = w.settings.avoidOthers;
            NavWalker& walker = m_navWalkers[w.entity.id()];
            if (walker.agent >= 0 && walker.type != type)
            {
                m_navCrowds[size_t(walker.type)]->Remove(walker.agent);   // (its type changed: into the other crowd)
                walker.agent = -1;
            }
            if (walker.agent < 0)
            {
                walker.type = type;
                walker.agent = crowd.Add(w.placed.position, settings);
                if (walker.agent < 0)
                    continue;   // (the crowd is full: 256 of a type)
            }
            walker.seen = true;
            crowd.SetSettings(walker.agent, settings);
            crowd.Sync(walker.agent, w.placed.position);
            if (const auto asked = m_navAsked.find(w.entity.id()); asked != m_navAsked.end())
            {
                crowd.SetDestination(walker.agent, asked->second);   // (given before it had a walker)
                m_navAsked.erase(asked);
            }
        }
        for (auto it = m_navWalkers.begin(); it != m_navWalkers.end();)
        {
            if (!it->second.seen)
            {
                if (it->second.agent >= 0 && size_t(it->second.type) < m_navCrowds.size())
                    m_navCrowds[size_t(it->second.type)]->Remove(it->second.agent);
                it = m_navWalkers.erase(it);
            }
            else
                ++it;
        }
        m_navAsked.clear();   // (asked of something with no Nav Agent that walks)
        if (m_frame.delta <= 0.f)
            return;   // (paused)
        // What's in their way that isn't ground: Rigidbodies and Characters near each type's agents
        // (other types' agents among them), as boxes they steer round (N4).
        for (size_t type = 0; type < m_navCrowds.size(); ++type)
        {
            NavCrowd& crowd = *m_navCrowds[type];
            float3 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
            for (const Walking& w : walking)
                if (const auto found = m_navWalkers.find(w.entity.id()); found != m_navWalkers.end() && found->second.seen && size_t(found->second.type) == type)
                {
                    low = min(low, w.placed.position);
                    high = max(high, w.placed.position);
                }
            std::vector<NavObstacle> obstacles;
            if (crowd.Running() && low.x <= high.x)
            {
                constexpr float kNear = 8.f;   // metres round the agents: further, nothing they'd steer for yet
                std::vector<PhysicsWorld::MovingBody> bodies;
                m_physics.MovingBodies(low - float3(kNear, 3.f, kNear), high + float3(kNear, 3.f, kNear), bodies);
                const float3 middle = (low + high) * 0.5f;
                std::sort(bodies.begin(), bodies.end(), [&](const PhysicsWorld::MovingBody& a, const PhysicsWorld::MovingBody& b) {
                    const float3 da = (a.min + a.max) * 0.5f - middle, db = (b.min + b.max) * 0.5f - middle;
                    return dot(da, da) < dot(db, db);   // (the nearest first: the crowd takes so many)
                });
                for (const PhysicsWorld::MovingBody& body : bodies)
                {
                    if (const auto own = m_navWalkers.find(body.object); own != m_navWalkers.end() && size_t(own->second.type) == type)
                        continue;   // (one of these agents itself)
                    obstacles.push_back({ body.min, body.max });
                }
            }
            crowd.SetObstacles(obstacles);
        }
        for (auto& crowd : m_navCrowds)
            crowd->Update(m_frame.delta);
        // Each moved by its velocity: its Character's Move (which keeps it on the ground, off walls
        // and falling), or, without one, the object put where its walker stands on the mesh.
        for (const Walking& w : walking)
        {
            const auto found = m_navWalkers.find(w.entity.id());
            if (found == m_navWalkers.end() || !found->second.seen || !w.settings.driveCharacter)
                continue;
            NavWalker& walker = found->second;
            const NavCrowd& crowd = *m_navCrowds[size_t(walker.type)];
            const float3 velocity = crowd.State(walker.agent).velocity;
            Transform placed = w.placed;
            bool changed = false;
            if (m_physics.HasCharacter(w.entity.id()))
            {
                float3 moved;
                bool grounded = false;
                m_physics.CharacterState(w.entity.id(), moved, grounded);
                walker.fallSpeed = grounded ? 0.f : walker.fallSpeed - 9.81f * m_frame.delta;
                m_physics.MoveCharacter(w.entity.id(), float3(velocity.x, walker.fallSpeed, velocity.z));
            }
            else
            {
                placed.position = crowd.Position(walker.agent);
                changed = true;
            }
            // Turning to face the way it walks (its front is its +Z), fast at first and easing in.
            const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
            if (w.settings.turnSharpness > 0.f && speed > 0.1f)
            {
                const float3 front = applyQuat(placed.rotation, float3(0.f, 0.f, 1.f));
                const float facing = std::atan2(front.x, front.z);
                const float left = std::remainder(std::atan2(velocity.x, velocity.z) - facing, 6.2831853f);
                placed.rotation = rotationQuat(float3(0.f, 1.f, 0.f), facing + left * (1.f - std::exp(-w.settings.turnSharpness * m_frame.delta)));
                changed = true;
            }
            if (changed)
                SetWorldTransformOf(w.entity, placed);
        }
    }

    void GameRuntime::EndNavAgents()
    {
        m_navCrowds.clear();
        m_navWalkers.clear();
        m_navAsked.clear();
    }

    void GameRuntime::NavAgentPaths(std::vector<std::vector<float3>>& out) const
    {
        out.clear();
        for (const auto& [id, walker] : m_navWalkers)
        {
            std::vector<float3> corners;
            if (walker.agent >= 0 && size_t(walker.type) < m_navCrowds.size())
                m_navCrowds[size_t(walker.type)]->Path(walker.agent, corners);
            if (corners.size() >= 2)
                out.push_back(std::move(corners));
        }
    }

    int GameRuntime::ApiNavAgentSetDestination(void* engine, uint64_t object, const float* to)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !to || !self->m_navigation.Running() || !entity.has<NavAgent>())
            return 0;
        const float3 goal(to[0], to[1], to[2]);
        const auto found = self->m_navWalkers.find(entity.id());
        if (found == self->m_navWalkers.end() || found->second.agent < 0)
        {
            self->m_navAsked[entity.id()] = goal;   // (its walker is made before this frame's physics step)
            return 1;
        }
        return self->m_navCrowds[size_t(found->second.type)]->SetDestination(found->second.agent, goal) ? 1 : 0;
    }

    void GameRuntime::ApiNavAgentStop(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity)
            return;
        self->m_navAsked.erase(entity.id());
        if (const auto found = self->m_navWalkers.find(entity.id()); found != self->m_navWalkers.end() && found->second.agent >= 0)
            self->m_navCrowds[size_t(found->second.type)]->Stop(found->second.agent);
    }

    int GameRuntime::ApiNavAgentState(void* engine, uint64_t object, float* velocity, float* remaining, uint32_t* flags)
    {
        const GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (velocity)
            velocity[0] = velocity[1] = velocity[2] = 0.f;
        if (remaining)
            *remaining = 0.f;
        if (flags)
            *flags = 0u;
        if (!entity)
            return 0;
        const auto found = self->m_navWalkers.find(entity.id());
        if (found == self->m_navWalkers.end() || found->second.agent < 0)
        {
            // (Told where to go this frame, its walker not yet made: it has a destination.)
            if (flags && self->m_navAsked.count(entity.id()))
                *flags = 1u;
            return entity.has<NavAgent>() && self->m_navigation.Running() ? 1 : 0;
        }
        const NavCrowdState state = self->m_navCrowds[size_t(found->second.type)]->State(found->second.agent);
        if (velocity)
            std::memcpy(velocity, &state.velocity.x, sizeof(float) * 3);
        if (remaining)
            *remaining = state.remaining;
        if (flags)
            *flags = (state.hasDestination ? 1u : 0u) | (state.arrived ? 2u : 0u) | (state.moving ? 4u : 0u) | (state.blocked ? 8u : 0u);
        return 1;
    }

    int GameRuntime::ApiWorldToScreen(void* engine, const float* point, float* pixel)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        GameView view;
        float2 at;
        if (!point || !pixel || !self->GameViewNow(view)
            || !PixelOf(view, float2(self->m_pictureWidth, self->m_pictureHeight), float3(point[0], point[1], point[2]), at))
            return 0;
        pixel[0] = at.x, pixel[1] = at.y;
        return 1;
    }

    void GameRuntime::ApiDebugLine(void* engine, const float* from, const float* to, const float* colour, float seconds)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_debugDrawing || !from || !to)
            return;
        if (self->m_debugLines.size() >= kMostDebugLines)
        {
            if (!std::exchange(self->m_debugWarned, true))
                log::warning("Debug drawing: more than %zu lines at once; the rest aren't drawn (long-lasting lines added every frame?).",
                    kMostDebugLines);
            return;
        }
        DebugLine line;
        line.from = float3(from[0], from[1], from[2]);
        line.to = float3(to[0], to[1], to[2]);
        line.colour = colour ? float3(colour[0], colour[1], colour[2]) : float3(1.f);
        line.until = self->m_debugClock + std::max(0.f, seconds);
        self->m_debugLines.push_back(line);
    }

    void GameRuntime::ApiDebugText(void* engine, const float* at, const char* text, const float* colour, float seconds)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_debugDrawing || !at || !text || !*text)
            return;
        if (self->m_debugTexts.size() >= kMostDebugLines)
        {
            if (!std::exchange(self->m_debugWarned, true))
                log::warning("Debug drawing: more than %zu texts at once; the rest aren't drawn.", kMostDebugLines);
            return;
        }
        DebugText t;
        t.at = float3(at[0], at[1], at[2]);
        t.colour = colour ? float3(colour[0], colour[1], colour[2]) : float3(1.f);
        t.text = text;
        t.until = self->m_debugClock + std::max(0.f, seconds);
        self->m_debugTexts.push_back(std::move(t));
    }

    int GameRuntime::ApiGetWorldTransform(void* engine, uint64_t object, void* out)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !out)
            return 0;
        Transform t;
        decomposeAffine(self->m_document->WorldOf(entity), &t.position, &t.rotation, &t.scale);
        std::memcpy(out, &t, sizeof(Transform));
        return 1;
    }

    void GameRuntime::ApiSetWorldTransform(void* engine, uint64_t object, const void* in)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !in)
            return;
        Transform wanted;
        std::memcpy(&wanted, in, sizeof(Transform));
        self->SetWorldTransformOf(entity, wanted);
    }

    void GameRuntime::SetWorldTransformOf(flecs::entity entity, const Transform& wanted)
    {
        // Its own Transform is relative to what it hangs under (its prefab instance's root for a part):
        // the wanted world placement taken out of the parent's, as it is now.
        const flecs::entity parent = SceneWorld::ParentOf(entity);
        affine3 local = ToAffine(wanted);
        if (parent)
            local = local * inverse(m_document->WorldOf(parent));
        Transform t;
        decomposeAffine(local, &t.position, &t.rotation, &t.scale);
        t.rotation = normalize(t.rotation);
        m_world->SetTransform(entity, t);
        Touch(entity);
    }

    int GameRuntime::ApiRaycast(void* engine, const float* from, const float* direction, float maxDistance, detail::RayHitData* out)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_world || !from || !direction || !out)
            return 0;
        PhysicsWorld::RayHit hit;
        if (!self->m_physics.Raycast(float3(from[0], from[1], from[2]), float3(direction[0], direction[1], direction[2]), maxDistance, hit))
            return 0;
        out->object = hit.object;
        for (int i = 0; i < 3; ++i)
        {
            out->point[i] = hit.point[i];
            out->normal[i] = hit.normal[i];
        }
        out->distance = hit.distance;
        return 1;
    }

    PhysicsWorld::QueryFilter GameRuntime::QueryFilterFrom(const detail::QueryFilterData* data)
    {
        PhysicsWorld::QueryFilter filter;
        if (!data)
            return filter;
        filter.triggers = data->triggers != 0;
        flecs::world_t* w = m_world->World().c_ptr();
        const flecs::entity ignore = data->ignore ? Entity(data->ignore) : flecs::entity();
        // A component asked by name: the project's own (one of the engine's can't be: the Console says so once).
        auto componentId = [&](const char* name) -> flecs::entity_t {
            if (!name)
                return 0;
            if (std::strncmp(name, "engine:", 7) == 0)
            {
                WarnOnce(std::string("query:") + name, std::string("A physics query's OnlyWith or SkipWith takes the project's own "
                    "components (RAY_COMPONENT), not the engine's (") + (name + 7) + "): it was left out.");
                return 0;
            }
            return CachedProjectId(name);
        };
        const flecs::entity_t only = componentId(data->onlyWith), skip = componentId(data->skipWith);
        const flecs::entity_t removed = m_projectIds.removed;
        const bool asked = (data->onlyWith && only) || (data->skipWith && skip);
        if (!ignore && !asked)
            return filter;
        // (By the object the Collider is on, and what it hangs under: a part's Collider counts as its object's.)
        // (Kept by the filter after this returns: everything by value.)
        SceneWorld* world = m_world;
        auto withComponent = [world, w, removed](flecs::entity_t entity, flecs::entity_t component) {
            for (flecs::entity e(world->World(), entity); e; e = SceneWorld::ParentOf(e))
                if (ecs_has_id(w, e.id(), component) && !ecs_has_pair(w, e.id(), removed, component))
                    return true;
            return false;
        };
        const flecs::entity_t ignoreId = ignore ? ignore.id() : 0;
        filter.keep = [world, ignoreId, only, skip, withComponent](flecs::entity_t entity) {
            if (ignoreId)
                for (flecs::entity e(world->World(), entity); e; e = SceneWorld::ParentOf(e))
                    if (e.id() == ignoreId)
                        return false;
            if (only && !withComponent(entity, only))
                return false;
            return !(skip && withComponent(entity, skip));
        };
        return filter;
    }

    namespace
    {
        void WriteHit(const PhysicsWorld::RayHit& hit, detail::RayHitData* out)
        {
            out->object = hit.object;
            for (int i = 0; i < 3; ++i)
            {
                out->point[i] = hit.point[i];
                out->normal[i] = hit.normal[i];
            }
            out->distance = hit.distance;
        }
    }

    int GameRuntime::ApiRaycastFiltered(void* engine, const float* from, const float* direction, float maxDistance,
        const detail::QueryFilterData* filter, detail::RayHitData* out)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_world || !from || !direction || !out)
            return 0;
        PhysicsWorld::RayHit hit;
        if (!self->m_physics.Raycast(float3(from[0], from[1], from[2]), float3(direction[0], direction[1], direction[2]), maxDistance, hit,
                self->QueryFilterFrom(filter)))
            return 0;
        WriteHit(hit, out);
        return 1;
    }

    int GameRuntime::ApiSphereCast(void* engine, const float* from, const float* direction, float radius, float maxDistance,
        const detail::QueryFilterData* filter, detail::RayHitData* out)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_world || !from || !direction || !out)
            return 0;
        PhysicsWorld::RayHit hit;
        if (!self->m_physics.SphereCast(float3(from[0], from[1], from[2]), float3(direction[0], direction[1], direction[2]), radius, maxDistance,
                hit, self->QueryFilterFrom(filter)))
            return 0;
        WriteHit(hit, out);
        return 1;
    }

    uint32_t GameRuntime::ApiOverlap(void* engine, int shape, const float* center, const float* size, const float* rotation,
        const detail::QueryFilterData* filter, uint64_t* out, uint32_t max)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_world || !center || !size)
            return 0;
        const float3 at(center[0], center[1], center[2]);
        const PhysicsWorld::QueryFilter query = self->QueryFilterFrom(filter);
        std::vector<flecs::entity_t> found;
        if (shape == 0)
            found = self->m_physics.OverlapSphere(at, size[0], query);
        else
        {
            const quat turn = rotation ? quat(rotation[0], rotation[1], rotation[2], rotation[3]) : quat::identity();
            found = self->m_physics.OverlapBox(at, float3(size[0], size[1], size[2]), turn, query);
        }
        for (uint32_t i = 0; out && i < max && i < found.size(); ++i)
            out[i] = found[i];
        return uint32_t(found.size());
    }

    int GameRuntime::ApiHasBody(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        return entity && self->m_physics.HasBody(entity.id()) ? 1 : 0;
    }

    int GameRuntime::ApiVelocity(void* engine, uint64_t object, float* xyz)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        float3 velocity(0.f);
        if (!entity || !xyz || !self->m_physics.Velocity(entity.id(), velocity))
            return 0;
        xyz[0] = velocity.x;
        xyz[1] = velocity.y;
        xyz[2] = velocity.z;
        return 1;
    }

    void GameRuntime::ApiSetVelocity(void* engine, uint64_t object, const float* xyz)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (const flecs::entity entity = self->Entity(object); entity && xyz)
            self->m_physics.SetVelocity(entity.id(), float3(xyz[0], xyz[1], xyz[2]));
    }

    void GameRuntime::ApiPush(void* engine, uint64_t object, const float* xyz, int mode)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !xyz)
            return;
        // A force pushes for this frame: the impulse it adds up to over the frame's time (the time
        // physics steps through, so a force every frame is the same push at any frame rate).
        const float seconds = mode == 0 ? std::clamp(self->m_frame.delta, 0.f, 0.25f) : 1.f;
        self->m_physics.AddImpulse(entity.id(), float3(xyz[0], xyz[1], xyz[2]) * seconds);
    }

    uint32_t GameRuntime::ApiContacts(void* engine, detail::ContactData* out, uint32_t max)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const std::vector<PhysicsWorld::ContactEvent>& contacts = self->m_physics.Contacts();
        for (uint32_t i = 0; out && i < max && i < contacts.size(); ++i)
            out[i] = { contacts[i].a, contacts[i].b, contacts[i].began ? 1u : 0u, contacts[i].trigger ? 1u : 0u };
        return uint32_t(contacts.size());
    }

    int GameRuntime::ApiHasCharacter(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        return entity && self->m_physics.HasCharacter(entity.id()) ? 1 : 0;
    }

    void GameRuntime::ApiMoveCharacter(void* engine, uint64_t object, const float* velocity)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (const flecs::entity entity = self->Entity(object); entity && velocity)
            self->m_physics.MoveCharacter(entity.id(), float3(velocity[0], velocity[1], velocity[2]));
    }

    int GameRuntime::ApiCharacterState(void* engine, uint64_t object, float* velocity, int* grounded)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        float3 v(0.f);
        bool onGround = false;
        if (!entity || !self->m_physics.CharacterState(entity.id(), v, onGround))
            return 0;
        if (velocity)
        {
            velocity[0] = v.x;
            velocity[1] = v.y;
            velocity[2] = v.z;
        }
        if (grounded)
            *grounded = onGround ? 1 : 0;
        return 1;
    }

    int GameRuntime::ApiLoadScene(void* engine, const char* name)
    {
        GameRuntime& self = *static_cast<GameRuntime*>(engine);
        if (!self.m_findScene)
        {
            log::warning("ray::Scene::Load(\"%s\"): loading scenes isn't possible here.", name);
            return 0;
        }
        std::string error;
        const std::string path = self.m_findScene(name, error);
        if (path.empty())
        {
            log::error("ray::Scene::Load(\"%s\"): %s.", name, error.c_str());
            return 0;
        }
        self.m_sceneRequest = path;
        return 1;
    }

    int GameRuntime::ApiLoadSceneById(void* engine, const uint64_t* guid)
    {
        GameRuntime& self = *static_cast<GameRuntime*>(engine);
        Guid scene;
        scene.high = guid ? guid[0] : 0;
        scene.low = guid ? guid[1] : 0;
        if (scene.IsNull())
            return 0;
        if (!self.m_findSceneById)
        {
            log::warning("ray::Scene::Load: loading scenes isn't possible here.");
            return 0;
        }
        std::string error;
        const std::string path = self.m_findSceneById(scene, error);
        if (path.empty())
        {
            log::error("ray::Scene::Load: %s.", error.c_str());
            return 0;
        }
        self.m_sceneRequest = path;
        return 1;
    }

    void* GameRuntime::ApiGameData(void* engine, const char* type)
    {
        GameRuntime& self = *static_cast<GameRuntime*>(engine);
        void* data = type ? self.GameData(type) : nullptr;
        if (!data && self.m_gameOn)
            log::error("ray::Game::Get<%s>: there's no such component in the project's code.", type ? type : "");
        return data;
    }

    void GameRuntime::ApiGetGraphics(void* engine, detail::GraphicsData* out)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        if (!out)
            return;
        // (No program to ask: the defaults, as ray::GraphicsSettings has them.)
        *out = self.m_getGraphics ? self.m_getGraphics() : detail::GraphicsData{ 0, 1, 2, 3, 2, 100, 0, 8 };
    }

    void GameRuntime::ApiSetGraphics(void* engine, const detail::GraphicsData* settings)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        if (settings && self.m_setGraphics)
            self.m_setGraphics(*settings);
    }

    int GameRuntime::ApiTakePhoto(void* engine)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        return self.m_takePhoto && self.m_takePhoto() ? 1 : 0;
    }

    int GameRuntime::ApiTakingPhoto(void* engine)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        return self.m_takingPhoto && self.m_takingPhoto() ? 1 : 0;
    }

    void GameRuntime::ApiQuit(void* engine)
    {
        GameRuntime& self = *static_cast<GameRuntime*>(engine);
        if (self.m_gameOn)
            self.m_quitRequest = true;
    }

    void GameRuntime::ApiGraphicsDefaults(void* engine, detail::GraphicsData* out)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        if (out)
            *out = self.m_graphicsDefaults ? self.m_graphicsDefaults() : detail::GraphicsData{ 0, 1, 2, 3, 2, 100, 0, 8 };
    }

    int GameRuntime::ApiPlayerChoseGraphics(void* engine)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        return self.m_playerChose && self.m_playerChose() ? 1 : 0;
    }

    // ---- Animation A3: ray::Animator --------------------------------------------------------------

    // ---- The engine's components as a project's code sees them (docs/plans/engine-components-in-code.md) ----

    void GameRuntime::WarnOnce(const std::string& key, const std::string& text)
    {
        if (m_onceWarnings.insert(key).second)
            log::warning("%s", text.c_str());
    }

    bool GameRuntime::FillEngineCopy(flecs::entity entity, const EngineComponentType& type, uint8_t* out) const
    {
        const RecordedValues* record = CurrentRecord(entity, *type.type);
        if (!record)
            return false;
        const uint64_t object = entity.id();
        // Filled from the values once, then kept beside them until they change (2026-11-08: reading
        // 100 lights cost 0.15 ms a frame on the author's laptop walking the values by name).
        if (record->packed.size() == type.size)
        {
            std::memcpy(out, record->packed.data(), type.size);
            std::memcpy(out + type.objectOffset, &object, 8);
            return true;
        }
        const Json::Value* values = &record->fields;
        const ValueType& vt = *type.type;
        for (const EngineField& f : type.fields)
        {
            uint8_t* at = out + f.offset;
            const char* name = f.field->name;
            switch (f.as)
            {
            case EngineField::As::Float:
            {
                const float v = NumberField(vt, *values, name);
                std::memcpy(at, &v, 4);
                break;
            }
            case EngineField::As::Int:
            case EngineField::As::Choice:
            {
                const int32_t v = f.field->kind == ValueKind::Choice ? int32_t(ChoiceField(vt, *values, name)) : int32_t(WholeField(vt, *values, name));
                std::memcpy(at, &v, 4);
                break;
            }
            case EngineField::As::Bool:
                *at = ToggleField(vt, *values, name) ? 1 : 0;
                break;
            case EngineField::As::Color:
            case EngineField::As::Vec3:
            {
                const Json::Value* v = values->find(name, name + std::strlen(name));
                const bool given = v && v->isArray() && v->size() == 3;
                float xyz[3];
                for (int i = 0; i < 3; ++i)
                    xyz[i] = given && (*v)[i].isNumeric() ? (*v)[i].asFloat() : f.field->defaults[i];
                std::memcpy(at, xyz, 12);
                break;
            }
            case EngineField::As::Text:
            {
                // (As ray::Text holds it: up to 63 bytes, a zero after; longer cut short.)
                const Json::Value* v = values->find(name, name + std::strlen(name));
                const std::string text = v && v->isString() ? v->asString() : std::string(f.field->defaultText ? f.field->defaultText : "");
                size_t length = std::min<size_t>(text.size(), 63);
                while (length > 0 && length < text.size() && (uint8_t(text[length]) & 0xC0) == 0x80)
                    --length;   // (not through the middle of a letter)
                std::memset(at, 0, 64);
                std::memcpy(at, text.data(), length);
                break;
            }
            }
        }
        record->packed.assign(out, out + type.size);
        std::memcpy(out + type.objectOffset, &object, 8);
        return true;
    }

    GameRuntime::EngineCopy* GameRuntime::EngineCopyOf(flecs::entity entity, const EngineComponentType& type)
    {
        auto& copy = m_engineCopies[{ entity.id(), &type }];
        if (!copy)
        {
            auto made = std::make_unique<EngineCopy>();
            made->entity = entity.id();
            made->type = &type;
            made->data.assign(type.size, 0);
            if (!FillEngineCopy(entity, type, made->data.data()))
            {
                m_engineCopies.erase({ entity.id(), &type });
                return nullptr;
            }
            made->before = made->data;
            copy = std::move(made);
        }
        return copy.get();
    }

    void GameRuntime::SetEngineValues(flecs::entity entity, const ValueType& type, const Json::Value& fields)
    {
        // Through the component's own description, as an Inspector edit is, keeping what the
        // engine itself changes while playing (a Particle Emitter's emitting and pending bursts).
        const ParticleEmitter* emitter = std::string(type.type) == "ParticleEmitter" ? entity.try_get<ParticleEmitter>() : nullptr;
        const bool emitting = emitter ? emitter->emitting : false;
        const int32_t pendingBurst = emitter ? emitter->pendingBurst : 0;
        type.set(entity, fields, true);
        if (emitter)
            if (ParticleEmitter* now = entity.try_get_mut<ParticleEmitter>())
            {
                now->emitting = emitting;
                now->pendingBurst = pendingBurst;
            }
        if (std::string(type.type) == "Rigidbody")
            if (const Rigidbody* body = entity.try_get<Rigidbody>())
                m_physics.ApplyRigidbodySettings(entity.id(), *body);
        Touch(entity);
    }

    // ---- The Inspector while playing ----

    namespace
    {
        const ProjectComponent::Field* ProjectFieldOf(const ProjectComponent& component, const std::string& field)
        {
            for (const ProjectComponent::Field& f : component.fields)
                if (f.name == field)
                    return f.type == detail::FieldType::Object ? nullptr : &f;   // (an object: found by reference, not a value)
            return nullptr;
        }

        bool SameRotation(const quat& a, const quat& b)
        {
            return std::abs(dot(a, b)) > 0.999999f;
        }
    }

    bool GameRuntime::CanEditField(const std::string& type, const std::string& field)
    {
        if (const ProjectComponent* component = FindProjectComponent(type))
            return ProjectFieldOf(*component, field) != nullptr;
        if (const EngineComponentType* engine = FindEngineComponentType(type))
            for (const EngineField& f : engine->fields)
                if (f.field->name == field)
                    return f.live;
        return false;
    }

    bool GameRuntime::LiveField(flecs::entity entity, const std::string& type, const std::string& field, Json::Value& out) const
    {
        if (!m_world || !entity || !entity.is_alive())
            return false;
        if (const ProjectComponent* component = FindProjectComponent(type))
        {
            const ProjectComponent::Field* f = ProjectFieldOf(*component, field);
            flecs::world_t* w = m_world->World().c_ptr();
            const flecs::entity_t id = ProjectComponentId(w, type);
            const void* bytes = f && id && ecs_has_id(w, entity.id(), id) ? ecs_get_id(w, entity.id(), id) : nullptr;
            if (!bytes)
                return false;
            out = ReadProjectField(*f, static_cast<const uint8_t*>(bytes));
            return true;
        }
        const ValueType* engine = FindValueType(type);
        const Json::Value* values = engine ? CurrentValues(entity, *engine) : nullptr;
        if (!values || !values->isMember(field))
            return false;
        out = (*values)[field];
        return true;
    }

    bool GameRuntime::EditField(flecs::entity entity, const std::string& type, const std::string& field, const Json::Value& value)
    {
        if (!Playing() || !m_world || !entity || !entity.is_alive() || !CanEditField(type, field))
            return false;
        if (const ProjectComponent* component = FindProjectComponent(type))
        {
            flecs::world_t* w = m_world->World().c_ptr();
            const flecs::entity_t id = ProjectComponentId(w, type);
            const void* now = id && ecs_has_id(w, entity.id(), id) ? ecs_get_id(w, entity.id(), id) : nullptr;
            if (!now)
                return false;
            // Its own copy, changed (never its prefab's, which every other instance reads).
            std::vector<uint8_t> bytes(static_cast<const uint8_t*>(now), static_cast<const uint8_t*>(now) + component->size);
            WriteProjectField(*ProjectFieldOf(*component, field), value, bytes.data());
            ecs_set_id(w, entity.id(), id, bytes.size(), bytes.data());
            Touch(entity);
            return true;
        }
        const ValueType* engine = FindValueType(type);
        const Json::Value* values = engine ? CurrentValues(entity, *engine) : nullptr;
        if (!values)
            return false;
        Json::Value fields = *values;
        fields[field] = value;
        SetEngineValues(entity, *engine, fields);
        return true;
    }

    SceneDocument::Placement GameRuntime::LivePlacement(flecs::entity entity) const
    {
        const Transform& transform = entity.get<Transform>();
        SceneDocument::Placement placement{ transform.position, float3(0.f), transform.scale };
        float3 hint = m_document ? m_document->GetPlacement(entity).rotationDegrees : float3(0.f);
        if (const auto edited = m_editedAngles.find(entity.id()); edited != m_editedAngles.end())
        {
            if (SameRotation(edited->second.rotation, transform.rotation))
            {
                placement.rotationDegrees = edited->second.degrees;
                return placement;
            }
            hint = edited->second.degrees;
        }
        if (SameRotation(RotationFromEulerDegrees(hint), transform.rotation))
            placement.rotationDegrees = hint;
        else
            placement.rotationDegrees = EulerDegreesFromRotation(transform.rotation.toMatrix(), hint);
        return placement;
    }

    void GameRuntime::EditPlacement(flecs::entity entity, const SceneDocument::Placement& placement)
    {
        if (!Playing() || !m_world || !entity || !entity.is_alive())
            return;
        const Transform& now = entity.get<Transform>();
        Transform t;
        t.position = placement.position;
        t.scale = placement.scale;
        // A move keeps the rotation: no need to work it out from the angles again.
        const bool turned = any(LivePlacement(entity).rotationDegrees != placement.rotationDegrees);
        t.rotation = turned ? RotationFromEulerDegrees(placement.rotationDegrees) : now.rotation;
        if (turned)
            m_editedAngles[entity.id()] = { placement.rotationDegrees, t.rotation };
        m_world->SetTransform(entity, t);
        Touch(entity);
    }

    void GameRuntime::WriteBackEngineCopies()
    {
        for (auto& [key, copy] : m_engineCopies)
        {
            if (copy->data == copy->before)
                continue;
            const flecs::entity entity(m_world->World(), copy->entity);
            const EngineComponentType& type = *copy->type;
            const Json::Value* current = entity.is_alive() ? CurrentValues(entity, *type.type) : nullptr;
            if (!current)
            {
                copy->before = copy->data;
                continue;
            }
            // Its own values taken (moved, not copied: `set` records them again) when it has them (an
            // instance's after its first change), else a copy of those it inherits.
            RecordedValues* own = type.type->owns && type.type->owns(entity) ? OwnRecord(entity, *type.type) : nullptr;
            Json::Value fields = own ? Json::Value() : *current;
            if (own)
                fields.swap(own->fields);
            bool changed = false;
            // (Named only for a warning: building the names for every change cost more than the change.)
            auto where = [&]() { return SceneDocument::NameOf(entity) + "'s " + type.type->label; };
            for (const EngineField& f : type.fields)
            {
                const uint32_t size = f.Size();
                uint8_t* now = copy->data.data() + f.offset;
                const uint8_t* was = copy->before.data() + f.offset;
                if (std::memcmp(now, was, size) == 0)
                    continue;
                const ValueField& field = *f.field;
                auto name = [&]() { return std::string(type.structName) + "." + field.name; };
                if (!f.live)
                {
                    WarnOnce("live:" + name(), where() + ": " + name() + " can't be changed while playing yet (the engine makes it when Play "
                        "starts); the change is ignored.");
                    std::memcpy(now, was, size);   // (the copy back as it is)
                    continue;
                }
                Json::Value value;
                bool ok = true;
                switch (f.as)
                {
                case EngineField::As::Float:
                {
                    float v;
                    std::memcpy(&v, now, 4);
                    ok = std::isfinite(v);
                    if (ok && field.max > field.min)
                        v = std::clamp(v, field.min, field.max);
                    if (ok)
                        std::memcpy(now, &v, 4);   // (the copy as the values are: kept for the next read)
                    value = v;
                    break;
                }
                case EngineField::As::Int:
                case EngineField::As::Choice:
                {
                    int32_t v;
                    std::memcpy(&v, now, 4);
                    if (field.kind == ValueKind::Choice)
                    {
                        const std::vector<std::string> names = ChoiceNames(field);
                        ok = v >= 0 && size_t(v) < names.size();
                        if (ok)
                            value = names[size_t(v)];
                    }
                    else
                    {
                        if (field.max > field.min)
                            v = std::clamp(v, int32_t(field.min), int32_t(field.max));
                        std::memcpy(now, &v, 4);
                        value = v;
                    }
                    break;
                }
                case EngineField::As::Bool:
                    value = *now != 0;
                    break;
                case EngineField::As::Color:
                case EngineField::As::Vec3:
                {
                    float xyz[3];
                    std::memcpy(xyz, now, 12);
                    value = Json::Value(Json::arrayValue);
                    for (float& c : xyz)
                    {
                        ok = ok && std::isfinite(c);
                        if (f.as == EngineField::As::Color)
                            c = std::max(c, 0.f);
                        value.append(c);
                    }
                    if (ok)
                        std::memcpy(now, xyz, 12);
                    break;
                }
                case EngineField::As::Text:
                {
                    char text[65] = {};
                    std::memcpy(text, now, 64);
                    value = std::string(text);
                    break;
                }
                }
                std::string error;
                if (ok && !CheckValueField(*type.type, field.name, value, error))
                    ok = false;
                if (!ok)
                {
                    WarnOnce("bad:" + name(), where() + ": " + name() + " was given a value it can't take (" +
                        (error.empty() ? std::string("not a number") : error) + "); the change is ignored.");
                    std::memcpy(now, was, size);
                    continue;
                }
                fields[field.name] = value;
                changed = true;
            }
            if (!changed && own)
                if (RecordedValues* back = OwnRecord(entity, *type.type))
                    back->fields.swap(fields);   // (nothing taken: put back)
            if (changed)
            {
                SetEngineValues(entity, *type.type, fields);
                // What the code now holds is the values: kept for the next read (set emptied it).
                if (const RecordedValues* record = CurrentRecord(entity, *type.type))
                    record->packed = copy->data;
            }
            copy->before = copy->data;
        }
    }

    bool GameRuntime::HasComponentNamed(flecs::entity entity, const char* type) const
    {
        if (!entity || !type)
            return false;
        if (std::strncmp(type, "engine:", 7) == 0)
        {
            const EngineComponentType* engineType = FindEngineComponentType(type + 7);
            return engineType && CurrentValues(entity, *engineType->type) != nullptr;
        }
        flecs::world_t* w = m_world->World().c_ptr();
        const flecs::entity_t id = ProjectComponentId(w, type);
        return id && ecs_has_id(w, entity.id(), id) && !ecs_has_pair(w, entity.id(), ProjectRemovedTag(w), id);
    }

    uint64_t GameRuntime::ApiFindWith(void* engine, const char* type)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!self->m_document || !type)
            return 0;
        // Scene lines in the Hierarchy's order, each followed by its parts (as ApiFind).
        for (const flecs::entity& line : self->m_document->InstancesInOrder())
        {
            if (self->HasComponentNamed(line, type))
                return line.id();
            std::vector<flecs::entity> stack = self->m_document->ChildParts(line);
            while (!stack.empty())
            {
                const flecs::entity part = stack.front();
                stack.erase(stack.begin());
                if (self->HasComponentNamed(part, type))
                    return part.id();
                const std::vector<flecs::entity> more = self->m_document->ChildParts(part);
                stack.insert(stack.end(), more.begin(), more.end());
            }
        }
        return 0;
    }

    uint64_t GameRuntime::ApiInChildren(void* engine, uint64_t object, const char* type)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !type)
            return 0;
        // Its own, else the first below it, depth first.
        std::vector<flecs::entity> stack = { entity };
        while (!stack.empty())
        {
            const flecs::entity e = stack.back();
            stack.pop_back();
            if (self->HasComponentNamed(e, type))
                return e == entity ? object : e.id();
            std::vector<flecs::entity> children;
            SceneWorld::ForEachChild(e, [&](flecs::entity child) { children.push_back(child); });
            stack.insert(stack.end(), children.rbegin(), children.rend());
        }
        return 0;
    }

    int GameRuntime::ApiShaderValue(void* engine, uint64_t object, const char* component, const char* property, float* value, int write)
    {
        return ShaderSetting(engine, object, component, property, value, write, false);
    }

    int GameRuntime::ApiShaderColour(void* engine, uint64_t object, const char* component, const char* property, float* rgb, int write)
    {
        return ShaderSetting(engine, object, component, property, rgb, write, true);
    }

    // A number setting (`value` one number) or a colour setting (three: red, green, blue, linear).
    int GameRuntime::ShaderSetting(void* engine, uint64_t object, const char* component, const char* property, float* value, int write,
        bool colour)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        const std::string call = colour ? (write ? "SetShaderColor" : "ShaderColor") : (write ? "SetShaderValue" : "ShaderValue");
        const FieldKind kind = colour ? FieldKind::Colour : FieldKind::Number;
        if (!entity || !component || !property || !value)
            return 0;
        const ValueType* type = FindValueType(component);
        if (!type || type->fromProjectCode || !HoldsShaderSettings(*type))
        {
            self->WarnOnce("shader:" + std::string(component), call + ": \"" + component +
                "\" isn't a component with a shader's settings (Sky, Clouds, Water, ParticleEmitter, SurfaceEffect, ComputePass).");
            return 0;
        }
        const Json::Value* current = CurrentValues(entity, *type);
        if (!current)
        {
            self->WarnOnce("shader:" + SceneDocument::NameOf(entity) + component, call + ": " + SceneDocument::NameOf(entity) +
                " has no " + type->label + ".");
            return 0;
        }
        const std::string key = std::string(kShaderFieldPrefix) + property;
        // The shader's own settings, when known: a name it doesn't have is refused.
        float fallback[3] = { 0.f, 0.f, 0.f };
        bool known = !self->m_shaderFields;
        if (self->m_shaderFields)
            for (const ShaderFieldSpec& spec : self->m_shaderFields(type->type, ShaderField(*current, "shader")))
                if (spec.property == property && spec.kind == kind)
                {
                    known = true;
                    if (colour && spec.defaultValue.isArray() && spec.defaultValue.size() == 3)
                        for (Json::ArrayIndex c = 0; c < 3; ++c)
                            fallback[c] = spec.defaultValue[c].asFloat();
                    else if (!colour)
                        fallback[0] = spec.defaultValue.isNumeric() ? spec.defaultValue.asFloat() : 0.f;
                    if (write && !colour && spec.max > spec.min)
                        *value = std::clamp(*value, spec.min, spec.max);
                }
        if (!known)
        {
            self->WarnOnce("shader:" + std::string(component) + property, call + ": the " + type->label + "'s shader has no " + (colour ? "colour" : "number") + " setting \"" +
                property + "\".");
            return 0;
        }
        if (!write)
        {
            if (!colour)
                *value = current->isMember(key) && (*current)[key].isNumeric() ? (*current)[key].asFloat() : fallback[0];
            else
            {
                const Json::Value& now = (*current)[key];
                const bool set = current->isMember(key) && now.isArray() && now.size() == 3;
                for (Json::ArrayIndex c = 0; c < 3; ++c)
                    value[c] = set ? now[c].asFloat() : fallback[c];
            }
            return 1;
        }
        for (int c = 0; c < (colour ? 3 : 1); ++c)
            if (!std::isfinite(value[c]))
                return 0;
        Json::Value fields = *current;
        if (!colour)
            fields[key] = *value;
        else
        {
            Json::Value rgb(Json::arrayValue);
            for (int c = 0; c < 3; ++c)
                rgb.append(std::max(value[c], 0.f));
            fields[key] = rgb;
        }
        type->set(entity, fields, true);
        self->Touch(entity);
        return 1;
    }

    int GameRuntime::ApiBlendShapes(void* engine, uint64_t object, const char* const* names, float* values, uint32_t count, int write)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        const ValueType* type = FindValueType("BlendShapes");
        const Json::Value* current = entity && type ? CurrentValues(entity, *type) : nullptr;
        if (!current || !names || !values)
            return 0;
        // Its mesh's shapes, looked up only for a name not set before (the first mesh with any, on the
        // object or below it, as the Inspector lists them).
        ShapeNames known;
        std::vector<std::string> list;
        bool looked = false;
        auto look = [&]() {
            looked = true;
            std::vector<flecs::entity> stack = { entity };
            while (!stack.empty() && list.empty())
            {
                const flecs::entity e = stack.back();
                stack.pop_back();
                if (const MeshAsset* mesh = e.try_get<MeshAsset>(); mesh && self->m_shaderFields)
                    for (const ShaderFieldSpec& spec : self->m_shaderFields("BlendShapes", mesh->mesh))
                        list.push_back(spec.property);
                std::vector<flecs::entity> children;
                SceneWorld::ForEachChild(e, [&](flecs::entity child) { children.push_back(child); });
                stack.insert(stack.end(), children.rbegin(), children.rend());
            }
            known = ShapeNames(list);
        };
        Json::Value fields;
        if (write)
            fields = *current;
        bool all = true, changed = false;
        for (uint32_t i = 0; i < count; ++i)
        {
            if (!names[i])
            {
                all = false;
                continue;
            }
            std::string key = std::string(kShapeFieldPrefix) + names[i];
            if (!(write ? fields : *current).isMember(key))
            {
                if (!looked)
                    look();
                const int at = known.Find(names[i]);
                if (at < 0 && self->m_shaderFields)
                {
                    self->WarnOnce("shape:" + SceneDocument::NameOf(entity) + names[i], "ray::BlendShapes: " + SceneDocument::NameOf(entity)
                        + (list.empty() ? "'s mesh has no blend shapes." : "'s mesh has no blend shape \"" + std::string(names[i]) + "\" (its Inspector lists them)."));
                    all = false;
                    continue;
                }
                if (at >= 0)
                    key = kShapeFieldPrefix + list[size_t(at)];
            }
            const Json::Value& now = (write ? fields : *current)[key];
            const float value = now.isNumeric() ? now.asFloat() : 0.f;
            if (!write)
                values[i] = value;
            else if (!std::isfinite(values[i]))
                all = false;
            else if (const float wanted = std::clamp(values[i], -1.f, 2.f); wanted != value || !fields.isMember(key))
            {
                fields[key] = wanted;
                changed = true;
            }
        }
        if (changed)
        {
            type->set(entity, fields, true);
            self->Touch(entity);
        }
        return all ? 1 : 0;
    }

    int GameRuntime::ApiComputeRead(void* engine, uint64_t object, const char* resource, detail::ComputeReadData* out)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !resource || !out || !self->m_computeHooks.read)
            return 0;
        const ComputePass* pass = entity.try_get<ComputePass>();
        if (!pass || !pass->present)
            return 0;
        *out = {};
        std::string error;
        if (self->m_computeHooks.read(entity, resource, *out, error))
            return 1;
        if (!error.empty())
            self->WarnOnce("compute:" + pass->shader.ToString() + resource, "ray::ComputePass::ReadBack: " + error);
        return 0;
    }

    void GameRuntime::ApiComputeRestart(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (entity && self->m_computeHooks.restart)
            self->m_computeHooks.restart(entity);
    }

    int GameRuntime::ApiComputeWrite(void* engine, uint64_t object, const char* buffer, const void* data, uint32_t count, uint32_t elementBytes)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !buffer || !self->m_computeHooks.write)
            return 0;
        const ComputePass* pass = entity.try_get<ComputePass>();
        if (!pass || !pass->present)
            return 0;
        std::string error;
        if (self->m_computeHooks.write(entity, buffer, data, count, elementBytes, error))
            return 1;
        if (!error.empty())
            self->WarnOnce("computewrite:" + pass->shader.ToString() + buffer, "ray::ComputePass::Write: " + error);
        return 0;
    }

    uint32_t GameRuntime::ApiShaderId(void* engine, uint64_t object)
    {
        // (An entity's low half: one living object has it at a time. A spawned object's handle isn't its entity.)
        const flecs::entity entity = static_cast<GameRuntime*>(engine)->Entity(object);
        return entity ? uint32_t(entity.id()) : 0u;
    }

    uint64_t GameRuntime::ApiObjectOfShaderId(void* engine, uint32_t id)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (id == 0 || !self->m_world)
            return 0;
        const flecs::entity_t alive = ecs_get_alive(self->m_world->World().c_ptr(), id);
        return alive && self->Entity(alive) ? uint64_t(alive) : 0;
    }

    uint64_t GameRuntime::ApiFindAnimator(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity)
            return 0;
        // Its own, else the first below it, depth first (a character's model under the object that walks).
        std::vector<flecs::entity> stack = { entity };
        while (!stack.empty())
        {
            const flecs::entity e = stack.back();
            stack.pop_back();
            if (const Animator* animator = e.try_get<Animator>(); animator && animator->present)
                return e == entity ? object : e.id();
            std::vector<flecs::entity> children;
            SceneWorld::ForEachChild(e, [&](flecs::entity child) { children.push_back(child); });
            stack.insert(stack.end(), children.rbegin(), children.rend());
        }
        return 0;
    }

    uint64_t GameRuntime::ApiFindParticleEmitter(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity)
            return 0;
        // Its own, else the first below it, depth first (a torch's flame under the torch).
        std::vector<flecs::entity> stack = { entity };
        while (!stack.empty())
        {
            const flecs::entity e = stack.back();
            stack.pop_back();
            if (const ParticleEmitter* emitter = e.try_get<ParticleEmitter>(); emitter && emitter->present)
                return e == entity ? object : e.id();
            std::vector<flecs::entity> children;
            SceneWorld::ForEachChild(e, [&](flecs::entity child) { children.push_back(child); });
            stack.insert(stack.end(), children.rbegin(), children.rend());
        }
        return 0;
    }

    void GameRuntime::ApiParticleSet(void* engine, uint64_t emitter, int what, float value)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(emitter);
        ParticleEmitter* e = entity ? entity.try_get_mut<ParticleEmitter>() : nullptr;
        if (!e || !e->present || !std::isfinite(value))
            return;
        switch (what)
        {
        case 0:
            e->emitting = value > 0.5f;
            break;
        case 1:
            e->rate = std::clamp(value, 0.f, 10000.f);
            break;
        case 2:
        {
            // (Added up: two bursts asked for in one frame give both.)
            const int64_t count = value < 0.f ? int64_t(e->burst) : int64_t(std::min(value, 100000.f));
            e->pendingBurst = int32_t(std::min<int64_t>(int64_t(e->pendingBurst) + count, 100000));
            break;
        }
        case 3:
            if (e->enabled != (value > 0.5f))
            {
                e->enabled = value > 0.5f;
                entity.modified<ParticleEmitter>();
            }
            break;
        default:
            break;
        }
    }

    float GameRuntime::ApiParticleGet(void* engine, uint64_t emitter, int what)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(emitter);
        const ParticleEmitter* e = entity ? entity.try_get<ParticleEmitter>() : nullptr;
        if (!e || !e->present)
            return 0.f;
        switch (what)
        {
        case 0: return e->emitting ? 1.f : 0.f;
        case 1: return e->rate;
        case 2: return e->enabled ? 1.f : 0.f;
        default: return 0.f;
        }
    }

    void GameRuntime::ApiSetActive(void* engine, uint64_t object, int active)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        if (!entity || !self->m_document)
            return;
        // The running copy only (never the document: SceneDocument::SetActive records a part's as an
        // override, which would be saved): its first state kept, for Stop to put back.
        if (SceneDocument::IsActive(entity) == (active != 0))
            return;
        self->m_activeBefore.try_emplace(entity.id(), SceneDocument::IsActive(entity));
        if (active != 0)
            entity.remove<Inactive>();
        else
            entity.add<Inactive>();
        self->m_world->MarkRenderDirty();   // (the GPU's instance list leaves it out, or takes it back)
        self->Touch(entity);
    }

    void GameRuntime::ApiSetTimeScale(void* engine, float scale)
    {
        auto* self = static_cast<GameRuntime*>(engine);
        self->m_timeScale = std::isfinite(scale) ? std::max(scale, 0.f) : 1.f;
    }

    int GameRuntime::ApiIsActive(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        return entity && SceneDocument::IsActive(entity) ? 1 : 0;
    }

    void GameRuntime::ResolveObjectFields()
    {
        if (!m_world || !m_document)
            return;
        flecs::world& world = m_world->World();
        for (const ProjectComponent& c : ProjectComponents())
        {
            if (c.retired || std::none_of(c.fields.begin(), c.fields.end(), [](const ProjectComponent::Field& f) {
                    return f.type == detail::FieldType::Object;
                }))
                continue;
            const flecs::entity_t id = ProjectComponentId(world.c_ptr(), c.name);
            if (!id)
                continue;
            // Every copy not found yet (an instance reading its prefab's included: each gets its own,
            // its "~/" references found inside its own instance).
            std::vector<flecs::entity> todo;
            world.query_builder().with(id).without<ObjectFieldsResolved>(id).build().each([&](flecs::entity e) { todo.push_back(e); });
            for (const flecs::entity e : todo)
            {
                if (const std::vector<ObjectFieldNotes::Note>* notes = ObjectFieldNotesFor(e, id))
                {
                    uint8_t* bytes = static_cast<uint8_t*>(ecs_ensure_id(world.c_ptr(), e.id(), id, size_t(c.size)));   // (its own copy)
                    if (bytes)
                    {
                        for (const ObjectFieldNotes::Note& n : *notes)
                            if (n.component == id && n.offset + 8 <= c.size)
                            {
                                const flecs::entity target = m_document->Referenced(e, n.reference);
                                const uint64_t object = target && target.is_alive() ? uint64_t(target.id()) : 0u;
                                std::memcpy(bytes + n.offset, &object, sizeof object);
                            }
                        ecs_modified_id(world.c_ptr(), e.id(), id);
                    }
                }
                e.add<ObjectFieldsResolved>(id);
            }
        }
    }

    void GameRuntime::ApiSetCursor(void* engine, int locked)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        self->m_cursorLocked = locked != 0;
        self->m_frame.cursorLocked = locked != 0 ? 1u : 0u;   // (GetCursor says so at once)
    }

    uint32_t GameRuntime::ApiUiState(void* engine, uint64_t object)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(object);
        const UiControlState* state = entity ? entity.try_get<UiControlState>() : nullptr;
        if (!state)
            return 0u;
        return (state->hovered ? 1u : 0u) | (state->held ? 2u : 0u) | (state->clicked ? 4u : 0u) | (state->changed ? 8u : 0u)
            | (state->focused ? 16u : 0u) | (state->editing ? 32u : 0u) | (state->submitted ? 64u : 0u);
    }

    AnimatorPlayback* GameRuntime::Playback(uint64_t object)
    {
        const flecs::entity entity = Entity(object);
        const Animator* animator = entity ? entity.try_get<Animator>() : nullptr;
        if (!animator || !animator->present)
            return nullptr;
        if (!entity.has<AnimatorPlayback>())
            entity.set<AnimatorPlayback>(StartPlayback(*animator));
        return &entity.ensure<AnimatorPlayback>();
    }

    std::string GameRuntime::ClipGuid(const char* name, const uint64_t* guid, const std::string& nearClip, const char* call)
    {
        auto say = [&](const std::string& message) {
            if (m_clipErrors.insert(message).second)
                log::error("%s", message.c_str());
        };
        if (!name)
        {
            Guid clip;
            clip.high = guid ? guid[0] : 0;
            clip.low = guid ? guid[1] : 0;
            if (clip.IsNull())
            {
                say(std::string("ray::Animator::") + call + ": the ClipRef has no clip chosen (set it in the Inspector).");
                return {};
            }
            std::string clipName;
            float seconds = 0.f;
            if (m_clips.info && !m_clips.info(clip.ToString(), clipName, seconds))
            {
                say(std::string("ray::Animator::") + call + ": no clip has GUID " + clip.ToString() + " (its file deleted?).");
                return {};
            }
            return clip.ToString();
        }
        if (!m_clips.find)
        {
            say(std::string("ray::Animator::") + call + "(\"" + name + "\"): clips can't be found here.");
            return {};
        }
        std::string error;
        const std::string found = m_clips.find(name, nearClip, error);
        if (found.empty())
            say(std::string("ray::Animator::") + call + "(\"" + name + "\"): " + error + ".");
        return found;
    }

    AnimatorTrack* GameRuntime::Track(uint64_t object, uint32_t layer, const char* call)
    {
        AnimatorPlayback* playback = Playback(object);
        if (!playback)
            return nullptr;
        if (layer == 0)
            return playback;
        if (layer > kAnimatorLayers)
        {
            const std::string message = std::string("ray::Animator::") + call + ": layer " + std::to_string(layer)
                + " doesn't exist (layers are 1 to " + std::to_string(kAnimatorLayers) + "; 0 is the base).";
            if (m_clipErrors.insert(message).second)
                log::error("%s", message.c_str());
            return nullptr;
        }
        if (playback->layers.size() < layer)
            playback->layers.resize(layer);
        return &playback->layers[layer - 1];
    }

    float GameRuntime::PlaybackLength(const AnimatorTrack& playback) const
    {
        auto length = [&](const std::string& guid) {
            std::string name;
            float seconds = 0.f;
            if (m_clips.info)
                m_clips.info(guid, name, seconds);
            return seconds;
        };
        if (playback.clips.empty())
            return 0.f;
        if (playback.clips.size() == 1)
            return length(playback.clips[0].clip);
        float cycle = 0.f;
        for (const auto& [i, w] : BlendWeights(playback))
            cycle += w * length(playback.clips[i].clip);
        return cycle;
    }

    namespace
    {
        // A layer given something to play while let go of (nothing played yet, or Stop): it comes back,
        // at once or over the call's fade (a CrossFade on a let-go layer fades the layer in).
        void Wake(AnimatorTrack& track, uint32_t layer, float fade)
        {
            if (layer == 0)
                return;
            AnimatorLayer& l = static_cast<AnimatorLayer&>(track);
            if (l.clips.empty() || l.targetWeight <= 0.f)
            {
                l.targetWeight = 1.f;
                l.weightRate = fade > 0.f ? 1.f / fade : 0.f;
                if (l.weightRate == 0.f)
                    l.weight = 1.f;
            }
        }
    }

    int GameRuntime::ApiAnimatorPlay(void* engine, uint64_t animator, uint32_t layer, const char* name, const uint64_t* guid, float fade)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const char* call = fade > 0.f ? "CrossFade" : "Play";
        AnimatorTrack* playback = self->Track(animator, layer, call);
        if (!playback)
            return 0;
        const flecs::entity entity = self->Entity(animator);
        const std::string clip = self->ClipGuid(name, guid, entity.get<Animator>().clip, call);
        if (clip.empty())
            return 0;
        if (playback->clips.size() == 1 && playback->clips[0].clip == clip && !playback->hold)
        {
            Wake(*playback, layer, fade);
            return 1;   // (already playing it)
        }
        const bool woken = layer > 0 && (playback->clips.empty() || static_cast<AnimatorLayer*>(playback)->targetWeight <= 0.f);
        Wake(*playback, layer, fade);
        playback->clips = { { clip, 0.f } };
        playback->time = 0.f;
        playback->hold = false;
        playback->fade = woken ? 0.f : std::max(fade, 0.f);   // (a layer fading in: no fade within it too)
        ++playback->change;
        return 1;
    }

    int GameRuntime::ApiAnimatorBlend(void* engine, uint64_t animator, uint32_t layer, const char* const* names, const uint64_t* guids,
        const float* at, uint32_t count, int twoD, float value, float valueY, float fade, float valueSeconds)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        AnimatorTrack* playback = self->Track(animator, layer, "Blend");
        if (!playback || count == 0 || !at)
            return 0;
        const flecs::entity entity = self->Entity(animator);
        const std::string nearClip = entity.get<Animator>().clip;
        std::vector<AnimatorTrack::Entry> clips;
        bool all = true;
        for (uint32_t i = 0; i < count; ++i)
        {
            const std::string clip = self->ClipGuid(names ? names[i] : nullptr, guids ? guids + size_t(i) * 2 : nullptr, nearClip, "Blend");
            if (clip.empty())
                all = false;
            else
            {
                const float x = twoD ? at[size_t(i) * 2] : at[i];
                const float y = twoD ? at[size_t(i) * 2 + 1] : 0.f;
                clips.push_back({ clip, std::isfinite(x) ? x : 0.f, std::isfinite(y) ? y : 0.f });
            }
        }
        if (clips.empty())
            return 0;
        const bool woken = layer > 0 && (playback->clips.empty() || static_cast<AnimatorLayer*>(playback)->targetWeight <= 0.f);
        Wake(*playback, layer, fade);
        playback->targetValue = std::isfinite(value) ? value : 0.f;
        playback->targetValueY = twoD && std::isfinite(valueY) ? valueY : 0.f;
        playback->valueSeconds = std::isfinite(valueSeconds) ? std::max(valueSeconds, 0.f) : 0.f;
        const bool other = playback->clips != clips || playback->hold || playback->twoD != (twoD != 0);
        if (other || playback->valueSeconds <= 0.f)
        {
            // (New clips start at the value asked for: there's nothing to ease from.)
            playback->value = playback->targetValue;
            playback->valueY = playback->targetValueY;
        }
        if (other)
        {
            // (Other clips: from the start of the cycle, fading over. The same ones: only the value.)
            playback->twoD = twoD != 0;
            playback->clips = std::move(clips);
            playback->time = 0.f;
            playback->hold = false;
            playback->fade = woken ? 0.f : std::max(fade, 0.f);
            ++playback->change;
        }
        return all ? 1 : 0;
    }

    void GameRuntime::ApiAnimatorSet(void* engine, uint64_t animator, uint32_t layer, int what, float value)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        AnimatorTrack* playback = self->Track(animator, layer, what == 0 ? "SetSpeed" : "SetTime");
        if (!playback || !std::isfinite(value))
            return;
        if (what == 0)
            playback->speed = value;
        else if (what == 1)
        {
            const float length = self->PlaybackLength(*playback);
            playback->time = playback->clips.size() > 1 ? (length > 0.f ? value / length : 0.f) : value;
        }
    }

    void GameRuntime::ApiAnimatorWeight(void* engine, uint64_t animator, uint32_t layer, float weight, float seconds)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (layer == 0 || !std::isfinite(weight))
            return;   // (the base always counts fully)
        AnimatorTrack* track = self->Track(animator, layer, "SetWeight");
        if (!track)
            return;
        AnimatorLayer& l = static_cast<AnimatorLayer&>(*track);
        l.targetWeight = std::clamp(weight, 0.f, 1.f);
        l.weightRate = std::isfinite(seconds) && seconds > 0.f ? 1.f / seconds : 0.f;
        if (l.weightRate == 0.f)
            l.weight = l.targetWeight;
    }

    int GameRuntime::ApiAnimatorMask(void* engine, uint64_t animator, uint32_t layer, uint32_t parts, const char* bone)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (layer == 0)
            return 0;
        AnimatorTrack* track = self->Track(animator, layer, "SetMask");
        if (!track)
            return 0;
        AnimatorLayer& l = static_cast<AnimatorLayer&>(*track);
        l.maskParts = parts;
        l.maskBone = bone ? bone : "";
        return 1;
    }

    int GameRuntime::ApiAnimatorState(void* engine, uint64_t animator, uint32_t layer, detail::AnimatorData* out)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!out)
            return 0;
        *out = detail::AnimatorData{};
        const flecs::entity entity = self->Entity(animator);
        const Animator* component = entity ? entity.try_get<Animator>() : nullptr;
        const AnimatorPlayback* whole = entity ? entity.try_get<AnimatorPlayback>() : nullptr;
        if (!component || !component->present)
            return 0;
        const AnimatorTrack* playback = whole;
        if (layer > 0)
        {
            playback = whole && layer <= whole->layers.size() ? &whole->layers[layer - 1] : nullptr;
            out->weight = playback ? whole->layers[layer - 1].weight : 0.f;
        }
        else
            out->weight = 1.f;
        if (!playback)
        {
            out->speed = 1.f;
            return 1;
        }
        const float length = self->PlaybackLength(*playback);
        out->length = length;
        out->speed = playback->speed;
        out->time = playback->clips.size() > 1 ? playback->time * length : playback->time;
        out->playing = component->enabled && !playback->hold && !playback->clips.empty()
            && (playback->loop || (playback->speed * component->speed >= 0.f ? out->time < length : out->time > 0.f)) ? 1 : 0;
        if (!playback->clips.empty())
        {
            size_t most = 0;
            if (playback->clips.size() > 1)
            {
                const auto weights = BlendWeights(*playback);
                most = weights.empty() ? 0 : weights[0].first;
            }
            std::string name;
            float seconds = 0.f;
            if (self->m_clips.info && self->m_clips.info(playback->clips[most].clip, name, seconds))
            {
                const size_t n = std::min(name.size(), sizeof(out->clip) - 1);
                std::memcpy(out->clip, name.data(), n);
                out->clip[n] = 0;
            }
        }
        return 1;
    }

    int GameRuntime::ApiAnimatorFired(void* engine, uint64_t animator, uint32_t layer, const char* name)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        const flecs::entity entity = self->Entity(animator);
        const AnimatorPlayback* whole = entity ? entity.try_get<AnimatorPlayback>() : nullptr;
        if (!whole || !name)
            return 0;
        const AnimatorTrack* track = layer == 0 ? static_cast<const AnimatorTrack*>(whole)
            : layer <= whole->layers.size() ? static_cast<const AnimatorTrack*>(&whole->layers[layer - 1]) : nullptr;
        if (!track)
            return 0;
        return int(std::count(track->fired.begin(), track->fired.end(), std::string(name)));
    }

    int GameRuntime::ApiAnimatorRootMotion(void* engine, uint64_t animator, float* out)
    {
        GameRuntime* self = static_cast<GameRuntime*>(engine);
        if (!out)
            return 0;
        out[0] = out[1] = out[2] = out[3] = 0.f;
        const flecs::entity entity = self->Entity(animator);
        const AnimatorPlayback* playback = entity ? entity.try_get<AnimatorPlayback>() : nullptr;
        if (!playback)
            return 0;
        out[0] = playback->rootMove.x;
        out[1] = playback->rootMove.y;
        out[2] = playback->rootMove.z;
        out[3] = playback->rootTurn;
        return 1;
    }
}
