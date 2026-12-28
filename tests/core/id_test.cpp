#include <ecscope/core/id.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <format>
#include <functional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using ecscope::core::ArchetypeID;
using ecscope::core::component_id;
using ecscope::core::ComponentID;
using ecscope::core::EntityID;
using ecscope::core::EntityIDGenerator;

TEST(EntityID, TwoGenerationsOfAnIndexAreTwoEntities) {
    const EntityID first(1, 0);
    const EntityID second(1, 1);

    EXPECT_NE(first, second);
    EXPECT_LT(first, second);
    EXPECT_NE(std::hash<EntityID>{}(first), std::hash<EntityID>{}(second));
}

TEST(EntityID, IsOrderedByIndexBeforeGeneration) {
    EXPECT_LT(EntityID(1, 9), EntityID(2, 0));
    EXPECT_FALSE(EntityID(2, 0) < EntityID(1, 9));
}

TEST(EntityID, IsNotValidUntilItHasAnIndex) {
    EXPECT_FALSE(EntityID().is_valid());
    EXPECT_FALSE(EntityID::invalid().is_valid());
    EXPECT_TRUE(EntityID(0, 1).is_valid());
}

TEST(EntityID, FitsInOneInteger) {
    const EntityID id(0x89abcdef, 0x01234567);

    EXPECT_EQ(id.as_u64(), 0x01234567'89abcdefu);
    EXPECT_EQ(EntityID::from_u64(0x01234567'89abcdefu), id);
}

TEST(EntityIDGenerator, DoesNotRepeatAnIdWhenSeveralThreadsAskForThem) {
    constexpr int threads = 4;
    constexpr int ids_per_thread = 25'000;
    EntityIDGenerator generator;
    std::vector<std::vector<EntityID>> created(threads);

    std::vector<std::thread> running;
    for (std::vector<EntityID>& mine : created) {
        running.emplace_back([&generator, &mine] {
            for (int i = 0; i < ids_per_thread; ++i) mine.push_back(generator.create());
        });
    }
    for (std::thread& thread : running) thread.join();

    std::vector<EntityID> all;
    for (const std::vector<EntityID>& some : created) all.insert(all.end(), some.begin(), some.end());
    std::sort(all.begin(), all.end());
    ASSERT_EQ(all.size(), 100'000u);
    EXPECT_EQ(std::adjacent_find(all.begin(), all.end()), all.end());
    EXPECT_TRUE(all.back().is_valid());
}

TEST(EntityIDGenerator, ReusesAnIndexWithTheNextGeneration) {
    EntityIDGenerator generator;

    EXPECT_EQ(generator.recycle(5, 1), EntityID(5, 2));
    // After the last generation comes 1, because 0 is the one of a null entity.
    EXPECT_EQ(generator.recycle(5, 0xffffffff), EntityID(5, 1));
}

TEST(ComponentID, EachTypeHasItsOwn) {
    struct Position {};
    struct Velocity {};

    EXPECT_EQ(component_id<Position>(), component_id<Position>());
    EXPECT_NE(component_id<Position>(), component_id<Velocity>());
    EXPECT_TRUE(component_id<Position>().is_valid());
    EXPECT_FALSE(ComponentID::invalid().is_valid());
}

TEST(ArchetypeID, IsNotValidUntilItHasANumber) {
    EXPECT_FALSE(ArchetypeID().is_valid());
    EXPECT_TRUE(ArchetypeID(1).is_valid());
    EXPECT_LT(ArchetypeID(1), ArchetypeID(2));
}

template <typename Id>
std::string through_a_stream(const Id& id) {
    std::ostringstream stream;
    stream << id;
    return stream.str();
}

TEST(Ids, AreWrittenTheSameWithFormatAndWithAStream) {
    EXPECT_EQ(std::format("{}", EntityID(7, 3)), "EntityID(7:3)");
    EXPECT_EQ(through_a_stream(EntityID(7, 3)), "EntityID(7:3)");
    EXPECT_EQ(std::format("{}", ComponentID(4)), "ComponentID(4)");
    EXPECT_EQ(through_a_stream(ComponentID(4)), "ComponentID(4)");
    EXPECT_EQ(std::format("{}", ArchetypeID(5)), "ArchetypeID(5)");
    EXPECT_EQ(through_a_stream(ArchetypeID(5)), "ArchetypeID(5)");
}

TEST(Ids, CanBeAlignedInAColumn) {
    EXPECT_EQ(std::format("[{:>16}]", EntityID(7, 3)), "[   EntityID(7:3)]");
}

}  // namespace
