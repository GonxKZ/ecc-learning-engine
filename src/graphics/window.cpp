#include <ecscope/graphics/window.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <format>
#include <utility>

namespace ecscope::graphics {

namespace {

// Why the last call to GLFW has failed.
std::string glfw_reason() {
    const char* description = nullptr;
    glfwGetError(&description);
    return description ? description : "GLFW gives no reason";
}

}  // namespace

GraphicsResult<std::shared_ptr<Window>> Window::create(const WindowConfig& config) {
    using Result = GraphicsResult<std::shared_ptr<Window>>;

    // X11 has 16 bits for each size.
    constexpr u32 largest = 32767;
    if (config.width == 0 || config.height == 0 || config.width > largest || config.height > largest) {
        return Result::Err(
            {ErrorKind::InvalidArgument, std::format("A window cannot be {} by {} pixels: each size goes from 1 to {}",
                                                     config.width, config.height, largest)});
    }

    // The first window starts GLFW, and it is not ended until the program does.
    // Ending it with the last window would also close those that the program has
    // opened with GLFW on its own. And each start loads the libraries of X11
    // and of the driver again, which lose the memory that they had.
    if (!glfwInit()) {
        return Result::Err({ErrorKind::NoDisplay, std::format("There is no screen to open a window on ({}). In Linux, "
                                                              "DISPLAY or WAYLAND_DISPLAY say which one to use",
                                                              glfw_reason())});
    }

    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_CONTEXT_DEBUG, config.debug ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE, config.visible ? GLFW_TRUE : GLFW_FALSE);
    GLFWwindow* const handle = glfwCreateWindow(static_cast<int>(config.width), static_cast<int>(config.height),
                                                config.title.c_str(), nullptr, nullptr);
    if (!handle) {
        return Result::Err({ErrorKind::UnsupportedOpenGL,
                            std::format("The driver has not given a window with OpenGL 4.5 ({})", glfw_reason())});
    }

    glfwMakeContextCurrent(handle);
    glfwSwapInterval(config.vsync ? 1 : 0);
    return Result::Ok(std::shared_ptr<Window>(new Window(handle)));
}

Window::~Window() { glfwDestroyWindow(handle_); }

bool Window::should_close() const { return glfwWindowShouldClose(handle_) == GLFW_TRUE; }

void Window::poll_events() { glfwPollEvents(); }

void Window::swap_buffers() {
    // In Wayland it has to be the current one.
    if (glfwGetCurrentContext() != handle_) glfwMakeContextCurrent(handle_);
    glfwSwapBuffers(handle_);
}

Size Window::framebuffer_size() const {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(handle_, &width, &height);
    return {static_cast<u32>(std::max(width, 0)), static_cast<u32>(std::max(height, 0))};
}

}  // namespace ecscope::graphics
