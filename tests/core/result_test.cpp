#include <ecscope/core/result.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>

namespace {

using ecscope::core::CoreError;
using ecscope::core::Result;
using ecscope::core::VoidResult;

// The value and the error have the same type, so the type does not say which
// one the result has.
TEST(Result, TellsTheValueFromTheErrorWhenTheyHaveTheSameType) {
    const auto value = Result<int, int>::Ok(1);
    EXPECT_TRUE(value.is_ok());
    EXPECT_FALSE(value.is_err());
    EXPECT_EQ(value.unwrap(), 1);

    const auto error = Result<int, int>::Err(2);
    EXPECT_FALSE(error.is_ok());
    EXPECT_TRUE(error.is_err());
    EXPECT_EQ(error.unwrap_err(), 2);
}

using NameResult = Result<std::string, CoreError>;

TEST(Result, HoldsTypesThatCannotBeConvertedIntoEachOther) {
    EXPECT_EQ(NameResult::Ok("Player").unwrap(), "Player");
    EXPECT_EQ(NameResult::Err(CoreError::FileNotFound).unwrap_err(), CoreError::FileNotFound);
}

TEST(Result, HoldsAValueThatCannotBeCopied) {
    auto result = Result<std::unique_ptr<int>, CoreError>::Ok(std::make_unique<int>(7));

    const std::unique_ptr<int> value = std::move(result).unwrap();

    ASSERT_NE(value, nullptr);
    EXPECT_EQ(*value, 7);
}

TEST(Result, UsesTheDefaultOnlyWhenThereIsNoValue) {
    EXPECT_EQ(NameResult::Ok("Player").unwrap_or("nobody"), "Player");
    EXPECT_EQ(NameResult::Err(CoreError::Timeout).unwrap_or("nobody"), "nobody");

    const auto name_of = [](CoreError error) { return std::string(to_string(error)); };
    EXPECT_EQ(NameResult::Err(CoreError::Timeout).unwrap_or_else(name_of), "Timeout");
}

TEST(Result, MapChangesTheValueAndKeepsTheError) {
    const auto length = [](const std::string& name) { return name.size(); };

    EXPECT_EQ(NameResult::Ok("Player").map(length).unwrap(), 6u);
    EXPECT_EQ(NameResult::Err(CoreError::Timeout).map(length).unwrap_err(), CoreError::Timeout);
}

TEST(Result, MapErrChangesTheErrorAndKeepsTheValue) {
    const auto name_of = [](CoreError error) { return std::string(to_string(error)); };

    EXPECT_EQ(NameResult::Err(CoreError::Timeout).map_err(name_of).unwrap_err(), "Timeout");
    EXPECT_EQ(NameResult::Ok("Player").map_err(name_of).unwrap(), "Player");
}

Result<int, CoreError> half(int number) {
    if (number % 2 != 0) return Result<int, CoreError>::Err(CoreError::InvalidArgument);
    return Result<int, CoreError>::Ok(number / 2);
}

TEST(Result, AndThenStopsAtTheFirstError) {
    EXPECT_EQ(half(12).and_then(half).unwrap(), 3);

    int calls = 0;
    const auto counted_half = [&calls](int number) {
        ++calls;
        return half(number);
    };
    const auto result = half(6).and_then(counted_half).and_then(counted_half);
    EXPECT_EQ(result.unwrap_err(), CoreError::InvalidArgument);
    EXPECT_EQ(calls, 1);
}

Result<int, CoreError> quarter(int number) {
    int halved = 0;
    TRY_ASSIGN(halved, half(number));
    TRY(half(halved));
    return half(halved);
}

TEST(Result, TryReturnsTheErrorToTheCaller) {
    EXPECT_EQ(quarter(12).unwrap(), 3);
    EXPECT_EQ(quarter(6).unwrap_err(), CoreError::InvalidArgument);
}

TEST(VoidResult, SaysWhetherThereIsAnError) {
    EXPECT_TRUE(VoidResult::Ok().is_ok());
    EXPECT_FALSE(VoidResult::Ok().is_err());

    const VoidResult failed = VoidResult::Err(CoreError::OutOfMemory);
    EXPECT_FALSE(failed.is_ok());
    EXPECT_EQ(failed.unwrap_err(), CoreError::OutOfMemory);
}

TEST(VoidResult, TheErrorCanBeABool) {
    EXPECT_TRUE((Result<void, bool>::Ok().is_ok()));
    EXPECT_TRUE((Result<void, bool>::Err(true).is_err()));
    EXPECT_FALSE((Result<void, bool>::Err(false).unwrap_err()));
}

}  // namespace
