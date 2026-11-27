// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file metashift.hpp
/// @brief Umbrella header: includes the whole public API.
///
/// Reflection-driven serialization for C++26. Describe your data once as a
/// plain struct and read or write it as JSON, MessagePack, TOML or YAML.
///
/// @code
/// #include <metashift/metashift.hpp>
///
/// struct Server {
///     std::string host = "localhost";
///     std::uint16_t port = 8080;
///     std::vector<std::string> tags;
/// };
///
/// auto server = metashift::toml::decode<Server>(text);   // std::expected<Server, metashift::error>
/// auto json   = metashift::json::encode(*server, {.indent = 2});
/// @endcode
///
/// The library is organised as three layers of pure functions:
/// - @ref metashift::value "value" is the format-independent document model.
/// - @ref metashift::to_value "to_value" / @ref metashift::from_value "from_value"
///   map C++ types to and from values using reflection (see @ref convert.hpp
///   and @ref annotations.hpp).
/// - Each format namespace (@ref metashift::json, @ref metashift::msgpack,
///   @ref metashift::toml, @ref metashift::yaml) provides `parse` / `emit` on
///   values and `decode<T>` / `encode` on typed objects.
///
/// Failures are returned as @ref metashift::error inside `std::expected`; the
/// library throws nothing of its own.
#pragma once

#include "metashift/annotations.hpp"
#include "metashift/base64.hpp"
#include "metashift/convert.hpp"
#include "metashift/error.hpp"
#include "metashift/io.hpp"
#include "metashift/json.hpp"
#include "metashift/msgpack.hpp"
#include "metashift/toml.hpp"
#include "metashift/value.hpp"
#include "metashift/version.hpp"
#include "metashift/yaml.hpp"

/// @brief Root namespace of the library.
namespace metashift {}
