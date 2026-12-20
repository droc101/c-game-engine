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

struct LightFlicker
{
	char *pattern;
	size_t patternTick;
	float baseBrightness;
};

void ApplyFlicker(LightFlicker *flicker, DynamicLight *dlight);

void TickFlicker(LightFlicker *flicker, DynamicLight *dlight);

bool SetFlickerPattern(LightFlicker *flicker, DynamicLight *dlight, const char *pattern);

#endif //GAME_LIGHTFLICKERHELPER_H
