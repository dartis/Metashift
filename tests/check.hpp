// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

// Minimal macro-free test support for the metashift test suite.
#pragma once

#include <cstdlib>
#include <format>
#include <print>
#include <source_location>
#include <string>
#include <string_view>

#include "metashift/metashift.hpp"

namespace check {

inline int failures = 0;
inline int checks = 0;

inline void report(std::string_view what, const std::source_location& at) {
    ++failures;
    std::println(stderr, "{}:{}: FAILED: {}", at.file_name(), at.line(), what);
}

inline void that(bool condition, std::string_view what = "condition is false",
                 std::source_location at = std::source_location::current()) {
    ++checks;
    if (!condition) report(what, at);
}

template <class A, class B>
void equal(const A& actual, const B& expected, std::source_location at = std::source_location::current()) {
    ++checks;
    if (actual == expected) return;
    if constexpr (std::formattable<A, char> && std::formattable<B, char>)
        report(std::format("got `{}`, expected `{}`", actual, expected), at);
    else
        report("values differ", at);
}

/// The result must hold a value; prints the error otherwise.
template <class T>
bool ok(const metashift::result<T>& r, std::source_location at = std::source_location::current()) {
    ++checks;
    if (r) return true;
    report(std::format("unexpected error: {}", metashift::to_string(r.error())), at);
    return false;
}

/// The result must hold an error with this code.
template <class T>
void fails(const metashift::result<T>& r, metashift::errc code, std::source_location at = std::source_location::current()) {
    ++checks;
    if (!r) {
        if (r.error().code != code)
            report(std::format("got error '{}' ({}), expected '{}'", metashift::to_string(r.error()),
                               metashift::describe(r.error().code), metashift::describe(code)),
                   at);
        return;
    }
    report(std::format("expected error '{}', but the operation succeeded", metashift::describe(code)), at);
}

inline int summary(std::string_view suite) {
    std::println("{}: {} checks, {} failures", suite, checks, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

}  // namespace check
