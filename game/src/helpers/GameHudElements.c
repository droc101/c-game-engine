//
// Created by droc101 on 12/29/26.
//

#include "helpers/GameHudElements.h"
#include <engine/assets/AssetReader.h>
#include <engine/graphics/Drawing.h>
#include <engine/graphics/Font.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/helpers/HudRenderer.h>
#include <engine/structs/Color.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/Vector2.h>
#include <stdio.h>

static void RenderCoinHud(const GlobalState *state)
{
	Vector2 coinIconPos = v2(ScaledWindowWidth() - 260, 16);
	const Vector2 coinIconSize = v2s(40);
	DrawTexture(v2(ScaledWindowWidthFloat() - 260, 16), coinIconSize, TEXTURE("interface/hud_ycoin"));

	char coinStr[16];
	sprintf(coinStr, "%d", state->saveData->coins);
	FontDrawString(v2(ScaledWindowWidthFloat() - 210, 16), coinStr, 40, COLOR_WHITE, FONT("large_font"));

	coinIconPos.y = 64;

	for (int blueCoinIndex = 0; blueCoinIndex < state->saveData->blueCoins; blueCoinIndex++)
	{
		coinIconPos.x = (float)ScaledWindowWidth() - 260 + (float)blueCoinIndex * 48;
		DrawTexture(coinIconPos, coinIconSize, TEXTURE("interface/hud_bcoin"));
	}
}

void RegisterGameHudElements()
{
	RegisterHudElement(RenderCoinHud);
}
