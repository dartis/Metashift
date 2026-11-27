// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file json.hpp
/// @brief JSON (RFC 8259) reading and writing.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "metashift/convert.hpp"
#include "metashift/error.hpp"
#include "metashift/export.hpp"
#include "metashift/value.hpp"

/// @brief JSON codec.
namespace metashift::json {

/// @brief Options for @ref parse and @ref decode.
struct read_options {
    std::size_t max_depth = 256;         ///< Maximum nesting of arrays and objects.
    bool allow_comments = false;         ///< Accept `//` and `/* */` comments.
    bool allow_trailing_commas = false;  ///< Accept a comma before `]` or `}`.
    bool allow_duplicate_keys = false;   ///< Keep the last value of a repeated key instead of failing.
};

/// @brief Options for @ref emit and @ref encode.
struct write_options {
    unsigned indent = 0;              ///< Spaces per level; 0 writes compact single-line output.
    bool non_finite_as_null = false;  ///< Write NaN and infinity as `null` instead of failing.
};

/// @brief Parses one JSON document.
/// @param text UTF-8 input; a leading byte-order mark is ignored.
/// @param options Limits and syntax relaxations.
/// @return The document, or an @ref error with line and column.
/// @note Integers without fraction or exponent stay exact up to 64 bits; larger
///       ones become floating point. Duplicate object keys are rejected unless
///       @ref read_options::allow_duplicate_keys is set.
[[nodiscard]] METASHIFT_EXPORT result<value> parse(std::string_view text, const read_options& options = {});

/// @brief Writes a value as JSON text.
/// @return The text, or an @ref error if the value holds NaN, infinity or a
///         string that is not valid UTF-8. Binary values are written as base64 strings.
[[nodiscard]] METASHIFT_EXPORT result<std::string> emit(const value& v, const write_options& options = {});

/// @brief Parses JSON text into a `T`.
/// @tparam T Target type; see @ref convert.hpp for supported types.
template <class T>
[[nodiscard]] result<T> decode(std::string_view text, const read_options& options = {}) {
    return parse(text, options).and_then(from_value<T>);
}

/// @brief Writes an object as JSON text.
template <class T>
[[nodiscard]] result<std::string> encode(const T& x, const write_options& options = {}) {
    return emit(to_value(x), options);
}

}  // namespace metashift::json
