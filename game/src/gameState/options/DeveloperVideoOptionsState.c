//
// Created by NBT22 on 9/1/26.
//

#include "gameState/options/DeveloperVideoOptionsState.h"
#include <engine/graphics/Drawing.h>
#include <engine/graphics/vulkan/VulkanDebug.h>
#include <engine/helpers/BackgroundMapManager.h>
#include <engine/helpers/Macros.h>
#include <engine/helpers/MathEx.h>
#include <engine/structs/GameState.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/Options.h>
#include <engine/structs/Vector2.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Input.h>
#include <engine/uiStack/controls/CheckBox.h>
#include <engine/uiStack/controls/OptionsButton.h>
#include <engine/uiStack/controls/Slider.h>
#include <engine/uiStack/UiStack.h>
#include <gameState/options/VideoOptionsState.h>
#include <SDL3/SDL_scancode.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "gameState/OptionsState.h"
#include "helpers/OptionsMenu.h"

static OptionsMenu *developerVideoOptionsMenu;
static bool enableBakedLighting = true;
static DebugRendering debugRendering = DEBUG_RENDERING_DISABLED;

static void ToggleBakedLightingCallback(const OptionsButtonValue * /*value*/, void * /*extraData*/)
{
	VK_ToggleBakedLighting();
}

static void SetDebugRenderingCallback(const ControlValue * /*value*/)
{
	VK_SetDebugRendering(debugRendering);
}

static char *SliderLabelDebugRenderingType(const Control *slider)
{
	const char *types[] = {
		"Off",
		"Disable lighting",
		"Untextured",
		"Normals",
		"UVs",
		"Clusters",
		"Cluster light count",
		"Only lighting",
		"No light falloff",
		"Depth",
		"Primitives",
		"Depth Pre-Pass Disabled",
		"Culling spheres",
	};
	const SliderData *data = (SliderData *)slider->controlData;
	char *buffer = malloc(64);
	CheckAlloc(buffer);
	snprintf(buffer,
			 64,
			 "%s: %s",
			 data->label,
			 types[min((uint32_t)GetSliderValueAsFloat(data), ArrayLength(types) - 1)]);
	buffer[63] = '\0';
	return buffer;
}

static char *SliderLabelCullingSpheresFilterType(const Control *slider)
{
	const char *types[] = {"None", "Shaded", "Unshaded", "Both"};
	const SliderData *data = (SliderData *)slider->controlData;
	char *buffer = malloc(64);
	CheckAlloc(buffer);
	snprintf(buffer,
			 64,
			 "%s: %s",
			 data->label,
			 types[min((uint32_t)GetSliderValueAsFloat(data), ArrayLength(types) - 1)]);
	buffer[63] = '\0';
	return buffer;
}

static Control *CreateCullingSpheresFilterSlider(char *label, uint32_t *filter)
{
	return CreateSliderControl(v2s(0),
							   v2s(0),
							   label,
							   NULL,
							   TOP_CENTER,
							   CULLING_SPHERES_FILTER_NONE,
							   CULLING_SPHERES_FILTER_BOTH,
							   (ControlValue){
								   .type = CONTROL_VALUE_DWORD,
								   .dwordValue = filter,
							   },
							   1.0f,
							   1.0f,
							   SliderLabelCullingSpheresFilterType,
							   NULL);
}

static void ClusteredCheckboxCallback(const bool checked)
{
	if (checked)
	{
		VK_EnableShaderOption(VULKAN_SHADER_OPTIONS_CLUSTERED);
	} else
	{
		VK_DisableShaderOption(VULKAN_SHADER_OPTIONS_CLUSTERED);
	}
}

static void TrueAlphaShadowsCheckboxCallback(const bool checked)
{
	if (checked)
	{
		VK_EnableShaderOption(VULKAN_SHADER_OPTIONS_TRUE_ALPHA_SHADOWS);
	} else
	{
		VK_DisableShaderOption(VULKAN_SHADER_OPTIONS_TRUE_ALPHA_SHADOWS);
	}
}

static void DisableShadowsCheckboxCallback(const bool checked)
{
	if (checked)
	{
		VK_EnableShaderOption(VULKAN_SHADER_OPTIONS_DISABLE_SHADOWS);
	} else
	{
		VK_DisableShaderOption(VULKAN_SHADER_OPTIONS_DISABLE_SHADOWS);
	}
}

static void BtnRenderingTogglesBack(Control * /*control*/, void * /*extraData*/)
{
	SaveOptions(&GetState()->options);
	SetGameState(&VideoOptionsState);
}

static void DeveloperVideoOptionsStateUpdate(GlobalState *state, const double delta)
{
	if (IsKeyJustPressed(mainThreadInput, SDL_SCANCODE_ESCAPE) ||
		IsButtonJustPressed(mainThreadInput, CONTROLLER_CANCEL))
	{
		BtnRenderingTogglesBack(NULL, NULL);
	}
	if (!optionsStateInGame)
	{
		UpdateMenuBackground(state, delta);
	}
}

static void DeveloperVideoOptionsStateRender(GlobalState *state, const double /*delta*/)
{
	if (optionsStateInGame)
	{
		RenderInGameMenuBackground();
	} else
	{
		RenderMenuBackground(state, true);
	}

	ProcessOptionsMenu(developerVideoOptionsMenu);
}

static void DeveloperVideoOptionsStateSet(void)
{
	if (developerVideoOptionsMenu == NULL)
	{
		developerVideoOptionsMenu = CreateOptionsMenu();

		OptionsMenuAddLargeControl(developerVideoOptionsMenu,
								   CreateOptionsButtonControl(v2s(0),
															  v2s(0),
															  "Baked lighting: %s",
															  ToggleBakedLightingCallback,
															  TOP_CENTER,
															  &onOffButtonOptions,
															  NULL,
															  (ControlValue){
																  .type = CONTROL_VALUE_BOOL,
																  .boolValue = &enableBakedLighting,
															  },
															  NULL));

		OptionsMenuAddLargeControl(developerVideoOptionsMenu,
								   CreateSliderControl(v2s(0),
													   v2s(0),
													   "Debug rendering option",
													   SetDebugRenderingCallback,
													   TOP_CENTER,
													   DEBUG_RENDERING_DISABLED,
													   DEBUG_RENDERING_COUNT - 1,
													   (ControlValue){
														   .type = CONTROL_VALUE_DWORD,
														   .dwordValue = (uint32_t *)&debugRendering,
													   },
													   1.0f,
													   1.0f,
													   SliderLabelDebugRenderingType,
													   NULL));

		OptionsMenuAddSection(developerVideoOptionsMenu, "Culling Spheres");
		OptionsMenuAddLargeControl(developerVideoOptionsMenu,
								   CreateCullingSpheresFilterSlider("Opaque map geometry",
																	&cullingSpheresFilters.opaqueMapModels));
		OptionsMenuAddLargeControl(developerVideoOptionsMenu,
								   CreateCullingSpheresFilterSlider("Translucent map geometry",
																	&cullingSpheresFilters.translucentMapModels));
		OptionsMenuAddLargeControl(developerVideoOptionsMenu,
								   CreateCullingSpheresFilterSlider("Actor models",
																	&cullingSpheresFilters.actorModels));
		OptionsMenuAddLargeControl(developerVideoOptionsMenu,
								   CreateCullingSpheresFilterSlider("Actor walls", &cullingSpheresFilters.actorWalls));

		// TODO: These will always be false when opening the menu
		OptionsMenuAddSection(developerVideoOptionsMenu, "Shader Options");
		OptionsMenuAddSmallControl(developerVideoOptionsMenu,
								   CreateCheckboxControl(v2s(0),
														 v2s(0),
														 "Clustered",
														 ClusteredCheckboxCallback,
														 TOP_CENTER,
														 false,
														 NULL));
		OptionsMenuAddSmallControl(developerVideoOptionsMenu,
								   CreateCheckboxControl(v2s(0),
														 v2s(0),
														 "True Alpha Shadows",
														 TrueAlphaShadowsCheckboxCallback,
														 TOP_CENTER,
														 false,
														 NULL));
		OptionsMenuAddSmallControl(developerVideoOptionsMenu,
								   CreateCheckboxControl(v2s(0),
														 v2s(0),
														 "Disable Shadows",
														 DisableShadowsCheckboxCallback,
														 TOP_CENTER,
														 false,
														 NULL));

		OptionsMenuAddSimpleHeaderFooter(developerVideoOptionsMenu, "Developer Video Options", BtnRenderingTogglesBack);
	}
	UiStackResetFocus(developerVideoOptionsMenu->stack);
}

static void DeveloperVideoOptionsStateDestroy(void)
{
	if (developerVideoOptionsMenu != NULL)
	{
		DestroyOptionsMenu(developerVideoOptionsMenu);
		developerVideoOptionsMenu = NULL;
	}
}

const GameState DeveloperVideoOptionsState = {
	.UpdateGame = DeveloperVideoOptionsStateUpdate,
	.RenderGame = DeveloperVideoOptionsStateRender,
	.FixedUpdateGame = OptionsStateFixedUpdate,
	.Destroy = DeveloperVideoOptionsStateDestroy,
	.Set = DeveloperVideoOptionsStateSet,
	.enableRelativeMouseMode = false,
};
