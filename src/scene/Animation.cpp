// RayEngine - the Animator.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/Animation.h"

#include "assets/Skeleton.h"
#include "scene/Components.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <unordered_set>

using namespace donut::math;

namespace ray
{
    namespace
    {
        std::string MeshName(flecs::entity entity)
        {
            const Name* name = entity.try_get<Name>();
            return name && !name->value.empty() ? name->value : std::string("an object");
        }

        // A float's exact bits, for keys (the same pose: the same numbers).
        std::string Bits(float value)
        {
            uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return std::to_string(bits);
        }

        float Duration(const ClipSource& clip)
        {
            return clip.clip ? clip.clip->Duration() : 0.f;
        }
    }

    std::vector<int32_t> MatchBones(const std::vector<Bone>& target, const std::vector<Bone>& source)
    {
        std::vector<int32_t> match(target.size(), -1);
        for (size_t b = 0; b < target.size(); ++b)
        {
            if (b == 0 && target[0].parent < 0 && !source.empty() && source[0].parent < 0)
            {
                match[0] = 0;   // (the files' roots: whatever each file calls it)
                continue;
            }
            const int found = FindBone(source, target[b].name);
            match[b] = found > 0 || (found == 0 && source[0].parent >= 0) ? found : -1;   // (not the other file's root)
        }
        return match;
    }

    void SampleClipOnto(const AnimationClip& clip, const std::vector<Bone>& source, const std::vector<Bone>& target,
        const std::vector<int32_t>& match, float time, bool loop, std::vector<BoneTransform>& pose)
    {
        thread_local std::vector<BoneTransform> sourcePose;
        SampleClip(clip, source.size(), time, loop, sourcePose);
        pose.resize(target.size());
        for (size_t b = 0; b < target.size(); ++b)
        {
            const int32_t from = b < match.size() ? match[b] : -1;
            pose[b] = from >= 0 && size_t(from) < sourcePose.size() ? sourcePose[size_t(from)] : target[b].rest;
        }
    }

    BlendPick PickBlend(const std::vector<AnimatorPlayback::Entry>& entries, float value)
    {
        BlendPick pick;
        if (entries.empty())
            return pick;
        // (In order along the line, whatever order they were given in.)
        std::vector<size_t> order(entries.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return entries[a].at < entries[b].at; });
        if (value <= entries[order.front()].at)
        {
            pick.first = pick.second = order.front();
            return pick;
        }
        if (value >= entries[order.back()].at)
        {
            pick.first = pick.second = order.back();
            return pick;
        }
        for (size_t i = 0; i + 1 < order.size(); ++i)
        {
            const AnimatorPlayback::Entry& a = entries[order[i]];
            const AnimatorPlayback::Entry& b = entries[order[i + 1]];
            if (value >= a.at && value <= b.at)
            {
                pick.first = order[i];
                pick.second = order[i + 1];
                pick.t = b.at > a.at ? (value - a.at) / (b.at - a.at) : 0.f;
                return pick;
            }
        }
        return pick;
    }

    std::vector<float> PlaneWeights(const std::vector<std::pair<float, float>>& places, float x, float y)
    {
        // Gradient bands: for each clip, how far (x, y) is from its place towards each other clip's
        // (0 at its own, 1 at the other's), and its weight 1 less the farthest of those, at least 0.
        std::vector<float> weights(places.size(), 0.f);
        float total = 0.f;
        for (size_t i = 0; i < places.size(); ++i)
        {
            float h = 1.f;
            for (size_t j = 0; j < places.size(); ++j)
            {
                if (j == i)
                    continue;
                const float dx = places[j].first - places[i].first, dy = places[j].second - places[i].second;
                const float dd = dx * dx + dy * dy;
                if (dd < 1e-12f)
                    continue;   // (two clips at one place: each counts there)
                const float t = ((x - places[i].first) * dx + (y - places[i].second) * dy) / dd;
                h = std::min(h, 1.f - t);
            }
            weights[i] = std::max(h, 0.f);
            total += weights[i];
        }
        if (total > 1e-8f)
            for (float& w : weights)
                w /= total;
        else if (!places.empty())
        {
            // (Nowhere any band reaches: the nearest clip alone.)
            size_t nearest = 0;
            float best = 1e30f;
            for (size_t i = 0; i < places.size(); ++i)
            {
                const float dx = x - places[i].first, dy = y - places[i].second;
                if (dx * dx + dy * dy < best)
                {
                    best = dx * dx + dy * dy;
                    nearest = i;
                }
            }
            weights[nearest] = 1.f;
        }
        return weights;
    }

    std::vector<std::pair<size_t, float>> BlendWeights(const AnimatorTrack& track)
    {
        std::vector<std::pair<size_t, float>> out;
        if (track.clips.empty())
            return out;
        if (track.clips.size() == 1)
            return { { 0, 1.f } };
        if (!track.twoD)
        {
            const BlendPick pick = PickBlend(track.clips, track.value);
            if (pick.first == pick.second || pick.t <= 0.f)
                return { { pick.first, 1.f } };
            if (pick.t >= 1.f)
                return { { pick.second, 1.f } };
            out = { { pick.first, 1.f - pick.t }, { pick.second, pick.t } };
        }
        else
        {
            std::vector<std::pair<float, float>> places;
            for (const AnimatorTrack::Entry& entry : track.clips)
                places.push_back({ entry.at, entry.atY });
            const std::vector<float> weights = PlaneWeights(places, track.value, track.valueY);
            float total = 0.f;
            for (size_t i = 0; i < weights.size(); ++i)
                if (weights[i] > 1e-4f)
                {
                    out.push_back({ i, weights[i] });
                    total += weights[i];
                }
            for (auto& [i, w] : out)
                w /= total;
        }
        std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        return out;
    }

    AnimatorPlayback StartPlayback(const Animator& animator)
    {
        AnimatorPlayback playback;
        if (!animator.clip.empty())
            playback.clips.push_back({ animator.clip, 0.f });
        playback.loop = animator.loop;
        playback.hold = animator.mode == Animator::Mode::HoldPose;
        playback.time = playback.hold ? animator.moment : 0.f;
        return playback;
    }

    flecs::entity AnimatorAbove(flecs::entity entity)
    {
        for (flecs::entity e = entity; e; e = SceneWorld::ParentOf(e))
            if (const Animator* found = e.try_get<Animator>(); found && found->present)
                return e;
        return {};
    }

    void AnimationSystem::Reset(SceneWorld& world, bool removePlayback)
    {
        if (removePlayback)
            world.World().remove_all<AnimatorPlayback>();
        m_clock.clear();
        m_last.clear();
        m_matches.clear();
        m_plans.clear();
    }

    void AnimationSystem::ForgetMatches()
    {
        m_matches.clear();
        m_plans.clear();
        m_guessed.clear();
        m_masks.clear();
        m_rest.clear();
        m_shapeNames.clear();
        m_shapeMatches.clear();
        m_last.clear();   // (the poses are made again from the new skeletons)
    }

    void AnimationSystem::Say(const std::string& note)
    {
        if (!m_said[note])
        {
            m_said[note] = true;
            m_messages.push_back(note);
        }
    }

    const std::vector<int32_t>& AnimationSystem::Match(const std::vector<Bone>& target, const ClipSource& clip, const std::string& meshName)
    {
        std::vector<int32_t>& match = m_matches[{ &target, clip.bones }];
        if (match.size() == target.size())
            return match;
        match = MatchBones(target, *clip.bones);
        const size_t matched = size_t(std::count_if(match.begin(), match.end(), [](int32_t m) { return m >= 0; }));
        // (Bones of the skeleton the clip doesn't move: said once, so a twisted character can be explained.)
        if (matched < match.size())
        {
            std::string missing;
            size_t listed = 0;
            for (size_t b = 0; b < match.size(); ++b)
                if (match[b] < 0 && listed++ < 6)
                    missing += (missing.empty() ? "" : ", ") + target[b].name;
            if (match.size() - matched > 6)
                missing += ", ...";
            Say("Animator: clip " + clip.clip->name + " (" + clip.file + ") moves " + std::to_string(matched) + " of the "
                + std::to_string(match.size()) + " bones of " + meshName + "; the others keep their rest pose (" + missing + ")"
                + (matched <= 1 ? ". None of its bones' names match: is it made for another skeleton?" : "."));
        }
        return match;
    }

    void FiredBetween(const std::vector<MetaEvent>& events, float length, float from, float raw, bool loop, bool start,
        std::vector<std::string>& fired)
    {
        // The stretch of the clip the step crossed (seconds into it, `from` to `raw` before wrapping
        // round), each event in it fired once; an event at the very start too when the clip has just
        // started. One time round at most: a step longer than the clip fires each event once.
        if (events.empty() || !(length > 0.f) || !std::isfinite(raw))
            return;
        auto inside = [&](float t, float a, float b, bool withA) { return (withA ? t >= a : t > a) && t <= b; };
        for (const MetaEvent& event : events)
        {
            const float t = event.time;
            bool hit = false;
            if (raw >= from)
            {
                if (!loop || raw <= length)
                    hit = inside(t, from, std::min(raw, length), start);
                else
                    hit = inside(t, from, length, start) || inside(t, 0.f, raw - length * std::floor(raw / length), true)
                        || raw - from >= length;
            }
            else
            {
                // (Backwards: the same stretch the other way.)
                if (!loop || raw >= 0.f)
                    hit = (t < from || (start && t == from)) && t >= std::max(raw, 0.f);
                else
                {
                    const float wrapped = raw - length * std::floor(raw / length);
                    hit = (t < from && t >= 0.f) || (t >= wrapped && t <= length) || from - raw >= length;
                }
            }
            if (hit)
                fired.push_back(event.name);
        }
    }

    void AnimationSystem::Advance(AnimatorTrack& playback, float seconds, const AnimationSources& sources, bool events)
    {
        playback.fired.clear();
        const bool start = playback.firedChange != playback.change;
        playback.firedChange = playback.change;
        playback.stepFrom = playback.stepRaw = playback.time;
        if (!playback.hold && !playback.clips.empty())
        {
            const float step = seconds * playback.speed;
            if (playback.clips.size() == 1)
            {
                const ClipSource clip = sources.clip ? sources.clip(playback.clips[0].clip) : ClipSource();
                const float duration = Duration(clip);
                const float from = playback.time;
                playback.time += step;
                const float raw = playback.time;
                playback.stepFrom = from;
                playback.stepRaw = raw;
                if (!playback.loop)
                    playback.time = std::clamp(playback.time, 0.f, duration);
                else if (duration > 0.f)
                {
                    playback.time = std::fmod(playback.time, duration);
                    if (playback.time < 0.f)
                        playback.time += duration;
                }
                if (events && clip.events && (step != 0.f || start))
                    FiredBetween(*clip.events, duration, from, raw, playback.loop, start, playback.fired);
            }
            else
            {
                // (A6d: the values eased towards game code's, over its smoothing time.)
                if (playback.valueSeconds > 0.f && seconds > 0.f)
                {
                    // (Most of the way, 95%, in valueSeconds; the rest after, never overshooting.)
                    const float keep = std::exp(-3.f * seconds / playback.valueSeconds);
                    playback.value = playback.targetValue + (playback.value - playback.targetValue) * keep;
                    playback.valueY = playback.targetValueY + (playback.valueY - playback.targetValueY) * keep;
                }
                // (A blend's cycle lasts as long as its clips' lengths, blended by their weights.)
                const std::vector<std::pair<size_t, float>> weights = BlendWeights(playback);
                float cycle = 0.f;
                for (const auto& [i, w] : weights)
                    cycle += w * (sources.clip ? Duration(sources.clip(playback.clips[i].clip)) : 0.f);
                const float from = playback.time;
                if (cycle > 0.f)
                    playback.time += step / cycle;
                const float raw = playback.time;
                playback.stepFrom = from;
                playback.stepRaw = raw;
                if (!playback.loop)
                    playback.time = std::clamp(playback.time, 0.f, 1.f);
                else
                {
                    playback.time = std::fmod(playback.time, 1.f);
                    if (playback.time < 0.f)
                        playback.time += 1.f;
                }
                // (The events of the clip that weighs most, at the same point of its cycle: a walk and a
                // run blended give one set of footsteps, not two.)
                const ClipSource most = !weights.empty() && sources.clip ? sources.clip(playback.clips[weights[0].first].clip) : ClipSource();
                const float length = Duration(most);
                if (events && most.events && length > 0.f && (raw != from || start))
                    FiredBetween(*most.events, length, from * length, raw * length, playback.loop, start, playback.fired);
            }
        }
        if (!std::isfinite(playback.time))
            playback.time = 0.f;
    }

    RootPlace RootPlaceOf(const std::vector<Bone>& bones, const HumanoidMap& humanoid, const std::vector<BoneTransform>& pose)
    {
        RootPlace place;
        if (bones.empty())
            return place;
        thread_local std::vector<affine3> now;
        PoseToMesh(bones, pose, now);
        float3 forward;
        if (humanoid.IsHumanoid())
        {
            place.bone = humanoid[HumanPart::Hips];
            // (Facing: across from the right thigh to the left, turned a quarter about up.)
            const float3 across = now[size_t(humanoid[HumanPart::LeftUpperLeg])].m_translation
                - now[size_t(humanoid[HumanPart::RightUpperLeg])].m_translation;
            forward = cross(across, float3(0.f, 1.f, 0.f));
        }
        else
        {
            place.bone = 0;
            forward = now[0].m_linear.row2;
        }
        place.position = now[size_t(place.bone)].m_translation;
        place.yaw = std::abs(forward.x) + std::abs(forward.z) > 1e-8f ? std::atan2(forward.x, forward.z) : 0.f;
        return place;
    }

    void AnimationSystem::TakeRootMotion(const AnimatorTrack& track, const std::vector<Bone>& skeleton, const HumanoidMap* humanoid,
        const std::string& meshName, const AnimationSources& sources, flecs::entity owner, flecs::entity mesh)
    {
        const HumanoidMap& map = humanoid ? *humanoid : Guessed(skeleton);
        // The base track at another time (held at its ends, not wrapped).
        auto placeAt = [&](float time) {
            AnimatorTrack at = track;
            at.time = time;
            at.loop = false;
            if (!Sample(at, skeleton, humanoid, meshName, sources, m_rootPose))
                RestPose(skeleton, m_rootPose);
            return RootPlaceOf(skeleton, map, m_rootPose);
        };
        auto wrap = [](float angle) {
            while (angle > 3.14159265f)
                angle -= 6.2831853f;
            while (angle < -3.14159265f)
                angle += 6.2831853f;
            return angle;
        };
        const RootPlace start = placeAt(0.f);
        const RootPlace now = RootPlaceOf(skeleton, map, m_pose);
        if (now.bone < 0 || size_t(now.bone) >= m_pose.size())
            return;

        // In place: the root bone put back over where it started, along the ground, turned back as far
        // as it has turned (about up, through itself); its height and the rest of its motion stay.
        {
            const float turn = wrap(now.yaw - start.yaw);
            const float3 slide = float3(now.position.x - start.position.x, 0.f, now.position.z - start.position.z);
            thread_local std::vector<affine3> global;
            PoseToMesh(skeleton, m_pose, global);
            const size_t b = size_t(now.bone);
            affine3 back = affine3::identity();
            back.m_linear = BoneMatrix({ float3(0.f), float4(0.f, std::sin(-turn * 0.5f), 0.f, std::cos(-turn * 0.5f)), float3(1.f) }).m_linear;
            const affine3 there = translation(-now.position) * back * translation(now.position - slide);
            const affine3 moved = global[b] * there;
            const int32_t parent = skeleton[b].parent;
            const BoneTransform local = MatrixToBone(parent >= 0 ? moved * inverse(global[size_t(parent)]) : moved);
            m_pose[b].translation = local.translation;
            m_pose[b].rotation = local.rotation;
        }

        if (!owner)
            return;
        // How far it went this step: from where it was to where it is (round the end of a loop: to
        // the end, then from the start), along the ground, as seen from the way it faced at the
        // start; then into the world by the mesh's place (its turn and scale).
        const float length = track.clips.size() > 1 ? 1.f : [&] {
            const ClipSource clip = sources.clip ? sources.clip(track.clips[0].clip) : ClipSource();
            return clip.clip ? clip.clip->Duration() : 0.f;
        }();
        if (!(length > 0.f) || track.stepRaw == track.stepFrom)
            return;
        const RootPlace from = placeAt(std::clamp(track.stepFrom, 0.f, length));
        float3 move;
        float turn;
        if (!track.loop || (track.stepRaw >= 0.f && track.stepRaw <= length))
        {
            move = now.position - from.position;
            turn = wrap(now.yaw - from.yaw);
        }
        else
        {
            const RootPlace end = placeAt(length);
            const bool forwards = track.stepRaw > length;
            move = forwards ? (end.position - from.position) + (now.position - start.position)
                            : (start.position - from.position) + (now.position - end.position);
            turn = forwards ? wrap(end.yaw - from.yaw) + wrap(now.yaw - start.yaw) : wrap(start.yaw - from.yaw) + wrap(now.yaw - end.yaw);
        }
        move.y = 0.f;
        // (Seen from the way it faced at the start of the clip: turned back by how far it had turned.)
        const float facing = -wrap(from.yaw - start.yaw);
        move = float3(move.x * std::cos(facing) + move.z * std::sin(facing), 0.f, -move.x * std::sin(facing) + move.z * std::cos(facing));
        const WorldTransform* place = mesh.try_get<WorldTransform>();
        const float3 world = place ? move * place->value.m_linear : move;
        AnimatorPlayback& playback = owner.get_mut<AnimatorPlayback>();
        playback.rootMove = float3(world.x, 0.f, world.z);
        playback.rootTurn = turn * 57.2957795f;
    }

    void ApplyRootMotion(SceneWorld& world, const std::function<bool(flecs::entity, const float3&)>& moveCharacter)
    {
        std::vector<flecs::entity> owners;
        world.World().each([&](flecs::entity entity, const Animator& animator, const AnimatorPlayback& playback) {
            if (animator.present && animator.enabled && animator.rootMotion == Animator::RootMotion::MoveObject
                && (playback.rootMove.x != 0.f || playback.rootMove.z != 0.f || playback.rootTurn != 0.f) && world.InCurrentStage(entity))
                owners.push_back(entity);
        });
        for (flecs::entity owner : owners)
        {
            const AnimatorPlayback& playback = owner.get<AnimatorPlayback>();
            const float3 move = playback.rootMove;
            const float turn = playback.rootTurn;
            // Its Character, on it or an object above it, moves it (walls and slopes count); else its Transform.
            flecs::entity target = owner;
            for (flecs::entity e = owner; e; e = SceneWorld::ParentOf(e))
                if (const Character* character = e.try_get<Character>(); character && character->present)
                {
                    target = e;
                    break;
                }
            Transform transform = target.get<Transform>();
            const bool byCharacter = target.has<Character>() && moveCharacter && moveCharacter(target, move);
            const flecs::entity parent = SceneWorld::ParentOf(target);
            const WorldTransform* parentPlace = parent ? parent.try_get<WorldTransform>() : nullptr;
            if (!byCharacter)
                transform.position += parentPlace ? move * inverse(parentPlace->value.m_linear) : move;
            if (turn != 0.f)
            {
                const float half = turn * 3.14159265f / 360.f;
                const quat yaw(std::cos(half), 0.f, std::sin(half), 0.f);
                transform.rotation = normalize(yaw * transform.rotation);
            }
            world.SetTransform(target, transform);
        }
    }

    const HumanoidMap& AnimationSystem::Guessed(const std::vector<Bone>& bones)
    {
        auto [it, made] = m_guessed.try_emplace(&bones);
        if (made)
            it->second = GuessHumanoid(bones);
        return it->second;
    }

    void AnimationSystem::SampleOne(const ClipSource& clip, const std::vector<Bone>& skeleton, const HumanoidMap* humanoid,
        const std::string& meshName, float time, bool loop, std::vector<BoneTransform>& pose)
    {
        const HumanoidMap& target = humanoid ? *humanoid : Guessed(skeleton);
        const HumanoidMap& source = clip.humanoid ? *clip.humanoid : Guessed(*clip.bones);
        Plan& plan = m_plans[{ &skeleton, clip.bones }];
        if (!plan.made || !(plan.target == target) || !(plan.source == source))
        {
            plan.made = true;
            plan.target = target;
            plan.source = source;
            plan.retarget = target.IsHumanoid() && source.IsHumanoid() && !SameRig(skeleton, target, *clip.bones, source);
            plan.retargeting = plan.retarget ? MakeRetargeting(skeleton, target, *clip.bones, source) : Retargeting();
            if (plan.retarget)
            {
                char numbers[160];
                std::snprintf(numbers, sizeof(numbers), "its legs %.0f%% as long%s", plan.retargeting.scale * 100.f,
                    plan.retargeting.frameDegrees > 1.f ? ", the clip's file turned to match" : "");
                Say("Animator: clip " + clip.clip->name + " (" + clip.file + ") plays on " + meshName
                    + " through their humanoid body parts, as another rig (" + numbers + ").");
            }
            m_matches.erase({ &skeleton, clip.bones });
            // (A humanoid on one side only: said, as the name matching may not do.)
            if (target.IsHumanoid() != source.IsHumanoid())
            {
                const bool clipSide = !source.IsHumanoid();
                Say("Animator: " + (clipSide ? "clip " + clip.clip->name + "'s file (" + clip.file + ")" : meshName)
                    + " isn't recognised as a humanoid (no " + (clipSide ? source : target).MissingRequired()
                    + "), so the clip plays by bone names only. Pick the missing body parts' bones in its file's Inspector, under Humanoid.");
            }
        }
        if (plan.retarget)
        {
            SampleClip(*clip.clip, clip.bones->size(), time, loop, m_sourcePose);
            RetargetPose(plan.retargeting, skeleton, target, *clip.bones, source, m_sourcePose, pose);
            return;
        }
        SampleClipOnto(*clip.clip, *clip.bones, skeleton, Match(skeleton, clip, meshName), time, loop, pose);
    }

    bool AnimationSystem::Sample(const AnimatorTrack& playback, const std::vector<Bone>& skeleton, const HumanoidMap* humanoid,
        const std::string& meshName, const AnimationSources& sources, std::vector<BoneTransform>& pose)
    {
        if (playback.clips.empty() || !sources.clip)
            return false;
        auto find = [&](const std::string& guid) {
            ClipSource clip = sources.clip(guid);
            if (!clip.clip || !clip.bones)
                Say("Animator: no clip has GUID " + guid + " (its file deleted, or not imported yet?).");
            return clip;
        };
        if (playback.clips.size() == 1)
        {
            const ClipSource clip = find(playback.clips[0].clip);
            if (!clip.clip || !clip.bones)
                return false;
            SampleOne(clip, skeleton, humanoid, meshName, playback.time, playback.loop, pose);
            return true;
        }
        // A blend: the clips that count, each at the same point of its cycle, mixed by their weights
        // (the heaviest first; each next one by its share of what's mixed so far).
        const std::vector<std::pair<size_t, float>> weights = BlendWeights(playback);
        float mixed = 0.f;
        for (const auto& [index, weight] : weights)
        {
            const ClipSource clip = find(playback.clips[index].clip);
            if (!clip.clip || !clip.bones)
                return false;
            if (mixed <= 0.f)
            {
                SampleOne(clip, skeleton, humanoid, meshName, playback.time * Duration(clip), playback.loop, pose);
                mixed = weight;
                continue;
            }
            SampleOne(clip, skeleton, humanoid, meshName, playback.time * Duration(clip), playback.loop, m_other);
            mixed += weight;
            const float share = weight / mixed;
            for (size_t i = 0; i < pose.size() && i < m_other.size(); ++i)
                pose[i] = BlendBones(pose[i], m_other[i], share);
        }
        return mixed > 0.f;
    }

    void AnimationSystem::Update(SceneWorld& world, float seconds, Mode mode, const AnimationSources& sources)
    {
        m_stats = Stats();
        if (mode == Mode::Frozen)
        {
            // (Every pose held: nothing changes, nothing is skinned.)
            world.World().each([&](flecs::entity entity, const Animator& animator) {
                if (animator.present && world.InCurrentStage(entity))
                    ++m_stats.animators;
            });
            world.World().each([&](flecs::entity, const SkinPose&) { ++m_stats.posed; });
            return;
        }

        // Each Animator's playback this frame. While playing, its AnimatorPlayback (made from the
        // component the first time); while editing, made from the component every frame.
        std::vector<flecs::entity> animators;
        world.World().each([&](flecs::entity entity, const Animator& animator) {
            if (animator.present && world.InCurrentStage(entity))
                animators.push_back(entity);
        });
        m_stats.animators = animators.size();
        std::unordered_map<flecs::entity_t, AnimatorPlayback> plays;   // (none: the rest pose)
        for (flecs::entity entity : animators)
        {
            const Animator animator = entity.get<Animator>();
            if (!animator.enabled)
                continue;
            if (mode == Mode::Playing)
            {
                if (!entity.has<AnimatorPlayback>())
                    entity.set<AnimatorPlayback>(StartPlayback(animator));
                AnimatorPlayback& playback = entity.get_mut<AnimatorPlayback>();
                Advance(playback, seconds * animator.speed, sources);
                playback.rootMove = float3(0.f);
                playback.rootTurn = 0.f;
                for (AnimatorLayer& layer : playback.layers)
                {
                    Advance(layer, seconds * animator.speed, sources, layer.weight > 0.f || layer.targetWeight > 0.f);
                    // (Its weight towards where SetWeight sent it.)
                    if (layer.weightRate <= 0.f || !std::isfinite(layer.weightRate))
                        layer.weight = layer.targetWeight;
                    else if (layer.weight < layer.targetWeight)
                        layer.weight = std::min(layer.weight + seconds * layer.weightRate, layer.targetWeight);
                    else
                        layer.weight = std::max(layer.weight - seconds * layer.weightRate, layer.targetWeight);
                }
                if (!std::isfinite(playback.time))
                    playback.time = 0.f;
                plays[entity.id()] = playback;
                continue;
            }
            // Editing.
            if (animator.clip.empty())
                continue;
            AnimatorPlayback playback;
            playback.clips.push_back({ animator.clip, 0.f });
            playback.loop = animator.loop;
            if (!m_previewClip.empty() && animator.clip == m_previewClip)
            {
                // (A6b: the clip's timeline scrubbed in its file's Inspector: shown at that moment.)
                playback.hold = true;
                playback.time = m_previewTime;
            }
            else if (animator.mode == Animator::Mode::HoldPose)
            {
                playback.hold = true;
                playback.time = animator.moment;
            }
            else if (animator.animateInEditor)
            {
                float& clock = m_clock[entity.id()];
                clock += seconds * animator.speed;
                if (!std::isfinite(clock) || std::abs(clock) > 1.0e6f)
                    clock = 0.f;
                playback.time = clock;
            }
            else
                continue;   // (Play Clip: the rest pose until Play)
            plays[entity.id()] = playback;
        }

        // Every skinned mesh: the nearest Animator on it or above it. One that isn't Animated (drawn
        // still, bent into its Animator's held pose: A3) has that pose too, unmoving, for its sockets
        // (A4); the GPU doesn't skin it.
        struct Wanted
        {
            flecs::entity mesh;
            const std::vector<Bone>* skeleton = nullptr;
            const AnimatorPlayback* playback = nullptr;
            const HumanoidMap* humanoid = nullptr;
            flecs::entity owner;                // the Animator's object
            Animator::RootMotion rootMotion = Animator::RootMotion::Off;
        };
        std::vector<Wanted> wanted;
        std::vector<flecs::entity> resting;
        std::deque<AnimatorPlayback> stills;
        world.World().each([&](flecs::entity entity, const MeshAsset& mesh, const WorldTransform&) {
            if (!world.InCurrentStage(entity))
                return;
            const std::vector<Bone>* skeleton = sources.skeleton ? sources.skeleton(mesh.mesh) : nullptr;
            if (!skeleton || skeleton->empty())
                return;
            const HumanoidMap* humanoid = sources.humanoid ? sources.humanoid(mesh.mesh) : nullptr;
            const flecs::entity owner = AnimatorAbove(entity);
            if (!mesh.animated)
            {
                const Animator* animator = owner ? owner.try_get<Animator>() : nullptr;
                if (animator && animator->enabled && animator->mode == Animator::Mode::HoldPose && !animator->clip.empty())
                {
                    AnimatorPlayback& still = stills.emplace_back();
                    still.clips.push_back({ animator->clip, 0.f });
                    still.time = animator->moment;
                    still.loop = animator->loop;
                    still.hold = true;
                    wanted.push_back({ entity, skeleton, &still, humanoid, owner, Animator::RootMotion::Off });
                }
                else if (entity.has<SkinPose>())
                    resting.push_back(entity);
                return;
            }
            const auto play = owner && SceneWorld::ActiveInHierarchy(entity) ? plays.find(owner.id()) : plays.end();
            if (play == plays.end())
            {
                if (entity.has<SkinPose>())
                    resting.push_back(entity);
                return;
            }
            wanted.push_back({ entity, skeleton, &play->second, humanoid, owner, owner.get<Animator>().rootMotion });
        });
        for (flecs::entity entity : resting)
        {
            entity.remove<SkinPose>();
            m_last.erase(entity.id());
        }

        std::unordered_set<flecs::entity_t> rooted;   // (Animators whose travel this step is worked out)
        for (const Wanted& w : wanted)
        {
            const AnimatorPlayback& playback = *w.playback;
            Last& last = m_last[w.mesh.id()];
            // A new clip (game code's Play, CrossFade or Blend to others): fade from the pose it has.
            auto startFade = [&](Fade& fade, const AnimatorTrack& track) {
                if (mode == Mode::Playing && fade.change != track.change)
                {
                    fade.change = track.change;
                    fade.faded = 0.f;
                    fade.fadeLength = track.fade > 0.f && last.skeleton == w.skeleton && fade.local.size() == w.skeleton->size()
                        ? track.fade : 0.f;
                    if (fade.fadeLength > 0.f)
                    {
                        fade.from = fade.local;
                        fade.fromShapes = fade.shapes;
                    }
                }
            };
            startFade(last.base, playback);
            if (last.layers.size() < playback.layers.size())
                last.layers.resize(playback.layers.size());
            bool fading = last.base.faded < last.base.fadeLength;
            for (size_t l = 0; l < playback.layers.size(); ++l)
            {
                startFade(last.layers[l], playback.layers[l]);
                fading = fading || (playback.layers[l].weight > 0.f && last.layers[l].faded < last.layers[l].fadeLength);
            }
            std::string key;
            auto keyOf = [&](const AnimatorTrack& track) {
                for (const AnimatorTrack::Entry& entry : track.clips)
                    key += entry.clip + "@" + Bits(entry.at) + ",";
                key += "|" + Bits(track.time) + "|" + Bits(track.clips.size() > 1 ? track.value : 0.f) + "|"
                    + Bits(track.clips.size() > 1 && track.twoD ? track.valueY : 0.f) + (track.loop ? "|loop" : "|once");
            };
            keyOf(playback);
            key += w.rootMotion != Animator::RootMotion::Off ? "|rooted" : "";
            for (const AnimatorLayer& layer : playback.layers)
                if (layer.weight > 0.f && !layer.clips.empty())
                {
                    key += "#" + Bits(layer.weight) + "/" + std::to_string(layer.maskParts) + "/" + layer.maskBone + ":";
                    keyOf(layer);
                }
            const SkinPose* existing = w.mesh.try_get<SkinPose>();
            ++m_stats.posed;
            if (existing && !fading && last.key == key && last.skeleton == w.skeleton)
                continue;   // (holding still)
            if (!Sample(playback, *w.skeleton, w.humanoid, MeshName(w.mesh), sources, m_pose))
            {
                if (existing)
                    w.mesh.remove<SkinPose>();
                m_last.erase(w.mesh.id());
                --m_stats.posed;
                continue;
            }
            // (A track's own fade: from the pose it showed to the new one, smoothly.)
            auto applyFade = [&](Fade& fade, std::vector<BoneTransform>& pose) {
                if (fade.faded < fade.fadeLength)
                {
                    const float t = std::clamp(fade.faded / fade.fadeLength, 0.f, 1.f);
                    const float smooth = t * t * (3.f - 2.f * t);
                    for (size_t b = 0; b < pose.size() && b < fade.from.size(); ++b)
                        pose[b] = BlendBones(fade.from[b], pose[b], smooth);
                    fade.faded += seconds;
                }
                fade.local = pose;
            };
            // Animation A6c: the clip's own travel taken out of the pose (in place), and while playing, how
            // far it went this step, for the Animator's object (the first of its meshes says).
            if (w.rootMotion != Animator::RootMotion::Off && !playback.hold && !playback.clips.empty())
                TakeRootMotion(playback, *w.skeleton, w.humanoid, MeshName(w.mesh), sources, mode == Mode::Playing && rooted.insert(w.owner.id()).second
                    ? w.owner : flecs::entity(), w.mesh);
            // Its blend shapes, from the same clips.
            const std::vector<std::string>* names = sources.shapes ? sources.shapes(w.mesh.get<MeshAsset>().mesh) : nullptr;
            auto fadeShapes = [&](Fade& fade, std::vector<float>& weights) {
                if (fade.faded < fade.fadeLength && fade.fromShapes.size() == weights.size())
                {
                    const float t = std::clamp(fade.faded / fade.fadeLength, 0.f, 1.f);
                    const float smooth = t * t * (3.f - 2.f * t);
                    for (size_t s = 0; s < weights.size(); ++s)
                        weights[s] = fade.fromShapes[s] + (weights[s] - fade.fromShapes[s]) * smooth;
                }
                fade.shapes = weights;
            };
            last.shapes.clear();
            if (names && !names->empty())
            {
                SampleTrackShapes(playback, *names, sources, last.shapes, m_shapesMoved);
                fadeShapes(last.base, last.shapes);
            }
            applyFade(last.base, m_pose);
            // Animation A6: the layers over it, in order, each on its mask's bones by its weight.
            for (size_t l = 0; l < playback.layers.size(); ++l)
            {
                const AnimatorLayer& layer = playback.layers[l];
                if (!(layer.weight > 0.f) || layer.clips.empty())
                    continue;
                if (!Sample(layer, *w.skeleton, w.humanoid, MeshName(w.mesh), sources, m_layerPose))
                    continue;
                const std::vector<float>& mask = Mask(*w.skeleton, w.humanoid, layer, MeshName(w.mesh));
                if (!last.shapes.empty())
                {
                    // (A layer moves the face when it plays on the head: over the shapes its clips have.)
                    const HumanoidMap& human = w.humanoid ? *w.humanoid : Guessed(*w.skeleton);
                    const int32_t head = human[HumanPart::Head];
                    const bool masked = layer.maskParts != 0 || !layer.maskBone.empty();
                    const float share = !masked ? 1.f : head >= 0 && size_t(head) < mask.size() ? mask[size_t(head)] : 0.f;
                    SampleTrackShapes(layer, *names, sources, m_shapes, m_shapesMoved);
                    fadeShapes(last.layers[l], m_shapes);
                    for (size_t s = 0; s < m_shapes.size(); ++s)
                        if (m_shapesMoved[s])
                            last.shapes[s] += (m_shapes[s] - last.shapes[s]) * std::min(layer.weight, 1.f) * share;
                }
                applyFade(last.layers[l], m_layerPose);
                for (size_t b = 0; b < m_pose.size() && b < m_layerPose.size() && b < mask.size(); ++b)
                    if (mask[b] > 0.f)
                        m_pose[b] = BlendBones(m_pose[b], m_layerPose[b], std::min(layer.weight, 1.f) * mask[b]);
            }
            SkinPose pose;
            PoseToMesh(*w.skeleton, m_pose, pose.boneToMesh);
            pose.version = ++m_version;
            w.mesh.set<SkinPose>(std::move(pose));
            last.key = fading ? std::string() : key;   // (mid-fade: made again next frame)
            last.skeleton = w.skeleton;
            ++m_stats.changed;
        }
        UpdateShapes(world, sources);
    }

    const ShapeNames& AnimationSystem::Names(const std::vector<std::string>& names)
    {
        const auto [it, made] = m_shapeNames.try_emplace(&names);
        if (made)
            it->second = ShapeNames(names);
        return it->second;
    }

    void AnimationSystem::SampleTrackShapes(const AnimatorTrack& track, const std::vector<std::string>& names,
        const AnimationSources& sources, std::vector<float>& weights, std::vector<uint8_t>& moved)
    {
        weights.assign(names.size(), 0.f);
        moved.assign(names.size(), 0);
        auto add = [&](const std::string& guid, float share, bool blend) {
            const ClipSource clip = sources.clip ? sources.clip(guid) : ClipSource();
            if (!clip.clip || clip.clip->shapes.empty())
                return;
            const auto [match, made] = m_shapeMatches.try_emplace({ &names, clip.clip });
            if (made)
                for (const std::string& shape : clip.clip->shapes)
                    match->second.push_back(Names(names).Find(shape));
            SampleShapes(*clip.clip, blend ? track.time * Duration(clip) : track.time, track.loop, m_clipShapes);
            for (size_t s = 0; s < m_clipShapes.size() && s < match->second.size(); ++s)
                if (const int at = match->second[s]; at >= 0)
                {
                    weights[size_t(at)] += m_clipShapes[s] * share;
                    moved[size_t(at)] = 1;
                }
        };
        if (track.clips.size() == 1)
            add(track.clips[0].clip, 1.f, false);
        else if (!track.clips.empty())
            for (const auto& [index, weight] : BlendWeights(track))
                add(track.clips[index].clip, weight, true);
    }

    void AnimationSystem::UpdateShapes(SceneWorld& world, const AnimationSources& sources)
    {
        if (!sources.shapes)
            return;
        std::vector<std::pair<flecs::entity, const std::vector<std::string>*>> meshes;
        std::vector<flecs::entity> without;
        world.World().each([&](flecs::entity entity, const MeshAsset& mesh, const WorldTransform&) {
            if (!world.InCurrentStage(entity))
                return;
            const std::vector<std::string>* names = mesh.animated ? sources.shapes(mesh.mesh) : nullptr;
            if (names && !names->empty())
                meshes.push_back({ entity, names });
            else if (entity.has<ShapeWeights>())
                without.push_back(entity);
        });
        for (flecs::entity entity : without)
            entity.remove<ShapeWeights>();
        for (const auto& [entity, names] : meshes)
        {
            m_shapes.assign(names->size(), 0.f);
            if (const auto last = m_last.find(entity.id()); last != m_last.end() && last->second.shapes.size() == m_shapes.size())
                m_shapes = last->second.shapes;
            // (The nearest on it or above it, as an Animator.)
            for (flecs::entity up = entity; up; up = SceneWorld::ParentOf(up))
                if (const BlendShapes* set = up.try_get<BlendShapes>(); set && set->present)
                {
                    if (set->enabled)
                        for (const auto& [name, weight] : set->weights)
                            if (const int at = Names(*names).Find(name); at >= 0)
                                m_shapes[size_t(at)] = std::clamp(m_shapes[size_t(at)] + weight, -1.f, 2.f);
                    break;
                }
            const ShapeWeights* now = entity.try_get<ShapeWeights>();
            if (now ? now->weights == m_shapes : std::all_of(m_shapes.begin(), m_shapes.end(), [](float w) { return w == 0.f; }))
                continue;   // (the same as last frame)
            entity.set<ShapeWeights>({ m_shapes, ++m_version });
        }
    }

    const std::vector<float>& AnimationSystem::Mask(const std::vector<Bone>& skeleton, const HumanoidMap* humanoid,
        const AnimatorLayer& layer, const std::string& meshName)
    {
        const std::string key = std::to_string(layer.maskParts) + "/" + layer.maskBone;
        std::vector<float>& mask = m_masks[{ &skeleton, key }];
        if (mask.size() == skeleton.size())
            return mask;
        mask = MaskWeights(skeleton, humanoid ? *humanoid : Guessed(skeleton), layer.maskParts, layer.maskBone);
        if (!layer.maskBone.empty() && FindBone(skeleton, layer.maskBone) < 0)
            Say("Animator: a layer's mask names bone \"" + layer.maskBone + "\", which " + meshName + "'s skeleton hasn't.");
        if (layer.maskParts != 0 && !(humanoid ? *humanoid : Guessed(skeleton)).IsHumanoid())
            Say("Animator: a layer's mask names body parts, but " + meshName + " isn't recognised as a humanoid (no "
                + (humanoid ? *humanoid : Guessed(skeleton)).MissingRequired() + "): pick them in its file's Inspector, under Humanoid.");
        return mask;
    }

    std::vector<float> MaskWeights(const std::vector<Bone>& bones, const HumanoidMap& humanoid, uint32_t parts, const std::string& bone)
    {
        std::vector<float> mask(bones.size(), 0.f);
        if (parts == 0 && bone.empty())
        {
            std::fill(mask.begin(), mask.end(), 1.f);
            return mask;
        }
        // Each bone below `root` (and it).
        auto below = [&](int32_t root, float weight) {
            if (root < 0)
                return;
            for (size_t b = 0; b < bones.size(); ++b)
                for (int32_t up = int32_t(b); up >= 0; up = bones[size_t(up)].parent)
                    if (up == root)
                    {
                        mask[b] = weight;
                        break;
                    }
        };
        auto first = [&](std::initializer_list<HumanPart> options) {
            for (const HumanPart part : options)
                if (humanoid[part] >= 0)
                    return humanoid[part];
            return int32_t(-1);
        };
        if (humanoid.IsHumanoid())
        {
            // (Lower body first: everything from the hips down, less the upper body put back to 0.)
            if (parts & 2u)
            {
                below(humanoid[HumanPart::Hips], 1.f);
                const std::vector<float> lower = mask;
                std::vector<float> upper(bones.size(), 0.f);
                std::swap(mask, upper);
                below(humanoid[HumanPart::Spine], 1.f);
                std::swap(mask, upper);
                for (size_t b = 0; b < mask.size(); ++b)
                    mask[b] = lower[b] > 0.f && upper[b] == 0.f ? 1.f : 0.f;
                if (humanoid[HumanPart::Hips] >= 0)
                    mask[size_t(humanoid[HumanPart::Hips])] = 1.f;
            }
            if (parts & 1u)
                below(humanoid[HumanPart::Spine], 1.f);
            if (parts & 4u)
                below(first({ HumanPart::Neck, HumanPart::Head }), 1.f);
            if (parts & 8u)
                below(first({ HumanPart::LeftShoulder, HumanPart::LeftUpperArm }), 1.f);
            if (parts & 16u)
                below(first({ HumanPart::RightShoulder, HumanPart::RightUpperArm }), 1.f);
        }
        if (!bone.empty())
            below(FindBone(bones, bone), 1.f);
        return mask;
    }

    flecs::entity SocketMesh(flecs::entity socket, const AnimationSources& sources)
    {
        const flecs::entity parent = SceneWorld::ParentOf(socket);
        if (!parent || !sources.skeleton)
            return {};
        // The object it hangs under, then what's below that (the socket's own subtree left out), depth first.
        std::vector<flecs::entity> stack = { parent };
        while (!stack.empty())
        {
            const flecs::entity e = stack.back();
            stack.pop_back();
            if (e == socket)
                continue;
            if (const MeshAsset* mesh = e.try_get<MeshAsset>(); mesh && sources.skeleton(mesh->mesh))
                return e;
            std::vector<flecs::entity> children;
            SceneWorld::ForEachChild(e, [&](flecs::entity child) { children.push_back(child); });
            stack.insert(stack.end(), children.rbegin(), children.rend());
        }
        return {};
    }

    const std::vector<affine3>& AnimationSystem::RestToMesh(const std::vector<Bone>& bones)
    {
        std::vector<affine3>& rest = m_rest[&bones];
        if (rest.size() != bones.size())
        {
            std::vector<BoneTransform> pose;
            RestPose(bones, pose);
            PoseToMesh(bones, pose, rest);
        }
        return rest;
    }

    void AnimationSystem::UpdateSockets(SceneWorld& world, const AnimationSources& sources)
    {
        m_stats.sockets = 0;
        std::vector<flecs::entity> sockets, loose;
        world.World().each([&](flecs::entity entity, const Socket& socket) {
            if (socket.present && socket.enabled && world.InCurrentStage(entity))
                sockets.push_back(entity);
            else if (entity.has<BoneAttachment>())
                loose.push_back(entity);
        });
        world.World().each([&](flecs::entity entity, const BoneAttachment&) {
            const Socket* socket = entity.try_get<Socket>();
            if (!socket)
                loose.push_back(entity);
        });
        for (flecs::entity entity : loose)
            world.SetAttachment(entity, nullptr);   // (its Socket gone or switched off: an ordinary child again)

        for (flecs::entity entity : sockets)
        {
            const Socket& socket = entity.get<Socket>();
            const flecs::entity mesh = SocketMesh(entity, sources);
            const std::vector<Bone>* bones = mesh ? sources.skeleton(mesh.get<MeshAsset>().mesh) : nullptr;
            const int bone = bones && !socket.bone.empty() ? FindBone(*bones, socket.bone) : -1;
            if (bone < 0)
            {
                if (!socket.bone.empty())
                    Say("Socket on " + MeshName(entity) + ": " + (bones ? "its skeleton has no bone \"" + socket.bone + "\""
                                                                       : std::string("no skinned mesh on the object it hangs under, or below that")) + ".");
                world.SetAttachment(entity, nullptr);
                continue;
            }
            ++m_stats.sockets;
            const SkinPose* pose = mesh.try_get<SkinPose>();
            affine3 boneToMesh = pose && size_t(bone) < pose->boneToMesh.size() ? pose->boneToMesh[size_t(bone)] : RestToMesh(*bones)[size_t(bone)];
            // (Its place and turn only: a file's units, centimetres scaled to metres in its root bone,
            // would otherwise shrink whatever the socket holds.)
            for (float3* row : { &boneToMesh.m_linear.row0, &boneToMesh.m_linear.row1, &boneToMesh.m_linear.row2 })
                if (dot(*row, *row) > 1e-20f)
                    *row = normalize(*row);
            // From the mesh's space to the space of the object the socket hangs under (the same when
            // the mesh is on that object).
            affine3 attach = boneToMesh;
            const flecs::entity parent = SceneWorld::ParentOf(entity);
            if (mesh != parent)
            {
                const WorldTransform* meshWorld = mesh.try_get<WorldTransform>();
                const WorldTransform* parentWorld = parent.try_get<WorldTransform>();
                if (meshWorld && parentWorld)
                    attach = boneToMesh * meshWorld->value * inverse(parentWorld->value);
            }
            world.SetAttachment(entity, &attach);
        }
    }
}
