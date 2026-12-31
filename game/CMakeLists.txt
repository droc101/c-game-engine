cmake_minimum_required(VERSION 3.24)
project(game_module C CXX)

add_library(game MODULE EXCLUDE_FROM_ALL
        src/actor/prop/Coin.c
        include/actor/prop/Coin.h
        src/actor/prop/Door.c
        include/actor/prop/Door.h
        src/actor/prop/Goal.c
        include/actor/prop/Goal.h
        src/actor/prop/Laser.c
        include/actor/prop/Laser.h
        src/actor/prop/LaserEmitter.c
        include/actor/prop/LaserEmitter.h
        src/actor/prop/Physbox.c
        include/actor/prop/Physbox.h
        src/actor/npc/TestActor.c
        include/actor/npc/TestActor.h
        src/actor/npc/NpcJohn.c
        include/actor/npc/NpcJohn.h

        src/gameState/LevelSelectState.c
        include/gameState/LevelSelectState.h
        src/gameState/LogoSplashState.c
        include/gameState/LogoSplashState.h
        src/gameState/MainState.c
        include/gameState/MainState.h
        src/gameState/MenuState.c
        include/gameState/MenuState.h
        src/gameState/OptionsState.c
        include/gameState/OptionsState.h
        src/gameState/options/InputOptionsState.c
        include/gameState/options/InputOptionsState.h
        src/gameState/options/SoundOptionsState.c
        include/gameState/options/SoundOptionsState.h
        src/gameState/options/VideoOptionsState.c
        include/gameState/options/VideoOptionsState.h
        src/gameState/PauseState.c
        include/gameState/PauseState.h
        src/gameState/options/DebugOptionsState.c
        include/gameState/options/DebugOptionsState.h
        src/gameState/options/ControlsOptionsState.c
        include/gameState/options/ControlsOptionsState.h
        src/gameState/options/RestartPromptState.c
        include/gameState/options/RestartPromptState.h
        src/gameState/AddonsState.c
        include/gameState/AddonsState.h
        src/gameState/AchievementsState.c
        include/gameState/AchievementsState.h

        src/helpers/GameActorRegistration.c
        include/helpers/GameActorRegistration.h
        src/helpers/GameControls.c
        include/helpers/GameControls.h
        src/helpers/OptionsMenu.c
        include/helpers/OptionsMenu.h
        src/helpers/GameAchievements.c
        include/helpers/GameAchievements.h
        src/helpers/GameHudElements.c
        include/helpers/GameHudElements.h

        src/GameMain.c

        include/item/EraserItem.h
        src/item/EraserItem.c
        include/item/LaserStopperItem.h
        src/item/LaserStopperItem.c
        include/actor/item/ItemEraser.h
        src/actor/item/ItemEraser.c
        include/gameState/options/DeveloperVideoOptionsState.h
        src/gameState/options/DeveloperVideoOptionsState.c
        src/item/AxisHelperItem.c
        include/item/AxisHelperItem.h
        src/actor/item/ItemAxisHelper.c
        include/actor/item/ItemAxisHelper.h
)

if (x86_64)
    if (X86_64_VERSION STREQUAL "1")
        target_compile_options(game PRIVATE -march=x86-64)
        disable_options(USE_SSE4_1 USE_SSE4_2 USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
    elseif (X86_64_VERSION STREQUAL "2")
        target_compile_options(game PRIVATE -march=x86-64-v2)
        disable_options(USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
        enable_options(USE_SSE4_1 USE_SSE4_2)
    elseif (X86_64_VERSION STREQUAL "3")
        target_compile_options(game PRIVATE -march=x86-64-v3)
        disable_options(USE_AVX512)
        enable_options(USE_SSE4_1 USE_SSE4_2 USE_AVX USE_AVX2 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
    elseif (X86_64_VERSION STREQUAL "4")
        target_compile_options(game PRIVATE -march=x86-64-v4)
        enable_options(USE_SSE4_1 USE_SSE4_2 USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
    else ()
        message(FATAL_ERROR "Invalid x86_64 ABI version ${X86_64_VERSION}")
    endif ()
    set_target_properties(game PROPERTIES OUTPUT_NAME "game.x86v${X86_64_VERSION}")
    target_compile_definitions(game PUBLIC CPU_TYPE="x86v${X86_64_VERSION}")
else ()
    set_target_properties(game PROPERTIES OUTPUT_NAME "game.arm64")
    target_compile_definitions(game PUBLIC CPU_TYPE="arm64")
endif ()

add_subdirectory(${ENGINE_SOURCE_DIR}/engine engine)

target_link_libraries(game PRIVATE engine)
target_include_directories(game PRIVATE include)
set_target_properties(game PROPERTIES LINKER_LANGUAGE CXX PREFIX "")
if (NOT WIN32)
    set_target_properties(game PROPERTIES LINK_FLAGS "-Wl,-rpath='$ORIGIN'")
endif ()

if (x86_64)
    if (WIN32)
        if (USE_DISCORD_SDK)
            add_custom_command(TARGET game PRE_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_BINARY_DIR}/discord_game_sdk.dll"
                    "${CMAKE_CURRENT_BINARY_DIR}/discord_game_sdk.dll"
            )
        endif ()
        if (ENABLE_STEAMWORKS)
            add_custom_command(TARGET game PRE_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_BINARY_DIR}/steam_api64.dll"
                    "${CMAKE_CURRENT_BINARY_DIR}/steam_api64.dll"
            )
        endif ()
    else ()
        if (USE_DISCORD_SDK)
            add_custom_command(TARGET game PRE_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_BINARY_DIR}/discord_game_sdk.so"
                    "${CMAKE_CURRENT_BINARY_DIR}/discord_game_sdk.so"
            )
        endif ()
        if (ENABLE_STEAMWORKS)
            add_custom_command(TARGET game PRE_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_BINARY_DIR}/libsteam_api.so"
                    "${CMAKE_CURRENT_BINARY_DIR}/libsteam_api.so"
            )
        endif ()
    endif ()
endif ()
