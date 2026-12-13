// RayEngine - systems: the code that runs while playing (decision 0012).
//
// A system is a function the engine calls every frame while playing, once for every object that
// has all the components it asks for, in the order the objects are stored (not the Hierarchy's).
// Where a script on an object would have an Update function run for that object, a system is one
// function run for every object with the component:
//
//     RAY_SYSTEM(SpinThings, ray::Phase::Gameplay, (ray::Transform& transform, const Spin& spin))
//     {
//         transform.Rotate(ray::Vec3::Up(), spin.degreesPerSecond * ray::Time::Delta());
//     }
//
// Parameters, any number in any order:
// - `Type&` or `const Type&` for each component the objects must have: a RAY_COMPONENT, or
//   `ray::Transform` (every object has one). Use const for what the system only reads.
// - `ray::Object self` for the object itself (its name, its other components, its parent).
// Objects switched off (or inside a switched-off Group) are skipped. A system that throws an
// exception stops (the Console says which and why); the others go on.
#pragma once

#include "rayengine/Component.h"
#include "rayengine/Log.h"
#include "rayengine/Object.h"
#include "rayengine/Transform.h"
#include "rayengine/detail/Api.h"

#include <cstddef>
#include <exception>
#include <string>
#include <type_traits>
#include <utility>

namespace ray
{
    // Named points in the frame where systems run, in this order. Systems in the same phase run in
    // the order the library lists them (not to be relied on: when one must come after another,
    // put it in a later phase).
    enum class Phase : uint32_t
    {
        // Reading input into components (what the player wants to do this frame).
        Input = 0,
        // Most gameplay: moving, timers, doors, pickups.
        Gameplay = 1,
        // After gameplay: what follows other things (a camera following the player).
        AfterGameplay = 2,
    };
}

namespace ray::detail
{
    template <typename A> struct Param
    {
        using Value = std::remove_cv_t<std::remove_reference_t<A>>;
        static_assert(std::is_reference_v<A> || std::is_same_v<Value, Object>,
            "A system's parameters are components by reference (Type& or const Type&), or ray::Object.");
        static constexpr bool kObject = std::is_same_v<Value, Object>;
        static constexpr bool kTransform = std::is_same_v<Value, Transform>;
        static ParamDesc Describe()
        {
            if constexpr (kObject)
                return { ParamType::Object, nullptr, 0 };
            else if constexpr (kTransform)
                return { ParamType::Transform, nullptr, !std::is_const_v<std::remove_reference_t<A>> };
            else
                return { ParamType::Component, ComponentName<Value>(), !std::is_const_v<std::remove_reference_t<A>> };
        }
        static decltype(auto) Get(void* column, uint64_t object, uint32_t i)
        {
            if constexpr (kObject)
                return Object(object);
            else
                return static_cast<A>(static_cast<Value*>(column)[i]);
        }
    };

    // A system's function, run on a batch of objects; its parameters described for the engine.
    // (Their types are deduced from the function pointer: plain template deduction, which every
    // compiler handles the same way.)
    template <auto F> struct SystemOf
    {
        static inline const char* name = "";
        static inline ParamDesc params[16] = {};

        template <typename... A, size_t... I>
        static void Call(void (*)(A...), void* const* columns, uint64_t object, uint32_t i, std::index_sequence<I...>)
        {
            F(Param<A>::Get(columns[I], object, i)...);
        }
        template <typename... A> static void CallAll(void (*f)(A...), void* const* columns, const uint64_t* objects, uint32_t count)
        {
            for (uint32_t i = 0; i < count; ++i)
                Call(f, columns, objects[i], i, std::index_sequence_for<A...>{});
        }
        template <typename... A> static uint32_t Describe(void (*)(A...))
        {
            static_assert(sizeof...(A) <= 16, "A system takes up to 16 parameters.");
            uint32_t count = 0;
            ((params[count++] = Param<A>::Describe()), ...);
            return count;
        }
        static int Run(void* const* columns, const uint64_t* objects, uint32_t count)
        {
            try
            {
                CallAll(F, columns, objects, count);
                return 0;
            }
            catch (const std::exception& e)
            {
                Log::Error(std::string("System ") + name + " stopped: " + e.what());
            }
            catch (...)
            {
                Log::Error(std::string("System ") + name + " stopped: it threw an exception.");
            }
            return 1;
        }
    };

    // Adds a system to the library's chain as the library loads.
    struct SystemRegistrar
    {
        template <auto F> static SystemDesc Make(const char* name, Phase phase, const char* file, uint32_t line)
        {
            using S = SystemOf<F>;
            S::name = name;
            const uint32_t count = S::Describe(F);
            return { name, static_cast<uint32_t>(phase), S::params, count, &S::Run, file, line, nullptr };
        }
        explicit SystemRegistrar(SystemDesc* desc)
        {
            desc->next = g_systems;
            g_systems = desc;
        }
    };
}

// Declares a system: `Name` (shown in messages), the phase it runs in, its parameters in
// parentheses, then its body in braces, run once per object. Write it in a .cpp file (not a header).
#define RAY_SYSTEM(Name, Phase, Params)                                                                       \
    static void Name Params;                                                                                  \
    static ::ray::detail::SystemDesc Name##_raySystem =                                                       \
        ::ray::detail::SystemRegistrar::Make<&Name>(#Name, Phase, __FILE__, static_cast<uint32_t>(__LINE__)); \
    static const ::ray::detail::SystemRegistrar Name##_rayRegistrar{ &Name##_raySystem };                    \
    static void Name Params
