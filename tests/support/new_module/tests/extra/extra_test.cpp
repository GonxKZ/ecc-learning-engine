#include <ecscope/extra/extra.hpp>

#include <gtest/gtest.h>

TEST(Extra, Answers) { EXPECT_EQ(ecscope::extra::answer(), 42); }
