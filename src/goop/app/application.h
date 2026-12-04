#pragma once
#include <foundation/prelude.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <new>

#include <goop/config.h>

class SDL_Window;

namespace goop::app {

class VulkanBackend;

class Application {
public:
    Application();
    ~Application();

    void run();

private:
    void teardown_vulkan_and_sdl();

    SDL_Window* window_{nullptr};
    VulkanBackend* vk_backend_;
    bool running_{false};

    alignas(std::hardware_destructive_interference_size)
    std::atomic<std::array<std::uint32_t, 2>> window_dimensions_{{
        std::uint32_t{CONFIG_EMBEDDED.WINDOW.WIDTH},
        std::uint32_t{CONFIG_EMBEDDED.WINDOW.HEIGHT},
    }};
};

} // namespace goop::app
