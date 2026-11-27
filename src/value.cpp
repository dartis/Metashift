#include "metashift/value.hpp"

#include <algorithm>

namespace metashift {

std::string_view kind_name(kind k) noexcept {
    switch (k) {
        case kind::null: return "null";
        case kind::boolean: return "boolean";
        case kind::integer:
        case kind::unsigned_integer: return "integer";
        case kind::floating: return "float";
        case kind::string: return "string";
        case kind::binary: return "binary";
        case kind::array: return "array";
        case kind::object: return "object";
    }
    return "unknown";
}

const value* object::find(std::string_view key) const noexcept {
    const auto it = std::ranges::find(members_, key, &member::key);
    return it == members_.end() ? nullptr : &it->val;
}

value* object::find(std::string_view key) noexcept {
    const auto it = std::ranges::find(members_, key, &member::key);
    return it == members_.end() ? nullptr : &it->val;
}

bool operator==(const object& a, const object& b) {
    if (a.size() != b.size()) return false;
    if (std::ranges::equal(a.members_, b.members_)) return true;
    if (a.size() <= 16) {
        return std::ranges::all_of(a.members_, [&](const member& m) {
            const value* other = b.find(m.key);
            return other && *other == m.val;
        });
    }
    const auto sorted = [](const object& o) {
        std::vector<const member*> view;
        view.reserve(o.size());
        for (const member& m : o.members_) view.push_back(&m);
        std::ranges::sort(view, {}, [](const member* m) -> const std::string& { return m->key; });
        return view;
    };
    return std::ranges::equal(sorted(a), sorted(b), [](const member* x, const member* y) { return *x == *y; });
}

}  // namespace metashift
