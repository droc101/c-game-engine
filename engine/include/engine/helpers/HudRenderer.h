//
// Created by droc101 on 12/29/26.
//


/**
 * @file HudRenderer.h
 */

#ifndef GAME_HUDRENDERER_H
#define GAME_HUDRENDERER_H

#include <engine/structs/GlobalState.h>

/// Game-side HUD element registration function signature
typedef void (*RegisterHudElementsFunction)(void);

/// HUD element render function signature
typedef void (*HudElementRenderFunction)(const GlobalState *state);

/**
 * Initialize the HUD renderer
 * @param RegisterHudElements Function pointer for game-side code to register HUD elements
 * @private
 */
void InitHudRenderer(RegisterHudElementsFunction RegisterHudElements);

/**
 * Destroy the HUD renderer
 * @private
 */
void DestroyHudRenderer();

/**
 * Render the HUD
 */
void RenderHud();

/**
 * Register a HUD element
 * @param renderElement The element's render function
 */
void RegisterHudElement(HudElementRenderFunction renderElement);

#endif //GAME_HUDRENDERER_H
