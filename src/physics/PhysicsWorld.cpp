// RayEngine - physics while playing, on Jolt (decision 0013).
// Copyright (c) 2026 RayEngine contributors.

#include "physics/PhysicsWorld.h"

#include "physics/ColliderShape.h"
#include "scene/SceneDocument.h"

#include "scene/Components.h"
#include "scene/SceneWorld.h"

// Jolt.h first: it sets up what the other headers rely on.
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // Two kinds of body for the broad phase: fixed ones (never tested against each other) and
        // moving ones (Rigidbodies, Moving or Moved By Code).
        namespace Layers
        {
            constexpr JPH::ObjectLayer kFixed = 0;
            constexpr JPH::ObjectLayer kMoving = 1;
        }

        class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface
        {
        public:
            JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
            {
                return JPH::BroadPhaseLayer(layer == Layers::kFixed ? 0 : 1);
            }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
            const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override
            {
                return layer.GetValue() == 0 ? "Fixed" : "Moving";
            }
#endif
        };

        class ObjectVsBroadPhase final : public JPH::ObjectVsBroadPhaseLayerFilter
        {
        public:
            bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broadPhase) const override
            {
                return layer == Layers::kMoving || broadPhase.GetValue() == 1;   // fixed things only meet moving ones
            }
        };

        class ObjectPairs final : public JPH::ObjectLayerPairFilter
        {
        public:
            bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
            {
                return a == Layers::kMoving || b == Layers::kMoving;
            }
        };

        // Jolt's allocator, factory and types: once for the program.
        void StartJolt()
        {
            static const bool started = [] {
                JPH::RegisterDefaultAllocator();
                JPH::Factory::sInstance = new JPH::Factory();
                JPH::RegisterTypes();
                return true;
            }();
            (void)started;
        }

        JPH::Vec3 ToJolt(const float3& v) { return JPH::Vec3(v.x, v.y, v.z); }
        JPH::Quat ToJolt(const quat& q) { return JPH::Quat(q.x, q.y, q.z, q.w); }
        float3 FromJolt(JPH::Vec3Arg v) { return float3(v.GetX(), v.GetY(), v.GetZ()); }
        quat FromJolt(JPH::QuatArg q) { return quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ()); }

        // An entity's place in the world: position, rotation and scale (shear dropped).
        struct Placement
        {
            float3 position = float3(0.f);
            quat rotation = quat::identity();
            float3 scale = float3(1.f);
        };
        Placement FromAffine(const affine3& world)
        {
            Placement p;
            float3 degrees;
            DecomposeTransform(world, float3(0.f), p.position, degrees, p.scale);
            p.rotation = RotationFromEulerDegrees(degrees);
            return p;
        }

        // Where an entity is in the world now: its own Transform under its parent's world transform
        // (the parent's as the last frame worked it out).
        Placement WorldPlacement(flecs::entity entity)
        {
            const Transform& local = entity.get<Transform>();
            const flecs::entity parent = SceneWorld::ParentOf(entity);
            if (!parent || !parent.has<WorldTransform>())
                return { local.position, local.rotation, local.scale };
            return FromAffine(ToAffine(local) * parent.get<WorldTransform>().value);
        }

        // The Transform (relative to its parent) that puts an entity at `position` and `rotation`
        // in the world, keeping its own scale.
        Transform LocalFor(flecs::entity entity, const float3& position, const quat& rotation)
        {
            Transform local = entity.get<Transform>();
            const flecs::entity parent = SceneWorld::ParentOf(entity);
            Transform world;
            world.position = position;
            world.rotation = rotation;
            world.scale = float3(1.f);
            if (!parent || !parent.has<WorldTransform>())
            {
                local.position = position;
                local.rotation = rotation;
                return local;
            }
            const affine3 inParent = ToAffine(world) * inverse(parent.get<WorldTransform>().value);
            const Placement p = FromAffine(inParent);
            local.position = p.position;
            local.rotation = p.rotation;
            return local;
        }

        // The shape a Collider makes at this scale, around the body's origin (the entity's pivot):
        // ColliderShape's numbers, which the Scene panel's wireframes draw too.
        JPH::ShapeRefC OffsetShape(JPH::ShapeRefC shape, const float3& centre)
        {
            if (!shape || all(centre == float3(0.f)))
                return shape;
            JPH::RotatedTranslatedShapeSettings moved(ToJolt(centre), JPH::Quat::sIdentity(), shape);
            JPH::ShapeSettings::ShapeResult result = moved.Create();
            return result.IsValid() ? result.Get() : shape;
        }

        JPH::ShapeRefC MakeSimpleShape(const ColliderShape& dims)
        {
            JPH::ShapeRefC shape;
            switch (dims.kind)
            {
            case ColliderShape::Kind::Sphere:
                shape = new JPH::SphereShape(dims.radius);
                break;
            case ColliderShape::Kind::Capsule:
                shape = new JPH::CapsuleShape(dims.halfCylinder, dims.radius);
                break;
            case ColliderShape::Kind::Mesh:   // (made by Impl::MakeShape, which has the mesh)
            case ColliderShape::Kind::Box:
            default:
            {
                const float3 half = dims.halfExtents;
                const float convex = std::min(JPH::cDefaultConvexRadius, std::min(half.x, std::min(half.y, half.z)) * 0.5f);
                shape = new JPH::BoxShape(ToJolt(half), convex);
                break;
            }
            }
            return OffsetShape(shape, dims.centre);
        }

        // Contacts as Jolt reports them during a step (from its worker threads), kept for after it:
        // a point of contact between two bodies' parts came (+1) or went (-1).
        class ContactRecorder final : public JPH::ContactListener
        {
        public:
            struct Change
            {
                JPH::BodyID a, b;
                int delta = 0;
                flecs::entity_t entityA = 0, entityB = 0;   // (known when one comes)
                bool trigger = false;
            };
            void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold&, JPH::ContactSettings&) override
            {
                const std::lock_guard<std::mutex> lock(m_mutex);
                m_changes.push_back({ a.GetID(), b.GetID(), 1, flecs::entity_t(a.GetUserData()), flecs::entity_t(b.GetUserData()),
                    a.IsSensor() || b.IsSensor() });
            }
            void OnContactRemoved(const JPH::SubShapeIDPair& pair) override
            {
                // (The bodies can't be read now: what they are was kept when the contact came.)
                const std::lock_guard<std::mutex> lock(m_mutex);
                m_changes.push_back({ pair.GetBody1ID(), pair.GetBody2ID(), -1 });
            }
            std::vector<Change> Take()
            {
                const std::lock_guard<std::mutex> lock(m_mutex);
                return std::exchange(m_changes, {});
            }

        private:
            std::mutex m_mutex;
            std::vector<Change> m_changes;
        };

        // Rays pass through triggers.
        class SkipTriggers final : public JPH::BodyFilter
        {
        public:
            bool ShouldCollideLocked(const JPH::Body& body) const override { return !body.IsSensor(); }
        };

        // A query's filter (PhysicsWorld::QueryFilter): triggers, and the code's own choice by object.
        class QueryBodies final : public JPH::BodyFilter
        {
        public:
            explicit QueryBodies(const PhysicsWorld::QueryFilter& filter) : m_filter(filter) {}
            bool ShouldCollideLocked(const JPH::Body& body) const override
            {
                if (body.IsSensor() && !m_filter.triggers)
                    return false;
                return !m_filter.keep || m_filter.keep(flecs::entity_t(body.GetUserData()));
            }

        private:
            const PhysicsWorld::QueryFilter& m_filter;
        };

        // Whether the code moved an object since physics wrote `written` (its Transform now is
        // `now`): its position, by more than a rounding. A turn alone isn't a move (mouse look
        // turns a player every frame; taken for a move, it was put back where it was drawn).
        bool MovedByCode(const Transform& now, const Transform& written)
        {
            return length(now.position - written.position) > 1e-5f;
        }
        bool TurnedByCode(const Transform& now, const Transform& written)
        {
            return std::abs(dot(now.rotation, written.rotation)) < 1.f - 1e-7f;
        }

        bool SameTransform(const Transform& a, const Transform& b)
        {
            return std::memcmp(&a, &b, sizeof(Transform)) == 0;
        }
    }

    struct PhysicsWorld::Impl
    {
        BroadPhaseLayers broadPhaseLayers;
        ObjectVsBroadPhase objectVsBroadPhase;
        ObjectPairs objectPairs;
        std::unique_ptr<JPH::TempAllocatorImpl> temp;
        std::unique_ptr<JPH::JobSystemThreadPool> jobs;
        std::unique_ptr<JPH::PhysicsSystem> system;
        double accumulated = 0.0;

        struct Body
        {
            JPH::BodyID id;
            bool moving = false;            // Rigidbody, Moving
            bool kinematic = false;         // Rigidbody, Moved By Code
            bool seen = false;
            JPH::RVec3 previousPosition, currentPosition;   // the last two steps' (moving bodies)
            JPH::Quat previousRotation, currentRotation;
            Transform written;              // the Transform last written (a change means the code moved it)
            bool hasWritten = false;
            affine3 placedAt;               // a fixed body: the world transform it was put at
            bool terrain = false;           // a Terrain's ground (followed like other fixed bodies)
            std::vector<JPH::BodyID> trees; // a Terrain's: its trees, a body for each patch (PH3b)
            bool failed = false;            // no body (a Mesh collider without a mesh): nothing to step or follow
            uint32_t movedFrames = 0;       // a fixed body: frames in a row it was moved
            bool warned = false;
        };
        std::unordered_map<flecs::entity_t, Body> bodies;
        // Where fixed bodies came, went or moved (PhysicsWorld::TakeFixedChanges).
        std::vector<PhysicsWorld::Box> fixedChanged;
        void NoteFixed(const JPH::BodyID& id)
        {
            const JPH::BodyInterface& bi = system->GetBodyInterface();
            if (id.IsInvalid() || !bi.IsAdded(id) || bi.GetObjectLayer(id) != Layers::kFixed || bi.IsSensor(id))
                return;
            const JPH::AABox box = bi.GetTransformedShape(id).GetWorldSpaceBounds();
            fixedChanged.push_back({ float3(box.mMin.GetX(), box.mMin.GetY(), box.mMin.GetZ()), float3(box.mMax.GetX(), box.mMax.GetY(), box.mMax.GetZ()) });
        }

        // Contacts (PH4): each pair of bodies touching, by their IDs; each pair of objects touching,
        // with how many of their bodies' pairs touch (a Terrain's ground and its trees are two bodies).
        ContactRecorder recorder;
        struct BodyPair
        {
            int points = 0;                 // points of contact now (Jolt's sub-shape pairs)
            bool touching = false;
            bool trigger = false;
            flecs::entity_t a = 0, b = 0;
            JPH::BodyID first, second;
        };
        std::map<std::pair<uint32_t, uint32_t>, BodyPair> bodyPairs;
        std::map<std::pair<flecs::entity_t, flecs::entity_t>, int> touchingObjects;
        std::vector<ContactEvent>* contacts = nullptr;

        static std::pair<uint32_t, uint32_t> PairKey(JPH::BodyID a, JPH::BodyID b)
        {
            const uint32_t x = a.GetIndexAndSequenceNumber(), y = b.GetIndexAndSequenceNumber();
            return x < y ? std::make_pair(x, y) : std::make_pair(y, x);
        }

        void ObjectsTouch(const BodyPair& pair, bool began)
        {
            const auto key = pair.a < pair.b ? std::make_pair(pair.a, pair.b) : std::make_pair(pair.b, pair.a);
            int& count = touchingObjects[key];
            count += began ? 1 : -1;
            if ((began && count == 1) || (!began && count <= 0))
                contacts->push_back({ key.first, key.second, began, pair.trigger });
            if (count <= 0)
                touchingObjects.erase(key);
        }

        // A body that can sleep and is asleep (fixed bodies never are).
        bool Asleep(JPH::BodyID id) const
        {
            const JPH::BodyInterface& bi = system->GetBodyInterfaceNoLock();
            return bi.IsAdded(id) && bi.GetMotionType(id) != JPH::EMotionType::Static && !bi.IsActive(id);
        }

        // After a step: the contacts it found and lost, as objects starting or stopping touching.
        // Jolt also drops a sleeping body's contacts: those pairs stay touching until it wakes
        // away from the other.
        void UpdateContacts()
        {
            for (const ContactRecorder::Change& change : recorder.Take())
            {
                const auto key = PairKey(change.a, change.b);
                if (change.delta > 0)
                {
                    BodyPair& pair = bodyPairs[key];
                    ++pair.points;
                    pair.a = change.entityA;
                    pair.b = change.entityB;
                    pair.trigger = change.trigger;
                    pair.first = change.a;
                    pair.second = change.b;
                }
                else if (const auto found = bodyPairs.find(key); found != bodyPairs.end())
                    found->second.points = std::max(found->second.points - 1, 0);
            }
            for (auto it = bodyPairs.begin(); it != bodyPairs.end();)
            {
                BodyPair& pair = it->second;
                if (pair.points > 0 && !pair.touching)
                {
                    pair.touching = true;
                    ObjectsTouch(pair, true);
                }
                else if (pair.points == 0)
                {
                    if (pair.touching && (Asleep(pair.first) || Asleep(pair.second)))
                    {
                        ++it;
                        continue;
                    }
                    if (pair.touching)
                        ObjectsTouch(pair, false);
                    it = bodyPairs.erase(it);
                    continue;
                }
                ++it;
            }
        }

        // A body going (its object destroyed or switched off): what it touched stops touching it.
        void ForgetContacts(JPH::BodyID id)
        {
            for (auto it = bodyPairs.begin(); it != bodyPairs.end();)
                if (it->second.first == id || it->second.second == id)
                {
                    if (it->second.touching && contacts)
                        ObjectsTouch(it->second, false);
                    it = bodyPairs.erase(it);
                }
                else
                    ++it;
        }
        flecs::query<const Collider, const WorldTransform> colliders;

        // Characters (PH5): Jolt's virtual characters, moved by the code's Move each step. Each has an
        // inner body (a little smaller, fixed to it) so rays, triggers and falling things meet it.
        struct CharacterRecord
        {
            JPH::Ref<JPH::CharacterVirtual> character;
            float3 desired = float3(0.f);       // the velocity the code asked for (Move)
            float3 extra = float3(0.f);         // a distance on top, for the next step (root motion: A6c)
            float stepHeight = 0.3f;
            JPH::RVec3 previousPosition, currentPosition;
            Transform written;
            bool hasWritten = false;
            bool seen = false;
        };
        std::unordered_map<flecs::entity_t, CharacterRecord> characters;
        flecs::query<const Character, const WorldTransform> characterQuery;
        JPH::CharacterVsCharacterCollisionSimple characterVsCharacter;
        flecs::query<const Terrain, const WorldTransform> terrains;
        PhysicsSources sources;
        std::vector<std::string>* warnings = nullptr;

        // Mesh shapes, made once per mesh asset for the whole play (instances share them, scaled):
        // the triangles as they are (fixed and Moved By Code bodies) or their outer hull (moving ones).
        std::unordered_map<Guid, JPH::ShapeRefC> meshShapes, hullShapes;
        std::unordered_set<Guid> missingMeshes;
        double cookMilliseconds = 0.0;
        uint64_t cookTriangles = 0;
        uint32_t treeColliders = 0;

        JPH::ShapeRefC MeshShapeFor(const Guid& mesh, bool hull)
        {
            auto& cache = hull ? hullShapes : meshShapes;
            if (const auto found = cache.find(mesh); found != cache.end())
                return found->second;
            if (missingMeshes.count(mesh))
                return nullptr;
            std::vector<float3> positions;
            std::vector<uint32_t> indices;
            if (!sources.mesh || !sources.mesh(mesh, positions, indices) || indices.size() < 3)
            {
                missingMeshes.insert(mesh);
                return nullptr;
            }
            const auto start = std::chrono::steady_clock::now();
            JPH::ShapeSettings::ShapeResult result;
            if (hull)
            {
                JPH::Array<JPH::Vec3> points;
                points.reserve(positions.size());
                for (const float3& p : positions)
                    points.push_back(ToJolt(p));
                result = JPH::ConvexHullShapeSettings(points).Create();
            }
            else
            {
                JPH::VertexList vertices;
                vertices.reserve(positions.size());
                for (const float3& p : positions)
                    vertices.push_back(JPH::Float3(p.x, p.y, p.z));
                JPH::IndexedTriangleList triangles;
                triangles.reserve(indices.size() / 3);
                for (size_t i = 0; i + 2 < indices.size(); i += 3)
                    triangles.push_back(JPH::IndexedTriangle(indices[i], indices[i + 1], indices[i + 2], 0));
                result = JPH::MeshShapeSettings(std::move(vertices), std::move(triangles)).Create();
                cookTriangles += indices.size() / 3;
            }
            cookMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            JPH::ShapeRefC shape = result.IsValid() ? result.Get() : nullptr;
            if (!shape)
                missingMeshes.insert(mesh);
            cache[mesh] = shape;
            return shape;
        }

        // The shape a Collider makes on this entity at this scale (a Mesh one from its Static Mesh).
        JPH::ShapeRefC MakeShape(flecs::entity entity, const Collider& collider, const float3& scale, bool moving)
        {
            const ColliderShape dims = ShapeOf(collider, scale);
            if (dims.kind != ColliderShape::Kind::Mesh)
                return MakeSimpleShape(dims);
            const Guid mesh = CollisionMeshOf(collider, entity.try_get<MeshAsset>());
            JPH::ShapeRefC shape = mesh.IsNull() ? nullptr : MeshShapeFor(mesh, moving || dims.hull);
            if (!shape)
            {
                if (warnings)
                    warnings->push_back(SceneDocument::NameOf(entity) + ": its Collider's Shape is Mesh or Convex, but it has no Collision Mesh or "
                        "Static Mesh to take the shape from (or the mesh couldn't be read); it doesn't collide.");
                return nullptr;
            }
            if (any(dims.scale != float3(1.f)))
            {
                // (A mirrored mesh's triangles are turned around by the scale: Jolt handles that.)
                JPH::ShapeSettings::ShapeResult scaled = JPH::ScaledShapeSettings(shape, ToJolt(dims.scale)).Create();
                if (scaled.IsValid())
                    shape = scaled.Get();
            }
            return OffsetShape(shape, dims.centre);
        }

        // A tree's Collider at its scale (a Mesh one from its mesh); null if it has none.
        JPH::ShapeRefC TreeShape(const PhysicsSources::TreeCollider& tree)
        {
            const ColliderShape dims = ShapeOf(tree.collider, tree.scale);
            if (dims.kind != ColliderShape::Kind::Mesh)
                return MakeSimpleShape(dims);
            JPH::ShapeRefC shape = tree.mesh.IsNull() ? nullptr : MeshShapeFor(tree.mesh, false);
            if (!shape)
                return nullptr;
            if (any(dims.scale != float3(1.f)))
            {
                JPH::ShapeSettings::ShapeResult scaled = JPH::ScaledShapeSettings(shape, ToJolt(dims.scale)).Create();
                if (scaled.IsValid())
                    shape = scaled.Get();
            }
            return OffsetShape(shape, dims.centre);
        }

        // A Terrain's trees (PH3b): their colliders gathered into one fixed body for each 64 m patch
        // (Jolt's compound shapes: thousands of bodies would each cost the broad phase, and one body
        // for all of them would run out of the numbers Jolt gives each part), at the Terrain's corner.
        static constexpr float kTreePatch = 64.f;
        void AddTrees(flecs::entity entity, Body& record)
        {
            if (!sources.trees)
                return;
            const auto start = std::chrono::steady_clock::now();   // (finding the trees counts too)
            std::vector<PhysicsSources::TreeCollider> trees;
            sources.trees(entity.id(), trees);
            if (trees.empty())
                return;
            std::map<std::pair<int, int>, JPH::StaticCompoundShapeSettings> patches;
            uint32_t skipped = 0;
            for (const PhysicsSources::TreeCollider& tree : trees)
            {
                if (tree.collider.trigger)
                {
                    ++skipped;   // (a trigger on a tree: PH4, with the contacts)
                    continue;
                }
                const JPH::ShapeRefC shape = TreeShape(tree);
                if (!shape)
                    continue;
                const std::pair<int, int> patch(int(std::floor(tree.position.x / kTreePatch)), int(std::floor(tree.position.z / kTreePatch)));
                patches[patch].AddShape(ToJolt(tree.position), ToJolt(tree.rotation), shape);
                ++treeColliders;
            }
            const float3 corner = entity.get<WorldTransform>().value.m_translation;
            JPH::BodyInterface& bi = system->GetBodyInterface();
            for (const auto& [patch, settings] : patches)
            {
                JPH::ShapeSettings::ShapeResult result = settings.Create(*temp);
                if (!result.IsValid())
                {
                    if (warnings)
                        warnings->push_back(SceneDocument::NameOf(entity) + ": some of its trees couldn't be made solid ("
                            + std::string(result.GetError().c_str()) + ").");
                    continue;
                }
                JPH::BodyCreationSettings body(result.Get(), JPH::RVec3(corner.x, corner.y, corner.z), JPH::Quat::sIdentity(),
                    JPH::EMotionType::Static, Layers::kFixed);
                body.mUserData = entity.id();
                body.mFriction = 0.6f;
                const JPH::BodyID id = bi.CreateAndAddBody(body, JPH::EActivation::DontActivate);
                if (!id.IsInvalid())
                    record.trees.push_back(id);
            }
            cookMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            if (skipped && warnings)
                warnings->push_back(SceneDocument::NameOf(entity) + ": its trees' trigger Colliders don't work yet (only solid ones do); "
                    "left out.");
        }

        // A Terrain's ground, as a height field over its samples (spec 02).
        void AddTerrain(flecs::entity entity, const Terrain& terrain)
        {
            PhysicsSources::TerrainHeights heights;
            if (!sources.terrain || !sources.terrain(entity.id(), heights) || !heights.heights || heights.resolution < 2)
                return;
            const int n = heights.resolution;
            JPH::HeightFieldShapeSettings settings(heights.heights, JPH::Vec3::sZero(),
                JPH::Vec3(heights.width / float(n - 1), 1.f, heights.length / float(n - 1)), uint32_t(n));
            settings.mBlockSize = 4;
            settings.mBitsPerSample = settings.CalculateBitsPerSampleForError(0.005f);   // within 5 mm of the drawn ground
            const auto start = std::chrono::steady_clock::now();
            JPH::ShapeSettings::ShapeResult result = settings.Create();
            cookMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            if (!result.IsValid())
            {
                if (warnings)
                    warnings->push_back(SceneDocument::NameOf(entity) + ": its ground couldn't be made solid (" + std::string(result.GetError().c_str()) + ").");
                return;
            }
            const Placement at = WorldPlacement(entity);
            JPH::BodyCreationSettings body(result.Get(), JPH::RVec3(at.position.x, at.position.y, at.position.z), ToJolt(at.rotation),
                JPH::EMotionType::Static, Layers::kFixed);
            body.mUserData = entity.id();
            body.mFriction = 0.7f;
            const JPH::BodyID id = system->GetBodyInterface().CreateAndAddBody(body, JPH::EActivation::DontActivate);
            if (id.IsInvalid())
                return;
            Body record;
            record.id = id;
            record.seen = true;
            record.placedAt = entity.get<WorldTransform>().value;
            record.terrain = true;
            AddTrees(entity, record);
            bodies[entity.id()] = record;
            (void)terrain;
        }

        void AddCharacter(flecs::entity entity, const Character& settings)
        {
            const float radius = std::max(settings.radius, 0.05f);
            const float height = std::max(settings.height, radius * 2.f + 0.01f);
            const float half = height * 0.5f - radius;   // (half the capsule's straight part)
            JPH::Ref<JPH::CharacterVirtualSettings> made = new JPH::CharacterVirtualSettings();
            made->mShape = new JPH::CapsuleShape(half, radius);
            made->mShapeOffset = JPH::Vec3(0.f, height * 0.5f, 0.f);   // (the pivot at its feet)
            made->mMaxSlopeAngle = JPH::DegreesToRadians(std::clamp(settings.maxSlope, 0.f, 89.f));
            made->mMaxStrength = std::max(settings.pushStrength, 0.f);
            made->mMass = 70.f;
            // Below its feet's sphere: only what's under it counts as ground.
            made->mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -radius);
            made->mInnerBodyShape = new JPH::CapsuleShape(half * 0.9f, radius * 0.9f);
            // Smooth over the edges between a terrain's or a mesh's triangles (otherwise each can
            // catch the capsule for a moment: small hops walking over the ground).
            made->mEnhancedInternalEdgeRemoval = true;
            made->mInnerBodyLayer = Layers::kMoving;
            const Placement at = WorldPlacement(entity);
            CharacterRecord record;
            record.character = new JPH::CharacterVirtual(made, JPH::RVec3(at.position.x, at.position.y, at.position.z),
                JPH::Quat::sIdentity(), entity.id(), system.get());
            record.character->SetCharacterVsCharacterCollision(&characterVsCharacter);
            characterVsCharacter.Add(record.character);
            // The inner body meets triggers and fixed things (Jolt's kinematic bodies otherwise don't).
            const JPH::BodyID inner = record.character->GetInnerBodyID();
            if (!inner.IsInvalid())
            {
                JPH::BodyLockWrite lock(system->GetBodyLockInterface(), inner);
                if (lock.Succeeded())
                    lock.GetBody().SetCollideKinematicVsNonDynamic(true);
            }
            record.stepHeight = std::max(settings.stepHeight, 0.f);
            record.previousPosition = record.currentPosition = record.character->GetPosition();
            record.seen = true;
            characters[entity.id()] = std::move(record);
        }

        void RemoveCharacter(CharacterRecord& record)
        {
            if (!record.character)
                return;
            ForgetContacts(record.character->GetInnerBodyID());
            characterVsCharacter.Remove(record.character);
            record.character = nullptr;   // (removes its inner body)
        }

        void StepCharacters()
        {
            const JPH::DefaultBroadPhaseLayerFilter broadPhase(objectVsBroadPhase, Layers::kMoving);
            const JPH::DefaultObjectLayerFilter layers(objectPairs, Layers::kMoving);
            for (auto& [id, record] : characters)
            {
                JPH::CharacterVirtual& character = *record.character;
                const JPH::IgnoreSingleBodyFilter self(character.GetInnerBodyID());
                JPH::CharacterVirtual::ExtendedUpdateSettings settings;
                settings.mWalkStairsStepUp = JPH::Vec3(0.f, record.stepHeight, 0.f);
                // Following the ground down (stairs, a slope's crest), but not while going up (a jump).
                settings.mStickToFloorStepDown = JPH::Vec3(0.f, record.desired.y > 0.f ? 0.f : -record.stepHeight, 0.f);
                character.SetLinearVelocity(ToJolt(record.desired + record.extra / kStep));
                record.extra = float3(0.f);
                character.ExtendedUpdate(kStep, JPH::Vec3(0.f, -9.81f, 0.f), settings, broadPhase, layers, self, {}, *temp);
                record.previousPosition = record.currentPosition;
                record.currentPosition = character.GetPosition();
            }
        }

        void AddBody(flecs::entity entity, const Collider& collider)
        {
            if (const Character* character = entity.try_get<Character>(); character && character->present)
            {
                // (Its capsule is its shape: a Collider beside it would be a second body in its way.)
                Body none;
                none.seen = true;
                none.failed = true;
                bodies[entity.id()] = none;
                if (warnings)
                    warnings->push_back(SceneDocument::NameOf(entity) + " has a Character and a Collider: the Character's capsule "
                        "is its shape, so the Collider is left out (remove it, or put it on a part).");
                return;
            }
            const Rigidbody* rigidbody = entity.try_get<Rigidbody>();
            if (rigidbody && !rigidbody->present)
                rigidbody = nullptr;
            const Placement at = WorldPlacement(entity);
            const bool moving = rigidbody && rigidbody->motion == Rigidbody::Motion::Moving;
            const bool kinematic = rigidbody && rigidbody->motion == Rigidbody::Motion::MovedByCode;
            const JPH::ShapeRefC shape = MakeShape(entity, collider, at.scale, moving);
            if (!shape)
            {
                // (Tried once: no body, and no second warning every frame.)
                Body none;
                none.seen = true;
                none.failed = true;
                bodies[entity.id()] = none;
                return;
            }
            JPH::BodyCreationSettings settings(shape, JPH::RVec3(at.position.x, at.position.y, at.position.z), ToJolt(at.rotation),
                moving ? JPH::EMotionType::Dynamic : kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Static,
                rigidbody ? Layers::kMoving : Layers::kFixed);
            settings.mIsSensor = collider.trigger;
            settings.mUserData = entity.id();
            if (rigidbody)
            {
                // Swept between steps, so a small fast thing (a ball dropped from high up) can't pass
                // through a floor or a wall between two steps. Costs a little per moving body.
                if (moving)
                    settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
                settings.mFriction = rigidbody->friction;
                settings.mRestitution = rigidbody->bounciness;
                settings.mLinearDamping = rigidbody->damping;
                settings.mAngularDamping = rigidbody->damping;
                settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
                settings.mMassPropertiesOverride.mMass = std::max(rigidbody->mass, 0.001f);
            }
            JPH::BodyInterface& bi = system->GetBodyInterface();
            const JPH::BodyID id = bi.CreateAndAddBody(settings, rigidbody ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
            if (id.IsInvalid())
                return;   // (the most bodies a world takes: past that, nothing more collides)
            Body body;
            body.id = id;
            body.moving = moving;
            body.kinematic = kinematic;
            body.seen = true;
            body.previousPosition = body.currentPosition = settings.mPosition;
            body.previousRotation = body.currentRotation = settings.mRotation;
            body.placedAt = entity.get<WorldTransform>().value;
            bodies[entity.id()] = body;
            NoteFixed(id);
        }

        void RemoveBody(const Body& body)
        {
            if (body.failed)
                return;
            JPH::BodyInterface& bi = system->GetBodyInterface();
            NoteFixed(body.id);
            for (const JPH::BodyID& tree : body.trees)
                NoteFixed(tree);
            ForgetContacts(body.id);
            bi.RemoveBody(body.id);
            bi.DestroyBody(body.id);
            for (const JPH::BodyID& tree : body.trees)
            {
                ForgetContacts(tree);
                bi.RemoveBody(tree);
                bi.DestroyBody(tree);
            }
        }
    };

    PhysicsWorld::PhysicsWorld() = default;

    PhysicsWorld::~PhysicsWorld()
    {
        End();
    }

    void PhysicsWorld::Begin(SceneWorld& world)
    {
        End();
        StartJolt();
        m_world = &world;
        m_impl = std::make_unique<Impl>();
        Impl& impl = *m_impl;
        impl.temp = std::make_unique<JPH::TempAllocatorImpl>(16 * 1024 * 1024);
        const int threads = std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 4);
        impl.jobs = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, threads);
        impl.system = std::make_unique<JPH::PhysicsSystem>();
        impl.system->Init(65536, 0, 65536, 16384, impl.broadPhaseLayers, impl.objectVsBroadPhase, impl.objectPairs);
        impl.system->SetContactListener(&impl.recorder);
        m_contacts.clear();
        impl.colliders = world.World().query_builder<const Collider, const WorldTransform>().without<Stage>().build();
        impl.terrains = world.World().query_builder<const Terrain, const WorldTransform>().without<Stage>().build();
        impl.characterQuery = world.World().query_builder<const Character, const WorldTransform>().without<Stage>().build();
        impl.sources = m_sources;
        impl.warnings = &m_warnings;
        impl.accumulated = 0.0;
        // Every body at once, then the broad phase arranged for them (cheaper than one at a time).
        impl.colliders.each([&](flecs::entity entity, const Collider& collider, const WorldTransform&) {
            if (collider.present && SceneWorld::ActiveInHierarchy(entity))
                impl.AddBody(entity, collider);
        });
        impl.terrains.each([&](flecs::entity entity, const Terrain& terrain, const WorldTransform&) {
            if (terrain.present && SceneWorld::ActiveInHierarchy(entity) && !impl.bodies.count(entity.id()))
                impl.AddTerrain(entity, terrain);
        });
        impl.characterQuery.each([&](flecs::entity entity, const Character& character, const WorldTransform&) {
            if (character.present && SceneWorld::ActiveInHierarchy(entity))
                impl.AddCharacter(entity, character);
        });
        impl.system->OptimizeBroadPhase();
        impl.fixedChanged.clear();   // (what the scene starts with isn't a change)
        if (impl.cookMilliseconds > 1.0)
            m_messages.push_back("Physics: made " + std::to_string(impl.meshShapes.size() + impl.hullShapes.size()) + " mesh shapes ("
                + std::to_string(impl.cookTriangles) + " triangles), the terrain grounds and "
                + std::to_string(impl.treeColliders) + " tree colliders in " + std::to_string(int(impl.cookMilliseconds + 0.5)) + " ms.");
        m_stats = {};
        m_stats.treeColliders = impl.treeColliders;
        m_stats.characters = uint32_t(impl.characters.size());
        m_stats.bodies = uint32_t(std::count_if(impl.bodies.begin(), impl.bodies.end(), [](const auto& b) { return !b.second.failed; }));
    }

    std::vector<flecs::entity_t> PhysicsWorld::Update(float seconds)
    {
        // All of it (bodies made for what came, dropped for what went, the step, the moves written
        // back): the Stats panel's Physics row, and what Game code leaves out.
        const auto start = std::chrono::steady_clock::now();
        std::vector<flecs::entity_t> moved;
        if (!m_world || !m_impl)
            return moved;
        Impl& impl = *m_impl;
        JPH::BodyInterface& bi = impl.system->GetBodyInterface();
        flecs::world& world = m_world->World();
        m_contacts.clear();
        impl.contacts = &m_contacts;

        // Objects that came (spawned, switched on) get bodies; ones gone (destroyed, switched off)
        // lose theirs.
        for (auto& [id, body] : impl.bodies)
            body.seen = false;
        std::vector<std::pair<flecs::entity, Collider>> added;
        impl.colliders.each([&](flecs::entity entity, const Collider& collider, const WorldTransform&) {
            if (!collider.present || !SceneWorld::ActiveInHierarchy(entity))
                return;
            if (const auto found = impl.bodies.find(entity.id()); found != impl.bodies.end())
                found->second.seen = true;
            else
                added.emplace_back(entity, collider);
        });
        impl.terrains.each([&](flecs::entity entity, const Terrain& terrain, const WorldTransform&) {
            if (!terrain.present || !SceneWorld::ActiveInHierarchy(entity))
                return;
            if (const auto found = impl.bodies.find(entity.id()); found != impl.bodies.end())
                found->second.seen = true;
        });
        for (auto it = impl.bodies.begin(); it != impl.bodies.end();)
            if (!it->second.seen)
            {
                impl.RemoveBody(it->second);
                it = impl.bodies.erase(it);
            }
            else
                ++it;
        for (const auto& [entity, collider] : added)
            impl.AddBody(entity, collider);

        // Characters that came or went; ones the code put somewhere (a Transform set) go there.
        for (auto& [id, record] : impl.characters)
            record.seen = false;
        std::vector<std::pair<flecs::entity, Character>> addedCharacters;
        impl.characterQuery.each([&](flecs::entity entity, const Character& character, const WorldTransform&) {
            if (!character.present || !SceneWorld::ActiveInHierarchy(entity))
                return;
            if (const auto found = impl.characters.find(entity.id()); found != impl.characters.end())
                found->second.seen = true;
            else
                addedCharacters.emplace_back(entity, character);
        });
        for (auto it = impl.characters.begin(); it != impl.characters.end();)
            if (!it->second.seen)
            {
                impl.RemoveCharacter(it->second);
                it = impl.characters.erase(it);
            }
            else
                ++it;
        for (const auto& [entity, character] : addedCharacters)
            impl.AddCharacter(entity, character);
        for (auto& [id, record] : impl.characters)
        {
            const flecs::entity entity(world, id);
            if (!record.hasWritten || !MovedByCode(entity.get<Transform>(), record.written))
                continue;
            const Placement at = WorldPlacement(entity);
            record.character->SetPosition(JPH::RVec3(at.position.x, at.position.y, at.position.z));
            record.previousPosition = record.currentPosition = record.character->GetPosition();
        }

        // Moving bodies the project's code moved since (their Transform isn't what physics wrote):
        // put where the code put them.
        for (auto& [id, body] : impl.bodies)
        {
            if (!body.moving || !body.hasWritten)
                continue;
            const flecs::entity entity(world, id);
            const Transform& now = entity.get<Transform>();
            const bool moved = MovedByCode(now, body.written);
            if (!moved && !TurnedByCode(now, body.written))
                continue;
            const Placement at = WorldPlacement(entity);
            if (moved)
            {
                const JPH::RVec3 position(at.position.x, at.position.y, at.position.z);
                bi.SetPositionAndRotation(body.id, position, ToJolt(at.rotation), JPH::EActivation::Activate);
                body.previousPosition = body.currentPosition = position;
            }
            else   // (turned only: where physics has it, at the code's turn)
                bi.SetRotation(body.id, ToJolt(at.rotation), JPH::EActivation::Activate);
            body.previousRotation = body.currentRotation = ToJolt(at.rotation);
            body.written = now;
        }

        // Fixed bodies (a Collider alone) the code moved, or whose parent moved: put where they are
        // now (no pushing: that's what Moved By Code is for, and the Console says so if one moves
        // every frame), and what rests on them woken.
        for (auto& [id, body] : impl.bodies)
        {
            if (body.moving || body.kinematic || body.failed)
                continue;
            const flecs::entity entity(world, id);
            const affine3& now = entity.get<WorldTransform>().value;
            if (std::memcmp(&now, &body.placedAt, sizeof(affine3)) == 0)
            {
                body.movedFrames = 0;
                continue;
            }
            const JPH::AABox before = bi.GetTransformedShape(body.id).GetWorldSpaceBounds();
            impl.NoteFixed(body.id);
            const Placement at = FromAffine(now);
            bi.SetPositionAndRotation(body.id, JPH::RVec3(at.position.x, at.position.y, at.position.z), ToJolt(at.rotation),
                JPH::EActivation::DontActivate);
            JPH::AABox around = bi.GetTransformedShape(body.id).GetWorldSpaceBounds();
            for (const JPH::BodyID& tree : body.trees)   // (a Terrain's trees: at its corner, as they're drawn)
                bi.SetPositionAndRotation(tree, JPH::RVec3(at.position.x, at.position.y, at.position.z), JPH::Quat::sIdentity(),
                    JPH::EActivation::DontActivate);
            impl.NoteFixed(body.id);
            around.Encapsulate(before);
            around.ExpandBy(JPH::Vec3::sReplicate(0.1f));
            bi.ActivateBodiesInAABox(around, {}, {});
            body.placedAt = now;
            if (++body.movedFrames >= 30 && !body.warned)
            {
                body.warned = true;
                m_warnings.push_back(SceneDocument::NameOf(entity) + " has a Collider and keeps being moved: it doesn't push what it "
                    "meets. To move it every frame, give it a Rigidbody set to Moved By Code (it then pushes things and carries what "
                    "stands on it).");
            }
        }

        // The fixed steps the time adds up to.
        // (Timed from the top of Update since: bodies made, 2026-11-09)
        impl.accumulated += std::clamp(double(seconds), 0.0, 0.25);
        uint32_t steps = 0;
        while (impl.accumulated >= kStep && steps < 4)
        {
            // Moved By Code: towards where their Transforms say, over the step (so they push).
            for (auto& [id, body] : impl.bodies)
                if (body.kinematic)
                {
                    const Placement at = WorldPlacement(flecs::entity(world, id));
                    bi.MoveKinematic(body.id, JPH::RVec3(at.position.x, at.position.y, at.position.z), ToJolt(at.rotation), kStep);
                }
            impl.StepCharacters();
            impl.system->Update(kStep, 1, impl.temp.get(), impl.jobs.get());
            impl.UpdateContacts();
            for (auto& [id, body] : impl.bodies)
                if (body.moving)
                {
                    body.previousPosition = body.currentPosition;
                    body.previousRotation = body.currentRotation;
                    bi.GetPositionAndRotation(body.id, body.currentPosition, body.currentRotation);
                }
            impl.accumulated -= kStep;
            ++steps;
        }
        if (steps == 4)
            impl.accumulated = std::min(impl.accumulated, double(kStep));   // (a hitch: not caught up step by step)
        // A Move lasts until a step has used it: the code asks again each frame it wants to move.
        if (steps > 0)
            for (auto& [id, record] : impl.characters)
                record.desired = float3(0.f);

        // Moving objects shown between the last two steps, as far along as the time left over.
        const float t = float(std::clamp(impl.accumulated / kStep, 0.0, 1.0));
        uint32_t movingCount = 0;
        for (auto& [id, body] : impl.bodies)
        {
            if (!body.moving)
                continue;
            ++movingCount;
            const flecs::entity entity(world, id);
            const JPH::Vec3 position = JPH::Vec3(body.previousPosition) + (JPH::Vec3(body.currentPosition) - JPH::Vec3(body.previousPosition)) * t;
            const JPH::Quat rotation = body.previousRotation.SLERP(body.currentRotation, t).Normalized();
            const Transform local = LocalFor(entity, FromJolt(position), FromJolt(rotation));
            if (body.hasWritten && SameTransform(local, entity.get<Transform>()))
            {
                body.written = local;   // (resting, or already there after the code put it: nothing to write)
                continue;
            }
            m_world->SetTransform(entity, local);
            body.written = local;
            body.hasWritten = true;
            moved.push_back(id);
        }
        // Characters likewise, their turn left as the code set it (a capsule is the same turned).
        for (auto& [id, record] : impl.characters)
        {
            const flecs::entity entity(world, id);
            const JPH::Vec3 position = JPH::Vec3(record.previousPosition) + (JPH::Vec3(record.currentPosition) - JPH::Vec3(record.previousPosition)) * t;
            const Transform local = LocalFor(entity, FromJolt(position), WorldPlacement(entity).rotation);
            if (record.hasWritten && SameTransform(local, entity.get<Transform>()))
            {
                record.written = local;   // (standing still, or turned by the code: nothing to write)
                continue;
            }
            m_world->SetTransform(entity, local);
            record.written = local;
            record.hasWritten = true;
            moved.push_back(id);
        }
        m_stats.bodies = uint32_t(std::count_if(impl.bodies.begin(), impl.bodies.end(), [](const auto& b) { return !b.second.failed; }));
        m_stats.moving = movingCount;
        m_stats.characters = uint32_t(impl.characters.size());
        m_stats.treeColliders = impl.treeColliders;
        m_stats.steps = steps;
        m_stats.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return moved;
    }

    void PhysicsWorld::End()
    {
        if (m_impl)
        {
            m_impl->contacts = nullptr;   // (Stop: no one reads what parted now)
            for (auto& [id, record] : m_impl->characters)
                m_impl->RemoveCharacter(record);
            m_impl->characters.clear();
            m_impl->characterQuery.destruct();
            for (auto& [id, body] : m_impl->bodies)
                m_impl->RemoveBody(body);
            m_impl->bodies.clear();
            m_impl->colliders.destruct();
            m_impl.reset();
        }
        m_world = nullptr;
        m_contacts.clear();
    }

    bool PhysicsWorld::Raycast(const float3& from, const float3& direction, float maxDistance, RayHit& hit) const
    {
        return Raycast(from, direction, maxDistance, hit, QueryFilter());
    }

    bool PhysicsWorld::SphereCast(const float3& from, const float3& direction, float radius, float maxDistance, RayHit& hit,
        const QueryFilter& filter) const
    {
        if (!m_impl || !(maxDistance > 0.f) || !std::isfinite(maxDistance) || !all(isfinite(direction)) || !(radius > 0.f)
            || !all(isfinite(from)))
            return false;
        const float length = donut::math::length(direction);
        if (length < 1e-12f)
            return false;
        const Impl& impl = *m_impl;
        const JPH::SphereShape sphere(radius);
        sphere.SetEmbedded();
        const JPH::RVec3 start(from.x, from.y, from.z);
        const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(&sphere, JPH::Vec3::sReplicate(1.f), JPH::RMat44::sTranslation(start),
            ToJolt(direction / length * maxDistance));
        JPH::ShapeCastSettings settings;
        settings.mBackFaceModeTriangles = JPH::EBackFaceMode::IgnoreBackFaces;
        settings.mBackFaceModeConvex = JPH::EBackFaceMode::IgnoreBackFaces;
        // Every hit, the nearest kept: those it starts already touching (at 0) are passed over, as a ray's are.
        JPH::AllHitCollisionCollector<JPH::CastShapeCollector> all;
        const QueryBodies bodies(filter);
        impl.system->GetNarrowPhaseQuery().CastShape(cast, settings, start, all, {}, {}, bodies);
        const JPH::ShapeCastResult* nearest = nullptr;
        for (const JPH::ShapeCastResult& result : all.mHits)
            if (result.mFraction > 0.f && (!nearest || result.mFraction < nearest->mFraction))
                nearest = &result;
        if (!nearest)
            return false;
        hit.object = flecs::entity_t(impl.system->GetBodyInterface().GetUserData(nearest->mBodyID2));
        hit.point = FromJolt(JPH::Vec3(start + nearest->mContactPointOn2));
        const JPH::Vec3 axis = nearest->mPenetrationAxis;
        hit.normal = axis.LengthSq() > 0.f ? FromJolt(-axis.Normalized()) : -direction / length;
        hit.distance = nearest->mFraction * maxDistance;
        return true;
    }

    namespace
    {
        // The bodies a shape placed at `transform` overlaps, by the objects their Colliders are on (each once).
        std::vector<flecs::entity_t> Overlapping(JPH::PhysicsSystem& system, const JPH::Shape& shape, JPH::RMat44Arg transform,
            const PhysicsWorld::QueryFilter& filter)
        {
            JPH::CollideShapeSettings settings;
            settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
            JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> all;
            const QueryBodies bodies(filter);
            system.GetNarrowPhaseQuery().CollideShape(&shape, JPH::Vec3::sReplicate(1.f), transform, settings, JPH::RVec3::sZero(), all, {}, {},
                bodies);
            std::vector<flecs::entity_t> out;
            for (const JPH::CollideShapeResult& result : all.mHits)
            {
                const flecs::entity_t object = flecs::entity_t(system.GetBodyInterface().GetUserData(result.mBodyID2));
                if (std::find(out.begin(), out.end(), object) == out.end())
                    out.push_back(object);
            }
            return out;
        }
    }

    bool PhysicsWorld::FixedBounds(float3& min, float3& max) const
    {
        if (!m_impl)
            return false;
        // Every fixed body (by its broad-phase layer, so a Terrain's trees too), triggers left out.
        JPH::AllHitCollisionCollector<JPH::CollideShapeBodyCollector> found;
        const JPH::AABox everywhere(JPH::Vec3::sReplicate(-1e7f), JPH::Vec3::sReplicate(1e7f));
        m_impl->system->GetBroadPhaseQuery().CollideAABox(everywhere, found, JPH::SpecifiedBroadPhaseLayerFilter(JPH::BroadPhaseLayer(0)));
        JPH::AABox bounds;
        const JPH::BodyLockInterfaceNoLock& locks = m_impl->system->GetBodyLockInterfaceNoLock();
        for (const JPH::BodyID& id : found.mHits)
        {
            JPH::BodyLockRead lock(locks, id);
            if (lock.Succeeded() && !lock.GetBody().IsSensor())
                bounds.Encapsulate(lock.GetBody().GetWorldSpaceBounds());
        }
        if (!bounds.IsValid())
            return false;
        min = float3(bounds.mMin.GetX(), bounds.mMin.GetY(), bounds.mMin.GetZ());
        max = float3(bounds.mMax.GetX(), bounds.mMax.GetY(), bounds.mMax.GetZ());
        return true;
    }

    std::vector<PhysicsWorld::Box> PhysicsWorld::TakeFixedChanges()
    {
        return m_impl ? std::exchange(m_impl->fixedChanged, {}) : std::vector<Box>();
    }

    void PhysicsWorld::MovingBodies(const float3& min, const float3& max, std::vector<MovingBody>& out) const
    {
        if (!m_impl)
            return;
        JPH::AllHitCollisionCollector<JPH::CollideShapeBodyCollector> found;
        const JPH::AABox box(JPH::Vec3(min.x, min.y, min.z), JPH::Vec3(max.x, max.y, max.z));
        m_impl->system->GetBroadPhaseQuery().CollideAABox(box, found, JPH::SpecifiedBroadPhaseLayerFilter(JPH::BroadPhaseLayer(1)));
        const JPH::BodyLockInterfaceNoLock& locks = m_impl->system->GetBodyLockInterfaceNoLock();
        for (const JPH::BodyID& id : found.mHits)
        {
            JPH::BodyLockRead lock(locks, id);
            if (!lock.Succeeded() || lock.GetBody().IsSensor() || lock.GetBody().GetUserData() == 0)
                continue;
            const JPH::Body& body = lock.GetBody();
            const JPH::AABox& around = body.GetWorldSpaceBounds();
            const JPH::Vec3 velocity = body.IsStatic() ? JPH::Vec3::sZero() : body.GetLinearVelocity();
            out.push_back({ flecs::entity_t(body.GetUserData()), float3(around.mMin.GetX(), around.mMin.GetY(), around.mMin.GetZ()),
                float3(around.mMax.GetX(), around.mMax.GetY(), around.mMax.GetZ()), float3(velocity.GetX(), velocity.GetY(), velocity.GetZ()) });
        }
    }

    void PhysicsWorld::FixedTriangles(const float3& min, const float3& max, std::vector<float3>& out) const
    {
        if (!m_impl)
            return;
        // The fixed bodies' leaf shapes in the box (compounds and offset or scaled shapes opened up:
        // only leaves give triangles), triggers left out.
        const JPH::AABox box(JPH::Vec3(min.x, min.y, min.z), JPH::Vec3(max.x, max.y, max.z));
        JPH::AllHitCollisionCollector<JPH::TransformedShapeCollector> leaves;
        const SkipTriggers solid;
        m_impl->system->GetNarrowPhaseQuery().CollectTransformedShapes(box, leaves,
            JPH::SpecifiedBroadPhaseLayerFilter(JPH::BroadPhaseLayer(0)), {}, solid);
        constexpr int kBatch = 256;
        static_assert(kBatch >= JPH::Shape::cGetTrianglesMinTrianglesRequested);
        std::vector<JPH::Float3> corners(size_t(kBatch) * 3);
        for (const JPH::TransformedShape& leaf : leaves.mHits)
        {
            JPH::Shape::GetTrianglesContext context;
            leaf.GetTrianglesStart(context, box, JPH::RVec3::sZero());
            for (;;)
            {
                const int count = leaf.GetTrianglesNext(context, kBatch, corners.data());
                if (count <= 0)
                    break;
                for (int i = 0; i < count * 3; ++i)
                    out.push_back(float3(corners[size_t(i)].x, corners[size_t(i)].y, corners[size_t(i)].z));
            }
        }
    }

    std::vector<flecs::entity_t> PhysicsWorld::OverlapSphere(const float3& center, float radius, const QueryFilter& filter) const
    {
        if (!m_impl || !(radius > 0.f) || !std::isfinite(radius) || !all(isfinite(center)))
            return {};
        const JPH::SphereShape sphere(radius);
        sphere.SetEmbedded();
        return Overlapping(*m_impl->system, sphere, JPH::RMat44::sTranslation(JPH::RVec3(center.x, center.y, center.z)), filter);
    }

    std::vector<flecs::entity_t> PhysicsWorld::OverlapBox(const float3& center, const float3& halfExtents, const quat& rotation,
        const QueryFilter& filter) const
    {
        if (!m_impl || !all(isfinite(center)) || !all(isfinite(halfExtents)) || !(halfExtents.x > 0.f && halfExtents.y > 0.f && halfExtents.z > 0.f))
            return {};
        const JPH::BoxShape box(ToJolt(halfExtents), 0.f);   // (no rounded corners: exactly the box asked for)
        box.SetEmbedded();
        const JPH::Quat turn = ToJolt(normalize(rotation));
        return Overlapping(*m_impl->system, box, JPH::RMat44::sRotationTranslation(turn, JPH::RVec3(center.x, center.y, center.z)), filter);
    }

    bool PhysicsWorld::Raycast(const float3& from, const float3& direction, float maxDistance, RayHit& hit, const QueryFilter& filter) const
    {
        if (!m_impl || !(maxDistance > 0.f) || !std::isfinite(maxDistance) || !all(isfinite(direction)))
            return false;
        const float length = donut::math::length(direction);
        if (length < 1e-12f)
            return false;
        const Impl& impl = *m_impl;
        const JPH::RRayCast ray(JPH::RVec3(from.x, from.y, from.z), ToJolt(direction / length * maxDistance));
        // A ray that starts inside a shape doesn't hit it (a crate casting from its own centre sees
        // past itself), and triangles are hit from their front only.
        JPH::RayCastSettings settings;
        settings.mTreatConvexAsSolid = false;
        settings.SetBackFaceMode(JPH::EBackFaceMode::IgnoreBackFaces);
        JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> closest;
        const QueryBodies bodies(filter);
        impl.system->GetNarrowPhaseQuery().CastRay(ray, settings, closest, {}, {}, bodies);
        if (!closest.HadHit())
            return false;
        const JPH::RayCastResult& result = closest.mHit;
        const JPH::RVec3 point = ray.GetPointOnRay(result.mFraction);
        const JPH::BodyLockRead lock(impl.system->GetBodyLockInterface(), result.mBodyID);
        if (!lock.Succeeded())
            return false;
        const JPH::Body& body = lock.GetBody();
        hit.object = flecs::entity_t(body.GetUserData());
        hit.point = FromJolt(JPH::Vec3(point));
        hit.normal = FromJolt(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
        hit.distance = result.mFraction * maxDistance;
        return true;
    }

    bool PhysicsWorld::HasBody(flecs::entity_t entity) const
    {
        if (!m_impl)
            return false;
        const auto found = m_impl->bodies.find(entity);
        return found != m_impl->bodies.end() && (found->second.moving || found->second.kinematic);
    }

    bool PhysicsWorld::Velocity(flecs::entity_t entity, float3& velocity) const
    {
        if (!m_impl)
            return false;
        const auto found = m_impl->bodies.find(entity);
        if (found == m_impl->bodies.end() || !(found->second.moving || found->second.kinematic))
            return false;
        velocity = FromJolt(m_impl->system->GetBodyInterface().GetLinearVelocity(found->second.id));
        return true;
    }

    void PhysicsWorld::ApplyRigidbodySettings(flecs::entity_t entity, const Rigidbody& rigidbody)
    {
        if (!m_impl)
            return;
        const auto found = m_impl->bodies.find(entity);
        if (found == m_impl->bodies.end() || found->second.failed)
            return;
        JPH::BodyInterface& bi = m_impl->system->GetBodyInterface();
        const JPH::BodyID id = found->second.id;
        bi.SetFriction(id, rigidbody.friction);
        bi.SetRestitution(id, rigidbody.bounciness);
        if (found->second.moving)
        {
            // (Its mass and damping are its motion's: locked while changed.)
            JPH::BodyLockWrite lock(m_impl->system->GetBodyLockInterface(), id);
            if (lock.Succeeded())
                if (JPH::MotionProperties* motion = lock.GetBody().GetMotionProperties())
                {
                    motion->ScaleToMass(std::max(rigidbody.mass, 0.001f));
                    motion->SetLinearDamping(rigidbody.damping);
                    motion->SetAngularDamping(rigidbody.damping);
                }
        }
        if (found->second.moving)
            bi.ActivateBody(id);
    }

    void PhysicsWorld::SetVelocity(flecs::entity_t entity, const float3& velocity)
    {
        if (!m_impl || !all(isfinite(velocity)))
            return;
        const auto found = m_impl->bodies.find(entity);
        if (found == m_impl->bodies.end() || !found->second.moving)
            return;   // (Moved By Code goes where its Transform says)
        JPH::BodyInterface& bi = m_impl->system->GetBodyInterface();
        bi.SetLinearVelocity(found->second.id, ToJolt(velocity));
        bi.ActivateBody(found->second.id);
    }

    void PhysicsWorld::AddImpulse(flecs::entity_t entity, const float3& impulse)
    {
        if (!m_impl || !all(isfinite(impulse)))
            return;
        const auto found = m_impl->bodies.find(entity);
        if (found == m_impl->bodies.end() || !found->second.moving)
            return;
        m_impl->system->GetBodyInterface().AddImpulse(found->second.id, ToJolt(impulse));   // (wakes it)
    }

    bool PhysicsWorld::HasCharacter(flecs::entity_t entity) const
    {
        return m_impl && m_impl->characters.count(entity) != 0;
    }

    void PhysicsWorld::MoveCharacter(flecs::entity_t entity, const float3& velocity)
    {
        if (!m_impl || !all(isfinite(velocity)))
            return;
        if (const auto found = m_impl->characters.find(entity); found != m_impl->characters.end())
            found->second.desired = velocity;
    }

    bool PhysicsWorld::AddCharacterMotion(flecs::entity_t entity, const float3& distance)
    {
        if (!m_impl || !all(isfinite(distance)))
            return false;
        const auto found = m_impl->characters.find(entity);
        if (found == m_impl->characters.end())
            return false;
        found->second.extra += distance;
        return true;
    }

    bool PhysicsWorld::CharacterState(flecs::entity_t entity, float3& velocity, bool& grounded) const
    {
        if (!m_impl)
            return false;
        const auto found = m_impl->characters.find(entity);
        if (found == m_impl->characters.end())
            return false;
        const JPH::CharacterVirtual& character = *found->second.character;
        velocity = FromJolt(character.GetLinearVelocity());
        grounded = character.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
        return true;
    }
}
