#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include "vulkan/vulkan.hpp"
#include "vkte/shader.hpp"
#ifdef VKTE_SLANG
#include "slang-com-ptr.h"

struct ISlangBlob;

namespace slang
{
struct IGlobalSession;
struct ISession;
typedef ISlangBlob IBlob;
} // namespace slang
#endif

namespace vkte
{
class ThreadManager;

// The SPIR-V of all shaders. Without VKTE_SLANG, it is loaded from <shader_root_dir>/<shader name>.spv instead of compiled, so
// a file has only one entry point and its own name in the SPIR-V.
class ShaderRepository
{
public:
	explicit ShaderRepository(ThreadManager& thread_manager);
	~ShaderRepository();

	void construct(const vk::Device& device, const std::string& shader_root_dir, const std::string& bundled_shader_dir, bool shader_debug_info);
	void destruct();
	bool compile_all(const std::vector<const Shader*>& shaders);
	bool recompile_all();

	struct CompiledShader
	{
		const std::vector<uint32_t>& spirv;
		const vk::SpecializationInfo& specialization_info;
	};
	CompiledShader get_compiled_shader(const Shader& shader) const;

private:
	vk::Device device;
	std::string shader_root_dir;
	std::string bundled_shader_dir;
	bool shader_debug_info = false;
#ifdef VKTE_SLANG
	// one Slang global session per ThreadManager worker, created lazily by whichever worker first needs it
	std::vector<Slang::ComPtr<slang::IGlobalSession>> global_sessions;
#endif
	std::unordered_map<std::string, std::vector<uint32_t>> spirv_code;
	std::unordered_map<const Shader*, vk::SpecializationInfo> shaders;
	ThreadManager& thread_manager;

	// empty if it fails
	std::vector<uint32_t> make_spirv(const Shader& shader, size_t worker_index);
};
} // namespace vkte
