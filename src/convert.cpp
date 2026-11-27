#include "metashift/convert.hpp"

#include <charconv>

#include "metashift/base64.hpp"
#include "text.hpp"

namespace metashift::detail {

namespace {

std::string preview(const value& v) {
    if (const auto* i = v.get_if<std::int64_t>()) return std::to_string(*i);
    if (const auto* u = v.get_if<std::uint64_t>()) return std::to_string(*u);
    if (const auto* d = v.get_if<double>()) return std::isfinite(*d) ? format_double(*d) : "non-finite";
    return std::string{kind_name(v.kind())};
}

}  // namespace

std::unexpected<error> mismatch(std::string_view expected, const value& got) {
    return fail(errc::type_mismatch, std::format("expected {}, got {}", expected, kind_name(got.kind())));
}

std::unexpected<error> out_of_range(const value& got, std::string_view type) {
    return fail(errc::out_of_range, std::format("{} does not fit in {}", preview(got), type));
}

std::unexpected<error> length_error(std::size_t expected, std::size_t got) {
    return fail(errc::length_mismatch, std::format("expected {} elements, got {}", expected, got));
}

std::size_t find_member(const object& obj, std::span<const std::string_view> keys, std::size_t hint) noexcept {
    const auto matches = [&](std::size_t i) { return std::ranges::find(keys, obj[i].key) != keys.end(); };
    if (hint < obj.size() && matches(hint)) return hint;
    for (std::size_t i = 0; i < obj.size(); ++i)
        if (matches(i)) return i;
    return npos;
}

std::string scalar_to_key(const value& v) {
    if (const auto* s = v.get_if<std::string>()) return *s;
    if (const auto* b = v.get_if<bool>()) return *b ? "true" : "false";
    if (const auto* i = v.get_if<std::int64_t>()) return std::to_string(*i);
    if (const auto* u = v.get_if<std::uint64_t>()) return std::to_string(*u);
    if (const auto* d = v.get_if<double>()) {
        if (std::isnan(*d)) return "nan";
        if (std::isinf(*d)) return *d < 0 ? "-inf" : "inf";
        return format_double(*d);
    }
    return std::string{kind_name(v.kind())};
}

result<value> key_to_number(std::string_view key) {
    const char* first = key.data();
    const char* last = first + key.size();
    if (std::int64_t i{}; std::from_chars(first, last, i) == std::from_chars_result{last, std::errc{}}) return value{i};
    if (std::uint64_t u{}; std::from_chars(first, last, u) == std::from_chars_result{last, std::errc{}}) return value{u};
    if (double d{}; std::from_chars(first, last, d) == std::from_chars_result{last, std::errc{}}) return value{d};
    return fail(errc::type_mismatch, std::format("key '{}' is not a number", key));
}

result<binary> to_bytes(const value& v) {
    if (const auto* b = v.get_if<binary>()) return *b;
    if (const auto* s = v.get_if<std::string>()) return base64::decode(*s);
    return mismatch("binary or base64 string", v);
}

}  // namespace metashift::detail
