#include <ecscope/graphics/device.hpp>

#include <gtest/gtest.h>

#include "opengl_objects.hpp"
#include "support/drawing_test.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <glad/gl.h>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace {

using namespace ecscope::graphics;

struct Vertex {
    f32 x, y, z;
    std::array<f32, 4> color;
};

constexpr std::array<f32, 4> red{1.0f, 0.0f, 0.0f, 1.0f};
constexpr std::array<f32, 4> green{0.0f, 1.0f, 0.0f, 1.0f};
constexpr std::array<f32, 4> blue{0.0f, 0.0f, 1.0f, 1.0f};

VertexLayout layout_of_vertex() {
    return {{.stride = sizeof(Vertex),
             .attributes = {{.location = 0, .format = VertexFormat::Float3, .offset = 0},
                            {.location = 1, .format = VertexFormat::Float4, .offset = offsetof(Vertex, color)}}}};
}

constexpr std::string_view vertex_source = R"(#version 450 core
    layout(location = 0) in vec3 position;
    layout(location = 1) in vec4 color;
    out vec4 vertex_color;
    void main() {
        gl_Position = vec4(position, 1.0);
        vertex_color = color;
    }
)";
constexpr std::string_view fragment_source = R"(#version 450 core
    in vec4 vertex_color;
    out vec4 color;
    void main() { color = vertex_color; }
)";

// Without vertices: the four corners of the window, for a strip of triangles.
constexpr std::string_view whole_window_source = R"(#version 450 core
    out vec2 place;
    void main() {
        place = vec2(gl_VertexID & 1, gl_VertexID >> 1);
        gl_Position = vec4(place * 2.0 - 1.0, 0.0, 1.0);
    }
)";
constexpr DrawCommand whole_window{.topology = Topology::TriangleStrip, .vertex_count = 4};

template <typename T>
std::span<const std::byte> bytes(const std::vector<T>& values) {
    return std::as_bytes(std::span(values));
}

// A triangle that covers the whole window except its two upper corners.
std::vector<Vertex> triangle(const std::array<f32, 4>& color, f32 z = 0.0f) {
    return {{-1.0f, -1.0f, z, color}, {1.0f, -1.0f, z, color}, {0.0f, 1.0f, z, color}};
}

// One after the other, in the same place.
std::vector<Vertex> two_triangles(const std::array<f32, 4>& first, const std::array<f32, 4>& second) {
    std::vector<Vertex> vertices = triangle(first);
    std::ranges::copy(triangle(second), std::back_inserter(vertices));
    return vertices;
}

class DeviceTest : public ecscope::tests::DrawingTest {
protected:
    ShaderHandle create_shader(std::string_view vertex, std::string_view fragment) {
        auto shader = device().create_shader(vertex, fragment, "test");
        EXPECT_TRUE(shader.is_ok()) << shader.unwrap_err().message;
        return shader.is_ok() ? shader.unwrap() : ShaderHandle{};
    }

    BufferHandle create_buffer(std::span<const std::byte> content, BufferUsage usage = BufferUsage::Static) {
        auto buffer = device().create_buffer({.size = content.size(), .usage = usage}, content);
        EXPECT_TRUE(buffer.is_ok()) << buffer.unwrap_err().message;
        return buffer.is_ok() ? buffer.unwrap() : BufferHandle{};
    }

    TextureHandle create_texture(Color color) {
        auto texture = device().create_texture({.size = {1, 1}, .pixels = {color}});
        EXPECT_TRUE(texture.is_ok()) << texture.unwrap_err().message;
        return texture.is_ok() ? texture.unwrap() : TextureHandle{};
    }

    void draw(const std::vector<Vertex>& vertices, Topology topology = Topology::Triangles) {
        device().set_shader(create_shader(vertex_source, fragment_source));
        device().set_vertex_buffer(0, create_buffer(bytes(vertices)));
        device().set_vertex_layout(layout_of_vertex());
        device().draw({.topology = topology, .vertex_count = static_cast<u32>(vertices.size())});
    }

    // Only this has been written in the log since the last time.
    static void expect_problem(std::string_view text) {
        const std::vector<std::string> problems = take_problems();
        ASSERT_EQ(problems.size(), 1u) << text;
        EXPECT_NE(problems[0].find(text), std::string::npos) << problems[0];
    }

    // The places of the pixels that are not of this color.
    static std::vector<std::pair<u32, u32>> pixels_that_are_not(Color color, const Image& image) {
        std::vector<std::pair<u32, u32>> found;
        for (u32 y = 0; y < image.size.height; ++y) {
            for (u32 x = 0; x < image.size.width; ++x) {
                if (image.at(x, y) != color) found.emplace_back(x, y);
            }
        }
        return found;
    }

    // The color of the middle of the window.
    Color center() { return device().read_pixels().at(window_size.width / 2, window_size.height / 2); }
};

// Where the center of a pixel is for OpenGL, which goes from -1 to 1 and from
// the bottom to the top.
constexpr f32 x_of(u32 column) { return (static_cast<f32>(column) + 0.5f) / 160.0f * 2.0f - 1.0f; }
constexpr f32 y_of(u32 row) { return 1.0f - (static_cast<f32>(row) + 0.5f) / 120.0f * 2.0f; }

TEST_F(DeviceTest, ItNeedsAWindow) {
    const auto created = Device::create(nullptr);
    ASSERT_TRUE(created.is_err());
    EXPECT_EQ(created.unwrap_err().kind, ErrorKind::InvalidArgument);
}

// The other tests count on this to notice what is done wrong.
TEST_F(DeviceTest, WhatOpenGLRejectsIsWrittenInTheLog) {
    glEnable(0);
    expect_problem("GL_INVALID_ENUM");

    // What only tells how the driver works is not.
    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_OTHER, 1, GL_DEBUG_SEVERITY_NOTIFICATION, -1,
                         "The buffer is in the memory of the card");
    EXPECT_TRUE(take_problems().empty());
}

TEST_F(DeviceTest, DrawsATriangle) {
    device().begin_frame();
    device().clear(Color::black());
    draw(triangle(green));
    const Image image = device().read_pixels();
    EXPECT_EQ(device().end_frame().draw_calls, 1u);

    EXPECT_EQ(image.size, window_size);
    EXPECT_EQ(image.at(80, 60), Color::green());
    EXPECT_EQ(image.at(0, 0), Color::black());
    EXPECT_EQ(image.at(159, 0), Color::black());
    EXPECT_EQ(image.at(0, 119), Color::green());
    EXPECT_EQ(image.at(159, 119), Color::green());
}

TEST_F(DeviceTest, WhatIsBehindDoesNotCoverWhatIsInFront) {
    device().begin_frame();
    device().clear(Color::black());
    device().set_render_state({.depth_test = true});
    draw(triangle(red, -0.5f));
    draw(triangle(blue, 0.5f));
    EXPECT_EQ(center(), Color::red());

    device().set_render_state({.depth_test = false});
    draw(triangle(blue, 0.5f));
    EXPECT_EQ(center(), Color::blue());
    device().end_frame();
}

TEST_F(DeviceTest, ClearForgetsTheDepthsEvenIfTheyWereNotBeingWritten) {
    device().begin_frame();
    device().clear(Color::black());
    device().set_render_state({.depth_test = true});
    draw(triangle(red, -0.5f));

    // This one is in front, and OpenGL is left without writing the depths.
    device().set_render_state({.depth_test = true, .depth_write = false});
    draw(triangle(green, -0.8f));
    EXPECT_EQ(center(), Color::green());
    device().clear(Color::black());
    draw(triangle(blue, 0.5f));
    EXPECT_EQ(center(), Color::blue());

    // And clear() has not turned the writing on: this one is behind the last.
    draw(triangle(green, 0.8f));
    EXPECT_EQ(center(), Color::green());
    device().end_frame();
}

TEST_F(DeviceTest, BlendsAccordingToTheOpacity) {
    device().begin_frame();
    device().clear(Color::black());
    device().set_render_state({.blend = true});
    draw(triangle({1.0f, 0.0f, 0.0f, 0.2f}));
    EXPECT_EQ(center(), (Color{51, 0, 0}));

    device().set_render_state({.blend = false});
    draw(triangle({0.0f, 0.0f, 1.0f, 0.2f}));
    EXPECT_EQ(center(), (Color{0, 0, 255, 51}));
    device().end_frame();
}

TEST_F(DeviceTest, ReadsAColorOfFourBytesInEachVertex) {
    struct SmallVertex {
        f32 x, y;
        Color color;
    };
    const Color orange{255, 128, 0};
    const std::vector<SmallVertex> vertices{{-1.0f, -1.0f, orange}, {1.0f, -1.0f, orange}, {0.0f, 1.0f, orange}};

    device().begin_frame();
    device().clear(Color::blue());
    device().set_shader(create_shader(vertex_source, fragment_source));
    device().set_vertex_buffer(0, create_buffer(bytes(vertices)));
    device().set_vertex_layout(
        {{.stride = sizeof(SmallVertex),
          .attributes = {{.location = 0, .format = VertexFormat::Float2, .offset = 0},
                         {.location = 1, .format = VertexFormat::Color, .offset = offsetof(SmallVertex, color)}}}});
    device().draw({.vertex_count = 3});
    EXPECT_EQ(center(), orange);
    device().end_frame();
}

TEST_F(DeviceTest, ADynamicBufferCanBeWrittenAgain) {
    const BufferHandle buffer = create_buffer(bytes(triangle(red)), BufferUsage::Dynamic);
    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(vertex_source, fragment_source));
    device().set_vertex_buffer(0, buffer);
    device().set_vertex_layout(layout_of_vertex());
    device().draw({.vertex_count = 3});
    EXPECT_EQ(center(), Color::red());

    EXPECT_TRUE(device().update_buffer(buffer, 0, bytes(triangle(green))).is_ok());
    device().draw({.vertex_count = 3});
    EXPECT_EQ(center(), Color::green());

    // Only the second half.
    const BufferHandle two = create_buffer(bytes(two_triangles(red, red)), BufferUsage::Dynamic);
    EXPECT_TRUE(device().update_buffer(two, 3 * sizeof(Vertex), bytes(triangle(blue))).is_ok());
    device().set_vertex_buffer(0, two);
    device().draw({.vertex_count = 3});
    EXPECT_EQ(center(), Color::red());
    device().draw({.vertex_count = 3, .first_vertex = 3});
    EXPECT_EQ(center(), Color::blue());
    device().end_frame();
}

TEST_F(DeviceTest, WritingInAStaticBufferIsAnErrorAndDoesNotChangeIt) {
    const BufferHandle buffer = create_buffer(bytes(triangle(red)), BufferUsage::Static);
    const auto written = device().update_buffer(buffer, 0, bytes(triangle(green)));
    ASSERT_TRUE(written.is_err());
    EXPECT_EQ(written.unwrap_err().kind, ErrorKind::InvalidArgument);
    EXPECT_NE(written.unwrap_err().message.find("Static"), std::string::npos) << written.unwrap_err().message;

    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(vertex_source, fragment_source));
    device().set_vertex_buffer(0, buffer);
    device().set_vertex_layout(layout_of_vertex());
    device().draw({.vertex_count = 3});
    EXPECT_EQ(center(), Color::red());
    device().end_frame();
}

TEST_F(DeviceTest, ABufferIsOnlyWrittenInside) {
    const BufferHandle buffer = create_buffer(bytes(std::vector<u32>{1, 2, 3, 4}), BufferUsage::Dynamic);
    const std::vector<u32> two{7, 8};
    EXPECT_TRUE(device().update_buffer(buffer, 8, bytes(two)).is_ok());
    EXPECT_TRUE(device().update_buffer(buffer, 9, bytes(two)).is_err());
    // An offset so large that adding the size to it starts again from zero.
    EXPECT_TRUE(device().update_buffer(buffer, static_cast<usize>(-4), bytes(two)).is_err());
    device().destroy_buffer(buffer);
    EXPECT_TRUE(device().update_buffer(buffer, 0, bytes(two)).is_err());
}

TEST_F(DeviceTest, ABufferNeedsASizeAndAStaticOneItsContent) {
    const std::vector<u32> two{7, 8};
    EXPECT_TRUE(device().create_buffer({.size = 0, .usage = BufferUsage::Dynamic}).is_err());
    EXPECT_TRUE(device().create_buffer({.size = 8, .usage = BufferUsage::Static}).is_err());
    EXPECT_TRUE(device().create_buffer({.size = 12}, bytes(two)).is_err());
    EXPECT_TRUE(device().create_buffer({.size = 12, .usage = BufferUsage::Dynamic}, bytes(two)).is_err());
    EXPECT_TRUE(device().create_buffer({.size = 12, .usage = BufferUsage::Dynamic}).is_ok());
}

TEST_F(DeviceTest, ABufferThatDoesNotFitInMemoryIsAnError) {
    const auto buffer = device().create_buffer({.size = usize{1} << 60, .usage = BufferUsage::Dynamic});
    ASSERT_TRUE(buffer.is_err());
    EXPECT_EQ(buffer.unwrap_err().kind, ErrorKind::OutOfMemory);

    // OpenGL remembers an error until somebody asks for it, and that of other
    // code does not mean that there is no memory.
    glEnable(0);
    EXPECT_TRUE(device().create_buffer({.size = 4, .usage = BufferUsage::Dynamic}).is_ok());
    glEnable(0);
    EXPECT_TRUE(create_texture(Color::red()));
    take_problems();
}

constexpr std::string_view uniform_source = R"(#version 450 core
    layout(std140, binding = 2) uniform Paint { vec4 paint; };
    out vec4 color;
    void main() { color = paint; }
)";

TEST_F(DeviceTest, EachDrawingReadsItsPartOfTheUniformBuffer) {
    // One color at the beginning and another after it, at the first offset that
    // the driver admits. Some admit any multiple of 4, which is inside the first.
    const usize alignment = device().info().uniform_alignment;
    const usize second = (sizeof(red) + alignment - 1) / alignment * alignment;
    std::vector<f32> content(second / sizeof(f32) + 4);
    std::ranges::copy(red, content.begin());
    std::ranges::copy(green, content.end() - 4);
    const BufferHandle buffer = create_buffer(bytes(content));

    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(whole_window_source, uniform_source));
    device().set_vertex_layout({});
    device().bind_uniform_buffer(2, buffer, 0, 16);
    device().draw(whole_window);
    EXPECT_EQ(center(), Color::red());
    device().bind_uniform_buffer(2, buffer, second, 16);
    device().draw(whole_window);
    EXPECT_EQ(center(), Color::green());
    // Without a size, to the end.
    device().bind_uniform_buffer(2, buffer);
    device().draw(whole_window);
    EXPECT_EQ(center(), Color::red());
    device().bind_uniform_buffer(2, buffer, second);
    device().draw(whole_window);
    EXPECT_EQ(center(), Color::green());
    device().end_frame();
}

TEST_F(DeviceTest, ThePartOfAUniformBufferHasToBeInsideAndHaveWhatTheShaderReads) {
    // The shader reads 16 bytes.
    const usize size = 16 * usize{device().info().uniform_alignment};
    const BufferHandle buffer = create_buffer(bytes(std::vector<f32>(size / sizeof(f32), 1.0f)));
    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(whole_window_source, uniform_source));
    device().set_vertex_layout({});
    struct Part {
        usize offset, size;
    };
    for (const auto& [offset, part] :
         {Part{0, 12}, Part{0, size + 16}, Part{size, 0}, Part{size, 16}, Part{2 * size, 16}, Part{1, 16}}) {
        device().bind_uniform_buffer(2, buffer, offset, part);
        device().draw(whole_window);
        EXPECT_EQ(take_problems().size(), 1u) << part << " bytes from " << offset;
    }
    EXPECT_TRUE(pixels_that_are_not(Color::black(), device().read_pixels()).empty());
    EXPECT_EQ(device().end_frame().draw_calls, 0u);
}

constexpr std::string_view texture_source = R"(#version 450 core
    layout(binding = 1) uniform sampler2D image;
    in vec2 place;
    out vec4 color;
    void main() { color = texture(image, place); }
)";

TEST_F(DeviceTest, ATextureCreatedAfterDestroyingAnotherIsTheOneThatIsDrawn) {
    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(whole_window_source, texture_source));
    device().set_vertex_layout({});
    const TextureHandle first = create_texture(Color::red());
    device().bind_texture(1, first);
    device().draw(whole_window);
    EXPECT_EQ(center(), Color::red());

    // OpenGL gives the second one the number that the first one had.
    device().destroy_texture(first);
    const TextureHandle second = create_texture(Color::green());
    EXPECT_NE(first, second);
    EXPECT_FALSE(device().has_texture(first));
    EXPECT_TRUE(device().has_texture(second));
    device().bind_texture(1, second);
    device().draw(whole_window);
    EXPECT_EQ(center(), Color::green());
    device().end_frame();
}

TEST_F(DeviceTest, TheFilterSaysHowATextureIsSeen) {
    // All black but the last pixel, which is seen in the upper right corner.
    const Image image{.size = {2, 2}, .pixels = {Color::black(), Color::black(), Color::black(), Color::white()}};
    const auto draw_with = [&](Filter filter) {
        const auto texture = device().create_texture(image, filter);
        EXPECT_TRUE(texture.is_ok());
        device().bind_texture(1, texture.is_ok() ? texture.unwrap() : TextureHandle{});
        device().draw(whole_window);
        return device().read_pixels();
    };
    device().begin_frame();
    device().set_shader(create_shader(whole_window_source, texture_source));
    device().set_vertex_layout({});
    const Image nearest = draw_with(Filter::Nearest);
    EXPECT_EQ(nearest.at(79, 30), Color::black());
    EXPECT_EQ(nearest.at(80, 30), Color::white());

    const Image linear = draw_with(Filter::Linear);
    EXPECT_NEAR(linear.at(80, 30).r, 128, 3);
    EXPECT_EQ(linear.at(120, 29), Color::white());
    // At the sides the white of the other side does not come in.
    EXPECT_EQ(linear.at(10, 30), Color::black());
    EXPECT_EQ(linear.at(120, 110), Color::black());
    device().end_frame();
}

TEST_F(DeviceTest, ALayoutThatIsAskedForManyTimesIsCreatedOnce) {
    // All the vertex arrays of OpenGL, whoever has created them.
    const auto vertex_arrays = [] {
        int count = 0;
        for (GLuint name = 1; name < 3000; ++name) count += glIsVertexArray(name) == GL_TRUE ? 1 : 0;
        return count;
    };
    const BufferHandle buffer = create_buffer(bytes(triangle(red)));
    const int before = vertex_arrays();
    for (int i = 0; i < 1000; ++i) {
        device().set_vertex_buffer(0, buffer);
        device().set_vertex_layout(layout_of_vertex());
    }
    EXPECT_LE(vertex_arrays() - before, 1);
}

TEST_F(DeviceTest, TheTimeOfTheGraphicsCardComesFromOpenGL) {
    // According to the clock of OpenGL, which runs with the graphics card.
    const auto now_ms = [] {
        GLint64 nanoseconds = 0;
        glGetInteger64v(GL_TIMESTAMP, &nanoseconds);
        return static_cast<f64>(nanoseconds) / 1e6;
    };
    const f64 start = now_ms();
    device().begin_frame();  // and it does not end: the program has left it halfway
    std::optional<f64> time;
    for (int frame = 0; frame < 20 && !time; ++frame) {
        device().begin_frame();
        device().clear(Color::black());
        for (int i = 0; i < 20; ++i) draw(triangle(green));
        time = device().end_frame().gpu_time_ms;
        glFinish();
    }
    ASSERT_TRUE(time.has_value());
    EXPECT_GT(time.value_or(0.0), 0.0);
    EXPECT_LE(time.value_or(0.0), now_ms() - start);
}

TEST_F(DeviceTest, DrawsALineOfPixels) {
    device().begin_frame();
    device().clear(Color::black());
    draw({{-1.0f, y_of(30), 0.0f, green}, {1.0f, y_of(30), 0.0f, green}}, Topology::Lines);
    const Image image = device().read_pixels();
    device().end_frame();
    for (const u32 x : {0u, 80u, 159u}) {
        EXPECT_EQ(image.at(x, 29), Color::black()) << x;
        EXPECT_EQ(image.at(x, 30), Color::green()) << x;
        EXPECT_EQ(image.at(x, 31), Color::black()) << x;
    }
}

TEST_F(DeviceTest, DrawsAStripOfLines) {
    device().begin_frame();
    device().clear(Color::black());
    // An L: along the row 30 and then down the column 100.
    draw({{x_of(20), y_of(30), 0.0f, green}, {x_of(100), y_of(30), 0.0f, green}, {x_of(100), y_of(90), 0.0f, green}},
         Topology::LineStrip);
    const Image image = device().read_pixels();
    device().end_frame();
    EXPECT_EQ(image.at(60, 30), Color::green());
    EXPECT_EQ(image.at(100, 60), Color::green());
    EXPECT_EQ(image.at(60, 60), Color::black());
}

TEST_F(DeviceTest, DrawsPoints) {
    device().begin_frame();
    device().clear(Color::black());
    draw({{x_of(20), y_of(30), 0.0f, green}, {x_of(159), y_of(0), 0.0f, green}}, Topology::Points);
    const std::vector<std::pair<u32, u32>> expected{{159, 0}, {20, 30}};
    EXPECT_EQ(pixels_that_are_not(Color::black(), device().read_pixels()), expected);
    device().end_frame();
}

TEST_F(DeviceTest, DrawsAStripOfTriangles) {
    device().begin_frame();
    device().clear(Color::black());
    draw({{-1.0f, -1.0f, 0.0f, green},
          {1.0f, -1.0f, 0.0f, green},
          {-1.0f, 1.0f, 0.0f, green},
          {1.0f, 1.0f, 0.0f, green}},
         Topology::TriangleStrip);
    EXPECT_TRUE(pixels_that_are_not(Color::green(), device().read_pixels()).empty());
    device().end_frame();
}

TEST_F(DeviceTest, DrawsWithIndices) {
    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(vertex_source, fragment_source));
    device().set_vertex_layout(layout_of_vertex());
    device().set_vertex_buffer(0, create_buffer(bytes(two_triangles(red, green))));
    device().set_index_buffer(create_buffer(bytes(std::vector<u32>{0, 1, 2, 3, 4, 5})));
    device().draw_indexed({.index_count = 3});
    EXPECT_EQ(center(), Color::red());
    device().draw_indexed({.index_count = 3, .first_index = 3});
    EXPECT_EQ(center(), Color::green());
    device().draw_indexed({.index_count = 3});
    EXPECT_EQ(center(), Color::red());
    device().draw_indexed({.index_count = 3, .vertex_offset = 3});
    EXPECT_EQ(center(), Color::green());
    device().draw_indexed({.index_count = 3});
    EXPECT_EQ(center(), Color::red());
    device().set_index_buffer(create_buffer(bytes(std::vector<u32>{3, 4, 5})));
    device().draw_indexed({.index_count = 3});
    EXPECT_EQ(center(), Color::green());
    EXPECT_EQ(device().end_frame().draw_calls, 6u);
}

TEST_F(DeviceTest, ReadsTheVerticesFromTheOffsetOfTheBuffer) {
    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(vertex_source, fragment_source));
    device().set_vertex_layout(layout_of_vertex());
    const BufferHandle buffer = create_buffer(bytes(two_triangles(red, green)));
    device().set_vertex_buffer(0, buffer, 3 * sizeof(Vertex));
    device().draw({.vertex_count = 3});
    EXPECT_EQ(center(), Color::green());
    device().set_vertex_buffer(0, buffer);
    device().draw({.vertex_count = 3});
    EXPECT_EQ(center(), Color::red());
    device().draw({.vertex_count = 3, .first_vertex = 3});
    EXPECT_EQ(center(), Color::green());
    device().end_frame();
}

TEST_F(DeviceTest, ABufferCanAdvanceWithEachInstance) {
    // Buffer 0 is one point and buffer 1 the color and the place of each copy.
    struct Copy {
        std::array<f32, 2> place;
        u32 is_green;
    };
    const std::vector<f32> point{x_of(0), y_of(0)};
    const std::vector<Copy> copies{{{0.0f, 0.0f}, 1}, {{x_of(40) - x_of(0), 0.0f}, 0}, {{0.0f, y_of(50) - y_of(0)}, 1}};
    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(R"(#version 450 core
        layout(location = 0) in float point_x;
        layout(location = 1) in vec2 place;
        layout(location = 2) in uint is_green;
        layout(location = 3) in float point_y;
        out vec4 vertex_color;
        void main() {
            gl_Position = vec4(vec2(point_x, point_y) + place, 0.0, 1.0);
            vertex_color = is_green == 1u ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(0.0, 0.0, 1.0, 1.0);
        })",
                                      fragment_source));
    device().set_vertex_layout(
        {{.stride = 2 * sizeof(f32),
          .attributes = {{.location = 0, .format = VertexFormat::Float},
                         {.location = 3, .format = VertexFormat::Float, .offset = sizeof(f32)}}},
         {.stride = sizeof(Copy),
          .per_instance = true,
          .attributes = {{.location = 1, .format = VertexFormat::Float2},
                         {.location = 2, .format = VertexFormat::UnsignedInt, .offset = offsetof(Copy, is_green)}}}});
    device().set_vertex_buffer(0, create_buffer(bytes(point)));
    device().set_vertex_buffer(1, create_buffer(bytes(copies)));
    device().draw({.topology = Topology::Points, .vertex_count = 1, .instance_count = 2});
    Image image = device().read_pixels();
    EXPECT_EQ(image.at(0, 0), Color::green());
    EXPECT_EQ(image.at(40, 0), Color::blue());
    EXPECT_EQ(image.at(0, 50), Color::black());

    device().draw({.topology = Topology::Points, .vertex_count = 1, .first_instance = 2});
    EXPECT_EQ(device().read_pixels().at(0, 50), Color::green());

    // With indices too.
    device().clear(Color::black());
    device().set_index_buffer(create_buffer(bytes(std::vector<u32>{0})));
    device().draw_indexed({.topology = Topology::Points, .index_count = 1, .instance_count = 2, .first_instance = 1});
    image = device().read_pixels();
    EXPECT_EQ(image.at(0, 0), Color::black());
    EXPECT_EQ(image.at(40, 0), Color::blue());
    EXPECT_EQ(image.at(0, 50), Color::green());
    device().end_frame();
}

TEST_F(DeviceTest, AShaderThatDoesNotCompileSaysWhereAndWhy) {
    const int before = ecscope::tests::count_opengl_objects();
    constexpr std::string_view wrong = "#version 450 core\nvoid main() { missing = 1; }";
    for (const auto& [vertex, fragment, part] :
         {std::tuple{wrong, fragment_source, "vertex"}, std::tuple{vertex_source, wrong, "fragment"}}) {
        const auto broken = device().create_shader(vertex, fragment, "broken");
        ASSERT_TRUE(broken.is_err());
        EXPECT_EQ(broken.unwrap_err().kind, ErrorKind::InvalidShader);
        const std::string& message = broken.unwrap_err().message;
        // The last one is what the driver says, which each one does in its own words.
        for (const std::string_view expected : {"'broken'", part, "missing"}) {
            EXPECT_NE(message.find(expected), std::string::npos) << message;
        }
    }

    // This one compiles, but its two halves do not fit.
    const auto separate = device().create_shader(vertex_source,
                                                 "#version 450 core\nin vec4 other;\nout vec4 color;\n"
                                                 "void main() { color = other; }",
                                                 "separate");
    ASSERT_TRUE(separate.is_err());
    for (const std::string_view expected : {"'separate'", "other"}) {
        EXPECT_NE(separate.unwrap_err().message.find(expected), std::string::npos) << separate.unwrap_err().message;
    }
    take_problems();  // some drivers also write it in the log
    EXPECT_EQ(ecscope::tests::count_opengl_objects(), before);
}

TEST_F(DeviceTest, ATextureNeedsAllItsPixels) {
    EXPECT_TRUE(device().create_texture({.size = {2, 2}, .pixels = {Color::red()}}).is_err());
    EXPECT_TRUE(device().create_texture({.size = {0, 1}, .pixels = {}}).is_err());
    const u32 too_large = device().info().max_texture_size + 1;
    const auto texture = device().create_texture({.size = {too_large, 1}, .pixels = std::vector<Color>(too_large)});
    ASSERT_TRUE(texture.is_err());
    EXPECT_NE(texture.unwrap_err().message.find(std::to_string(too_large)), std::string::npos)
        << texture.unwrap_err().message;
}

TEST_F(DeviceTest, WhatIsMissingIsWrittenInTheLogAndNothingIsDrawn) {
    device().begin_frame();
    device().clear(Color::black());
    device().draw({.vertex_count = 3});
    expect_problem("set_shader()");
    device().set_shader(create_shader(vertex_source, fragment_source));
    device().draw({.vertex_count = 3});
    expect_problem("set_vertex_layout()");
    device().set_vertex_layout(layout_of_vertex());
    device().draw({.vertex_count = 3});
    expect_problem("vertex buffer of the slot 0");
    device().set_vertex_buffer(0, create_buffer(bytes(triangle(green))));
    device().draw_indexed({.index_count = 3});
    expect_problem("index buffer");

    device().set_vertex_layout({});
    device().set_shader(create_shader(whole_window_source, uniform_source));
    device().draw(whole_window);
    expect_problem("uniform buffer of the slot 2");
    device().set_shader(create_shader(whole_window_source, R"(#version 450 core
        layout(binding = 3) uniform sampler2D images[2];
        in vec2 place;
        out vec4 color;
        void main() { color = texture(images[0], place) + texture(images[1], place); }
    )"));
    device().draw(whole_window);
    expect_problem("texture of the slot 3");
    device().bind_texture(3, create_texture(Color::red()));
    device().draw(whole_window);
    expect_problem("texture of the slot 4");
    EXPECT_TRUE(pixels_that_are_not(Color::black(), device().read_pixels()).empty());

    device().bind_texture(4, create_texture(Color::green()));
    device().draw(whole_window);
    EXPECT_EQ(center(), (Color{255, 255, 0}));

    // The device has 16 places for textures, and this is beyond them.
    device().set_shader(create_shader(whole_window_source, R"(#version 450 core
        layout(binding = 20) uniform sampler2D image;
        in vec2 place;
        out vec4 color;
        void main() { color = texture(image, place); }
    )"));
    device().draw(whole_window);
    expect_problem("texture of the slot 20");
    EXPECT_EQ(device().end_frame().draw_calls, 1u);
}

TEST_F(DeviceTest, ASlotThatDoesNotExistIsAnError) {
    device().set_vertex_buffer(16, {});
    expect_problem("16 slots for vertex buffers");
    device().set_vertex_layout({});
    device().set_vertex_layout(VertexLayout(17));
    expect_problem("can have 16 buffers and this one has 17");
    // And the one before is not used in its place.
    device().set_shader(create_shader(vertex_source, fragment_source));
    device().draw({.vertex_count = 3});
    expect_problem("set_vertex_layout()");
    device().bind_texture(16, {});
    expect_problem("16 slots for textures");
    device().bind_uniform_buffer(14, {});
    expect_problem("14 slots for uniform buffers");
}

TEST_F(DeviceTest, WhatIsDestroyedIsAlsoDeletedInOpenGL) {
    using ecscope::tests::count_opengl_objects;
    const int before = count_opengl_objects();
    const BufferHandle buffer = create_buffer(std::as_bytes(std::span(red)));
    const TextureHandle texture = create_texture(Color::red());
    const ShaderHandle shader = create_shader(vertex_source, fragment_source);
    EXPECT_EQ(count_opengl_objects(), before + 3);
    device().destroy_buffer(buffer);
    device().destroy_texture(texture);
    device().destroy_shader(shader);
    EXPECT_EQ(count_opengl_objects(), before);

    // What nobody has destroyed goes away with the device.
    auto created = Device::create(window());
    ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
    std::shared_ptr<Device> other = std::move(created).unwrap();
    EXPECT_TRUE(other->create_buffer({.size = 16, .usage = BufferUsage::Dynamic}).is_ok());
    EXPECT_TRUE(other->create_texture({.size = {1, 1}, .pixels = {Color::red()}}).is_ok());
    EXPECT_TRUE(other->create_shader(vertex_source, fragment_source, "other").is_ok());
    other->set_vertex_layout(layout_of_vertex());
    EXPECT_GE(count_opengl_objects(), before + 4);
    other.reset();
    EXPECT_EQ(count_opengl_objects(), before);
}

TEST_F(DeviceTest, WhatHasBeenDestroyedIsNotDrawn) {
    const ShaderHandle shader = create_shader(whole_window_source, uniform_source);
    const ShaderHandle textured = create_shader(whole_window_source, texture_source);
    const BufferHandle buffer = create_buffer(std::as_bytes(std::span(green)));
    const TextureHandle texture = create_texture(Color::green());
    device().begin_frame();
    device().clear(Color::black());
    device().set_vertex_layout({});

    device().set_shader(shader);
    device().bind_uniform_buffer(2, buffer);
    device().destroy_buffer(buffer);
    device().draw(whole_window);
    EXPECT_EQ(take_problems().size(), 1u);

    device().set_shader(textured);
    device().bind_texture(1, texture);
    device().destroy_texture(texture);
    device().draw(whole_window);
    EXPECT_EQ(take_problems().size(), 1u);

    device().bind_texture(1, create_texture(Color::green()));
    device().destroy_shader(textured);
    device().draw(whole_window);
    EXPECT_EQ(take_problems().size(), 1u);

    EXPECT_TRUE(pixels_that_are_not(Color::black(), device().read_pixels()).empty());
    EXPECT_EQ(device().end_frame().draw_calls, 0u);
}

TEST_F(DeviceTest, ItGoesOnAfterOtherCodeHasUsedOpenGL) {
    const ShaderHandle shader = create_shader(whole_window_source, uniform_source);
    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(shader);
    device().set_vertex_layout({});
    device().set_render_state({.depth_test = true});
    device().set_index_buffer(create_buffer(bytes(std::vector<u32>{0, 1, 2, 3})));
    device().bind_uniform_buffer(2, create_buffer(std::as_bytes(std::span(red))));
    const DrawIndexedCommand command{.topology = Topology::TriangleStrip, .index_count = 4};
    device().draw_indexed(command);
    EXPECT_EQ(center(), Color::red());

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDisable(GL_DEPTH_TEST);
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, 0);
    device().forget_state();
    device().clear(Color::black());
    device().draw_indexed(command);
    EXPECT_EQ(center(), Color::red());
    EXPECT_EQ(glIsEnabled(GL_DEPTH_TEST), GL_TRUE);
    device().end_frame();
}

TEST_F(DeviceTest, AFrameFillsTheWindowAfterItsSizeChanges) {
    if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) {
        GTEST_SKIP() << "In Wayland, a hidden window goes on with the buffer that it had";
    }
    constexpr Size larger{200, 150};
    glfwSetWindowSize(window()->native_handle(), 200, 150);
    repeat_until([&] { return device().size() == larger; }, [&] { window()->poll_events(); });
    // Mesa only looks at the size of the window between two frames.
    window()->swap_buffers();

    device().begin_frame();
    device().clear(Color::black());
    device().set_shader(create_shader(whole_window_source, uniform_source));
    device().set_vertex_layout({});
    device().bind_uniform_buffer(2, create_buffer(std::as_bytes(std::span(green))));
    device().draw(whole_window);
    const Image image = device().read_pixels();
    device().end_frame();
    EXPECT_EQ(image.size, larger);
    EXPECT_TRUE(pixels_that_are_not(Color::green(), image).empty());
}

TEST_F(DeviceTest, TwoWindowsAreDrawnInTurns) {
    auto other_window = create_window();
    ASSERT_TRUE(other_window.is_ok()) << other_window.unwrap_err().message;
    auto created = Device::create(std::move(other_window).unwrap());
    ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
    std::shared_ptr<Device> other = std::move(created).unwrap();

    device().clear(Color::red());
    other->clear(Color::blue());
    EXPECT_EQ(center(), Color::red());
    EXPECT_EQ(other->read_pixels().at(80, 60), Color::blue());

    // What belongs to one is not known by the other.
    const TextureHandle texture = create_texture(Color::red());
    EXPECT_TRUE(device().has_texture(texture));
    EXPECT_FALSE(other->has_texture(texture));

    // Nor does it go away with the other, although OpenGL gives the same numbers
    // in both.
    for (int i = 0; i < 10; ++i) {
        EXPECT_TRUE(other->create_texture({.size = {1, 1}, .pixels = {Color::blue()}}).is_ok());
    }
    device().begin_frame();
    other.reset();
    device().set_shader(create_shader(whole_window_source, texture_source));
    device().set_vertex_layout({});
    device().bind_texture(1, texture);
    device().draw(whole_window);
    EXPECT_EQ(center(), Color::red());
    device().end_frame();
}

}  // namespace
