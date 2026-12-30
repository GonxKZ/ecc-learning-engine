# 4. Draw with OpenGL 4.5 only, on a window of GLFW

Accepted on 30 December 2026.

## Context

The repository had one engine for OpenGL and another for Vulkan, behind an interface and a factory that chose between them. The factory always chose Vulkan, which was not written. The one for OpenGL could not be linked, and once that was repaired by hand it ignored the depth test, painted in black the colors stored in four bytes and could not draw lines or points. Above them, the 2D drawing counted its calls and painted nothing.

Somebody who wants to see their entities needs a window, rectangles, circles and lines. That has to work on the computers where the engine compiles, and in CI, where there is no graphics card and no screen.

## Decision

- **There is one engine, `graphics::Device`, and it uses OpenGL 4.5.** It is a class and not an interface, because there is nothing to choose. Version 4.5 is the first one that lets a program change a buffer or a texture without binding it before, so the class has less state to keep. Mesa has it also when it draws with the processor, which is how the tests run.
- **The window is made with GLFW 3.5.1**, compiled with the project into a static library. In Linux it uses Wayland or X11, whichever there is when the program starts.
- **The functions of OpenGL are loaded with a header that glad 2.0.8 wrote**, stored in `third_party/glad`. It only has those of OpenGL 4.5, without extensions, and asks GLFW for each address, so it does not matter which system the window belongs to.
- **The module is off by default.** With `ECSCOPE_ENABLE_GRAPHICS=OFF` nothing looks for a graphics library, and the rest of the engine is built and tested in the same way.
- **The tests draw on a hidden window and read its pixels**, with Mesa on a screen that nobody sees. A test that needs a screen and does not have one is skipped and says so. In CI, `ECSCOPE_REQUIRE_DISPLAY=1` makes it fail.

## What was discarded

- **Vulkan.** What there was could not open a window. An engine for it is far more code, and drawing a few thousand sprites does not need it.
- **macOS.** Its newest profile is OpenGL 4.1, and Apple [marked OpenGL as deprecated in macOS 10.14](https://developer.apple.com/library/archive/documentation/GraphicsImaging/Conceptual/OpenGL-MacProgGuide/opengl_intro/opengl_intro.html). Staying at 4.1 because of it would mean keeping by hand the state that 4.5 does not need. There, `Window::create()` returns an error, and the rest of the engine does not depend on this module.
- **SDL2 for the window.** The two older copies of the 2D drawing used it. It also has sound, threads and files, which the engine does not take from it. The panels of the engine already use GLFW, and Dear ImGui works with both.
- **GLEW to load the functions.** The previous engine used it. Its version 2.2, the one in Ubuntu 24.04, asks for a screen of X11. When GLFW chose Wayland, `glewInit()` failed and nothing could be drawn.
- **Running glad while the project is built.** It would ask everybody for Python and one more package, to write again a file that does not change.

## Consequences

- To build the module, Ubuntu needs the packages of X11 and Wayland that are in `scripts/ubuntu-packages.txt`. GLFW only takes their headers from there. It loads the libraries when the program starts, so the same program works where one of the two is missing.
- The static library of GLFW is installed next to `libecscope_graphics.a`, because whoever links to `ECScope::graphics` needs it too.
- Nobody has tried the module in Windows yet.
- A function of a newer OpenGL, or of an extension, means writing `third_party/glad` again. `cmake/dependencies/glad.cmake` has the command.
