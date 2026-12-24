//
// Created by NBT22 on 8/29/25.
//

#include <assert.h>
#include <engine/actor/Camera.h>
#include <engine/actor/Entrance.h>
#include <engine/actor/env/GlobalFog.h>
#include <engine/actor/env/GlobalLight.h>
#include <engine/actor/env/TonemapController.h>
#include <engine/actor/IoProxy.h>
#include <engine/actor/light/PointLight.h>
#include <engine/actor/light/SpotLight.h>
#include <engine/actor/logic/LogicAchievement.h>
#include <engine/actor/logic/LogicBinary.h>
#include <engine/actor/logic/LogicBranch.h>
#include <engine/actor/logic/LogicCast.h>
#include <engine/actor/logic/LogicCounter.h>
#include <engine/actor/logic/LogicDecimal.h>
#include <engine/actor/logic/LogicFunction.h>
#include <engine/actor/logic/LogicPrint.h>
#include <engine/actor/logic/LogicRandom.h>
#include <engine/actor/logic/LogicStatistic.h>
#include <engine/actor/logic/LogicTimer.h>
#include <engine/actor/prop/Button.h>
#include <engine/actor/prop/DynamicModel.h>
#include <engine/actor/prop/PhysicsModel.h>
#include <engine/actor/prop/Sprite.h>
#include <engine/actor/prop/StaticModel.h>
#include <engine/actor/prop/WorldText.h>
#include <engine/actor/SoundPlayer.h>
#include <engine/actor/Trigger.h>
#include <engine/actor/TriggerMap.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Logging.h>
#include <stddef.h>

static ActorDefinitionDict actorDefinitions;

void RegisterActor(const char *actorTypeName, ActorDefinition *definition)
{
	// Please don't be bad.
	assert(ActorDefinitionDict_get(actorDefinitions, actorTypeName) == NULL); // Actor name already registered
	assert(actorTypeName != NULL);
	assert(definition != NULL);
	assert(definition->Init != NULL);
#ifdef BUILDSTYLE_DEBUG
	ActorInputHandlerFunctionDict_iterator it;
	ActorInputHandlerFunctionDict_it(it, definition->inputHandlers);
	while (!ActorInputHandlerFunctionDict_end_p(it))
	{
		const ActorInputHandlerFunctionDict_pair *pair = ActorInputHandlerFunctionDict_ref(it);
		assert(pair->value != NULL);
		ActorInputHandlerFunctionDict_next(it);
	}
#endif
	definition->className = actorTypeName;
	ActorDefinitionDict_set_at(actorDefinitions, actorTypeName, definition);
}

void RegisterActorInput(ActorDefinition *definition, const char *name, const ActorInputHandlerFunction handler)
{
	assert(definition != NULL);
	assert(handler != NULL);
	assert(name != NULL);
	assert(ActorInputHandlerFunctionDict_get(definition->inputHandlers, name) ==
		   NULL); // Signal name already registered
	ActorInputHandlerFunctionDict_set_at(definition->inputHandlers, name, handler);
}

void UnregisterActorInput(ActorDefinition *definition, const char *name)
{
	assert(definition != NULL);
	assert(name != NULL);
	ActorInputHandlerFunctionDict_erase(definition->inputHandlers, name);
}

void RegisterDefaultActorInputs(ActorDefinition *definition)
{
	ActorInputHandlerFunctionDict_init(definition->inputHandlers);
	RegisterActorInput(definition, ACTOR_INPUT_KILL, ActorSignalKill);
	RegisterActorInput(definition, ACTOR_INPUT_CANCEL_QUEUED_IO, ActorSignalCancelQueuedIo);
}

void RegisterWorldActorInputs(ActorDefinition *definition)
{
	RegisterActorInput(definition, WORLD_ACTOR_INPUT_SET_PARENT, ActorSignalSetParent);
	RegisterActorInput(definition, WORLD_ACTOR_INPUT_CLEAR_PARENT, ActorSignalClearParent);
}

void RegisterActors(const RegisterGameActorsFunction RegisterGameActors)
{
	LogDebug("Registering actors...\n");
	ActorDefinitionDict_init(actorDefinitions);

	//env_*
	RegisterGlobalLight();
	RegisterGlobalFog();
	RegisterTonemapController();

	//light_*
	RegisterPointLight();
	RegisterSpotLight();

	//logic_*
	RegisterLogicBinary();
	RegisterLogicCounter();
	RegisterLogicDecimal();
	RegisterLogicFunction();
	RegisterLogicRandom();
	RegisterLogicCast();
	RegisterLogicAchievement();
	RegisterLogicStatistic();
	RegisterLogicBranch();
	RegisterLogicTimer();
	RegisterLogicPrint();

	//prop_*
	RegisterSprite();
	RegisterStaticModel();
	RegisterButton();
	RegisterWorldText();
	RegisterPhysicsModel();
	RegisterDynamicModel();

	//other
	RegisterIoProxy();
	RegisterSoundPlayer();
	RegisterTrigger();
	RegisterCamera();
	RegisterTriggerMap();
	RegisterEntrance();

	if (RegisterGameActors)
	{
		RegisterGameActors();
	}
}

const ActorDefinition *GetActorDefinition(const char *actorType)
{
	ActorDefinition **definition = ActorDefinitionDict_get(actorDefinitions, actorType);
	if (definition == NULL)
	{
		Error("Unknown actor type!");
	}
	return *definition;
}

ActorInputHandlerFunction GetActorInputHandler(const ActorDefinition *definition, const char *input)
{
	const ActorInputHandlerFunction *handler = ActorInputHandlerFunctionDict_get(definition->inputHandlers, input);
	if (handler == NULL)
	{
		return NULL;
	}
	return *handler;
}

void DestroyActorDefinitions()
{
	ActorDefinitionDict_iterator it;
	ActorDefinitionDict_it(it, actorDefinitions);
	while (!ActorDefinitionDict_end_p(it))
	{
		const ActorDefinitionDict_pair *pair = ActorDefinitionDict_ref(it);
		ActorInputHandlerFunctionDict_clear(pair->value->inputHandlers);
		ActorDefinitionDict_next(it);
	}

	ActorDefinitionDict_clear(actorDefinitions);
}
