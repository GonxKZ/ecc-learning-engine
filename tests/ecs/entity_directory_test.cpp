#include <ecscope/ecs/entity_directory.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <memory_resource>

namespace {

using ecscope::ecs::Entity;
using ecscope::ecs::EntityDirectory;

Entity create(EntityDirectory& directory, EntityDirectory::Location location) {
    directory.reserve_one();
    return directory.create(location);
}

TEST(EntityDirectory, KnowsWhereEachEntityIs) {
    EntityDirectory directory;
    const Entity first = create(directory, {3, 30});
    const Entity second = create(directory, {4, 40});
    ASSERT_EQ(directory.size(), 2u);

    directory.move(first, {5, 50});

    ASSERT_NE(directory.find(first), nullptr);
    EXPECT_EQ(directory.find(first)->archetype, 5u);
    EXPECT_EQ(directory.find(first)->row, 50u);
    ASSERT_NE(directory.find(second), nullptr);
    EXPECT_EQ(directory.find(second)->archetype, 4u);
    EXPECT_EQ(directory.find(second)->row, 40u);
}

TEST(EntityDirectory, UsesAnIndexAgainWithTheNextGeneration) {
    EntityDirectory directory;
    const Entity first = create(directory, {0, 0});
    const Entity second = create(directory, {0, 1});
    EXPECT_EQ(first, Entity(0, 1));
    EXPECT_EQ(second, Entity(1, 1));

    directory.destroy(first);
    EXPECT_EQ(directory.find(first), nullptr);
    EXPECT_EQ(directory.size(), 1u);

    EXPECT_EQ(create(directory, {0, 0}), Entity(0, 2));
    EXPECT_EQ(directory.find(first), nullptr);
    EXPECT_NE(directory.find(second), nullptr);
}

TEST(EntityDirectory, DoesNotFindAnEntityThatNobodyHasCreated) {
    EntityDirectory directory;
    EXPECT_EQ(directory.find(Entity::invalid()), nullptr);
    EXPECT_EQ(directory.find(Entity(0, 1)), nullptr);

    const Entity entity = create(directory, {0, 0});
    directory.destroy(entity);
    // The one that will have the index next, before it exists.
    EXPECT_EQ(directory.find(Entity(entity.index, entity.generation + 1)), nullptr);
}

// Going back to the first generation would make valid an ID of the past, which
// somebody can have kept. The index is given up instead.
TEST(EntityDirectory, DoesNotUseAgainAnIndexWithoutGenerationsLeft) {
    constexpr auto last = std::numeric_limits<std::uint32_t>::max();
    EntityDirectory directory(std::pmr::get_default_resource(), last - 1);

    const Entity before_last = create(directory, {0, 0});
    EXPECT_EQ(before_last, Entity(0, last - 1));
    directory.destroy(before_last);
    const Entity final_one = create(directory, {0, 0});
    EXPECT_EQ(final_one, Entity(0, last));
    directory.destroy(final_one);

    EXPECT_EQ(create(directory, {0, 0}), Entity(1, last - 1));
    EXPECT_EQ(directory.find(final_one), nullptr);
    EXPECT_EQ(directory.find(Entity(0, 0)), nullptr);
    EXPECT_EQ(directory.size(), 1u);
}

TEST(EntityDirectory, ClearEndsAllTheEntitiesAndTheirIds) {
    EntityDirectory directory;
    const Entity first = create(directory, {0, 0});
    const Entity second = create(directory, {0, 1});

    directory.clear();

    EXPECT_EQ(directory.size(), 0u);
    EXPECT_EQ(directory.find(first), nullptr);
    EXPECT_EQ(directory.find(second), nullptr);
    EXPECT_EQ(create(directory, {0, 0}), Entity(0, 2));
    EXPECT_EQ(create(directory, {0, 1}), Entity(1, 2));
}

}  // namespace
