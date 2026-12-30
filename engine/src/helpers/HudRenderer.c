//
// Created by droc101 on 12/29/26.
//

#include <engine/assets/AssetReader.h>
#include <engine/graphics/Drawing.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/helpers/HudRenderer.h>
#include <engine/physics/PlayerPhysics.h>
#include <engine/structs/Color.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/Item.h>
#include <engine/structs/List.h>
#include <engine/structs/Vector2.h>
#include <stdio.h>

static List hudElements;

static void RenderCrosshair(const GlobalState */*state*/)
{
	const Color *crosshairColor = GetCrosshairColor();
	DrawTextureMod(v2((ScaledWindowWidth() * 0.5) - 12, (ScaledWindowHeight() * 0.5) - 12),
				   v2s(24),
				   TEXTURE("interface/crosshair"),
				   crosshairColor);
}

static void RenderItemHud(const GlobalState */*state*/)
{
	Item *item = GetItem();
	if (item)
	{
		item->definition->RenderHud(item);
	}
}

void InitHudRenderer(const RegisterHudElementsFunction RegisterHudElements)
{
	ListInit(hudElements, LIST_POINTER);

	RegisterHudElement(RenderCrosshair);
	RegisterHudElement(RenderItemHud);

	RegisterHudElements();
}

void DestroyHudRenderer()
{
	ListFree(hudElements);
}

void RegisterHudElement(HudElementRenderFunction renderElement)
{
	ListAdd(hudElements, renderElement);
}

void RenderHud()
{
	const GlobalState *state = GetState();
	if (state->camera != &state->map->player.playerCamera)
	{
		return;
	}

	for (size_t i = 0; i < hudElements.length; i++)
	{
		const HudElementRenderFunction f = ListGetPointer(hudElements, i);
		f(state);
	}
}
