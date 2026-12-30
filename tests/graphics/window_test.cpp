#include <ecscope/graphics/window.hpp>

#include <gtest/gtest.h>

#include "support/drawing_test.hpp"
#include <chrono>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace {

using namespace ecscope::graphics;

using WindowTest = ecscope::tests::DrawingTest;

TEST_F(WindowTest, ItsSizeHasToBePossible) {
    for (const Size size : {Size{0, 100}, Size{100, 0}, Size{40000, 100}, Size{100, 0xFFFFFFFF}}) {
        const auto created = Window::create({.width = size.width, .height = size.height, .visible = false});
        ASSERT_TRUE(created.is_err()) << size.width << " by " << size.height;
        EXPECT_EQ(created.unwrap_err().kind, ErrorKind::InvalidArgument);
    }
}

TEST_F(WindowTest, ItSaysWhenItsCloseButtonIsPressed) {
    EXPECT_FALSE(window()->should_close());
    glfwSetWindowShouldClose(window()->native_handle(), GLFW_TRUE);
    EXPECT_TRUE(window()->should_close());
}

TEST_F(WindowTest, ItsEventsArriveWhenItIsAsked) {
    if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) {
        GTEST_SKIP() << "In Wayland, GLFW does not tell a program about the size that it has asked for";
    }
    static int width_in_the_event = 0;
    glfwSetWindowSizeCallback(window()->native_handle(),
                              [](GLFWwindow*, int width, int) { width_in_the_event = width; });
    glfwSetWindowSize(window()->native_handle(), 200, 100);
    // The answer of X11 takes a moment.
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (width_in_the_event == 0 && std::chrono::steady_clock::now() < limit) window()->poll_events();
    EXPECT_EQ(width_in_the_event, 200);
    EXPECT_EQ(window()->framebuffer_size(), (Size{200, 100}));
}

// A program can use GLFW too, for what the engine does not do.
TEST_F(WindowTest, ClosingItLeavesOpenThoseOfTheProgram) {
    GLFWwindow* const own = glfwCreateWindow(200, 100, "", nullptr, nullptr);
    ASSERT_NE(own, nullptr);
    close();
    int width = 0;
    int height = 0;
    glfwGetWindowSize(own, &width, &height);
    EXPECT_EQ(glfwGetError(nullptr), GLFW_NO_ERROR);
    EXPECT_EQ(width, 200);
    glfwDestroyWindow(own);
}

}  // namespace
