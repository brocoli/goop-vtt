#include <goop/app/application.h>

#include <goop/app/gfx/vulkan_backend.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <inplace_vector>
#include <span>

namespace goop::app {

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

    window_ = SDL_CreateWindow(
        "goop",
        static_cast<int>(window_width_),
        static_cast<int>(window_height_),
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE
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

    std::inplace_vector<const char*, 8> sdl_required_instance_extensions;
    sdl_required_instance_extensions.append_range(std::span{
        sdl_required_instance_extension_names,
        sdl_vk_extension_count
    });

    vk_backend_ = new VulkanBackend(
        [this](std::uint32_t& out_width, std::uint32_t& out_height) -> void {
            out_width = window_width_.load(std::memory_order_relaxed);
            out_height = window_height_.load(std::memory_order_relaxed);
        }
    );
    if (!vk_backend_->initialize(
        *window_,
        std::move(sdl_required_instance_extensions)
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

        if (!SDL_WaitEventTimeout(&sdl_event, 100))
            continue;

        switch (sdl_event.type) {
            case SDL_EVENT_QUIT:
                running_ = false;
                break;
            case SDL_EVENT_WINDOW_RESIZED:
                window_width_.store(
                    static_cast<std::uint32_t>(sdl_event.window.data2),
                    std::memory_order_relaxed
                );
                window_height_.store(
                    static_cast<std::uint32_t>(sdl_event.window.data1),
                    std::memory_order_relaxed
                );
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
\
    fmt::print("goop: Tearing down SDL\n");

    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
    }

    SDL_Quit();
}

} // namespace goop::app
