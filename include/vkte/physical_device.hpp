#pragma once

#include <optional>
#include <vector>
#include "vulkan/vulkan.hpp"

#include "vkte/gpu.hpp"
#include "vkte/instance.hpp"

namespace vkte
{
class PhysicalDevice
{
public:
	PhysicalDevice() = default;
	// uses the given GPU, or the best supported one if it is empty; returns false if there is none
	[[nodiscard]] bool construct(const Instance& instance, const Features& features, const std::optional<GpuUuid>& gpu, const std::optional<vk::SurfaceKHR>& surface);
	vk::PhysicalDevice get() const;
	const GpuInfo& get_info() const;
	const std::vector<const char*>& get_extensions() const;

private:
	vk::PhysicalDevice physical_device;
	GpuInfo info;
	std::vector<const char*> extensions;
};
} // namespace vkte
