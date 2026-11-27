// Copyright (c) 2026 Metashift contributors
// SPDX-License-Identifier: BSL-1.0

// Deterministic random documents for round-trip and robustness tests.
#pragma once

#include <bit>
#include <cmath>
#include <limits>
#include <random>
#include <string>

#include "metashift/value.hpp"

namespace gen {

struct profile {
    bool null = true;
    bool null_in_arrays = true;
    bool big_unsigned = true;
    bool infinity = true;
    bool binary = true;
    bool object_root = false;
};

class generator {
public:
    explicit generator(std::uint64_t seed, profile p) : rng_(seed), profile_(p) {}

    metashift::value document() {
        if (profile_.object_root || below(3) == 0) return metashift::value{object(0)};
        return below(4) == 0 ? any(0, false) : metashift::value{array(0)};
    }

    std::uint64_t below(std::uint64_t n) { return std::uniform_int_distribution<std::uint64_t>{0, n - 1}(rng_); }

    std::string string() {
        static constexpr std::string_view pool[] = {
            "", " ", "a", "key", "two words", "true", "false", "null", "~", "yes", "no", "on", "off", "123", "-1", "1.5",
            "1e3", ".inf", ".nan", "0x1F", "0o17", "-", "--", "---", "...", "- item", "a: b", "a:b", "a #b", "#c", "[x]",
            "{x}", "a,b", "&a", "*a", "!t", "|", ">", "'", "\"", "\\", "/", "<<", "=", "@", "`", "%", "?", ":", "\n",
            "line\nbreak", "tab\there", "cr\rhere", " lead", "trail ", "trail:", "1979-05-27", "07:32:00", "inf", "nan",
            "caf\xC3\xA9", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", "\xF0\x9F\x98\x80", "nel\xC2\x85x", "ls\xE2\x80\xA8x",
            "bom\xEF\xBB\xBF", "nbsp\xC2\xA0", "q\"uo'te", "back\\slash", "a.b.c", "x = 1", "[table]", "\x01\x02", "del\x7F",
            "multi\n\n\nblank", "  ", "a  b", "end\n", "\tlead tab", "0", "00", "+1", "1_000", "0b1", "1:2", "é", "#", "a#b"};
        if (below(3) != 0) return std::string{pool[below(std::size(pool))]};
        std::string out;
        const std::uint64_t length = below(12);
        for (std::uint64_t i = 0; i < length; ++i) {
            switch (below(8)) {
                case 0: append_code_point(out, static_cast<char32_t>(below(0x20))); break;
                case 1: append_code_point(out, static_cast<char32_t>(0x80 + below(0x780))); break;
                case 2: append_code_point(out, static_cast<char32_t>(0x800 + below(0xD000))); break;
                case 3: append_code_point(out, static_cast<char32_t>(0x10000 + below(0x100000))); break;
                default: out += static_cast<char>(0x20 + below(0x5F)); break;
            }
        }
        return out;
    }

private:
    std::mt19937_64 rng_;
    profile profile_;

    static void append_code_point(std::string& out, char32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    metashift::value integer() {
        switch (below(6)) {
            case 0: return static_cast<std::int64_t>(below(200)) - 100;
            case 1: return std::numeric_limits<std::int64_t>::min();
            case 2: return std::numeric_limits<std::int64_t>::max();
            case 3:
                if (profile_.big_unsigned) return std::numeric_limits<std::uint64_t>::max() - below(1000);
                [[fallthrough]];
            default: {
                const auto bits = rng_() >> below(64);
                return below(2) ? static_cast<std::int64_t>(bits >> 1) : -static_cast<std::int64_t>(bits >> 1);
            }
        }
    }

    metashift::value floating() {
        switch (below(8)) {
            case 0: return 0.0;
            case 1: return static_cast<double>(static_cast<std::int64_t>(below(2000)) - 1000);
            case 2: return static_cast<double>(below(100000)) / 1000.0;
            case 3: return profile_.infinity ? (below(2) ? HUGE_VAL : -HUGE_VAL) : 1e308;
            case 4: return std::numeric_limits<double>::denorm_min() * static_cast<double>(1 + below(100));
            default: {
                const double d = std::bit_cast<double>(rng_());
                return std::isfinite(d) ? d : 1.25;
            }
        }
    }

    metashift::object object(int depth) {
        metashift::object out;
        const std::uint64_t count = below(depth > 3 ? 2 : depth == 0 ? 10 : 6);
        for (std::uint64_t i = 0; i < count; ++i) {
            std::string key = string();
            if (!out.contains(key)) out.push_back(std::move(key), any(depth + 1, false));
        }
        return out;
    }

    metashift::array array(int depth) {
        metashift::array out;
        const std::uint64_t count = below(depth > 3 ? 3 : depth == 0 ? 10 : 6);
        for (std::uint64_t i = 0; i < count; ++i) out.push_back(any(depth + 1, true));
        return out;
    }

    metashift::value any(int depth, bool in_array) {
        for (;;) {
            switch (below(depth > 4 ? 6 : 9)) {
                case 0:
                    if (!profile_.null || (in_array && !profile_.null_in_arrays)) continue;
                    return metashift::null;
                case 1: return below(2) == 0;
                case 2: return integer();
                case 3: return floating();
                case 4: return string();
                case 5: {
                    if (!profile_.binary) continue;
                    metashift::binary bytes(below(20));
                    for (std::byte& b : bytes) b = static_cast<std::byte>(below(256));
                    return bytes;
                }
                case 6:
                case 7: return array(depth);
                default: return object(depth);
            }
        }
    }
};

}  // namespace gen
