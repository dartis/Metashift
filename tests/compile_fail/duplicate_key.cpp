#include <metashift/metashift.hpp>

struct Clash {
    int size = 0;
    [[=metashift::rename("size")]] int length = 0;
};

int main() { return metashift::to_value(Clash{}).is_object() ? 0 : 1; }
