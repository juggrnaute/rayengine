// RayEngine - an object in the scene: a placed prefab instance, or one of its parts (a wall's torch).
// The same thing the Hierarchy lists and the Inspector shows.
#pragma once

#include "rayengine/Animator.h"
#include "rayengine/Character.h"
#include "rayengine/Component.h"
#include "rayengine/EngineComponents.generated.h"
#include "rayengine/ParticleEmitter.h"
#include "rayengine/Rigidbody.h"
#include "rayengine/Transform.h"
#include "rayengine/detail/Api.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    // A handle to an object: small, cheap to copy and to keep (in a component, as its `id`, or in a
    // variable). Ask for one in a system with a `ray::Object self` parameter, or find one by name.
    // A handle to an object that's gone reads as not Valid; its other calls then do nothing.
    class Object
    {
    public:
        // No object (not Valid).
        Object() = default;
        // The object with this ID (Id() gives it back).
        explicit Object(uint64_t id) : m_id(id) {}

        // The first object whose name (as the Hierarchy shows it) is exactly `name`; not Valid if
        // none. Looks through every object, so call it once (at the start) and keep the result
        // rather than every frame.
        static Object Find(const std::string& name)
        {
            return Object(detail::g_api ? detail::g_api->find(detail::g_api->engine, name.c_str()) : 0);
        }

        // The object placed in the scene with this scene ID (SceneId gives it), now; not Valid if none (not
        // in this scene, or destroyed). Looks it up directly: cheap enough to call when needed.
        static Object FindBySceneId(const std::string& sceneId)
        {
            return Object(detail::g_api ? detail::g_api->findBySceneId(detail::g_api->engine, sceneId.c_str()) : 0);
        }

        // Whether this is an object that exists.
        bool Valid() const { return m_id != 0 && detail::g_api && detail::g_api->alive(detail::g_api->engine, m_id) != 0; }
        // Its ID: the same for as long as it exists (not kept between plays or saved).
        uint64_t Id() const { return m_id; }
        // Its number in a compute shader: what TraceScene's hits say they met (SceneHit.object), to send to one
        // (ComputePass::Write) and compare there (HitIs). Good for as long as it exists; 0 if it doesn't.
        uint32_t ShaderId() const { return detail::g_api ? detail::g_api->shaderId(detail::g_api->engine, m_id) : 0u; }
        // The object with that number (read back from a compute shader); not Valid if there's none now.
        static Object FromShaderId(uint32_t id)
        {
            return Object(detail::g_api ? detail::g_api->objectOfShaderId(detail::g_api->engine, id) : 0);
        }
        // Its ID in the scene file ("a91f03c7"): the same every time the scene is played, through moves,
        // renames and edits to its prefab, so it names this object across plays and in a game's own
        // files (FindBySceneId finds it again). A part of a prefab has its path ("a91f03c7/5b1d0e2f").
        // Empty for an object spawned while playing (it isn't in the file). Duplicating an object in the
        // editor gives the copy a new one.
        std::string SceneId() const
        {
            char id[256] = {};
            const uint32_t length = detail::g_api ? detail::g_api->sceneId(detail::g_api->engine, m_id, id, sizeof id) : 0;
            return std::string(id, length);
        }
        // Switches it on or off, with everything under it: off, it isn't drawn, collides with nothing,
        // and its systems skip it (a menu shown or hidden, a door that's gone).
        void SetActive(bool active) const
        {
            if (Live())
                detail::g_api->setActive(detail::g_api->engine, m_id, active ? 1 : 0);
        }
        // Whether it's switched on itself (it may still be hidden by something above it that's off).
        bool IsActive() const { return Live() && detail::g_api->isActive(detail::g_api->engine, m_id) != 0; }
        // Its name, as the Hierarchy shows it.
        std::string Name() const { return Live() ? std::string(detail::g_api->name(detail::g_api->engine, m_id)) : std::string(); }
        // What it hangs under (not Valid at the top level).
        Object Parent() const { return Object(Live() ? detail::g_api->parent(detail::g_api->engine, m_id) : 0); }

        // Where it is, relative to its parent (the Inspector's Transform).
        Transform GetTransform() const
        {
            Transform t;
            if (Live())
                detail::g_api->getTransform(detail::g_api->engine, m_id, &t);
            return t;
        }
        // Moves it (relative to its parent). Shows from the next frame; Stop puts it back.
        void SetTransform(const Transform& transform) const
        {
            if (Live())
                detail::g_api->setTransform(detail::g_api->engine, m_id, &transform);
        }
        // Its position (relative to its parent).
        Vec3 Position() const { return GetTransform().position; }
        // Where it is in the world (not relative to its parent), now: moves made earlier this frame
        // (by code, or the physics step before Phase::AfterGameplay) included.
        Vec3 WorldPosition() const
        {
            float xyz[3] = { 0.f, 0.f, 0.f };
            if (Live())
                detail::g_api->worldPosition(detail::g_api->engine, m_id, xyz);
            return { xyz[0], xyz[1], xyz[2] };
        }
        // Where it is in the world: its position, rotation and scale through everything it hangs under (moves
        // made earlier this frame included). For an object at the top of the Hierarchy, the same as GetTransform.
        Transform GetWorldTransform() const
        {
            Transform t;
            if (Live())
                detail::g_api->getWorldTransform(detail::g_api->engine, m_id, &t);
            return t;
        }
        // Moves it to `world`, a place in the world, whatever it hangs under (its own Transform is worked out
        // from its parent's as it is now). Shows from the next frame; Stop puts it back.
        void SetWorldTransform(const Transform& world) const
        {
            if (Live())
                detail::g_api->setWorldTransform(detail::g_api->engine, m_id, &world);
        }
        // Which way it's turned in the world.
        Quat WorldRotation() const { return GetWorldTransform().rotation; }
        // Moves it to `position` in the world, keeping how it's turned.
        void SetWorldPosition(const Vec3& position) const
        {
            Transform t = GetWorldTransform();
            t.position = position;
            SetWorldTransform(t);
        }
        // Turns it to `rotation` in the world, where it is.
        void SetWorldRotation(const Quat& rotation) const
        {
            Transform t = GetWorldTransform();
            t.rotation = rotation;
            SetWorldTransform(t);
        }
        // Turns it to face `point` in the world (its front, +Z, towards it), its top towards `up`: a
        // turret at its target, a head at the player. Nothing if the point is where it is.
        void LookAt(const Vec3& point, const Vec3& up = Vec3::Up()) const
        {
            Transform t = GetWorldTransform();
            if ((point - t.position).Length() <= 0.f)
                return;
            t.rotation = Quat::LookRotation(point - t.position, up);
            SetWorldTransform(t);
        }

        // Moves it to `position` (relative to its parent), keeping its rotation and scale.
        void SetPosition(const Vec3& position) const
        {
            Transform t = GetTransform();
            t.position = position;
            SetTransform(t);
        }

        // What hangs directly under it: its parts (a wall's torch), then objects placed under it in
        // the Hierarchy.
        std::vector<Object> Children() const
        {
            std::vector<Object> out;
            if (!Live())
                return out;
            uint64_t ids[64];
            const uint32_t count = detail::g_api->children(detail::g_api->engine, m_id, ids, 64);
            std::vector<uint64_t> all(ids, ids + (count < 64 ? count : 64));
            if (count > 64)
            {
                all.resize(count);
                detail::g_api->children(detail::g_api->engine, m_id, all.data(), count);
            }
            for (uint64_t id : all)
                out.push_back(Object(id));
            return out;
        }

        // Removes it (and everything under it) from the game, after the running system finishes;
        // Stop brings it back. Works on objects placed in the scene and ones spawned while
        // playing; a part of one (a wall's torch) can't be removed on its own (the Console says so).
        void Destroy() const
        {
            if (Valid())
                detail::g_api->destroy(detail::g_api->engine, m_id);
        }

        // Its component of type T, to read or change; null if it has none. T is a RAY_COMPONENT or one
        // of the engine's (ray::PointLight, ray::Rigidbody, ray::Vignette: EngineComponents.generated.h,
        // whose changes the engine applies after the running system). The pointer is good for this
        // frame only: keep the Object, not the pointer, and ask again next frame.
        template <typename T> T* Get() const
        {
            return Live() ? static_cast<T*>(detail::g_api->component(detail::g_api->engine, m_id, detail::ComponentName<T>(), 1)) : nullptr;
        }
        // Its own component of type T, else the first on an object below it (depth first: its parts,
        // then what hangs under it): a character's Animator on its model, a torch's flame's Particle
        // Emitter. Null if none.
        template <typename T> T* GetInChildren() const
        {
            if (!Live())
                return nullptr;
            const uint64_t found = detail::g_api->inChildren(detail::g_api->engine, m_id, detail::ComponentName<T>());
            return found ? Object(found).Get<T>() : nullptr;
        }
        // A setting of the shader its Sky, Clouds, Water, Particle Emitter, Surface Effect or Compute Pass
        // uses (`component` "Sky", "Clouds", "Water", "ParticleEmitter", "SurfaceEffect" or "ComputePass";
        // `property` as the shader names it: "Haze"), a number: a project's own shader's settings can't
        // be known when the code compiles, so they're named. False (the Console says why, once) if it has
        // no such component or setting. Lasts until Stop.
        bool SetShaderValue(const char* component, const char* property, float value) const
        {
            return Live() && detail::g_api->shaderValue(detail::g_api->engine, m_id, component, property, &value, 1) != 0;
        }
        // That setting's value now (0 if there's no such setting).
        float ShaderValue(const char* component, const char* property) const
        {
            float value = 0.f;
            return Live() && detail::g_api->shaderValue(detail::g_api->engine, m_id, component, property, &value, 0) != 0 ? value : 0.f;
        }
        // A colour setting of that shader ("Clouds", "Color": the tint of the clouds), linear, as
        // SetShaderValue sets a number. False if it has no such component or colour setting. Lasts until Stop.
        bool SetShaderColor(const char* component, const char* property, const Color& colour) const
        {
            float rgb[3] = { colour.r, colour.g, colour.b };
            return Live() && detail::g_api->shaderColour(detail::g_api->engine, m_id, component, property, rgb, 1) != 0;
        }
        // That colour setting's value now (black if there's no such setting).
        Color ShaderColor(const char* component, const char* property) const
        {
            float rgb[3] = { 0.f, 0.f, 0.f };
            if (!Live() || detail::g_api->shaderColour(detail::g_api->engine, m_id, component, property, rgb, 0) == 0)
                return Color{ 0.f, 0.f, 0.f };
            return Color{ rgb[0], rgb[1], rgb[2] };
        }
        // Puts a T on it (one of the project's own components, made with RAY_COMPONENT) with `value`, or
        // T's defaults: `enemy.Add(Stunned{ 2.f })`. One it had already is replaced. Systems see it from the
        // next system on (what an object has changes once the running system finishes), and Stop takes it
        // off again. A tag with no fields (a Stunned, a Burning) is the usual way to change what a game does
        // with an object: systems that ask for it start running on it. False if the object is gone, T is one
        // of the engine's, or the object was spawned this frame (add it next frame, or give the prefab one).
        template <typename T> bool Add(const T& value = T{}) const
        {
            return Live() && detail::g_api->addComponent(detail::g_api->engine, m_id, detail::ComponentName<T>(), &value,
                                 uint32_t(sizeof(T))) != 0;
        }
        // Takes its T off, its own or the one its prefab gives it: systems that ask for a T stop running on it
        // from the next system on. Stop puts it back. False if it had none.
        template <typename T> bool Remove() const
        {
            return Live() && detail::g_api->removeComponent(detail::g_api->engine, m_id, detail::ComponentName<T>()) != 0;
        }
        // Whether it has a component of type T.
        template <typename T> bool Has() const
        {
            return Live() && detail::g_api->component(detail::g_api->engine, m_id, detail::ComponentName<T>(), 0) != nullptr;
        }

        // The same object.
        bool operator==(const Object& other) const { return m_id == other.m_id; }
        // Not the same object.
        bool operator!=(const Object& other) const { return m_id != other.m_id; }

    private:
        // Something to ask the engine about. Its calls check the object is still there themselves (a gone
        // one: nothing, null, empty), so Valid's own call isn't made first: Get was about twice as long
        // with it (2026-11-21, the gameplay profile).
        bool Live() const { return m_id != 0 && detail::g_api != nullptr; }

        uint64_t m_id = 0;
    };

    // The first object in the scene with a component of type T (the Hierarchy's order), or null: the
    // scene's fog, sky or post effects (ray::Find<ray::Vignette>()). Looks through the scene, so for
    // something found every frame, keep its Object and use Get rather than finding it again.
    template <typename T> T* Find()
    {
        if (!detail::g_api)
            return nullptr;
        const uint64_t found = detail::g_api->findWith(detail::g_api->engine, detail::ComponentName<T>());
        return found ? Object(found).Get<T>() : nullptr;
    }
}
