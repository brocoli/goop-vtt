#include <goop/app/application.h>

#include <atomic>
#include <cstdint>
#include <inplace_vector>
#include <span>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <stb_image.h>

#include <foundation/memory.h>

#include <goop/app/gfx/vulkan_backend.h>

#include <goop/config.h>

namespace goop::app {

extern foundation::MemCentral* g_MemCentral;

Application::Application() {
    fmt::print("goop: Initializing SDL3 and Vulkan\n");

    // SDL

    if (!SDL_Init(0)) {
        die("SDL_Init failed: {}", SDL_GetError());
    }

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        die("SDL_InitSubSystem Video failed: {}", SDL_GetError());
    }

    fmt::print("goop: Creating SDL Window\n");

    auto [window_width, window_height]
        = window_dimensions_.load(std::memory_order_relaxed);

    window_ = SDL_CreateWindow(
        "goop",
        static_cast<int>(window_width),
        static_cast<int>(window_height),
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY
    );
    if (window_ == nullptr) {
        teardown_vulkan_and_sdl();
        die("SDL_CreateWindow failed: {}", SDL_GetError());
    }

    // Vulkan

    std::uint32_t sdl_vk_extension_count{0};
    const char*const* sdl_required_instance_extension_names{
        SDL_Vulkan_GetInstanceExtensions(&sdl_vk_extension_count)
    };
    if (sdl_required_instance_extension_names == nullptr) {
        teardown_vulkan_and_sdl();
        die("SDL_Vulkan_GetInstanceExtensions failed: {}", SDL_GetError());
    }

    std::inplace_vector<
        const char*,
        CONFIG_EMBEDDED.BUFFER_CAPACITY.INIT_VULKAN_INSTANCE_EXTENSIONS
    > sdl_required_instance_extensions;
    sdl_required_instance_extensions.append_range(std::span{
        sdl_required_instance_extension_names,
        sdl_vk_extension_count
    });

    vk_backend_ = new VulkanBackend(
        [this](std::uint32_t& out_width, std::uint32_t& out_height) {
            auto [window_width, window_height]
                = window_dimensions_.load(std::memory_order_relaxed);
            out_width = window_width;
            out_height = window_height;
        }
    );
    if (!vk_backend_->initialize(
        *window_,
        sdl_required_instance_extensions
    )) {
        teardown_vulkan_and_sdl();
        die("Could not initialize Vulkan backend");
    }
}

Application::~Application() {
    teardown_vulkan_and_sdl();
}

void Application::run() {
    running_ = true;

    while (running_) {
        SDL_Event sdl_event;

        if (!SDL_WaitEventTimeout(
            &sdl_event,
            CONFIG_EMBEDDED.TIMEOUT.SDL_EVENT_MS
        )) {
            continue;
        }

        switch (sdl_event.type) {
            case SDL_EVENT_QUIT:
                running_ = false;
                break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            case SDL_EVENT_WINDOW_MAXIMIZED:
            case SDL_EVENT_WINDOW_RESTORED:
                { int width; int height;
                    SDL_GetWindowSizeInPixels(window_, &width, &height);
                    window_dimensions_.store(
                        {
                            static_cast<std::uint32_t>(width),
                            static_cast<std::uint32_t>(height),
                        },
                        std::memory_order_relaxed
                    );
                    // wayland never invalidates the swapchain image acquisition on its own,
                    // because it doesn't dictate its dimensions. but it's still in our interest
                    // to do so to keep pixel accuracy, so we force it on window resize anyway.
                    vk_backend_->set_swapchain_needs_recreation();
                }
                break;
            default:
                break;
        }
    }
}

void Application::teardown_vulkan_and_sdl() {
    if (vk_backend_ != nullptr) {
        vk_backend_->teardown();
        vk_backend_ = nullptr;
    }

    fmt::print("goop: Tearing down SDL\n");

    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
    }

    SDL_Quit();
}

} // namespace goop::app
