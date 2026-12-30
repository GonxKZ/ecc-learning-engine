// Opens a hidden window, draws a red square on it, reads it back and says with
// what it has done it. The tests run it on X11, on Wayland and without a screen.

#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/renderer2d.hpp>
#include <ecscope/graphics/window.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <iostream>
#include <memory>
#include <string_view>

using namespace ecscope::graphics;

namespace {

std::string_view platform_name() {
    switch (glfwGetPlatform()) {
        case GLFW_PLATFORM_X11:
            return "X11";
        case GLFW_PLATFORM_WAYLAND:
            return "Wayland";
        default:
            return "another platform";
    }
}

int fail(const GraphicsError& error) {
    std::cout << "Error: " << error.message << "\nThe program goes on\n";
    return 1;
}

std::ostream& operator<<(std::ostream& stream, Color color) {
    return stream << int{color.r} << ", " << int{color.g} << ", " << int{color.b};
}

}  // namespace

int main() {
    const auto window = Window::create({.visible = false});
    if (window.is_err()) return fail(window.unwrap_err());
    const auto device = Device::create(window.unwrap());
    if (device.is_err()) return fail(device.unwrap_err());
    const auto renderer = Renderer2D::create(device.unwrap());
    if (renderer.is_err()) return fail(renderer.unwrap_err());

    device.unwrap()->begin_frame();
    device.unwrap()->clear(Color::black());
    renderer.unwrap()->begin_camera({});
    renderer.unwrap()->draw_rectangle({0.0f, 0.0f}, {100.0f, 100.0f}, Color::red());
    renderer.unwrap()->end_camera();
    device.unwrap()->end_frame();
    const Image image = device.unwrap()->read_pixels();
    window.unwrap()->swap_buffers();

    const Color center = image.at(image.size.width / 2, image.size.height / 2);
    const Color corner = image.at(0, 0);
    std::cout << "Window: " << platform_name() << ", " << image.size.width << " by " << image.size.height << '\n'
              << "OpenGL: " << device.unwrap()->info().opengl_version << '\n'
              << "Draws: " << device.unwrap()->info().renderer << '\n'
              << "Center: " << center << '\n'
              << "Corner: " << corner << '\n';
    return center == Color::red() && corner == Color::black() ? 0 : 1;
}
