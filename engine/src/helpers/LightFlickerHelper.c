//
// Created by droc101 on 12/18/26.
//

#include <engine/helpers/LightFlickerHelper.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/Light.h>
#include <stddef.h>
#include <string.h>

void ApplyFlicker(LightFlicker *flicker, DynamicLight *dlight)
{
	if (flicker->pattern == NULL || strlen(flicker->pattern) == 0)
	{
		dlight->light.brightness = flicker->baseBrightness;
		return;
	}

	flicker->patternTick %= strlen(flicker->pattern);
	const char curr = flicker->pattern[flicker->patternTick];
	const float bri = (float)(curr - 'a') / ('m' - 'a'); // TODO should clamp this to account for out of range chars
	dlight->light.brightness = bri * flicker->baseBrightness;
}

void TickFlicker(LightFlicker *flicker, DynamicLight *dlight)
{
	if (GetState()->map->physicsTick % 6 == 0)
	{
		flicker->patternTick++;
	}
	ApplyFlicker(flicker, dlight);
}
