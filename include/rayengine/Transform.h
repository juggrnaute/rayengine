// RayEngine - where an object is: its position, rotation and scale relative to what it hangs under
// (its parent), or to the world at the top level. The Inspector's Transform.
#pragma once

#include "rayengine/Math.h"

namespace ray
{
    // An object's place, relative to its parent (or the world). Ask for it in a system with
    // `ray::Transform& transform` to move objects, or `const ray::Transform&` to read where they
    // are; changes show from the next frame. Stop puts every object back where it was.
    struct Transform
    {
        // Metres from the parent's origin, in the parent's directions.
        Vec3 position;
        // Turned from the parent's directions.
        Quat rotation;
        // 1 is the size it was made; 2 twice as big.
        Vec3 scale = { 1.f, 1.f, 1.f };

        // Turns it by `degrees` around `axis`, given in the parent's directions (Vec3::Up() turns
        // it left like a door on hinges, whichever way it already faces).
        void Rotate(const Vec3& axis, float degrees) { rotation = Quat::AxisAngle(axis, degrees) * rotation; }
        // Turns it by `degrees` around its own `axis` (Vec3::Up() is its own up, tilted with it).
        void RotateLocal(const Vec3& axis, float degrees) { rotation = rotation * Quat::AxisAngle(axis, degrees); }
        // Turns it to face `point` (its front, +Z, towards it), its top towards `up`; both in its parent's
        // space, which is the world's for an object at the top of the Hierarchy (for any object:
        // Object::LookAt). Nothing if the point is where it is.
        void LookAt(const Vec3& point, const Vec3& up = Vec3::Up())
        {
            if ((point - position).Length() > 0.f)
                rotation = Quat::LookRotation(point - position, up);
        }
        // The way its front faces (its own +Z), in the parent's directions.
        Vec3 Forward() const { return rotation.Rotate(Vec3::Forward()); }
        // Its right (its own -X), in the parent's directions.
        Vec3 Right() const { return rotation.Rotate(Vec3::Right()); }
        // Its up (its own +Y), in the parent's directions.
        Vec3 Up() const { return rotation.Rotate(Vec3::Up()); }
    };
}
