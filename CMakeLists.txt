# RayEngine
# Copyright (c) 2026 Tyler Ray.

cmake_minimum_required(VERSION 3.20)
project(RayEngine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
if (APPLE)
    enable_language(OBJC OBJCXX)   # (the Mac's window, and GLFW's. Before any library turns one on for its own folder only.)
    set(CMAKE_OBJCXX_STANDARD 20)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# All executables and compiled shaders land in build/bin.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/bin")
endforeach()

# Donut's half-float code needs F16C on x86-64 GCC/Clang (MSVC enables it implicitly).
if (NOT MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    string(APPEND CMAKE_CXX_FLAGS " -mf16c")
endif()
if (APPLE)
    # Clang on ARM otherwise joins a multiply and an add into one step that rounds once, not twice, and simulations
    # (AI agents, physics) then come out differently from a PC's.
    string(APPEND CMAKE_C_FLAGS " -ffp-contract=off")
    string(APPEND CMAKE_CXX_FLAGS " -ffp-contract=off")
    # Source files named from the repository's top, not from this Mac's folders: libraries put their files' names in
    # error messages, and a downloaded app would carry its builder's account name (cmake/PackageMac.cmake checks).
    foreach(language C CXX OBJC OBJCXX)
        string(APPEND CMAKE_${language}_FLAGS " \"-ffile-prefix-map=${CMAKE_SOURCE_DIR}/=\" \"-ffile-prefix-map=${CMAKE_BINARY_DIR}/=\"")
    endforeach()
endif()

# ---- Shader compiler (DXC), downloaded once into external/dxc -----------------
include(cmake/FetchDxc.cmake)
include(cmake/FetchDxcMatrix.cmake)

# ---- Dear ImGui, docking edition (MIT) -------------------------------------------
# The editor's panels dock like Unity's, which needs ImGui's docking branch. It is pinned at
# 1.92.9b (2026-11-12, for the Inspector's word-wrapped text box; Donut ships 1.92.2b, and its
# renderer builds against this one unchanged) and defined here first: Donut uses an existing `imgui` target
# instead of building its own copy (external/donut/thirdparty/CMakeLists.txt), so nothing in
# external/donut changes.
set(RAY_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui")
add_library(imgui STATIC
    ${RAY_IMGUI_DIR}/imgui.cpp
    ${RAY_IMGUI_DIR}/imgui_draw.cpp
    ${RAY_IMGUI_DIR}/imgui_tables.cpp
    ${RAY_IMGUI_DIR}/imgui_widgets.cpp
    ${RAY_IMGUI_DIR}/imgui_demo.cpp)
target_include_directories(imgui PUBLIC ${RAY_IMGUI_DIR})
# 32-bit indices: a draw list past 65,536 vertices (a Mesh collider's wireframe: four per line)
# otherwise wraps its indices round, and the panel fills with stretched triangles of the font
# texture. Donut's renderer reads the index size from ImDrawIdx.
target_compile_definitions(imgui PUBLIC ImDrawIdx=ImU32)
set_target_properties(imgui PROPERTIES FOLDER "Third Party")

# ---- ImGuizmo (MIT): the editor's move, rotate and scale gizmos -------------------
# Pinned at tag 1.10, written for ImGui 1.92.8's drawing calls (thickness before flags), as ours is
# since 2026-11-12 (1.9, for older ImGui, compiles against it but draws its rotate circles wrong:
# ImGui reports "Did you swap 'thickness' and 'flags'?" every frame).
add_library(imguizmo STATIC ${CMAKE_CURRENT_SOURCE_DIR}/external/imguizmo/src/ImGuizmo.cpp)
target_include_directories(imguizmo PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/external/imguizmo/src)
target_link_libraries(imguizmo PUBLIC imgui)
set_target_properties(imguizmo PROPERTIES FOLDER "Third Party")

# ---- Donut / NVRHI (MIT) -------------------------------------------------------
set(DONUT_WITH_DX11 OFF CACHE BOOL "" FORCE)
set(DONUT_WITH_AUDIO OFF CACHE BOOL "" FORCE)
# No vendor's denoiser is built into the engine: DLSS Ray Reconstruction is a plugin, plugins/dlss, a project of its
# own (docs/plans/denoiser-plugins.md). A Windows build runs that project and puts beside the editor, in
# bin/plugins, our plugin and Streamline's libraries (MIT, NVIDIA's signed builds, as Donut is NVIDIA's and MIT:
# 2026-12-08), dormant until the user installs NVIDIA's DLSS library from the editor (Install), which is
# never built in, bundled or copied here. OFF: nothing of it is built or bundled.
if (WIN32)
    option(RAYENGINE_BUNDLE_DLSS_PLUGIN "Build plugins/dlss and put it, with Streamline's MIT libraries, in bin/plugins (not NVIDIA's DLSS library)" ON)
else()
    set(RAYENGINE_BUNDLE_DLSS_PLUGIN OFF)
endif()
# Linux's DLSS plugin: our half only, built from our own source with none of NVIDIA's files (plugins/dlss-linux).
set(RAY_DLSS_LINUX_PLUGIN OFF)
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    option(RAYENGINE_DLSS_LINUX_PLUGIN "Build plugins/dlss-linux into bin/plugins (our code only; NVIDIA's files come with the editor's Install)" ON)
    set(RAY_DLSS_LINUX_PLUGIN ${RAYENGINE_DLSS_LINUX_PLUGIN})
endif()
# What builds before 2026-12-08 left beside the exe (DLSS was built in then, and its libraries were copied there):
# removed, so nothing packages them, copies them into a game or loads them. Streamline's now live in bin/plugins,
# NVIDIA's DLSS library only where the user installed it.
file(GLOB RAY_STALE_NVIDIA_FILES "${CMAKE_BINARY_DIR}/bin/nvngx_*.dll" "${CMAKE_BINARY_DIR}/bin/sl.*.dll"
    "${CMAKE_BINARY_DIR}/bin/nvngx_*.license.txt")
if (RAY_STALE_NVIDIA_FILES)
    message(STATUS "Removing files an older build left beside the exe: ${RAY_STALE_NVIDIA_FILES}")
    file(REMOVE ${RAY_STALE_NVIDIA_FILES})
endif()
if (RAYENGINE_BUNDLE_DLSS_PLUGIN)
    include(ExternalProject)
    set(RAY_DLSS_PLUGIN_BUILD "${CMAKE_BINARY_DIR}/_dlss-plugin")
    ExternalProject_Add(RayDlssPluginBuild
        SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/plugins/dlss"
        BINARY_DIR "${RAY_DLSS_PLUGIN_BUILD}"
        BUILD_COMMAND "${CMAKE_COMMAND}" --build "${RAY_DLSS_PLUGIN_BUILD}" --config $<CONFIG>
        INSTALL_COMMAND ""
        BUILD_ALWAYS ON)
    # Only these: our plugin, Streamline's four libraries and Streamline's licence (MIT: the SDK's license.txt, and
    # no other licence file in it covers them; the author listed them, 2026-12-08). Not NVIDIA's DLSS library
    # (nvngx_dlssd.dll, under nvngx_dlss.license.txt: the NVIDIA RTX SDKs License).
    set(RAY_DLSS_PLUGIN_COPIES "")
    foreach(file RayDlssPlugin.dll sl.interposer.dll sl.common.dll sl.pcl.dll sl.dlss_d.dll)
        list(APPEND RAY_DLSS_PLUGIN_COPIES COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${RAY_DLSS_PLUGIN_BUILD}/plugins/${file}" "${CMAKE_BINARY_DIR}/bin/plugins/${file}")
    endforeach()
    # Streamline's licence goes with every other notice, in bin/licenses (2026-12-09: "its a bit confusing to
    # have it in plugins"), and out of bin/plugins where builds of 2026-12-08 put it.
    list(APPEND RAY_DLSS_PLUGIN_COPIES
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/bin/licenses"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAY_DLSS_PLUGIN_BUILD}/plugins/Streamline-LICENSE.txt"
            "${CMAKE_BINARY_DIR}/bin/licenses/Streamline-LICENSE.txt"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${CMAKE_BINARY_DIR}/bin/plugins/Streamline-LICENSE.txt")
    add_custom_target(RayDlssPluginBundle ALL
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/bin/plugins"
        ${RAY_DLSS_PLUGIN_COPIES}
        COMMENT "The DLSS plugin and Streamline's libraries into bin/plugins")
    add_dependencies(RayDlssPluginBundle RayDlssPluginBuild)
    set_target_properties(RayDlssPluginBuild RayDlssPluginBundle PROPERTIES FOLDER "RayEngine")
endif()
# AMD FidelityFX Super Resolution 3.1 (MIT; the FidelityFX SDK's v1.1.4): a second way to enlarge RayDenoiser's picture
# (at Native, to smooth its edges). Only what the build uses is downloaded when the build is set up, into the build folder
# (the SDK's repository is about 550 MB with its samples): its API's headers, AMD's signed DLL (the SDK requires
# applications to use it, one for DirectX 12 and one for Vulkan; copied beside the exe and loaded at run time) and the licence. Each file is checked against
# its SHA-256; a failed download warns and the build goes on without FSR. On Linux, where AMD ships no library, the
# source one is built from instead (cmake/FsrLinux.cmake).
if (WIN32 OR (UNIX AND NOT APPLE))
    option(RAYENGINE_WITH_FSR "AMD FSR 3.1 as RayDenoiser's other enlarging (downloaded at configure time)" ON)
else()
    set(RAYENGINE_WITH_FSR OFF)
endif()
set(RAY_FSR_FOUND OFF)
if (RAYENGINE_WITH_FSR)
    set(RAY_FSR_COMMIT "c6efa6bf7f2027b3ec94f28578bb5965eabb9e55")   # (tag v1.1.4, "AMD FidelityFX SDK 1.1.4")
    set(RAY_FSR_DIR "${CMAKE_BINARY_DIR}/_deps/fidelityfx-sdk")
    set(RAY_FSR_FILES
        "ffx-api/include/ffx_api/ffx_api.h|408b4203545e8299ed188fbb1d9ddfe0932b73ea6e8b14fe10edcf1f45771561"
        "ffx-api/include/ffx_api/ffx_api_types.h|dee2782813d22047c068e0fb27d1347324f8ce79d280a4672848b3b294cb12fe"
        "ffx-api/include/ffx_api/ffx_api_loader.h|7be51b7bf1e640b84c0c7f22a9db50a6816debce3755b51224e56c89501659c3"
        "ffx-api/include/ffx_api/ffx_upscale.h|1155bcdcea9c10e6a95507bc9422ca062a853ac84250f0b09a637a66836b3ac1"
        "ffx-api/include/ffx_api/dx12/ffx_api_dx12.h|215804fba316acb81d2c463b6bbce36c53cc63465c15b8c9858554c8111fae24"
        "ffx-api/include/ffx_api/vk/ffx_api_vk.h|a50a8d5ff5689a10a6ce378f2df5569fd880c89ec46e8356aaf35eb40512edd9"
        "PrebuiltSignedDLL/amd_fidelityfx_vk.dll|a1624cc4238fef046f30c4d80ce3f47be63fc5f5373f49e3ee9edb9960f54c78"
        "PrebuiltSignedDLL/amd_fidelityfx_dx12.dll|12a5081257ec95b0b53ad51b4a87fb3c03f97fe0bbb59f9496968f8d50ef93a6"
        "LICENSE.txt|82cf74fc23885107c7f69249ac3f1dac55898ff68320eb2c753984cae6b2d78a")
    if (NOT WIN32)
        include(cmake/FsrLinux.cmake)
        set(RAY_FSR_FILES ${RAY_FSR_LINUX_FILES})
    endif()
    set(RAY_FSR_FOUND ON)
    foreach(entry IN LISTS RAY_FSR_FILES)
        string(REPLACE "|" ";" parts "${entry}")
        list(GET parts 0 path)
        list(GET parts 1 expected)
        set(dest "${RAY_FSR_DIR}/${path}")
        set(have "")
        if (EXISTS "${dest}")
            file(SHA256 "${dest}" have)
        endif()
        if (NOT have STREQUAL expected)
            message(STATUS "Downloading the FidelityFX SDK's ${path}")
            file(DOWNLOAD "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/${RAY_FSR_COMMIT}/${path}"
                "${dest}" STATUS status TLS_VERIFY ON)
            list(GET status 0 code)
            set(have "")
            if (code EQUAL 0)
                file(SHA256 "${dest}" have)
            endif()
            if (NOT have STREQUAL expected)
                file(REMOVE "${dest}")
                message(WARNING "The FidelityFX SDK's ${path} didn't download (${status}) or isn't the one expected: built without FSR 3.1")
                set(RAY_FSR_FOUND OFF)
                break()
            endif()
        endif()
    endforeach()
endif()
set(DONUT_WITH_STREAMLINE OFF CACHE BOOL "" FORCE)
# EXR pictures (2026-11-16): textures through Donut's texture cache, heightmaps and weight maps through
# assets/ExrImage (the same tinyexr; its implementation compiled once, in Donut's texture cache).
set(DONUT_WITH_TINYEXR ON CACHE BOOL "" FORCE)
set(DONUT_WITH_LZ4 OFF CACHE BOOL "" FORCE)
set(DONUT_WITH_MINIZ OFF CACHE BOOL "" FORCE)
set(NVRHI_FETCH_VULKAN_HEADERS ON CACHE BOOL "" FORCE)
set(SHADERMAKE_FIND_DXC OFF CACHE BOOL "" FORCE)
set(SHADERMAKE_FIND_DXC_SPIRV OFF CACHE BOOL "" FORCE)
set(SHADERMAKE_FIND_FXC OFF CACHE BOOL "" FORCE)
set(SHADERMAKE_BIN_OUTPUT_PATH "${CMAKE_BINARY_DIR}/bin" CACHE STRING "" FORCE)
set(DONUT_SHADERS_OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin/shaders/framework")
# The D3D12 Agility SDK (Microsoft's redistributable DirectX 12 runtime, two DLLs in bin/D3D12):
# DXR 1.2's opacity micromaps and Shader Model 6.9 (performance P4, 2026-10-19), which the
# Windows runtime doesn't have yet. Downloaded from NuGet when the build is set up, into the build
# folder (nothing under external/ changes). Needs a driver with DXR 1.2 and SM 6.9 (every NVIDIA RTX
# GPU with a 2026 driver).
if (WIN32)
    set(NVRHI_D3D12_WITH_DXR12_OPACITY_MICROMAP ON CACHE BOOL "" FORCE)
    # (1.621: Shader Model 6.10's matrix operations, which RayDenoiser's network runs on (raydenoiser-engine,
    # 2026-12-04). The engine's own shaders stay at 6.9: only RayDenoiser's need 6.10 and a driver with it.)
    set(DONUT_D3D_AGILITY_SDK_URL "https://www.nuget.org/api/v2/package/Microsoft.Direct3D.D3D12/1.621.0")
    set(DONUT_D3D_AGILITY_SDK_FETCH_DIR "${CMAKE_BINARY_DIR}/_deps/agility-sdk" CACHE STRING "" FORCE)
    include(external/donut/cmake/FetchAgilitySDK.cmake)
    if (NOT DONUT_D3D_AGILITY_SDK_ENABLED)
        message(FATAL_ERROR "The D3D12 Agility SDK couldn't be set up (downloaded from ${DONUT_D3D_AGILITY_SDK_URL}).")
    endif()
endif()
if (APPLE)
    # Donut asks for this library by name; a Mac's standard library has it built in.
    add_library(stdc++fs INTERFACE)
endif()
add_subdirectory(external/donut)
if (APPLE)
    foreach(_target donut_core donut_engine donut_app)
        target_compile_options(${_target} PRIVATE -include "${CMAKE_SOURCE_DIR}/cmake/MacDonut.h")
    endforeach()
endif()

# ---- flecs (MIT) -----------------------------------------------------------------
set(FLECS_SHARED OFF CACHE BOOL "" FORCE)
set(FLECS_STATIC ON CACHE BOOL "" FORCE)
set(FLECS_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(external/flecs)

# ---- ufbx (MIT or public domain): FBX import. One C file, built as a small library. ----
add_library(ufbx STATIC external/ufbx/ufbx.c)
target_include_directories(ufbx PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/external/ufbx")
set_target_properties(ufbx PROPERTIES FOLDER "Third Party")

# ---- MikkTSpace (zlib licence, Morten Mikkelsen): tangents for normal maps, as Blender, Substance,
# Unity and Unreal compute them, so baked normal maps look as they did where they were made. ----
add_library(mikktspace STATIC external/mikktspace/mikktspace.c)
target_include_directories(mikktspace PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/external/mikktspace")
set_target_properties(mikktspace PROPERTIES FOLDER "Third Party")

# ---- Jolt Physics (MIT): physics while playing (decision 0013; docs/plans/physics.md) ----------
# The library only (no samples, tests, viewer, GPU compute or install), with the engine's runtime
# library (the DLL one) and without Jolt's own debug renderer and profiler.
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "" FORCE)
add_subdirectory(external/jolt/Build)
set_target_properties(Jolt PROPERTIES FOLDER "Third Party")

# ---- Recast & Detour (zlib): AI navigation (docs/plans/navigation.md). Recast builds navigation
# meshes, Detour holds them and finds paths; their own CMake's demo, tests and install left out, so
# just the two libraries' sources. 64-bit polygon references: room for a big terrain's tiles.
file(GLOB RECAST_DETOUR_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/external/recastnavigation/Recast/Source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/recastnavigation/Detour/Source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/recastnavigation/DetourCrowd/Source/*.cpp")
add_library(RecastDetour STATIC ${RECAST_DETOUR_SOURCES})
target_include_directories(RecastDetour PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/external/recastnavigation/Recast/Include"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/recastnavigation/Detour/Include"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/recastnavigation/DetourCrowd/Include")
target_compile_definitions(RecastDetour PUBLIC DT_POLYREF64)
if (NOT MSVC)
    target_compile_options(RecastDetour PRIVATE -w)
endif()
set_target_properties(RecastDetour PROPERTIES FOLDER "Third Party")

# ---- FreeType (FreeType Licence: a credit line; THIRD_PARTY.md) and HarfBuzz (MIT-style): game UI's
# text (docs/plans/ui.md, U2). FreeType reads a font file and draws each letter (its distances to the
# edge worked out in ui/UiText: FreeType's own SDF renderers were 20 to 50 times slower); HarfBuzz places the letters (kerning, ligatures). Neither needs the other here:
# HarfBuzz reads the font itself. No zlib, bzip2, PNG or Brotli fonts (compressed and colour-emoji
# fonts), so nothing is looked for on the system.
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
add_subdirectory(external/freetype EXCLUDE_FROM_ALL)
set_target_properties(freetype PROPERTIES FOLDER "Third Party")
add_library(harfbuzz STATIC external/harfbuzz/src/harfbuzz.cc)
target_include_directories(harfbuzz PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/external/harfbuzz/src")
target_compile_definitions(harfbuzz PRIVATE HB_NO_MT)   # (shaped on one thread: the UI's)
set_target_properties(harfbuzz PROPERTIES FOLDER "Third Party")

# ---- RayEngine ------------------------------------------------------------------
# Every shader's model (decision 0011: 6.9, for opacity micromaps), the engine's and a project's.
set(RAY_SHADER_MODEL 6_9)
# (16-bit types stay on: nothing of ours is known to need them, but turning them off is untested.)
# (-fspv-max-id: for Vulkan only, DirectX's compiler passes over it. Room for numbers while a pass that holds every
# library shader is being compiled: with Skin, 2026-12-22, the camera's went over the default. The finished
# shader is numbered again, 142,000 of the 4,194,303 a driver has to take.)
set(RAY_SHADER_OPTIONS "-enable-16bit-types -fspv-max-id FFFFFF")
if (APPLE)
    # Metal has neither opacity micromaps nor ray reordering, and Apple's converter refuses a shader that asks for them.
    string(APPEND RAY_SHADER_OPTIONS " -DRAY_METAL -DRAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS=RAYQUERY_FLAG_NONE")
    include(cmake/MacNri.cmake)   # (the Mac's graphics layer: decision 0023)
endif()
add_subdirectory(shaders)
add_subdirectory(src)
if (RAYENGINE_BUNDLE_DLSS_PLUGIN)
    add_dependencies(RayEngine RayDlssPluginBundle)   # (so building the editor alone brings the plugin too)
endif()

if (RAY_DLSS_LINUX_PLUGIN)
    add_subdirectory(plugins/dlss-linux)
    add_dependencies(RayEngine RayDlssLinuxPlugin)
endif()

# ---- Tests (no GPU needed) ---------------------------------------------------------
enable_testing()
add_subdirectory(tests)
if (APPLE)
    add_subdirectory(tools/nritrial)   # (built only when asked for)
endif()

set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT RayEngine)

# ---- Shareable build (see cmake/Packaging.cmake) ----------------------------------
include(cmake/Packaging.cmake)
