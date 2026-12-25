#pragma once

#include <string>

namespace vkte
{
struct DeviceFeatures
{
	bool ray_tracing = false;
	bool shader_atomic_float = false;
	// what helps to find out why a device was lost, as far as the device supports it: Engine::describe_device_fault() and Engine::write_marker()
	bool fault_diagnostics = false;
};

struct DeviceSelection
{
	enum class Mode
	{
		// asks on the console if there are several suitable devices
		Ask,
		// prefers discrete over integrated devices, then the one with the most device local memory
		Automatic
	};

	Mode mode = Mode::Ask;
	// picks the suitable device whose name contains this, in either mode; ignored if there is none
	std::string preferred_name;
};
} // namespace vkte
