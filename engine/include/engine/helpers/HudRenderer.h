//
// Created by droc101 on 12/29/26.
//


/**
 * @file HudRenderer.h
 */

#ifndef GAME_HUDRENDERER_H
#define GAME_HUDRENDERER_H

#include <engine/structs/GlobalState.h>

typedef void (*RegisterHudElementsFunction)(void);

typedef void (*HudElementRenderFunction)(const GlobalState *state);

void InitHudRenderer(RegisterHudElementsFunction RegisterHudElements);

void DestroyHudRenderer();

void RenderHud();

void RegisterHudElement(HudElementRenderFunction renderElement);

#endif //GAME_HUDRENDERER_H
