#pragma once

#include <ecscope/core/types.hpp>

#include <glad/gl.h>

#include <array>
#include <optional>

namespace ecscope::graphics::opengl {

// Asks OpenGL how long the graphics card takes with each frame. The card works
// behind the program and answers some frames later. Waiting for it would stop
// both, so there are several questions in the air and the answers are picked up
// when they arrive.
class GpuTimer {
public:
    GpuTimer();
    ~GpuTimer();
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    void begin_frame();
    void end_frame();

    // That of the last frame with an answer.
    std::optional<f64> milliseconds() const { return milliseconds_; }

private:
    bool is_supported_;
    bool is_measuring_{false};
    std::array<GLuint, 4> queries_{};
    usize oldest_{0};
    usize waiting_{0};  // how many of them have no answer yet, starting with the oldest
    std::optional<f64> milliseconds_;
};

}  // namespace ecscope::graphics::opengl
