#include <print>
#include <string>

#include <metashift/metashift.hpp>

struct Greeting {
    std::string text = "hello";
    int repeat = 1;
};

int main() {
    const auto greeting = metashift::yaml::decode<Greeting>("text: hi from metashift\nrepeat: 2\n");
    if (!greeting) {
        std::println(stderr, "{}", greeting.error());
        return 1;
    }
    for (int i = 0; i < greeting->repeat; ++i) std::println("{}", greeting->text);
    std::println("{}", metashift::json::encode(*greeting).value());
}
