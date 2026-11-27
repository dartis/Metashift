// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file io.hpp
/// @brief File helpers that pick the format from the file extension.
///
/// Everything else in the library is a pure function of its arguments; the
/// functions here are the only ones that touch the file system.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "metashift/convert.hpp"
#include "metashift/error.hpp"
#include "metashift/export.hpp"
#include "metashift/value.hpp"

/// @brief Reading and writing files.
namespace metashift::io {

/// @brief A serialization format supported by the library.
enum class format { json, msgpack, toml, yaml };

/// @brief Guesses the format from a file extension, ignoring case.
/// @return `.json` → json; `.msgpack`, `.mpk` → msgpack; `.toml` → toml;
///         `.yaml`, `.yml` → yaml; otherwise `std::nullopt`.
[[nodiscard]] METASHIFT_EXPORT std::optional<format> format_of(const std::filesystem::path& path);

/// @brief Reads a whole file into memory.
[[nodiscard]] METASHIFT_EXPORT result<std::string> read_file(const std::filesystem::path& path);

/// @brief Writes a file, replacing any existing content.
[[nodiscard]] METASHIFT_EXPORT result<void> write_file(const std::filesystem::path& path, std::string_view content);

/// @brief Parses a file in the given format with default options.
[[nodiscard]] METASHIFT_EXPORT result<value> load_value(const std::filesystem::path& path, format f);

/// @brief Writes a value to a file in the given format. Text formats are written
///        human-readable (JSON with 2-space indentation).
[[nodiscard]] METASHIFT_EXPORT result<void> save_value(const std::filesystem::path& path, const value& v, format f);

/// @cond INTERNAL
namespace detail {
[[nodiscard]] METASHIFT_EXPORT result<format> require_format(const std::filesystem::path& path);
}
/// @endcond

/// @brief Loads a `T` from a file in an explicit format.
template <class T>
[[nodiscard]] result<T> load(const std::filesystem::path& path, format f) {
    return load_value(path, f).and_then(from_value<T>);
}

/// @brief Loads a `T` from a file, choosing the format by extension.
/// @return The object, or an @ref error (@ref errc::unsupported for an unknown extension).
template <class T>
[[nodiscard]] result<T> load(const std::filesystem::path& path) {
    return detail::require_format(path).and_then([&](format f) { return load<T>(path, f); });
}

/// @brief Saves an object to a file in an explicit format.
template <class T>
[[nodiscard]] result<void> save(const std::filesystem::path& path, const T& x, format f) {
    return save_value(path, to_value(x), f);
}

/// @brief Saves an object to a file, choosing the format by extension.
template <class T>
[[nodiscard]] result<void> save(const std::filesystem::path& path, const T& x) {
    return detail::require_format(path).and_then([&](format f) { return save(path, x, f); });
}

}  // namespace metashift::io
