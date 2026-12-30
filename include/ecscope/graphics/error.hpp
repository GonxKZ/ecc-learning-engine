#pragma once

#include <ecscope/core/result.hpp>
#include <ecscope/core/types.hpp>

#include <string>

namespace ecscope::graphics {

enum class ErrorKind : u8 {
    NoDisplay,          // there is no screen where a window can be opened
    UnsupportedOpenGL,  // the driver does not have OpenGL 4.5
    InvalidArgument,
    InvalidShader,
    InvalidImage,
    FileAccess,
    OutOfMemory,
};

struct GraphicsError {
    ErrorKind kind;
    std::string message;  // a sentence for whoever runs the program
};

template <typename T>
using GraphicsResult = core::Result<T, GraphicsError>;

}  // namespace ecscope::graphics
