// RayEngine - gizmo math.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/GizmoMath.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    affine3 PlacementMatrix(const SceneDocument::Placement& placement)
    {
        Transform transform;
        transform.position = placement.position;
        transform.rotation = RotationFromEulerDegrees(placement.rotationDegrees);
        transform.scale = placement.scale;
        return ToAffine(transform);
    }

    static bool IsIdentity(const affine3& t)
    {
        return all(t.m_translation == float3(0.f)) && all(t.m_linear.row0 == float3(1.f, 0.f, 0.f))
            && all(t.m_linear.row1 == float3(0.f, 1.f, 0.f)) && all(t.m_linear.row2 == float3(0.f, 0.f, 1.f));
    }

    SceneDocument::Placement WorldPlacement(const SceneDocument::Placement& local, const affine3& parentWorld)
    {
        if (IsIdentity(parentWorld))
            return local;
        SceneDocument::Placement world;
        DecomposeTransform(PlacementMatrix(local) * parentWorld, local.rotationDegrees, world.position, world.rotationDegrees, world.scale);
        return world;
    }

    SceneDocument::Placement LocalPlacement(const SceneDocument::Placement& world, const affine3& parentWorld, const float3& hintDegrees)
    {
        if (IsIdentity(parentWorld))
            return world;
        SceneDocument::Placement local;
        DecomposeTransform(PlacementMatrix(world) * inverse(parentWorld), hintDegrees, local.position, local.rotationDegrees, local.scale);
        return local;
    }

    SceneDocument::Placement AlignedWithView(const SceneDocument::Placement& world, const float3& eye, const float3& forward, const float3& up)
    {
        SceneDocument::Placement aligned = world;
        aligned.position = eye;
        const float3 z = normalize(forward);
        float3 y = up - z * dot(up, z);
        if (!(length(y) > 1e-5f))   // (straight up or down: any up across the view)
            y = abs(z.y) < 0.99f ? float3(0.f, 1.f, 0.f) - z * z.y : float3(0.f, 0.f, 1.f) - z * z.z;
        y = normalize(y);
        const float3 x = cross(y, z);   // (right-handed: X = Y x Z; an object's right is -X)
        // Row vectors: each row is where that axis goes.
        const float3x3 rotation(x, y, z);
        aligned.rotationDegrees = EulerDegreesFromRotation(rotation, world.rotationDegrees);
        return aligned;
    }

    affine3 GizmoFrame(const SceneDocument::Placement& active, const float3& pivot, bool local)
    {
        affine3 frame = local ? RotationFromEulerDegrees(active.rotationDegrees).toAffine() : affine3::identity();
        frame.m_translation = pivot;
        return frame;
    }

    void GizmoCameraMatrices(const float3& position, const float3& forward, const float3& up, float verticalFovDegrees, float aspect,
        float view[16], float projection[16])
    {
        const float3 f = normalize(forward);
        const float3 r = normalize(cross(f, up));
        const float3 u = cross(r, f);
        // View: world to camera space, where the camera looks along -Z.
        const float v[16] = {
            r.x, u.x, -f.x, 0.f,
            r.y, u.y, -f.y, 0.f,
            r.z, u.z, -f.z, 0.f,
            -dot(r, position), -dot(u, position), dot(f, position), 1.f,
        };
        std::copy(v, v + 16, view);
        // Perspective, as in ImGuizmo's own examples. The near and far planes only matter for
        // depth, which the gizmo doesn't use.
        const float zNear = 0.01f, zFar = 100000.f;
        const float focal = 1.f / std::tan(radians(verticalFovDegrees) * 0.5f);
        const float p[16] = {
            focal / aspect, 0.f, 0.f, 0.f,
            0.f, focal, 0.f, 0.f,
            0.f, 0.f, -(zFar + zNear) / (zFar - zNear), -1.f,
            0.f, 0.f, -2.f * zFar * zNear / (zFar - zNear), 0.f,
        };
        std::copy(p, p + 16, projection);
    }

    void ToGizmoMatrix(const affine3& t, float out[16])
    {
        const float m[16] = {
            t.m_linear.row0.x, t.m_linear.row0.y, t.m_linear.row0.z, 0.f,
            t.m_linear.row1.x, t.m_linear.row1.y, t.m_linear.row1.z, 0.f,
            t.m_linear.row2.x, t.m_linear.row2.y, t.m_linear.row2.z, 0.f,
            t.m_translation.x, t.m_translation.y, t.m_translation.z, 1.f,
        };
        std::copy(m, m + 16, out);
    }

    affine3 FromGizmoMatrix(const float m[16])
    {
        return affine3(float3(m[0], m[1], m[2]), float3(m[4], m[5], m[6]), float3(m[8], m[9], m[10]), float3(m[12], m[13], m[14]));
    }

    SceneDocument::Placement ApplyGizmo(GizmoTool tool, const affine3& start, const affine3& now, const SceneDocument::Placement& placement)
    {
        // The frame's change since the drag began, applied to the instance as it was then.
        const affine3 delta = inverse(start) * now;
        SceneDocument::Placement result = placement;
        result.position = delta.transformPoint(placement.position);
        switch (tool)
        {
        case GizmoTool::Rotate:
        {
            float3x3 turned = PlacementMatrix(placement).m_linear * delta.m_linear;
            // Take the instance's own scale back out: each row is one scaled axis.
            turned.row0 = normalize(turned.row0);
            turned.row1 = normalize(turned.row1);
            turned.row2 = normalize(turned.row2);
            result.rotationDegrees = EulerDegreesFromRotation(turned, placement.rotationDegrees);
            break;
        }
        case GizmoTool::Scale:
        {
            const float3 ratio(length(now.m_linear.row0) / std::max(length(start.m_linear.row0), 1e-6f),
                length(now.m_linear.row1) / std::max(length(start.m_linear.row1), 1e-6f),
                length(now.m_linear.row2) / std::max(length(start.m_linear.row2), 1e-6f));
            result.scale = placement.scale * ratio;
            break;
        }
        case GizmoTool::Move:
        case GizmoTool::View:
            break;
        }
        return result;
    }
}
