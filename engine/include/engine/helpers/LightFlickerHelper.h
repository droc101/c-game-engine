//
// Created by droc101 on 12/18/26.
//


/**
 * @file LightFlickerHelper.h
 */

#ifndef GAME_LIGHTFLICKERHELPER_H
#define GAME_LIGHTFLICKERHELPER_H

#include <engine/structs/Light.h>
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

#endif //GAME_LIGHTFLICKERHELPER_H
