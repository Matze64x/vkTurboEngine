#pragma once

#include "vulkan/vulkan.hpp"
#include "vkte/device_features.hpp"

namespace vkte
{
struct Features
{
	bool khronos_validation = false;
	// only take effect when khronos_validation is also set
	bool gpu_assisted_validation = false;
	bool synchronization_validation = false;
	bool best_practices_validation = false;
	vk::DebugUtilsMessageSeverityFlagsEXT message_severity = vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning | vk::DebugUtilsMessageSeverityFlagBitsEXT::eError;
	bool swapchain = false;
	DeviceFeatures device_features;
	// compiles the shaders with debug information and writes their SPIR-V to <shader_root_dir>/debug_spirv
	bool shader_debug_info = false;
	// lets shaders printf through the validation layer; only with khronos_validation
	bool shader_printf = false;
};
} // namespace vkte
