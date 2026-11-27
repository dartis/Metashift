// Property test: for random documents, parse(emit(v)) == v in every format.
#include "check.hpp"
#include "random_value.hpp"

using namespace metashift;

namespace {

constexpr int documents = 1500;

template <class Emit, class Parse>
void round_trips(std::string_view name, gen::profile profile, Emit emit, Parse parse) {
    int reported = 0;
    for (int seed = 0; seed < documents; ++seed) {
        const value original = gen::generator{static_cast<std::uint64_t>(seed), profile}.document();
        const auto encoded = emit(original);
        if (!encoded) {
            if (reported++ < 3) check::that(false, std::format("{} seed {}: emit failed: {}", name, seed, encoded.error()));
            continue;
        }
        const auto decoded = parse(*encoded);
        if (!decoded) {
            if (reported++ < 3) check::that(false, std::format("{} seed {}: parse failed: {}", name, seed, decoded.error()));
            continue;
        }
        if (*decoded != original && reported++ < 3)
            check::that(false, std::format("{} seed {}: document changed; msgpack-free dump of input: {}", name, seed,
                                           json::emit(original, {.non_finite_as_null = true}).value_or("<unprintable>")));
    }
    check::that(reported == 0, std::format("{}: {} of {} documents failed", name, reported, documents));
}

}  // namespace

int main() {
    round_trips(
        "json", {.infinity = false, .binary = false}, [](const value& v) { return json::emit(v); },
        [](const std::string& s) { return json::parse(s); });
    round_trips(
        "json (pretty)", {.infinity = false, .binary = false}, [](const value& v) { return json::emit(v, {.indent = 3}); },
        [](const std::string& s) { return json::parse(s); });
    round_trips(
        "msgpack", {}, [](const value& v) { return msgpack::emit(v); },
        [](const binary& b) { return msgpack::parse(b); });
    round_trips(
        "msgpack (compact floats)", {}, [](const value& v) { return msgpack::emit(v, {.compact_floats = true}); },
        [](const binary& b) { return msgpack::parse(b); });
    round_trips(
        "toml", {.null = false, .big_unsigned = false, .binary = false, .object_root = true},
        [](const value& v) { return toml::emit(v); }, [](const std::string& s) { return toml::parse(s); });
    round_trips(
        "yaml", {}, [](const value& v) { return yaml::emit(v); }, [](const std::string& s) { return yaml::parse(s); });
    round_trips(
        "yaml (indent 4)", {}, [](const value& v) { return yaml::emit(v, {.indent = 4}); },
        [](const std::string& s) { return yaml::parse(s); });

    // YAML is a superset of JSON: every JSON document must read back identically.
    round_trips(
        "json read as yaml", {.infinity = false, .binary = false}, [](const value& v) { return json::emit(v); },
        [](const std::string& s) { return yaml::parse(s); });
    round_trips(
        "pretty json read as yaml", {.infinity = false, .binary = false},
        [](const value& v) { return json::emit(v, {.indent = 2}); }, [](const std::string& s) { return yaml::parse(s); });

    return check::summary("roundtrip");
}
