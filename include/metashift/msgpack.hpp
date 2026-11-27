// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file msgpack.hpp
/// @brief MessagePack binary reading and writing.
#pragma once

#include <cstddef>
#include <span>

#include "metashift/convert.hpp"
#include "metashift/error.hpp"
#include "metashift/export.hpp"
#include "metashift/value.hpp"

/// @brief MessagePack codec: a compact, self-describing binary format that
///        interoperates with msgpack libraries in other languages.
namespace metashift::msgpack {

/// @brief Options for @ref parse and @ref decode.
struct read_options {
    std::size_t max_depth = 256;  ///< Maximum nesting of arrays and maps.
    bool validate_utf8 = true;    ///< Reject `str` payloads that are not valid UTF-8.
};

/// @brief Options for @ref emit and @ref encode.
struct write_options {
    /// Write a floating value as 32-bit when that loses no precision.
    bool compact_floats = false;
};

/// @brief Parses exactly one MessagePack object.
/// @return The value, or an @ref error with the byte offset.
/// @note Map keys must be strings. Extension types are rejected with
///       @ref errc::unsupported. Length prefixes are checked against the
///       remaining input before any allocation.
[[nodiscard]] METASHIFT_EXPORT result<value> parse(std::span<const std::byte> bytes,
                                                 const read_options& options = {});

/// @brief Writes a value as MessagePack, always choosing the shortest integer encoding.
[[nodiscard]] METASHIFT_EXPORT result<binary> emit(const value& v, const write_options& options = {});

/// @brief Parses MessagePack bytes into a `T`.
template <class T>
[[nodiscard]] result<T> decode(std::span<const std::byte> bytes, const read_options& options = {}) {
    return parse(bytes, options).and_then(from_value<T>);
}

/// @brief Writes an object as MessagePack bytes.
template <class T>
[[nodiscard]] result<binary> encode(const T& x, const write_options& options = {}) {
    return emit(to_value(x), options);
}

}  // namespace metashift::msgpack
