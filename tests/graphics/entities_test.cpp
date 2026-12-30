#include <ecscope/graphics/entities.hpp>

#include <gtest/gtest.h>

#include "renderer2d_fixture.hpp"

namespace {

using namespace ecscope::graphics;
using ecscope::ecs::Entity;
using ecscope::ecs::Registry;

class EntitiesTest : public ecscope::tests::Renderer2DFixture {
protected:
    Registry& registry() { return registry_; }

    Entity create_square(Vec2 position, Color color, f32 z_order = 0.0f) {
        return registry_.create_entity(Transform{position},
                                       Sprite{.size = {20.0f, 20.0f}, .color_modulation = color, .z_order = z_order});
    }

    Image draw() {
        device().begin_frame();
        device().clear(Color::black());
        renderer().begin_camera(first_active_camera(registry_).value_or(Camera2D{}));
        render_entities(renderer(), registry_);
        renderer().end_camera();
        device().end_frame();
        return device().read_pixels();
    }

private:
    Registry registry_;
};

TEST_F(EntitiesTest, ThoseWithATransformAndASpriteAreDrawn) {
    create_square({-40.0f, 0.0f}, Color::red());
    registry().create_entity(Transform{0.0f, 0.0f});
    registry().create_entity(Sprite{.size = {20.0f, 20.0f}});
    // The components can have others with them, and come in another order.
    struct Health {
        int points;
    };
    registry().create_entity(Sprite{.size = {20.0f, 20.0f}, .color_modulation = Color::blue()}, Health{7},
                             Transform{40.0f, 0.0f});
    const Image image = draw();
    EXPECT_EQ(image.at(40, 60), Color::red());
    EXPECT_EQ(image.at(80, 60), Color::black());
    EXPECT_EQ(image.at(120, 60), Color::blue());
}

TEST_F(EntitiesTest, TheirDepthIsThatOfTheirSprite) {
    create_square({0.0f, 0.0f}, Color::red(), 1.0f);
    create_square({0.0f, 0.0f}, Color::blue(), -1.0f);
    EXPECT_EQ(draw().at(80, 60), Color::red());
}

TEST_F(EntitiesTest, TheFirstActiveCameraIsUsed) {
    create_square({5000.0f, 0.0f}, Color::red());
    create_square({0.0f, 0.0f}, Color::green());
    EXPECT_FALSE(first_active_camera(registry()).has_value());

    registry().create_entity(Camera2D{.position = {-5000.0f, 0.0f}, .active = false});
    registry().create_entity(Camera2D{.position = {5000.0f, 0.0f}});
    registry().create_entity(Camera2D{});
    // This one is the last, wherever the registry keeps it.
    registry().create_entity(Camera2D{}, Transform{});
    EXPECT_EQ(first_active_camera(registry()).value_or(Camera2D{}).position.x, 5000.0f);
    EXPECT_EQ(draw().at(80, 60), Color::red());
}

TEST_F(EntitiesTest, WhichOneIsInFrontDoesNotDependOnTheOthers) {
    const Entity other = create_square({60.0f, 0.0f}, Color::blue());
    create_square({0.0f, 0.0f}, Color::red());
    create_square({0.0f, 0.0f}, Color::green());
    EXPECT_EQ(draw().at(80, 60), Color::green());
    // The registry can put the last one in the place of the one that goes away.
    registry().destroy_entity(other);
    EXPECT_EQ(draw().at(80, 60), Color::green());
}

}  // namespace
