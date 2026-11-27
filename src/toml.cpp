#include "metashift/toml.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <unordered_map>
#include <variant>
#include <vector>

#include "metashift/base64.hpp"
#include "text.hpp"

namespace metashift::toml {

namespace {

using detail::status;

// ---- intermediate tree: tracks how each table came to exist ---------------------------

struct table;
using table_ptr = std::unique_ptr<table>;
struct table_array {
    std::vector<table_ptr> items;
};
struct entry;

struct table {
    enum class origin { implicit, header, dotted };
    origin how = origin::implicit;
    std::vector<entry> entries;
    std::unordered_map<std::string, std::size_t> index;  // built once the table grows large

    entry* find(std::string_view key);
    void add(std::string key, std::variant<value, table_ptr, table_array> slot);
    table* add_table(std::string key, origin how);
};

struct entry {
    std::string key;
    std::variant<value, table_ptr, table_array> slot;
};

entry* table::find(std::string_view key) {
    if (index.empty()) {
        const auto it = std::ranges::find(entries, key, &entry::key);
        return it == entries.end() ? nullptr : &*it;
    }
    const auto it = index.find(std::string{key});
    return it == index.end() ? nullptr : &entries[it->second];
}

void table::add(std::string key, std::variant<value, table_ptr, table_array> slot) {
    constexpr std::size_t linear_limit = 16;
    if (entries.size() == linear_limit)
        for (std::size_t i = 0; i < entries.size(); ++i) index.emplace(entries[i].key, i);
    if (entries.size() >= linear_limit) index.emplace(key, entries.size());
    entries.emplace_back(std::move(key), std::move(slot));
}

table* table::add_table(std::string key, origin how_created) {
    auto sub = std::make_unique<table>();
    sub->how = how_created;
    table* raw = sub.get();
    add(std::move(key), std::move(sub));
    return raw;
}

value finish(table& t) {
    object out;
    out.reserve(t.entries.size());
    for (entry& e : t.entries) {
        if (auto* v = std::get_if<value>(&e.slot)) {
            out.push_back(std::move(e.key), std::move(*v));
        } else if (auto* sub = std::get_if<table_ptr>(&e.slot)) {
            out.push_back(std::move(e.key), finish(**sub));
        } else {
            array items;
            for (table_ptr& item : std::get<table_array>(e.slot).items) items.push_back(finish(*item));
            out.push_back(std::move(e.key), value{std::move(items)});
        }
    }
    return value{std::move(out)};
}

// ---- lexical helpers --------------------------------------------------------------------

constexpr bool is_bare_key_char(char c) {
    return detail::is_alpha(c) || detail::is_digit(c) || c == '_' || c == '-';
}
constexpr bool is_token_char(char c) {
    return detail::is_alpha(c) || detail::is_digit(c) || c == '+' || c == '-' || c == '_' || c == '.' || c == ':';
}
constexpr bool is_forbidden_control(char c) {
    const auto u = static_cast<unsigned char>(c);
    return (u < 0x20 && c != '\t') || u == 0x7F;
}

int two_digits(std::string_view s, std::size_t i) {
    if (i + 1 >= s.size() || !detail::is_digit(s[i]) || !detail::is_digit(s[i + 1])) return -1;
    return (s[i] - '0') * 10 + (s[i + 1] - '0');
}

bool valid_date(std::string_view s) {
    if (s.size() != 10 || s[4] != '-' || s[7] != '-') return false;
    if (!std::ranges::all_of(s.substr(0, 4), detail::is_digit)) return false;
    const int year = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    const int month = two_digits(s, 5);
    const int day = two_digits(s, 8);
    if (month < 1 || month > 12 || day < 1) return false;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return day <= days[month - 1] + (month == 2 && leap ? 1 : 0);
}

bool valid_time(std::string_view s, bool allow_offset) {
    if (s.size() < 8 || s[2] != ':' || s[5] != ':') return false;
    const int hour = two_digits(s, 0), minute = two_digits(s, 3), second = two_digits(s, 6);
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) return false;
    std::size_t i = 8;
    if (i < s.size() && s[i] == '.') {
        const std::size_t first = ++i;
        while (i < s.size() && detail::is_digit(s[i])) ++i;
        if (i == first) return false;
    }
    if (i == s.size()) return true;
    if (!allow_offset) return false;
    if ((s[i] == 'Z' || s[i] == 'z') && i + 1 == s.size()) return true;
    if ((s[i] != '+' && s[i] != '-') || s.size() - i != 6 || s[i + 3] != ':') return false;
    const int offset_hour = two_digits(s, i + 1), offset_minute = two_digits(s, i + 4);
    return offset_hour >= 0 && offset_hour <= 23 && offset_minute >= 0 && offset_minute <= 59;
}

bool valid_datetime(std::string_view s) {
    if (s.size() >= 10 && s[4] == '-') {
        if (!valid_date(s.substr(0, 10))) return false;
        if (s.size() == 10) return true;
        if (s[10] != 'T' && s[10] != 't' && s[10] != ' ') return false;
        return valid_time(s.substr(11), true);
    }
    return valid_time(s, false);
}

/// Consumes `digit (_? digit)*` from `t` starting at `i`, appending the digits to `out`.
template <class Pred>
bool digit_run(std::string_view t, std::size_t& i, std::string& out, Pred is_valid) {
    if (i >= t.size() || !is_valid(t[i])) return false;
    out += t[i++];
    while (i < t.size()) {
        if (t[i] == '_') {
            if (i + 1 >= t.size() || !is_valid(t[i + 1])) return false;
            ++i;
        } else if (!is_valid(t[i])) {
            break;
        }
        out += t[i++];
    }
    return true;
}

// ---- parser -------------------------------------------------------------------------------

class parser {
public:
    parser(std::string_view text, const read_options& options) : text_(text), options_(options) {}

    result<value> document() {
        if (const auto bad = detail::find_invalid_utf8(text_)) {
            pos_ = *bad;
            return fail(errc::invalid_utf8, "document is not valid UTF-8");
        }
        if (text_.starts_with("\xEF\xBB\xBF")) pos_ = 3;
        for (;;) {
            skip_blanks();
            if (at_end()) break;
            if (peek() == '#') {
                if (auto s = skip_comment(); !s) return std::unexpected(s.error());
            } else if (peek() == '\n' || peek() == '\r') {
                if (auto s = newline(); !s) return std::unexpected(s.error());
            } else if (peek() == '[') {
                if (auto s = header(); !s) return std::unexpected(s.error());
            } else {
                if (auto s = key_value(*current_, 0); !s) return std::unexpected(s.error());
                if (auto s = end_of_line(); !s) return std::unexpected(s.error());
            }
        }
        return finish(root_);
    }

private:
    std::string_view text_;
    const read_options& options_;
    std::size_t pos_ = 0;
    table root_;
    table* current_ = &root_;

    bool at_end() const { return pos_ >= text_.size(); }
    char peek() const { return text_[pos_]; }
    bool looking_at(std::string_view s) const { return text_.substr(pos_).starts_with(s); }
    std::string here() const { return detail::describe_char(text_, pos_); }

    std::unexpected<error> fail(errc code, std::string message) const {
        return detail::fail_at(text_, pos_, code, std::move(message));
    }
    std::unexpected<error> fail_at(std::size_t where, errc code, std::string message) const {
        return detail::fail_at(text_, where, code, std::move(message));
    }

    void skip_blanks() {
        while (!at_end() && (peek() == ' ' || peek() == '\t')) ++pos_;
    }

    status newline() {
        if (peek() == '\n') return ++pos_, status{};
        if (looking_at("\r\n")) return pos_ += 2, status{};
        return fail(errc::syntax, "carriage return must be followed by a line feed");
    }

    status skip_comment() {
        while (!at_end() && peek() != '\n' && !looking_at("\r\n")) {
            if (is_forbidden_control(peek())) return fail(errc::syntax, "control character in comment");
            ++pos_;
        }
        return {};
    }

    status end_of_line() {
        skip_blanks();
        if (!at_end() && peek() == '#')
            if (auto s = skip_comment(); !s) return s;
        if (at_end()) return {};
        if (peek() == '\n' || peek() == '\r') return newline();
        return fail(errc::syntax, std::format("unexpected {}, expected end of line", here()));
    }

    status skip_filler() {  // whitespace, newlines and comments inside arrays
        for (;;) {
            skip_blanks();
            if (at_end()) return {};
            if (peek() == '#') {
                if (auto s = skip_comment(); !s) return s;
            } else if (peek() == '\n' || peek() == '\r') {
                if (auto s = newline(); !s) return s;
            } else {
                return {};
            }
        }
    }

    // ---- strings ----

    status escape(std::string& out) {
        ++pos_;  // backslash
        if (at_end()) return fail(errc::unexpected_end, "unterminated string");
        const char c = text_[pos_++];
        switch (c) {
            case 'b': out += '\b'; return {};
            case 't': out += '\t'; return {};
            case 'n': out += '\n'; return {};
            case 'f': out += '\f'; return {};
            case 'r': out += '\r'; return {};
            case '"': out += '"'; return {};
            case '\\': out += '\\'; return {};
            case 'u':
            case 'U': break;
            default:
                --pos_;
                return fail(errc::invalid_escape, std::format("invalid escape character {}", here()));
        }
        const std::size_t digits = c == 'u' ? 4 : 8;
        if (text_.size() - pos_ < digits) return fail(errc::unexpected_end, "unterminated unicode escape");
        char32_t cp = 0;
        for (std::size_t i = 0; i < digits; ++i) {
            const int h = detail::hex_value(text_[pos_ + i]);
            if (h < 0) return fail(errc::invalid_escape, std::format("\\{} needs {} hex digits", c, digits));
            cp = cp << 4 | static_cast<char32_t>(h);
        }
        if (!detail::is_scalar_value(cp)) return fail(errc::invalid_escape, "escape is not a Unicode scalar value");
        pos_ += digits;
        detail::append_utf8(out, cp);
        return {};
    }

    result<std::string> basic_string() {
        const std::size_t open = pos_++;
        std::string out;
        for (;;) {
            if (at_end() || peek() == '\n' || peek() == '\r') return fail_at(open, errc::syntax, "unterminated string");
            const char c = peek();
            if (c == '"') {
                ++pos_;
                return out;
            }
            if (c == '\\') {
                if (auto s = escape(out); !s) return std::unexpected(s.error());
            } else if (is_forbidden_control(c)) {
                return fail(errc::syntax, "control character in string; use an escape");
            } else {
                out += c;
                ++pos_;
            }
        }
    }

    result<std::string> literal_string() {
        const std::size_t open = pos_++;
        std::string out;
        for (;;) {
            if (at_end() || peek() == '\n' || peek() == '\r') return fail_at(open, errc::syntax, "unterminated string");
            const char c = peek();
            if (c == '\'') {
                ++pos_;
                return out;
            }
            if (is_forbidden_control(c)) return fail(errc::syntax, "control character in literal string");
            out += c;
            ++pos_;
        }
    }

    /// Shared body of `"""` and `'''` strings.
    result<std::string> multiline_string(char quote) {
        const std::size_t open = pos_;
        pos_ += 3;
        if (!at_end() && (peek() == '\n' || peek() == '\r'))
            if (auto s = newline(); !s) return std::unexpected(s.error());
        std::string out;
        for (;;) {
            if (at_end()) return fail_at(open, errc::unexpected_end, "unterminated multi-line string");
            const char c = peek();
            if (c == quote) {
                std::size_t n = 0;
                while (pos_ + n < text_.size() && text_[pos_ + n] == quote) ++n;
                if (n > 5) return fail(errc::syntax, "too many quotes at the end of a multi-line string");
                pos_ += n;
                if (n >= 3) {
                    out.append(n - 3, quote);
                    return out;
                }
                out.append(n, quote);
            } else if (c == '\\' && quote == '"') {
                std::size_t look = pos_ + 1;
                while (look < text_.size() && (text_[look] == ' ' || text_[look] == '\t')) ++look;
                if (look < text_.size() && (text_[look] == '\n' || text_[look] == '\r')) {
                    pos_ = look;  // line-ending backslash: drop the break and following whitespace
                    while (!at_end() && (peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r')) {
                        if (peek() == '\n' || peek() == '\r') {
                            if (auto s = newline(); !s) return std::unexpected(s.error());
                        } else {
                            ++pos_;
                        }
                    }
                } else if (auto s = escape(out); !s) {
                    return std::unexpected(s.error());
                }
            } else if (c == '\n' || c == '\r') {
                if (auto s = newline(); !s) return std::unexpected(s.error());
                out += '\n';
            } else if (is_forbidden_control(c)) {
                return fail(errc::syntax, "control character in multi-line string");
            } else {
                out += c;
                ++pos_;
            }
        }
    }

    // ---- keys ----

    result<std::string> simple_key() {
        if (at_end()) return fail(errc::unexpected_end, "expected a key");
        if (peek() == '"') {
            if (looking_at("\"\"\"")) return fail(errc::syntax, "multi-line strings cannot be keys");
            return basic_string();
        }
        if (peek() == '\'') {
            if (looking_at("'''")) return fail(errc::syntax, "multi-line strings cannot be keys");
            return literal_string();
        }
        const std::size_t start = pos_;
        while (!at_end() && is_bare_key_char(peek())) ++pos_;
        if (pos_ == start) return fail(errc::syntax, std::format("unexpected {}, expected a key", here()));
        return std::string{text_.substr(start, pos_ - start)};
    }

    result<std::vector<std::string>> dotted_key() {
        std::vector<std::string> parts;
        for (;;) {
            auto part = simple_key();
            if (!part) return std::unexpected(part.error());
            parts.push_back(std::move(*part));
            if (parts.size() > options_.max_depth) return fail(errc::depth_exceeded, "key has too many parts");
            skip_blanks();
            if (at_end() || peek() != '.') return parts;
            ++pos_;
            skip_blanks();
        }
    }

    // ---- values ----

    result<value> number(std::string_view token, std::size_t start) {
        const auto bad = [&] { return fail_at(start, errc::syntax, std::format("invalid value '{}'", token)); };
        std::string_view t = token;
        const bool negative = t.starts_with('-');
        const bool sign = negative || t.starts_with('+');
        if (sign) t.remove_prefix(1);
        if (t == "inf") return value{negative ? -HUGE_VAL : HUGE_VAL};
        if (t == "nan") return value{std::numeric_limits<double>::quiet_NaN()};

        if (!sign && t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'o' || t[1] == 'b')) {
            const int base = t[1] == 'x' ? 16 : t[1] == 'o' ? 8 : 2;
            std::string digits;
            std::size_t i = 2;
            const auto valid = [base](char c) { const int h = detail::hex_value(c); return h >= 0 && h < base; };
            if (!digit_run(t, i, digits, valid) || i != t.size()) return bad();
            std::uint64_t u{};
            const auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), u, base);
            if (ec != std::errc{} || u > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                return fail_at(start, errc::number_out_of_range, "integer does not fit in 64 bits");
            return value{u};
        }

        std::string clean = negative ? "-" : "";
        std::size_t i = 0;
        if (!digit_run(t, i, clean, detail::is_digit)) return bad();
        if (t[0] == '0' && i > 1) return fail_at(start, errc::syntax, "numbers cannot have leading zeros");
        bool integral = true;
        if (i < t.size() && t[i] == '.') {
            integral = false;
            clean += t[i++];
            if (!digit_run(t, i, clean, detail::is_digit)) return bad();
        }
        if (i < t.size() && (t[i] == 'e' || t[i] == 'E')) {
            integral = false;
            clean += 'e';
            ++i;
            if (i < t.size() && (t[i] == '+' || t[i] == '-')) clean += t[i++];
            if (!digit_run(t, i, clean, detail::is_digit)) return bad();
        }
        if (i != t.size()) return bad();
        if (integral) {
            std::int64_t n{};
            if (std::from_chars(clean.data(), clean.data() + clean.size(), n).ec != std::errc{})
                return fail_at(start, errc::number_out_of_range, "integer does not fit in 64 bits");
            return value{n};
        }
        if (const auto d = detail::parse_double(clean)) return value{*d};
        return fail_at(start, errc::number_out_of_range, "float is too large");
    }

    result<value> scalar() {
        const std::size_t start = pos_;
        while (!at_end() && is_token_char(peek())) ++pos_;
        if (pos_ == start) return fail(errc::syntax, std::format("unexpected {}, expected a value", here()));
        // A date may be followed by a space and a time.
        if (pos_ - start == 10 && text_[start + 4] == '-' && text_.size() - pos_ >= 4 && peek() == ' ' &&
            detail::is_digit(text_[pos_ + 1]) && detail::is_digit(text_[pos_ + 2]) && text_[pos_ + 3] == ':') {
            ++pos_;
            while (!at_end() && is_token_char(peek())) ++pos_;
        }
        const std::string_view token = text_.substr(start, pos_ - start);
        if (token == "true") return value{true};
        if (token == "false") return value{false};
        const bool dated = (token.size() >= 10 && detail::is_digit(token[0]) && token[4] == '-') ||
                           (token.size() >= 8 && token[2] == ':');
        if (dated) {
            if (!valid_datetime(token)) return fail_at(start, errc::syntax, std::format("invalid date-time '{}'", token));
            return value{token};
        }
        return number(token, start);
    }

    result<value> parse_array(std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        const std::size_t open = pos_++;
        array out;
        for (;;) {
            if (auto s = skip_filler(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_at(open, errc::unexpected_end, "unterminated array");
            if (peek() == ']') return ++pos_, value{std::move(out)};
            auto element = parse_value(depth + 1);
            if (!element) return element;
            out.push_back(std::move(*element));
            if (auto s = skip_filler(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_at(open, errc::unexpected_end, "unterminated array");
            if (peek() == ',') {
                ++pos_;
            } else if (peek() != ']') {
                return fail(errc::syntax, std::format("unexpected {}, expected ',' or ']'", here()));
            }
        }
    }

    result<value> inline_table(std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        const std::size_t open = pos_++;
        table scratch;
        scratch.how = table::origin::dotted;
        skip_blanks();
        if (!at_end() && peek() == '}') return ++pos_, value{object{}};
        for (;;) {
            if (auto s = key_value(scratch, depth + 1); !s) return std::unexpected(s.error());
            skip_blanks();
            if (at_end()) return fail_at(open, errc::unexpected_end, "unterminated inline table");
            if (peek() == '}') return ++pos_, finish(scratch);
            if (peek() != ',') {
                if (peek() == '\n' || peek() == '\r') return fail(errc::syntax, "inline tables must stay on one line");
                return fail(errc::syntax, std::format("unexpected {}, expected ',' or '}}'", here()));
            }
            ++pos_;
            skip_blanks();
            if (!at_end() && peek() == '}') return fail(errc::syntax, "trailing comma in inline table");
        }
    }

    result<value> parse_value(std::size_t depth) {
        if (at_end()) return fail(errc::unexpected_end, "expected a value");
        const auto as_value = [](std::string&& s) { return value{std::move(s)}; };
        switch (peek()) {
            case '"': return (looking_at("\"\"\"") ? multiline_string('"') : basic_string()).transform(as_value);
            case '\'': return (looking_at("'''") ? multiline_string('\'') : literal_string()).transform(as_value);
            case '[': return parse_array(depth);
            case '{': return inline_table(depth);
            default: return scalar();
        }
    }

    // ---- structure ----

    status key_value(table& into, std::size_t depth) {
        const std::size_t start = pos_;
        auto parts = dotted_key();
        if (!parts) return std::unexpected(parts.error());
        if (at_end() || peek() != '=')
            return fail(errc::syntax, std::format("unexpected {}, expected '=' after the key", here()));
        ++pos_;
        skip_blanks();
        auto v = parse_value(depth);
        if (!v) return std::unexpected(v.error());

        table* t = &into;
        for (std::size_t i = 0; i + 1 < parts->size(); ++i) {
            const std::string& part = (*parts)[i];
            entry* e = t->find(part);
            if (!e) {
                t = t->add_table(part, table::origin::dotted);
            } else if (auto* sub = std::get_if<table_ptr>(&e->slot)) {
                if ((*sub)->how == table::origin::header)
                    return fail_at(start, errc::duplicate_key,
                                   std::format("table '{}' was defined by a header and cannot be extended with dotted keys", part));
                (*sub)->how = table::origin::dotted;
                t = sub->get();
            } else {
                return fail_at(start, errc::duplicate_key, std::format("key '{}' is already defined and is not a table", part));
            }
        }
        if (t->find(parts->back()))
            return fail_at(start, errc::duplicate_key, std::format("key '{}' is already defined", parts->back()));
        t->add(std::move(parts->back()), std::move(*v));
        return {};
    }

    status header() {
        const std::size_t start = pos_;
        const bool is_array = looking_at("[[");
        pos_ += is_array ? 2 : 1;
        skip_blanks();
        auto parts = dotted_key();
        if (!parts) return std::unexpected(parts.error());
        if (!looking_at(is_array ? "]]" : "]"))
            return fail(errc::syntax, std::format("unexpected {}, expected '{}'", here(), is_array ? "]]" : "]"));
        pos_ += is_array ? 2 : 1;
        if (auto s = end_of_line(); !s) return s;

        table* t = &root_;
        for (std::size_t i = 0; i + 1 < parts->size(); ++i) {
            const std::string& part = (*parts)[i];
            entry* e = t->find(part);
            if (!e) {
                t = t->add_table(part, table::origin::implicit);
            } else if (auto* sub = std::get_if<table_ptr>(&e->slot)) {
                t = sub->get();
            } else if (auto* list = std::get_if<table_array>(&e->slot)) {
                t = list->items.back().get();
            } else {
                return fail_at(start, errc::duplicate_key, std::format("key '{}' is already defined and is not a table", part));
            }
        }
        const std::string& last = parts->back();
        entry* e = t->find(last);
        if (is_array) {
            if (!e) {
                table_array list;
                list.items.push_back(std::make_unique<table>());
                current_ = list.items.back().get();
                t->add(last, std::move(list));
            } else if (auto* list = std::get_if<table_array>(&e->slot)) {
                list->items.push_back(std::make_unique<table>());
                current_ = list->items.back().get();
            } else {
                return fail_at(start, errc::duplicate_key,
                               std::format("key '{}' is already defined and is not an array of tables", last));
            }
            current_->how = table::origin::header;
            return {};
        }
        if (!e) {
            current_ = t->add_table(last, table::origin::header);
        } else if (auto* sub = std::get_if<table_ptr>(&e->slot); sub && (*sub)->how == table::origin::implicit) {
            (*sub)->how = table::origin::header;
            current_ = sub->get();
        } else {
            return fail_at(start, errc::duplicate_key, std::format("table '{}' is already defined", last));
        }
        return {};
    }
};

// ---- writer ---------------------------------------------------------------------------------

bool is_table_array(const value& v) {
    const auto* a = v.get_if<array>();
    return a && !a->empty() && std::ranges::all_of(*a, &value::is_object);
}

bool is_section(const value& v) { return v.is_object() || is_table_array(v); }

class writer {
public:
    explicit writer(const write_options& options) : options_(options) {}

    result<std::string> run(const value& v) {
        const auto* root = v.get_if<object>();
        if (!root) return detail::fail(errc::not_representable, "a TOML document must be a table at the top level");
        if (auto s = write_table(*root, ""); !s) return std::unexpected(std::move(s).error());
        return std::move(out_);
    }

private:
    const write_options& options_;
    std::string out_;

    status write_string(std::string_view s) {
        if (detail::find_invalid_utf8(s)) return detail::fail(errc::invalid_utf8, "string is not valid UTF-8");
        out_ += '"';
        for (const char c : s) {
            switch (c) {
                case '"': out_ += "\\\""; break;
                case '\\': out_ += "\\\\"; break;
                case '\b': out_ += "\\b"; break;
                case '\t': out_ += "\\t"; break;
                case '\n': out_ += "\\n"; break;
                case '\f': out_ += "\\f"; break;
                case '\r': out_ += "\\r"; break;
                default:
                    if (is_forbidden_control(c))
                        out_ += std::format("\\u{:04X}", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    else
                        out_ += c;
            }
        }
        out_ += '"';
        return {};
    }

    status write_key(std::string_view key) {
        if (!key.empty() && std::ranges::all_of(key, is_bare_key_char)) return out_ += key, status{};
        return write_string(key);
    }

    status write_inline(const value& v) {
        switch (v.kind()) {
            case kind::null: return detail::fail(errc::not_representable, "TOML has no null value");
            case kind::boolean: out_ += *v.get_if<bool>() ? "true" : "false"; return {};
            case kind::integer: out_ += std::to_string(*v.get_if<std::int64_t>()); return {};
            case kind::unsigned_integer:
                return detail::fail(errc::not_representable, "TOML integers are limited to signed 64 bits");
            case kind::floating: {
                const double d = *v.get_if<double>();
                if (std::isnan(d)) out_ += "nan";
                else if (std::isinf(d)) out_ += d < 0 ? "-inf" : "inf";
                else out_ += detail::format_double(d);
                return {};
            }
            case kind::string: return write_string(*v.get_if<std::string>());
            case kind::binary: return write_string(base64::encode(*v.get_if<binary>()));
            case kind::array: {
                const array& a = *v.get_if<array>();
                out_ += '[';
                for (std::size_t i = 0; i < a.size(); ++i) {
                    if (i != 0) out_ += ", ";
                    if (auto s = write_inline(a[i]); !s) return std::unexpected(detail::with_index(std::move(s).error(), i));
                }
                out_ += ']';
                return {};
            }
            case kind::object: {
                const object& o = *v.get_if<object>();
                out_ += '{';
                bool first = true;
                for (const member& m : o) {
                    if (m.val.is_null()) continue;
                    out_ += first ? " " : ", ";
                    first = false;
                    if (auto s = write_key(m.key); !s) return s;
                    out_ += " = ";
                    if (auto s = write_inline(m.val); !s) return std::unexpected(detail::with_key(std::move(s).error(), m.key));
                }
                out_ += first ? "}" : " }";
                return {};
            }
        }
        return {};
    }

    void begin_section(std::string_view open, std::string_view name, std::string_view close) {
        if (!out_.empty() && options_.blank_line_between_tables) out_ += '\n';
        out_ += open;
        out_ += name;
        out_ += close;
        out_ += '\n';
    }

    status write_table(const object& o, const std::string& prefix) {
        for (const member& m : o) {
            if (m.val.is_null() || is_section(m.val)) continue;
            if (auto s = write_key(m.key); !s) return s;
            out_ += " = ";
            if (auto s = write_inline(m.val); !s) return std::unexpected(detail::with_key(std::move(s).error(), m.key));
            out_ += '\n';
        }
        for (const member& m : o) {
            if (!is_section(m.val)) continue;
            const std::size_t mark = out_.size();
            if (auto s = write_key(m.key); !s) return s;
            const std::string name = prefix + out_.substr(mark);
            out_.resize(mark);
            if (const auto* sub = m.val.get_if<object>()) {
                const bool has_sections = std::ranges::any_of(*sub, [](const member& x) { return is_section(x.val); });
                const bool has_pairs = std::ranges::any_of(*sub, [](const member& x) { return !x.val.is_null() && !is_section(x.val); });
                if (has_pairs || !has_sections) begin_section("[", name, "]");
                if (auto s = write_table(*sub, name + "."); !s) return std::unexpected(detail::with_key(std::move(s).error(), m.key));
            } else {
                const array& items = *m.val.get_if<array>();
                for (std::size_t i = 0; i < items.size(); ++i) {
                    begin_section("[[", name, "]]");
                    if (auto s = write_table(*items[i].get_if<object>(), name + "."); !s)
                        return std::unexpected(detail::with_key(detail::with_index(std::move(s).error(), i), m.key));
                }
            }
        }
        return {};
    }
};

}  // namespace

result<value> parse(std::string_view text, const read_options& options) {
    return parser{text, options}.document();
}

result<std::string> emit(const value& v, const write_options& options) {
    return writer{options}.run(v);
}

}  // namespace metashift::toml
