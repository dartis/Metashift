// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

// Internal text helpers shared by the codecs. Not installed.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>

#include "metashift/error.hpp"
#include "metashift/value.hpp"

namespace metashift::detail {

using status = std::expected<void, error>;

constexpr bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }
constexpr bool is_alpha(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

/// Value of a hex digit, or -1.
constexpr int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

constexpr bool is_scalar_value(char32_t cp) noexcept {
    return cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
}

/// Length of the well-formed UTF-8 sequence at the start of `s`, or 0.
std::size_t utf8_length(std::string_view s) noexcept;

/// Offset of the first ill-formed byte, or nullopt if `s` is valid UTF-8.
std::optional<std::size_t> find_invalid_utf8(std::string_view s) noexcept;

/// Decodes the code point at `s[i]` and advances `i`. `s` must be valid UTF-8.
char32_t next_code_point(std::string_view s, std::size_t& i) noexcept;

/// Appends the UTF-8 encoding of a Unicode scalar value.
void append_utf8(std::string& out, char32_t cp);

/// Line and column (1-based, column in code points) of a byte offset.
location locate(std::string_view text, std::size_t offset) noexcept;

/// A parse error positioned at `offset` in `text`.
std::unexpected<error> fail_at(std::string_view text, std::size_t offset, errc code, std::string message);

/// Printable description of the byte at `offset` for messages, e.g. `'}'` or `byte 0x01`.
std::string describe_char(std::string_view text, std::size_t offset);

/// Shortest decimal text that round-trips; always has a '.' or exponent. Finite input only.
std::string format_double(double d);

/// Parses a decimal floating literal that already matches the grammar
/// `[-]digits[.digits][e[+-]digits]`. Underflow yields signed zero; overflow yields nullopt.
std::optional<double> parse_double(std::string_view token) noexcept;

/// Detects duplicate keys while an object is being built; linear for small objects.
class key_tracker {
public:
    /// Returns false if `key` is already in `so_far`. Call before appending the member.
    bool is_new(const object& so_far, std::string_view key);

private:
    std::optional<std::unordered_set<std::string>> seen_;
};

/// `$` followed by the path, for messages.
std::string display_path(std::string_view path);

}  // namespace metashift::detail
