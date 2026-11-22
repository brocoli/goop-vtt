#version 460

layout(location = 0) in vec3 in_color;
layout(location = 0) out vec4 fragment_color;

void main() {
    fragment_color = vec4(in_color, 1.0);
}
