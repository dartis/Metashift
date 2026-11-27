# Metashift

Reflection-driven serialization for C++26. Describe your data once as a plain
struct, then read and write it as **JSON**, **MessagePack**, **TOML** or **YAML**.
No macros, no code generation, no per-type boilerplate.

```cpp
#include <metashift/metashift.hpp>

enum class Protocol { http, https };

struct Server {
    std::string host = "localhost";
    std::uint16_t port = 8080;
    Protocol protocol = Protocol::http;
    std::vector<std::string> tags{};
};

auto server = metashift::toml::decode<Server>(R"(
    host = "example.org"
    port = 443
    protocol = "https"
)");                                       // std::expected<Server, metashift::error>

auto json = metashift::json::encode(*server, {.indent = 2});
auto yaml = metashift::yaml::encode(*server);
auto pack = metashift::msgpack::encode(*server);

auto bad = metashift::json::decode<Server>(R"({"port": 70000})");
// bad.error() formats as: $.port: 70000 does not fit in uint16
```

## Requirements

| | |
|---|---|
| Compiler | C++26 with static reflection: P2996 (reflection), P3394 (annotations) and P1306 (expansion statements). See [Compiler support](#compiler-support). |
| Standard library | libstdc++ (the one GCC ships). libc++ is not supported yet. |
| CMake | **4.0 or newer** to build Metashift (tested with 4.4.5). Projects that consume an *installed* Metashift need 3.30+. |
| Dependencies | None beyond the standard library. |

### Compiler support

Metashift needs reflection, which only one released compiler implements so far.
The build looks for a working reflection flag and stops with a clear message if
the compiler has none.

| Compiler | Status | Flags |
|---|---|---|
| **GCC 16.1+** | ✅ Supported. Tested with GCC 16.2 on macOS (Apple Silicon); Linux is expected to work but is not yet covered by CI. | `-std=c++26 -freflection` |
| **Clang** (upstream, up to 23) | ❌ No reflection: `<meta>` is missing and `-freflection` is ignored. | — |
| **Clang, [Bloomberg P2996 fork](https://github.com/bloomberg/clang-p2996)** | ⚠️ Untested. The build detects its flag, but the fork uses libc++, which is not supported yet (see below). | `-std=c++26 -freflection-latest` |
| **MSVC** | ❌ No reflection support announced. | — |
| **Apple Clang (Xcode)** | ❌ No reflection. On macOS, install GCC with `brew install gcc`. | — |

Linking `metashift::metashift` (CMake) or using `pkg-config --cflags metashift`
adds the right flags for you. If your compiler needs a flag the build doesn't
know, pass `-DMETASHIFT_REFLECTION_FLAG=<flag>`.

**Known limitation: libc++.** `metashift::object` stores a `std::vector` of a
type that is only declared at that point. libstdc++ accepts this; libc++
rejects it. This will be fixed before Clang support lands.

**macOS note:** if Homebrew's `binutils` is on your `PATH`, CMake can pick GNU
`ar`, whose archives Apple's linker cannot read ("Undefined symbols" for
`metashift::` functions). Configure with `-DCMAKE_AR=/usr/bin/ar -DCMAKE_RANLIB=/usr/bin/ranlib`.

## Add it to your project

**FetchContent** (tests and examples are skipped when Metashift is not the top-level project):

```cmake
include(FetchContent)
FetchContent_Declare(metashift
  GIT_REPOSITORY https://github.com/dartis/Metashift.git
  GIT_TAG        v0.1.0
  SYSTEM)
FetchContent_MakeAvailable(metashift)

target_link_libraries(my_app PRIVATE metashift::metashift)
```

**Vendored copy:** `add_subdirectory(third_party/metashift)` and link `metashift::metashift`.

**Installed package:**

```sh
cmake --preset release
cmake --build --preset release
cmake --install build/release --prefix /opt/metashift
```

```cmake
find_package(metashift 0.1 CONFIG REQUIRED)       # -DCMAKE_PREFIX_PATH=/opt/metashift
target_link_libraries(my_app PRIVATE metashift::metashift)
```

**Make or another build system:** the install also provides a relocatable pkg-config file.

```make
CXXFLAGS += $(shell pkg-config --cflags metashift)   # -I… -std=c++26 -freflection
LDLIBS   += $(shell pkg-config --libs metashift)
```

Linking `metashift::metashift` adds the include path, C++26 and the reflection flag
for you. Set `BUILD_SHARED_LIBS=ON` for a shared library; symbols are hidden by
default and the public API is exported explicitly.

## The API in one table

Every format lives in its own namespace and offers the same four pure functions:

| | text or bytes → | → text or bytes |
|---|---|---|
| typed | `decode<T>(input, options)` → `result<T>` | `encode(object, options)` → `result<output>` |
| untyped | `parse(input, options)` → `result<value>` | `emit(value, options)` → `result<output>` |

Namespaces: `metashift::json`, `metashift::msgpack`, `metashift::toml`, `metashift::yaml`.
`result<T>` is `std::expected<T, metashift::error>`. MessagePack works on
`std::span<const std::byte>` and `std::vector<std::byte>`; the others on
`std::string_view` and `std::string`.

Underneath sit two functions you can also call directly:

```cpp
metashift::value v = metashift::to_value(obj);          // never fails
auto obj = metashift::from_value<T>(v);               // result<T>
```

`metashift::value` is a small tree type (null, bool, integer, float, string,
binary, array, ordered object). `decode` is `parse` followed by `from_value`,
and `encode` is `to_value` followed by `emit`, so the pieces compose with
`and_then` and `transform`:

```cpp
auto port = metashift::io::read_file("app.toml")
                .and_then([](const std::string& text) { return metashift::toml::decode<Config>(text); })
                .transform([](const Config& c) { return c.port; });
```

File helpers pick the format from the extension:

```cpp
auto config = metashift::io::load<Config>("settings.yaml");   // .json .toml .yaml .yml .msgpack .mpk
auto saved  = metashift::io::save("settings.json", *config);
```

## What maps to what

| C++ | Serialized as |
|---|---|
| `bool`, integers, `float`/`double` | boolean, integer, float (range-checked when decoding) |
| `char`, `std::string`, `char[N]`, `std::filesystem::path` | string |
| `std::string_view`, `const char*` | string (encode only) |
| enums | enumerator name; `[[=metashift::as_integer]]` switches to the number |
| `std::optional`, `std::unique_ptr`, `std::shared_ptr` | the value, or null / omitted key |
| `std::variant` | the active alternative; decoding takes the first alternative that fits |
| `std::pair`, `std::tuple` | fixed-length array |
| `std::vector`, `std::array`, `T[N]`, `std::list`, `std::deque`, `std::set`, … | array |
| `std::vector<std::byte>`, `std::array<std::byte, N>` | binary (base64 in JSON and TOML) |
| maps with string, number or enum keys | object |
| other maps | array of `[key, value]` pairs |
| structs and classes with public data members | object; base-class members first |
| `metashift::value` | itself, for free-form parts of a document |

A class with private data members or non-public bases is rejected at compile
time rather than silently serialized without them; give it a codec (below).

### Missing and unknown keys

When decoding a struct, a missing key is an error **unless** the member has a
default member initializer or is an `optional` / smart pointer:

```cpp
struct Job {
    std::string name;              // required: no default
    int retries = 3;               // optional: keeps 3
    std::vector<std::string> args{};   // optional: note the {}
    std::optional<double> timeout;     // optional: stays empty
};
```

Unknown keys are ignored unless the type is marked `[[=metashift::strict]]`,
which turns typos in config files into errors that name the key.

### Annotations

```cpp
struct [[=metashift::strict, =metashift::kebab_case]] Config {
    [[=metashift::rename("log")]]                         LogLevel log_level = LogLevel::info;
    [[=metashift::alias("listen")]]                       std::string listen_address = "0.0.0.0:80";
    [[=metashift::flatten]]                               Limits limits;
    [[=metashift::skip]]                                  int reload_count = 0;
    [[=metashift::required]]                              int shard = 0;
    [[=metashift::emit_null]]                             std::optional<std::string> note;
};
```

| Annotation | On | Effect |
|---|---|---|
| `rename("name")` | member, enumerator | use this key or name |
| `alias("name")` | member | also accept this key when decoding (repeatable) |
| `skip` | member | never read or written |
| `flatten` | struct member | inline its fields into the parent object |
| `required` | member | missing key is an error even with a default |
| `emit_null` | optional member | write `null` instead of omitting the key |
| `strict` | class | unknown keys are errors |
| `snake_case`, `camel_case`, `pascal_case`, `kebab_case`, `screaming_snake_case` | class, enum | convert every member or enumerator name |
| `as_integer` | enum | serialize as the underlying integer |

Two fields that end up with the same key are a compile-time error.

### Custom codecs

For types you cannot or should not expose to reflection, specialize `metashift::codec`:

```cpp
template <>
struct metashift::codec<std::chrono::seconds> {
    static value encode(std::chrono::seconds s) { return s.count(); }
    static result<std::chrono::seconds> decode(const value& v) {
        return from_value<std::int64_t>(v).transform([](std::int64_t n) { return std::chrono::seconds{n}; });
    }
};
```

A codec takes priority over the built-in rules and works at any nesting depth.

## Errors

Nothing in the library throws on bad input. A `metashift::error` carries an
`errc` code, a message, the path into the document and, for parse errors, the
line and column (or byte offset for MessagePack). It formats with
`std::format`, converts to `std::error_code`, and reads like this:

```
line 3, column 9: unexpected '}', expected a value
$.jobs.build.steps[0].env: expected object, got array
$.upstreams[1]: missing required field 'address'
```

## Format notes

**JSON** follows RFC 8259 strictly: invalid UTF-8, lone surrogates, leading zeros
and duplicate keys are rejected. Integers stay exact up to 64 bits, signed or
unsigned. `read_options` can allow comments, trailing commas and duplicate
keys; `write_options` sets indentation and whether NaN/infinity become `null`
instead of an error.

**MessagePack** always writes the shortest integer form. Declared lengths are
checked against the remaining input before anything is allocated. Map keys
must be strings; extension types are reported as unsupported.

**TOML** implements v1.0. Dates and times are validated but arrive as strings
holding their RFC 3339 text, because `value` has no date-time kind. On output,
nested objects become `[tables]`, arrays of objects become `[[arrays of tables]]`,
and null members are omitted (TOML has no null).

**YAML** covers the YAML 1.2 core schema as configuration files use it: block
and flow collections, plain, quoted, literal `|` and folded `>` scalars,
comments, anchors and aliases, merge keys `<<`, explicit scalar keys `? key`,
and the tags `!!str !!int !!float !!bool !!null !!binary !!map !!seq`.
Because it is 1.2, `yes`/`no`/`on`/`off` are strings; the writer still quotes
them so YAML 1.1 tools read the same thing. Not supported, and reported as
`errc::unsupported` instead of being misread: several documents in one stream,
collections as mapping keys, anchors or tags on keys, custom tags, `%TAG`.
The parser is lenient about a few things the specification forbids (for
example a tab after a `-`), and does not treat U+0085, U+2028 and U+2029 as
line breaks the way YAML 1.1 did.

All parsers take a `max_depth` and reject deeper input; YAML also caps alias
expansion (`max_alias_nodes`) so "billion laughs" documents fail fast.

## Design

- **Pure functions at every public boundary.** Inputs are taken by `const`
  reference or view, results are returned by value inside `std::expected`,
  and there is no global or hidden state. Only `metashift::io` touches the
  file system.
- **One document model, many formats.** A format is a pair of functions
  between text and `value`; type mapping is a pair of functions between
  `value` and `T`. Adding a format does not touch the reflection code, and
  the reflection code is the only part that lives in headers.
- **Reflection does the per-type work at compile time**: field names, case
  conversion, key tables and all annotation checks are constants.
- **Correctness before speed.** Going through `value` costs an extra pass; on
  one core the release build parses roughly 40-130 MB/s and writes
  100-300 MB/s depending on format. See the roadmap for a streaming path.

## Building, testing, documentation

```sh
cmake --workflow --preset dev        # configure, build, test (Debug, -Werror)
cmake --workflow --preset sanitize   # same under ASan + UBSan
cmake --workflow --preset release
cmake --preset docs && cmake --build --preset docs    # Doxygen HTML in build/docs/docs/html
```

Options: `METASHIFT_BUILD_TESTS`, `METASHIFT_BUILD_EXAMPLES` (both default to ON
only for a top-level build), `METASHIFT_BUILD_DOCS`, `METASHIFT_INSTALL`,
`METASHIFT_WARNINGS_AS_ERRORS`, and the standard `BUILD_SHARED_LIBS`.

The test suite covers each codec, the reflection mapping, compile-time
rejections, random round trips in every format, and damaged-input runs for
every parser. `tests/test_robustness <seed> <scale>` runs the last one longer.

`examples/` has a quick start, a layered config with annotations, a YAML
settings loader (`metashift_yaml_settings examples/settings.yaml`), a format
converter (`metashift_convert in.yaml out.json`) and a stand-alone consumer
project.

## Roadmap

- Streaming encode and decode that skip the intermediate `value`
- A date-time kind for TOML and YAML timestamps
- Tagged `std::variant` representations (`{"type": …}`)
- Multi-document YAML streams
- C++ modules (`import metashift;`)

## Contributing

Bug reports, conformance failures and pull requests are welcome. See
[CONTRIBUTING.md](CONTRIBUTING.md) for how to build, test and format changes,
and [CHANGELOG.md](CHANGELOG.md) for what changed in each release.

## License

Copyright (c) 2026 Metashift contributors.

Metashift is distributed under the [Boost Software License 1.0](LICENSE)
(SPDX: `BSL-1.0`). You can use it in open-source and commercial software.
Programs that only ship compiled code built with Metashift do not need to
include its license or copyright notice; copies of the source, including the
headers, must keep them.
