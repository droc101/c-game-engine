//
// Created by droc101 on 5/29/25.
//

#ifndef SPRITE_H
#define SPRITE_H

#include <engine/structs/ActorDefinition.h>

extern ActorDefinition spriteActorDefinition;

#define SPRITE_INPUT_SET_COLOR "set_color"
#define SPRITE_INPUT_HIDE "hide"
#define SPRITE_INPUT_SHOW "show"

#define SPRITE_ACTOR_NAME "prop_sprite"

void RegisterSprite();

#endif //SPRITE_H
