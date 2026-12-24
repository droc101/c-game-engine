//
// Created by droc101 on 5/29/25.
//

#include <engine/actor/SoundPlayer.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorDefinition.h>
#include <engine/structs/KVList.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/SoundSystem.h>
#include <joltc/Math/RVec3.h>
#include <joltc/Math/Transform.h>
#include <joltc/Physics/Body/BodyInterface.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct SoundPlayerData
{
	char *asset; // asset name of the sound effect to play
	SoundHandle effect;
	int loops;
	float volume;
	SoundCategory category;
	bool preload;
	bool positional;
} SoundPlayerData;

static void SoundPlayerSoundDone(void *pData)
{
	if (pData)
	{
		((SoundPlayerData *)pData)->effect = SOUND_SYSTEM_INVALID_HANDLE;
	}
}

static void SoundPlayerDestroy(Actor *this)
{
	const SoundPlayerData *data = this->extraData;
	if (data->effect != SOUND_SYSTEM_INVALID_HANDLE)
	{
		StopSound(data->effect);
	}
	free(data->asset);
}

static void SoundPlayerPlayHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	SoundPlayerData *data = this->extraData;

	if (data->effect != SOUND_SYSTEM_INVALID_HANDLE)
	{
		StopSound(data->effect);
		data->effect = SOUND_SYSTEM_INVALID_HANDLE;
	}

	JPH_RVec3 position;
	JPH_BodyInterface_GetPosition(this->bodyInterface, this->bodyId, &position);
	const SoundRequest request = {
		.soundAsset = data->asset,
		.category = data->category,
		.volume = data->volume,
		.completionCallback = SoundPlayerSoundDone,
		.completionCallbackData = data,
		.numLoops = data->loops,
		.preload = data->preload,
		.positional = data->positional,
		.position = position,
	};
	data->effect = PlaySoundEx(&request);
}

static void SoundPlayerPauseHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	const SoundPlayerData *data = this->extraData;
	if (data->effect != SOUND_SYSTEM_INVALID_HANDLE)
	{
		PauseSound(data->effect);
	}
}

static void SoundPlayerResumeHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	const SoundPlayerData *data = this->extraData;
	if (data->effect != SOUND_SYSTEM_INVALID_HANDLE)
	{
		ResumeSound(data->effect);
	}
}

static void SoundPlayerStopHandler(Actor *this, const Actor * /*sender*/, const Param * /*param*/)
{
	SoundPlayerData *data = this->extraData;
	if (data->effect != SOUND_SYSTEM_INVALID_HANDLE)
	{
		StopSound(data->effect);
		data->effect = SOUND_SYSTEM_INVALID_HANDLE;
	}
}

static void SoundPlayerInit(Actor *this, const KvList params, const Transform *transform)
{
	SoundPlayerData *data = calloc(1, sizeof(SoundPlayerData));
	CheckAlloc(data);
	data->effect = SOUND_SYSTEM_INVALID_HANDLE;
	const char *soundAsset = KvGetString(params, "sound", "sfx/click");
	data->asset = malloc(strlen(soundAsset) + 1);
	sprintf(data->asset, "%s", soundAsset);
	data->loops = KvGetInt(params, "loops", 0);
	data->volume = KvGetFloat(params, "volume", 1);
	data->preload = KvGetBool(params, "preload", false);
	data->category = KvGetByte(params, "category", SOUND_CATEGORY_SFX);
	data->positional = KvGetBool(params, "positional", false);
	ActorCreateEmptyBody(this, transform);
	this->extraData = data;
}

ActorDefinition soundPlayerActorDefinition = {
	.Destroy = SoundPlayerDestroy,
	.Init = SoundPlayerInit,
};

void RegisterSoundPlayer()
{
	RegisterDefaultActorInputs(&soundPlayerActorDefinition);
	RegisterWorldActorInputs(&soundPlayerActorDefinition);
	RegisterActorInput(&soundPlayerActorDefinition, SOUND_PLAYER_INPUT_PLAY, SoundPlayerPlayHandler);
	RegisterActorInput(&soundPlayerActorDefinition, SOUND_PLAYER_INPUT_PAUSE, SoundPlayerPauseHandler);
	RegisterActorInput(&soundPlayerActorDefinition, SOUND_PLAYER_INPUT_RESUME, SoundPlayerResumeHandler);
	RegisterActorInput(&soundPlayerActorDefinition, SOUND_PLAYER_INPUT_STOP, SoundPlayerStopHandler);
	RegisterActor(SOUND_PLAYER_ACTOR_NAME, &soundPlayerActorDefinition);
}
