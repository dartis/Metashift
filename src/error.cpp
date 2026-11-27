#include "metashift/error.hpp"

#include <algorithm>
#include <format>

#include "text.hpp"

namespace metashift {

std::string_view describe(errc code) noexcept {
    switch (code) {
        case errc::syntax: return "syntax error";
        case errc::unexpected_end: return "unexpected end of input";
        case errc::invalid_utf8: return "invalid UTF-8";
        case errc::invalid_escape: return "invalid escape sequence";
        case errc::number_out_of_range: return "number out of range";
        case errc::depth_exceeded: return "nesting too deep";
        case errc::duplicate_key: return "duplicate key";
        case errc::trailing_data: return "trailing data";
        case errc::limit_exceeded: return "limit exceeded";
        case errc::type_mismatch: return "type mismatch";
        case errc::missing_field: return "missing field";
        case errc::unknown_field: return "unknown field";
        case errc::unknown_enumerator: return "unknown enumerator";
        case errc::out_of_range: return "value out of range";
        case errc::length_mismatch: return "length mismatch";
        case errc::invalid_base64: return "invalid base64";
        case errc::unsupported: return "unsupported construct";
        case errc::not_representable: return "value not representable in this format";
        case errc::io_error: return "I/O error";
    }
    return "unknown error";
}

std::string to_string(const error& e) {
    std::string out;
    if (e.where && e.where->line != 0)
        out = std::format("line {}, column {}: ", e.where->line, e.where->column);
    else if (e.where)
        out = std::format("byte {}: ", e.where->offset);
    if (!e.path.empty()) out += std::format("{}: ", detail::display_path(e.path));
    out += e.message.empty() ? std::string{describe(e.code)} : e.message;
    return out;
}

const std::error_category& error_category() noexcept {
    struct category final : std::error_category {
        const char* name() const noexcept override { return "metashift"; }
        std::string message(int code) const override {
            return std::string{describe(static_cast<errc>(code))};
        }
    };
    static const category instance;
    return instance;
}

namespace detail {

error with_key(error e, std::string_view key) {
    const bool identifier =
        !key.empty() && !is_digit(key.front()) &&
        std::ranges::all_of(key, [](char c) { return is_alpha(c) || is_digit(c) || c == '_' || c == '-'; });
    e.path.insert(0, identifier ? std::format(".{}", key) : std::format("[\"{}\"]", key));
    return e;
}

error with_index(error e, std::size_t index) {
    e.path.insert(0, std::format("[{}]", index));
    return e;
}

}  // namespace detail
}  // namespace metashift
