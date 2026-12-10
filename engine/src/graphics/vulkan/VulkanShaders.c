//
// Created by NBT22 on 12/2/26.
//

#include <assert.h>
#include <engine/assets/AssetReader.h>
#include <engine/assets/ShaderLoader.h>
#include <engine/graphics/vulkan/VulkanHelpers.h>
#include <engine/graphics/vulkan/VulkanShaders.h>
#include <engine/helpers/Macros.h>
#include <engine/structs/Dict.h>
#include <engine/subsystem/Error.h>
#include <luna/luna.h>
#include <luna/lunaShaderCompiler.h>
#include <luna/lunaTypes.h>
#include <SDL3/SDL_stdinc.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
	ShaderType type;
	LunaShaderSource source;
	LunaShaderModule shaderModule;
} VulkanShader;

static void FreeVulkanShader(VulkanShader *shader)
{
	free((char *)shader->source.fileName);
	free((char *)shader->source.code);
	free(shader->source.shaderModuleCreationInfo);
	free(shader->source.log);
	lunaDestroyShaderModule(device, shader->shaderModule);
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
		vulkanShader->source.shaderModuleCreationInfo = calloc(1, sizeof(LunaSpirvShaderModuleCreationInfo));
		CheckAlloc(vulkanShader->source.shaderModuleCreationInfo);
		vulkanShader->source.log = calloc(1, sizeof(const char *));
		CheckAlloc(vulkanShader->source.log);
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

void CompileShaders(void)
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

	ShaderCache_clear(backupShaderCache);
	ShaderCache_init(backupShaderCache);
	ShaderCache_reserve(backupShaderCache, ArrayLength(SOURCE_FILES));
	ShaderCache_swap(shaderCache, backupShaderCache);

	LunaShaderSource lunaShaderSources[ArrayLength(SOURCE_FILES)] = {0};
	for (uint32_t i = 0; i < ArrayLength(SOURCE_FILES); i++)
	{
		const VulkanShader *shader = LoadVulkanShader(SOURCE_FILES[i], false);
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
			return;
		}
		lunaShaderSources[i] = shader->source;
	}

	// TODO: Threading
	if (!lunaCompileShaders(shaderCompiler, ArrayLength(lunaShaderSources), lunaShaderSources, 1))
	{
		size_t logSize = 1;
		for (uint32_t i = 0; i < ArrayLength(lunaShaderSources); i++)
		{
			const LunaShaderSource *source = &lunaShaderSources[i];
			if (source->log && *source->log)
			{
				logSize += strlen(source->fileName) + strlen(*source->log) + 3; // +3 for ": " and '\n'
			}
		}

		char *log = malloc(logSize);
		CheckAlloc(log);

		char *head = log;
		for (uint32_t i = 0; i < ArrayLength(lunaShaderSources); i++)
		{
			const LunaShaderSource *source = &lunaShaderSources[i];
			if (source->log && *source->log)
			{
				head += sprintf(head, "%s: %s\n", source->fileName, *source->log);
			}
		}
		log[logSize - 1] = '\0';
		ShowWarning("Compiling shaders failed", log);
		ShaderCache_swap(backupShaderCache, shaderCache);
	}

	ShaderCache_clear(shaderCache);
	ShaderCache_init(shaderCache);
	ShaderCache_reserve(shaderCache, ArrayLength(SOURCE_FILES));
}

LunaShaderModule GetShaderModule(const char *shaderName)
{
	VulkanShader *shader = LoadVulkanShader(shaderName, false);
	if (shader == NULL || shader->type == SHADER_TYPE_INCLUDE_ONLY_HEADER)
	{
		return LUNA_NULL_HANDLE;
	}

	if (shader->source.shaderModuleCreationInfo)
	{
		if (shader->source.shaderModuleCreationInfo->size == 0)
		{
			if (!lunaCompileShader(shaderCompiler, &shader->source))
			{
				const size_t logSize = strlen(shader->source.fileName) +
									   strlen(*shader->source.log) +
									   4; // +4 for ": ", '\n', and null
				char *log = malloc(logSize);
				CheckAlloc(log);
				if (shader->source.log && *shader->source.log)
				{
					sprintf(log, "%s: %s\n", shader->source.fileName, *shader->source.log);
				}
				log[logSize - 1] = '\0';
				ShowWarning("Compiling shaders failed", log);
				ShaderCache_swap(backupShaderCache, shaderCache);
				return LUNA_NULL_HANDLE;
			}
		}
		const LunaShaderModuleCreationInfo shaderModuleCreationInfo = {
			.creationInfoType = LUNA_SHADER_MODULE_CREATION_INFO_TYPE_SPIRV,
			.creationInfoUnion.spirv = *shader->source.shaderModuleCreationInfo,
		};
		lunaCreateShaderModule(device, &shaderModuleCreationInfo, &shader->shaderModule);
		free(shader->source.shaderModuleCreationInfo);
		shader->source.shaderModuleCreationInfo = NULL;
	}

	return shader->shaderModule;
}
