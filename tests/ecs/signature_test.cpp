#include <ecscope/ecs/signature.hpp>

#include <gtest/gtest.h>

namespace {

using ecscope::ecs::ComponentSignature;

struct Position {
    float x;
};
struct Velocity {
    float x;
};
struct Health {
    int points;
};

template <typename... Components>
ComponentSignature signature_of() {
    ComponentSignature signature;
    (signature.set<Components>(), ...);
    return signature;
}

TEST(ComponentSignature, HasTheComponentsThatAreSet) {
    ComponentSignature signature = signature_of<Position, Velocity>();
    EXPECT_TRUE(signature.has<Position>());
    EXPECT_FALSE(signature.has<Health>());
    EXPECT_EQ(signature.count(), 2u);

    signature.reset<Position>();
    EXPECT_FALSE(signature.has<Position>());
    EXPECT_EQ(signature, signature_of<Velocity>());

    signature.reset<Velocity>();
    EXPECT_TRUE(signature.empty());
}

TEST(ComponentSignature, DoesNotDependOnTheOrder) {
    const auto one = signature_of<Position, Velocity>();
    const auto other = signature_of<Velocity, Position>();
    EXPECT_EQ(one, other);
    EXPECT_EQ(ComponentSignature::Hash{}(one), ComponentSignature::Hash{}(other));
}

TEST(ComponentSignature, KnowsWhenItContainsAnother) {
    const auto both = signature_of<Position, Velocity>();
    EXPECT_TRUE(both.is_superset_of(signature_of<Position>()));
    EXPECT_TRUE(both.is_superset_of(both));
    EXPECT_FALSE(both.is_superset_of(signature_of<Position, Health>()));
    EXPECT_TRUE(both.intersects(signature_of<Position, Health>()));
    EXPECT_FALSE(both.intersects(signature_of<Health>()));
}

TEST(ComponentSignature, JoinsAndIntersects) {
    const auto moving = signature_of<Position, Velocity>();
    const auto living = signature_of<Position, Health>();
    EXPECT_EQ(moving | living, (signature_of<Position, Velocity, Health>()));
    EXPECT_EQ(moving & living, signature_of<Position>());
    EXPECT_EQ(moving ^ living, (signature_of<Velocity, Health>()));
}

}  // namespace
