//
// Created by droc101 on 7/24/25.
//

#include <engine/assets/AssetReader.h>
#include <engine/assets/DataReader.h>
#include <engine/assets/ShaderLoader.h>
#include <engine/structs/Asset.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Logging.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

Shader *LoadShader(const char *asset)
{
	Asset *assetData = LoadAsset(asset, false, true);
	if (assetData == NULL)
	{
		LogError("Failed to load shader from asset, asset was NULL!\n");
		return NULL;
	}
	if (assetData->typeVersion != SHADER_ASSET_VERSION)
	{
		LogError("Failed to load shader from asset due to version mismatch (got %d, expected %d)\n",
				 assetData->typeVersion,
				 SHADER_ASSET_VERSION);
		return NULL;
	}
	Shader *shader = malloc(sizeof(Shader));
	CheckAlloc(shader);
	DataReader *reader = CreateDataReaderFromAsset(assetData);
	size_t bytesRemaining = assetData->size;
	EXPECT_BYTES(1, bytesRemaining);
	shader->type = ReadUint8(reader);
	shader->code = ReadStringSafe(reader, &bytesRemaining);

	EXPECT_EOF_BYTES(bytesRemaining);
	DestroyDataReader(reader);
	FreeAsset(assetData);

	return shader;
}

void FreeShader(Shader *shader)
{
	free((char *)shader->code);
	free(shader);
}
