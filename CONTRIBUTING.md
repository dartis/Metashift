# Contributing to Metashift

Thanks for helping. Bug reports, inputs that a parser gets wrong, and pull
requests are all welcome.

## Reporting a bug

Open an [issue](https://github.com/dartis/Metashift/issues) with:

- the compiler and version (`g++ --version`), the OS, and the CMake version;
- the smallest input document and C++ type that reproduce the problem;
- what you expected and what you got (paste the full `metashift::error` text).

For a parser that accepts something the specification forbids, or rejects
something it allows, link the relevant section of the spec (RFC 8259, TOML
v1.0, YAML 1.2.2 or the MessagePack spec).

**Security issues** — for example a crash, hang or unbounded memory use on
untrusted input — should be reported privately through
[GitHub's private vulnerability reporting](https://github.com/dartis/Metashift/security/advisories/new)
rather than a public issue.

## Setting up

You need a compiler with C++26 reflection (today that means **GCC 16 or
newer**, see the README's *Compiler support* section), CMake 4.0+, and Ninja
for the presets.

```sh
cmake --workflow --preset dev        # Debug, warnings as errors, build + test
cmake --workflow --preset sanitize   # same under AddressSanitizer + UBSan
```

On macOS, point CMake at Homebrew's GCC and Apple's archiver:

```sh
cmake --preset dev -DCMAKE_CXX_COMPILER=g++-16 \
      -DCMAKE_AR=/usr/bin/ar -DCMAKE_RANLIB=/usr/bin/ranlib
```

Put machine-specific settings in `CMakeUserPresets.json` (already ignored by
git) rather than editing `CMakePresets.json`.

## Making a change

1. **Add a test first.** Every bug fix comes with a test that fails without it.
   Codec tests live in `tests/test_<format>.cpp`, type-mapping tests in
   `tests/test_convert.cpp`. Things the library must refuse at compile time go
   in `tests/compile_fail/` and are registered in `tests/CMakeLists.txt`; their
   `static_assert` message must start with `metashift: `.
2. **Keep the README honest.** `tests/test_readme.cpp` compiles the README's
   examples. If you change behaviour the README describes, update both.
3. **Run both workflows** (`dev` and `sanitize`) before opening a pull request.
   For parser changes, also run the damaged-input test longer:
   `build/dev/tests/test_robustness <seed> <scale>`.
4. **Record it** under `## [Unreleased]` in `CHANGELOG.md`.

### Design rules

- Nothing throws on bad input; failures are returned as `metashift::result<T>`.
- Public functions are pure: no global state, no I/O outside `metashift::io`.
- Parsers must bound their own resource use (`max_depth`, alias limits, length
  checks before allocating) so untrusted input cannot exhaust memory or stack.
- Include what you use: each file includes the headers for the names it uses,
  and nothing else.

## Code style

Match the code around your change: 4-space indentation, lines up to about 120
columns, `snake_case` names, a trailing `_` on private members, and short
`if` / `case` bodies on one line. Don't reformat code you aren't otherwise
changing.

Every header starts with the license notice:

```cpp
// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0
```

## Pull requests

- One topic per pull request; keep unrelated clean-ups separate.
- Write commit messages in the imperative ("Reject lone surrogates in JSON
  keys"), with a body explaining *why* when it is not obvious.
- CI must pass. A reviewer will check behaviour, tests and documentation.

## License

By contributing, you agree that your contributions are licensed under the
same license as the project (see `LICENSE`).
