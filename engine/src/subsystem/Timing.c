//
// Created by droc101 on 4/26/2024.
//

#include <engine/subsystem/Timing.h>
#include <SDL3/SDL_timer.h>
#include <stdint.h>

uint64_t GetTimeNs()
{
	return SDL_GetTicksNS();
}

uint64_t GetTimeMs()
{
	return SDL_GetTicksNS() / 1000000;
}

uint64_t GetTimeS()
{
	return SDL_GetTicksNS() / 1000000000;
}
