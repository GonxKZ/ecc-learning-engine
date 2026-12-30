#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/graphics/color.hpp>
#include <ecscope/graphics/error.hpp>
#include <ecscope/graphics/image.hpp>
#include <ecscope/graphics/size.hpp>
#include <ecscope/graphics/window.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ecscope::graphics {

// Names a buffer, a shader or a texture. It is a number, so that a component
// can hold it, and it is never given twice: what has been destroyed cannot be
// mistaken for something created later.
template <typename Tag>
struct Handle {
    u64 id{0};  // 0 is none

    explicit constexpr operator bool() const noexcept { return id != 0; }
    friend constexpr bool operator==(const Handle&, const Handle&) = default;
};
using BufferHandle = Handle<struct BufferTag>;
using ShaderHandle = Handle<struct ShaderTag>;
using TextureHandle = Handle<struct TextureTag>;

enum class BufferUsage : u8 {
    Static,   // keeps the content that it is created with
    Dynamic,  // update_buffer() can write in it
};

struct BufferDesc {
    usize size{0};  // in bytes
    BufferUsage usage{BufferUsage::Static};
};

// How a texture is seen when its pixels do not match those of the window.
enum class Filter : u8 {
    Nearest,  // the pixels keep their edges
    Linear,   // the neighboring pixels are mixed
};

enum class VertexFormat : u8 {
    Float,
    Float2,
    Float3,
    Float4,
    UnsignedInt,
    Color,  // a graphics::Color, which the shader reads as a vec4 from 0 to 1
};

struct VertexAttribute {
    u32 location{0};  // the one that it has in the shader
    VertexFormat format{VertexFormat::Float};
    u32 offset{0};  // in bytes, from the beginning of the vertex

    friend bool operator==(const VertexAttribute&, const VertexAttribute&) = default;
};

struct VertexBufferLayout {
    u32 stride{0};             // bytes from one vertex to the next
    bool per_instance{false};  // the shader gets the next one for each instance, not for each vertex
    std::vector<VertexAttribute> attributes;

    friend bool operator==(const VertexBufferLayout&, const VertexBufferLayout&) = default;
};

// What there is in each vertex buffer. The first one is that of slot 0.
using VertexLayout = std::vector<VertexBufferLayout>;

struct RenderState {
    bool depth_test{false};  // leaves out what is behind something already drawn
    bool depth_write{true};  // with the depth test, remembers how far what is drawn is
    bool blend{false};       // mixes each color with the one that there is, according to its opacity
};

enum class Topology : u8 { Triangles, TriangleStrip, Lines, LineStrip, Points };

struct DrawCommand {
    Topology topology{Topology::Triangles};
    u32 vertex_count{0};
    u32 instance_count{1};
    u32 first_vertex{0};
    u32 first_instance{0};
};

struct DrawIndexedCommand {
    Topology topology{Topology::Triangles};
    u32 index_count{0};
    u32 instance_count{1};
    u32 first_index{0};
    i32 vertex_offset{0};  // is added to each index
    u32 first_instance{0};
};

struct FrameStats {
    u32 draw_calls{0};
    // What the graphics card took to draw a frame, according to OpenGL. The
    // card works behind the program, so this is the time of some frames ago,
    // and there is none until the first answer arrives.
    std::optional<f64> gpu_time_ms;
};

struct DeviceInfo {
    std::string opengl_version;
    std::string renderer;  // the graphics card, or llvmpipe when it is the processor that draws
    u32 max_texture_size{0};
    u32 uniform_alignment{0};  // what the offsets of bind_uniform_buffer() have to be a multiple of
};

// OpenGL 4.5 for one window. It creates buffers, shaders and textures, and
// draws with them. What it creates is destroyed with it, if not before.
//
// What can go wrong for reasons that the program cannot know returns a result.
// The functions that prepare a drawing return nothing. If something is missing,
// an error in the log says what, and that drawing is not done. Nobody checks
// that the layout has all that the shader reads, nor that the buffers have as
// many vertices as draw() is asked for.
class Device {
public:
    static GraphicsResult<std::shared_ptr<Device>> create(std::shared_ptr<Window> window);
    ~Device();
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    const DeviceInfo& info() const;

    // What there is to draw on, that is, Window::framebuffer_size().
    Size size() const;

    // A static buffer needs all its content now. A dynamic one can also be
    // created empty.
    GraphicsResult<BufferHandle> create_buffer(const BufferDesc& desc, std::span<const std::byte> content = {});
    GraphicsResult<void> update_buffer(BufferHandle buffer, usize offset, std::span<const std::byte> content);
    void destroy_buffer(BufferHandle buffer);

    // Both sources are GLSL. The name is for the errors.
    GraphicsResult<ShaderHandle> create_shader(std::string_view vertex_source, std::string_view fragment_source,
                                               std::string_view name);
    void destroy_shader(ShaderHandle shader);

    // Outside of the texture, the pixels of its border are repeated.
    GraphicsResult<TextureHandle> create_texture(const Image& image, Filter filter = Filter::Nearest);
    void destroy_texture(TextureHandle texture);
    bool has_texture(TextureHandle texture) const;

    // Everything that is drawn goes between these two.
    void begin_frame();
    FrameStats end_frame();

    // Fills the window with a color, and forgets the depths.
    void clear(Color color);

    // What the next drawings use, until it is changed.
    void set_shader(ShaderHandle shader);
    void set_vertex_layout(const VertexLayout& layout);
    void set_vertex_buffer(u32 slot, BufferHandle buffer, usize offset = 0);
    void set_index_buffer(BufferHandle buffer);  // of u32
    void set_render_state(const RenderState& state);
    void bind_texture(u32 slot, TextureHandle texture);
    // Without a size, from the offset to the end of the buffer.
    void bind_uniform_buffer(u32 slot, BufferHandle buffer, usize offset = 0, usize size = 0);

    void draw(const DrawCommand& command);
    void draw_indexed(const DrawIndexedCommand& command);

    // What has been drawn since the last Window::swap_buffers().
    Image read_pixels();

    // The device remembers what it has asked OpenGL for, to not repeat it. If
    // other code uses OpenGL in the same window, this has to be called after.
    void forget_state();

private:
    struct Impl;
    explicit Device(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

}  // namespace ecscope::graphics
