#include "check.hpp"

using namespace metashift;

int main() {
    // Kinds and integer normalisation.
    check::that(value{}.is_null());
    check::that(value{null}.is_null());
    check::that(value{true}.is_bool());
    check::that(value{"text"}.is_string());
    check::that(value{std::string_view{"text"}}.is_string());
    check::that(value{1.5f}.is_float());
    check::equal(value{7}.kind(), kind::integer);
    check::equal(value{7u}.kind(), kind::integer);
    check::equal(value{std::uint64_t{1} << 63}.kind(), kind::unsigned_integer);
    check::that(value{7u} == value{std::int8_t{7}});
    check::that(value{7} != value{7.0});
    check::that(value{array{1, "two", 3.0}}.is_array());
    check::that(value{binary{std::byte{1}}}.is_binary());

    // A pointer must not silently become a boolean.
    const char* text = "hello";
    check::that(value{text}.is_string());

    // Access.
    const value v{object{{"a", 1}, {"b", array{true, null}}}};
    const object* o = v.get_if<object>();
    check::that(o != nullptr && o->size() == 2);
    check::that(o->find("b") != nullptr && o->find("b")->is_array());
    check::that(o->find("missing") == nullptr);
    check::that(v.get_if<array>() == nullptr);
    check::equal(kind_name(v.kind()), "object");

    // Object equality ignores member order, at every size.
    check::that(value{object{{"a", 1}, {"b", 2}}} == value{object{{"b", 2}, {"a", 1}}});
    check::that(value{object{{"a", 1}, {"b", 2}}} != value{object{{"a", 1}, {"b", 3}}});
    check::that(value{object{{"a", 1}}} != value{object{{"a", 1}, {"b", 2}}});
    object forward, backward;
    for (int i = 0; i < 100; ++i) forward.push_back(std::to_string(i), i);
    for (int i = 99; i >= 0; --i) backward.push_back(std::to_string(i), i);
    check::that(forward == backward);
    backward.find("42")->get_if<std::int64_t>()[0] = -1;
    check::that(forward != backward);

    // Errors format with their position or path.
    error parse_error{errc::syntax, "unexpected '}'", {}, location{10, 2, 5}};
    check::equal(to_string(parse_error), "line 2, column 5: unexpected '}'");
    error path_error{errc::type_mismatch, "expected integer, got string", ".servers[2].port", {}};
    check::equal(to_string(path_error), "$.servers[2].port: expected integer, got string");
    check::equal(std::format("{}", path_error), to_string(path_error));
    const std::error_code code = errc::missing_field;
    check::equal(code.message(), "missing field");
    check::equal(std::string_view{code.category().name()}, "metashift");

    // base64
    const binary bytes{std::byte{0xDE}, std::byte{0xAD}, std::byte{0xBE}, std::byte{0xEF}, std::byte{0x00}};
    check::equal(base64::encode(bytes), "3q2+7wA=");
    check::that(base64::decode("3q2+7wA=") == bytes);
    check::that(base64::decode("3q2+\n7wA") == bytes);
    check::that(base64::decode("").value().empty());
    check::fails(base64::decode("3q2+7wA=x"), errc::invalid_base64);
    check::fails(base64::decode("3q2*"), errc::invalid_base64);
    check::fails(base64::decode("3"), errc::invalid_base64);
    check::fails(base64::decode("3q2+7wB="), errc::invalid_base64);

    check::equal(version.major, METASHIFT_VERSION_MAJOR);
    return check::summary("value");
}
