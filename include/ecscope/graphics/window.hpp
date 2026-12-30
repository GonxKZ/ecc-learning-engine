#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/graphics/error.hpp>
#include <ecscope/graphics/size.hpp>

#include <memory>
#include <string>

struct GLFWwindow;

namespace ecscope::graphics {

struct WindowConfig {
    std::string title{"ECScope"};
    u32 width{1280};
    u32 height{720};
    bool visible{true};  // a hidden window can also be drawn on and read
    bool vsync{true};    // swap_buffers() waits for the screen
    bool debug{false};   // asks the driver to explain what it is asked to do wrong
};

// A window with an OpenGL 4.5 context, in X11 or in Wayland. Nobody has tried it
// in Windows. GLFW only lets the main thread use it.
class Window {
public:
    static GraphicsResult<std::shared_ptr<Window>> create(const WindowConfig& config = {});
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Whether its close button has been pressed.
    bool should_close() const;

    // Attends to the system: without this the window does not answer.
    void poll_events();

    // Shows what has been drawn since the last time.
    void swap_buffers();

    // What there is to draw on. It is not the size that was asked for if the
    // window has been resized or if the screen is scaled.
    Size framebuffer_size() const;

    // For what this class does not have, such as the keyboard and the mouse.
    GLFWwindow* native_handle() const { return handle_; }

private:
    explicit Window(GLFWwindow* handle)
        : handle_(handle) {}

    GLFWwindow* handle_;
};

}  // namespace ecscope::graphics
