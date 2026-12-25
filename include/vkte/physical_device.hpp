#pragma once

#include <optional>
#include <string_view>
#include <vector>
#include "vulkan/vulkan.hpp"

#include "vkte/device_features.hpp"
#include "vkte/instance.hpp"

namespace vkte
{
class PhysicalDevice
{
public:
	PhysicalDevice() = default;
	void construct(const Instance& instance, const std::vector<const char*>& required_extensions, const DeviceFeatures& features, const DeviceSelection& selection, const std::optional<vk::SurfaceKHR>& surface);
	vk::PhysicalDevice get() const;
	const std::vector<const char*>& get_extensions() const;
	bool has_extension(std::string_view name) const;

private:
	vk::PhysicalDevice physical_device;
	std::vector<const char*> extensions;

	bool is_device_suitable(uint32_t idx, const vk::PhysicalDevice p_device, const DeviceFeatures& features, const std::optional<vk::SurfaceKHR>& surface);
	bool check_feature_support(vk::PhysicalDevice p_device, const DeviceFeatures& features) const;
};
} // namespace vkte
