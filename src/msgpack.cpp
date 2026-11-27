#include "metashift/msgpack.hpp"

#include <bit>
#include <concepts>
#include <cstdint>
#include <format>
#include <limits>

#include "text.hpp"

namespace metashift::msgpack {

namespace {

using detail::status;

class reader {
public:
    reader(std::span<const std::byte> in, const read_options& options) : in_(in), options_(options) {}

    result<value> document() {
        auto v = read(0);
        if (!v) return v;
        if (pos_ != in_.size())
            return fail(errc::trailing_data, std::format("{} unexpected bytes after the object", in_.size() - pos_));
        return v;
    }

private:
    std::span<const std::byte> in_;
    const read_options& options_;
    std::size_t pos_ = 0;

    std::size_t remaining() const { return in_.size() - pos_; }

    std::unexpected<error> fail(errc code, std::string message) const {
        return std::unexpected(error{code, std::move(message), {}, location{pos_, 0, 0}});
    }
    std::unexpected<error> truncated() const { return fail(errc::unexpected_end, "input ends inside an object"); }

    template <std::unsigned_integral U>
    result<U> big_endian() {
        if (remaining() < sizeof(U)) return truncated();
        U out = 0;
        for (std::size_t i = 0; i < sizeof(U); ++i)
            out = static_cast<U>(static_cast<U>(out << 8) | std::to_integer<U>(in_[pos_ + i]));
        pos_ += sizeof(U);
        return out;
    }

    template <std::unsigned_integral U>
    result<std::size_t> length() {
        return big_endian<U>().transform([](U n) { return static_cast<std::size_t>(n); });
    }

    template <std::unsigned_integral U>
    result<value> unsigned_value() {
        return big_endian<U>().transform([](U u) { return value{u}; });
    }

    template <std::unsigned_integral U>
    result<value> signed_value() {
        return big_endian<U>().transform([](U u) { return value{static_cast<std::make_signed_t<U>>(u)}; });
    }

    result<std::string> read_string(std::size_t n) {
        if (remaining() < n) return truncated();
        std::string out(reinterpret_cast<const char*>(in_.data() + pos_), n);
        if (options_.validate_utf8 && detail::find_invalid_utf8(out))
            return fail(errc::invalid_utf8, "str payload is not valid UTF-8");
        pos_ += n;
        return out;
    }

    result<value> read_binary(std::size_t n) {
        if (remaining() < n) return truncated();
        binary out(in_.begin() + static_cast<std::ptrdiff_t>(pos_), in_.begin() + static_cast<std::ptrdiff_t>(pos_ + n));
        pos_ += n;
        return value{std::move(out)};
    }

    result<value> read_array(std::size_t n, std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        if (remaining() < n) return truncated();
        array out;
        out.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            auto element = read(depth + 1);
            if (!element) return element;
            out.push_back(std::move(*element));
        }
        return value{std::move(out)};
    }

    result<std::string> read_key() {
        if (remaining() == 0) return truncated();
        const auto tag = std::to_integer<std::uint8_t>(in_[pos_]);
        result<std::size_t> n = std::size_t{0};
        if ((tag & 0xE0) == 0xA0) {
            ++pos_;
            n = tag & 0x1Fu;
        } else if (tag == 0xD9) {
            ++pos_;
            n = length<std::uint8_t>();
        } else if (tag == 0xDA) {
            ++pos_;
            n = length<std::uint16_t>();
        } else if (tag == 0xDB) {
            ++pos_;
            n = length<std::uint32_t>();
        } else {
            return fail(errc::unsupported, "map keys must be strings");
        }
        return n.and_then([&](std::size_t size) { return read_string(size); });
    }

    result<value> read_map(std::size_t n, std::size_t depth) {
        if (depth >= options_.max_depth) return fail(errc::depth_exceeded, "maximum nesting depth exceeded");
        if (remaining() / 2 < n) return truncated();
        object out;
        out.reserve(n);
        detail::key_tracker keys;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t key_start = pos_;
            auto key = read_key();
            if (!key) return std::unexpected(key.error());
            if (!keys.is_new(out, *key)) {
                pos_ = key_start;
                return fail(errc::duplicate_key, std::format("duplicate key \"{}\"", *key));
            }
            auto element = read(depth + 1);
            if (!element) return element;
            out.push_back(std::move(*key), std::move(*element));
        }
        return value{std::move(out)};
    }

    result<value> read(std::size_t depth) {
        if (remaining() == 0) return truncated();
        const auto tag = std::to_integer<std::uint8_t>(in_[pos_++]);
        const auto string_of = [&](result<std::size_t> n) {
            return n.and_then([&](std::size_t size) { return read_string(size); })
                .transform([](std::string&& s) { return value{std::move(s)}; });
        };
        const auto binary_of = [&](result<std::size_t> n) {
            return n.and_then([&](std::size_t size) { return read_binary(size); });
        };
        const auto array_of = [&](result<std::size_t> n) {
            return n.and_then([&](std::size_t size) { return read_array(size, depth); });
        };
        const auto map_of = [&](result<std::size_t> n) {
            return n.and_then([&](std::size_t size) { return read_map(size, depth); });
        };

        if (tag <= 0x7F) return value{tag};
        if (tag >= 0xE0) return value{static_cast<std::int8_t>(tag)};
        if ((tag & 0xE0) == 0xA0) return string_of(std::size_t{tag & 0x1Fu});
        if ((tag & 0xF0) == 0x90) return array_of(std::size_t{tag & 0x0Fu});
        if ((tag & 0xF0) == 0x80) return map_of(std::size_t{tag & 0x0Fu});

        switch (tag) {
            case 0xC0: return value{};
            case 0xC2: return value{false};
            case 0xC3: return value{true};
            case 0xC4: return binary_of(length<std::uint8_t>());
            case 0xC5: return binary_of(length<std::uint16_t>());
            case 0xC6: return binary_of(length<std::uint32_t>());
            case 0xCA:
                return big_endian<std::uint32_t>().transform(
                    [](std::uint32_t bits) { return value{static_cast<double>(std::bit_cast<float>(bits))}; });
            case 0xCB:
                return big_endian<std::uint64_t>().transform(
                    [](std::uint64_t bits) { return value{std::bit_cast<double>(bits)}; });
            case 0xCC: return unsigned_value<std::uint8_t>();
            case 0xCD: return unsigned_value<std::uint16_t>();
            case 0xCE: return unsigned_value<std::uint32_t>();
            case 0xCF: return unsigned_value<std::uint64_t>();
            case 0xD0: return signed_value<std::uint8_t>();
            case 0xD1: return signed_value<std::uint16_t>();
            case 0xD2: return signed_value<std::uint32_t>();
            case 0xD3: return signed_value<std::uint64_t>();
            case 0xD9: return string_of(length<std::uint8_t>());
            case 0xDA: return string_of(length<std::uint16_t>());
            case 0xDB: return string_of(length<std::uint32_t>());
            case 0xDC: return array_of(length<std::uint16_t>());
            case 0xDD: return array_of(length<std::uint32_t>());
            case 0xDE: return map_of(length<std::uint16_t>());
            case 0xDF: return map_of(length<std::uint32_t>());
            default: break;
        }
        --pos_;
        if (tag == 0xC1) return fail(errc::syntax, "0xC1 is not a valid MessagePack type byte");
        return fail(errc::unsupported, std::format("extension type (byte 0x{:02X}) is not supported", tag));
    }
};

class writer {
public:
    explicit writer(const write_options& options) : options_(options) {}

    result<binary> run(const value& v) {
        if (auto s = write(v); !s) return std::unexpected(std::move(s).error());
        return std::move(out_);
    }

private:
    const write_options& options_;
    binary out_;

    void byte(std::uint8_t b) { out_.push_back(std::byte{b}); }

    template <std::unsigned_integral U>
    void big_endian(U u) {
        for (std::size_t i = sizeof(U); i-- > 0;) byte(static_cast<std::uint8_t>(u >> (8 * i)));
    }

    void tagged(std::uint8_t tag, std::unsigned_integral auto u) {
        byte(tag);
        big_endian(u);
    }

    void write_unsigned(std::uint64_t u) {
        if (u <= 0x7F) byte(static_cast<std::uint8_t>(u));
        else if (u <= 0xFF) tagged(0xCC, static_cast<std::uint8_t>(u));
        else if (u <= 0xFFFF) tagged(0xCD, static_cast<std::uint16_t>(u));
        else if (u <= 0xFFFF'FFFF) tagged(0xCE, static_cast<std::uint32_t>(u));
        else tagged(0xCF, u);
    }

    void write_signed(std::int64_t i) {
        if (i >= 0) return write_unsigned(static_cast<std::uint64_t>(i));
        if (i >= -32) byte(static_cast<std::uint8_t>(i));
        else if (i >= std::numeric_limits<std::int8_t>::min()) tagged(0xD0, static_cast<std::uint8_t>(i));
        else if (i >= std::numeric_limits<std::int16_t>::min()) tagged(0xD1, static_cast<std::uint16_t>(i));
        else if (i >= std::numeric_limits<std::int32_t>::min()) tagged(0xD2, static_cast<std::uint32_t>(i));
        else tagged(0xD3, static_cast<std::uint64_t>(i));
    }

    /// Writes a length header; `fix` is the single-byte form or 0 when the type has none.
    status header(std::size_t n, std::uint8_t fix, std::size_t fix_max, std::uint8_t tag8, std::uint8_t tag16,
                  std::uint8_t tag32) {
        if (fix != 0 && n <= fix_max) byte(static_cast<std::uint8_t>(fix | n));
        else if (tag8 != 0 && n <= 0xFF) tagged(tag8, static_cast<std::uint8_t>(n));
        else if (n <= 0xFFFF) tagged(tag16, static_cast<std::uint16_t>(n));
        else if (n <= 0xFFFF'FFFF) tagged(tag32, static_cast<std::uint32_t>(n));
        else return detail::fail(errc::limit_exceeded, "MessagePack lengths are limited to 32 bits");
        return {};
    }

    status write_string(std::string_view s) {
        if (auto st = header(s.size(), 0xA0, 31, 0xD9, 0xDA, 0xDB); !st) return st;
        const auto* data = reinterpret_cast<const std::byte*>(s.data());
        out_.insert(out_.end(), data, data + s.size());
        return {};
    }

    status write(const value& v) {
        switch (v.kind()) {
            case kind::null: byte(0xC0); return {};
            case kind::boolean: byte(*v.get_if<bool>() ? 0xC3 : 0xC2); return {};
            case kind::integer: write_signed(*v.get_if<std::int64_t>()); return {};
            case kind::unsigned_integer: write_unsigned(*v.get_if<std::uint64_t>()); return {};
            case kind::floating: {
                const double d = *v.get_if<double>();
                const auto narrow = static_cast<float>(d);
                if (options_.compact_floats && static_cast<double>(narrow) == d)
                    tagged(0xCA, std::bit_cast<std::uint32_t>(narrow));
                else
                    tagged(0xCB, std::bit_cast<std::uint64_t>(d));
                return {};
            }
            case kind::string: return write_string(*v.get_if<std::string>());
            case kind::binary: {
                const binary& b = *v.get_if<binary>();
                if (auto st = header(b.size(), 0, 0, 0xC4, 0xC5, 0xC6); !st) return st;
                out_.insert(out_.end(), b.begin(), b.end());
                return {};
            }
            case kind::array: {
                const array& a = *v.get_if<array>();
                if (auto st = header(a.size(), 0x90, 15, 0, 0xDC, 0xDD); !st) return st;
                for (std::size_t i = 0; i < a.size(); ++i)
                    if (auto st = write(a[i]); !st) return std::unexpected(detail::with_index(std::move(st).error(), i));
                return {};
            }
            case kind::object: {
                const object& o = *v.get_if<object>();
                if (auto st = header(o.size(), 0x80, 15, 0, 0xDE, 0xDF); !st) return st;
                for (const member& m : o) {
                    if (auto st = write_string(m.key); !st) return st;
                    if (auto st = write(m.val); !st) return std::unexpected(detail::with_key(std::move(st).error(), m.key));
                }
                return {};
            }
        }
        return {};
    }
};

}  // namespace

result<value> parse(std::span<const std::byte> bytes, const read_options& options) {
    return reader{bytes, options}.document();
}

result<binary> emit(const value& v, const write_options& options) {
    return writer{options}.run(v);
}

}  // namespace metashift::msgpack
