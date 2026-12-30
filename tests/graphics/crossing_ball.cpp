// The first program of docs/guides/RENDERING_2D.md. A test runs it, and another
// one compiles it against the installed library.

// [program]
#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/renderer2d.hpp>
#include <ecscope/graphics/window.hpp>

#include <exception>
#include <iostream>
#include <stdexcept>
#include <utility>

using namespace ecscope::graphics;

template <typename T>
T value_of(GraphicsResult<T> result) {
    if (result.is_err()) throw std::runtime_error(result.unwrap_err().message);
    return std::move(result).unwrap();
}

int main() {
    try {
        const auto window = value_of(Window::create({.title = "A ball", .width = 800, .height = 600}));
        const auto device = value_of(Device::create(window));
        const auto renderer = value_of(Renderer2D::create(device));

        // Until the ball has crossed the window or somebody closes it.
        float x = -450;
        while (x < 450 && !window->should_close()) {
            window->poll_events();
            x += 3;

            device->begin_frame();
            device->clear({24, 28, 40});
            renderer->begin_camera({});
            renderer->draw_line({-400, -50}, {400, -50}, {120, 130, 150}, 4);
            renderer->draw_circle({x, 0}, 48, {240, 180, 60});
            renderer->end_camera();
            device->end_frame();

            window->swap_buffers();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
// [/program]
