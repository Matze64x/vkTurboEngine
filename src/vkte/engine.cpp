#include "vkte/engine.hpp"

#include <algorithm>
#include <deque>
#include <sstream>
#include <thread>
#include <unordered_map>
#include "vkte/global_constants.hpp"
#include "vkte/vkte_log.hpp"

namespace vkte
{
Engine::Engine(const EngineSettings& settings) : command(vmc), storage(vmc, command), memory_manager(vmc, storage), shader_repository(get_thread_manager())
{
	if (settings.enable_window)
	{
		window = std::make_unique<Window>();
		window->construct(settings.window_title, settings.window_width, settings.window_height);
	}
	vmc.construct(settings.features, window);
	command.construct();
	for (CommandBufferHandle& cb : frame_work_cbs) cb = command.add_command_buffer(QueueFamilyFlags::Compute);
	memory_manager.construct();
	shader_repository.construct(vmc.logical_device.get(), settings.shader_root_dir, settings.bundled_shader_dir, settings.features.shader_debug_info);
	if (window)
	{
		SwapchainSettings swapchain_settings = Swapchain::choose_settings(vmc.physical_device, *window, vmc.surface, settings.present_settings);
		swapchain = std::make_unique<Swapchain>();
		swapchain->construct(vmc.logical_device.get(), vmc.queue_families, swapchain_settings, command, storage);
		used_present_settings = settings.present_settings;
		ui = std::make_unique<UI>();
		ui->construct(vmc, *swapchain, window->get());
	}
}

Engine::~Engine()
{
	if (window)
	{
		ui->destruct(vmc);
		swapchain->destruct(vmc.logical_device.get(), storage);
	}
	memory_manager.destruct();
	storage.clear();
	for (const vk::Semaphore& semaphore : semaphores)
	{
		if (semaphore) vmc.logical_device.get().destroySemaphore(semaphore);
	}
	for (const vk::Semaphore& semaphore : timeline_semaphores)
	{
		if (semaphore) vmc.logical_device.get().destroySemaphore(semaphore);
	}
	device_timers.clear();
	shader_repository.destruct();
	command.destruct();
	vmc.destruct();
	if (window) window->destruct();
}

void Engine::register_component(Component& component)
{
	components.push_back(&component);
}

const vk::PipelineLayout& Engine::get_pipeline_layout(PipelineHandle handle) const
{
	VKTE_ASSERT(handle.valid() && handle.id < pipelines.size(), "vkte: Invalid pipeline handle!");
	return pipelines.at(handle.id).get_layout();
}

const vk::DescriptorSetLayout& Engine::get_descriptor_set_layout(DescriptorSetLayoutHandle handle) const
{
	VKTE_ASSERT(handle.valid() && handle.id < descriptor_set_layouts.size(), "vkte: Invalid descriptor set layout handle!");
	return descriptor_set_layouts.at(handle.id);
}

const std::vector<vk::DescriptorSet>& Engine::get_descriptor_sets(DescriptorSetsHandle handle) const
{
	VKTE_ASSERT(handle.valid() && handle.id < descriptor_sets.size(), "vkte: Invalid descriptor sets handle!");
	return descriptor_sets.at(handle.id);
}

void Engine::bind(vk::CommandBuffer cb, PipelineHandle pipeline, DescriptorSetsHandle sets, uint32_t descriptor_set_index) const
{
	VKTE_ASSERT(pipeline.valid() && pipeline.id < pipelines.size(), "vkte: Invalid pipeline handle!");
	const Pipeline& p = pipelines.at(pipeline.id);
	p.bind(cb);
	memory_manager.bind_bindless_set(cb, p.get_bind_point(), p.get_layout(), current_frame);
	if (sets.valid()) cb.bindDescriptorSets(p.get_bind_point(), p.get_layout(), 1, get_descriptor_sets(sets)[descriptor_set_index], {});
}

void Engine::wait_for_frame() const
{
	command.wait_for_frame(current_frame);
}

void Engine::begin_frame()
{
	if (window && window->get_refresh_rate() > 0.0f) refresh_rate = window->get_refresh_rate();
	command.begin_frame(current_frame);
	memory_manager.begin_frame();
	bool has_frame_work = false;
	for (const FrameWork* frame_work : frame_works) has_frame_work |= frame_work->has_frame_work();
	for (const std::unique_ptr<AccelerationStructureBuilder>& builder : acceleration_structure_builders) has_frame_work |= builder && builder->has_frame_work();
	if (has_frame_work)
	{
		vk::CommandBuffer& cb = command.begin(frame_work_cbs[current_frame]);
		bool recorded_frame_work = false;
		for (FrameWork* frame_work : frame_works)
		{
			if (!frame_work->has_frame_work()) continue;
			frame_work->record_frame_work(cb, current_frame);
			recorded_frame_work = true;
		}
		if (recorded_frame_work)
		{
			const vk::MemoryBarrier2 barrier(vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eMemoryWrite, vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR, vk::AccessFlagBits2::eShaderRead | vk::AccessFlagBits2::eAccelerationStructureReadKHR);
			cb.pipelineBarrier2(vk::DependencyInfo({}, barrier, {}, {}));
		}
		for (const std::unique_ptr<AccelerationStructureBuilder>& builder : acceleration_structure_builders)
		{
			if (builder && builder->has_frame_work()) builder->begin_frame(cb, current_frame);
		}
		cb.end();
		const vk::CommandBufferSubmitInfo cbsi(cb);
		command.submit_compute(vk::SubmitInfo2({}, {}, cbsi, {}));
		command.wait_for_compute_submissions();
	}
	memory_manager.write_descriptors(current_frame);
}

void Engine::register_frame_work(FrameWork& frame_work)
{
	frame_works.push_back(&frame_work);
}

void Engine::unregister_frame_work(FrameWork& frame_work)
{
	for (uint32_t i = 0; i < frame_works.size(); i++)
	{
		if (frame_works[i] != &frame_work) continue;
		frame_works.erase(frame_works.begin() + i);
		return;
	}
}

void Engine::end_frame()
{
	command.end_frame(current_frame);
	current_frame = (current_frame + 1) % frames_in_flight;
}

void Engine::construct_components(const FrameSettings& settings)
{
	frame_settings = settings;
	for (uint32_t i = 0; i < components.size(); i++)
	{
		declarations.declaring_component = i;
		components[i]->declare_resources(declarations, memory_manager, frame_settings);
	}
	declarations.declaring_component = ~0u;
	build_descriptor_set_layouts();

	pipelines.reserve(declarations.pipelines.size());
	std::vector<const Shader*> shaders;
	for (const std::unique_ptr<ResourceDeclarations::PipelineEntry>& entry : declarations.pipelines)
	{
		pipelines.emplace_back(vmc);
		if (entry->graphics_settings)
		{
			for (const Shader& shader : entry->graphics_settings->shaders) shaders.push_back(&shader);
		}
		else if (entry->compute_settings)
		{
			shaders.push_back(&entry->compute_settings->shader);
		}
		else VKTE_THROW("vkte: Pipeline with no valid settings!");
	}
	VKTE_ASSERT(shader_repository.compile_all(shaders), "vkte: Failed to compile one or more declared shaders!");

	build_pipelines();
	build_descriptor_sets();
}

void Engine::build_descriptor_set_layouts()
{
	descriptor_set_layouts.reserve(declarations.layouts.size());
	for (uint32_t i = 0; i < declarations.layouts.size(); i++)
	{
		ResourceDeclarations::LayoutEntry& entry = *declarations.layouts[i];
		std::sort(entry.bindings.begin(), entry.bindings.end(), [](const vk::DescriptorSetLayoutBinding& a, const vk::DescriptorSetLayoutBinding& b) { return a.binding < b.binding; });

		std::vector<vk::DescriptorBindingFlags> binding_flags(entry.bindings.size(), vk::DescriptorBindingFlagBits::ePartiallyBound);
		vk::DescriptorSetLayoutBindingFlagsCreateInfo dslbfci;
		dslbfci.bindingCount = binding_flags.size();
		dslbfci.pBindingFlags = binding_flags.data();

		vk::DescriptorSetLayoutCreateInfo dslci;
		dslci.bindingCount = entry.bindings.size();
		dslci.pBindings = entry.bindings.data();
		if (!entry.bindings.empty()) dslci.pNext = &dslbfci;

		vk::DescriptorSetLayout layout = vmc.logical_device.get().createDescriptorSetLayout(dslci);
		set_debug_name(vk::ObjectType::eDescriptorSetLayout, uint64_t(static_cast<vk::DescriptorSetLayout::CType>(layout)), std::format("{}_set_layout_{}", owner_name(entry.owner), i));
		descriptor_set_layouts.push_back(layout);
	}
}

void Engine::build_pipelines()
{
	for (uint32_t i = 0; i < declarations.pipelines.size(); i++)
	{
		const ResourceDeclarations::PipelineEntry& entry = *declarations.pipelines[i];
		Pipeline& pipeline = pipelines[i];
		std::vector<vk::DescriptorSetLayout> set_layouts{memory_manager.get_bindless_set_layout()};
		if (entry.layout.valid()) set_layouts.push_back(descriptor_set_layouts.at(entry.layout.id));
		if (entry.graphics_settings) pipeline.construct(*entry.graphics_settings, shader_repository, set_layouts);
		else if (entry.compute_settings) pipeline.construct(*entry.compute_settings, shader_repository, set_layouts);
		else VKTE_THROW("vkte: Pipeline with no valid settings!");
		for (size_t s = 0; s < pipeline.shader_count(); s++)
		{
			set_debug_name(vk::ObjectType::eShaderEXT, uint64_t(static_cast<vk::ShaderEXT::CType>(pipeline.get_shader(s))), std::format("{}_pipeline_{}_{}", owner_name(entry.owner), i, s));
		}
	}
}

void Engine::build_descriptor_sets()
{
	uint32_t total_sets = 0;
	std::unordered_map<vk::DescriptorType, uint32_t> descriptor_counts;
	for (const std::unique_ptr<ResourceDeclarations::SetsEntry>& entry : declarations.sets)
	{
		total_sets += entry->set_count;
		for (const vk::DescriptorSetLayoutBinding& binding : declarations.layouts.at(entry->layout.id)->bindings)
		{
			descriptor_counts[binding.descriptorType] += binding.descriptorCount * entry->set_count;
		}
	}
	if (total_sets == 0) return;

	std::vector<vk::DescriptorPoolSize> pool_sizes;
	for (const std::pair<const vk::DescriptorType, uint32_t>& count : descriptor_counts) pool_sizes.emplace_back(count.first, count.second);
	vk::DescriptorPoolCreateInfo dpci;
	dpci.poolSizeCount = pool_sizes.size();
	dpci.pPoolSizes = pool_sizes.data();
	dpci.maxSets = total_sets;
	descriptor_pool = vmc.logical_device.get().createDescriptorPool(dpci);

	descriptor_sets.resize(declarations.sets.size());
	for (uint32_t i = 0; i < declarations.sets.size(); i++)
	{
		const ResourceDeclarations::SetsEntry& entry = *declarations.sets[i];
		// all the same layout, to allocate every set of this declaration at once
		std::vector<vk::DescriptorSetLayout> layouts(entry.set_count, descriptor_set_layouts.at(entry.layout.id));
		vk::DescriptorSetAllocateInfo dsai;
		dsai.descriptorPool = descriptor_pool;
		dsai.descriptorSetCount = layouts.size();
		dsai.pSetLayouts = layouts.data();
		descriptor_sets[i] = vmc.logical_device.get().allocateDescriptorSets(dsai);
	}

	// deques, because the infos have to stay put until the single updateDescriptorSets() below reads them
	std::deque<std::vector<vk::DescriptorBufferInfo>> buffer_infos;
	std::deque<std::vector<vk::DescriptorImageInfo>> image_infos;
	std::vector<vk::WriteDescriptorSet> writes;
	for (uint32_t i = 0; i < declarations.sets.size(); i++)
	{
		const ResourceDeclarations::SetsEntry& entry = *declarations.sets[i];
		for (const std::optional<ResourceDeclarations::Descriptor>& slot : entry.descriptors)
		{
			// a binding that nothing was ever written to (relying on the partially-bound flag) leaves its slot empty
			if (!slot) continue;
			const ResourceDeclarations::Descriptor& descriptor = slot.value();

			vk::WriteDescriptorSet wds;
			wds.dstSet = descriptor_sets[i][descriptor.set];
			wds.dstBinding = descriptor.binding;
			wds.dstArrayElement = 0;
			wds.descriptorType = descriptor.type;
			if (!descriptor.resources.front().is_image)
			{
				std::vector<vk::DescriptorBufferInfo>& infos = buffer_infos.emplace_back();
				for (const ResourceHandle& resource : descriptor.resources)
				{
					Buffer& buffer = storage.get_buffer(resource);
					infos.emplace_back(buffer.get(), 0, buffer.get_byte_size());
					if (buffer.pNext) wds.pNext = buffer.pNext;
				}
				wds.pBufferInfo = infos.data();
				wds.descriptorCount = infos.size();
			}
			else
			{
				std::vector<vk::DescriptorImageInfo>& infos = image_infos.emplace_back();
				for (const ResourceHandle& resource : descriptor.resources)
				{
					Image& image = storage.get_image(resource);
					infos.emplace_back(image.get_sampler(), image.get_view(), image.get_layout());
				}
				wds.pImageInfo = infos.data();
				wds.descriptorCount = infos.size();
			}
			if (wds.descriptorCount > 0) writes.push_back(wds);
		}
	}
	vmc.logical_device.get().updateDescriptorSets(writes, {});
}

std::string Engine::describe_device_fault() const
{
	if (!vmc.physical_device.has_extension(VK_EXT_DEVICE_FAULT_EXTENSION_NAME) || !VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceFaultInfoEXT) return "";
	const VkDevice device = vmc.logical_device.get();
	VkDeviceFaultCountsEXT counts{.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
	if (VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceFaultInfoEXT(device, &counts, nullptr) != VK_SUCCESS) return "";
	std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
	std::vector<VkDeviceFaultVendorInfoEXT> vendor_infos(counts.vendorInfoCount);
	counts.vendorBinarySize = 0;
	VkDeviceFaultInfoEXT info{.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT};
	info.pAddressInfos = addresses.data();
	info.pVendorInfos = vendor_infos.data();
	if (VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceFaultInfoEXT(device, &counts, &info) < 0) return "";
	std::ostringstream text;
	text << info.description << '\n';
	for (uint32_t i = 0; i < counts.addressInfoCount; i++)
	{
		text << vk::to_string(vk::DeviceFaultAddressTypeEXT(addresses[i].addressType)) << " at 0x" << std::hex << addresses[i].reportedAddress << ", give or take 0x" << addresses[i].addressPrecision << std::dec << '\n';
	}
	for (uint32_t i = 0; i < counts.vendorInfoCount; i++)
	{
		text << vendor_infos[i].description << ", code 0x" << std::hex << vendor_infos[i].vendorFaultCode << ", data 0x" << vendor_infos[i].vendorFaultData << std::dec << '\n';
	}
	return text.str();
}

bool Engine::write_marker(vk::CommandBuffer cb, vk::PipelineStageFlagBits stage, vk::Buffer buffer, vk::DeviceSize byte_offset, uint32_t value) const
{
	// the function with vk::PipelineStageFlagBits2 is missing in some drivers
	if (!vmc.physical_device.has_extension(VK_AMD_BUFFER_MARKER_EXTENSION_NAME) || !VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdWriteBufferMarkerAMD) return false;
	cb.writeBufferMarkerAMD(stage, buffer, byte_offset, value);
	return true;
}

void Engine::wait_idle() const
{
	vmc.logical_device.get().waitIdle();
}

uint32_t Engine::get_queue_family_index(QueueFamilyFlags queue) const
{
	return vmc.queue_families.get(queue);
}

bool Engine::resize(const PresentSettings& present_settings)
{
	VKTE_ASSERT(window && swapchain, "vkte: Engine has no window; EngineSettings::enable_window was false!");
	SwapchainSettings swapchain_settings = Swapchain::choose_settings(vmc.physical_device, *window, vmc.surface, present_settings);
	if (swapchain_settings.extent.width == 0 || swapchain_settings.extent.height == 0) return false;
	swapchain->destruct(vmc.logical_device.get(), storage);
	swapchain->construct(vmc.logical_device.get(), vmc.queue_families, swapchain_settings, command, storage);
	used_present_settings = present_settings;
	return true;
}

vk::ResultValue<uint32_t> Engine::acquire_next_image(vk::Semaphore semaphore) const
{
	VKTE_ASSERT(swapchain, "vkte: Engine has no swapchain; EngineSettings::enable_window was false!");
	return vmc.logical_device.get().acquireNextImageKHR(swapchain->get(), uint64_t(-1), semaphore);
}

vk::Result Engine::present(const vk::PresentInfoKHR& present_info)
{
	VKTE_ASSERT(window, "vkte: Engine has no window; EngineSettings::enable_window was false!");
	float max_rate = used_present_settings.max_frame_rate;
	const bool is_fifo = swapchain->get_present_mode() == vk::PresentModeKHR::eFifo;
	if (is_fifo ? used_present_settings.limit_fifo : used_present_settings.limit_to_refresh_rate)
	{
		const float display_rate = is_fifo ? refresh_rate * 1.25f : refresh_rate;
		max_rate = max_rate > 0.0f ? std::min(max_rate, display_rate) : display_rate;
	}
	if (max_rate > 0.0f)
	{
		const std::chrono::steady_clock::duration min_interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>(1.0f / max_rate));
		std::this_thread::sleep_until(next_present_time);
		next_present_time = std::max(next_present_time, std::chrono::steady_clock::now() - min_interval) + min_interval;
	}
	return vmc.get_present_queue().presentKHR(present_info);
}

Window& Engine::get_window()
{
	VKTE_ASSERT(window, "vkte: Engine has no window; EngineSettings::enable_window was false!");
	return *window;
}

Swapchain& Engine::get_swapchain()
{
	VKTE_ASSERT(swapchain, "vkte: Engine has no swapchain; EngineSettings::enable_window was false!");
	return *swapchain;
}

UI& Engine::get_ui()
{
	VKTE_ASSERT(ui, "vkte: Engine has no UI; EngineSettings::enable_window was false!");
	return *ui;
}

SemaphoreHandle Engine::add_semaphore()
{
	vk::SemaphoreCreateInfo sci;
	semaphores.push_back(vmc.logical_device.get().createSemaphore(sci));
	return SemaphoreHandle{uint32_t(semaphores.size() - 1)};
}

void Engine::destroy(SemaphoreHandle handle)
{
	VKTE_ASSERT(handle.valid() && handle.id < semaphores.size(), "vkte: Invalid semaphore handle!");
	vmc.logical_device.get().destroySemaphore(semaphores.at(handle.id));
	semaphores.at(handle.id) = vk::Semaphore();
}

vk::Semaphore Engine::get(SemaphoreHandle handle) const
{
	VKTE_ASSERT(handle.valid() && handle.id < semaphores.size(), "vkte: Invalid semaphore handle!");
	return semaphores.at(handle.id);
}

TimelineSemaphoreHandle Engine::add_timeline_semaphore()
{
	const vk::SemaphoreTypeCreateInfo stci(vk::SemaphoreType::eTimeline, 0);
	const vk::SemaphoreCreateInfo sci({}, &stci);
	timeline_semaphores.push_back(vmc.logical_device.get().createSemaphore(sci));
	return TimelineSemaphoreHandle{uint32_t(timeline_semaphores.size() - 1)};
}

void Engine::destroy(TimelineSemaphoreHandle handle)
{
	VKTE_ASSERT(handle.valid() && handle.id < timeline_semaphores.size(), "vkte: Invalid timeline semaphore handle!");
	vmc.logical_device.get().destroySemaphore(timeline_semaphores.at(handle.id));
	timeline_semaphores.at(handle.id) = vk::Semaphore();
}

vk::Semaphore Engine::get(TimelineSemaphoreHandle handle) const
{
	VKTE_ASSERT(handle.valid() && handle.id < timeline_semaphores.size(), "vkte: Invalid timeline semaphore handle!");
	return timeline_semaphores.at(handle.id);
}

void Engine::wait_semaphore(TimelineSemaphoreHandle handle, uint64_t value) const
{
	const vk::Semaphore semaphore = get(handle);
	const vk::SemaphoreWaitInfo swi({}, semaphore, value);
	VKTE_CHECK(vmc.logical_device.get().waitSemaphores(swi, uint64_t(-1)), "vkte: Failed to wait for timeline semaphore!");
}

DeviceTimerHandle Engine::add_device_timer(uint32_t timer_count)
{
	device_timers.push_back(std::unique_ptr<DeviceTimer>(new DeviceTimer(vmc, timer_count)));
	return DeviceTimerHandle{uint32_t(device_timers.size() - 1)};
}

void Engine::destroy(DeviceTimerHandle handle)
{
	VKTE_ASSERT(handle.valid() && handle.id < device_timers.size() && device_timers.at(handle.id), "vkte: Invalid device timer handle!");
	device_timers.at(handle.id).reset();
}

DeviceTimer& Engine::get(DeviceTimerHandle handle) const
{
	VKTE_ASSERT(handle.valid() && handle.id < device_timers.size() && device_timers.at(handle.id), "vkte: Invalid device timer handle!");
	return *device_timers.at(handle.id);
}

AccelerationStructureBuilderHandle Engine::add_acceleration_structure_builder()
{
	acceleration_structure_builders.push_back(std::unique_ptr<AccelerationStructureBuilder>(new AccelerationStructureBuilder(vmc, memory_manager)));
	return AccelerationStructureBuilderHandle{uint32_t(acceleration_structure_builders.size() - 1)};
}

void Engine::destroy(AccelerationStructureBuilderHandle handle)
{
	VKTE_ASSERT(handle.valid() && handle.id < acceleration_structure_builders.size() && acceleration_structure_builders.at(handle.id), "vkte: Invalid acceleration structure builder handle!");
	acceleration_structure_builders.at(handle.id).reset();
}

AccelerationStructureBuilder& Engine::get(AccelerationStructureBuilderHandle handle) const
{
	VKTE_ASSERT(handle.valid() && handle.id < acceleration_structure_builders.size() && acceleration_structure_builders.at(handle.id), "vkte: Invalid acceleration structure builder handle!");
	return *acceleration_structure_builders.at(handle.id);
}

const char* Engine::owner_name(uint32_t component) const
{
	if (component >= components.size()) return "engine";
	return components[component]->name();
}

bool Engine::reload_shaders_all()
{
	if (!shader_repository.recompile_all()) return false;
	for (Pipeline& pipeline : pipelines) pipeline.destruct();
	build_pipelines();
	return true;
}

void Engine::destruct_components()
{
	for (Pipeline& pipeline : pipelines) pipeline.destruct();
	pipelines.clear();
	declarations.pipelines.clear();
	if (descriptor_pool)
	{
		vmc.logical_device.get().destroyDescriptorPool(descriptor_pool);
		descriptor_pool = nullptr;
	}
	descriptor_sets.clear();
	declarations.sets.clear();
	for (const vk::DescriptorSetLayout& layout : descriptor_set_layouts) vmc.logical_device.get().destroyDescriptorSetLayout(layout);
	descriptor_set_layouts.clear();
	declarations.layouts.clear();
	for (Component* component : components) component->destruct(memory_manager);
}

void Engine::set_debug_name(vk::ObjectType type, uint64_t handle, const std::string& name) const
{
	vk::DebugUtilsObjectNameInfoEXT duoni(type, handle, name.c_str());
	vmc.logical_device.get().setDebugUtilsObjectNameEXT(duoni);
}
} // namespace vkte
