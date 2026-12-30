#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/ecs/components/transform.hpp>

#include <cmath>

namespace ecscope::graphics::detail {

// A turn in radians, counter-clockwise, for several vectors.
class Rotation {
public:
    using Vec2 = ecs::components::Vec2;

    explicit Rotation(f32 angle)
        : cos_(std::cos(angle))
        , sin_(std::sin(angle)) {}

    Vec2 apply(Vec2 vector) const { return {vector.x * cos_ - vector.y * sin_, vector.x * sin_ + vector.y * cos_}; }
    Vec2 undo(Vec2 vector) const { return {vector.x * cos_ + vector.y * sin_, vector.y * cos_ - vector.x * sin_}; }

private:
    f32 cos_;
    f32 sin_;
};

}  // namespace ecscope::graphics::detail
