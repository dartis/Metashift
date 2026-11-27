// Feeds damaged and random input to every parser. Nothing may crash, hang or trip a
// sanitizer, and whatever does parse must be emittable and stable on a second pass.
#include <random>

#include "check.hpp"
#include "random_value.hpp"

using namespace metashift;

namespace {

bool has_nan(const value& v) {
    if (const auto* d = v.get_if<double>()) return std::isnan(*d);
    if (const auto* a = v.get_if<array>()) return std::ranges::any_of(*a, has_nan);
    if (const auto* o = v.get_if<object>()) return std::ranges::any_of(*o, [](const member& m) { return has_nan(m.val); });
    return false;
}

std::string mutate(std::string text, std::mt19937_64& rng) {
    static constexpr std::string_view tokens[] = {
        "\"", "'", "\\", "{", "}", "[", "]", ":", ",", "-", "\n", "\r\n", "\t", " ", "#", "&a ", "*a", "!!str ", "|", ">",
        "---", "...", "<<: ", "=", ".", "[[", "]]", "\"\"\"", "'''", "\\u", "\\x", "1e999", "-0", "0x", "true", "null",
        "\xFF", "\xC3", "\xED\xA0\x80", std::string_view{"\0", 1}, "  ", "- ", ": ", "? ", "%YAML", "/*", "//"};
    const auto below = [&](std::size_t n) { return std::uniform_int_distribution<std::size_t>{0, n - 1}(rng); };
    const std::size_t edits = 1 + below(4);
    for (std::size_t i = 0; i < edits; ++i) {
        const std::size_t at = text.empty() ? 0 : below(text.size() + 1);
        switch (below(6)) {
            case 0: text.insert(at, tokens[below(std::size(tokens))]); break;
            case 1: if (at < text.size()) text.erase(at, 1 + below(4)); break;
            case 2: if (at < text.size()) text[at] = static_cast<char>(below(256)); break;
            case 3: text.resize(at); break;
            case 4: if (at < text.size()) text.insert(at, text.substr(at, 1 + below(8))); break;
            default: if (at < text.size()) std::swap(text[at], text[below(text.size())]); break;
        }
    }
    return text;
}

template <class Parse, class Emit>
void survives(std::string_view name, const std::string& input, Parse parse, Emit emit) {
    const auto first = parse(input);
    if (!first) {
        check::that(!first.error().message.empty(), std::format("{}: error without a message", name));
        return;
    }
    const auto text = emit(*first);
    if (!text) return;  // e.g. NaN in JSON: a clean error is fine
    const auto second = parse(*text);
    if (!second) {
        check::that(false, std::format("{}: re-parse of emitted output failed: {}", name, second.error()));
    } else if (!has_nan(*first) && *second != *first) {
        check::that(false, std::format("{}: output is not stable for input of {} bytes", name, input.size()));
    }
}

}  // namespace

// Usage: test_robustness [seed] [scale]. Larger scales turn the test into a short fuzzing run.
int main(int argc, char** argv) {
    const std::uint64_t seed_base = argc > 1 ? std::stoull(argv[1]) : 20261126;
    const std::uint64_t scale = argc > 2 ? std::stoull(argv[2]) : 1;
    std::mt19937_64 rng{seed_base};
    const auto json_parse = [](const std::string& s) { return json::parse(s); };
    const auto json_emit = [](const value& v) { return json::emit(v); };
    const auto relaxed_parse = [](const std::string& s) { return json::parse(s, {.allow_comments = true, .allow_trailing_commas = true}); };
    const auto toml_parse = [](const std::string& s) { return toml::parse(s); };
    const auto toml_emit = [](const value& v) { return toml::emit(v); };
    const auto yaml_parse = [](const std::string& s) { return yaml::parse(s); };
    const auto yaml_emit = [](const value& v) { return yaml::emit(v); };
    const auto pack_parse = [](const std::string& s) { return msgpack::parse(std::as_bytes(std::span{s})); };
    const auto pack_emit = [](const value& v) {
        return msgpack::emit(v).transform([](const binary& b) { return std::string{reinterpret_cast<const char*>(b.data()), b.size()}; });
    };

    // Damaged versions of valid documents.
    for (std::uint64_t seed = seed_base % 1000; seed < seed_base % 1000 + 400 * scale; ++seed) {
        const value text_doc = gen::generator{seed, {.infinity = false, .binary = false}}.document();
        const value table_doc = gen::generator{seed, {.null = false, .big_unsigned = false, .binary = false, .object_root = true}}.document();
        const value any_doc = gen::generator{seed, {}}.document();
        const std::string as_json = json::emit(text_doc, {.indent = seed % 3 == 0 ? 2u : 0u}).value();
        const std::string as_toml = toml::emit(table_doc).value();
        const std::string as_yaml = yaml::emit(any_doc).value();
        const std::string as_pack = pack_emit(any_doc).value();
        for (int round = 0; round < 12; ++round) {
            survives("json", mutate(as_json, rng), json_parse, json_emit);
            survives("json relaxed", mutate(as_json, rng), relaxed_parse, json_emit);
            survives("toml", mutate(as_toml, rng), toml_parse, toml_emit);
            survives("yaml", mutate(as_yaml, rng), yaml_parse, yaml_emit);
            survives("yaml from json", mutate(as_json, rng), yaml_parse, yaml_emit);
            survives("yaml from toml", mutate(as_toml, rng), yaml_parse, yaml_emit);
            survives("toml from yaml", mutate(as_yaml, rng), toml_parse, toml_emit);
            survives("msgpack", mutate(as_pack, rng), pack_parse, pack_emit);
        }
    }

    // Pure noise, biased toward structural characters.
    static constexpr std::string_view alphabet = "{}[]:,\"'\\-#&*!|>%@`=. \n\t\r01aeE+xu_~<?/";
    for (std::uint64_t i = 0; i < 20000 * scale; ++i) {
        std::string noise(rng() % 40, '\0');
        for (char& c : noise) c = rng() % 4 == 0 ? static_cast<char>(rng() % 256) : alphabet[rng() % alphabet.size()];
        survives("json", noise, json_parse, json_emit);
        survives("json relaxed", noise, relaxed_parse, json_emit);
        survives("toml", noise, toml_parse, toml_emit);
        survives("yaml", noise, yaml_parse, yaml_emit);
        survives("msgpack", noise, pack_parse, pack_emit);
    }

    // Truncation at every length of a larger document.
    {
        const value doc = gen::generator{7, {.infinity = false, .binary = false, .object_root = true}}.document();
        const value table = gen::generator{7, {.null = false, .big_unsigned = false, .binary = false, .object_root = true}}.document();
        const std::string texts[] = {json::emit(doc, {.indent = 2}).value(), yaml::emit(doc).value(), toml::emit(table).value()};
        for (std::size_t n = 0; n < texts[0].size(); ++n) survives("json", texts[0].substr(0, n), json_parse, json_emit);
        for (std::size_t n = 0; n < texts[1].size(); ++n) survives("yaml", texts[1].substr(0, n), yaml_parse, yaml_emit);
        for (std::size_t n = 0; n < texts[2].size(); ++n) survives("toml", texts[2].substr(0, n), toml_parse, toml_emit);
        const std::string packed = pack_emit(doc).value();
        for (std::size_t n = 0; n < packed.size(); ++n)
            check::that(!pack_parse(packed.substr(0, n)).has_value(), "truncated msgpack must not parse");
    }

    return check::summary("robustness");
}
