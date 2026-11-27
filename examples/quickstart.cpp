// One struct, four formats.
#include <cstdint>
#include <print>
#include <string>
#include <vector>

#include <metashift/metashift.hpp>

enum class Protocol { http, https };

struct Server {
    std::string host = "localhost";
    std::uint16_t port = 8080;
    Protocol protocol = Protocol::http;
    std::vector<std::string> tags;
};

int main() {
    const Server server{.host = "example.org", .port = 443, .protocol = Protocol::https, .tags = {"edge", "eu"}};

    const auto json = metashift::json::encode(server, {.indent = 2});
    const auto toml = metashift::toml::encode(server);
    const auto yaml = metashift::yaml::encode(server);
    const auto packed = metashift::msgpack::encode(server);
    if (!json || !toml || !yaml || !packed) return 1;

    std::println("JSON:\n{}\n\nTOML:\n{}\nYAML:\n{}\nMessagePack: {} bytes", *json, *toml, *yaml, packed->size());

    // Decoding validates types and reports where the input is wrong.
    const auto bad = metashift::json::decode<Server>(R"({"host": "example.org", "port": 70000})");
    std::println("\nerror: {}", bad.error());
}
