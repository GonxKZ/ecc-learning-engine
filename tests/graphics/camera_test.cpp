#include <ecscope/graphics/camera.hpp>

#include <gtest/gtest.h>

#include <numbers>

namespace {

using namespace ecscope::graphics;

constexpr Size window{160, 120};
constexpr f32 quarter_turn = std::numbers::pi_v<f32> / 2.0f;

void expect_near(Vec2 value, Vec2 expected, f32 margin = 0.001f) {
    EXPECT_NEAR(value.x, expected.x, margin);
    EXPECT_NEAR(value.y, expected.y, margin);
}

TEST(CameraTest, ItsPositionIsSeenInTheMiddleOfTheWindow) {
    const Camera2D camera{.position = {5.0f, 7.0f}, .zoom = 3.0f, .rotation = 1.0f};
    expect_near(camera.world_to_screen({5.0f, 7.0f}, window), {80.0f, 60.0f});
}

TEST(CameraTest, TheWorldGrowsUpwardsAndTheWindowDownwards) {
    const Camera2D camera{.position = {5.0f, 7.0f}, .zoom = 10.0f};
    expect_near(camera.world_to_screen({6.0f, 9.0f}, window), {90.0f, 40.0f});
}

TEST(CameraTest, WhatIsSeenTurnsTheOtherWayThanTheCamera) {
    // Turned to its left, what was at its right is now below.
    const Camera2D camera{.zoom = 10.0f, .rotation = quarter_turn};
    expect_near(camera.world_to_screen({1.0f, 0.0f}, window), {80.0f, 70.0f});
    expect_near(camera.world_to_screen({0.0f, 1.0f}, window), {90.0f, 60.0f});
}

TEST(CameraTest, APlaceOfTheWindowIsAPlaceOfTheWorld) {
    const Camera2D camera{.position = {5.0f, 7.0f}, .zoom = 10.0f};
    expect_near(camera.screen_to_world({90.0f, 40.0f}, window), {6.0f, 9.0f});

    for (const Camera2D& any : {Camera2D{}, Camera2D{.position = {-3.0f, 2.0f}, .zoom = 0.5f, .rotation = 2.0f},
                                Camera2D{.position = {5000.0f, -5000.0f}, .zoom = 20.0f, .rotation = -1.0f}}) {
        for (const Vec2 place : {Vec2{0.0f, 0.0f}, Vec2{160.0f, 120.0f}, Vec2{33.0f, 101.0f}}) {
            expect_near(any.world_to_screen(any.screen_to_world(place, window), window), place, 0.02f);
        }
    }
}

}  // namespace
