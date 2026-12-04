#include <goop/app/gfx/vulkan_backend.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <expected>
#include <functional>
#include <inplace_vector>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#include <cwalk.h>
#include <fmt/format.h>
#include <SDL3/SDL_vulkan.h>
#include <shaderc/env.h>
#include <shaderc/shaderc.h>
#include <shaderc/shaderc.hpp>
#include <shaderc/status.h>
#include <volk.h>
#include <vk_mem_alloc.h>

#include <foundation/memory.h>
#include <foundation/serialization.h>
#include <foundation/thread.h>
#include <foundation/xxh3.h>

#include <goop/app/gfx/gfx_image.h>
#include <goop/app/gfx/gfx_vertex.h>
#include <goop/app/gfx/gpu_buffer.h>
#include <goop/app/gfx/gpu_image.h>
#include <goop/app/gfx/vulkan_frame_resources.h>

#include <goop/config.h>

#ifdef __clang__
#pragma clang diagnostic ignored "-Wmissing-designated-field-initializers"
#endif

namespace goop::app {

extern foundation::MemCentral* g_MemCentral;

VulkanBackend::VulkanBackend(
    std::function<void(std::uint32_t&, std::uint32_t&)>&& get_window_width_height
) :
    get_window_width_height_(std::move(get_window_width_height)),
    vk_swapchain_images_(8),
    vk_swapchain_image_views_(8),
    vk_render_complete_semaphores_(8),
    frame_resources_(MAX_FRAMES_IN_FLIGHT)
{
    std::expected<std::unique_ptr<BulkArena>, std::error_code> arena_result{
        g_MemCentral->new_bulk_arena(
            CONFIG_EMBEDDED.MEMORY_BUDGET.VULKAN_SCRATCH_BULK_RESERVED,
            CONFIG_EMBEDDED.MEMORY_BUDGET.VULKAN_SCRATCH_BULK_HEADROOM
        )
    };
    if (!arena_result.has_value()) {
        die("Failed to create scratch arena for VulkanBackend");
    }
    scratch_arena_ = std::move(arena_result.value());
}


VulkanBackend::~VulkanBackend() {
    teardown();
}

bool VulkanBackend::initialize(
    SDL_Window& sdl_window,
    std::inplace_vector<
        const char*,
        CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_INSTANCE_EXTENSIONS
    > instance_extensions
) {
    fmt::print("goop: Initializing volk\n");

    if (volkInitialize() != VK_SUCCESS) {
        fmt::print(stderr, "Volk initialization failed\n");
        teardown();
        return false;
    }

    {
        std::uint32_t vulkan_instance_version{volkGetInstanceVersion()};
        std::uint32_t major{VK_API_VERSION_MAJOR(vulkan_instance_version)};
        std::uint32_t minor{VK_API_VERSION_MINOR(vulkan_instance_version)};

        if (major >= 1 && minor >= 4) {
            fmt::print(
                "goop: detected supported instance Vulkan version: {}.{}.{}\n",
                major,
                minor,
                VK_API_VERSION_PATCH(vulkan_instance_version)
            );
        } else {
            fmt::print(
                stderr,
                "goop requires Vulkan 1.4+, please update your graphics drivers\n"
            );
            teardown();
            return false;
        }
    }

    // Vulkan Layers

    std::inplace_vector<const char*, 1> vk_layers;
    vk_layers.push_back("VK_LAYER_KHRONOS_validation");

    for (std::size_t i{0}; i < vk_layers.size(); ++i) {
        fmt::print("goop: Enabling Vulkan layer: {}\n", vk_layers[i]);
    }

    // Vulkan Instance Extensions

    instance_extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    instance_extensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);

    for (std::size_t i{0}; i < instance_extensions.size(); ++i) {
        fmt::print("goop: Enabling Vulkan Instance extension: {}\n", instance_extensions[i]);
    }

    // Vulkan Instance

    VkApplicationInfo vk_app_info{
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "goop",
        .apiVersion = VULKAN_VERSION,
    };

    VkDebugUtilsMessengerCreateInfoEXT vk_debug_info{
        .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        .messageType =
            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT,
        .pfnUserCallback = vulkan_debug_callback,
    };

    VkInstanceCreateInfo vk_instance_create_info{
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pNext = &vk_debug_info,
        .pApplicationInfo = &vk_app_info,
        .enabledLayerCount = static_cast<std::uint32_t>(vk_layers.size()),
        .ppEnabledLayerNames = vk_layers.data(),
        .enabledExtensionCount = static_cast<std::uint32_t>(instance_extensions.size()),
        .ppEnabledExtensionNames = instance_extensions.data(),
    };

    fmt::print("goop: Creating Vulkan Instance\n");

    const VkResult vk_create_instance_result{vkCreateInstance(
        &vk_instance_create_info,
        VK_NULL_HANDLE,
        &vk_instance_
    )};
    if (vk_create_instance_result != VK_SUCCESS) {
        fmt::print(
            stderr, 
            "vkCreateInstance failed (VkResult {})\n",
            fmt::underlying(vk_create_instance_result)
        );
        vk_instance_ = VK_NULL_HANDLE;
        teardown();
        return false;
    }

    fmt::print("goop: Loading Vulkan Instance Functions with volk\n");

    volkLoadInstance(vk_instance_);

    // Vulkan Surface

    fmt::print("goop: Creating SDL & Vulkan Surface\n");

    if (!SDL_Vulkan_CreateSurface(
        &sdl_window,
        vk_instance_,
        VK_NULL_HANDLE,
        &vk_surface_
    )) {
        vk_surface_ = VK_NULL_HANDLE;
        fmt::print(stderr, "SDL_Vulkan_CreateSurface failed: {}\n", SDL_GetError());
        teardown();
        return false;
    }

    // Vulkan Physical Device

    // TODO: today the rule is:
    //       1) get the first physical device if no discrete is found
    //       2) if a discrete is found, search for discrete devices supporting wide gamut
    //       3) if no wide gamut devices, choose the first discrete found
    //       this discards wide-gamut integrated cards,
    //       we need to improve device and color format/space choice

    std::inplace_vector<
        VkPhysicalDevice,
        CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_PHYSICAL_DEVICES
    > physical_devices(CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_PHYSICAL_DEVICES);
    std::uint32_t physical_devices_count{static_cast<std::uint32_t>(physical_devices.size())};
    VkResult enumerate_physical_devices_result{vkEnumeratePhysicalDevices(
        vk_instance_,
        &physical_devices_count,
        physical_devices.data()
    )};
    if (
        enumerate_physical_devices_result != VK_SUCCESS &&
        enumerate_physical_devices_result != VK_INCOMPLETE
    ) {
        fmt::print(
            stderr, 
            "vkEnumeratePhysicalDevices failed: {}\n",
            fmt::underlying(enumerate_physical_devices_result)
        );
        teardown();
        return false;
    }
    physical_devices.resize(static_cast<std::size_t>(physical_devices_count));

    if (physical_devices_count == std::uint32_t{0}) {
        fmt::print(stderr, "No physical device (GPU) found\n");
        teardown();
        return false;
    }

    char chosen_name[CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_PHYSICAL_DEVICE_NAME];
    std::size_t chosen_index{0};
    [this, &physical_devices_count, &physical_devices, &chosen_name, &chosen_index]() -> void {
        for (std::size_t i{0}; i < physical_devices_count; ++i) {
            VkPhysicalDevice_T* physical_device{physical_devices[i]};

            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(physical_device, &properties);

            if (i == 0) {
                std::snprintf(
                    chosen_name,
                    CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_PHYSICAL_DEVICE_NAME,
                    "%s",
                    properties.deviceName
                );
            }

            if (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
                continue;

            if (!vk_physical_device_is_discrete_) {
                chosen_index = i;
                std::snprintf(
                    chosen_name,
                    CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_PHYSICAL_DEVICE_NAME,
                    "%s",
                    properties.deviceName
                );
                vk_physical_device_is_discrete_ = true;
            }

            std::inplace_vector<
                VkSurfaceFormatKHR,
                CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_SURFACE_FORMATS
            > surface_formats(CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_SURFACE_FORMATS);
            std::uint32_t surface_formats_count{static_cast<std::uint32_t>(surface_formats.size())};
            VkResult get_surface_formats_result{vkGetPhysicalDeviceSurfaceFormatsKHR(
                physical_device,
                vk_surface_,
                &surface_formats_count,
                surface_formats.data()
            )};
            if (
                get_surface_formats_result != VK_SUCCESS &&
                get_surface_formats_result != VK_INCOMPLETE
            ) {
                fmt::print(
                    stderr, 
                    "vkGetPhysicalDeviceSurfaceFormatsKHR failed: {}\n",
                    fmt::underlying(get_surface_formats_result)
                );
                continue;
            }
            surface_formats.resize(static_cast<std::size_t>(surface_formats_count));

            for (const VkSurfaceFormatKHR& surface_format : surface_formats) {
                if (
                    surface_format.format == VK_FORMAT_R16G16B16A16_SFLOAT &&
                    surface_format.colorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT
                ) {
                    chosen_index = i;
                    std::snprintf(
                        chosen_name,
                        CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_PHYSICAL_DEVICE_NAME,
                        "%s",
                        properties.deviceName
                    );
                    vk_swapchain_color_format_ = VK_FORMAT_R16G16B16A16_SFLOAT;
                    vk_swapchain_color_space_ = VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT;
                    return;
                }
            }
        }
    }();

    vk_physical_device_ = physical_devices[chosen_index];
    fmt::print(
        "goop: Chose physical device: {}\n"
        "      with features: discrete:{}, wide_gamut:{}\n",
        chosen_name,
        vk_physical_device_is_discrete_,
        vk_swapchain_color_format_ == VK_FORMAT_R16G16B16A16_SFLOAT
    );

    // Vulkan Graphics Queue

    std::inplace_vector<
        VkQueueFamilyProperties2,
        CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_QUEUE_FAMILY_PROPERTIES
    > queue_family_properties(
        CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_QUEUE_FAMILY_PROPERTIES,
        { .sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2 }
    );
    std::uint32_t queue_family_count{static_cast<std::uint32_t>(queue_family_properties.size())};
    vkGetPhysicalDeviceQueueFamilyProperties2(
        vk_physical_device_,
        &queue_family_count,
        queue_family_properties.data()
    );
    queue_family_properties.resize(static_cast<std::size_t>(queue_family_count));

    std::size_t graphics_queue_family_index{std::numeric_limits<std::size_t>::max()};

    for (std::size_t i{0}; i < queue_family_count; ++i) {
        const VkQueueFamilyProperties2& properties = queue_family_properties[i];

        if ((properties.queueFamilyProperties.queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0u)
            continue;

        VkBool32 has_presentation{VK_FALSE};
        vkGetPhysicalDeviceSurfaceSupportKHR(
            vk_physical_device_,
            i,
            vk_surface_,
            &has_presentation
        );

        if (has_presentation != 0u) {
            graphics_queue_family_index = i;
            fmt::print("goop: Found appropriate graphics queue family at index: {}\n", i);
            break;
        }
    }

    if (graphics_queue_family_index == std::numeric_limits<std::size_t>::max()) {
        fmt::print(
            stderr,
            "No graphics queue family with presentation support found\n"
        );
        teardown();
        return false;
    }

    std::inplace_vector<std::float_t, 1> queue_priorities{1.0f};
    VkDeviceQueueCreateInfo graphics_queue_info{
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = static_cast<std::uint32_t>(graphics_queue_family_index),
        .queueCount = 1,
        .pQueuePriorities = queue_priorities.data(),
    };

    // Vulkan Device Features

    VkPhysicalDeviceVulkan14Features supported_features_1_4{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES,
        .pNext = VK_NULL_HANDLE,
    };
    VkPhysicalDeviceVulkan13Features supported_features_1_3{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .pNext = &supported_features_1_4,
    };
    VkPhysicalDeviceVulkan12Features supported_features_1_2{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .pNext = &supported_features_1_3,
    };
    VkPhysicalDeviceFeatures2 supported_features{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &supported_features_1_2,
    };
    vkGetPhysicalDeviceFeatures2(
        vk_physical_device_,
        &supported_features
    );

    if (supported_features_1_3.synchronization2 == 0u) {
        fmt::print(stderr, "Missing required physical device feature: synchronization2\n");
        teardown();
        return false;
    } else if (supported_features_1_3.dynamicRendering == 0u) {\
        fmt::print(stderr, "Missing required physical device feature: dynamicRendering\n");
        teardown();
        return false;
    } else if (supported_features_1_2.timelineSemaphore == 0u) {\
        fmt::print(stderr, "Missing required physical device feature: timelineSemaphore\n");
        teardown();
        return false;
    }

    VkPhysicalDeviceVulkan14Features features_1_4{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES,
        .pNext = VK_NULL_HANDLE,
    };
    VkPhysicalDeviceVulkan13Features features_1_3{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .pNext = &features_1_4,
        .synchronization2 = VK_TRUE,
        .dynamicRendering = VK_TRUE,
    };
    VkPhysicalDeviceVulkan12Features features_1_2{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .pNext = &features_1_3,
        .timelineSemaphore = VK_TRUE,
    };
    VkPhysicalDeviceFeatures2 features{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &features_1_2,
    };
    vkGetPhysicalDeviceFeatures2(
        vk_physical_device_,
        &features
    );

    fmt::print("goop: Enabling Vulkan Physical Device features: ");
    fmt::print("synchronization2, dynamicRendering, timelineSemaphore\n");

    // Vulkan Device Extensions

    const std::inplace_vector<const char*, 1> device_extensions{
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
    };

    for (std::size_t i{0}; i < device_extensions.size(); ++i) {
        fmt::print("goop: Enabling Device Extension: {}\n", device_extensions[i]);
    }

    // Vulkan Device!

    fmt::print("goop: Creating Device\n");

    VkDeviceCreateInfo device_create_info{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &features,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &graphics_queue_info,
        .enabledExtensionCount = static_cast<std::uint32_t>(device_extensions.size()),
        .ppEnabledExtensionNames = device_extensions.data(),
        .pEnabledFeatures = VK_NULL_HANDLE, // they're set in pNext instead
    };
    VkResult create_device_result{vkCreateDevice(
        vk_physical_device_,
        &device_create_info,
        VK_NULL_HANDLE,
        &vk_device_
    )};
    if (create_device_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vkCreateDevice failed: {}\n",
            fmt::underlying(create_device_result)
        );
        teardown();
        return false;
    }

    // Vulkan get the Graphics Queue from newly created Device

    vkGetDeviceQueue(
        vk_device_,
        graphics_queue_family_index,
        0,
        &vk_graphics_queue_
    );
    if (vk_graphics_queue_ == VK_NULL_HANDLE) {
        fmt::print(stderr, "Could not get the graphics device queue from the VkDevice\n");
        teardown();
        return false;
    }

    fmt::print(
        "goop: Fetched Graphics Queue from family {} from Device\n",
        graphics_queue_family_index
    );

    // Vulkan Memory Allocator

    VmaVulkanFunctions vma_functions_info{};
    VmaAllocatorCreateInfo vma_allocator_create_info{
        .flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT,
        .physicalDevice = vk_physical_device_,
        .device = vk_device_,
        .pVulkanFunctions = &vma_functions_info,
        .instance = vk_instance_,
        .vulkanApiVersion = VULKAN_VERSION,
    };

    vmaImportVulkanFunctionsFromVolk(
        &vma_allocator_create_info,
        &vma_functions_info
    );

    fmt::print("goop: Creating VMA Allocator\n");

    VkResult vma_create_allocator_result{vmaCreateAllocator(
        &vma_allocator_create_info,
        &vma_
    )};
    if (vma_create_allocator_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vmaCreateAllocator failed: {}\n",
            fmt::underlying(vma_create_allocator_result)
        );
        teardown();
        return false;
    }

    // Vulkan Initial Swapchain

    get_window_width_height_(vk_swapchain_width_, vk_swapchain_height_);
    if (!create_swapchain(vk_swapchain_width_, vk_swapchain_height_)) {
        fmt::print(stderr, "Failed to create the initial swapchain\n");
        teardown();
        return false;
    }

    // Vulkan Initial Shaders

    if (!create_all_shaders()) {
        fmt::print(stderr, "Failed to create one or more initial shaders\n");
        teardown();
        return false;
    }

    // Vulkan Graphics Pipeline Layout

    fmt::print("goop: Creating Graphics Pipeline Layout\n");

    VkPipelineLayoutCreateInfo pipeline_layout_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 0,
        .pushConstantRangeCount = 0,
    };
    VkResult create_pipeline_layout_result{vkCreatePipelineLayout(
        vk_device_,
        &pipeline_layout_info,
        VK_NULL_HANDLE,
        &vk_pipeline_layout_
    )};
    if (create_pipeline_layout_result != VK_SUCCESS) {
        fmt::print(stderr, 
            "vkCreatePipelineLayout failed: {}\n",
            fmt::underlying(create_pipeline_layout_result)
        );
        teardown();
        return false;
    }

    // Vulkan Graphics Pipeline

    vk_pipeline_ = create_pipeline();

    if (vk_pipeline_ == VK_NULL_HANDLE) {
        fmt::print(stderr, "Failed to create the graphics pipeline\n");
        teardown();
        return false;
    }

    // Vulkan Synchronization

    fmt::print("goop: Creating Vulkan Syncrhonization Resources\n");

    VkSemaphoreTypeCreateInfo timeline_semaphore_type_info{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
        .initialValue = static_cast<std::uint64_t>(MAX_FRAMES_IN_FLIGHT), // start signaled
    };
    VkSemaphoreCreateInfo timeline_semaphore_info{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        .pNext = &timeline_semaphore_type_info,
    };
    VkResult create_timeline_semaphore_result{vkCreateSemaphore(
        vk_device_,
        &timeline_semaphore_info,
        VK_NULL_HANDLE,
        &vk_timeline_semaphore_
    )};
    if (create_timeline_semaphore_result != VK_SUCCESS) {
        fmt::print(stderr, 
            "vkCreateSemaphore failed for the timeline semaphore: {}\n",
            fmt::underlying(create_timeline_semaphore_result)
        );
        teardown();
        return false;
    }

    for (VulkanFrameResources& resources : frame_resources_) {
        VkSemaphoreCreateInfo semaphore_info{
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        };
        VkResult create_semaphore_result{vkCreateSemaphore(
            vk_device_,
            &semaphore_info,
            VK_NULL_HANDLE,
            &resources.image_acquired_semaphore_
        )};
        if (create_semaphore_result != VK_SUCCESS) {
            fmt::print(
                stderr, 
                "vkCreateSemaphore failed: {}\n",
                fmt::underlying(create_semaphore_result)
            );
            teardown();
            return false;
        }
    }

    // Vulkan Transient Command Buffers

    fmt::print("goop: Creating transient Command Buffers pool\n");

    VkCommandPoolCreateInfo transient_command_pool_info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
        .queueFamilyIndex = static_cast<std::uint32_t>(graphics_queue_family_index),
    };
    VkResult create_transient_command_pool_result{vkCreateCommandPool(
        vk_device_,
        &transient_command_pool_info,
        VK_NULL_HANDLE,
        &vk_transient_command_pool_
    )};
    if (create_transient_command_pool_result != VK_SUCCESS) {
        fmt::print(
            stderr, 
            "vkCreateCommandPool failed: {}\n",
            fmt::underlying(create_transient_command_pool_result)
        );
        teardown();
        return false;
    }

    fmt::print("goop: Creating frame Command Buffers and their pools\n");

    for (VulkanFrameResources& resources : frame_resources_) {
        VkCommandPoolCreateInfo resource_command_pool_info{
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .queueFamilyIndex = static_cast<std::uint32_t>(graphics_queue_family_index),
        };
        VkResult create_resource_command_pool_result{vkCreateCommandPool(
            vk_device_,
            &resource_command_pool_info,
            VK_NULL_HANDLE,
            &resources.command_pool_
        )};
        if (create_resource_command_pool_result != VK_SUCCESS) {
            fmt::print(
                stderr, 
                "vkCreateCommandPool failed: {}\n",
                fmt::underlying(create_resource_command_pool_result)
            );
            teardown();
            return false;
        }

        VkCommandBufferAllocateInfo command_buffer_info{
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = resources.command_pool_,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        VkResult allocate_command_buffers_result{vkAllocateCommandBuffers(
            vk_device_,
            &command_buffer_info,
            &resources.command_buffer_
        )};
        if (allocate_command_buffers_result != VK_SUCCESS) {
            fmt::print(
                stderr, 
                "vkAllocateCommandBuffers failed: {}\n",
                fmt::underlying(allocate_command_buffers_result)
            );
            teardown();
            return false;
        }
    }

    fmt::print("goop: All ready for rendering! Starting the rendering thread\n");

    renderer_ = std::jthread(std::bind_front(&VulkanBackend::render, this));

    return true;
}

void VulkanBackend::teardown() {
    fmt::print("goop: Stopping the rendering thread\n");

    if (renderer_.joinable()) {
        renderer_.request_stop();
        renderer_.join();
    }

    fmt::print("goop: Waiting for Vulkan device for teardown\n");

    vkDeviceWaitIdle(vk_device_);

    fmt::print("goop: Tearing down Vulkan\n");

    if (vk_timeline_semaphore_ != VK_NULL_HANDLE) {
        vkDestroySemaphore(
            vk_device_,
            vk_timeline_semaphore_,
            VK_NULL_HANDLE
        );
    }

    for (VulkanFrameResources& resources : frame_resources_) {
        vkDestroySemaphore(
            vk_device_,
            resources.image_acquired_semaphore_,
            VK_NULL_HANDLE
        );
        vkDestroyCommandPool(
            vk_device_,
            resources.command_pool_,
            VK_NULL_HANDLE
        ); // destroys buffers as well
    }

    vkDestroyCommandPool(
        vk_device_,
        vk_transient_command_pool_,
        VK_NULL_HANDLE
    ); // destroys buffers as well

    if (vk_pipeline_layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(
            vk_device_,
            vk_pipeline_layout_,
            VK_NULL_HANDLE
        );
    }

    if (vk_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(vk_device_, vk_pipeline_, VK_NULL_HANDLE);
    }

    if (vk_fragment_shader_ != VK_NULL_HANDLE) {
        vkDestroyShaderModule(
            vk_device_,
            vk_fragment_shader_,
            VK_NULL_HANDLE
        );
    }

    if (vk_vertex_shader_ != VK_NULL_HANDLE) {
        vkDestroyShaderModule(
            vk_device_,
            vk_vertex_shader_,
            VK_NULL_HANDLE
        );
    }

    teardown_swapchain();

    if (vma_ != VK_NULL_HANDLE) {
        vmaDestroyAllocator(vma_);
    }

    if (vk_device_ != VK_NULL_HANDLE) {
        vkDestroyDevice(vk_device_, VK_NULL_HANDLE);
    }

    if (vk_surface_ != VK_NULL_HANDLE) {
        SDL_Vulkan_DestroySurface(
            vk_instance_,
            vk_surface_,
            VK_NULL_HANDLE
        );
    }

    if (vk_instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(vk_instance_, VK_NULL_HANDLE);
    }

    volkFinalize();
}

bool VulkanBackend::load_data() {
    // cpu-side graphics vertex buffer

    constexpr std::size_t TOTAL_VERTICES{
        CONFIG_EMBEDDED.MEMORY_BUDGET.VERTICES_BULK_TOTAL / sizeof(GfxVertex)
    };

    std::expected<std::unique_ptr<BulkArena>, std::error_code> vertex_arena_result{
        g_MemCentral->new_bulk_arena(
            CONFIG_EMBEDDED.MEMORY_BUDGET.VERTICES_BULK_TOTAL,
            CONFIG_EMBEDDED.MEMORY_BUDGET.VERTICES_BULK_TOTAL
        )
    };
    if (!vertex_arena_result.has_value()) {
        fmt::print(stderr, "Could not create graphics vertex arena\n");
        return false;
    }
    gfx_vertex_arena_ = std::move(vertex_arena_result.value());

    GfxVertex* vertices{g_MemCentral->allocate_many_count<GfxVertex>(
        *gfx_vertex_arena_,
        TOTAL_VERTICES
    )};

    gfx_vertices_ = std::span{vertices, TOTAL_VERTICES};

    // cpu-side graphics index buffer

    constexpr std::size_t TOTAL_INDICES{
        CONFIG_EMBEDDED.MEMORY_BUDGET.INDICES_BULK_TOTAL / sizeof(std::uint32_t)
    };

    std::expected<std::unique_ptr<BulkArena>, std::error_code> index_arena_result{
        g_MemCentral->new_bulk_arena(
            CONFIG_EMBEDDED.MEMORY_BUDGET.INDICES_BULK_TOTAL,
            CONFIG_EMBEDDED.MEMORY_BUDGET.INDICES_BULK_TOTAL
        )
    };
    if (!index_arena_result.has_value()) {
        fmt::print(stderr, "Could not create graphics index arena\n");
        return false;
    }
    gfx_index_arena_ = std::move(index_arena_result.value());

    std::uint32_t* indices{g_MemCentral->allocate_many_count<std::uint32_t>(
        *gfx_index_arena_,
        TOTAL_INDICES
    )};

    gfx_indices_ = std::span{indices, TOTAL_INDICES};

    // allocate fallback texture into the GPU

    std::uint32_t white_pixel_data{0xFFFFFFFF};
    GfxImage white_pixel{
        .format_ = VK_FORMAT_R8G8B8A8_UNORM,
        .width_ = 1,
        .height_ = 1,
        .channels_ = 4,
        .data_ = reinterpret_cast<std::byte*>(&white_pixel_data),
    };

    { VkCommandBuffer white_image_command_buffer{start_transient_command_buffer()};
        auto [image_id, staging_buffer] = create_image(
            white_image_command_buffer,
            white_pixel
        );

        white_image_pixel_id_ = image_id;

        submit_transient_command_buffer(white_image_command_buffer);
        vmaDestroyBuffer(
            vma_,
            staging_buffer.vk_buffer_,
            staging_buffer.allocation_
        );
    }

    // fallback texture sampler

    VkSampler sampler{VK_NULL_HANDLE};

    VkSamplerCreateInfo sampler_info{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST,
        .minFilter = VK_FILTER_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .compareEnable = VK_FALSE,
    };
    VkResult create_sampler_result{vkCreateSampler(
        vk_device_,
        &sampler_info,
        VK_NULL_HANDLE,
        &sampler
    )};
    if (create_sampler_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vkCreateSampler failed: {}\n",
            fmt::underlying(create_sampler_result)
        );
        return false;
    }

    vk_samplers_.push_back(sampler);
    gfx_textures_.push_back({
        .image_id_ = white_image_pixel_id_,
        .sampler_id_ = vk_samplers_.size(),
    });

    return true;
}

void VulkanBackend::set_swapchain_needs_recreation() {
    vk_swapchain_needs_recreation_.store(true, std::memory_order_relaxed);
}

bool VulkanBackend::create_swapchain(std::uint32_t width, std::uint32_t height) {
    VkSurfaceCapabilitiesKHR surface_capabilities;
    VkResult get_surface_capabilities_result{vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
        vk_physical_device_,
        vk_surface_,
        &surface_capabilities
    )};
    if (get_surface_capabilities_result != VK_SUCCESS) {
        fmt::print(stderr, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed\n");
        return false;
    }

    std::uint32_t requested_image_count{
        std::max(std::uint32_t{MAX_FRAMES_IN_FLIGHT}, surface_capabilities.minImageCount)
    };
    if (surface_capabilities.maxImageCount > 0) {
        requested_image_count =
            std::min(requested_image_count, surface_capabilities.maxImageCount);
        fmt::print(
            stdout,
            "goop: surface_capabilities.maxImageCount smaller than desired: {}, but wanted {}\n",
            surface_capabilities.maxImageCount,
            requested_image_count
        );
    }

    VkSwapchainCreateInfoKHR swapchain_create_info{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = vk_surface_,
        .minImageCount = requested_image_count,
        .imageFormat = vk_swapchain_color_format_,
        .imageColorSpace = vk_swapchain_color_space_,
        .imageExtent{
            .width = width,
            .height = height,
        },
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .preTransform = surface_capabilities.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
    };

    VkResult create_swapchain_result{vkCreateSwapchainKHR(
        vk_device_,
        &swapchain_create_info,
        VK_NULL_HANDLE,
        &vk_swapchain_
    )};
    if (create_swapchain_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vkCreateSwapchainKHR failed: {}\n",
            fmt::underlying(create_swapchain_result)
        );
        return false;
    }

    fmt::print(
        "goop: Created Swapchain: w:{}, h:{}, minImageCount:{}\n",
        width,
        height,
        requested_image_count
    );

    // Swapchain Images and Image Views

    std::uint32_t images_count{static_cast<std::uint32_t>(vk_swapchain_images_.size())};
    VkResult get_swapchain_images_result{vkGetSwapchainImagesKHR(
        vk_device_,
        vk_swapchain_,
        &images_count,
        vk_swapchain_images_.data()
    )};
    if (
        get_swapchain_images_result != VK_SUCCESS &&
        get_swapchain_images_result != VK_INCOMPLETE
    ) {
        fmt::print(stderr, 
            "vkGetSwapchainImagesKHR failed: {}\n",
            fmt::underlying(get_swapchain_images_result)
        );
        teardown();
        return false;
    }
    vk_swapchain_images_.resize(static_cast<std::size_t>(images_count));

    fmt::print("goop: Creating {} image views for the swapchain\n", images_count);

    for (std::size_t i{0}; i < static_cast<std::size_t>(images_count); ++i) {
        VkImageViewCreateInfo image_view_info{
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = vk_swapchain_images_[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = vk_swapchain_color_format_,
            .subresourceRange{
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
        };
        VkResult create_image_view_result{vkCreateImageView(
            vk_device_,
            &image_view_info,
            VK_NULL_HANDLE,
            &vk_swapchain_image_views_[i]
        )};
        if (create_image_view_result != VK_SUCCESS) {
            fmt::print(stderr, "vkCreateImageView failed at index {}\n", i);
            return false;
        }
    }

    // Completion Semaphores

    fmt::print("goop: Creating {} matching completion semaphores\n", images_count);

    vk_render_complete_semaphores_.resize(images_count);
    for (VkSemaphore& semaphore : vk_render_complete_semaphores_) {
        VkSemaphoreCreateInfo semaphore_info{
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        };
        VkResult create_semaphore_result{vkCreateSemaphore(
            vk_device_,
            &semaphore_info,
            VK_NULL_HANDLE,
            &semaphore
        )};
        if (create_semaphore_result != VK_SUCCESS) {
            fmt::print(stderr, "vkCreateSemaphore failed\n");
            return false;
        }
    }

    // Create Depth Buffer Image and Image View

    VkImageCreateInfo depth_image_create_info{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = DEPTH_BUFFER_FORMAT,
        .extent{
            .width = width,
            .height = height,
            .depth = 1,
        },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VmaAllocationCreateInfo allocation_info{
        .flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO,
    };
    VkResult vma_create_depth_buffer_image_result{vmaCreateImage(
        vma_,
        &depth_image_create_info,
        &allocation_info,
        &vk_depth_image_,
        &vma_depth_image_alloc_,
        VK_NULL_HANDLE
    )};
    if (vma_create_depth_buffer_image_result != VK_SUCCESS) {
        fmt::print(stderr, "vmaCreateImage for the depth buffer failed\n");
        return false;
    }

    VkImageViewCreateInfo depth_buffer_image_view_info{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = vk_depth_image_,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = DEPTH_BUFFER_FORMAT,
        .subresourceRange{
            .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    VkResult create_depth_buffer_image_view_result{vkCreateImageView(
        vk_device_,
        &depth_buffer_image_view_info,
        VK_NULL_HANDLE,
        &vk_depth_image_view_
    )};
    if (create_depth_buffer_image_view_result != VK_SUCCESS) {
        fmt::print(stderr, "vkCreateImageView for the depth buffer failed\n");
        return false;
    }

    return true;
}

void VulkanBackend::teardown_swapchain() {
    for (VkImageView swapchain_image_view : vk_swapchain_image_views_) {
        vkDestroyImageView(
            vk_device_,
            swapchain_image_view,
            VK_NULL_HANDLE
        );
    }
    vk_swapchain_image_views_.clear();
    vk_swapchain_image_views_.resize(vk_swapchain_image_views_.capacity());

    for (VkSemaphore& semaphore : vk_render_complete_semaphores_) {
        vkDestroySemaphore(vk_device_, semaphore, VK_NULL_HANDLE);
    }
    vk_render_complete_semaphores_.clear();
    vk_render_complete_semaphores_.resize(vk_render_complete_semaphores_.capacity());

    if (vk_swapchain_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(
            vk_device_,
            vk_swapchain_,
            VK_NULL_HANDLE
        );
        vk_swapchain_ = VK_NULL_HANDLE;
    }

    if (vk_depth_image_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(
            vk_device_,
            vk_depth_image_view_,
            VK_NULL_HANDLE
        );
        vmaDestroyImage(
            vma_,
            vk_depth_image_,
            vma_depth_image_alloc_
        );
        vk_depth_image_view_ = VK_NULL_HANDLE;
    }
}

bool VulkanBackend::create_all_shaders() {
    vk_vertex_shader_ = create_shader(
        CONFIG_EMBEDDED.SHADER.VERTEX_SHADER_FILENAME,
        shaderc_vertex_shader
    );
    if (vk_vertex_shader_ == VK_NULL_HANDLE) {
        fmt::print(stderr, "Could not create vertex shader\n");
        return false;
    }

    vk_fragment_shader_ = create_shader(
        CONFIG_EMBEDDED.SHADER.FRAGMENT_SHADER_FILENAME,
        shaderc_fragment_shader
    );
    if (vk_fragment_shader_ == VK_NULL_HANDLE) {
        fmt::print(stderr, "Could not create fragment shader\n");
        return false;
    }

    return true;
}

VkShaderModule VulkanBackend::create_shader(
    const char* filepath,
    shaderc_shader_kind kind
) const {
    char shader_path[CONFIG_EMBEDDED.BUFFER_CAPACITY.SHADER_ABSOLUTE_PATH];
    const std::size_t expected_filepath_size{cwk_path_join(
        CONFIG_EMBEDDED.SHADER.SHADERS_DIRECTORY,
        filepath,
        shader_path,
        sizeof(shader_path)
    )};
    if (expected_filepath_size >= sizeof(shader_path)) {
        fmt::print(
            stderr,
            "Path larger than {} KiB is way too big: {}\n",
            CONFIG_EMBEDDED.BUFFER_CAPACITY.SHADER_ABSOLUTE_PATH / pow2(10),
            shader_path
        );
        return VK_NULL_HANDLE;
    }

    goop_defer{
        g_MemCentral->rewind(*scratch_arena_);
    };

    std::optional<std::string_view> shader_source_result{foundation::deserialize_text_file(
        shader_path,
        *g_MemCentral,
        *scratch_arena_
    )};
    if (!shader_source_result.has_value()) {
        fmt::print(stderr, "Could not load shader source for: {}\n", shader_path);
        return VK_NULL_HANDLE;
    }
    std::string_view shader_source{shader_source_result.value()};

    if (shader_source.empty()) {
        fmt::print(stderr, "Failed to deserialize shader source for path: {}\n", shader_path);
        return VK_NULL_HANDLE;
    }

    fmt::print("goop: Compiling shader {}\n", filepath);

    shaderc::Compiler compiler;
    shaderc::CompileOptions compilation_options;
    compilation_options.SetTargetEnvironment(
        shaderc_target_env_vulkan,
        SHADERC_VULKAN_VERSION
    );
    compilation_options.SetTargetSpirv(shaderc_spirv_version_1_6);
    compilation_options.SetOptimizationLevel(shaderc_optimization_level_performance);

    shaderc::CompilationResult compilation_result{compiler.CompileGlslToSpv(
        shader_source.data(), // NOLINT(bugprone-suspicious-stringview-data-usage)
        kind,
        filepath,
        compilation_options
    )};
    if (compilation_result.GetCompilationStatus() != shaderc_compilation_status_success) {
        fmt::print(
            stderr,
            "goop: Failed to compile shader {}: {}\n",
            filepath,
            compilation_result.GetErrorMessage()
        );
        return VK_NULL_HANDLE;
    }

    const std::size_t shader_size{
        (compilation_result.cend() - compilation_result.cbegin()) * sizeof(std::uint32_t)
    };
    VkShaderModuleCreateInfo shader_create_info{
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = shader_size,
        .pCode = compilation_result.cbegin(),
    };

    VkShaderModule shader_module{VK_NULL_HANDLE};
    VkResult create_shader_result{vkCreateShaderModule(
        vk_device_,
        &shader_create_info,
        VK_NULL_HANDLE,
        &shader_module
    )};
    if (create_shader_result != VK_SUCCESS) {
        fmt::print(stderr, "Error creating shader module for {}", filepath);
        return VK_NULL_HANDLE;
    }

    return shader_module;
}

VkPipeline VulkanBackend::create_pipeline() const {
    fmt::print("goop: Creating Graphics Pipeline\n");

    const char* entrypoint{"main"};

    std::inplace_vector<VkPipelineShaderStageCreateInfo, 2> shader_stages{
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = vk_vertex_shader_,
            .pName = entrypoint,
        },
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = vk_fragment_shader_,
            .pName = entrypoint,
        },
    };

    VkPipelineVertexInputStateCreateInfo vertex_input_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
    };
    VkPipelineInputAssemblyStateCreateInfo input_assembly_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };
    VkPipelineDepthStencilStateCreateInfo depth_stencil_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE,
        .depthWriteEnable = VK_TRUE,
        .depthCompareOp = VK_COMPARE_OP_LESS,
        .stencilTestEnable = VK_FALSE,
    };
    VkPipelineViewportStateCreateInfo viewport_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .pViewports = VK_NULL_HANDLE,
        .scissorCount = 1,
        .pScissors = VK_NULL_HANDLE,
    };
    VkPipelineRasterizationStateCreateInfo rasterization_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_BACK_BIT,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .lineWidth = 1.0f,
    };
    VkPipelineMultisampleStateCreateInfo multisample_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
    };
    VkPipelineColorBlendAttachmentState color_blend_attachment{
        .blendEnable = VK_FALSE,
        .colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT |
            VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT,
    };
    VkPipelineColorBlendStateCreateInfo color_blend_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &color_blend_attachment,
    };
    std::inplace_vector<VkDynamicState, 2> dynamic_state{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };
    VkPipelineDynamicStateCreateInfo dynamic_state_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = static_cast<std::uint32_t>(dynamic_state.size()),
        .pDynamicStates = dynamic_state.data(),
    };
    VkPipelineRenderingCreateInfo rendering_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &vk_swapchain_color_format_,
        .depthAttachmentFormat = DEPTH_BUFFER_FORMAT,
    };

    VkGraphicsPipelineCreateInfo pipeline_info{
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &rendering_info,
        .stageCount = static_cast<std::uint32_t>(shader_stages.size()),
        .pStages = shader_stages.data(),
        .pVertexInputState = &vertex_input_state_info,
        .pInputAssemblyState = &input_assembly_state_info,
        .pViewportState = &viewport_state_info,
        .pRasterizationState = &rasterization_state_info,
        .pMultisampleState = &multisample_state_info,
        .pDepthStencilState = &depth_stencil_state_info,
        .pColorBlendState = &color_blend_state_info,
        .pDynamicState = &dynamic_state_info,
        .layout = vk_pipeline_layout_,
        .renderPass = VK_NULL_HANDLE, // when using dynamic rendering, use pNext instead
    };
    VkPipeline pipeline;
    VkResult create_pipeline_result{vkCreateGraphicsPipelines(
        vk_device_,
        VK_NULL_HANDLE,
        1,
        &pipeline_info,
        VK_NULL_HANDLE,
        &pipeline
    )};
    if (create_pipeline_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vkCreateGraphicsPipelines failed: {}",
            fmt::underlying(create_pipeline_result)
        );
        return VK_NULL_HANDLE;
    }

    return pipeline;
}

std::pair<std::size_t, GpuBuffer> VulkanBackend::create_image(
    VkCommandBuffer command_buffer,
    const GfxImage& image
) {
    GpuImage gpu_image;

    VkImageCreateInfo image_info{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = image.format_,
        .extent{
            .width = image.width_,
            .height = image.height_,
            .depth = 1,
        },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VmaAllocationCreateInfo allocation_info{
        .usage = VMA_MEMORY_USAGE_AUTO,
    };
    VkResult create_image_result{vmaCreateImage(
        vma_,
        &image_info,
        &allocation_info,
        &gpu_image.image_,
        &gpu_image.allocation_,
        VK_NULL_HANDLE
    )};
    if (create_image_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vmaCreateImage failed: {}",
            fmt::underlying(create_image_result)
        );
        return {0, GpuBuffer{}};
    }

    VkImageViewCreateInfo image_view_info{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = gpu_image.image_,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = image.format_,
        .subresourceRange{
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    VkResult create_image_view_result{vkCreateImageView(
        vk_device_,
        &image_view_info,
        VK_NULL_HANDLE,
        &gpu_image.image_view_
    )};
    if (create_image_view_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vkCreateImageView failed: {}",
            fmt::underlying(create_image_view_result)
        );
        return {0, GpuBuffer{}};
    }

    VkImageMemoryBarrier2 transfer_barrier{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_NONE,
        .srcAccessMask = VK_ACCESS_2_NONE,
        .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .image = gpu_image.image_,
        .subresourceRange{
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
    };
    VkDependencyInfo transfer_dependency_info{
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &transfer_barrier,
    };
    vkCmdPipelineBarrier2(command_buffer, &transfer_dependency_info);

    const std::size_t total_bytes{static_cast<std::size_t>(
        image.width_ * image.height_ * image.channels_
    )};
    GpuBuffer staging_buffer{create_buffer(
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        total_bytes,
        true,
        VMA_MEMORY_USAGE_AUTO_PREFER_HOST
    )};
    map_buffer_and_memcopy_data(
        staging_buffer,
        0,
        image.data_,
        total_bytes
    );

    VkBufferImageCopy buffer_image_copy{
        .imageSubresource{
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .mipLevel = 0,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
        .imageExtent{
            .width = image.width_,
            .height = image.height_,
            .depth = 1,
        },
    };
    vkCmdCopyBufferToImage(
        command_buffer,
        staging_buffer.vk_buffer_,
        gpu_image.image_,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1,
        &buffer_image_copy
    );

    VkImageMemoryBarrier2 shader_read_barrier{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .image = gpu_image.image_,
        .subresourceRange{
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
    };
    VkDependencyInfo shader_read_dependency_info{
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &shader_read_barrier,
    };
    vkCmdPipelineBarrier2(
        command_buffer,
        &shader_read_dependency_info
    );

    gpu_images_.push_back(gpu_image);
    return { gpu_images_.size(), staging_buffer };
}

GpuBuffer VulkanBackend::create_buffer(
    VkBufferUsageFlags buffer_usage,
    std::size_t total_bytes,
    bool mappable,
    VmaMemoryUsage vma_memory_usage
) {
    GpuBuffer gpu_buffer;

    VkBufferCreateInfo buffer_info{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = total_bytes,
        .usage = buffer_usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VmaAllocationCreateInfo allocation_info{
        .flags = mappable ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT : 0u,
        .usage = vma_memory_usage,
    };
    VkResult create_buffer_result{vmaCreateBuffer(
        vma_,
        &buffer_info,
        &allocation_info,
        &gpu_buffer.vk_buffer_,
        &gpu_buffer.allocation_,
        VK_NULL_HANDLE
    )};
    if (create_buffer_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vmaCreateBuffer failed: {}",
            fmt::underlying(create_buffer_result)
        );
        return GpuBuffer{};
    }

    if ((buffer_usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) != 0u) {
        VkBufferDeviceAddressInfo vertex_bda_info{
            .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
            .buffer = gpu_buffer.vk_buffer_,
        };
        gpu_buffer.device_address_ = vkGetBufferDeviceAddress(
            vk_device_,
            &vertex_bda_info
        );
    }

    return gpu_buffer;
}

void VulkanBackend::map_buffer_and_memcopy_data(
    const GpuBuffer& gpu_buffer,
    std::size_t offset,
    std::byte* src_data,
    std::size_t total_bytes
) {
    void* buffer_address{nullptr};
    VkResult map_memory_result{vmaMapMemory(
        vma_,
        gpu_buffer.allocation_,
        &buffer_address
    )};
    if (map_memory_result != VK_SUCCESS) {
        fmt::print(
            stderr,
            "vmaMapMemory failed: {}",
            fmt::underlying(map_memory_result)
        );
        return;
    }

    std::memcpy(static_cast<std::byte*>(buffer_address) + offset, src_data, total_bytes);

    vmaUnmapMemory(vma_, gpu_buffer.allocation_);
}

VkCommandBuffer VulkanBackend::start_transient_command_buffer() {
    VkCommandBuffer transient_command_buffer{VK_NULL_HANDLE};

    VkCommandBufferAllocateInfo command_buffer_info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = vk_transient_command_pool_,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    VkResult allocate_command_buffers_result{vkAllocateCommandBuffers(
        vk_device_,
        &command_buffer_info,
        &transient_command_buffer
    )};
    if (allocate_command_buffers_result != VK_SUCCESS) {
        fmt::print(
            stderr, 
            "vkAllocateCommandBuffers failed: {}\n",
            fmt::underlying(allocate_command_buffers_result)
        );
        return VK_NULL_HANDLE;
    }

    VkCommandBufferBeginInfo command_buffer_begin_info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    VkResult begin_command_buffer_result{vkBeginCommandBuffer(
        transient_command_buffer,
        &command_buffer_begin_info
    )};
    if (begin_command_buffer_result != VK_SUCCESS) {
        fmt::print(
            stderr, 
            "vkBeginCommandBuffer failed: {}\n",
            fmt::underlying(begin_command_buffer_result)
        );
        vkFreeCommandBuffers(
            vk_device_,
            vk_transient_command_pool_,
            1,
            &transient_command_buffer
        );
        return VK_NULL_HANDLE;
    }

    return transient_command_buffer;
}

void VulkanBackend::submit_transient_command_buffer(VkCommandBuffer transient_command_buffer) {
    vkEndCommandBuffer(transient_command_buffer);

    VkSubmitInfo submit_info{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &transient_command_buffer,
    };
    vkQueueSubmit(
        vk_graphics_queue_,
        1,
        &submit_info,
        VK_NULL_HANDLE
    );
    vkQueueWaitIdle(vk_graphics_queue_); // todo: fix clumsy wait
    vkFreeCommandBuffers(
        vk_device_,
        vk_transient_command_pool_,
        1,
        &transient_command_buffer
    );
}

void VulkanBackend::render(std::stop_token stop_token) { thread_name("renderer"); do {
    if (stop_token.stop_requested())
        return;

    if (vk_swapchain_needs_recreation_.load(std::memory_order_relaxed)) {
        vkDeviceWaitIdle(vk_device_);
        teardown_swapchain();
        get_window_width_height_(vk_swapchain_width_, vk_swapchain_height_);

        if(create_swapchain(vk_swapchain_width_, vk_swapchain_height_)) {
            vk_swapchain_needs_recreation_.store(false, std::memory_order_relaxed);
        }
    }

    const std::size_t current_frame_resources_index{
        current_frame_index_++ % MAX_FRAMES_IN_FLIGHT
    };
    const std::size_t current_signal_value{next_signal_value_++};
    const std::size_t current_wait_value{current_signal_value - MAX_FRAMES_IN_FLIGHT};

    VkSemaphoreWaitInfo semaphore_wait_info{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
        .semaphoreCount = 1,
        .pSemaphores = &vk_timeline_semaphore_,
        .pValues = &current_wait_value,
    };
    vkWaitSemaphores(
        vk_device_,
        &semaphore_wait_info,
        std::numeric_limits<std::uint64_t>::max()
    );

    VulkanFrameResources& current_resources{frame_resources_[current_frame_resources_index]};
    vkResetCommandPool(vk_device_, current_resources.command_pool_, 0);

    VkSemaphore current_image_acquired_semaphore{current_resources.image_acquired_semaphore_};

    std::uint32_t current_image_index{0};
    VkResult image_acquire_result{vkAcquireNextImageKHR(
        vk_device_,
        vk_swapchain_,
        std::numeric_limits<std::uint64_t>::max(),
        current_image_acquired_semaphore,
        VK_NULL_HANDLE,
        &current_image_index
    )};
    switch (image_acquire_result) {
        case VK_ERROR_OUT_OF_DATE_KHR:
            vk_swapchain_needs_recreation_.store(true, std::memory_order_relaxed);
            return;
        case VK_SUBOPTIMAL_KHR:
            vk_swapchain_needs_recreation_.store(true, std::memory_order_relaxed);
            break;
        case VK_SUCCESS:
            break;
        default:
            fmt::print(
                stderr,
                "vkAcquireNextImageKHR result: {}",
                fmt::underlying(image_acquire_result)
            );
            break;
    }

    VkCommandBufferBeginInfo command_buffer_begin_info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    vkBeginCommandBuffer(
        current_resources.command_buffer_,
        &command_buffer_begin_info
    );
    {
        std::inplace_vector<VkImageMemoryBarrier2, 2> layout_barriers{
            {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                .srcAccessMask = 0,
                .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .image = vk_swapchain_images_[current_image_index],
                .subresourceRange{
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
            },
            {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT,
                .srcAccessMask = 0,
                .dstStageMask =
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                .dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                .image = vk_depth_image_,
                .subresourceRange{
                    .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
            },
        };
        VkDependencyInfo dependency_info{
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = static_cast<std::uint32_t>(layout_barriers.size()),
            .pImageMemoryBarriers = layout_barriers.data(),
        };
        vkCmdPipelineBarrier2(
            current_resources.command_buffer_,
            &dependency_info
        );

        VkRenderingAttachmentInfo color_attachment_info{
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = vk_swapchain_image_views_[current_image_index],
            .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .clearValue{
                .color{
                    .float32{
                        0.01f,
                        0.01f,
                        0.01f,
                        1.0f,
                    },
                },
            },
        };
        VkRenderingAttachmentInfo depth_attachment_info{
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = vk_depth_image_view_,
            .imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .clearValue{
                .depthStencil{
                    .depth = 1.0f,
                    .stencil = 0,
                },
            },
        };
        VkRenderingInfo rendering_info{
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea{
                .offset{
                    .x = std::int32_t{0},
                    .y = std::int32_t{0},
                },
                .extent{
                    .width = vk_swapchain_width_,
                    .height = vk_swapchain_height_,
                },
            },
            .layerCount = 1,
            .colorAttachmentCount = 1,
            .pColorAttachments = &color_attachment_info,
            .pDepthAttachment = &depth_attachment_info,
        };
        vkCmdBeginRendering(
            current_resources.command_buffer_,
            &rendering_info
        );
        {
            VkViewport viewport{
                .x = 0.0f,
                .y = 0.0f,
                .width = static_cast<float>(vk_swapchain_width_),
                .height = static_cast<float>(vk_swapchain_height_),
            };
            vkCmdSetViewport(
                current_resources.command_buffer_,
                0,
                1,
                &viewport
            );

            VkRect2D scissor{
                .offset{
                    .x = std::int32_t{0},
                    .y = std::int32_t{0},
                },
                .extent{
                    .width = vk_swapchain_width_,
                    .height = vk_swapchain_height_,
                },
            };
            vkCmdSetScissor(
                current_resources.command_buffer_,
                0,
                1,
                &scissor
            );

            vkCmdBindPipeline(
                current_resources.command_buffer_,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                vk_pipeline_
            );
            vkCmdDraw(
                current_resources.command_buffer_,
                3,
                1,
                0,
                0
            );
        }
        vkCmdEndRendering(current_resources.command_buffer_);

        VkImageMemoryBarrier2 present_layout_barrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_NONE,
            .dstAccessMask = 0,
            .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            .image = vk_swapchain_images_[current_image_index],
            .subresourceRange{
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
        };
        VkDependencyInfo present_dependency_info{
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers = &present_layout_barrier,
        };
        vkCmdPipelineBarrier2(
            current_resources.command_buffer_,
            &present_dependency_info
        );
    }
    vkEndCommandBuffer(current_resources.command_buffer_);

    VkSemaphoreSubmitInfo image_acquire_wait_info{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = current_image_acquired_semaphore,
        .stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
    };
    std::inplace_vector<VkSemaphoreSubmitInfo, 2> semaphore_signals{
        {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
            .semaphore = vk_render_complete_semaphores_[current_image_index],
            .stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
        },
        {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
            .semaphore = vk_timeline_semaphore_,
            .value = current_signal_value,
            .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        },
    };
    VkCommandBufferSubmitInfo command_buffer_submit_info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = current_resources.command_buffer_,
    };
    VkSubmitInfo2 submit_info{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount = 1,
        .pWaitSemaphoreInfos = &image_acquire_wait_info,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &command_buffer_submit_info,
        .signalSemaphoreInfoCount = static_cast<std::uint32_t>(semaphore_signals.size()),
        .pSignalSemaphoreInfos = semaphore_signals.data(),
    };
    vkQueueSubmit2(
        vk_graphics_queue_,
        1,
        &submit_info,
        VK_NULL_HANDLE
    );

    VkPresentInfoKHR present_info{
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &vk_render_complete_semaphores_[current_image_index],
        .swapchainCount = 1,
        .pSwapchains = &vk_swapchain_,
        .pImageIndices = &current_image_index,
        .pResults = VK_NULL_HANDLE,
    };
    VkResult queue_present_result{vkQueuePresentKHR(
        vk_graphics_queue_,
        &present_info
    )};
    switch (queue_present_result) {
        case VK_ERROR_OUT_OF_DATE_KHR:
            vk_swapchain_needs_recreation_.store(true, std::memory_order_relaxed);
            return;
        case VK_SUBOPTIMAL_KHR:
            vk_swapchain_needs_recreation_.store(true, std::memory_order_relaxed);
            break;
        case VK_SUCCESS:
            break;
        default:
            fmt::print(
                stderr,
                "vkQueuePresentKHR result: {}",
                fmt::underlying(queue_present_result)
            );
            break;
    }
} while(true); }

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanBackend::vulkan_debug_callback(
    VkDebugUtilsMessageSeverityFlagBitsEXT message_severity,
    VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT* p_callback_data,
    void*
) {
    if (message_severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        fmt::print(stderr, "Validation Layer: {}\n", p_callback_data->pMessage);
    }

    return VK_FALSE;
}

} // namespace goop::app
