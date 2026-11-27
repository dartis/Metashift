#include "metashift/io.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>

#include "metashift/json.hpp"
#include "metashift/msgpack.hpp"
#include "metashift/toml.hpp"
#include "metashift/yaml.hpp"

namespace metashift::io {

namespace {

std::unexpected<error> io_failure(std::string_view action, const std::filesystem::path& path) {
    return metashift::detail::fail(errc::io_error, std::format("cannot {} '{}'", action, path.string()));
}

}  // namespace

std::optional<format> format_of(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    std::ranges::transform(ext, ext.begin(), metashift::detail::to_lower);
    if (ext == ".json") return format::json;
    if (ext == ".msgpack" || ext == ".mpk") return format::msgpack;
    if (ext == ".toml") return format::toml;
    if (ext == ".yaml" || ext == ".yml") return format::yaml;
    return std::nullopt;
}

result<std::string> read_file(const std::filesystem::path& path) {
    std::ifstream in{path, std::ios::binary};
    if (!in) return io_failure("open", path);
    std::string content{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    if (in.bad()) return io_failure("read", path);
    return content;
}

result<void> write_file(const std::filesystem::path& path, std::string_view content) {
    std::ofstream out{path, std::ios::binary | std::ios::trunc};
    if (!out) return io_failure("open", path);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    if (!out) return io_failure("write", path);
    return {};
}

result<value> load_value(const std::filesystem::path& path, format f) {
    return read_file(path).and_then([f](const std::string& content) -> result<value> {
        switch (f) {
            case format::json: return json::parse(content);
            case format::msgpack: return msgpack::parse(std::as_bytes(std::span{content}));
            case format::toml: return toml::parse(content);
            case format::yaml: return yaml::parse(content);
        }
        return metashift::detail::fail(errc::unsupported, "unknown format");
    });
}

result<void> save_value(const std::filesystem::path& path, const value& v, format f) {
    const auto write = [&](const std::string& text) { return write_file(path, text); };
    switch (f) {
        case format::json:
            return json::emit(v, {.indent = 2}).transform([](std::string&& s) { return std::move(s) + '\n'; }).and_then(write);
        case format::msgpack:
            return msgpack::emit(v).and_then([&](const binary& bytes) {
                return write_file(path, {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
            });
        case format::toml: return toml::emit(v).and_then(write);
        case format::yaml: return yaml::emit(v).and_then(write);
    }
    return metashift::detail::fail(errc::unsupported, "unknown format");
}

namespace detail {

result<format> require_format(const std::filesystem::path& path) {
    if (const auto f = format_of(path)) return *f;
    return metashift::detail::fail(errc::unsupported,
                                 std::format("cannot tell the format of '{}' from its extension", path.string()));
}

}  // namespace detail
}  // namespace metashift::io
