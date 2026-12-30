#pragma once

// The shader of Renderer2D. Each instance is a shape, and its four vertices are
// the corners of the rectangle that contains it.

#include <string_view>

namespace ecscope::graphics::shaders {

inline constexpr std::string_view shapes_vertex = R"(#version 450 core
layout(location = 0) in vec2 center;
layout(location = 1) in vec2 right;  // from the center to the middle of the right side
layout(location = 2) in vec2 up;     // from the center to the middle of the upper side
layout(location = 3) in vec4 uv;     // of the upper left corner, and of the lower right one
layout(location = 4) in vec4 color;
layout(location = 5) in uint kind;

out vec2 vertex_corner;
out vec2 vertex_uv;
flat out vec4 vertex_color;
flat out uint vertex_kind;

void main() {
    vec2 side = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vertex_corner = side * 2.0 - 1.0;
    vertex_uv = vec2(mix(uv.x, uv.z, side.x), mix(uv.w, uv.y, side.y));
    vertex_color = color;
    vertex_kind = kind;
    gl_Position = vec4(center + vertex_corner.x * right + vertex_corner.y * up, 0.0, 1.0);
}
)";

// The kinds are those of the enumeration Kind, in renderer2d.cpp.
inline constexpr std::string_view shapes_fragment = R"(#version 450 core
in vec2 vertex_corner;
in vec2 vertex_uv;
flat in vec4 vertex_color;
flat in uint vertex_kind;

layout(binding = 0) uniform sampler2D image;

out vec4 color;

void main() {
    color = vertex_color;
    if (vertex_kind == 1) {
        color *= textureLod(image, vertex_uv, 0.0);
    } else if (vertex_kind == 2) {
        // The edge takes a pixel to go from the color to nothing.
        float distance_to_center = length(vertex_corner);
        color.a *= clamp((1.0 - distance_to_center) / fwidth(distance_to_center) + 0.5, 0.0, 1.0);
    }
}
)";

}  // namespace ecscope::graphics::shaders
