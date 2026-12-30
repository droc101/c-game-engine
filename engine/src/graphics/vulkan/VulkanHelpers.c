//
// Created by Noah on 11/23/2024.
//

#include <assert.h>
#include <cglm/cglm.h>
#include <cglm/clipspace/ortho_lh_zo.h>
#include <cglm/clipspace/persp_lh_zo.h>
#include <cglm/clipspace/view_lh_zo.h>
#include <engine/assets/ShaderLoader.h>
#include <engine/assets/TextureLoader.h>
#include <engine/graphics/RenderingHelpers.h>
#include <engine/graphics/vulkan/VulkanDebug.h>
#include <engine/graphics/vulkan/VulkanHelpers.h>
#include <engine/graphics/vulkan/VulkanInternal.h>
#include <engine/graphics/vulkan/VulkanResources.h>
#include <engine/helpers/AllocHelpers.h>
#include <engine/helpers/Macros.h>
#include <engine/helpers/MathEx.h>
#include <engine/physics/Physics.h>
#include <engine/structs/Camera.h>
#include <engine/structs/Color.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/List.h>
#include <engine/structs/Map.h>
#include <engine/structs/Options.h>
#include <engine/structs/Vector2.h>
#include <engine/structs/Viewmodel.h>
#include <engine/subsystem/Error.h>
#include <float.h>
#include <joltc/Math/Vector3.h>
#include <luna/luna.h>
#include <luna/lunaBuffer.h>
#include <luna/lunaDevice.h>
#include <luna/lunaImage.h>
#include <luna/lunaTypes.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <volk.h>
#include <vulkan/vulkan_core.h>

#pragma region variables
bool rayQuerySupported = false;
bool enableRaytracing = false;
bool debugUtils = false;
bool minimized = false;
LunaDevice device = LUNA_NULL_HANDLE;
VkPhysicalDeviceProperties physicalDeviceProperties = {0};
uint32_t queueFamilyIndex = -1u;
VkQueue queue = VK_NULL_HANDLE;
LunaCommandPool commandPool = LUNA_NULL_HANDLE;
LunaCommandBuffer commandBuffer = LUNA_NULL_HANDLE;
VkCommandBuffer vkCommandBuffer = VK_NULL_HANDLE;
LunaCommandBuffer secondaryCommandBuffer = LUNA_NULL_HANDLE;
LunaSemaphore semaphore = LUNA_NULL_HANDLE;
VkSurfaceKHR surface = VK_NULL_HANDLE;
VkSampleCountFlagBits msaaSamples = VK_SAMPLE_COUNT_1_BIT;
LunaRenderPass renderPass = LUNA_NULL_HANDLE;
uint32_t imageAssetIdToIndexMap[MAX_TEXTURES]; // Gets memset
TextureSamplers textureSamplers = {0};
LockingList textures = {0};
DescriptorSets descriptorSets = {0};
Buffers buffers = {0};
Pipelines pipelines = {0};
uint32_t pendingTasks = 0;
uint32_t skyTextureIndex = 0;
uint32_t shadowMapSlotsAvailable = 0;
ShadowMapPushConstants shadowMapPushConstants = {0};
CullingSpheresPushConstants cullingSpheresPushConstants = {0};
VkRenderPass shadowMapRenderPass = VK_NULL_HANDLE;
LunaImage shadowMapAtlas = LUNA_NULL_HANDLE;
LunaImage directionalLightShadowMapAtlas = LUNA_NULL_HANDLE;
VkFramebuffer shadowMapFramebuffer = VK_NULL_HANDLE;
VkFramebuffer directionalLightShadowMapFramebuffer = VK_NULL_HANDLE;
List perFrustumBuffersHandles = {0};
uint32_t frustumCount = 0;
uint32_t staticLightFrustumCount = 0;
FrustumCullingData *frustumCullingDatas = NULL;
FrustumShadowMap *frustumShadowMaps = NULL;
uint32_t actorModelsDrawInfoCount = 0;
uint32_t maximumCulledInstanceCount = 0;
VulkanLight *lights = NULL;
uint32_t lightCount = 0;
VulkanLight *directionalLight = NULL;
uint32_t shadowMapFrustumTextureSize = 0;
LockingList dynamicLightsToAdd = {0};
LockingList dynamicLightsToRemove = {0};
List dynamicLights = {0};
SpecializationConstants specializationConstants = {
	.debugRendering = DEBUG_RENDERING_DISABLED,
	.shadowMapAtlasSize = 16384,
	.sampleCount = 32,
	.sampleRadius = 4,
	.bakedLighting = VK_TRUE,
};
InstanceDatas instanceDatas = {0};
VulkanShaderOptions shaderOptions = VULKAN_SHADER_OPTIONS_CLUSTERED | VULKAN_SHADER_OPTIONS_TRUE_ALPHA_SHADOWS;

static CameraUniform uniform;
#pragma endregion variables

void ClearTextureCache()
{
	memset(imageAssetIdToIndexMap, -1, sizeof(*imageAssetIdToIndexMap) * MAX_TEXTURES);
	for (size_t i = 0; i < textures.length; i++)
	{
		lunaDestroyImage(device, (LunaImage)ListGetUint64(textures, i));
	}
	ListFree(textures);
	lunaDestroySampler(device, textureSamplers.linearRepeatAnisotropy);
	lunaDestroySampler(device, textureSamplers.linearNoRepeatAnisotropy);
	lunaDestroySampler(device, textureSamplers.linearRepeatNoAnisotropy);
	lunaDestroySampler(device, textureSamplers.nearestRepeatNoAnisotropy);
	lunaDestroySampler(device, textureSamplers.linearNoRepeatNoAnisotropy);
	lunaDestroySampler(device, textureSamplers.nearestNoRepeatNoAnisotropy);
	CreateTextureSamplers();
}

inline uint32_t TextureIndex(const char *texture)
{
	return ImageIndex(LoadImage(texture));
}

inline uint32_t ImageIndex(const Image *image)
{
	const uint32_t index = imageAssetIdToIndexMap[image->id];
	if (index == -1u)
	{
		LoadTexture(image);
		return imageAssetIdToIndexMap[image->id];
	}
	return index;
}

inline bool ShadowMapsEnabled(void)
{
	return GetState()->options.shadowMapResolution != SHADOW_MAP_RESOLUTION_DISABLED && lightCount != 0;
}

static inline void CreateShadowMapAtlases()
{
	const VkDevice vkDevice = lunaGetVkDevice(device);
	const LunaImageWriteInfo depthAttachmentWriteInfo = {
		.destinationStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
								VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
		.destinationAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
	};

	LunaImageCreationInfo atlasCreationInfo = {
		.format = VK_FORMAT_D32_SFLOAT,
		.width = DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE,
		.height = DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
		.queueFamilyIndexCount = 1,
		.queueFamilyIndices = &queueFamilyIndex,
		.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
		.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
		.writeInfo = depthAttachmentWriteInfo,
	};
	VulkanTest(lunaCreateImage(device, commandBuffer, &atlasCreationInfo, &directionalLightShadowMapAtlas),
			   "Failed to create directional light shadow map atlas!");
	VkImageView imageView = lunaGetVkImageView(directionalLightShadowMapAtlas);

	VkFramebufferCreateInfo framebufferCreateInfo = {
		.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
		.renderPass = shadowMapRenderPass,
		.attachmentCount = 1,
		.pAttachments = &imageView,
		.width = DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE,
		.height = DIRECTIONAL_LIGHT_SHADOW_MAP_ATLAS_SIZE,
		.layers = 1,
	};
	VulkanTest(vkCreateFramebuffer(vkDevice, &framebufferCreateInfo, NULL, &directionalLightShadowMapFramebuffer),
			   "Failed to create directional light shadow map framebuffer!");

	atlasCreationInfo.width = specializationConstants.shadowMapAtlasSize;
	atlasCreationInfo.height = specializationConstants.shadowMapAtlasSize;
	VulkanTest(lunaCreateImage(device, commandBuffer, &atlasCreationInfo, &shadowMapAtlas),
			   "Failed to create shadow map atlas!");
	imageView = lunaGetVkImageView(shadowMapAtlas);

	framebufferCreateInfo.width = specializationConstants.shadowMapAtlasSize;
	framebufferCreateInfo.height = specializationConstants.shadowMapAtlasSize;
	VulkanTest(vkCreateFramebuffer(vkDevice, &framebufferCreateInfo, NULL, &shadowMapFramebuffer),
			   "Failed to create shadow map framebuffer!");

	LunaDescriptorImageInfo shadowMapImageInfos[2] = {
		{
			.sampler = textureSamplers.shadowMaps,
			.image = directionalLightShadowMapAtlas,
			.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
		},
		{
			.sampler = textureSamplers.shadowMaps,
			.image = shadowMapAtlas,
			.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
		},
	};
	const LunaWriteDescriptorSet shadowMapDescriptorWrite = {
		.bindingName = "Shadow Map Atlases",
		.descriptorSet = descriptorSets.common.set,
		.descriptorCount = 2,
		.imageInfos = shadowMapImageInfos,
	};
	lunaWriteDescriptorSets(device, 1, &shadowMapDescriptorWrite);
}

void CreateShadowMapRenderPass(const Map *map)
{
	const VkDevice vkDevice = lunaGetVkDevice(device);
	if (shadowMapRenderPass != VK_NULL_HANDLE)
	{
		vkDestroyFramebuffer(vkDevice, directionalLightShadowMapFramebuffer, NULL);
		directionalLightShadowMapFramebuffer = VK_NULL_HANDLE;
		vkDestroyFramebuffer(vkDevice, shadowMapFramebuffer, NULL);
		shadowMapFramebuffer = VK_NULL_HANDLE;

		lunaDestroyImage(device, directionalLightShadowMapAtlas);
		directionalLightShadowMapAtlas = LUNA_NULL_HANDLE;
		lunaDestroyImage(device, shadowMapAtlas);
		shadowMapAtlas = LUNA_NULL_HANDLE;

		vkDestroyRenderPass(vkDevice, shadowMapRenderPass, NULL);
		shadowMapRenderPass = VK_NULL_HANDLE;
	}

	if (map == NULL || !ShadowMapsEnabled())
	{
		return;
	}

	const VkAttachmentDescription depthAttachmentDescription = {
		.format = VK_FORMAT_D32_SFLOAT,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
		.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
		.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
		.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
		.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
	};
	const VkAttachmentReference depthAttachmentReference = {
		.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
	};
	const VkSubpassDescription subpassDescription = {
		.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
		.pDepthStencilAttachment = &depthAttachmentReference,
	};
	const VkSubpassDependency dependencies[] = {
		{
			.srcSubpass = VK_SUBPASS_EXTERNAL,
			.srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
							VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
							VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT,
			.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		},
		{
			.srcSubpass = 0,
			.dstSubpass = VK_SUBPASS_EXTERNAL,
			.srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
		},
	};
	const VkRenderPassCreateInfo renderPassCreateInfo = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
		.attachmentCount = 1,
		.pAttachments = &depthAttachmentDescription,
		.subpassCount = 1,
		.pSubpasses = &subpassDescription,
		.dependencyCount = ArrayLength(dependencies),
		.pDependencies = dependencies,
	};
	VulkanTest(vkCreateRenderPass(vkDevice, &renderPassCreateInfo, NULL, &shadowMapRenderPass),
			   "Failed to create shadow map render pass!");

	CreateShadowMapAtlases();
}

void UpdateCameraUniform(Camera *camera)
{
	if (camera->recomputeCachedData)
	{
		uniform.nearPlane = camera->nearPlane;
		uniform.farPlane = min(camera->farPlane, GetState()->map->maxInboundsDistance);

		const Vector2 windowSize = ActualWindowSizeIgnoreDPI();
		glm_perspective_lh_zo(glm_rad(camera->fov),
							  windowSize.x / windowSize.y,
							  uniform.farPlane,
							  uniform.nearPlane,
							  camera->projectionMatrix);

		camera->frustumPlanes[1] = 1 / Vector2Length(v2(camera->projectionMatrix[0][0], 1));
		camera->frustumPlanes[3] = 1 / Vector2Length(v2(camera->projectionMatrix[1][1], 1));
		camera->frustumPlanes[0] = camera->projectionMatrix[0][0] * camera->frustumPlanes[1];
		camera->frustumPlanes[2] = camera->projectionMatrix[1][1] * camera->frustumPlanes[3];

		uniform.frustumPlanes[0] = camera->frustumPlanes[0];
		uniform.frustumPlanes[1] = camera->frustumPlanes[1];
		uniform.frustumPlanes[2] = camera->frustumPlanes[2];
		uniform.frustumPlanes[3] = camera->frustumPlanes[3];
	}

	versor rotationQuat;
	QUAT_TO_VERSOR(camera->transform.rotation, rotationQuat);
	versor rotationOffset;
	glm_quatv(rotationOffset, GLM_PIf, GLM_XUP);
	glm_quat_mul(rotationQuat, rotationOffset, rotationQuat);

	vec3 cameraPosition = {camera->transform.position.x, camera->transform.position.y, camera->transform.position.z};
	glm_quat_look(cameraPosition, rotationQuat, uniform.view);

	glm_mat4_mul(camera->projectionMatrix, uniform.view, uniform.transform);
	uniform.position = camera->transform.position;
	const LunaBufferWriteInfo bufferWriteInfo = {
		.size = sizeof(CameraUniform),
		.data = &uniform,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.camera, &bufferWriteInfo),
			   "Failed to write camera uniform!");
}

void UpdateViewModelMatrix(const Viewmodel *viewmodel)
{
	mat4 transformMatrix = GLM_MAT4_IDENTITY_INIT;
	glm_translate(transformMatrix,
				  (vec3){
					  viewmodel->transform.position.x,
					  -viewmodel->transform.position.y,
					  viewmodel->transform.position.z,
				  });

	versor rotation;
	QUAT_TO_VERSOR(viewmodel->transform.rotation, rotation);
	glm_quat_rotate(transformMatrix, rotation, transformMatrix);

	mat4 viewmodelMatrix;
	glm_mat4_inv(uniform.view, viewmodelMatrix);
	glm_mat4_mul(viewmodelMatrix, transformMatrix, viewmodelMatrix);

	const size_t instanceCount = lunaGetBufferSize(buffers.viewmodel.instanceData) / sizeof(ModelInstanceData);
	for (size_t i = 0; i < instanceCount; i++)
	{
		const LunaBufferWriteInfo writeInfo = {
			.size = sizeof(mat4),
			.data = viewmodelMatrix,
			.offset = i * sizeof(ModelInstanceData) + offsetof(ModelInstanceData, transformMatrix),
			.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_VERTEX_BUFFER,
		};
		VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.viewmodel.instanceData, &writeInfo),
				   "Failed to write viewmodel transform matrix to instance data buffer!");
	}
}

// TODO: Optimize this function
void UpdateDirectionalLightCascades(const Camera *camera, const Map *map)
{
	if (map == NULL || directionalLight == NULL || !ShadowMapsEnabled())
	{
		return;
	}

	// static const float LAMBDA = 0.95f; // Adjusts the range of each split. Tweak to find optimal values

	const float nearPlane = camera->nearPlane;
	const float farPlane = min(camera->farPlane, map->maxInboundsDistance);

	const float range = farPlane - nearPlane;
	// const float ratio = farPlane / nearPlane;

	const Vector2 windowSize = ActualWindowSizeIgnoreDPI();
	mat4 transformMatrix;
	glm_perspective_lh_zo(glm_rad(camera->fov), windowSize.x / windowSize.y, farPlane, nearPlane, transformMatrix);
	glm_mat4_mul(transformMatrix, uniform.view, transformMatrix);
	glm_mat4_inv(transformMatrix, transformMatrix);
	vec4 projectedCorners[8] = {
		{-1.0f, 1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 1.0f, 1.0f},
		{1.0f, -1.0f, 1.0f, 1.0f},
		{-1.0f, -1.0f, 1.0f, 1.0f},
		{-1.0f, 1.0f, 0.0f, 1.0f},
		{1.0f, 1.0f, 0.0f, 1.0f},
		{1.0f, -1.0f, 0.0f, 1.0f},
		{-1.0f, -1.0f, 0.0f, 1.0f},
	};
	for (uint32_t j = 0; j < 8; j++)
	{
		vec4 inverseCorner;
		glm_mat4_mulv(transformMatrix, projectedCorners[j], inverseCorner);
		glm_vec4_divs(inverseCorner, inverseCorner[3], projectedCorners[j]);
	}

	float depths[4];
	mat4 matrices[4];
	float previousDistance = 0.0f;
	for (uint32_t i = 0; i < 4; i++)
	{
		const float distance = i == 0 ? 0.1f : (i == 1 ? 0.2f : (i == 2 ? 0.5f : 1));

		vec4 frustumCorners[8];
		memcpy(frustumCorners, projectedCorners, sizeof(projectedCorners));

		for (uint32_t j = 0; j < 4; j++)
		{
			vec3 frustumDistance;
			glm_vec3_sub(frustumCorners[j + 4], frustumCorners[j], frustumDistance);
			vec4 scaledFrustumDistance;
			scaledFrustumDistance[3] = 0;
			glm_vec3_scale(frustumDistance, distance, scaledFrustumDistance);
			glm_vec4_add(frustumCorners[j], scaledFrustumDistance, frustumCorners[j + 4]);
			glm_vec3_scale(frustumDistance, previousDistance, scaledFrustumDistance);
			glm_vec4_add(frustumCorners[j], scaledFrustumDistance, frustumCorners[j]);
		}

		vec3 frustumCenter = GLM_VEC3_ZERO_INIT;
		for (uint32_t j = 0; j < 8; j++)
		{
			glm_vec3_add(frustumCenter, frustumCorners[j], frustumCenter);
		}
		glm_vec3_divs(frustumCenter, 8.0f, frustumCenter);

		float radius = 0.0f;
		for (uint32_t j = 0; j < 8; j++)
		{
			radius = max(radius, glm_vec3_distance(frustumCorners[j], frustumCenter));
		}
		radius = ceilf(radius * 16.0f) / 16.0f;

		vec3 eye;
		glm_vec3_scale(VECTOR3_TO_VEC3(directionalLight->negativeForwardDirection), radius, eye);
		glm_vec3_add(frustumCenter, eye, eye);
		mat4 viewMatrix;
		const bool yAligned = fabsf(directionalLight->negativeForwardDirection.x) < FLT_EPSILON &&
							  fabsf(directionalLight->negativeForwardDirection.z) < FLT_EPSILON;
		glm_lookat_lh_zo(eye, frustumCenter, yAligned ? GLM_XUP : GLM_YUP, viewMatrix);
		mat4 projectionMatrix;
		glm_ortho_lh_zo(radius, -radius, radius, -radius, radius * 2, 0, projectionMatrix);

		depths[i] = nearPlane + distance * range;
		glm_mat4_mul(projectionMatrix, viewMatrix, matrices[i]);

		mat4 transposed;
		glm_mat4_transpose_to(projectionMatrix, transposed);
		vec4 frustumX;
		vec4 frustumY;
		glm_vec4_add(transposed[3], transposed[0], frustumX);
		glm_vec4_add(transposed[3], transposed[1], frustumY);
		glm_plane_normalize(frustumX);
		glm_plane_normalize(frustumY);

		FrustumCullingData *frustum = &frustumCullingDatas[i + 1];
		glm_mat4_copy(viewMatrix, frustum->viewMatrix);
		frustum->nearPlane = -FLT_MAX;
		frustum->farPlane = radius * 2;
		frustum->frustumPlanes[0] = frustumX[0];
		frustum->frustumPlanes[1] = frustumX[2];
		frustum->frustumPlanes[2] = frustumY[1];
		frustum->frustumPlanes[3] = frustumY[2];

		previousDistance = distance;
	}

	const LunaBufferWriteInfo depthsWriteInfo = {
		.size = sizeof(float) * 4,
		.data = depths,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.lights, &depthsWriteInfo),
			   "Failed to write directional light cascade depths to buffer!");
	const LunaBufferWriteInfo matricesWriteInfo = {
		.size = sizeof(mat4) * 4,
		.data = matrices,
		.offset = sizeof(float) * 4,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.lights, &matricesWriteInfo),
			   "Failed to write directional light cascade transform matrices to buffer!");
	const LunaBufferWriteInfo frustumsWriteInfo = {
		.size = sizeof(FrustumCullingData) * 4,
		.data = &frustumCullingDatas[1],
		.offset = sizeof(FrustumCullingData),
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.frustumCullingDatas, &frustumsWriteInfo),
			   "Failed to write directional light frustums to buffer!");
}

void WriteFrustumCullingDatasBuffer()
{
	const LunaBufferWriteInfo writeInfo = {
		.size = sizeof(FrustumCullingData) * frustumCount,
		.data = frustumCullingDatas,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_COMPUTE_SHADER_STORAGE_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.frustumCullingDatas, &writeInfo),
			   "Failed to write frustum culling datas buffer!");
}

void WriteFrustumShadowMapsBuffer()
{
	const LunaBufferWriteInfo writeInfo = {
		.size = sizeof(FrustumShadowMap) * frustumCount,
		.data = frustumShadowMaps,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_BUFFER_DEVICE_ADDRESS,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.frustumShadowMaps, &writeInfo),
			   "Failed to write frustum shadow maps buffer!");
}

void UpdateSoftShadowKernels()
{
	const uint32_t bufferSize = sizeof(vec2) * specializationConstants.sampleCount;
	vec2 *data = malloc(bufferSize);
	CheckAlloc(data);

	for (uint32_t i = 0; i < specializationConstants.sampleCount; i++)
	{
		const float index = (float)i;
		const float r = sqrtf(index + 0.5f) / sqrtf((float)specializationConstants.sampleCount);
		const float theta = index * 2.4f;
		data[i][0] = cosf(theta) * r;
		data[i][1] = sinf(theta) * r;
	}

	const LunaBufferWriteInfo writeInfo = {
		.size = bufferSize,
		.data = data,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_FRAGMENT_SHADER_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.softShadowKernels, &writeInfo),
			   "Failed to write to soft shadow kernels buffer!");

	const LunaDescriptorBufferInfo bufferInfo = {
		.buffer = buffers.uniforms.softShadowKernels,
	};
	const LunaWriteDescriptorSet descriptorWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Soft Shadow Kernels",
		.descriptorCount = 1,
		.bufferInfos = &bufferInfo,
	};
	lunaWriteDescriptorSets(device, 1, &descriptorWrite);

	free(data);
}

void UpdateInstanceDatasUniform()
{
	instanceDatas.map = lunaGetBufferDeviceAddress(device, buffers.map.instanceData);
	instanceDatas.actorModel = lunaGetBufferDeviceAddress(device, buffers.actorModels.instanceData);
	instanceDatas.actorWall = lunaGetBufferDeviceAddress(device, buffers.actorWalls.instanceData);
	const LunaBufferWriteInfo writeInfo = {
		.size = sizeof(InstanceDatas),
		.data = &instanceDatas,
		.synchronizationType = LUNA_BUFFER_SYNCHRONIZATION_TYPE_UNIFORM_BUFFER,
	};
	VulkanTest(lunaWriteDataToBuffer(device, commandBuffer, buffers.uniforms.instanceDatas, &writeInfo),
			   "Failed to write instance datas uniform buffer!");
}

void ClearCullingData()
{
	const LunaMultiBufferMemoryBarrier preClearMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
		.bufferCount = perFrustumBuffersHandles.length,
		.buffers = (LunaBuffer *)perFrustumBuffersHandles.data->pointerData,
	};
	const LunaBufferMemoryBarrier preClearMainBufferMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
		.buffer = buffers.frustumCullingDatas,
	};
	const LunaDependencyInfo preClearDependencyInfo = {
		.bufferMemoryBarrierCount = 1,
		.bufferMemoryBarriers = &preClearMainBufferMemoryBarrier,
		.multiBufferMemoryBarrierCount = 1,
		.multiBufferMemoryBarriers = &preClearMemoryBarrier,
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &preClearDependencyInfo),
			   "Failed to insert pipeline barrier before clearing culling data!");

	VulkanTest(lunaPushConstantsCompute(device, commandBuffer, pipelines.clearCullingData),
			   "Failed to push constants for clearing culling data!");
	const LunaDescriptorSetBindInfo clearDescriptorSetBindInfo = {
		.descriptorSetCount = 1,
		.descriptorSets = &descriptorSets.culling.set,
	};
	const LunaDispatchInfo clearDispatchInfo = {
		.pipeline = pipelines.clearCullingData,
		.descriptorSetBindInfo = &clearDescriptorSetBindInfo,
		.groupCountX = ((actorModelsDrawInfoCount + 63) / 64),
		.groupCountY = frustumCount,
	};
	VulkanTest(lunaDispatch(device, commandBuffer, &clearDispatchInfo),
			   "Failed to dispatch culling data clear shader!");

	const LunaMultiBufferMemoryBarrier postClearMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
		.bufferCount = perFrustumBuffersHandles.length,
		.buffers = (LunaBuffer *)perFrustumBuffersHandles.data->pointerData,
	};
	const LunaBufferMemoryBarrier postClearMainBufferMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
		.buffer = buffers.frustumCullingDatas,
	};
	const LunaDependencyInfo postClearDependencyInfo = {
		.bufferMemoryBarrierCount = 1,
		.bufferMemoryBarriers = &postClearMainBufferMemoryBarrier,
		.multiBufferMemoryBarrierCount = 1,
		.multiBufferMemoryBarriers = &postClearMemoryBarrier,
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &postClearDependencyInfo),
			   "Failed to insert pipeline barrier after clearing culling data!");
}

void CullModels()
{
	VulkanTest(lunaPushConstantsCompute(device, commandBuffer, pipelines.culling),
			   "Failed to push constants for culling pipeline!");
	const LunaDescriptorSet descriptorSetHandles[] = {descriptorSets.common.set, descriptorSets.culling.set};
	const LunaDescriptorSetBindInfo descriptorSetBindInfo = {
		.descriptorSetCount = 2,
		.descriptorSets = descriptorSetHandles,
	};
	const LunaDispatchInfo dispatchInfo = {
		.pipeline = pipelines.culling,
		.descriptorSetBindInfo = &descriptorSetBindInfo,
		.groupCountX = ((maximumCulledInstanceCount + 63) / 64),
		.groupCountY = 8,
		.groupCountZ = frustumCount,
	};
	VulkanTest(lunaDispatch(device, commandBuffer, &dispatchInfo), "Failed to dispatch culling shader!");

	const LunaMultiBufferMemoryBarrier postDispatchMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT |
								VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT |
								VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT |
								 VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT |
								 VK_ACCESS_2_SHADER_READ_BIT,
		.bufferCount = perFrustumBuffersHandles.length,
		.buffers = (LunaBuffer *)perFrustumBuffersHandles.data->pointerData,
	};
	const LunaBufferMemoryBarrier postDispatchMainBufferMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT |
								VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
								VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
		.buffer = buffers.frustumCullingDatas,
	};
	const LunaDependencyInfo postDispatchDependencyInfo = {
		.bufferMemoryBarrierCount = 1,
		.bufferMemoryBarriers = &postDispatchMainBufferMemoryBarrier,
		.multiBufferMemoryBarrierCount = 1,
		.multiBufferMemoryBarriers = &postDispatchMemoryBarrier,
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &postDispatchDependencyInfo),
			   "Failed to insert pipeline barrier after culling shader!");
}

void PopulateClusters()
{
	if (!ShadowMapsEnabled())
	{
		return;
	}

	const LunaBufferMemoryBarrier preClearMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT,
		.destinationAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
		.buffer = buffers.uniforms.clusters,
	};
	const LunaDependencyInfo preClearDependencyInfo = {
		.bufferMemoryBarrierCount = 1,
		.bufferMemoryBarriers = &preClearMemoryBarrier,
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &preClearDependencyInfo),
			   "Failed to insert pipeline barrier before populating clusters!");

	VulkanTest(lunaFillBuffer(device, commandBuffer, buffers.uniforms.clusters, 0), "Failed to clear clusters buffer!");

	const LunaBufferMemoryBarrier preDispatchMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT,
		.sourceAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
		.buffer = buffers.uniforms.clusters,
	};
	const LunaDependencyInfo preDispatchDependencyInfo = {
		.bufferMemoryBarrierCount = 1,
		.bufferMemoryBarriers = &preDispatchMemoryBarrier,
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &preDispatchDependencyInfo),
			   "Failed to insert pipeline barrier before populating clusters!");

	const LunaDescriptorSet descriptorSetHandles[] = {descriptorSets.common.set, descriptorSets.culling.set};
	const LunaDescriptorSetBindInfo descriptorSetBindInfo = {
		.descriptorSetCount = 2,
		.descriptorSets = descriptorSetHandles,
	};
	const LunaDispatchInfo dispatchInfo = {
		.pipeline = pipelines.populateClusters,
		.descriptorSetBindInfo = &descriptorSetBindInfo,
		.groupCountX = 1,
		.groupCountY = 1,
		.groupCountZ = 8,
	};
	VulkanTest(lunaDispatch(device, commandBuffer, &dispatchInfo),
			   "Failed to dispatch compute shader to populate clusters!");

	const LunaBuffer bufferHandles[] = {buffers.frustumCullingDatas, buffers.uniforms.clusters};
	const LunaMultiBufferMemoryBarrier clustersMemoryBarrier = {
		.sourceStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		.sourceAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
		.destinationStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
		.destinationAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
		.bufferCount = ArrayLength(bufferHandles),
		.buffers = bufferHandles,
	};
	const LunaDependencyInfo clustersDependencyInfo = {
		.multiBufferMemoryBarrierCount = 1,
		.multiBufferMemoryBarriers = &clustersMemoryBarrier,
	};
	VulkanTest(lunaPipelineBarrier(device, commandBuffer, &clustersDependencyInfo),
			   "Failed to insert pipeline barrier for clusters!");
}

void EnsureSpaceForUiElements(const size_t quadCount)
{
	if (buffers.ui.freeQuads < quadCount)
	{
		buffers.ui.freeQuads += quadCount + 16;
		buffers.ui.allocatedQuads += quadCount + 16;

		pendingTasks |= PENDING_TASK_UI_BUFFERS_RESIZE_BIT;

		UiVertex *newVertices = ReallocArray(buffers.ui.vertexData, buffers.ui.allocatedQuads, 4 * sizeof(UiVertex));
		CheckAlloc(newVertices);
		buffers.ui.vertexData = newVertices;

		uint32_t *newIndices = ReallocArray(buffers.ui.indexData, buffers.ui.allocatedQuads, 6 * sizeof(uint32_t));
		CheckAlloc(newIndices);
		buffers.ui.indexData = newIndices;
	}
}

void DrawRectInternal(const float ndcStartX,
					  const float ndcStartY,
					  const float ndcEndX,
					  const float ndcEndY,
					  const float startU,
					  const float startV,
					  const float endU,
					  const float endV,
					  const Color *color,
					  const uint32_t textureIndex)
{
	const mat4 vertices = {
		{ndcEndX, ndcStartY, endU, startV},
		{ndcStartX, ndcStartY, startU, startV},
		{ndcStartX, ndcEndY, startU, endV},
		{ndcEndX, ndcEndY, endU, endV},
	};
	DrawQuadInternal(vertices, color, textureIndex);
}

void DrawQuadInternal(const mat4 vertices_posXY_uvZW, const Color *color, const uint32_t textureIndex)
{
	EnsureSpaceForUiElements(1);

	const size_t vertexOffset = (buffers.ui.allocatedQuads - buffers.ui.freeQuads) * 4;
	UiVertex *vertices = buffers.ui.vertexData + vertexOffset;
	uint32_t *indices = buffers.ui.indexData + (buffers.ui.allocatedQuads - buffers.ui.freeQuads) * 6;

	for (uint8_t i = 0; i < 4; i++)
	{
		memcpy(vertices, vertices_posXY_uvZW[i], 16);
		memcpy((char *)(vertices) + 16, color, 16);
		(vertices++)->textureIndex = textureIndex;
	}

	indices[0] = vertexOffset;
	indices[1] = vertexOffset + 1;
	indices[2] = vertexOffset + 2;
	indices[3] = vertexOffset;
	indices[4] = vertexOffset + 2;
	indices[5] = vertexOffset + 3;

	buffers.ui.freeQuads--;
}
