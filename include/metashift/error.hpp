// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file error.hpp
/// @brief Error reporting: error codes, the @ref metashift::error value and the
///        @ref metashift::result alias used by every fallible function.
#pragma once

#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "metashift/export.hpp"

namespace metashift {

/// @brief Machine-readable reason a parse, emit or conversion step failed.
enum class errc : int {
    syntax = 1,           ///< Input violates the format's grammar.
    unexpected_end,       ///< Input ended in the middle of a value.
    invalid_utf8,         ///< A string is not valid UTF-8.
    invalid_escape,       ///< Malformed escape sequence in a string.
    number_out_of_range,  ///< Numeric literal cannot be represented.
    depth_exceeded,       ///< Nesting deeper than the configured limit.
    duplicate_key,        ///< The same key appears twice in one mapping.
    trailing_data,        ///< Extra content after a complete document.
    limit_exceeded,       ///< A size or expansion limit was exceeded.
    type_mismatch,        ///< A value has the wrong kind for the target type.
    missing_field,        ///< A required field is absent.
    unknown_field,        ///< A key matches no field of a strict type.
    unknown_enumerator,   ///< A string names no enumerator of the target enum.
    out_of_range,         ///< A number does not fit the target type.
    length_mismatch,      ///< A fixed-size target got the wrong element count.
    invalid_base64,       ///< A string expected to hold base64 is malformed.
    unsupported,          ///< A valid construct this library does not implement.
    not_representable,    ///< The value cannot be written in the target format.
    io_error,             ///< Reading or writing a file failed.
};

/// @brief Position in the input where a parse error was detected.
struct location {
    std::size_t offset = 0;  ///< Byte offset from the start of the input.
    std::size_t line = 0;    ///< 1-based line; 0 for binary formats.
    std::size_t column = 0;  ///< 1-based column in code points; 0 for binary formats.

    friend constexpr bool operator==(const location&, const location&) = default;
};

/// @brief Describes why an operation failed.
///
/// Parse errors carry a @ref where; conversion and emit errors carry a
/// @ref path into the value tree such as `.servers[2].port`.
struct error {
    errc code{};                    ///< Category of the failure.
    std::string message;            ///< Human-readable detail.
    std::string path;               ///< Location inside the value tree; empty at the root.
    std::optional<location> where;  ///< Location in the input text or bytes, if known.
};

/// @brief Result of a fallible operation: a `T` or an @ref error.
template <class T>
using result = std::expected<T, error>;

/// @brief Short fixed description of an error code, e.g. `"type mismatch"`.
[[nodiscard]] METASHIFT_EXPORT std::string_view describe(errc code) noexcept;

/// @brief Formats an error for display.
/// @return e.g. `"line 3, column 9: unexpected character '}'"` or
///         `"$.servers[2].port: expected integer, got string"`.
[[nodiscard]] METASHIFT_EXPORT std::string to_string(const error& e);

/// @brief The `std::error_category` for @ref errc.
[[nodiscard]] METASHIFT_EXPORT const std::error_category& error_category() noexcept;

/// @brief Enables implicit conversion of @ref errc to `std::error_code`.
[[nodiscard]] inline std::error_code make_error_code(errc code) noexcept {
    return {static_cast<int>(code), error_category()};
}

/// @cond INTERNAL
namespace detail {

[[nodiscard]] inline std::unexpected<error> fail(errc code, std::string message) {
    return std::unexpected(error{code, std::move(message), {}, std::nullopt});
}

/// Returns `e` with `.key` (or `["key"]`) prepended to its path.
[[nodiscard]] METASHIFT_EXPORT error with_key(error e, std::string_view key);
/// Returns `e` with `[index]` prepended to its path.
[[nodiscard]] METASHIFT_EXPORT error with_index(error e, std::size_t index);

}  // namespace detail
/// @endcond

}  // namespace metashift

template <>
struct std::is_error_code_enum<metashift::errc> : std::true_type {};

/// @brief Formats a @ref metashift::error with `std::format` using @ref metashift::to_string.
template <>
struct std::formatter<metashift::error> : std::formatter<std::string> {
    auto format(const metashift::error& e, std::format_context& ctx) const {
        return std::formatter<std::string>::format(metashift::to_string(e), ctx);
    }
};
