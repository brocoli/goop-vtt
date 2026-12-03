#pragma once

#include <cstddef>

namespace goop::app {

struct GfxTexture {
	std::size_t image_id_{0};
	std::size_t sampler_id_{0};
};

} // namespace goop::app
