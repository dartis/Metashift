#include "text.hpp"

#include <charconv>
#include <format>

namespace metashift::detail {

std::size_t utf8_length(std::string_view s) noexcept {
    if (s.empty()) return 0;
    const auto b = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const auto cont = [&](std::size_t i, unsigned lo = 0x80, unsigned hi = 0xBF) {
        return i < s.size() && b(i) >= lo && b(i) <= hi;
    };
    const unsigned lead = b(0);
    if (lead < 0x80) return 1;
    if (lead >= 0xC2 && lead <= 0xDF) return cont(1) ? 2 : 0;
    if (lead == 0xE0) return cont(1, 0xA0) && cont(2) ? 3 : 0;
    if (lead == 0xED) return cont(1, 0x80, 0x9F) && cont(2) ? 3 : 0;
    if (lead >= 0xE1 && lead <= 0xEF) return cont(1) && cont(2) ? 3 : 0;
    if (lead == 0xF0) return cont(1, 0x90) && cont(2) && cont(3) ? 4 : 0;
    if (lead >= 0xF1 && lead <= 0xF3) return cont(1) && cont(2) && cont(3) ? 4 : 0;
    if (lead == 0xF4) return cont(1, 0x80, 0x8F) && cont(2) && cont(3) ? 4 : 0;
    return 0;
}

std::optional<std::size_t> find_invalid_utf8(std::string_view s) noexcept {
    std::size_t i = 0;
    while (i < s.size()) {
        if (static_cast<unsigned char>(s[i]) < 0x80) {
            ++i;
            continue;
        }
        const std::size_t n = utf8_length(s.substr(i));
        if (n == 0) return i;
        i += n;
    }
    return std::nullopt;
}

char32_t next_code_point(std::string_view s, std::size_t& i) noexcept {
    const auto b = [&](std::size_t k) { return static_cast<char32_t>(static_cast<unsigned char>(s[k])); };
    const char32_t lead = b(i);
    if (lead < 0x80) return ++i, lead;
    if (lead < 0xE0) return i += 2, (lead & 0x1F) << 6 | (b(i - 1) & 0x3F);
    if (lead < 0xF0) return i += 3, (lead & 0x0F) << 12 | (b(i - 2) & 0x3F) << 6 | (b(i - 1) & 0x3F);
    return i += 4, (lead & 0x07) << 18 | (b(i - 3) & 0x3F) << 12 | (b(i - 2) & 0x3F) << 6 | (b(i - 1) & 0x3F);
}

void append_utf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

location locate(std::string_view text, std::size_t offset) noexcept {
    offset = std::min(offset, text.size());
    location loc{offset, 1, 1};
    for (std::size_t i = 0; i < offset; ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == '\n') {
            ++loc.line;
            loc.column = 1;
        } else if ((c & 0xC0) != 0x80) {
            ++loc.column;
        }
    }
    return loc;
}

std::unexpected<error> fail_at(std::string_view text, std::size_t offset, errc code, std::string message) {
    return std::unexpected(error{code, std::move(message), {}, locate(text, offset)});
}

std::string describe_char(std::string_view text, std::size_t offset) {
    if (offset >= text.size()) return "end of input";
    const auto c = static_cast<unsigned char>(text[offset]);
    if (c == '\n') return "end of line";
    if (c < 0x20 || c == 0x7F) return std::format("byte 0x{:02X}", c);
    if (c < 0x80) return std::format("'{}'", static_cast<char>(c));
    const std::size_t n = utf8_length(text.substr(offset));
    if (n == 0) return std::format("byte 0x{:02X}", c);
    return std::format("'{}'", text.substr(offset, n));
}

std::string format_double(double d) {
    char buffer[32];
    const auto [end, ec] = std::to_chars(buffer, buffer + sizeof buffer, d);
    std::string out(buffer, end);
    if (out.find_first_of(".e") == std::string::npos) out += ".0";
    return out;
}

std::optional<double> parse_double(std::string_view token) noexcept {
    double d = 0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), d);
    if (ec == std::errc{}) return d;

    // Out of range: decide between overflow and underflow from the decimal magnitude.
    const bool negative = token.starts_with('-');
    std::string_view mantissa = token.substr(negative ? 1 : 0);
    long long exponent = 0;
    if (const auto e = mantissa.find_first_of("eE"); e != std::string_view::npos) {
        std::string_view digits = mantissa.substr(e + 1);
        const bool negative_exponent = digits.starts_with('-');
        if (digits.starts_with('+') || negative_exponent) digits.remove_prefix(1);
        if (std::from_chars(digits.data(), digits.data() + digits.size(), exponent).ec != std::errc{})
            exponent = 1'000'000'000;
        if (negative_exponent) exponent = -exponent;
        mantissa = mantissa.substr(0, e);
    }
    const auto point = std::min(mantissa.find('.'), mantissa.size());
    const auto first_nonzero = mantissa.find_first_not_of("0.");
    if (first_nonzero == std::string_view::npos) return negative ? -0.0 : 0.0;
    // Position of the leading digit relative to the decimal point.
    const long long magnitude = first_nonzero < point
                                    ? static_cast<long long>(point - first_nonzero)
                                    : -static_cast<long long>(first_nonzero - point - 1);
    if (magnitude + exponent > 0) return std::nullopt;
    return negative ? -0.0 : 0.0;
}

bool key_tracker::is_new(const object& so_far, std::string_view key) {
    if (!seen_) {
        if (so_far.size() < 16) return !so_far.contains(key);
        seen_.emplace();
        for (const member& m : so_far) seen_->insert(m.key);
    }
    return seen_->emplace(key).second;
}

std::string display_path(std::string_view path) {
    return std::format("${}", path);
}

}  // namespace metashift::detail
