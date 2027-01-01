# RayDenoiser's shaders (docs/plans/raydenoiser.md, raydenoiser-engine), for both graphics APIs; the network's matrix
# tiles go through Platform.hlsli.
# - DirectX 12 (Windows): Shader Model 6.10, for its matrix operations, compiled by the second DXC
#   (cmake/FetchDxcMatrix.cmake) into bin/shaders/raydenoiser/dxil. Apart from the engine's shaders, which stay at 6.9
#   with their own compiler: a driver without 6.10 still runs everything else.
# - Vulkan (Linux, and Windows' --api vulkan): SPIR-V 1.6, for the cooperative matrices (VK_KHR_cooperative_matrix),
#   compiled by the engine's own DXC (inline SPIR-V: no header of DXC's) into bin/shaders/raydenoiser/spirv.
set(_sources "${CMAKE_CURRENT_SOURCE_DIR}/Conv3x3.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/Conv3x3_8.hlsl"
    "${CMAKE_CURRENT_SOURCE_DIR}/Conv3x3_8Fast.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/Conv3x3_8Load.hlsli"
    "${CMAKE_CURRENT_SOURCE_DIR}/Couple.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/CoupleGain.hlsli"
    "${CMAKE_CURRENT_SOURCE_DIR}/Frame.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/Renderer.hlsl"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platform.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/Watch.hlsl")
set(_targets "")

if (DONUT_WITH_VULKAN)
    donut_compile_shaders(
        TARGET RayDenoiserShadersSpirv
        CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/Shaders.cfg"
        SOURCES ${_sources}
        FOLDER "RayEngine"
        INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/.."
        IGNORE_INCLUDES "dx/linalg.h"
        SHADER_MODEL 6_6
        VULKAN_VERSION 1.3   # (SPIR-V 1.6: what the cooperative matrices need)
        SHADERMAKE_OPTIONS "--compilerOptions=-enable-16bit-types"
        SPIRV_DXC "${CMAKE_BINARY_DIR}/bin/shaders/raydenoiser/spirv")
    list(APPEND _targets RayDenoiserShadersSpirv)
endif()

if (WIN32 AND RAY_DXC_MATRIX_EXE AND DONUT_WITH_DX12)
    set(SHADERMAKE_DXC_PATH "${RAY_DXC_MATRIX_EXE}")   # (this folder only: shadows the engine's compiler)
    donut_compile_shaders(
        TARGET RayDenoiserShadersDxil
        CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/Shaders.cfg"
        SOURCES ${_sources}
        FOLDER "RayEngine"
        INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/.."
        IGNORE_INCLUDES "dx/linalg.h"   # (DXC 1.10's own header, inside the compiler: ShaderMake can't find it to track)
        SHADER_MODEL 6_10
        SHADERMAKE_OPTIONS "--compilerOptions=-enable-16bit-types"
        DXIL "${CMAKE_BINARY_DIR}/bin/shaders/raydenoiser/dxil")
    list(APPEND _targets RayDenoiserShadersDxil)
endif()

if (_targets)
    add_custom_target(RayDenoiserShaders DEPENDS ${_targets})
    set_target_properties(RayDenoiserShaders PROPERTIES FOLDER "RayEngine")
    set(RAY_HAS_RAYDENOISER_SHADERS ON PARENT_SCOPE)
endif()
