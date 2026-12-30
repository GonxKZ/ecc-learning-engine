#include <ecscope/graphics/device.hpp>

#include <ecscope/core/log.hpp>

#include "gpu_timer.hpp"
#include "messages.hpp"
#include "shader.hpp"
#include <glad/gl.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <format>
#include <unordered_map>
#include <utility>

namespace ecscope::graphics {

namespace {

// OpenGL 4.5 guarantees at least these.
constexpr usize texture_slot_count = 16;
constexpr usize uniform_slot_count = 14;
constexpr usize vertex_buffer_slot_count = 16;

struct Buffer {
    GLuint name;
    usize size;
    BufferUsage usage;
};

struct VertexBufferSlot {
    BufferHandle buffer;
    usize offset{0};

    friend bool operator==(const VertexBufferSlot&, const VertexBufferSlot&) = default;
};

struct UniformSlot {
    BufferHandle buffer;
    usize offset{0};
    usize size{0};  // 0 is up to the end

    friend bool operator==(const UniformSlot&, const UniformSlot&) = default;
};

// The object of OpenGL for a vertex layout, with the buffers that it has now.
struct VertexArray {
    VertexLayout layout;
    GLuint name;
    std::array<std::optional<VertexBufferSlot>, vertex_buffer_slot_count> buffers;
    std::optional<BufferHandle> indices;
};

// What the next drawing will use.
struct Requested {
    ShaderHandle shader;
    std::optional<usize> vertex_array;  // its place in Device::Impl::vertex_arrays
    std::array<VertexBufferSlot, vertex_buffer_slot_count> vertex_buffers;
    BufferHandle indices;
    RenderState state;
    std::array<TextureHandle, texture_slot_count> textures;
    std::array<UniformSlot, uniform_slot_count> uniforms;
};

// What OpenGL has been told, to not repeat it. A value is empty while nobody
// knows what OpenGL has: at the beginning, and after other code has used it.
// Here are the handles and not the numbers of OpenGL, because it gives the
// number of a destroyed object to the next one.
struct Bound {
    std::optional<ShaderHandle> shader;
    std::optional<usize> vertex_array;
    std::optional<bool> depth_test;
    std::optional<bool> depth_write;
    std::optional<bool> blend;
    std::array<std::optional<TextureHandle>, texture_slot_count> textures;
    std::array<std::optional<UniformSlot>, uniform_slot_count> uniforms;
};

u64 new_id() {
    static std::atomic<u64> last{0};
    return ++last;
}

GLenum opengl_topology(Topology topology) {
    switch (topology) {
        case Topology::Triangles:
            return GL_TRIANGLES;
        case Topology::TriangleStrip:
            return GL_TRIANGLE_STRIP;
        case Topology::Lines:
            return GL_LINES;
        case Topology::LineStrip:
            return GL_LINE_STRIP;
        case Topology::Points:
            return GL_POINTS;
    }
    assert(false && "A topology that does not exist");
    return GL_TRIANGLES;
}

void enable(GLenum capability, bool enabled) {
    if (enabled) {
        glEnable(capability);
    } else {
        glDisable(capability);
    }
}

// Calls the function, unless the value is the one that there was.
template <typename T, typename Function>
void change(std::optional<T>& current, const T& value, Function&& function) {
    if (current == value) return;
    std::forward<Function>(function)();
    current = value;
}

void add_attribute(GLuint vertex_array, GLuint slot, const VertexAttribute& attribute) {
    glEnableVertexArrayAttrib(vertex_array, attribute.location);
    glVertexArrayAttribBinding(vertex_array, attribute.location, slot);
    const auto numbers = [&](GLint count) {
        glVertexArrayAttribFormat(vertex_array, attribute.location, count, GL_FLOAT, GL_FALSE, attribute.offset);
    };
    switch (attribute.format) {
        case VertexFormat::Float:
            return numbers(1);
        case VertexFormat::Float2:
            return numbers(2);
        case VertexFormat::Float3:
            return numbers(3);
        case VertexFormat::Float4:
            return numbers(4);
        case VertexFormat::UnsignedInt:
            return glVertexArrayAttribIFormat(vertex_array, attribute.location, 1, GL_UNSIGNED_INT, attribute.offset);
        case VertexFormat::Color:
            return glVertexArrayAttribFormat(vertex_array, attribute.location, 4, GL_UNSIGNED_BYTE, GL_TRUE,
                                             attribute.offset);
    }
    assert(false && "A vertex format that does not exist");
}

template <typename T>
GraphicsResult<T> error(ErrorKind kind, std::string message) {
    return GraphicsResult<T>::Err({kind, std::move(message)});
}

// For the calls that can run out of memory. OpenGL keeps the first error until
// somebody asks for it, and one from before must not be taken for theirs.
void forget_errors() {
    while (glGetError() != GL_NO_ERROR) {
    }
}
bool has_failed() { return glGetError() != GL_NO_ERROR; }

// OpenGL works on the window that was used last.
void make_current(const Window& window) {
    GLFWwindow* const handle = window.native_handle();
    if (glfwGetCurrentContext() != handle) glfwMakeContextCurrent(handle);
}

}  // namespace

struct Device::Impl {
    Impl(std::shared_ptr<Window> used_window, DeviceInfo device_info)
        : window(std::move(used_window))
        , info(std::move(device_info)) {}

    std::shared_ptr<Window> window;
    DeviceInfo info;
    opengl::GpuTimer timer;
    u32 draw_calls{0};

    std::unordered_map<u64, Buffer> buffers;
    std::unordered_map<u64, opengl::Shader> shaders;
    std::unordered_map<u64, GLuint> textures;
    std::vector<VertexArray> vertex_arrays;

    Requested requested;
    Bound bound;

    void make_current() const { graphics::make_current(*window); }

    // The object behind a handle, or null if it has been destroyed.
    template <typename T, typename Tag>
    static const T* find(const std::unordered_map<u64, T>& objects, Handle<Tag> handle) {
        const auto found = objects.find(handle.id);
        return found == objects.end() ? nullptr : &found->second;
    }

    bool prepare_drawing(bool with_indices);
    bool bind_resources(const opengl::Shader& shader);
    bool bind_vertices(bool with_indices);
};

// Tells OpenGL what has changed since the last drawing. If something is missing
// it says what in the log and nothing can be drawn.
bool Device::Impl::prepare_drawing(bool with_indices) {
    make_current();
    const opengl::Shader* const shader = find(shaders, requested.shader);
    if (!shader) {
        LOG_ERROR("Nothing has been drawn: {}",
                  requested.shader ? "its shader has been destroyed" : "set_shader() has not been called");
        return false;
    }
    if (!bind_resources(*shader) || !bind_vertices(with_indices)) return false;

    change(bound.shader, requested.shader, [&] { glUseProgram(shader->program); });
    const RenderState& state = requested.state;
    change(bound.depth_test, state.depth_test, [&] { enable(GL_DEPTH_TEST, state.depth_test); });
    change(bound.depth_write, state.depth_write, [&] { glDepthMask(state.depth_write ? GL_TRUE : GL_FALSE); });
    change(bound.blend, state.blend, [&] {
        enable(GL_BLEND, state.blend);
        // The opacity that is left is that of what there was behind. With the
        // same factors as for the color, an opaque window would have holes.
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    });
    return true;
}

bool Device::Impl::bind_resources(const opengl::Shader& shader) {
    for (const u32 slot : shader.texture_slots) {
        const TextureHandle handle = slot < texture_slot_count ? requested.textures[slot] : TextureHandle{};
        const GLuint* const texture = find(textures, handle);
        if (!texture) {
            LOG_ERROR("Nothing has been drawn: the shader '{}' reads the texture of the slot {}, {}", shader.name, slot,
                      handle ? "which has been destroyed" : "which is empty");
            return false;
        }
        change(bound.textures[slot], handle, [&] { glBindTextureUnit(slot, *texture); });
    }

    for (const auto& [slot, size] : shader.uniform_blocks) {
        const UniformSlot uniform = slot < uniform_slot_count ? requested.uniforms[slot] : UniformSlot{};
        const Buffer* const buffer = find(buffers, uniform.buffer);
        if (!buffer) {
            LOG_ERROR("Nothing has been drawn: the shader '{}' reads the uniform buffer of the slot {}, {}",
                      shader.name, slot, uniform.buffer ? "which has been destroyed" : "which is empty");
            return false;
        }
        const usize after_offset = buffer->size - std::min(uniform.offset, buffer->size);
        const usize available = uniform.size == 0 ? after_offset : uniform.size;
        if (available < size || available > after_offset || uniform.offset % info.uniform_alignment != 0) {
            LOG_ERROR(
                "Nothing has been drawn: the shader '{}' reads {} bytes from the uniform buffer of the slot {}, "
                "which has {}. The part that was asked for begins at {}, which has to be a multiple of {}, and has "
                "{}",
                shader.name, size, slot, buffer->size, uniform.offset, info.uniform_alignment, available);
            return false;
        }
        change(bound.uniforms[slot], uniform, [&] {
            glBindBufferRange(GL_UNIFORM_BUFFER, slot, buffer->name, static_cast<GLintptr>(uniform.offset),
                              static_cast<GLsizeiptr>(available));
        });
    }
    return true;
}

bool Device::Impl::bind_vertices(bool with_indices) {
    if (!requested.vertex_array) {
        LOG_ERROR("Nothing has been drawn: set_vertex_layout() has not been called");
        return false;
    }
    VertexArray& vertex_array = vertex_arrays[*requested.vertex_array];
    for (u32 slot = 0; slot < vertex_array.layout.size(); ++slot) {
        const VertexBufferSlot& vertices = requested.vertex_buffers[slot];
        const Buffer* const buffer = find(buffers, vertices.buffer);
        if (!buffer) {
            LOG_ERROR("Nothing has been drawn: the vertex buffer of the slot {} {}", slot,
                      vertices.buffer ? "has been destroyed" : "is empty");
            return false;
        }
        change(vertex_array.buffers[slot], vertices, [&] {
            glVertexArrayVertexBuffer(vertex_array.name, slot, buffer->name, static_cast<GLintptr>(vertices.offset),
                                      static_cast<GLsizei>(vertex_array.layout[slot].stride));
        });
    }
    if (with_indices) {
        const Buffer* const buffer = find(buffers, requested.indices);
        if (!buffer) {
            LOG_ERROR("Nothing has been drawn: the index buffer {}",
                      requested.indices ? "has been destroyed" : "has not been set");
            return false;
        }
        change(vertex_array.indices, requested.indices,
               [&] { glVertexArrayElementBuffer(vertex_array.name, buffer->name); });
    }
    change(bound.vertex_array, *requested.vertex_array, [&] { glBindVertexArray(vertex_array.name); });
    return true;
}

Device::Device(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

GraphicsResult<std::shared_ptr<Device>> Device::create(std::shared_ptr<Window> window) {
    using Pointer = std::shared_ptr<Device>;
    if (!window) return error<Pointer>(ErrorKind::InvalidArgument, "A device needs a window");

    make_current(*window);
    const int version = gladLoadGL(glfwGetProcAddress);
    if (version < GLAD_MAKE_VERSION(4, 5)) {
        return error<Pointer>(ErrorKind::UnsupportedOpenGL,
                              std::format("OpenGL 4.5 is needed and the driver has {}.{}", GLAD_VERSION_MAJOR(version),
                                          GLAD_VERSION_MINOR(version)));
    }
    opengl::log_driver_messages();

    const auto text = [](GLenum name) { return std::string(reinterpret_cast<const char*>(glGetString(name))); };
    const auto number = [](GLenum name) {
        GLint value = 0;
        glGetIntegerv(name, &value);
        return static_cast<u32>(value);
    };
    DeviceInfo info{.opengl_version = text(GL_VERSION),
                    .renderer = text(GL_RENDERER),
                    .max_texture_size = number(GL_MAX_TEXTURE_SIZE),
                    .uniform_alignment = number(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT)};
    auto impl = std::make_unique<Impl>(std::move(window), std::move(info));
    return GraphicsResult<Pointer>::Ok(Pointer(new Device(std::move(impl))));
}

Device::~Device() {
    // Also for the timer, which goes away with impl_.
    impl_->make_current();
    for (const auto& [id, buffer] : impl_->buffers) glDeleteBuffers(1, &buffer.name);
    for (const auto& [id, texture] : impl_->textures) glDeleteTextures(1, &texture);
    for (const auto& [id, shader] : impl_->shaders) glDeleteProgram(shader.program);
    for (const VertexArray& vertex_array : impl_->vertex_arrays) glDeleteVertexArrays(1, &vertex_array.name);
}

const DeviceInfo& Device::info() const { return impl_->info; }

Size Device::size() const { return impl_->window->framebuffer_size(); }

GraphicsResult<BufferHandle> Device::create_buffer(const BufferDesc& desc, std::span<const std::byte> content) {
    if (desc.size == 0) return error<BufferHandle>(ErrorKind::InvalidArgument, "A buffer cannot have 0 bytes");
    if (desc.usage == BufferUsage::Static && content.empty()) {
        return error<BufferHandle>(
            ErrorKind::InvalidArgument,
            "A Static buffer needs its content when it is created, because nobody can write in it "
            "later");
    }
    if (!content.empty() && content.size() != desc.size) {
        return error<BufferHandle>(
            ErrorKind::InvalidArgument,
            std::format("A buffer of {} bytes cannot have {} bytes of content", desc.size, content.size()));
    }

    impl_->make_current();
    forget_errors();
    GLuint name = 0;
    glCreateBuffers(1, &name);
    glNamedBufferStorage(name, static_cast<GLsizeiptr>(desc.size), content.empty() ? nullptr : content.data(),
                         desc.usage == BufferUsage::Dynamic ? GL_DYNAMIC_STORAGE_BIT : 0);
    if (has_failed()) {
        glDeleteBuffers(1, &name);
        return error<BufferHandle>(ErrorKind::OutOfMemory,
                                   std::format("There is no memory for a buffer of {} bytes", desc.size));
    }
    const BufferHandle handle{new_id()};
    impl_->buffers.emplace(handle.id, Buffer{.name = name, .size = desc.size, .usage = desc.usage});
    return GraphicsResult<BufferHandle>::Ok(handle);
}

GraphicsResult<void> Device::update_buffer(BufferHandle handle, usize offset, std::span<const std::byte> content) {
    const Buffer* const buffer = Impl::find(impl_->buffers, handle);
    if (!buffer) return error<void>(ErrorKind::InvalidArgument, "The buffer to write in does not exist");
    if (buffer->usage == BufferUsage::Static) {
        return error<void>(ErrorKind::InvalidArgument,
                           "A Static buffer cannot be written after it is created. Create it as Dynamic");
    }
    if (offset > buffer->size || content.size() > buffer->size - offset) {
        return error<void>(ErrorKind::InvalidArgument, std::format("{} bytes from {} do not fit in a buffer of {}",
                                                                   content.size(), offset, buffer->size));
    }
    impl_->make_current();
    glNamedBufferSubData(buffer->name, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(content.size()),
                         content.data());
    return GraphicsResult<void>::Ok();
}

void Device::destroy_buffer(BufferHandle handle) {
    const auto found = impl_->buffers.find(handle.id);
    if (found == impl_->buffers.end()) return;
    impl_->make_current();
    glDeleteBuffers(1, &found->second.name);
    impl_->buffers.erase(found);
}

GraphicsResult<ShaderHandle> Device::create_shader(std::string_view vertex_source, std::string_view fragment_source,
                                                   std::string_view name) {
    impl_->make_current();
    auto shader = opengl::compile_shader(vertex_source, fragment_source, name);
    if (shader.is_err()) return GraphicsResult<ShaderHandle>::Err(std::move(shader).unwrap_err());
    const ShaderHandle handle{new_id()};
    impl_->shaders.emplace(handle.id, std::move(shader).unwrap());
    return GraphicsResult<ShaderHandle>::Ok(handle);
}

void Device::destroy_shader(ShaderHandle handle) {
    const auto found = impl_->shaders.find(handle.id);
    if (found == impl_->shaders.end()) return;
    impl_->make_current();
    glDeleteProgram(found->second.program);
    impl_->shaders.erase(found);
}

GraphicsResult<TextureHandle> Device::create_texture(const Image& image, Filter filter) {
    const auto [width, height] = image.size;
    const u32 largest = impl_->info.max_texture_size;
    if (width == 0 || height == 0 || width > largest || height > largest) {
        return error<TextureHandle>(
            ErrorKind::InvalidArgument,
            std::format("A texture cannot be {} by {} pixels: each size goes from 1 to {}", width, height, largest));
    }
    if (image.pixels.size() != usize{width} * height) {
        return error<TextureHandle>(
            ErrorKind::InvalidArgument,
            std::format("An image of {} by {} cannot have {} pixels", width, height, image.pixels.size()));
    }

    impl_->make_current();
    forget_errors();
    GLuint name = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &name);
    const auto gl_width = static_cast<GLsizei>(width);
    const auto gl_height = static_cast<GLsizei>(height);
    glTextureStorage2D(name, 1, GL_RGBA8, gl_width, gl_height);
    glTextureSubImage2D(name, 0, 0, 0, gl_width, gl_height, GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
    const GLint gl_filter = filter == Filter::Linear ? GL_LINEAR : GL_NEAREST;
    glTextureParameteri(name, GL_TEXTURE_MIN_FILTER, gl_filter);
    glTextureParameteri(name, GL_TEXTURE_MAG_FILTER, gl_filter);
    glTextureParameteri(name, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(name, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (has_failed()) {
        glDeleteTextures(1, &name);
        return error<TextureHandle>(ErrorKind::OutOfMemory,
                                    std::format("There is no memory for a texture of {} by {}", width, height));
    }
    const TextureHandle handle{new_id()};
    impl_->textures.emplace(handle.id, name);
    return GraphicsResult<TextureHandle>::Ok(handle);
}

void Device::destroy_texture(TextureHandle handle) {
    const auto found = impl_->textures.find(handle.id);
    if (found == impl_->textures.end()) return;
    impl_->make_current();
    glDeleteTextures(1, &found->second);
    impl_->textures.erase(found);
}

bool Device::has_texture(TextureHandle texture) const { return impl_->textures.contains(texture.id); }

void Device::begin_frame() {
    impl_->make_current();
    const auto [width, height] = size();
    glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    impl_->draw_calls = 0;
    impl_->timer.begin_frame();
}

FrameStats Device::end_frame() {
    impl_->make_current();
    impl_->timer.end_frame();
    return {.draw_calls = impl_->draw_calls, .gpu_time_ms = impl_->timer.milliseconds()};
}

void Device::clear(Color color) {
    impl_->make_current();
    // Without this, glClear() would leave the depths as they are.
    change(impl_->bound.depth_write, true, [] { glDepthMask(GL_TRUE); });
    const auto channel = [](u8 value) { return static_cast<f32>(value) / 255.0f; };
    glClearColor(channel(color.r), channel(color.g), channel(color.b), channel(color.a));
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Device::set_shader(ShaderHandle shader) { impl_->requested.shader = shader; }

void Device::set_vertex_layout(const VertexLayout& layout) {
    if (layout.size() > vertex_buffer_slot_count) {
        LOG_ERROR("A vertex layout can have {} buffers and this one has {}", vertex_buffer_slot_count, layout.size());
        impl_->requested.vertex_array.reset();
        return;
    }
    // One for each different layout. A program has few of them, and asks for
    // the same ones in every frame.
    std::vector<VertexArray>& vertex_arrays = impl_->vertex_arrays;
    const auto found = std::ranges::find(vertex_arrays, layout, &VertexArray::layout);
    impl_->requested.vertex_array = static_cast<usize>(found - vertex_arrays.begin());
    if (found != vertex_arrays.end()) return;

    impl_->make_current();
    GLuint name = 0;
    glCreateVertexArrays(1, &name);
    for (u32 slot = 0; slot < layout.size(); ++slot) {
        glVertexArrayBindingDivisor(name, slot, layout[slot].per_instance ? 1 : 0);
        for (const VertexAttribute& attribute : layout[slot].attributes) add_attribute(name, slot, attribute);
    }
    vertex_arrays.push_back({.layout = layout, .name = name, .buffers = {}, .indices = {}});
}

void Device::set_vertex_buffer(u32 slot, BufferHandle buffer, usize offset) {
    if (slot >= vertex_buffer_slot_count) {
        LOG_ERROR("There are {} slots for vertex buffers, and {} is not one of them", vertex_buffer_slot_count, slot);
        return;
    }
    impl_->requested.vertex_buffers[slot] = {.buffer = buffer, .offset = offset};
}

void Device::set_index_buffer(BufferHandle buffer) { impl_->requested.indices = buffer; }

void Device::set_render_state(const RenderState& state) { impl_->requested.state = state; }

void Device::bind_texture(u32 slot, TextureHandle texture) {
    if (slot >= texture_slot_count) {
        LOG_ERROR("There are {} slots for textures, and {} is not one of them", texture_slot_count, slot);
        return;
    }
    impl_->requested.textures[slot] = texture;
}

void Device::bind_uniform_buffer(u32 slot, BufferHandle buffer, usize offset, usize size) {
    if (slot >= uniform_slot_count) {
        LOG_ERROR("There are {} slots for uniform buffers, and {} is not one of them", uniform_slot_count, slot);
        return;
    }
    impl_->requested.uniforms[slot] = {.buffer = buffer, .offset = offset, .size = size};
}

void Device::draw(const DrawCommand& command) {
    if (!impl_->prepare_drawing(false)) return;
    glDrawArraysInstancedBaseInstance(opengl_topology(command.topology), static_cast<GLint>(command.first_vertex),
                                      static_cast<GLsizei>(command.vertex_count),
                                      static_cast<GLsizei>(command.instance_count), command.first_instance);
    ++impl_->draw_calls;
}

void Device::draw_indexed(const DrawIndexedCommand& command) {
    if (!impl_->prepare_drawing(true)) return;
    // OpenGL takes the place of the first index as if it were a pointer.
    // NOLINTNEXTLINE(performance-no-int-to-ptr)
    const auto* const first = reinterpret_cast<const void*>(usize{command.first_index} * sizeof(u32));
    glDrawElementsInstancedBaseVertexBaseInstance(
        opengl_topology(command.topology), static_cast<GLsizei>(command.index_count), GL_UNSIGNED_INT, first,
        static_cast<GLsizei>(command.instance_count), command.vertex_offset, command.first_instance);
    ++impl_->draw_calls;
}

Image Device::read_pixels() {
    impl_->make_current();
    Image image;
    image.size = size();
    const usize width = image.size.width;
    image.pixels.resize(width * image.size.height);
    if (image.pixels.empty()) return image;  // a minimized window
    glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(image.size.height), GL_RGBA, GL_UNSIGNED_BYTE,
                 image.pixels.data());
    // OpenGL starts with the row at the bottom.
    for (usize top = 0, bottom = image.size.height; top + 1 < bottom; ++top) {
        --bottom;
        std::swap_ranges(&image.pixels[top * width], &image.pixels[top * width] + width, &image.pixels[bottom * width]);
    }
    return image;
}

void Device::forget_state() {
    impl_->bound = {};
    for (VertexArray& vertex_array : impl_->vertex_arrays) {
        vertex_array.buffers = {};
        vertex_array.indices.reset();
    }
}

}  // namespace ecscope::graphics
