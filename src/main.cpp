#include <foundation/prelude.h>

#include <foundation/memory.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan_core.h>

namespace goop {

foundation::MemCentral* g_MemCentral{nullptr};

void create_globals() {
    g_MemCentral = new foundation::MemCentral{};
}

void destroy_globals() {
    delete g_MemCentral;
}

void sdl_vk_run() {
    fmt::print("goop: Initializing SDL3 and Vulkan\n");

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        goop::die("SDL_Init failed: {}", SDL_GetError());
    }

    SDL_Window* window{nullptr};
    VkInstance instance{VK_NULL_HANDLE};
    VkSurfaceKHR surface{VK_NULL_HANDLE};

    auto teardown_vk_sdl_window{[&window, &instance, &surface] {
        fmt::print("goop: Tearing down SDL3 and Vulkan\n");

        if (surface != VK_NULL_HANDLE)
            SDL_Vulkan_DestroySurface(instance, surface, nullptr);

        if (instance != VK_NULL_HANDLE)
            vkDestroyInstance(instance, nullptr);

        if (window != nullptr)
            SDL_DestroyWindow(window);

        SDL_Vulkan_UnloadLibrary();

        SDL_Quit();
    }};

    if (!SDL_Vulkan_LoadLibrary(nullptr)) {
        teardown_vk_sdl_window();
        goop::die("SDL_Vulkan_LoadLibrary failed: {}", SDL_GetError());
    }

    window = SDL_CreateWindow(
        "goop",
        int{1280},
        int{720},
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE
    );
    if (window == nullptr) {
        teardown_vk_sdl_window();
        goop::die("SDL_CreateWindow failed: {}", SDL_GetError());
    }

    Uint32 extension_count{0};
    const char*const* extensions{
        SDL_Vulkan_GetInstanceExtensions(&extension_count)
    };
    if (extensions == nullptr) {
        teardown_vk_sdl_window();
        goop::die("SDL_Vulkan_GetInstanceExtensions failed: {}", SDL_GetError());
    }
    for (Uint32 i{0}; i < extension_count; ++i) {
        fmt::print("goop: Enabling Vulkan extension: {}\n", extensions[i]);
    }

    VkApplicationInfo app_info{};
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = "goop";
    app_info.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo instance_info{};
    instance_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instance_info.pApplicationInfo = &app_info;
    instance_info.enabledExtensionCount = extension_count;
    instance_info.ppEnabledExtensionNames = extensions;

    const VkResult instance_created{vkCreateInstance(
        &instance_info,
        nullptr,
        &instance
    )};
    if (instance_created != VK_SUCCESS) {
        instance = VK_NULL_HANDLE;
        teardown_vk_sdl_window();
        goop::die(
            "vkCreateInstance failed (VkResult {})",
            int{instance_created}
        );
    }

    if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface)) {
        surface = VK_NULL_HANDLE;
        teardown_vk_sdl_window();
        goop::die("SDL_Vulkan_CreateSurface failed: {}", SDL_GetError());
    }

    bool running{true};

    while (running) {
        SDL_Event sdl_event;

        if (!SDL_WaitEventTimeout(&sdl_event, 100))
            continue;

        switch (sdl_event.type) {
            case SDL_EVENT_QUIT:
                running = false;
                break;
            default:
                break;
        }
    }

    teardown_vk_sdl_window();
}

} // namespace goop

int main() {
    goop::create_globals();

    goop::sdl_vk_run();

    goop::destroy_globals();
    return 0;
}
