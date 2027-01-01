# RayEngine tests: logic that runs without a GPU (options, data model, project files).
# Run: build/bin/RayEngineTests (or ctest).

add_executable(RayEngineTests
    TestMain.cpp
    OptionsTests.cpp
    ThirdPartyTests.cpp
    DenoiserPluginTests.cpp
    PluginInstallTests.cpp
    AddonTests.cpp
    EngineComponentsTests.cpp
    UiLayoutTests.cpp
    UiTextTests.cpp
    UiSceneTests.cpp
    UiInteractionTests.cpp
    UiScrollTests.cpp
    UiFollowTests.cpp
    UiTextFieldTests.cpp
    UiOnTextureTests.cpp
    CrashReportTests.cpp
    LinuxDesktopTests.cpp
    VulkanMicromapTests.cpp
    ThemeTests.cpp
    CodeTemplateTests.cpp
    EngineAssetTests.cpp
    DecalGridTests.cpp
    SceneDecalsTests.cpp
    VolumeBoxTests.cpp
    CameraPathTests.cpp
    UiEditTests.cpp
    RefTests.cpp
    GamepadTests.cpp
    FlecsPrefabTests.cpp
    SceneWorldTests.cpp
    GpuSceneBuilderTests.cpp
    TlasTallyTests.cpp
    ScreenshotTests.cpp
    ProjectTests.cpp
    PackTests.cpp
    GameBuildTests.cpp
    TextureTests.cpp
    DdsDecodeTests.cpp
    AssetDatabaseTests.cpp
    TestFiles.h
    MeshImportTests.cpp
    MaterialTests.cpp
    PrefabTests.cpp
    NestedPrefabTests.cpp
    ProjectContentTests.cpp
    ScaleTests.cpp
    StatsTests.cpp
    MemoryTallyTests.cpp
    EditorTests.cpp
    EditorNestingTests.cpp
    PrefabEditingTests.cpp
    AssetInspectorTests.cpp
    PlacingTests.cpp
    HeightFogTests.cpp
    SunTests.cpp
    SkyTests.cpp
    MeshTangentTests.cpp
    ParallaxTests.cpp
    BrdfMirrorTests.cpp
    BrdfClothTests.cpp
    BrdfHairTests.cpp
    SkinWalkTests.cpp
    HairTests.cpp
    ToneCurveTests.cpp
    PostEffectTests.cpp
    ColliderSilhouetteTests.cpp
    SoundTests.cpp
    ProgramFolderTests.cpp
    EngineLaunchTests.cpp
    BindlessTableTests.cpp
    ColourTemperatureTests.cpp
    TextureChannelsTests.cpp
    ImportGuessTests.cpp
    AssetSourceTests.cpp
    LicenseReportTests.cpp
    ImportMakeTests.cpp
    ImportStateTests.cpp
    MeshObjectsTests.cpp
    TextureSizingTests.cpp
    PackFilesTests.cpp
    TexturePackTests.cpp
    LoudnessTests.cpp
    SoundPrepareTests.cpp
    IconTests.cpp
    SoundSceneTests.cpp
    PostShaderTests.cpp
    VolumeShaderTests.cpp
    ComputeShaderTests.cpp
    SurfaceEffectTests.cpp
    SkyDetailTests.cpp
    GradingTests.cpp
    AnimationTests.cpp
    HumanoidTests.cpp
    AnimationEventTests.cpp
    FrontFixTests.cpp
    DeformBenchTests.cpp
    WindTests.cpp
    WaterTests.cpp
    TerrainTests.cpp
    TerrainSculptTests.cpp
    TerrainPaintTests.cpp
    TerrainGrassTests.cpp
    ShippedTextTests.cpp
    BadValueTests.cpp
    NoiseReportTests.cpp
    IdleWaitTests.cpp
    PlayCaptureTests.cpp
    LocalLightTests.cpp
    LightPickTests.cpp
    LightTreeTests.cpp
    DefaultRouteTests.cpp
    ReflectanceTableTests.cpp
    ShaderHeaderTests.cpp
    SurfaceShaderTests.cpp
    CausticsTests.cpp
    CloudTests.cpp
    ReferencePacingTests.cpp
    DeformTests.cpp
    GlassLimitsTests.cpp
    MenusTests.cpp
    TimingGroupsTests.cpp
    OceanTests.cpp
    WaterLightTests.cpp
    ShoreTests.cpp
    SprayTests.cpp
    ParticleTests.cpp
    SwashTests.cpp
    RippleTests.cpp
    ShaderBuildTests.cpp
    RayConeTests.cpp
    GizmoTests.cpp
    ColorMathTests.cpp
    DlssTests.cpp
    DlssViewportTests.cpp
    OpacityMicromapTests.cpp
    CoverTests.cpp
    NormalMapTests.cpp
    NoclipCameraTests.cpp
    GameCodeTests.cpp
    PhysicsTests.cpp
    NavigationTests.cpp
    OtherEngineFilesTests.cpp
    PublicHeaderTests.cpp
    McpTests.cpp
    ReferencePageTests.cpp
    "${CMAKE_SOURCE_DIR}/tools/docs/ReferencePage.cpp"
    "${CMAKE_SOURCE_DIR}/external/md4c/src/md4c.c"
    "${CMAKE_SOURCE_DIR}/external/md4c/src/md4c-html.c"
    "${CMAKE_SOURCE_DIR}/external/md4c/src/entity.c"
    "${CMAKE_SOURCE_DIR}/src/assets/OpacityMicromap.cpp"
    CgltfImplementation.c
    "${CMAKE_SOURCE_DIR}/src/Options.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/SceneWorld.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/Animation.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/SceneFiles.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/FrontFix.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/SceneDocument.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/PrefabEditing.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/ComponentReflection.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/ValueComponents.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/RenderVariants.cpp"
    "${CMAKE_SOURCE_DIR}/src/ProjectContent.cpp"
    "${CMAKE_SOURCE_DIR}/src/ImportMake.cpp"
    "${CMAKE_SOURCE_DIR}/src/ImportShowroom.cpp"
    "${CMAKE_SOURCE_DIR}/src/ImportState.cpp"
    "${CMAKE_SOURCE_DIR}/src/GamePack.cpp"
    "${CMAKE_SOURCE_DIR}/src/GameBuild.cpp"
    "${CMAKE_SOURCE_DIR}/src/GameIcon.cpp"
    "${CMAKE_SOURCE_DIR}/src/MacApp.cpp"
    "${CMAKE_SOURCE_DIR}/src/BackgroundCommand.cpp"
    "${CMAKE_SOURCE_DIR}/src/PluginInstall.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/Sha256.cpp"
    "${CMAKE_SOURCE_DIR}/src/LogFile.cpp"
    "${CMAKE_SOURCE_DIR}/src/CrashHandler.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/FolderPickerProgram.cpp"
    "${CMAKE_SOURCE_DIR}/src/WaterContent.cpp"
    "${CMAKE_SOURCE_DIR}/src/TerrainContent.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/ExrImage.cpp"
    "${CMAKE_SOURCE_DIR}/src/audio/Loudness.cpp"
    "${CMAKE_SOURCE_DIR}/src/audio/SoundSystem.cpp"
    "${CMAKE_SOURCE_DIR}/src/audio/SoundPrepare.cpp"
    "${CMAKE_SOURCE_DIR}/src/audio/SoundScene.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/SoundComponents.cpp"
    ExrImplementation.cpp
    "${CMAKE_SOURCE_DIR}/src/Screenshots.cpp"
    "${CMAKE_SOURCE_DIR}/src/video/VideoWriter.cpp"
    "${CMAKE_SOURCE_DIR}/src/video/VideoWriterWindows.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/CameraPaths.cpp"
    "${CMAKE_SOURCE_DIR}/src/TerrainNoise.cpp"
    "${CMAKE_SOURCE_DIR}/src/TerrainRules.cpp"
    "${CMAKE_SOURCE_DIR}/src/TerrainGrass.cpp"
    TerrainRulesTests.cpp
    "${CMAKE_SOURCE_DIR}/src/TerrainSample.cpp"
    "${CMAKE_SOURCE_DIR}/src/TerrainEdits.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/GpuSceneBuilder.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/LightRemap.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/LightSlots.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneFog.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/RayDenoiserSupport.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/PipelineCacheFile.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/RayDenoiserFile.cpp"
    RayDenoiserSupportTests.cpp
    RayDenoiserFileTests.cpp
    LightCouplingTests.cpp
    "${CMAKE_SOURCE_DIR}/src/ProgramFolder.cpp"
    "${CMAKE_SOURCE_DIR}/src/BuildPaths.cpp"
    "${CMAKE_SOURCE_DIR}/src/EngineLaunch.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/ColourTemperature.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/ScenePost.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SunFlare.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneWind.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneParticles.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneDecals.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneVolumes.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/DeformBenchMeshes.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneSun.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneSky.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneClouds.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/BadValueReport.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/NoiseReport.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneOcean.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/SceneLights.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/DlssMath.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/DenoiserPlugin.cpp"
    "${CMAKE_SOURCE_DIR}/src/stats/ProcessMemory.cpp"
    "${CMAKE_SOURCE_DIR}/src/stats/Profiler.cpp"
    "${CMAKE_SOURCE_DIR}/src/stats/EngineStats.cpp"
    "${CMAKE_SOURCE_DIR}/src/stats/TimingGroups.cpp"
    "${CMAKE_SOURCE_DIR}/src/stats/GpuMemoryTally.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/CodeTemplates.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/EditorCamera.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/ColliderSilhouette.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/NoclipCamera.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/ProjectComponents.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/GameCode.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/CodeCheck.cpp"
    "${CMAKE_SOURCE_DIR}/src/agents/McpServer.cpp"
    "${CMAKE_SOURCE_DIR}/src/agents/McpHttp.cpp"
    "${CMAKE_SOURCE_DIR}/src/agents/McpBridge.cpp"
    "${CMAKE_SOURCE_DIR}/src/agents/SceneTools.cpp"
    "${CMAKE_SOURCE_DIR}/src/agents/ImageEncode.cpp"
    "${CMAKE_SOURCE_DIR}/src/agents/EditTools.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/GameCamera.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/CrashReport.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/GameRuntime.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/GameSaves.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/PlacedDecals.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/UiLayout.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/UiScroll.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/UiTextEdit.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/UiText.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/UiInteraction.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/UiScene.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/UiEdit.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/UiComponents.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/Theme.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/StarterObjects.cpp"
    "${CMAKE_SOURCE_DIR}/src/scene/DecalGrid.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/Gamepads.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/EngineComponentsHeader.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/CodeBuild.cpp"
    "${CMAKE_SOURCE_DIR}/src/physics/PhysicsWorld.cpp"
    "${CMAKE_SOURCE_DIR}/src/navigation/NavMesh.cpp"
    "${CMAKE_SOURCE_DIR}/src/navigation/NavWorld.cpp"
    "${CMAKE_SOURCE_DIR}/src/navigation/NavScene.cpp"
    "${CMAKE_SOURCE_DIR}/src/navigation/NavCrowd.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/Commands.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/DraftEdits.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/IconKinds.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/Menus.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/PrefabUnpack.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/ConsoleLog.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/GizmoMath.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/ColorMath.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/MixerMath.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/GraphicsHelp.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/ThirdParty.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/HierarchyRows.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/PlacementEdits.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/PrefabStage.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/AssetCommands.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/Placing.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/GameScenes.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/PackFile.cpp"
    "${CMAKE_SOURCE_DIR}/src/capture/CaptureFile.cpp"
    CaptureFileTests.cpp
    "${CMAKE_SOURCE_DIR}/src/project/ContentFiles.cpp"
    "${CMAKE_SOURCE_DIR}/src/play/PlayerQuality.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/Guid.cpp"
    "${CMAKE_SOURCE_DIR}/src/Version.cpp"
    VersionTests.cpp
    "${CMAKE_SOURCE_DIR}/src/project/AssetMeta.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/AssetSource.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/LicenseReport.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/Addons.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/AssetFiles.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/Trash.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/Project.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/GameAudio.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/PlayerSettings.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/GameGraphics.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/AssetRefresh.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/GameAssets.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/FileWatcher.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/AssetDatabase.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/RecentProjects.cpp"
    "${CMAKE_SOURCE_DIR}/src/project/AgentGuide.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/MeshData.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/MeshTangents.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/MeshBuilder.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/Skeleton.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/BlendShapes.cpp"
    BlendShapeTests.cpp
    "${CMAKE_SOURCE_DIR}/src/assets/Humanoid.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/MeshImport.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/StarterCube.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/ImportGltf.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/ImportFbx.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/PackedTextures.cpp"
    PackedTexturesTests.cpp
    TypeNameTests.cpp
    PipelineCacheTests.cpp
    "${CMAKE_SOURCE_DIR}/src/assets/ImportHair.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/MeshCache.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/TextureChannels.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/ImportGuess.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/PackFiles.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/TexturePack.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/TextureCompress.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/DdsDecode.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/TextureSizing.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/ReducedTextureFiles.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/CubeLut.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/TextureCompressQueue.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/PreviewStage.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/MaterialAsset.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/MaterialResolve.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/ShaderHeader.cpp"
    "${CMAKE_SOURCE_DIR}/src/assets/SurfaceShaders.cpp"
    "${CMAKE_SOURCE_DIR}/src/render/ShaderBuild.cpp")

target_include_directories(RayEngineTests PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/shaders"
    "${CMAKE_SOURCE_DIR}/external/doctest"
    "${CMAKE_SOURCE_DIR}/external/cpp-httplib"   # (the MCP server's HTTP: agents A2)
    "${CMAKE_SOURCE_DIR}/external/md4c/src"   # (the reference page's Markdown: tools/docs)
    "${CMAKE_SOURCE_DIR}/tools/docs"
    "${CMAKE_SOURCE_DIR}/plugins/dlss"   # (ViewportSlots.h: plain C++, nothing of NVIDIA's)
    "${CMAKE_SOURCE_DIR}/external/donut/thirdparty/stb")
# nvrhi is needed for its headers: Options.h names the graphics API.
find_package(Threads REQUIRED)
target_link_libraries(RayEngineTests PRIVATE miniaudio_impl vorbis_enc tinyexr bc7enc libzstd_static donut_core nvrhi flecs::flecs_static jsoncpp_static cgltf ufbx mikktspace freetype harfbuzz ${CMAKE_DL_LIBS} Jolt RecastDetour Threads::Threads)
if (WIN32)
    target_link_libraries(RayEngineTests PRIVATE mfplat mfreadwrite mfuuid delayimp)   # (src/video/VideoWriterWindows.cpp)
    target_link_options(RayEngineTests PRIVATE /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll)
    target_link_libraries(RayEngineTests PRIVATE shell32 ole32 dbghelp)   # (the Pictures folder: src/Screenshots.cpp; dbghelp: a crashed system's line, play/CrashReport)
endif()

# A project's code as the tests build it (tests/code), the way cmake/ProjectCode.cmake builds a
# project's: GameCodeTests loads it.
add_library(RayTestCode SHARED code/SampleCode.cpp code/GuideExamples.cpp "${CMAKE_SOURCE_DIR}/cmake/ProjectCodeEntry.cpp")
target_include_directories(RayTestCode PRIVATE "${CMAKE_SOURCE_DIR}/include")
set_target_properties(RayTestCode PROPERTIES PREFIX "" OUTPUT_NAME TestCode CXX_VISIBILITY_PRESET hidden FOLDER "RayEngine")
if(MSVC)
    target_compile_options(RayTestCode PRIVATE /Zc:preprocessor /utf-8 /permissive-)
endif()
add_dependencies(RayEngineTests RayTestCode)
target_compile_definitions(RayEngineTests PRIVATE RAY_TEST_CODE_PATH="$<TARGET_FILE:RayTestCode>")
set_target_properties(RayEngineTests PROPERTIES FOLDER "RayEngine")

# A denoiser plugin that does nothing (tests/plugin; C, as the contract is), and a copy claiming another version of
# the contract: DenoiserPluginTests loads both.
add_library(RayTestPlugin SHARED plugin/TestPlugin.c)
add_library(RayTestPluginOld SHARED plugin/TestPlugin.c)
target_compile_definitions(RayTestPluginOld PRIVATE TEST_PLUGIN_VERSION=999u)
add_library(RayTestPluginNeeds SHARED plugin/TestPlugin.c)
target_compile_definitions(RayTestPluginNeeds PRIVATE TEST_PLUGIN_DOWNLOADS=1)
add_library(RayTestPluginMakes SHARED plugin/TestPlugin.c)
target_compile_definitions(RayTestPluginMakes PRIVATE TEST_PLUGIN_INSTALL=1)
foreach(plugin RayTestPlugin RayTestPluginOld RayTestPluginNeeds RayTestPluginMakes)
    target_include_directories(${plugin} PRIVATE "${CMAKE_SOURCE_DIR}/include")
    set_target_properties(${plugin} PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden FOLDER "RayEngine"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests-plugins" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests-plugins")
    # (Each configuration too: Visual Studio goes by these, and the project's send everything to bin, where the
    # test plugins were packaged with the editor on 2026-12-08.)
    foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        set_target_properties(${plugin} PROPERTIES LIBRARY_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/tests-plugins"
            RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/tests-plugins")
    endforeach()
    add_dependencies(RayEngineTests ${plugin})
endforeach()
set_target_properties(RayTestPlugin PROPERTIES OUTPUT_NAME TestPlugin)
set_target_properties(RayTestPluginOld PROPERTIES OUTPUT_NAME OldTestPlugin)
set_target_properties(RayTestPluginNeeds PROPERTIES OUTPUT_NAME NeedsTestPlugin)
set_target_properties(RayTestPluginMakes PROPERTIES OUTPUT_NAME MakesTestPlugin)
target_compile_definitions(RayEngineTests PRIVATE RAY_TEST_PLUGIN_PATH="$<TARGET_FILE:RayTestPlugin>" RAY_TEST_PLUGIN_OLD_PATH="$<TARGET_FILE:RayTestPluginOld>"
    RAY_TEST_PLUGIN_NEEDS_PATH="$<TARGET_FILE:RayTestPluginNeeds>" RAY_TEST_PLUGIN_MAKES_PATH="$<TARGET_FILE:RayTestPluginMakes>")
if (RAY_DLSS_LINUX_PLUGIN)
    target_compile_definitions(RayEngineTests PRIVATE RAY_DLSS_LINUX_PLUGIN_PATH="$<TARGET_FILE:RayDlssLinuxPlugin>")
    add_dependencies(RayEngineTests RayDlssLinuxPlugin)
endif()

# Test files: the engine's own test content and ufbx's sample FBX files (read-only).
target_compile_definitions(RayEngineTests PRIVATE RAY_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
# The engine's version (src/Version.cpp's header, written each build: src/CMakeLists.txt).
add_dependencies(RayEngineTests RayVersion)
target_include_directories(RayEngineTests PRIVATE "${RAY_VERSION_DIR}")
target_compile_definitions(RayEngineTests PRIVATE RAY_CMAKE_COMMAND="${CMAKE_COMMAND}" RAY_CMAKE_GENERATOR="${CMAKE_GENERATOR}"
    RAY_CMAKE_GENERATOR_PLATFORM="${CMAKE_GENERATOR_PLATFORM}")
# The shader build test compiles real passes when the tools are there (render/ShaderBuild).
target_compile_definitions(RayEngineTests PRIVATE RAY_SHADERMAKE_PATH="$<TARGET_FILE:ShaderMake>" RAY_DXC_PATH="${SHADERMAKE_DXC_PATH}"
    RAY_PRECOMPILED_SHADERS="${CMAKE_BINARY_DIR}/bin/shaders/rayengine")
add_dependencies(RayEngineTests ShaderMake)

target_link_libraries(RayEngineTests PRIVATE imgui)   # (the editor's menus: MenusTests)

if (APPLE)
    # The Mac's graphics layer, on a stand-in device: no GPU (src/render/mac).
    target_sources(RayEngineTests PRIVATE MacGraphicsTests.cpp MacDesktopTests.cpp "${CMAKE_SOURCE_DIR}/src/project/TrashMac.mm"
        "${CMAKE_SOURCE_DIR}/src/render/mac/MetalFx.mm" "${CMAKE_SOURCE_DIR}/src/render/mac/DockIcon.mm" "${CMAKE_SOURCE_DIR}/src/video/VideoWriterMac.mm")
    target_link_libraries(RayEngineTests PRIVATE "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo")
    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/project/TrashMac.mm" "${CMAKE_SOURCE_DIR}/src/render/mac/MetalFx.mm" "${CMAKE_SOURCE_DIR}/src/render/mac/DockIcon.mm" "${CMAKE_SOURCE_DIR}/src/video/VideoWriterMac.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(RayEngineTests PRIVATE RayMacGraphics NRI imgui "-framework Foundation" "-framework AppKit" "-framework Metal" "-weak_framework MetalFX")
endif()

add_test(NAME RayEngineTests COMMAND RayEngineTests)
if (TARGET RayFsr)
    add_dependencies(RayEngineTests RayFsr)
    target_compile_definitions(RayEngineTests PRIVATE RAY_FSR_LIBRARY_PATH="$<TARGET_FILE:RayFsr>")
endif()
if (DONUT_WITH_VULKAN AND TARGET Vulkan-Headers)
    target_sources(RayEngineTests PRIVATE "${CMAKE_SOURCE_DIR}/src/render/VulkanMicromapDeclarations.cpp")
    target_link_libraries(RayEngineTests PRIVATE Vulkan-Headers)   # (the headers only)
    target_compile_definitions(RayEngineTests PRIVATE RAY_TEST_VULKAN=1)
endif()
