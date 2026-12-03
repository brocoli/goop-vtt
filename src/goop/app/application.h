#pragma once
#include <foundation/prelude.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <new>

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
        std::uint32_t{1280},
        std::uint32_t{720},
    }};
};

} // namespace goop::app
