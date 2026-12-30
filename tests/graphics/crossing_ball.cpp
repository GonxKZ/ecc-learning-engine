// The first program of docs/guides/RENDERING_2D.md. A test runs it, and another
// one compiles it against the installed library.

// [program]
#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/renderer2d.hpp>
#include <ecscope/graphics/window.hpp>

#include <cstdlib>
#include <iostream>
#include <utility>

using namespace ecscope::graphics;

template <typename T>
T or_exit(GraphicsResult<T> result) {
    if (result.is_ok()) return std::move(result).unwrap();
    std::cerr << result.unwrap_err().message << '\n';
    std::exit(EXIT_FAILURE);
}

int main() {
    const auto window = or_exit(Window::create({.title = "A ball", .width = 800, .height = 600}));
    const auto device = or_exit(Device::create(window));
    const auto renderer = or_exit(Renderer2D::create(device));

    // Until the ball has crossed the window or somebody closes it.
    for (float x = -450; x < 450 && !window->should_close(); x += 3) {
        window->poll_events();

        device->begin_frame();
        device->clear({24, 28, 40});
        renderer->begin_camera({});
        renderer->draw_line({-400, -50}, {400, -50}, {120, 130, 150}, 4);
        renderer->draw_circle({x, 0}, 48, {240, 180, 60});
        renderer->end_camera();
        device->end_frame();

        window->swap_buffers();
    }
}
// [/program]
