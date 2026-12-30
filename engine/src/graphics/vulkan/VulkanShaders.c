//
// Created by NBT22 on 12/2/26.
//

#include <assert.h>
#include <engine/assets/AssetReader.h>
#include <engine/assets/ShaderLoader.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/graphics/vulkan/VulkanHelpers.h>
#include <engine/graphics/vulkan/VulkanShaders.h>
#include <engine/helpers/Macros.h>
#include <engine/structs/Dict.h>
#include <engine/subsystem/Error.h>
#include <luna/lunaShader.h>
#include <luna/lunaTypes.h>
#include <SDL3/SDL_stdinc.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PREAMBLE_LENGTH 4096

typedef struct
{
	ShaderType type;
	LunaShaderGlslSource source;
	LunaShader shader;
} VulkanShader;

static void FreeVulkanShader(VulkanShader *shader)
{
	free((char *)shader->source.fileName);
	free((char *)shader->source.code);
	lunaDestroyShader(device, shader->shader);
}

#define VULKAN_SHADER_OPLIST_ZERO(shader) memset(&(shader), 0, sizeof(shader));
#define VULKAN_SHADER_OPLIST_COPY(shader, value) \
	FreeVulkanShader(&(shader)); \
	memcpy(&(shader), &(value), sizeof(shader));
#define VULKAN_SHADER_OPLIST_FREE(shader) \
	FreeVulkanShader(&(shader)); \
	VULKAN_SHADER_OPLIST_ZERO(shader);

#define VULKAN_SHADER_OPLIST \
	(INIT(VULKAN_SHADER_OPLIST_ZERO), \
	 INIT_SET(VULKAN_SHADER_OPLIST_COPY), \
	 SET(VULKAN_SHADER_OPLIST_COPY), \
	 CLEAR(VULKAN_SHADER_OPLIST_FREE), \
	 TYPE(VulkanShader))

DEFINE_DICT(ShaderCache, const char *, STR_OPLIST, VulkanShader, VULKAN_SHADER_OPLIST);

static const char *const SOURCE_FILES[] = {
	SHADER("actor/model/depth_only_v"),
	SHADER("actor/model/shaded_v"),
	SHADER("actor/model/unshaded_v"),

	SHADER("actor/wall/depth_only_v"),
	SHADER("actor/wall/shaded_v"),
	SHADER("actor/wall/unshaded_v"),

	SHADER("debug/culling_spheres_f"),
	SHADER("debug/culling_spheres_v"),
	SHADER("debug/generic_f"),
	SHADER("debug/generic_v"),

	SHADER("map/depth_only_v"),
	SHADER("map/opaque_materials_depth_only_v"),
	SHADER("map/shaded_f"),
	SHADER("map/shaded_v"),
	SHADER("map/unshaded_v"),

	SHADER("model/shaded_f"),
	SHADER("model/shaded_v"),
	SHADER("model/unshaded_f"),
	SHADER("model/unshaded_v"),

	SHADER("clear_culling_data_c"),
	SHADER("culling_c"),
	SHADER("depth_only_f"),
	SHADER("populate_clusters_c"),
	SHADER("sky_f"),
	SHADER("sky_v"),
	SHADER("ui_f"),
	SHADER("ui_v"),
};

static bool cacheInitialized = false;
static ShaderCache shaderCache;
static ShaderCache backupShaderCache;
static LunaShaderCompiler shaderCompiler = LUNA_NULL_HANDLE;
static char preambleDefines[MAX_PREAMBLE_LENGTH] = "";

static VulkanShader *LoadVulkanShader(const char *path, const bool header)
{
	VulkanShader *vulkanShader = ShaderCache_get(shaderCache, path);
	if (vulkanShader != NULL)
	{
		return vulkanShader;
	}

	Shader *shader = NULL;
	if (header)
	{
		static const char *const HEADER_SUFFIX = ".inc.glsl";
		static const size_t ADDITIONAL_LENGTH = strlen(SHADER("include/.inc"));

		const size_t requestedFileStemLength = strlen(path) - strlen(HEADER_SUFFIX);
		char *requestedFileStem = strdup(path);
		CheckAlloc(requestedFileStem);
		requestedFileStem[requestedFileStemLength] = '\0';
		const size_t resolvedAssetPathSize = requestedFileStemLength + ADDITIONAL_LENGTH + 1;
		char *resolvedAssetPath = malloc(resolvedAssetPathSize);
		CheckAlloc(resolvedAssetPath);
		snprintf(resolvedAssetPath, resolvedAssetPathSize, SHADER("include/%s.inc"), requestedFileStem);
		resolvedAssetPath[resolvedAssetPathSize - 1] = '\0';
		free(requestedFileStem);
		shader = LoadShader(resolvedAssetPath);
		free(resolvedAssetPath);
	} else
	{
		shader = LoadShader(path);
	}

	if (shader == NULL)
	{
		return NULL;
	}

	vulkanShader = ShaderCache_safe_get(shaderCache, path);
	vulkanShader->type = shader->type;
	vulkanShader->source.fileName = strdup(path);
	CheckAlloc(vulkanShader->source.fileName);
	vulkanShader->source.code = strdup(shader->code);
	CheckAlloc(vulkanShader->source.code);
	if (vulkanShader->type != SHADER_TYPE_INCLUDE_ONLY_HEADER)
	{
		switch (vulkanShader->type)
		{
			case SHADER_TYPE_FRAGMENT:
				vulkanShader->source.type = LUNA_SHADER_TYPE_FRAGMENT;
				break;
			case SHADER_TYPE_VERTEX:
				vulkanShader->source.type = LUNA_SHADER_TYPE_VERTEX;
				break;
			case SHADER_TYPE_COMPUTE:
				vulkanShader->source.type = LUNA_SHADER_TYPE_COMPUTE;
				break;
			default:
				return NULL;
		}
	}

	FreeShader(shader);

	return vulkanShader;
}

static bool LocalIncludeCallback(const char *requestedFile,
								 const char * /*requestingFile*/,
								 const size_t /*includeDepth*/,
								 size_t *codeSize,
								 char *code)
{
	if (requestedFile == NULL || codeSize == NULL)
	{
		return false;
	}


	const VulkanShader *shader = LoadVulkanShader(requestedFile, true);
	if (shader == NULL)
	{
		return false;
	}

	if (code == NULL)
	{
		*codeSize = strlen(shader->source.code);
		return true;
	}

	if (*codeSize != strlen(shader->source.code))
	{
		(void)ShaderCache_erase(shaderCache, requestedFile);
		return false;
	}

	memcpy(code, shader->source.code, *codeSize);

	return true;
}

void SetPreamble(void)
{
	sprintf(preambleDefines,
			"%s%s%s%s",
			enableRaytracing ? "#define USE_RAYTRACING\n" : "",
			(shaderOptions & VULKAN_SHADER_OPTIONS_CLUSTERED) != 0 ? "#define USE_CLUSTERED\n" : "",
			(shaderOptions & VULKAN_SHADER_OPTIONS_TRUE_ALPHA_SHADOWS) != 0 ? "#define TRUE_ALPHA_SHADOWS\n" : "",
			(shaderOptions & VULKAN_SHADER_OPTIONS_DISABLE_SHADOWS) != 0 ? "#define DISABLE_SHADOWS\n" : "");
	rendererQueuedActions |= QUEUED_ACTION_RELOAD_ALL_SHADERS;
}

bool CompileShaders(void)
{
	if (shaderCompiler == LUNA_NULL_HANDLE)
	{
		const LunaShaderCompilerCreationInfo shaderCompilerCreationInfo = {
			.localIncludeCallback = LocalIncludeCallback,
#ifdef BUILDSTYLE_RELEASE
			.generateDebugInfo = false,
			.stripDebugInfo = true,
#else
			.generateDebugInfo = true,
			.stripDebugInfo = false,
#endif
			.generateNonSemanticDebugInfo = false,
			.optimize = true,
			.validate = true,
		};
		lunaCreateShaderCompiler(&shaderCompilerCreationInfo, &shaderCompiler);
	}
	if (!cacheInitialized)
	{
		ShaderCache_init(shaderCache);
		ShaderCache_init(backupShaderCache);
		cacheInitialized = true;
	}

	ShaderCache_swap(shaderCache, backupShaderCache);
	ShaderCache_clear(shaderCache);
	ShaderCache_init(shaderCache);
	ShaderCache_reserve(shaderCache, ArrayLength(SOURCE_FILES));

	LunaShader shaders[ArrayLength(SOURCE_FILES)] = {0};
	bool shaderCompileStatuses[ArrayLength(SOURCE_FILES)] = {0};
	LunaShaderGlslCompileInfo shaderCompileInfos[ArrayLength(SOURCE_FILES)] = {0};
	for (uint32_t i = 0; i < ArrayLength(SOURCE_FILES); i++)
	{
		VulkanShader *shader = LoadVulkanShader(SOURCE_FILES[i], false);
		if (shader == NULL)
		{
			const char *baseMessage = "Failed to load shader ";
			const size_t logSize = strlen(baseMessage) + strlen(SOURCE_FILES[i]) + 1;
			char *log = malloc(logSize);
			CheckAlloc(log);
			snprintf(log, logSize, "%s%s", baseMessage, SOURCE_FILES[i]);
			log[logSize - 1] = '\0';
			ShowWarning("Loading shaders failed", log);
			ShaderCache_swap(backupShaderCache, shaderCache);
			return false;
		}
		// Safe to discard the return since it will literally always either terminate or return VK_SUCCESS
		(void)lunaCreateShaderFromSource(device, &shader->source, NULL, &shader->shader);
		shaders[i] = shader->shader;
		shaderCompileInfos[i].compiler = shaderCompiler;
		shaderCompileInfos[i].preamble = preambleDefines;
		shaderCompileInfos[i].successfullyCompiled = &shaderCompileStatuses[i];
	}

	// TODO: Threading
	if (!lunaCompileShaders(device, ArrayLength(SOURCE_FILES), shaders, shaderCompileInfos, 1))
	{
		size_t logSize = 1;
		for (uint32_t i = 0; i < ArrayLength(SOURCE_FILES); i++)
		{
			if (shaderCompileStatuses[i] == false)
			{
				// TODO: This has a race condition where if a different thread recompiles this shader we can have a different log.
				//  I've attempted to prevent this being able to write past the end of the log, but it could still lead to garbage being shown for the message
				logSize += strlen(SOURCE_FILES[i]) +
						   strlen(lunaShaderCompileLog(shaders[i])) +
						   3; // +3 for ": " and '\n'
			}
		}

		char *log = malloc(logSize);
		CheckAlloc(log);

		char *head = log;
		for (uint32_t i = 0; i < ArrayLength(SOURCE_FILES); i++)
		{
			if (shaderCompileStatuses[i] == false)
			{
				head += snprintf(head,
								 logSize - (head - log),
								 "%s: %s\n",
								 SOURCE_FILES[i],
								 lunaShaderCompileLog(shaders[i]));
			}
			if ((head - log) >= (ptrdiff_t)logSize)
			{
				break;
			}
		}
		log[logSize - 1] = '\0';
		ShowWarning("Compiling shaders failed", log);
		ShaderCache_swap(backupShaderCache, shaderCache);
		return false;
	}

	return true;
}

LunaShader GetShader(const char *shaderName)
{
	const VulkanShader *shader = ShaderCache_get(shaderCache, shaderName);
	if (shader == NULL || shader->type == SHADER_TYPE_INCLUDE_ONLY_HEADER)
	{
		return LUNA_NULL_HANDLE;
	}

	return shader->shader;
}
