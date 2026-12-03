#pragma once

#include <volk.h>

#include <cstddef>
#include <cstdint>

namespace goop::app {

struct GfxImage {
    VkFormat format_;
    std::uint32_t width_;
    std::uint32_t height_;
    std::size_t channels_;
    std::byte* data_;
};

} // namespace goop::app
