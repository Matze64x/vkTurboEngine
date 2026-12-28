#include "vkte/gpu.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>
#include "vkte/device_feature_chain.hpp"
#include "vkte/gpu_support.hpp"
#include "vkte/name_list.hpp"

namespace vkte
{
std::optional<vk::detail::DynamicLoader> load_vulkan()
{
	// the loader only reports a missing library by throwing
	try
	{
		return std::optional<vk::detail::DynamicLoader>(std::in_place);
	}
	catch (const std::runtime_error&)
	{
		return std::nullopt;
	}
}

std::vector<vk::PhysicalDevice> get_physical_devices(vk::Instance instance, const vk::detail::DispatchLoaderDynamic& dispatcher)
{
	uint32_t count = 0;
	if (instance.enumeratePhysicalDevices(&count, nullptr, dispatcher) != vk::Result::eSuccess) return {};
	std::vector<vk::PhysicalDevice> devices(count);
	if (instance.enumeratePhysicalDevices(&count, devices.data(), dispatcher) != vk::Result::eSuccess) return {};
	return devices;
}

std::vector<const char*> get_required_device_extensions(const Features& features)
{
	std::vector<const char*> device_extensions;
	if (features.swapchain) device_extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	if (features.device_features.ray_tracing)
	{
		device_extensions.push_back(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
		device_extensions.push_back(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
		device_extensions.push_back(VK_KHR_RAY_QUERY_EXTENSION_NAME);
		device_extensions.push_back(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
		device_extensions.push_back(VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME);
	}
	device_extensions.push_back(VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME);
	device_extensions.push_back(VK_EXT_EXTENDED_DYNAMIC_STATE_2_EXTENSION_NAME);
	device_extensions.push_back(VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME);
	device_extensions.push_back(VK_EXT_VERTEX_INPUT_DYNAMIC_STATE_EXTENSION_NAME);
	device_extensions.push_back(VK_EXT_SHADER_OBJECT_EXTENSION_NAME);
	if (features.device_features.shader_atomic_float) device_extensions.push_back(VK_EXT_SHADER_ATOMIC_FLOAT_EXTENSION_NAME);
	return device_extensions;
}

GpuInfo get_gpu_info(vk::PhysicalDevice device, const Features& features, const vk::detail::DispatchLoaderDynamic& dispatcher)
{
	vk::PhysicalDeviceIDProperties id_properties;
	vk::PhysicalDeviceProperties2 properties;
	properties.pNext = &id_properties;
	device.getProperties2(&properties, dispatcher);
	GpuInfo info{.name = std::string(properties.properties.deviceName.data()), .properties = properties.properties};
	std::ranges::copy(id_properties.deviceUUID, info.uuid.begin());

	const vk::PhysicalDeviceMemoryProperties memory = device.getMemoryProperties(dispatcher);
	for (uint32_t i = 0; i < memory.memoryHeapCount; i++)
	{
		if (memory.memoryHeaps[i].flags & vk::MemoryHeapFlagBits::eDeviceLocal) info.device_local_bytes += memory.memoryHeaps[i].size;
	}

	const std::vector<vk::ExtensionProperties> extensions = device.enumerateDeviceExtensionProperties(nullptr, dispatcher);
	std::vector<const char*> extension_names;
	for (const vk::ExtensionProperties& extension : extensions) extension_names.push_back(extension.extensionName);
	info.is_supported = all_available(get_required_device_extensions(features), extension_names) && is_feature_chain_satisfied(build_required_feature_chain(features.device_features), query_supported_feature_chain(device, dispatcher));
	return info;
}

// discrete GPUs first, then integrated ones, those that a virtual machine passes on, and software ones
static uint32_t get_type_rank(vk::PhysicalDeviceType type)
{
	switch (type)
	{
		case vk::PhysicalDeviceType::eDiscreteGpu: return 0;
		case vk::PhysicalDeviceType::eIntegratedGpu: return 1;
		case vk::PhysicalDeviceType::eVirtualGpu: return 2;
		case vk::PhysicalDeviceType::eCpu: return 4;
		default: return 3;
	}
}

bool is_better_gpu(const GpuInfo& a, const GpuInfo& b)
{
	const auto get_rank = [](const GpuInfo& gpu) { return std::tuple(!gpu.is_supported, get_type_rank(gpu.properties.deviceType)); };
	return get_rank(a) != get_rank(b) ? get_rank(a) < get_rank(b) : a.device_local_bytes > b.device_local_bytes;
}

std::vector<GpuInfo> get_gpus(const Features& features)
{
	const std::optional<vk::detail::DynamicLoader> loader = load_vulkan();
	if (!loader) return {};
	// not the default dispatcher, whose functions a running engine uses
	vk::detail::DispatchLoaderDynamic dispatcher(loader->getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr"));
	vk::ApplicationInfo application_info;
	application_info.apiVersion = VK_API_VERSION_1_4;
	vk::InstanceCreateInfo instance_info;
	instance_info.pApplicationInfo = &application_info;
	vk::Instance instance;
	if (vk::createInstance(&instance_info, nullptr, &instance, dispatcher) != vk::Result::eSuccess) return {};
	dispatcher.init(instance);
	std::vector<GpuInfo> gpus;
	for (const vk::PhysicalDevice& device : get_physical_devices(instance, dispatcher)) gpus.push_back(get_gpu_info(device, features, dispatcher));
	instance.destroy(nullptr, dispatcher);
	std::ranges::stable_sort(gpus, is_better_gpu);
	return gpus;
}
} // namespace vkte
