#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "vulkan/vulkan.hpp"
#include "vkte/features.hpp"

namespace vkte
{
// stays the same across reboots and driver updates, so applications can store it
using GpuUuid = std::array<uint8_t, VK_UUID_SIZE>;

struct GpuInfo
{
	GpuUuid uuid{};
	std::string name;
	vk::PhysicalDeviceProperties properties;
	vk::DeviceSize device_local_bytes = 0;
	// whether the GPU has the requested features
	bool is_supported = false;
};

// lists all GPUs, the best supported one first; can be called at any time, even before creating an engine
std::vector<GpuInfo> get_gpus(const Features& features);
} // namespace vkte
