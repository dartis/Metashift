#include <cmath>
#include <limits>
#include <map>

#include "check.hpp"

using namespace metashift;

namespace {

struct Item {
    std::string name;
    std::vector<int> sizes;
    std::optional<double> price;
};

}  // namespace

int main() {
    // ---- values ----
    check::that(json::parse("null").value().is_null());
    check::that(json::parse(" true ").value() == value{true});
    check::that(json::parse("false").value() == value{false});
    check::that(json::parse("0").value() == value{0});
    check::that(json::parse("-0").value() == value{0});
    check::that(json::parse("-12").value() == value{-12});
    check::that(json::parse("9223372036854775807").value() == value{std::numeric_limits<std::int64_t>::max()});
    check::that(json::parse("-9223372036854775808").value() == value{std::numeric_limits<std::int64_t>::min()});
    check::equal(json::parse("9223372036854775808").value().kind(), kind::unsigned_integer);
    check::that(json::parse("18446744073709551615").value() == value{std::numeric_limits<std::uint64_t>::max()});
    check::that(json::parse("18446744073709551616").value() == value{18446744073709551616.0});
    check::that(json::parse("-9223372036854775809").value() == value{-9223372036854775809.0});
    check::that(json::parse("1.5").value() == value{1.5});
    check::that(json::parse("1e3").value() == value{1000.0});
    check::that(json::parse("-2.5E-3").value() == value{-0.0025});
    check::that(json::parse("1e-999").value() == value{0.0});
    check::that(std::signbit(*json::parse("-1e-999").value().get_if<double>()));
    check::that(json::parse("0.000000000000000000000000000000000000000000001e45").value() == value{1.0});
    check::that(json::parse(R"("")").value() == value{""});
    check::that(json::parse(R"("a\"b\\c\/d\b\f\n\r\t")").value() == value{"a\"b\\c/d\b\f\n\r\t"});
    check::that(json::parse(R"("é€")").value() == value{"\xC3\xA9\xE2\x82\xAC"});
    check::that(json::parse(R"("😀")").value() == value{"\xF0\x9F\x98\x80"});
    check::that(json::parse("\"\xF0\x9F\x98\x80\"").value() == value{"\xF0\x9F\x98\x80"});
    check::that(json::parse(R"("\u0000")").value() == value{std::string(1, '\0')});
    check::that(json::parse("[]").value() == value{array{}});
    check::that(json::parse("{}").value() == value{object{}});
    check::that(json::parse("\xEF\xBB\xBF[1]").value() == value{array{1}});
    check::that(json::parse(" [1 , \"two\",[3.0, null], {\"k\" :false}]\n").value() ==
                value{array{1, "two", array{3.0, null}, object{{"k", false}}}});

    // ---- rejected input (cases follow JSONTestSuite) ----
    for (std::string_view bad : {"", " ", "[", "]", "{", "}", "[1,]", "[,1]", "[1 2]", "{\"a\"}", "{\"a\":}", "{\"a\":1,}",
                                 "{a:1}", "{'a':1}", "{\"a\" 1}", "nul", "True", "tru", "+1", "01", "-01", "1.", ".5",
                                 "1.e3", "1e", "1e+", "-", "0x10", "1_000", "NaN", "Infinity", "-Infinity", "\"abc",
                                 "\"a\nb\"", "\"\t\"", R"("\x41")", R"("\u12")", R"("\u12G4")", R"("\ud800")",
                                 R"("\ud800A")", R"("\udc00")", "\"\xFF\"", "\"\xC0\x80\"", "\"\xED\xA0\x80\"",
                                 "[1] 2", "[1]]", "{\"a\":1}}", "1 2", "//c\n1", "[1,/**/2]", "\"\\", "[\"a\",\n", "\x00"}) {
        check::that(!json::parse(bad).has_value(), std::format("should reject: {}", bad));
    }
    check::fails(json::parse("1e999"), errc::number_out_of_range);
    check::fails(json::parse("[1, 2"), errc::unexpected_end);
    check::fails(json::parse(R"({"a":1,"a":2})"), errc::duplicate_key);
    check::fails(json::parse("[1] x"), errc::trailing_data);
    check::fails(json::parse("\"\xFF\""), errc::invalid_utf8);
    check::fails(json::parse(R"("\q")"), errc::invalid_escape);

    check::that(json::parse(R"({"a":1,"b":2,"a":3})", {.allow_duplicate_keys = true}).value() == value{object{{"a", 3}, {"b", 2}}});

    // Duplicate detection also works past the small-object fast path.
    {
        std::string big = "{";
        for (int i = 0; i < 40; ++i) big += std::format("\"k{}\":{},", i, i);
        check::that(json::parse(big + "\"last\":0}").has_value());
        check::fails(json::parse(big + "\"k7\":0}"), errc::duplicate_key);
    }

    // ---- error positions ----
    {
        const auto r = json::parse("{\n  \"a\": [1, 2,\n  }\n}");
        check::fails(r, errc::syntax);
        check::equal(r.error().where->line, 3u);
        check::equal(r.error().where->column, 3u);
        check::equal(to_string(r.error()), "line 3, column 3: unexpected '}', expected a value");
        const auto u = json::parse("[\"\xC3\xA9\xC3\xA9\", x]");
        check::equal(u.error().where->column, 8u);  // columns count code points
    }

    // ---- depth limit ----
    {
        const std::string deep = std::string(300, '[') + std::string(300, ']');
        check::fails(json::parse(deep), errc::depth_exceeded);
        check::that(json::parse(deep, {.max_depth = 400}).has_value());
        check::fails(json::parse(std::string(100'000, '[')), errc::depth_exceeded);
        check::fails(json::parse("[[1]]", {.max_depth = 1}), errc::depth_exceeded);
        check::that(json::parse("[1]", {.max_depth = 1}).has_value());
    }

    // ---- relaxed options ----
    {
        const json::read_options relaxed{.allow_comments = true, .allow_trailing_commas = true};
        const auto r = json::parse("// header\n{ \"a\": [1, 2,], /* inline */ \"b\": 3, }", relaxed);
        if (check::ok(r)) check::that(*r == value{object{{"a", array{1, 2}}, {"b", 3}}});
        check::that(!json::parse("[,]", relaxed).has_value());
        check::fails(json::parse("[1 /* open", relaxed), errc::unexpected_end);
    }

    // ---- emit ----
    check::equal(json::emit(value{}).value(), "null");
    check::equal(json::emit(value{array{1, -2, 2.5, 1.0, 1e21, 1e-7, true, null, "s"}}).value(),
                 "[1,-2,2.5,1.0,1e+21,1e-07,true,null,\"s\"]");
    check::equal(json::emit(value{std::numeric_limits<std::uint64_t>::max()}).value(), "18446744073709551615");
    check::equal(json::emit(value{"a\"b\\c\n\t\x01\xC3\xA9"}).value(), "\"a\\\"b\\\\c\\n\\t\\u0001\xC3\xA9\"");
    check::equal(json::emit(value{object{{"k", array{}}, {"o", object{}}}}).value(), R"({"k":[],"o":{}})");
    check::equal(json::emit(value{binary{std::byte{1}, std::byte{2}, std::byte{3}}}).value(), "\"AQID\"");
    check::equal(json::emit(value{object{{"a", array{1, object{{"b", null}}}}, {"c", "d"}}}, {.indent = 2}).value(),
                 "{\n  \"a\": [\n    1,\n    {\n      \"b\": null\n    }\n  ],\n  \"c\": \"d\"\n}");
    {
        const auto nan = json::emit(value{object{{"xs", array{1.0, std::nan("")}}}});
        check::fails(nan, errc::not_representable);
        check::equal(nan.error().path, ".xs[1]");
        check::equal(json::emit(value{array{HUGE_VAL}}, {.non_finite_as_null = true}).value(), "[null]");
        check::fails(json::emit(value{"\xFF"}), errc::invalid_utf8);
    }

    // Floats survive a text round trip exactly.
    for (double d : {0.1, 1.0 / 3.0, 5e-324, 1.7976931348623157e308, 123456789.123456789, -2.2250738585072014e-308}) {
        const auto text = json::emit(value{d}).value();
        check::that(json::parse(text).value() == value{d}, text);
    }

    // ---- typed ----
    {
        const Item item{"widget", {1, 2, 3}, 9.5};
        const auto text = json::encode(item);
        check::equal(text.value(), R"({"name":"widget","sizes":[1,2,3],"price":9.5})");
        const auto back = json::decode<Item>(*text);
        if (check::ok(back)) {
            check::equal(back->name, "widget");
            check::equal(back->sizes.size(), 3u);
            check::equal(back->price.value(), 9.5);
        }
        const auto wrong = json::decode<std::vector<Item>>(R"([{"name":"a","sizes":[]},{"name":"b","sizes":[1,"x"]}])");
        check::fails(wrong, errc::type_mismatch);
        check::equal(to_string(wrong.error()), "$[1].sizes[1]: expected integer, got string");
        check::fails(json::decode<Item>("{"), errc::unexpected_end);
        check::equal(json::decode<std::map<std::string, double>>(R"({"pi":3.14,"n":2})").value().at("n"), 2.0);
    }

    return check::summary("json");
}
