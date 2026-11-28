# Changelog

All notable changes to Metashift are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
[Semantic Versioning](https://semver.org/spec/v2.0.0.html). While the version is
0.x, a minor release (0.1 → 0.2) may change the API; patch releases do not.

## [Unreleased]

## [0.1.1] - 2026-11-27

### Fixed

- Debug builds on macOS no longer print hundreds of `ld` warnings about the
  weak symbol `check::checks`; the tests now use hidden visibility like the
  library.

## [0.1.0] - 2026-11-27

First public release.

### Added

- Reflection-driven conversion between plain C++ types and a document model
  (`metashift::value`) through `to_value` and `from_value`, with no macros or
  per-type boilerplate. Requires C++26 reflection (GCC 16+).
- Codecs for **JSON** (RFC 8259), **MessagePack**, **TOML** v1.0 and **YAML**
  1.2 (core schema), each with `parse` / `emit` / `decode<T>` / `encode`.
- Mapping for arithmetic types, strings, enums, `std::optional`, smart
  pointers, `std::variant`, `std::pair` / `std::tuple`, sequence and set
  containers, maps, byte buffers, `std::filesystem::path`, aggregates with
  base classes, and `metashift::value` itself.
- Annotations: `rename`, `alias`, `skip`, `flatten`, `required`, `emit_null`,
  `strict`, `as_integer` and the `*_case` naming conventions.
- `metashift::codec<T>` customization point for types that should not be
  reflected.
- `metashift::io` helpers that load and save files, choosing the format from
  the file extension.
- Errors as values (`std::expected`) carrying a code, message, document path
  and line/column; no exceptions on bad input. `max_depth` limits on every
  parser and an alias-expansion limit for YAML.
- Compile-time rejection of types that cannot be serialized faithfully
  (non-public members, duplicate keys, non-owning strings on decode).
- CMake package with `metashift::metashift` target, install rules, a
  relocatable pkg-config file, static and shared builds, and presets for
  development, sanitizers, release and documentation.
- Examples: quick start, layered config, YAML settings loader, format
  converter, and a stand-alone consumer project.
- Released under the Boost Software License 1.0 (`LICENSE`, installed to
  `share/licenses/metashift/`).
- Copyright and SPDX license notice at the top of every header.
- `CONTRIBUTING.md` and this changelog.

### Changed

- The project was renamed from *refract* to **Metashift** before its first
  release: namespace `metashift`, headers under `<metashift/...>`, CMake
  package and target `metashift::metashift`, pkg-config module `metashift`,
  and `METASHIFT_*` options and macros.

### Removed

- Unused standard-library includes from `convert.hpp`, `io.hpp`, `text.hpp`
  and `text.cpp`. Code that relied on them arriving through Metashift headers
  should include them directly.

### Known issues

- Building with libc++ fails: `metashift::object` holds a `std::vector` of an
  incomplete type, which libstdc++ accepts and libc++ rejects.

[Unreleased]: https://github.com/dartis/Metashift/compare/v0.1.1...main
[0.1.1]: https://github.com/dartis/Metashift/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/dartis/Metashift/releases/tag/v0.1.0
