#include <ecscope/ecs/components/transform.hpp>

#include <gtest/gtest.h>

#include <numbers>

namespace {

using ecscope::ecs::components::Transform;
using ecscope::ecs::components::Vec2;

constexpr float quarter_turn = std::numbers::pi_v<float> / 2;

TEST(Transform, ScalesThenRotatesThenTranslates) {
    const Transform transform(Vec2(10, 0), quarter_turn, Vec2(2, 3));

    // (1, 0) becomes (2, 0), then (0, 2) and then (10, 2).
    const Vec2 point = transform.transform_point(Vec2(1, 0));

    EXPECT_NEAR(point.x, 10, 1e-5);
    EXPECT_NEAR(point.y, 2, 1e-5);
}

TEST(Transform, TheInverseGivesThePointBack) {
    const Transform transform(Vec2(-4, 7), 0.6f, Vec2(2, 0.5f));

    const Vec2 point = transform.inverse_transform_point(transform.transform_point(Vec2(3, -5)));

    EXPECT_NEAR(point.x, 3, 1e-4);
    EXPECT_NEAR(point.y, -5, 1e-4);
}

TEST(Vec2, TheNormalizedVectorHasLengthOneUnlessItIsZero) {
    const Vec2 unit = Vec2(3, 4).normalized();
    EXPECT_FLOAT_EQ(unit.x, 0.6f);
    EXPECT_FLOAT_EQ(unit.y, 0.8f);
    EXPECT_EQ(Vec2::zero().normalized().length(), 0);
}

}  // namespace
