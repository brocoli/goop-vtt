#pragma once
#include <foundation/prelude.h>

#include <goop/app/gfx/vulkan_frame_resources.h>

#include <foundation/memory.h>

#include <SDL3/SDL.h>
#include <shaderc/env.h>
#include <shaderc/shaderc.h>
#include <volk.h>
#include <vk_mem_alloc.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <inplace_vector>
#include <new>
#include <thread>

namespace goop::app {

class VulkanBackend {
    using BulkArena = foundation::Arena<foundation::BulkKind>;

public:
    VulkanBackend(
        std::function<void(std::uint32_t&, std::uint32_t&)>&& get_window_width_height
    );
    ~VulkanBackend();

    bool initialize(
        SDL_Window& sdl_window,
        std::inplace_vector<const char*, 8>&& instance_extensions
    );
    void teardown();

    void set_swapchain_needs_recreation();

private:
    bool create_swapchain(std::uint32_t width, std::uint32_t height);
    bool create_all_shaders();
    VkShaderModule create_shader(const char* filepath, shaderc_shader_kind kind) const;
    VkPipeline create_pipeline() const;

    void render(std::stop_token stop_token);

    void teardown_swapchain();

    static VKAPI_ATTR VkBool32 VKAPI_CALL vulkan_debug_callback(
        VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
        VkDebugUtilsMessageTypeFlagsEXT,
        const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
        void*
    );

    static inline constexpr std::uint32_t VULKAN_VERSION{VK_API_VERSION_1_4};
    static inline constexpr shaderc_env_version SHADERC_VULKAN_VERSION{shaderc_env_version_vulkan_1_4};
	static inline constexpr VkFormat DEPTH_BUFFER_FORMAT{VK_FORMAT_D32_SFLOAT};
    static inline constexpr std::size_t MAX_FRAMES_IN_FLIGHT{2};

    const std::function<void(std::uint32_t&, std::uint32_t&)> get_window_width_height_;

    VmaAllocator_T* vma_{VK_NULL_HANDLE};

    VkInstance vk_instance_{VK_NULL_HANDLE};
    VkSurfaceKHR vk_surface_{VK_NULL_HANDLE};
	VkPhysicalDevice vk_physical_device_{VK_NULL_HANDLE};
	VkDevice vk_device_{VK_NULL_HANDLE};
	VkQueue vk_graphics_queue_{VK_NULL_HANDLE};

    bool vk_physical_device_is_discrete_{false};
    VkFormat vk_swapchain_color_format_{VK_FORMAT_B8G8R8A8_SRGB};
    VkColorSpaceKHR vk_swapchain_color_space_{VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};

    VkSwapchainKHR vk_swapchain_{VK_NULL_HANDLE};
    std::uint32_t vk_swapchain_width_{0};
    std::uint32_t vk_swapchain_height_{0};
    std::inplace_vector<VkImage, 8> vk_swapchain_images_;
    std::inplace_vector<VkImageView, 8> vk_swapchain_image_views_;
    std::inplace_vector<VkSemaphore, 8> vk_render_complete_semaphores_;

    VkImage vk_depth_image_{VK_NULL_HANDLE};
    VkImageView vk_depth_image_view_{VK_NULL_HANDLE};
    VmaAllocation vma_depth_image_alloc_{VK_NULL_HANDLE};

	VkShaderModule vk_vertex_shader_{VK_NULL_HANDLE};
	VkShaderModule vk_fragment_shader_{VK_NULL_HANDLE};

	VkPipelineLayout vk_pipeline_layout_{VK_NULL_HANDLE};
    VkPipeline vk_pipeline_{VK_NULL_HANDLE};

    VkSemaphore vk_timeline_semaphore_{VK_NULL_HANDLE};
    std::inplace_vector<VulkanFrameResources, MAX_FRAMES_IN_FLIGHT> frame_resources_;

    std::size_t current_frame_index_{0};
    std::size_t next_signal_value_{MAX_FRAMES_IN_FLIGHT + 1}; // don't block the first frames

    alignas(std::hardware_destructive_interference_size)
    std::atomic<bool> vk_swapchain_needs_recreation_{false};

    std::unique_ptr<BulkArena> scratch_arena_;

    std::jthread renderer_;
};

} // namespace goop::app
