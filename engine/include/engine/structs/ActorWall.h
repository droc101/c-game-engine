//
// Created by droc101 on 4/21/2024.
//

/**
 * @file ActorWall.h
 * Actor wall utility functions
 */

#ifndef GAME_WALL_H
#define GAME_WALL_H

#include <engine/structs/Camera.h>
#include <engine/structs/Vector2.h>
#include <joltc/Physics/Collision/Shape/Shape.h>
#include <stdbool.h>

typedef struct Actor Actor;

typedef struct ActorWall ActorWall;

/// Which local axis an actor wall extends along
typedef enum ActorWallOrientation
{
	/// Wall should be along the actor's local X axis
	ACTOR_WALL_ORIENTATION_X_AXIS,
	/// Wall should be along the actor's local Z axis
	ACTOR_WALL_ORIENTATION_Z_AXIS,
} ActorWallOrientation;

/// A flat quad that an actor can use as its visual
struct ActorWall
{
	/// Which axis the wall extends along
	ActorWallOrientation orientation;
	/// The local center of the wall
	Vector2 centerOffset;
	/// The fully qualified texture name (texture/level/uvtest.gtex instead of level/uvtest)
	char *texture;
	/// The UV scale of the wall
	Vector2 uvScale;
	/// The UV offset of the wall
	Vector2 uvOffset;
	/// The length of the wall
	float length;
	/// The height of the wall
	float height;
	/// Whether the wall should be rendered without shading
	bool unshaded;
	/// Whether the wall should cast shadows or not
	bool castsShadows;
	/// Set to inform the rendering backend that the struct has been changed
	bool dirty;
};

/**
 * Create a collider for an actor wall
 * @return The shape for the collider
 */
JPH_Shape *ActorWallCreateCollider(const ActorWall *wall);

/**
 * Free and actor wall
 * @param wall The wall to free
 * @note This does NOT free the wall pointer itself
 */
void FreeActorWall(const ActorWall *wall);

/**
 * Perform y-axis billboarding for a wall actor
 * @param camera The camera to billboard to
 * @param this The actor to billboard
 */
void ActorYBillboard(Camera *camera, Actor *this);

#endif //GAME_WALL_H
