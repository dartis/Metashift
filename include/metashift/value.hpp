// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

/// @file value.hpp
/// @brief The format-independent document model shared by every codec.
#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "metashift/export.hpp"

namespace metashift {

/// @brief The type of the null value.
struct null_t {
    friend constexpr bool operator==(null_t, null_t) noexcept = default;
};

/// @brief The null value.
inline constexpr null_t null{};

class value;
struct member;

/// @brief An ordered sequence of values.
using array = std::vector<value>;

/// @brief Raw bytes. Text formats carry these as base64.
using binary = std::vector<std::byte>;

// GCC's -Wshadow flags scoped enumerators that share a name with a namespace member.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#endif

/// @brief The alternative a metashift::value currently holds.
enum class kind : std::uint8_t {
    null,
    boolean,
    integer,           ///< Fits in `std::int64_t`.
    unsigned_integer,  ///< Greater than `INT64_MAX`; fits in `std::uint64_t`.
    floating,
    string,
    binary,
    array,
    object,
};

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

/// @brief Name of a kind for messages, e.g. `"string"`.
[[nodiscard]] METASHIFT_EXPORT std::string_view kind_name(kind k) noexcept;

/// @brief A mapping from string keys to values that preserves insertion order.
///
/// Lookup is linear, which is the fastest choice for the small mappings that
/// structs produce. Two objects compare equal when they hold the same
/// key/value pairs in any order.
class object {
public:
    object() noexcept = default;
    /// @brief Builds an object from `{key, value}` pairs. Keys are not checked for uniqueness.
    object(std::initializer_list<member> init);

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;

    /// @brief The members in insertion order.
    [[nodiscard]] std::span<const member> members() const noexcept;
    [[nodiscard]] auto begin() const noexcept { return members_.begin(); }
    [[nodiscard]] auto end() const noexcept { return members_.end(); }
    [[nodiscard]] const member& operator[](std::size_t i) const noexcept;

    /// @brief Finds the value stored under `key`.
    /// @return A pointer to the value, or `nullptr` if the key is absent.
    [[nodiscard]] METASHIFT_EXPORT const value* find(std::string_view key) const noexcept;
    /// @copydoc find(std::string_view) const
    [[nodiscard]] METASHIFT_EXPORT value* find(std::string_view key) noexcept;
    [[nodiscard]] bool contains(std::string_view key) const noexcept { return find(key) != nullptr; }

    void reserve(std::size_t n);

    /// @brief Appends a member without checking for an existing key.
    /// @return A reference to the stored value, valid until the next insertion.
    value& push_back(std::string key, value v);

    METASHIFT_EXPORT friend bool operator==(const object& a, const object& b);

private:
    std::vector<member> members_;
};

/// @cond INTERNAL
namespace detail {
template <class T>
concept character = std::same_as<T, char> || std::same_as<T, wchar_t> || std::same_as<T, char8_t> ||
                    std::same_as<T, char16_t> || std::same_as<T, char32_t>;
template <class T>
concept plain_integer = std::integral<T> && !std::same_as<T, bool> && !character<T>;
}  // namespace detail
/// @endcond

/// @brief An immutable-by-convention tree value: null, boolean, number, string,
///        binary, array or object.
///
/// Every format parses into a `value` and emits from one; typed conversion
/// goes through @ref to_value and @ref from_value. Integers are normalised on
/// construction: anything that fits in `std::int64_t` is stored as one, so
/// equal numbers always compare equal regardless of the source type.
class value {
public:
    using storage = std::variant<null_t, bool, std::int64_t, std::uint64_t, double, std::string,
                                 binary, array, object>;

    value() noexcept = default;
    value(null_t) noexcept {}
    template <std::same_as<bool> B>
    value(B b) noexcept : data_(b) {}
    template <detail::plain_integer I>
    value(I i) noexcept : data_(normalise(i)) {}
    template <std::floating_point F>
    value(F f) noexcept : data_(static_cast<double>(f)) {}
    value(std::string s) noexcept;
    value(std::string_view s);
    value(const char* s);
    value(binary b) noexcept;
    value(array a) noexcept;
    value(object o) noexcept;

    [[nodiscard]] metashift::kind kind() const noexcept { return static_cast<metashift::kind>(data_.index()); }

    [[nodiscard]] bool is_null() const noexcept { return kind() == kind::null; }
    [[nodiscard]] bool is_bool() const noexcept { return kind() == kind::boolean; }
    /// @brief True for both signed and unsigned integers.
    [[nodiscard]] bool is_integer() const noexcept {
        return kind() == kind::integer || kind() == kind::unsigned_integer;
    }
    [[nodiscard]] bool is_float() const noexcept { return kind() == kind::floating; }
    [[nodiscard]] bool is_number() const noexcept { return is_integer() || is_float(); }
    [[nodiscard]] bool is_string() const noexcept { return kind() == kind::string; }
    [[nodiscard]] bool is_binary() const noexcept { return kind() == kind::binary; }
    [[nodiscard]] bool is_array() const noexcept { return kind() == kind::array; }
    [[nodiscard]] bool is_object() const noexcept { return kind() == kind::object; }

    /// @brief Access to the alternative of exactly type `T`.
    /// @tparam T One of the alternatives of @ref storage.
    /// @return A pointer to the held `T`, or `nullptr` if another alternative is active.
    template <class T>
    [[nodiscard]] const T* get_if() const noexcept {
        return std::get_if<T>(&data_);
    }
    /// @copydoc get_if() const
    template <class T>
    [[nodiscard]] T* get_if() noexcept {
        return std::get_if<T>(&data_);
    }

    /// @brief The underlying variant, for `std::visit`.
    [[nodiscard]] const storage& data() const noexcept { return data_; }

    /// @brief Structural equality. NaN compares unequal to itself, as for `double`.
    friend bool operator==(const value& a, const value& b);

private:
    template <std::signed_integral I>
    static storage normalise(I i) noexcept {
        return storage{std::in_place_type<std::int64_t>, i};
    }
    template <std::unsigned_integral U>
    static storage normalise(U u) noexcept {
        if (std::cmp_less_equal(u, std::numeric_limits<std::int64_t>::max()))
            return storage{std::in_place_type<std::int64_t>, static_cast<std::int64_t>(u)};
        return storage{std::in_place_type<std::uint64_t>, u};
    }

    storage data_;
};

/// @brief One key/value pair of an @ref object.
struct member {
    std::string key;
    value val;

    friend bool operator==(const member&, const member&) = default;
};

inline object::object(std::initializer_list<member> init) : members_(init) {}
inline std::size_t object::size() const noexcept { return members_.size(); }
inline bool object::empty() const noexcept { return members_.empty(); }
inline std::span<const member> object::members() const noexcept { return members_; }
inline const member& object::operator[](std::size_t i) const noexcept { return members_[i]; }
inline void object::reserve(std::size_t n) { members_.reserve(n); }
inline value& object::push_back(std::string key, value v) {
    return members_.emplace_back(std::move(key), std::move(v)).val;
}

inline value::value(std::string s) noexcept : data_(std::move(s)) {}
inline value::value(std::string_view s) : data_(std::in_place_type<std::string>, s) {}
inline value::value(const char* s) : data_(std::in_place_type<std::string>, s) {}
inline value::value(binary b) noexcept : data_(std::move(b)) {}
inline value::value(array a) noexcept : data_(std::move(a)) {}
inline value::value(object o) noexcept : data_(std::move(o)) {}

inline bool operator==(const value& a, const value& b) { return a.data_ == b.data_; }

}  // namespace metashift
