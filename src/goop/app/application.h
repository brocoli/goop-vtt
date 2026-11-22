#pragma once
#include <foundation/prelude.h>

#include <cstdint>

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
    std::uint32_t window_width_{1280};
    std::uint32_t window_height_{720};

    VulkanBackend* vk_backend_;

    bool running_{false};
};

} // namespace goop::app
