// RayEngine - asking physics while playing: what a ray or a swept ball hits, what's inside a ball or a
// box (what's near), and what touched what this frame. Queries see where things were after the last physics
// step, and look at Colliders only (an object without one isn't found).
#pragma once

#include "rayengine/Math.h"
#include "rayengine/Object.h"
#include "rayengine/detail/Api.h"

#include <cstdint>
#include <vector>

namespace ray
{
    // What a ray hit (Physics::Raycast). Use it as a true or false: `if (hit) ...`.
    struct RayHit
    {
        // Whether it hit anything.
        bool hit = false;
        // The object whose Collider it hit (a part of a prefab if the Collider is on the part); a
        // Terrain for its ground and its trees.
        Object object;
        // Where, in the world.
        Vec3 point;
        // Which way the surface faces there (a length of 1, pointing out of what was hit).
        Vec3 normal;
        // How far along the ray, in metres.
        float distance = 0.f;

        // The same as `hit`.
        explicit operator bool() const { return hit; }
    };

    // Two objects that started (`began`) or stopped touching during the last physics step: one of
    // the list Physics::Contacts gives. Their Colliders met, or parted (one destroyed or switched off
    // counts as parting). A Terrain stands for its ground and its trees.
    struct Contact
    {
        // The two objects (the ones with the Colliders), in no set order: see Involves and Other.
        Object a;
        // (See a.)
        Object b;
        // True: they started touching; false: they stopped.
        bool began = true;
        // One of them is a trigger (things pass through it): something went in or came out.
        bool trigger = false;

        // Whether `object` is one of the two.
        bool Involves(const Object& object) const { return a == object || b == object; }
        // The other one of the two, if `object` is one of them (else not Valid).
        Object Other(const Object& object) const { return a == object ? b : b == object ? a : Object(); }
    };

    // Which Colliders a query looks at: every one but triggers, unless told otherwise. A Collider on a part
    // counts as its object's, and as what that hangs under, for OnlyWith and SkipWith and Ignore.
    // `ray::QueryFilter filter; filter.ignore = self; filter.OnlyWith<Enemy>();`
    struct QueryFilter
    {
        // Passed over, with everything under it: the asker itself, so a ray from inside it sees out.
        Object ignore;
        // Triggers too (things that pass through them): off, they're passed over.
        bool triggers = false;
        // Only objects with a T (or under one with a T): the project's own components.
        template <typename T> QueryFilter& OnlyWith()
        {
            onlyWith = detail::ComponentName<T>();
            return *this;
        }
        // None with a T (or under one with a T): the project's own components.
        template <typename T> QueryFilter& SkipWith()
        {
            skipWith = detail::ComponentName<T>();
            return *this;
        }
        // (OnlyWith's and SkipWith's component, by name; null for none.)
        const char* onlyWith = nullptr;
        // (See onlyWith.)
        const char* skipWith = nullptr;
    };

}

namespace ray::detail
{
        // (A filter as the engine takes it.)
        inline QueryFilterData FilterData(const QueryFilter& filter)
        {
            return QueryFilterData{ filter.ignore.Id(), filter.onlyWith, filter.skipWith, filter.triggers ? 1u : 0u };
        }
        // (A hit as the engine gives it.)
        inline RayHit HitFrom(const RayHitData& data)
        {
            RayHit result;
            result.hit = true;
            result.object = Object(data.object);
            result.point = { data.point[0], data.point[1], data.point[2] };
            result.normal = { data.normal[0], data.normal[1], data.normal[2] };
            result.distance = data.distance;
            return result;
        }
        // (An overlap's objects: up to 64 at once, asked again for more.)
        inline std::vector<Object> Overlap(int shape, const Vec3& center, const float* size, const float* rotation, const QueryFilter& filter)
        {
            std::vector<Object> out;
            if (!g_api)
                return out;
            const float at[3] = { center.x, center.y, center.z };
            const QueryFilterData data = FilterData(filter);
            uint64_t ids[64];
            const uint32_t count = g_api->overlap(g_api->engine, shape, at, size, rotation, &data, ids, 64);
            std::vector<uint64_t> all(ids, ids + (count < 64 ? count : 64));
            if (count > 64)
            {
                all.resize(count);
                g_api->overlap(g_api->engine, shape, at, size, rotation, &data, all.data(), count);
            }
            for (uint64_t id : all)
                out.push_back(Object(id));
            return out;
        }
}

namespace ray
{
    namespace Physics
    {
        // What a ray from `from` going along `direction` meets first, within `maxDistance` metres. Triggers
        // are passed through, and so is a Collider the ray starts inside (a ray from an object's own
        // centre sees past it). Sees where things were after the last physics step.
        inline RayHit Raycast(const Vec3& from, const Vec3& direction, float maxDistance = 1000.f)
        {
            RayHit result;
            if (!detail::g_api)
                return result;
            const float start[3] = { from.x, from.y, from.z };
            const float way[3] = { direction.x, direction.y, direction.z };
            detail::RayHitData data{};
            if (!detail::g_api->raycast(detail::g_api->engine, start, way, maxDistance, &data))
                return result;
            result.hit = true;
            result.object = Object(data.object);
            result.point = { data.point[0], data.point[1], data.point[2] };
            result.normal = { data.normal[0], data.normal[1], data.normal[2] };
            result.distance = data.distance;
            return result;
        }

        // The same, looking only at the Colliders `filter` says: `Raycast(eye, forward, 50.f, filter)` with
        // `filter.ignore = self` to see past its own Collider.
        inline RayHit Raycast(const Vec3& from, const Vec3& direction, float maxDistance, const QueryFilter& filter)
        {
            if (!detail::g_api)
                return RayHit();
            const float start[3] = { from.x, from.y, from.z };
            const float way[3] = { direction.x, direction.y, direction.z };
            const detail::QueryFilterData f = detail::FilterData(filter);
            detail::RayHitData data{};
            return detail::g_api->raycastFiltered(detail::g_api->engine, start, way, maxDistance, &f, &data) ? detail::HitFrom(data) : RayHit();
        }
        // A ball of `radius` metres swept from `from` along `direction`: what it meets first within `maxDistance`
        // (how far its centre travels, in `distance`), where it touches, and that surface's normal. A thick ray:
        // whether a character fits through a gap, what a thrown ball would hit. Colliders it starts inside are
        // passed over.
        inline RayHit SphereCast(const Vec3& from, const Vec3& direction, float radius, float maxDistance = 1000.f, const QueryFilter& filter = QueryFilter())
        {
            if (!detail::g_api)
                return RayHit();
            const float start[3] = { from.x, from.y, from.z };
            const float way[3] = { direction.x, direction.y, direction.z };
            const detail::QueryFilterData f = detail::FilterData(filter);
            detail::RayHitData data{};
            return detail::g_api->sphereCast(detail::g_api->engine, start, way, radius, maxDistance, &f, &data) ? detail::HitFrom(data) : RayHit();
        }
        // Every object whose Collider is within `radius` metres of `center` (touching the ball), each once, in no
        // set order: what's near (`OverlapSphere(position, 5.f, filter)` with `filter.OnlyWith<Enemy>()`).
        inline std::vector<Object> OverlapSphere(const Vec3& center, float radius, const QueryFilter& filter = QueryFilter())
        {
            const float size[1] = { radius };
            return detail::Overlap(0, center, size, nullptr, filter);
        }
        // Every object whose Collider is inside or touches a box: `halfSize` metres each way from `center` along
        // its own axes, turned by `rotation`. Each once, in no set order.
        inline std::vector<Object> OverlapBox(const Vec3& center, const Vec3& halfSize, const Quat& rotation = Quat::Identity(), const QueryFilter& filter = QueryFilter())
        {
            const float size[3] = { halfSize.x, halfSize.y, halfSize.z };
            const float turn[4] = { rotation.w, rotation.x, rotation.y, rotation.z };
            return detail::Overlap(1, center, size, turn, filter);
        }

        // Every pair of objects that started or stopped touching in the last physics update (once a
        // frame, between the Gameplay and AfterGameplay phases), each pair once however long they
        // touch. Systems in AfterGameplay see this frame's; ones in Input and Gameplay, last frame's:
        // either way each contact is seen once.
        inline std::vector<Contact> Contacts()
        {
            std::vector<Contact> out;
            if (!detail::g_api)
                return out;
            const uint32_t count = detail::g_api->contacts(detail::g_api->engine, nullptr, 0);
            std::vector<detail::ContactData> data(count);
            const uint32_t got = count ? detail::g_api->contacts(detail::g_api->engine, data.data(), count) : 0;
            for (uint32_t i = 0; i < got && i < count; ++i)
            {
                Contact contact;
                contact.a = Object(data[i].a);
                contact.b = Object(data[i].b);
                contact.began = data[i].began != 0;
                contact.trigger = data[i].trigger != 0;
                out.push_back(contact);
            }
            return out;
        }
    }
}
