// RayEngine - an Animator while playing: what a character's skinned meshes play. Get it as any
// component: `self.Get<ray::Animator>()`, `self.GetInChildren<ray::Animator>()` (its own, or the first
// on an object below it: a character's model under the object that walks), or a system's
// `ray::Animator&` parameter; the object needs an Animator component in the Inspector. A clip is named as the mesh Inspector lists
// it ("Run"), by its file's name for a file with one clip ("Anim_Player_Run_01a"), as
// "<file>#<clip>" ("Characters/Hero.fbx#Run"), or chosen in the Inspector (a ray::ClipRef field).
#pragma once

#include "rayengine/ClipRef.h"
#include "rayengine/EngineComponents.generated.h"
#include "rayengine/Math.h"
#include "rayengine/detail/Api.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace ray
{
    // Body parts a layer plays on (Animator::SetMask), for a humanoid (its file's Inspector, Humanoid,
    // says which bone is each part); combine them with |.
    enum class BodyMask : uint32_t
    {
        // The spine and everything above it: chest, arms, neck, head.
        UpperBody = 1,
        // The hips and legs.
        LowerBody = 2,
        // The neck and head.
        Head = 4,
        // The left shoulder (or upper arm) and everything below it, hand and fingers.
        LeftArm = 8,
        // The right shoulder (or upper arm) and everything below it.
        RightArm = 16,
        // Both arms.
        Arms = LeftArm | RightArm,
    };
    // Both masks' body parts.
    inline BodyMask operator|(BodyMask a, BodyMask b) { return BodyMask(uint32_t(a) | uint32_t(b)); }

    // How far an Animator's clip travelled in the last frame (Animator::RootMotion).
    struct RootMotion
    {
        // Metres along the ground, in the world (up is always 0).
        Vec3 move;
        // Degrees turned about up (positive: to the left, as Transform::Rotate(Vec3::Up(), ...) turns).
        float turnDegrees = 0.f;
    };

    // (Declared here, made below.)
    class AnimatorLayer;
    // (Declared here, made below.)
    struct Animator;
}

namespace ray::detail
{
    // What an Animator and each of its layers can be asked to do (ray::Animator, ray::AnimatorLayer).
    template <typename Self> class AnimatorCalls
    {
    public:
        // A layer's weight: 1 plays it fully on its bones, 0 not at all; reached over `seconds` (0 at
        // once). A layer starts at 1 the first time it plays something. (The base's is always 1.)
        void SetWeight(float weight, float seconds = 0.f) const
        {
            if (detail::g_api)
                detail::g_api->animatorWeight(detail::g_api->engine, CallObject(), CallLayer(), weight, seconds);
        }
        // A layer's weight now (the base: 1).
        float Weight() const { return State().weight; }
        // Lets go of a layer: its weight to 0 over `seconds`.
        void Stop(float seconds = 0.25f) const { SetWeight(0.f, seconds); }
        // The bones a layer plays on: these body parts of a humanoid (not one: none). Without a mask, the
        // whole body. False on the base.
        bool SetMask(BodyMask parts) const { return Mask(uint32_t(parts), nullptr); }
        // The bones a layer plays on: this bone ("mixamorig:Spine") and everything below it, on any
        // skeleton (a skeleton without it: the Console says so once, and the layer plays on none of its
        // bones). False on the base (layer 0), which always plays on every bone.
        bool SetMask(const char* bone) const { return Mask(0, bone); }
        // Both: these body parts, and this bone with everything below it.
        bool SetMask(BodyMask parts, const char* bone) const { return Mask(uint32_t(parts), bone); }

        // Plays `clip` from its start, at once. Already playing it: nothing changes (so calling it every
        // frame is fine). False (with a Console message) if no clip has that name.
        bool Play(const char* clip) const { return Change(clip, nullptr, 0.f); }
        // The same, with a clip chosen in the Inspector (a ray::ClipRef field).
        bool Play(const ClipRef& clip) const { return Change(nullptr, clip.guid, 0.f); }
        // Plays `clip` from its start, fading over from what plays now in `seconds` (0.2 to 0.3 suits a
        // walk turning into a run). Already playing it: nothing changes.
        bool CrossFade(const char* clip, float seconds) const { return Change(clip, nullptr, seconds); }
        // The same, with a clip chosen in the Inspector.
        bool CrossFade(const ClipRef& clip, float seconds) const { return Change(nullptr, clip.guid, seconds); }

        // One clip of a blend: the clip, and the value at which it plays alone.
        struct BlendClip
        {
            // The clip's name.
            const char* clip = nullptr;
            // The value at which it plays alone.
            float at = 0.f;
        };
        // Plays several clips blended by `value`: between two clips' `at`, the two mixed (half way:
        // half each), each at the same point of its cycle so feet stay in step; below the lowest or
        // above the highest, that clip alone. The usual use: by speed, every frame:
        //     animator.Blend({ { "Idle", 0.f }, { "Walk", 1.5f }, { "Run", 5.f } }, speed);
        // Called again with the same clips, only the value changes; with other clips (or after Play),
        // it fades over in `fadeSeconds`. `valueSeconds` above 0 eases the value: it gets 95% of the way
        // to a new one in that time, so the mix stays smooth even when the value jumps (a key pressed).
        // False if a clip isn't found (the others still play).
        bool Blend(std::initializer_list<BlendClip> clips, float value, float fadeSeconds = 0.25f, float valueSeconds = 0.f) const
        {
            if (!detail::g_api)
                return false;
            std::vector<const char*> names;
            std::vector<float> at;
            for (const BlendClip& c : clips)
            {
                names.push_back(c.clip);
                at.push_back(c.at);
            }
            return detail::g_api->animatorBlend(detail::g_api->engine, CallObject(), CallLayer(), names.data(), nullptr, at.data(),
                       static_cast<uint32_t>(names.size()), 0, value, 0.f, fadeSeconds, valueSeconds) != 0;
        }
        // One clip of a blend chosen in the Inspector, and the value at which it plays alone.
        struct BlendClipRef
        {
            // The clip, chosen in the Inspector.
            ClipRef clip;
            // The value at which it plays alone.
            float at = 0.f;
        };
        // Blend, with clips chosen in the Inspector (ray::ClipRef fields).
        bool Blend(std::initializer_list<BlendClipRef> clips, float value, float fadeSeconds = 0.25f, float valueSeconds = 0.f) const
        {
            if (!detail::g_api)
                return false;
            std::vector<uint64_t> guids;
            std::vector<float> at;
            for (const BlendClipRef& c : clips)
            {
                guids.push_back(c.clip.guid[0]);
                guids.push_back(c.clip.guid[1]);
                at.push_back(c.at);
            }
            return detail::g_api->animatorBlend(detail::g_api->engine, CallObject(), CallLayer(), nullptr, guids.data(), at.data(),
                       static_cast<uint32_t>(at.size()), 0, value, 0.f, fadeSeconds, valueSeconds) != 0;
        }

        // One clip of a 2D blend: the clip, and the point (x, y) at which it plays alone.
        struct BlendClip2D
        {
            // The clip's name.
            const char* clip = nullptr;
            // Where it plays alone: x.
            float x = 0.f;
            // Where it plays alone: y.
            float y = 0.f;
        };
        // Plays several clips blended by a point (x, y): each clip placed at a point, and the point
        // given mixes those around it (at a clip's own point, that clip alone; between, the nearest
        // mixed; each at the same point of its cycle). The usual use: walking in every direction, by
        // the velocity seen from the character (x how fast to its right, y how fast ahead), every frame:
        //     animator.Blend2D({ { "Idle", 0, 0 }, { "Walk", 0, 2 }, { "Back", 0, -2 },
        //                        { "Right", 2, 0 }, { "Left", -2, 0 } }, toRight, ahead);
        // Same rules as Blend: the same clips, only the point changes; others fade over in
        // `fadeSeconds`; `valueSeconds` eases the point. False if a clip isn't found.
        bool Blend2D(std::initializer_list<BlendClip2D> clips, float x, float y, float fadeSeconds = 0.25f, float valueSeconds = 0.f) const
        {
            if (!detail::g_api)
                return false;
            std::vector<const char*> names;
            std::vector<float> at;
            for (const BlendClip2D& c : clips)
            {
                names.push_back(c.clip);
                at.push_back(c.x);
                at.push_back(c.y);
            }
            return detail::g_api->animatorBlend(detail::g_api->engine, CallObject(), CallLayer(), names.data(), nullptr, at.data(),
                       static_cast<uint32_t>(names.size()), 1, x, y, fadeSeconds, valueSeconds) != 0;
        }
        // One clip of a 2D blend chosen in the Inspector, and the point at which it plays alone.
        struct BlendClipRef2D
        {
            // The clip, chosen in the Inspector.
            ClipRef clip;
            // Where it plays alone: x.
            float x = 0.f;
            // Where it plays alone: y.
            float y = 0.f;
        };
        // Blend2D, with clips chosen in the Inspector (ray::ClipRef fields).
        bool Blend2D(std::initializer_list<BlendClipRef2D> clips, float x, float y, float fadeSeconds = 0.25f, float valueSeconds = 0.f) const
        {
            if (!detail::g_api)
                return false;
            std::vector<uint64_t> guids;
            std::vector<float> at;
            for (const BlendClipRef2D& c : clips)
            {
                guids.push_back(c.clip.guid[0]);
                guids.push_back(c.clip.guid[1]);
                at.push_back(c.x);
                at.push_back(c.y);
            }
            return detail::g_api->animatorBlend(detail::g_api->engine, CallObject(), CallLayer(), nullptr, guids.data(), at.data(),
                       static_cast<uint32_t>(guids.size() / 2), 1, x, y, fadeSeconds, valueSeconds) != 0;
        }

        // How fast it plays, times the Animator's Speed in the Inspector: 1 as made, 0 paused, below 0
        // backwards.
        void SetSpeed(float speed) const { Set(0, speed); }
        // The speed SetSpeed last set (1 until then).
        float Speed() const { return State().speed; }
        // Jumps to `seconds` into what plays (a blend: into its cycle).
        void SetTime(float seconds) const { Set(1, seconds); }
        // How far into what plays, in seconds (a blend: into its cycle).
        float Time() const { return State().time; }
        // How long what plays is, in seconds (a blend: its cycle, its two clips' lengths blended).
        float Length() const { return State().length; }
        // Whether it's still going: a looping clip always; one that doesn't loop until its end. (A held
        // pose, Hold Pose in the Inspector, isn't playing.)
        bool IsPlaying() const { return State().playing != 0; }
        // The name of what plays (a blend: the clip that weighs most now); "" for nothing.
        std::string ClipName() const { return std::string(State().clip); }

        // How far the clip travelled along the ground last frame, and how far it turned (root motion: a
        // vault, a roll, a walk made moving forward). With the Animator's Root Motion set to Report Only
        // the character stays where it is and plays in place; move it by this yourself, through its
        // Character for walls and slopes:
        //     const ray::RootMotion step = animator.RootMotion();
        //     character.Move(step.move * (1.f / ray::Time::Delta()));
        // (With Move the Object, the engine already did; with Off, it's 0.) The base's travel only.
        ray::RootMotion RootMotion() const
        {
            float out[4] = {};
            if (detail::g_api)
                detail::g_api->animatorRootMotion(detail::g_api->engine, CallObject(), out);
            return { { out[0], out[1], out[2] }, out[3] };
        }

        // Whether the event `name` fired since last frame: its clip passed one of its moments named so
        // (set on the clip in its file's Inspector, under Animations: "Footstep" at 0.4 s). Ask every
        // frame; it's true on the one frame after it passed. A blend fires the events of the clip that
        // weighs most; a layer its own (on its layer, Layer(n)), while its weight is above 0.
        bool Fired(const char* name) const { return FiredCount(name) > 0; }
        // How many times it fired since last frame (more than once only when a frame skipped over
        // several, a very fast clip).
        int FiredCount(const char* name) const
        {
            return detail::g_api && name ? detail::g_api->animatorFired(detail::g_api->engine, CallObject(), CallLayer(), name) : 0;
        }

    private:
        bool Change(const char* name, const uint64_t* guid, float fade) const
        {
            return detail::g_api && detail::g_api->animatorPlay(detail::g_api->engine, CallObject(), CallLayer(), name, guid, fade) != 0;
        }
        void Set(int what, float value) const
        {
            if (detail::g_api)
                detail::g_api->animatorSet(detail::g_api->engine, CallObject(), CallLayer(), what, value);
        }
        bool Mask(uint32_t parts, const char* bone) const
        {
            return detail::g_api && detail::g_api->animatorMask(detail::g_api->engine, CallObject(), CallLayer(), parts, bone) != 0;
        }
        detail::AnimatorData State() const
        {
            detail::AnimatorData data{};
            if (detail::g_api)
                detail::g_api->animatorState(detail::g_api->engine, CallObject(), CallLayer(), &data);
            return data;
        }

        uint64_t CallObject() const { return static_cast<const Self*>(this)->AnimatorObject(); }
        uint32_t CallLayer() const { return static_cast<const Self*>(this)->AnimatorLayerIndex(); }
    };
}

#if defined(_MSC_VER)
#define RAY_DETAIL_EMPTY_BASES __declspec(empty_bases)
#else
#define RAY_DETAIL_EMPTY_BASES
#endif

namespace ray
{
    // An Animator component: its settings are fields (detail::AnimatorFields; read only while playing:
    // what it plays then is these calls'), and its calls play clips. Get it as any component:
    // `self.Get<ray::Animator>()`, `self.GetInChildren<ray::Animator>()`, or a system's `ray::Animator&`.
    struct RAY_DETAIL_EMPTY_BASES Animator : detail::AnimatorFields, detail::AnimatorCalls<Animator>
    {
        // Layer `index` (1 to 8) of this Animator: a clip played over the base on some bones (SetMask),
        // as much as its weight (SetWeight): waving or aiming with the upper body while the legs run.
        // It has Play, CrossFade, Blend, SetSpeed and the rest, as the base does. Layers are applied in
        // order, a higher one over a lower. Index 0 is the base itself.
        AnimatorLayer Layer(uint32_t index) const;
        // This layer's number (the base: 0).
        uint32_t LayerIndex() const { return 0; }

        // (For the calls: which object.)
        uint64_t AnimatorObject() const { return rayObject; }
        // (For the calls: which layer.)
        uint32_t AnimatorLayerIndex() const { return 0; }
    };
    // (The engine's: what Animator is, for Get<Animator>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(Animator*) { return &detail::AnimatorFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(Animator) == sizeof(detail::AnimatorFields), "an Animator is its fields, and calls");

    // One layer of an Animator (Animator::Layer): small, cheap to copy and to keep for the frame. Its
    // calls do nothing if the object has no Animator, or is gone.
    class AnimatorLayer : public detail::AnimatorCalls<AnimatorLayer>
    {
    public:
        // No Animator (not Valid).
        AnimatorLayer() = default;
        // Layer `layer` of the Animator on the object with this ID (Object::Id); 0 its base.
        AnimatorLayer(uint64_t object, uint32_t layer) : m_object(object), m_layer(layer) {}
        // Another layer of the same Animator.
        AnimatorLayer Layer(uint32_t index) const { return AnimatorLayer(m_object, index); }
        // This layer's number (0: the base).
        uint32_t LayerIndex() const { return m_layer; }
        // Whether there is an Animator here.
        bool Valid() const { return m_object != 0 && detail::g_api && detail::g_api->alive(detail::g_api->engine, m_object) != 0; }

        // (For the calls: which object.)
        uint64_t AnimatorObject() const { return m_object; }
        // (For the calls: which layer.)
        uint32_t AnimatorLayerIndex() const { return m_layer; }

    private:
        uint64_t m_object = 0;
        uint32_t m_layer = 0;
    };

    // (Animator::Layer, made here where AnimatorLayer is known.)
    inline AnimatorLayer Animator::Layer(uint32_t index) const { return AnimatorLayer(rayObject, index); }
}
