cmake_minimum_required(VERSION 3.18) # TODO: Figure out the real number for all of these (and test with that version)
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

#region Compile flags

include(engine/cmake/Helpers.cmake)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_MODULE_STD OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out/bin)
file(MAKE_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
file(MAKE_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})

set(CMAKE_SKIP_RPATH ON)
set(CMAKE_PLATFORM_NO_VERSIONED_SONAME ON)

if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "" FORCE)
endif ()

get_filename_component(DEPS_ABS_PATH "${FETCHCONTENT_BASE_DIR}" ABSOLUTE)
get_filename_component(REPO_ABS_PATH "${CMAKE_SOURCE_DIR}" ABSOLUTE)

set(COMPILER_WARNING_FLAGS -Wall -Wextra -Wno-missing-field-initializers -Wno-c23-extensions -Wundef -Wvla)
set(CMAKE_C_FLAGS "-fPIC -fmacro-prefix-map=${REPO_ABS_PATH}=/repo -fmacro-prefix-map=${DEPS_ABS_PATH}=/deps -fno-strict-aliasing ${CMAKE_C_FLAGS}")
if (CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set(CMAKE_C_FLAGS "-fcanon-prefix-map ${CMAKE_C_FLAGS}")
endif ()

if (ENABLE_ASAN)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fsanitize=address -fvisibility=default")
    if (CMAKE_C_COMPILER_ID STREQUAL "Clang")
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -shared-libasan -frtlib-add-rpath")
    endif ()
endif ()

if (WIN32)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -static-libgcc -static-libstdc++")
endif ()

set(CMAKE_C_FLAGS_DEBUG "-g -O0")
set(CMAKE_C_FLAGS_RELEASE "-g0 -O3 -s -DNDEBUG -fdata-sections -ffunction-sections -Wl,--gc-sections -fvisibility=hidden")
set(CMAKE_C_FLAGS_RELWITHDEBINFO "-g -O3 -fdata-sections -ffunction-sections -Wl,--gc-sections")

set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS}")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE}")
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_C_FLAGS_RELWITHDEBINFO}")

if (CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    enable_lto()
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
