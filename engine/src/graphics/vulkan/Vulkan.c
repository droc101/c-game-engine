//
// Created by Noah on 7/5/2024.
//

#include <assert.h>
#include <cglm/cglm.h>
#include <cglm/clipspace/ortho_lh_zo.h>
#include <cglm/clipspace/persp_lh_zo.h>
#include <cglm/clipspace/view_lh_zo.h>
#include <cglm/handed/euler_to_quat_lh.h>
#include <cglm/types.h>
#include <engine/assets/AssetReader.h>
#include <engine/assets/ModelLoader.h>
#include <engine/assets/TextureLoader.h>
#include <engine/graphics/Drawing.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/graphics/vulkan/Vulkan.h>
#include <engine/graphics/vulkan/VulkanActors.h>
#include <engine/graphics/vulkan/VulkanDebug.h>
#include <engine/graphics/vulkan/VulkanHelpers.h>
#include <engine/graphics/vulkan/VulkanInternal.h>
#include <engine/graphics/vulkan/VulkanModel.h>
#include <engine/graphics/vulkan/VulkanRayTracing.h>
#include <engine/graphics/vulkan/VulkanShaders.h>
#include <engine/helpers/AllocHelpers.h>
#include <engine/helpers/Macros.h>
#include <engine/helpers/MathEx.h>
#include <engine/physics/Physics.h>
#include <engine/physics/PlayerPhysics.h>
#include <engine/structs/Camera.h>
#include <engine/structs/Color.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/Light.h>
#include <engine/structs/List.h>
#include <engine/structs/Map.h>
#include <engine/structs/Options.h>
#include <engine/structs/Vector2.h>
#include <engine/structs/Viewmodel.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Logging.h>
#include <float.h>
#include <joltc/joltc.h>
#include <joltc/Math/Quat.h>
#include <joltc/Math/RMat44.h>
#include <joltc/Math/Vector3.h>
#include <joltc/Physics/Body/BodyID.h>
#include <joltc/Physics/Body/BodyInterface.h>
#include <luna/luna.h>
#include <luna/lunaBuffer.h>
#include <luna/lunaCommandBuffer.h>
#include <luna/lunaDevice.h>
#include <luna/lunaDrawing.h>
#include <luna/lunaImage.h>
#include <luna/lunaInstance.h>
#include <luna/lunaTypes.h>
#include <math.h>
#include <SDL3/SDL_video.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <volk.h>
#include <vulkan/vulkan_core.h>

#ifdef JPH_DEBUG_RENDERER
#include <engine/graphics/vulkan/VulkanResources.h>
#endif

static const Map *loadedMap;
static LunaImage lightmap = LUNA_NULL_HANDLE;
static size_t skyModelIndexCount;
static bool renderPassStarted;

static inline Map *GetMap()
{
	Map *map = GetState()->map;
	if (map != loadedMap)
	{
		VK_LoadMap(map);
	}
	return map;
}

static inline void LoadSky(const ModelDefinition *model)
{
	VK_BeginDebugLabel("Loading sky");

	if (model->skinCount > 1)
	{
		LogWarning("Discarding %d extra skins from sky model!\n", model->skinCount - 1);
	}
	if (model->materialCount > 1)
	{
		LogWarning("Discarding %d extra materials from sky model!\n", model->materialCount - 1);
	}
	if (model->materials->shader != SHADER_SKY)
	{
		LogWarning("Ignoring incorrect material shader type on sky model!\n");
	}
	if (model->lodCount > 1)
	{
		LogWarning("Discarding %d extra lods from sky model!\n", model->lodCount - 1);
	}

	const ModelLod *lod = model->lods;

	assert(lunaGetBufferSize(buffers.sky.vertices) == sizeof(SkyVertex) * lod->vertexCount);
	SkyVertex *vertices = malloc(lunaGetBufferSize(buffers.sky.vertices));
	CheckAlloc(vertices);
	for (size_t i = 0; i < lod->vertexCount; i++)
	{
		vertices[i].position = lod->vertexData[i].position;
		vertices[i].uv = lod->vertexData[i].uv;
	}
	const LunaBufferWriteInfo vertexBufferWriteInfo = {
		.size = sizeof(SkyVertex) * lod->vertexCount,
		.data = vertices,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.sky.vertices, &vertexBufferWriteInfo),
			   "Failed to write sky model vertex data to buffer!");

	free(vertices);

	skyModelIndexCount = lod->components->indexCount;
	assert(lunaGetBufferSize(buffers.sky.indices) == sizeof(uint32_t) * skyModelIndexCount);
	const LunaBufferWriteInfo indexBufferWriteInfo = {
		.size = sizeof(uint32_t) * skyModelIndexCount,
		.data = lod->components->indices,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_INDEX_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.sky.indices, &indexBufferWriteInfo),
			   "Failed to write sky model index data to buffer!");

	VK_EndDebugLabel();
}

static inline void CreateMapModelDrawInfos(const bool opaque,
										   MapModelsBuffer *buffer,
										   const size_t shadedDrawInfoBufferSize,
										   const size_t unshadedDrawInfoBufferSize)
{
	for (size_t i = 0; i < frustumCount; i++)
	{
		LunaBuffer *shadedDrawInfo = (LunaBuffer *)&ListGetPointer(buffer->shadedDrawInfo, i);
		LunaBuffer *unshadedDrawInfo = (LunaBuffer *)&ListGetPointer(buffer->unshadedDrawInfo, i);
		VulkanTest(lunaResizeBuffer(device, shadedDrawInfo, shadedDrawInfoBufferSize + sizeof(uint32_t)),
				   "Failed to resize map shaded draw info buffer!");
		VulkanTest(lunaResizeBuffer(device, unshadedDrawInfo, unshadedDrawInfoBufferSize + sizeof(uint32_t)),
				   "Failed to resize map unshaded draw info buffer!");
		const uint32_t shadedIndex = PER_FRUSTUM_BUFFER_COUNT * i +
									 (opaque ? PER_FRUSTUM_BUFFER_OPAQUE_MAP_DRAW_INFO_OFFSET
											 : PER_FRUSTUM_BUFFER_MAP_DRAW_INFO_OFFSET);
		ListSet(perFrustumBuffersHandles, shadedIndex, *shadedDrawInfo);
		ListSet(perFrustumBuffersHandles, shadedIndex + 1, *unshadedDrawInfo);

		if (opaque)
		{
			frustumCullingDatas[i]
					.shadedOpaqueMapModelsCullingInfo = lunaGetBufferDeviceAddress(device, buffer->shadedCullingInfo);
			frustumCullingDatas[i]
					.shadedOpaqueMapModelsUnculledDrawInfo = lunaGetBufferDeviceAddress(device,
																						buffer->unculledShadedDrawInfo);
			frustumCullingDatas[i].shadedOpaqueMapModelsOutputDrawInfo = lunaGetBufferDeviceAddress(device,
																									*shadedDrawInfo);

			frustumCullingDatas[i]
					.unshadedOpaqueMapModelsCullingInfo = lunaGetBufferDeviceAddress(device,
																					 buffer->unshadedCullingInfo);
			frustumCullingDatas[i].unshadedOpaqueMapModelsUnculledDrawInfo = lunaGetBufferDeviceAddress(
					device,
					buffer->unculledUnshadedDrawInfo);
			frustumCullingDatas[i]
					.unshadedOpaqueMapModelsOutputDrawInfo = lunaGetBufferDeviceAddress(device, *unshadedDrawInfo);
		} else
		{
			frustumCullingDatas[i].shadedMapModelsCullingInfo = lunaGetBufferDeviceAddress(device,
																						   buffer->shadedCullingInfo);
			frustumCullingDatas[i]
					.shadedMapModelsUnculledDrawInfo = lunaGetBufferDeviceAddress(device,
																				  buffer->unculledShadedDrawInfo);
			frustumCullingDatas[i].shadedMapModelsOutputDrawInfo = lunaGetBufferDeviceAddress(device, *shadedDrawInfo);

			frustumCullingDatas[i]
					.unshadedMapModelsCullingInfo = lunaGetBufferDeviceAddress(device, buffer->unshadedCullingInfo);
			frustumCullingDatas[i]
					.unshadedMapModelsUnculledDrawInfo = lunaGetBufferDeviceAddress(device,
																					buffer->unculledUnshadedDrawInfo);
			frustumCullingDatas[i].unshadedMapModelsOutputDrawInfo = lunaGetBufferDeviceAddress(device,
																								*unshadedDrawInfo);
		}
	}
}

static inline void LoadMapModelsToBuffer(const size_t modelCount,
										 const MapModel *models,
										 const bool opaque,
										 MapModelsBuffer *buffer)
{
	VK_BeginDebugLabel("Loading map models");

	uint32_t totalVertexCount = 0;
	uint32_t totalIndexCount = 0;
	uint32_t totalMaterialCount = 0;
	uint32_t shadedMaterialCount = 0;
	uint32_t unshadedMaterialCount = 0;
	for (size_t i = 0; i < modelCount; i++)
	{
		const MapModel *model = models + i;
		if (LoadImage(model->material->texture)->opaque != opaque)
		{
			continue;
		}
		totalVertexCount += model->vertexCount;
		totalIndexCount += model->indexCount;
		totalMaterialCount++;
		const ModelShader shader = model->material->shader;
		switch (shader)
		{
			case SHADER_SHADED:
				shadedMaterialCount++;
				break;
			case SHADER_UNSHADED:
				unshadedMaterialCount++;
				break;
			default:;
		}
	}
	maximumCulledInstanceCount = max(maximumCulledInstanceCount, shadedMaterialCount);
	maximumCulledInstanceCount = max(maximumCulledInstanceCount, unshadedMaterialCount);

	const size_t vertexBufferSize = totalVertexCount * sizeof(MapVertex);
	VulkanTest(lunaResizeBuffer(device, &buffer->vertices, vertexBufferSize), "Failed to resize map vertex buffer!");
	const size_t indexBufferSize = totalIndexCount * sizeof(uint32_t);
	VulkanTest(lunaResizeBuffer(device, &buffer->indices, indexBufferSize), "Failed to resize map index buffer!");
	const size_t instanceDataBufferSize = totalMaterialCount * sizeof(MapInstanceData);
	VulkanTest(lunaResizeBuffer(device, &buffer->instanceData, instanceDataBufferSize),
			   "Failed to resize map instance data buffer!");

	const size_t shadedDrawInfoBufferSize = shadedMaterialCount * sizeof(VkDrawIndexedIndirectCommand);
	const size_t unshadedDrawInfoBufferSize = unshadedMaterialCount * sizeof(VkDrawIndexedIndirectCommand);
	VulkanTest(lunaResizeBuffer(device, &buffer->unculledShadedDrawInfo, shadedDrawInfoBufferSize),
			   "Failed to resize unculled map shaded draw info buffer!");
	VulkanTest(lunaResizeBuffer(device, &buffer->unculledUnshadedDrawInfo, unshadedDrawInfoBufferSize),
			   "Failed to resize unculled map unshaded draw info buffer!");
	const size_t shadedCullingInfoBufferSize = sizeof(uint32_t) + shadedMaterialCount * sizeof(CullingInfo);
	VulkanTest(lunaResizeBuffer(device, &buffer->shadedCullingInfo, shadedCullingInfoBufferSize),
			   "Failed to resize map shaded culling info buffer!");
	const size_t unshadedCullingInfoBufferSize = sizeof(uint32_t) + unshadedMaterialCount * sizeof(CullingInfo);
	VulkanTest(lunaResizeBuffer(device, &buffer->unshadedCullingInfo, unshadedCullingInfoBufferSize),
			   "Failed to resize map unshaded culling info buffer!");
	CreateMapModelDrawInfos(opaque, buffer, shadedDrawInfoBufferSize, unshadedDrawInfoBufferSize);

	size_t index = 0;
	VkDeviceSize vertexOffset = 0;
	VkDeviceSize indexOffset = 0;
	size_t shadedMaterialIndex = 0;
	size_t unshadedMaterialIndex = 0;
	MapVertex *vertices = malloc(vertexBufferSize);
	CheckAlloc(vertices);
	uint32_t *indices = malloc(indexBufferSize);
	CheckAlloc(indices);
	MapInstanceData *instanceData = malloc(instanceDataBufferSize);
	CheckAlloc(instanceData);
	VkDrawIndexedIndirectCommand *shadedDrawInfo = malloc(shadedDrawInfoBufferSize);
	CheckAlloc(shadedDrawInfo);
	VkDrawIndexedIndirectCommand *unshadedDrawInfo = malloc(unshadedDrawInfoBufferSize);
	CheckAlloc(unshadedDrawInfo);
	CullingInfo *shadedCullingInfo = malloc(shadedCullingInfoBufferSize);
	CheckAlloc(shadedCullingInfo);
	CullingInfo *unshadedCullingInfo = malloc(unshadedCullingInfoBufferSize);
	CheckAlloc(unshadedCullingInfo);
	for (size_t i = 0; i < modelCount; i++)
	{
		const MapModel *model = models + i;
		if (LoadImage(model->material->texture)->opaque != opaque)
		{
			continue;
		}
		switch (model->material->shader)
		{
			case SHADER_SHADED:
				shadedDrawInfo[shadedMaterialIndex].indexCount = model->indexCount;
				shadedDrawInfo[shadedMaterialIndex].instanceCount = 1;
				shadedDrawInfo[shadedMaterialIndex].firstIndex = indexOffset;
				shadedDrawInfo[shadedMaterialIndex].vertexOffset = (int32_t)vertexOffset;
				shadedDrawInfo[shadedMaterialIndex].firstInstance = index;
				shadedCullingInfo[shadedMaterialIndex].position = model->center;
				shadedCullingInfo[shadedMaterialIndex].radius = Vector3_Length(&model->halfExtent);
				shadedCullingInfo[shadedMaterialIndex].castsShadows = model->material->castsShadows;
				shadedMaterialIndex++;
				break;
			case SHADER_UNSHADED:
				unshadedDrawInfo[unshadedMaterialIndex].indexCount = model->indexCount;
				unshadedDrawInfo[unshadedMaterialIndex].instanceCount = 1;
				unshadedDrawInfo[unshadedMaterialIndex].firstIndex = indexOffset;
				unshadedDrawInfo[unshadedMaterialIndex].vertexOffset = (int32_t)vertexOffset;
				unshadedDrawInfo[unshadedMaterialIndex].firstInstance = index;
				unshadedCullingInfo[unshadedMaterialIndex].position = model->center;
				unshadedCullingInfo[unshadedMaterialIndex].radius = Vector3_Length(&model->halfExtent);
				unshadedCullingInfo[unshadedMaterialIndex].castsShadows = model->material->castsShadows;
				unshadedMaterialIndex++;
				break;
			default:
				continue;
		}
		memcpy(vertices + vertexOffset, model->vertices, model->vertexCount * sizeof(MapVertex));
		memcpy(indices + indexOffset, model->indices, model->indexCount * sizeof(uint32_t));
		instanceData[index].textureIndex = TextureIndex(model->material->texture);
		instanceData[index].vertexBuffer = lunaGetBufferDeviceAddress(device, buffer->vertices);
		instanceData[index].indexBuffer = lunaGetBufferDeviceAddress(device, buffer->indices);

		vertexOffset += model->vertexCount;
		indexOffset += model->indexCount;
		index++;
	}

	const LunaBufferWriteInfo vertexBufferWriteInfo = {
		.size = vertexBufferSize,
		.data = vertices,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffer->vertices, &vertexBufferWriteInfo),
			   "Failed to write data to map vertex buffer!");
	const LunaBufferWriteInfo indexBufferWriteInfo = {
		.size = indexBufferSize,
		.data = indices,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_INDEX_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffer->indices, &indexBufferWriteInfo),
			   "Failed to write data to map index buffer!");
	const LunaBufferWriteInfo instanceDataBufferWriteInfo = {
		.size = instanceDataBufferSize,
		.data = instanceData,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffer->instanceData, &instanceDataBufferWriteInfo),
			   "Failed to write data to map per-material data buffer!");
	const LunaBufferWriteInfo shadedDrawInfoBufferWriteInfo = {
		.size = shadedDrawInfoBufferSize,
		.data = shadedDrawInfo,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_INDIRECT_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffer->unculledShadedDrawInfo,
									 &shadedDrawInfoBufferWriteInfo),
			   "Failed to write data to unculled map shaded draw info buffer!");
	const LunaBufferWriteInfo unshadedDrawInfoBufferWriteInfo = {
		.size = unshadedDrawInfoBufferSize,
		.data = unshadedDrawInfo,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_INDIRECT_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffer->unculledUnshadedDrawInfo,
									 &unshadedDrawInfoBufferWriteInfo),
			   "Failed to write data to unculled map unshaded draw info buffer!");
	VulkanTest(lunaWriteUintToBuffer(device, commandBuffer, buffer->shadedCullingInfo, 0, shadedMaterialCount),
			   "Failed to write map shaded culling info count to buffer!");
	const LunaBufferWriteInfo shadedCullingInfoBufferWriteInfo = {
		.size = shadedMaterialCount * sizeof(CullingInfo),
		.data = shadedCullingInfo,
		.offset = sizeof(uint32_t),
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffer->shadedCullingInfo,
									 &shadedCullingInfoBufferWriteInfo),
			   "Failed to write data to map shaded culling info buffer!");
	VulkanTest(lunaWriteUintToBuffer(device, commandBuffer, buffer->unshadedCullingInfo, 0, unshadedMaterialCount),
			   "Failed to write map unshaded culling info count to buffer!");
	const LunaBufferWriteInfo unshadedCullingInfoBufferWriteInfo = {
		.size = unshadedMaterialCount * sizeof(CullingInfo),
		.data = unshadedCullingInfo,
		.offset = sizeof(uint32_t),
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffer->unshadedCullingInfo,
									 &unshadedCullingInfoBufferWriteInfo),
			   "Failed to write data to map unshaded culling info buffer!");

	free(vertices);
	free(indices);
	free(instanceData);
	free(shadedDrawInfo);
	free(unshadedDrawInfo);
	free(shadedCullingInfo);
	free(unshadedCullingInfo);

	UpdateInstanceDatasUniform();
	WriteFrustumCullingDatasBuffer();

	const LunaMultiBufferMemoryBarrier perFrustumBuffesBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
		.sourceAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
		.bufferCount = perFrustumBuffersHandles.length,
		.buffers = (LunaBuffer *)perFrustumBuffersHandles.data->pointerData,
	};
	const LunaMultiBufferMemoryBarrier cullingInfoBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
		.sourceAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
		.bufferCount = 2,
		.buffers = (LunaBuffer[]){buffer->shadedCullingInfo, buffer->unshadedCullingInfo},
	};
	const LunaDependencyInfo dependencyInfo = {
		.multiBufferMemoryBarrierCount = 2,
		.multiBufferMemoryBarriers = (LunaMultiBufferMemoryBarrier[]){perFrustumBuffesBarrier, cullingInfoBarrier},
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &dependencyInfo),
			   "Failed to insert pipeline barrier after writing map data!");

	VK_EndDebugLabel();
}

static inline void UpdateMapInstanceData(const Map *map, const bool opaque, const MapModelsBuffer *buffer)
{
	VK_BeginDebugLabel("Updating map instance data");

	MapInstanceData *instanceData = malloc(lunaGetBufferSize(buffer->instanceData));
	CheckAlloc(instanceData);
	size_t materialIndex = 0;
	for (size_t i = 0; i < map->modelCount; i++)
	{
		const MapModel *model = &map->models[i];
		if (LoadImage(model->material->texture)->opaque != opaque)
		{
			continue;
		}
		instanceData[materialIndex].textureIndex = TextureIndex(model->material->texture);
		instanceData[materialIndex].vertexBuffer = lunaGetBufferDeviceAddress(device, buffer->vertices);
		instanceData[materialIndex].indexBuffer = lunaGetBufferDeviceAddress(device, buffer->indices);
		materialIndex++;
	}
	const LunaBufferWriteInfo instanceDataBufferWriteInfo = {
		.size = lunaGetBufferSize(buffer->instanceData),
		.data = instanceData,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffer->instanceData, &instanceDataBufferWriteInfo),
			   "Failed to update map instance data buffer!");
	free(instanceData);

	UpdateInstanceDatasUniform();

	VK_EndDebugLabel();
}

static inline void LoadLightmap(const Map *map)
{
	VK_BeginDebugLabel("Loading lightmap");

	if (lightmap != LUNA_NULL_HANDLE)
	{
		lunaDestroyImage(device, lightmap);
		lightmap = LUNA_NULL_HANDLE;
	}
	const VkPipelineStageFlags2 waitStage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	const LunaCommandBufferSubmitInfo submitInfo = {
		.queue = queue,
		.waitSemaphoreCount = 1,
		.waitSemaphores = &semaphore,
		.waitDstStageMasks = &waitStage,
		.signalSemaphoreCount = 1,
		.signalSemaphores = &semaphore,
	};
	const LunaImageCreationInfo imageCreationInfo = {
		.format = VK_FORMAT_R16G16B16A16_SFLOAT,
		.width = map->lightmapWidth,
		.height = map->lightmapHeight,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.usage = VK_IMAGE_USAGE_SAMPLED_BIT,
		.queueFamilyIndexCount = 1,
		.queueFamilyIndices = &queueFamilyIndex,
		.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		.writeInfo.bytes = map->lightmapWidth * map->lightmapHeight * sizeof(_Float16) * 4,
		.writeInfo.pixels = ShadowMapsEnabled() ? map->indirectLightmapPixels : map->lightmapPixels,
		.writeInfo.sourceStageMask = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
		.writeInfo.destinationStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
		.writeInfo.destinationAccessMask = VK_ACCESS_SHADER_READ_BIT,
		.writeInfo.submitInfo = &submitInfo,
		.sampler = textureSamplers.linearNoRepeatNoAnisotropy,
	};
	VulkanTest(lunaCreateImage(device, secondaryCommandBuffer, &imageCreationInfo, &lightmap),
			   "Failed to create texture!");

	const LunaDescriptorImageInfo imageInfo = {
		.image = lightmap,
		.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
	};
	const LunaWriteDescriptorSet writeDescriptor = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Lightmap",
		.descriptorCount = 1,
		.imageInfos = &imageInfo,
	};
	lunaWriteDescriptorSets(device, 1, &writeDescriptor);

	VK_EndDebugLabel();
}

static inline float GetMaxLightDistance(const Light *light)
{
	if (light->type == LIGHT_TYPE_DIRECTIONAL)
	{
		return 0;
	}

	const float a = light->quadraticAttenuation;
	const float b = light->attenuationMultiplier * light->linearAttenuation;
	const float c = -light->attenuationMultiplier *
					light->attenuationMultiplier *
					(light->brightness * 256 - light->constantAttenuation);
	if (a == 0)
	{
		return b == 0 ? FLT_MAX : -c / b;
	}
	const float val = b * b - 4 * a * c;
	if (val <= 0)
	{
		return 0;
	}
	return (sqrtf(val) - b) / (2 * a);
}

static inline void CreatePerFrustumBuffers()
{
	for (uint32_t i = 0; i < perFrustumBuffersHandles.length; i++)
	{
		lunaDestroyBuffer((LunaBuffer)ListGetPointer(perFrustumBuffersHandles, i));
	}

	ListFree(perFrustumBuffersHandles);
	ListInit(perFrustumBuffersHandles, LIST_POINTER);

	const LunaBufferCreationInfo bufferCreationInfo = {
		.memoryType = LUNA_MEMORY_TYPE_DEVICE_LOCAL,
		.additionalUsageFlags = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
	};
	const LunaBufferCreationInfo actorWallDrawInfoBufferCreationInfo = {
		.size = sizeof(VkDrawIndirectCommand),
		.memoryType = LUNA_MEMORY_TYPE_DEVICE_LOCAL,
		.additionalUsageFlags = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
	};
	List *drawInfoBufferLists[] = {
		&buffers.actorModels.shadedDrawInfo,
		&buffers.actorModels.unshadedDrawInfo,
		&buffers.actorWalls.shadedDrawInfo,
		&buffers.actorWalls.unshadedDrawInfo,
		&buffers.opaqueMap.shadedDrawInfo,
		&buffers.opaqueMap.unshadedDrawInfo,
		&buffers.map.shadedDrawInfo,
		&buffers.map.unshadedDrawInfo,
	};
	List *instanceIndicesLists[] = {
		&buffers.actorModels.shadedInstanceIndices,
		&buffers.actorModels.unshadedInstanceIndices,
		&buffers.actorWalls.shadedInstanceIndices,
		&buffers.actorWalls.unshadedInstanceIndices,
	};
	for (size_t j = 0; j < ArrayLength(drawInfoBufferLists); j++)
	{
		ListFree(*drawInfoBufferLists[j]);
		ListInit(*drawInfoBufferLists[j], LIST_POINTER);
	}
	for (size_t j = 0; j < ArrayLength(instanceIndicesLists); j++)
	{
		ListFree(*instanceIndicesLists[j]);
		ListInit(*instanceIndicesLists[j], LIST_POINTER);
	}
	for (uint32_t i = 0; i < frustumCount; i++)
	{
		for (size_t j = 0; j < ArrayLength(drawInfoBufferLists); j++)
		{
			List *list = drawInfoBufferLists[j];
			LunaBuffer *buffer = ListAdd(*list, LUNA_NULL_HANDLE);
			if (list == &buffers.actorWalls.shadedDrawInfo || list == &buffers.actorWalls.unshadedDrawInfo)
			{
				VulkanTest(lunaCreateBuffer(device, &actorWallDrawInfoBufferCreationInfo, buffer),
						   "Failed to create draw info buffer!");

			} else
			{
				VulkanTest(lunaCreateBuffer(device, &bufferCreationInfo, buffer), "Failed to create draw info buffer!");
			}
			ListAdd(perFrustumBuffersHandles, *buffer);
		}
		for (size_t j = 0; j < ArrayLength(instanceIndicesLists); j++)
		{
			LunaBuffer *buffer = ListAdd(*(instanceIndicesLists[j]), LUNA_NULL_HANDLE);
			VulkanTest(lunaCreateBuffer(device, &bufferCreationInfo, buffer),
					   "Failed to create instance indices buffer!");
			ListAdd(perFrustumBuffersHandles, *buffer);
		}
	}

	allocatedBufferCount = 0;
}

static inline void LoadLight(Light *light,
							 const uint32_t lightIndex,
							 uint32_t *const frustumIndex,
							 uint32_t *const shadowMapIndex,
							 const JPH_BodyID parent)
{
	static const float LIGHT_NEAR_PLANE = 0.01f;
	const bool hasParent = parent != JPH_BodyId_InvalidBodyID;

	VulkanLight *vulkanLight = &lights[lightIndex];
	vulkanLight->type = light->type;
	vulkanLight->color.x = light->color.r;
	vulkanLight->color.y = light->color.g;
	vulkanLight->color.z = light->color.b;
	vulkanLight->brightness = light->brightness;
	vulkanLight->constantAttenuation = light->constantAttenuation;
	vulkanLight->linearAttenuation = light->linearAttenuation;
	vulkanLight->quadraticAttenuation = light->quadraticAttenuation;
	vulkanLight->attenuationMultiplier = light->attenuationMultiplier;
	if (light->type == LIGHT_TYPE_SPOT)
	{
		vulkanLight->brightSin = fabsf(sinf(glm_rad(light->brightAngle)));
		vulkanLight->fadingSin = fabsf(sinf(glm_rad(light->fadingAngle)));
		vulkanLight->fadingCos = fabsf(cosf(glm_rad(light->fadingAngle)));
	}
	vulkanLight->maxDistance = GetMaxLightDistance(light);
	vulkanLight->cookieTextureIndex = (light->cookie == NULL || light->cookie[0] == '\0')
											  ? 0
											  : TextureIndex(light->cookie) + 1;
	vulkanLight->frustumShadowMaps = lunaGetBufferDeviceAddress(device, buffers.frustumShadowMaps) +
									 sizeof(FrustumShadowMap) * (*frustumIndex);

	versor rotationQuat;
	if (hasParent)
	{
		JPH_Quat joltRotationQuat;
		JPH_Quat_FromEulerAngles(&light->rotation, &joltRotationQuat);
		if (parent == playerBodyId)
		{
			Vector3_Add(&loadedMap->player.playerCamera.transform.position, &light->position, &vulkanLight->position);
			JPH_Quat_Multiply(&joltRotationQuat, &loadedMap->player.playerCamera.transform.rotation, &joltRotationQuat);
		} else
		{
			JPH_Quat parentRotationQuat;
			JPH_BodyInterface_GetPositionAndRotation(JPH_PhysicsSystem_GetBodyInterface(GetState()->map->physicsSystem),
													 parent,
													 &vulkanLight->position,
													 &parentRotationQuat);
			Vector3_Add(&vulkanLight->position, &light->position, &vulkanLight->position);
			JPH_Quat_Multiply(&joltRotationQuat, &parentRotationQuat, &joltRotationQuat);
		}
		JPH_Quat_Rotate(&joltRotationQuat, &Vector3_AxisZ, &vulkanLight->negativeForwardDirection);
		QUAT_TO_VERSOR(joltRotationQuat, rotationQuat);
		versor rotationOffset;
		glm_quatv(rotationOffset, GLM_PIf, GLM_XUP);
		glm_quat_mul(rotationQuat, rotationOffset, rotationQuat);
	} else
	{
		const Vector3 rotation = {
			.x = glm_rad(light->rotation.x) + PIf,
			.y = glm_rad(light->rotation.y),
			.z = glm_rad(light->rotation.z),
		};
		vulkanLight->position = light->position;

		const float cx = -cosf(rotation.x);
		vulkanLight->negativeForwardDirection.x = sinf(rotation.y) * cx;
		vulkanLight->negativeForwardDirection.y = sinf(rotation.x);
		vulkanLight->negativeForwardDirection.z = cosf(rotation.y) * cx;
		Vector3_Normalized(&vulkanLight->negativeForwardDirection, &vulkanLight->negativeForwardDirection);

		glm_euler_zyx_quat_lh(VECTOR3_TO_VEC3(rotation), rotationQuat);
	}

	switch (vulkanLight->type)
	{
		case LIGHT_TYPE_SPOT:
		{
			if (shadowMapIndex)
			{
				vulkanLight->shadowMapIndex = (*shadowMapIndex)++;
			}
			glm_quat_look(VECTOR3_TO_VEC3(vulkanLight->position),
						  rotationQuat,
						  frustumCullingDatas[*frustumIndex].viewMatrix);
			mat4 projectionMatrix;
			glm_perspective_lh_zo(glm_rad(2 * light->fadingAngle),
								  1,
								  vulkanLight->maxDistance,
								  LIGHT_NEAR_PLANE,
								  projectionMatrix);
			glm_mat4_mul(projectionMatrix, frustumCullingDatas[*frustumIndex].viewMatrix, vulkanLight->transformMatrix);

			frustumCullingDatas[*frustumIndex].nearPlane = LIGHT_NEAR_PLANE;
			frustumCullingDatas[*frustumIndex].farPlane = vulkanLight->maxDistance;
			frustumCullingDatas[*frustumIndex].frustumPlanes[1] = 1 / Vector2Length(v2(projectionMatrix[0][0], 1));
			frustumCullingDatas[*frustumIndex].frustumPlanes[3] = 1 / Vector2Length(v2(projectionMatrix[1][1], 1));
			frustumCullingDatas[*frustumIndex].frustumPlanes[0] = projectionMatrix[0][0] *
																  frustumCullingDatas[*frustumIndex].frustumPlanes[1];
			frustumCullingDatas[*frustumIndex].frustumPlanes[2] = projectionMatrix[1][1] *
																  frustumCullingDatas[*frustumIndex].frustumPlanes[3];
			(*frustumIndex)++;
		}
		break;
		case LIGHT_TYPE_POINT:
		{
			if (shadowMapIndex)
			{
				vulkanLight->shadowMapIndex = *shadowMapIndex;
				*shadowMapIndex += 6;
			}
			glm_perspective_lh_zo(glm_rad(90),
								  1,
								  vulkanLight->maxDistance,
								  LIGHT_NEAR_PLANE,
								  vulkanLight->transformMatrix);

			mat3 transforms[6] = {
				{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
				{{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}},
				{{-1, 0, 0}, {0, 0, -1}, {0, -1, 0}},
				{{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
				{{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
				{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
			};
			vec3 negativeLightPosition = {
				-vulkanLight->position.x,
				-vulkanLight->position.y,
				-vulkanLight->position.z,
			};
			for (uint32_t j = 0; j < 6; j++)
			{
				glm_mat4_identity(frustumCullingDatas[*frustumIndex].viewMatrix);
				glm_mat4_ins3(transforms[j], frustumCullingDatas[*frustumIndex].viewMatrix);
				glm_translate(frustumCullingDatas[*frustumIndex].viewMatrix, negativeLightPosition);

				frustumCullingDatas[*frustumIndex].nearPlane = LIGHT_NEAR_PLANE;
				frustumCullingDatas[*frustumIndex].farPlane = vulkanLight->maxDistance;
				frustumCullingDatas[*frustumIndex]
						.frustumPlanes[1] = 1 / Vector2Length(v2(vulkanLight->transformMatrix[0][0], 1));
				frustumCullingDatas[*frustumIndex]
						.frustumPlanes[3] = 1 / Vector2Length(v2(vulkanLight->transformMatrix[1][1], 1));
				frustumCullingDatas[*frustumIndex].frustumPlanes[0] = vulkanLight->transformMatrix[0][0] *
																	  frustumCullingDatas[*frustumIndex]
																			  .frustumPlanes[1];
				frustumCullingDatas[*frustumIndex].frustumPlanes[2] = vulkanLight->transformMatrix[1][1] *
																	  frustumCullingDatas[*frustumIndex]
																			  .frustumPlanes[3];
				(*frustumIndex)++;
			}
		}
		break;
		case LIGHT_TYPE_DIRECTIONAL:
			directionalLight = vulkanLight;
			directionalLight->frustumShadowMaps = lunaGetBufferDeviceAddress(device, buffers.frustumShadowMaps) +
												  sizeof(FrustumShadowMap);
			break;
		default:
			return;
	}
}

static inline void LoadLights(const Map *map)
{
	directionalLight = NULL;
	if (map == NULL ||
		GetState()->options.shadowMapResolution == SHADOW_MAP_RESOLUTION_DISABLED ||
		dynamicLights.length + map->lightCount == 0)
	{
		VK_BeginDebugLabel("Unloading all lights");

		AvxAlignedFree(frustumCullingDatas);
		frustumCullingDatas = AvxAlignedCalloc(sizeof(FrustumCullingData));
		CheckAlloc(frustumCullingDatas);
		free(frustumShadowMaps);
		frustumShadowMaps = NULL;
		frustumCount = 1; // Just the camera's frustum
		staticLightFrustumCount = 0; // No lights
		CreatePerFrustumBuffers();
		VulkanTest(lunaResizeBuffer(device, &buffers.frustumCullingDatas, sizeof(FrustumCullingData)),
				   "Failed to resize frustum culling datas buffer!");
		WriteFrustumCullingDatasBuffer();
		const LunaDescriptorBufferInfo frustumsBufferInfo = {
			.buffer = buffers.frustumCullingDatas,
		};
		const LunaWriteDescriptorSet frustumsDescriptorWrite = {
			.descriptorSet = descriptorSets.culling.set,
			.bindingName = "Frustum Culling Data",
			.descriptorCount = 1,
			.bufferInfos = &frustumsBufferInfo,
		};

		lunaWriteDescriptorSets(device, 1, &frustumsDescriptorWrite);

		AvxAlignedFree(lights);
		lights = NULL;
		lightCount = 0;
		specializationConstants.lightCount = 0;
		specializationConstants.hasStaticLight = VK_FALSE;
		VulkanTest(lunaResizeBuffer(device, &buffers.uniforms.lights, 0), "Failed to resize lights buffer!");

		UpdateLightCount();

		return VK_EndDebugLabel();
	}

	VK_BeginDebugLabel("Loading lights");

	frustumCount = (map->lightCount + dynamicLights.length) * 6 + 1;
	AvxAlignedFree(frustumCullingDatas);
	frustumCullingDatas = AvxAlignedCalloc(sizeof(FrustumCullingData) * frustumCount);
	CheckAlloc(frustumCullingDatas);

	const size_t frustumShadowMapsBufferSize = sizeof(FrustumShadowMap) * frustumCount;
	free(frustumShadowMaps);
	frustumShadowMaps = malloc(frustumShadowMapsBufferSize);
	CheckAlloc(frustumShadowMaps);
	VulkanTest(lunaResizeBuffer(device, &buffers.frustumShadowMaps, frustumShadowMapsBufferSize),
			   "Failed to resize frustum shadow maps buffer!");

	AvxAlignedFree(lights);
	lights = AvxAlignedCalloc(sizeof(VulkanLight) * (map->lightCount + dynamicLights.length));
	CheckAlloc(lights);
	uint32_t frustumIndex = map->directionalLight == NULL ? 1 : 5;
	uint32_t shadowMapIndex = 0;
	for (lightCount = 0; lightCount < map->lightCount; lightCount++)
	{
		Light *light = &map->lights[lightCount];
		LoadLight(light, lightCount, &frustumIndex, &shadowMapIndex, JPH_BodyId_InvalidBodyID);
	}
	specializationConstants.hasStaticLight = map->lightCount != 0;
	staticLightFrustumCount = frustumIndex - 1;
	for (uint32_t i = 0; i < dynamicLights.length; lightCount++, i++)
	{
		DynamicLight *light = ListGetPointer(dynamicLights, i);
		LoadLight(&light->light, lightCount, &frustumIndex, &shadowMapIndex, JPH_BodyId_InvalidBodyID);
	}
	specializationConstants.lightCount = lightCount;

	frustumCount = frustumIndex;
	CreatePerFrustumBuffers();

	WriteFrustumShadowMapsBuffer();

	const size_t frustumCullingDatasBufferSize = sizeof(FrustumCullingData) * frustumCount;
	VulkanTest(lunaResizeBuffer(device, &buffers.frustumCullingDatas, frustumCullingDatasBufferSize),
			   "Failed to resize frustum culling datas buffer!");
	WriteFrustumCullingDatasBuffer();
	const LunaDescriptorBufferInfo frustumsBufferInfo = {
		.buffer = buffers.frustumCullingDatas,
	};
	const LunaWriteDescriptorSet frustumsDescriptorWrite = {
		.descriptorSet = descriptorSets.culling.set,
		.bindingName = "Frustum Culling Data",
		.descriptorCount = 1,
		.bufferInfos = &frustumsBufferInfo,
	};

	const size_t lightsBufferSize = sizeof(float) * 4 + sizeof(mat4) * 4 + sizeof(VulkanLight) * lightCount;
	VulkanTest(lunaResizeBuffer(device, &buffers.uniforms.lights, lightsBufferSize), "Failed to resize lights buffer!");

	if (!directionalLight)
	{
		const size_t size = sizeof(float) * 4 + sizeof(mat4) * 4;
		void *data = calloc(size, 1);
		const LunaBufferWriteInfo bufferWriteInfo = {
			.size = size,
			.data = data,
			.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
		};
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.lights, &bufferWriteInfo),
				   "Failed to clear directional light cascades from lights buffer!");
		free(data);
	}

	const LunaBufferWriteInfo bufferWriteInfo = {
		.size = lightCount * sizeof(VulkanLight),
		.data = lights,
		.offset = sizeof(float) * 4 + sizeof(mat4) * 4,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.lights, &bufferWriteInfo),
			   "Failed to write lights data to buffer!");

	const LunaDescriptorBufferInfo lightsBufferInfo = {
		.buffer = buffers.uniforms.lights,
	};
	const LunaWriteDescriptorSet lightsDescriptorWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Lights",
		.descriptorCount = 1,
		.bufferInfos = &lightsBufferInfo,
	};
	lunaWriteDescriptorSets(device, 2, (LunaWriteDescriptorSet[]){frustumsDescriptorWrite, lightsDescriptorWrite});

	UpdateLightCount();

	VK_EndDebugLabel();
}

static inline void UpdateLightTextureIndices(const Map *map)
{
	if (map == NULL ||
		GetState()->options.shadowMapResolution == SHADOW_MAP_RESOLUTION_DISABLED ||
		dynamicLights.length + map->lightCount == 0)
	{
		return;
	}

	VK_BeginDebugLabel("Updating light texture indices");

	for (uint32_t i = 0; i < map->lightCount; i++)
	{
		const Light *light = &map->lights[i];
		lights[i].cookieTextureIndex = (light->cookie == NULL || light->cookie[0] == '\0')
											   ? 0
											   : TextureIndex(light->cookie) + 1;
	}

	const LunaBufferWriteInfo bufferWriteInfo = {
		.size = map->lightCount * sizeof(VulkanLight),
		.data = lights,
		.offset = sizeof(float) * 4 + sizeof(mat4) * 4,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.lights, &bufferWriteInfo),
			   "Failed to write lights data to buffer!");

	VK_EndDebugLabel();
}

static inline void RecreateGraphicsPipelines()
{
	if (debugUtils)
	{
		const VkDebugUtilsLabelEXT label = {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,
			.pLabelName = "Recreating graphics pipelines",
		};
		vkQueueBeginDebugUtilsLabelEXT(queue, &label);
	}

	lunaDestroyGraphicsPipeline(device, pipelines.ui);
	lunaDestroyGraphicsPipeline(device, pipelines.shadedMap);
	lunaDestroyGraphicsPipeline(device, pipelines.unshadedMap);
	lunaDestroyGraphicsPipeline(device, pipelines.sky);
	lunaDestroyGraphicsPipeline(device, pipelines.shadedModel);
	lunaDestroyGraphicsPipeline(device, pipelines.unshadedModel);
	lunaDestroyGraphicsPipeline(device, pipelines.shadedActorModel);
	lunaDestroyGraphicsPipeline(device, pipelines.unshadedActorModel);
	lunaDestroyGraphicsPipeline(device, pipelines.shadedActorWall);
	lunaDestroyGraphicsPipeline(device, pipelines.unshadedActorWall);
	lunaDestroyGraphicsPipeline(device, pipelines.cullingSpheres);

	CreateGraphicsPipelines();

	if (debugUtils)
	{
		vkQueueEndDebugUtilsLabelEXT(queue);
	}
}

static inline void CreateShadowMaps(const Map *map)
{
	VK_BeginDebugLabel("Creating shadow maps");

	CreateShadowMapRenderPass(map);
	RecreateGraphicsPipelines();
	CreateDepthGraphicsPipelines();

	lunaDestroyComputePipeline(device, pipelines.culling);
	lunaDestroyComputePipeline(device, pipelines.clearCullingData);
	lunaDestroyComputePipeline(device, pipelines.populateClusters);
	CreateComputePipelines();

	VK_EndDebugLabel();
}

static inline void DrawSky(const LunaGraphicsPipelineBindInfo *pipelineBindInfo)
{
	if (skyModelIndexCount == 0)
	{
		return;
	}

	VK_BeginDebugLabel("Draw sky");

	VulkanTest(lunaPushConstants(device, commandBuffer, pipelines.sky), "Failed to push constants for sky pipeline!");
	const LunaDrawIndexedInfo skyDrawInfo = {
		.pipeline = pipelines.sky,
		.pipelineBindInfo = pipelineBindInfo,
		.indexCount = skyModelIndexCount,
		.instanceCount = 1,
	};
	VulkanTest(lunaDrawBufferIndexed(device,
									 commandBuffer,
									 buffers.sky.vertices,
									 buffers.sky.indices,
									 VK_INDEX_TYPE_UINT32,
									 &skyDrawInfo),
			   "Failed to draw sky!");

	VK_EndDebugLabel();
}

static inline void DrawModelBuffer(const ModelBuffer *buffer,
								   LunaGraphicsPipelineBindInfo *pipelineBindInfo,
								   const char *name)
{
	VK_BeginDebugLabel("Draw %s", name);

	const size_t shadedDrawCount = lunaGetBufferSize(buffer->shadedDrawInfo) / sizeof(VkDrawIndexedIndirectCommand);
	const size_t unshadedDrawCount = lunaGetBufferSize(buffer->unshadedDrawInfo) / sizeof(VkDrawIndexedIndirectCommand);

	if (shadedDrawCount != 0 || unshadedDrawCount != 0)
	{
		VulkanTest(lunaBindVertexBuffers(device,
										 commandBuffer,
										 (LunaBuffer[]){buffers.modelVertices, buffer->instanceData},
										 0,
										 2),
				   "Failed to bind %s vertex buffers!",
				   name);
		VulkanTest(lunaBindIndexBuffer(device, commandBuffer, buffers.modelIndices, VK_INDEX_TYPE_UINT32),
				   "Failed to bind %s index buffer!",
				   name);

		VulkanTest(lunaPushConstants(device, commandBuffer, pipelines.shadedModel),
				   "Failed to push constants for %s pipeline!",
				   name);
	}

	if (shadedDrawCount != 0)
	{
		VK_BeginDebugLabel("Draw shaded %s", name);

		if (pipelineBindInfo->descriptorSetBindInfo.descriptorSets)
		{
			pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 2;
		}
		const LunaDrawIndexedIndirectInfo drawInfo = {
			.pipeline = pipelines.shadedModel,
			.pipelineBindInfo = pipelineBindInfo,
			.buffer = buffer->shadedDrawInfo,
			.drawCount = shadedDrawCount,
		};
		VulkanTest(lunaDrawIndexedIndirect(device, commandBuffer, &drawInfo), "Failed to draw shaded %s!", name);

		VK_EndDebugLabel();
	}

	if (unshadedDrawCount != 0)
	{
		VK_BeginDebugLabel("Draw unshaded %s", name);

		if (pipelineBindInfo->descriptorSetBindInfo.descriptorSets)
		{
			pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 1;
		}
		const LunaDrawIndexedIndirectInfo drawInfo = {
			.pipeline = pipelines.unshadedModel,
			.pipelineBindInfo = pipelineBindInfo,
			.buffer = buffer->unshadedDrawInfo,
			.drawCount = unshadedDrawCount,
		};
		VulkanTest(lunaDrawIndexedIndirect(device, commandBuffer, &drawInfo), "Failed to draw unshaded %s!", name);

		VK_EndDebugLabel();
	}

	VK_EndDebugLabel();
}

static inline void DrawMapModelsBuffer(const MapModelsBuffer *buffer,
									   const uint32_t frustumIndex,
									   const LunaGraphicsPipeline shadedPipeline,
									   const LunaGraphicsPipeline unshadedPipeline,
									   LunaGraphicsPipelineBindInfo *pipelineBindInfo,
									   const char *name)
{
	const size_t shadedDrawCount = lunaGetBufferSize(buffer->unculledShadedDrawInfo) /
								   sizeof(VkDrawIndexedIndirectCommand);
	const size_t unshadedDrawCount = lunaGetBufferSize(buffer->unculledUnshadedDrawInfo) /
									 sizeof(VkDrawIndexedIndirectCommand);

	if (shadedDrawCount != 0 || unshadedDrawCount != 0)
	{
		VulkanTest(lunaBindVertexBuffers(device,
										 commandBuffer,
										 (LunaBuffer[]){buffer->vertices, buffer->instanceData},
										 0,
										 2),
				   "Failed to bind %s vertex buffers!",
				   name);
		VulkanTest(lunaBindIndexBuffer(device, commandBuffer, buffer->indices, VK_INDEX_TYPE_UINT32),
				   "Failed to bind %s index buffer!",
				   name);

		VulkanTest(lunaPushConstants(device, commandBuffer, shadedPipeline),
				   "Failed to push constants for %s pipeline!",
				   name);
	}

	if (shadedDrawCount != 0)
	{
		VK_BeginDebugLabel("Draw shaded %s models", name);

		if (shadedPipeline == pipelines.shadedMap && pipelineBindInfo->descriptorSetBindInfo.descriptorSets)
		{
			pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 2;
		}
		const LunaDrawIndexedIndirectCountInfo drawInfo = {
			.pipeline = shadedPipeline,
			.pipelineBindInfo = pipelineBindInfo,
			.buffer = (LunaBuffer)ListGetPointer(buffer->shadedDrawInfo, frustumIndex),
			.maxDrawCount = shadedDrawCount,
		};
		VulkanTest(lunaDrawIndexedIndirectCount(device, commandBuffer, &drawInfo), "Failed to draw shaded %s!", name);

		VK_EndDebugLabel();
	}

	if (unshadedDrawCount != 0)
	{
		VK_BeginDebugLabel("Draw unshaded %s models", name);

		if (pipelineBindInfo->descriptorSetBindInfo.descriptorSets)
		{
			pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 1;
		}
		const LunaDrawIndexedIndirectCountInfo drawInfo = {
			.pipeline = unshadedPipeline,
			.pipelineBindInfo = pipelineBindInfo,
			.buffer = (LunaBuffer)ListGetPointer(buffer->unshadedDrawInfo, frustumIndex),
			.maxDrawCount = unshadedDrawCount,
		};
		VulkanTest(lunaDrawIndexedIndirectCount(device, commandBuffer, &drawInfo), "Failed to draw unshaded %s!", name);

		VK_EndDebugLabel();
	}
}

static inline void DrawMap(const uint32_t frustumIndex,
						   LunaGraphicsPipelineBindInfo *pipelineBindInfo,
						   const bool depthPrepass,
						   const LunaGraphicsPipeline opaqueShadowMapsPipeline,
						   const LunaGraphicsPipeline shadowMapsPipeline)
{
	VK_BeginDebugLabel("Draw map");

	if (depthPrepass)
	{
		shadowMapPushConstants.lightType = -1u;
		DrawMapModelsBuffer(&buffers.opaqueMap,
							frustumIndex,
							pipelines.depthPrepass.opaqueMap,
							pipelines.depthPrepass.opaqueMap,
							pipelineBindInfo,
							"opaque map");
		DrawMapModelsBuffer(&buffers.map,
							frustumIndex,
							pipelines.depthPrepass.map,
							pipelines.depthPrepass.map,
							pipelineBindInfo,
							"map");
	} else if (shadowMapsPipeline != LUNA_NULL_HANDLE)
	{
		DrawMapModelsBuffer(&buffers.opaqueMap,
							frustumIndex,
							opaqueShadowMapsPipeline,
							opaqueShadowMapsPipeline,
							pipelineBindInfo,
							"opaque map");
		DrawMapModelsBuffer(&buffers.map,
							frustumIndex,
							shadowMapsPipeline,
							shadowMapsPipeline,
							pipelineBindInfo,
							"map");
	} else
	{
		DrawMapModelsBuffer(&buffers.opaqueMap,
							frustumIndex,
							pipelines.shadedMap,
							pipelines.unshadedMap,
							pipelineBindInfo,
							"opaque map");
		DrawMapModelsBuffer(&buffers.map,
							frustumIndex,
							pipelines.shadedMap,
							pipelines.unshadedMap,
							pipelineBindInfo,
							"map");
	}

	VK_EndDebugLabel();
}

static inline void DrawActors(const uint32_t frustumIndex,
							  LunaGraphicsPipelineBindInfo *pipelineBindInfo,
							  const LunaGraphicsPipeline modelShadowMapsPipeline,
							  const LunaGraphicsPipeline wallShadowMapsPipeline)
{
	VK_BeginDebugLabel("Draw actors");

	const LunaBuffer shadedDrawInfo = (LunaBuffer)ListGetPointer(buffers.actorModels.shadedDrawInfo, frustumIndex);
	const LunaBuffer unshadedDrawInfo = (LunaBuffer)ListGetPointer(buffers.actorModels.unshadedDrawInfo, frustumIndex);
	const size_t shadedDrawCount = lunaGetBufferSize(shadedDrawInfo) / sizeof(VkDrawIndexedIndirectCommand);
	const size_t unshadedDrawCount = lunaGetBufferSize(unshadedDrawInfo) / sizeof(VkDrawIndexedIndirectCommand);

	if (shadedDrawCount != 0 || unshadedDrawCount != 0)
	{
		VulkanTest(lunaBindVertexBuffers(device, commandBuffer, &buffers.modelVertices, 0, 1),
				   "Failed to bind actor models vertex buffers!");
		VulkanTest(lunaBindIndexBuffer(device, commandBuffer, buffers.modelIndices, VK_INDEX_TYPE_UINT32),
				   "Failed to bind actor models index buffer!");

		const LunaGraphicsPipeline shadedPipeline = modelShadowMapsPipeline != LUNA_NULL_HANDLE
															? modelShadowMapsPipeline
															: pipelines.shadedActorModel;
		VulkanTest(lunaPushConstants(device, commandBuffer, shadedPipeline),
				   "Failed to push constants for model actor pipeline!");

		if (shadedDrawCount != 0)
		{
			VK_BeginDebugLabel("Draw shaded actor models");

			if (pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount != 0 &&
				modelShadowMapsPipeline == LUNA_NULL_HANDLE)
			{
				pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 2;
			}
			const LunaBuffer instanceIndicesBuffer = (LunaBuffer)
					ListGetPointer(buffers.actorModels.shadedInstanceIndices, frustumIndex);
			VulkanTest(lunaBindVertexBuffers(device, commandBuffer, &instanceIndicesBuffer, 1, 1),
					   "Failed to bind shaded actor model instance indices buffer!");
			const LunaDrawIndexedIndirectInfo drawInfo = {
				.pipeline = shadedPipeline,
				.pipelineBindInfo = pipelineBindInfo,
				.buffer = shadedDrawInfo,
				.drawCount = shadedDrawCount,
			};
			VulkanTest(lunaDrawIndexedIndirect(device, commandBuffer, &drawInfo),
					   "Failed to draw shaded actor models!");

			VK_EndDebugLabel();
		}

		if (unshadedDrawCount != 0)
		{
			VK_BeginDebugLabel("Draw unshaded actor models");

			if (pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount != 0)
			{
				pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 1;
			}
			const LunaBuffer instanceIndicesBuffer = (LunaBuffer)
					ListGetPointer(buffers.actorModels.unshadedInstanceIndices, frustumIndex);
			VulkanTest(lunaBindVertexBuffers(device, commandBuffer, &instanceIndicesBuffer, 1, 1),
					   "Failed to bind unshaded actor model instance indices buffer!");
			const LunaDrawIndexedIndirectInfo drawInfo = {
				.pipeline = modelShadowMapsPipeline != LUNA_NULL_HANDLE ? modelShadowMapsPipeline
																		: pipelines.unshadedActorModel,
				.pipelineBindInfo = pipelineBindInfo,
				.buffer = unshadedDrawInfo,
				.drawCount = unshadedDrawCount,
			};
			VulkanTest(lunaDrawIndexedIndirect(device, commandBuffer, &drawInfo),
					   "Failed to draw unshaded actor models!");

			VK_EndDebugLabel();
		}
	}

	if (buffers.actorWalls.shadedInstanceCount != 0 || buffers.actorWalls.unshadedInstanceCount != 0)
	{
		VulkanTest(lunaBindVertexBuffers(device, commandBuffer, &buffers.actorWalls.vertices, 0, 1),
				   "Failed to bind actor wall vertex buffer!");

		const LunaGraphicsPipeline shadedPipeline = wallShadowMapsPipeline != LUNA_NULL_HANDLE
															? wallShadowMapsPipeline
															: pipelines.shadedActorWall;
		VulkanTest(lunaPushConstants(device, commandBuffer, shadedPipeline),
				   "Failed to push constants for wall actor pipeline!");

		if (buffers.actorWalls.shadedInstanceCount != 0)
		{
			VK_BeginDebugLabel("Draw shaded actor walls");

			if (pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount != 0 &&
				wallShadowMapsPipeline == LUNA_NULL_HANDLE)
			{
				pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 2;
			}
			const LunaBuffer drawInfoBuffer = (LunaBuffer)ListGetPointer(buffers.actorWalls.shadedDrawInfo,
																		 frustumIndex);
			const LunaBuffer instanceIndicesBuffer = (LunaBuffer)
					ListGetPointer(buffers.actorWalls.shadedInstanceIndices, frustumIndex);
			VulkanTest(lunaBindVertexBuffers(device, commandBuffer, &instanceIndicesBuffer, 1, 1),
					   "Failed to bind shaded actor wall instance indices buffer!");
			const LunaDrawIndirectInfo drawInfo = {
				.pipeline = shadedPipeline,
				.pipelineBindInfo = pipelineBindInfo,
				.buffer = drawInfoBuffer,
				.drawCount = 1,
			};
			VulkanTest(lunaDrawIndirect(device, commandBuffer, &drawInfo), "Failed to draw shaded actor walls!");

			VK_EndDebugLabel();
		}

		if (buffers.actorWalls.unshadedInstanceCount != 0)
		{
			VK_BeginDebugLabel("Draw unshaded actor walls");

			if (pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount != 0)
			{
				pipelineBindInfo->descriptorSetBindInfo.descriptorSetCount = 1;
			}
			const LunaBuffer drawInfoBuffer = (LunaBuffer)ListGetPointer(buffers.actorWalls.unshadedDrawInfo,
																		 frustumIndex);
			const LunaBuffer instanceIndicesBuffer = (LunaBuffer)
					ListGetPointer(buffers.actorWalls.unshadedInstanceIndices, frustumIndex);
			VulkanTest(lunaBindVertexBuffers(device, commandBuffer, &instanceIndicesBuffer, 1, 1),
					   "Failed to bind unshaded actor wall instance indices buffer!");
			const LunaDrawIndirectInfo drawInfo = {
				.pipeline = wallShadowMapsPipeline != LUNA_NULL_HANDLE ? wallShadowMapsPipeline
																	   : pipelines.unshadedActorWall,
				.pipelineBindInfo = pipelineBindInfo,
				.buffer = drawInfoBuffer,
				.drawCount = 1,
			};
			VulkanTest(lunaDrawIndirect(device, commandBuffer, &drawInfo), "Failed to draw unshaded actor walls!");

			VK_EndDebugLabel();
		}
	}

	VK_EndDebugLabel();
}

static inline void DrawDebugRenderer(const LunaGraphicsPipelineBindInfo *pipelineBindInfo)
{
#ifdef JPH_DEBUG_RENDERER
	VK_BeginDebugLabel("Draw debug renderer");
	ResizeDebugDrawBuffers();

	if (buffers.debugDrawLines.bytesUsed != 0)
	{
		const LunaBufferWriteInfo writeInfo = {
			.size = buffers.debugDrawLines.bytesUsed,
			.data = buffers.debugDrawLines.vertices,
			.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
		};
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.debugDrawLines.buffer, &writeInfo),
				   "Failed to write debug Jolt debug renderer lines to buffer!");
		const LunaDrawInfo drawInfo = {
			.pipeline = pipelines.debugDrawLines,
			.pipelineBindInfo = pipelineBindInfo,
			.vertexCount = buffers.debugDrawLines.bytesUsed / sizeof(DebugDrawVertex),
			.instanceCount = 1,
		};
		VulkanTest(lunaDrawBuffer(device, commandBuffer, buffers.debugDrawLines.buffer, &drawInfo),
				   "Failed to draw Jolt debug renderer lines!");
	}
	if (buffers.debugDrawTriangles.bytesUsed != 0)
	{
		const LunaBufferWriteInfo writeInfo = {
			.size = buffers.debugDrawTriangles.bytesUsed,
			.data = buffers.debugDrawTriangles.vertices,
			.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
		};
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.debugDrawTriangles.buffer, &writeInfo),
				   "Failed to write Jolt debug renderer triangles to buffer!");
		const LunaDrawInfo drawInfo = {
			.pipeline = pipelines.debugDrawTriangles,
			.pipelineBindInfo = pipelineBindInfo,
			.vertexCount = buffers.debugDrawTriangles.bytesUsed / sizeof(DebugDrawVertex),
			.instanceCount = 1,
		};
		VulkanTest(lunaDrawBuffer(device, commandBuffer, buffers.debugDrawTriangles.buffer, &drawInfo),
				   "Failed to draw Jolt debug renderer triangles!");
	}

	VK_EndDebugLabel();
#else
	(void)pipelineBindInfo;
#endif
}

static inline VkRect2D GetFrustumScissor(const uint32_t size, uint32_t frustumIndex)
{
	frustumIndex -= directionalLight == NULL ? 1 : 5;
	if (frustumIndex >= 88)
	{
		// LogWarning("Frustum %d out of range!\n", frustumIndex);
		frustumIndex = 87;
	}

	const uint32_t quadrantSize = size / 2;

	VkRect2D scissor;
	if (frustumIndex < 4)
	{
		scissor.extent.width = quadrantSize / 2;
		scissor.extent.height = quadrantSize / 2;
		scissor.offset.x = (int)(scissor.extent.width * (frustumIndex % 2));
		scissor.offset.y = (int)(scissor.extent.height * (frustumIndex / 2));
	} else if (frustumIndex < 8)
	{
		frustumIndex -= 4;
		scissor.extent.width = quadrantSize / 2;
		scissor.extent.height = quadrantSize / 2;
		scissor.offset.x = (int)(scissor.extent.width * (frustumIndex % 2) + quadrantSize);
		scissor.offset.y = (int)(scissor.extent.height * (frustumIndex / 2));
	} else if (frustumIndex < 24)
	{
		frustumIndex -= 8;
		scissor.extent.width = quadrantSize / 4;
		scissor.extent.height = quadrantSize / 4;
		scissor.offset.x = (int)(scissor.extent.width * (frustumIndex % 4));
		scissor.offset.y = (int)(scissor.extent.height * (frustumIndex / 4) + quadrantSize);
	} else
	{
		frustumIndex -= 24;
		scissor.extent.width = quadrantSize / 8;
		scissor.extent.height = quadrantSize / 8;
		scissor.offset.x = (int)(scissor.extent.width * (frustumIndex % 8) + quadrantSize);
		scissor.offset.y = (int)(scissor.extent.height * (frustumIndex / 8) + quadrantSize);
	}
	return scissor;
}

static inline void UpdateDirectionalLightShadowMap(VkViewport *viewport,
												   VkRect2D *scissor,
												   LunaGraphicsPipelineBindInfo *pipelineBindInfo)
{
	VK_BeginDebugLabel("Update directional light shadow map");

	assert(directionalLight);

	directionalLight->frustumShadowMaps = lunaGetBufferDeviceAddress(device, buffers.frustumShadowMaps) +
										  sizeof(FrustumShadowMap);

	const VkClearValue depthClearValue = {
		.depthStencil.depth = 0,
	};
	const VkRenderPassBeginInfo beginInfo = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
		.renderPass = shadowMapRenderPass,
		.framebuffer = directionalLightShadowMapFramebuffer,
		.renderArea.extent.width = DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE,
		.renderArea.extent.height = DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE,
		.clearValueCount = 1,
		.pClearValues = &depthClearValue,
	};
	vkCmdBeginRenderPass(vkCommandBuffer, &beginInfo, VK_SUBPASS_CONTENTS_INLINE);

	shadowMapPushConstants.lightType = LIGHT_TYPE_DIRECTIONAL;
	for (shadowMapPushConstants.cascadeIndex = 0; shadowMapPushConstants.cascadeIndex < 4;
		 shadowMapPushConstants.cascadeIndex++)
	{
		const uint32_t frustumIndex = shadowMapPushConstants.cascadeIndex + 1;
		frustumShadowMaps[frustumIndex].resolution = DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE / 2;

		scissor->extent.width = frustumShadowMaps[frustumIndex].resolution;
		scissor->extent.height = frustumShadowMaps[frustumIndex].resolution;
		scissor->offset.x = (int)(scissor->extent.width * (shadowMapPushConstants.cascadeIndex % 2));
		scissor->offset.y = (int)(scissor->extent.height * (shadowMapPushConstants.cascadeIndex / 2));
		viewport->width = (float)scissor->extent.width;
		viewport->height = (float)scissor->extent.height;
		viewport->x = (float)scissor->offset.x;
		viewport->y = (float)scissor->offset.y;

		DrawMap(frustumIndex,
				pipelineBindInfo,
				false,
				pipelines.directionalLightShadowMaps.mapFrontFaces,
				pipelines.directionalLightShadowMaps.mapFrontFaces);
		DrawMap(frustumIndex,
				pipelineBindInfo,
				false,
				pipelines.directionalLightShadowMaps.mapBackFaces,
				pipelines.directionalLightShadowMaps.mapBackFaces);
		DrawActors(frustumIndex,
				   pipelineBindInfo,
				   pipelines.directionalLightShadowMaps.modelActors,
				   pipelines.directionalLightShadowMaps.wallActors);
	}

	vkCmdEndRenderPass(vkCommandBuffer);

	VK_EndDebugLabel();
}

static inline void UpdateLightShadowMap(VulkanLight *light,
										uint32_t *const frustumIndex,
										VkViewport *viewport,
										VkRect2D *scissor,
										LunaGraphicsPipelineBindInfo *pipelineBindInfo)
{
	assert(light->type != LIGHT_TYPE_DIRECTIONAL);

	shadowMapPushConstants.lightType = light->type;
	const uint32_t lightFrustumCount = light->type == LIGHT_TYPE_POINT ? 6 : 1;
	for (shadowMapPushConstants.faceIndex = 0; shadowMapPushConstants.faceIndex < lightFrustumCount;
		 shadowMapPushConstants.faceIndex++)
	{
		if (light->type == LIGHT_TYPE_POINT)
		{
			const char *faceDirection = NULL;
			switch (shadowMapPushConstants.faceIndex)
			{
				case 0:
					faceDirection = "-x";
					break;
				case 1:
					faceDirection = "+x";
					break;
				case 2:
					faceDirection = "-y";
					break;
				case 3:
					faceDirection = "+y";
					break;
				case 4:
					faceDirection = "+z";
					break;
				case 5:
					faceDirection = "-z";
					break;
				default:
					break;
			}
			VK_BeginDebugLabel("Update %s face", faceDirection);
		}

		*scissor = GetFrustumScissor(specializationConstants.shadowMapAtlasSize, *frustumIndex);
		viewport->width = (float)scissor->extent.width;
		viewport->height = (float)scissor->extent.height;
		viewport->x = (float)scissor->offset.x;
		viewport->y = (float)scissor->offset.y;
		frustumShadowMaps[*frustumIndex].resolution = scissor->extent.width;
		frustumShadowMaps[*frustumIndex].offsetX = scissor->offset.x;
		frustumShadowMaps[*frustumIndex].offsetY = scissor->offset.y;

		DrawMap(*frustumIndex, pipelineBindInfo, false, pipelines.shadowMaps.opaqueMap, pipelines.shadowMaps.map);
		DrawActors(*frustumIndex, pipelineBindInfo, pipelines.shadowMaps.modelActors, pipelines.shadowMaps.wallActors);

		(*frustumIndex)++;

		if (light->type == LIGHT_TYPE_POINT)
		{
			VK_EndDebugLabel();
		}
	}
}

static inline void UpdateShadowMaps(const Map *map)
{
	if (!ShadowMapsEnabled() || enableRaytracing)
	{
		return;
	}

	VK_BeginDebugLabel("Update shadow maps");

	const LunaDescriptorSetBindInfo descriptorSetBindInfo = {
		.descriptorSetCount = 1,
		.descriptorSets = &descriptorSets.common.set,
	};
	VulkanTest(lunaBindDescriptorSets(device, commandBuffer, pipelines.shadowMaps.map, &descriptorSetBindInfo),
			   "Failed to bind descriptor sets!");

	VkViewport viewport = {
		.maxDepth = 1,
	};
	const LunaViewportBindInfo viewportBindInfo = {
		.viewportCount = 1,
		.viewports = &viewport,
	};
	VkRect2D scissor;
	const LunaScissorBindInfo scissorBindInfo = {
		.scissorCount = 1,
		.scissors = &scissor,
	};
	const LunaDynamicStateBindInfo dynamicStateBindInfos[] = {
		{
			.dynamicStateType = VK_DYNAMIC_STATE_VIEWPORT,
			.bindInfo.viewportBindInfo = &viewportBindInfo,
		},
		{
			.dynamicStateType = VK_DYNAMIC_STATE_SCISSOR,
			.bindInfo.scissorBindInfo = &scissorBindInfo,
		},
	};
	LunaGraphicsPipelineBindInfo pipelineBindInfo = {
		.dynamicStateCount = ArrayLength(dynamicStateBindInfos),
		.dynamicStates = dynamicStateBindInfos,
	};

	if (directionalLight)
	{
		UpdateDirectionalLightShadowMap(&viewport, &scissor, &pipelineBindInfo);
	}

	const VkClearValue depthClearValue = {
		.depthStencil.depth = 0,
	};
	const VkRenderPassBeginInfo beginInfo = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
		.renderPass = shadowMapRenderPass,
		.framebuffer = shadowMapFramebuffer,
		.renderArea.extent.width = specializationConstants.shadowMapAtlasSize,
		.renderArea.extent.height = specializationConstants.shadowMapAtlasSize,
		.clearValueCount = 1,
		.pClearValues = &depthClearValue,
	};
	vkCmdBeginRenderPass(vkCommandBuffer, &beginInfo, VK_SUBPASS_CONTENTS_INLINE);

	uint32_t frustumIndex = directionalLight == NULL ? 1 : 5;
	for (shadowMapPushConstants.lightIndex = 0; shadowMapPushConstants.lightIndex < map->lightCount;
		 shadowMapPushConstants.lightIndex++)
	{
		VulkanLight *light = &lights[shadowMapPushConstants.lightIndex];
		if (light->type == LIGHT_TYPE_DIRECTIONAL)
		{
			continue;
		}

		VK_BeginDebugLabel("Update shadow maps for static %s light %u",
						   light->type == LIGHT_TYPE_POINT ? "point" : "spot",
						   shadowMapPushConstants.lightIndex);

		UpdateLightShadowMap(light, &frustumIndex, &viewport, &scissor, &pipelineBindInfo);

		VK_EndDebugLabel();
	}
	for (uint32_t i = 0; i < dynamicLights.length; shadowMapPushConstants.lightIndex++, i++)
	{
		VulkanLight *light = &lights[shadowMapPushConstants.lightIndex];

		VK_BeginDebugLabel("Update shadow maps for dynamic %s light %u",
						   light->type == LIGHT_TYPE_POINT ? "point" : "spot",
						   shadowMapPushConstants.lightIndex);

		UpdateLightShadowMap(light, &frustumIndex, &viewport, &scissor, &pipelineBindInfo);

		VK_EndDebugLabel();
	}

	vkCmdEndRenderPass(vkCommandBuffer);

	WriteFrustumShadowMapsBuffer();

	VK_EndDebugLabel();
}

static inline void UpdateDynamicLight(const uint32_t index, uint32_t *const frustumIndex)
{
	assert(frustumIndex);
	assert(loadedMap);

	DynamicLight *light = ListGetPointer(dynamicLights, index);
	LoadLight(&light->light, index + loadedMap->lightCount, frustumIndex, NULL, light->parent);
}

static inline void UpdateDynamicLights()
{
	if (!ShadowMapsEnabled() || dynamicLights.length == 0)
	{
		return;
	}

	VK_BeginDebugLabel("Update dynamic lights");

	assert(loadedMap);

	uint32_t frustumIndex = staticLightFrustumCount + 1;
	for (uint32_t i = 0; i < dynamicLights.length; i++)
	{
		UpdateDynamicLight(i, &frustumIndex);
	}

	assert(frustumCount == frustumIndex);

	const LunaBufferWriteInfo frustumBufferWriteInfo = {
		.size = sizeof(FrustumCullingData) * (frustumCount - staticLightFrustumCount - 1),
		.data = &frustumCullingDatas[staticLightFrustumCount + 1],
		.offset = sizeof(FrustumCullingData) * (staticLightFrustumCount + 1),
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_STORAGE_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.frustumCullingDatas, &frustumBufferWriteInfo),
			   "Failed to write frustums buffer!");

	const LunaBufferWriteInfo lightsBufferDynamicLightWriteInfo = {
		.size = dynamicLights.length * sizeof(VulkanLight),
		.data = &lights[loadedMap->lightCount],
		.offset = sizeof(float) * 4 + sizeof(mat4) * 4 + loadedMap->lightCount * sizeof(VulkanLight),
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffers.uniforms.lights,
									 &lightsBufferDynamicLightWriteInfo),
			   "Failed to write dynamic lights data to buffer!");

	VK_EndDebugLabel();
}

static inline void UpdateGlobalLightingUniform(const Map *map)
{
	VK_BeginDebugLabel("Update global lighting uniform");

	const GlobalLightingUniform globalLightingUniform = {
		.color = map->lightColor,
		.exposure = map->exposure,
	};
	const LunaBufferWriteInfo lightingBufferWriteInfo = {
		.size = sizeof(GlobalLightingUniform),
		.data = &globalLightingUniform,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_FRAGMENT_SHADER_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.lighting, &lightingBufferWriteInfo),
			   "Failed to update lighting data!");

	VK_EndDebugLabel();
}

static inline void UpdateFogUniform(const Map *map)
{
	VK_BeginDebugLabel("Update global lighting uniform");

	FogUniform fog = {
		.color = map->fogColor,
		.start = map->fogStart,
		.end = map->fogEnd,
	};
	const LunaBufferWriteInfo fogBufferWriteInfo = {
		.size = sizeof(fog),
		.data = &fog,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_FRAGMENT_SHADER_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.fog, &fogBufferWriteInfo),
			   "Failed to update fog data!");

	VK_EndDebugLabel();
}

static inline void HandleMapChangeFlags(Map *map)
{
	static_assert(MAP_LIGHT_CHANGED == MAP_EXPOSURE_CHANGED);
	if ((map->changeFlags & MAP_LIGHT_CHANGED) == MAP_LIGHT_CHANGED)
	{
		UpdateGlobalLightingUniform(map);
	}

	if ((map->changeFlags & MAP_FOG_CHANGED) == MAP_FOG_CHANGED)
	{
		UpdateFogUniform(map);
	}

	if ((map->changeFlags & MAP_VIEWMODEL_CHANGED) == MAP_VIEWMODEL_CHANGED)
	{
		LoadModelToBuffer(map->viewmodel.model, 0, map->viewmodel.modelSkin, &buffers.viewmodel);
	}

	map->changeFlags = 0;
}

static inline uint32_t GetShadowMapAtlasSize()
{
	switch (GetState()->options.shadowMapResolution)
	{
		case SHADOW_MAP_RESOLUTION_1024:
			return 1024;
		case SHADOW_MAP_RESOLUTION_2048:
			return 2048;
		case SHADOW_MAP_RESOLUTION_4096:
			return 4096;
		case SHADOW_MAP_RESOLUTION_8192:
			return 8192;
		case SHADOW_MAP_RESOLUTION_16384:
			return 16384;
		default:
			return 0;
	}
}

static inline uint32_t GetShadowSampleCount()
{
	switch (GetState()->options.shadowMapSoftShadowQuality)
	{
		default:
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_LOWEST:
			return 0;
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_LOW:
			return 4;
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_MEDIUM:
			return 8;
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_HIGH:
			return 16;
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_ULTRA:
			return 32;
	}
}
static inline float GetShadowSampleRadius()
{
	switch (GetState()->options.shadowMapSoftShadowQuality)
	{
		default:
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_LOWEST:
			return 0;
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_LOW:
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_MEDIUM:
			return 2;
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_HIGH:
		case SHADOW_MAP_SOFT_SHADOW_QUALITY_ULTRA:
			return 4;
	}
}

/// Handles the rendererQueuedActions and pendingTasks bit masks
static inline void HandleDeferredWork()
{
	if (rendererQueuedActions == 0 && pendingTasks == 0)
	{
		return;
	}

	if (debugUtils)
	{
		const VkDebugUtilsLabelEXT label = {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,
			.pLabelName = "Handle deferred work",
		};
		vkQueueInsertDebugUtilsLabelEXT(queue, &label);
	}

	VulkanTest(lunaDeviceWaitIdle(device), "Failed to wait for device idle!");
	if (rendererQueuedActions & QUEUED_ACTION_CLEAR_ALL_MODELS)
	{
		ClearModelCache();
		rendererQueuedActions &= ~QUEUED_ACTION_CLEAR_ALL_MODELS;
		if (GetMap() != NULL)
		{
			GetMap()->changeFlags |= MAP_VIEWMODEL_CHANGED;
		}
	}
	if (rendererQueuedActions & QUEUED_ACTION_CLEAR_ALL_TEXTURES)
	{
		ClearTextureCache();
		if (GetMap() != NULL)
		{
			UpdateMapInstanceData(loadedMap, true, &buffers.opaqueMap);
			UpdateMapInstanceData(loadedMap, false, &buffers.map);
			if (loadedMap->renderSky)
			{
				skyTextureIndex = TextureIndex(loadedMap->skyTexture);
			}
			GetMap()->changeFlags |= MAP_VIEWMODEL_CHANGED;
		}
	}
	if (rendererQueuedActions & QUEUED_ACTION_UPDATE_SHADOW_MAP_RESOLUTION)
	{
		specializationConstants.shadowMapAtlasSize = GetShadowMapAtlasSize();
		if (GetMap() != NULL && GetState()->options.shadowMapResolution != SHADOW_MAP_RESOLUTION_DISABLED)
		{
			if (shadowMapRenderPass == VK_NULL_HANDLE || frustumCount == 1)
			{
				assert(shadowMapRenderPass == VK_NULL_HANDLE && frustumCount == 1);
				LoadLights(loadedMap);
				CreateMapModelDrawInfos(true,
										&buffers.opaqueMap,
										lunaGetBufferSize(buffers.opaqueMap.unculledShadedDrawInfo),
										lunaGetBufferSize(buffers.opaqueMap.unculledUnshadedDrawInfo));
				CreateMapModelDrawInfos(false,
										&buffers.map,
										lunaGetBufferSize(buffers.map.unculledShadedDrawInfo),
										lunaGetBufferSize(buffers.map.unculledUnshadedDrawInfo));
				LoadLightmap(loadedMap);
			}
			CreateShadowMaps(loadedMap);
		} else
		{
			if (lunaGetBufferSize(buffers.uniforms.lights) != 0 || frustumCount != 1)
			{
				LoadLights(NULL);
				CreateMapModelDrawInfos(true,
										&buffers.opaqueMap,
										lunaGetBufferSize(buffers.opaqueMap.unculledShadedDrawInfo),
										lunaGetBufferSize(buffers.opaqueMap.unculledUnshadedDrawInfo));
				CreateMapModelDrawInfos(false,
										&buffers.map,
										lunaGetBufferSize(buffers.map.unculledShadedDrawInfo),
										lunaGetBufferSize(buffers.map.unculledUnshadedDrawInfo));
			}
			if (shadowMapRenderPass != VK_NULL_HANDLE)
			{
				CreateShadowMapRenderPass(NULL);
				LoadLightmap(loadedMap);
			}
		}
		rendererQueuedActions &= ~QUEUED_ACTION_UPDATE_SHADOW_MAP_RESOLUTION;
	}
	if (rendererQueuedActions & QUEUED_ACTION_CLEAR_ALL_TEXTURES)
	{
		if (GetMap() != NULL)
		{
			UpdateLightTextureIndices(GetMap());
		}
		rendererQueuedActions &= ~QUEUED_ACTION_CLEAR_ALL_TEXTURES;
	}
	if (rendererQueuedActions & QUEUED_ACTION_RELOAD_ALL_SHADERS)
	{
		lunaDestroyComputePipeline(device, pipelines.culling);
		lunaDestroyComputePipeline(device, pipelines.clearCullingData);
		lunaDestroyComputePipeline(device, pipelines.populateClusters);

		(void)CompileShaders(); // We don't care about the return since it'll just fall back to the previous ones
		CreateComputePipelines();
		RecreateGraphicsPipelines();
		CreateDepthGraphicsPipelines();

		rendererQueuedActions &= ~QUEUED_ACTION_RELOAD_ALL_SHADERS;
	}
	if (rendererQueuedActions & QUEUED_ACTION_UPDATE_SHADOW_MAP_SOFT_SHADOW_QUALITY)
	{
		specializationConstants.sampleCount = GetShadowSampleCount();
		specializationConstants.sampleRadius = GetShadowSampleRadius();

		RecreateGraphicsPipelines();

		VulkanTest(lunaResizeBuffer(device,
									&buffers.uniforms.softShadowKernels,
									sizeof(vec2) * specializationConstants.sampleCount),
				   "Failed to resize soft shadow kernels buffer!");
		UpdateSoftShadowKernels();

		rendererQueuedActions &= ~QUEUED_ACTION_UPDATE_SHADOW_MAP_SOFT_SHADOW_QUALITY;
	}
	if (pendingTasks & PENDING_TASK_ADD_OR_REMOVE_DYNAMIC_LIGHTS)
	{
		ListLock(dynamicLightsToRemove);
		ListLock(dynamicLightsToAdd);
		for (uint32_t i = 0; i < dynamicLightsToAdd.length; i++)
		{
			ListAdd(dynamicLights, ListGetPointer(dynamicLightsToAdd, i));
		}
		ListClear(dynamicLightsToAdd);
		ListUnlock(dynamicLightsToAdd);
		for (uint32_t i = 0; i < dynamicLightsToRemove.length; i++)
		{
			ListRemoveAt(dynamicLights, ListFind(dynamicLights, ListGetPointer(dynamicLightsToRemove, i)));
		}
		ListClear(dynamicLightsToRemove);
		ListUnlock(dynamicLightsToRemove);

		LoadLights(NULL);
		CreateMapModelDrawInfos(true,
								&buffers.opaqueMap,
								lunaGetBufferSize(buffers.opaqueMap.unculledShadedDrawInfo),
								lunaGetBufferSize(buffers.opaqueMap.unculledUnshadedDrawInfo));
		CreateMapModelDrawInfos(false,
								&buffers.map,
								lunaGetBufferSize(buffers.map.unculledShadedDrawInfo),
								lunaGetBufferSize(buffers.map.unculledUnshadedDrawInfo));
		CreateShadowMapRenderPass(NULL);

		if (GetMap() != NULL)
		{
			LoadLights(loadedMap);
			CreateMapModelDrawInfos(true,
									&buffers.opaqueMap,
									lunaGetBufferSize(buffers.opaqueMap.unculledShadedDrawInfo),
									lunaGetBufferSize(buffers.opaqueMap.unculledUnshadedDrawInfo));
			CreateMapModelDrawInfos(false,
									&buffers.map,
									lunaGetBufferSize(buffers.map.unculledShadedDrawInfo),
									lunaGetBufferSize(buffers.map.unculledUnshadedDrawInfo));
			CreateShadowMaps(loadedMap);
			if (staticLightFrustumCount != 0)
			{
				LoadLightmap(loadedMap);
			}
		}

		pendingTasks &= ~PENDING_TASK_ADD_OR_REMOVE_DYNAMIC_LIGHTS;
	}
	if (pendingTasks & PENDING_TASK_RECREATE_GRAPHICS_PIPELINES)
	{
		RecreateGraphicsPipelines();

		pendingTasks &= ~PENDING_TASK_RECREATE_GRAPHICS_PIPELINES;
	}
	if (pendingTasks & PENDING_TASK_INIT_MAP_RAYTRACING)
	{
		if (enableRaytracing && GetMap() != NULL)
		{
			LoadMapForRaytracing(loadedMap);
		}

		pendingTasks &= ~PENDING_TASK_INIT_MAP_RAYTRACING;
	}
	if (pendingTasks & PENDING_TASK_CLEANUP_RAYTRACING)
	{
		if (enableRaytracing)
		{
			CleanupRayTracing();
		}

		pendingTasks &= ~PENDING_TASK_CLEANUP_RAYTRACING;
	}
}

bool VK_Init(SDL_Window *window)
{
	LogDebug("Initializing Vulkan renderer...\n");

	specializationConstants.shadowMapAtlasSize = GetShadowMapAtlasSize();
	specializationConstants.sampleCount = GetShadowSampleCount();
	specializationConstants.sampleRadius = GetShadowSampleRadius();

	CreateInstance();
	CreateSurface(window);
	if (!CreateLogicalDevice() || !CompileShaders())
	{
		VK_Cleanup();

		return false;
	}
	CreateCommandBuffers();
	CreateSwapchain();
	CreateRenderPass();
	CreateDescriptorSetLayouts();
	CreateComputePipelines();
	CreateGraphicsPipelines();
	CreateDescriptorSet();
	CreateTextureSamplers();
	CreateBuffers();
	WriteDescriptorSet();

	ListInit(dynamicLights, LIST_POINTER);
	ListInit(dynamicLightsToAdd, LIST_POINTER);
	ListInit(dynamicLightsToRemove, LIST_POINTER);

	char vendor[32] = {};
	switch (physicalDeviceProperties.vendorID)
	{
		case AMD:
			strncpy(vendor, "AMD", 32);
			break;
		case APPLE:
			strncpy(vendor, "Apple", 32);
			break;
		case ARM:
			strncpy(vendor, "ARM", 32);
			break;
		case IMG_TEC:
			strncpy(vendor, "ImgTec", 32);
			break;
		case INTEL:
			strncpy(vendor, "Intel", 32);
			break;
		case MESA:
			strncpy(vendor, "Mesa", 32);
			break;
		case MICROSOFT:
			strncpy(vendor, "Microsoft", 32);
			break;
		case NVIDIA:
			strncpy(vendor, "NVIDIA", 32);
			break;
		case QUALCOMM:
			strncpy(vendor, "Qualcomm", 32);
			break;
		default:
			strncpy(vendor, "Unknown", 32);
			break;
	}
	LogInfo("Vulkan Initialized\n");
	LogInfo("Vulkan Vendor: %s\n", vendor);
	LogInfo("Vulkan Device: %s\n", physicalDeviceProperties.deviceName);
	LogInfo("Vulkan Version: %u.%u.%u\n",
			VK_API_VERSION_MAJOR(physicalDeviceProperties.apiVersion),
			VK_API_VERSION_MINOR(physicalDeviceProperties.apiVersion),
			VK_API_VERSION_PATCH(physicalDeviceProperties.apiVersion));

	ListInit(loadedModelIds, LIST_UINT32);
	ListInit(lodMaterialSlotsVertexData, LIST_NESTED);
	InitActorLoadingVariables();

	// TODO: Ideally we'd get this right the first time rather than recreating all the pipelines frame one
	rendererQueuedActions |= QUEUED_ACTION_UPDATE_SHADOW_MAP_SOFT_SHADOW_QUALITY;

	if (debugUtils)
	{
		const VkDebugUtilsLabelEXT label = {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,
			.pLabelName = "Initialization complete",
		};
		vkQueueInsertDebugUtilsLabelEXT(queue, &label);
	}

	return true;
}

bool VK_FrameStart()
{
	if (minimized)
	{
		return false;
	}

	VulkanTest(lunaResetCommandBuffer(device, commandBuffer, 0), "Failed to reset command buffer!");

	VulkanTest(lunaBeginSingleUseCommandBuffer(device, commandBuffer), "Failed to begin command buffer for frame!");

	if (debugUtils)
	{
		const VkDebugUtilsLabelEXT label = {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,
			.pLabelName = "Begin frame",
		};
		vkCmdInsertDebugUtilsLabelEXT(vkCommandBuffer, &label);
	}

	HandleDeferredWork();

	VulkanTestResizeSwapchain(lunaBeginFrame(device), "Failed to begin frame!");

	// TODO: Remove this once better solution is found
	lunaDeviceWaitIdle(device);
	lunaClearStagingBuffer(device);

	renderPassStarted = false;
	buffers.ui.freeQuads = buffers.ui.allocatedQuads;
#ifdef JPH_DEBUG_RENDERER
	buffers.debugDrawLines.bytesUsed = 0;
	buffers.debugDrawTriangles.bytesUsed = 0;
#endif

	return true;
}

void VK_RenderMap(Map *map, Camera *camera)
{
	assert(map == loadedMap);

	HandleMapChangeFlags(map);

	if (camera->showPlayerModel)
	{
		const ModelDefinition *playerModel = LoadModel(MODEL("player"));
		LoadModelToBuffer(playerModel, 0, 0, &buffers.player);

		JPH_RMat44 transformMatrix;
		JPH_CharacterVirtual_GetWorldTransform(map->player.joltCharacter, &transformMatrix);
		for (size_t i = 0; i < playerModel->materialSlotCount; i++)
		{
			const LunaBufferWriteInfo writeInfo = {
				.size = sizeof(transformMatrix),
				.data = &transformMatrix,
				.offset = i * sizeof(ModelInstanceData) + offsetof(ModelInstanceData, transformMatrix),
				.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
			};
			VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.player.instanceData, &writeInfo),
					   "Failed to write player transform matrix to instance data buffer!");
		}
	}

	UpdateCameraUniform(camera);
	UpdateDynamicLights();
	UpdateDirectionalLightCascades(GetState()->camera, GetState()->map);
	UpdateActors(); // TODO: Ideally this would be called after dispatching culling and cluster population
	ClearCullingData();
	PopulateClusters();
	CullModels();
	UpdateShadowMaps(map);
	UpdateViewModelMatrix(&map->viewmodel);

	const VkExtent2D extent = lunaGetSwapchainExtent();
	const LunaRenderPassBeginInfo beginInfo = {
		.renderArea.extent = extent,
		.depthAttachmentClearValue.depthStencil.depth = 0,
	};
	VulkanTest(lunaBeginRenderPass(device, commandBuffer, renderPass, &beginInfo), "Failed to begin render pass!");
	renderPassStarted = true;

	VK_BeginDebugLabel("Camera view");

	VkViewport viewport = {
		.width = (float)extent.width,
		.height = (float)extent.height,
		.maxDepth = 1,
	};
	const LunaViewportBindInfo viewportBindInfo = {
		.viewportCount = 1,
		.viewports = &viewport,
	};
	const VkRect2D scissor = {
		.extent = extent,
	};
	const LunaScissorBindInfo scissorBindInfo = {
		.scissorCount = 1,
		.scissors = &scissor,
	};
	const LunaDynamicStateBindInfo dynamicStateBindInfos[] = {
		{
			.dynamicStateType = VK_DYNAMIC_STATE_VIEWPORT,
			.bindInfo.viewportBindInfo = &viewportBindInfo,
		},
		{
			.dynamicStateType = VK_DYNAMIC_STATE_SCISSOR,
			.bindInfo.scissorBindInfo = &scissorBindInfo,
		},
	};
	const LunaDescriptorSet descriptorSetHandles[] = {descriptorSets.common.set, descriptorSets.rayTracing.set};
	LunaGraphicsPipelineBindInfo pipelineBindInfo = {
		.descriptorSetBindInfo.descriptorSetCount = 1,
		.descriptorSetBindInfo.descriptorSets = descriptorSetHandles,
		.dynamicStateCount = ArrayLength(dynamicStateBindInfos),
		.dynamicStates = dynamicStateBindInfos,
	};

	if (specializationConstants.debugRendering != DEBUG_RENDERING_DISABLE_DEPTH_PREPASS)
	{
		VK_BeginDebugLabel("Depth pre-pass");

		DrawMap(0, &pipelineBindInfo, true, LUNA_NULL_HANDLE, LUNA_NULL_HANDLE);
		DrawActors(0, &pipelineBindInfo, pipelines.depthPrepass.modelActors, pipelines.depthPrepass.wallActors);

		VK_EndDebugLabel();
	}
	lunaNextSubpass(commandBuffer);

	if (map->renderSky)
	{
		DrawSky(&pipelineBindInfo);
	}

	DrawMap(0, &pipelineBindInfo, false, LUNA_NULL_HANDLE, LUNA_NULL_HANDLE);
	DrawActors(0, &pipelineBindInfo, LUNA_NULL_HANDLE, LUNA_NULL_HANDLE);
	DrawDebugRenderer(&pipelineBindInfo);
	DrawCullingSpheres(&pipelineBindInfo);
	if (camera->showPlayerModel)
	{
		DrawModelBuffer(&buffers.player, &pipelineBindInfo, "player");
	}
	// Viewmodel must be drawn last
	if (map->viewmodel.enabled && camera == &map->player.playerCamera)
	{
		viewport.minDepth = 0.5f;
		viewport.maxDepth = 1;
		DrawModelBuffer(&buffers.viewmodel, &pipelineBindInfo, "viewmodel");
	}

	VK_EndDebugLabel();
}

bool VK_FrameEnd()
{
	if (pendingTasks & PENDING_TASK_UI_BUFFERS_RESIZE_BIT)
	{
		VulkanTest(lunaResizeBuffer(device, &buffers.ui.vertexBuffer, buffers.ui.allocatedQuads * 4 * sizeof(UiVertex)),
				   "Failed to recreate UI vertex buffer!");
		VulkanTest(lunaResizeBuffer(device, &buffers.ui.indexBuffer, buffers.ui.allocatedQuads * 6 * sizeof(uint32_t)),
				   "Failed to recreate UI index buffer!");

		pendingTasks &= ~PENDING_TASK_UI_BUFFERS_RESIZE_BIT;
	}
	if (buffers.ui.freeQuads != buffers.ui.allocatedQuads)
	{
		const LunaBufferWriteInfo vertexBufferWriteInfo = {
			.size = (buffers.ui.allocatedQuads - buffers.ui.freeQuads) * 4 * sizeof(UiVertex),
			.data = buffers.ui.vertexData,
			.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
		};
		const LunaBufferWriteInfo indexBufferWriteInfo = {
			.size = (buffers.ui.allocatedQuads - buffers.ui.freeQuads) * 6 * sizeof(uint32_t),
			.data = buffers.ui.indexData,
			.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_INDEX_BUFFER,
		};
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.ui.vertexBuffer, &vertexBufferWriteInfo),
				   "Failed to write UI vertex buffer!");
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.ui.indexBuffer, &indexBufferWriteInfo),
				   "Failed to write UI index buffer!");
	}

	const VkExtent2D extent = lunaGetSwapchainExtent();

	if (!renderPassStarted)
	{
		const LunaRenderPassBeginInfo beginInfo = {
			.renderArea.extent = extent,
			.depthAttachmentClearValue.depthStencil.depth = 1,
		};
		VulkanTest(lunaBeginRenderPass(device, commandBuffer, renderPass, &beginInfo), "Failed to begin render pass!");
		lunaNextSubpass(commandBuffer); // Skip the depth prepass since we aren't using depth anyway
	}

	if (buffers.ui.freeQuads != buffers.ui.allocatedQuads)
	{
		VK_BeginDebugLabel("UI");

		const VkViewport viewport = {
			.width = (float)extent.width,
			.height = (float)extent.height,
			.maxDepth = 1,
		};
		const LunaViewportBindInfo viewportBindInfo = {
			.viewportCount = 1,
			.viewports = &viewport,
		};
		const VkRect2D scissor = {
			.extent = extent,
		};
		const LunaScissorBindInfo scissorBindInfo = {
			.scissorCount = 1,
			.scissors = &scissor,
		};
		const LunaDynamicStateBindInfo dynamicStateBindInfos[] = {
			{
				.dynamicStateType = VK_DYNAMIC_STATE_VIEWPORT,
				.bindInfo.viewportBindInfo = &viewportBindInfo,
			},
			{
				.dynamicStateType = VK_DYNAMIC_STATE_SCISSOR,
				.bindInfo.scissorBindInfo = &scissorBindInfo,
			},
		};
		const LunaGraphicsPipelineBindInfo pipelineBindInfo = {
			.descriptorSetBindInfo.descriptorSetCount = 1,
			.descriptorSetBindInfo.descriptorSets = &descriptorSets.common.set,
			.dynamicStateCount = ArrayLength(dynamicStateBindInfos),
			.dynamicStates = dynamicStateBindInfos,
		};
		const LunaDrawIndexedInfo drawInfo = {
			.pipeline = pipelines.ui,
			.pipelineBindInfo = &pipelineBindInfo,
			.indexCount = (buffers.ui.allocatedQuads - buffers.ui.freeQuads) * 6,
			.instanceCount = 1,
		};
		VulkanTest(lunaDrawBufferIndexed(device,
										 commandBuffer,
										 buffers.ui.vertexBuffer,
										 buffers.ui.indexBuffer,
										 VK_INDEX_TYPE_UINT32,
										 &drawInfo),
				   "Failed to draw UI!");

		VK_EndDebugLabel();
	}

	lunaEndRenderPass(commandBuffer);

	const LunaPresentInfo presentInfo = {};
	const VkPipelineStageFlags2 waitStage = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
	const LunaCommandBufferSubmitInfo submitInfo = {
		.queue = queue,
		.waitSemaphoreCount = 1,
		.waitSemaphores = &semaphore,
		.waitDstStageMasks = &waitStage,
		.signalSemaphoreCount = 1,
		.signalSemaphores = &semaphore,
	};

	VulkanTestResizeSwapchain(lunaEndFrame(device, commandBuffer, &presentInfo, &submitInfo),
							  "Failed to present swapchain!");

	if (debugUtils)
	{
		const VkDebugUtilsLabelEXT label = {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,
			.pLabelName = "End frame",
		};
		vkQueueInsertDebugUtilsLabelEXT(queue, &label);
	}

	return true;
}

void VK_Cleanup()
{
	LogDebug("Cleaning up Vulkan renderer...\n");
	VulkanTest(lunaDeviceWaitIdle(device), "Failed to wait for device idle!");
	if (enableRaytracing)
	{
		CleanupRayTracing();
	}
	free(buffers.ui.vertexData);
	free(buffers.ui.indexData);
	CreateShadowMapRenderPass(NULL);
	VulkanTest(lunaDestroyInstance(), "Cleanup failed!");
}

/**
 * Loads a map into VRAM. This function is responsible for
 *  1. Ensuring that the target buffers are large enough to hold the data, and resizing as needed
 *  2. Copying the data out of the Map struct and into VRAM, using temporary CPU-side buffers in order to combine
 *      all map models into one large vertex buffer and one large index buffer
 *  3. Copying any data that is only required once per material into the @c perMaterialData buffer
 *  4. Generating the @c VkDrawIndexedIndirectCommand structures that are stored in the @c drawInfo buffer
 *  5. Setting the initial state for any relevant descriptor sets or push constants
 * @todo This function should set the initial state for any descriptor sets and push constants
 * @param map The map to load
 * @return @c VK_SUCCESS if the map was successfully loaded, or a meaningful result code otherwise
 */
void VK_LoadMap(const Map *map)
{
	VulkanTest(lunaResetCommandBuffer(device, commandBuffer, 0), "Failed to reset command buffer!");
	ListClear(dynamicLights);
	if (map == NULL)
	{
		lunaDestroyImage(device, lightmap);
		lightmap = LUNA_NULL_HANDLE;
		loadedMap = NULL;
		return;
	}

	VulkanTest(lunaBeginSingleUseCommandBuffer(device, commandBuffer),
			   "Failed to begin command buffer for loading map!");

	LoadLights(map);
	LoadLightmap(map);
	CreateShadowMaps(map);
	LoadMapModelsToBuffer(map->modelCount, map->models, true, &buffers.opaqueMap);
	LoadMapModelsToBuffer(map->modelCount, map->models, false, &buffers.map);
	if (enableRaytracing)
	{
		ClearTempBuffers();
		LoadMapForRaytracing(map);
	}
	LoadModelToBuffer(map->viewmodel.model, 0, map->viewmodel.modelSkin, &buffers.viewmodel);
	LoadActors(&map->actors);
	UpdateGlobalLightingUniform(map);
	UpdateFogUniform(map);

	if (map->renderSky)
	{
		LoadSky(LoadModel(MODEL("sky")));
		skyTextureIndex = TextureIndex(map->skyTexture);
	}

	loadedMap = map;

	const VkPipelineStageFlags2 waitStage = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
	const LunaCommandBufferSubmitInfo submitInfo = {
		.queue = queue,
		.waitSemaphoreCount = 1,
		.waitSemaphores = &semaphore,
		.waitDstStageMasks = &waitStage,
		.signalSemaphoreCount = 1,
		.signalSemaphores = &semaphore,
	};
	VulkanTest(lunaEndAndSubmitCommandBuffer(device, commandBuffer, &submitInfo),
			   "Failed to submit command buffer after loading map!");
}

void VK_AddDynamicLight(const DynamicLight *light)
{
	assert(light);
	// A dynamic directional light doesn't make sense just don't do it
	assert(light->light.type != LIGHT_TYPE_DIRECTIONAL);
	// You can't add the same dynamic light twice
	assert(dynamicLights.length == 0 || ListFind(dynamicLights, light) >= dynamicLights.length);
	// Internal state check
	assert(dynamicLightsToAdd.data);

	ListLock(dynamicLightsToAdd);

	if (dynamicLightsToAdd.length == 0 || ListFind(dynamicLightsToAdd, light) >= dynamicLightsToAdd.length)
	{
		ListAdd(dynamicLightsToAdd, light);
		pendingTasks |= PENDING_TASK_ADD_OR_REMOVE_DYNAMIC_LIGHTS;
	}

	ListUnlock(dynamicLightsToAdd);
}

void VK_RemoveDynamicLight(const DynamicLight *light)
{
	assert(light);
	assert((dynamicLights.length != 0 && ListFind(dynamicLights, light) < dynamicLights.length) ||
		   (dynamicLightsToAdd.length != 0 && ListFind(dynamicLightsToAdd, light) < dynamicLightsToAdd.length));
	assert(dynamicLightsToRemove.data);

	ListLock(dynamicLightsToRemove);
	if (dynamicLightsToRemove.length == 0 || ListFind(dynamicLightsToRemove, light) >= dynamicLightsToRemove.length)
	{
		ListAdd(dynamicLightsToRemove, light);
		pendingTasks |= PENDING_TASK_ADD_OR_REMOVE_DYNAMIC_LIGHTS;
	}
	ListUnlock(dynamicLightsToRemove);
}

bool VK_HasRaytracingSupport()
{
	return rayQuerySupported;
}

bool VK_SetRaytracing(const bool enabled)
{
	if (enabled && !rayQuerySupported)
	{
		ShowWarning("Unable to enable raytracing", "Unable to enable raytracing on unsupported hardware!");
		return false;
	}
	enableRaytracing = enabled;
#ifdef SHADER_DEFINES
#error "hey I'm using that :("
#endif
#define SHADER_DEFINES "#define USE_CLUSTERED\n#define TRUE_ALPHA_SHADOWS\n"
	SetPreamble(enabled ? "#define USE_RAYTRACING\n" SHADER_DEFINES : SHADER_DEFINES);
#undef SHADER_DEFINES

	if (enableRaytracing)
	{
		rendererQueuedActions |= QUEUED_ACTION_CLEAR_ALL_MODELS;
		pendingTasks &= ~PENDING_TASK_CLEANUP_RAYTRACING;
		pendingTasks |= PENDING_TASK_INIT_MAP_RAYTRACING;
		InitRayTracing();
	} else
	{
		pendingTasks |= PENDING_TASK_CLEANUP_RAYTRACING;
	}

	return true;
}

void VK_UpdateViewportSize()
{
	VulkanTest(lunaDeviceWaitIdle(device), "Failed to wait for device to become idle!");
	const Vector2 windowSize = ActualWindowSizeIgnoreDPI();
	const LunaSwapchainResizeInfo swapchainResizeInfo = {
		.newSize.width = (uint32_t)windowSize.x,
		.newSize.height = (uint32_t)windowSize.y,
		.renderPassCount = 1,
		.renderPasses = &renderPass,
		.queueFamilyIndexCount = 1,
		.queueFamilyIndices = &queueFamilyIndex,
	};
	VulkanTest(lunaResizeSwapchain(device, &swapchainResizeInfo), "Failed to resize swapchain!");
}

inline void VK_Minimize()
{
	minimized = true;
}

inline void VK_Restore()
{
	minimized = false;
}

void VK_DrawColoredQuad(const int32_t x, const int32_t y, const int32_t w, const int32_t h, const Color color)
{
	DrawRectInternal(VK_X_TO_NDC(x), VK_Y_TO_NDC(y), VK_X_TO_NDC(x + w), VK_Y_TO_NDC(y + h), 0, 0, 0, 0, &color, -1);
}

void VK_DrawColoredQuadsBatched(const float *vertices, const int32_t quadCount, const Color color)
{
	for (int32_t i = 0; i < quadCount; i++)
	{
		const uint32_t index = i * 8;
		const mat4 matrix = {
			{vertices[index + 0], vertices[index + 1], 0, 0},
			{vertices[index + 2], vertices[index + 3], 0, 0},
			{vertices[index + 4], vertices[index + 5], 0, 0},
			{vertices[index + 6], vertices[index + 7], 0, 0},
		};
		DrawQuadInternal(matrix, &color, -1);
	}
}

void VK_DrawTexturedQuad(const int32_t x, const int32_t y, const int32_t w, const int32_t h, const char *texture)
{
	DrawRectInternal(VK_X_TO_NDC(x),
					 VK_Y_TO_NDC(y),
					 VK_X_TO_NDC(x + w),
					 VK_Y_TO_NDC(y + h),
					 0,
					 0,
					 1,
					 1,
					 &COLOR_WHITE,
					 TextureIndex(texture));
}

void VK_DrawTexturedQuadMod(const int32_t x,
							const int32_t y,
							const int32_t w,
							const int32_t h,
							const char *texture,
							const Color *color)
{
	DrawRectInternal(VK_X_TO_NDC(x),
					 VK_Y_TO_NDC(y),
					 VK_X_TO_NDC(x + w),
					 VK_Y_TO_NDC(y + h),
					 0,
					 0,
					 1,
					 1,
					 color,
					 TextureIndex(texture));
}

void VK_DrawTexturedQuadRegion(const int32_t x,
							   const int32_t y,
							   const int32_t w,
							   const int32_t h,
							   const int32_t regionX,
							   const int32_t regionY,
							   const int32_t regionW,
							   const int32_t regionH,
							   const char *texture)
{
	const Image *image = LoadImage(texture);

	const float startU = (float)regionX / (float)image->width;
	const float startV = (float)regionY / (float)image->height;

	DrawRectInternal(VK_X_TO_NDC(x),
					 VK_Y_TO_NDC(y),
					 VK_X_TO_NDC(x + w),
					 VK_Y_TO_NDC(y + h),
					 startU,
					 startV,
					 startU + (float)regionW / (float)image->width,
					 startV + (float)regionH / (float)image->height,
					 &COLOR_WHITE,
					 ImageIndex(image));
}

void VK_DrawTexturedQuadRegionMod(const int32_t x,
								  const int32_t y,
								  const int32_t w,
								  const int32_t h,
								  const int32_t regionX,
								  const int32_t regionY,
								  const int32_t regionW,
								  const int32_t regionH,
								  const char *texture,
								  const Color color)
{
	const Image *image = LoadImage(texture);

	const float startU = (float)regionX / (float)image->width;
	const float startV = (float)regionY / (float)image->height;

	DrawRectInternal(VK_X_TO_NDC(x),
					 VK_Y_TO_NDC(y),
					 VK_X_TO_NDC(x + w),
					 VK_Y_TO_NDC(y + h),
					 startU,
					 startV,
					 startU + (float)regionW / (float)image->width,
					 startV + (float)regionH / (float)image->height,
					 &color,
					 ImageIndex(image));
}

void VK_DrawTexturedQuadsBatched(const float *vertices, const int32_t quadCount, const char *texture, const Color color)
{
	const uint32_t textureIndex = TextureIndex(texture);
	for (int32_t i = 0; i < quadCount; i++)
	{
		DrawQuadInternal((vec4 *)(vertices + i * 16), &color, textureIndex);
	}
}

void VK_DrawLine(const Vector2 start, const Vector2 end, const float thickness, const Color color)
{
	const float dx = end.x - start.x;
	const float dy = end.y - start.y;
	const float distance = 2.0f * sqrtf(dx * dx + dy * dy);

	const mat4 matrix = {
		{
			VK_X_TO_NDC(-thickness * dy / distance + start.x),
			VK_Y_TO_NDC(thickness * dx / distance + start.y),
			0,
			0,
		},
		{
			VK_X_TO_NDC(-thickness * dy / distance + end.x),
			VK_Y_TO_NDC(thickness * dx / distance + end.y),
			0,
			0,
		},
		{
			VK_X_TO_NDC(thickness * dy / distance + end.x),
			VK_Y_TO_NDC(-thickness * dx / distance + end.y),
			0,
			0,
		},
		{
			VK_X_TO_NDC(thickness * dy / distance + start.x),
			VK_Y_TO_NDC(-thickness * dx / distance + start.y),
			0,
			0,
		},
	};
	DrawQuadInternal(matrix, &color, -1);
}

void VK_DrawRectOutline(const Vector2 position, const Vector2 size, const float thickness, const Color color)
{
	const float halfThickness = thickness / 2.0f;
	const float left = position.x + halfThickness;
	const float right = position.x + size.x;
	const float top = position.y - halfThickness;
	const float bottom = position.y + size.y;
	const float horizontalRight = right - halfThickness;
	const float verticalBottom = position.y + size.y + halfThickness;
	VK_DrawLine(v2(left, position.y), v2(horizontalRight, position.y), thickness, color);
	VK_DrawLine(v2(left, bottom), v2(horizontalRight, bottom), thickness, color);
	VK_DrawLine(v2(position.x, top), v2(position.x, verticalBottom), thickness, color);
	VK_DrawLine(v2(right, top), v2(right, verticalBottom), thickness, color);
}

void VK_DrawUiTriangles(const UiTriangleArray *triangleArray, const char *texture, const Color color)
{
	// Good enough for now
	const size_t quadCount = triangleArray->indexCount / 6;
	EnsureSpaceForUiElements(quadCount);

	const size_t vertexOffset = (buffers.ui.allocatedQuads - buffers.ui.freeQuads) * 4;
	UiVertex *vertices = buffers.ui.vertexData + vertexOffset;
	uint32_t *indices = buffers.ui.indexData + (buffers.ui.allocatedQuads - buffers.ui.freeQuads) * 6;

	for (size_t i = 0; i < triangleArray->vertexCount; i++)
	{
		memcpy(vertices + i, triangleArray->vertices[i], sizeof(*triangleArray->vertices));
		vertices[i].r = color.r;
		vertices[i].g = color.g;
		vertices[i].b = color.b;
		vertices[i].a = color.a;
		vertices[i].textureIndex = TextureIndex(texture);
	}
	for (size_t i = 0; i < triangleArray->indexCount / 3; i++)
	{
		indices[i * 3 + 0] = triangleArray->indices[i][0] + vertexOffset;
		indices[i * 3 + 1] = triangleArray->indices[i][1] + vertexOffset;
		indices[i * 3 + 2] = triangleArray->indices[i][2] + vertexOffset;
	}

	buffers.ui.freeQuads -= quadCount;
}

void VK_DrawJoltDebugRendererLine(const Vector3 *from, const Vector3 *to, const uint32_t color)
{
#ifdef JPH_DEBUG_RENDERER
	if (buffers.debugDrawLines.allocatedSize < buffers.debugDrawLines.bytesUsed + sizeof(DebugDrawVertex) * 2)
	{
		buffers.debugDrawLines.allocatedSize += sizeof(DebugDrawVertex) * 2 * 16;

		DebugDrawVertex *newVertices = realloc(buffers.debugDrawLines.vertices, buffers.debugDrawLines.allocatedSize);
		CheckAlloc(newVertices);
		buffers.debugDrawLines.vertices = newVertices;
	}

	const float a = 1;
	const float r = (float)(color >> 16 & 0xFF) / 255.0f;
	const float g = (float)(color >> 8 & 0xFF) / 255.0f;
	const float b = (float)(color & 0xFF) / 255.0f;

	DebugDrawVertex *bufferVertices = buffers.debugDrawLines.vertices + buffers.debugDrawLines.bytesUsed;

	bufferVertices[0] = (DebugDrawVertex){
		.position = *from,
		.color = {r, g, b, a},
	};
	bufferVertices[1] = (DebugDrawVertex){
		.position = *to,
		.color = {r, g, b, a},
	};

	buffers.debugDrawLines.bytesUsed += 2 * sizeof(DebugDrawVertex);
#else
	(void)from;
	(void)to;
	(void)color;
#endif
}

void VK_DrawJoltDebugRendererTriangle(const Vector3 *vertices, const uint32_t color)
{
#ifdef JPH_DEBUG_RENDERER
	if (buffers.debugDrawTriangles.allocatedSize < buffers.debugDrawTriangles.bytesUsed + sizeof(DebugDrawVertex) * 3)
	{
		buffers.debugDrawTriangles.allocatedSize += sizeof(DebugDrawVertex) * 3 * 16;

		DebugDrawVertex *newVertices = realloc(buffers.debugDrawTriangles.vertices,
											   buffers.debugDrawTriangles.allocatedSize);
		CheckAlloc(newVertices);
		buffers.debugDrawTriangles.vertices = newVertices;
	}

	const float a = 0.5f;
	const float r = (float)(color >> 16 & 0xFF) / 255.0f;
	const float g = (float)(color >> 8 & 0xFF) / 255.0f;
	const float b = (float)(color & 0xFF) / 255.0f;

	DebugDrawVertex *bufferVertices = buffers.debugDrawTriangles.vertices + buffers.debugDrawTriangles.bytesUsed;

	bufferVertices[0] = (DebugDrawVertex){
		.position = vertices[0],
		.color = {r, g, b, a},
	};
	bufferVertices[1] = (DebugDrawVertex){
		.position = vertices[1],
		.color = {r, g, b, a},
	};
	bufferVertices[2] = (DebugDrawVertex){
		.position = vertices[2],
		.color = {r, g, b, a},
	};

	buffers.debugDrawTriangles.bytesUsed += 3 * sizeof(DebugDrawVertex);
#else
	(void)vertices;
	(void)color;
#endif
}
