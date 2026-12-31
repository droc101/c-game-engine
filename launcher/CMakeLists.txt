cmake_minimum_required(VERSION 3.18)
project(launcher C)

add_executable(launcher WIN32
        src/main.c
        src/LibraryLoader.c
        include/LibraryLoader.h
        src/DialogSystem.c
        include/DialogSystem.h
        include/AnsiCodes.h
        src/Filesystem.c
        include/Filesystem.h
        src/Lock.c
        include/Lock.h
)
set_target_properties(launcher PROPERTIES OUTPUT_NAME "game")
if (x86_64)
    target_compile_options(launcher PRIVATE "-march=x86-64")
    target_sources(launcher PRIVATE src/x86.c include/x86.h)
else ()
    target_compile_options(launcher PRIVATE "-march=native")
endif ()

if (MSVC_ABI)
    target_sources(launcher PRIVATE res/app.manifest)
    target_link_options(launcher PRIVATE LINKER:/ENTRY:mainCRTStartup)

    execute_process(
            COMMAND ${CMAKE_C_COMPILER} --rtlib=compiler-rt -print-libgcc-file-name
            OUTPUT_VARIABLE CLANG_BUILTINS
            OUTPUT_STRIP_TRAILING_WHITESPACE
            COMMAND_ERROR_IS_FATAL ANY
    )
    file(TO_CMAKE_PATH "${CLANG_BUILTINS}" CLANG_BUILTINS)
    target_link_libraries(launcher PRIVATE "${CLANG_BUILTINS}")
endif ()

if (WIN32)
    target_sources(launcher PRIVATE res/game.rc)
    target_link_libraries(launcher PRIVATE comctl32 pathcch)
endif ()

add_custom_target(
        copy_assets
        COMMAND ${CMAKE_COMMAND} -E remove_directory ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets
)

add_custom_target(copy_libraries ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
        COMMENT "Copying shared libraries to build output directory"
)
if (WIN32)
    if (NOT MSVC_ABI)
        execute_process(
                COMMAND cygpath -w /ucrt64
                OUTPUT_VARIABLE MSYS_PATH
                OUTPUT_STRIP_TRAILING_WHITESPACE
        )

        foreach (DLL IN ITEMS libwinpthread-1.dll)
            add_custom_command(TARGET copy_libraries POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${MSYS_PATH}\\bin\\${DLL}"
                    "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}\\${DLL}"
            )
        endforeach ()
    endif ()

    if (x86_64)
        if (USE_DISCORD_SDK)
            add_custom_command(TARGET copy_libraries POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_BINARY_DIR}/discord_game_sdk.dll"
                    "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/discord_game_sdk.dll"
            )
        endif ()
        if (ENABLE_STEAMWORKS)
            add_custom_command(TARGET copy_libraries POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_BINARY_DIR}/steam_api64.dll"
                    "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/steam_api64.dll"
            )
        endif ()
    endif ()
elseif (x86_64) # linux x86
    if (USE_DISCORD_SDK)
        add_custom_command(TARGET copy_libraries POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_BINARY_DIR}/discord_game_sdk.so"
                "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/discord_game_sdk.so"
        )
    endif ()
    if (ENABLE_STEAMWORKS)
        add_custom_command(TARGET copy_libraries POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_BINARY_DIR}/libsteam_api.so"
                "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/libsteam_api.so"
        )
    endif ()
endif ()
add_dependencies(launcher copy_assets copy_libraries game)
