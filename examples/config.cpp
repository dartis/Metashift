// A layered application config: annotations, nesting, defaults and strict checking.
#include <chrono>
#include <map>
#include <optional>
#include <print>
#include <string>
#include <vector>

#include <metashift/metashift.hpp>

// A type reflection should not see through: give it a codec.
template <>
struct metashift::codec<std::chrono::seconds> {
    static value encode(std::chrono::seconds s) { return s.count(); }
    static result<std::chrono::seconds> decode(const value& v) {
        return from_value<std::int64_t>(v).transform([](std::int64_t n) { return std::chrono::seconds{n}; });
    }
};

enum class [[=metashift::kebab_case]] LogLevel { debug, info, warning, error };

struct [[=metashift::kebab_case]] Limits {
    std::size_t max_connections = 1024;
    std::chrono::seconds idle_timeout{30};
};

struct Upstream {
    std::string name;                 // no default: required
    std::string address;              // required
    double weight = 1.0;              // optional
    std::optional<std::string> zone;  // optional
};

struct [[=metashift::strict, =metashift::kebab_case]] Config {
    LogLevel log_level = LogLevel::info;
    [[=metashift::alias("listen")]] std::string listen_address = "0.0.0.0:8080";
    [[=metashift::flatten]] Limits limits;
    std::vector<Upstream> upstreams{};             // {} makes the key optional
    std::map<std::string, std::string> labels{};
    [[=metashift::skip]] int reload_count = 0;
};

constexpr std::string_view text = R"(
log-level = "warning"
listen = "127.0.0.1:9000"
max-connections = 64

[labels]
env = "staging"

[[upstreams]]
name = "a"
address = "10.0.0.1:80"

[[upstreams]]
name = "b"
address = "10.0.0.2:80"
weight = 2.5
zone = "eu-west"
)";

int main() {
    const auto config = metashift::toml::decode<Config>(text);
    if (!config) {
        std::println(stderr, "config error: {}", config.error());
        return 1;
    }
    std::println("{} upstreams, {} max connections, idle timeout {}", config->upstreams.size(),
                 config->limits.max_connections, config->limits.idle_timeout);
    std::println("\nas YAML:\n{}", metashift::yaml::encode(*config).value());

    // A typo in a key is caught because Config is strict.
    const auto typo = metashift::toml::decode<Config>("log-levle = \"debug\"");
    std::println("typo: {}", typo.error());
}
