// Created by NBT22 on 1/23/26.
//

#include <assert.h>
#include <engine/assets/ModelLoader.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/graphics/vulkan/VulkanActors.h>
#include <engine/graphics/vulkan/VulkanHelpers.h>
#include <engine/graphics/vulkan/VulkanModel.h>
#include <engine/graphics/vulkan/VulkanRayTracing.h>
#include <engine/helpers/AllocHelpers.h>
#include <engine/helpers/MathEx.h>
#include <engine/physics/PhysicsThread.h>
#include <engine/structs/Actor.h>
#include <engine/structs/ActorWall.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/List.h>
#include <engine/structs/Vector2.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Logging.h>
#include <float.h>
#include <joltc/Math/Mat44.h>
#include <joltc/Math/Quat.h>
#include <joltc/Math/Vector3.h>
#include <luna/luna.h>
#include <luna/lunaBuffer.h>
#include <luna/lunaTypes.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan_core.h>

typedef struct
{
	/// A pointer to the VkDrawIndexedIndirectCommand structure used for drawing this material as shaded
	VkDrawIndexedIndirectCommand *shadedDrawInfo;
	/// A pointer to the VkDrawIndexedIndirectCommand structure used for drawing this material as unshaded
	VkDrawIndexedIndirectCommand *unshadedDrawInfo;
} MaterialSlotData;

typedef struct
{
	/// The number of instances
	uint32_t instanceCount;
	/// A list of @c MaterialSlotData structures, indexed using a material slot index
	List materialSlots;
} LodMaterialSlotsData;

typedef struct
{
	List *lodInstanceCounts;
	uint32_t modelInstanceCount;
	uint32_t shadedModelInstanceCount;
	uint32_t unshadedModelInstanceCount;
	uint32_t modelDrawCount;
	uint32_t shadedWallsInstanceCount;
	uint32_t unshadedWallsInstanceCount;
	bool shouldReallocModels;
	bool shouldReallocShadedWalls;
	bool shouldReallocUnshadedWalls;
} InstanceDataReallocInfo;

/// A list of @c LodMaterialSlotsData structures, indexed using a lod id
static List lodMaterialSlotsData;

static uint32_t *shadedModelsInstanceIndices;
static uint32_t *unshadedModelsInstanceIndices;
static ActorModelInstanceData *modelsInstanceData;
static VkDrawIndexedIndirectCommand *shadedModelsDrawInfo;
static VkDrawIndexedIndirectCommand *unshadedModelsDrawInfo;
static ModelActorCullingInfo *shadedModelsCullingInfo;
static ModelActorCullingInfo *unshadedModelsCullingInfo;
static ActorWallInstanceData *wallsInstanceData;
static CullingInfo *shadedWallsCullingInfo;
static CullingInfo *unshadedWallsCullingInfo;
static VkAccelerationStructureInstanceKHR *modelBlasInstances;
static VkAccelerationStructureInstanceKHR *wallBlasInstances;

void InitActorLoadingVariables()
{
	ListInit(lodMaterialSlotsData, LIST_POINTER);
}

void ClearActorLodMaterialSlotsData()
{
	for (size_t i = 0; i < lodMaterialSlotsData.length; i++)
	{
		LodMaterialSlotsData *materialSlotData = ListGetPointer(lodMaterialSlotsData, i);
		ListAndContentsFree(materialSlotData->materialSlots);
	}
	ListAndContentsFree(lodMaterialSlotsData);
}

void LoadActors(const LockingList *actors)
{
	buffers.actorWalls.shadedInstanceCount = 0;
	buffers.actorWalls.unshadedInstanceCount = 0;

	ListLock(*actors);
	for (size_t i = 0; i < actors->length; i++)
	{
		const Actor *actor = ListGetPointer(*actors, i);
		if (actor->hasModel)
		{
			LoadModelLods(actor->model);
		}
	}
	ListUnlock(*actors);
}

static inline bool ShouldReallocInstanceData(const LockingList *actors, InstanceDataReallocInfo *reallocInfo)
{
	ListInit(*reallocInfo->lodInstanceCounts, LIST_UINT32);
	for (size_t i = 0; i < actors->length; i++)
	{
		const Actor *actor = ListGetPointer(*actors, i);
		if (!actor->visible)
		{
			continue;
		}
		if (actor->hasModel)
		{
			reallocInfo->modelInstanceCount += actor->model->materialSlotCount;
			const uint32_t lodId = actor->model->lods[actor->currentLod].id;
			while (lodId >= reallocInfo->lodInstanceCounts->length)
			{
				ListAdd(*reallocInfo->lodInstanceCounts, 0);
			}
			const uint32_t currentInstanceCount = ListGetUint32(*reallocInfo->lodInstanceCounts, lodId);
			if (currentInstanceCount == 0)
			{
				reallocInfo->modelDrawCount += actor->model->materialSlotCount;
				if (lodId < lodMaterialSlotsData.length)
				{
					const LodMaterialSlotsData *materialSlotDatas = ListGetPointer(lodMaterialSlotsData, lodId);
					for (uint32_t j = 0; j < materialSlotDatas->materialSlots.length; j++)
					{
						const MaterialSlotData *materialSlotData = ListGetPointer(materialSlotDatas->materialSlots, j);
						materialSlotData->shadedDrawInfo->instanceCount = 0;
						materialSlotData->unshadedDrawInfo->instanceCount = 0;
						materialSlotData->unshadedDrawInfo->firstInstance = materialSlotData->shadedDrawInfo
																					->firstInstance;
					}
				}
			}
			ListSet(*reallocInfo->lodInstanceCounts, lodId, currentInstanceCount + 1);
		} else if (actor->wall)
		{
			if (actor->wall->unshaded)
			{
				reallocInfo->unshadedWallsInstanceCount++;
			} else
			{
				reallocInfo->shadedWallsInstanceCount++;
			}
		}
	}

	reallocInfo->shouldReallocShadedWalls = reallocInfo->shadedWallsInstanceCount !=
											buffers.actorWalls.shadedInstanceCount;
	reallocInfo->shouldReallocUnshadedWalls = reallocInfo->unshadedWallsInstanceCount !=
											  buffers.actorWalls.unshadedInstanceCount;

	if (frustumCount != allocatedBufferCount)
	{
		reallocInfo->shouldReallocModels = true;
		reallocInfo->shouldReallocShadedWalls = true;
		reallocInfo->shouldReallocUnshadedWalls = true;
		return true;
	}

	if (reallocInfo->lodInstanceCounts->length != lodMaterialSlotsData.length)
	{
		reallocInfo->shouldReallocModels = true;
		return true;
	}

	for (uint32_t i = 0; i < reallocInfo->lodInstanceCounts->length; i++)
	{
		const uint32_t instanceCount = ListGetUint32(*reallocInfo->lodInstanceCounts, i);
		const LodMaterialSlotsData *materialSlotDatas = ListGetPointer(lodMaterialSlotsData, i);
		if (instanceCount != materialSlotDatas->instanceCount)
		{
			reallocInfo->shouldReallocModels = true;
			return true;
		}
	}

	return reallocInfo->shouldReallocShadedWalls || reallocInfo->shouldReallocUnshadedWalls;
}

static inline void ReallocateInstanceData(const LockingList *actors, const InstanceDataReallocInfo *reallocInfo)
{
	const uint32_t instanceIndicesBytes = reallocInfo->modelInstanceCount * sizeof(uint32_t);
	const uint32_t drawInfoBytes = reallocInfo->modelDrawCount * sizeof(VkDrawIndexedIndirectCommand);
	const uint32_t cullingInfoBytes = sizeof(uint32_t) +
									  reallocInfo->modelInstanceCount * sizeof(ModelActorCullingInfo);

	if (reallocInfo->shouldReallocModels)
	{
		free(shadedModelsInstanceIndices);
		free(unshadedModelsInstanceIndices);
		AvxAlignedFree(modelsInstanceData);
		free(shadedModelsDrawInfo);
		free(unshadedModelsDrawInfo);
		free(shadedModelsCullingInfo);
		free(unshadedModelsCullingInfo);
		free(modelBlasInstances);
		free(wallBlasInstances);

		shadedModelsInstanceIndices = malloc(instanceIndicesBytes);
		CheckAlloc(shadedModelsInstanceIndices);
		unshadedModelsInstanceIndices = malloc(instanceIndicesBytes);
		CheckAlloc(unshadedModelsInstanceIndices);
		modelsInstanceData = AvxAlignedCalloc(reallocInfo->modelInstanceCount * sizeof(ActorModelInstanceData));
		CheckAlloc(modelsInstanceData);
		shadedModelsDrawInfo = calloc(1, drawInfoBytes);
		CheckAlloc(shadedModelsDrawInfo);
		unshadedModelsDrawInfo = calloc(1, drawInfoBytes);
		CheckAlloc(unshadedModelsDrawInfo);
		shadedModelsCullingInfo = malloc(cullingInfoBytes);
		CheckAlloc(shadedModelsCullingInfo);
		unshadedModelsCullingInfo = malloc(cullingInfoBytes);
		CheckAlloc(unshadedModelsCullingInfo);
		modelBlasInstances = calloc(reallocInfo->modelInstanceCount, sizeof(VkAccelerationStructureInstanceKHR));
		CheckAlloc(modelBlasInstances);
		wallBlasInstances = calloc(reallocInfo->shadedWallsInstanceCount + reallocInfo->unshadedWallsInstanceCount,
								   sizeof(VkAccelerationStructureInstanceKHR));
		CheckAlloc(wallBlasInstances);

		ClearActorLodMaterialSlotsData();
		ListInit(lodMaterialSlotsData, LIST_POINTER);
		for (size_t i = 0; i < reallocInfo->lodInstanceCounts->length; i++)
		{
			LodMaterialSlotsData *materialSlotsData = malloc(sizeof(LodMaterialSlotsData));
			materialSlotsData->instanceCount = ListGetUint32(*reallocInfo->lodInstanceCounts, i);
			ListInit(materialSlotsData->materialSlots, LIST_POINTER);
			ListAdd(lodMaterialSlotsData, materialSlotsData);
		}
	}

	size_t instanceDataOffset = 0;
	size_t drawInfoOffset = 0;
	for (size_t i = 0; i < actors->length; i++)
	{
		const Actor *actor = ListGetPointer(*actors, i);
		if (!actor->visible)
		{
			continue;
		}
		if (actor->hasModel && reallocInfo->shouldReallocModels)
		{
			const uint32_t lodId = actor->model->lods[actor->currentLod].id;
			if (ListFind(loadedModelIds, actor->model->id) == SIZE_MAX)
			{
				LoadModelLods(actor->model);
			}
			LodMaterialSlotsData *materialSlotsData = ListGetPointer(lodMaterialSlotsData, lodId);
			if (materialSlotsData->materialSlots.length == 0)
			{
				List *materialSlotsVertexData = &ListGetNestedList(lodMaterialSlotsVertexData, lodId);
				for (uint32_t j = 0; j < actor->model->materialSlotCount; j++)
				{
					const MaterialSlotVertexData *materialSlotVertexData = ListGetPointer(*materialSlotsVertexData, j);
					MaterialSlotData *materialSlotData = malloc(sizeof(MaterialSlotData));
					materialSlotData->shadedDrawInfo = shadedModelsDrawInfo + drawInfoOffset;
					materialSlotData->shadedDrawInfo->indexCount = materialSlotVertexData->indexCount;
					materialSlotData->shadedDrawInfo->instanceCount = 0;
					materialSlotData->shadedDrawInfo->firstIndex = materialSlotVertexData->firstIndex;
					materialSlotData->shadedDrawInfo->vertexOffset = materialSlotVertexData->vertexOffset;
					materialSlotData->shadedDrawInfo->firstInstance = instanceDataOffset;
					materialSlotData->unshadedDrawInfo = unshadedModelsDrawInfo + drawInfoOffset;
					*materialSlotData->unshadedDrawInfo = *materialSlotData->shadedDrawInfo;
					ListAdd(materialSlotsData->materialSlots, materialSlotData);
					drawInfoOffset++;
					instanceDataOffset += materialSlotsData->instanceCount;
				}
			} else
			{
				for (uint32_t j = 0; j < actor->model->materialSlotCount; j++)
				{
					MaterialSlotData *materialSlotData = ListGetPointer(materialSlotsData->materialSlots, j);
					materialSlotData->shadedDrawInfo->instanceCount = 0;
					materialSlotData->unshadedDrawInfo->instanceCount = 0;
					materialSlotData->unshadedDrawInfo->firstInstance = materialSlotData->shadedDrawInfo->firstInstance;
				}
			}
		}
	}

	if (reallocInfo->shouldReallocModels)
	{
		VulkanTest(lunaResizeBuffer(device, &buffers.actorModels.shadedCullingInfo, cullingInfoBytes),
				   "Failed to resize actor models shaded culling info buffer!");
		VulkanTest(lunaResizeBuffer(device, &buffers.actorModels.unshadedCullingInfo, cullingInfoBytes),
				   "Failed to resize actor models unshaded culling info buffer!");
		VulkanTest(lunaResizeBuffer(device, &buffers.actorModels.shadedUnculledInstanceIndices, instanceIndicesBytes),
				   "Failed to resize actor models unculled shaded instance indices buffer!");
		VulkanTest(lunaResizeBuffer(device, &buffers.actorModels.unshadedUnculledInstanceIndices, instanceIndicesBytes),
				   "Failed to resize actor models unculled unshaded instance indices buffer!");
		for (uint32_t i = 0; i < frustumCount; i++)
		{
			LunaBuffer *shadedInstanceIndices = (LunaBuffer *)&ListGetPointer(buffers.actorModels.shadedInstanceIndices,
																			  i);
			LunaBuffer *unshadedInstanceIndices = (LunaBuffer *)&ListGetPointer(buffers.actorModels
																						.unshadedInstanceIndices,
																				i);
			LunaBuffer *shadedDrawInfo = (LunaBuffer *)&ListGetPointer(buffers.actorModels.shadedDrawInfo, i);
			LunaBuffer *unshadedDrawInfo = (LunaBuffer *)&ListGetPointer(buffers.actorModels.unshadedDrawInfo, i);

			VulkanTest(lunaResizeBuffer(device, shadedInstanceIndices, instanceIndicesBytes),
					   "Failed to resize actor models shaded instance indices buffer!");
			VulkanTest(lunaResizeBuffer(device, unshadedInstanceIndices, instanceIndicesBytes),
					   "Failed to resize actor models unshaded instance indices buffer!");
			VulkanTest(lunaResizeBuffer(device, shadedDrawInfo, drawInfoBytes),
					   "Failed to resize actor models shaded draw info buffer!");
			VulkanTest(lunaResizeBuffer(device, unshadedDrawInfo, drawInfoBytes),
					   "Failed to resize actor models unshaded draw info buffer!");

			const uint32_t instanceIndicesShadedIndex = PER_FRUSTUM_BUFFER_COUNT * i +
														PER_FRUSTUM_BUFFER_MODEL_ACTOR_INSTANCE_INDICES_OFFSET;
			const uint32_t drawInfoShadedIndex = PER_FRUSTUM_BUFFER_COUNT * i +
												 PER_FRUSTUM_BUFFER_MODEL_ACTOR_DRAW_INFO_OFFSET;
			ListSet(perFrustumBuffersHandles, instanceIndicesShadedIndex, *shadedInstanceIndices);
			ListSet(perFrustumBuffersHandles, instanceIndicesShadedIndex + 1, *unshadedInstanceIndices);
			ListSet(perFrustumBuffersHandles, drawInfoShadedIndex, *shadedDrawInfo);
			ListSet(perFrustumBuffersHandles, drawInfoShadedIndex + 1, *unshadedDrawInfo);

			FrustumCullingData *frustum = &frustumCullingDatas[i];
			frustum->shadedActorModelsCullingInfo = lunaGetBufferDeviceAddress(device,
																			   buffers.actorModels.shadedCullingInfo);
			frustum->shadedActorModelsUnculledInstanceIndices = lunaGetBufferDeviceAddress(
					device,
					buffers.actorModels.shadedUnculledInstanceIndices);
			frustum->shadedActorModelsInstanceIndices = lunaGetBufferDeviceAddress(device, *shadedInstanceIndices);
			frustum->shadedActorModelsDrawInfo = lunaGetBufferDeviceAddress(device, *shadedDrawInfo);

			frustum->unshadedActorModelsCullingInfo = lunaGetBufferDeviceAddress(device,
																				 buffers.actorModels
																						 .unshadedCullingInfo);
			frustum->unshadedActorModelsUnculledInstanceIndices = lunaGetBufferDeviceAddress(
					device,
					buffers.actorModels.unshadedUnculledInstanceIndices);
			frustum->unshadedActorModelsInstanceIndices = lunaGetBufferDeviceAddress(device, *unshadedInstanceIndices);
			frustum->unshadedActorModelsDrawInfo = lunaGetBufferDeviceAddress(device, *unshadedDrawInfo);
		}

		VulkanTest(lunaResizeBuffer(device,
									&buffers.actorModels.instanceData,
									reallocInfo->modelInstanceCount * sizeof(ActorModelInstanceData)),
				   "Failed to resize actor models instance data buffer!");
		UpdateInstanceDatasUniform();
	}

	if (reallocInfo->shouldReallocShadedWalls)
	{
		buffers.actorWalls.shadedInstanceCount = reallocInfo->shadedWallsInstanceCount;

		const size_t cullingInfoSize = sizeof(uint32_t) + sizeof(CullingInfo) * buffers.actorWalls.shadedInstanceCount;
		free(shadedWallsCullingInfo);
		shadedWallsCullingInfo = malloc(cullingInfoSize);
		CheckAlloc(shadedWallsCullingInfo);
		VulkanTest(lunaResizeBuffer(device, &buffers.actorWalls.shadedCullingInfo, cullingInfoSize),
				   "Failed to resize shaded actor walls culling info buffer!");
		VulkanTest(lunaWriteUintToBuffer(device,
										 commandBuffer,
										 buffers.actorWalls.shadedCullingInfo,
										 0,
										 buffers.actorWalls.shadedInstanceCount),
				   "Failed to write shaded actor walls culling info to buffer!");

		for (uint32_t i = 0; i < frustumCount; i++)
		{
			LunaBuffer *buffer = (LunaBuffer *)&ListGetPointer(buffers.actorWalls.shadedInstanceIndices, i);
			VulkanTest(lunaResizeBuffer(device, buffer, sizeof(uint32_t) * buffers.actorWalls.shadedInstanceCount),
					   "Failed to resize shaded actor walls instance indices buffer!");
			const uint32_t index = PER_FRUSTUM_BUFFER_COUNT * i + PER_FRUSTUM_BUFFER_WALL_ACTOR_INSTANCE_INDICES_OFFSET;
			ListSet(perFrustumBuffersHandles, index, *buffer);

			frustumCullingDatas[i]
					.shadedActorWallsCullingInfo = lunaGetBufferDeviceAddress(device,
																			  buffers.actorWalls.shadedCullingInfo);
			frustumCullingDatas[i].shadedActorWallsDrawInfo = lunaGetBufferDeviceAddress(
					device,
					(LunaBuffer)ListGetPointer(buffers.actorWalls.shadedDrawInfo, i));
			frustumCullingDatas[i].shadedActorWallsInstanceIndices = lunaGetBufferDeviceAddress(device, *buffer);
		}
	}
	if (reallocInfo->shouldReallocUnshadedWalls)
	{
		buffers.actorWalls.unshadedInstanceCount = reallocInfo->unshadedWallsInstanceCount;

		const size_t cullingInfoSize = sizeof(uint32_t) +
									   sizeof(CullingInfo) * buffers.actorWalls.unshadedInstanceCount;
		free(unshadedWallsCullingInfo);
		unshadedWallsCullingInfo = malloc(cullingInfoSize);
		CheckAlloc(unshadedWallsCullingInfo);
		VulkanTest(lunaResizeBuffer(device, &buffers.actorWalls.unshadedCullingInfo, cullingInfoSize),
				   "Failed to resize unshaded actor walls culling info buffer!");
		VulkanTest(lunaWriteUintToBuffer(device,
										 commandBuffer,
										 buffers.actorWalls.unshadedCullingInfo,
										 0,
										 buffers.actorWalls.unshadedInstanceCount),
				   "Failed to write unshaded actor walls culling info to buffer!");

		for (uint32_t i = 0; i < frustumCount; i++)
		{
			LunaBuffer *buffer = (LunaBuffer *)&ListGetPointer(buffers.actorWalls.unshadedInstanceIndices, i);
			VulkanTest(lunaResizeBuffer(device, buffer, sizeof(uint32_t) * buffers.actorWalls.unshadedInstanceCount),
					   "Failed to resize unshaded actor walls instance indices buffer!");
			const uint32_t index = PER_FRUSTUM_BUFFER_COUNT * i + PER_FRUSTUM_BUFFER_WALL_ACTOR_INSTANCE_INDICES_OFFSET;
			ListSet(perFrustumBuffersHandles, index + 1, *buffer);

			frustumCullingDatas[i]
					.unshadedActorWallsCullingInfo = lunaGetBufferDeviceAddress(device,
																				buffers.actorWalls.unshadedCullingInfo);
			frustumCullingDatas[i].unshadedActorWallsDrawInfo = lunaGetBufferDeviceAddress(
					device,
					(LunaBuffer)ListGetPointer(buffers.actorWalls.unshadedDrawInfo, i));
			frustumCullingDatas[i].unshadedActorWallsInstanceIndices = lunaGetBufferDeviceAddress(device, *buffer);
		}
	}
	if (reallocInfo->shouldReallocShadedWalls || reallocInfo->shouldReallocUnshadedWalls)
	{
		const size_t instanceDataSize = sizeof(ActorWallInstanceData) * (buffers.actorWalls.shadedInstanceCount +
																		 buffers.actorWalls.unshadedInstanceCount);
		free(wallsInstanceData);
		wallsInstanceData = malloc(instanceDataSize);
		CheckAlloc(wallsInstanceData);
		VulkanTest(lunaResizeBuffer(device, &buffers.actorWalls.instanceData, instanceDataSize),
				   "Failed to resize shaded actor walls instance data buffer!");
		UpdateInstanceDatasUniform();
	}

	allocatedBufferCount = frustumCount;
	WriteFrustumCullingDatasBuffer();
}

static inline bool Mat44ToVkTransformMatrix(const JPH_Mat44 *in, VkTransformMatrixKHR *out)
{
	bool blasInstanceChanged = false;
	const float *transformMatrixPtr = &in->m11;
	for (uint32_t row = 0; row < 3; row++)
	{
		for (uint32_t column = 0; column < 4; column++)
		{
			blasInstanceChanged |= fabsf(out->matrix[row][column] - transformMatrixPtr[column * 4 + row]) >
								   2 * FLT_EPSILON;
			out->matrix[row][column] = transformMatrixPtr[column * 4 + row];
		}
	}
	return blasInstanceChanged;
}

static inline bool UpdateActorModelInstanceData(const Actor *actor,
												List *lodInstanceCounts,
												InstanceDataReallocInfo *reallocInfo)
{
	bool blasInstanceChanged = false;

	const ModelLod *lod = &actor->model->lods[actor->currentLod];
	const uint32_t lodId = lod->id;
	const LodMaterialSlotsData *materialSlotsData = ListGetPointer(lodMaterialSlotsData, lodId);
	List *materialSlotsVertexData = &ListGetNestedList(lodMaterialSlotsVertexData, lodId);
	assert(lodInstanceCounts->length == lodMaterialSlotsData.length &&
		   ListGetUint32(*lodInstanceCounts, lodId) <= materialSlotsData->instanceCount);
	assert(actor->model->materialSlotCount == materialSlotsData->materialSlots.length);
	assert(actor->model->materialSlotCount == materialSlotsVertexData->length);
	const uint32_t remainingInstances = ListGetUint32(*lodInstanceCounts, lodId) - 1;
	ListSet(*lodInstanceCounts, lodId, remainingInstances);
	JPH_Mat44 transformMatrix;
	ActorTransformMatrix(actor, &transformMatrix);
	for (uint32_t j = 0; j < materialSlotsData->materialSlots.length; j++)
	{
		const uint32_t skinIndex = actor->currentSkinIndex < actor->model->skinCount ? actor->currentSkinIndex : 0;
		if (skinIndex != actor->currentSkinIndex)
		{
			LogWarning("Actor skin index %u out of bounds! Defaulting to index 0.", actor->currentSkinIndex);
		}
		const uint32_t materialIndex = actor->model->skinMaterialIndices[skinIndex][j];
		const Material *material = &actor->model->materials[materialIndex];
		const MaterialSlotData *materialSlotData = ListGetPointer(materialSlotsData->materialSlots, j);

		const uint32_t instanceIndex = reallocInfo->shadedModelInstanceCount + reallocInfo->unshadedModelInstanceCount;
		ModelActorCullingInfo *cullingInfo;
		switch (material->shader)
		{
			case SHADER_SHADED:
				cullingInfo = &shadedModelsCullingInfo[reallocInfo->shadedModelInstanceCount];
				cullingInfo->drawInfoIndex = materialSlotData->shadedDrawInfo - shadedModelsDrawInfo;
				shadedModelsInstanceIndices[reallocInfo->shadedModelInstanceCount] = instanceIndex;
				materialSlotData->unshadedDrawInfo->firstInstance++;
				reallocInfo->shadedModelInstanceCount++;
				break;
			case SHADER_UNSHADED:
				cullingInfo = &unshadedModelsCullingInfo[reallocInfo->unshadedModelInstanceCount];
				cullingInfo->drawInfoIndex = materialSlotData->unshadedDrawInfo - unshadedModelsDrawInfo;
				unshadedModelsInstanceIndices[reallocInfo->unshadedModelInstanceCount] = instanceIndex;
				reallocInfo->unshadedModelInstanceCount++;
				break;
			default:
				assert(material->shader != SHADER_SKY);
				continue;
		}

		const MaterialSlotVertexData *materialSlotVertexData = ListGetPointer(*materialSlotsVertexData, j);
		ActorModelInstanceData *instanceData = &modelsInstanceData[instanceIndex];
		memcpy(instanceData->transformMatrix, &transformMatrix, sizeof(transformMatrix));
		instanceData->modColor = actor->modColor;
		instanceData->materialColor = material->color;
		instanceData->textureIndex = TextureIndex(material->texture);
		instanceData->vertexBuffer = lunaGetBufferDeviceAddress(device, buffers.modelVertices) +
									 materialSlotVertexData->vertexOffset * sizeof(ModelVertex);
		instanceData->indexBuffer = lunaGetBufferDeviceAddress(device, buffers.modelIndices) +
									materialSlotVertexData->firstIndex * sizeof(uint32_t);

		if (enableRaytracing)
		{
			VkAccelerationStructureInstanceKHR *blasInstance = &modelBlasInstances[instanceIndex];
			blasInstanceChanged |= Mat44ToVkTransformMatrix(&transformMatrix, &blasInstance->transform);
			blasInstance->instanceCustomIndex = (1u << 22) | (instanceIndex & ((1u << 22) - 1));
			const uint32_t mask = material->castsShadows ? 0xFE : 0x01;
			blasInstanceChanged |= blasInstance->mask != mask;
			blasInstance->mask = mask;
			blasInstance->accelerationStructureReference = GetAccelerationStructureDeviceAddress(actor->model, j);
		}

		Vector3 offset = {
			.x = lod->components[j].centerOffset.x,
			.y = lod->components[j].centerOffset.y,
			.z = lod->components[j].centerOffset.z,
		};
		JPH_Quat_Rotate(&actor->previousTickEndTransform.rotation, &offset, &offset);
		Vector3_Add(&actor->previousTickEndTransform.position, &offset, &cullingInfo->position);
		cullingInfo->radius = lod->components[j].radius;
		cullingInfo->castsShadows = material->castsShadows ? VK_TRUE : VK_FALSE;
	}
	return blasInstanceChanged;
}

static inline bool UpdateActorWallInstanceData(const Actor *actor,
											   const uint32_t instanceIndex,
											   CullingInfo *cullingInfo)
{
	const float interpolationFactor = PhysicsInterpolationFactor();
	JPH_Quat rotation;
	JPH_Quat_Slerp(&actor->previousTickStartTransform.rotation,
				   &actor->previousTickEndTransform.rotation,
				   interpolationFactor,
				   &rotation);
	Vector3 position;
	Vector3_MultiplyScalar(&actor->deltaPosition, interpolationFactor, &position);
	Vector3_Add(&actor->previousTickStartTransform.position, &position, &position);
	wallsInstanceData[instanceIndex].position = position;
	wallsInstanceData[instanceIndex].rotationQuat = rotation;
	wallsInstanceData[instanceIndex].modColor = actor->modColor;

	Vector3 centerOffset = {
		.x = wallsInstanceData[instanceIndex].centerOffset.x * wallsInstanceData[instanceIndex].axis.x,
		.y = wallsInstanceData[instanceIndex].centerOffset.y,
		.z = wallsInstanceData[instanceIndex].centerOffset.x * wallsInstanceData[instanceIndex].axis.y,
	};
	JPH_Quat_Rotate(&rotation, &centerOffset, &centerOffset);
	Vector3_Add(&position, &centerOffset, &cullingInfo->position);

	if (actor->wall->dirty)
	{
		wallsInstanceData[instanceIndex].scale.x = actor->wall->length;
		wallsInstanceData[instanceIndex].scale.y = actor->wall->height;
		wallsInstanceData[instanceIndex].axis.x = actor->wall->orientation == ACTOR_WALL_ORIENTATION_X_AXIS ? 1 : 0;
		wallsInstanceData[instanceIndex].axis.y = actor->wall->orientation == ACTOR_WALL_ORIENTATION_Z_AXIS ? 1 : 0;
		wallsInstanceData[instanceIndex].centerOffset = actor->wall->centerOffset;
		wallsInstanceData[instanceIndex].textureIndex = TextureIndex(actor->wall->texture);
		wallsInstanceData[instanceIndex].uvScale = actor->wall->uvScale;
		wallsInstanceData[instanceIndex].uvOffset = actor->wall->uvOffset;

		cullingInfo->radius = Vector2Length(wallsInstanceData[instanceIndex].scale) / 2.0f;
		cullingInfo->castsShadows = actor->wall->castsShadows ? VK_TRUE : VK_FALSE;

		bool blasInstanceChanged = false;
		if (enableRaytracing)
		{
			JPH_Mat44 transformMatrix;
			if (actor->wall->orientation == ACTOR_WALL_ORIENTATION_Z_AXIS)
			{
				const JPH_Quat axisRotation = {.x = GLM_SQRT1_2f, .y = 0, .z = GLM_SQRT1_2f, .w = 0};
				JPH_Quat_Multiply(&rotation, &axisRotation, &rotation);
			}
			JPH_Mat44_RotationTranslation(&rotation, &position, &transformMatrix);
			const Vector3 scale = {.x = actor->wall->length, .y = actor->wall->height, .z = 1};
			JPH_Mat44 scaleMatrix;
			JPH_Mat44_Scale(&scale, &scaleMatrix);
			JPH_Mat44_Multiply(&transformMatrix, &scaleMatrix, &transformMatrix);
			VkAccelerationStructureInstanceKHR *blasInstance = &wallBlasInstances[instanceIndex];
			blasInstanceChanged |= Mat44ToVkTransformMatrix(&transformMatrix, &blasInstance->transform);
			blasInstance->instanceCustomIndex = (1u << 23) | (instanceIndex & ((1u << 22) - 1));
			const uint32_t mask = actor->wall->castsShadows ? 0xFE : 0x01;
			blasInstanceChanged |= blasInstance->mask != mask;
			blasInstance->mask = mask;
			const bool opaque = actor->modColor.a >= 1 && ((wallsInstanceData[instanceIndex].textureIndex &
															IMAGE_METADATA_FLAG_OPAQUE) == IMAGE_METADATA_FLAG_OPAQUE);
			const VkDeviceAddress accelerationStructureReference = GetAccelerationStructureDeviceAddress(NULL,
																										 opaque ? 0
																												: 1);
			blasInstanceChanged |= blasInstance->accelerationStructureReference != accelerationStructureReference;
			blasInstance->accelerationStructureReference = accelerationStructureReference;
		}
		return blasInstanceChanged;
	}
	if (enableRaytracing)
	{
		const bool opaque = actor->modColor.a >= 1 && ((wallsInstanceData[instanceIndex].textureIndex &
														IMAGE_METADATA_FLAG_OPAQUE) == IMAGE_METADATA_FLAG_OPAQUE);
		const VkDeviceAddress accelerationStructureReference = GetAccelerationStructureDeviceAddress(NULL,
																									 opaque ? 0 : 1);
		VkAccelerationStructureInstanceKHR *blasInstance = &wallBlasInstances[instanceIndex];
		if (blasInstance->accelerationStructureReference != accelerationStructureReference)
		{
			blasInstance->accelerationStructureReference = accelerationStructureReference;
			return true;
		}
	}
	return false;
}

static inline void WriteActorModelBuffers(const InstanceDataReallocInfo *reallocInfo)
{
	assert(reallocInfo->modelInstanceCount ==
		   reallocInfo->shadedModelInstanceCount + reallocInfo->unshadedModelInstanceCount);

	const LunaBufferWriteInfo instanceDataWriteInfo = {
		.size = reallocInfo->modelInstanceCount * sizeof(ActorModelInstanceData),
		.data = modelsInstanceData,
		.sourceStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.actorModels.instanceData, &instanceDataWriteInfo),
			   "Failed to write actor models instance data to buffer!");

	const LunaBufferWriteInfo shadedUnculledInstanceIndicesWriteInfo = {
		.size = reallocInfo->shadedModelInstanceCount * sizeof(uint32_t),
		.data = shadedModelsInstanceIndices,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffers.actorModels.shadedUnculledInstanceIndices,
									 &shadedUnculledInstanceIndicesWriteInfo),
			   "Failed to write shaded actor models unculled instance indices to buffer!");
	const LunaBufferWriteInfo unshadedUnculledInstanceIndicesWriteInfo = {
		.size = reallocInfo->unshadedModelInstanceCount * sizeof(uint32_t),
		.data = unshadedModelsInstanceIndices,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffers.actorModels.unshadedUnculledInstanceIndices,
									 &unshadedUnculledInstanceIndicesWriteInfo),
			   "Failed to write unshaded actor models unculled instance indices to buffer!");

	VulkanTest(lunaWriteUintToBuffer(device,
									 commandBuffer,
									 buffers.actorModels.shadedCullingInfo,
									 0,
									 reallocInfo->shadedModelInstanceCount),
			   "Failed to write actor model shaded culling info count to buffer!");
	const LunaBufferWriteInfo shadedCullingInfoBufferWriteInfo = {
		.size = reallocInfo->shadedModelInstanceCount * sizeof(ModelActorCullingInfo),
		.data = shadedModelsCullingInfo,
		.offset = sizeof(uint32_t),
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffers.actorModels.shadedCullingInfo,
									 &shadedCullingInfoBufferWriteInfo),
			   "Failed to write data to actor model shaded culling info buffer!");
	VulkanTest(lunaWriteUintToBuffer(device,
									 commandBuffer,
									 buffers.actorModels.unshadedCullingInfo,
									 0,
									 reallocInfo->unshadedModelInstanceCount),
			   "Failed to write actor model unshaded culling info count to buffer!");
	const LunaBufferWriteInfo unshadedCullingInfoBufferWriteInfo = {
		.size = reallocInfo->unshadedModelInstanceCount * sizeof(ModelActorCullingInfo),
		.data = unshadedModelsCullingInfo,
		.offset = sizeof(uint32_t),
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffers.actorModels.unshadedCullingInfo,
									 &unshadedCullingInfoBufferWriteInfo),
			   "Failed to write data to actor model unshaded culling info buffer!");

	const uint32_t drawInfoBytes = reallocInfo->modelDrawCount * sizeof(VkDrawIndexedIndirectCommand);
	const LunaBufferWriteInfo shadedDrawInfoBufferWriteInfo = {
		.size = drawInfoBytes,
		.data = shadedModelsDrawInfo,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_INDIRECT_BUFFER,
	};
	const LunaBufferWriteInfo unshadedDrawInfoBufferWriteInfo = {
		.size = drawInfoBytes,
		.data = unshadedModelsDrawInfo,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_INDIRECT_BUFFER,
	};
	for (uint32_t i = 0; i < frustumCount; i++)
	{
		const LunaBuffer shadedDrawInfo = (LunaBuffer)ListGetPointer(buffers.actorModels.shadedDrawInfo, i);
		const LunaBuffer unshadedDrawInfo = (LunaBuffer)ListGetPointer(buffers.actorModels.unshadedDrawInfo, i);
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, shadedDrawInfo, &shadedDrawInfoBufferWriteInfo),
				   "Failed to write actor models shaded draw info to buffer!");
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, unshadedDrawInfo, &unshadedDrawInfoBufferWriteInfo),
				   "Failed to write actor models unshaded draw info to buffer!");
	}
}

static inline void WriteActorWallBuffers()
{
	const LunaBufferWriteInfo instanceDataWriteInfo = {
		.size = sizeof(ActorWallInstanceData) *
				(buffers.actorWalls.shadedInstanceCount + buffers.actorWalls.unshadedInstanceCount),
		.data = wallsInstanceData,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.actorWalls.instanceData, &instanceDataWriteInfo),
			   "Failed to write actor walls instance data to buffer!");

	const LunaBufferWriteInfo shadedWallsCullingInfoWriteInfo = {
		.size = sizeof(CullingInfo) * buffers.actorWalls.shadedInstanceCount,
		.offset = sizeof(uint32_t),
		.data = shadedWallsCullingInfo,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffers.actorWalls.shadedCullingInfo,
									 &shadedWallsCullingInfoWriteInfo),
			   "Failed to write shaded actor walls culling info to buffer!");

	const LunaBufferWriteInfo unshadedWallsCullingInfoWriteInfo = {
		.size = sizeof(CullingInfo) * buffers.actorWalls.unshadedInstanceCount,
		.offset = sizeof(uint32_t),
		.data = unshadedWallsCullingInfo,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device,
									 commandBuffer,
									 buffers.actorWalls.unshadedCullingInfo,
									 &unshadedWallsCullingInfoWriteInfo),
			   "Failed to write unshaded actor walls culling info to buffer!");
}

static inline bool UpdateInstanceData(const LockingList *actors,
									  List *lodInstanceCounts,
									  InstanceDataReallocInfo *reallocInfo)
{
	bool blasInstanceChanged = false;

	size_t shadedWallsInstanceIndex = 0;
	size_t unshadedWallsInstanceIndex = 0;
	for (size_t i = 0; i < actors->length; i++)
	{
		const Actor *actor = ListGetPointer(*actors, i);
		if (!actor->visible)
		{
			continue;
		}
		if (actor->hasModel)
		{
			blasInstanceChanged |= UpdateActorModelInstanceData(actor, lodInstanceCounts, reallocInfo);
		} else if (actor->wall)
		{
			if (actor->wall->unshaded)
			{
				blasInstanceChanged |= UpdateActorWallInstanceData(actor,
																   unshadedWallsInstanceIndex +
																		   buffers.actorWalls.shadedInstanceCount,
																   &unshadedWallsCullingInfo
																		   [unshadedWallsInstanceIndex]);
				unshadedWallsInstanceIndex++;
			} else
			{
				blasInstanceChanged |= UpdateActorWallInstanceData(actor,
																   shadedWallsInstanceIndex,
																   &shadedWallsCullingInfo[shadedWallsInstanceIndex]);
				shadedWallsInstanceIndex++;
			}
		}
	}
	maximumCulledInstanceCount = max(maximumCulledInstanceCount, reallocInfo->shadedWallsInstanceCount);
	maximumCulledInstanceCount = max(maximumCulledInstanceCount, reallocInfo->unshadedWallsInstanceCount);
	maximumCulledInstanceCount = max(maximumCulledInstanceCount, reallocInfo->shadedModelInstanceCount);
	maximumCulledInstanceCount = max(maximumCulledInstanceCount, reallocInfo->unshadedModelInstanceCount);

	WriteActorModelBuffers(reallocInfo);
	WriteActorWallBuffers();

	const LunaMultiBufferMemoryBarrier memoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
		.sourceAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
		.bufferCount = perFrustumBuffersHandles.length,
		.buffers = (LunaBuffer *)perFrustumBuffersHandles.data->pointerData,
	};
	const LunaDependencyInfo dependencyInfo = {
		.multiBufferMemoryBarrierCount = 1,
		.multiBufferMemoryBarriers = &memoryBarrier,
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &dependencyInfo),
			   "Failed to insert pipeline barrier after writing actor model instance data!");

	return blasInstanceChanged;
}

void UpdateActors()
{
	const LockingList *actors = &GetState()->map->actors;
	ListLock(*actors);
	List lodInstanceCounts;
	InstanceDataReallocInfo reallocInfo = {
		.lodInstanceCounts = &lodInstanceCounts,
	};
	if (ShouldReallocInstanceData(actors, &reallocInfo))
	{
		ReallocateInstanceData(actors, &reallocInfo);
	}
	const bool blasInstanceChanged = UpdateInstanceData(actors, &lodInstanceCounts, &reallocInfo);
	ListUnlock(*actors);

	ListFree(lodInstanceCounts);

	if (blasInstanceChanged)
	{
		UpdateAccelerationStructureInstances(reallocInfo.modelInstanceCount,
											 modelBlasInstances,
											 reallocInfo.shadedWallsInstanceCount +
													 reallocInfo.unshadedWallsInstanceCount,
											 wallBlasInstances);
		BuildTLAS();
	}
}
