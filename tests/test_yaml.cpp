#include <cmath>
#include <map>

#include "check.hpp"

using namespace metashift;

namespace {

/// Parses YAML and compares against the equivalent JSON document.
void same(std::string_view yaml_text, std::string_view json_text,
          std::source_location at = std::source_location::current()) {
    const auto actual = yaml::parse(yaml_text);
    if (!check::ok(actual, at)) return;
    const auto expected = json::parse(json_text);
    check::that(expected.has_value(), "test bug: expected JSON does not parse", at);
    if (expected && *actual != *expected)
        check::that(false, std::format("got {}", json::emit(*actual).value_or("<unprintable>")), at);
}

void rejects(std::string_view yaml_text, errc code, std::source_location at = std::source_location::current()) {
    check::fails(yaml::parse(yaml_text), code, at);
}

enum class Tier { free, pro };

struct Step {
    std::string name;
    std::optional<std::string> run;
    std::map<std::string, std::string> env{};  // has an initializer, so the key is optional
};

struct Job {
    std::string image;
    std::vector<Step> steps;
    Tier tier = Tier::free;
    double timeout = 1.5;
};

struct Pipeline {
    int version = 1;
    std::map<std::string, Job> jobs;
};

}  // namespace

int main() {
    // ---- scalars and the core schema ----
    same("hello", R"("hello")");
    same("", "null");
    same("# just a comment\n", "null");
    same("---\n", "null");
    same("--- text\n...\n", R"("text")");
    same("%YAML 1.2\n---\nkey: v\n", R"({"key":"v"})");
    same("[null, Null, NULL, ~, true, True, TRUE, false, False, FALSE]", "[null,null,null,null,true,true,true,false,false,false]");
    same("[0, 12, -3, +7, 0o17, 0x1F, 012, 9223372036854775807, 18446744073709551615]",
         "[0,12,-3,7,15,31,12,9223372036854775807,18446744073709551615]");
    same("[1.5, -0.5, .5, 5., 1e3, 1.5E-2, +2.0]", "[1.5,-0.5,0.5,5.0,1000.0,0.015,2.0]");
    same("[yes, no, on, off, y, n, nULL, tRUE, 1_000, 0b11, 1e, 12:30:00, 2001-12-14, 1.2.3, -, .]",
         R"(["yes","no","on","off","y","n","nULL","tRUE","1_000","0b11","1e","12:30:00","2001-12-14","1.2.3","-","."])");
    {
        const auto r = yaml::parse("[.inf, -.INF, +.Inf, .nan, .NaN]").value();
        const array& a = *r.get_if<array>();
        check::that(a[0] == value{HUGE_VAL} && a[1] == value{-HUGE_VAL} && a[2] == value{HUGE_VAL});
        check::that(std::isnan(*a[3].get_if<double>()) && std::isnan(*a[4].get_if<double>()));
    }

    // ---- quoted scalars ----
    same(R"("a\tb\n\"q\" \\ \/ \x41 \u00e9 \U0001F600 \0end")", "\"a\\tb\\n\\\"q\\\" \\\\ / A \xC3\xA9 \xF0\x9F\x98\x80 \\u0000end\"");
    same(R"("\ud83d\ude00")", "\"\xF0\x9F\x98\x80\"");
    same(R"('it''s "raw" \n')", R"("it's \"raw\" \\n")");
    same("\"true\"", R"("true")");
    same("'123'", R"("123")");
    same("\"folded\n  line\n\n  para \\\n  joined\"", R"("folded line\npara joined")");
    same("'single\n  folded\n\n  too'", R"("single folded\ntoo")");
    same("key: \"trailing \\  \n  x\"", R"({"key":"trailing   x"})");

    // ---- block mappings ----
    same("a: 1\nb: two\nc:\nd: ~\n", R"({"a":1,"b":"two","c":null,"d":null})");
    same("a:\n  b:\n    c: deep\n  d: 2\ne: 3", R"({"a":{"b":{"c":"deep"},"d":2},"e":3})");
    same("\"quoted key\": 1\n'single': 2\nkey with spaces: 3\n1: 4\ntrue: 5\na:b: 6\n", R"({"quoted key":1,"single":2,"key with spaces":3,"1":4,"true":5,"a:b":6})");
    same("url: http://example.org:8080/a#b\ntime: 12:30\npath: C:\\dir\nnote: a # comment\nhash: a#b\n",
         R"({"url":"http://example.org:8080/a#b","time":"12:30","path":"C:\\dir","note":"a","hash":"a#b"})");
    same("a:   1   \n\n\n# comment\n\nb:    2 # c\n", R"({"a":1,"b":2})");
    same("a: 1\r\nb:\r\n  - x\r\n", R"({"a":1,"b":["x"]})");
    same("key: multi\n  line plain\n\n  scalar\nnext: 1", R"({"key":"multi line plain\nscalar","next":1})");
    same("\xEF\xBB\xBFkey: bom", R"({"key":"bom"})");

    // ---- block sequences ----
    same("- 1\n- two\n-\n- ~\n", R"([1,"two",null,null])");
    same("- - a\n  - b\n- - c\n", R"([["a","b"],["c"]])");
    same("- a: 1\n  b: 2\n- c: 3\n", R"([{"a":1,"b":2},{"c":3}])");
    same("-\n  a: 1\n-\n  - x\n", R"([{"a":1},["x"]])");
    same("key:\n- a\n- b\nother: 1\n", R"({"key":["a","b"],"other":1})");
    same("key:\n  - a\n  - b:\n      - c\n", R"({"key":["a",{"b":["c"]}]})");
    same("- key:\n  - nested\n- last\n", R"([{"key":["nested"]},"last"])");
    same("- -1\n- -x\n- - y\n", R"([-1,"-x",["y"]])");

    // ---- flow collections ----
    same("[1, [2, 3], {a: b, c: [d]}, ]", R"([1,[2,3],{"a":"b","c":["d"]}])");
    same("{a: 1, \"b\":2, c, d: , e: {}}", R"({"a":1,"b":2,"c":null,"d":null,"e":{}})");
    same("key: [a,\n  b, # comment\n  c]\nmap: {x: 1,\n  y: 2}\n", R"({"key":["a","b","c"],"map":{"x":1,"y":2}})");
    same("[a: 1, b]", R"([{"a":1},"b"])");
    same("[plain with spaces, \"q, uoted\", multi\n  line]", R"(["plain with spaces","q, uoted","multi line"])");
    same("empty: []\nalso: {}\n", R"({"empty":[],"also":{}})");
    same("{\"json\": [1, 2.5, \"s\", null, true], \"nested\": {\"k\": \"v\"}}", R"({"json":[1,2.5,"s",null,true],"nested":{"k":"v"}})");

    // ---- block scalars ----
    same("s: |\n  line one\n  line two\n\n  after blank\nnext: 1\n", R"({"s":"line one\nline two\n\nafter blank\n","next":1})");
    same("s: |-\n  no trailing newline\n", R"({"s":"no trailing newline"})");
    same("s: |+\n  keep\n\n\nnext: 1\n", R"({"s":"keep\n\n\n","next":1})");
    same("s: >\n  folded\n  text\n\n  second\n  paragraph\n", R"({"s":"folded text\nsecond paragraph\n"})");
    same("s: >-\n  a\n    indented\n  b\n", R"({"s":"a\n  indented\nb"})");
    same("s: |2\n    two extra\n  base\n", R"({"s":"  two extra\nbase\n"})");
    same("s: |\n    deeper first\n      more\n", R"({"s":"deeper first\n  more\n"})");
    same("- |\n  in a list\n- >\n  folded\n  item\n", R"(["in a list\n","folded item\n"])");
    same("s: |\nnext: 1\n", R"({"s":"","next":1})");
    same("s: |  # comment\n  text\n", R"({"s":"text\n"})");
    same("--- |\n  top\n  level\n", R"("top\nlevel\n")");
    same("s: |\n  # not a comment\n  x: y\n", R"({"s":"# not a comment\nx: y\n"})");

    // ---- anchors, aliases and merge keys ----
    same("base: &b\n  x: 1\n  y: 2\ncopy: *b\nlist: [&v 5, *v]\n", R"({"base":{"x":1,"y":2},"copy":{"x":1,"y":2},"list":[5,5]})");
    same("defaults: &d\n  adapter: pg\n  host: localhost\ndev:\n  <<: *d\n  host: devbox\n",
         R"({"defaults":{"adapter":"pg","host":"localhost"},"dev":{"host":"devbox","adapter":"pg"}})");
    same("a: &a {x: 1}\nb: &b {x: 9, y: 2}\nc:\n  <<: [*a, *b]\n  z: 3\n", R"({"a":{"x":1},"b":{"x":9,"y":2},"c":{"z":3,"x":1,"y":2}})");
    same("s: &anchor scalar\nt: *anchor\n", R"({"s":"scalar","t":"scalar"})");
    same("seq: &s\n- 1\n- 2\nagain: *s\n", R"({"seq":[1,2],"again":[1,2]})");

    // ---- tags ----
    same("[!!str 123, !!str true, !!int \"7\", !!float 2, !!bool \"true\", !!null \"\", ! 12]", R"(["123","true",7,2.0,true,null,"12"])");
    same("a: !!str\nb: !!map {x: 1}\nc: !!seq [1]\n", R"({"a":"","b":{"x":1},"c":[1]})");
    check::that(yaml::parse("!!binary AQID").value() == value{binary{std::byte{1}, std::byte{2}, std::byte{3}}});
    check::that(yaml::parse("data: !!binary |\n  AQ\n  ID\n").value() == value{object{{"data", binary{std::byte{1}, std::byte{2}, std::byte{3}}}}});

    // ---- properties and values on later lines ----
    same("---\n! a\n", R"("a")");
    same("key: !!str\n  123\n", R"({"key":"123"})");
    same("key: &a\n  !!map\n  x: 1\nother: *a\n", R"({"key":{"x":1},"other":{"x":1}})");
    same("seq:\n &anchor\n- a\n- b\nagain: *anchor\n", R"({"seq":["a","b"],"again":["a","b"]})");
    same("--- |+\n ab\n \n  \n...\n", R"("ab\n\n \n")");
    same("- [ YAML : separate ]\n- [ \"JSON like\":adjacent ]\n", R"([[{"YAML":"separate"}],[{"JSON like":"adjacent"}]])");
    same("a: 1\n...\n", R"({"a":1})");
    same("...\n", "null");
    same("plain\n\ttab-led continuation\n", R"("plain tab-led continuation")");

    // ---- explicit keys, as emitters write for long or multi-line keys ----
    same("? explicit\n: value\n? \"quoted key\"\n: [1]\n? no value\nplain: 2\n", R"({"explicit":"value","quoted key":[1],"no value":null,"plain":2})");
    same("? |-\n  multi\n  line\n: - a\n  - b\n", R"({"multi\nline":["a","b"]})");
    same("outer:\n  ? long plain\n    key\n  : nested:\n      x: 1\n", R"({"outer":{"long plain key":{"nested":{"x":1}}}})");
    same("{? a : 1, ? b, c: 2}", R"({"a":1,"b":null,"c":2})");
    same("[? a : 1, ? b]", R"([{"a":1},{"b":null}])");
    rejects("? a\n: 1\n? a\n: 2\n", errc::duplicate_key);

    // ---- errors ----
    rejects("plain: a\n  b # comment ends the scalar\n  c\n", errc::syntax);
    rejects("[a, b,#no space\n]", errc::syntax);
    rejects("a: 1\n\"multi\n  line\": 2\n", errc::syntax);
    rejects("--- a: 1\n", errc::syntax);
    rejects("[? [a] : b]", errc::unsupported);
    rejects("[{a: b}: c]", errc::unsupported);
    rejects("top: &x\n  *y : z\n", errc::unsupported);
    rejects("a: 1\n...\nb: 2\n", errc::unsupported);
    rejects("--- !<tag:example.com,2000:app/thing> x\n", errc::unsupported);
    rejects("a: 1\na: 2\n", errc::duplicate_key);
    rejects("{a: 1, a: 2}", errc::duplicate_key);
    rejects("a: 1\n  b: 2\n", errc::syntax);
    rejects("a:\n  b: 1\n c: 2\n", errc::syntax);
    same("- a\n  - b\n", R"(["a - b"])");  // a continuation line, as in libyaml
    rejects("a: b: c\n", errc::syntax);
    rejects("a: - b\n", errc::syntax);
    rejects("key: \"unterminated\n", errc::unexpected_end);
    rejects("key: [1, 2\n", errc::unexpected_end);
    rejects("key: [a]]\n", errc::syntax);
    rejects("key: {a: 1]\n", errc::syntax);
    rejects("key: \"bad \\q\"\n", errc::invalid_escape);
    rejects("key: \"\\ud800\"\n", errc::invalid_escape);
    rejects("a: 1\n\tb: 2\n", errc::syntax);
    rejects("key: value\nnot a mapping line\n", errc::syntax);
    rejects("key: \"x\" y\n", errc::syntax);
    rejects("key: @reserved\n", errc::syntax);
    rejects("key: *unknown\n", errc::syntax);
    rejects("a: 1\n---\nb: 2\n", errc::unsupported);
    rejects("? [a, b]\n: value\n", errc::unsupported);
    rejects("? a: b\n: value\n", errc::unsupported);
    rejects("[a, b]: value\n", errc::unsupported);
    rejects("key: !custom value\n", errc::unsupported);
    rejects("%TAG ! tag:example.com,2000:\n---\na: 1\n", errc::unsupported);
    rejects("&a key: value\n", errc::unsupported);
    rejects("key: !!int text\n", errc::type_mismatch);
    rejects("key: !!binary \"***\"\n", errc::invalid_base64);
    rejects("a: 1\nb:\n  <<: 5\n", errc::type_mismatch);
    rejects("key: \"\xFF\"\n", errc::invalid_utf8);
    rejects(std::string(200, '['), errc::depth_exceeded);
    {
        std::string nested;
        for (int i = 0; i < 200; ++i) nested += std::string(static_cast<std::size_t>(i), ' ') + "a:\n";
        rejects(nested, errc::depth_exceeded);
        std::string dashes;
        for (int i = 0; i < 200; ++i) dashes += "- ";
        rejects(dashes + "x", errc::depth_exceeded);
    }
    {
        // "Billion laughs": each level references the previous one nine times.
        std::string bomb = "a0: &a0 [x, x, x, x, x, x, x, x, x]\n";
        for (int i = 1; i <= 9; ++i) {
            bomb += std::format("a{0}: &a{0} [", i);
            for (int j = 0; j < 9; ++j) bomb += std::format("*a{}, ", i - 1);
            bomb += "]\n";
        }
        rejects(bomb, errc::limit_exceeded);
    }
    {
        // Aliases can stack nesting past max_depth one line at a time; the expansion cap stops it.
        std::string tower = "a0: &a0 [x]\n";
        for (int i = 1; i < 100'000; ++i) tower += std::format("a{0}: &a{0} [*a{1}]\n", i, i - 1);
        rejects(tower, errc::limit_exceeded);
    }
    {
        const auto r = yaml::parse("jobs:\n  build:\n    steps:\n      - name: x\n       bad: y\n");
        check::fails(r, errc::syntax);
        check::equal(r.error().where->line, 5u);
    }

    // ---- emit ----
    {
        const value doc{object{
            {"name", "metashift"},
            {"version", 1},
            {"ratio", 0.5},
            {"whole", 2.0},
            {"on", true},
            {"none", null},
            {"empty_list", array{}},
            {"empty_map", object{}},
            {"list", array{1, "two", array{"a", array{"deep"}}, object{{"k", "v"}, {"n", array{1}}}}},
            {"map", object{{"inner", object{{"x", 1}}}}},
        }};
        check::equal(yaml::emit(doc).value(),
                     "name: metashift\nversion: 1\nratio: 0.5\nwhole: 2.0\n\"on\": true\nnone: null\nempty_list: []\nempty_map: {}\n"
                     "list:\n  - 1\n  - two\n  - - a\n    - - deep\n  - k: v\n    n:\n      - 1\n"
                     "map:\n  inner:\n    x: 1\n");
        check::equal(yaml::emit(value{object{{"a", object{{"b", array{1}}}}}}, {.indent = 4}).value(), "a:\n    b:\n        - 1\n");
        check::equal(yaml::emit(value{"plain"}).value(), "plain\n");
        check::equal(yaml::emit(value{array{HUGE_VAL, -HUGE_VAL, std::nan("")}}).value(), "- .inf\n- -.inf\n- .nan\n");
        check::equal(yaml::emit(value{array{1e21, 1.5e-9, 100.0}}).value(), "- 1.0e+21\n- 1.5e-09\n- 100.0\n");
        check::equal(yaml::emit(value{"c1\xC2\x9F \xEF\xBF\xBE"}).value(), "\"c1\\x9F \\uFFFE\"\n");
        check::equal(yaml::emit(value{binary{std::byte{1}, std::byte{2}, std::byte{3}}}).value(), "!!binary AQID\n");
        check::fails(yaml::emit(value{"\xFF"}), errc::invalid_utf8);

        // Strings another parser could misread are quoted.
        for (std::string_view s : {"", "true", "False", "null", "~", "yes", "No", "on", "OFF", "123", "1.5", "0x1F", "1e3",
                                   ".inf", "-", "- a", "a: b", "a #b", " lead", "trail ", "trail:", "multi\nline", "tab\there",
                                   "#comment", "&anchor", "*alias", "!tag", "[flow", "{flow", "'single", "\"double", "%dir",
                                   "@at", "`tick", "|pipe", ">gt", "?q", ":colon", ",comma", "2001-12-14", "12:30", "<<",
                                   "a\x01", "nel\xC2\x85", "\xEF\xBB\xBF"}) {
            const auto text = yaml::emit(value{std::string{s}}).value();
            check::that(text.starts_with('"'), std::format("should be quoted: {}", s));
            check::that(yaml::parse(text).value() == value{std::string{s}}, std::format("does not round-trip: {}", s));
        }
        for (std::string_view s : {"plain", "two words", "a:b", "a#b", "x-y_z/1.0", "trailing?", "caf\xC3\xA9", "it's", "say \"hi\"",
                                   "a, b", "a [b] {c}", "_under", "/path/to", "NaN", "e5", "TRUEish"}) {
            const auto text = yaml::emit(value{std::string{s}}).value();
            check::equal(text, std::string{s} + "\n");
            check::that(yaml::parse(text).value() == value{std::string{s}}, std::format("does not round-trip: {}", s));
        }
    }

    // ---- typed ----
    {
        constexpr std::string_view text = R"(# CI pipeline
version: 2
jobs:
  build:
    image: gcc:16
    tier: pro
    steps:
      - name: configure
        run: cmake --preset release
      - name: build
        run: |
          cmake --build --preset release
          ctest --preset release
        env: {CC: gcc-16, CXX: g++-16}
  lint:
    image: "clang-tools:latest"
    timeout: 3
    steps: []
)";
        const auto pipeline = yaml::decode<Pipeline>(text);
        if (check::ok(pipeline)) {
            check::equal(pipeline->version, 2);
            const Job& build = pipeline->jobs.at("build");
            check::that(build.tier == Tier::pro);
            check::equal(build.steps[1].run.value(), "cmake --build --preset release\nctest --preset release\n");
            check::equal(build.steps[1].env.at("CXX"), "g++-16");
            check::equal(pipeline->jobs.at("lint").timeout, 3.0);

            const auto again = yaml::encode(*pipeline).and_then([](const std::string& s) { return yaml::decode<Pipeline>(s); });
            if (check::ok(again)) check::that(to_value(*again) == to_value(*pipeline), "typed round trip");
        }
        const auto wrong = yaml::decode<Pipeline>("jobs:\n  a:\n    image: x\n    steps:\n      - name: s\n        env: [not, a, map]\n");
        check::equal(to_string(wrong.error()), "$.jobs.a.steps[0].env: expected object, got array");
    }

    return check::summary("yaml");
}
