//
// Created by droc101 on 5/29/25.
//

#include <engine/actor/prop/Sprite.h>
#include <engine/physics/Physics.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/structs/ActorWall.h>
#include <engine/structs/Color.h>
#include <engine/structs/KVList.h>
#include <engine/structs/Vector2.h>
#include <engine/subsystem/Error.h>
#include <joltc/enums.h>
#include <joltc/Math/Transform.h>
#include <joltc/Physics/Body/BodyCreationSettings.h>
#include <joltc/Physics/Body/BodyInterface.h>
#include <joltc/Physics/Body/MassProperties.h>
#include <joltc/Physics/Collision/Shape/Shape.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static inline void CreateSpriteCollider(Actor *this, const Transform *transform)
{
	JPH_Shape *shape = ActorWallCreateCollider(this->wall);
	(void)ActorAddShape(this, shape);
	JPH_BodyCreationSettings *bodyCreationSettings = JPH_BodyCreationSettings_Create2_GAME(this->shape,
																						   transform,
																						   JPH_MotionType_Kinematic,
																						   OBJECT_LAYER_DYNAMIC,
																						   this);
	const JPH_MassProperties massProperties = {
		.mass = 1.0f,
	};
	JPH_BodyCreationSettings_SetMassPropertiesOverride(bodyCreationSettings, &massProperties);
	JPH_BodyCreationSettings_SetOverrideMassProperties(bodyCreationSettings,
													   JPH_OverrideMassProperties_CalculateInertia);
	this->bodyId = JPH_BodyInterface_CreateAndAddBody(this->bodyInterface,
													  bodyCreationSettings,
													  JPH_Activation_Activate);
	JPH_Shape_Destroy(shape);
	JPH_BodyCreationSettings_Destroy(bodyCreationSettings);
}

static void SpriteInit(Actor *this, const KvList params, const Transform *transform)
{
	const Vector2 size = KvGetVec2(params, "size", v2s(16.0f));
	this->wall = malloc(sizeof(ActorWall));
	CheckAlloc(this->wall);
	this->wall->centerOffset = v2s(0);
	this->wall->orientation = ACTOR_WALL_ORIENTATION_X_AXIS;
	this->wall->length = size.x;
	this->wall->height = size.y;
	this->wall->texture = strdup(KvGetString(params, "texture", "level/uvtest"));
	this->wall->uvScale = KvGetVec2(params, "uv_scale", v2s(1.0f));
	this->wall->uvOffset = KvGetVec2(params, "uv_offset", v2s(0.0f));
	this->wall->unshaded = KvGetBool(params, "unshaded", false);
	this->wall->castsShadows = true;
	this->wall->dirty = true;
	this->modColor = KvGetColor(params, "color", COLOR_WHITE);
	this->visible = KvGetBool(params, "visible", true);
	if (KvGetBool(params, "solid", false))
	{
		CreateSpriteCollider(this, transform);
	} else
	{
		ActorCreateEmptyBody(this, transform);
	}
}

static void SpriteSetColorHandler(Actor *this, const Actor * /*sender*/, const Param *param)
{
	if (param->type == PARAM_TYPE_COLOR)
	{
		this->modColor = param->colorValue;
	}
}

static void SpriteHideHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	this->visible = false;
}

static void SpriteShowHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	this->visible = true;
}

ActorDefinition spriteActorDefinition = {
	.Init = SpriteInit,
};

void RegisterSprite()
{
	RegisterDefaultActorInputs(&spriteActorDefinition);
	RegisterWorldActorInputs(&spriteActorDefinition);
	RegisterActorInput(&spriteActorDefinition, SPRITE_INPUT_SET_COLOR, SpriteSetColorHandler);
	RegisterActorInput(&spriteActorDefinition, SPRITE_INPUT_HIDE, SpriteHideHandler);
	RegisterActorInput(&spriteActorDefinition, SPRITE_INPUT_SHOW, SpriteShowHandler);
	RegisterActor(SPRITE_ACTOR_NAME, &spriteActorDefinition);
}
