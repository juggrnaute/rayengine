// RayEngine - built into every project's code library by cmake/ProjectCode.cmake: the one function
// the engine looks for when it loads the library. It hands the engine the components and systems
// the library's RAY_COMPONENT and RAY_SYSTEM lines listed, and keeps the engine's table of calls
// for the public headers to use (decision 0012).

#include <rayengine/detail/Api.h>

RAY_CODE_EXPORT const ray::detail::Module* RayCodeLoad(const ray::detail::EngineApi* api)
{
    static ray::detail::Module module{};
    if (!api || api->version != ray::detail::kApiVersion)
        return nullptr;   // built against other headers: the engine says so and builds it again
    ray::detail::g_api = api;
    module = { ray::detail::kApiVersion, ray::detail::g_components, ray::detail::g_systems, ray::detail::g_saved };
    return &module;
}
