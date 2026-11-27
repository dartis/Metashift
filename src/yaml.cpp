#include "metashift/yaml.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

#include "metashift/base64.hpp"
#include "text.hpp"

namespace metashift::yaml {

namespace {

using detail::status;

constexpr bool is_blank(char c) { return c == ' ' || c == '\t'; }
constexpr bool is_break(char c) { return c == '\n' || c == '\r'; }
constexpr bool is_flow_indicator(char c) { return c == ',' || c == '[' || c == ']' || c == '{' || c == '}'; }

std::string_view trim_blanks(std::string_view s) {
    while (!s.empty() && is_blank(s.back())) s.remove_suffix(1);
    while (!s.empty() && is_blank(s.front())) s.remove_prefix(1);
    return s;
}

// ---- core schema resolution -------------------------------------------------------------

std::optional<value> resolve_integer(std::string_view s) {
    const char* last = s.data() + s.size();
    if (s.starts_with("0o") || s.starts_with("0x")) {
        const int base = s[1] == 'o' ? 8 : 16;
        std::uint64_t u{};
        const auto [ptr, ec] = std::from_chars(s.data() + 2, last, u, base);
        if (s.size() > 2 && ec == std::errc{} && ptr == last) return value{u};
        return std::nullopt;
    }
    std::string_view digits = s;
    if (digits.starts_with('+') || digits.starts_with('-')) digits.remove_prefix(1);
    if (digits.empty() || !std::ranges::all_of(digits, detail::is_digit)) return std::nullopt;
    const std::string_view unsigned_part = s.starts_with('+') ? s.substr(1) : s;
    if (std::int64_t i{}; std::from_chars(unsigned_part.data(), last, i).ec == std::errc{}) return value{i};
    if (std::uint64_t u{}; s[0] != '-' && std::from_chars(unsigned_part.data(), last, u).ec == std::errc{})
        return value{u};
    const double d = detail::parse_double(unsigned_part).value_or(HUGE_VAL);
    return value{s[0] == '-' ? -std::abs(d) : d};
}

std::optional<value> resolve_float(std::string_view s) {
    std::string_view body = s;
    const bool negative = body.starts_with('-');
    if (negative || body.starts_with('+')) body.remove_prefix(1);
    if (body == ".inf" || body == ".Inf" || body == ".INF") return value{negative ? -HUGE_VAL : HUGE_VAL};
    if (s == ".nan" || s == ".NaN" || s == ".NAN") return value{std::numeric_limits<double>::quiet_NaN()};

    std::size_t i = 0;
    const auto digits = [&] {
        const std::size_t first = i;
        while (i < body.size() && detail::is_digit(body[i])) ++i;
        return i - first;
    };
    const std::size_t whole = digits();
    std::size_t fraction = 0;
    if (i < body.size() && body[i] == '.') {
        ++i;
        fraction = digits();
    }
    if (whole + fraction == 0) return std::nullopt;
    if (i < body.size() && (body[i] == 'e' || body[i] == 'E')) {
        ++i;
        if (i < body.size() && (body[i] == '+' || body[i] == '-')) ++i;
        if (digits() == 0) return std::nullopt;
    }
    if (i != body.size()) return std::nullopt;
    const std::string token = std::format("{}{}{}", negative ? "-" : "", body.starts_with('.') ? "0" : "", body);
    return value{detail::parse_double(token).value_or(negative ? -HUGE_VAL : HUGE_VAL)};
}

value resolve_plain(std::string_view s) {
    if (s.empty() || s == "~" || s == "null" || s == "Null" || s == "NULL") return value{};
    if (s == "true" || s == "True" || s == "TRUE") return value{true};
    if (s == "false" || s == "False" || s == "FALSE") return value{false};
    const char c = s[0];
    if (detail::is_digit(c) || c == '-' || c == '+' || c == '.') {
        if (auto i = resolve_integer(s)) return std::move(*i);
        if (auto f = resolve_float(s)) return std::move(*f);
    }
    return value{s};
}

std::size_t count_nodes(const value& v) {
    std::size_t n = 1;
    if (const auto* a = v.get_if<array>())
        for (const value& e : *a) n += count_nodes(e);
    else if (const auto* o = v.get_if<object>())
        for (const member& m : *o) n += count_nodes(m.val);
    return n;
}

// ---- parser ---------------------------------------------------------------------------------

struct properties {
    std::optional<std::string> anchor;
    std::optional<std::string> tag;
    bool any() const { return anchor || tag; }
};

/// A parsed node before tag resolution. Scalars keep their text in `v`.
struct node {
    value v;
    bool scalar = false;
    bool plain = false;
};

class parser {
public:
    parser(std::string_view text, const read_options& options) : text_(text), options_(options) {}

    result<value> document() {
        if (const auto bad = detail::find_invalid_utf8(text_)) {
            pos_ = *bad;
            return fail(errc::invalid_utf8, "document is not valid UTF-8");
        }
        if (text_.starts_with("\xEF\xBB\xBF")) pos_ = 3;

        for (;;) {  // directives
            auto indent = next_content_line();
            if (!indent) return std::unexpected(indent.error());
            if (*indent != 0 || peek() != '%') break;
            if (!looking_at("%YAML")) return fail(errc::unsupported, "only the %YAML directive is supported");
            pos_ = std::min(text_.find('\n', pos_), text_.size());
        }

        value root;
        if (!at_end() && !(at_document_marker() && looking_at("..."))) {
            // A block collection may share a line with its parent only inside a sequence,
            // so after an explicit `---` it has to start on the next line.
            const bool explicit_start = at_document_marker();
            if (explicit_start) pos_ += 3;
            auto parsed = block_value(-1, !explicit_start, false, 0);
            if (!parsed) return parsed;
            root = std::move(*parsed);
        }

        auto indent = next_content_line();
        if (!indent) return std::unexpected(indent.error());
        if (*indent >= 0) return fail(errc::syntax, "unexpected content; check the indentation of this line");
        if (!at_end() && looking_at("...")) {
            pos_ += 3;
            if (auto s = line_end(); !s) return std::unexpected(s.error());
            indent = next_content_line();
            if (!indent) return std::unexpected(indent.error());
        }
        if (!at_end()) return fail(errc::unsupported, "multiple documents in one stream are not supported");
        return root;
    }

private:
    std::string_view text_;
    const read_options& options_;
    std::size_t pos_ = 0;
    std::unordered_map<std::string, value> anchors_;
    std::size_t alias_nodes_ = 0;

    // ---- cursor ----

    bool at_end() const { return pos_ >= text_.size(); }
    char peek(std::size_t ahead = 0) const { return pos_ + ahead < text_.size() ? text_[pos_ + ahead] : '\0'; }
    bool looking_at(std::string_view s) const { return text_.substr(pos_).starts_with(s); }
    bool at_line_end() const { return at_end() || is_break(peek()); }
    bool ends_token(std::size_t at) const { return at >= text_.size() || is_blank(text_[at]) || is_break(text_[at]); }
    std::string here() const { return detail::describe_char(text_, pos_); }

    std::size_t line_start(std::size_t at) const {
        const auto nl = text_.rfind('\n', at == 0 ? 0 : at - 1);
        return at == 0 || nl == std::string_view::npos ? 0 : nl + 1;
    }
    int column() const { return static_cast<int>(pos_ - line_start(pos_)); }

    bool at_document_marker() const {
        return (pos_ == 0 || text_[pos_ - 1] == '\n') && (looking_at("---") || looking_at("...")) &&
               ends_token(pos_ + 3);
    }
    bool at_sequence_entry() const { return peek() == '-' && ends_token(pos_ + 1); }
    /// A ':' ends a key when followed by whitespace (or, in flow context, a flow indicator).
    bool at_value_indicator(std::size_t at, bool flow) const {
        return at < text_.size() && text_[at] == ':' &&
               (ends_token(at + 1) || (flow && is_flow_indicator(text_[at + 1])));
    }

    std::unexpected<error> fail(errc code, std::string message) const {
        return detail::fail_at(text_, pos_, code, std::move(message));
    }
    std::unexpected<error> fail_at(std::size_t where, errc code, std::string message) const {
        return detail::fail_at(text_, where, code, std::move(message));
    }

    void skip_blanks() {
        while (!at_end() && is_blank(peek())) ++pos_;
    }
    void consume_break() {
        if (looking_at("\r\n")) pos_ += 2;
        else if (!at_end()) ++pos_;
    }
    bool at_comment() const {
        return peek() == '#' && (pos_ == 0 || is_blank(text_[pos_ - 1]) || is_break(text_[pos_ - 1]));
    }
    void skip_to_line_end() {
        while (!at_line_end()) ++pos_;
    }

    /// Consumes trailing blanks, an optional comment and the line break.
    status line_end(bool* had_comment = nullptr) {
        skip_blanks();
        if (had_comment) *had_comment = at_comment();
        if (at_comment()) skip_to_line_end();
        if (!at_line_end()) return fail(errc::syntax, std::format("unexpected {}, expected end of line", here()));
        consume_break();
        return {};
    }

    /// Moves to the first character of the next line that has content.
    /// @return Its indentation, or -1 at the end of input or at a document marker.
    result<int> next_content_line() {
        // Rewind to the line start when only indentation precedes the cursor.
        const std::size_t begin = line_start(pos_);
        if (std::ranges::all_of(text_.substr(begin, pos_ - begin), [](char c) { return c == ' '; })) pos_ = begin;
        for (;;) {
            if (at_end()) return -1;
            const std::size_t line = pos_;
            while (peek() == ' ') ++pos_;
            const std::size_t indent = pos_ - line;
            const bool tab = peek() == '\t';
            skip_blanks();
            if (at_line_end()) {
                consume_break();
                continue;
            }
            if (peek() == '#') {
                skip_to_line_end();
                consume_break();
                continue;
            }
            if (tab) return fail(errc::syntax, "tabs cannot be used for indentation");
            pos_ = line + indent;
            if (indent == 0 && at_document_marker()) return -1;
            return static_cast<int>(indent);
        }
    }

    // ---- properties, anchors, tags ----

    result<properties> parse_properties() {
        properties out;
        for (;;) {
            if (peek() == '&') {
                const std::size_t start = ++pos_;
                while (!ends_token(pos_) && !is_flow_indicator(peek())) ++pos_;
                if (pos_ == start) return fail(errc::syntax, "anchor name is empty");
                out.anchor = std::string{text_.substr(start, pos_ - start)};
            } else if (peek() == '!') {
                const std::size_t start = pos_;
                if (looking_at("!<")) {
                    while (!at_line_end() && peek() != '>') ++pos_;
                    if (at_line_end()) return fail_at(start, errc::syntax, "unterminated verbatim tag");
                    ++pos_;
                } else {
                    while (!ends_token(pos_) && !is_flow_indicator(peek())) ++pos_;
                }
                out.tag = std::string{text_.substr(start, pos_ - start)};
            } else {
                return out;
            }
            skip_blanks();
        }
    }

    result<value> alias() {
        const std::size_t start = pos_++;
        while (!ends_token(pos_) && !is_flow_indicator(peek())) ++pos_;
        const std::string name{text_.substr(start + 1, pos_ - start - 1)};
        const auto it = anchors_.find(name);
        if (it == anchors_.end()) return fail_at(start, errc::syntax, std::format("unknown anchor '{}'", name));
        alias_nodes_ += count_nodes(it->second);
        if (alias_nodes_ > options_.max_alias_nodes)
            return fail_at(start, errc::limit_exceeded, "aliases expand to too many nodes");
        return it->second;
    }

    result<value> finish(const properties& props, node&& n, std::size_t where) {
        const auto bad_tag = [&](std::string_view expected) {
            return fail_at(where, errc::type_mismatch, std::format("node tagged {} is not {}", *props.tag, expected));
        };
        value out;
        if (!props.tag) {
            out = n.plain ? resolve_plain(*n.v.get_if<std::string>()) : std::move(n.v);
        } else {
            std::string_view tag = *props.tag;
            if (tag.starts_with("!!")) tag.remove_prefix(2);
            else if (tag.starts_with("!<tag:yaml.org,2002:") && tag.ends_with('>')) tag = tag.substr(20, tag.size() - 21);
            else if (tag != "!") return fail_at(where, errc::unsupported, std::format("tag '{}' is not supported", tag));

            const value resolved = n.scalar ? resolve_plain(*n.v.get_if<std::string>()) : value{};
            if (tag == "!") {
                out = std::move(n.v);
            } else if (tag == "str") {
                if (!n.scalar) return bad_tag("a scalar");
                out = std::move(n.v);
            } else if (tag == "int") {
                if (!n.scalar || !resolved.is_integer()) return bad_tag("an integer");
                out = resolved;
            } else if (tag == "float") {
                if (!n.scalar || !resolved.is_number()) return bad_tag("a number");
                if (const auto* i = resolved.get_if<std::int64_t>()) out = value{static_cast<double>(*i)};
                else if (const auto* u = resolved.get_if<std::uint64_t>()) out = value{static_cast<double>(*u)};
                else out = resolved;
            } else if (tag == "bool") {
                if (!n.scalar || !resolved.is_bool()) return bad_tag("a boolean");
                out = resolved;
            } else if (tag == "null") {
                if (!n.scalar || !resolved.is_null()) return bad_tag("null");
            } else if (tag == "binary") {
                if (!n.scalar) return bad_tag("a scalar");
                auto bytes = base64::decode(*n.v.get_if<std::string>());
                if (!bytes) return fail_at(where, errc::invalid_base64, "!!binary scalar is not valid base64");
                out = value{std::move(*bytes)};
            } else if (tag == "map") {
                if (!n.v.is_object()) return bad_tag("a mapping");
                out = std::move(n.v);
            } else if (tag == "seq") {
                if (!n.v.is_array()) return bad_tag("a sequence");
                out = std::move(n.v);
            } else {
                return fail_at(where, errc::unsupported, std::format("tag '{}' is not supported", *props.tag));
            }
        }
        if (props.anchor) anchors_.insert_or_assign(*props.anchor, out);
        return out;
    }

    // ---- scalars ----

    /// Reads plain-scalar text on the current line; stops before a comment, a value
    /// indicator and, in flow context, a flow indicator.
    std::string_view scan_plain(bool flow) {
        const std::size_t start = pos_;
        while (!at_line_end()) {
            const char c = peek();
            if (c == '#' && pos_ > start && is_blank(text_[pos_ - 1])) break;
            if (at_value_indicator(pos_, flow)) break;
            if (flow && is_flow_indicator(c)) break;
            ++pos_;
        }
        return trim_blanks(text_.substr(start, pos_ - start));
    }

    /// Handles a line break inside a quoted scalar: folds it and following blank lines.
    void fold_quoted(std::string& out, std::size_t keep) {
        while (out.size() > keep && is_blank(out.back())) out.pop_back();
        consume_break();
        std::size_t empty_lines = 0;
        for (;;) {
            skip_blanks();
            if (at_end() || !is_break(peek())) break;
            consume_break();
            ++empty_lines;
        }
        if (empty_lines == 0) out += ' ';
        else out.append(empty_lines, '\n');
    }

    result<char32_t> hex_escape(std::size_t digits) {
        if (text_.size() - pos_ < digits) return fail(errc::unexpected_end, "unterminated escape sequence");
        char32_t cp = 0;
        for (std::size_t i = 0; i < digits; ++i) {
            const int h = detail::hex_value(text_[pos_ + i]);
            if (h < 0) return fail(errc::invalid_escape, std::format("escape needs {} hex digits", digits));
            cp = cp << 4 | static_cast<char32_t>(h);
        }
        pos_ += digits;
        return cp;
    }

    status escape(std::string& out) {
        const std::size_t start = pos_++;  // backslash
        if (at_end()) return fail(errc::unexpected_end, "unterminated string");
        if (is_break(peek())) {  // escaped line break joins lines without a space
            consume_break();
            skip_blanks();
            return {};
        }
        const char c = text_[pos_++];
        std::size_t digits = 0;
        switch (c) {
            case '0': out += '\0'; return {};
            case 'a': out += '\a'; return {};
            case 'b': out += '\b'; return {};
            case 't':
            case '\t': out += '\t'; return {};
            case 'n': out += '\n'; return {};
            case 'v': out += '\v'; return {};
            case 'f': out += '\f'; return {};
            case 'r': out += '\r'; return {};
            case 'e': out += '\x1B'; return {};
            case ' ': out += ' '; return {};
            case '"': out += '"'; return {};
            case '/': out += '/'; return {};
            case '\\': out += '\\'; return {};
            case 'N': detail::append_utf8(out, 0x85); return {};
            case '_': detail::append_utf8(out, 0xA0); return {};
            case 'L': detail::append_utf8(out, 0x2028); return {};
            case 'P': detail::append_utf8(out, 0x2029); return {};
            case 'x': digits = 2; break;
            case 'u': digits = 4; break;
            case 'U': digits = 8; break;
            default: return fail_at(start, errc::invalid_escape, std::format("invalid escape '\\{}'", c));
        }
        auto cp = hex_escape(digits);
        if (!cp) return std::unexpected(cp.error());
        if (digits == 4 && *cp >= 0xD800 && *cp <= 0xDBFF && looking_at("\\u")) {  // JSON-style surrogate pair
            pos_ += 2;
            auto low = hex_escape(4);
            if (!low) return std::unexpected(low.error());
            if (*low >= 0xDC00 && *low <= 0xDFFF) *cp = 0x10000 + ((*cp - 0xD800) << 10) + (*low - 0xDC00);
            else return fail_at(start, errc::invalid_escape, "unpaired surrogate in escape");
        }
        if (!detail::is_scalar_value(*cp)) return fail_at(start, errc::invalid_escape, "escape is not a Unicode scalar value");
        detail::append_utf8(out, *cp);
        return {};
    }

    result<std::string> quoted() {
        const std::size_t open = pos_;
        const char quote = text_[pos_++];
        std::string out;
        std::size_t keep = 0;  // length that folding must not trim
        for (;;) {
            if (at_end()) return fail_at(open, errc::unexpected_end, "unterminated quoted string");
            const char c = peek();
            if (c == quote) {
                ++pos_;
                if (quote == '\'' && peek() == '\'') {
                    out += '\'';
                    ++pos_;
                    keep = out.size();
                    continue;
                }
                return out;
            }
            if (c == '\\' && quote == '"') {
                if (auto s = escape(out); !s) return std::unexpected(s.error());
                keep = out.size();
            } else if (is_break(c)) {
                fold_quoted(out, keep);
                keep = out.size();
            } else if (static_cast<unsigned char>(c) < 0x20 && c != '\t') {
                return fail(errc::syntax, "control character in quoted string");
            } else {
                out += c;
                ++pos_;
                if (!is_blank(c)) keep = out.size();
            }
        }
    }

    /// Plain scalar in block context, including folded continuation lines.
    result<std::string> plain_block(int parent_indent) {
        std::string out{scan_plain(false)};
        bool comment = false;
        if (auto s = line_end(&comment); !s) return std::unexpected(s.error());
        for (;;) {
            if (comment) return out;  // a comment ends a plain scalar
            std::size_t p = pos_;
            std::size_t breaks = 0;
            std::size_t indent = 0;
            bool more = false;
            while (p < text_.size()) {
                std::size_t q = p;
                while (q < text_.size() && text_[q] == ' ') ++q;
                indent = q - p;
                std::size_t r = q;
                while (r < text_.size() && is_blank(text_[r])) ++r;
                if (r < text_.size() && is_break(text_[r])) {  // blank line
                    ++breaks;
                    p = r + (text_.substr(r).starts_with("\r\n") ? 2 : 1);
                    continue;
                }
                more = r < text_.size() && text_[r] != '#' && static_cast<int>(indent) > parent_indent;
                p = more ? r : q;
                break;
            }
            if (!more) return out;
            pos_ = p;
            if (indent == 0 && at_document_marker()) return out;
            const std::string_view line = scan_plain(false);
            if (at_value_indicator(pos_, false))
                return fail(errc::syntax, "mapping values are not allowed inside a multi-line plain scalar");
            if (breaks == 0) out += ' ';
            else out.append(breaks, '\n');
            out += line;
            if (auto s = line_end(&comment); !s) return std::unexpected(s.error());
        }
    }

    result<std::string> block_scalar(int parent_indent) {
        const bool folded = peek() == '>';
        ++pos_;
        int chomp = 0;  // -1 strip, 0 clip, +1 keep
        int explicit_indent = 0;
        for (int i = 0; i < 2; ++i) {
            if ((peek() == '+' || peek() == '-') && chomp == 0) chomp = peek() == '+' ? 1 : -1, ++pos_;
            else if (peek() >= '1' && peek() <= '9' && explicit_indent == 0) explicit_indent = peek() - '0', ++pos_;
        }
        if (!at_line_end() && !is_blank(peek()))
            return fail(errc::syntax, std::format("unexpected {} in block scalar header", here()));
        if (auto s = line_end(); !s) return std::unexpected(s.error());

        const int min_indent = parent_indent + 1;
        int indent = explicit_indent > 0 ? std::max(parent_indent, 0) + explicit_indent : -1;
        std::vector<std::string_view> lines;
        std::size_t body = 0;  // lines up to and including the last one with content
        while (!at_end()) {
            const std::size_t line = pos_;
            std::size_t spaces = 0;
            while (line + spaces < text_.size() && text_[line + spaces] == ' ') ++spaces;
            const std::size_t content = line + spaces;
            if (content >= text_.size() || is_break(text_[content])) {
                const bool extra = indent >= 0 && spaces > static_cast<std::size_t>(indent);
                lines.push_back(extra ? text_.substr(line + static_cast<std::size_t>(indent), spaces - static_cast<std::size_t>(indent))
                                      : std::string_view{});
                if (extra) body = lines.size();  // spaces beyond the indentation are content
                pos_ = content;
                consume_break();
                continue;
            }
            if (indent < 0) indent = std::max(static_cast<int>(spaces), min_indent);
            if (static_cast<int>(spaces) < indent || (spaces == 0 && at_document_marker())) break;
            pos_ = line + static_cast<std::size_t>(indent);
            const std::size_t start = pos_;
            skip_to_line_end();
            lines.push_back(text_.substr(start, pos_ - start));
            body = lines.size();
            consume_break();
        }
        const std::size_t trailing = lines.size() - body;

        std::string out;
        std::size_t i = 0;
        while (i < body && lines[i].empty()) out += '\n', ++i;
        while (i < body) {
            const std::string_view line = lines[i];
            out += line;
            std::size_t next = i + 1;
            std::size_t empty = 0;
            while (next < body && lines[next].empty()) ++empty, ++next;
            if (next >= body) break;
            if (folded && !is_blank(line.front()) && !is_blank(lines[next].front())) {
                if (empty == 0) out += ' ';
                else out.append(empty, '\n');
            } else {
                out.append(empty + 1, '\n');
            }
            i = next;
        }
        if (body > 0 && chomp >= 0) out += '\n';
        if (chomp > 0) out.append(trailing, '\n');
        return out;
    }

    // ---- flow collections ----

    status skip_flow_space() {
        for (;;) {
            skip_blanks();
            if (at_end()) return {};
            if (is_break(peek())) consume_break();
            else if (at_comment()) skip_to_line_end();
            else return {};
        }
    }

    result<node> flow_scalar() {
        if (peek() == '"' || peek() == '\'')
            return quoted().transform([](std::string&& s) { return node{value{std::move(s)}, true, false}; });
        if (peek() == '|' || peek() == '>') return fail(errc::syntax, "block scalars are not allowed in flow collections");
        if (peek() == '#') return fail(errc::syntax, "a comment must be separated from the previous token by a space");
        const std::size_t start = pos_;
        std::string text{scan_plain(true)};
        while (at_line_end() && !at_end()) {  // multi-line plain scalar
            const std::size_t save = pos_;
            std::size_t breaks = 0;
            while (!at_end() && (is_blank(peek()) || is_break(peek()))) {
                if (is_break(peek())) ++breaks, consume_break();
                else ++pos_;
            }
            const std::string_view more = at_end() || peek() == '#' ? std::string_view{} : scan_plain(true);
            if (more.empty()) {
                pos_ = save;
                break;
            }
            if (breaks <= 1) text += ' ';
            else text.append(breaks - 1, '\n');
            text += more;
        }
        if (text.empty() && peek() == ':') return fail_at(start, errc::unsupported, "empty mapping keys are not supported");
        if (text.empty()) return fail_at(start, errc::syntax, std::format("unexpected {}, expected a value", here()));
        return node{value{std::move(text)}, true, true};
    }

    result<value> flow_node(std::size_t depth) {
        const std::size_t where = pos_;
        auto props = parse_properties();
        if (!props) return std::unexpected(props.error());
        if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
        if (peek() == '*') {
            if (props->any()) return fail(errc::syntax, "an alias cannot have an anchor or tag");
            return alias();
        }
        if (peek() == '[' || peek() == '{') {
            auto v = flow_collection(depth);
            if (!v) return v;
            return finish(*props, node{std::move(*v)}, where);
        }
        if (props->any() && (at_end() || peek() == ',' || peek() == ']' || peek() == '}'))
            return finish(*props, node{value{std::string{}}, true, true}, where);
        auto scalar = flow_scalar();
        if (!scalar) return std::unexpected(scalar.error());
        return finish(*props, std::move(*scalar), where);
    }

    /// A mapping key in flow context: a plain or quoted scalar, kept as text.
    result<std::string> flow_key() {
        if (peek() == '[' || peek() == '{' || peek() == '*' || peek() == '&' || peek() == '!')
            return fail(errc::unsupported, "mapping keys must be plain or quoted scalars");
        auto key = flow_scalar();
        if (!key) return std::unexpected(key.error());
        return std::move(*key->v.get_if<std::string>());
    }

    status merge_into(object& out, const value& source, std::size_t where) {
        const auto add = [&](const object& from) {
            for (const member& m : from)
                if (!out.contains(m.key)) out.push_back(m.key, m.val);
        };
        if (const auto* o = source.get_if<object>()) return add(*o), status{};
        if (const auto* a = source.get_if<array>(); a && std::ranges::all_of(*a, &value::is_object)) {
            for (const value& v : *a) add(*v.get_if<object>());
            return {};
        }
        return fail_at(where, errc::type_mismatch, "merge key '<<' needs a mapping or a sequence of mappings");
    }

    result<value> flow_collection(std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        const std::size_t open = pos_;
        const bool mapping = text_[pos_++] == '{';
        const char close = mapping ? '}' : ']';
        array items;
        object entries;
        detail::key_tracker keys;
        std::vector<std::pair<value, std::size_t>> merges;
        for (;;) {
            if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
            if (at_end()) return fail_at(open, errc::unexpected_end, "unterminated flow collection");
            if (peek() == close) {
                ++pos_;
                break;
            }
            // An explicit `? key` entry is accepted when the key is a scalar.
            const bool explicit_key = peek() == '?' && ends_token(pos_ + 1);
            if (explicit_key) {
                ++pos_;
                if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
            }
            const std::size_t start = pos_;
            if (explicit_key && (peek() == ',' || peek() == close))
                return fail(errc::unsupported, "empty mapping keys are not supported");
            if (mapping) {
                const bool plain = peek() != '"' && peek() != '\'';
                auto key = flow_key();
                if (!key) return std::unexpected(key.error());
                if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
                value v;
                if (peek() == ':') {
                    ++pos_;
                    if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
                    if (peek() != ',' && peek() != close) {
                        auto parsed = flow_node(depth + 1);
                        if (!parsed) return parsed;
                        v = std::move(*parsed);
                    }
                }
                if (plain && *key == "<<") {
                    merges.emplace_back(std::move(v), start);
                } else if (!keys.is_new(entries, *key)) {
                    return fail_at(start, errc::duplicate_key, std::format("duplicate key \"{}\"", *key));
                } else {
                    entries.push_back(std::move(*key), std::move(v));
                }
            } else {
                const bool json_like = peek() == '"' || peek() == '\'';  // such keys allow an adjacent ':'
                auto item = flow_node(depth + 1);
                if (!item) return item;
                if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
                if (peek() == ':' && (text_[start] == '[' || text_[start] == '{'))
                    return fail(errc::unsupported, "flow collections cannot be mapping keys");
                const bool has_value = at_value_indicator(pos_, true) || (json_like && peek() == ':');
                if (has_value || explicit_key) {  // single-pair mapping: [key: value]
                    const auto* key = item->get_if<std::string>();
                    if (!key) return fail_at(start, errc::unsupported, "mapping keys must be plain or quoted scalars");
                    value v;
                    if (has_value) {
                        ++pos_;
                        if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
                    }
                    if (has_value && peek() != ',' && peek() != close) {
                        auto parsed = flow_node(depth + 1);
                        if (!parsed) return parsed;
                        v = std::move(*parsed);
                    }
                    items.emplace_back(object{{*key, std::move(v)}});
                } else {
                    items.push_back(std::move(*item));
                }
            }
            if (auto s = skip_flow_space(); !s) return std::unexpected(s.error());
            if (peek() == ',') ++pos_;
            else if (!at_end() && peek() != close)
                return fail(errc::syntax, std::format("unexpected {}, expected ',' or '{}'", here(), close));
        }
        if (!mapping) return value{std::move(items)};
        for (const auto& [source, where] : merges)
            if (auto s = merge_into(entries, source, where); !s) return std::unexpected(s.error());
        return value{std::move(entries)};
    }

    // ---- block structure ----

    /// True when the scalar at the cursor is followed, on this line, by `: `.
    bool at_implicit_key() const {
        std::size_t p = pos_;
        if (peek() == '"' || peek() == '\'') {
            const char quote = text_[p++];
            for (;; ++p) {
                if (p >= text_.size() || is_break(text_[p])) return false;
                if (text_[p] == '\\' && quote == '"') ++p;
                else if (text_[p] == quote) {
                    if (quote == '\'' && p + 1 < text_.size() && text_[p + 1] == '\'') ++p;
                    else break;
                }
            }
            ++p;
            while (p < text_.size() && is_blank(text_[p])) ++p;
            return at_value_indicator(p, false);
        }
        for (; p < text_.size() && !is_break(text_[p]); ++p) {
            if (at_value_indicator(p, false)) return true;
            if (text_[p] == '#' && p > pos_ && is_blank(text_[p - 1])) return false;
        }
        return false;
    }

    /// Parses `? key` and its optional `: value` line. Only scalar keys are supported.
    status explicit_entry(int indent, std::size_t depth, object& out, detail::key_tracker& keys) {
        const std::size_t start = pos_++;
        skip_blanks();
        if (at_line_end() || at_comment()) {
            if (auto s = line_end(); !s) return s;
            auto next = next_content_line();
            if (!next) return std::unexpected(next.error());
            if (*next <= indent) return fail_at(start, errc::unsupported, "empty mapping keys are not supported");
        }
        const char c = peek();
        if (c == '&' || c == '!' || c == '*' || c == '[' || c == '{' || c == '?' || at_sequence_entry() ||
            (c != '|' && c != '>' && at_implicit_key()))
            return fail(errc::unsupported, "complex mapping keys are not supported");
        result<std::string> key = std::string{};
        if (c == '"' || c == '\'') {
            key = quoted();
            if (key)
                if (auto s = line_end(); !s) return s;
        } else if (c == '|' || c == '>') {
            key = block_scalar(indent);
        } else {
            key = plain_block(indent);
        }
        if (!key) return std::unexpected(key.error());

        auto next = next_content_line();
        if (!next) return std::unexpected(next.error());
        value v;
        if (*next == indent && peek() == ':' && ends_token(pos_ + 1)) {
            ++pos_;
            auto parsed = block_value(indent, true, false, depth + 1);
            if (!parsed) return std::unexpected(parsed.error());
            v = std::move(*parsed);
        }
        if (!keys.is_new(out, *key)) return fail_at(start, errc::duplicate_key, std::format("duplicate key \"{}\"", *key));
        out.push_back(std::move(*key), std::move(v));
        return {};
    }

    result<value> block_mapping(int indent, std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        object out;
        detail::key_tracker keys;
        std::vector<std::pair<value, std::size_t>> merges;
        for (;;) {
            const std::size_t start = pos_;
            if (peek() == '?' && ends_token(pos_ + 1)) {
                if (auto s = explicit_entry(indent, depth, out, keys); !s) return std::unexpected(s.error());
                auto next = next_content_line();
                if (!next) return std::unexpected(next.error());
                if (*next < indent) break;
                if (*next > indent) return fail(errc::syntax, "this line is indented more than its mapping");
                continue;
            }
            if (peek() == '&' || peek() == '!' || peek() == '*' || peek() == '[' || peek() == '{')
                return fail(errc::unsupported, "mapping keys must be plain or quoted scalars without anchors or tags");
            if (at_sequence_entry()) return fail(errc::syntax, "sequence entry where a mapping key was expected");
            const bool plain = peek() != '"' && peek() != '\'';
            std::string key;
            if (plain) {
                key = scan_plain(false);
            } else {
                auto text = quoted();
                if (!text) return std::unexpected(text.error());
                if (text_.substr(start, pos_ - start).contains('\n'))
                    return fail_at(start, errc::syntax, "a mapping key cannot span lines");
                key = std::move(*text);
                skip_blanks();
            }
            if (!at_value_indicator(pos_, false))
                return fail(errc::syntax, std::format("unexpected {}, expected ':' after the mapping key", here()));
            if (plain && key.empty()) return fail(errc::unsupported, "empty mapping keys are not supported");
            ++pos_;
            auto v = block_value(indent, false, true, depth + 1);
            if (!v) return v;
            if (plain && key == "<<") {
                merges.emplace_back(std::move(*v), start);
            } else if (!keys.is_new(out, key)) {
                return fail_at(start, errc::duplicate_key, std::format("duplicate key \"{}\"", key));
            } else {
                out.push_back(std::move(key), std::move(*v));
            }
            auto next = next_content_line();
            if (!next) return std::unexpected(next.error());
            if (*next < indent) break;
            if (*next > indent) return fail(errc::syntax, "this line is indented more than its mapping");
        }
        for (const auto& [source, where] : merges)
            if (auto s = merge_into(out, source, where); !s) return std::unexpected(s.error());
        return value{std::move(out)};
    }

    result<value> block_sequence(int indent, std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        array out;
        for (;;) {
            ++pos_;  // '-'
            auto v = block_value(indent, true, false, depth + 1);
            if (!v) return v;
            out.push_back(std::move(*v));
            auto next = next_content_line();
            if (!next) return std::unexpected(next.error());
            if (*next > indent) return fail(errc::syntax, "this line is indented more than its sequence");
            if (*next < indent || !at_sequence_entry()) break;
        }
        return value{std::move(out)};
    }

    /// Parses the node that starts at the cursor, which sits at column `col`.
    /// @param compact_ok Whether a block collection may start on this line.
    result<node> block_node(int col, int parent_indent, bool compact_ok, bool inline_properties, std::size_t depth) {
        const auto collection = [&](result<value>&& v) -> result<node> {
            if (!v) return std::unexpected(std::move(v).error());
            return node{std::move(*v)};
        };
        const char c = peek();
        const bool explicit_key = c == '?' && ends_token(pos_ + 1);
        if (at_sequence_entry() || explicit_key ||
            (c != '[' && c != '{' && c != '*' && c != '|' && c != '>' && at_implicit_key())) {
            if (!compact_ok) return fail(errc::syntax, "a nested collection must start on its own line");
            if (inline_properties)
                return fail(errc::unsupported, "anchors and tags must be on the line before a block collection");
            return collection(at_sequence_entry() ? block_sequence(col, depth) : block_mapping(col, depth));
        }
        if (c == '|' || c == '>')
            return block_scalar(parent_indent).transform([](std::string&& s) { return node{value{std::move(s)}, true, false}; });
        if (c == '[' || c == '{') {
            auto v = flow_collection(depth);
            if (!v) return std::unexpected(v.error());
            skip_blanks();
            if (at_value_indicator(pos_, false)) return fail(errc::unsupported, "flow collections cannot be mapping keys");
            if (auto s = line_end(); !s) return std::unexpected(s.error());
            return node{std::move(*v)};
        }
        if (c == '"' || c == '\'') {
            auto text = quoted();
            if (!text) return std::unexpected(text.error());
            if (auto s = line_end(); !s) return std::unexpected(s.error());
            return node{value{std::move(*text)}, true, false};
        }
        if (c == ',' || c == ']' || c == '}' || c == '%' || c == '@' || c == '`' || c == '#')
            return fail(errc::syntax, std::format("unexpected {}; quote the value if it is a string", here()));
        return plain_block(parent_indent).transform([](std::string&& s) { return node{value{std::move(s)}, true, true}; });
    }

    /// Parses the value that follows `key:`, `- ` or the document start.
    /// @param parent_indent The value must be indented more than this.
    /// @param sequence_at_parent_indent A mapping value may be a sequence at the key's own indentation.
    result<value> block_value(int parent_indent, bool compact_ok, bool sequence_at_parent_indent, std::size_t depth) {
        skip_blanks();
        const std::size_t where = pos_;
        auto first = parse_properties();
        if (!first) return std::unexpected(first.error());
        properties props = std::move(*first);
        bool inline_properties = props.any();

        // The node may start on a following line, and its properties may have lines of their own.
        while (at_line_end() || at_comment()) {
            if (auto s = line_end(); !s) return std::unexpected(s.error());
            auto indent = next_content_line();
            if (!indent) return std::unexpected(indent.error());
            if (sequence_at_parent_indent && *indent == parent_indent && *indent >= 0 && at_sequence_entry()) {
                auto v = block_sequence(*indent, depth);
                if (!v) return v;
                return finish(props, node{std::move(*v)}, where);
            }
            if (*indent <= parent_indent) return finish(props, node{value{std::string{}}, true, true}, where);
            compact_ok = true;
            auto more = parse_properties();
            if (!more) return std::unexpected(more.error());
            inline_properties = more->any();
            if (more->anchor) props.anchor = std::move(more->anchor);
            if (more->tag) props.tag = std::move(more->tag);
            if (!inline_properties) break;
        }

        if (peek() == '*') {
            std::size_t after = pos_ + 1;
            while (!ends_token(after) && !is_flow_indicator(text_[after])) ++after;
            while (after < text_.size() && is_blank(text_[after])) ++after;
            if (at_value_indicator(after, false)) return fail(errc::unsupported, "aliases cannot be mapping keys");
            if (props.any()) return fail(errc::syntax, "an alias cannot have an anchor or tag");
            auto v = alias();
            if (!v) return v;
            if (auto s = line_end(); !s) return std::unexpected(s.error());
            return v;
        }
        auto parsed = block_node(column(), parent_indent, compact_ok, inline_properties, depth);
        if (!parsed) return std::unexpected(parsed.error());
        return finish(props, std::move(*parsed), where);
    }
};

// ---- writer -----------------------------------------------------------------------------------

/// Code points YAML does not allow unescaped, or that some parsers treat as line breaks.
constexpr bool needs_escape(char32_t cp) {
    return cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || cp == 0x2028 || cp == 0x2029 || cp == 0xFEFF || cp == 0xFFFE ||
           cp == 0xFFFF;
}

bool has_escapes(std::string_view s) {
    for (std::size_t i = 0; i < s.size();)
        if (needs_escape(detail::next_code_point(s, i))) return true;
    return false;
}

/// True unless every YAML 1.1 and 1.2 parser reads the plain form back as this string.
/// `s` must be valid UTF-8.
bool needs_quotes(std::string_view s) {
    if (s.empty()) return true;
    const char first = s.front();
    if (!(detail::is_alpha(first) || first == '_' || first == '/' || static_cast<unsigned char>(first) >= 0x80)) return true;
    if (is_blank(s.back()) || s.back() == ':') return true;
    if (s.find(": ") != s.npos || s.find(" #") != s.npos) return true;
    if (has_escapes(s)) return true;
    std::string lower{s};
    for (char& c : lower) c = detail::to_lower(c);
    for (std::string_view word : {"yes", "no", "on", "off", "true", "false", "null"})
        if (lower == word) return true;
    return !resolve_plain(s).is_string();
}

/// YAML 1.1 parsers only recognise a float with a decimal point: 1e+21 becomes 1.0e+21.
std::string yaml_double(double d) {
    std::string text = detail::format_double(d);
    if (const auto e = text.find('e'); e != text.npos && text.find('.') == text.npos) text.insert(e, ".0");
    return text;
}

class writer {
public:
    explicit writer(const write_options& options) : step_(std::max(options.indent, 1u)) {}

    result<std::string> run(const value& v) {
        if (auto s = write_node(v, 0); !s) return std::unexpected(std::move(s).error());
        return std::move(out_);
    }

private:
    std::size_t step_;
    std::string out_;

    status write_string(std::string_view s) {
        if (detail::find_invalid_utf8(s)) return detail::fail(errc::invalid_utf8, "string is not valid UTF-8");
        if (!needs_quotes(s)) return out_ += s, status{};
        out_ += '"';
        for (std::size_t i = 0; i < s.size();) {
            const std::size_t start = i;
            const char32_t cp = detail::next_code_point(s, i);
            switch (cp) {
                case '"': out_ += "\\\""; break;
                case '\\': out_ += "\\\\"; break;
                case '\n': out_ += "\\n"; break;
                case '\t': out_ += "\\t"; break;
                case '\r': out_ += "\\r"; break;
                case 0: out_ += "\\0"; break;
                case 0x85: out_ += "\\N"; break;
                case 0x2028: out_ += "\\L"; break;
                case 0x2029: out_ += "\\P"; break;
                default:
                    if (!needs_escape(cp)) out_ += s.substr(start, i - start);
                    else if (cp < 0x100) out_ += std::format("\\x{:02X}", static_cast<unsigned>(cp));
                    else out_ += std::format("\\u{:04X}", static_cast<unsigned>(cp));
            }
        }
        out_ += '"';
        return {};
    }

    static bool is_leaf(const value& v) {
        if (const auto* a = v.get_if<array>()) return a->empty();
        if (const auto* o = v.get_if<object>()) return o->empty();
        return true;
    }

    status write_leaf(const value& v) {
        switch (v.kind()) {
            case kind::null: out_ += "null"; return {};
            case kind::boolean: out_ += *v.get_if<bool>() ? "true" : "false"; return {};
            case kind::integer: out_ += std::to_string(*v.get_if<std::int64_t>()); return {};
            case kind::unsigned_integer: out_ += std::to_string(*v.get_if<std::uint64_t>()); return {};
            case kind::floating: {
                const double d = *v.get_if<double>();
                if (std::isnan(d)) out_ += ".nan";
                else if (std::isinf(d)) out_ += d < 0 ? "-.inf" : ".inf";
                else out_ += yaml_double(d);
                return {};
            }
            case kind::string: return write_string(*v.get_if<std::string>());
            case kind::binary:
                out_ += "!!binary ";
                out_ += base64::encode(*v.get_if<binary>());
                return {};
            case kind::array: out_ += "[]"; return {};
            case kind::object: out_ += "{}"; return {};
        }
        return {};
    }

    /// Writes a collection whose first line continues the current output line.
    status write_block(const value& v, std::size_t indent) {
        bool first = true;
        const auto lead = [&] {
            if (!first) out_.append(indent, ' ');
            first = false;
        };
        if (const auto* a = v.get_if<array>()) {
            for (std::size_t i = 0; i < a->size(); ++i) {
                lead();
                out_ += "- ";
                const value& item = (*a)[i];
                status s = is_leaf(item) ? write_leaf(item) : write_block(item, indent + 2);
                if (!s) return std::unexpected(detail::with_index(std::move(s).error(), i));
                if (is_leaf(item)) out_ += '\n';
            }
            return {};
        }
        for (const member& m : *v.get_if<object>()) {
            lead();
            if (auto s = write_string(m.key); !s) return s;
            out_ += ':';
            status s;
            if (is_leaf(m.val)) {
                out_ += ' ';
                s = write_leaf(m.val);
                out_ += '\n';
            } else {
                out_ += '\n';
                out_.append(indent + step_, ' ');
                s = write_block(m.val, indent + step_);
            }
            if (!s) return std::unexpected(detail::with_key(std::move(s).error(), m.key));
        }
        return {};
    }

    status write_node(const value& v, std::size_t indent) {
        if (!is_leaf(v)) return write_block(v, indent);
        if (auto s = write_leaf(v); !s) return s;
        out_ += '\n';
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

}  // namespace metashift::yaml
