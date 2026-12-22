# RayEngine - RayEngine.app, made, signed and zipped (ninja -C <build folder> package-app; docs/plans/mac.md, "An app a
# stranger can run"). Writes <build folder>/package/RayEngine.app and RayEngine-Mac-<date>.zip.
#   -DBUILD=<build folder> -DSOURCE=<repository> -DCOMPONENT=<install component> -DNRI=<libNRI.dylib>
#   -DCONVERTER=<Apple's libmetalirconverter.dylib>
# Signed ad hoc: no Apple account (2026-12-21), so whoever downloads it allows its first start in System Settings.

# The versions of Apple's library whose licence has been read (docs/legal/apple-metal-shader-converter-license.rtf).
# Another one: read the licence its installer shows, replace that file if it changed, then add its SHA-256.
set(RAY_CONVERTERS_READ
    cfb74a34127b98f29e7d1dfa1a4622f6276954fb51d235e66f9c535e27591b48)   # (4.0 beta 4)

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE failed OUTPUT_VARIABLE said ERROR_VARIABLE said)
    if (failed)
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "The app wasn't made: ${command}\n${said}")
    endif()
    set(said "${said}" PARENT_SCOPE)
endfunction()

get_filename_component(converter "${CONVERTER}" REALPATH)
file(SHA256 "${converter}" converterHash)
if (NOT converterHash IN_LIST RAY_CONVERTERS_READ)
    message(FATAL_ERROR "This is another version of Apple's shader converter (${converter}, SHA-256 ${converterHash}). "
        "Read the licence its installer shows before shipping it: cmake/PackageMac.cmake says how.")
endif()

set(package "${BUILD}/package")
set(app "${package}/RayEngine.app")
set(contents "${app}/Contents")
file(REMOVE_RECURSE "${app}")
file(MAKE_DIRECTORY "${contents}/MacOS" "${contents}/Frameworks" "${contents}/Resources")

# What's inside.
run("${CMAKE_COMMAND}" --install "${BUILD}" --component "${COMPONENT}" --prefix "${contents}/Resources")
file(COPY "${NRI}" "${converter}" DESTINATION "${contents}/Frameworks")
foreach (needed MacOS/RayEngine MacOS/RayPlayer Frameworks/libNRI.dylib Frameworks/libmetalirconverter.dylib
        Resources/RayEngine.icns Resources/shaders Resources/tools/dxc/dxc Resources/tools/lib/libdxcompiler.dylib
        Resources/source/cmake/ProjectCode.cmake Resources/licenses/Apple-Metal-Shader-Converter-LICENSE.rtf
        Resources/licenses/Apple-Metal-Shader-Converter-Acknowledgements.rtf)
    if (NOT EXISTS "${contents}/${needed}")
        message(FATAL_ERROR "The app wasn't made: ${needed} is missing from it.")
    endif()
endforeach()

# Its Info.plist, with the version the programs say (cmake/WriteVersion.cmake).
set(OUT "${package}/version.h")
include("${SOURCE}/cmake/WriteVersion.cmake")
file(REMOVE "${OUT}")
set(RAY_APP_VERSION "${major}.${minor}.${build}")
configure_file("${SOURCE}/cmake/MacInfo.plist.in" "${contents}/Info.plist" @ONLY)
run(/usr/bin/plutil -lint "${contents}/Info.plist")

# Smaller programs: the symbols only a debugger reads are dropped (a crash report still names functions).
run(/usr/bin/strip -S "${contents}/MacOS/RayEngine" "${contents}/MacOS/RayPlayer")

# Nothing in it names this Mac's folders, and with them the builder's account.
foreach (folder "$ENV{HOME}" "${SOURCE}" "${BUILD}")
    if (folder)
        execute_process(COMMAND /usr/bin/grep -rlF "${folder}/" "${contents}" OUTPUT_VARIABLE naming)
        if (naming)
            message(FATAL_ERROR "The app wasn't made: these files in it name this Mac's folders (${folder}):\n${naming}")
        endif()
    endif()
endforeach()

# Signing, last: ours first, then the app. Not --deep, which would sign Apple's library again; the hardened runtime off,
# so a project's own Code.dylib loads. DXC keeps its maker's signature.
run(/usr/bin/xattr -cr "${app}")
foreach (ours Resources/tools/ShaderMake Frameworks/libNRI.dylib MacOS/RayPlayer)
    run(/usr/bin/codesign --force --sign - "${contents}/${ours}")
endforeach()
run(/usr/bin/codesign --force --sign - "${app}")

# Checked: whole, and Apple's library as Apple made it.
run(/usr/bin/codesign --verify --strict "${app}")
file(SHA256 "${contents}/Frameworks/libmetalirconverter.dylib" shippedHash)
run(/usr/bin/codesign -dvv "${contents}/Frameworks/libmetalirconverter.dylib")
if (NOT shippedHash STREQUAL converterHash OR NOT said MATCHES "Authority=Apple Root CA")
    message(FATAL_ERROR "The app wasn't made: Apple's shader converter in it isn't as Apple made it.")
endif()

string(TIMESTAMP date "%Y-%m-%d")
set(zip "${package}/RayEngine-Mac-${date}.zip")
file(REMOVE "${zip}")
run(/usr/bin/ditto -c -k --keepParent "${app}" "${zip}")
file(SIZE "${zip}" bytes)
math(EXPR megabytes "${bytes} / 1000000")
message(STATUS "RayEngine ${RAY_APP_VERSION}: ${zip} (${megabytes} MB)")
