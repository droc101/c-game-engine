//
// Created by NBT22 on 12/2/26.
//

#ifndef GAME_VULKANSHADERS_H
#define GAME_VULKANSHADERS_H

#include <luna/lunaTypes.h>
#include <stdbool.h>

/// @warning This function is not thread-safe
bool CompileShaders(void);

/// @warning This function is not thread-safe
LunaShader GetShader(const char *shaderName);

#endif //GAME_VULKANSHADERS_H
