#pragma once

#include <volk.h>

namespace goop::app {

struct FrameResources {
    VkCommandPool command_pool_{VK_NULL_HANDLE};
    VkCommandBuffer command_buffer_{VK_NULL_HANDLE};
    VkSemaphore image_acquired_semaphore_{VK_NULL_HANDLE};
};

} // namespace goop::app
