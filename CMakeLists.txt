cmake_minimum_required(VERSION 3.21)
project(GAME C CXX)

#region Options

option(JOLT_BUILD_DEBUG_RENDERER "Whether or not to enable the Jolt debug renderer. Note that this has a performance impact even if the renderer is not visible." OFF)
option(JOLT_BUILD_ENABLE_ASSERTS "Whether or not to enable the Jolt's assert macros. This overrides the build type and forces them to be enabled always." ON)
option(JOLT_BUILD_TYPE_RELWITHDEBINFO "Whether or not to compile Jolt using a RelWithDebInfo build even when compiling a debug build of GAME." ON)

option(STANDALONE_LAUNCHER "Whether or not to build only the launcher" OFF)

set(X86_64_VERSION "3" CACHE STRING "The x86_64 microarchitecture level to target, 1 to 4. Using lower levels has a performance penalty.") # See https://en.wikipedia.org/wiki/X86-64#Microarchitecture_levels for details

option(USE_DISCORD_SDK "Whether or not to enable the Discord Game SDK" ON)

option(ENABLE_STEAMWORKS "Whether or not to enable Steamworks integration. You must also set the STEAMWORKS_SDK_PATH and STEAMWORKS_APP_ID variables when using this." OFF)
set(STEAMWORKS_SDK_PATH "/path/to/steamworks/sdk" CACHE STRING "The absolute path to the Steamworks SDK. Do not add a trailing slash.")
set(STEAMWORKS_APP_ID "480" CACHE STRING "The Steam AppID to use with Steamworks")

option(ENABLE_ASAN "Enable the Address Sanitizer (https://github.com/google/sanitizers/wiki/AddressSanitizer)" OFF)

#endregion

if (CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    set(MSVC_ABI ON)
endif ()

get_property(IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if (IS_MULTI_CONFIG)
    set(OUTPUT_ROOT "${CMAKE_BINARY_DIR}/out/$<CONFIG>")
    set(CMAKE_BUILD_TYPE "")
else ()
    set(OUTPUT_ROOT "${CMAKE_BINARY_DIR}/out")
    if (NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "" FORCE)
    endif ()
endif ()

#region Compile flags

include(engine/cmake/Helpers.cmake)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_MODULE_STD OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${OUTPUT_ROOT})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${OUTPUT_ROOT}/bin)

enable_lto()
set(CMAKE_SKIP_RPATH ON)
set(CMAKE_PLATFORM_NO_VERSIONED_SONAME ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

get_filename_component(DEPS_ABS_PATH "${FETCHCONTENT_BASE_DIR}" ABSOLUTE)
get_filename_component(REPO_ABS_PATH "${CMAKE_SOURCE_DIR}" ABSOLUTE)

set(COMPILER_WARNING_FLAGS -Wall -Wextra -Wno-missing-field-initializers -Wno-c23-extensions -Wundef -Wvla)
add_compile_options(
        -fmacro-prefix-map=${REPO_ABS_PATH}=/repo
        -fmacro-prefix-map=${DEPS_ABS_PATH}=/deps
        -fno-strict-aliasing
        $<$<OR:$<COMPILE_LANG_AND_ID:C,GNU>,$<COMPILE_LANG_AND_ID:CXX,GNU>>:-fcanon-prefix-map>
)

if (ENABLE_ASAN)
    if (MSVC_ABI)
        set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
    endif ()
    add_compile_options(-fsanitize=address)
    add_link_options(
            -fsanitize=address
            "$<$<OR:$<LINK_LANG_AND_ID:C,Clang>,$<LINK_LANG_AND_ID:CXX,Clang>>:-shared-libasan;-frtlib-add-rpath>"
    )
endif ()

if (WIN32 AND NOT MSVC_ABI)
    add_link_options(-static-libgcc -static-libstdc++)
endif ()

add_compile_options(
        $<$<CONFIG:Debug>:-O0>
        $<$<CONFIG:Release>:-g0>
        $<$<AND:$<CONFIG:Release>,$<NOT:$<BOOL:${ENABLE_ASAN}>>>:-fvisibility=hidden>
        $<$<CONFIG:RelWithDebInfo>:-UNDEBUG>
        $<$<CONFIG:Debug,RelWithDebInfo>:-g>
        "$<$<CONFIG:Release,RelWithDebInfo>:-O3;-fdata-sections;-ffunction-sections>"

        "$<$<COMPILE_LANGUAGE:C>:SHELL:${CMAKE_C_FLAGS}>"
        "$<$<COMPILE_LANGUAGE:CXX>:SHELL:${CMAKE_CXX_FLAGS}>"
)
if (MSVC_ABI)
    add_link_options($<$<CONFIG:Release,RelWithDebInfo>:LINKER:/OPT:REF>)
else ()
    add_link_options(
            $<$<CONFIG:Release>:-s>
            $<$<CONFIG:Release,RelWithDebInfo>:LINKER:--gc-sections>
    )
endif ()

#endregion

detect_platform()

set(ENGINE_SOURCE_DIR ${CMAKE_SOURCE_DIR} CACHE PATH "The root directory of the engine, containing both the engine and the launcher projects")

if (NOT STANDALONE_LAUNCHER)
    add_subdirectory(game)
else ()
    add_custom_target(game)
endif ()

add_subdirectory(${ENGINE_SOURCE_DIR}/launcher launcher)
