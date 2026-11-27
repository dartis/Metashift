#include <array>
#include <deque>
#include <list>
#include <map>
#include <set>
#include <unordered_map>

#include "check.hpp"

using namespace metashift;

namespace {

enum class Mode { fast, slow [[=metashift::rename("SLOW")]] };
enum class [[=metashift::as_integer]] Level : std::uint8_t { low = 1, high = 9 };
enum class [[=metashift::kebab_case]] Phase { warmUp, steady_state };
enum Plain { plain_a, plain_b };

struct Point {
    double x;
    double y;
    friend bool operator==(const Point&, const Point&) = default;
};

struct Base {
    int id = 7;
};

struct Everything : Base {
    bool flag = true;
    char letter = 'q';
    std::int8_t small = -5;
    std::uint64_t big = 18'000'000'000'000'000'000u;
    float ratio = 0.5f;
    std::string text = "hi";
    Mode mode = Mode::slow;
    Level level = Level::high;
    std::optional<int> absent;
    std::optional<int> present = 3;
    std::unique_ptr<Point> owned = std::make_unique<Point>(1.0, 2.0);
    std::shared_ptr<std::string> shared = std::make_shared<std::string>("shared");
    std::variant<std::monostate, int, std::string, std::vector<int>> choice = std::string{"alt"};
    std::pair<int, std::string> pair{1, "one"};
    std::tuple<int, double, std::string> tuple{1, 2.5, "three"};
    std::vector<Point> points{{1, 2}, {3, 4}};
    std::array<int, 3> fixed{1, 2, 3};
    double raw[2]{0.25, 0.75};
    char label[8] = "label";
    std::list<std::string> names{"a", "b"};
    std::deque<int> queue{4, 5};
    std::set<int> ordered{3, 1, 2};
    std::map<std::string, int> by_name{{"one", 1}};
    std::map<int, std::string> by_number{{1, "one"}, {-2, "minus two"}};
    std::map<Mode, int> by_mode{{Mode::fast, 1}};
    std::unordered_map<std::string, std::vector<int>> nested{{"k", {1, 2}}};
    std::vector<std::byte> bytes{std::byte{1}, std::byte{2}};
    std::array<std::byte, 2> fixed_bytes{std::byte{3}, std::byte{4}};
    std::filesystem::path path = "/tmp/file.txt";
    value anything = array{1, "two"};
    unsigned bits : 3 = 5;
};

struct [[=metashift::camel_case]] Renamed {
    int max_thread_count = 1;
    [[=metashift::rename("explicit")]] int other_value = 2;
    [[=metashift::alias("legacy"), =metashift::alias("older")]] int current_name = 3;
    [[=metashift::skip]] int scratch_space = 4;
    Phase run_phase = Phase::warmUp;
};

struct Inner {
    int a = 1;
    int b = 2;
};

struct [[=metashift::strict]] Outer {
    std::string name;
    [[=metashift::flatten]] Inner inner;
    [[=metashift::required]] int must = 0;
    std::optional<int> maybe;
    [[=metashift::emit_null]] std::optional<int> loud;
};

struct Celsius {
    double degrees = 0;
};

struct Reading {
    Celsius temperature;
    std::vector<Celsius> history;
};

struct Tree {
    int label = 0;
    std::vector<Tree> children;
};

struct MapOfStructKeys {
    std::map<std::pair<int, int>, std::string> grid{{{0, 1}, "a"}};
};

}  // namespace

template <>
struct metashift::codec<Celsius> {
    static value encode(const Celsius& c) { return std::format("{}C", c.degrees); }
    static result<Celsius> decode(const value& v) {
        const auto* s = v.get_if<std::string>();
        if (!s || !s->ends_with('C')) return detail::fail(errc::type_mismatch, "expected a temperature like '21.5C'");
        return Celsius{std::stod(*s)};
    }
};

int main() {
    // ---- scalars ----
    check::that(to_value(42) == value{42});
    check::that(to_value(true) == value{true});
    check::that(to_value('x') == value{"x"});
    check::that(to_value("literal") == value{"literal"});
    check::that(to_value(std::string_view{"view"}) == value{"view"});
    check::that(to_value(2.5f) == value{2.5});
    check::that(to_value(nullptr).is_null());
    check::that(to_value(std::byte{200}) == value{200});
    check::that(to_value(Mode::fast) == value{"fast"});
    check::that(to_value(Mode::slow) == value{"SLOW"});
    check::that(to_value(static_cast<Mode>(17)) == value{17});
    check::that(to_value(Level::high) == value{9});
    check::that(to_value(Phase::steady_state) == value{"steady-state"});
    check::that(to_value(Phase::warmUp) == value{"warm-up"});
    check::that(to_value(plain_b) == value{"plain_b"});

    check::equal(from_value<int>(value{42}).value(), 42);
    check::equal(from_value<double>(value{42}).value(), 42.0);
    check::equal(from_value<float>(value{0.5}).value(), 0.5f);
    check::equal(from_value<char>(value{"x"}).value(), 'x');
    check::equal(from_value<std::uint64_t>(value{std::uint64_t{1} << 63}).value(), std::uint64_t{1} << 63);
    check::that(from_value<Mode>(value{"SLOW"}).value() == Mode::slow);
    check::that(from_value<Mode>(value{1}).value() == Mode::slow);
    check::that(from_value<Level>(value{1}).value() == Level::low);
    check::that(from_value<Level>(value{"high"}).value() == Level::high);
    check::that(from_value<Phase>(value{"steady-state"}).value() == Phase::steady_state);

    check::fails(from_value<int>(value{"42"}), errc::type_mismatch);
    check::fails(from_value<int>(value{1.0}), errc::type_mismatch);
    check::fails(from_value<bool>(value{1}), errc::type_mismatch);
    check::fails(from_value<std::string>(value{1}), errc::type_mismatch);
    check::fails(from_value<char>(value{"xy"}), errc::type_mismatch);
    check::fails(from_value<std::uint8_t>(value{256}), errc::out_of_range);
    check::fails(from_value<std::uint8_t>(value{-1}), errc::out_of_range);
    check::fails(from_value<std::int64_t>(value{std::uint64_t{1} << 63}), errc::out_of_range);
    check::fails(from_value<std::int8_t>(value{-129}), errc::out_of_range);
    check::fails(from_value<float>(value{1e300}), errc::out_of_range);
    check::fails(from_value<Mode>(value{"medium"}), errc::unknown_enumerator);
    check::fails(from_value<Level>(value{300}), errc::out_of_range);
    check::fails(from_value<Mode>(value{2.5}), errc::type_mismatch);
    check::that(std::isinf(from_value<float>(value{HUGE_VAL}).value()));

    // ---- everything round-trips through value ----
    {
        const Everything original;
        const value v = to_value(original);
        const auto* o = v.get_if<object>();
        check::that(o != nullptr);
        check::that(o->members().front().key == "id", "base members come first");
        check::that(!o->contains("absent"), "empty optional is omitted");
        check::that(*o->find("present") == value{3});
        check::that(*o->find("choice") == value{"alt"});
        check::that(*o->find("by_number") == value{object{{"-2", "minus two"}, {"1", "one"}}});
        check::that(*o->find("by_mode") == value{object{{"fast", 1}}});
        check::that(o->find("bytes")->is_binary());
        check::that(*o->find("label") == value{"label"});
        check::that(*o->find("path") == value{"/tmp/file.txt"});
        check::that(*o->find("bits") == value{5});
        check::that(*o->find("ordered") == value{array{1, 2, 3}});

        const auto back = from_value<Everything>(v);
        if (check::ok(back)) {
            check::that(to_value(*back) == v, "decode(encode(x)) encodes to the same value");
            check::that(*back->owned == Point{1, 2});
            check::equal(*back->shared, "shared");
            check::equal(std::get<std::string>(back->choice), "alt");
            check::equal(back->raw[1], 0.75);
            check::equal(std::string_view{back->label}, "label");
            check::equal(back->big, original.big);
            check::equal(back->bits, 5u);
        }
    }

    // ---- variant picks the first alternative that fits ----
    {
        using V = std::variant<std::monostate, int, std::string, std::vector<int>>;
        check::equal(from_value<V>(value{}).value().index(), 0u);
        check::equal(from_value<V>(value{5}).value().index(), 1u);
        check::equal(from_value<V>(value{"s"}).value().index(), 2u);
        check::equal(from_value<V>(value{array{1, 2}}).value().index(), 3u);
        check::fails(from_value<V>(value{true}), errc::type_mismatch);
    }

    // ---- naming annotations ----
    {
        const value v = to_value(Renamed{});
        const value expected{object{{"maxThreadCount", 1}, {"explicit", 2}, {"currentName", 3}, {"runPhase", "warm-up"}}};
        check::that(v == expected);
        const auto r = from_value<Renamed>(value{object{{"legacy", 30}, {"maxThreadCount", 10}}});
        if (check::ok(r)) {
            check::equal(r->current_name, 30);
            check::equal(r->max_thread_count, 10);
            check::equal(r->scratch_space, 4);
        }
        check::equal(from_value<Renamed>(value{object{{"older", 31}}}).value().current_name, 31);
        check::equal(from_value<Renamed>(value{object{{"scratchSpace", 99}}}).value().scratch_space, 4);
    }

    // ---- required, optional, strict, flatten ----
    {
        const value full{object{{"name", "n"}, {"a", 10}, {"b", 20}, {"must", 1}, {"maybe", 2}, {"loud", null}}};
        const auto r = from_value<Outer>(full);
        if (check::ok(r)) {
            check::equal(r->inner.a, 10);
            check::equal(r->inner.b, 20);
            check::equal(r->maybe.value(), 2);
            check::that(!r->loud.has_value());
        }
        const value encoded = to_value(Outer{.name = "n", .inner = {}, .must = 1, .maybe = {}, .loud = {}});
        check::that(encoded == value{object{{"name", "n"}, {"a", 1}, {"b", 2}, {"must", 1}, {"loud", null}}});

        // `name` has no default, `must` is annotated; `a`/`b`/`maybe` may be absent.
        check::that(from_value<Outer>(value{object{{"name", "n"}, {"must", 1}}}).has_value());
        const auto no_name = from_value<Outer>(value{object{{"must", 1}}});
        check::fails(no_name, errc::missing_field);
        check::equal(no_name.error().message, "missing required field 'name'");
        check::fails(from_value<Outer>(value{object{{"name", "n"}}}), errc::missing_field);

        const auto unknown = from_value<Outer>(value{object{{"name", "n"}, {"must", 1}, {"typo", 1}}});
        check::fails(unknown, errc::unknown_field);
        check::equal(unknown.error().path, ".typo");
        check::fails(from_value<Outer>(value{array{}}), errc::type_mismatch);
        check::fails(from_value<Outer>(value{object{{"name", "n"}, {"must", null}}}), errc::type_mismatch);

        // Non-strict types ignore unknown keys.
        check::that(from_value<Inner>(value{object{{"zzz", 1}}}).has_value());
    }

    // ---- error paths ----
    {
        const value bad{object{{"points", array{object{{"x", 1.0}, {"y", 2.0}}, object{{"x", 1.0}, {"y", "two"}}}}}};
        const auto r = from_value<Everything>(bad);
        check::fails(r, errc::type_mismatch);
        check::equal(r.error().path, ".points[1].y");
        check::equal(to_string(r.error()), "$.points[1].y: expected number, got string");

        const auto m = from_value<std::map<std::string, std::vector<std::uint8_t>>>(value{object{{"a b", array{1, 300}}}});
        check::equal(m.error().path, "[\"a b\"][1]");
        check::equal(m.error().message, "300 does not fit in uint8");
        check::equal(from_value<std::int64_t>(value{std::uint64_t{1} << 63}).error().message,
                     "9223372036854775808 does not fit in int64");
        const auto t = from_value<std::tuple<int, std::string>>(value{array{1, 2}});
        check::equal(t.error().path, "[1]");
        check::fails(from_value<std::tuple<int, std::string>>(value{array{1}}), errc::length_mismatch);
        check::fails(from_value<std::array<int, 3>>(value{array{1, 2}}), errc::length_mismatch);
        check::fails(from_value<std::map<int, int>>(value{object{{"x", 1}}}), errc::type_mismatch);
        check::fails(from_value<std::vector<int>>(value{object{}}), errc::type_mismatch);

        struct Small {
            char name[4]{};
            unsigned bits : 2 = 0;
        };
        check::fails(from_value<Small>(value{object{{"name", "toolong"}}}), errc::length_mismatch);
        check::fails(from_value<Small>(value{object{{"bits", 4}}}), errc::out_of_range);
        check::equal(from_value<Small>(value{object{{"bits", 3}, {"name", "abc"}}}).value().bits, 3u);
    }

    // ---- bytes accept binary or base64 text ----
    {
        const binary bytes{std::byte{1}, std::byte{2}, std::byte{3}};
        check::that(from_value<std::vector<std::byte>>(value{bytes}).value() == bytes);
        check::that(from_value<std::vector<std::byte>>(value{"AQID"}).value() == bytes);
        check::fails(from_value<std::vector<std::byte>>(value{"!!"}), errc::invalid_base64);
        check::fails((from_value<std::array<std::byte, 2>>(value{bytes})), errc::length_mismatch);
    }

    // ---- custom codec, also when nested ----
    {
        const Reading reading{{21.5}, {{20}, {19.5}}};
        const value v = to_value(reading);
        check::that(v == value{object{{"temperature", "21.5C"}, {"history", array{"20C", "19.5C"}}}});
        const auto back = from_value<Reading>(v);
        if (check::ok(back)) check::equal(back->history[1].degrees, 19.5);
        const auto bad = from_value<Reading>(value{object{{"temperature", "hot"}, {"history", array{}}}});
        check::equal(bad.error().path, ".temperature");
    }

    // ---- recursive types and non-scalar map keys ----
    {
        const Tree tree{1, {{2, {}}, {3, {{4, {}}}}}};
        const auto back = from_value<Tree>(to_value(tree));
        if (check::ok(back)) check::equal(back->children[1].children[0].label, 4);

        const value grid = to_value(MapOfStructKeys{});
        check::that(grid == value{object{{"grid", array{array{array{0, 1}, "a"}}}}});
        check::that(from_value<MapOfStructKeys>(grid).value().grid.at({0, 1}) == "a");
    }

    // ---- case conversion ----
    {
        using detail::convert_case;
        static_assert(convert_case("max_thread_count", letter_case::camel) == "maxThreadCount");
        static_assert(convert_case("maxThreadCount", letter_case::snake) == "max_thread_count");
        static_assert(convert_case("HTTPServerPort", letter_case::snake) == "http_server_port");
        static_assert(convert_case("max_threads", letter_case::pascal) == "MaxThreads");
        static_assert(convert_case("maxThreads", letter_case::screaming_snake) == "MAX_THREADS");
        static_assert(convert_case("max_threads", letter_case::kebab) == "max-threads");
        static_assert(convert_case("x", letter_case::pascal) == "X");
        static_assert(convert_case("_", letter_case::camel) == "_");
        static_assert(serializable<Everything> && serializable<int> && !serializable<int*>);
    }

    return check::summary("convert");
}
