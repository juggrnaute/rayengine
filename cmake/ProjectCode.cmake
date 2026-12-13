# RayEngine - builds a project's Code/ folder into its code library (gameplay plan G2, decision
# 0012). A project's Code/CMakeLists.txt includes this; the editor runs CMake with
#   -DRAY_ENGINE_DIR=<the engine's folder>  -DRAY_CODE_OUTPUT=<the project's Cache/Code/bin>
# using the same compiler and settings as the engine. Every .cpp and .h under Code/ is built.

if(NOT RAY_ENGINE_DIR)
    message(FATAL_ERROR "RAY_ENGINE_DIR isn't set: the project's code is built by the editor (Code > Build).")
endif()
if(NOT RAY_CODE_OUTPUT)
    set(RAY_CODE_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bin")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

file(GLOB_RECURSE RAY_CODE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/*.h")
add_library(Code SHARED ${RAY_CODE_SOURCES} "${RAY_ENGINE_DIR}/cmake/ProjectCodeEntry.cpp")
target_include_directories(Code PRIVATE "${RAY_ENGINE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(Code PROPERTIES
    PREFIX ""
    OUTPUT_NAME Code
    CXX_VISIBILITY_PRESET hidden
    RUNTIME_OUTPUT_DIRECTORY "${RAY_CODE_OUTPUT}"
    LIBRARY_OUTPUT_DIRECTORY "${RAY_CODE_OUTPUT}")
foreach(config Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER ${config} CONFIG)
    set_target_properties(Code PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CONFIG} "${RAY_CODE_OUTPUT}"
        LIBRARY_OUTPUT_DIRECTORY_${CONFIG} "${RAY_CODE_OUTPUT}")
endforeach()
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${RAY_CODE_SOURCES})
if(MSVC)
    # A standard preprocessor (RAY_COMPONENT needs __VA_OPT__), UTF-8 source, standard C++.
    target_compile_options(Code PRIVATE /Zc:preprocessor /utf-8 /permissive- /W3)
    # Debug information in Release too: a crash in the project's code names the line.
    target_compile_options(Code PRIVATE /Zi)
    target_link_options(Code PRIVATE /DEBUG /INCREMENTAL:NO)
endif()
