cmake_minimum_required(VERSION 3.21) # Required by Luna dependency
project(engine C CXX)

include(CheckIncludeFile)
include(cmake/FetchPackage.cmake)
include(cmake/Helpers.cmake)

detect_platform()

#region Dependencies

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

message(STATUS "Fetching SDL3...")
set(BUILD_SHARED_LIBS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out/bin) # TODO SDL3 seems to put its DLLs in the RUNTIME output dir for some reason
disable_options(SDL_GPU_DEFAULT SDL_RENDER_DEFAULT SDL_CAMERA_DEFAULT SDL_HIDAPI_DEFAULT SDL_POWER_DEFAULT
        SDL_SENSOR_DEFAULT SDL_DIALOG_DEFAULT SDL_TRAY_DEFAULT SDL_DISKAUDIO SDL_DUMMYAUDIO SDL_DUMMYVIDEO SDL_OPENGLES
        SDL_DIRECTX SDL_VIVANTE SDL_OFFSCREEN SDL_DUMMYCAMERA SDL_HIDAPI SDL_VIRTUAL_JOYSTICK SDL_KMSDRM SDL_OPENGL)
fetch_package_tag(https://github.com/libsdl-org/SDL.git release-3.*.* SDL3)

message(STATUS "Fetching SDL3_mixer...")
disable_options(SDLMIXER_AIFF SDLMIXER_VOC SDLMIXER_AU SDLMIXER_FLAC SDLMIXER_GME SDLMIXER_MOD SDLMIXER_MP3
        SDLMIXER_MIDI SDLMIXER_OPUS SDLMIXER_VORBIS_STB SDLMIXER_VORBIS_VORBISFILE SDLMIXER_WAVPACK)
fetch_package_tag(https://github.com/libsdl-org/SDL_mixer.git release-3.*.* SDL3_mixer)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out)

message(STATUS "Fetching zlib...")
disable_options(ZLIB_BUILD_TESTING ZLIB_BUILD_SHARED ZLIB_INSTALL)
fetch_package_tag(https://github.com/madler/zlib v1.* zlib)

fetch_dict()

message(STATUS "Fetching Luna...")
FetchContent_Declare(
        Luna
        GIT_REPOSITORY https://github.com/NBT22/Luna
        GIT_TAG 821815e1e645cbf28068bcc39f6aa09484fa46bc
        GIT_PROGRESS TRUE
)
FetchContent_MakeAvailable(Luna)

if (x86_64 AND USE_DISCORD_SDK)
    fetch_discord_sdk()
endif ()

message(STATUS "Fetching CGLM...")
set(CGLM_SHARED OFF)
set(CGLM_STATIC ON)
fetch_package_tag(https://github.com/recp/cglm.git v0.*.* cglm)

if (JOLT_BUILD_TYPE_RELWITHDEBINFO AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(JPH_BUILD_TYPE RelWithDebInfo)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO OFF) # Make sure jolt doesn't get LTO
endif ()
set(CROSS_PLATFORM_DETERMINISTIC ON)
message(STATUS "Fetching JoltC/Jolt...")
fetch_package(https://github.com/NBT22/joltc 509a71bff9bac39eadd9fb306e1d8090c8272968 joltc)

if (ENABLE_STEAMWORKS)
    import_steamworks_sdk()
endif ()

#endregion

add_library(engine INTERFACE)
target_sources(engine INTERFACE
        src/actor/IoProxy.c
        include/engine/actor/IoProxy.h
        src/actor/logic/LogicBinary.c
        include/engine/actor/logic/LogicBinary.h
        src/actor/logic/LogicCounter.c
        include/engine/actor/logic/LogicCounter.h
        src/actor/logic/LogicDecimal.c
        include/engine/actor/logic/LogicDecimal.h
        src/actor/SoundPlayer.c
        include/engine/actor/SoundPlayer.h
        src/actor/prop/Sprite.c
        include/engine/actor/prop/Sprite.h
        src/actor/prop/StaticModel.c
        include/engine/actor/prop/StaticModel.h
        src/actor/Trigger.c
        include/engine/actor/Trigger.h
        src/actor/env/GlobalLight.c
        include/engine/actor/env/GlobalLight.h
        src/actor/env/GlobalFog.c
        include/engine/actor/env/GlobalFog.h
        include/engine/actor/prop/PhysicsModel.h
        src/actor/prop/PhysicsModel.c
        src/actor/env/TonemapController.c
        include/engine/actor/env/TonemapController.h
        src/actor/Camera.c
        include/engine/actor/Camera.h
        include/engine/actor/prop/Button.h
        src/actor/prop/Button.c
        src/actor/TriggerMap.c
        include/engine/actor/TriggerMap.h
        src/actor/Entrance.c
        include/engine/actor/Entrance.h
        src/actor/prop/WorldText.c
        include/engine/actor/prop/WorldText.h
        src/actor/light/PointLight.c
        include/engine/actor/light/PointLight.h
        src/actor/light/SpotLight.c
        include/engine/actor/light/SpotLight.h
        src/actor/logic/LogicFunction.c
        include/engine/actor/logic/LogicFunction.h
        src/actor/logic/LogicTimer.c
        include/engine/actor/logic/LogicTimer.h
        src/actor/logic/LogicBranch.c
        include/engine/actor/logic/LogicBranch.h
        src/actor/logic/LogicRandom.c
        include/engine/actor/logic/LogicRandom.h
        src/actor/logic/LogicCast.c
        include/engine/actor/logic/LogicCast.h
        src/actor/logic/LogicAchievement.c
        include/engine/actor/logic/LogicAchievement.h
        src/actor/logic/LogicStatistic.c
        include/engine/actor/logic/LogicStatistic.h
        src/actor/logic/LogicPrint.c
        include/engine/actor/logic/LogicPrint.h
        src/actor/prop/DynamicModel.c
        include/engine/actor/prop/DynamicModel.h

        src/assets/AssetReader.c
        include/engine/assets/AssetReader.h
        src/assets/DataReader.c
        include/engine/assets/DataReader.h
        src/assets/FontLoader.c
        include/engine/assets/FontLoader.h
        src/assets/GameConfigLoader.c
        include/engine/assets/GameConfigLoader.h
        src/assets/MapLoader.c
        include/engine/assets/MapLoader.h
        src/assets/ModelLoader.c
        include/engine/assets/ModelLoader.h
        src/assets/ShaderLoader.c
        include/engine/assets/ShaderLoader.h
        src/assets/TextureLoader.c
        include/engine/assets/TextureLoader.h
        src/assets/MapMaterialLoader.c
        include/engine/assets/MapMaterialLoader.h
        src/assets/DataWriter.c
        include/engine/assets/DataWriter.h
        src/assets/KvlFile.c
        include/engine/assets/KvlFile.h
        src/assets/AddonLoader.c
        include/engine/assets/AddonLoader.h
        src/assets/KvlAsset.c
        include/engine/assets/KvlAsset.h

        src/debug/DPrint.c
        include/engine/debug/DPrint.h
        src/debug/FrameBenchmark.c
        include/engine/debug/FrameBenchmark.h
        src/debug/FrameGrapher.c
        include/engine/debug/FrameGrapher.h
        src/debug/JoltDebugRenderer.c
        include/engine/debug/JoltDebugRenderer.h
        src/debug/DPrintConsole.c
        include/engine/debug/DPrintConsole.h
        src/debug/DebugGraph.c
        include/engine/debug/DebugGraph.h
        src/debug/DebugEntryManager.c
        include/engine/debug/DebugEntryManager.h

        src/gameState/LoadingState.c
        include/engine/gameState/LoadingState.h

        src/graphics/Drawing.c
        include/engine/graphics/Drawing.h
        src/graphics/Font.c
        include/engine/graphics/Font.h
        src/graphics/RenderingHelpers.c
        include/engine/graphics/RenderingHelpers.h
        src/graphics/vulkan/Vulkan.c
        include/engine/graphics/vulkan/Vulkan.h
        src/graphics/vulkan/VulkanActors.c
        include/engine/graphics/vulkan/VulkanActors.h
        src/graphics/vulkan/VulkanDebug.c
        include/engine/graphics/vulkan/VulkanDebug.h
        src/graphics/vulkan/VulkanHelpers.c
        include/engine/graphics/vulkan/VulkanHelpers.h
        src/graphics/vulkan/VulkanInternal.c
        include/engine/graphics/vulkan/VulkanInternal.h
        include/engine/graphics/vulkan/VulkanModel.h
        src/graphics/vulkan/VulkanModel.c
        src/graphics/vulkan/VulkanPipelines.c
        src/graphics/vulkan/VulkanRayTracing.c
        include/engine/graphics/vulkan/VulkanRayTracing.h
        src/graphics/vulkan/VulkanResources.c
        include/engine/graphics/vulkan/VulkanResources.h
        src/graphics/vulkan/VulkanShaders.c
        include/engine/graphics/vulkan/VulkanShaders.h

        src/helpers/Arguments.c
        include/engine/helpers/Arguments.h
        src/helpers/BackgroundMapManager.c
        include/engine/helpers/BackgroundMapManager.h
        include/engine/helpers/Macros.h
        src/helpers/MathEx.c
        include/engine/helpers/MathEx.h
        src/helpers/PlatformHelpers.c
        include/engine/helpers/PlatformHelpers.h
        src/helpers/AllocHelpers.c
        include/engine/helpers/AllocHelpers.h
        src/helpers/LightFlickerHelper.c
        include/engine/helpers/LightFlickerHelper.h
        src/helpers/HudRenderer.c
        include/engine/helpers/HudRenderer.h

        src/physics/MapPhysics.c
        include/engine/physics/MapPhysics.h
        src/physics/Physics.c
        include/engine/physics/Physics.h
        src/physics/PhysicsThread.c
        include/engine/physics/PhysicsThread.h
        src/physics/PlayerPhysics.c
        include/engine/physics/PlayerPhysics.h

        src/structs/Actor.c
        include/engine/structs/Actor.h
        src/structs/ActorDefinition.c
        include/engine/structs/ActorDefinition.h
        include/engine/structs/Asset.h
        include/engine/structs/Camera.h
        include/engine/structs/Color.h
        include/engine/structs/Dict.h
        src/structs/GlobalState.c
        include/engine/structs/GlobalState.h
        src/structs/KVList.c
        include/engine/structs/KVList.h
        include/engine/structs/Light.h
        src/structs/List.c
        include/engine/structs/List.h
        src/structs/Map.c
        include/engine/structs/Map.h
        src/structs/Options.c
        include/engine/structs/Options.h
        src/structs/Player.c
        include/engine/structs/Player.h
        include/engine/structs/Vector2.h
        include/engine/structs/Viewmodel.h
        src/structs/ActorWall.c
        include/engine/structs/ActorWall.h
        include/engine/structs/Item.h
        src/structs/Item.c
        include/engine/structs/GameState.h
        include/engine/structs/Light.h
        src/structs/InputAction.c
        include/engine/structs/InputAction.h
        src/structs/ControlOptions.c
        include/engine/structs/ControlOptions.h
        src/structs/VideoPreset.c
        include/engine/structs/VideoPreset.h
        src/structs/Achievements.c
        include/engine/structs/Achievements.h

        src/subsystem/CommandParser.c
        include/engine/subsystem/CommandParser.h
        src/subsystem/Discord.c
        include/engine/subsystem/Discord.h
        src/subsystem/Error.c
        include/engine/subsystem/Error.h
        src/subsystem/Input.c
        include/engine/subsystem/Input.h
        src/subsystem/Logging.c
        include/engine/subsystem/Logging.h
        src/subsystem/SoundSystem.c
        include/engine/subsystem/SoundSystem.h
        src/subsystem/TextInputSystem.c
        include/engine/subsystem/TextInputSystem.h
        src/subsystem/Timing.c
        include/engine/subsystem/Timing.h
        src/subsystem/SteamworksManager.cpp
        include/engine/subsystem/SteamworksManager.h

        src/uiStack/controls/Button.c
        include/engine/uiStack/controls/Button.h
        src/uiStack/controls/CheckBox.c
        include/engine/uiStack/controls/CheckBox.h
        src/uiStack/controls/RadioButton.c
        include/engine/uiStack/controls/RadioButton.h
        src/uiStack/controls/Slider.c
        include/engine/uiStack/controls/Slider.h
        src/uiStack/controls/TextBox.c
        include/engine/uiStack/controls/TextBox.h
        src/uiStack/controls/VScrollBar.c
        include/engine/uiStack/controls/VScrollBar.h
        src/uiStack/controls/HeaderFooterControl.c
        include/engine/uiStack/controls/HeaderFooterControl.h
        src/uiStack/controls/LabelControl.c
        include/engine/uiStack/controls/LabelControl.h
        src/uiStack/controls/OptionsButton.c
        include/engine/uiStack/controls/OptionsButton.h
        src/uiStack/controls/IconButton.c
        include/engine/uiStack/controls/IconButton.h
        src/uiStack/controls/Image.c
        include/engine/uiStack/controls/Image.h
        src/uiStack/UiStack.c
        include/engine/uiStack/UiStack.h
        src/uiStack/ScrollView.c
        include/engine/uiStack/ScrollView.h
        src/uiStack/UiTheme.c
        include/engine/uiStack/UiTheme.h

        src/Engine.c
        include/engine/Engine.h
)
set_target_properties(engine PROPERTIES LINKER_LANGUAGE CXX LINK_FLAGS "-Wl,-rpath='$ORIGIN'" PREFIX "")
target_include_directories(engine INTERFACE include)
target_compile_options(engine INTERFACE ${COMPILER_WARNING_FLAGS})
if (x86_64 AND USE_DISCORD_SDK)
    target_compile_definitions(engine INTERFACE ENABLE_DISCORD_SDK)
    target_include_directories(engine INTERFACE ${DISCORD_GAME_SDK_DIR}/c/)
    target_link_libraries(engine INTERFACE discord_game_sdk)
endif ()

if (ENABLE_STEAMWORKS)
    target_link_libraries(engine INTERFACE steamworks)
    target_compile_definitions(engine INTERFACE ENABLE_STEAMWORKS STEAMWORKS_APP_ID=${STEAMWORKS_APP_ID})
    file(WRITE "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/steam_appid.txt" ${STEAMWORKS_APP_ID})
endif ()

target_compile_definitions(engine INTERFACE
        $<IF:$<CONFIG:Release>,BUILDSTYLE_RELEASE,BUILDSTYLE_DEBUG>
)

if (JOLT_BUILD_DEBUG_RENDERER)
    target_compile_definitions(engine INTERFACE JPH_DEBUG_RENDERER)
endif ()
if (JOLT_BUILD_ENABLE_ASSERTS)
    target_compile_definitions(engine INTERFACE JPH_ENABLE_ASSERTS)
endif ()
target_link_libraries(engine INTERFACE
        Threads::Threads
        SDL3::SDL3
        SDL3_mixer::SDL3_mixer-shared
        zlibstatic
        joltc
        cglm
        dict
        Luna
)

if (UNIX)
    target_link_libraries(engine INTERFACE m)
elseif (WIN32)
    target_link_libraries(engine INTERFACE dwmapi dbghelp)
endif ()

file(WRITE ${CMAKE_BINARY_DIR}/generated/include/engine/Commit.h)

add_custom_target(
        generate_commit_header ALL
        COMMAND ${CMAKE_COMMAND} -DIN_FILE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/Commit.h.in -DOUT_FILE=${CMAKE_BINARY_DIR}/generated/include/engine/Commit.h -DREPO_DIR=${CMAKE_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateCommitHashes.cmake
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        BYPRODUCTS ${CMAKE_BINARY_DIR}/generated/include/engine/Commit.h
)
add_dependencies(engine generate_commit_header)
target_include_directories(engine INTERFACE ${CMAKE_BINARY_DIR}/generated/include/)
