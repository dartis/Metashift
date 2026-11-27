// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file annotations.hpp
/// @brief Annotations (P3394) that tune how a type maps to a @ref metashift::value.
///
/// @code
/// struct [[=metashift::strict, =metashift::camel_case]] Config {
///     [[=metashift::rename("max_threads"), =metashift::alias("threads")]] int max_threads = 8;
///     [[=metashift::skip]] std::string scratch;
/// };
/// @endcode
#pragma once

#include <meta>
#include <string_view>

namespace metashift {

/// @brief Serializes a data member or enumerator under a different name.
struct rename {
    const char* name;
    consteval rename(std::string_view n) : name(std::define_static_string(n)) {}
};

/// @brief Accepts an additional key for a data member when decoding. May be repeated.
struct alias {
    const char* name;
    consteval alias(std::string_view n) : name(std::define_static_string(n)) {}
};

/// @cond INTERNAL
struct skip_t {};
struct flatten_t {};
struct required_t {};
struct emit_null_t {};
struct strict_t {};
struct as_integer_t {};
/// @endcond

/// @brief Excludes a data member from encoding and decoding.
inline constexpr skip_t skip{};

/// @brief Inlines the fields of a struct-typed member into its parent object.
inline constexpr flatten_t flatten{};

/// @brief Makes a member mandatory when decoding even though it has a default
///        member initializer or a nullable type.
inline constexpr required_t required{};

/// @brief Writes an empty `std::optional` or null smart pointer member as an
///        explicit null instead of omitting its key.
inline constexpr emit_null_t emit_null{};

/// @brief On a class: decoding fails with @ref errc::unknown_field when the
///        input has a key that matches no field.
inline constexpr strict_t strict{};

/// @brief On an enum: encode as the underlying integer instead of the enumerator name.
inline constexpr as_integer_t as_integer{};

/// @brief Naming convention applied to identifiers by metashift::rename_all.
enum class letter_case { snake, screaming_snake, kebab, camel, pascal };

/// @brief On a class or enum: converts every member or enumerator name to a
///        naming convention. An explicit @ref rename on a member wins.
struct rename_all {
    letter_case style;
};

inline constexpr rename_all snake_case{letter_case::snake};                      ///< `max_threads`
inline constexpr rename_all screaming_snake_case{letter_case::screaming_snake};  ///< `MAX_THREADS`
inline constexpr rename_all kebab_case{letter_case::kebab};                      ///< `max-threads`
inline constexpr rename_all camel_case{letter_case::camel};                      ///< `maxThreads`
inline constexpr rename_all pascal_case{letter_case::pascal};                    ///< `MaxThreads`

}  // namespace metashift
