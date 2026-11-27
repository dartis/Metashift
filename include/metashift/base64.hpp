// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file base64.hpp
/// @brief RFC 4648 base64, used to carry binary data in text formats.
#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include "metashift/error.hpp"
#include "metashift/export.hpp"
#include "metashift/value.hpp"

namespace metashift::base64 {

/// @brief Encodes bytes with the standard alphabet and `=` padding.
[[nodiscard]] METASHIFT_EXPORT std::string encode(std::span<const std::byte> bytes);

/// @brief Decodes standard base64. Padding is optional; ASCII whitespace is ignored.
/// @return The bytes, or @ref errc::invalid_base64.
[[nodiscard]] METASHIFT_EXPORT result<binary> decode(std::string_view text);

}  // namespace metashift::base64
