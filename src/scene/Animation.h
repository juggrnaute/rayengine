// RayEngine - the Animator (animation A2 and A3, docs/plans/animation.md): each frame, every
// Animated skinned mesh under an Animator gets its pose from what the Animator plays (a SkinPose:
// each bone's place in the mesh's space), which the skinning pass moves its vertices by. Bones are
// matched to a clip's by name, so a clip from a file of animations only plays on any character with
// the same skeleton. While playing, game code changes what plays (AnimatorPlayback): one clip, a
// cross-fade to another, or a blend of several by a value (walk to run by speed). No GPU, so it is
// covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/BlendShapes.h"
#include "assets/Humanoid.h"
#include "assets/MeshData.h"
#include "project/AssetMeta.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ray
{
    // A clip as it can be played: the clip and the skeleton of the file it came from (whose bones
    // its frames are in).
    struct ClipSource
    {
        const AnimationClip* clip = nullptr;
        const std::vector<Bone>* bones = nullptr;
        std::string file;                       // its file, Assets-relative (for messages)
        // Animation A5: its file's body parts (null: guessed from the bones' names).
        const HumanoidMap* humanoid = nullptr;
        // Animation A6b: its events, in the file's sidecar (null: none).
        const std::vector<MetaEvent>* events = nullptr;
    };

    // Where the Animator finds clips and skeletons (the viewer loads them from the project).
    struct AnimationSources
    {
        std::function<ClipSource(const std::string& clipGuid)> clip;
        // An Animated skinned mesh's skeleton (null for any other mesh, or if it can't be read).
        std::function<const std::vector<Bone>*(const Guid& mesh)> skeleton;
        // Animation A5: a skinned mesh's body parts (null, or no function: guessed from its bones' names).
        std::function<const HumanoidMap*(const Guid& mesh)> humanoid;
        // A skinned mesh's blend shapes' names (null, or no function: it has none).
        std::function<const std::vector<std::string>*(const Guid& mesh)> shapes;
    };

    // For each bone of `target`, the bone of `source` that drives it (-1: none, it keeps its rest
    // pose): the bone of the same name (FindBone: exactly, then ignoring case and a "mixamorig:"-style
    // prefix). The files' own roots (bone 0 of each, with no parent: the axis and unit conversion)
    // go together whatever they're called.
    std::vector<int32_t> MatchBones(const std::vector<Bone>& target, const std::vector<Bone>& source);

    // `target`'s pose at `time` seconds into `clip` (made on `source`'s bones), through `match`
    // (MatchBones): a matched bone takes the clip's transform, the others their rest.
    void SampleClipOnto(const AnimationClip& clip, const std::vector<Bone>& source, const std::vector<Bone>& target,
        const std::vector<int32_t>& match, float time, bool loop, std::vector<BoneTransform>& pose);

    // A 1D blend (AnimatorPlayback with several clips): the two entries `value` falls between and how
    // far from the first to the second (0 to 1). Below the first entry's `at`, the first alone; above
    // the last's, the last alone. Entries in any order.
    struct BlendPick
    {
        size_t first = 0;
        size_t second = 0;
        float t = 0.f;
    };
    BlendPick PickBlend(const std::vector<AnimatorPlayback::Entry>& entries, float value);

    // Animation A6d: how much each clip of a blend counts now (weights summing to 1, the heaviest
    // first, those that don't count left out): a 1D blend by PickBlend; a 2D blend by where (value,
    // valueY) falls among the clips' places (gradient bands: each clip weighs most at its own place,
    // falling to 0 at the others', so any layout works: forward, back, sideways, diagonals, an idle in
    // the middle). One clip: it alone.
    std::vector<std::pair<size_t, float>> BlendWeights(const AnimatorTrack& track);
    // The 2D weights alone, for (x, y) among `places`.
    std::vector<float> PlaneWeights(const std::vector<std::pair<float, float>>& places, float x, float y);

    // What an Animator plays when Play starts: its clip from the start (Play Clip) or held at its
    // moment (Hold Pose).
    AnimatorPlayback StartPlayback(const Animator& animator);

    // The Animator that poses `entity`'s meshes: the nearest on it or above it (null: none).
    flecs::entity AnimatorAbove(flecs::entity entity);

    // Animation A4: the skinned mesh whose skeleton a Socket follows: on the object the socket hangs
    // under, else the first below that object (depth first, the socket's own subtree left out); null if none.
    flecs::entity SocketMesh(flecs::entity socket, const AnimationSources& sources);

    // Animation A6b: the events in [`from`, `raw`] (seconds into a clip `length` long; `raw` the time
    // after a step, before wrapping round when `loop`; backwards when below `from`), added to `fired`;
    // `start`: one at `from` itself too (the clip just started).
    void FiredBetween(const std::vector<MetaEvent>& events, float length, float from, float raw, bool loop, bool start,
        std::vector<std::string>& fired);

    // Animation A6: each bone's weight (0 or 1) for a layer's mask: `parts` (ray::BodyMask's bits:
    // 1 upper body, 2 lower body, 4 head, 8 left arm, 16 right arm) of a humanoid, and `bone` with
    // everything below it; neither: every bone.
    std::vector<float> MaskWeights(const std::vector<Bone>& bones, const HumanoidMap& humanoid, uint32_t parts, const std::string& bone);

    // Animation A6c: where a pose stands on the ground: its root bone (a humanoid's hips, else the
    // skeleton's first bone) in the mesh's space, and the way it faces (radians about up, 0 along +Z,
    // positive towards +X; a humanoid's from its thighs, else the bone's Z axis).
    struct RootPlace
    {
        int32_t bone = -1;
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        float yaw = 0.f;
    };
    RootPlace RootPlaceOf(const std::vector<Bone>& bones, const HumanoidMap& humanoid, const std::vector<BoneTransform>& pose);

    // Animation A6c: every Animator set to Move the Object moves by its clip's travel this step: through
    // `moveCharacter` (the object's Character, or one above it: false if it has none in the physics),
    // else its Transform; and turns by its turn. After AnimationSystem::Update.
    void ApplyRootMotion(SceneWorld& world, const std::function<bool(flecs::entity, const donut::math::float3&)>& moveCharacter);

    class AnimationSystem
    {
    public:
        enum class Mode
        {
            Editing,    // outside Play: each Animator's Mode (Play Clip shows the rest pose unless Animate in Editor)
            Playing,    // Play (and a built game): each Animator's AnimatorPlayback, which game code changes
            Frozen,     // View > Debug > Measurements > Freeze Characters: every pose held as it is
        };

        // Moves every Animator on by `seconds` and gives each Animated skinned mesh under one its pose
        // (SkinPose); a skinned mesh with no Animator playing (none, switched off, no clip, the rest
        // pose while editing) loses its SkinPose and stands in its rest pose. A pose that hasn't
        // changed isn't written again (its version stays, so the GPU does nothing for it).
        void Update(SceneWorld& world, float seconds, Mode mode, const AnimationSources& sources);

        // Animation A4: puts every Socket on its bone (a BoneAttachment, from this frame's poses; a
        // mesh without one, its rest pose), after Update. A Socket switched off or removed lets go.
        void UpdateSockets(SceneWorld& world, const AnimationSources& sources);

        // Animation A6b: while editing, every Animator playing `clip` shows it held at `time` (a clip's
        // timeline scrubbed in its file's Inspector); "" none.
        void SetPreview(const std::string& clip, float time)
        {
            m_previewClip = clip;
            m_previewTime = time;
        }

        // Play started or stopped: every Animator from its start, and what was matched forgotten;
        // `removePlayback` (stopped): the AnimatorPlaybacks game code changed taken off `world`.
        void Reset(SceneWorld& world, bool removePlayback = true);
        // What was matched forgotten (meshes or clips loaded again: the skeletons may be new).
        void ForgetMatches();

        // Notes for the Console, each said once: a clip that can't be found, a skeleton with bones
        // the clip doesn't move.
        std::vector<std::string> TakeMessages() { return std::move(m_messages); }

        struct Stats
        {
            size_t animators = 0;       // Animators in the scene
            size_t posed = 0;           // skinned meshes with a pose
            size_t changed = 0;         // poses that changed this frame (what the GPU skins)
            size_t sockets = 0;         // Sockets on a bone
        };
        [[nodiscard]] const Stats& LastStats() const { return m_stats; }

    private:
        // A pose made from what an Animator plays now (one clip, or a blend), on `skeleton`; false if
        // none of its clips can be found.
        bool Sample(const AnimatorTrack& playback, const std::vector<Bone>& skeleton, const HumanoidMap* humanoid,
            const std::string& meshName, const AnimationSources& sources, std::vector<BoneTransform>& pose);
        // One clip at `time` on `skeleton`: by its bones' names, or through the body parts when both
        // are humanoids of different rigs (A5).
        void SampleOne(const ClipSource& clip, const std::vector<Bone>& skeleton, const HumanoidMap* humanoid,
            const std::string& meshName, float time, bool loop, std::vector<BoneTransform>& pose);
        const std::vector<int32_t>& Match(const std::vector<Bone>& target, const ClipSource& clip, const std::string& meshName);
        // The blend shapes a track's clips move, on a mesh's `names`: each one's weight (0 for the others)
        // and, in `moved`, which its clips have.
        void SampleTrackShapes(const AnimatorTrack& track, const std::vector<std::string>& names, const AnimationSources& sources,
            std::vector<float>& weights, std::vector<uint8_t>& moved);
        // Every mesh with blend shapes given its weights this frame (ShapeWeights): what its clips made
        // plus the nearest BlendShapes on it or above it. Written only when they change.
        void UpdateShapes(SceneWorld& world, const AnimationSources& sources);
        const ShapeNames& Names(const std::vector<std::string>& names);
        const HumanoidMap& Guessed(const std::vector<Bone>& bones);
        // A track moved on by `seconds` (times its own speed): wrapped round when looping, else held at its
        // ends; with `events`, the events its clip passed listed in its `fired` (A6b).
        static void Advance(AnimatorTrack& track, float seconds, const AnimationSources& sources, bool events = true);
        // A6c: the base pose (m_pose) put in place, its travel taken out; with `owner`, how far it went
        // this step written to the owner's AnimatorPlayback (from `mesh`'s place).
        void TakeRootMotion(const AnimatorTrack& track, const std::vector<Bone>& skeleton, const HumanoidMap* humanoid,
            const std::string& meshName, const AnimationSources& sources, flecs::entity owner, flecs::entity mesh);
        // A layer's mask on a skeleton (A6), each bone's weight 0 or 1; made once per skeleton and mask.
        const std::vector<float>& Mask(const std::vector<Bone>& skeleton, const HumanoidMap* humanoid, const AnimatorLayer& layer,
            const std::string& meshName);
        void Say(const std::string& note);
        const std::vector<donut::math::affine3>& RestToMesh(const std::vector<Bone>& bones);

        // One track's fade on a mesh (the base, or a layer).
        struct Fade
        {
            std::vector<BoneTransform> local;   // the track's pose last made, each bone relative to its parent
            uint64_t change = 0;                // the track's change it fades from
            std::vector<BoneTransform> from;    // the pose it fades from
            float faded = 0.f;                  // seconds into the fade
            float fadeLength = 0.f;
            std::vector<float> shapes;          // its blend shapes' weights last made, and those it fades from
            std::vector<float> fromShapes;
        };
        struct Last
        {
            std::string key;                    // what the pose was made from (holding still: the same)
            const void* skeleton = nullptr;
            Fade base;
            std::vector<Fade> layers;
            std::vector<float> shapes;          // the blend shapes' weights its clips make
        };
        std::unordered_map<flecs::entity_t, float> m_clock;   // editing, Animate in Editor: seconds into the clip
        std::unordered_map<flecs::entity_t, Last> m_last;     // by mesh entity
        std::map<std::pair<const void*, const void*>, std::vector<int32_t>> m_matches;   // (target, source) skeletons
        struct Plan
        {
            HumanoidMap target, source;     // the maps it was made from (a choice changed: made again)
            bool made = false;
            bool retarget = false;
            Retargeting retargeting;
        };
        std::map<std::pair<const void*, const void*>, Plan> m_plans;     // (target, source) skeletons: A5
        std::map<const void*, HumanoidMap> m_guessed;                     // by skeleton
        std::vector<BoneTransform> m_sourcePose;                          // (reused)
        std::vector<BoneTransform> m_layerPose;                           // (reused)
        std::vector<BoneTransform> m_rootPose;                            // (reused)
        std::map<std::pair<const void*, std::string>, std::vector<float>> m_masks;   // (skeleton, mask): A6
        std::map<const void*, ShapeNames> m_shapeNames;       // by a mesh's list of names
        std::map<std::pair<const void*, const void*>, std::vector<int>> m_shapeMatches;   // (names, clip): each of the clip's, on the mesh
        std::vector<float> m_shapes, m_clipShapes;            // (reused)
        std::vector<uint8_t> m_shapesMoved;
        std::map<std::string, bool> m_said;                   // messages already given
        std::vector<std::string> m_messages;
        std::vector<BoneTransform> m_pose, m_other;           // (reused)
        std::map<const void*, std::vector<donut::math::affine3>> m_rest;   // each skeleton's rest pose, bone to mesh
        uint64_t m_version = 0;
        Stats m_stats;
        std::string m_previewClip;
        float m_previewTime = 0.f;
    };
}
