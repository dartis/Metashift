// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file yaml.hpp
/// @brief YAML 1.2 (core schema) reading and writing.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "metashift/convert.hpp"
#include "metashift/error.hpp"
#include "metashift/export.hpp"
#include "metashift/value.hpp"

/// @brief YAML codec.
///
/// Reads the YAML that configuration files use: block and flow collections,
/// plain, quoted, literal (`|`) and folded (`>`) scalars, comments, anchors
/// and aliases, merge keys (`<<`) and the core tags (`!!str`, `!!int`,
/// `!!float`, `!!bool`, `!!null`, `!!binary`, `!!map`, `!!seq`).
///
/// Not supported, and reported as @ref errc::unsupported rather than
/// misread: multiple documents in one stream, complex (`?`) or non-scalar
/// mapping keys, anchors or tags on mapping keys, custom tags and `%TAG`.
namespace metashift::yaml {

/// @brief Options for @ref parse and @ref decode.
struct read_options {
    std::size_t max_depth = 128;              ///< Maximum nesting of collections.
    std::size_t max_alias_nodes = 1'000'000;  ///< Total nodes aliases may copy; stops expansion bombs.
};

/// @brief Options for @ref emit and @ref encode.
struct write_options {
    unsigned indent = 2;  ///< Spaces per nesting level of a mapping (at least 1).
};

/// @brief Parses a single YAML document.
/// @return The document, or an @ref error with line and column.
/// @note Scalars resolve by the YAML 1.2 core schema, so `yes`, `no`, `on` and
///       `off` are strings. Mapping keys are always strings: `1: x` has key `"1"`.
[[nodiscard]] METASHIFT_EXPORT result<value> parse(std::string_view text, const read_options& options = {});

/// @brief Writes a value as block-style YAML.
///
/// Strings are quoted whenever a YAML 1.1 or 1.2 parser could read them as
/// another type. Binary values are written with the `!!binary` tag.
[[nodiscard]] METASHIFT_EXPORT result<std::string> emit(const value& v, const write_options& options = {});

/// @brief Parses YAML text into a `T`.
template <class T>
[[nodiscard]] result<T> decode(std::string_view text, const read_options& options = {}) {
    return parse(text, options).and_then(from_value<T>);
}

/// @brief Writes an object as YAML text.
template <class T>
[[nodiscard]] result<std::string> encode(const T& x, const write_options& options = {}) {
    return emit(to_value(x), options);
}

}  // namespace metashift::yaml
