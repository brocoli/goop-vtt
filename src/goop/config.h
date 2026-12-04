#pragma once

#include <foundation/prelude.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include <goop/wrap/daw_json_link.h>

namespace goop {

// NOLINTBEGIN(readability-identifier-naming)

// maximum capacities for buffers on the stack for temporary work
struct CfgCTBufferCapacity {
    std::size_t INIT_VULKAN_INSTANCE_EXTENSIONS;
    std::size_t INIT_VULKAN_SURFACE_FORMATS;
    std::size_t INIT_VULKAN_PHYSICAL_DEVICES;
    std::size_t INIT_VULKAN_PHYSICAL_DEVICE_NAME;
    std::size_t INIT_VULKAN_QUEUE_FAMILY_PROPERTIES;
    std::size_t SHADER_ABSOLUTE_PATH;
};

// memory budgets for heap-allocated arenas and container-type class members
struct CfgCTMemoryBudget {
    std::size_t NAMES_BULK_RESERVED;
    std::size_t NAMES_BULK_HEADROOM;
    std::size_t VULKAN_SCRATCH_BULK_RESERVED;
    std::size_t VULKAN_SCRATCH_BULK_HEADROOM;
    std::size_t VERTICES_BULK_TOTAL;
    std::size_t INDICES_BULK_TOTAL;
    std::size_t SWAPCHAIN_RESOURCES_CAPACITY;
};

// shader configs
struct CfgCTShader {
    const char* SHADERS_DIRECTORY;
    const char* VERTEX_SHADER_FILENAME;
    const char* FRAGMENT_SHADER_FILENAME;
};

// timeouts for various kinds of work
struct CfgCTTimeout {
    std::int32_t SDL_EVENT_MS;
};

// application window configurations
struct CfgCTWindow {
    std::uint32_t WIDTH;
    std::uint32_t HEIGHT;
};

struct ConfigCompileTime {
    CfgCTBufferCapacity BUFFER_CAPACITY;
    CfgCTMemoryBudget MEMORY_BUDGET;
    CfgCTShader SHADER;
    CfgCTTimeout TIMEOUT;
    CfgCTWindow WINDOW;
};

// NOLINTEND(readability-identifier-naming)

struct CfgCTBufferCapacityConstructor {
    constexpr CfgCTBufferCapacity operator()(
        std::size_t init_vulkan_instance_extensions,
        std::size_t init_vulkan_surface_formats,
        std::size_t init_vulkan_physical_devices,
        std::size_t init_vulkan_physical_device_name,
        std::size_t init_vulkan_queue_family_properties,
        std::size_t shader_absolute_path
    ) const {
        return {
            .INIT_VULKAN_INSTANCE_EXTENSIONS = init_vulkan_instance_extensions,
            .INIT_VULKAN_SURFACE_FORMATS = init_vulkan_surface_formats,
            .INIT_VULKAN_PHYSICAL_DEVICES = init_vulkan_physical_devices,
            .INIT_VULKAN_PHYSICAL_DEVICE_NAME = init_vulkan_physical_device_name,
            .INIT_VULKAN_QUEUE_FAMILY_PROPERTIES = init_vulkan_queue_family_properties,
            .SHADER_ABSOLUTE_PATH = pow2(shader_absolute_path),
        };
    }
};

struct CfgCTMemoryBudgetConstructor {
    constexpr CfgCTMemoryBudget operator()(
        std::size_t names_bulk_reserved,
        std::size_t names_bulk_headroom,
        std::size_t vulkan_scratch_bulk_reserved,
        std::size_t vulkan_scratch_bulk_headroom,
        std::size_t vertices_bulk_total,
        std::size_t indices_bulk_total,
        std::size_t swapchain_resources_capacity
    ) const {
        return {
            .NAMES_BULK_RESERVED = pow2(names_bulk_reserved),
            .NAMES_BULK_HEADROOM = pow2(names_bulk_headroom),
            .VULKAN_SCRATCH_BULK_RESERVED = pow2(vulkan_scratch_bulk_reserved),
            .VULKAN_SCRATCH_BULK_HEADROOM = pow2(vulkan_scratch_bulk_headroom),
            .VERTICES_BULK_TOTAL = pow2(vertices_bulk_total),
            .INDICES_BULK_TOTAL = pow2(indices_bulk_total),
            .SWAPCHAIN_RESOURCES_CAPACITY = swapchain_resources_capacity,
        };
    }
};

struct CfgCTShaderConstructor {
    constexpr CfgCTShader operator()(
        std::string_view shaders_directory,
        std::string_view vertex_shader_filename,
        std::string_view fragment_shader_filename
    ) const {
        if(shaders_directory.back() != '\0') {
            die("shaders_directory_path is not properly terminated");
        } else if(vertex_shader_filename.back() != '\0') {
            die("vertex_shader_filename_path is not properly terminated");
        } else if(fragment_shader_filename.back() != '\0') {
            die("fragment_shader_filename_path is not properly terminated");
        }

        // NOLINTBEGIN(bugprone-suspicious-stringview-data-usage)
        return {
            .SHADERS_DIRECTORY = shaders_directory.data(),
            .VERTEX_SHADER_FILENAME = vertex_shader_filename.data(),
            .FRAGMENT_SHADER_FILENAME = fragment_shader_filename.data()
        };
        // NOLINTEND(bugprone-suspicious-stringview-data-usage)
    }
};

} // namespace goop

namespace daw::json {

template<>
struct json_data_contract<goop::CfgCTBufferCapacity> {
    using constructor_t = goop::CfgCTBufferCapacityConstructor;
    using type = json_member_list<
        json_number<"init_vulkan_instance_extensions_size", std::size_t>,
        json_number<"init_vulkan_surface_formats_size", std::size_t>,
        json_number<"init_vulkan_physical_devices_size", std::size_t>,
        json_number<"init_vulkan_physical_device_name_size", std::size_t>,
        json_number<"init_vulkan_queue_family_properties_size", std::size_t>,
        json_number<"shader_absolute_path_pow2", std::size_t>
    >;
};

template<>
struct json_data_contract<goop::CfgCTMemoryBudget> {
    using constructor_t = goop::CfgCTMemoryBudgetConstructor;
    using type = json_member_list<
        json_number<"names_bulk_reserved_pow2", std::size_t>,
        json_number<"names_bulk_headroom_pow2", std::size_t>,
        json_number<"vulkan_scratch_bulk_reserved_pow2", std::size_t>,
        json_number<"vulkan_scratch_bulk_headroom_pow2", std::size_t>,
        json_number<"vertices_bulk_total_pow2", std::size_t>,
        json_number<"indices_bulk_total_pow2", std::size_t>,
        json_number<"swapchain_resources_capacity_size", std::size_t>
    >;
};

template<>
struct json_data_contract<goop::CfgCTShader> {
    using constructor_t = goop::CfgCTShaderConstructor;
    using type = json_member_list<
        json_string_raw<"shaders_directory_path", std::string_view>,
        json_string_raw<"vertex_shader_filename_path", std::string_view>,
        json_string_raw<"fragment_shader_filename_path", std::string_view>
    >;
};

template<>
struct json_data_contract<goop::CfgCTTimeout> {
    using type = json_member_list<
        json_number<"sdl_event_ms_s32", std::int32_t>
    >;
};

template<>
struct json_data_contract<goop::CfgCTWindow> {
    using type = json_member_list<
        json_number<"width_u32", std::uint32_t>,
        json_number<"height_u32", std::uint32_t>
    >;
};

template<>
struct json_data_contract<goop::ConfigCompileTime> {
    using type = json_member_list<
        json_class<"buffer_capacity", goop::CfgCTBufferCapacity>,
        json_class<"memory_budget", goop::CfgCTMemoryBudget>,
        json_class<"shader", goop::CfgCTShader>,
        json_class<"timeout", goop::CfgCTTimeout>,
        json_class<"window", goop::CfgCTWindow>
    >;
};

} // namespace daw::json

namespace goop {

namespace detail {

#ifdef __clang__
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Wc23-extensions"
#endif

inline constexpr auto RAW_CONFIG_EMBEDDED = []() consteval {
    // this is admittedly a bit of an insane way of ensuring path strings are null-terminated.
    // (why? because the OS require it, and the libraries require it in turn)
    //
    // normally you'd just copy the string_view into a new stack buffer and null-terminate that,
    // but this way i just have to add some validation to the parsing, and then it works
    // transparently everywhere in code without any fuss, provided the _path elements
    // in the config have the sentinel `|` that is swapped for a null-termination.
    //
    // in the future i may do some better matching so that `|` isn't a banned character in configs.

    constexpr char RAW_IN[] = {
        #embed <goop-embedded-configs.jsonc> suffix(, 0)
    };
    static_assert(sizeof(RAW_IN) > 1);

    std::array<char, sizeof(RAW_IN)> raw_out{};
    std::ranges::replace_copy(RAW_IN, raw_out.begin(), '|', '\0');

    return raw_out;
}();

#ifdef __clang__
    #pragma clang diagnostic pop
#endif

} // namespace detail

inline constexpr ConfigCompileTime CONFIG_EMBEDDED{daw::json::from_json<ConfigCompileTime>(
    std::string_view{detail::RAW_CONFIG_EMBEDDED},
    daw::json::options::parse_flags<daw::json::options::PolicyCommentTypes::cpp>
)};

} // namespace goop
