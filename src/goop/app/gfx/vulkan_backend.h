#pragma once
#include <foundation/prelude.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <inplace_vector>
#include <memory>
#include <new>
#include <span>
#include <stop_token>
#include <thread>
#include <utility>

#include <SDL3/SDL.h>
#include <shaderc/env.h>
#include <shaderc/shaderc.h>
#include <volk.h>
#include <vk_mem_alloc.h>

#include <foundation/memory.h>

#include <goop/app/gfx/gfx_image.h>
#include <goop/app/gfx/gfx_texture.h>
#include <goop/app/gfx/gfx_vertex.h>
#include <goop/app/gfx/gpu_buffer.h>
#include <goop/app/gfx/gpu_image.h>
#include <goop/app/gfx/vulkan_frame_resources.h>

#include <goop/config.h>

namespace goop::app {

class VulkanBackend {
    using BulkArena = foundation::Arena<foundation::BulkKind>;

public:
    VulkanBackend(
        std::function<void(std::uint32_t&, std::uint32_t&)>&& get_window_width_height
    );
    ~VulkanBackend();

    [[nodiscard]] bool initialize(
        SDL_Window& sdl_window,
        std::inplace_vector<
            const char*,
            CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_INSTANCE_EXTENSIONS
        > instance_extensions
    );
    void teardown();

    [[nodiscard]] bool load_data();

    void set_swapchain_needs_recreation();

private:
    [[nodiscard]] bool create_swapchain(std::uint32_t width, std::uint32_t height);
    void teardown_swapchain();

    [[nodiscard]] bool create_all_shaders();
    [[nodiscard]] VkShaderModule create_shader(const char* filepath, shaderc_shader_kind kind) const;
    [[nodiscard]] VkPipeline create_pipeline() const;

    [[nodiscard]] std::pair<std::size_t, GpuBuffer> create_image(
        VkCommandBuffer command_buffer,
        const GfxImage& image
    );
    [[nodiscard]] GpuBuffer create_buffer(
        VkBufferUsageFlags buffer_usage,
        std::size_t total_bytes,
        bool mappable,
        VmaMemoryUsage vma_memory_usage
    );
    void map_buffer_and_memcopy_data(
        const GpuBuffer& gpu_buffer,
        std::size_t offset,
        std::byte* data,
        std::size_t total_bytes
    );

    [[nodiscard]] VkCommandBuffer start_transient_command_buffer();
    void submit_transient_command_buffer(VkCommandBuffer transient_command_buffer);

    void render(std::stop_token stop_token);

    static VKAPI_ATTR VkBool32 VKAPI_CALL vulkan_debug_callback(
        VkDebugUtilsMessageSeverityFlagBitsEXT message_severity,
        VkDebugUtilsMessageTypeFlagsEXT,
        const VkDebugUtilsMessengerCallbackDataEXT* p_callback_data,
        void*
    );

    static constexpr std::uint32_t VULKAN_VERSION{VK_API_VERSION_1_4};
    static constexpr shaderc_env_version SHADERC_VULKAN_VERSION{shaderc_env_version_vulkan_1_4};
	static constexpr VkFormat DEPTH_BUFFER_FORMAT{VK_FORMAT_D32_SFLOAT};
    static constexpr std::size_t MAX_FRAMES_IN_FLIGHT{2};

    const std::function<void(std::uint32_t&, std::uint32_t&)> get_window_width_height_; // NOLINT(readability-identifier-naming)

    VmaAllocator_T* vma_{VK_NULL_HANDLE};

    VkInstance vk_instance_{VK_NULL_HANDLE};
    VkSurfaceKHR vk_surface_{VK_NULL_HANDLE};
	VkPhysicalDevice vk_physical_device_{VK_NULL_HANDLE};
	VkDevice vk_device_{VK_NULL_HANDLE};
	VkQueue vk_graphics_queue_{VK_NULL_HANDLE};

    bool vk_physical_device_is_discrete_{false};
    VkFormat vk_swapchain_color_format_{VK_FORMAT_B8G8R8A8_SRGB}; // or VK_FORMAT_R16G16B16A16_SFLOAT
    VkColorSpaceKHR vk_swapchain_color_space_{VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}; // or VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT

    VkSwapchainKHR vk_swapchain_{VK_NULL_HANDLE};
    std::uint32_t vk_swapchain_width_{CONFIG_EMBEDDED.WINDOW.WIDTH};
    std::uint32_t vk_swapchain_height_{CONFIG_EMBEDDED.WINDOW.HEIGHT};
    std::inplace_vector<
        VkImage,
        CONFIG_EMBEDDED.MEMORY_BUDGET.SWAPCHAIN_RESOURCES_CAPACITY
    > vk_swapchain_images_;
    std::inplace_vector<
        VkImageView,
        CONFIG_EMBEDDED.MEMORY_BUDGET.SWAPCHAIN_RESOURCES_CAPACITY
    > vk_swapchain_image_views_;
    std::inplace_vector<
        VkSemaphore,
        CONFIG_EMBEDDED.MEMORY_BUDGET.SWAPCHAIN_RESOURCES_CAPACITY
    > vk_render_complete_semaphores_;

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

    VkCommandPool vk_transient_command_pool_;

    alignas(std::hardware_destructive_interference_size)
    std::atomic<bool> vk_swapchain_needs_recreation_{false};

    // cpu resources
    std::unique_ptr<BulkArena> gfx_vertex_arena_{nullptr};
    std::unique_ptr<BulkArena> gfx_index_arena_{nullptr};
    std::span<GfxVertex> gfx_vertices_;
    std::span<std::uint32_t> gfx_indices_;

    // gpu resources
    std::size_t white_image_pixel_id_;
    std::inplace_vector<GpuImage, 16> gpu_images_; // TODO: these budgets needs to be managed better
    std::inplace_vector<VkSampler, 16> vk_samplers_;
    std::inplace_vector<GfxTexture, 16> gfx_textures_;

    // other
    std::unique_ptr<BulkArena> scratch_arena_;

    // renderer
    std::jthread renderer_;
};

} // namespace goop::app
