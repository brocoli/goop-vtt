#pragma once

#include <cstddef>
#include <cstdint>

#include <volk.h>

namespace goop::app {

struct GfxImage {
    VkFormat format_;
    std::uint32_t width_;
    std::uint32_t height_;
    std::uint32_t channels_;
    std::byte* data_;
};

} // namespace goop::app
