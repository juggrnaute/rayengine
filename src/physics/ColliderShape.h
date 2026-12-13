// RayEngine - a Collider's shape at an object's scale, in plain numbers: what the physics body is
// made of (physics/PhysicsWorld) and what the Scene panel draws as its wireframe (physics PH2), so
// the two always agree. No Jolt, no GPU.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/Components.h"

#include <algorithm>
#include <cmath>

namespace ray
{
    struct ColliderShape
    {
        enum class Kind { Box, Sphere, Capsule, Mesh };   // Mesh: the Static Mesh's triangles, scaled by `scale`
        Kind kind = Kind::Box;
        donut::math::float3 halfExtents = { 0.5f, 0.5f, 0.5f };   // Box, metres
        float radius = 0.5f;                                     // Sphere, Capsule
        float halfCylinder = 0.f;                                // Capsule: half the straight part, along its own Y
        donut::math::float3 centre = { 0.f, 0.f, 0.f };           // from the object's pivot, in its own (unscaled) directions
        donut::math::float3 scale = { 1.f, 1.f, 1.f };            // Mesh: the object's scale, applied to its vertices
        bool hull = false;                                       // Mesh: its outer hull, not its triangles (a Convex Collider)
    };

    // The mesh a Mesh collider takes its shape from: its own Collision Mesh (PH3b), else the object's
    // Static Mesh (`staticMesh`, null: none). A null GUID: neither.
    inline Guid CollisionMeshOf(const Collider& collider, const MeshAsset* staticMesh)
    {
        if (!collider.mesh.IsNull())
            return collider.mesh;
        return staticMesh ? staticMesh->mesh : Guid();
    }

    // The shape a Collider makes at an object's scale (its world scale: a parent's counts). A box
    // takes each axis's scale; a sphere the largest; a capsule the larger across (X, Z) for its
    // radius and Y for its height. A capsule no taller than wide is a sphere.
    inline ColliderShape ShapeOf(const Collider& collider, const donut::math::float3& scale)
    {
        using namespace donut::math;
        const float3 s = abs(scale);
        ColliderShape shape;
        shape.centre = collider.offset * scale;
        switch (collider.shape)
        {
        case Collider::Shape::Mesh:
        case Collider::Shape::Convex:
            shape.kind = ColliderShape::Kind::Mesh;
            shape.scale = scale;
            shape.hull = collider.shape == Collider::Shape::Convex;
            break;
        case Collider::Shape::Sphere:
            shape.kind = ColliderShape::Kind::Sphere;
            shape.radius = std::max(collider.radius * std::max(s.x, std::max(s.y, s.z)), 0.001f);
            break;
        case Collider::Shape::Capsule:
        {
            shape.radius = std::max(collider.radius * std::max(s.x, s.z), 0.001f);
            const float half = collider.height * s.y * 0.5f - shape.radius;
            if (half > 0.0005f)
            {
                shape.kind = ColliderShape::Kind::Capsule;
                shape.halfCylinder = half;
            }
            else
                shape.kind = ColliderShape::Kind::Sphere;
            break;
        }
        case Collider::Shape::Box:
        default:
            shape.kind = ColliderShape::Kind::Box;
            shape.halfExtents = max(collider.size * s * 0.5f, float3(0.001f));
            break;
        }
        return shape;
    }
}
