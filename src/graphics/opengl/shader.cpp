#include "shader.hpp"
#include <array>
#include <format>
#include <utility>

namespace ecscope::graphics::opengl {

namespace {

// One of the two parts of a shader, until they are joined in a program.
class Stage {
public:
    Stage(GLenum type, std::string_view source)
        : shader_(glCreateShader(type)) {
        const GLchar* const text = source.data();
        const auto length = static_cast<GLint>(source.size());
        glShaderSource(shader_, 1, &text, &length);
        glCompileShader(shader_);
    }
    ~Stage() { glDeleteShader(shader_); }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    GLuint id() const { return shader_; }

    bool is_compiled() const {
        GLint compiled = GL_FALSE;
        glGetShaderiv(shader_, GL_COMPILE_STATUS, &compiled);
        return compiled == GL_TRUE;
    }

    std::string errors() const {
        GLint length = 0;
        glGetShaderiv(shader_, GL_INFO_LOG_LENGTH, &length);
        std::string text(static_cast<usize>(length), '\0');
        glGetShaderInfoLog(shader_, length, &length, text.data());
        text.resize(static_cast<usize>(length));
        return text;
    }

private:
    GLuint shader_;
};

std::string link_errors(GLuint program) {
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    std::string text(static_cast<usize>(length), '\0');
    glGetProgramInfoLog(program, length, &length, text.data());
    text.resize(static_cast<usize>(length));
    return text;
}

// How many textures or blocks the program uses.
GLuint count(GLuint program, GLenum kind) {
    GLint number = 0;
    glGetProgramInterfaceiv(program, kind, GL_ACTIVE_RESOURCES, &number);
    return static_cast<GLuint>(number);
}

std::vector<u32> texture_slots(GLuint program) {
    std::vector<u32> slots;
    for (GLuint i = 0; i < count(program, GL_UNIFORM); ++i) {
        constexpr std::array<GLenum, 3> asked{GL_TYPE, GL_LOCATION, GL_ARRAY_SIZE};
        std::array<GLint, 3> answer{};
        glGetProgramResourceiv(program, GL_UNIFORM, i, 3, asked.data(), 3, nullptr, answer.data());
        const auto [type, location, size] = answer;
        if (type != GL_SAMPLER_2D) continue;
        for (GLint element = 0; element < size; ++element) {
            GLint slot = 0;
            glGetUniformiv(program, location + element, &slot);
            slots.push_back(static_cast<u32>(slot));
        }
    }
    return slots;
}

std::vector<Shader::UniformBlock> uniform_blocks(GLuint program) {
    std::vector<Shader::UniformBlock> blocks;
    for (GLuint i = 0; i < count(program, GL_UNIFORM_BLOCK); ++i) {
        constexpr std::array<GLenum, 2> asked{GL_BUFFER_BINDING, GL_BUFFER_DATA_SIZE};
        std::array<GLint, 2> answer{};
        glGetProgramResourceiv(program, GL_UNIFORM_BLOCK, i, 2, asked.data(), 2, nullptr, answer.data());
        blocks.push_back({.slot = static_cast<u32>(answer[0]), .size = static_cast<usize>(answer[1])});
    }
    return blocks;
}

}  // namespace

GraphicsResult<Shader> compile_shader(std::string_view vertex_source, std::string_view fragment_source,
                                      std::string_view name) {
    const auto error = [](std::string message) {
        return GraphicsResult<Shader>::Err({ErrorKind::InvalidShader, std::move(message)});
    };

    const Stage vertex(GL_VERTEX_SHADER, vertex_source);
    if (!vertex.is_compiled()) {
        return error(std::format("The vertex part of the shader '{}' does not compile:\n{}", name, vertex.errors()));
    }
    const Stage fragment(GL_FRAGMENT_SHADER, fragment_source);
    if (!fragment.is_compiled()) {
        return error(
            std::format("The fragment part of the shader '{}' does not compile:\n{}", name, fragment.errors()));
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex.id());
    glAttachShader(program, fragment.id());
    glLinkProgram(program);
    // Otherwise they would live as long as the program.
    glDetachShader(program, vertex.id());
    glDetachShader(program, fragment.id());

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
        std::string message =
            std::format("The two parts of the shader '{}' do not fit:\n{}", name, link_errors(program));
        glDeleteProgram(program);
        return error(std::move(message));
    }
    return GraphicsResult<Shader>::Ok({.program = program,
                                       .name = std::string(name),
                                       .texture_slots = texture_slots(program),
                                       .uniform_blocks = uniform_blocks(program)});
}

}  // namespace ecscope::graphics::opengl
