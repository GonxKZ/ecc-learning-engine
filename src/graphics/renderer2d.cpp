#include <ecscope/graphics/renderer2d.hpp>

#include <ecscope/core/log.hpp>

#include "detail/rotation.hpp"
#include "shaders/shapes.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace ecscope::graphics {

namespace {

// The shader has the same numbers.
enum class Kind : u32 { Plain, Textured, Circle };

// What the shader gets of each shape. The places are those of OpenGL, which go
// from -1 to 1 in the window.
struct Instance {
    Vec2 center;
    Vec2 right;  // from the center to the middle of the right side
    Vec2 up;     // from the center to the middle of the upper side
    Vec2 uv_upper_left;
    Vec2 uv_lower_right;
    Color color;
    Kind kind;
};

VertexLayout layout_of_instance() {
    return {{.stride = sizeof(Instance),
             .per_instance = true,
             .attributes = {{0, VertexFormat::Float2, offsetof(Instance, center)},
                            {1, VertexFormat::Float2, offsetof(Instance, right)},
                            {2, VertexFormat::Float2, offsetof(Instance, up)},
                            {3, VertexFormat::Float4, offsetof(Instance, uv_upper_left)},
                            {4, VertexFormat::Color, offsetof(Instance, color)},
                            {5, VertexFormat::UnsignedInt, offsetof(Instance, kind)}}}};
}

struct Shape {
    Instance instance;
    TextureHandle texture;
    f32 z_order;
};

// Shapes that follow one another and are drawn at once.
struct Batch {
    TextureHandle texture{};  // none until one of them has it
    u32 first{0};
    u32 count{0};
};

// From the world to the places of OpenGL.
struct View {
    Vec2 position{};
    detail::Rotation rotation{0.0f};
    Vec2 scale{};

    Vec2 of_vector(Vec2 vector) const {
        const Vec2 turned = rotation.undo(vector);
        return {turned.x * scale.x, turned.y * scale.y};
    }
    // A number that is far from zero has fewer decimals, so the position of the
    // camera is taken away before anything else.
    Vec2 of_place(Vec2 place) const { return of_vector(place - position); }
};

bool is_seen(const Instance& shape) {
    const f32 reach_x = std::abs(shape.right.x) + std::abs(shape.up.x);
    const f32 reach_y = std::abs(shape.right.y) + std::abs(shape.up.y);
    // With an infinite or missing number, one of these is false.
    return std::abs(shape.center.x) - reach_x < 1.0f && std::abs(shape.center.y) - reach_y < 1.0f &&
           std::isfinite(reach_x + reach_y);
}

}  // namespace

struct Renderer2D::Impl {
    explicit Impl(std::shared_ptr<Device> used_device)
        : device(std::move(used_device)) {}

    std::shared_ptr<Device> device;
    ShaderHandle shader;
    TextureHandle white;  // the shader needs one, even if no shape of the batch has it
    BufferHandle buffer;
    usize buffer_capacity{0};  // in instances

    // Of the camera that has begun.
    bool has_camera{false};
    View view;
    f32 pixel{1.0f};  // the size of one, in units of the world
    u32 submitted{0};
    std::vector<Shape> shapes;

    // These two are here to not reserve their memory for each camera.
    std::vector<Instance> instances;
    std::vector<Batch> batches;

    void add(Instance shape, TextureHandle texture, f32 z_order);
    void make_batches();
    bool upload();
};

// The shape comes with the places and the vectors of the world.
void Renderer2D::Impl::add(Instance shape, TextureHandle texture, f32 z_order) {
    if (!has_camera) {
        LOG_ERROR("A shape has not been drawn: begin_camera() has not been called");
        return;
    }
    ++submitted;
    shape.center = view.of_place(shape.center);
    shape.right = view.of_vector(shape.right);
    shape.up = view.of_vector(shape.up);
    if (is_seen(shape) && !std::isnan(z_order)) shapes.push_back({shape, texture, z_order});
}

void Renderer2D::Impl::make_batches() {
    instances.clear();
    batches.clear();
    std::ranges::stable_sort(shapes, {}, &Shape::z_order);
    u32 without_texture = 0;
    for (const Shape& shape : shapes) {
        if (shape.texture && !device->has_texture(shape.texture)) {
            ++without_texture;
            continue;
        }
        const bool fits =
            !batches.empty() && (!shape.texture || !batches.back().texture || shape.texture == batches.back().texture);
        if (!fits) batches.push_back({.first = static_cast<u32>(instances.size())});
        if (shape.texture) batches.back().texture = shape.texture;
        ++batches.back().count;
        instances.push_back(shape.instance);
    }
    if (without_texture > 0) {
        LOG_ERROR("{} sprites have not been drawn: their textures have been destroyed", without_texture);
    }
}

// Leaves the instances in the buffer, or says in the log why it cannot.
bool Renderer2D::Impl::upload() {
    if (instances.size() > buffer_capacity) {
        const usize capacity = std::bit_ceil(instances.size());
        const auto larger = device->create_buffer({.size = capacity * sizeof(Instance), .usage = BufferUsage::Dynamic});
        if (larger.is_err()) {
            LOG_ERROR("{} shapes have not been drawn: {}", instances.size(), larger.unwrap_err().message);
            return false;
        }
        device->destroy_buffer(buffer);
        buffer = larger.unwrap();
        buffer_capacity = capacity;
    }
    const auto written = device->update_buffer(buffer, 0, std::as_bytes(std::span(instances)));
    return written.is_ok();
}

Renderer2D::Renderer2D(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

GraphicsResult<std::shared_ptr<Renderer2D>> Renderer2D::create(std::shared_ptr<Device> device) {
    using Result = GraphicsResult<std::shared_ptr<Renderer2D>>;
    if (!device) return Result::Err({ErrorKind::InvalidArgument, "A renderer needs a device"});

    // What the device gives is destroyed with the renderer, also if the next step fails.
    std::shared_ptr<Renderer2D> renderer(new Renderer2D(std::make_unique<Impl>(std::move(device))));
    Impl& impl = *renderer->impl_;
    auto shader = impl.device->create_shader(shaders::shapes_vertex, shaders::shapes_fragment, "shapes");
    if (shader.is_err()) return Result::Err(std::move(shader).unwrap_err());
    impl.shader = shader.unwrap();
    auto white = impl.device->create_texture({.size = {1, 1}, .pixels = {Color::white()}});
    if (white.is_err()) return Result::Err(std::move(white).unwrap_err());
    impl.white = white.unwrap();
    return Result::Ok(std::move(renderer));
}

Renderer2D::~Renderer2D() {
    impl_->device->destroy_buffer(impl_->buffer);
    impl_->device->destroy_texture(impl_->white);
    impl_->device->destroy_shader(impl_->shader);
}

void Renderer2D::begin_camera(const Camera2D& camera) {
    if (impl_->has_camera) {
        LOG_ERROR("{} shapes have not been drawn: end_camera() has not been called", impl_->submitted);
    }
    const auto [width, height] = impl_->device->size();
    impl_->has_camera = true;
    impl_->view = {
        .position = camera.position,
        .rotation = detail::Rotation(camera.rotation),
        .scale = {2.0f * camera.zoom / static_cast<f32>(width), 2.0f * camera.zoom / static_cast<f32>(height)}};
    impl_->pixel = 1.0f / std::abs(camera.zoom);
    impl_->submitted = 0;
    impl_->shapes.clear();
}

CameraStats Renderer2D::end_camera() {
    if (!impl_->has_camera) {
        LOG_ERROR("begin_camera() has not been called");
        return {};
    }
    impl_->has_camera = false;
    CameraStats stats{.submitted = impl_->submitted};
    impl_->make_batches();
    if (impl_->batches.empty() || !impl_->upload()) return stats;

    Device& device = *impl_->device;
    device.set_shader(impl_->shader);
    device.set_vertex_layout(layout_of_instance());
    device.set_vertex_buffer(0, impl_->buffer);
    device.set_render_state({.depth_write = false, .blend = true});
    for (const Batch& batch : impl_->batches) {
        device.bind_texture(0, batch.texture ? batch.texture : impl_->white);
        device.draw({.topology = Topology::TriangleStrip,
                     .vertex_count = 4,
                     .instance_count = batch.count,
                     .first_instance = batch.first});
    }
    stats.drawn = static_cast<u32>(impl_->instances.size());
    stats.draw_calls = static_cast<u32>(impl_->batches.size());
    return stats;
}

void Renderer2D::draw_rectangle(Vec2 center, Vec2 size, Color color, f32 rotation, f32 z_order) {
    draw_sprite(Transform{center, rotation}, {.size = size, .color_modulation = color, .z_order = z_order});
}

void Renderer2D::draw_sprite(const Transform& transform, const Sprite& sprite) {
    if (!sprite.visible) return;
    const detail::Rotation rotation(transform.rotation);
    // A vector that is given as a part of the size of the sprite.
    const auto vector = [&](f32 x, f32 y) {
        return rotation.apply({x * sprite.size.x * transform.scale.x, y * sprite.size.y * transform.scale.y});
    };
    const UVRect& uv = sprite.uv_rect;
    Vec2 upper_left{uv.u, uv.v};
    Vec2 lower_right{uv.u + uv.width, uv.v + uv.height};
    if (sprite.flip_horizontal) std::swap(upper_left.x, lower_right.x);
    if (sprite.flip_vertical) std::swap(upper_left.y, lower_right.y);
    impl_->add({.center = transform.position + vector(0.5f - sprite.pivot.x, 0.5f - sprite.pivot.y),
                .right = vector(0.5f, 0.0f),
                .up = vector(0.0f, 0.5f),
                .uv_upper_left = upper_left,
                .uv_lower_right = lower_right,
                .color = sprite.color_modulation,
                .kind = sprite.texture ? Kind::Textured : Kind::Plain},
               sprite.texture, sprite.z_order);
}

void Renderer2D::draw_circle(Vec2 center, f32 radius, Color color, f32 z_order) {
    impl_->add({.center = center,
                .right = {radius, 0.0f},
                .up = {0.0f, radius},
                .uv_upper_left = {},
                .uv_lower_right = {},
                .color = color,
                .kind = Kind::Circle},
               {}, z_order);
}

void Renderer2D::draw_line(Vec2 from, Vec2 to, Color color, f32 thickness, f32 z_order) {
    const Vec2 along = (to - from) / 2.0f;
    // A thinner one would be lost where it passes between two pixels.
    const f32 aside = std::max(thickness, impl_->pixel) / 2.0f / along.length();
    impl_->add({.center = from + along,
                .right = along,
                .up = Vec2{-along.y, along.x} * aside,
                .uv_upper_left = {},
                .uv_lower_right = {},
                .color = color,
                .kind = Kind::Plain},
               {}, z_order);
}

}  // namespace ecscope::graphics
