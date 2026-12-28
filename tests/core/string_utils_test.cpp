#include <ecscope/core/string_utils.hpp>

#include <gtest/gtest.h>

namespace {

using namespace ecscope::core;

TEST(StringUtils, WriteFiguresWithTheirUnit) {
    EXPECT_EQ(format_percentage(0.125), "12.5%");
    EXPECT_EQ(format_time_ms(1.5), "1.50ms");
    EXPECT_EQ(format_speedup(2), "2.00x");
}

TEST(StringUtils, FormatterJoinsValuesWithTheGivenPrecision) {
    StringFormatter text;
    text << "ratio " << 3 << '/';
    text.precision(2) << 1.0 / 3;
    EXPECT_EQ(text.str(), "ratio 3/0.33");
}

}  // namespace
