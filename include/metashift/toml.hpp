// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file toml.hpp
/// @brief TOML v1.0 reading and writing.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "metashift/convert.hpp"
#include "metashift/error.hpp"
#include "metashift/export.hpp"
#include "metashift/value.hpp"

/// @brief TOML codec.
namespace metashift::toml {

/// @brief Options for @ref parse and @ref decode.
struct read_options {
    std::size_t max_depth = 128;  ///< Maximum nesting of tables, arrays and inline tables.
};

/// @brief Options for @ref emit and @ref encode.
struct write_options {
    bool blank_line_between_tables = true;  ///< Separate `[table]` sections with an empty line.
};

/// @brief Parses a TOML v1.0 document.
/// @return The root table as an object value, or an @ref error with line and column.
/// @note Dates and times are validated and returned as strings holding their
///       RFC 3339 text, because @ref value has no date-time kind.
[[nodiscard]] METASHIFT_EXPORT result<value> parse(std::string_view text, const read_options& options = {});

/// @brief Writes an object value as a TOML document.
///
/// Nested objects become `[tables]` and arrays of objects become
/// `[[arrays of tables]]`. Null members are omitted because TOML has no null.
/// @return The text, or @ref errc::not_representable if the root is not an
///         object, an array contains null, or an integer exceeds 64-bit signed range.
[[nodiscard]] METASHIFT_EXPORT result<std::string> emit(const value& v, const write_options& options = {});

/// @brief Parses TOML text into a `T`.
template <class T>
[[nodiscard]] result<T> decode(std::string_view text, const read_options& options = {}) {
    return parse(text, options).and_then(from_value<T>);
}

/// @brief Writes an object as TOML text.
template <class T>
[[nodiscard]] result<std::string> encode(const T& x, const write_options& options = {}) {
    return emit(to_value(x), options);
}

}  // namespace metashift::toml
