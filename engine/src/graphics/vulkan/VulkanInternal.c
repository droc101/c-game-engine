// Created by Noah on 11/23/2024.
//

#include <assert.h>
#include <engine/assets/TextureLoader.h>
#include <engine/graphics/vulkan/Vulkan.h>
#include <engine/graphics/vulkan/VulkanHelpers.h>
#include <engine/graphics/vulkan/VulkanInternal.h>
#include <engine/helpers/Arguments.h>
#include <engine/helpers/Macros.h>
#include <engine/helpers/MathEx.h>
#include <engine/structs/GlobalState.h>
#include <engine/structs/List.h>
#include <engine/structs/Options.h>
#include <engine/subsystem/Error.h>
#include <luna/luna.h>
#include <luna/lunaCommandBuffer.h>
#include <luna/lunaDevice.h>
#include <luna/lunaDrawing.h>
#include <luna/lunaImage.h>
#include <luna/lunaInstance.h>
#include <luna/lunaSynchronization.h>
#include <luna/lunaTypes.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_vulkan.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan_core.h>

static SDL_Window *vulkanWindow;

void CreateInstance()
{
	uint32_t extensionCount = 0;
	const char *const *extensionNames = SDL_Vulkan_GetInstanceExtensions(&extensionCount);
	VulkanTestBool(extensionNames, "Failed to acquire extensions required for SDL window!\n");

	const char **extensions = NULL;
	VulkanTest(lunaInitializeVolk(), "Failed to initialize Volk!");
	debugUtils = lunaIsInstanceExtensionAvailable(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	if (debugUtils)
	{
		extensions = malloc(sizeof(const char *) * (extensionCount + 1));
		CheckAlloc(extensions);
		for (uint32_t i = 0; i < extensionCount; i++)
		{
			extensions[i] = extensionNames[i];
		}
		extensions[extensionCount] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
	}

	const LunaInstanceCreationInfo instanceCreationInfo = {
		.apiVersion = VK_API_VERSION_1_2,

		.extensionCount = debugUtils ? extensionCount + 1 : extensionCount,
		.extensionNames = debugUtils ? extensions : extensionNames,

#ifdef BUILDSTYLE_DEBUG
		.enableValidation = !HasCliArg("--disable-validation"),
#endif
	};
	VulkanTest(lunaCreateInstance(&instanceCreationInfo), "Failed to create instance!");

	free(extensions);
}

void CreateSurface(SDL_Window *window)
{
	vulkanWindow = window;

	VulkanTestBool(SDL_Vulkan_CreateSurface(vulkanWindow, lunaGetInstance(), NULL, &surface),
				   "Failed to create window surface\n");
}

bool CreateLogicalDevice()
{
	VkPhysicalDeviceType preferred = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
	switch (GetState()->options.preferredGpuType)
	{
		case GPU_TYPE_INTEGRATED:
			preferred = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
			break;
		case GPU_TYPE_DEDICATED:
			preferred = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
			break;
		case GPU_TYPE_SOFTWARE:
			preferred = VK_PHYSICAL_DEVICE_TYPE_CPU;
			break;
	}
	const LunaPhysicalDevicePreferenceDefinition devicePreferenceDefinition = {
		.preferredDeviceType = preferred,
	};
	VkPhysicalDeviceVulkan12Features vulkan12Features = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
		.drawIndirectCount = VK_TRUE,
		.scalarBlockLayout = VK_TRUE,
		.bufferDeviceAddress = VK_TRUE,
		.runtimeDescriptorArray = VK_TRUE,
		.shaderSampledImageArrayNonUniformIndexing = VK_TRUE,
		.shaderStorageBufferArrayNonUniformIndexing = VK_TRUE,
		.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE,
	};
	const VkPhysicalDeviceFeatures vulkan10Features = {
		.geometryShader = VK_TRUE,
		.samplerAnisotropy = VK_TRUE,
		.multiDrawIndirect = VK_TRUE,
		.drawIndirectFirstInstance = VK_TRUE,
	};
	const VkPhysicalDeviceFeatures2 requiredFeatures = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
		.pNext = &vulkan12Features,
		.features = vulkan10Features,
	};
	VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerationStructureFeatures = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,
		.accelerationStructure = VK_TRUE,
	};
	VkPhysicalDeviceRayQueryFeaturesKHR rayQueryFeatures = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR,
		.pNext = &accelerationStructureFeatures,
		.rayQuery = VK_TRUE,
	};
	VkPhysicalDeviceFeatures2 optionalFeatures = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
		.pNext = &rayQueryFeatures,
	};
	const char *const requiredExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
	const char *const optionalExtensions[] = {
		VK_KHR_RAY_QUERY_EXTENSION_NAME,
		VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
		VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
	};
	const LunaDeviceCreationInfo deviceCreationInfo = {
		.requiredExtensionCount = ArrayLength(requiredExtensions),
		.requiredExtensionNames = requiredExtensions,
		.optionalExtensionCount = ArrayLength(optionalExtensions),
		.optionalExtensionNames = optionalExtensions,
		.requiredFeatures = requiredFeatures,
		.optionalFeatures = &optionalFeatures,
		.surface = surface,
		.physicalDevicePreferenceDefinition = &devicePreferenceDefinition,
	};
	if (lunaCreateDevice(&deviceCreationInfo, &device) != VK_SUCCESS)
	{
		return false;
	}

	// TODO: Support can be claimed without the extension being enabled...
	rayQuerySupported = lunaGetEnabledDeviceFeatures(device, &optionalFeatures);
	GetState()->options.raytracing = rayQuerySupported && GetState()->options.raytracing;
	(void)VK_SetRaytracing(GetState()->options.raytracing);

	lunaGetPhysicalDeviceProperties(device, &physicalDeviceProperties);
	// TODO: Check that no limits are being exceeded

	return true;
}

void CreateCommandBuffers()
{
	const LunaQueueFamilyProperties requiredProperties = {
		.queueFamilyProperties.queueFlags = VK_QUEUE_GRAPHICS_BIT,
		.presentationSupport = true,
	};
	queueFamilyIndex = lunaGetDeviceQueueFamilyIndex(device, &requiredProperties);
	queue = lunaGetDeviceQueue(device, queueFamilyIndex, 0);

	const LunaCommandPoolCreationInfo commandPoolCreationInfo = {
		.queueFamilyIndex = queueFamilyIndex,
	};
	VulkanTest(lunaCreateCommandPool(device, &commandPoolCreationInfo, &commandPool), "Failed to create command pool!");
	VulkanTest(lunaAllocateCommandBuffer(device, commandPool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, &commandBuffer),
			   "Failed to allocate command buffer!");
	vkCommandBuffer = lunaGetVkCommandBuffer(commandBuffer);
	VulkanTest(lunaAllocateCommandBuffer(device, commandPool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, &secondaryCommandBuffer),
			   "Failed to allocate secondary command buffer!");

	const LunaSemaphoreCreationInfo semaphoreCreationInfo = {};
	VulkanTest(lunaCreateSemaphore(device, &semaphoreCreationInfo, &semaphore), "Failed to create semaphore!");
}

// TODO: In-depth review of this function, or rewrite from the ground up
void CreateSwapchain()
{
	if (minimized)
	{
		return;
	}

	VkSurfaceCapabilitiesKHR capabilities;
	VulkanTest(lunaGetSurfaceCapabilities(device, surface, &capabilities), "Failed to get surface capabilities!");

	if (!capabilities.currentExtent.width || !capabilities.currentExtent.height)
	{
		// Window is minimized, so return to prevent creating a swap chain with dimensions of 0px by 0px
		// However, we do not want to fail or even log anything, since this is intended behavior
		minimized = true;
		return;
	}

	VkExtent2D extent = capabilities.currentExtent;
	if (extent.width == UINT32_MAX || extent.height == UINT32_MAX)
	{
		int32_t width = 0;
		int32_t height = 0;
		VulkanTestBool(SDL_GetWindowSizeInPixels(vulkanWindow, &width, &height),
					   "Failed to get window size with error: %s",
					   SDL_GetError());
		extent.width = clamp((uint32_t)width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
		extent.height = clamp((uint32_t)height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
	}

	const bool vsync = GetState()->options.vsync;
	VkPresentModeKHR presentModes[3];
	if (vsync)
	{
		presentModes[0] = VK_PRESENT_MODE_FIFO_KHR;
	} else
	{
#ifdef WIN32
		presentModes[0] = VK_PRESENT_MODE_IMMEDIATE_KHR;
		presentModes[1] = VK_PRESENT_MODE_MAILBOX_KHR;
#else
		presentModes[0] = VK_PRESENT_MODE_MAILBOX_KHR;
		presentModes[1] = VK_PRESENT_MODE_IMMEDIATE_KHR;
#endif
		presentModes[2] = VK_PRESENT_MODE_FIFO_KHR;
	}

	const LunaSwapchainCreationInfo swapChainCreationInfo = {
		.surface = surface,
		.width = extent.width,
		.height = extent.height,
		.formatCount = 2,
		.formatPriorityList = (VkSurfaceFormatKHR[]){{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
													 {VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}},
		.presentModeCount = vsync ? 1 : 3,
		.presentModePriorityList = presentModes,
		.clipped = true,

		.queueFamilyIndexCount = 1,
		.queueFamilyIndices = &queueFamilyIndex,
	};

	VulkanTest(lunaCreateSwapchain(device, &swapChainCreationInfo), "Failed to create swap chain!");
}

void CreateRenderPass()
{
	VulkanTest(lunaSetDepthImageFormat(device, 2, (VkFormat[]){VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT}),
			   "Failed to set depth image format!");

	switch (GetState()->options.msaa)
	{
		case MSAA_2X:
			msaaSamples = VK_SAMPLE_COUNT_2_BIT;
			break;
		case MSAA_4X:
			msaaSamples = VK_SAMPLE_COUNT_4_BIT;
			break;
		case MSAA_8X:
			msaaSamples = VK_SAMPLE_COUNT_8_BIT;
			break;
		case MSAA_NONE:
		default:
			msaaSamples = VK_SAMPLE_COUNT_1_BIT;
			break;
	}
	if (!(physicalDeviceProperties.limits.framebufferColorSampleCounts &
		  physicalDeviceProperties.limits.framebufferDepthSampleCounts &
		  msaaSamples))
	{
		while (!(physicalDeviceProperties.limits.framebufferColorSampleCounts &
				 physicalDeviceProperties.limits.framebufferDepthSampleCounts &
				 msaaSamples))
		{
			msaaSamples >>= 1;

			// Check that msaaSamples is not zero
			VulkanTestBool(msaaSamples,
						   "Found device does not support sampling the images. "
						   "This indicates an issue with the graphics driver.");
		}
		// TODO: This doesn't update the options and it doesn't tell the user what to change their MSAA level to
		ShowWarning("Invalid Settings",
					"Your GPU driver does not support the selected MSAA level!\n"
					"A fallback has been set to avoid issues.");
	}

	const LunaSubpassCreationInfo subpasses[] = {
		{
			.name = "Depth Prepass",
			.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
			.useDepthAttachment = true,
		},
		{
			.name = "Main Pass",
			.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
			.useColorAttachment = true,
			.useDepthAttachment = true,
		},
	};
	VkSubpassDependency dependencies[] = {
		{
			.srcSubpass = VK_SUBPASS_EXTERNAL,
			.dstSubpass = 0,
			.srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		},
		{
			.srcSubpass = 0,
			.dstSubpass = 1,
			.srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		},
		{
			.srcSubpass = VK_SUBPASS_EXTERNAL,
			.dstSubpass = 1,
			.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
		},
	};
	SDL_Rect bounds;
	VulkanTestBool(SDL_GetDisplayBounds(SDL_GetDisplayForWindow(vulkanWindow), &bounds),
				   "Failed to get display bounds with error: %s",
				   SDL_GetError());
	const VkExtent2D extent = lunaGetSwapchainExtent();
	const LunaRenderPassCreationInfo renderPassCreationInfo = {
		.samples = msaaSamples,
		.createColorAttachment = true,
		.colorAttachmentLoadMode = LUNA_ATTACHMENT_LOAD_MODE_CLEAR,
		.createDepthAttachment = true,
		.depthAttachmentLoadMode = LUNA_ATTACHMENT_LOAD_MODE_CLEAR,
		.subpassCount = ArrayLength(subpasses),
		.subpasses = subpasses,
		.dependencyCount = ArrayLength(dependencies),
		.dependencies = dependencies,
		.extent = (VkExtent3D){.width = extent.width, .height = extent.height, .depth = 1},
		.maxExtent = (VkExtent3D){.width = bounds.w, .height = bounds.h, .depth = 1},

		.queueFamilyIndexCount = 1,
		.queueFamilyIndices = &queueFamilyIndex,
	};
	VulkanTest(lunaCreateRenderPass(device, &renderPassCreationInfo, &renderPass), "Failed to create render pass!");
}

void CreateDescriptorSetLayouts()
{
	// TODO: The hardcoded -5 is bug prone
	const uint32_t freeResourceCount = physicalDeviceProperties.limits.maxPerStageResources - 5;
	const uint32_t sampledImageCount = min(physicalDeviceProperties.limits.maxDescriptorSetSampledImages,
										   freeResourceCount);
	const uint32_t textureCount = min(MAX_TEXTURES, sampledImageCount);
	// TODO: This assert can actually be hit. We should account for the device limits when loading textures
	assert(MAX_TEXTURES < sampledImageCount);
	const LunaDescriptorSetLayoutBinding commonBindings[] = {
		{
			.bindingName = "Textures",
			.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
			.descriptorCount = textureCount,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			.bindingFlags = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT,
		},
		{
			.bindingName = "Samplers",
			.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
			.descriptorCount = 6,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			// .immutableSamplers = &textureSamplers.linearRepeatAnisotropy
		},
		{
			.bindingName = "Lightmap",
			.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		},
		{
			.bindingName = "Camera",
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT,
		},
		{
			.bindingName = "Global Lighting",
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		},
		{
			.bindingName = "Fog",
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		},
		{
			.bindingName = "Lights",
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT,
		},
		{
			.bindingName = "Shadow Map Atlases",
			.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.descriptorCount = 2,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		},
		{
			.bindingName = "Instance Datas",
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
		},
		{
			.bindingName = "Clusters",
			.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT,
		},
		{
			.bindingName = "Soft Shadow Kernels",
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		},
	};
	const LunaDescriptorSetLayoutCreationInfo commonDescriptorSetLayoutCreationInfo = {
		.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
		.bindingCount = ArrayLength(commonBindings),
		.bindings = commonBindings,
	};
	VulkanTest(lunaCreateDescriptorSetLayout(device,
											 &commonDescriptorSetLayoutCreationInfo,
											 &descriptorSets.common.layout),
			   "Failed to create common descriptor set layout!");

	const LunaDescriptorSetLayoutBinding cullingBindings[] = {
		{
			.bindingName = "Frustum Culling Data",
			.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
		},
	};
	const LunaDescriptorSetLayoutCreationInfo cullingDescriptorSetLayoutCreationInfo = {
		.bindingCount = ArrayLength(cullingBindings),
		.bindings = cullingBindings,
	};
	VulkanTest(lunaCreateDescriptorSetLayout(device,
											 &cullingDescriptorSetLayoutCreationInfo,
											 &descriptorSets.culling.layout),
			   "Failed to create culling descriptor set layout!");

	const LunaDescriptorSetLayoutBinding rayTracingBindings[] = {
		{
			.bindingName = "Acceleration Structure",
			.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		},
	};
	const LunaDescriptorSetLayoutCreationInfo rayTracingDescriptorSetLayoutCreationInfo = {
		.bindingCount = ArrayLength(rayTracingBindings),
		.bindings = rayTracingBindings,
	};
	VulkanTest(lunaCreateDescriptorSetLayout(device,
											 &rayTracingDescriptorSetLayoutCreationInfo,
											 &descriptorSets.rayTracing.layout),
			   "Failed to create ray tracing descriptor set layout!");
}

void CreateTextureSamplers()
{
	float maxAnisotropy = 0;
	switch (GetState()->options.anisotropy)
	{
		case ANISOTROPY_2X:
			maxAnisotropy = 2;
			break;
		case ANISOTROPY_4X:
			maxAnisotropy = 4;
			break;
		case ANISOTROPY_8X:
			maxAnisotropy = 8;
			break;
		case ANISOTROPY_16X:
			maxAnisotropy = 16;
			break;
		default:
			break;
	}
	maxAnisotropy = min(maxAnisotropy, physicalDeviceProperties.limits.maxSamplerAnisotropy);
	const LunaSamplerCreationInfo linearRepeatSamplerAnisotropyCreateInfo = {
		.magFilter = VK_FILTER_LINEAR,
		.minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.mipmapLodBias = -1.5f,
		.anisotropyEnable = maxAnisotropy == 0 ? VK_FALSE : VK_TRUE,
		.maxAnisotropy = maxAnisotropy,
		.maxLod = VK_LOD_CLAMP_NONE,
	};
	const LunaSamplerCreationInfo linearNoRepeatSamplerAnisotropyCreateInfo = {
		.magFilter = VK_FILTER_LINEAR,
		.minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.mipmapLodBias = -1.5f,
		.anisotropyEnable = maxAnisotropy == 0 ? VK_FALSE : VK_TRUE,
		.maxAnisotropy = maxAnisotropy,
		.maxLod = VK_LOD_CLAMP_NONE,
	};

	const LunaSamplerCreationInfo linearRepeatSamplerNoAnisotropyCreateInfo = {
		.magFilter = VK_FILTER_LINEAR,
		.minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.mipmapLodBias = -1.5f,
		.maxLod = VK_LOD_CLAMP_NONE,
	};
	const LunaSamplerCreationInfo nearestRepeatSamplerNoAnisotropyCreateInfo = {
		.magFilter = VK_FILTER_NEAREST,
		.minFilter = VK_FILTER_NEAREST,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.mipmapLodBias = -1.5f,
		.maxLod = VK_LOD_CLAMP_NONE,
	};
	const LunaSamplerCreationInfo linearNoRepeatSamplerNoAnisotropyCreateInfo = {
		.magFilter = VK_FILTER_LINEAR,
		.minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.mipmapLodBias = -1.5f,
		.maxLod = VK_LOD_CLAMP_NONE,
	};
	const LunaSamplerCreationInfo nearestNoRepeatSamplerNoAnisotropyCreateInfo = {
		.magFilter = VK_FILTER_NEAREST,
		.minFilter = VK_FILTER_NEAREST,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.mipmapLodBias = -1.5f,
		.maxLod = VK_LOD_CLAMP_NONE,
	};
	const LunaSamplerCreationInfo shadowMapAtlasSamplerCreateInfo = {
		.magFilter = VK_FILTER_LINEAR,
		.minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.compareEnable = VK_TRUE,
		.compareOp = VK_COMPARE_OP_GREATER_OR_EQUAL,
	};

	VulkanTest(lunaCreateSampler(device,
								 &linearRepeatSamplerAnisotropyCreateInfo,
								 &textureSamplers.linearRepeatAnisotropy),
			   "Failed to create linear repeating anisotropy texture sampler!");
	VulkanTest(lunaCreateSampler(device,
								 &linearNoRepeatSamplerAnisotropyCreateInfo,
								 &textureSamplers.linearNoRepeatAnisotropy),
			   "Failed to create nearest non-repeating anisotropy texture sampler!");
	VulkanTest(lunaCreateSampler(device,
								 &linearRepeatSamplerNoAnisotropyCreateInfo,
								 &textureSamplers.linearRepeatNoAnisotropy),
			   "Failed to create linear repeating no anisotropy texture sampler!");
	VulkanTest(lunaCreateSampler(device,
								 &nearestRepeatSamplerNoAnisotropyCreateInfo,
								 &textureSamplers.nearestRepeatNoAnisotropy),
			   "Failed to create nearest repeating no anisotropy texture sampler!");
	VulkanTest(lunaCreateSampler(device,
								 &linearNoRepeatSamplerNoAnisotropyCreateInfo,
								 &textureSamplers.linearNoRepeatNoAnisotropy),
			   "Failed to create linear non-repeating no anisotropy texture sampler!");
	VulkanTest(lunaCreateSampler(device,
								 &nearestNoRepeatSamplerNoAnisotropyCreateInfo,
								 &textureSamplers.nearestNoRepeatNoAnisotropy),
			   "Failed to create nearest non-repeating no anisotropy texture sampler!");
	VulkanTest(lunaCreateSampler(device, &shadowMapAtlasSamplerCreateInfo, &textureSamplers.shadowMaps),
			   "Failed to create shadow map atlas texture sampler!");

	const LunaDescriptorImageInfo samplerInfos[6] = {
		{.sampler = textureSamplers.linearRepeatAnisotropy},
		{.sampler = textureSamplers.linearNoRepeatAnisotropy},
		{.sampler = textureSamplers.nearestNoRepeatNoAnisotropy},
		{.sampler = textureSamplers.linearNoRepeatNoAnisotropy},
		{.sampler = textureSamplers.nearestRepeatNoAnisotropy},
		{.sampler = textureSamplers.linearRepeatNoAnisotropy},
	};
	const LunaWriteDescriptorSet descriptorWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Samplers",
		.descriptorArrayElement = 0,
		.descriptorCount = 6,
		.imageInfos = samplerInfos,
	};
	lunaWriteDescriptorSets(device, 1, &descriptorWrite);

	ListInit(textures, LIST_UINT64);
	memset(imageAssetIdToIndexMap, -1, sizeof(*imageAssetIdToIndexMap) * MAX_TEXTURES);
}

// TODO: Revisit this to ensure it's as it should be (update after bind flag or usage of MAX_FRAMES_IN_FLIGHT, for example)
void CreateDescriptorSet()
{
	const uint32_t sampledImageCount = min(physicalDeviceProperties.limits.maxDescriptorSetSampledImages,
										   physicalDeviceProperties.limits.maxPerStageDescriptorSampledImages);
	LunaDescriptorPool descriptorPool = LUNA_NULL_HANDLE;
	const VkDescriptorPoolSize poolSizes[] = {
		{
			.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
			.descriptorCount = min(MAX_TEXTURES + 1, sampledImageCount),
		},
		{
			.type = VK_DESCRIPTOR_TYPE_SAMPLER,
			.descriptorCount = 6,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.descriptorCount = 2,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 6,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			.descriptorCount = 3,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
			.descriptorCount = 1,
		},
	};
	const LunaDescriptorPoolCreationInfo descriptorPoolCreationInfo = {
		.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
		.maxSets = 3,
		.poolSizeCount = ArrayLength(poolSizes),
		.poolSizes = poolSizes,
	};
	VulkanTest(lunaCreateDescriptorPool(device, &descriptorPoolCreationInfo, &descriptorPool),
			   "Failed to create descriptor pool!");

	const LunaDescriptorSetLayout layouts[] = {
		descriptorSets.common.layout,
		descriptorSets.culling.layout,
		descriptorSets.rayTracing.layout,
	};
	LunaDescriptorSet *descriptorSetHandles[] = {
		&descriptorSets.common.set,
		&descriptorSets.culling.set,
		&descriptorSets.rayTracing.set,
	};
	const LunaDescriptorSetAllocationInfo allocationInfo = {
		.descriptorPool = descriptorPool,
		.setLayoutCount = ArrayLength(layouts),
		.setLayouts = layouts,
	};
	VulkanTest(lunaAllocateDescriptorSets(device, &allocationInfo, descriptorSetHandles),
			   "Failed to allocate descriptor sets!");
}

void WriteDescriptorSet()
{
	const LunaDescriptorBufferInfo transformMatrixBufferInfo = {
		.buffer = buffers.uniforms.camera,
	};
	const LunaWriteDescriptorSet transformMatrixWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Camera",
		.descriptorCount = 1,
		.bufferInfos = &transformMatrixBufferInfo,
	};
	const LunaDescriptorBufferInfo lightingBufferInfo = {
		.buffer = buffers.uniforms.lighting,
	};
	const LunaWriteDescriptorSet lightingWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Global Lighting",
		.descriptorCount = 1,
		.bufferInfos = &lightingBufferInfo,
	};
	const LunaDescriptorBufferInfo fogBufferInfo = {
		.buffer = buffers.uniforms.fog,
	};
	const LunaWriteDescriptorSet fogWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Fog",
		.descriptorCount = 1,
		.bufferInfos = &fogBufferInfo,
	};
	const LunaDescriptorBufferInfo clustersBufferInfo = {
		.buffer = buffers.uniforms.clusters,
	};
	const LunaWriteDescriptorSet clustersWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Clusters",
		.descriptorCount = 1,
		.bufferInfos = &clustersBufferInfo,
	};
	const LunaDescriptorBufferInfo instanceDatasUniformBufferInfo = {
		.buffer = buffers.uniforms.instanceDatas,
	};
	const LunaWriteDescriptorSet instanceDatasUniformWrite = {
		.descriptorSet = descriptorSets.common.set,
		.bindingName = "Instance Datas",
		.descriptorCount = 1,
		.bufferInfos = &instanceDatasUniformBufferInfo,
	};
	const LunaWriteDescriptorSet writes[] = {
		transformMatrixWrite,
		lightingWrite,
		fogWrite,
		clustersWrite,
		instanceDatasUniformWrite,
	};
	lunaWriteDescriptorSets(device, ArrayLength(writes), writes);
}
