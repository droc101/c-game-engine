//
// Created by droc101 on 9/24/26.
//

#include <engine/actor/light/SpotLight.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/helpers/LightFlickerHelper.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/structs/Color.h>
#include <engine/structs/KVList.h>
#include <engine/structs/Light.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Logging.h>
#include <joltc/Math/Transform.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef struct SpotLightData
{
	DynamicLight dlight;
	bool isLightOn;
	LightFlicker flicker;
} SpotLightData;

static void SpotLightInit(Actor *this, const KvList params, const Transform *transform)
{
	ActorCreateEmptyBody(this, transform);

	this->extraData = calloc(1, sizeof(SpotLightData));
	CheckAlloc(this->extraData);
	SpotLightData *data = this->extraData;
	data->dlight.parent = this->bodyId;
	data->dlight.light.type = LIGHT_TYPE_SPOT;
	data->isLightOn = KvGetBool(params, "start_on", true);

	data->dlight.light.color = KvGetColor(params, "color", COLOR_WHITE);

	data->flicker.baseBrightness = KvGetFloat(params, "brightness", 1.0f);

	data->dlight.light.constantAttenuation = KvGetFloat(params, "constant_attenuation", 0.0f);
	data->dlight.light.linearAttenuation = KvGetFloat(params, "linear_attenuation", 0.0f);
	data->dlight.light.quadraticAttenuation = KvGetFloat(params, "quadratic_attenuation", 1.0f);
	data->dlight.light.attenuationMultiplier = KvGetFloat(params, "attenuation_multiplier", 32.0f);

	data->dlight.light.brightAngle = KvGetFloat(params, "bright_angle", 45.0f);
	data->dlight.light.fadingAngle = KvGetFloat(params, "fading_angle", 60.0f);
	data->dlight.light.cookie = strdup(KvGetString(params, "cookie", ""));

	const char *pattern = KvGetString(params, "pattern", "");
	if (!SetFlickerPattern(&data->flicker, &data->dlight, pattern))
	{
		LogWarning("Invalid flicker pattern \"%s\" passed to " SPOT_LIGHT_ACTOR_NAME "\n", pattern);
	}

	if (data->isLightOn)
	{
		AddDynamicLight(&data->dlight);
	}
}

static void SpotLightPatternHandler(Actor *this, const Actor * /*sender*/, const Param *param)
{
	if (param->type == PARAM_TYPE_STRING)
	{
		SpotLightData *data = this->extraData;
		(void)SetFlickerPattern(&data->flicker, &data->dlight, param->stringValue);
	}
}

static void SpotLightUpdate(Actor *this, double /*delta*/)
{
	SpotLightData *data = this->extraData;
	TickFlicker(&data->flicker, &data->dlight);
}

static void SpotLightDestroy(Actor *this)
{
	SpotLightData *data = this->extraData;
	free(data->flicker.pattern);
	if (data->isLightOn)
	{
		// TODO: This only queues the light for removal, and when FreeActor calls this function it will allow the Vulkan code to still reference this pointer after it has been freed
		RemoveDynamicLight(&data->dlight);
		data->isLightOn = false;
	}
	void *cookieCopy = data->dlight.light.cookie;
	data->dlight.light.cookie = NULL;
	free(cookieCopy);
}

static void SpotLightTurnOnHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	SpotLightData *data = this->extraData;
	if (!data->isLightOn)
	{
		data->isLightOn = true;
		AddDynamicLight(&data->dlight);
	}
}

static void SpotLightTurnOffHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	SpotLightData *data = this->extraData;
	if (data->isLightOn)
	{
		data->isLightOn = false;
		RemoveDynamicLight(&data->dlight);
	}
}

ActorDefinition spotLightActorDefinition = {
	.Init = SpotLightInit,
	.Update = SpotLightUpdate,
	.Destroy = SpotLightDestroy,
};

void RegisterSpotLight()
{
	RegisterDefaultActorInputs(&spotLightActorDefinition);
	RegisterWorldActorInputs(&spotLightActorDefinition);
	RegisterActorInput(&spotLightActorDefinition, SPOT_LIGHT_INPUT_TURN_ON, SpotLightTurnOnHandler);
	RegisterActorInput(&spotLightActorDefinition, SPOT_LIGHT_INPUT_TURN_OFF, SpotLightTurnOffHandler);
	RegisterActorInput(&spotLightActorDefinition, SPOT_LIGHT_INPUT_PATTERN, SpotLightPatternHandler);
	RegisterActor(SPOT_LIGHT_ACTOR_NAME, &spotLightActorDefinition);
}
