#include <ecscope/core/log.hpp>

#include "messages.hpp"
#include <glad/gl.h>
#include <string_view>

namespace ecscope::graphics::opengl {

namespace {

void GLAD_API_PTR log_message(GLenum, GLenum type, GLuint, GLenum, GLsizei length, const GLchar* message, const void*) {
    const std::string_view text(message, static_cast<usize>(length));
    if (type == GL_DEBUG_TYPE_ERROR || type == GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR) {
        LOG_ERROR("OpenGL: {}", text);
    } else {
        LOG_WARN("OpenGL: {}", text);
    }
}

}  // namespace

void log_driver_messages() {
    GLint flags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    if ((flags & GL_CONTEXT_FLAG_DEBUG_BIT) == 0) return;

    // During the call that causes the message, so that a debugger stops there.
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(log_message, nullptr);
    // These tell how the driver works, not that something is wrong.
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0, nullptr, GL_FALSE);
    // What the compiler says is already in the error of create_shader().
    glDebugMessageControl(GL_DEBUG_SOURCE_SHADER_COMPILER, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_FALSE);
}

}  // namespace ecscope::graphics::opengl
