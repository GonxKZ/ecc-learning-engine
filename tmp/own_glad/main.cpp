#include <glad/gl.h>

#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/renderer2d.hpp>
#include <ecscope/graphics/window.hpp>

#include <iostream>

extern "C" void (*glfwGetProcAddress(const char* name))();

using namespace ecscope::graphics;

int main() {
    const auto window = Window::create({.width = 160, .height = 120, .visible = false}).unwrap();
    const int own = gladLoadGL(glfwGetProcAddress);
    const auto device = Device::create(window).unwrap();
    const auto renderer = Renderer2D::create(device).unwrap();
    device->begin_frame();
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    renderer->begin_camera({});
    renderer->draw_rectangle({0.0f, 0.0f}, {20.0f, 20.0f}, Color::red());
    renderer->end_camera();
    device->end_frame();
    const Image image = device->read_pixels();
    const bool is_right = image.at(80, 60) == Color::red() && image.at(0, 0) == Color::blue();
    std::cout << "Its glad has loaded OpenGL " << GLAD_VERSION_MAJOR(own) << '.' << GLAD_VERSION_MINOR(own)
              << (is_right ? ", and both have drawn\n" : ", and the picture is wrong\n");
    return is_right ? 0 : 1;
}
