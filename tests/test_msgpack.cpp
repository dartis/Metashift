#include <cmath>
#include <initializer_list>
#include <limits>

#include "check.hpp"

using namespace metashift;

namespace {

binary bytes(std::initializer_list<unsigned> list) {
    binary out;
    for (unsigned b : list) out.push_back(static_cast<std::byte>(b));
    return out;
}

binary concat(binary a, const binary& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// Encodes to exactly these bytes and decodes back to the same value.
void exact(const value& v, const binary& expected, std::source_location at = std::source_location::current()) {
    const auto packed = msgpack::emit(v);
    check::that(packed.has_value() && *packed == expected, "unexpected encoding", at);
    const auto back = msgpack::parse(expected);
    check::that(back.has_value() && *back == v, "decoding does not give the value back", at);
}

struct Sample {
    std::string name;
    std::vector<std::uint16_t> ports;
    std::optional<double> ratio;
    std::vector<std::byte> blob;
};

}  // namespace

int main() {
    // ---- encodings from the MessagePack specification ----
    exact(value{}, bytes({0xC0}));
    exact(value{false}, bytes({0xC2}));
    exact(value{true}, bytes({0xC3}));
    exact(value{0}, bytes({0x00}));
    exact(value{127}, bytes({0x7F}));
    exact(value{128}, bytes({0xCC, 0x80}));
    exact(value{255}, bytes({0xCC, 0xFF}));
    exact(value{256}, bytes({0xCD, 0x01, 0x00}));
    exact(value{65535}, bytes({0xCD, 0xFF, 0xFF}));
    exact(value{65536}, bytes({0xCE, 0x00, 0x01, 0x00, 0x00}));
    exact(value{4294967296}, bytes({0xCF, 0, 0, 0, 1, 0, 0, 0, 0}));
    exact(value{std::numeric_limits<std::uint64_t>::max()}, bytes({0xCF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}));
    exact(value{-1}, bytes({0xFF}));
    exact(value{-32}, bytes({0xE0}));
    exact(value{-33}, bytes({0xD0, 0xDF}));
    exact(value{-128}, bytes({0xD0, 0x80}));
    exact(value{-129}, bytes({0xD1, 0xFF, 0x7F}));
    exact(value{-32768}, bytes({0xD1, 0x80, 0x00}));
    exact(value{-32769}, bytes({0xD2, 0xFF, 0xFF, 0x7F, 0xFF}));
    exact(value{std::numeric_limits<std::int64_t>::min()}, bytes({0xD3, 0x80, 0, 0, 0, 0, 0, 0, 0}));
    exact(value{1.5}, bytes({0xCB, 0x3F, 0xF8, 0, 0, 0, 0, 0, 0}));
    exact(value{""}, bytes({0xA0}));
    exact(value{"abc"}, bytes({0xA3, 'a', 'b', 'c'}));
    exact(value{std::string(32, 'x')}, concat(bytes({0xD9, 32}), binary(32, std::byte{'x'})));
    exact(value{std::string(300, 'x')}, concat(bytes({0xDA, 0x01, 0x2C}), binary(300, std::byte{'x'})));
    exact(value{std::string(70000, 'x')}, concat(bytes({0xDB, 0x00, 0x01, 0x11, 0x70}), binary(70000, std::byte{'x'})));
    exact(value{binary{}}, bytes({0xC4, 0x00}));
    exact(value{bytes({1, 2})}, bytes({0xC4, 0x02, 0x01, 0x02}));
    exact(value{binary(256, std::byte{7})}, concat(bytes({0xC5, 0x01, 0x00}), binary(256, std::byte{7})));
    exact(value{array{}}, bytes({0x90}));
    exact(value{array{1, 2, 3}}, bytes({0x93, 1, 2, 3}));
    exact(value{array(16, value{})}, concat(bytes({0xDC, 0x00, 0x10}), binary(16, std::byte{0xC0})));
    exact(value{object{}}, bytes({0x80}));
    exact(value{object{{"a", 1}, {"b", array{true}}}}, bytes({0x82, 0xA1, 'a', 0x01, 0xA1, 'b', 0x91, 0xC3}));

    // The canonical example from msgpack.org: {"compact": true, "schema": 0}
    exact(value{object{{"compact", true}, {"schema", 0}}},
          bytes({0x82, 0xA7, 'c', 'o', 'm', 'p', 'a', 'c', 't', 0xC3, 0xA6, 's', 'c', 'h', 'e', 'm', 'a', 0x00}));

    // ---- decode-only forms ----
    check::that(msgpack::parse(bytes({0xCA, 0x3F, 0xC0, 0x00, 0x00})).value() == value{1.5});
    check::that(msgpack::parse(bytes({0xD0, 0x05})).value() == value{5});          // non-minimal int8
    check::that(msgpack::parse(bytes({0xD3, 0, 0, 0, 0, 0, 0, 0, 5})).value() == value{5});
    check::that(msgpack::parse(bytes({0xCC, 0x05})).value() == value{5});
    check::that(msgpack::parse(bytes({0xDE, 0x00, 0x01, 0xA1, 'k', 0xC0})).value() == value{object{{"k", null}}});
    check::that(msgpack::parse(bytes({0xDD, 0, 0, 0, 1, 0x01})).value() == value{array{1}});
    check::that(msgpack::parse(bytes({0x81, 0xD9, 0x01, 'k', 0x01})).value() == value{object{{"k", 1}}});
    check::equal(msgpack::emit(value{1.5}, {.compact_floats = true}).value().size(), 5u);
    check::equal(msgpack::emit(value{0.1}, {.compact_floats = true}).value().size(), 9u);
    check::that(std::isnan(*msgpack::parse(msgpack::emit(value{std::nan("")}).value()).value().get_if<double>()));

    // ---- malformed input ----
    check::fails(msgpack::parse(binary{}), errc::unexpected_end);
    check::fails(msgpack::parse(bytes({0xC1})), errc::syntax);
    check::fails(msgpack::parse(bytes({0xCD, 0x01})), errc::unexpected_end);
    check::fails(msgpack::parse(bytes({0xA3, 'a', 'b'})), errc::unexpected_end);
    check::fails(msgpack::parse(bytes({0x93, 1, 2})), errc::unexpected_end);
    check::fails(msgpack::parse(bytes({0x01, 0x02})), errc::trailing_data);
    check::fails(msgpack::parse(bytes({0xD4, 0x01, 0x00})), errc::unsupported);     // fixext 1
    check::fails(msgpack::parse(bytes({0xC7, 0x00, 0x01})), errc::unsupported);     // ext 8
    check::fails(msgpack::parse(bytes({0x81, 0x01, 0x02})), errc::unsupported);     // integer map key
    check::fails(msgpack::parse(bytes({0x82, 0xA1, 'a', 1, 0xA1, 'a', 2})), errc::duplicate_key);
    check::fails(msgpack::parse(bytes({0xA1, 0xFF})), errc::invalid_utf8);
    check::that(msgpack::parse(bytes({0xA1, 0xFF}), {.validate_utf8 = false}).has_value());
    // A huge declared length must fail fast instead of allocating.
    check::fails(msgpack::parse(bytes({0xDD, 0xFF, 0xFF, 0xFF, 0xFF})), errc::unexpected_end);
    check::fails(msgpack::parse(bytes({0xDF, 0xFF, 0xFF, 0xFF, 0xFF})), errc::unexpected_end);
    check::fails(msgpack::parse(bytes({0xDB, 0xFF, 0xFF, 0xFF, 0xFF})), errc::unexpected_end);
    check::fails(msgpack::parse(bytes({0xC6, 0xFF, 0xFF, 0xFF, 0xFF})), errc::unexpected_end);
    check::fails(msgpack::parse(binary(1000, std::byte{0x91})), errc::depth_exceeded);
    {
        const auto r = msgpack::parse(bytes({0x92, 0x01, 0xC1}));
        check::equal(r.error().where->offset, 2u);
        check::equal(to_string(r.error()), "byte 2: 0xC1 is not a valid MessagePack type byte");
    }

    // ---- typed ----
    {
        const Sample sample{"s", {80, 443}, 0.25, {std::byte{9}, std::byte{8}}};
        const auto packed = msgpack::encode(sample);
        const auto back = msgpack::decode<Sample>(packed.value());
        if (check::ok(back)) {
            check::equal(back->name, "s");
            check::equal(back->ports.back(), 443);
            check::equal(back->ratio.value(), 0.25);
            check::that(back->blob == sample.blob);
        }
        check::fails(msgpack::decode<Sample>(bytes({0x90})), errc::type_mismatch);
    }

    return check::summary("msgpack");
}
