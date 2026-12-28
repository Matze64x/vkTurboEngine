#include "vkte/physical_device.hpp"

#include "vkte/gpu_support.hpp"
#include "vkte/vkte_log.hpp"

namespace vkte
{
static bool is_swapchain_supported(const vk::PhysicalDevice p_device, const vk::SurfaceKHR& surface)
{
	std::vector<vk::SurfaceFormatKHR> f = p_device.getSurfaceFormatsKHR(surface);
	std::vector<vk::PresentModeKHR> pm = p_device.getSurfacePresentModesKHR(surface);
	return !f.empty() && !pm.empty();
}

bool PhysicalDevice::construct(const Instance& instance, const Features& features, const std::optional<GpuUuid>& gpu, const std::optional<vk::SurfaceKHR>& surface)
{
	extensions = get_required_device_extensions(features);
	for (const vk::PhysicalDevice& candidate : get_physical_devices(instance.get(), VULKAN_HPP_DEFAULT_DISPATCHER))
	{
		GpuInfo candidate_info = get_gpu_info(candidate, features, VULKAN_HPP_DEFAULT_DISPATCHER);
		if (candidate_info.is_supported && surface && features.swapchain) candidate_info.is_supported = is_swapchain_supported(candidate, *surface);
		VKTE_DEBUG("vkte: Found GPU: {}{}", candidate_info.name, candidate_info.is_supported ? "" : " (not supported)");
		if (!candidate_info.is_supported || (gpu && candidate_info.uuid != *gpu)) continue;
		// the first one found among equals
		if (physical_device && !is_better_gpu(candidate_info, info)) continue;
		physical_device = candidate;
		info = candidate_info;
	}
	if (!physical_device)
	{
		VKTE_ERROR("vkte: {}", gpu ? "The selected GPU is missing or not supported!" : "No supported GPU found!");
		return false;
	}
	VKTE_INFO("vkte: GPU: {}", info.name);
	return true;
}

vk::PhysicalDevice PhysicalDevice::get() const
{
	return physical_device;
}

const GpuInfo& PhysicalDevice::get_info() const
{
	return info;
}

const std::vector<const char*>& PhysicalDevice::get_extensions() const
{
	return extensions;
}
} // namespace vkte
