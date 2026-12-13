# RayDenoiser's shaders (docs/plans/raydenoiser.md, raydenoiser-engine): Shader Model 6.10, for its matrix operations,
# compiled by the second DXC (cmake/FetchDxcMatrix.cmake) into bin/shaders/raydenoiser/dxil. Apart from the engine's
# shaders, which stay at 6.9 with their own compiler: a driver without 6.10 still runs everything else. D3D12 only.
if (NOT WIN32 OR NOT RAY_DXC_MATRIX_EXE OR NOT DONUT_WITH_DX12)
    return()
endif()

set(SHADERMAKE_DXC_PATH "${RAY_DXC_MATRIX_EXE}")   # (this folder only: shadows the engine's compiler)
donut_compile_shaders(
    TARGET RayDenoiserShaders
    CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/Shaders.cfg"
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/Conv3x3.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/Conv3x3_8.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/Frame.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/Renderer.hlsl"
    FOLDER "RayEngine"
    INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/.."
    IGNORE_INCLUDES "dx/linalg.h"   # (DXC 1.10's own header, inside the compiler: ShaderMake can't find it to track)
    SHADER_MODEL 6_10
    SHADERMAKE_OPTIONS "--compilerOptions=-enable-16bit-types"
    DXIL "${CMAKE_BINARY_DIR}/bin/shaders/raydenoiser/dxil")
set(RAY_HAS_RAYDENOISER_SHADERS ON PARENT_SCOPE)
