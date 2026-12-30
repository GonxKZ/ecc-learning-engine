// Apart from the other tests of the window, because Xlib also calls Window to
// something.

#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/window.hpp>

#include <gtest/gtest.h>

#include "support/drawing_test.hpp"
#include <utility>

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <X11/Xutil.h>

namespace {

namespace graphics = ecscope::graphics;

class WindowOnX11Test : public ecscope::tests::DrawingTest {};

TEST_F(WindowOnX11Test, ItShowsWhatHasBeenDrawnOnIt) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11) {
        GTEST_SKIP() << "Only X11 lets a program look at what its window shows";
    }
    auto created = graphics::Window::create({.width = 40, .height = 30, .debug = true});
    ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
    const auto shown = std::move(created).unwrap();
    const auto device = graphics::Device::create(shown);
    ASSERT_TRUE(device.is_ok()) << device.unwrap_err().message;

    Display* const display = glfwGetX11Display();
    const ::Window id = glfwGetX11Window(shown->native_handle());
    XWindowAttributes attributes;
    ASSERT_NE(XGetWindowAttributes(display, id, &attributes), 0);
    ASSERT_EQ(attributes.map_state, IsViewable);
    const auto color_in_the_middle = [&] {
        XImage* const image = XGetImage(display, id, 20, 15, 1, 1, AllPlanes, ZPixmap);
        const unsigned long color = XGetPixel(image, 0, 0) & 0xFFFFFF;
        XDestroyImage(image);
        return color;
    };
    for (const auto& [color, expected] :
         {std::pair{graphics::Color::red(), 0xFF0000ul}, std::pair{graphics::Color::blue(), 0x0000FFul}}) {
        device.unwrap()->clear(color);
        EXPECT_NE(color_in_the_middle(), expected) << "before it is shown";
        shown->swap_buffers();
        EXPECT_EQ(color_in_the_middle(), expected);
    }
}

}  // namespace
