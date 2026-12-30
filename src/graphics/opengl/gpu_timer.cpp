#include "gpu_timer.hpp"

namespace ecscope::graphics::opengl {

GpuTimer::GpuTimer() {
    GLint bits = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &bits);
    // A driver without this clock answers 0, which is not a measurement.
    is_supported_ = bits > 0;
    glCreateQueries(GL_TIME_ELAPSED, static_cast<GLsizei>(queries_.size()), queries_.data());
}

GpuTimer::~GpuTimer() { glDeleteQueries(static_cast<GLsizei>(queries_.size()), queries_.data()); }

void GpuTimer::begin_frame() {
    if (!is_supported_ || is_measuring_ || waiting_ == queries_.size()) return;
    glBeginQuery(GL_TIME_ELAPSED, queries_[(oldest_ + waiting_) % queries_.size()]);
    is_measuring_ = true;
}

void GpuTimer::end_frame() {
    if (is_measuring_) {
        glEndQuery(GL_TIME_ELAPSED);
        is_measuring_ = false;
        ++waiting_;
    }
    while (waiting_ > 0) {
        GLint has_answer = GL_FALSE;
        glGetQueryObjectiv(queries_[oldest_], GL_QUERY_RESULT_AVAILABLE, &has_answer);
        if (has_answer == GL_FALSE) break;
        GLuint64 nanoseconds = 0;
        glGetQueryObjectui64v(queries_[oldest_], GL_QUERY_RESULT, &nanoseconds);
        milliseconds_ = static_cast<f64>(nanoseconds) / 1e6;
        oldest_ = (oldest_ + 1) % queries_.size();
        --waiting_;
    }
}

}  // namespace ecscope::graphics::opengl
