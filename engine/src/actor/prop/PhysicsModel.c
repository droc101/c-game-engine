//
// Created by droc101 on 3/2/26.
//

#include <engine/actor/prop/PhysicsModel.h>
#include <engine/assets/ModelLoader.h>
#include <engine/physics/Physics.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/structs/Color.h>
#include <engine/structs/KVList.h>
#include <engine/subsystem/Logging.h>
#include <joltc/enums.h>
#include <joltc/Math/Transform.h>
#include <joltc/Physics/Body/BodyCreationSettings.h>
#include <joltc/Physics/Body/BodyInterface.h>
#include <joltc/Physics/Body/MassProperties.h>
#include <joltc/Physics/Collision/Shape/Shape.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static inline void CreatePhysicsModelCollider(Actor *this,
											  const Transform *transform,
											  const bool useAABB,
											  const float massOverride)
{
	(void)ActorAddShape(this, useAABB ? this->model->boundingBoxShape : this->model->collisionModelShape);
	JPH_BodyCreationSettings *bodyCreationSettings = JPH_BodyCreationSettings_Create2_GAME(this->shape,
																						   transform,
																						   JPH_MotionType_Dynamic,
																						   OBJECT_LAYER_DYNAMIC,
																						   this);

	if (massOverride > 0)
	{
		const JPH_MassProperties massProperties = {
			.mass = massOverride,
		};
		JPH_BodyCreationSettings_SetMassPropertiesOverride(bodyCreationSettings, &massProperties);
		JPH_BodyCreationSettings_SetOverrideMassProperties(bodyCreationSettings,
														   JPH_OverrideMassProperties_CalculateInertia);
	}

	this->bodyId = JPH_BodyInterface_CreateAndAddBody(this->bodyInterface,
													  bodyCreationSettings,
													  JPH_Activation_Activate);
	JPH_BodyCreationSettings_Destroy(bodyCreationSettings);
}

static void PhysicsModelInit(Actor *this, const KvList params, const Transform *transform)
{
	this->hasModel = true;
	this->model = LoadModel(KvGetString(params, "model", "leafy"));
	this->currentSkinIndex = KvGetInt(params, "skin", 0);
	this->modColor = KvGetColor(params, "color", COLOR_WHITE);
	this->visible = KvGetBool(params, "visible", true);
	const float massOverride = KvGetFloat(params, "mass_override", 0.0f);
	if (this->model->collisionModelType != COLLISION_MODEL_TYPE_DYNAMIC)
	{
		LogWarning("Tried to create a " PHYSICS_MODEL_ACTOR_NAME
				   " with full collision, but the model file (\"%s\") does not have any!\n",
				   KvGetString(params, "model", "model/quad.gmdl"));
		CreatePhysicsModelCollider(this, transform, true, massOverride);
	} else
	{
		CreatePhysicsModelCollider(this, transform, false, massOverride);
	}

	if (KvGetBool(params, "allow_pickup", true))
	{
		this->flags |= ACTOR_FLAG_CAN_BE_HELD;
	}
}

static void PhysicsModelSetColorHandler(Actor *this, const Actor * /*sender*/, const Param *param)
{
	if (param->type == PARAM_TYPE_COLOR)
	{
		this->modColor = param->colorValue;
	}
}

static void PhysicsModelSetSkinHandler(Actor *this, const Actor * /*sender*/, const Param *param)
{
	uint32_t newSkin = this->currentSkinIndex;
	if (param->type == PARAM_TYPE_BYTE)
	{
		newSkin = param->byteValue;
	} else if (param->type == PARAM_TYPE_INTEGER)
	{
		newSkin = param->intValue;
	} else if (param->type == PARAM_TYPE_UINT_64)
	{
		newSkin = param->uint64value;
	}
	if (this->model->skinCount <= newSkin)
	{
		LogError("Tried to switch to skin %u, but that index is out of bounds\n", newSkin);
	} else
	{
		this->currentSkinIndex = newSkin;
	}
}

static void PhysicsModelHideHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	this->visible = false;
}

static void PhysicsModelShowHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	this->visible = true;
}

ActorDefinition physicsModelActorDefinition = {
	.Init = PhysicsModelInit,
};

void RegisterPhysicsModel()
{
	RegisterDefaultActorInputs(&physicsModelActorDefinition);
	RegisterWorldActorInputs(&physicsModelActorDefinition);
	RegisterActorInput(&physicsModelActorDefinition, PHYSICS_MODEL_INPUT_SET_COLOR, PhysicsModelSetColorHandler);
	RegisterActorInput(&physicsModelActorDefinition, PHYSICS_MODEL_INPUT_SET_SKIN, PhysicsModelSetSkinHandler);
	RegisterActorInput(&physicsModelActorDefinition, PHYSICS_MODEL_INPUT_HIDE, PhysicsModelHideHandler);
	RegisterActorInput(&physicsModelActorDefinition, PHYSICS_MODEL_INPUT_SHOW, PhysicsModelShowHandler);
	RegisterActor(PHYSICS_MODEL_ACTOR_NAME, &physicsModelActorDefinition);
}
