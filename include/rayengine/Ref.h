// RayEngine - ray::Ref<T> remembers an object and gives its T each time it's used: a ray::Object
// field and a Get in one. It can be listed in RAY_COMPONENT (the Inspector then takes only objects with
// a T). The guide writes the two out instead (a ray::Object field, and one Get at the top of the
// system, kept in a local), so each lookup is seen and not repeated; every -> on a Ref is a lookup.
#pragma once

#include "rayengine/Object.h"

namespace ray::detail
{
    // (A Ref<T> field's component, for the Inspector: Component.h declares it.)
    template <typename T> const char* RefComponent<Ref<T>>::Name() { return ComponentName<T>(); }
}

namespace ray
{
    // The T on an object, looked up each time it's used (as `object.Get<T>()`, about 60 nanoseconds):
    // `ray::Ref<Health> health = player;` then `if (health) health->hp -= 10;`. Empty (false) until set,
    // and again once the object is destroyed or loses its T.
    template <typename T> class Ref
    {
    public:
        // Empty: refers to nothing.
        Ref() = default;
        // The T on `object`.
        Ref(Object object) : m_object(object) {}
        // Now the T on `object`.
        Ref& operator=(Object object)
        {
            m_object = object;
            return *this;
        }

        // The component now (null if there isn't one): good for this frame only, as Get's.
        T* Get() const { return m_object.Get<T>(); }
        // Its fields and calls: `health->hp`. Check the Ref first (if (health)) unless it can't be empty.
        T* operator->() const { return Get(); }
        // Whether there's a T to use: the object is still there and still has one.
        explicit operator bool() const { return Get() != nullptr; }
        // The object it's on.
        Object GetObject() const { return m_object; }

    private:
        Object m_object;
    };
}
