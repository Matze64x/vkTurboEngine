#include "vkte/vulkan_main_context.hpp"

#include "vkte/gpu_support.hpp"
#include "vkte/vkte_log.hpp"
#include "vkte_window/window.hpp"
#include <SDL3/SDL_vulkan.h>
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#define VMA_IMPLEMENTATION
#include "vk_mem_alloc.h"

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

static VKAPI_ATTR vk::Bool32 VKAPI_CALL debug_callback(vk::DebugUtilsMessageSeverityFlagBitsEXT message_severity, vk::DebugUtilsMessageTypeFlagsEXT message_type, const vk::DebugUtilsMessengerCallbackDataEXT* callback_data, void* user_data)
{
	switch (message_severity)
	{
		case vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose:
			VKTE_DEBUG("Vulkan: {}", callback_data->pMessage);
			break;
		case vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo:
			VKTE_INFO("Vulkan: {}", callback_data->pMessage);
			break;
		case vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning:
			VKTE_WARN("Vulkan: {}", callback_data->pMessage);
			break;
		case vk::DebugUtilsMessageSeverityFlagBitsEXT::eError:
			VKTE_ERROR("Vulkan: {}", callback_data->pMessage);
			break;
	}
	return VK_FALSE;
}

namespace vkte
{
bool VulkanMainContext::construct(const Features& features, const std::optional<GpuUuid>& gpu, std::unique_ptr<Window>& window)
{
	this->features = features;
	dl = load_vulkan();
	if (!dl)
	{
		VKTE_ERROR("vkte: The Vulkan library was not found!");
		return false;
	}
	PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = dl->getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
	VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddr);
	std::vector<const char*> instance_extensions;
	if (window)
	{
		window->hide();
		uint32_t extension_count;
		const char* const* extensions_sdl = SDL_Vulkan_GetInstanceExtensions(&extension_count);
		instance_extensions.assign(extensions_sdl, extensions_sdl + extension_count);
	}
	std::vector<const char*> validation_layers;
	std::vector<vk::ValidationFeatureEnableEXT> validation_feature_enables;
	if (features.khronos_validation)
	{
		validation_layers.push_back("VK_LAYER_KHRONOS_validation");
		if (features.gpu_assisted_validation) validation_feature_enables.push_back(vk::ValidationFeatureEnableEXT::eGpuAssisted);
		if (features.synchronization_validation) validation_feature_enables.push_back(vk::ValidationFeatureEnableEXT::eSynchronizationValidation);
		if (features.best_practices_validation) validation_feature_enables.push_back(vk::ValidationFeatureEnableEXT::eBestPractices);
		if (features.shader_printf) validation_feature_enables.push_back(vk::ValidationFeatureEnableEXT::eDebugPrintf);
	}
	if (!instance.construct(instance_extensions, validation_layers, validation_feature_enables)) return false;
	VULKAN_HPP_DEFAULT_DISPATCHER.init(instance.get());
	setup_debug_messenger();
	if (window) surface = window->create_surface(instance.get());
	if (!physical_device.construct(instance, features, gpu, window ? std::optional(surface) : std::nullopt))
	{
		destruct_instance();
		return false;
	}
	if (window) queue_families.construct(physical_device.get(), surface);
	else queue_families.construct(physical_device.get());
	if (!logical_device.construct(physical_device, features.device_features, queue_families, queues))
	{
		destruct_instance();
		return false;
	}
	VULKAN_HPP_DEFAULT_DISPATCHER.init(logical_device.get());
	create_vma_allocator();
	if (window) window->show();
	return true;
}

void VulkanMainContext::destruct()
{
	vmaDestroyAllocator(va);
	logical_device.destruct();
	destruct_instance();
}

void VulkanMainContext::destruct_instance()
{
	if (surface) instance.get().destroySurfaceKHR(surface);
	instance.get().destroyDebugUtilsMessengerEXT(debug_messenger, nullptr, VULKAN_HPP_DEFAULT_DISPATCHER);
	instance.destruct();
}

const vk::Queue& VulkanMainContext::get_graphics_queue() const
{
	return queues.at(QueueIndex::Graphics);
}

const vk::Queue& VulkanMainContext::get_transfer_queue() const
{
	return queues.at(QueueIndex::Transfer);
}

const vk::Queue& VulkanMainContext::get_compute_queue() const
{
	return queues.at(QueueIndex::Compute);
}

const vk::Queue& VulkanMainContext::get_present_queue() const
{
	return queues.at(QueueIndex::Present);
}

const Features& VulkanMainContext::get_features() const
{
	return features;
}

void VulkanMainContext::create_vma_allocator()
{
	PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = dl->getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
	PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr = dl->getProcAddress<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");
	VmaAllocatorCreateInfo vaci{};
	vaci.instance = instance.get();
	vaci.physicalDevice = physical_device.get();
	vaci.device = logical_device.get();
	vaci.vulkanApiVersion = VK_API_VERSION_1_4;
	vaci.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
	VmaVulkanFunctions vvf{};
	vvf.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
	vvf.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
	vaci.pVulkanFunctions = &vvf;
	vmaCreateAllocator(&vaci, &va);
}

void VulkanMainContext::setup_debug_messenger()
{
	vk::DebugUtilsMessengerCreateInfoEXT dumci;
	dumci.messageSeverity = features.message_severity;
	// the validation layer reports shaders' printf as info messages
	if (features.shader_printf) dumci.messageSeverity |= vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo;
	dumci.messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral | vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation | vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance;
	dumci.pfnUserCallback = debug_callback;
	debug_messenger = instance.get().createDebugUtilsMessengerEXT(dumci, nullptr, VULKAN_HPP_DEFAULT_DISPATCHER);
}
} // namespace vkte
