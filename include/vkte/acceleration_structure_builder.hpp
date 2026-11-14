#pragma once

#include <array>
#include "vkte/global_constants.hpp"
#include "vkte/vulkan_main_context.hpp"
#include "vkte/memory_manager.hpp"
#include "vkte/resource_handles.hpp"
#include <set>

namespace vkte
{
class Engine;

// Changes are built when the next frame begins, after the previous frame's work and before the
// frame's own. Removed acceleration structures stay alive while a frame in flight can use them.
// BLASes of triangles that aren't dynamic are compacted frames_in_flight frames after their build,
// once their compacted size is known: they move to a smaller acceleration structure, which their
// instances then reference.
class AccelerationStructureBuilder
{
public:
	void destruct();
	struct BLASData
	{
		BufferHandle vertex_buffer_id;
		BufferHandle index_buffer_id;
		vk::DeviceSize vertex_stride;
		std::vector<uint32_t> index_offsets = {0};
		std::vector<uint32_t> index_counts = {};
		// per geometry; opaque without them
		std::vector<vk::GeometryFlagsKHR> geometry_flags = {};
		bool dynamic = false;
	};
	struct AABBBLASData
	{
		BufferHandle aabb_buffer_id;
		uint32_t aabb_offset = 0;
		uint32_t aabb_count = 1;
		bool dynamic = false;
	};
	BLASHandle add_blas(const std::string& buffer_name, const BLASData& blas_data);
	BLASHandle add_aabb_blas(const std::string& buffer_name, const AABBBLASData& blas_data);
	// rebuilds a dynamic BLAS from its buffers
	void update_blas(BLASHandle blas);
	void remove_blas(BLASHandle blas);
	// of the acceleration structure itself, without its geometry's buffers
	vk::DeviceSize get_blas_byte_size(BLASHandle blas) const;
	// those compacted since the last call, whose byte size is now the compacted one
	std::vector<BLASHandle> take_compacted_blases();
	InstanceHandle add_instance(BLASHandle blas, const vk::TransformMatrixKHR& M, uint32_t custom_index, uint8_t mask = 0xFF, vk::GeometryInstanceFlagsKHR flags = vk::GeometryInstanceFlagBitsKHR::eTriangleFacingCullDisable);
	void update_instance(InstanceHandle instance, const vk::TransformMatrixKHR& M);
	void set_instance_blas(InstanceHandle instance, BLASHandle blas);
	void remove_instance(InstanceHandle instance);
	BufferHandle get_tlas_buffer_handle() const { return tlas.buffer; }

private:
	struct BLAS {
		std::vector<uint32_t> primitive_counts;
		std::vector<vk::AccelerationStructureBuildRangeInfoKHR> asbris;
		std::vector<vk::AccelerationStructureGeometryKHR> asgs;
		vk::AccelerationStructureBuildGeometryInfoKHR asbgi;
		vk::AccelerationStructureCreateInfoKHR asci;
		vk::AccelerationStructureKHR handle;
		uint64_t device_address = 0;
		ResourceHandle buffer;
		ResourceHandle scratch_buffer;
		bool dynamic = false;
		bool is_compactable = false;
		// for the compacted one's buffer
		std::string name;
	};

	// per frame in flight: the BLASes whose compacted size the frame's build queried, in query order
	struct CompactionQueries {
		vk::QueryPool pool;
		uint32_t capacity = 0;
		std::vector<BLASHandle> blases;
	};

	struct TLAS {
		vk::AccelerationStructureGeometryKHR asg;
		vk::AccelerationStructureBuildGeometryInfoKHR asbgi;
		// the instances it has room for
		uint32_t primitive_count = 0;
		vk::AccelerationStructureCreateInfoKHR asci;
		vk::AccelerationStructureBuildRangeInfoKHR asbri;
		vk::AccelerationStructureKHR handle;
		BufferHandle buffer;
		ResourceHandle scratch_buffer;
		vk::WriteDescriptorSetAccelerationStructureKHR wdsas;
	};

	struct ScratchBuffer {
		ResourceHandle buffer;
		vk::DeviceAddress device_address;
	};

	static constexpr uint32_t INVALID_BLAS_INDEX = 0xffffffffu;

	friend class Engine;
	AccelerationStructureBuilder(const VulkanMainContext& vmc, MemoryManager& memory_manager);
	bool has_frame_work() const;
	// Records the builds into cb.
	void begin_frame(vk::CommandBuffer& cb, uint32_t frame_index);

	ScratchBuffer create_scratch_buffer(const std::string& buffer_name, vk::DeviceSize build_scratch_size);
	BLASHandle create_blas(const std::string& buffer_name, BLAS blas);
	uint32_t get_index(BLASHandle blas) const;
	bool is_current(BLASHandle blas) const;
	void compact_queried_blases(vk::CommandBuffer& cb, uint32_t frame_index);
	void query_compacted_sizes(vk::CommandBuffer& cb, uint32_t frame_index, const std::vector<BLASHandle>& blases);
	uint32_t get_index(InstanceHandle instance) const;
	void create_tlas();
	void destroy_tlas();
	void mark_instance_changed(uint32_t instance_idx);
	// records copies of the instances that changed since the last call into the instance buffer
	vk::DeviceAddress write_instances(vk::CommandBuffer& cb, uint32_t frame_index);

	const VulkanMainContext& vmc;
	MemoryManager& memory_manager;
	uint32_t scratch_offset_alignment = 0;
	std::vector<BLAS> bottom_level_as;
	std::vector<uint32_t> blas_generations;
	std::vector<uint32_t> free_blas_indices;
	std::set<uint32_t> blas_update_indices;
	std::vector<vk::AccelerationStructureInstanceKHR> instances;
	// per instance, the index of its BLAS, whose address it references; INVALID_BLAS_INDEX for removed ones
	std::vector<uint32_t> instance_blases;
	std::vector<uint32_t> instance_generations;
	std::vector<uint32_t> free_instance_indices;
	ResourceHandle instance_buffer;
	std::array<ResourceHandle, frames_in_flight> instance_staging_buffers;
	// since the instance buffer was brought up to date, unless all of it is outdated
	std::vector<uint32_t> changed_instances;
	bool is_instance_buffer_outdated = true;
	std::array<CompactionQueries, frames_in_flight> compaction_queries;
	std::vector<BLASHandle> compacted_blases;
	TLAS tlas;
	// every frame needs a TLAS, even without instances
	bool tlas_outdated = true;
};
} // namespace vkte
