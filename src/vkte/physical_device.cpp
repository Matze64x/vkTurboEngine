#include "vkte/physical_device.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <tuple>

#include "vkte/device_feature_chain.hpp"
#include "vkte/name_list.hpp"
#include "vkte/vkte_log.hpp"

namespace vkte
{
namespace
{
uint32_t get_type_score(vk::PhysicalDeviceType type)
{
	switch (type)
	{
		case vk::PhysicalDeviceType::eDiscreteGpu: return 3;
		case vk::PhysicalDeviceType::eIntegratedGpu: return 2;
		case vk::PhysicalDeviceType::eVirtualGpu: return 1;
		default: return 0;
	}
}

vk::DeviceSize get_device_local_byte_size(vk::PhysicalDevice p_device)
{
	const vk::PhysicalDeviceMemoryProperties properties = p_device.getMemoryProperties();
	vk::DeviceSize byte_size = 0;
	for (uint32_t i = 0; i < properties.memoryHeapCount; ++i)
	{
		if (properties.memoryHeaps[i].flags & vk::MemoryHeapFlagBits::eDeviceLocal) byte_size += properties.memoryHeaps[i].size;
	}
	return byte_size;
}

bool is_worse_device(vk::PhysicalDevice a, vk::PhysicalDevice b)
{
	const auto get_score = [](vk::PhysicalDevice p_device) { return std::make_tuple(get_type_score(p_device.getProperties().deviceType), get_device_local_byte_size(p_device)); };
	return get_score(a) < get_score(b);
}

uint32_t ask_for_device(const std::vector<uint32_t>& suitable_p_devices)
{
	uint32_t pd_idx = 0;
	do
	{
		std::cerr << "Select one of the suitable GPUs by typing the number" << std::endl;
		std::cin >> pd_idx;
	} while (std::find(suitable_p_devices.begin(), suitable_p_devices.end(), pd_idx) == suitable_p_devices.end());
	return pd_idx;
}
} // namespace

void PhysicalDevice::construct(const Instance& instance, const std::vector<const char*>& required_extensions, const DeviceFeatures& features, const DeviceSelection& selection, const std::optional<vk::SurfaceKHR>& surface)
{
	extensions.insert(extensions.end(), required_extensions.begin(), required_extensions.end());

	std::vector<vk::PhysicalDevice> physical_devices = instance.get_physical_devices();
	std::vector<uint32_t> suitable_p_devices;
	for (uint32_t i = 0; i < physical_devices.size(); ++i)
	{
		if (is_device_suitable(i, physical_devices[i], features, surface))
		{
			suitable_p_devices.push_back(i);
		}
	}
	std::vector<uint32_t>::const_iterator preferred = suitable_p_devices.end();
	if (!selection.preferred_name.empty())
	{
		preferred = std::find_if(suitable_p_devices.begin(), suitable_p_devices.end(), [&](uint32_t i) { return std::string(physical_devices[i].getProperties().deviceName.data()).find(selection.preferred_name) != std::string::npos; });
		if (preferred == suitable_p_devices.end()) VKTE_WARN("vkte: No suitable GPU with \"{}\" in its name", selection.preferred_name);
	}
	if (preferred != suitable_p_devices.end())
	{
		physical_device = physical_devices[*preferred];
	}
	else if (suitable_p_devices.size() > 1)
	{
		if (selection.mode == DeviceSelection::Mode::Ask) physical_device = physical_devices[ask_for_device(suitable_p_devices)];
		else physical_device = physical_devices[*std::max_element(suitable_p_devices.begin(), suitable_p_devices.end(), [&](uint32_t a, uint32_t b) { return is_worse_device(physical_devices[a], physical_devices[b]); })];
	}
	else if (suitable_p_devices.size() == 1)
	{
		VKTE_INFO("vkte: Only one suitable GPU. Using this one.");
		physical_device = physical_devices[suitable_p_devices.front()];
	}
	else
	{
		VKTE_THROW("vkte: No suitable GPU found!");
	}
	vk::PhysicalDeviceProperties pdp = physical_device.getProperties();
	VKTE_INFO("vkte: GPU: {}", std::string(pdp.deviceName.data()));
	if (features.fault_diagnostics)
	{
		const std::vector<vk::ExtensionProperties> available = physical_device.enumerateDeviceExtensionProperties();
		for (const char* optional : {VK_EXT_DEVICE_FAULT_EXTENSION_NAME, VK_AMD_BUFFER_MARKER_EXTENSION_NAME})
		{
			if (std::any_of(available.begin(), available.end(), [&](const vk::ExtensionProperties& ext) { return std::string_view(ext.extensionName) == optional; })) extensions.push_back(optional);
		}
	}
}

vk::PhysicalDevice PhysicalDevice::get() const
{
	return physical_device;
}

const std::vector<const char*>& PhysicalDevice::get_extensions() const
{
	return extensions;
}

bool PhysicalDevice::has_extension(std::string_view name) const
{
	return std::any_of(extensions.begin(), extensions.end(), [&](const char* extension) { return extension == name; });
}

bool is_swapchain_supported(const vk::PhysicalDevice p_device, const vk::SurfaceKHR& surface)
{
	std::vector<vk::SurfaceFormatKHR> f = p_device.getSurfaceFormatsKHR(surface);
	std::vector<vk::PresentModeKHR> pm = p_device.getSurfacePresentModesKHR(surface);
	return !f.empty() && !pm.empty();
}

bool PhysicalDevice::is_device_suitable(uint32_t idx, const vk::PhysicalDevice p_device, const DeviceFeatures& features, const std::optional<vk::SurfaceKHR>& surface)
{
	vk::PhysicalDeviceProperties pdp = p_device.getProperties();
	std::vector<vk::ExtensionProperties> available_extensions = p_device.enumerateDeviceExtensionProperties();
	std::vector<const char*> avail_ext_names;
	for (const vk::ExtensionProperties& ext : available_extensions) avail_ext_names.push_back(ext.extensionName);
	std::cerr << "  " << idx << " " << pdp.deviceName << " ";
	bool suitable = all_available(extensions, avail_ext_names) && check_feature_support(p_device, features);
	if (suitable && surface.has_value() && contains(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
	{
		suitable = is_swapchain_supported(p_device, surface.value());
	}
	if (!suitable)
	{
		std::cerr << "(not suitable)\n";
		return false;
	}
	std::cerr << "(suitable)\n";
	return true;
}

bool PhysicalDevice::check_feature_support(vk::PhysicalDevice p_device, const DeviceFeatures& features) const
{
	const DeviceFeatureChain requested = build_required_feature_chain(features);
	const DeviceFeatureChain supported = query_supported_feature_chain(p_device);
	return is_feature_chain_satisfied(requested, supported);
}
} // namespace vkte
