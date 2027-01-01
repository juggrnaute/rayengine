# RayEngine: the engine's code (RayEngineCore, an object library), the editor (RayEngine) and the
# player that runs a game without the editor (RayPlayer: game builds GB2, docs/plans/game-build.md).

set(RAY_SOURCES
    Version.h
    Version.cpp
    main.cpp
    render/D3D12Messages.h
    render/D3D12Messages.cpp
    CrashHandler.h
    CrashHandler.cpp
    Options.h
    Options.cpp
    Viewer.h
    Viewer.cpp
    ViewerGrass.cpp
    ViewerNavigation.cpp
    ViewerMemory.cpp
    ViewerCapture.cpp
    ViewerRecording.cpp
    video/VideoWriter.h
    video/VideoWriter.cpp
    video/VideoWriterWindows.cpp
    scene/CameraPaths.h
    scene/CameraPaths.cpp
    Benchmark.h
    Benchmark.cpp
    DeformBench.h
    DeformBench.cpp
    ProjectContent.h
    WaterContent.h
    WaterContent.cpp
    TerrainContent.h
    TerrainContent.cpp
    Screenshots.h
    Screenshots.cpp
    TerrainNoise.cpp
    TerrainRules.cpp
    TerrainGrass.cpp
    TerrainSample.cpp
    TerrainEdits.h
    TerrainEdits.cpp
    ProjectContent.cpp
    ImportMake.cpp
    ImportMake.h
    ImportShowroom.cpp
    ImportShowroom.h
    ImportState.cpp
    ImportState.h
    GamePack.h
    GamePack.cpp
    GameBuild.h
    GameBuild.cpp
    MacApp.h
    MacApp.cpp
    GameIcon.h
    GameIcon.cpp
    BackgroundCommand.h
    PluginInstall.h
    PluginInstall.cpp
    project/Sha256.h
    project/Sha256.cpp
    BackgroundCommand.cpp
    ConsoleWindow.h
    ConsoleWindow.cpp
    LogFile.h
    LogFile.cpp
    WindowDevice.h
    WindowDevice.cpp
    WindowErrors.h
    WindowErrors.cpp
    render/MeshLibrary.h
    render/MeshLibrary.cpp
    render/GpuScene.h
    render/TlasTally.h
    render/GpuScene.cpp
    render/GpuSceneBuilder.h
    render/GpuSceneBuilder.cpp
    render/LightRemap.h
    render/LightRemap.cpp
    render/LightSlots.h
    render/LightSlots.cpp
    render/SceneFog.h
    render/SceneFog.cpp
    render/DeformBenchMeshes.h
    render/CausticsPass.cpp
    render/CausticsPass.h
    render/DeformBenchMeshes.cpp
    render/DeformPass.h
    render/DeformPass.cpp
    render/LeanPass.h
    render/LeanPass.cpp
    render/SceneWind.h
    render/SceneWind.cpp
    render/ScenePost.h
    render/BindlessTable.h
    render/ColourTemperature.cpp
    render/ColourTemperature.h
    render/ScenePost.cpp
    render/SunFlare.cpp
    render/SunFlare.h
    render/PostPass.h
    render/PostPass.cpp
    render/SceneSun.cpp
    render/SceneSky.h
    render/SceneSky.cpp
    render/SceneClouds.h
    render/SceneClouds.cpp
    render/SceneOcean.h
    render/SceneOcean.cpp
    render/OceanPass.h
    render/FoamPass.cpp
    render/FoamPass.h
    render/RipplePass.cpp
    render/RipplePass.h
    render/ShorePass.cpp
    render/ShorePass.h
    render/SprayPass.cpp
    render/SprayPass.h
    render/ParticlePass.cpp
    render/UiPass.h
    render/UiPass.cpp
    render/ParticlePass.h
    render/SceneParticles.cpp
    render/SceneDecals.cpp
    render/SceneDecals.h
    render/SceneVolumes.cpp
    render/SceneVolumes.h
    render/VolumePass.cpp
    render/VolumePass.h
    render/SceneParticles.h
    render/SwashPass.cpp
    render/SwashPass.h
    render/OceanPass.cpp
    render/SkyPass.h
    render/SkyPass.cpp
    render/PostShaderPass.h
    render/PostShaderPass.cpp
    render/ComputePasses.cpp
    render/BadValueReport.h
    render/BadValueReport.cpp
    render/BadValueCheck.h
    render/BadValueCheck.cpp
    render/NoiseReport.h
    render/NoiseReport.cpp
    render/NoiseMeter.h
    render/NoiseMeter.cpp
    render/SceneLights.cpp
    render/FogPass.h
    render/FogPass.cpp
    render/DenoiserPlugin.h
    render/DenoiserPlugin.cpp
    render/DlssMath.h
    render/DlssMath.cpp
    render/FsrUpscaler.h
    render/FsrUpscaler.cpp
    render/FsrUpscalerVulkan.h
    render/FsrUpscalerVulkan.cpp
    scene/Flecs.h
    scene/Components.h
    scene/MeshTable.h
    scene/SceneWorld.h
    scene/SceneWorld.cpp
    scene/Animation.h
    scene/Animation.cpp
    scene/SceneFiles.h
    scene/SceneFiles.cpp
    scene/FrontFix.cpp
    scene/SceneDocument.h
    scene/SceneDocument.cpp
    scene/PrefabEditing.cpp
    scene/ComponentReflection.h
    scene/ComponentReflection.cpp
    scene/ValueComponents.h
    scene/ValueComponents.cpp
    scene/RenderVariants.h
    scene/RenderVariants.cpp
    assets/MeshData.h
    assets/MeshData.cpp
    assets/MeshTangents.h
    assets/MeshTangents.cpp
    assets/OpacityMicromap.h
    assets/OpacityMicromap.cpp
    assets/MeshBuilder.h
    assets/MeshBuilder.cpp
    assets/Skeleton.cpp
    assets/BlendShapes.cpp
    assets/Humanoid.cpp
    assets/MeshImport.h
    assets/MeshImport.cpp
    assets/StarterCube.h
    assets/StarterCube.cpp
    assets/ImportGltf.cpp
    assets/ImportFbx.cpp
    assets/PackedTextures.cpp
    assets/ImportHair.cpp
    assets/MeshCache.h
    assets/MeshCache.cpp
    assets/TextureCompress.h
    assets/TextureChannels.cpp
    assets/TextureChannels.h
    assets/ImportGuess.cpp
    assets/ImportGuess.h
    assets/PackFiles.cpp
    assets/PackFiles.h
    assets/TexturePack.cpp
    assets/TexturePack.h
    assets/TextureCompress.cpp
    assets/DdsDecode.h
    assets/DdsDecode.cpp
    assets/TextureSizing.cpp
    assets/TextureSizing.h
    assets/ExrImage.h
    assets/ExrImage.cpp
    audio/Loudness.cpp
    audio/Loudness.h
    audio/LoudnessQueue.cpp
    audio/LoudnessQueue.h
    audio/SoundPrepare.cpp
    audio/SoundPrepare.h
    audio/SoundSystem.h
    audio/SoundSystem.cpp
    audio/SoundScene.h
    audio/SoundScene.cpp
    scene/SoundComponents.h
    scene/SoundComponents.cpp
    assets/ReducedTextureFiles.h
    assets/ReducedTextureFiles.cpp
    assets/CubeLut.cpp
    assets/TextureCompressQueue.h
    assets/TextureCompressQueue.cpp
    assets/PreviewStage.h
    assets/PreviewStage.cpp
    assets/MaterialAsset.h
    assets/MaterialAsset.cpp
    assets/ShaderHeader.cpp
    assets/SurfaceShaders.h
    assets/SurfaceShaders.cpp
    assets/MaterialResolve.h
    assets/MaterialResolve.cpp
    BuildPaths.h
    BuildPaths.cpp
    ProgramFolder.h
    ProgramFolder.cpp
    EngineLaunch.h
    EngineLaunch.cpp
    render/ShaderBuild.h
    render/ShaderBuild.cpp
    render/ShaderPrecompile.h
    render/ShaderPrecompile.cpp
    render/SceneUpload.h
    render/SceneUpload.cpp
    project/Guid.h
    project/GameScenes.cpp
    project/PackFile.h
    project/PackFile.cpp
    capture/CaptureFile.h
    capture/CaptureFile.cpp
    capture/Capture.h
    capture/Capture.cpp
    project/ContentFiles.h
    project/ContentFiles.cpp
    project/Guid.cpp
    project/AssetMeta.h
    project/AssetMeta.cpp
    project/AssetSource.cpp
    project/AssetSource.h
    project/LicenseReport.cpp
    project/LicenseReport.h
    project/ThirdParty.cpp
    project/ThirdParty.h
    project/AssetFiles.h
    project/Addons.cpp
    project/Addons.h
    project/AssetFiles.cpp
    project/Trash.h
    project/Trash.cpp
    project/Project.h
    project/Project.cpp
    project/FileWatcher.h
    project/FileWatcher.cpp
    project/AssetDatabase.h
    project/RecentProjects.h
    project/AgentGuide.h
    project/AgentGuide.cpp
    project/RecentProjects.cpp
    project/AssetDatabase.cpp
    render/PathTracePass.h
    render/PathTracePass.cpp
    render/DeviceCheck.h
    render/DeviceCheck.cpp
    render/RayDenoiserSupport.cpp
    render/DeviceFeatures.cpp
    render/VulkanMicromaps.h
    render/VulkanMicromaps.cpp
    render/VulkanLanes.h
    render/VulkanLanes.cpp
    render/PipelineCacheFile.h
    render/PipelineCacheFile.cpp
    render/VulkanPipelineCache.h
    render/VulkanPipelineCache.cpp
    render/RayDenoiserFile.cpp
    render/RayDenoiserNetwork.cpp
    render/RayDenoiserTemporal.cpp
    render/RayDenoiserCoupling.cpp
    render/RayDenoiserStage.cpp
    render/RayDenoiserCheck.cpp
    render/LightingPass.h
    render/LightingPass.cpp
    stats/ProcessMemory.h
    stats/ProcessMemory.cpp
    stats/Stopwatch.h
    stats/Profiler.h
    stats/Profiler.cpp
    stats/GpuMemory.h
    stats/VideoMemoryHeaps.h
    stats/GpuMemory.cpp
    stats/GpuMemoryTally.h
    stats/GpuMemoryTally.cpp
    stats/MemoryGroups.h
    stats/EngineStats.h
    stats/EngineStats.cpp
    stats/StatsPanel.h
    stats/StatsPanel.cpp
    stats/TimingGroups.cpp
    render/PickPass.h
    render/PickPass.cpp
    render/SelectionOutlinePass.h
    render/SelectionOutlinePass.cpp
    editor/EditorCamera.h
    editor/CodeTemplates.h
    editor/CodeTemplates.cpp
    editor/EditorCamera.cpp
    play/NoclipCamera.h
    play/NoclipCamera.cpp
    play/ProjectComponents.h
    play/ProjectComponents.cpp
    play/GameCode.h
    play/GameCode.cpp
    play/CrashReport.h
    play/GameRuntime.h
    agents/McpServer.h
    agents/McpServer.cpp
    agents/McpHttp.h
    agents/McpHttp.cpp
    agents/McpBridge.h
    agents/McpBridge.cpp
    agents/EditTools.h
    agents/EditTools.cpp
    agents/ImageEncode.h
    agents/ImageEncode.cpp
    agents/SceneTools.h
    agents/SceneTools.cpp
    play/CodeCheck.h
    play/CodeCheck.cpp
    play/GameCamera.h
    play/PlayerQuality.h
    play/PlayerQuality.cpp
    project/GameGraphics.h
    project/GameAudio.cpp
    project/PlayerSettings.cpp
    project/GameGraphics.cpp
    project/AssetRefresh.h
    project/AssetRefresh.cpp
    project/GameAssets.h
    project/GameAssets.cpp
    play/GameCamera.cpp
    play/CrashReport.cpp
    play/GameRuntime.cpp
    play/GameSaves.cpp
    ui/UiTextEdit.h
    ui/UiTextEdit.cpp
    ui/UiScroll.h
    ui/UiScroll.cpp
    ui/UiLayout.h
    ui/UiLayout.cpp
    ui/UiText.h
    ui/UiText.cpp
    ui/UiInteraction.h
    ui/UiInteraction.cpp
    ui/UiScene.h
    ui/UiScene.cpp
    ui/UiEdit.h
    ui/UiEdit.cpp
    scene/UiComponents.h
    scene/Theme.h
    scene/UiComponents.cpp
    scene/Theme.cpp
    scene/StarterObjects.h
    scene/StarterObjects.cpp
    scene/DecalGrid.h
    scene/DecalGrid.cpp
    play/PlacedDecals.h
    play/PlacedDecals.cpp
    play/Gamepads.h
    play/Gamepads.cpp
    play/EngineComponentsHeader.h
    play/EngineComponentsHeader.cpp
    play/CodeBuild.h
    play/CodeBuild.cpp
    physics/PhysicsWorld.h
    physics/PhysicsWorld.cpp
    navigation/NavMesh.h
    navigation/NavMesh.cpp
    navigation/NavWorld.h
    navigation/NavWorld.cpp
    navigation/NavCrowd.h
    navigation/NavCrowd.cpp
    navigation/NavScene.h
    navigation/NavScene.cpp
    editor/EditorScene.h
    editor/Commands.h
    editor/Commands.cpp
    editor/DraftEdits.cpp
    editor/DraftEdits.h
    editor/ConsoleLog.h
    editor/ConsoleLog.cpp
    editor/EditorTheme.h
    editor/EditorTheme.cpp
    editor/Editor.h
    editor/Editor.cpp
    editor/EditorViewport.cpp
    editor/EditorUi.cpp
    editor/EditorTemplates.cpp
    editor/EditorPlay.cpp
    editor/EditorCapture.cpp
    editor/EditorFilming.cpp
    editor/EditorNoiseMeter.cpp
    editor/EditorAgents.cpp
    editor/EditorAbout.cpp
    editor/EditorAddons.cpp
    editor/EditorPluginInstall.cpp
    editor/EditorAudioSettings.cpp
    editor/EditorMixer.cpp
    editor/EditorNavigation.cpp
    editor/MixerMath.cpp
    editor/EditorBuildSettings.cpp
    editor/EditorLicenseReport.cpp
    editor/EditorGraphicsSettings.cpp
    editor/GraphicsHelp.h
    editor/GraphicsHelp.cpp
    editor/EditorCode.cpp
    editor/EditorColliders.cpp
    editor/ColliderSilhouette.h
    editor/ColliderSilhouette.cpp
    physics/ColliderShape.h
    editor/EditorPanels.cpp
    editor/EditorListField.cpp
    editor/EditorExplorer.cpp
    editor/EditorImport.cpp
    editor/ImportSession.h
    editor/EditorIcons.cpp
    editor/EditorIcons.generated.h
    editor/EditorIcons.h
    editor/IconKinds.cpp
    editor/IconKinds.h
    editor/ColorMath.h
    editor/Menus.h
    editor/Menus.cpp
    editor/FolderDialog.h
    editor/FolderDialog.cpp
    editor/FolderPickerProgram.h
    editor/FolderPickerProgram.cpp
    editor/ColorMath.cpp
    editor/EditorWidgets.h
    editor/EditorWidgets.cpp
    editor/GizmoMath.h
    editor/GizmoMath.cpp
    editor/HierarchyRows.h
    editor/HierarchyRows.cpp
    editor/PlacementEdits.h
    editor/PlacementEdits.cpp
    editor/Placing.h
    editor/Placing.cpp
    editor/PrefabStage.cpp
    editor/AssetCommands.h
    editor/AssetCommands.cpp
    editor/EditorAssetInspector.cpp
    editor/EditorPlacing.cpp
    editor/EditorSculpt.cpp
    editor/EditorPrefabMode.cpp
    editor/EditorPrefabTools.cpp
    editor/PrefabUnpack.cpp
    editor/PrefabUnpack.h
    editor/EditorProjects.cpp)

# The editor's own code (panels, commands, the MCP server, benchmarks that edit scenes) stays out of
# the core, so the player is built without it. Kept in the core from editor/: the camera and the
# theme's colours (the Viewer's camera, the Stats panel).
set(RAY_EDITOR_SOURCES ${RAY_SOURCES})
list(FILTER RAY_EDITOR_SOURCES INCLUDE REGEX "^(main\\.cpp|Benchmark\\.|editor/|agents/(McpServer|McpHttp|EditTools|SceneTools)\\.)")
list(FILTER RAY_EDITOR_SOURCES EXCLUDE REGEX "^editor/(EditorCamera|EditorTheme)\\.")
set(RAY_CORE_SOURCES ${RAY_SOURCES})
list(REMOVE_ITEM RAY_CORE_SOURCES ${RAY_EDITOR_SOURCES})

add_library(RayEngineCore OBJECT ${RAY_CORE_SOURCES})
# The engine's version (Version.h): a header written each build from the VERSION file and git, only when
# it has changed (cmake/WriteVersion.cmake). Only Version.cpp includes it, so a new commit compiles
# that one file again.
set(RAY_VERSION_DIR "${CMAKE_BINARY_DIR}/version" CACHE INTERNAL "")
add_custom_target(RayVersion
    COMMAND ${CMAKE_COMMAND} "-DSOURCE=${CMAKE_SOURCE_DIR}" "-DOUT=${RAY_VERSION_DIR}/EngineVersion.generated.h"
        -P "${CMAKE_SOURCE_DIR}/cmake/WriteVersion.cmake"
    BYPRODUCTS "${RAY_VERSION_DIR}/EngineVersion.generated.h"
    COMMENT "The engine's version"
    VERBATIM)
add_dependencies(RayEngineCore RayVersion)
target_include_directories(RayEngineCore PRIVATE "${RAY_VERSION_DIR}")
# Viewer.cpp is big enough to pass MSVC's limit on an object file's sections (error C1128, the author
# 2026-11-18): /bigobj lifts it (a larger table in the object file; nothing else changes).
if (MSVC)
    target_compile_options(RayEngineCore PRIVATE /bigobj)
endif()
target_include_directories(RayEngineCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/shaders" "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/external/donut/thirdparty/stb"   # (stb_image for heightmaps: TerrainContent)
    "${CMAKE_SOURCE_DIR}/external/cpp-httplib")           # (the MCP server's HTTP: agents A2)
target_link_libraries(RayEngineCore PUBLIC donut_core donut_engine donut_app donut_render flecs::flecs_static jsoncpp_static cgltf ufbx mikktspace imguizmo freetype harfbuzz)
target_link_libraries(RayEngineCore PUBLIC ${CMAKE_DL_LIBS} Jolt RecastDetour)
# BC7 and BC4 texture compression (assets/TextureCompress), from external/bc7enc_rdo.
if (NOT TARGET bc7enc)
    # The encoder, the entropy reduction that makes its blocks pack smaller (ert.cpp), and the decoder
    # the reduction checks its changes with (bc7decomp.cpp). ert.h uses uint8_t without <cstdint>.
    add_library(bc7enc STATIC "${CMAKE_SOURCE_DIR}/external/bc7enc_rdo/bc7enc.cpp"
        "${CMAKE_SOURCE_DIR}/external/bc7enc_rdo/ert.cpp" "${CMAKE_SOURCE_DIR}/external/bc7enc_rdo/bc7decomp.cpp"
        "${CMAKE_SOURCE_DIR}/external/bc7enc_rdo/rgbcx.cpp")   # (BC4: one channel, half BC7's memory; texture packing)
    target_include_directories(bc7enc PUBLIC "${CMAKE_SOURCE_DIR}/external/bc7enc_rdo")
    if (MSVC)
        target_compile_options(bc7enc PRIVATE /FIcstdint)
    else()
        target_compile_options(bc7enc PRIVATE -include cstdint)
    endif()
    set_target_properties(bc7enc PROPERTIES FOLDER "Third Party")
endif()
target_link_libraries(RayEngineCore PUBLIC bc7enc)
target_link_libraries(RayEngineCore PUBLIC tinyexr)
# Sound (audio/SoundSystem, docs/plans/sound.md): miniaudio's one file, with stb_vorbis for Ogg Vorbis,
# compiled once (audio/Miniaudio.c), unmodified.
if (NOT TARGET miniaudio_impl)
    add_library(miniaudio_impl STATIC "${CMAKE_CURRENT_SOURCE_DIR}/audio/Miniaudio.c")
    target_include_directories(miniaudio_impl PUBLIC "${CMAKE_SOURCE_DIR}/external/miniaudio")
    if (NOT MSVC)
        target_compile_options(miniaudio_impl PRIVATE -w)
        target_link_libraries(miniaudio_impl PUBLIC m pthread ${CMAKE_DL_LIBS})
    endif()
    set_target_properties(miniaudio_impl PROPERTIES FOLDER "Third Party")
endif()
target_link_libraries(RayEngineCore PUBLIC miniaudio_impl)   # (its header: assets/ExrImage; Donut's texture cache has its code)
# Ogg Vorbis encoding (sound S4c: game builds compress sounds; decision 0021): libogg and libvorbis's
# encoder from their submodules, unmodified, built here (their own CMake would need a find step).
# Decoding stays stb_vorbis's, in miniaudio. Ogg's config_types.h is generated as its CMake does.
if (NOT TARGET vorbis_enc)
    set(RAY_OGG_TYPES "${CMAKE_BINARY_DIR}/ogg-include/ogg")
    set(INCLUDE_INTTYPES_H 1)
    set(INCLUDE_STDINT_H 1)
    set(INCLUDE_SYS_TYPES_H 1)
    set(SIZE16 int16_t)
    set(USIZE16 uint16_t)
    set(SIZE32 int32_t)
    set(USIZE32 uint32_t)
    set(SIZE64 int64_t)
    set(USIZE64 uint64_t)
    configure_file("${CMAKE_SOURCE_DIR}/external/ogg/include/ogg/config_types.h.in" "${RAY_OGG_TYPES}/config_types.h" @ONLY)
    set(RAY_VORBIS "${CMAKE_SOURCE_DIR}/external/vorbis/lib")
    add_library(vorbis_enc STATIC
        "${CMAKE_SOURCE_DIR}/external/ogg/src/bitwise.c" "${CMAKE_SOURCE_DIR}/external/ogg/src/framing.c"
        "${RAY_VORBIS}/analysis.c" "${RAY_VORBIS}/bitrate.c" "${RAY_VORBIS}/block.c" "${RAY_VORBIS}/codebook.c"
        "${RAY_VORBIS}/envelope.c" "${RAY_VORBIS}/floor0.c" "${RAY_VORBIS}/floor1.c" "${RAY_VORBIS}/info.c"
        "${RAY_VORBIS}/lookup.c" "${RAY_VORBIS}/lpc.c" "${RAY_VORBIS}/lsp.c" "${RAY_VORBIS}/mapping0.c"
        "${RAY_VORBIS}/mdct.c" "${RAY_VORBIS}/psy.c" "${RAY_VORBIS}/registry.c" "${RAY_VORBIS}/res0.c"
        "${RAY_VORBIS}/sharedbook.c" "${RAY_VORBIS}/smallft.c" "${RAY_VORBIS}/synthesis.c" "${RAY_VORBIS}/vorbisenc.c"
        "${RAY_VORBIS}/window.c")
    target_include_directories(vorbis_enc PUBLIC "${CMAKE_SOURCE_DIR}/external/ogg/include" "${CMAKE_BINARY_DIR}/ogg-include"
        "${CMAKE_SOURCE_DIR}/external/vorbis/include")
    target_include_directories(vorbis_enc PRIVATE "${RAY_VORBIS}")
    if (MSVC)
        target_compile_options(vorbis_enc PRIVATE /w)
        target_compile_definitions(vorbis_enc PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(vorbis_enc PRIVATE -w)
        target_link_libraries(vorbis_enc PUBLIC m)
    endif()
    set_target_properties(vorbis_enc PROPERTIES FOLDER "Third Party")
endif()
target_link_libraries(RayEngineCore PUBLIC vorbis_enc)
if (DONUT_WITH_VULKAN)
    target_sources(RayEngineCore PRIVATE render/VulkanMicromapDeclarations.cpp)
endif()
# Packs compressed with zstd (project/PackFile): the copy Donut fetches and builds (with its KTX support).
target_link_libraries(RayEngineCore PUBLIC libzstd_static)   # loading a project's code library (play/GameCode)
find_package(Threads REQUIRED)
target_link_libraries(RayEngineCore PUBLIC Threads::Threads)   # (the MCP server's thread; on Windows, httplib links ws2_32 itself)
add_dependencies(RayEngineCore RayEngineShaders)
if (RAY_HAS_RAYDENOISER_SHADERS)
    add_dependencies(RayEngineCore RayDenoiserShaders)
endif()
set_target_properties(RayEngineCore PROPERTIES FOLDER "RayEngine")
# Where the repository and the shader tools are, for a development build (BuildPaths.h): on a Mac in a file beside the
# programs, not in them.
if (APPLE)
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/bin/build-paths.txt" CONTENT "${CMAKE_SOURCE_DIR}\n$<TARGET_FILE:ShaderMake>\n${SHADERMAKE_DXC_PATH}\n")
else()
    target_compile_definitions(RayEngineCore PUBLIC RAY_SOURCE_DIR="${CMAKE_SOURCE_DIR}" RAY_SHADERMAKE_PATH="$<TARGET_FILE:ShaderMake>"
        RAY_DXC_PATH="${SHADERMAKE_DXC_PATH}")
endif()
# Building a project's Code/ folder (play/CodeBuild): the same CMake and generator that built the engine.
target_compile_definitions(RayEngineCore PUBLIC RAY_CMAKE_COMMAND="${CMAKE_COMMAND}" RAY_CMAKE_GENERATOR="${CMAKE_GENERATOR}"
    RAY_CMAKE_GENERATOR_PLATFORM="${CMAKE_GENERATOR_PLATFORM}")
# Compiling a project's shaders while the editor runs (render/ShaderBuild): the build's own tools,
# where they were built ("option 1", docs/plans/master-shaders.md).
target_compile_definitions(RayEngineCore PUBLIC
    RAY_SHADER_MODEL="${RAY_SHADER_MODEL}" RAY_SHADER_OPTIONS="${RAY_SHADER_OPTIONS}" RAY_SHADER_TOOLCHAIN="DXC ${RAY_DXC_VERSION}, Shader Model ${RAY_SHADER_MODEL}")
if (RAY_FSR_FOUND)
    target_compile_definitions(RayEngineCore PUBLIC RAYENGINE_WITH_FSR=1)
    target_include_directories(RayEngineCore PRIVATE "${RAY_FSR_DIR}/ffx-api/include")
    if (WIN32)
        # (Beside the exe, every configuration's: bin/. Game builds and the shareable build take every DLL there.)
        configure_file("${RAY_FSR_DIR}/PrebuiltSignedDLL/amd_fidelityfx_dx12.dll" "${CMAKE_BINARY_DIR}/bin/amd_fidelityfx_dx12.dll" COPYONLY)
        configure_file("${RAY_FSR_DIR}/PrebuiltSignedDLL/amd_fidelityfx_vk.dll" "${CMAKE_BINARY_DIR}/bin/amd_fidelityfx_vk.dll" COPYONLY)
    else()
        ray_add_fsr_library()
        add_dependencies(RayEngineCore RayFsr)   # (opened as the engine runs: nothing links it)
    endif()
endif()
# RayDenoiser's network (net8cq, trained with the light coupling, since 2027-01-01; net8rq before) beside the program, where the editor and the player
# look for it and game builds take it from: copied from assets/raydenoiser each time the build is set up. A different
# network to try goes in with --raydenoiser <file.rdnn>; one copied over this by hand is replaced at the next setup.
configure_file("${CMAKE_SOURCE_DIR}/assets/raydenoiser/raydenoiser.rdnn" "${CMAKE_BINARY_DIR}/bin/raydenoiser.rdnn" COPYONLY)
if (WIN32 AND DONUT_D3D_AGILITY_SDK_ENABLED)
    target_compile_definitions(RayEngineCore PUBLIC RAY_D3D12_AGILITY_SDK_VERSION=${DONUT_D3D_AGILITY_SDK_VERSION})
endif()
if (WIN32)
    # Process memory (GetProcessMemoryInfo) and video memory (DXGI) for the stats panel.
    target_link_libraries(RayEngineCore PUBLIC psapi dxgi dbghelp shell32 ole32)   # (shell32, ole32: the Pictures folder, Screenshots)
    # Video recording (video/VideoWriterWindows): Media Foundation, opened only when it's used, as an N edition of Windows has none.
    target_link_libraries(RayEngineCore PUBLIC mfplat mfreadwrite mfuuid delayimp)
    target_link_options(RayEngineCore PUBLIC /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll)
    # Debug symbols (a .pdb next to the .exe) in every build, so a crash report can name the
    # function and line. They don't change the optimised code.
    target_compile_options(RayEngineCore PUBLIC /Zi)
    target_link_options(RayEngineCore PUBLIC /DEBUG /OPT:REF /OPT:ICF)
endif()
if (MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # Each target's files compiled side by side, as many at once as the CPU has cores. Donut turns
    # this on for its own folder only, so the engine's targets compiled one file at a time: the author's
    # build summary (2026-11-01), the editor's files about 100 s and the C++ compiler's time about
    # the whole build's.
    target_compile_options(RayEngineCore PUBLIC /MP)
endif()
if (APPLE)
    target_sources(RayEngineCore PRIVATE project/TrashMac.mm render/mac/MetalFx.mm render/mac/MetalFx.h
        render/mac/DockIcon.mm render/mac/DockIcon.h video/VideoWriterMac.mm)
    set_source_files_properties(project/TrashMac.mm render/mac/MetalFx.mm render/mac/DockIcon.mm video/VideoWriterMac.mm editor/FolderDialogMac.mm editor/MenuBarMac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    list(APPEND RAY_EDITOR_SOURCES editor/FolderDialogMac.mm editor/MenuBarMac.mm editor/MenuBarMac.h)
    target_link_libraries(RayEngineCore PUBLIC RayMacWindow "-weak_framework MetalFX"
        "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo")   # (cmake/MacNri.cmake)
endif()
if (UNIX AND NOT APPLE)
    # Function names and line numbers in every build, as on Windows, so a crash report can name them
    # (CrashHandler.cpp). They don't change the optimised code; a package leaves the line numbers out.
    target_compile_options(RayEngineCore PUBLIC -g1)
    # NVRHI's Vulkan backend and core library reference each other.
    target_link_libraries(RayEngineCore PUBLIC "$<LINK_GROUP:RESCAN,nvrhi_vk,nvrhi>")
endif()

# The two programs: the editor, and the player (player/).
set(RAY_PLAYER_SOURCES
    player/PlayerMain.cpp
    player/Player.h
    player/Player.cpp)
if (WIN32)
    # Exe and window icon (assets/icons/rayengine.ico).
    list(APPEND RAY_EDITOR_SOURCES RayEngine.rc RayEngine.manifest)
    list(APPEND RAY_PLAYER_SOURCES RayEngine.rc RayEngine.manifest)
endif()
add_executable(RayEngine ${RAY_EDITOR_SOURCES})
add_executable(RayPlayer ${RAY_PLAYER_SOURCES})
# Building the editor builds the player too: File > Build Game copies it (game builds GB4), so the two
# never drift apart. RAYENGINE_EDITOR_BUILDS_PLAYER OFF (at configure: -DRAYENGINE_EDITOR_BUILDS_PLAYER=OFF)
# skips it while working on the editor (2026-11-01): File > Build Game then copies whatever
# player was built last, so build RayPlayer (or switch it back on) before building a game.
option(RAYENGINE_EDITOR_BUILDS_PLAYER "Building RayEngine builds RayPlayer too (off: faster while working on the editor)" ON)
if (RAYENGINE_EDITOR_BUILDS_PLAYER)
    add_dependencies(RayEngine RayPlayer)
endif()
foreach(program RayEngine RayPlayer)
    target_link_libraries(${program} PRIVATE RayEngineCore)
    set_target_properties(${program} PROPERTIES FOLDER "RayEngine")
    if (APPLE)
        # The icon, inside the program as on Windows (render/mac/DockIcon.mm shows it).
        target_link_options(${program} PRIVATE "LINKER:-sectcreate,__DATA,__rayicon,${CMAKE_SOURCE_DIR}/assets/icons/rayengine.ico")
        set_property(TARGET ${program} APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/assets/icons/rayengine.ico")
        # Its graphics libraries (NRI, and Apple's shader converter, which NRI's build puts beside its own) are looked for
        # beside the program, or in its app's Frameworks folder, and nowhere else: a built game is this program copied, and
        # must not need this build folder.
        set_target_properties(${program} PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@executable_path;@executable_path/../Frameworks")
        add_custom_command(TARGET ${program} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:NRI>" "$<TARGET_FILE_DIR:NRI>/libmetalirconverter.dylib"
                "$<TARGET_FILE_DIR:${program}>"
            # (Its icon in Finder too, where there's a desktop to ask; a build goes on without.)
            COMMAND /usr/bin/osascript -l JavaScript "${CMAKE_SOURCE_DIR}/cmake/MacFileIcon.js" "$<TARGET_FILE:${program}>"
                "${CMAKE_SOURCE_DIR}/assets/icons/rayengine.ico" || true)
    endif()
    if (MSVC)
        set_property(TARGET ${program} PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    endif()
endforeach()

if (WIN32 AND DONUT_D3D_AGILITY_SDK_ENABLED)
    # The D3D12 Agility SDK's runtime beside the exes, in D3D12/, which their mains point D3D12 at.
    foreach(program RayEngine RayPlayer)
        add_custom_command(TARGET ${program} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${program}>/D3D12/"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DONUT_D3D_AGILITY_SDK_LIBRARIES} "$<TARGET_FILE_DIR:${program}>/D3D12/")
    endforeach()
endif()
