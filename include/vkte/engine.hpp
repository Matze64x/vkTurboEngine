#pragma once

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>
#include "vkte/acceleration_structure_builder.hpp"
#include "vkte/component.hpp"
#include "vkte/device_timer.hpp"
#include "vkte/global_constants.hpp"
#include "vkte/memory_manager.hpp"
#include "vkte/pipeline.hpp"
#include "vkte/resource_declarations.hpp"
#include "vkte/resource_handles.hpp"
#include "vkte/shader_repository.hpp"
#include "vkte/storage.hpp"
#include "vkte/swapchain.hpp"
#include "vkte/thread_manager.hpp"
#include "vkte/command.hpp"
#include "vkte/frame_work.hpp"
#include "vkte/vulkan_main_context.hpp"
#include "vkte_window/window.hpp"
#include "vkte_window/ui.hpp"

namespace vkte
{
struct EngineSettings
{
	Features features;
	std::string shader_root_dir;
	// where vkte's own shaders are, for programs that are installed; empty uses the ones in vkte's sources
	std::string bundled_shader_dir;
	bool enable_window = true;
	std::string window_title = "vkte";
	uint32_t window_width = 1920;
	uint32_t window_height = 1080;
	PresentSettings present_settings;
};

struct FrameSettings
{
	vk::Format color_format = vk::Format::eUndefined;
	vk::Format depth_format = vk::Format::eUndefined;
	vk::SampleCountFlagBits samples = vk::SampleCountFlagBits::e1;
};

class Engine
{
public:
	explicit Engine(const EngineSettings& settings);
	~Engine();
	// Waits until the frame's previous use is over. Before the frame's work, it records the registered
	// frame work and builds the acceleration structures changed since the last frame.
	void begin_frame();
	void end_frame();
	uint32_t get_current_frame() const { return current_frame; }

	// the component must outlive the Engine
	void register_component(Component& component);
	// collects every component's declarations and builds all of them
	void construct_components(const FrameSettings& settings = FrameSettings());
	// recompiles and rebuilds every declared pipeline; returns false if any compile failed, in which case no pipeline is rebuilt and every old one stays usable
	bool reload_shaders_all();
	void destruct_components();

	const vk::PipelineLayout& get_pipeline_layout(PipelineHandle handle) const;
	const vk::DescriptorSetLayout& get_descriptor_set_layout(DescriptorSetLayoutHandle handle) const;
	const std::vector<vk::DescriptorSet>& get_descriptor_sets(DescriptorSetsHandle handle) const;
	void bind(vk::CommandBuffer cb, PipelineHandle pipeline, DescriptorSetsHandle sets = {}, uint32_t descriptor_set_index = 0) const;
	void wait_idle() const;
	// Until the GPU is done with what begin_frame() waits for. Together with acquire_next_image() and present(), it may be called by another
	// thread, as long as nothing else of the engine is used meanwhile.
	void wait_for_frame() const;
	// What the driver knows about why the device was lost, with a line for each thing. Needs DeviceFeatures::fault_diagnostics, and is empty if the device doesn't support it.
	std::string describe_device_fault() const;
	// Writes the value into the buffer once everything before it has reached the stage, even if the device is lost right after that. Returns false if the device can't do that.
	bool write_marker(vk::CommandBuffer cb, vk::PipelineStageFlagBits stage, vk::Buffer buffer, vk::DeviceSize byte_offset, uint32_t value) const;
	const vk::Device& get_device() const { return vmc.logical_device.get(); }
	vk::PhysicalDeviceProperties get_physical_device_properties() const { return vmc.physical_device.get().getProperties(); }
	uint32_t get_queue_family_index(QueueFamilyFlags queue) const;
	Window& get_window();
	Command& get_command() { return command; }
	Storage& get_storage() { return storage; }
	MemoryManager& get_memory_manager() { return memory_manager; }

	SemaphoreHandle add_semaphore();
	void destroy(SemaphoreHandle handle);
	vk::Semaphore get(SemaphoreHandle handle) const;

	TimelineSemaphoreHandle add_timeline_semaphore();
	void destroy(TimelineSemaphoreHandle handle);
	vk::Semaphore get(TimelineSemaphoreHandle handle) const;
	void wait_semaphore(TimelineSemaphoreHandle handle, uint64_t value) const;

	// timer_count named timestamp slots backed by a single query pool
	DeviceTimerHandle add_device_timer(uint32_t timer_count);
	void destroy(DeviceTimerHandle handle);
	DeviceTimer& get(DeviceTimerHandle handle) const;

	// recorded at every begin_frame() until it is unregistered
	void register_frame_work(FrameWork& frame_work);
	void unregister_frame_work(FrameWork& frame_work);

	AccelerationStructureBuilderHandle add_acceleration_structure_builder();
	void destroy(AccelerationStructureBuilderHandle handle);
	AccelerationStructureBuilder& get(AccelerationStructureBuilderHandle handle) const;

	// returns false and keeps the swapchain if the surface has no size, such as that of a minimized window on Windows
	bool resize(const PresentSettings& present_settings);
	Swapchain& get_swapchain();
	UI& get_ui();
	vk::ResultValue<uint32_t> acquire_next_image(vk::Semaphore semaphore) const;
	vk::Result present(const vk::PresentInfoKHR& present_info);

private:
	uint32_t current_frame = 0;
	std::unique_ptr<Window> window;
	VulkanMainContext vmc;
	Command command;
	Storage storage;
	MemoryManager memory_manager;
	ShaderRepository shader_repository;
	FrameSettings frame_settings;
	std::vector<Component*> components;
	std::vector<FrameWork*> frame_works;
	ResourceDeclarations declarations;
	vk::DescriptorPool descriptor_pool;
	std::vector<vk::DescriptorSetLayout> descriptor_set_layouts;
	std::vector<std::vector<vk::DescriptorSet>> descriptor_sets;
	std::vector<vkte::Pipeline> pipelines;
	std::vector<vk::Semaphore> semaphores;
	std::vector<vk::Semaphore> timeline_semaphores;
	std::vector<std::unique_ptr<DeviceTimer>> device_timers;
	std::vector<std::unique_ptr<AccelerationStructureBuilder>> acceleration_structure_builders;
	std::array<CommandBufferHandle, frames_in_flight> frame_work_cbs;
	std::unique_ptr<Swapchain> swapchain;
	PresentSettings used_present_settings;
	std::chrono::steady_clock::time_point next_present_time;
	// asked for in begin_frame(), as only the window's thread can do that
	float refresh_rate = 60.0f;
	std::unique_ptr<UI> ui;

	void build_descriptor_set_layouts();
	void build_pipelines();
	void build_descriptor_sets();
	void release_declared();
	void set_debug_name(vk::ObjectType type, uint64_t handle, const std::string& name) const;
	const char* owner_name(uint32_t component) const;
};
} // namespace vkte
