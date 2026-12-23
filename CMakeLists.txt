cmake_minimum_required(VERSION 3.19)
project(vkTurboEngine)
set(CMAKE_CXX_STANDARD 20)

find_program(CCACHE_PROGRAM ccache)
if (CCACHE_PROGRAM)
	set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
endif()

if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	find_program(MOLD_PROGRAM mold)
	find_program(LLD_PROGRAM ld.lld)
	if (MOLD_PROGRAM)
		add_link_options(-fuse-ld=mold)
	elseif (LLD_PROGRAM)
		add_link_options(-fuse-ld=lld)
	endif()
endif()

option(ENABLE_VKTE_LOGGING "Enable vkte logging" OFF)
# without it, <shader_root_dir>/<shader name>.spv has to exist for every shader, such as "model.vert.slang.spv"
option(VKTE_SLANG "Compile shaders with Slang at runtime instead of loading their SPIR-V" ON)

set(SDL3_DIR "${PROJECT_SOURCE_DIR}/dependencies/SDL3")
set(SPDLOG_DIR "${PROJECT_SOURCE_DIR}/dependencies/spdlog")
set(SLANG_DIR "${PROJECT_SOURCE_DIR}/dependencies/slang")

set(SOURCE_FILES
	src/vkte/buffer.cpp
	src/vkte/command_pool.cpp
	src/vkte/device_feature_chain.cpp
	src/vkte/device_timer.cpp
	src/vkte/engine.cpp
	src/vkte/resource_declarations.cpp
	src/vkte/name_list.cpp
	src/vkte/image.cpp
	src/vkte/instance.cpp
	src/vkte/logical_device.cpp
	src/vkte/memory_manager.cpp
	src/vkte/physical_device.cpp
	src/vkte/acceleration_structure_builder.cpp
	src/vkte/pipeline.cpp
	src/vkte/queue_families.cpp
	src/vkte/shader.cpp
	src/vkte/shader_repository.cpp
	src/vkte/storage.cpp
	src/vkte/thread_manager.cpp
	src/vkte/command.cpp
	src/vkte/vulkan_main_context.cpp
	src/vkte/swapchain.cpp
	src/vkte_window/event_handler.cpp
	src/vkte_window/ui.cpp
	src/vkte_window/window.cpp
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/imgui.cpp"
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/backends/imgui_impl_sdl3.cpp"
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/backends/imgui_impl_vulkan.cpp"
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/imgui_draw.cpp"
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/imgui_widgets.cpp"
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/imgui_tables.cpp"
)

add_subdirectory("${SDL3_DIR}")
add_subdirectory("${SPDLOG_DIR}")

if (VKTE_SLANG)
	set(SLANG_ENABLE_SLANGD OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_SLANGI OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_SLANGC OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_SLANGRT OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_REPLAYER OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_GFX OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_SLANG_RHI OFF CACHE BOOL "" FORCE)
	set(SLANG_ENABLE_DXIL OFF CACHE BOOL "" FORCE)
	set(SLANG_SLANG_LLVM_FLAVOR "DISABLE" CACHE STRING "" FORCE)
	add_subdirectory("${SLANG_DIR}")
endif()

# only for vkte: debug builds of Slang have more symbols than a DLL can export
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
add_library(vkte ${SOURCE_FILES})
target_include_directories(vkte PUBLIC
	"${PROJECT_SOURCE_DIR}/include/"
	"${PROJECT_SOURCE_DIR}/private/"
	"${SDL3_DIR}/include/"
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/"
	"${PROJECT_SOURCE_DIR}/dependencies/VulkanMemoryAllocator/include/"
	"${PROJECT_SOURCE_DIR}/dependencies/Vulkan_Headers/include/"
)
target_link_libraries(vkte PUBLIC
	SDL3::SDL3
	spdlog::spdlog
)
if (VKTE_SLANG)
	target_link_libraries(vkte PUBLIC slang) # its headers are part of the public ones
	target_compile_definitions(vkte PUBLIC VKTE_SLANG=1)
endif()
target_compile_definitions(vkte PUBLIC VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1 VULKAN_HPP_STORAGE_SHARED=1 IMGUI_IMPL_VULKAN_NO_PROTOTYPES=1)
target_compile_definitions(vkte PRIVATE VKTE_BUNDLED_SHADER_DIR="${PROJECT_SOURCE_DIR}/shaders/vkte")
if (ENABLE_VKTE_LOGGING)
	target_compile_definitions(vkte PUBLIC VKTE_LOGGING=1)
endif()
target_compile_definitions(vkte PRIVATE VULKAN_HPP_STORAGE_SHARED_EXPORT=1)
target_precompile_headers(vkte PRIVATE
	<vulkan/vulkan.hpp>
	<vk_mem_alloc.h>
	<spdlog/spdlog.h>
)
# imgui_impl_vulkan.cpp needs VK_NO_PROTOTYPES defined
set_source_files_properties(
	"${PROJECT_SOURCE_DIR}/dependencies/imgui/backends/imgui_impl_vulkan.cpp"
	PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)
