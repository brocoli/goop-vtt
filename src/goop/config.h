#pragma once

#include <foundation/prelude.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include <goop/wrap/daw_json_link.h>

namespace goop {

// maximum capacities for buffers on the stack for temporary work
struct CfgCTBufferCapacity {
    const std::size_t INIT_VULKAN_INSTANCE_EXTENSIONS;
    const std::size_t INIT_VULKAN_SURFACE_FORMATS;
    const std::size_t INIT_VULKAN_PHYSICAL_DEVICES;
    const std::size_t INIT_VULKAN_PHYSICAL_DEVICE_NAME;
    const std::size_t INIT_VULKAN_QUEUE_FAMILY_PROPERTIES;
    const std::size_t SHADER_ABSOLUTE_PATH;
};

// memory budgets for heap-allocated arenas and container-type class members
struct CfgCTMemoryBudget {
    const std::size_t NAMES_BULK_RESERVED;
    const std::size_t NAMES_BULK_HEADROOM;
    const std::size_t VULKAN_SCRATCH_BULK_RESERVED;
    const std::size_t VULKAN_SCRATCH_BULK_HEADROOM;
    const std::size_t VERTICES_BULK_TOTAL;
    const std::size_t INDICES_BULK_TOTAL;
    const std::size_t SWAPCHAIN_RESOURCES_CAPACITY;
};

// shader configs
struct CfgCTShader {
    const char*const SHADERS_DIRECTORY;
    const char*const VERTEX_SHADER_FILENAME;
    const char*const FRAGMENT_SHADER_FILENAME;
};

// timeouts for various kinds of work
struct CfgCTTimeout {
    const std::int32_t SDL_EVENT_MS;
};

// application window configurations
struct CfgCTWindow {
    const std::uint32_t WIDTH;
    const std::uint32_t HEIGHT;
};

struct ConfigCompileTime {
    const CfgCTBufferCapacity BUFFER_CAPACITY;
    const CfgCTMemoryBudget MEMORY_BUDGET;
    const CfgCTShader SHADER;
    const CfgCTTimeout TIMEOUT;
    const CfgCTWindow WINDOW;
};

struct CfgCTBufferCapacityConstructor {
    constexpr CfgCTBufferCapacity operator()(
        const std::size_t init_vulkan_instance_extensions,
        const std::size_t init_vulkan_surface_formats,
        const std::size_t init_vulkan_physical_devices,
        const std::size_t init_vulkan_physical_device_name,
        const std::size_t init_vulkan_queue_family_properties,
        const std::size_t shader_absolute_path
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
        const std::size_t names_bulk_reserved,
        const std::size_t names_bulk_headroom,
        const std::size_t vulkan_scratch_bulk_reserved,
        const std::size_t vulkan_scratch_bulk_headroom,
        const std::size_t vertices_bulk_total,
        const std::size_t indices_bulk_total,
        const std::size_t swapchain_resources_capacity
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
        const std::string_view shaders_directory,
        const std::string_view vertex_shader_filename,
        const std::string_view fragment_shader_filename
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
        json_number<"init_vulkan_instance_extensions_size", const std::size_t>,
        json_number<"init_vulkan_surface_formats_size", const std::size_t>,
        json_number<"init_vulkan_physical_devices_size", const std::size_t>,
        json_number<"init_vulkan_physical_device_name_size", const std::size_t>,
        json_number<"init_vulkan_queue_family_properties_size", const std::size_t>,
        json_number<"shader_absolute_path_pow2", const std::size_t>
    >;
};
template<>
struct json_data_contract<const goop::CfgCTBufferCapacity>
    : json_data_contract<goop::CfgCTBufferCapacity> {};

template<>
struct json_data_contract<goop::CfgCTMemoryBudget> {
    using constructor_t = goop::CfgCTMemoryBudgetConstructor;
    using type = json_member_list<
        json_number<"names_bulk_reserved_pow2", const std::size_t>,
        json_number<"names_bulk_headroom_pow2", const std::size_t>,
        json_number<"vulkan_scratch_bulk_reserved_pow2", const std::size_t>,
        json_number<"vulkan_scratch_bulk_headroom_pow2", const std::size_t>,
        json_number<"vertices_bulk_total_pow2", const std::size_t>,
        json_number<"indices_bulk_total_pow2", const std::size_t>,
        json_number<"swapchain_resources_capacity_size", const std::size_t>
    >;
};
template<>
struct json_data_contract<const goop::CfgCTMemoryBudget>
    : json_data_contract<goop::CfgCTMemoryBudget> {};

template<>
struct json_data_contract<goop::CfgCTShader> {
    using constructor_t = goop::CfgCTShaderConstructor;
    using type = json_member_list<
        json_string_raw<"shaders_directory_path", const std::string_view>,
        json_string_raw<"vertex_shader_filename_path", const std::string_view>,
        json_string_raw<"fragment_shader_filename_path", const std::string_view>
    >;
};
template<>
struct json_data_contract<const goop::CfgCTShader>
    : json_data_contract<goop::CfgCTShader> {};

template<>
struct json_data_contract<goop::CfgCTTimeout> {
    using type = json_member_list<
        json_number<"sdl_event_ms_s32", const std::int32_t>
    >;
};
template<>
struct json_data_contract<const goop::CfgCTTimeout>
    : json_data_contract<goop::CfgCTTimeout> {};

template<>
struct json_data_contract<goop::CfgCTWindow> {
    using type = json_member_list<
        json_number<"width_u32", const std::uint32_t>,
        json_number<"height_u32", const std::uint32_t>
    >;
};
template<>
struct json_data_contract<const goop::CfgCTWindow>
    : json_data_contract<goop::CfgCTWindow> {};

template<>
struct json_data_contract<goop::ConfigCompileTime> {
    using type = json_member_list<
        json_class<"buffer_capacity", const goop::CfgCTBufferCapacity>,
        json_class<"memory_budget", const goop::CfgCTMemoryBudget>,
        json_class<"shader", const goop::CfgCTShader>,
        json_class<"timeout", const goop::CfgCTTimeout>,
        json_class<"window", const goop::CfgCTWindow>
    >;
};
template<>
struct json_data_contract<const goop::ConfigCompileTime>
    : json_data_contract<goop::ConfigCompileTime> {};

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

inline constexpr ConfigCompileTime CONFIG_EMBEDDED{daw::json::from_json<const ConfigCompileTime>(
    std::string_view{detail::RAW_CONFIG_EMBEDDED},
    daw::json::options::parse_flags<daw::json::options::PolicyCommentTypes::cpp>
)};

} // namespace goop
