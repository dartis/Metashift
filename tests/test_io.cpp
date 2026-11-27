#include <filesystem>
#include <map>
#include <random>

#include "check.hpp"

using namespace metashift;

namespace {

struct Settings {
    std::string name = "default";
    std::vector<int> values;
    std::map<std::string, double> weights;
    std::optional<std::string> note;
};

}  // namespace

int main() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / std::format("metashift_io_{}", std::random_device{}());
    fs::create_directories(dir);

    check::that(io::format_of("a.json") == io::format::json);
    check::that(io::format_of("a.JSON") == io::format::json);
    check::that(io::format_of("dir.d/a.msgpack") == io::format::msgpack);
    check::that(io::format_of("a.mpk") == io::format::msgpack);
    check::that(io::format_of("a.toml") == io::format::toml);
    check::that(io::format_of("a.yaml") == io::format::yaml);
    check::that(io::format_of("a.yml") == io::format::yaml);
    check::that(!io::format_of("a.txt").has_value());
    check::that(!io::format_of("noext").has_value());

    const Settings settings{"run-7", {1, 2, 3}, {{"alpha", 0.5}, {"beta", 2.0}}, "hello"};
    for (const char* file : {"s.json", "s.msgpack", "s.toml", "s.yaml", "s.yml"}) {
        const fs::path path = dir / file;
        if (!check::ok(io::save(path, settings))) continue;
        const auto back = io::load<Settings>(path);
        if (check::ok(back)) check::that(to_value(*back) == to_value(settings), file);
    }
    check::that(io::read_file(dir / "s.json").value().ends_with("}\n"));

    // Explicit format overrides the extension.
    check::that(io::save(dir / "data.txt", settings, io::format::yaml).has_value());
    check::equal(io::load<Settings>(dir / "data.txt", io::format::yaml).value().name, "run-7");

    check::fails(io::load<Settings>(dir / "missing.json"), errc::io_error);
    check::fails(io::load<Settings>(dir / "data.txt"), errc::unsupported);
    check::fails(io::save(dir / "data.bin", settings), errc::unsupported);
    check::fails(io::save(dir / "no_such_dir" / "s.json", settings), errc::io_error);
    check::that(io::write_file(dir / "bad.toml", "name = ").has_value());
    check::fails(io::load<Settings>(dir / "bad.toml"), errc::unexpected_end);

    fs::remove_all(dir);
    return check::summary("io");
}
