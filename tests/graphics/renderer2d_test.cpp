#include <ecscope/graphics/renderer2d.hpp>

#include <gtest/gtest.h>

#include "opengl_objects.hpp"
#include "png_writer.hpp"
#include "renderer2d_fixture.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace ecscope::graphics;

constexpr f32 quarter_turn = std::numbers::pi_v<f32> / 2.0f;
constexpr f32 nan = std::numeric_limits<f32>::quiet_NaN();
constexpr f32 infinity = std::numeric_limits<f32>::infinity();

// With the camera as it comes, a unit is a pixel and the origin is in the
// middle of the window, between the pixels 79 and 80 and between 59 and 60.
class Renderer2DTest : public ecscope::tests::Renderer2DFixture {
protected:
    // Draws a frame over black and returns what is seen.
    template <typename Function>
    Image draw(Function&& shapes, const Camera2D& camera = {}) {
        device().begin_frame();
        device().clear(Color::black());
        renderer().begin_camera(camera);
        shapes();
        stats_ = renderer().end_camera();
        EXPECT_EQ(device().end_frame().draw_calls, stats_.draw_calls);
        return device().read_pixels();
    }
    const CameraStats& stats() const { return stats_; }

    TextureHandle create_texture(const Image& image) {
        auto texture = device().create_texture(image);
        EXPECT_TRUE(texture.is_ok()) << texture.unwrap_err().message;
        return texture.is_ok() ? texture.unwrap() : TextureHandle{};
    }
    TextureHandle create_texture(Color color) { return create_texture({.size = {1, 1}, .pixels = {color}}); }

    // The function says which color each pixel should have, or none if it could
    // have several.
    template <typename Function>
    static void expect_pixels(const Image& image, Function&& expected) {
        u32 wrong = 0;
        for (u32 y = 0; y < image.size.height; ++y) {
            for (u32 x = 0; x < image.size.width; ++x) {
                const std::optional<Color> color = expected(x, y);
                if (!color || image.at(x, y) == *color) continue;
                ++wrong;
                if (wrong == 1) {
                    EXPECT_EQ(image.at(x, y), *color) << "in the pixel " << x << ", " << y;
                }
            }
        }
        EXPECT_EQ(wrong, 0u) << "pixels are wrong";
    }

private:
    CameraStats stats_;
};

TEST_F(Renderer2DTest, ItNeedsADevice) {
    const auto created = Renderer2D::create(nullptr);
    ASSERT_TRUE(created.is_err());
    EXPECT_EQ(created.unwrap_err().kind, ErrorKind::InvalidArgument);
}

TEST_F(Renderer2DTest, ItDoesNotLeaveAnythingInTheCard) {
    using ecscope::tests::count_opengl_objects;
    const auto draw_circle = [&] { renderer().draw_circle({0.0f, 0.0f}, 10.0f, Color::red()); };
    // The device keeps the layout of the vertices for the next renderer.
    draw(draw_circle);
    const int before = count_opengl_objects();
    auto created = Renderer2D::create(shared_device());
    ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
    std::shared_ptr<Renderer2D> other = std::move(created).unwrap();
    // More shapes each time, so it needs a larger buffer.
    for (const int shapes : {1, 10, 100}) {
        other->begin_camera({});
        for (int i = 0; i < shapes; ++i) other->draw_circle({0.0f, 0.0f}, 10.0f, Color::red());
        EXPECT_EQ(other->end_camera().draw_calls, 1u);
        // Its buffer, its shader and the texture of what has none.
        EXPECT_EQ(count_opengl_objects(), before + 3);
    }
    other.reset();
    // OpenGL keeps the shader that it is using until it is told to use another.
    draw(draw_circle);
    EXPECT_EQ(count_opengl_objects(), before);
}

TEST_F(Renderer2DTest, ARectangleIsSeenOverTheBackground) {
    const Image image = draw([&] { renderer().draw_rectangle({10.0f, 5.0f}, {40.0f, 30.0f}, Color::red()); });
    EXPECT_EQ(image.at(90, 55), Color::red());
    EXPECT_EQ(image.at(0, 0), Color::black());
    expect_pixels(image,
                  [](u32 x, u32 y) { return x >= 70 && x < 110 && y >= 40 && y < 70 ? Color::red() : Color::black(); });
}

TEST_F(Renderer2DTest, EachPixelOfAPngIsInItsPlace) {
    using namespace ecscope::tests;
    // Four by four, and no two pixels alike.
    Bytes rows;
    Image original{.size = {4, 4}, .pixels = {}};
    for (int y = 0; y < 4; ++y) {
        rows.push_back(std::byte{0});
        for (int x = 0; x < 4; ++x) {
            append(rows, bytes_of({x * 80, y * 80, 255 - x * 20, 255}));
            original.pixels.push_back(
                {static_cast<u8>(x * 80), static_cast<u8>(y * 80), static_cast<u8>(255 - x * 20)});
        }
    }
    const auto png = decode_png(png_file({.width = 4, .height = 4}, rows));
    ASSERT_TRUE(png.is_ok()) << png.unwrap_err().message;
    const TextureHandle texture = create_texture(png.unwrap());

    const Image image =
        draw([&] { renderer().draw_sprite(Transform{0.0f, 0.0f}, {.texture = texture, .size = {80.0f, 80.0f}}); });
    expect_pixels(image, [&](u32 x, u32 y) {
        if (x < 40 || x >= 120 || y < 20 || y >= 100) return Color::black();
        return original.at((x - 40) / 20, (y - 20) / 20);
    });
}

TEST_F(Renderer2DTest, ACircleIsRound) {
    const Image image = draw([&] { renderer().draw_circle({10.0f, -5.0f}, 30.0f, Color::green()); });
    expect_pixels(image, [](u32 x, u32 y) -> std::optional<Color> {
        const f32 distance = std::hypot(static_cast<f32>(x) + 0.5f - 90.0f, static_cast<f32>(y) + 0.5f - 65.0f);
        if (distance < 29.0f) return Color::green();
        if (distance > 31.0f) return Color::black();
        return std::nullopt;  // the edge is mixed with the background
    });
}

TEST_F(Renderer2DTest, ALineGoesFromOnePlaceToTheOther) {
    // From below on the left to above on the right.
    const Image image = draw([&] { renderer().draw_line({-40.0f, -30.0f}, {40.0f, 30.0f}, Color::blue(), 8.0f); });
    expect_pixels(image, [](u32 x, u32 y) -> std::optional<Color> {
        // The line has a length of 100, and its direction is (0.8, 0.6).
        const Vec2 from_the_middle{static_cast<f32>(x) + 0.5f - 80.0f, 60.0f - static_cast<f32>(y) - 0.5f};
        const f32 along = std::abs(from_the_middle.x * 0.8f + from_the_middle.y * 0.6f);
        const f32 aside = std::abs(from_the_middle.x * 0.6f - from_the_middle.y * 0.8f);
        if (along < 49.0f && aside < 3.0f) return Color::blue();
        if (along > 51.0f || aside > 5.0f) return Color::black();
        return std::nullopt;
    });
}

TEST_F(Renderer2DTest, AThinLineDoesNotHaveHoles) {
    // From side to side of the window, and from top to bottom, with many slopes.
    for (int slope = 0; slope < 160; ++slope) {
        const f32 rise = 0.37f * static_cast<f32>(slope);
        const Image image = draw([&] { renderer().draw_line({-90.0f, -rise}, {90.0f, rise}, Color::green()); });
        for (u32 x = 0; x < image.size.width; ++x) {
            u32 found = 0;
            for (u32 y = 0; y < image.size.height; ++y) found += image.at(x, y) == Color::green() ? 1 : 0;
            ASSERT_GE(found, 1u) << "in the column " << x << " with a rise of " << rise;
        }
    }
    for (int slope = 0; slope < 190; ++slope) {
        const f32 advance = 0.37f * static_cast<f32>(slope);
        const Image image = draw(
            [&] { renderer().draw_line({-10.0f * advance, -700.0f}, {10.0f * advance, 700.0f}, Color::green(), 1.0f); },
            {.zoom = 0.1f});
        for (u32 y = 0; y < image.size.height; ++y) {
            u32 found = 0;
            for (u32 x = 0; x < image.size.width; ++x) found += image.at(x, y) == Color::green() ? 1 : 0;
            ASSERT_GE(found, 1u) << "in the row " << y << " with an advance of " << advance;
        }
    }
}

TEST_F(Renderer2DTest, WhatIsTurnedGoesCounterClockwise) {
    const auto expect_diagonal = [](const Image& image) {
        EXPECT_EQ(image.at(105, 35), Color::red());
        EXPECT_EQ(image.at(55, 85), Color::red());
        EXPECT_EQ(image.at(105, 85), Color::black());
        EXPECT_EQ(image.at(55, 35), Color::black());
    };
    expect_diagonal(
        draw([&] { renderer().draw_rectangle({0.0f, 0.0f}, {80.0f, 10.0f}, Color::red(), quarter_turn / 2.0f); }));
    expect_diagonal(draw([&] {
        renderer().draw_sprite(Transform{0.0f, 0.0f, quarter_turn / 2.0f},
                               {.size = {80.0f, 10.0f}, .color_modulation = Color::red()});
    }));
}

// Two by two pixels: red and green above, blue and white below.
class SpriteTest : public Renderer2DTest {
protected:
    // The colors that are seen at the corners of a square of 80 pixels in the
    // middle of the window: those above and those below, from left to right.
    using Corners = std::array<Color, 4>;

    Corners corners_of(Sprite sprite, const Transform& transform = {}) {
        if (!sprite.texture) {
            sprite.texture = create_texture(
                {.size = {2, 2}, .pixels = {Color::red(), Color::green(), Color::blue(), Color::white()}});
        }
        sprite.size = {80.0f, 80.0f};
        const Image image = draw([&] { renderer().draw_sprite(transform, sprite); });
        return {image.at(41, 21), image.at(118, 21), image.at(41, 98), image.at(118, 98)};
    }
};

TEST_F(SpriteTest, ShowsItsWholeTexture) {
    EXPECT_EQ(corners_of({}), (Corners{Color::red(), Color::green(), Color::blue(), Color::white()}));
}

TEST_F(SpriteTest, CanShowAPartOfItsTexture) {
    EXPECT_EQ(corners_of({.uv_rect = UVRect::from_pixels(1, 0, 1, 2, {2, 2})}),
              (Corners{Color::green(), Color::green(), Color::white(), Color::white()}));
    EXPECT_EQ(corners_of({.uv_rect = UVRect::from_pixels(0, 1, 2, 1, {2, 2})}),
              (Corners{Color::blue(), Color::white(), Color::blue(), Color::white()}));
}

TEST_F(SpriteTest, CanBeFlipped) {
    EXPECT_EQ(corners_of({.flip_horizontal = true}),
              (Corners{Color::green(), Color::red(), Color::white(), Color::blue()}));
    EXPECT_EQ(corners_of({.flip_vertical = true}),
              (Corners{Color::blue(), Color::white(), Color::red(), Color::green()}));
    EXPECT_EQ(corners_of({}, Transform{{0.0f, 0.0f}, 0.0f, {-1.0f, 1.0f}}),
              (Corners{Color::green(), Color::red(), Color::white(), Color::blue()}));
}

TEST_F(SpriteTest, ItsPivotIsWhatIsAtItsPosition) {
    const Corners whole{Color::red(), Color::green(), Color::blue(), Color::white()};
    EXPECT_EQ(corners_of({.pivot = {0.0f, 0.0f}}, Transform{-40.0f, -40.0f}), whole);
    EXPECT_EQ(corners_of({.pivot = {1.0f, 1.0f}}, Transform{40.0f, 40.0f}), whole);
    // It turns around it: a quarter turn puts the bottom at the right.
    EXPECT_EQ(corners_of({.pivot = {0.0f, 0.0f}}, Transform{40.0f, -40.0f, quarter_turn}),
              (Corners{Color::green(), Color::white(), Color::red(), Color::blue()}));
}

TEST_F(SpriteTest, HasTheScaleOfItsTransform) {
    const TextureHandle texture = create_texture(Color::white());
    const Image image = draw([&] {
        renderer().draw_sprite(Transform{{0.0f, 0.0f}, 0.0f, {4.0f, 0.5f}},
                               {.texture = texture, .size = {20.0f, 40.0f}});
    });
    expect_pixels(
        image, [](u32 x, u32 y) { return x >= 40 && x < 120 && y >= 50 && y < 70 ? Color::white() : Color::black(); });
}

TEST_F(SpriteTest, ItsColorMultipliesThatOfItsTexture) {
    EXPECT_EQ(corners_of({.color_modulation = {100, 50, 200}}),
              (Corners{Color{100, 0, 0}, Color{0, 50, 0}, Color{0, 0, 200}, Color{100, 50, 200}}));
}

TEST_F(SpriteTest, LetsSeeWhatIsBehindAccordingToItsOpacity) {
    const TextureHandle half = create_texture(Color{255, 0, 0, 128});
    const Image image = draw([&] {
        renderer().draw_rectangle({0.0f, 0.0f}, {80.0f, 80.0f}, Color::blue());
        renderer().draw_sprite(Transform{0.0f, 0.0f}, {.texture = half, .size = {40.0f, 40.0f}});
        renderer().draw_sprite(Transform{0.0f, 0.0f},
                               {.texture = half, .size = {10.0f, 10.0f}, .color_modulation = {255, 255, 255, 0}});
    });
    EXPECT_NEAR(image.at(80, 60).r, 128, 1);
    EXPECT_EQ(image.at(80, 60).g, 0);
    EXPECT_NEAR(image.at(80, 60).b, 127, 1);
    EXPECT_EQ(image.at(80, 60).a, 255);
    EXPECT_EQ(image.at(45, 25), Color::blue());
}

TEST_F(SpriteTest, IsNotDrawnIfItIsNotVisible) {
    const Corners nothing{Color::black(), Color::black(), Color::black(), Color::black()};
    EXPECT_EQ(corners_of({.visible = false}), nothing);
    EXPECT_EQ(stats().draw_calls, 0u);
}

TEST_F(Renderer2DTest, TenThousandSpritesTogetherAreLikeOneByOne) {
    std::mt19937 random(1);
    const auto number = [&](f32 from, f32 to) { return std::uniform_real_distribution(from, to)(random); };
    const auto byte = [&] { return static_cast<u8>(std::uniform_int_distribution(0, 255)(random)); };
    const TextureHandle texture =
        create_texture({.size = {2, 2}, .pixels = {Color::red(), {0, 255, 0, 100}, {0, 0, 255, 200}, Color::white()}});
    std::vector<std::pair<Transform, Sprite>> sprites;
    for (int i = 0; i < 10'000; ++i) {
        sprites.emplace_back(Transform{number(-75.0f, 75.0f), number(-55.0f, 55.0f), number(0.0f, 6.0f)},
                             Sprite{.texture = texture,
                                    .size = {number(1.0f, 12.0f), number(1.0f, 12.0f)},
                                    .color_modulation = {byte(), byte(), byte(), byte()},
                                    .z_order = std::floor(number(0.0f, 100.0f))});
    }

    const Image together = draw([&] {
        for (const auto& [transform, sprite] : sprites) renderer().draw_sprite(transform, sprite);
    });
    EXPECT_EQ(stats().submitted, 10'000u);
    EXPECT_EQ(stats().drawn, 10'000u);
    EXPECT_EQ(stats().draw_calls, 1u);

    std::ranges::stable_sort(sprites, {}, [](const auto& entry) { return entry.second.z_order; });
    device().begin_frame();
    device().clear(Color::black());
    for (const auto& [transform, sprite] : sprites) {
        renderer().begin_camera({});
        renderer().draw_sprite(transform, sprite);
        renderer().end_camera();
    }
    EXPECT_EQ(device().end_frame().draw_calls, 10'000u);
    EXPECT_EQ(device().read_pixels().pixels, together.pixels);

    // And it is a picture with many colors, not an empty window.
    std::set<std::array<u8, 3>> colors;
    for (const Color& color : together.pixels) colors.insert({color.r, color.g, color.b});
    EXPECT_GT(colors.size(), 1000u);
}

TEST_F(Renderer2DTest, TheDepthGoesBeforeTheTexture) {
    // Squares inside one another. The depths of each texture are mixed with
    // those of the others, and they are not asked for in order.
    const std::array textures{create_texture(Color::red()), create_texture(Color::green()),
                              create_texture(Color::blue())};
    const auto square = [&](usize texture, f32 z_order, f32 side) {
        renderer().draw_sprite(Transform{0.0f, 0.0f},
                               {.texture = textures[texture], .size = {side, side}, .z_order = z_order});
    };
    const Image image = draw([&] {
        square(2, 3.0f, 60.0f);
        square(0, 4.0f, 50.0f);
        square(1, 2.0f, 70.0f);
        square(2, 6.0f, 30.0f);
        square(0, 1.0f, 80.0f);
        square(1, 5.0f, 40.0f);
    });
    // From the edge to the middle, every five pixels.
    const std::array expected{Color::red(), Color::green(), Color::blue(), Color::red(), Color::green(), Color::blue()};
    for (u32 i = 0; i < expected.size(); ++i) EXPECT_EQ(image.at(42 + 5 * i, 60), expected[i]) << "square " << i;
    EXPECT_EQ(stats().draw_calls, 6u);
}

TEST_F(Renderer2DTest, EachShapeHasItsDepth) {
    const Image image = draw([&] {
        renderer().draw_circle({0.0f, 0.0f}, 10.0f, Color::green(), 3.0f);
        renderer().draw_line({-20.0f, 0.0f}, {20.0f, 0.0f}, Color::blue(), 20.0f, 2.0f);
        renderer().draw_rectangle({0.0f, 0.0f}, {60.0f, 20.0f}, Color::red(), 0.0f, 1.0f);
        renderer().draw_sprite(Transform{0.0f, 0.0f}, {.size = {80.0f, 20.0f}});
    });
    EXPECT_EQ(image.at(80, 60), Color::green());
    EXPECT_EQ(image.at(65, 60), Color::blue());
    EXPECT_EQ(image.at(55, 60), Color::red());
    EXPECT_EQ(image.at(45, 60), Color::white());
}

TEST_F(Renderer2DTest, WithTheSameDepthTheLastOneIsInFront) {
    const TextureHandle red = create_texture(Color::red());
    const TextureHandle green = create_texture(Color::green());
    for (const auto& [first, second, seen] :
         {std::tuple{red, green, Color::green()}, std::tuple{green, red, Color::red()}}) {
        const Image image = draw([&] {
            renderer().draw_rectangle({0.0f, 0.0f}, {50.0f, 50.0f}, Color::white());
            renderer().draw_sprite(Transform{0.0f, 0.0f}, {.texture = first, .size = {40.0f, 40.0f}});
            renderer().draw_sprite(Transform{0.0f, 0.0f}, {.texture = second, .size = {40.0f, 40.0f}});
        });
        EXPECT_EQ(image.at(80, 60), seen);
    }
}

TEST_F(Renderer2DTest, WhatHasNoTextureGoesInTheBatchOfTheOthers) {
    const TextureHandle texture = create_texture(Color::white());
    const Image image = draw([&] {
        renderer().draw_rectangle({-60.0f, 0.0f}, {10.0f, 10.0f}, Color::red());
        for (int i = 0; i < 10; ++i) {
            renderer().draw_sprite(Transform{-30.0f, 0.0f}, {.texture = texture, .size = {10.0f, 10.0f}});
            renderer().draw_circle({0.0f, 0.0f}, 5.0f, Color::green());
            renderer().draw_line({25.0f, 0.0f}, {35.0f, 0.0f}, Color::blue(), 10.0f);
            renderer().draw_sprite(Transform{60.0f, 0.0f}, {.size = {10.0f, 10.0f}, .color_modulation = Color::red()});
        }
    });
    EXPECT_EQ(stats().draw_calls, 1u);
    EXPECT_EQ(image.at(20, 60), Color::red());
    EXPECT_EQ(image.at(50, 60), Color::white());
    EXPECT_EQ(image.at(80, 60), Color::green());
    EXPECT_EQ(image.at(110, 60), Color::blue());
    EXPECT_EQ(image.at(140, 60), Color::red());
}

TEST_F(Renderer2DTest, OnlyWhatTheCameraSeesReachesTheCard) {
    const auto drawn = [&](Vec2 center, Vec2 size, f32 rotation = 0.0f) {
        draw([&] { renderer().draw_rectangle(center, size, Color::red(), rotation); });
        EXPECT_EQ(stats().submitted, 1u);
        EXPECT_EQ(stats().draw_calls, stats().drawn);
        return stats().drawn == 1;
    };
    // Those that only have an edge in the window, and those that do not reach it.
    const Vec2 size{20.0f, 20.0f};
    EXPECT_TRUE(drawn({-89.0f, 0.0f}, size));
    EXPECT_TRUE(drawn({89.0f, 0.0f}, size));
    EXPECT_TRUE(drawn({0.0f, -69.0f}, size));
    EXPECT_TRUE(drawn({0.0f, 69.0f}, size));
    EXPECT_FALSE(drawn({-91.0f, 0.0f}, size));
    EXPECT_FALSE(drawn({91.0f, 0.0f}, size));
    EXPECT_FALSE(drawn({0.0f, -71.0f}, size));
    EXPECT_FALSE(drawn({0.0f, 71.0f}, size));
    // Turned, its corner gets there.
    EXPECT_TRUE(drawn({91.0f, 0.0f}, size, quarter_turn / 2.0f));
    // It covers the window and its center is far from it.
    EXPECT_TRUE(drawn({3000.0f, 0.0f}, {8000.0f, 10.0f}));
}

TEST_F(Renderer2DTest, WhatIsFarFromTheOriginIsSeenFromThere) {
    // The second one is where a float only has whole numbers.
    for (const f32 distance : {5000.0f, 12'345'678.0f}) {
        const Camera2D camera{.position = {distance, -distance}, .zoom = 2.0f};
        const Image image = draw(
            [&] {
                renderer().draw_rectangle({0.0f, 0.0f}, {100.0f, 100.0f}, Color::blue());
                renderer().draw_rectangle({distance + 11.0f, -distance}, {20.0f, 10.0f}, Color::red());
            },
            camera);
        expect_pixels(image, [](u32 x, u32 y) {
            return x >= 82 && x < 122 && y >= 50 && y < 70 ? Color::red() : Color::black();
        });
        EXPECT_EQ(stats().drawn, 1u);
    }
}

TEST_F(Renderer2DTest, EachThingIsWhereTheCameraSays) {
    for (const Camera2D& camera : {Camera2D{.position = {3.0f, -2.0f}, .zoom = 10.0f},
                                   Camera2D{.position = {-1.0f, 0.5f}, .zoom = 7.0f, .rotation = 1.0f},
                                   Camera2D{.position = {400.0f, 900.0f}, .zoom = 0.25f, .rotation = -2.5f}}) {
        for (const Vec2 place : {Vec2{40.0f, 30.0f}, Vec2{120.0f, 30.0f}, Vec2{80.0f, 100.0f}}) {
            const Vec2 center = camera.screen_to_world(place, window_size);
            const Image image =
                draw([&] { renderer().draw_circle(center, 5.0f / camera.zoom, Color::green()); }, camera);
            expect_pixels(image, [&](u32 x, u32 y) -> std::optional<Color> {
                const f32 distance =
                    std::hypot(static_cast<f32>(x) + 0.5f - place.x, static_cast<f32>(y) + 0.5f - place.y);
                if (distance < 3.5f) return Color::green();
                if (distance > 6.5f) return Color::black();
                return std::nullopt;
            });
        }
    }
}

TEST_F(Renderer2DTest, ACameraDrawsOverTheOneBefore) {
    device().begin_frame();
    device().clear(Color::black());
    renderer().begin_camera({.position = {1000.0f, 0.0f}});
    renderer().draw_rectangle({1000.0f, 0.0f}, {60.0f, 60.0f}, Color::red(), 0.0f, 9.0f);
    renderer().end_camera();
    renderer().begin_camera({});
    renderer().draw_rectangle({0.0f, 0.0f}, {20.0f, 20.0f}, Color::green());
    renderer().end_camera();
    EXPECT_EQ(device().end_frame().draw_calls, 2u);
    const Image image = device().read_pixels();
    EXPECT_EQ(image.at(55, 60), Color::red());
    EXPECT_EQ(image.at(80, 60), Color::green());
}

TEST_F(Renderer2DTest, ATextureIsNotDestroyedForNotBeingUsed) {
    const TextureHandle texture = create_texture(Color::green());
    for (int frame = 0; frame < 2000; ++frame) {
        device().begin_frame();
        renderer().begin_camera({});
        renderer().draw_rectangle({0.0f, 0.0f}, {1.0f, 1.0f}, Color::red());
        renderer().end_camera();
        device().end_frame();
        window()->swap_buffers();
    }
    const Image image =
        draw([&] { renderer().draw_sprite(Transform{0.0f, 0.0f}, {.texture = texture, .size = {9.0f, 9.0f}}); });
    EXPECT_EQ(image.at(80, 60), Color::green());
}

TEST_F(Renderer2DTest, ADestroyedTextureOnlyLeavesItsOwnSpritesOut) {
    const TextureHandle destroyed = create_texture(Color::red());
    const TextureHandle texture = create_texture(Color::green());
    device().destroy_texture(destroyed);
    const Image image = draw([&] {
        for (int i = 0; i < 100; ++i) {
            renderer().draw_sprite(Transform{0.0f, 0.0f}, {.texture = destroyed, .size = {90.0f, 90.0f}});
        }
        renderer().draw_rectangle({-20.0f, 0.0f}, {10.0f, 10.0f}, Color::blue());
        renderer().draw_sprite(Transform{20.0f, 0.0f}, {.texture = texture, .size = {10.0f, 10.0f}});
    });
    EXPECT_EQ(image.at(80, 60), Color::black());
    EXPECT_EQ(image.at(60, 60), Color::blue());
    EXPECT_EQ(image.at(100, 60), Color::green());
    EXPECT_EQ(stats().drawn, 2u);

    const std::vector<std::string> problems = take_problems();
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find("100 sprites"), std::string::npos) << problems[0];
}

TEST_F(Renderer2DTest, WhatHasNoPlaceIsNotDrawn) {
    const Image image = draw([&] {
        renderer().draw_rectangle({0.0f, 0.0f}, {10.0f, 10.0f}, Color::red());
        for (const f32 wrong : {nan, infinity, -infinity}) {
            renderer().draw_rectangle({wrong, 0.0f}, {50.0f, 50.0f}, Color::white());
            renderer().draw_rectangle({0.0f, 0.0f}, {50.0f, wrong}, Color::white());
            renderer().draw_rectangle({0.0f, 0.0f}, {50.0f, 50.0f}, Color::white(), wrong);
            renderer().draw_circle({0.0f, 0.0f}, wrong, Color::white());
            renderer().draw_line({0.0f, wrong}, {50.0f, 50.0f}, Color::white(), 5.0f);
        }
        renderer().draw_line({0.0f, 0.0f}, {50.0f, 50.0f}, Color::white(), nan);
        renderer().draw_rectangle({0.0f, 0.0f}, {50.0f, 50.0f}, Color::white(), 0.0f, nan);
        renderer().draw_line({5.0f, 5.0f}, {5.0f, 5.0f}, Color::white(), 5.0f);
    });
    expect_pixels(image,
                  [](u32 x, u32 y) { return x >= 75 && x < 85 && y >= 55 && y < 65 ? Color::red() : Color::black(); });
    EXPECT_EQ(stats().drawn, 1u);

    for (const Camera2D& camera : {Camera2D{.position = {nan, 0.0f}}, Camera2D{.zoom = nan}, Camera2D{.rotation = nan},
                                   Camera2D{.zoom = infinity}}) {
        draw([&] { renderer().draw_rectangle({1.0f, 1.0f}, {10.0f, 10.0f}, Color::red()); }, camera);
        EXPECT_EQ(stats().drawn, 0u);
    }
    // Seen by a camera that is turned, all its vectors are infinite.
    draw([&] { renderer().draw_circle({0.0f, 0.0f}, infinity, Color::red()); }, {.rotation = 0.5f});
    EXPECT_EQ(stats().drawn, 0u);
}

TEST_F(Renderer2DTest, DrawingWithoutACameraIsAnError) {
    device().begin_frame();
    device().clear(Color::black());
    renderer().draw_rectangle({0.0f, 0.0f}, {10.0f, 10.0f}, Color::red());
    EXPECT_EQ(take_problems().size(), 1u);
    EXPECT_EQ(renderer().end_camera().submitted, 0u);
    EXPECT_EQ(take_problems().size(), 1u);

    // A camera that was not ended does not leave anything for the next one.
    renderer().begin_camera({});
    renderer().draw_rectangle({0.0f, 0.0f}, {10.0f, 10.0f}, Color::red());
    renderer().begin_camera({});
    EXPECT_EQ(take_problems().size(), 1u);
    EXPECT_EQ(renderer().end_camera().submitted, 0u);
    EXPECT_EQ(device().end_frame().draw_calls, 0u);
}

}  // namespace
