//
// Created by droc101 on 10/27/24.
//

/**
 * @file Options.h
 * Options loading & saving
 */

#ifndef GAME_OPTIONS_H
#define GAME_OPTIONS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct Options Options;

/// MSAA options
typedef enum OptionsMsaa
{
	MSAA_NONE = 0,
	MSAA_2X = 1,
	MSAA_4X = 2,
	MSAA_8X = 3,
} OptionsMsaa;

/// Anisotropic filtering options
typedef enum OptionsAnisotropy
{
	ANISOTROPY_NONE = 0,
	ANISOTROPY_2X = 1,
	ANISOTROPY_4X = 2,
	ANISOTROPY_8X = 3,
	ANISOTROPY_16X = 4,
} OptionsAnisotropy;

/// Preferred GPU type options
typedef enum OptionsGpuType
{
	GPU_TYPE_INTEGRATED,
	GPU_TYPE_DEDICATED,
	GPU_TYPE_SOFTWARE,
} OptionsGpuType;

/// Shadow map resolution options
typedef enum OptionsShadowMapResolution
{
	SHADOW_MAP_RESOLUTION_DISABLED = 0,
	SHADOW_MAP_RESOLUTION_1024 = 1,
	SHADOW_MAP_RESOLUTION_2048 = 2,
	SHADOW_MAP_RESOLUTION_4096 = 3,
	SHADOW_MAP_RESOLUTION_8192 = 4,
	SHADOW_MAP_RESOLUTION_16384 = 5,
} OptionsShadowMapResolution;

/// Soft shadow quality options
typedef enum OptionsShadowMapSoftShadowQuality
{
	SHADOW_MAP_SOFT_SHADOW_QUALITY_LOWEST,
	SHADOW_MAP_SOFT_SHADOW_QUALITY_LOW,
	SHADOW_MAP_SOFT_SHADOW_QUALITY_MEDIUM,
	SHADOW_MAP_SOFT_SHADOW_QUALITY_HIGH,
	SHADOW_MAP_SOFT_SHADOW_QUALITY_ULTRA,
} OptionsShadowMapSoftShadowQuality;

/// Engine options
struct Options
{
	bool enableDiscordRpc;

	/* Controls */
	float controllerCameraSpeed;
	float mouseCameraSpeed;
	/// The strength of the rumble
	float rumbleStrength;
	bool invertHorizontalMouse;
	bool invertVerticalMouse;
	bool invertHorizontalController;
	bool invertVerticalController;
	/// Controller axis deadzone
	float controllerDeadzone;
	/// Whether to swap the controller A and B buttons
	bool controllerSwapOkCancel;
	float scrollSpeed;

	/* Video */

	/// Whether the game is fullscreen
	bool fullscreen;
	/// Whether vsync is enabled
	bool vsync;
	/// Whether raytracing is enabled. Will be forced off if unsupported.
	bool raytracing;
	/// The MSAA level
	OptionsMsaa msaa;
	/// Whether to use mipmaps
	bool mipmaps;
	/// Whether to prefer Wayland over X11
	bool preferWayland;
	/// Whether to drop to 30 fps when the window is not focused
	bool limitFpsWhenUnfocused;
	/// The LOD distance multiplier
	float lodMultiplier;
	/// What the resolution of the realtime shadow maps should be
	OptionsShadowMapResolution shadowMapResolution;
	/// How soft the shadow map shadows should be
	OptionsShadowMapSoftShadowQuality shadowMapSoftShadowQuality;
	/// Field of view
	float fov;
	/// Anisotropy level
	OptionsAnisotropy anisotropy;
	/// The FPS cap, or 0 for no cap
	uint16_t maxFps;
	OptionsGpuType preferredGpuType;

	/* Audio */

	/// The volume of the music
	float musicVolume;
	/// The volume of the sound effects
	float sfxVolume;
	/// The volume of UI sounds
	float uiVolume;
	/// The master volume
	float masterVolume;
};

/**
 * Read options from disk, or load defaults if no options file is found or is invalid
 * @param options The options to load into
 * @private
 */
void LoadOptions(Options *options);

/**
 * Save options to disk
 * @param options The options to save
 * @private
 */
void SaveOptions(Options *options);

#endif //GAME_OPTIONS_H
