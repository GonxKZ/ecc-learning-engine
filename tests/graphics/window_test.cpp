#include <ecscope/graphics/window.hpp>

#include <gtest/gtest.h>

#include "support/drawing_test.hpp"
#include <memory>
#include <utility>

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

TEST_F(WindowTest, ItIsSeenUnlessItIsHidden) {
    EXPECT_EQ(glfwGetWindowAttrib(window()->native_handle(), GLFW_VISIBLE), GLFW_FALSE);
    const auto created = Window::create({.width = 200, .height = 100});
    ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
    const std::shared_ptr<Window>& shown = created.unwrap();
    const auto is_seen = [&] { return glfwGetWindowAttrib(shown->native_handle(), GLFW_VISIBLE) == GLFW_TRUE; };
    repeat_until(is_seen, [&] { shown->poll_events(); });
    EXPECT_TRUE(is_seen());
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
    repeat_until([] { return width_in_the_event != 0; }, [&] { window()->poll_events(); });
    EXPECT_EQ(width_in_the_event, 200);
    EXPECT_EQ(window()->framebuffer_size(), (Size{200, 100}));
}

// OpenGL has a current window, and Wayland does not show the frame of another.
TEST_F(WindowTest, EachOneShowsItsOwnFrame) {
    auto created = create_window();
    ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
    const std::shared_ptr<Window> other = std::move(created).unwrap();
    for (const auto& each : {window(), other, window()}) {
        each->swap_buffers();
        EXPECT_EQ(glfwGetError(nullptr), GLFW_NO_ERROR);
        EXPECT_EQ(glfwGetCurrentContext(), each->native_handle());
    }
}

// A program can use GLFW too, for what the engine does not do.
TEST_F(WindowTest, ItIsNotLikeTheOnesThatTheProgramAsksGlfwFor) {
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    const auto created = create_window();
    ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
    EXPECT_EQ(glfwGetWindowAttrib(created.unwrap()->native_handle(), GLFW_CLIENT_API), GLFW_OPENGL_API);
}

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
