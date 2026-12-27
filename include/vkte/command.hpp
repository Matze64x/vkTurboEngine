#pragma once

#include <array>
#include <atomic>
#include <vector>
#include <functional>
#include "vulkan/vulkan.hpp"
#include "vkte/command_pool.hpp"
#include "vkte/global_constants.hpp"
#include "vkte/resource_handles.hpp"
#include "vkte/vulkan_main_context.hpp"

namespace vkte
{
class Command
{
public:
	Command(const VulkanMainContext& vmc);
	void construct();
	void destruct();

	CommandBufferHandle add_command_buffer(QueueFamilyFlags queue);
	vk::CommandBuffer& get(CommandBufferHandle handle);
	vk::CommandBuffer& begin(CommandBufferHandle handle);

	void run_one_time_graphics(const std::function<void(vk::CommandBuffer&)>& record);
	void run_one_time_compute(const std::function<void(vk::CommandBuffer&)>& record);
	void run_one_time_transfer(const std::function<void(vk::CommandBuffer&)>& record);

	// A frame's submissions wait for the previous frame's and for the work Engine::begin_frame()
	// submitted, so frames run one after another on the device.
	void submit_graphics(vk::ArrayProxy<const vk::SubmitInfo2> const& submit_infos);
	void submit_compute(vk::ArrayProxy<const vk::SubmitInfo2> const& submit_infos);
	void submit_transfer(vk::ArrayProxy<const vk::SubmitInfo2> const& submit_infos);

	// per queue type, which other threads may also ask for
	struct TimelineProgress
	{
		vk::Semaphore semaphore;
		// what the semaphore reaches once the submissions so far are done
		uint64_t submitted_value;
	};
	std::vector<TimelineProgress> get_timeline_progress() const;

private:
	enum Type
	{
		GRAPHICS = 0,
		COMPUTE = 1,
		TRANSFER = 2,
		TYPE_COUNT
	};

	friend class Engine;
	// waits until the frame's previous submissions are done
	void begin_frame(uint32_t frame_index);
	void wait_for_frame(uint32_t frame_index) const;
	void end_frame(uint32_t frame_index);
	// the frame's later submissions wait for its compute submissions so far
	void wait_for_compute_submissions();

	void run_one_time(const std::function<void(vk::CommandBuffer&)>& record, const vk::Queue& queue, Type type);
	void submit(Type type, const vk::Queue& queue, vk::ArrayProxy<const vk::SubmitInfo2> const& submit_infos);

	const VulkanMainContext& vmc;
	std::vector<CommandPool> command_pools;
	std::vector<vk::CommandBuffer> one_time_cbs;
	std::vector<vk::CommandBuffer> command_buffers;
	std::array<vk::Semaphore, TYPE_COUNT> timeline_semaphores{};
	std::array<uint64_t, TYPE_COUNT> timeline_values{};
	// timeline_values once submitted, for get_timeline_progress()
	std::array<std::atomic<uint64_t>, TYPE_COUNT> submitted_values{};
	// per frame in flight, the timeline values its submissions signaled last
	std::array<std::array<uint64_t, TYPE_COUNT>, frames_in_flight> frame_end_values{};
	std::array<vk::SemaphoreSubmitInfo, TYPE_COUNT> frame_waits{};
};
} // namespace vkte
