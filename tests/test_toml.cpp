#include <cmath>
#include <map>

#include "check.hpp"

using namespace metashift;

namespace {

/// Parses TOML and compares against the equivalent JSON document.
void same(std::string_view toml_text, std::string_view json_text,
          std::source_location at = std::source_location::current()) {
    const auto actual = toml::parse(toml_text);
    if (!check::ok(actual, at)) return;
    const auto expected = json::parse(json_text);
    check::that(expected.has_value(), "test bug: expected JSON does not parse", at);
    if (expected && *actual != *expected)
        check::that(false, std::format("got {}", json::emit(*actual).value_or("<unprintable>")), at);
}

void rejects(std::string_view toml_text, std::source_location at = std::source_location::current()) {
    const auto r = toml::parse(toml_text);
    check::that(!r.has_value(), std::format("should reject:\n{}", toml_text), at);
}

struct Owner {
    std::string name;
    std::string dob;
};

struct Database {
    bool enabled = false;
    std::vector<std::uint16_t> ports;
    std::vector<std::variant<std::vector<std::string>, std::vector<double>>> data;
    std::map<std::string, double> temp_targets;
};

struct ServerEntry {
    std::string ip;
    std::string role;
};

struct Document {
    std::string title;
    Owner owner;
    Database database;
    std::map<std::string, ServerEntry> servers;
};

struct Product {
    std::string name;
    std::optional<std::int64_t> sku;
    std::optional<std::string> color;
};

struct Catalog {
    std::vector<Product> products;
};

}  // namespace

int main() {
    // ---- keys ----
    same("a = 1\n", R"({"a":1})");
    same("bare_key-1 = 1\n1234 = 2\n\"quoted key\" = 3\n'literal' = 4\n\"\" = 5",
         R"({"bare_key-1":1,"1234":2,"quoted key":3,"literal":4,"":5})");
    same("a.b.c = 1\na.b.d = 2\na . e = 3\n\"x.y\".z = 4", R"({"a":{"b":{"c":1,"d":2},"e":3},"x.y":{"z":4}})");
    same("3.14159 = \"pi\"", R"({"3":{"14159":"pi"}})");
    same("# only a comment", "{}");
    same("", "{}");
    same("a = 1 # trailing\r\nb = 2\r\n", R"({"a":1,"b":2})");

    // ---- strings ----
    same(R"(s = "a\tb\n\"q\" \\ \u00E9 \U0001F600")", "{\"s\":\"a\\tb\\n\\\"q\\\" \\\\ \xC3\xA9 \xF0\x9F\x98\x80\"}");
    same(R"(s = 'C:\Users\x "raw"')", R"({"s":"C:\\Users\\x \"raw\""})");
    same("s = \"\"\"\nRoses are red\nViolets are blue\"\"\"", R"({"s":"Roses are red\nViolets are blue"})");
    same("s = \"\"\"\\\n   The quick \\\n\n   brown fox.\\\n   \"\"\"", R"({"s":"The quick brown fox."})");
    same("s = \"\"\"Here are two quotes: \"\". Three: \"\"\\\".\"\"\"", R"({"s":"Here are two quotes: \"\". Three: \"\"\"."})");
    same("s = \"\"\"\"quoted\"\"\"\"", R"({"s":"\"quoted\""})");
    same("s = '''\nfirst newline is trimmed\n  and ''two'' quotes'''", R"({"s":"first newline is trimmed\n  and ''two'' quotes"})");
    same("s = '''a'''''", R"({"s":"a''"})");
    same("s = \"\"\"line\r\nnext\"\"\"", R"({"s":"line\nnext"})");
    same("empty1 = \"\"\nempty2 = ''\nempty3 = \"\"\"\"\"\"\nempty4 = ''''''", R"({"empty1":"","empty2":"","empty3":"","empty4":""})");

    // ---- numbers ----
    same("a = +99\nb = 42\nc = 0\nd = -17\ne = 1_000\nf = 5_349_221", R"({"a":99,"b":42,"c":0,"d":-17,"e":1000,"f":5349221})");
    same("a = 0xDEADBEEF\nb = 0xdead_beef\nc = 0o755\nd = 0b11010110", R"({"a":3735928559,"b":3735928559,"c":493,"d":214})");
    same("a = 9223372036854775807\nb = -9223372036854775808", R"({"a":9223372036854775807,"b":-9223372036854775808})");
    same("a = +1.0\nb = 3.1415\nc = -0.01\nd = 5e+22\ne = 1e06\nf = -2E-2\ng = 6.626e-34\nh = 224_617.445_991_228",
         R"({"a":1.0,"b":3.1415,"c":-0.01,"d":5e22,"e":1e6,"f":-0.02,"g":6.626e-34,"h":224617.445991228})");
    {
        const auto r = toml::parse("a = inf\nb = +inf\nc = -inf\nd = nan\ne = -nan\nz = 0.0\nnz = -0.0").value();
        const object& o = *r.get_if<object>();
        check::that(*o.find("a") == value{HUGE_VAL} && *o.find("b") == value{HUGE_VAL} && *o.find("c") == value{-HUGE_VAL});
        check::that(std::isnan(*o.find("d")->get_if<double>()) && std::isnan(*o.find("e")->get_if<double>()));
        check::that(std::signbit(*o.find("nz")->get_if<double>()) && !std::signbit(*o.find("z")->get_if<double>()));
    }
    same("a = true\nb = false", R"({"a":true,"b":false})");

    // ---- dates and times are validated and kept as text ----
    same("a = 1979-05-27T07:32:00Z\nb = 1979-05-27T00:32:00-07:00\nc = 1979-05-27T00:32:00.999999-07:00\n"
         "d = 1979-05-27 07:32:00Z\ne = 1979-05-27T07:32:00\nf = 1979-05-27\ng = 07:32:00\nh = 00:32:00.999999\ni = 2000-02-29",
         R"({"a":"1979-05-27T07:32:00Z","b":"1979-05-27T00:32:00-07:00","c":"1979-05-27T00:32:00.999999-07:00",
             "d":"1979-05-27 07:32:00Z","e":"1979-05-27T07:32:00","f":"1979-05-27","g":"07:32:00","h":"00:32:00.999999","i":"2000-02-29"})");

    // ---- arrays ----
    same("a = [ 1, 2, 3 ]\nb = [ \"red\", 'yellow' ]\nc = [ [ 1, 2 ], ['a', \"b\"] ]\nd = [ 0.1, 1, \"mixed\", {x = 1} ]\ne = []",
         R"({"a":[1,2,3],"b":["red","yellow"],"c":[[1,2],["a","b"]],"d":[0.1,1,"mixed",{"x":1}],"e":[]})");
    same("a = [\n  1, # one\n  2,\n\n  3, # trailing comma is fine\n]\n", R"({"a":[1,2,3]})");

    // ---- tables ----
    same("[table]\nkey = 1\n\n[ table . sub ]\nk = 2\n[\"quoted.name\"]\nk = 3\n[empty]",
         R"({"table":{"key":1,"sub":{"k":2}},"quoted.name":{"k":3},"empty":{}})");
    same("[x.y.z.w]\na = 1\n[x]\nb = 2", R"({"x":{"y":{"z":{"w":{"a":1}}},"b":2}})");
    same("[fruit]\napple.color = \"red\"\napple.taste.sweet = true\n[fruit.apple.texture]\nsmooth = true",
         R"({"fruit":{"apple":{"color":"red","taste":{"sweet":true},"texture":{"smooth":true}}}})");
    same("name = { first = \"Tom\", last = \"Preston-Werner\" }\npoint = { x = 1, y = 2 }\nanimal = { type.name = \"pug\" }\nempty = {}",
         R"({"name":{"first":"Tom","last":"Preston-Werner"},"point":{"x":1,"y":2},"animal":{"type":{"name":"pug"}},"empty":{}})");
    same("a = { b = [ {c = 1}, {c = 2} ] }", R"({"a":{"b":[{"c":1},{"c":2}]}})");

    // ---- arrays of tables ----
    same("[[products]]\nname = \"Hammer\"\nsku = 738594937\n\n[[products]]\n\n[[products]]\nname = \"Nail\"\nsku = 284758393\ncolor = \"gray\"",
         R"({"products":[{"name":"Hammer","sku":738594937},{},{"name":"Nail","sku":284758393,"color":"gray"}]})");
    same("[[fruits]]\nname = \"apple\"\n[fruits.physical]\ncolor = \"red\"\n[[fruits.varieties]]\nname = \"red delicious\"\n"
         "[[fruits.varieties]]\nname = \"granny smith\"\n[[fruits]]\nname = \"banana\"\n[[fruits.varieties]]\nname = \"plantain\"",
         R"({"fruits":[{"name":"apple","physical":{"color":"red"},"varieties":[{"name":"red delicious"},{"name":"granny smith"}]},
                       {"name":"banana","varieties":[{"name":"plantain"}]}]})");

    // ---- invalid documents (cases follow the toml-test suite) ----
    rejects("a");
    rejects("a =");
    rejects("= 1");
    rejects("a = 1 b = 2");
    rejects("a = 1\na = 2");
    rejects("a.b = 1\na.b = 2");
    rejects("a = 1\na.b = 2");
    rejects("a.b = 1\na = 2");
    rejects("[a]\n[a]");
    rejects("[a]\nb = 1\n[a.b]");
    rejects("[a.b]\nc = 1\n[a]\nb.d = 2");
    rejects("[fruit]\napple.color = \"red\"\n[fruit.apple]");
    rejects("[[a]]\n[a]");
    rejects("[a]\n[[a]]");
    rejects("a = []\n[[a]]");
    rejects("a = {x = 1}\n[a.b]");
    rejects("a = {x = 1}\na.y = 2");
    rejects("[a");
    rejects("[a]]");
    rejects("[[a]");
    rejects("[]");
    rejects("[a.]");
    rejects("[a]b = 1");
    rejects("a = [1, 2");
    rejects("a = [1 2]");
    rejects("a = [,]");
    rejects("a = {x = 1,}");
    rejects("a = {x = 1\n}");
    rejects("a = {x = 1, x = 2}");
    rejects("a = 01");
    rejects("a = -01");
    rejects("a = 1__0");
    rejects("a = _1");
    rejects("a = 1_");
    rejects("a = 1.");
    rejects("a = .5");
    rejects("a = 1.e5");
    rejects("a = 1e");
    rejects("a = +0x1");
    rejects("a = 0x");
    rejects("a = 0xG");
    rejects("a = 0b2");
    rejects("a = 0o8");
    rejects("a = Inf");
    rejects("a = NaN");
    rejects("a = True");
    rejects("a = 9223372036854775808");
    rejects("a = 1e999");
    rejects("a = 1979-13-01");
    rejects("a = 1979-02-30");
    rejects("a = 2001-02-29");
    rejects("a = 1979-05-27T24:00:00Z");
    rejects("a = 1979-05-27T07:32Z");
    rejects("a = 07:32");
    rejects("a = \"unterminated");
    rejects("a = \"line\nbreak\"");
    rejects("a = 'line\nbreak'");
    rejects("a = \"bad \\q escape\"");
    rejects("a = \"\\uD800\"");
    rejects("a = \"\\U00110000\"");
    rejects("a = \"\"\"never closed");
    rejects("a = \"\"\"too many\"\"\"\"\"\"");
    rejects("a = \"tab\x01\"");
    rejects("a = 1 # comment with \x01 control");
    rejects("a = 1\rb = 2");
    rejects("\"\"\"multi\"\"\" = 1");
    rejects("a = \"\xFF\"");
    rejects("a b = 1");
    rejects("a = 1 2");
    check::fails(toml::parse("a = 1\na = 2"), errc::duplicate_key);
    check::fails(toml::parse("a = \"\xFF\""), errc::invalid_utf8);
    check::fails(toml::parse("a = " + std::string(200, '[')), errc::depth_exceeded);
    {
        const auto r = toml::parse("a = 1\nb = [1, 2\nc = 3");
        check::equal(r.error().where->line, 3u);
        const auto d = toml::parse("[t]\nx = 1\n[t]\n");
        check::equal(to_string(d.error()), "line 3, column 1: table 't' is already defined");
    }

    // ---- emit ----
    {
        const value doc{object{
            {"title", "T\"\n"},
            {"owner", object{{"name", "Tom"}, {"tags", array{"a", "b"}}}},
            {"n", 1},
            {"f", 1.0},
            {"nothing", null},
            {"deep", object{{"er", object{{"k", true}}}}},
            {"points", array{object{{"x", 1}}, object{{"x", 2}, {"sub", object{{"y", 3}}}}}},
            {"mixed", array{1, object{{"k", "v"}}, array{}}},
            {"odd key", object{}},
        }};
        const auto text = toml::emit(doc);
        check::equal(text.value(),
                     "title = \"T\\\"\\n\"\nn = 1\nf = 1.0\nmixed = [1, { k = \"v\" }, []]\n"
                     "\n[owner]\nname = \"Tom\"\ntags = [\"a\", \"b\"]\n"
                     "\n[deep.er]\nk = true\n"
                     "\n[[points]]\nx = 1\n"
                     "\n[[points]]\nx = 2\n"
                     "\n[points.sub]\ny = 3\n"
                     "\n[\"odd key\"]\n");
        // Reading it back gives the same document minus the null member.
        const auto back = toml::parse(*text);
        if (check::ok(back)) check::that(!back->get_if<object>()->contains("nothing") && back->get_if<object>()->size() == 8);

        check::fails(toml::emit(value{array{1}}), errc::not_representable);
        check::fails(toml::emit(value{object{{"a", array{1, null}}}}), errc::not_representable);
        check::equal(toml::emit(value{object{{"a", array{1, null}}}}).error().path, ".a[1]");
        check::fails(toml::emit(value{object{{"a", std::uint64_t{1} << 63}}}), errc::not_representable);
        check::equal(toml::emit(value{object{{"a", array{HUGE_VAL, -HUGE_VAL, std::nan("")}}}}).value(), "a = [inf, -inf, nan]\n");
        check::equal(toml::emit(value{object{{"a", object{{"b", 1}}}}}, {.blank_line_between_tables = false}).value(), "[a]\nb = 1\n");
    }

    // ---- typed: the example document from the TOML README ----
    {
        constexpr std::string_view text = R"(
# This is a TOML document

title = "TOML Example"

[owner]
name = "Tom Preston-Werner"
dob = 1979-05-27T07:32:00-08:00

[database]
enabled = true
ports = [ 8000, 8001, 8002 ]
data = [ ["delta", "phi"], [3.14] ]
temp_targets = { cpu = 79.5, case = 72.0 }

[servers]

[servers.alpha]
ip = "10.0.0.1"
role = "frontend"

[servers.beta]
ip = "10.0.0.2"
role = "backend"
)";
        const auto doc = toml::decode<Document>(text);
        if (check::ok(doc)) {
            check::equal(doc->title, "TOML Example");
            check::equal(doc->owner.dob, "1979-05-27T07:32:00-08:00");
            check::equal(doc->database.ports[2], 8002);
            check::equal(std::get<std::vector<double>>(doc->database.data[1])[0], 3.14);
            check::equal(doc->database.temp_targets.at("cpu"), 79.5);
            check::equal(doc->servers.at("beta").role, "backend");

            const auto again = toml::encode(*doc).and_then([](const std::string& s) { return toml::decode<Document>(s); });
            if (check::ok(again)) check::that(to_value(*again) == to_value(*doc), "typed round trip");
        }

        const Catalog catalog{{{"Hammer", 738594937, {}}, {"Nail", {}, "gray"}}};
        check::equal(toml::encode(catalog).value(),
                     "[[products]]\nname = \"Hammer\"\nsku = 738594937\n\n[[products]]\nname = \"Nail\"\ncolor = \"gray\"\n");
        const auto wrong = toml::decode<Catalog>("[[products]]\nname = 5");
        check::equal(to_string(wrong.error()), "$.products[0].name: expected string, got integer");
    }

    return check::summary("toml");
}
