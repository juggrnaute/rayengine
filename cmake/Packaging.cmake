# RayEngine - the shareable build.
#
# Installing the "RayEngine" component produces a self-contained folder:
#   RayEngine.exe (plus any DLLs and the Visual C++ runtime next to it)
#   D3D12/     the D3D12 Agility SDK's runtime (the exe needs it to make its device)
#   shaders/   compiled shaders
#   docs/      the reference page (Help > Documentation)
#   assets/    built-in test content
#   tools/     ShaderMake and DXC (tools/dxc), to compile a project's shaders while the editor runs
#   source/    what that and building a project's Code/ folder read: shaders/ (the engine's shader
#              sources), external/donut/include/donut/shaders (Donut's shader headers, MIT), include/
#              (the engine's public headers) and cmake/ (ProjectCode.cmake and its entry file)
#   licenses/  every notice we must ship: RayEngine's own (Apache 2.0, LICENSE and NOTICE) and each third party's
# On a Mac that folder is the inside of RayEngine.app (Contents/Resources; the programs go in Contents/MacOS), which
# cmake/PackageMac.cmake makes, signs and zips.
# CPack zips that folder. Dependencies install their own headers and libraries too; those
# belong to other components and are left out.

set(RAY_INSTALL_COMPONENT RayEngine)

if (APPLE)
    install(TARGETS RayEngine RayPlayer RUNTIME DESTINATION ../MacOS COMPONENT ${RAY_INSTALL_COMPONENT})
    # The icon as a Mac wants it: beside the programs too, for a game built from a development build.
    execute_process(COMMAND /usr/bin/sips -s format icns "${CMAKE_SOURCE_DIR}/assets/icons/rayengine.ico" --out "${CMAKE_BINARY_DIR}/bin/RayEngine.icns"
        OUTPUT_QUIET ERROR_VARIABLE _icon_error RESULT_VARIABLE _icon_failed)
    if (_icon_failed)
        message(FATAL_ERROR "The Mac icon wasn't made: ${_icon_error}")
    endif()
    install(FILES "${CMAKE_BINARY_DIR}/bin/RayEngine.icns" DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT})
else()
    install(TARGETS RayEngine RayPlayer RUNTIME DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT})
endif()
if (UNIX AND NOT APPLE AND CMAKE_STRIP)
    # The line numbers stay behind (they double the download); the function names a crash report needs go along.
    install(CODE "
        foreach(program RayEngine RayPlayer)
            execute_process(COMMAND \"${CMAKE_STRIP}\" --strip-debug \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/\${program}\")
        endforeach()
    " COMPONENT ${RAY_INSTALL_COMPONENT})
endif()

if (TARGET RayFsr)
    install(TARGETS RayFsr LIBRARY DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT})   # (FSR 3.1 on Linux, beside the program)
endif()

# Any DLLs that ended up beside the executable (looked up when installing, after the build).
# (Beside the exe: bin/ with Ninja, bin/Release with Visual Studio. Generator expressions are
# worked out per configuration in install(CODE).)
install(CODE "
    file(GLOB _ray_dlls \"${CMAKE_BINARY_DIR}/bin/*.dll\" \"$<TARGET_FILE_DIR:RayEngine>/*.dll\")
    # Never NVIDIA's DLSS library or a second copy of Streamline's (they belong in plugins/, and DLSS's nowhere in
    # a package: a build folder from before 2026-12-08 still has them beside the exe), nor the tests' own libraries.
    list(FILTER _ray_dlls EXCLUDE REGEX \"/(nvngx_[^/]*|sl[.][^/]*|[^/]*TestPlugin|TestCode)[.]dll$\")
    if (_ray_dlls)
        list(REMOVE_DUPLICATES _ray_dlls)
        file(INSTALL \${_ray_dlls} DESTINATION \"\${CMAKE_INSTALL_PREFIX}\")
    endif()
" COMPONENT ${RAY_INSTALL_COMPONENT})

# The DLSS plugin as a Windows build bundles it (RAYENGINE_BUNDLE_DLSS_PLUGIN): our plugin and Streamline's MIT
# libraries. Never NVIDIA's DLSS library, even where the packager's own bin/plugins has it installed.
if (RAYENGINE_BUNDLE_DLSS_PLUGIN)
    # (Streamline's licence is in licenses/ with the rest.)
    foreach(file RayDlssPlugin.dll sl.interposer.dll sl.common.dll sl.pcl.dll sl.dlss_d.dll)
        install(FILES "${CMAKE_BINARY_DIR}/bin/plugins/${file}" DESTINATION plugins COMPONENT ${RAY_INSTALL_COMPONENT})
    endforeach()
endif()
# Linux's: our plugin alone, by name, so nothing the packager installed beside it goes along.
if (RAY_DLSS_LINUX_PLUGIN)
    install(FILES "$<TARGET_FILE:RayDlssLinuxPlugin>" DESTINATION plugins COMPONENT ${RAY_INSTALL_COMPONENT})
endif()
if (APPLE)   # (without the shader tool's notes, which name this Mac's folders)
    install(DIRECTORY "${CMAKE_BINARY_DIR}/bin/shaders" DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT} PATTERN ".ShaderMake*" EXCLUDE)
else()
    install(DIRECTORY "${CMAKE_BINARY_DIR}/bin/shaders" DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT})
endif()
# RayDenoiser's network, beside the program (its Open Image Denoise notice is in licenses/, below).
install(FILES "${CMAKE_SOURCE_DIR}/assets/raydenoiser/raydenoiser.rdnn" DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT})
# Compiling a project's shaders and building its code on a machine that didn't build the engine (render/ShaderBuild,
# play/CodeBuild look beside the executable first). Possible since RTXDI's and NRD's headers left the shaders
# (2026-12-08): what the shaders include now is our own and Donut's (MIT). DXC: dxc.exe and dxcompiler.dll under the
# University of Illinois/NCSA licence, dxil.dll under Microsoft's (its distributable code); both notices in licenses/.
# (A game build carries none of this: it gets compiled shaders only.)
install(PROGRAMS "$<TARGET_FILE:ShaderMake>" DESTINATION tools COMPONENT ${RAY_INSTALL_COMPONENT})
if (WIN32)
    install(DIRECTORY "${RAY_DXC_DIR}/bin/x64/" DESTINATION tools/dxc COMPONENT ${RAY_INSTALL_COMPONENT})
elseif (APPLE)
    # (The Vulkan SDK's, signed by its maker: copied as it is.)
    get_filename_component(_dxc_real "${SHADERMAKE_DXC_PATH}" REALPATH)
    get_filename_component(_dxc_home "${_dxc_real}/../.." ABSOLUTE)
    install(PROGRAMS "${_dxc_real}" DESTINATION tools/dxc RENAME dxc COMPONENT ${RAY_INSTALL_COMPONENT})
    install(PROGRAMS "${_dxc_home}/lib/libdxcompiler.dylib" DESTINATION tools/lib COMPONENT ${RAY_INSTALL_COMPONENT})
else()
    install(DIRECTORY "${RAY_DXC_DIR}/bin/" DESTINATION tools/dxc COMPONENT ${RAY_INSTALL_COMPONENT} USE_SOURCE_PERMISSIONS)
    install(DIRECTORY "${RAY_DXC_DIR}/lib/" DESTINATION tools/lib COMPONENT ${RAY_INSTALL_COMPONENT} USE_SOURCE_PERMISSIONS)
endif()
if (APPLE)   # (built from the open source alone: nothing of it is under Microsoft's own terms)
    install(FILES "${CMAKE_SOURCE_DIR}/docs/legal/dxc-license.txt" DESTINATION licenses RENAME DXC-LICENSE-LLVM.txt COMPONENT ${RAY_INSTALL_COMPONENT})
else()
    install(FILES "${RAY_DXC_DIR}/LICENSE-LLVM.txt" DESTINATION licenses RENAME DXC-LICENSE-LLVM.txt COMPONENT ${RAY_INSTALL_COMPONENT})
    install(FILES "${RAY_DXC_DIR}/LICENSE-MS.txt" DESTINATION licenses RENAME DXC-LICENSE-MS.txt COMPONENT ${RAY_INSTALL_COMPONENT})
endif()
# Only the shader sources a project's shaders are compiled with (cmake/PackageShaderSources.cmake): the passes that
# run them and what those include. RayDenoiser and every other pass ship compiled only.
install(CODE "
    set(RAY_SHADERS_SOURCE \"${CMAKE_SOURCE_DIR}/shaders\")
    set(RAY_SHADERS_DEST \"\${CMAKE_INSTALL_PREFIX}/source/shaders\")
    include(\"${CMAKE_SOURCE_DIR}/cmake/PackageShaderSources.cmake\")
" COMPONENT ${RAY_INSTALL_COMPONENT})
install(DIRECTORY "${CMAKE_SOURCE_DIR}/external/donut/include/donut/shaders/" DESTINATION source/external/donut/include/donut/shaders
    COMPONENT ${RAY_INSTALL_COMPONENT})
install(FILES "${CMAKE_SOURCE_DIR}/external/donut/LICENSE.txt" DESTINATION source/external/donut COMPONENT ${RAY_INSTALL_COMPONENT})
install(DIRECTORY "${CMAKE_SOURCE_DIR}/include/" DESTINATION source/include COMPONENT ${RAY_INSTALL_COMPONENT})
install(FILES "${CMAKE_SOURCE_DIR}/cmake/ProjectCode.cmake" "${CMAKE_SOURCE_DIR}/cmake/ProjectCodeEntry.cpp"
    DESTINATION source/cmake COMPONENT ${RAY_INSTALL_COMPONENT})
# The D3D12 Agility SDK's runtime, D3D12/ beside the exe: the exe asks for it by version, and
# without it creating the device fails (0x887E0003, "Couldn't create the graphics device").
if (WIN32 AND DONUT_D3D_AGILITY_SDK_ENABLED)
    install(CODE "
        file(INSTALL \"$<TARGET_FILE_DIR:RayEngine>/D3D12\" DESTINATION \"\${CMAKE_INSTALL_PREFIX}\")
    " COMPONENT ${RAY_INSTALL_COMPONENT})
endif()
install(DIRECTORY "${CMAKE_SOURCE_DIR}/assets" DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT}
    PATTERN "icons" EXCLUDE        # the icon is built into the executable
    PATTERN "raydenoiser" EXCLUDE) # its network goes beside the exe and its notice into licenses/ (above): one copy each

# RayEngine's own licence and notice, beside the program (Apache 2.0: 2026-12-13, decision 0022). (The same two
# are in licenses/ for games, below.)
install(FILES "${CMAKE_SOURCE_DIR}/LICENSE" DESTINATION . RENAME LICENSE.txt COMPONENT ${RAY_INSTALL_COMPONENT})
install(FILES "${CMAKE_SOURCE_DIR}/NOTICE" DESTINATION . RENAME NOTICE.txt COMPONENT ${RAY_INSTALL_COMPONENT})
# What a tester reads first: what the editor needs and how to start it (README.md is for building from source).
if (WIN32)
    set(RAY_PACKAGE_README package-readme.txt)
elseif (APPLE)
    set(RAY_PACKAGE_README package-readme-mac.txt)
else()
    set(RAY_PACKAGE_README package-readme-linux.txt)
endif()
install(FILES "${CMAKE_SOURCE_DIR}/docs/legal/${RAY_PACKAGE_README}" DESTINATION . RENAME README.txt
    COMPONENT ${RAY_INSTALL_COMPONENT})

# The reference page (Help > Documentation), kept current by tests/ReferencePageTests.cpp.
install(FILES "${CMAKE_SOURCE_DIR}/docs/reference.html" DESTINATION docs COMPONENT ${RAY_INSTALL_COMPONENT})

# NVIDIA's license requires its notices to travel with the binaries: gathered into bin/licenses when
# CMake configures, so a game built from a development build (File > Build Game, src/GameBuild.h)
# ships them too, and installed from there.
set(RAY_LICENSE_FILES
    # (RayEngine's own: the engine's parts in a game are under it too, so they travel with the game.)
    "${CMAKE_SOURCE_DIR}/LICENSE|RayEngine-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/NOTICE|RayEngine-NOTICE.txt"
    "${CMAKE_SOURCE_DIR}/THIRD_PARTY.md|THIRD_PARTY.md"
    "${CMAKE_SOURCE_DIR}/external/donut/LICENSE.txt|Donut-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/donut/ThirdPartyLicenses.txt|Donut-ThirdPartyLicenses.txt"
    "${CMAKE_SOURCE_DIR}/external/flecs/LICENSE|flecs-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/ufbx/LICENSE|ufbx-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/imgui/LICENSE.txt|ImGui-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/imguizmo/LICENSE|ImGuizmo-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/cpp-httplib/LICENSE|cpp-httplib-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/bc7enc_rdo/LICENSE|bc7enc-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/jolt/LICENSE|Jolt-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/recastnavigation/License.txt|RecastDetour-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/miniaudio/LICENSE|miniaudio-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/vorbis/COPYING|libvorbis-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/ogg/COPYING|libogg-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/freetype/docs/FTL.TXT|FreeType-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/external/harfbuzz/COPYING|HarfBuzz-LICENSE.txt"
    "${DONUT_ZSTD_FETCH_DIR}/LICENSE|zstd-LICENSE.txt"
    "${CMAKE_SOURCE_DIR}/assets/icons/Lucide-LICENSE.txt|Lucide-LICENSE.txt"
    # (RayDenoiser's network is trained starting from Open Image Denoise's weights: its notice travels with the engine,
    # whichever way the network file comes to be beside it. 2026-12-08.)
    "${CMAKE_SOURCE_DIR}/assets/raydenoiser/OpenImageDenoise-LICENSE.txt|OpenImageDenoise-LICENSE.txt"
    # (And the CC BY scenes it was trained on, credited wherever it goes.)
    "${CMAKE_SOURCE_DIR}/assets/raydenoiser/TrainingScenes-CREDITS.txt|RayDenoiser-TrainingScenes-CREDITS.txt")
# AMD FidelityFX SDK (MIT): its signed DLLs (on Linux, the library built from its source) beside the exe.
if (RAY_FSR_FOUND)
    list(APPEND RAY_LICENSE_FILES "${RAY_FSR_DIR}/LICENSE.txt|FidelityFX-SDK-LICENSE.txt")
endif()
# The Mac's graphics layer (cmake/MacNri.cmake): NRI, and Apple's metal-cpp, which is compiled into it.
if (APPLE)
    list(APPEND RAY_LICENSE_FILES "${CMAKE_SOURCE_DIR}/external/nri/LICENSE.txt|NRI-LICENSE.txt"
        "${CMAKE_BINARY_DIR}/_deps/metal_cpp-src/LICENSE.txt|metal-cpp-LICENSE.txt")
    # Apple's shader converter, which ships in the editor's app and in every game. Its licence is only shown by Apple's
    # installer, never installed (the LICENSE.txt beside its headers is the headers'), so a copy is kept here; its
    # acknowledgements are installed with it.
    find_file(RAY_APPLE_CONVERTER_ACKNOWLEDGEMENTS metal_irconverter/Acknowledgements.rtf PATHS "${NRI_METAL_SHADER_CONVERTER_INCLUDE_PATH}" /usr/local/include
        NO_DEFAULT_PATH)
    list(APPEND RAY_LICENSE_FILES "${CMAKE_SOURCE_DIR}/docs/legal/apple-metal-shader-converter-license.rtf|Apple-Metal-Shader-Converter-LICENSE.rtf"
        "${RAY_APPLE_CONVERTER_ACKNOWLEDGEMENTS}|Apple-Metal-Shader-Converter-Acknowledgements.rtf")
endif()
# (The Inter font's license ships with the font, in assets/fonts.)
# The folder made afresh each time the build is set up: only the notices of what the engine holds now. (A build
# folder with history kept every licence ever copied into it, and a package and every game took them all: NRD's,
# RTXDI's and DLSS's were still going out on 2026-12-08, the day those left. the author found them in a package.)
file(REMOVE_RECURSE "${CMAKE_BINARY_DIR}/bin/licenses")
foreach(entry IN LISTS RAY_LICENSE_FILES)
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 from)
    list(GET parts 1 name)
    if (EXISTS "${from}")
        configure_file("${from}" "${CMAKE_BINARY_DIR}/bin/licenses/${name}" COPYONLY)
    else()
        message(WARNING "A license file to ship is missing: ${from}")
    endif()
endforeach()
install(DIRECTORY "${CMAKE_BINARY_DIR}/bin/licenses" DESTINATION . COMPONENT ${RAY_INSTALL_COMPONENT})

# The Visual C++ runtime DLLs, so the other machine needs no separate redistributable install.
if (MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT ${RAY_INSTALL_COMPONENT})
    include(InstallRequiredSystemLibraries)
    # Beside the programs as well, so a game built from a development build carries them too.
    if (CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
        file(COPY ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION "${CMAKE_BINARY_DIR}/bin")
    endif()
endif()

if (APPLE)
    # RayEngine.app, signed and zipped: ninja -C <build folder> package-app. (FreeType's build has taken the name "package".)
    add_custom_target(package-app COMMAND ${CMAKE_COMMAND} "-DBUILD=${CMAKE_BINARY_DIR}" "-DSOURCE=${CMAKE_SOURCE_DIR}"
        "-DCOMPONENT=${RAY_INSTALL_COMPONENT}" "-DNRI=$<TARGET_FILE:NRI>" "-DCONVERTER=${NRI_METAL_SHADER_CONVERTER_LIBRARY}"
        -P "${CMAKE_SOURCE_DIR}/cmake/PackageMac.cmake" USES_TERMINAL VERBATIM)
    add_dependencies(package-app RayEngine RayPlayer)
    return()
endif()

# Zip it: cmake --build build --config Release --target PACKAGE (Visual Studio) or "package" (Ninja).
string(TIMESTAMP RAY_PACKAGE_DATE "%Y-%m-%d")
set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_NAME RayEngine)
set(CPACK_PACKAGE_FILE_NAME "RayEngine-${RAY_PACKAGE_DATE}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
if (NOT WIN32)
    # Everything in one folder inside the zip: Linux's unzip puts what's in it straight into the folder you're in.
    # (Windows' Extract All makes the folder itself.)
    set(CPACK_PACKAGE_FILE_NAME "RayEngine-Linux-${RAY_PACKAGE_DATE}")
    set(CPACK_COMPONENT_INCLUDE_TOPLEVEL_DIRECTORY ON)
endif()
set(CPACK_COMPONENTS_ALL ${RAY_INSTALL_COMPONENT})
set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/package")
include(CPack)
