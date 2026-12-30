//
// Created by droc101 on 11/7/2024.
//

#include "actor/prop/Door.h"
#include <engine/assets/AssetReader.h>
#include <engine/physics/Physics.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/structs/ActorWall.h>
#include <engine/structs/Color.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/KVList.h>
#include <engine/structs/List.h>
#include <engine/structs/Map.h>
#include <engine/structs/Vector2.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Logging.h>
#include <float.h>
#include <joltc/enums.h>
#include <joltc/Math/Quat.h>
#include <joltc/Math/Transform.h>
#include <joltc/Math/Vector3.h>
#include <joltc/Physics/Body/BodyCreationSettings.h>
#include <joltc/Physics/Body/BodyInterface.h>
#include <joltc/Physics/Body/MassProperties.h>
#include <joltc/Physics/Collision/Shape/Shape.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef enum
{
	DOOR_CLOSED,
	DOOR_OPENING,
	DOOR_OPEN,
	DOOR_CLOSING,
} DoorState;

typedef struct DoorData
{
	DoorState state;
	bool stayOpen;
	double animationTime;
	Vector3 closedPosition;
	Vector3 openPosition;
	float width;
	float stayOpenTime;
	char *pairedDoorName;
} DoorData;

static inline void DoorSetOpenVector(const Actor *this)
{
	JPH_Quat rotation = {};
	JPH_BodyInterface_GetRotation(this->bodyInterface, this->bodyId, &rotation);
	Vector3 movementVector = {};
	JPH_Quat_RotateAxisZ(&rotation, &movementVector);
	Vector3_MultiplyScalar(&movementVector, 16, &movementVector);
	JPH_BodyInterface_SetLinearVelocity(this->bodyInterface, this->bodyId, &movementVector);
}

static inline void DoorSetCloseVector(const Actor *this)
{
	JPH_Quat rotation = {};
	JPH_BodyInterface_GetRotation(this->bodyInterface, this->bodyId, &rotation);
	Vector3 forwardVector = {};
	JPH_Quat_RotateAxisZ(&rotation, &forwardVector);
	Vector3 movementVector = {};
	Vector3_MultiplyScalar(&forwardVector, -16, &movementVector);
	JPH_BodyInterface_SetLinearVelocity(this->bodyInterface, this->bodyId, &movementVector);
}

static inline void DoorSetState(Actor *this, const DoorState state, const double animationTime)
{
	DoorData *data = this->extraData;

	if (data->state == state)
	{
		return;
	}

	data->state = state;
	data->animationTime = animationTime;

	if ((state == DOOR_CLOSING || state == DOOR_OPENING) && data->pairedDoorName)
	{
		List pairedDoors;
		GetActorsByName(data->pairedDoorName, GetState()->map, &pairedDoors);
		for (size_t i = 0; i < pairedDoors.length; i++)
		{
			Actor *door = ListGetPointer(pairedDoors, i);
			if (door != this && door->definition == &doorActorDefinition)
			{
				DoorSetState(door, state, animationTime);
			}
		}
		ListFree(pairedDoors);
	}

	switch (state)
	{
		case DOOR_CLOSED:
			JPH_BodyInterface_SetLinearVelocity(this->bodyInterface, this->bodyId, &Vector3_Zero);
			JPH_BodyInterface_SetPosition(this->bodyInterface,
										  this->bodyId,
										  &data->closedPosition,
										  JPH_Activation_DontActivate);
			ActorFireOutput(this, DOOR_OUTPUT_FULLY_CLOSED, PARAM_NONE);
			break;
		case DOOR_OPENING:
			DoorSetOpenVector(this);
			ActorFireOutput(this, DOOR_OUTPUT_OPENING, PARAM_NONE);
			break;
		case DOOR_OPEN:
			JPH_BodyInterface_SetLinearVelocity(this->bodyInterface, this->bodyId, &Vector3_Zero);
			JPH_BodyInterface_SetPosition(this->bodyInterface,
										  this->bodyId,
										  &data->openPosition,
										  JPH_Activation_DontActivate);
			ActorFireOutput(this, DOOR_OUTPUT_FULLY_OPENED, PARAM_NONE);
			break;
		case DOOR_CLOSING:
			DoorSetCloseVector(this);
			ActorFireOutput(this, DOOR_OUTPUT_CLOSING, PARAM_NONE);
			break;
	}
}

static inline void CreateDoorCollider(Actor *this, const Transform *transform)
{
	JPH_Shape *shape = ActorWallCreateCollider(this->wall);
	(void)ActorAddShape(this, shape);
	JPH_BodyCreationSettings *bodyCreationSettings = JPH_BodyCreationSettings_Create2_GAME(this->shape,
																						   transform,
																						   JPH_MotionType_Kinematic,
																						   OBJECT_LAYER_STATIC,
																						   this);
	const JPH_MassProperties massProperties = {
		.mass = 16.0f,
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

static inline void CreateDoorBodies(Actor *this, const Transform *transform)
{
	DoorData *data = this->extraData;
	Vector3 forwardVector = {};
	JPH_Quat_RotateAxisZ(&transform->rotation, &forwardVector);
	Vector3 offsetVector = {};
	Vector3_MultiplyScalar(&forwardVector, data->width / 2.0f, &offsetVector);
	Vector3_Subtract(&transform->position, &offsetVector, &data->closedPosition);
	Vector3_Add(&transform->position, &offsetVector, &data->openPosition);

	Transform calculatedTransform = *transform;
	calculatedTransform.position = data->closedPosition;

	CreateDoorCollider(this, &calculatedTransform);
}

static void DoorUpdate(Actor *this, const double delta)
{
	DoorData *data = this->extraData;
	switch (data->state)
	{
		case DOOR_OPENING:
			if ((data->animationTime + FLT_EPSILON) >= data->width / 16.0f)
			{
				DoorSetState(this, DOOR_OPEN, 0);
			}
			break;
		case DOOR_OPEN:
			if (data->animationTime >= data->stayOpenTime && !data->stayOpen)
			{
				DoorSetState(this, DOOR_CLOSING, 0);
			}
			break;
		case DOOR_CLOSING:
			if ((data->animationTime + FLT_EPSILON) >= data->width / 16.0f)
			{
				DoorSetState(this, DOOR_CLOSED, 0);
			}
			break;
		default:
			break;
	}
	data->animationTime += delta / PHYSICS_TARGET_TPS;
}

static void DoorDestroy(Actor *this)
{
	const DoorData *data = this->extraData;
	free(data->pairedDoorName);
}

static void DoorOpenHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	const DoorData *data = this->extraData;
	switch (data->state)
	{
		case DOOR_CLOSED:
			DoorSetState(this, DOOR_OPENING, 0);
			return;
		case DOOR_CLOSING:
			DoorSetState(this, DOOR_OPENING, data->width / 16.0f - data->animationTime);
		default:
	}
}

static void DoorCloseHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	const DoorData *data = this->extraData;
	switch (data->state)
	{
		case DOOR_OPEN:
			DoorSetState(this, DOOR_CLOSING, 0);
			return;
		case DOOR_OPENING:
			DoorSetState(this, DOOR_CLOSING, data->width / 16.0f - data->animationTime);
		default:
	}
}

static void DoorInteract(Actor *this)
{
	const DoorData *data = this->extraData;
	switch (data->state)
	{
		case DOOR_CLOSED:
			DoorSetState(this, DOOR_OPENING, 0);
			break;
		case DOOR_CLOSING:
			DoorSetState(this, DOOR_OPENING, data->width / 16.0f - data->animationTime);
			break;
		case DOOR_OPENING:
			DoorSetState(this, DOOR_CLOSING, data->width / 16.0f - data->animationTime);
			break;
		case DOOR_OPEN:
			DoorSetState(this, DOOR_CLOSING, 0);
			break;
		default:
			LogWarning("Invalid door state: %d\n", data->state);
			break;
	}
}

static void DoorInit(Actor *this, const KvList params, const Transform *transform)
{
	this->flags = ACTOR_FLAG_CAN_PUSH_PLAYER | ACTOR_FLAG_CAN_BLOCK_LASERS;

	const Vector2 size = KvGetVec2(params, "size", v2s(16.0f));

	this->extraData = calloc(1, sizeof(DoorData));
	CheckAlloc(this->extraData);
	DoorData *data = this->extraData;
	data->stayOpen = KvGetBool(params, "stay_open", false);
	data->width = size.x;
	data->stayOpenTime = KvGetFloat(params, "delay_until_close", 1.0f);
	const char *paired = KvGetString(params, "paired_doors", NULL);
	if (paired && strlen(paired) > 0)
	{
		data->pairedDoorName = strdup(paired);
	} else
	{
		data->pairedDoorName = NULL;
	}

	this->wall = malloc(sizeof(ActorWall));
	CheckAlloc(this->wall);
	const float width = data->width;
	this->wall->orientation = ACTOR_WALL_ORIENTATION_Z_AXIS;
	this->wall->centerOffset = v2s(0);
	this->wall->length = width;
	this->wall->height = size.y;
	this->wall->texture = strdup(KvGetString(params, "texture", TEXTURE("actor/door")));
	this->wall->uvScale = KvGetVec2(params, "uv_scale", v2s(1.0f));
	this->wall->uvOffset = KvGetVec2(params, "uv_offset", v2s(0.0f));
	this->wall->unshaded = KvGetBool(params, "unshaded", false);
	this->wall->castsShadows = true;
	this->wall->dirty = true;
	this->modColor = KvGetColor(params, "color", COLOR_WHITE);

	CreateDoorBodies(this, transform);
	if (!KvGetBool(params, "prevent_player_open", false))
	{
		this->flags |= ACTOR_FLAG_INTERACTABLE;
	}
}

ActorDefinition doorActorDefinition = {
	.Update = DoorUpdate,
	.Interact = DoorInteract,
	.Init = DoorInit,
	.Destroy = DoorDestroy,
};

void RegisterDoor()
{
	RegisterDefaultActorInputs(&doorActorDefinition);
	RegisterWorldActorInputs(&doorActorDefinition);
	RegisterActorInput(&doorActorDefinition, DOOR_INPUT_OPEN, DoorOpenHandler);
	RegisterActorInput(&doorActorDefinition, DOOR_INPUT_CLOSE, DoorCloseHandler);
	RegisterActor(DOOR_ACTOR_NAME, &doorActorDefinition);
}
