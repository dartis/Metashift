// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file convert.hpp
/// @brief Reflection-driven mapping between C++ types and @ref metashift::value.
///
/// @ref metashift::to_value and @ref metashift::from_value are the two pure
/// functions every typed codec is built from. They support, without any
/// per-type code:
///
/// | C++ type | value |
/// |---|---|
/// | `bool`, integers, floating point | boolean, integer, floating |
/// | `char`, `std::string`, `std::string_view`*, `char[N]`, `std::filesystem::path` | string |
/// | enums | enumerator name (or integer with `metashift::as_integer`) |
/// | `std::optional`, `std::unique_ptr`, `std::shared_ptr` | null or the contained value |
/// | `std::variant` | the active alternative; decoding takes the first alternative that fits |
/// | `std::pair`, `std::tuple` | fixed-length array |
/// | ranges, `std::array`, `T[N]` | array |
/// | ranges of `std::byte` | binary |
/// | maps with string, arithmetic or enum keys | object |
/// | other maps | array of `[key, value]` pairs |
/// | classes with public data members | object, one key per member, bases first |
///
/// (*) non-owning types can be encoded but not decoded.
///
/// Anything else is handled by specializing @ref metashift::codec.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <meta>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "metashift/annotations.hpp"
#include "metashift/error.hpp"
#include "metashift/export.hpp"
#include "metashift/value.hpp"

namespace metashift {

/// @brief Customization point for types reflection cannot or should not handle.
///
/// Specialize it with two static functions:
/// @code
/// template <>
/// struct metashift::codec<Uuid> {
///     static metashift::value encode(const Uuid& id) { return id.str(); }
///     static metashift::result<Uuid> decode(const metashift::value& v) {
///         return metashift::from_value<std::string>(v).and_then(Uuid::parse);
///     }
/// };
/// @endcode
/// A specialization takes priority over every built-in rule. The primary
/// template is empty, which means "no custom codec".
template <class T>
struct codec {};

/// @brief Converts a C++ object to a @ref value. Never fails.
/// @tparam T Any type listed in @ref convert.hpp or with a @ref codec.
template <class T>
[[nodiscard]] value to_value(const T& x);

/// @brief Converts a @ref value to a C++ object.
/// @tparam T The type to produce; must be default-constructible or have a @ref codec.
/// @return The object, or an @ref error whose `path` names the offending element.
template <class T>
[[nodiscard]] result<T> from_value(const value& v);

/// @cond INTERNAL
namespace detail {

using status = std::expected<void, error>;

// ---- non-template helpers (compiled into the library) -------------------------------

[[nodiscard]] METASHIFT_EXPORT std::unexpected<error> mismatch(std::string_view expected, const value& got);
[[nodiscard]] METASHIFT_EXPORT std::unexpected<error> out_of_range(const value& got, std::string_view type);
[[nodiscard]] METASHIFT_EXPORT std::unexpected<error> length_error(std::size_t expected, std::size_t got);
/// Index of the first member whose key is one of `keys`, trying `hint` first; npos if absent.
[[nodiscard]] METASHIFT_EXPORT std::size_t find_member(const object& obj,
                                                     std::span<const std::string_view> keys,
                                                     std::size_t hint) noexcept;
/// String form of a scalar value used as a map key.
[[nodiscard]] METASHIFT_EXPORT std::string scalar_to_key(const value& v);
/// Parses a map key back into an integer or floating value.
[[nodiscard]] METASHIFT_EXPORT result<value> key_to_number(std::string_view key);
/// Bytes held by a binary value or a base64 string value.
[[nodiscard]] METASHIFT_EXPORT result<binary> to_bytes(const value& v);

inline constexpr std::size_t npos = static_cast<std::size_t>(-1);

// ---- type classification ------------------------------------------------------------

template <class T>
concept has_codec = requires(const T& t, const value& v) {
    { codec<T>::encode(t) } -> std::convertible_to<value>;
    { codec<T>::decode(v) } -> std::same_as<result<T>>;
};

template <class T, class... Us>
concept one_of = (std::same_as<T, Us> || ...);

template <class T>
concept string_like = std::convertible_to<const T&, std::string_view>;

template <class T>
inline constexpr bool is_optional = false;
template <class T>
inline constexpr bool is_optional<std::optional<T>> = true;

template <class T>
inline constexpr bool is_smart_pointer = false;
template <class T, class D>
inline constexpr bool is_smart_pointer<std::unique_ptr<T, D>> = true;
template <class T>
inline constexpr bool is_smart_pointer<std::shared_ptr<T>> = true;

template <class T>
inline constexpr bool is_variant = false;
template <class... Ts>
inline constexpr bool is_variant<std::variant<Ts...>> = true;

template <class T>
inline constexpr bool is_std_array = false;
template <class T, std::size_t N>
inline constexpr bool is_std_array<std::array<T, N>> = true;

template <class T>
concept nullable = is_optional<T> || is_smart_pointer<T>;

template <class T>
concept tuple_like = requires { typename std::tuple_size<T>::type; };

template <class T>
concept map_like = std::ranges::input_range<const T&> && requires {
    typename T::key_type;
    typename T::mapped_type;
};

template <class T>
concept byte_range = std::ranges::input_range<const T&> &&
                     std::same_as<std::remove_cv_t<std::ranges::range_value_t<const T&>>, std::byte>;

template <class T>
concept fixed_size = std::is_bounded_array_v<T> || is_std_array<T>;

template <class K>
concept scalar_key = string_like<K> || std::is_arithmetic_v<K> || std::is_enum_v<K>;

enum class shape {
    custom, value, object, null, boolean, character, byte, integer, floating, enumeration,
    char_array, path, string, optional, pointer, variant, map, bytes, sequence, tuple, record,
    unsupported,
};

template <class T>
consteval shape shape_of() {
    if (has_codec<T>) return shape::custom;
    if (std::same_as<T, value>) return shape::value;
    if (std::same_as<T, object>) return shape::object;
    if (one_of<T, null_t, std::nullptr_t, std::monostate>) return shape::null;
    if (std::same_as<T, bool>) return shape::boolean;
    if (std::same_as<T, char>) return shape::character;
    if (std::same_as<T, std::byte>) return shape::byte;
    if (plain_integer<T>) return shape::integer;
    if (std::floating_point<T>) return shape::floating;
    if (std::is_enum_v<T>) return shape::enumeration;
    if (std::is_bounded_array_v<T> && std::same_as<std::remove_extent_t<T>, char>) return shape::char_array;
    if (std::same_as<T, std::filesystem::path>) return shape::path;
    if (string_like<T>) return shape::string;
    if (is_optional<T>) return shape::optional;
    if (is_smart_pointer<T>) return shape::pointer;
    if (is_variant<T>) return shape::variant;
    if (map_like<T>) return shape::map;
    if (byte_range<T>) return shape::bytes;
    if (std::ranges::input_range<const T&>) return shape::sequence;
    if (tuple_like<T>) return shape::tuple;
    if (std::is_class_v<T> && !std::is_union_v<T>) return shape::record;
    return shape::unsupported;
}

// ---- reflection queries ---------------------------------------------------------------

template <class A>
consteval bool has_annotation(std::meta::info r) {
    return !std::meta::annotations_of_with_type(r, ^^A).empty();
}

template <class A>
consteval std::optional<A> annotation(std::meta::info r) {
    auto found = std::meta::annotations_of_with_type(r, ^^A);
    if (found.empty()) return std::nullopt;
    return std::meta::extract<A>(found.front());
}

constexpr bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
constexpr bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
constexpr char to_upper(char c) { return is_lower(c) ? static_cast<char>(c - 'a' + 'A') : c; }
constexpr char to_lower(char c) { return is_upper(c) ? static_cast<char>(c - 'A' + 'a') : c; }

/// Splits `maxThreads`, `max_threads`, `HTTPServer` into lower-case words.
constexpr std::vector<std::string> split_words(std::string_view id) {
    std::vector<std::string> words;
    std::string current;
    for (std::size_t i = 0; i < id.size(); ++i) {
        const char c = id[i];
        if (c == '_' || c == '-') {
            if (!current.empty()) words.push_back(std::move(current)), current.clear();
            continue;
        }
        const bool boundary =
            is_upper(c) && !current.empty() &&
            (!is_upper(id[i - 1]) || (i + 1 < id.size() && is_lower(id[i + 1])));
        if (boundary) words.push_back(std::move(current)), current.clear();
        current.push_back(to_lower(c));
    }
    if (!current.empty()) words.push_back(std::move(current));
    return words;
}

constexpr std::string convert_case(std::string_view id, letter_case style) {
    std::string out;
    bool first = true;
    for (std::string& word : split_words(id)) {
        const bool capitalize = style == letter_case::pascal || (style == letter_case::camel && !first);
        if (!first && (style == letter_case::snake || style == letter_case::screaming_snake)) out += '_';
        if (!first && style == letter_case::kebab) out += '-';
        if (style == letter_case::screaming_snake)
            for (char& c : word) c = to_upper(c);
        if (capitalize) word[0] = to_upper(word[0]);
        out += word;
        first = false;
    }
    return out.empty() ? std::string{id} : out;
}

/// Key under which a data member or enumerator is serialized.
consteval const char* serialized_name(std::meta::info entity) {
    if (auto r = annotation<rename>(entity)) return r->name;
    const std::string_view id = std::meta::identifier_of(entity);
    if (auto all = annotation<rename_all>(std::meta::parent_of(entity)))
        return std::define_static_string(convert_case(id, all->style));
    return std::define_static_string(id);
}

template <std::meta::info M>
inline constexpr std::string_view name_of{serialized_name(M)};

template <std::meta::info M>
inline constexpr auto key_pointers = [] {
    std::vector<const char*> keys{serialized_name(M)};
    for (std::meta::info a : std::meta::annotations_of_with_type(M, ^^alias))
        keys.push_back(std::meta::extract<alias>(a).name);
    return std::define_static_array(keys);
}();

/// Primary name followed by aliases.
template <std::meta::info M>
inline constexpr auto keys_of = [] {
    std::array<std::string_view, key_pointers<M>.size()> out{};
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = key_pointers<M>[i];
    return out;
}();

/// Type name for messages. Integers get portable names such as `uint16`, because
/// the compiler's spelling ("short unsigned int") varies and reads poorly.
template <class T>
consteval const char* type_label() {
    if (plain_integer<T>) {
        std::string name = std::is_signed_v<T> ? "int" : "uint";
        const std::size_t bits = sizeof(T) * 8;
        if (bits >= 100) name += static_cast<char>('0' + bits / 100);
        if (bits >= 10) name += static_cast<char>('0' + bits / 10 % 10);
        name += static_cast<char>('0' + bits % 10);
        return std::define_static_string(name);
    }
    return std::define_static_string(std::meta::display_string_of(^^T));
}

template <class T>
inline constexpr std::string_view type_name{type_label<T>()};

consteval std::meta::access_context public_access() { return std::meta::access_context::unprivileged(); }

template <class T>
inline constexpr auto data_members =
    std::define_static_array(std::meta::nonstatic_data_members_of(^^T, public_access()));

template <class T>
inline constexpr auto base_classes = std::define_static_array(std::meta::bases_of(^^T, public_access()));

template <class E>
inline constexpr auto enumerators = std::define_static_array(std::meta::enumerators_of(^^E));

/// A record is only handled by reflection when nothing is hidden from it.
template <class T>
inline constexpr bool fully_public = [] {
    const auto all = std::meta::access_context::unchecked();
    return std::meta::nonstatic_data_members_of(^^T, all).size() == data_members<T>.size() &&
           std::meta::bases_of(^^T, all).size() == base_classes<T>.size();
}();

consteval void collect_keys(std::meta::info type, std::vector<std::string_view>& out) {
    for (std::meta::info b : std::meta::bases_of(type, public_access()))
        collect_keys(std::meta::type_of(b), out);
    for (std::meta::info m : std::meta::nonstatic_data_members_of(type, public_access())) {
        if (has_annotation<skip_t>(m) || !std::meta::has_identifier(m)) continue;
        if (has_annotation<flatten_t>(m)) {
            collect_keys(std::meta::dealias(std::meta::remove_cv(std::meta::type_of(m))), out);
            continue;
        }
        out.emplace_back(serialized_name(m));
        for (std::meta::info a : std::meta::annotations_of_with_type(m, ^^alias))
            out.emplace_back(std::meta::extract<alias>(a).name);
    }
}

template <class T>
inline constexpr bool unique_keys = [] {
    std::vector<std::string_view> keys;
    collect_keys(^^T, keys);
    std::ranges::sort(keys);
    return std::ranges::adjacent_find(keys) == keys.end();
}();

template <class T>
consteval void check_record() {
    static_assert(fully_public<T>,
                  "metashift: this class has non-public data members or bases, so reflection would "
                  "silently drop state; specialize metashift::codec<T> for it");
    static_assert(unique_keys<T>,
                  "metashift: two fields of this class (including bases, flattened members and "
                  "aliases) serialize to the same key");
}

/// A missing key is an error unless the member can fall back to something sensible.
template <std::meta::info M>
inline constexpr bool is_required =
    has_annotation<required_t>(M) ||
    !(std::meta::has_default_member_initializer(M) || nullable<typename[:std::meta::type_of(M):]>);

template <class T>
bool fits(std::int64_t i) noexcept {
    using L = std::numeric_limits<T>;
    return i >= static_cast<std::int64_t>(L::min()) &&
           (i < 0 || static_cast<std::uint64_t>(i) <= static_cast<std::uint64_t>(L::max()));
}

template <class T>
bool fits(std::uint64_t u) noexcept {
    return u <= static_cast<std::uint64_t>(std::numeric_limits<T>::max());
}

// ---- encode ---------------------------------------------------------------------------

template <class T>
value encode(const T& x);

template <std::integral I>
value integer_value(I i) {
    if constexpr (std::is_signed_v<I>)
        return value{static_cast<std::int64_t>(i)};
    else
        return value{static_cast<std::uint64_t>(i)};
}

template <class E>
value encode_enum(E e) {
    if constexpr (!has_annotation<as_integer_t>(^^E)) {
        template for (constexpr std::meta::info en : enumerators<E>) {
            if (e == [:en:]) return value{name_of<en>};
        }
    }
    return integer_value(std::to_underlying(e));
}

template <class K>
std::string encode_key(const K& k) {
    if constexpr (string_like<K>)
        return std::string{std::string_view{k}};
    else
        return scalar_to_key(encode(k));
}

template <class T>
bool is_engaged(const T& x) {
    return static_cast<bool>(x);
}

template <class T>
void encode_members(const T& x, object& out) {
    check_record<T>();
    template for (constexpr std::meta::info b : base_classes<T>) {
        encode_members(static_cast<const typename[:std::meta::type_of(b):]&>(x), out);
    }
    template for (constexpr std::meta::info m : data_members<T>) {
        using M = typename[:std::meta::type_of(m):];
        if constexpr (!std::meta::has_identifier(m)) {
            static_assert(false, "metashift: unnamed data members (anonymous unions or structs) are "
                                 "not supported; specialize metashift::codec<T>");
        } else if constexpr (has_annotation<skip_t>(m)) {
        } else if constexpr (has_annotation<flatten_t>(m)) {
            static_assert(shape_of<std::remove_cv_t<M>>() == shape::record,
                          "metashift::flatten requires a member of class type");
            encode_members(x.[:m:], out);
        } else if constexpr (nullable<std::remove_cv_t<M>> && !has_annotation<emit_null_t>(m)) {
            if (is_engaged(x.[:m:])) out.push_back(std::string{name_of<m>}, encode<std::remove_cv_t<M>>(x.[:m:]));
        } else {
            out.push_back(std::string{name_of<m>}, encode<std::remove_cv_t<M>>(x.[:m:]));
        }
    }
}

template <class T>
value encode(const T& x) {
    constexpr shape s = shape_of<T>();
    if constexpr (s == shape::custom) {
        return codec<T>::encode(x);
    } else if constexpr (s == shape::value) {
        return x;
    } else if constexpr (s == shape::object) {
        return value{x};
    } else if constexpr (s == shape::null) {
        return value{};
    } else if constexpr (s == shape::boolean) {
        return value{x};
    } else if constexpr (s == shape::character) {
        return value{std::string(1, x)};
    } else if constexpr (s == shape::byte) {
        return value{std::to_integer<std::uint8_t>(x)};
    } else if constexpr (s == shape::integer) {
        return value{x};
    } else if constexpr (s == shape::floating) {
        return value{static_cast<double>(x)};
    } else if constexpr (s == shape::enumeration) {
        return encode_enum(x);
    } else if constexpr (s == shape::char_array) {
        return value{std::string{x, std::ranges::find(x, '\0')}};
    } else if constexpr (s == shape::path) {
        return value{x.generic_string()};
    } else if constexpr (s == shape::string) {
        return value{std::string{std::string_view{x}}};
    } else if constexpr (s == shape::optional || s == shape::pointer) {
        return x ? to_value(*x) : value{};
    } else if constexpr (s == shape::variant) {
        if (x.valueless_by_exception()) return value{};
        return std::visit([](const auto& alt) { return to_value(alt); }, x);
    } else if constexpr (s == shape::map) {
        using K = typename T::key_type;
        if constexpr (scalar_key<K>) {
            object out;
            out.reserve(std::ranges::size(x));
            for (const auto& [k, v] : x) out.push_back(encode_key(k), to_value(v));
            return value{std::move(out)};
        } else {
            array out;
            out.reserve(std::ranges::size(x));
            for (const auto& [k, v] : x) out.emplace_back(array{to_value(k), to_value(v)});
            return value{std::move(out)};
        }
    } else if constexpr (s == shape::bytes) {
        return value{binary(std::ranges::begin(x), std::ranges::end(x))};
    } else if constexpr (s == shape::sequence) {
        array out;
        if constexpr (std::ranges::sized_range<const T&>) out.reserve(std::ranges::size(x));
        for (const auto& element : x) out.push_back(to_value(element));
        return value{std::move(out)};
    } else if constexpr (s == shape::tuple) {
        return std::apply([](const auto&... parts) { return value{array{to_value(parts)...}}; }, x);
    } else if constexpr (s == shape::record) {
        object out;
        encode_members(x, out);
        return value{std::move(out)};
    } else {
        static_assert(false, "metashift: this type cannot be serialized; specialize metashift::codec<T>");
    }
}

// ---- decode ---------------------------------------------------------------------------

template <class T>
status decode_into(const value& v, T& out);

template <class T>
status decode_integer(const value& v, T& out) {
    if (const auto* i = v.get_if<std::int64_t>()) {
        if (!fits<T>(*i)) return out_of_range(v, type_name<T>);
        out = static_cast<T>(*i);
        return {};
    }
    if (const auto* u = v.get_if<std::uint64_t>()) {
        if (!fits<T>(*u)) return out_of_range(v, type_name<T>);
        out = static_cast<T>(*u);
        return {};
    }
    return mismatch("integer", v);
}

template <class T>
status decode_floating(const value& v, T& out) {
    if (const auto* d = v.get_if<double>()) {
        if (std::isfinite(*d) && std::abs(*d) > static_cast<double>(std::numeric_limits<T>::max()))
            return out_of_range(v, type_name<T>);
        out = static_cast<T>(*d);
        return {};
    }
    if (const auto* i = v.get_if<std::int64_t>()) return out = static_cast<T>(*i), status{};
    if (const auto* u = v.get_if<std::uint64_t>()) return out = static_cast<T>(*u), status{};
    return mismatch("number", v);
}

template <class E>
status decode_enum(const value& v, E& out) {
    if (const auto* name = v.get_if<std::string>()) {
        template for (constexpr std::meta::info en : enumerators<E>) {
            if (*name == name_of<en>) {
                out = [:en:];
                return {};
            }
        }
        return fail(errc::unknown_enumerator,
                    std::format("'{}' is not an enumerator of {}", *name, type_name<E>));
    }
    if (!v.is_integer()) return mismatch("enumerator name or integer", v);
    std::underlying_type_t<E> raw{};
    if (auto s = decode_integer(v, raw); !s) return s;
    out = static_cast<E>(raw);
    return {};
}

template <class K>
result<K> decode_key(std::string_view key) {
    if constexpr (std::is_enum_v<K>) {
        if (auto named = from_value<K>(value{key})) return named;
        return key_to_number(key).and_then(from_value<K>);
    } else if constexpr (std::is_arithmetic_v<K> && !one_of<K, bool, char>) {
        return key_to_number(key).and_then(from_value<K>);
    } else if constexpr (std::same_as<K, bool>) {
        if (key == "true") return true;
        if (key == "false") return false;
        return fail(errc::type_mismatch, std::format("key '{}' is not a boolean", key));
    } else {
        return from_value<K>(value{key});
    }
}

template <class T>
status decode_fixed(const array& in, T& out) {
    const std::size_t n = std::ranges::size(out);
    if (in.size() != n) return length_error(n, in.size());
    for (std::size_t i = 0; i < n; ++i)
        if (auto s = decode_into(in[i], out[i]); !s) return std::unexpected(with_index(std::move(s).error(), i));
    return {};
}

template <class T>
status decode_sequence(const value& v, T& out) {
    const auto* in = v.get_if<array>();
    if (!in) return mismatch("array", v);
    if constexpr (fixed_size<T>) {
        return decode_fixed(*in, out);
    } else {
        using U = std::ranges::range_value_t<T>;
        static_assert(requires(U u) { out.push_back(std::move(u)); } || requires(U u) { out.insert(std::move(u)); },
                      "metashift: cannot decode into this range; it needs push_back or insert");
        out.clear();
        if constexpr (requires { out.reserve(in->size()); }) out.reserve(in->size());
        for (std::size_t i = 0; i < in->size(); ++i) {
            auto element = from_value<U>((*in)[i]);
            if (!element) return std::unexpected(with_index(std::move(element).error(), i));
            if constexpr (requires(U u) { out.push_back(std::move(u)); })
                out.push_back(std::move(*element));
            else
                out.insert(std::move(*element));
        }
        return {};
    }
}

template <class T>
status decode_bytes(const value& v, T& out) {
    auto bytes = to_bytes(v);
    if (!bytes) return std::unexpected(std::move(bytes).error());
    if constexpr (fixed_size<T>) {
        if (bytes->size() != std::ranges::size(out)) return length_error(std::ranges::size(out), bytes->size());
        std::ranges::copy(*bytes, std::ranges::begin(out));
    } else if constexpr (std::same_as<T, binary>) {
        out = std::move(*bytes);
    } else {
        static_assert(std::constructible_from<T, binary::iterator, binary::iterator>,
                      "metashift: cannot decode bytes into this non-owning range");
        out = T(bytes->begin(), bytes->end());
    }
    return {};
}

template <class T>
status decode_map(const value& v, T& out) {
    using K = typename T::key_type;
    using V = typename T::mapped_type;
    out.clear();
    if constexpr (scalar_key<K>) {
        const auto* in = v.get_if<object>();
        if (!in) return mismatch("object", v);
        for (const member& m : *in) {
            auto key = decode_key<K>(m.key);
            if (!key) return std::unexpected(with_key(std::move(key).error(), m.key));
            auto mapped = from_value<V>(m.val);
            if (!mapped) return std::unexpected(with_key(std::move(mapped).error(), m.key));
            out.insert_or_assign(std::move(*key), std::move(*mapped));
        }
    } else {
        const auto* in = v.get_if<array>();
        if (!in) return mismatch("array of [key, value] pairs", v);
        for (std::size_t i = 0; i < in->size(); ++i) {
            auto entry = from_value<std::pair<K, V>>((*in)[i]);
            if (!entry) return std::unexpected(with_index(std::move(entry).error(), i));
            out.insert_or_assign(std::move(entry->first), std::move(entry->second));
        }
    }
    return {};
}

template <class T>
status decode_variant(const value& v, T& out) {
    template for (constexpr std::size_t i : std::views::iota(std::size_t{0}, std::variant_size_v<T>)) {
        if (auto alt = from_value<std::variant_alternative_t<i, T>>(v)) {
            out.template emplace<i>(std::move(*alt));
            return {};
        }
    }
    return fail(errc::type_mismatch,
                std::format("{} value matches no alternative of {}", kind_name(v.kind()), type_name<T>));
}

template <class T>
status decode_tuple(const value& v, T& out) {
    const auto* in = v.get_if<array>();
    if (!in) return mismatch("array", v);
    constexpr std::size_t n = std::tuple_size_v<T>;
    if (in->size() != n) return length_error(n, in->size());
    template for (constexpr std::size_t i : std::views::iota(std::size_t{0}, n)) {
        if (auto s = decode_into((*in)[i], std::get<i>(out)); !s)
            return std::unexpected(with_index(std::move(s).error(), i));
    }
    return {};
}

template <class T>
status decode_members(const object& in, T& out, std::vector<bool>* used, std::size_t& hint) {
    check_record<T>();
    template for (constexpr std::meta::info b : base_classes<T>) {
        if (auto s = decode_members(in, static_cast<typename[:std::meta::type_of(b):]&>(out), used, hint); !s)
            return s;
    }
    template for (constexpr std::meta::info m : data_members<T>) {
        using M = typename[:std::meta::type_of(m):];
        if constexpr (!std::meta::has_identifier(m)) {
            static_assert(false, "metashift: unnamed data members (anonymous unions or structs) are "
                                 "not supported; specialize metashift::codec<T>");
        } else if constexpr (has_annotation<skip_t>(m)) {
        } else if constexpr (has_annotation<flatten_t>(m)) {
            if (auto s = decode_members(in, out.[:m:], used, hint); !s) return s;
        } else {
            static_assert(!std::is_const_v<M>,
                          "metashift: const data members cannot be decoded; specialize metashift::codec<T>");
            const std::size_t i = find_member(in, keys_of<m>, hint);
            if (i == npos) {
                if constexpr (is_required<m>)
                    return fail(errc::missing_field, std::format("missing required field '{}'", name_of<m>));
            } else {
                if (used) (*used)[i] = true;
                hint = i + 1;
                if constexpr (std::meta::is_bit_field(m)) {
                    auto field = from_value<M>(in[i].val);
                    if (!field) return std::unexpected(with_key(std::move(field).error(), in[i].key));
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
                    out.[:m:] = *field;  // truncation is detected on the next line
#pragma GCC diagnostic pop
                    if (out.[:m:] != *field)
                        return std::unexpected(with_key(out_of_range(in[i].val, "bit-field").error(), in[i].key));
                } else if (auto s = decode_into(in[i].val, out.[:m:]); !s) {
                    return std::unexpected(with_key(std::move(s).error(), in[i].key));
                }
            }
        }
    }
    return {};
}

template <class T>
status decode_record(const value& v, T& out) {
    const auto* in = v.get_if<object>();
    if (!in) return mismatch("object", v);
    std::size_t hint = 0;
    if constexpr (has_annotation<strict_t>(^^T)) {
        std::vector<bool> used(in->size(), false);
        if (auto s = decode_members(*in, out, &used, hint); !s) return s;
        if (auto it = std::ranges::find(used, false); it != used.end()) {
            const std::string& key = (*in)[static_cast<std::size_t>(it - used.begin())].key;
            return std::unexpected(with_key(
                error{errc::unknown_field, std::format("unknown field for {}", type_name<T>), {}, {}}, key));
        }
        return {};
    } else {
        return decode_members(*in, out, nullptr, hint);
    }
}

template <class T>
status decode_into(const value& v, T& out) {
    constexpr shape s = shape_of<T>();
    if constexpr (s == shape::custom) {
        auto decoded = codec<T>::decode(v);
        if (!decoded) return std::unexpected(std::move(decoded).error());
        out = std::move(*decoded);
        return {};
    } else if constexpr (s == shape::value) {
        out = v;
        return {};
    } else if constexpr (s == shape::object) {
        if (const auto* o = v.get_if<object>()) return out = *o, status{};
        return mismatch("object", v);
    } else if constexpr (s == shape::null) {
        if (v.is_null()) return {};
        return mismatch("null", v);
    } else if constexpr (s == shape::boolean) {
        if (const auto* b = v.get_if<bool>()) return out = *b, status{};
        return mismatch("boolean", v);
    } else if constexpr (s == shape::character) {
        const auto* str = v.get_if<std::string>();
        if (!str || str->size() != 1) return mismatch("single-character string", v);
        out = (*str)[0];
        return {};
    } else if constexpr (s == shape::byte) {
        std::uint8_t raw{};
        if (auto st = decode_integer(v, raw); !st) return st;
        out = std::byte{raw};
        return {};
    } else if constexpr (s == shape::integer) {
        return decode_integer(v, out);
    } else if constexpr (s == shape::floating) {
        return decode_floating(v, out);
    } else if constexpr (s == shape::enumeration) {
        return decode_enum(v, out);
    } else if constexpr (s == shape::char_array) {
        const auto* str = v.get_if<std::string>();
        if (!str) return mismatch("string", v);
        if (str->size() >= std::size(out)) return length_error(std::size(out) - 1, str->size());
        std::ranges::fill(out, '\0');
        std::ranges::copy(*str, out);
        return {};
    } else if constexpr (s == shape::path) {
        if (const auto* str = v.get_if<std::string>()) return out = std::filesystem::path{*str}, status{};
        return mismatch("string", v);
    } else if constexpr (s == shape::string) {
        static_assert(std::constructible_from<T, const std::string&> && !std::is_pointer_v<T> &&
                          !std::same_as<T, std::string_view>,
                      "metashift: cannot decode into a non-owning string type; use std::string");
        if (const auto* str = v.get_if<std::string>()) return out = T{*str}, status{};
        return mismatch("string", v);
    } else if constexpr (s == shape::optional) {
        if (v.is_null()) return out.reset(), status{};
        auto inner = from_value<typename T::value_type>(v);
        if (!inner) return std::unexpected(std::move(inner).error());
        out.emplace(std::move(*inner));
        return {};
    } else if constexpr (s == shape::pointer) {
        if (v.is_null()) return out.reset(), status{};
        using U = typename T::element_type;
        auto inner = from_value<U>(v);
        if (!inner) return std::unexpected(std::move(inner).error());
        out = T{new U{std::move(*inner)}};
        return {};
    } else if constexpr (s == shape::variant) {
        return decode_variant(v, out);
    } else if constexpr (s == shape::map) {
        return decode_map(v, out);
    } else if constexpr (s == shape::bytes) {
        return decode_bytes(v, out);
    } else if constexpr (s == shape::sequence) {
        return decode_sequence(v, out);
    } else if constexpr (s == shape::tuple) {
        return decode_tuple(v, out);
    } else if constexpr (s == shape::record) {
        return decode_record(v, out);
    } else {
        static_assert(false, "metashift: this type cannot be deserialized; specialize metashift::codec<T>");
    }
}

}  // namespace detail
/// @endcond

/// @brief True when `T` has a built-in mapping or a metashift::codec specialization.
///
/// The check is shallow: a struct satisfies it even if one of its members does not.
template <class T>
concept serializable = detail::shape_of<std::remove_cvref_t<T>>() != detail::shape::unsupported;

template <class T>
value to_value(const T& x) {
    return detail::encode(x);
}

template <class T>
result<T> from_value(const value& v) {
    if constexpr (detail::has_codec<T>) {
        return codec<T>::decode(v);
    } else {
        static_assert(std::default_initializable<T>,
                      "metashift::from_value<T> needs a default-constructible T or a metashift::codec<T>");
        T out{};
        if (auto s = detail::decode_into(v, out); !s) return std::unexpected(std::move(s).error());
        return out;
    }
}

}  // namespace metashift
