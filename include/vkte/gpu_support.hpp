#pragma once

#include <optional>
#include <vector>
#include "vulkan/vulkan.hpp"
#include "vkte/gpu.hpp"

namespace vkte
{
// empty if the Vulkan library is not installed
std::optional<vk::detail::DynamicLoader> load_vulkan();
std::vector<vk::PhysicalDevice> get_physical_devices(vk::Instance instance, const vk::detail::DispatchLoaderDynamic& dispatcher);
std::vector<const char*> get_required_device_extensions(const Features& features);
// the dispatcher must be initialized with the instance that the device belongs to
GpuInfo get_gpu_info(vk::PhysicalDevice device, const Features& features, const vk::detail::DispatchLoaderDynamic& dispatcher);
// sorts supported GPUs before unsupported ones, then by type, discrete GPUs first, then by memory size
bool is_better_gpu(const GpuInfo& a, const GpuInfo& b);
} // namespace vkte
