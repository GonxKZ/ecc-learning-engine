#include <ecscope/graphics/camera.hpp>
#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/window.hpp>

#include <GLFW/glfw3.h>
#include <iostream>

using namespace ecscope::graphics;

int main() {
    const auto window = Window::create({.visible = false}).unwrap();
    const auto device = Device::create(window).unwrap();
    const Camera2D camera{.position = {1000, 500}, .zoom = 2};
    double x = 0;
    double y = 0;
    glfwGetCursorPos(window->native_handle(), &x, &y);
    const Vec2 mouse{static_cast<float>(x), static_cast<float>(y)};
    const Vec2 place = camera.screen_to_world(mouse, device->size());
    std::cout << "The mouse is at " << place.x << ", " << place.y << '\n';
}
