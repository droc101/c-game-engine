//
// Created by Noah on 11/23/2024.
//

#ifndef VULKANHELPERS_H
#define VULKANHELPERS_H

#include <cglm/types.h>
#include <engine/assets/ShaderLoader.h>
#include <engine/assets/TextureLoader.h>
#include <engine/graphics/vulkan/VulkanDebug.h>
#include <engine/structs/Camera.h>
#include <engine/structs/Color.h>
#include <engine/structs/Light.h>
#include <engine/structs/List.h>
#include <engine/structs/Map.h>
#include <engine/structs/Vector2.h>
#include <engine/structs/Viewmodel.h>
#include <engine/subsystem/Error.h>
#include <engine/subsystem/Logging.h> // NOLINT(*-include-cleaner): Used in a macro
#include <joltc/Math/Quat.h>
#include <joltc/Math/Vector3.h>
#include <luna/lunaTypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <vulkan/vulkan_core.h>

#pragma region macros
#define FRAMES_IN_FLIGHT 1

#define VulkanRecoveryOption(_returnValue, _recoveryMethod) \
	if (_result == (_returnValue)) \
	{ \
		_recoveryMethod; \
	} else
#define VulkanTestRecoverable(_function, _recover, ...) \
	{ \
		const VkResult _result = _function; \
		if (_result != VK_SUCCESS) \
		{ \
			_recover \
			{ \
				LogInternal("VULKAN", 31, true, __VA_ARGS__); \
				LogInternal(NULL, 31, true, "Error code: %d\n", _result); \
				char _buffer[1024]; \
				_buffer[1023] = '\0'; \
				snprintf(_buffer, 1024, __VA_ARGS__); \
				Error(_buffer); \
			} \
		} \
	}
#define VulkanTest(_function, ...) VulkanTestRecoverable(_function, {}, __VA_ARGS__)
#define VulkanTestBoolRecoverable(_function, _recover, ...) \
	{ \
		if (!(_function)) \
		{ \
			_recover \
			{ \
				LogInternal("VULKAN", 31, true, __VA_ARGS__); \
				char _buffer[1024]; \
				_buffer[1023] = '\0'; \
				snprintf(_buffer, 1024, __VA_ARGS__); \
				Error(_buffer); \
			} \
		} \
	}
#define VulkanTestBool(_function, ...) VulkanTestBoolRecoverable(_function, {}, __VA_ARGS__)

#define VulkanTestResizeSwapchain(_function, ...) \
	VulkanTestRecoverable(_function, \
						  VulkanRecoveryOption(VK_SUBOPTIMAL_KHR, {}) \
								  VulkanRecoveryOption(VK_ERROR_OUT_OF_DATE_KHR, ({ \
														   const Vector2 windowSize = ActualWindowSizeIgnoreDPI(); \
														   const LunaSwapchainResizeInfo swapchainResizeInfo = { \
															   .newSize.width = windowSize.x, \
															   .newSize.height = windowSize.y, \
															   .renderPassCount = 1, \
															   .renderPasses = &renderPass, \
															   .queueFamilyIndexCount = 1, \
															   .queueFamilyIndices = &queueFamilyIndex, \
														   }; \
														   VulkanTest(lunaResizeSwapchain(device, \
																						  &swapchainResizeInfo), \
																	  "Failed to resize swapchain!"); \
														   return false; \
													   })), \
						  __VA_ARGS__)
#pragma endregion macros

#pragma region typedefs
enum VendorIDs
{
	AMD = 0x1002,
	APPLE = 0x106B,
	ARM = 0x13B5,
	IMG_TEC = 0x1010,
	INTEL = 0x8086,
	MESA = VK_VENDOR_ID_MESA,
	MICROSOFT = 0x1414,
	NVIDIA = 0x10DE,
	QUALCOMM = 0x5143,
};

enum PendingTasksBitFlags
{
	PENDING_TASK_UI_BUFFERS_RESIZE_BIT = 1 << 0,
	PENDING_TASK_ADD_OR_REMOVE_DYNAMIC_LIGHTS = 1 << 1,
	PENDING_TASK_RECREATE_GRAPHICS_PIPELINES = 1 << 2,
	PENDING_TASK_INIT_MAP_RAYTRACING = 1 << 3,
	PENDING_TASK_CLEANUP_RAYTRACING = 1 << 4,
};

enum ImageMetadataFlag : uint32_t
{
	IMAGE_METADATA_FLAG_FILTER = 1u << 31u,
	IMAGE_METADATA_FLAG_REPEAT = 1u << 30u,
	IMAGE_METADATA_FLAG_ANISOTROPIC_FILTER = 1u << 29u,
	IMAGE_METADATA_FLAG_OPAQUE = 1u << 28u,
};

typedef struct CameraUniform
{
	mat4 transform;
	mat4 view;
	Vector3 position;
	float nearPlane;
	float farPlane;
	float frustumPlanes[4];
} CameraUniform;

typedef struct GlobalLightingUniform
{
	Color color;
	float exposure;
} GlobalLightingUniform;

typedef struct FogUniform
{
	Color color;
	float start;
	float end;
} FogUniform;

typedef struct UiVertex
{
	float x;
	float y;

	float u;
	float v;

	float r;
	float g;
	float b;
	float a;

	uint32_t textureIndex;
} UiVertex;

typedef struct SkyVertex
{
	/// The position of the vertex, in model space
	Vector3 position;
	/// The texture coordinate of the vertex
	Vector2 uv;
} SkyVertex;

typedef struct ActorWallVertex
{
	Vector2 position;
	Vector2 uv;
} ActorWallVertex;

typedef struct DebugDrawVertex
{
	Vector3 position;
	Color color;
} DebugDrawVertex;

typedef struct ModelInstanceData
{
	mat4 transformMatrix;
	Color materialColor;
	uint32_t textureIndex;
} ModelInstanceData;

typedef struct ActorModelInstanceData
{
	mat4 transformMatrix;
	Color modColor;
	Color materialColor;
	uint32_t textureIndex;
	float _padding;
	VkDeviceAddress vertexBuffer;
	VkDeviceAddress indexBuffer;
	float _padding2[2]; // I hate alignment
} ActorModelInstanceData;

typedef struct ActorWallInstanceData
{
	Vector3 position;
	Vector2 scale;
	Vector2 axis;
	Vector2 centerOffset;
	JPH_Quat rotationQuat;
	uint32_t textureIndex;
	Vector2 uvScale;
	Vector2 uvOffset;
	Color modColor;
} ActorWallInstanceData;

typedef struct MapInstanceData
{
	uint32_t textureIndex;
	float _padding;
	VkDeviceAddress vertexBuffer;
	VkDeviceAddress indexBuffer;
} MapInstanceData;

typedef struct InstanceDatas
{
	VkDeviceAddress map;
	VkDeviceAddress actorModel;
	VkDeviceAddress actorWall;
} InstanceDatas;

typedef struct FrustumCullingData
{
	mat4 viewMatrix;
	float nearPlane;
	float farPlane;
	float frustumPlanes[4];

	float _padding[6];


	VkDeviceAddress shadedOpaqueMapModelsCullingInfo;
	VkDeviceAddress shadedOpaqueMapModelsUnculledDrawInfo;
	VkDeviceAddress shadedOpaqueMapModelsOutputDrawInfo;

	VkDeviceAddress unshadedOpaqueMapModelsCullingInfo;
	VkDeviceAddress unshadedOpaqueMapModelsUnculledDrawInfo;
	VkDeviceAddress unshadedOpaqueMapModelsOutputDrawInfo;

	VkDeviceAddress shadedMapModelsCullingInfo;
	VkDeviceAddress shadedMapModelsUnculledDrawInfo;
	VkDeviceAddress shadedMapModelsOutputDrawInfo;

	VkDeviceAddress unshadedMapModelsCullingInfo;
	VkDeviceAddress unshadedMapModelsUnculledDrawInfo;
	VkDeviceAddress unshadedMapModelsOutputDrawInfo;

	VkDeviceAddress shadedActorWallsCullingInfo;
	VkDeviceAddress shadedActorWallsInstanceIndices;
	VkDeviceAddress shadedActorWallsDrawInfo;

	VkDeviceAddress unshadedActorWallsCullingInfo;
	VkDeviceAddress unshadedActorWallsInstanceIndices;
	VkDeviceAddress unshadedActorWallsDrawInfo;

	VkDeviceAddress shadedActorModelsCullingInfo;
	VkDeviceAddress shadedActorModelsUnculledInstanceIndices;
	VkDeviceAddress shadedActorModelsInstanceIndices;
	VkDeviceAddress shadedActorModelsDrawInfo;

	VkDeviceAddress unshadedActorModelsCullingInfo;
	VkDeviceAddress unshadedActorModelsUnculledInstanceIndices;
	VkDeviceAddress unshadedActorModelsInstanceIndices;
	VkDeviceAddress unshadedActorModelsDrawInfo;
} FrustumCullingData;

typedef struct UiBuffer
{
	LunaBuffer vertexBuffer;
	LunaBuffer indexBuffer;
	uint32_t allocatedQuads;
	uint32_t freeQuads;
	UiVertex *vertexData;
	uint32_t *indexData;
} UiBuffer;

typedef struct UniformBuffers
{
	LunaBuffer camera;
	LunaBuffer lighting;
	LunaBuffer fog;
	LunaBuffer lights;
	LunaBuffer clusters;
	/// A buffer that contains the device addresses of the various instance data buffers
	LunaBuffer instanceDatas;
	LunaBuffer softShadowKernels;
} UniformBuffers;

typedef struct ActorModelsBuffer
{
	/// A buffer containing the instance data for all instances of all lod components. Should be treated as unsorted
	LunaBuffer instanceData;
	/// A buffer containing the instance data index for each instance of each shaded lod component
	LunaBuffer shadedUnculledInstanceIndices;
	/// A buffer containing the instance data index for each instance of each unshaded lod component
	LunaBuffer unshadedUnculledInstanceIndices;
	/// A list of LunaBuffer handles containing the uint32_t indices used to get the instance data for each instance to draw
	List shadedInstanceIndices;
	/// A list of LunaBuffer handles containing the uint32_t indices used to get the instance data for each instance to draw
	List unshadedInstanceIndices;
	/// A list of LunaBuffer handles containing the structures required for the shaded materials indirect draw calls
	List shadedDrawInfo;
	/// A list of LunaBuffer handles containing the structures required for the unshaded materials indirect draw calls
	List unshadedDrawInfo;
	/// A buffer containing information about each shaded material instance that is used for culling
	LunaBuffer shadedCullingInfo;
	/// A buffer containing information about each unshaded material instance that is used for culling
	LunaBuffer unshadedCullingInfo;
} ActorModelsBuffer;

typedef struct ActorWallsBuffer
{
	/// The number of shaded actor walls in the map
	uint32_t shadedInstanceCount;
	/// The number of unshaded actor walls in the map
	uint32_t unshadedInstanceCount;
	/// A buffer of the 12 ActorWallVertex values corresponding to the two faces of the quad
	LunaBuffer vertices;
	/// A buffer containing the ActorWallInstanceData for each actor wall
	LunaBuffer instanceData;
	/// A list of LunaBuffer handles containing uint32_t instance indices emitted by culling for each shaded actor wall
	List shadedInstanceIndices;
	/// A list of LunaBuffer handles containing uint32_t instance indices emitted by culling for each unshaded actor wall
	List unshadedInstanceIndices;
	/// A list of LunaBuffer handles containing the VkDrawIndirectCommand for each shaded actor wall
	List shadedDrawInfo;
	/// A list of LunaBuffer handles containing the VkDrawIndirectCommand for each unshaded actor wall
	List unshadedDrawInfo;
	/// A buffer containing information about each shaded actor wall that is used for culling
	LunaBuffer shadedCullingInfo;
	/// A buffer containing information about each unshaded actor wall that is used for culling
	LunaBuffer unshadedCullingInfo;
} ActorWallsBuffer;

typedef struct MapModelsBuffer
{
	/// A buffer containing per-vertex data
	LunaBuffer vertices;
	/// A buffer containing the index data to use along-side the per-vertex data
	LunaBuffer indices;
	/// A buffer containing the instance data for each instance of each model section
	LunaBuffer instanceData;
	/// A buffer containing the VkDrawIndexedIndirectCommand structures required for the shaded materials draw call
	LunaBuffer unculledShadedDrawInfo;
	/// A buffer containing the VkDrawIndexedIndirectCommand structures required for the unshaded materials draw call
	LunaBuffer unculledUnshadedDrawInfo;
	/// A list of LunaBuffer handles containing the structures required for the shaded materials indirect draw calls
	List shadedDrawInfo;
	/// A list of LunaBuffer handles containing the structures required for the unshaded materials indirect draw calls
	List unshadedDrawInfo;
	/// A buffer containing information about each shaded material instance that is used for culling
	LunaBuffer shadedCullingInfo;
	/// A buffer containing information about each unshaded material instance that is used for culling
	LunaBuffer unshadedCullingInfo;
} MapModelsBuffer;

typedef struct ModelBuffer
{
	/// A buffer containing the instance data for each instance of each model section
	LunaBuffer instanceData;
	/// A buffer containing the structures required for the shaded materials indirect draw call
	LunaBuffer shadedDrawInfo;
	/// A buffer containing the structures required for the unshaded materials indirect draw call
	LunaBuffer unshadedDrawInfo;
} ModelBuffer;

typedef struct IndexedVertexBuffer
{
	LunaBuffer vertices;
	LunaBuffer indices;
} IndexedVertexBuffer;

#ifdef JPH_DEBUG_RENDERER
// TODO: Clean up both this and the whole system
typedef struct DebugDrawBuffer
{
	LunaBuffer buffer;
	void *vertices;
	VkDeviceSize bytesUsed;
	VkDeviceSize allocatedSize;
} DebugDrawBuffer;
#endif

typedef struct Buffers
{
	UiBuffer ui;
	UniformBuffers uniforms;
	/// A buffer containing one FrustumCullingData structure per frustum
	LunaBuffer frustumCullingDatas;
	LunaBuffer frustumShadowMaps;
	/// Contains all the vertices for all loaded models, excluding the map geometry
	LunaBuffer modelVertices;
	/// Contains all the indices for all loaded models, excluding the map geometry
	LunaBuffer modelIndices;
	ActorModelsBuffer actorModels;
	ActorWallsBuffer actorWalls;
	MapModelsBuffer opaqueMap;
	MapModelsBuffer map;
	ModelBuffer viewmodel;
	IndexedVertexBuffer sky;
	ModelBuffer player;
	IndexedVertexBuffer cullingSpheres;
#ifdef JPH_DEBUG_RENDERER
	DebugDrawBuffer debugDrawLines;
	DebugDrawBuffer debugDrawTriangles;
#endif
} Buffers;

typedef struct DepthPipelines
{
	LunaGraphicsPipeline opaqueMap;
	LunaGraphicsPipeline map;
	LunaGraphicsPipeline modelActors;
	LunaGraphicsPipeline wallActors;
} DepthPipelines;

typedef struct DirectionalShadowMapPipelines
{
	LunaGraphicsPipeline mapFrontFaces;
	LunaGraphicsPipeline mapBackFaces;
	LunaGraphicsPipeline modelActors;
	LunaGraphicsPipeline wallActors;
} DirectionalShadowMapPipelines;

typedef struct Pipelines
{
	LunaComputePipeline culling;
	LunaComputePipeline clearCullingData;
	LunaComputePipeline populateClusters;

	LunaGraphicsPipeline ui;
	DepthPipelines depthPrepass;
	LunaGraphicsPipeline shadedMap;
	LunaGraphicsPipeline unshadedMap;
	LunaGraphicsPipeline sky;
	LunaGraphicsPipeline shadedModel;
	LunaGraphicsPipeline unshadedModel;
	LunaGraphicsPipeline shadedActorModel;
	LunaGraphicsPipeline unshadedActorModel;
	LunaGraphicsPipeline shadedActorWall;
	LunaGraphicsPipeline unshadedActorWall;
	DepthPipelines shadowMaps;
	DirectionalShadowMapPipelines directionalLightShadowMaps;
	LunaGraphicsPipeline cullingSpheres;
#ifdef JPH_DEBUG_RENDERER
	LunaGraphicsPipeline debugDrawLines;
	LunaGraphicsPipeline debugDrawTriangles;
#endif
} Pipelines;

typedef struct TextureSamplers
{
	LunaSampler linearRepeatAnisotropy;
	LunaSampler linearNoRepeatAnisotropy;
	LunaSampler nearestNoRepeatNoAnisotropy;
	LunaSampler linearNoRepeatNoAnisotropy;
	LunaSampler nearestRepeatNoAnisotropy;
	LunaSampler linearRepeatNoAnisotropy;
	LunaSampler shadowMaps;
} TextureSamplers;

typedef struct ShadowMapPushConstants
{
	uint32_t lightType;
	uint32_t lightIndex;
	uint32_t faceIndex;
	uint32_t cascadeIndex;
} ShadowMapPushConstants;

typedef struct CullingSpheresPushConstants
{
	VkDeviceAddress cullingInfo;
	Vector3 color;
	uint32_t isActorModelBuffer;
	uint32_t keptPixelIndexOffset;
} CullingSpheresPushConstants;

typedef struct DescriptorSet
{
	LunaDescriptorSetLayout layout;
	LunaDescriptorSet set;
} DescriptorSet;

typedef struct DescriptorSets
{
	DescriptorSet common;
	DescriptorSet culling;
	DescriptorSet rayTracing;
} DescriptorSets;

typedef struct CullingInfo
{
	Vector3 position;
	float radius;
	uint32_t castsShadows;
} CullingInfo;

typedef struct ModelActorCullingInfo
{
	Vector3 position;
	float radius;
	VkBool32 castsShadows;
	uint32_t drawInfoIndex;
} ModelActorCullingInfo;

typedef struct LightingShaderSpecializationConstants
{
	DebugRendering debugRendering;
	uint32_t lightCount;
	VkBool32 hasStaticLight;
	uint32_t shadowMapAtlasSize;
	uint32_t sampleCount;
	float sampleRadius;
	VkBool32 bakedLighting;
} SpecializationConstants;

typedef struct VulkanLight
{
	LightType type;
	Vector3 position;
	Vector3 negativeForwardDirection;
	Vector3 color;
	float brightness;
	float constantAttenuation;
	float linearAttenuation;
	float quadraticAttenuation;
	float attenuationMultiplier;
	float brightSin;
	float fadingSin;
	float fadingCos;
	float maxDistance;
	uint32_t shadowMapIndex;
	uint32_t cookieTextureIndex;
	float _padding;
	VkDeviceAddress frustumShadowMaps;
	CGLM_ALIGN_MAT mat4 transformMatrix;
} VulkanLight;

typedef struct Cluster
{
	uint32_t lightCount;
	uint32_t lightIndices[MAX_LIGHT_COUNT];
} Cluster;

typedef struct FrustumData
{
	uint32_t resolution;
	uint32_t offsetX;
	uint32_t offsetY;
} FrustumShadowMap;
#pragma endregion typedefs

#pragma region variables
extern bool rayQuerySupported;
extern bool enableRaytracing;
extern bool debugUtils;
extern bool minimized;
extern LunaDevice device;
extern VkPhysicalDeviceProperties physicalDeviceProperties;
extern uint32_t queueFamilyIndex;
extern VkQueue queue;
extern LunaCommandPool commandPool;
extern LunaCommandBuffer commandBuffer;
extern VkCommandBuffer vkCommandBuffer;
extern LunaCommandBuffer secondaryCommandBuffer;
extern LunaSemaphore semaphore;
extern VkSurfaceKHR surface;
extern VkSampleCountFlagBits msaaSamples;
extern LunaRenderPass renderPass;
extern uint32_t imageAssetIdToIndexMap[MAX_TEXTURES];
extern TextureSamplers textureSamplers;
extern LockingList textures;
extern DescriptorSets descriptorSets;
extern Buffers buffers;
extern Pipelines pipelines;
extern uint32_t pendingTasks; // Bits set with PendingTasksBitFlags
extern uint32_t skyTextureIndex;
extern uint32_t shadowMapSlotsAvailable;
extern ShadowMapPushConstants shadowMapPushConstants;
extern CullingSpheresPushConstants cullingSpheresPushConstants;
extern VkRenderPass shadowMapRenderPass;
extern LunaImage shadowMapAtlas;
extern LunaImage directionalLightShadowMapAtlas;
extern VkFramebuffer shadowMapFramebuffer;
extern VkFramebuffer directionalLightShadowMapFramebuffer;
extern List perFrustumBuffersHandles;
extern uint32_t frustumCount;
extern uint32_t staticLightFrustumCount;
extern FrustumCullingData *frustumCullingDatas;
extern FrustumShadowMap *frustumShadowMaps;
extern uint32_t actorModelsDrawInfoCount;
extern uint32_t maximumCulledInstanceCount;
extern VulkanLight *lights;
extern uint32_t lightCount;
extern VulkanLight *directionalLight;
extern uint32_t shadowMapFrustumTextureSize;
extern LockingList dynamicLightsToAdd;
extern LockingList dynamicLightsToRemove;
extern List dynamicLights;
extern SpecializationConstants specializationConstants;
extern InstanceDatas instanceDatas;
extern VulkanShaderOptions shaderOptions;

#define DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE (specializationConstants.shadowMapAtlasSize)

/// Simply a collection of constants that are used to prevent significant usage of magic numbers
enum PerFrustumBufferMagicConstants : uint32_t
{
	PER_FRUSTUM_BUFFER_MODEL_ACTOR_DRAW_INFO_OFFSET = 0,
	PER_FRUSTUM_BUFFER_WALL_ACTOR_DRAW_INFO_OFFSET = 2,
	PER_FRUSTUM_BUFFER_OPAQUE_MAP_DRAW_INFO_OFFSET = 4,
	PER_FRUSTUM_BUFFER_MAP_DRAW_INFO_OFFSET = 6,
	PER_FRUSTUM_BUFFER_MODEL_ACTOR_INSTANCE_INDICES_OFFSET = 8,
	PER_FRUSTUM_BUFFER_WALL_ACTOR_INSTANCE_INDICES_OFFSET = 10,
	PER_FRUSTUM_BUFFER_COUNT = 12,
};
#pragma endregion variables

void ClearTextureCache();

uint32_t TextureIndex(const char *texture);

uint32_t ImageIndex(const Image *image);

bool ShadowMapsEnabled(void);

void CreateShadowMapRenderPass(const Map *map);

void CreateDepthGraphicsPipelines(void);

void UpdateCameraUniform(Camera *camera);

void UpdateViewModelMatrix(const Viewmodel *viewmodel);

void UpdateDirectionalLightCascades(const Camera *camera, const Map *map);

void WriteFrustumCullingDatasBuffer();

void WriteFrustumShadowMapsBuffer();

void UpdateSoftShadowKernels();

void UpdateInstanceDatasUniform();

void ClearCullingData();

void CullModels();

void DrawCullingSpheres(const LunaGraphicsPipelineBindInfo *pipelineBindInfo);

void PopulateClusters();

void EnsureSpaceForUiElements(size_t quadCount);

void DrawRectInternal(float ndcStartX,
					  float ndcStartY,
					  float ndcEndX,
					  float ndcEndY,
					  float startU,
					  float startV,
					  float endU,
					  float endV,
					  const Color *color,
					  uint32_t textureIndex);

void DrawQuadInternal(const mat4 vertices_posXY_uvZW, const Color *color, uint32_t textureIndex);

#endif //VULKANHELPERS_H
