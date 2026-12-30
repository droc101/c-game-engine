#include <engine/Engine.h>
#include <engine/helpers/Arguments.h>
#include <engine/structs/GlobalState.h>
#include <engine/subsystem/Logging.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "actor/prop/Laser.h"
#include "engine/gameState/LoadingState.h"
#include "gameState/LogoSplashState.h"
#include "gameState/MainState.h"
#include "gameState/MenuState.h"
#include "helpers/GameAchievements.h"
#include "helpers/GameActorRegistration.h"
#include "helpers/GameControls.h"
#include "helpers/GameHudElements.h"

#undef main // Leaked by SDL_main.h

static void LoadingStateDone(void)
{
	SetGameState(&MainState);
}

static void LoadingStateError(void)
{
	menuStateFadeIn = false;
	SetGameState(&MenuState); // get out before crash
}

static void SetInitialGameState()
{
	const char *mapName = NULL;
	if (HasCliArg("--map"))
	{
		mapName = GetCliArgStr("--map", "");
	}
	if (mapName)
	{
		SetLoadingState(strdup(mapName), NULL);
	} else
	{
		if (!HasCliArg("--nosplash"))
		{
			SetGameState(&LogoSplashState);
		} else
		{
			menuStateFadeIn = false;
			SetGameState(&MenuState);
		}
	}
}

static void DestroyGame()
{
	LaserRaycastFiltersDestroy();
}

// ReSharper disable once CppUseInternalLinkage
EXPORT_SYM int GameMain(const int argc, char *argv[]) // NOLINT(*-use-internal-linkage)
{
	const EngineInitializationInfo initInfo = {
		.argc = argc,
		.argv = argv,
		.RegisterGameActors = RegisterGameActors,
		.RegisterGameControls = RegisterGameControls,
		.RegisterGameAchievements = RegisterGameAchievements,
		.defaultGamePath = "assets/game",
		.LoadingStateDoneCallback = LoadingStateDone,
		.LoadingStateErrorCallback = LoadingStateError,
		.RegisterGameHudElements = RegisterGameHudElements,
	};

	InitEngine(initInfo);
	LaserRaycastFiltersInit();
	SetInitialGameState();
	LogInfo("Engine initialized, entering mainloop\n");
	while (!EngineShouldQuit())
	{
		EngineIteration();
	}
	LogInfo("Mainloop exited, cleaning up engine...\n");
	DestroyEngine();
	DestroyGame();
	return 0;
}
