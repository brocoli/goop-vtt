#pragma once

#include <glm/glm.hpp>

namespace goop::app {

struct GfxVertex {
    glm::vec3 position_;
    glm::vec3 color_;
    glm::vec3 normal_;
    glm::vec2 uv_;
};

} // namespace goop::app
