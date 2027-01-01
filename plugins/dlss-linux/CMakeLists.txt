# RayEngine's DLSS plugin for Linux (x86-64): our half, built with the engine and shipped with it. It is made from our own source and
# Khronos's Vulkan headers: nothing of NVIDIA's is included, linked, downloaded or needed to build it (docs/plans/denoiser-plugins.md,
# "Linux"). What it needs of NVIDIA's reaches a computer only through the editor's Install step.
add_library(RayDlssLinuxPlugin SHARED DlssLinuxPlugin.cpp NgxInterface.h)
# (plugins/dlss: ViewportSlots.h, ours, shared with the Windows plugin.)
target_include_directories(RayDlssLinuxPlugin PRIVATE "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/plugins/dlss")
target_link_libraries(RayDlssLinuxPlugin PRIVATE Vulkan-Headers ${CMAKE_DL_LIBS})   # (the headers only: Vulkan's loader is the engine's)
target_compile_options(RayDlssLinuxPlugin PRIVATE -Wall -Wextra)
target_link_options(RayDlssLinuxPlugin PRIVATE -Wl,--no-undefined)   # (a call to anything of NVIDIA's by name would stop the build here)
set_target_properties(RayDlssLinuxPlugin PROPERTIES PREFIX "" CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON FOLDER "RayEngine"
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/plugins")
