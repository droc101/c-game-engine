//
// Created by droc101 on 9/24/26.
//

#include <engine/actor/light/PointLight.h>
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

typedef struct PointLightData
{
	DynamicLight dlight;
	bool isLightOn;
	LightFlicker flicker;
} PointLightData;


static void PointLightInit(Actor *this, const KvList params, const Transform *transform)
{
	ActorCreateEmptyBody(this, transform);

	this->extraData = calloc(1, sizeof(PointLightData));
	CheckAlloc(this->extraData);
	PointLightData *data = this->extraData;
	data->dlight.parent = this->bodyId;
	data->dlight.light.type = LIGHT_TYPE_POINT;
	data->isLightOn = KvGetBool(params, "start_on", true);

	data->dlight.light.color = KvGetColor(params, "color", COLOR_WHITE);

	data->flicker.baseBrightness = KvGetFloat(params, "brightness", 1.0f);

	data->dlight.light.constantAttenuation = KvGetFloat(params, "constant_attenuation", 0.0f);
	data->dlight.light.linearAttenuation = KvGetFloat(params, "linear_attenuation", 0.0f);
	data->dlight.light.quadraticAttenuation = KvGetFloat(params, "quadratic_attenuation", 1.0f);
	data->dlight.light.attenuationMultiplier = KvGetFloat(params, "attenuation_multiplier", 32.0f);

	const char *pattern = KvGetString(params, "pattern", "");
	if (!SetFlickerPattern(&data->flicker, &data->dlight, pattern))
	{
		LogWarning("Invalid flicker pattern \"%s\" passed to " POINT_LIGHT_ACTOR_NAME "\n", pattern);
	}

	if (data->isLightOn)
	{
		AddDynamicLight(&data->dlight);
	}
}

static void PointLightPatternHandler(Actor *this, const Actor * /*sender*/, const Param *param)
{
	if (param->type == PARAM_TYPE_STRING)
	{
		PointLightData *data = this->extraData;
		(void)SetFlickerPattern(&data->flicker, &data->dlight, param->stringValue);
	}
}

static void PointLightUpdate(Actor *this, double /*delta*/)
{
	PointLightData *data = this->extraData;
	TickFlicker(&data->flicker, &data->dlight);
}

static void PointLightDestroy(Actor *this)
{
	PointLightData *data = this->extraData;
	free(data->flicker.pattern);
	if (data->isLightOn)
	{
		// TODO: This only queues the light for removal, and when FreeActor calls this function it will allow the Vulkan code to still reference this pointer after it has been freed
		RemoveDynamicLight(&data->dlight);
		data->isLightOn = false;
	}
}

static void PointLightTurnOnHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	PointLightData *data = this->extraData;
	if (!data->isLightOn)
	{
		data->isLightOn = true;
		AddDynamicLight(&data->dlight);
	}
}

static void PointLightTurnOffHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	PointLightData *data = this->extraData;
	if (data->isLightOn)
	{
		data->isLightOn = false;
		RemoveDynamicLight(&data->dlight);
	}
}

ActorDefinition pointLightActorDefinition = {
	.Init = PointLightInit,
	.Update = PointLightUpdate,
	.Destroy = PointLightDestroy,
};

void RegisterPointLight()
{
	RegisterDefaultActorInputs(&pointLightActorDefinition);
	RegisterWorldActorInputs(&pointLightActorDefinition);
	RegisterActorInput(&pointLightActorDefinition, POINT_LIGHT_INPUT_TURN_ON, PointLightTurnOnHandler);
	RegisterActorInput(&pointLightActorDefinition, POINT_LIGHT_INPUT_TURN_OFF, PointLightTurnOffHandler);
	RegisterActorInput(&pointLightActorDefinition, POINT_LIGHT_INPUT_PATTERN, PointLightPatternHandler);
	RegisterActor(POINT_LIGHT_ACTOR_NAME, &pointLightActorDefinition);
}
