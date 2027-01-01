//
// Created by droc101 on 12/18/26.
//


/**
 * @file LightFlickerHelper.h
 */

#ifndef GAME_LIGHTFLICKERHELPER_H
#define GAME_LIGHTFLICKERHELPER_H

#include <engine/structs/Light.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct LightFlicker LightFlicker;

/// Flickering light state
struct LightFlicker
{
	/**
	 * Light flicker pattern
	 * Lowercase a-z, where 'a' is 0% brightness and 'z' is 200% brightness.
	 * Runs at 10 TPS.
	 */
	char *pattern;
	/// The tick this flicker is on
	size_t patternTick;
	/// The base brightness to modify
	float baseBrightness;
};

/**
 * Apply a LightFlicker to a light without ticking it
 * @param flicker The flicker to apply
 * @param dlight The light to modify
 */
void ApplyFlicker(LightFlicker *flicker, DynamicLight *dlight);

/**
 * Tick and apply a LightFlicker to a light
 * @param flicker The flicker to use
 * @param dlight The light to modify
 */
void TickFlicker(LightFlicker *flicker, DynamicLight *dlight);

/**
 * Set a light flicker pattern and apply it
 * @param flicker The flicker to modify
 * @param dlight The light to apply to
 * @param pattern The new pattern
 * @return Success/fail
 */
bool SetFlickerPattern(LightFlicker *flicker, DynamicLight *dlight, const char *pattern);

#endif //GAME_LIGHTFLICKERHELPER_H
