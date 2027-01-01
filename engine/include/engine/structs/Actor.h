//
// Created by droc101 on 4/22/2024.
//

/**
 * @file Actor.h
 * Actor utility functions
 */

#ifndef GAME_ACTOR_H
#define GAME_ACTOR_H

#include <engine/assets/ModelLoader.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/structs/ActorWall.h>
#include <engine/structs/Color.h>
#include <engine/structs/KVList.h>
#include <engine/structs/List.h>
#include <joltc/enums.h>
#include <joltc/joltc.h>
#include <joltc/Math/Transform.h>
#include <joltc/Math/Vector3.h>
#include <joltc/Physics/Body/BodyID.h>
#include <joltc/Physics/Body/BodyInterface.h>
#include <joltc/Physics/Collision/Shape/Shape.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Actor Actor;
typedef struct ActorConnection ActorConnection;

/// Name of input to kill an actor
#define ACTOR_INPUT_KILL "kill"
/// Name of input to cancel queued I/O coming from an actor
#define ACTOR_INPUT_CANCEL_QUEUED_IO "cancel_queued_io"
/// Name of the input to set a world actor's parent
#define WORLD_ACTOR_INPUT_SET_PARENT "set_parent"
/// Name of the input to clear a world actor's parent
#define WORLD_ACTOR_INPUT_CLEAR_PARENT "clear_parent"

/// Name of output fired when an actor is spawned
#define ACTOR_OUTPUT_SPAWNED "spawned"
/// Name of output fired when an actor is killed
#define ACTOR_OUTPUT_KILLED "killed"

/// Miscellaneous actor properties
enum ActorFlags
{
	/// This actor can push the player
	ACTOR_FLAG_CAN_PUSH_PLAYER = 1 << 0,
	/// This actor is an enemy
	ACTOR_FLAG_ENEMY = 1 << 1,
	/// This actor can block lasers
	ACTOR_FLAG_CAN_BLOCK_LASERS = 1 << 2, // TODO should we split this enum into engine-side and game-side
	/// This actor can be held
	ACTOR_FLAG_CAN_BE_HELD = 1 << 3,
	/// This actor can be interacted with
	ACTOR_FLAG_INTERACTABLE = 1 << 4,
};

/// Actor I/O connection
struct ActorConnection
{
	/// The name of the input on the target actor
	char *targetActorInput;
	/// The name of the output on the source actor
	char *sourceActorOutput;
	/// The name of the actor firing the output
	char *targetActorName;
	/// The param to send to the input
	Param outParamOverride;
	/// The number of times this output will fire before it is removed. 0 means unlimited.
	size_t numRefires;
	/// The approximate delay from when the output is fired to when the input will be sent
	uint16_t delayMs;
};

/// Actor instance
struct Actor
{
	/// The actor's definition
	const ActorDefinition *definition;

	/// Whether the actor is currently visible
	bool visible;

	/// Whether the actor has a model or not
	bool hasModel;

	/// Flags used to provide more information about the actor
	uint32_t flags;

	union
	{
		struct
		{
			/// Optional model for the actor, if not NULL, will be rendered instead of the wall
			ModelDefinition *model;
			/// The index of the active skin for the actor's model
			uint32_t currentSkinIndex;
			/// The current LOD level of the actor's model, re-calculated each physics tick
			uint32_t currentLod;
		};
		/// The actor's wall, in global space
		ActorWall *wall;
	};

	/// The color modifier of the actor's model
	Color modColor;

	union
	{
		/// The change in the actor's position over the last tick
		Vector3 deltaPosition;
		/// The position and rotation offset from the parent
		Transform offsetFromParent;
	};

	JPH_Shape *shape;
	JPH_BodyID bodyId;
	JPH_BodyInterface *bodyInterface;

	/// Extra data for the actor
	void *extraData;

	/// List of I/O connections
	LockingList ioConnections;

	/// The actor's transform as of the start of the last tick
	Transform previousTickStartTransform;
	/// The actor's transform as of the end of the last tick
	Transform previousTickEndTransform;

	/// The parent actor, or NULL if this actor has no parent
	Actor *parent;
	/// The index of this actor's subshape in the parent's MutableCompoundShape
	uint32_t subShapeIndex;
};

/**
 * Create an Actor
 * @param transform Actor position
 * @param actorType Actor type
 * @param params Parameters for the actor, can be NULL
 * @param bodyInterface The Joly body interface within which to create the actor's rigid body
 * @return Initialized Actor struct
 */
Actor *CreateActor(Transform *transform, const char *actorType, KvList params, JPH_BodyInterface *bodyInterface);

/**
 * Destroy an Actor
 * @param actor actor to destroy
 */
void FreeActor(Actor *actor);

/**
 * Teleports an actor without interpolating its position
 * @warning THIS FUNCTION IS NOT THREAD-SAFE! Only call from the physics thread!
 * @param actor The actor to teleport
 * @param position The position to teleport to
 * @param activation
 */
void TeleportActor(Actor *actor, const Vector3 *position, JPH_Activation activation);

/**
 * Directly trigger an input on an actor
 * @param sender The actor sending the signal
 * @param receiver The actor receiving the signal
 * @param input The signal to send
 * @param param The parameter to send with the signal
 */
void ActorTriggerInput(const Actor *sender, Actor *receiver, const char *input, const Param *param);

/**
 * Fire signal from an actor
 * @param sender The actor sending the signal
 * @param output The signal to send
 * @param defaultParam The default parameter to send with the signal
 */
void ActorFireOutput(Actor *sender, const char *output, Param defaultParam);

/**
 * Destroy an actor connection
 * @param connection The connection to destroy
 */
void DestroyActorConnection(ActorConnection *connection);

/**
 * Create an empty body for an actor which does not need collision, but does need a position in the world
 * @param this The actor to create the body for
 * @param transform The transform with which to create the body
 */
void ActorCreateEmptyBody(Actor *this, const Transform *transform);

/**
 * Add a physics shape to an actor
 * @param this The actor to modify
 * @param shape The shape to add
 * @return The shape's index
 */
uint32_t ActorAddShape(Actor *this, const JPH_Shape *shape);

/**
 * Add a physics shape to an actor
 * @param this The actor to modify
 * @param shape The shape to add
 * @param transform The transform offset
 * @return The shape's index
 */
uint32_t ActorAddShapeWithTransform(Actor *this, const JPH_Shape *shape, const Transform *transform);

/**
 * Actor kill signal handler
 * @param this The actor this signal was sent to
 * @private
 */
void ActorSignalKill(Actor *this, const Actor *sender, const Param *param);

/**
 * Actor cancel queued io signal handler
 * @param this The actor this signal was sent to
 * @private
 */
void ActorSignalCancelQueuedIo(Actor *this, const Actor *sender, const Param *param);

/**
 * Actor set parent signal handler
 */
void ActorSignalSetParent(Actor *this, const Actor *sender, const Param *param);

/**
 * Actor clear parent signal handler
 */
void ActorSignalClearParent(Actor *this, const Actor *sender, const Param *param);

/**
 * Sets the parent of an actor. Properly reparents the child actor if needed.
 * @param child The actor that should get parented
 * @param parent The actor to which the child should be parented
 * @return True if the child actor was successfully parented, otherwise false
 */
bool ActorSetParent(Actor *child, Actor *parent);

/**
 * Removes the parent from a given child
 * @param child The child that should become independent
 */
void ActorRemoveParent(Actor *child);

#endif //GAME_ACTOR_H
