#pragma once

#include <ecscope/core/types.hpp>

#include <cassert>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace ecscope::core {

// Rust-style Result type for error handling without exceptions
template <typename T, typename E>
class Result {
private:
    // The value is the alternative 0 and the error is the 1. They are asked for
    // by position and not by type because T and E can be the same.
    std::variant<T, E> data_;

public:
    // Constructors
    Result() = delete;

    // Create Ok result
    static Result Ok(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>) {
        return Result(std::in_place_index<0>, std::move(value));
    }

    static Result Ok(const T& value) noexcept(std::is_nothrow_copy_constructible_v<T>) {
        return Result(std::in_place_index<0>, value);
    }

    // Create Err result
    static Result Err(E&& error) noexcept(std::is_nothrow_move_constructible_v<E>) {
        return Result(std::in_place_index<1>, std::move(error));
    }

    static Result Err(const E& error) noexcept(std::is_nothrow_copy_constructible_v<E>) {
        return Result(std::in_place_index<1>, error);
    }

    // Query state
    constexpr bool is_ok() const noexcept { return data_.index() == 0; }

    constexpr bool is_err() const noexcept { return data_.index() == 1; }

    // Explicit bool conversion (true if Ok)
    explicit constexpr operator bool() const noexcept { return is_ok(); }

    // Access value (unsafe - asserts if Err)
    T& unwrap() & {
        assert(is_ok() && "Called unwrap() on Err result");
        return std::get<0>(data_);
    }

    const T& unwrap() const& {
        assert(is_ok() && "Called unwrap() on Err result");
        return std::get<0>(data_);
    }

    T&& unwrap() && {
        assert(is_ok() && "Called unwrap() on Err result");
        return std::get<0>(std::move(data_));
    }

    // Access error (unsafe - asserts if Ok)
    E& unwrap_err() & {
        assert(is_err() && "Called unwrap_err() on Ok result");
        return std::get<1>(data_);
    }

    const E& unwrap_err() const& {
        assert(is_err() && "Called unwrap_err() on Ok result");
        return std::get<1>(data_);
    }

    E&& unwrap_err() && {
        assert(is_err() && "Called unwrap_err() on Ok result");
        return std::get<1>(std::move(data_));
    }

    // Safe access with default value
    template <typename U>
    T unwrap_or(U&& default_value) const& {
        if (is_ok()) {
            return std::get<0>(data_);
        }
        return static_cast<T>(std::forward<U>(default_value));
    }

    template <typename U>
    T unwrap_or(U&& default_value) && {
        if (is_ok()) {
            return std::get<0>(std::move(data_));
        }
        return static_cast<T>(std::forward<U>(default_value));
    }

    // Safe access with function
    template <typename F>
    T unwrap_or_else(F&& func) const& {
        if (is_ok()) {
            return std::get<0>(data_);
        }
        return std::forward<F>(func)(std::get<1>(data_));
    }

    template <typename F>
    T unwrap_or_else(F&& func) && {
        if (is_ok()) {
            return std::get<0>(std::move(data_));
        }
        return std::forward<F>(func)(std::get<1>(std::move(data_)));
    }

    // Map operations (monadic interface)
    template <typename F>
    auto map(F&& func) const& -> Result<std::invoke_result_t<F, const T&>, E> {
        using U = std::invoke_result_t<F, const T&>;
        if (is_ok()) {
            return Result<U, E>::Ok(std::forward<F>(func)(std::get<0>(data_)));
        }
        return Result<U, E>::Err(std::get<1>(data_));
    }

    template <typename F>
    auto map(F&& func) && -> Result<std::invoke_result_t<F, T&&>, E> {
        using U = std::invoke_result_t<F, T&&>;
        if (is_ok()) {
            return Result<U, E>::Ok(std::forward<F>(func)(std::get<0>(std::move(data_))));
        }
        return Result<U, E>::Err(std::get<1>(std::move(data_)));
    }

    // Map error
    template <typename F>
    auto map_err(F&& func) const& -> Result<T, std::invoke_result_t<F, const E&>> {
        using F2 = std::invoke_result_t<F, const E&>;
        if (is_err()) {
            return Result<T, F2>::Err(std::forward<F>(func)(std::get<1>(data_)));
        }
        return Result<T, F2>::Ok(std::get<0>(data_));
    }

    template <typename F>
    auto map_err(F&& func) && -> Result<T, std::invoke_result_t<F, E&&>> {
        using F2 = std::invoke_result_t<F, E&&>;
        if (is_err()) {
            return Result<T, F2>::Err(std::forward<F>(func)(std::get<1>(std::move(data_))));
        }
        return Result<T, F2>::Ok(std::get<0>(std::move(data_)));
    }

    // And then (flatmap)
    template <typename F>
    auto and_then(F&& func) const& -> std::invoke_result_t<F, const T&> {
        if (is_ok()) {
            return std::forward<F>(func)(std::get<0>(data_));
        }
        using ResultType = std::invoke_result_t<F, const T&>;
        return ResultType::Err(std::get<1>(data_));
    }

    template <typename F>
    auto and_then(F&& func) && -> std::invoke_result_t<F, T&&> {
        if (is_ok()) {
            return std::forward<F>(func)(std::get<0>(std::move(data_)));
        }
        using ResultType = std::invoke_result_t<F, T&&>;
        return ResultType::Err(std::get<1>(std::move(data_)));
    }

private:
    template <usize Index, typename U>
    Result(std::in_place_index_t<Index> index, U&& content)
        : data_(index, std::forward<U>(content)) {}
};

// Specialization for void success type (common case)
template <typename E>
class Result<void, E> {
private:
    std::optional<E> error_;

public:
    Result() = delete;

    static Result Ok() noexcept { return Result(std::optional<E>()); }

    static Result Err(E&& error) noexcept(std::is_nothrow_move_constructible_v<E>) {
        return Result(std::optional<E>(std::move(error)));
    }

    static Result Err(const E& error) noexcept(std::is_nothrow_copy_constructible_v<E>) {
        return Result(std::optional<E>(error));
    }

    constexpr bool is_ok() const noexcept { return !error_.has_value(); }

    constexpr bool is_err() const noexcept { return error_.has_value(); }

    explicit constexpr operator bool() const noexcept { return is_ok(); }

    void unwrap() const { assert(is_ok() && "Called unwrap() on Err result"); }

    E& unwrap_err() & {
        assert(error_.has_value() && "Called unwrap_err() on Ok result");
        return error_.value();
    }

    const E& unwrap_err() const& {
        assert(error_.has_value() && "Called unwrap_err() on Ok result");
        return error_.value();
    }

    E&& unwrap_err() && {
        assert(error_.has_value() && "Called unwrap_err() on Ok result");
        return std::move(error_).value();
    }

private:
    explicit Result(std::optional<E> error)
        : error_(std::move(error)) {}
};

// Common error types for the engine
enum class CoreError : u32 {
    Success = 0,
    InvalidArgument,
    OutOfMemory,
    FileNotFound,
    PermissionDenied,
    InvalidState,
    Timeout,
    NotImplemented,
    Unknown
};

// String representation of core errors
constexpr const char* to_string(CoreError error) noexcept {
    switch (error) {
        case CoreError::Success:
            return "Success";
        case CoreError::InvalidArgument:
            return "Invalid argument";
        case CoreError::OutOfMemory:
            return "Out of memory";
        case CoreError::FileNotFound:
            return "File not found";
        case CoreError::PermissionDenied:
            return "Permission denied";
        case CoreError::InvalidState:
            return "Invalid state";
        case CoreError::Timeout:
            return "Timeout";
        case CoreError::NotImplemented:
            return "Not implemented";
        case CoreError::Unknown:
            return "Unknown error";
        default:
            return "Undefined error";
    }
}

// Common type aliases
template <typename T>
using CoreResult = Result<T, CoreError>;

using VoidResult = Result<void, CoreError>;

// Helper macros for easier error handling
#define TRY(expr)                                                         \
    do {                                                                  \
        auto result = (expr);                                             \
        if (!result) {                                                    \
            return decltype(result)::Err(std::move(result).unwrap_err()); \
        }                                                                 \
    } while (0)

#define TRY_ASSIGN(var, expr)                                             \
    do {                                                                  \
        auto result = (expr);                                             \
        if (!result) {                                                    \
            return decltype(result)::Err(std::move(result).unwrap_err()); \
        }                                                                 \
        (var) = std::move(result).unwrap();                               \
    } while (0)

}  // namespace ecscope::core
