#pragma once

#include <glad/gl.h>

namespace ecscope::tests {

// How many objects OpenGL has in the current window, whoever has created them.
// It gives each kind the numbers from 1, and the tests do not get to 1,000.
inline int count_opengl_objects() {
    int count = 0;
    for (GLuint name = 1; name < 1000; ++name) {
        for (const auto exists : {glIsBuffer, glIsTexture, glIsProgram, glIsShader, glIsVertexArray, glIsQuery}) {
            count += exists(name) == GL_TRUE ? 1 : 0;
        }
    }
    return count;
}

}  // namespace ecscope::tests
