#include "metashift/json.hpp"

#include <charconv>
#include <cmath>
#include <format>

#include "metashift/base64.hpp"
#include "text.hpp"

namespace metashift::json {

namespace {

using detail::status;

class parser {
public:
    parser(std::string_view text, const read_options& options) : text_(text), options_(options) {}

    result<value> document() {
        if (text_.starts_with("\xEF\xBB\xBF")) pos_ = 3;
        auto v = parse_value(0);
        if (!v) return v;
        if (auto s = skip_whitespace(); !s) return std::unexpected(s.error());
        if (pos_ != text_.size())
            return fail(errc::trailing_data, std::format("unexpected {} after the document", here()));
        return v;
    }

private:
    std::string_view text_;
    const read_options& options_;
    std::size_t pos_ = 0;

    bool at_end() const { return pos_ >= text_.size(); }
    char peek() const { return text_[pos_]; }
    std::string here() const { return detail::describe_char(text_, pos_); }

    std::unexpected<error> fail(errc code, std::string message) const {
        return detail::fail_at(text_, pos_, code, std::move(message));
    }
    std::unexpected<error> fail_end(std::string_view expected) const {
        return fail(errc::unexpected_end, std::format("unexpected end of input, expected {}", expected));
    }

    status skip_whitespace() {
        while (!at_end()) {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos_;
            } else if (c == '/' && options_.allow_comments) {
                if (text_.substr(pos_).starts_with("//")) {
                    pos_ = std::min(text_.find('\n', pos_), text_.size());
                } else if (text_.substr(pos_).starts_with("/*")) {
                    const auto close = text_.find("*/", pos_ + 2);
                    if (close == std::string_view::npos) return fail(errc::unexpected_end, "unterminated comment");
                    pos_ = close + 2;
                } else {
                    return {};
                }
            } else {
                return {};
            }
        }
        return {};
    }

    result<value> parse_value(std::size_t depth) {
        if (auto s = skip_whitespace(); !s) return std::unexpected(s.error());
        if (at_end()) return fail_end("a value");
        switch (peek()) {
            case '{': return parse_object(depth);
            case '[': return parse_array(depth);
            case '"': return parse_string().transform([](std::string&& s) { return value{std::move(s)}; });
            case 't': return literal("true", value{true});
            case 'f': return literal("false", value{false});
            case 'n': return literal("null", value{});
            default:
                if (peek() == '-' || detail::is_digit(peek())) return parse_number();
                return fail(errc::syntax, std::format("unexpected {}, expected a value", here()));
        }
    }

    result<value> literal(std::string_view word, value v) {
        if (!text_.substr(pos_).starts_with(word))
            return fail(errc::syntax, std::format("invalid literal, expected '{}'", word));
        pos_ += word.size();
        return v;
    }

    result<value> parse_number() {
        const std::size_t start = pos_;
        const auto digits = [&] {
            const std::size_t first = pos_;
            while (!at_end() && detail::is_digit(peek())) ++pos_;
            return pos_ - first;
        };
        if (peek() == '-') ++pos_;
        if (at_end()) return fail_end("a digit");
        if (peek() == '0') {
            ++pos_;
            if (!at_end() && detail::is_digit(peek())) return fail(errc::syntax, "numbers cannot have leading zeros");
        } else if (digits() == 0) {
            return fail(errc::syntax, std::format("unexpected {} in number", here()));
        }
        bool integral = true;
        if (!at_end() && peek() == '.') {
            integral = false;
            ++pos_;
            if (digits() == 0) return fail(errc::syntax, "expected digits after the decimal point");
        }
        if (!at_end() && (peek() == 'e' || peek() == 'E')) {
            integral = false;
            ++pos_;
            if (!at_end() && (peek() == '+' || peek() == '-')) ++pos_;
            if (digits() == 0) return fail(errc::syntax, "expected digits in the exponent");
        }
        const std::string_view token = text_.substr(start, pos_ - start);
        const char* first = token.data();
        const char* last = first + token.size();
        if (integral) {
            if (std::int64_t i{}; std::from_chars(first, last, i).ec == std::errc{}) return value{i};
            if (std::uint64_t u{}; token[0] != '-' && std::from_chars(first, last, u).ec == std::errc{})
                return value{u};
        }
        if (const auto d = detail::parse_double(token)) return value{*d};
        pos_ = start;
        return fail(errc::number_out_of_range, std::format("number {} is too large", token));
    }

    result<char32_t> parse_hex4() {
        if (text_.size() - pos_ < 4) return fail_end("four hex digits");
        char32_t cp = 0;
        for (int i = 0; i < 4; ++i) {
            const int h = detail::hex_value(text_[pos_ + static_cast<std::size_t>(i)]);
            if (h < 0) return fail(errc::invalid_escape, "\\u must be followed by four hex digits");
            cp = cp << 4 | static_cast<char32_t>(h);
        }
        pos_ += 4;
        return cp;
    }

    status parse_escape(std::string& out) {
        ++pos_;  // backslash
        if (at_end()) return fail_end("an escape character");
        const char c = text_[pos_++];
        switch (c) {
            case '"': out += '"'; return {};
            case '\\': out += '\\'; return {};
            case '/': out += '/'; return {};
            case 'b': out += '\b'; return {};
            case 'f': out += '\f'; return {};
            case 'n': out += '\n'; return {};
            case 'r': out += '\r'; return {};
            case 't': out += '\t'; return {};
            case 'u': break;
            default:
                --pos_;
                return fail(errc::invalid_escape, std::format("invalid escape character {}", here()));
        }
        auto cp = parse_hex4();
        if (!cp) return std::unexpected(cp.error());
        if (*cp >= 0xDC00 && *cp <= 0xDFFF) {
            pos_ -= 6;
            return fail(errc::invalid_escape, "unpaired low surrogate");
        }
        if (*cp >= 0xD800 && *cp <= 0xDBFF) {
            if (!text_.substr(pos_).starts_with("\\u")) {
                pos_ -= 6;
                return fail(errc::invalid_escape, "unpaired high surrogate");
            }
            pos_ += 2;
            auto low = parse_hex4();
            if (!low) return std::unexpected(low.error());
            if (*low < 0xDC00 || *low > 0xDFFF) {
                pos_ -= 12;
                return fail(errc::invalid_escape, "unpaired high surrogate");
            }
            *cp = 0x10000 + ((*cp - 0xD800) << 10) + (*low - 0xDC00);
        }
        detail::append_utf8(out, *cp);
        return {};
    }

    result<std::string> parse_string() {
        const std::size_t open = pos_++;
        std::string out;
        for (;;) {
            const std::size_t run = pos_;
            while (!at_end() && peek() != '"' && peek() != '\\' && static_cast<unsigned char>(peek()) >= 0x20 &&
                   static_cast<unsigned char>(peek()) < 0x80)
                ++pos_;
            out.append(text_, run, pos_ - run);
            if (at_end()) {
                pos_ = open;
                return fail(errc::unexpected_end, "unterminated string");
            }
            const auto c = static_cast<unsigned char>(peek());
            if (c == '"') {
                ++pos_;
                return out;
            }
            if (c == '\\') {
                if (auto s = parse_escape(out); !s) return std::unexpected(s.error());
            } else if (c < 0x20) {
                return fail(errc::syntax, std::format("unescaped control character ({}) in string", here()));
            } else {
                const std::size_t n = detail::utf8_length(text_.substr(pos_));
                if (n == 0) return fail(errc::invalid_utf8, "invalid UTF-8 in string");
                out.append(text_, pos_, n);
                pos_ += n;
            }
        }
    }

    result<value> parse_array(std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        ++pos_;
        array out;
        for (bool first = true;; first = false) {
            if (auto s = skip_whitespace(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_end("']'");
            if (peek() == ']' && (first || options_.allow_trailing_commas)) {
                ++pos_;
                return value{std::move(out)};
            }
            auto element = parse_value(depth + 1);
            if (!element) return element;
            out.push_back(std::move(*element));
            if (auto s = skip_whitespace(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_end("',' or ']'");
            if (peek() == ']') {
                ++pos_;
                return value{std::move(out)};
            }
            if (peek() != ',') return fail(errc::syntax, std::format("unexpected {}, expected ',' or ']'", here()));
            ++pos_;
        }
    }

    result<value> parse_object(std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        ++pos_;
        object out;
        detail::key_tracker keys;
        for (bool first = true;; first = false) {
            if (auto s = skip_whitespace(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_end("'}'");
            if (peek() == '}' && (first || options_.allow_trailing_commas)) {
                ++pos_;
                return value{std::move(out)};
            }
            if (peek() != '"') return fail(errc::syntax, std::format("unexpected {}, expected a string key", here()));
            const std::size_t key_start = pos_;
            auto key = parse_string();
            if (!key) return std::unexpected(key.error());
            const bool duplicate = !keys.is_new(out, *key);
            if (duplicate && !options_.allow_duplicate_keys) {
                pos_ = key_start;
                return fail(errc::duplicate_key, std::format("duplicate key \"{}\"", *key));
            }
            if (auto s = skip_whitespace(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_end("':'");
            if (peek() != ':') return fail(errc::syntax, std::format("unexpected {}, expected ':'", here()));
            ++pos_;
            auto element = parse_value(depth + 1);
            if (!element) return element;
            if (duplicate) *out.find(*key) = std::move(*element);
            else out.push_back(std::move(*key), std::move(*element));
            if (auto s = skip_whitespace(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_end("',' or '}'");
            if (peek() == '}') {
                ++pos_;
                return value{std::move(out)};
            }
            if (peek() != ',') return fail(errc::syntax, std::format("unexpected {}, expected ',' or '}}'", here()));
            ++pos_;
        }
    }
};

class writer {
public:
    explicit writer(const write_options& options) : options_(options) {}

    result<std::string> run(const value& v) {
        if (auto s = write(v, 0); !s) return std::unexpected(std::move(s).error());
        return std::move(out_);
    }

private:
    const write_options& options_;
    std::string out_;

    void newline(unsigned level) {
        if (options_.indent == 0) return;
        out_ += '\n';
        out_.append(std::size_t{level} * options_.indent, ' ');
    }

    status write_string(std::string_view s) {
        if (detail::find_invalid_utf8(s))
            return detail::fail(errc::invalid_utf8, "string is not valid UTF-8");
        out_ += '"';
        for (const char c : s) {
            switch (c) {
                case '"': out_ += "\\\""; break;
                case '\\': out_ += "\\\\"; break;
                case '\b': out_ += "\\b"; break;
                case '\f': out_ += "\\f"; break;
                case '\n': out_ += "\\n"; break;
                case '\r': out_ += "\\r"; break;
                case '\t': out_ += "\\t"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20)
                        out_ += std::format("\\u{:04x}", static_cast<unsigned>(c));
                    else
                        out_ += c;
            }
        }
        out_ += '"';
        return {};
    }

    status write(const value& v, unsigned level) {
        switch (v.kind()) {
            case kind::null: out_ += "null"; return {};
            case kind::boolean: out_ += *v.get_if<bool>() ? "true" : "false"; return {};
            case kind::integer: out_ += std::to_string(*v.get_if<std::int64_t>()); return {};
            case kind::unsigned_integer: out_ += std::to_string(*v.get_if<std::uint64_t>()); return {};
            case kind::floating: {
                const double d = *v.get_if<double>();
                if (std::isfinite(d)) {
                    out_ += detail::format_double(d);
                } else if (options_.non_finite_as_null) {
                    out_ += "null";
                } else {
                    return detail::fail(errc::not_representable, "JSON cannot represent NaN or infinity");
                }
                return {};
            }
            case kind::string: return write_string(*v.get_if<std::string>());
            case kind::binary: return write_string(base64::encode(*v.get_if<binary>()));
            case kind::array: {
                const array& a = *v.get_if<array>();
                if (a.empty()) return out_ += "[]", status{};
                out_ += '[';
                for (std::size_t i = 0; i < a.size(); ++i) {
                    if (i != 0) out_ += ',';
                    newline(level + 1);
                    if (auto s = write(a[i], level + 1); !s)
                        return std::unexpected(detail::with_index(std::move(s).error(), i));
                }
                newline(level);
                out_ += ']';
                return {};
            }
            case kind::object: {
                const object& o = *v.get_if<object>();
                if (o.empty()) return out_ += "{}", status{};
                out_ += '{';
                for (std::size_t i = 0; i < o.size(); ++i) {
                    if (i != 0) out_ += ',';
                    newline(level + 1);
                    if (auto s = write_string(o[i].key); !s) return s;
                    out_ += options_.indent == 0 ? ":" : ": ";
                    if (auto s = write(o[i].val, level + 1); !s)
                        return std::unexpected(detail::with_key(std::move(s).error(), o[i].key));
                }
                newline(level);
                out_ += '}';
                return {};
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

}  // namespace metashift::json
