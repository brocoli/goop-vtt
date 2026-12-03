#pragma once

#include <volk.h>
#include <vk_mem_alloc.h>

namespace goop::app {

struct GpuImage {
	VkImage image_{VK_NULL_HANDLE};
	VkImageView image_view_{VK_NULL_HANDLE};
	VmaAllocation allocation_{VK_NULL_HANDLE};
};

} // namespace goop::app
