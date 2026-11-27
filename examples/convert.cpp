// Converts a document between formats: metashift_convert <input> <output>
// The formats come from the file extensions (.json, .msgpack, .toml, .yaml).
#include <print>

#include <metashift/metashift.hpp>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::println(stderr, "usage: {} <input> <output>", argv[0]);
        return 2;
    }
    namespace io = metashift::io;
    const auto converted = io::load<metashift::value>(argv[1]).and_then(
        [&](const metashift::value& document) { return io::save(argv[2], document); });
    if (!converted) {
        std::println(stderr, "{}: {}", argv[1], converted.error());
        return 1;
    }
}
