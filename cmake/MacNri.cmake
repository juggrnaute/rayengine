# The Mac's graphics layer: NVRHI on top of NRI (decision 0023). NRI is unmodified and pinned in external/nri; ours is in
# src/render/mac. Only Mac builds include this file.
# NRI's own extras stay off: nothing of NVIDIA's under a proprietary licence (NGX is DLSS), and no Vulkan, whose headers it
# would download. It does download Apple's metal-cpp (Apache 2.0) as the build is set up.
foreach(off VK_SUPPORT D3D11_SUPPORT D3D12_SUPPORT WGPU_SUPPORT NVTX_SUPPORT IMGUI_EXTENSION NGX_SDK NIS_SDK FFX_SDK XESS_SDK)
    set(NRI_ENABLE_${off} OFF CACHE BOOL "" FORCE)
endforeach()
foreach(on METAL_SUPPORT METAL_SHADER_CONVERTER NONE_SUPPORT VALIDATION_SUPPORT)
    set(NRI_ENABLE_${on} ON CACHE BOOL "" FORCE)
endforeach()
if (NOT EXISTS "${CMAKE_SOURCE_DIR}/external/nri/CMakeLists.txt")
    message(FATAL_ERROR "external/nri is missing: run git submodule update --init external/nri")
endif()
add_subdirectory("${CMAKE_SOURCE_DIR}/external/nri" "${CMAKE_BINARY_DIR}/external/nri" EXCLUDE_FROM_ALL)

# The device alone: what the tests use, without a window.
add_library(RayMacGraphics STATIC)
file(GLOB RAY_MAC_GRAPHICS_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/render/mac/Nri*")
target_sources(RayMacGraphics PRIVATE ${RAY_MAC_GRAPHICS_SOURCES})
# (NVRHI's src: its state tracker, which its own backends share and its public headers leave out.)
target_include_directories(RayMacGraphics PUBLIC "${CMAKE_SOURCE_DIR}/src" PRIVATE "${CMAKE_SOURCE_DIR}/external/donut/nvrhi/src")
target_link_libraries(RayMacGraphics PUBLIC nvrhi PRIVATE NRI "-framework Metal" "-framework Foundation")
set_source_files_properties("${CMAKE_SOURCE_DIR}/src/render/mac/NriClassic.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# The window.
add_library(RayMacWindow STATIC src/render/mac/MacDeviceManager.cpp src/render/mac/MacDeviceManager.h
    src/render/mac/Presenter.mm src/render/mac/Presenter.h src/render/mac/WindowSize.h)
target_include_directories(RayMacWindow PRIVATE "${CMAKE_SOURCE_DIR}/external/donut/nvrhi/src")
target_link_libraries(RayMacWindow PUBLIC RayMacGraphics donut_app donut_engine donut_core PRIVATE NRI "-framework Cocoa" "-framework Metal" "-framework QuartzCore")
set_source_files_properties(src/render/mac/Presenter.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
set_target_properties(RayMacGraphics RayMacWindow PROPERTIES FOLDER "RayEngine")
