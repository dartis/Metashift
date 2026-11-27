// Read settings from a YAML file on disk and apply them to the program.
//
//   metashift_yaml_settings [path/to/settings.yaml]
//
// The struct below *is* the schema: metashift reflects over its members, so there
// is no hand-written parsing. Members with a default initializer are optional in
// the file; members without one must be present.
#include <cstdint>
#include <filesystem>
#include <print>
#include <string>
#include <vector>

#include <metashift/metashift.hpp>

enum class [[=metashift::kebab_case]] LogLevel { debug, info, warning, error };

struct WindowSettings {
    int width = 1280;
    int height = 720;
    bool fullscreen = false;
};

struct [[=metashift::kebab_case]] NetworkSettings {
    std::string host = "localhost";
    std::uint16_t port = 8080;  // values outside 0..65535 are rejected, not truncated
    int timeout_ms = 5000;      // YAML key: timeout-ms
};

// strict: an unknown key (e.g. a typo like "log-levle") is an error instead of
// being silently ignored. kebab_case: C++ log_level <-> YAML log-level.
struct [[=metashift::strict, =metashift::kebab_case]] Settings {
    std::string app_name;  // no default -> required in the file
    LogLevel log_level = LogLevel::info;
    WindowSettings window{};
    NetworkSettings network{};
    std::vector<std::filesystem::path> recent_files{};
};

// Stand-in for the parts of a real program that consume the settings.
void apply(const Settings& s) {
    std::println("[{}] starting", s.app_name);
    std::println("  log level : {}", *metashift::to_value(s.log_level).get_if<std::string>());
    std::println("  window    : {}x{}{}", s.window.width, s.window.height,
                 s.window.fullscreen ? " (fullscreen)" : "");
    std::println("  listen on : {}:{} (timeout {} ms)", s.network.host, s.network.port,
                 s.network.timeout_ms);
    std::println("  recent    : {} file(s)", s.recent_files.size());
    for (const auto& f : s.recent_files) std::println("    - {}", f.string());
}

int main(int argc, char** argv) {
    const std::filesystem::path path = argc > 1 ? argv[1] : "settings.yaml";

    // One call: read the file, pick the YAML parser from the .yaml/.yml
    // extension, and convert the document into a Settings.
    const metashift::result<Settings> settings = metashift::io::load<Settings>(path);

    if (!settings) {
        // Errors carry a code, the line/column in the file and the path in the
        // document, e.g. "network.port: ..." for an out-of-range port.
        std::println(stderr, "{}: {}", path.string(), settings.error());
        return 1;
    }

    apply(*settings);

    // Optional: write the settings back out (here with every default filled in).
    if (auto saved = metashift::io::save("settings.effective.yaml", *settings); !saved)
        std::println(stderr, "could not save: {}", saved.error());
}
