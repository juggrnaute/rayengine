# RayEngine shaders, compiled with ShaderMake (from Donut) into build/bin/shaders/rayengine/<api>.

include("${CMAKE_SOURCE_DIR}/external/donut/compileshaders.cmake")

if (APPLE)
    # A Mac takes DirectX 12's shaders (DXIL), which Apple's converter turns into Metal's (docs/plans/mac.md). For this
    # folder only: no DirectX code is built, and Vulkan's is but isn't used.
    set(DONUT_WITH_DX12 ON)
    set(DONUT_WITH_VULKAN OFF)
    # Donut's own, which its build makes only for the graphics APIs it's built with.
    donut_compile_shaders(
        TARGET RayDonutShadersDxil
        PROJECT_NAME "Donut"
        CONFIG "${CMAKE_SOURCE_DIR}/external/donut/shaders/DonutShaders.cfg"
        SOURCES "${CMAKE_SOURCE_DIR}/external/donut/shaders/DonutShaders.cfg"
        FOLDER "RayEngine"
        DXIL "${DONUT_SHADERS_OUTPUT_DIR}/dxil")
endif()

set(RAY_SHADER_SOURCES
    Shaders.cfg
    ShadersVulkan.cfg
    ShaderParameters.h
    SceneAccess.hlsli
    SceneTypes.h
    PathTrace.hlsl
    PathTraceDxr.hlsl
    pathtrace/PathTraceCommon.hlsli
    pathtrace/PathTracePath.hlsli
    LightingParameters.h
    DenoiserParameters.h
    FogParameters.h
    FogPassParameters.h
    surface/Surface.hlsli
    surface/SurfaceShading.hlsli
    surface/Transparent.hlsli
    Sun.hlsli
    SunParameters.h
    LocalLights.h
    surface/SurfaceProperties.hlsli
    surface/SurfaceShaders.hlsli
    surface/SurfaceShaders.generated.hlsli
    surface/RayCone.h
    library/Standard.surface.hlsl
    library/Transparent.surface.hlsl
    library/Translucent.surface.hlsl
    library/Terrain.surface.hlsl
    fog/FogCommon.hlsli
    fog/FogLight.hlsl
    fog/FogAccumulate.hlsl
    fog/FogIntegrate.hlsl
    fog/FogSpikeReduce.hlsl
    lighting/Bridge.hlsli
    lighting/PrepareLights.hlsl
    lighting/GBufferInitial.hlsl
    lighting/DirectShade.hlsl
    lighting/SkinLight.hlsl
    lighting/HairLight.hlsl
    HairPack.h
    HairScatter.h
    pathtrace/ReferenceHair.hlsli
    HairStrands.hlsli
    SkinCurve.h
    lighting/BounceLight.hlsli
    lighting/PathTracer.hlsli
    lighting/PTInitialSampling.hlsl
    lighting/PTPathsDxr.hlsl
    lighting/PTPathsReorder.hlsl
    lighting/GBufferDxr.hlsl
    lighting/GBufferCommon.hlsli
    lighting/UnitVector.hlsli
    lighting/Reorder.hlsli
    lighting/PathPipeline.hlsli
    lighting/DlssInputs.hlsl
    lighting/Denoising.hlsli
    lighting/ReflectanceTable.generated.inc
    lighting/FogOverPixel.hlsli
    lighting/SpecularMotion.hlsli
    lighting/Composite.hlsl
    lighting/FrostBlur.hlsl
    LightTree.h
    lighting/LightTreeBuild.hlsl
    lighting/OwnLights.hlsli
    lighting/FogReflection.hlsl
    lighting/ReflectionLayer.hlsl
    BrdfMirror.h
    bench/DeformBench.hlsl
    deform/Deform.hlsl
    deform/DeformParameters.h
    deform/Lean.hlsl
    deform/LeanParameters.h
    deform/Skin.hlsl
    deform/SkinParameters.h
    surface/EngineBlock.h
    surface/Wind.hlsli
    surface/Terrain.hlsli
    surface/Noise.hlsli
    bench/DeformBenchParameters.h
    post/Post.hlsl
    post/PostParameters.h
    post/ToneCurves.h
    post/Grading.h
    post/GradingLut.hlsl
    post/Lens.h
    post/AutoExposure.h
    post/Exposure.hlsl
    post/DepthOfField.h
    post/DepthOfField.hlsl
    sky/Sky.hlsl
    sky/Clouds.hlsli
    sky/CloudGeometry.h
    water/Ocean.hlsl
    water/OceanSpectrum.h
    water/WaterLight.h
    water/Foam.h
    water/Ripples.hlsl
    water/Ripples.hlsl
    water/Foam.h
    water/Shore.hlsl
    water/Shore.h
    water/ShoreWaves.hlsli
    surface/Ocean.hlsli
    SkyParameters.h
    Atmosphere.h
    EditorParameters.h
    editor/Pick.hlsl
    editor/InstanceIds.hlsl
    editor/SelectionOutline.hlsl
    surface/Particle.hlsli
    particles/Particles.h
    particles/Simulate.hlsl
    particles/Draw.hlsl
    fog/FogParticles.hlsl
    particles/Lights.hlsl
    particles/Shapes.hlsl
    particles/SolidInstances.hlsl
    particles/ParticleShapes.hlsli
    particles/ParticleShape.hlsli
    pathtrace/ReferenceParticles.hlsli
    pathtrace/ReferenceSmoke.hlsli
    fog/FogSmoke.hlsl
    VolumeBoxes.h
    fog/VolumeBoxes.hlsli
    fog/VolumeRun.hlsli
    fog/VolumeFill.hlsl
    fog/VolumeLights.hlsl
    ui/UiParameters.h
    ui/Ui.hlsl)

set(_out "${CMAKE_BINARY_DIR}/bin/shaders/rayengine")
# A new compiler or shader model compiles every shader again: the compiler only remakes a shader
# older than its sources, so ones made by the old compiler would stay (2026-10-19: DXC 1.8's
# preview 6.9 shaders, refused by the runtime, stayed after the switch to 1.9). Checked when the
# build is set up, which a branch with another compiler causes; costs nothing otherwise.
set(_toolchain "DXC ${RAY_DXC_VERSION}, Shader Model ${RAY_SHADER_MODEL}")
if (APPLE)
    string(APPEND _toolchain ", for Metal")
endif()
set(_toolchainFile "${CMAKE_BINARY_DIR}/bin/shaders/toolchain.txt")
set(_toolchainBefore "")
if (EXISTS "${_toolchainFile}")
    file(READ "${_toolchainFile}" _toolchainBefore)
endif()
if (NOT _toolchainBefore STREQUAL _toolchain)
    if (EXISTS "${_out}")
        message(STATUS "Shader compiler changed (now ${_toolchain}): every shader is compiled again")
    endif()
    file(REMOVE_RECURSE "${_out}")
    file(WRITE "${_toolchainFile}" "${_toolchain}")
endif()
# The same when the list of shaders changes (Shaders.cfg): the compiler makes what the list names and never
# removes what it once made, so a pass taken out of the engine stayed in the folder, and a package and every game
# took the folder whole (the passes that ran RTXDI's code were still there on 2026-12-08, the day RTXDI left).
# Costs a full compile on the first build after the list changes.
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/Shaders.cfg" _shaderSet)
set(_shaderSetFile "${CMAKE_BINARY_DIR}/bin/shaders/shader-set.txt")
set(_shaderSetBefore "")
if (EXISTS "${_shaderSetFile}")
    file(READ "${_shaderSetFile}" _shaderSetBefore)
endif()
if (NOT _shaderSetBefore STREQUAL _shaderSet)
    if (EXISTS "${_out}")
        message(STATUS "The list of shaders changed: every shader is compiled again, and those no longer listed are gone")
    endif()
    file(REMOVE_RECURSE "${_out}")
    file(WRITE "${_shaderSetFile}" "${_shaderSet}")
endif()
set(_dxil "")
set(_spirv "")
if (DONUT_WITH_DX12)
    set(_dxil DXIL "${_out}/dxil")
endif()
if (DONUT_WITH_VULKAN)
    set(_spirv SPIRV_DXC "${_out}/spirv")
endif()

donut_compile_shaders(
    TARGET RayEngineShaders
    CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/Shaders.cfg"
    SOURCES ${RAY_SHADER_SOURCES}
    FOLDER "RayEngine"
    INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}"
    # (The project's generated file exists only when the editor compiles a project's shaders: S3.)
    IGNORE_INCLUDES "donut/core/math/math.h" "cstdint" "cmath" "cstring" "ProjectSurfaceShaders.generated.hlsli"
    SHADER_MODEL ${RAY_SHADER_MODEL}
    SHADERMAKE_OPTIONS "\"--compilerOptions=${RAY_SHADER_OPTIONS}\""
    ${_dxil}
    ${_spirv})

# The ones only Vulkan has (ShadersVulkan.cfg), into the same folder.
if (DONUT_WITH_VULKAN)
    donut_compile_shaders(
        TARGET RayEngineShadersVulkan
        CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/ShadersVulkan.cfg"
        SOURCES ShadersVulkan.cfg lighting/PTPathsReorder.hlsl
        FOLDER "RayEngine"
        INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}"
        IGNORE_INCLUDES "donut/core/math/math.h" "cstdint" "cmath" "cstring" "ProjectSurfaceShaders.generated.hlsli"
        SHADER_MODEL ${RAY_SHADER_MODEL}
        SHADERMAKE_OPTIONS "\"--compilerOptions=${RAY_SHADER_OPTIONS}\""
        ${_spirv})
    add_dependencies(RayEngineShaders RayEngineShadersVulkan)
endif()

if (APPLE)
    add_dependencies(RayEngineShaders RayDonutShadersDxil)
endif()

# The engine's shader library, beside the compiled shaders: the engine reads its headers at run
# time (the shader list, the material Inspector), and S3 compiles from it.
# Emptied first, so a shader removed from the library doesn't linger in the build.
add_custom_command(TARGET RayEngineShaders POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${CMAKE_BINARY_DIR}/bin/shaders/library"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/library" "${CMAKE_BINARY_DIR}/bin/shaders/library"
    COMMENT "Copying the engine's shader library")

# RayDenoiser's own shaders, at Shader Model 6.10 with their own compiler (raydenoiser/CMakeLists.txt).
add_subdirectory(raydenoiser)
set(RAY_HAS_RAYDENOISER_SHADERS ${RAY_HAS_RAYDENOISER_SHADERS} PARENT_SCOPE)
