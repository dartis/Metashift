// Keeps the code shown in README.md compiling and behaving as described.
#include <chrono>

#include "check.hpp"

namespace {

enum class Protocol { http, https };

struct Server {
    std::string host = "localhost";
    std::uint16_t port = 8080;
    Protocol protocol = Protocol::http;
    std::vector<std::string> tags{};
};

struct Job {
    std::string name;
    int retries = 3;
    std::vector<std::string> args{};
    std::optional<double> timeout;
};

enum class LogLevel { debug, info, warning };

struct [[=metashift::kebab_case]] Limits {
    int max_connections = 1024;
};

struct [[=metashift::strict, =metashift::kebab_case]] Config {
    [[=metashift::rename("log")]] LogLevel log_level = LogLevel::info;
    [[=metashift::alias("listen")]] std::string listen_address = "0.0.0.0:80";
    [[=metashift::flatten]] Limits limits;
    [[=metashift::skip]] int reload_count = 0;
    [[=metashift::required]] int shard = 0;
    [[=metashift::emit_null]] std::optional<std::string> note;
    int port = 80;
};

}  // namespace

template <>
struct metashift::codec<std::chrono::seconds> {
    static value encode(std::chrono::seconds s) { return s.count(); }
    static result<std::chrono::seconds> decode(const value& v) {
        return from_value<std::int64_t>(v).transform([](std::int64_t n) { return std::chrono::seconds{n}; });
    }
};

int main() {
    // Opening example.
    auto server = metashift::toml::decode<Server>(R"(
        host = "example.org"
        port = 443
        protocol = "https"
    )");
    if (check::ok(server)) {
        check::equal(server->port, 443);
        check::that(server->protocol == Protocol::https);
        auto json = metashift::json::encode(*server, {.indent = 2});
        auto yaml = metashift::yaml::encode(*server);
        auto pack = metashift::msgpack::encode(*server);
        check::that(json && yaml && pack);
        check::equal(*yaml, "host: example.org\nport: 443\nprotocol: https\ntags: []\n");
    }
    auto bad = metashift::json::decode<Server>(R"({"port": 70000})");
    check::equal(metashift::to_string(bad.error()), "$.port: 70000 does not fit in uint16");

    // Missing keys.
    check::equal(metashift::json::decode<Job>(R"({"name":"build"})").value().retries, 3);
    check::fails(metashift::json::decode<Job>(R"({"retries":1})"), metashift::errc::missing_field);

    // Annotations.
    const auto config = metashift::yaml::decode<Config>("log: warning\nlisten: 127.0.0.1:9000\nmax-connections: 8\nshard: 2\n");
    if (check::ok(config)) {
        check::that(config->log_level == LogLevel::warning);
        check::equal(config->listen_address, "127.0.0.1:9000");
        check::equal(config->limits.max_connections, 8);
        check::equal(metashift::json::encode(*config).value(),
                     R"({"log":"warning","listen-address":"127.0.0.1:9000","max-connections":8,"shard":2,"note":null,"port":80})");
    }
    check::fails(metashift::yaml::decode<Config>("shard: 1\nlog-levle: debug\n"), metashift::errc::unknown_field);
    check::fails(metashift::yaml::decode<Config>("log: info\n"), metashift::errc::missing_field);

    // Composition with and_then / transform.
    const auto path = std::filesystem::temp_directory_path() / "metashift_readme.toml";
    check::that(metashift::io::write_file(path, "shard = 1\nport = 8443\n").has_value());
    auto port = metashift::io::read_file(path)
                    .and_then([](const std::string& text) { return metashift::toml::decode<Config>(text); })
                    .transform([](const Config& c) { return c.port; });
    check::equal(port.value(), 8443);
    check::equal(metashift::io::load<Config>(path).value().shard, 1);
    std::filesystem::remove(path);

    // Custom codec.
    check::equal(metashift::json::encode(std::vector{std::chrono::seconds{90}}).value(), "[90]");
    check::that(metashift::json::decode<std::chrono::seconds>("90").value() == std::chrono::seconds{90});

    // Error messages quoted in the README.
    check::equal(metashift::to_string(metashift::json::parse("{\n\n  \"a\": }").error()),
                 "line 3, column 8: unexpected '}', expected a value");

    return check::summary("readme");
}
