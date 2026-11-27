#include <metashift/metashift.hpp>

#include <string_view>

struct View {
    std::string_view name;
};

int main() { return metashift::from_value<View>(metashift::value{}).has_value() ? 0 : 1; }
