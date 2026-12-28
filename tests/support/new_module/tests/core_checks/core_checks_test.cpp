#include <ecscope/core/types.hpp>

#include <gtest/gtest.h>

TEST(CoreChecks, SizesAreTheirNames) { EXPECT_EQ(sizeof(ecscope::core::u32), 4U); }
