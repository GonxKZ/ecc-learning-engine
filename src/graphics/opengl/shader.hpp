#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/graphics/error.hpp>

#include <glad/gl.h>

#include <string>
#include <string_view>
#include <vector>

namespace ecscope::graphics::opengl {

struct Shader {
    // A block of values that the shader reads from a uniform buffer.
    struct UniformBlock {
        u32 slot;
        usize size;  // in bytes
    };

    GLuint program;
    std::string name;
    // Where it reads from. If one of them is empty, the shader would read zeros
    // and nobody would say anything.
    std::vector<u32> texture_slots;
    std::vector<UniformBlock> uniform_blocks;
};

GraphicsResult<Shader> compile_shader(std::string_view vertex_source, std::string_view fragment_source,
                                      std::string_view name);

}  // namespace ecscope::graphics::opengl
