#pragma once

#include <cstdint>

#include <volk.h>
#include <vk_mem_alloc.h>

namespace goop::app {

struct GpuBuffer {
	VkBuffer vk_buffer_{VK_NULL_HANDLE};
	std::uint64_t device_address_{0};
	VmaAllocation allocation_{VK_NULL_HANDLE};
};

} // namespace goop::app
