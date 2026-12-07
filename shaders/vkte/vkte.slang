module vkte;

namespace vkte
{
	[[vk::binding(0, 0)]] StructuredBuffer<uint32_t> gStorageBufferGeneration;
	[[vk::binding(1, 0)]] StructuredBuffer<uint64_t> gStorageAddressTable;
	[[vk::binding(2, 0)]] StructuredBuffer<uint32_t> gStorageImageGeneration;
	[[vk::binding(3, 0)]] Sampler2D gStorageTextures[];

	static const uint kInvalidHandleId = 0xFFFFFFFFu;

	public struct BufferHandle
	{
		uint id = kInvalidHandleId;
		uint generation = kInvalidHandleId;
		// ids beyond the table have no entry yet, such as one added after the frame's entries were written
		public bool valid() { uint count, stride; gStorageBufferGeneration.GetDimensions(count, stride); return id < count && gStorageBufferGeneration[id] == generation; }
	}
	public struct ImageHandle
	{
		uint id = kInvalidHandleId;
		uint generation = kInvalidHandleId;
		public bool valid() { uint count, stride; gStorageImageGeneration.GetDimensions(count, stride); return id < count && gStorageImageGeneration[id] == generation; }
	}

	public struct RWBuffer<T>
	{
		__init(vk::BufferPointer<T> pointer) { buffer_pointer = pointer; }
		vk::BufferPointer<T> buffer_pointer;
		public __subscript(uint index) -> T
		{
			get { return buffer_pointer.getPtr()[index]; }
			set { buffer_pointer.getPtr()[index] = newValue; }
		}
		// for what the subscript's copies can't do, such as atomics on Atomic<T> elements
		public T* get_pointer() { return buffer_pointer.getPtr(); }
		public ROBuffer<T> as_ro() { return ROBuffer<T>(buffer_pointer); }
	}

	public struct ROBuffer<T>
	{
		__init(vk::BufferPointer<T> pointer) { buffer_pointer = pointer; }
		vk::BufferPointer<T> buffer_pointer;
		public __subscript(uint index) -> T
		{
			get { return buffer_pointer.getPtr()[index]; }
		}
	}

	public Sampler2D get_texture(ImageHandle handle)
	{
		return gStorageTextures[NonUniformResourceIndex(handle.id)];
	}

	public RWBuffer<T> get_buffer<T>(BufferHandle handle)
	{
		if (!handle.valid()) return RWBuffer<T>(vk::BufferPointer<T>(0UL));
		return RWBuffer<T>(vk::BufferPointer<T>(gStorageAddressTable[handle.id]));
	}

	public RWBuffer<T> get_buffer<T>(BufferHandle handle, uint64_t byte_offset)
	{
		if (!handle.valid()) return RWBuffer<T>(vk::BufferPointer<T>(0UL));
		return RWBuffer<T>(vk::BufferPointer<T>(gStorageAddressTable[handle.id] + byte_offset));
	}

	public ROBuffer<T> get_ro_buffer<T>(BufferHandle handle)
	{
		return get_buffer<T>(handle).as_ro();
	}

	public ROBuffer<T> get_ro_buffer<T>(BufferHandle handle, uint64_t byte_offset)
	{
		return get_buffer<T>(handle, byte_offset).as_ro();
	}

	public Ref<T> get_single_element_buffer<T>(BufferHandle handle)
	{
		return vk::BufferPointer<T>(gStorageAddressTable[handle.id]).Get();
	}

	public RaytracingAccelerationStructure get_acceleration_structure(BufferHandle handle)
	{
		return RaytracingAccelerationStructure(gStorageAddressTable[handle.id]);
	}
}
