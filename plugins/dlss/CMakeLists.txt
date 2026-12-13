# RayEngine's DLSS plugin: NVIDIA DLSS Ray Reconstruction behind the engine's denoiser plugin contract.
# A project of its own, never part of the engine's build (docs/plans/denoiser-plugins.md): the engine and its
# editor are built and shipped without anything of NVIDIA's. Windows, Direct3D 12.
#
#   cmake -S plugins/dlss -B build-dlss -G "Visual Studio 18 2026" -A x64
#   cmake --build build-dlss --config Release
#
# makes build-dlss/plugins/ holding RayDlssPlugin.dll, NVIDIA's libraries it loads and their licences: copy that
# folder beside RayEngine.exe (as `plugins`) to have DLSS without the editor's Install step. (The engine's own
# Windows build runs this project and takes RayDlssPlugin.dll and Streamline's MIT libraries from it, not NVIDIA's
# DLSS library: RAYENGINE_BUNDLE_DLSS_PLUGIN in the engine's CMakeLists.txt.) Setting the build up downloads NVIDIA's Streamline SDK (its source
# MIT; the DLSS libraries in it under the NVIDIA RTX SDKs License) into the build folder: whoever builds or
# installs the plugin accepts NVIDIA's terms. Nothing of NVIDIA's goes into the repository.
cmake_minimum_required(VERSION 3.24)
project(RayDlssPlugin LANGUAGES CXX)

if (NOT WIN32)
    message(FATAL_ERROR "The DLSS plugin is Windows only (Streamline ships Windows libraries).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(RAY_DLSS_PLUGIN_OUTPUT "${CMAKE_BINARY_DIR}/plugins")
# (Streamline's own CMakeLists copies its libraries into the runtime output folder: beside the plugin.)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${RAY_DLSS_PLUGIN_OUTPUT}")
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${config} "${RAY_DLSS_PLUGIN_OUTPUT}")
endforeach()

# Streamline 2.14.16 with DLSS 310.9.16 (the version the engine used while DLSS was built in, 2026-11-23). x64.
set(RAY_STREAMLINE_URL "https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip")
set(RAY_STREAMLINE_SHA256 "32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b")
set(RAY_STREAMLINE_DIR "${CMAKE_BINARY_DIR}/_deps/streamline-sdk")
set(STREAMLINE_FEATURE_DLSS_RR ON CACHE BOOL "" FORCE)
# Streamline's own CMakeLists calls add_custom_command(TARGET ...) without POST_BUILD, which CMake 3.31+ warns
# about (CMP0175) on every configure; harmless, and the old behaviour is what it means.
set(CMAKE_POLICY_DEFAULT_CMP0175 OLD)
include(FetchContent)
FetchContent_Declare(streamline
    URL ${RAY_STREAMLINE_URL}
    URL_HASH SHA256=${RAY_STREAMLINE_SHA256}
    SOURCE_DIR ${RAY_STREAMLINE_DIR}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(streamline)

add_library(RayDlssPlugin SHARED DlssPlugin.cpp)
target_include_directories(RayDlssPlugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
target_link_libraries(RayDlssPlugin PRIVATE streamline wintrust crypt32)   # (the two: sl_security.h's signature check)
target_compile_options(RayDlssPlugin PRIVATE /utf-8 /permissive- /W3)
# Streamline's library is loaded on first use, not with the plugin (DlssPlugin.cpp, BeforeDevice: its signature is
# checked first, and the engine reads the plugin's record before any of NVIDIA's code runs).
target_link_options(RayDlssPlugin PRIVATE /DELAYLOAD:sl.interposer.dll)
target_link_libraries(RayDlssPlugin PRIVATE delayimp)
set_target_properties(RayDlssPlugin PROPERTIES OUTPUT_NAME RayDlssPlugin)

# The licences travel with the libraries they cover.
foreach(entry "license.txt|Streamline-LICENSE.txt" "bin/x64/nvngx_dlss.license.txt|DLSS-LICENSE.txt")
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 from)
    list(GET parts 1 to)
    if (EXISTS "${RAY_STREAMLINE_DIR}/${from}")
        configure_file("${RAY_STREAMLINE_DIR}/${from}" "${RAY_DLSS_PLUGIN_OUTPUT}/${to}" COPYONLY)
    else()
        message(WARNING "Streamline's ${from} wasn't found: copy NVIDIA's licence beside the plugin by hand")
    endif()
endforeach()
