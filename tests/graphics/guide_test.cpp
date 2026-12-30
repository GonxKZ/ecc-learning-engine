// The code of docs/guides/RENDERING_2D.md, except that of its first program,
// which is in crossing_ball.cpp. The parts that are in the guide go between two
// marks with their name, and the rest checks that they do what the guide says.

#include <ecscope/graphics/entities.hpp>
#include <ecscope/graphics/image.hpp>

#define GLFW_INCLUDE_NONE
#include <gtest/gtest.h>

#include "renderer2d_fixture.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace ecscope::graphics;
using ecscope::ecs::Entity;
using ecscope::ecs::Registry;

const std::filesystem::path images = ECSCOPE_IMAGES_DIR;

// The one of the first program.
template <typename T>
T value_of(GraphicsResult<T> result) {
    if (result.is_err()) throw std::runtime_error(result.unwrap_err().message);
    return std::move(result).unwrap();
}

class RenderingGuideTest : public ecscope::tests::Renderer2DFixture {
protected:
    RenderingGuideTest()
        : Renderer2DFixture({640, 360}) {}

    void SetUp() override {
        Renderer2DFixture::SetUp();
        window = Renderer2DFixture::window();
        device = shared_device();
        renderer = shared_renderer();
    }
    void TearDown() override {
        renderer.reset();
        device.reset();
        window.reset();
        Renderer2DFixture::TearDown();
    }

    // The names that they have in the guide.
    std::shared_ptr<Window> window;
    std::shared_ptr<Device> device;
    std::shared_ptr<Renderer2D> renderer;
};

// [velocity]
struct Velocity {
    Vec2 per_second;
};
// [/velocity]

void draw_stars(Renderer2D& renderer, const Camera2D& camera) {
    // [background]
    // The stars are far away, so they move less than the rest.
    renderer.begin_camera({.position = camera.position * 0.25f});
    for (int i = 0; i < 90; ++i) {
        // These two numbers spread them without any order that can be seen.
        const Vec2 place{std::fmod(i * 0.7549f, 1.0f) * 640 - 320, std::fmod(i * 0.5698f, 1.0f) * 360 - 180};
        renderer.draw_circle(place, i % 5 == 0 ? 2.0f : 1.0f, {148, 163, 184});
    }
    renderer.end_camera();
    // [/background]
}

CameraStats draw_world(Renderer2D& renderer, const Registry& world, const Camera2D& camera) {
    // [world]
    renderer.begin_camera(camera);
    renderer.draw_circle({95, 25}, 52, {129, 140, 248, 70}, -1);  // the air, which lets the stars be seen
    renderer.draw_circle({95, 25}, 45, {79, 70, 229}, -1);
    render_entities(renderer, world);
    // Where each thing will be in a second. The last number puts it in front.
    world.for_each<Transform, Velocity>([&](Entity, const Transform& transform, const Velocity& velocity) {
        renderer.draw_line(transform.position, transform.position + velocity.per_second, Color::green(), 0, 1);
    });
    const CameraStats stats = renderer.end_camera();
    // [/world]
    return stats;
}

void draw_fuel(Device& device, Renderer2D& renderer, float fuel) {
    // [interface]
    // This camera never moves, and its units are pixels.
    const Camera2D screen;
    const Transform corner{screen.screen_to_world({20, 20}, device.size())};
    renderer.begin_camera(screen);
    renderer.draw_sprite(corner, {.size = {160, 12}, .color_modulation = {51, 65, 85}, .pivot = {0, 1}});
    renderer.draw_sprite(corner, {.size = {160 * fuel, 12}, .color_modulation = {251, 146, 60}, .pivot = {0, 1}});
    renderer.end_camera();
    // [/interface]
}

// [shader]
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
// [/shader]

// How many pixels do not have the same color. The edge of a circle can change a
// little from one driver to another.
i64 different_pixels(const Image& a, const Image& b) {
    const auto differ = [](u8 x, u8 y) { return std::abs(int{x} - int{y}) > 16; };
    return std::ranges::count_if(std::views::iota(usize{0}, a.pixels.size()), [&](usize i) {
        return differ(a.pixels[i].r, b.pixels[i].r) || differ(a.pixels[i].g, b.pixels[i].g) ||
               differ(a.pixels[i].b, b.pixels[i].b);
    });
}

TEST_F(RenderingGuideTest, ItsPictureIsWhatItsCodeDraws) {
    // [texture]
    // Two pictures of 16 by 16 pixels, one next to the other.
    const Image pictures = value_of(load_png(images / "ship_and_rock.png"));
    const TextureHandle texture = value_of(device->create_texture(pictures));
    const UVRect ship = UVRect::from_pixels(0, 0, 16, 16, pictures.size);
    const UVRect rock = UVRect::from_pixels(16, 0, 16, 16, pictures.size);
    // [/texture]

    // [entities]
    Registry world;
    world.create_entity(Transform{{-80, -25}, 0.4f}, Velocity{{46, 20}},
                        Sprite{.texture = texture, .size = {40, 40}, .uv_rect = ship});
    world.create_entity(Transform{{-15, 50}, 0.9f}, Velocity{{-12, -18}},
                        Sprite{.texture = texture, .size = {24, 24}, .uv_rect = rock});
    world.create_entity(Transform{{45, -45}, 2}, Velocity{{-25, 8}},
                        Sprite{.texture = texture, .size = {44, 44}, .uv_rect = rock});
    world.create_entity(Camera2D{.zoom = 2});
    // [/entities]

    device->begin_frame();
    device->clear({9, 12, 26});
    const Camera2D camera = first_active_camera(world).value_or(Camera2D{});
    draw_stars(*renderer, camera);
    const CameraStats stats = draw_world(*renderer, world, camera);
    draw_fuel(*device, *renderer, 0.7f);
    EXPECT_EQ(device->end_frame().draw_calls, 3u);
    EXPECT_EQ(stats.drawn, 8u);
    EXPECT_EQ(stats.draw_calls, 1u);

    const Image drawn = device->read_pixels();
    const auto saved = load_png(images / "rendering_2d.png");
    if (saved.is_err() || saved.unwrap().size != drawn.size || different_pixels(saved.unwrap(), drawn) > 200) {
        const std::filesystem::path place = std::filesystem::absolute("rendering_2d.png");
        const auto written = save_png(drawn, place);
        ADD_FAILURE() << images / "rendering_2d.png" << " is not what the code of the guide draws. "
                      << (written.is_ok() ? "That is in " + place.string() : written.unwrap_err().message);
    }
}

TEST_F(RenderingGuideTest, ItsCameraArrivesAtTheSamePlaceWithAnyNumberOfFrames) {
    const auto after_a_second = [](int frames) {
        const Vec2 target{100, 50};
        const float seconds = 1.0f / static_cast<float>(frames);
        Camera2D camera;
        for (int i = 0; i < frames; ++i) {
            // [follow]
            // In a second it covers nine tenths of what it lacks.
            const float part = 1.0f - std::pow(0.1f, seconds);
            camera.position += (target - camera.position) * part;
            // [/follow]
        }
        return camera.position;
    };
    for (const int frames : {1, 30, 144}) {
        EXPECT_NEAR(after_a_second(frames).x, 90.0f, 0.01f);
        EXPECT_NEAR(after_a_second(frames).y, 45.0f, 0.01f);
    }
}

TEST_F(RenderingGuideTest, TheMouseIsOverAPlaceOfTheWorld) {
    const Camera2D camera{.position = {1000, 500}, .zoom = 2, .rotation = 0.3f};
    // [mouse]
    double x = 0;
    double y = 0;
    glfwGetCursorPos(window->native_handle(), &x, &y);
    const Vec2 mouse{static_cast<float>(x), static_cast<float>(y)};
    const Vec2 place = camera.screen_to_world(mouse, device->size());
    // [/mouse]
    const Vec2 seen = camera.world_to_screen(place, device->size());
    EXPECT_NEAR(seen.x, mouse.x, 0.01f);
    EXPECT_NEAR(seen.y, mouse.y, 0.01f);
}

TEST_F(RenderingGuideTest, TheTimeOfTheCardArrivesLater) {
    std::optional<double> time;
    // The first frames have none. A thousand are more than any driver keeps.
    for (int frame = 0; frame < 1000 && !time; ++frame) {
        device->begin_frame();
        device->clear(Color::black());
        // [time]
        const FrameStats stats = device->end_frame();
        if (stats.gpu_time_ms) time = *stats.gpu_time_ms;
        // [/time]
        window->swap_buffers();
    }
    EXPECT_GT(time.value_or(0.0), 0.0);
}

TEST_F(RenderingGuideTest, ItsTriangleHasAColorInEachCorner) {
    device->begin_frame();
    device->clear(Color::black());
    // [triangle]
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
    // [/triangle]
    device->end_frame();
    const Image image = device->read_pixels();
    EXPECT_GT(image.at(170, 265).r, 230);
    EXPECT_GT(image.at(469, 265).g, 230);
    EXPECT_GT(image.at(320, 95).b, 230);
    EXPECT_EQ(image.at(0, 0), Color::black());
}

}  // namespace
