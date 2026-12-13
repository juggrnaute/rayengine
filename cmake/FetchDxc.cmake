# Downloads Microsoft's DirectX Shader Compiler (DXC) into external/dxc the first
# time CMake runs. Used for both DXIL (D3D12) and SPIR-V (Vulkan) shaders.

set(RAY_DXC_VERSION "v1.9.2602")
set(RAY_DXC_DIR "${CMAKE_SOURCE_DIR}/external/dxc")

if (WIN32)
    set(_dxc_url "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2602/dxc_2026_02_20.zip")
    set(_dxc_exe "${RAY_DXC_DIR}/bin/x64/dxc.exe")
else()
    set(_dxc_url "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2602/linux_dxc_2026_02_20.x86_64.tar.gz")
    set(_dxc_exe "${RAY_DXC_DIR}/bin/dxc")
endif()

if (NOT EXISTS "${RAY_DXC_DIR}/${RAY_DXC_VERSION}.ver")
    message(STATUS "Downloading DXC ${RAY_DXC_VERSION}")
    file(REMOVE_RECURSE "${RAY_DXC_DIR}")
    file(DOWNLOAD "${_dxc_url}" "${RAY_DXC_DIR}.archive" STATUS _dl_status SHOW_PROGRESS)
    list(GET _dl_status 0 _dl_code)
    if (NOT _dl_code EQUAL 0)
        list(GET _dl_status 1 _dl_msg)
        message(FATAL_ERROR "DXC download failed (${_dl_msg}). If this is an SSL error, use the CMake that ships with Visual Studio (see README).")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${RAY_DXC_DIR}.archive" DESTINATION "${RAY_DXC_DIR}")
    file(REMOVE "${RAY_DXC_DIR}.archive")
    if (NOT WIN32)
        file(CHMOD "${_dxc_exe}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    endif()
    file(WRITE "${RAY_DXC_DIR}/${RAY_DXC_VERSION}.ver" "")
endif()

if (NOT EXISTS "${_dxc_exe}")
    message(FATAL_ERROR "DXC not found at ${_dxc_exe}")
endif()

set(DXC_PATH "${_dxc_exe}" CACHE STRING "DXC for DXIL" FORCE)
set(DXC_SPIRV_PATH "${_dxc_exe}" CACHE STRING "DXC for SPIR-V" FORCE)
# ShaderMake (via Donut) looks for these.
set(SHADERMAKE_DXC_PATH "${_dxc_exe}" CACHE STRING "DXC for DXIL" FORCE)
set(SHADERMAKE_DXC_VK_PATH "${_dxc_exe}" CACHE STRING "DXC for SPIR-V" FORCE)
