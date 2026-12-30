# Drawing in 2D with ECScope

`ECScope::graphics` opens a window and paints rectangles, images, circles and lines on it with OpenGL 4.5. This guide explains how to use it and why it works this way.

Its code is in [a small program](../../tests/graphics/crossing_ball.cpp) and in [one test file](../../tests/graphics/guide_test.cpp), which are compiled and run with every change. The second one also draws this picture and compares it with the one of this page:

![A ship and two rocks in space, with a violet planet behind them and a bar of fuel in the corner. A green line goes out of each thing that moves](../images/graphics/rendering_2d.png)

## What works today

| Part | State |
|---|---|
| Window | Works in X11 and in Wayland. Nobody has tried Windows yet |
| Rectangles, images, circles and lines | Work, with rotation, transparency and depth |
| Image files | PNG, of any kind |
| Camera | Position, zoom and rotation, and several cameras in each frame |
| Entities | One function draws those that have a `Transform` and a `Sprite` |
| Shaders and buffers of your own | Work |

And this is what it cannot do:

- **Run on macOS**, which has OpenGL 4.1 at most. [This decision](../decisions/0004-opengl-only.md) explains why it stays out.
- **Write text.**
- **Read the keyboard and the mouse.** The window gives access to that of GLFW, which does.
- **Use a part of the window**, for a split screen or a map in a corner. A camera takes the whole window.
- **Draw on a texture** and use it later. Blur, shadows and other effects over the whole picture need it.
- **Shrink an image well.** The textures do not have smaller copies, called mipmaps. An image that is seen much smaller than it is loses some of its pixels, and they flicker when it moves.
- **Put several images together in one**, animate them or make particles. The program does it: an animation is a `uv_rect` that changes, and a particle is one more sprite.

## Compile it

The library is off by default. In Ubuntu it needs the packages of the [README](../../README.md), and CMake downloads GLFW and `stb_image`:

```sh
cmake --preset release -DECSCOPE_ENABLE_GRAPHICS=ON
cmake --build --preset release
./build/release/bin/ecscope_crossing_ball
```

The last one is the program of the next section. A project that uses the installed engine links to `ECScope::graphics`.

## The first program

A ball crosses the window from left to right:

<!-- snippet: tests/graphics/crossing_ball.cpp#program -->
```cpp
#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/renderer2d.hpp>
#include <ecscope/graphics/window.hpp>

#include <exception>
#include <iostream>
#include <stdexcept>
#include <utility>

using namespace ecscope::graphics;

template <typename T>
T value_of(GraphicsResult<T> result) {
    if (result.is_err()) throw std::runtime_error(result.unwrap_err().message);
    return std::move(result).unwrap();
}

int main() {
    try {
        const auto window = value_of(Window::create({.title = "A ball", .width = 800, .height = 600}));
        const auto device = value_of(Device::create(window));
        const auto renderer = value_of(Renderer2D::create(device));

        // Until the ball has crossed the window or somebody closes it.
        float x = -450;
        while (x < 450 && !window->should_close()) {
            window->poll_events();
            x += 3;

            device->begin_frame();
            device->clear({24, 28, 40});
            renderer->begin_camera({});
            renderer->draw_line({-400, -50}, {400, -50}, {120, 130, 150}, 4);
            renderer->draw_circle({x, 0}, 48, {240, 180, 60});
            renderer->end_camera();
            device->end_frame();

            window->swap_buffers();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
```

There are three objects. The `Window` belongs to the system. The `Device` is OpenGL in that window: it creates textures, buffers and shaders, and draws with them. The `Renderer2D` knows about shapes and cameras, and uses the device.

What can fail for a reason that the program does not know returns a `GraphicsResult`, which has either the value or an error with a sentence that explains it. Here `value_of()` turns it into an exception, and the program writes the sentence and ends.

Each frame starts with an empty window, because what was drawn before is not kept. `swap_buffers()` shows the new picture when it is complete, and waits for the screen, so the ball goes faster in a screen that shows more frames per second. To go at the same speed in all of them, a program measures the time between two frames and multiplies by it.

## The world and the window

The places that a program gives are those of its world, which has the units that it likes, with x to the right and y upwards. A `Camera2D` says how that world is seen:

| Field | What it says |
|---|---|
| `position` | What place of the world is in the middle of the window |
| `zoom` | How many pixels a unit of the world has |
| `rotation` | How much the camera is turned, in radians and counter-clockwise |

A camera without changes has its origin in the middle of the window, and each unit is a pixel. That is the one of the ball.

`world_to_screen()` says in what pixel a place is seen, and `screen_to_world()` does the opposite. In the window, the pixels are counted from the upper left corner and y goes down. With them, a program finds what there is under the mouse:

<!-- snippet: tests/graphics/guide_test.cpp#mouse -->
```cpp
double x = 0;
double y = 0;
glfwGetCursorPos(window->native_handle(), &x, &y);
const Vec2 mouse{static_cast<float>(x), static_cast<float>(y)};
const Vec2 place = camera.screen_to_world(mouse, device->size());
```

In X11 and Windows, GLFW gives the mouse in pixels. In Wayland, if the screen is scaled, each of its units has several, and dividing `framebuffer_size()` by what `glfwGetWindowSize()` returns says how many.

Moving the camera is changing its position. If it follows something, it looks better when it arrives little by little. This gives the same movement with any number of frames per second:

<!-- snippet: tests/graphics/guide_test.cpp#follow -->
```cpp
// In a second it covers nine tenths of what it lacks.
const float part = 1.0f - std::pow(0.1f, seconds);
camera.position += (target - camera.position) * part;
```

## Images

An image goes from the file to the memory of the graphics card, and there it is a texture:

<!-- snippet: tests/graphics/guide_test.cpp#texture -->
```cpp
// Two pictures of 16 by 16 pixels, one next to the other.
const Image pictures = value_of(load_png(images / "ship_and_rock.png"));
const TextureHandle texture = value_of(device->create_texture(pictures));
const UVRect ship = UVRect::from_pixels(0, 0, 16, 16, pictures.size);
const UVRect rock = UVRect::from_pixels(16, 0, 16, 16, pictures.size);
```

A `UVRect` is a part of a texture. OpenGL does not count it in pixels but from 0 to 1, whatever the size of the image, and `from_pixels()` makes the division.

When an image is seen larger than it is, `Filter::Nearest` keeps its pixels as squares, which is what this ship needs. `Filter::Linear` mixes the ones that are next to each other, which is better for a photograph. It is the second argument of `create_texture()`.

A `TextureHandle` is a number, and any component can keep it. The texture exists until the program calls `destroy_texture()` or the device goes away, although nobody uses it for a long time. Its number is never given to another one, so a sprite with a texture that no longer exists is not drawn, and the log says so.

## Entities

In the world of the picture, everything that moves is an entity. `Transform` says where it is, with its rotation and its scale, and `Sprite` says what it looks like. The third component belongs to the program:

<!-- snippet: tests/graphics/guide_test.cpp#velocity -->
```cpp
struct Velocity {
    Vec2 per_second;
};
```

<!-- snippet: tests/graphics/guide_test.cpp#entities -->
```cpp
Registry world;
world.create_entity(Transform{{-80, -25}, 0.4f}, Velocity{{46, 20}},
                    Sprite{.texture = texture, .size = {40, 40}, .uv_rect = ship});
world.create_entity(Transform{{-15, 50}, 0.9f}, Velocity{{-12, -18}},
                    Sprite{.texture = texture, .size = {24, 24}, .uv_rect = rock});
world.create_entity(Transform{{45, -45}, 2}, Velocity{{-25, 8}},
                    Sprite{.texture = texture, .size = {44, 44}, .uv_rect = rock});
world.create_entity(Camera2D{.zoom = 2});
```

The camera is one more entity. `first_active_camera()` gives the one with the lowest index among those that have `active` set, or nothing if there is none.

`render_entities()` draws all those that have a `Transform` and a `Sprite`, in the same way as the other shapes. Here there is a planet behind them and some lines in front:

<!-- snippet: tests/graphics/guide_test.cpp#world -->
```cpp
renderer.begin_camera(camera);
renderer.draw_circle({95, 25}, 52, {129, 140, 248, 70}, -1);  // the air, which lets the stars be seen
renderer.draw_circle({95, 25}, 45, {79, 70, 229}, -1);
render_entities(renderer, world);
// Where each thing will be in a second. The last number puts it in front.
world.for_each<Transform, Velocity>([&](Entity, const Transform& transform, const Velocity& velocity) {
    renderer.draw_line(transform.position, transform.position + velocity.per_second, Color::green(), 0, 1);
});
const CameraStats stats = renderer.end_camera();
```

Those lines are not part of the game. Drawing what a program thinks, such as a velocity, the edge of a body or the path that an enemy has chosen, is a quick way of finding what is wrong with it. A line without thickness has one pixel with any zoom.

A `Sprite` has more fields, all with a value by default:

| Field | What it does |
|---|---|
| `color_modulation` | Multiplies the colors of the texture. White leaves them as they are, and its opacity is that of the whole sprite. Without a texture, it is the color of the rectangle |
| `pivot` | Which part of the sprite is at its position and does not move when it turns. It is the middle by default, 0, 0 is the lower left corner and 1, 1 the upper right one |
| `flip_horizontal`, `flip_vertical` | Show it as in a mirror |
| `visible` | Keeps the entity without drawing it |

## Several cameras in a frame

What each camera draws goes over what the previous one drew. The picture has three.

The first one is for the stars. It moves four times less than that of the world, and that is enough for them to look far away:

<!-- snippet: tests/graphics/guide_test.cpp#background -->
```cpp
// The stars are far away, so they move less than the rest.
renderer.begin_camera({.position = camera.position * 0.25f});
for (int i = 0; i < 90; ++i) {
    // These two numbers spread them without any order that can be seen.
    const Vec2 place{std::fmod(i * 0.7549f, 1.0f) * 640 - 320, std::fmod(i * 0.5698f, 1.0f) * 360 - 180};
    renderer.draw_circle(place, i % 5 == 0 ? 2.0f : 1.0f, {148, 163, 184});
}
renderer.end_camera();
```

The second one is that of the world, and the last one draws the fuel. It never moves, so the bar is always in the same corner:

<!-- snippet: tests/graphics/guide_test.cpp#interface -->
```cpp
// This camera never moves, and its units are pixels.
const Camera2D screen;
const Transform corner{screen.screen_to_world({20, 20}, device.size())};
renderer.begin_camera(screen);
renderer.draw_sprite(corner, {.size = {160, 12}, .color_modulation = {51, 65, 85}, .pivot = {0, 1}});
renderer.draw_sprite(corner, {.size = {160 * fuel, 12}, .color_modulation = {251, 146, 60}, .pivot = {0, 1}});
renderer.end_camera();
```

## What is in front

With two things in the same place, the one with the larger `z_order` is in front. With the same number, it is the one that was asked for later. Among entities it is the one with the higher index, so two that overlap do not change places when others are created or destroyed.

A graphics card can decide this on its own with a depth for each pixel, and that is how 3D is drawn. It does not work with transparency: a half transparent pixel needs the color of what is behind, which has to be there already. In 2D almost every image has transparent edges, so the renderer sorts the shapes and draws from back to front.

## Batches

A call to OpenGL costs the processor about the same if it draws one square or ten thousand. If each sprite needs its own, the processor spends the frame making calls. That is why nothing is drawn until `end_camera()`, which sends the shapes together, in batches.

The shapes of a batch are drawn with the same texture. After sorting them by depth, the renderer goes through them, and starts another batch when it finds one with a different texture. What has no texture fits in any batch. In the picture, the planet, the ship, the rocks and the lines are one call, because the ship and the rock are in the same image. [The tests](../../tests/graphics/renderer2d_test.cpp) draw 10,000 sprites with one call, and check that the picture is the one that they give one by one.

The number of batches depends on the program:

- **Put the images that are seen together in the same file**, as those of the ship and the rock. It is called an atlas. With `Filter::Linear`, leave some empty pixels between them, or the edge of one will have the color of the next.
- **Do not alternate textures in depth.** The depth goes first, so ten trees and ten houses with depths 1, 2, 3 and so on, in turns, are twenty batches.
- **With the same depth, ask first for all those of one texture and then for the others.**

What the camera does not see does not go to the graphics card. `end_camera()` says how many shapes were asked for, how many were drawn and with how many calls, which is how a program finds out if its batches are good.

## How long a frame takes

`end_frame()` gives the number of calls and the time of the graphics card:

<!-- snippet: tests/graphics/guide_test.cpp#time -->
```cpp
const FrameStats stats = device->end_frame();
if (stats.gpu_time_ms) time = *stats.gpu_time_ms;
```

That time is measured by OpenGL. The card works behind the program, and asking it for the answer now would make the program wait. So the device picks up the answer some frames later, and until the first one arrives there is no time.

Measuring how long the program takes to call `draw()` says something else: how long it takes to ask for a drawing, not to do it.

## Your own shaders

`Device` is below `Renderer2D` and can be used without it. A shader is a program for the graphics card, in two parts. The first one says where each vertex goes, and the second one gives each pixel its color:

<!-- snippet: tests/graphics/guide_test.cpp#shader -->
```cpp
constexpr std::string_view vertex_source = R"(#version 450 core
layout(location = 0) in vec2 place;
layout(location = 1) in vec4 color;
out vec4 vertex_color;
void main() {
    vertex_color = color;
    gl_Position = vec4(place, 0.0, 1.0);
}
)";

constexpr std::string_view fragment_source = R"(#version 450 core
in vec4 vertex_color;
out vec4 color;
void main() { color = vertex_color; }
)";
```

A buffer has the vertices, and a layout says what their bytes are:

<!-- snippet: tests/graphics/guide_test.cpp#triangle -->
```cpp
struct Vertex {
    float x, y;
    Color color;
};
const std::array triangle{Vertex{-0.5f, -0.5f, Color::red()}, Vertex{0.5f, -0.5f, Color::green()},
                          Vertex{0.0f, 0.5f, Color::blue()}};
const BufferHandle vertices =
    value_of(device->create_buffer({.size = sizeof(triangle)}, std::as_bytes(std::span(triangle))));

const ShaderHandle shader = value_of(device->create_shader(vertex_source, fragment_source, "triangle"));

device->set_shader(shader);
device->set_vertex_layout({{.stride = sizeof(Vertex),
                            .attributes = {{0, VertexFormat::Float2, offsetof(Vertex, x)},
                                           {1, VertexFormat::Color, offsetof(Vertex, color)}}}});
device->set_vertex_buffer(0, vertices);
device->draw({.vertex_count = 3});
```

The card mixes the three colors along the triangle. The places are those of OpenGL, from -1 to 1 in the window, because there is no camera that translates them.

Both can take turns in the same frame, one after the other. `end_camera()` leaves in the device the shader, the buffer and the texture of the renderer, so a drawing of your own has to set all of its own again.

## When something goes wrong

- **Creating something** returns a `GraphicsResult`. The errors are of the kind that a player can have: there is no screen, the driver does not have OpenGL 4.5, a file is not a PNG or is cut short.
- **Drawing** returns nothing. If a texture no longer exists or a buffer is missing, that drawing is left out and there is a line in the log that says why. Nobody checks that the layout has all that the shader reads, nor that a buffer has as many vertices as `draw()` is asked for.
- **OpenGL itself** says little when it gets something wrong. With `WindowConfig::debug`, the driver explains it, and the device writes it in the log. The tests are run in this way, and fail if something appears there.

## Without a screen

A window with `visible` set to `false` is not seen and can be drawn on. `read_pixels()` gives what has been drawn as an `Image`, and `save_png()` writes it in a file.

There has to be a screen even so, because in Linux it is X11 or Wayland who gives the window. In a server, [`with_display.sh`](../../tests/support/with_display.sh) starts one that nobody sees and that goes away with the program:

```sh
tests/support/with_display.sh x11 ./build/release/bin/ecscope_crossing_ball
```

Without any of this, `Window::create()` returns an error of the kind `NoDisplay`, and the program can go on without drawing.
