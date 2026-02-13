# DX-3: Hand-Roll Remaining Format Matchers Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace the last 4 `std::regex` uses in `string_format_detector.cpp` (time, duration, uri, ipv6) with hand-rolled character-by-character parsers, then remove `#include <regex>` entirely.

**Architecture:** Each regex function (`time_regex()`, `duration_regex()`, `uri_regex()`, `ipv6_regex()`) is replaced by a `bool is_X(const std::string&)` function using the same character-scanning approach as the existing hand-rolled matchers (`is_uuid`, `is_email`, `is_ipv4`, `is_datetime`, `is_date`). The `test_format()` dispatch function is updated to call `is_X()` instead of `std::regex_match()`. The `are_digits()` helper is reused where applicable.

**Tech Stack:** C++20, no new dependencies. Only standard library.

---

### Task 1: Hand-roll `is_ipv6()` and add edge-case tests

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write the new edge-case tests**

In `tests/analysis/string_format_detector_test.cpp`, add after the existing `DetectsIPv6` test:

```cpp
TEST(StringFormatDetectorTest, IPv6FullForm) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:7334", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6AllZeros) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "0:0:0:0:0:0:0:0", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6AllMax) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "FFFF:FFFF:FFFF:FFFF:FFFF:FFFF:FFFF:FFFF", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6MixedCase) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2001:0DB8:85a3:0000:0000:8A2E:0370:7334", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6ShortGroups) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "1:2:3:4:5:6:7:8", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6Abbreviated_NotSupported) {
    EXPECT_FALSE(StringFormatDetector::matches_format("::1", "ipv6"));
    EXPECT_FALSE(StringFormatDetector::matches_format("2001:db8::1", "ipv6"));
    EXPECT_FALSE(StringFormatDetector::matches_format("fe80::1", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6TooFewGroups) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6TooManyGroups) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:7334:extra", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6NonHex) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:ZZZZ", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6GroupTooLong) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:73345", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6Empty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6EmptyGroup) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001::85a3:0000:0000:8a2e:0370:7334", "ipv6"));
}
```

**Step 2: Build and run to verify existing ipv6 tests still pass (new tests also pass since they match current regex behavior)**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.IPv6" --output-on-failure`
Expected: All IPv6 tests pass (both existing and new ones use `std::regex_match` under the hood still).

**Step 3: Replace `ipv6_regex()` with `is_ipv6()`**

In `src/analysis/string_format_detector.cpp`, replace the `ipv6_regex()` function (lines 119-123):

```cpp
const std::regex& ipv6_regex() {
    static const std::regex r(
        "^([0-9a-fA-F]{1,4}:){7}[0-9a-fA-F]{1,4}$");
    return r;
}
```

With:

```cpp
bool is_ipv6(const std::string& s) {
    // Full-form IPv6: exactly 8 groups of 1-4 hex digits separated by colons.
    // Does NOT match abbreviated forms (::1, fe80::1).
    if (s.empty()) return false;

    int group_count = 0;
    int hex_count = 0;

    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) {
            hex_count++;
            if (hex_count > 4) return false;
        } else if (c == ':') {
            if (hex_count == 0) return false; // empty group
            group_count++;
            if (group_count > 7) return false;
            hex_count = 0;
        } else {
            return false;
        }
    }

    // Final group
    if (hex_count == 0) return false;
    group_count++;

    return group_count == 8;
}
```

Update the `test_format()` dispatch (line 234):

From: `if (format == "ipv6") return std::regex_match(value, ipv6_regex());`
To: `if (format == "ipv6") return is_ipv6(value);`

**Step 4: Build and run all IPv6 tests**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.IPv6\|StringFormatDetectorTest.DetectsIPv6" --output-on-failure`
Expected: All pass.

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "refactor(format): hand-roll is_ipv6 matcher, remove ipv6 regex"
```

---

### Task 2: Hand-roll `is_time()` and add edge-case tests

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write the new edge-case tests**

In `tests/analysis/string_format_detector_test.cpp`, add after the existing `DetectsTime` test:

```cpp
TEST(StringFormatDetectorTest, TimeBasic) {
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("00:00:00", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("23:59:59", "time"));
}

TEST(StringFormatDetectorTest, TimeWithFractional) {
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00.123", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("23:59:59.1", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("23:59:59.123456789", "time"));
}

TEST(StringFormatDetectorTest, TimeWithTimezone) {
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00Z", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("00:00:00+05:30", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("00:00:00-05:30", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00.5+01:00", "time"));
}

TEST(StringFormatDetectorTest, TimeInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1:30:00", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:3:00", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:0", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("abc", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:00.", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:00+5:30", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:00+05:3", "time"));
}
```

**Step 2: Build and run to verify all time tests pass with current regex**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.*Time\|StringFormatDetectorTest.DetectsTime" --output-on-failure`
Expected: All pass.

**Step 3: Replace `time_regex()` with `is_time()`**

In `src/analysis/string_format_detector.cpp`, replace the `time_regex()` function (lines 197-201):

```cpp
const std::regex& time_regex() {
    static const std::regex r(
        "^\\d{2}:\\d{2}:\\d{2}(\\.\\d+)?(Z|[+\\-]\\d{2}:\\d{2})?$");
    return r;
}
```

With:

```cpp
bool is_time(const std::string& s) {
    // Time format: HH:MM:SS with optional .fractional and optional Z or +/-HH:MM
    // Reuses are_digits() helper. Same structure as the time portion of is_datetime().
    if (s.size() < 8) return false;

    // HH:MM:SS
    if (!are_digits(s, 0, 2)) return false;
    if (s[2] != ':') return false;
    if (!are_digits(s, 3, 2)) return false;
    if (s[5] != ':') return false;
    if (!are_digits(s, 6, 2)) return false;

    size_t pos = 8;

    // Optional fractional seconds: .digits
    if (pos < s.size() && s[pos] == '.') {
        pos++;
        if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return false;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            pos++;
        }
    }

    // Optional timezone: Z or +/-HH:MM
    if (pos < s.size()) {
        if (s[pos] == 'Z') {
            pos++;
        } else if (s[pos] == '+' || s[pos] == '-') {
            pos++;
            if (!are_digits(s, pos, 2)) return false;
            pos += 2;
            if (pos >= s.size() || s[pos] != ':') return false;
            pos++;
            if (!are_digits(s, pos, 2)) return false;
            pos += 2;
        } else {
            return false;
        }
    }

    return pos == s.size();
}
```

Update the `test_format()` dispatch (line 237):

From: `if (format == "time") return std::regex_match(value, time_regex());`
To: `if (format == "time") return is_time(value);`

**Step 4: Build and run all time tests**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.*Time\|StringFormatDetectorTest.DetectsTime" --output-on-failure`
Expected: All pass.

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "refactor(format): hand-roll is_time matcher, remove time regex"
```

---

### Task 3: Hand-roll `is_uri()` and add edge-case tests

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write the new edge-case tests**

In `tests/analysis/string_format_detector_test.cpp`, add after the existing `DetectsURI` test:

```cpp
TEST(StringFormatDetectorTest, URIBasic) {
    EXPECT_TRUE(StringFormatDetector::matches_format("https://example.com", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("http://api.example.org/v2/users", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("ftp://x", "uri"));
}

TEST(StringFormatDetectorTest, URICustomScheme) {
    EXPECT_TRUE(StringFormatDetector::matches_format("custom+scheme://host/path?q=1", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("a://b", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("A://b", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("h2://host", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("my-scheme://x", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("my.scheme://x", "uri"));
}

TEST(StringFormatDetectorTest, URIInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("://no-scheme", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("http//missing-colon", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("not a uri", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1http://bad", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("http://", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("http://a b", "uri"));
}
```

**Step 2: Build and run to verify all URI tests pass with current regex**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.*URI\|StringFormatDetectorTest.DetectsURI" --output-on-failure`
Expected: All pass.

**Step 3: Replace `uri_regex()` with `is_uri()`**

In `src/analysis/string_format_detector.cpp`, replace the `uri_regex()` function (lines 216-219):

```cpp
const std::regex& uri_regex() {
    static const std::regex r("^[a-zA-Z][a-zA-Z0-9+\\-.]*://[^\\s]+$");
    return r;
}
```

With:

```cpp
bool is_uri(const std::string& s) {
    // URI format: scheme://authority-and-path
    // Scheme: alpha followed by [a-zA-Z0-9+.-]*
    // Then ://
    // Then one or more non-whitespace characters
    if (s.empty()) return false;

    size_t pos = 0;

    // Scheme: first char must be alpha
    char c = s[pos];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return false;
    pos++;

    // Rest of scheme: [a-zA-Z0-9+.-]*
    while (pos < s.size()) {
        c = s[pos];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.') {
            pos++;
        } else {
            break;
        }
    }

    // Must have :// next
    if (pos + 3 > s.size()) return false;
    if (s[pos] != ':' || s[pos + 1] != '/' || s[pos + 2] != '/') return false;
    pos += 3;

    // Must have at least one non-whitespace character after ://
    if (pos >= s.size()) return false;

    // Remaining chars must all be non-whitespace
    for (size_t i = pos; i < s.size(); ++i) {
        c = s[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v')
            return false;
    }

    return true;
}
```

Update the `test_format()` dispatch (line 239):

From: `if (format == "uri") return std::regex_match(value, uri_regex());`
To: `if (format == "uri") return is_uri(value);`

**Step 4: Build and run all URI tests**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.*URI\|StringFormatDetectorTest.DetectsURI" --output-on-failure`
Expected: All pass.

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "refactor(format): hand-roll is_uri matcher, remove uri regex"
```

---

### Task 4: Hand-roll `is_duration()` and add edge-case tests

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write the new edge-case tests**

In `tests/analysis/string_format_detector_test.cpp`, add after the existing `DurationWithSeconds` test:

```cpp
TEST(StringFormatDetectorTest, DurationDateOnly) {
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1M", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1D", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3D", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P0Y", "duration"));
}

TEST(StringFormatDetectorTest, DurationTimeOnly) {
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1H", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1M", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT0S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1H30M", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1H30M45.5S", "duration"));
}

TEST(StringFormatDetectorTest, DurationDateAndTime) {
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3DT4H5M6S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3DT4H5M6.7S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1DT1H", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT0H0M0S", "duration"));
}

TEST(StringFormatDetectorTest, DurationDateWithTrailingT) {
    // The existing regex allows P1YT (T with no time components after it).
    // Our hand-rolled matcher must match this behavior for behavioral equivalence.
    EXPECT_TRUE(StringFormatDetector::matches_format("P1YT", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1DT", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3DT", "duration"));
}

TEST(StringFormatDetectorTest, DurationInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("P", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("PT", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1Y", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("PTS", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("P1X", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("P30S", "duration"));
}
```

Note: `P1YT` is intentionally expected to be `true` — the existing regex matches this case (bug in the regex where the T-section makes all time components optional). The hand-rolled implementation must match this behavior.

**Step 2: Build and run to verify all duration tests pass with current regex**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.*Duration\|StringFormatDetectorTest.DetectsDuration" --output-on-failure`
Expected: All pass.

**Step 3: Replace `duration_regex()` with `is_duration()`**

In `src/analysis/string_format_detector.cpp`, replace the `duration_regex()` function (lines 203-214):

```cpp
const std::regex& duration_regex() {
    // ISO 8601 duration: P followed by at least one date or time component.
    // We use alternation to require at least one component is present.
    static const std::regex r(
        "^P(\\d+Y(\\d+M)?(\\d+D)?(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?|"
        "(\\d+M)(\\d+D)?(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?|"
        "(\\d+D)(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?|"
        "T(\\d+H(\\d+M)?(\\d+(\\.\\d+)?S)?|"
        "(\\d+M)(\\d+(\\.\\d+)?S)?|"
        "\\d+(\\.\\d+)?S))$");
    return r;
}
```

With:

```cpp
bool is_duration(const std::string& s) {
    // ISO 8601 duration: P followed by date components and/or T + time components.
    // Date components: \d+Y, \d+M, \d+D (in order, each optional)
    // Time components: T then \d+H, \d+M, \d+(\.\d+)?S (in order, each optional)
    // Must have at least one date or time component (P alone or PT alone invalid).
    // Note: matches existing regex behavior where P1YT (T with no time components) is valid.
    if (s.size() < 2) return false;
    if (s[0] != 'P') return false;

    size_t pos = 1;
    bool has_any_component = false;

    // Helper: try to consume \d+<unit> at current pos. Returns true if consumed.
    auto try_component = [&](char unit) -> bool {
        size_t start = pos;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            pos++;
        }
        if (pos == start) return false; // no digits
        if (pos >= s.size() || s[pos] != unit) {
            pos = start; // backtrack
            return false;
        }
        pos++; // consume unit char
        return true;
    };

    // Date components: Y, M, D (in order)
    if (try_component('Y')) has_any_component = true;
    if (try_component('M')) has_any_component = true;
    if (try_component('D')) has_any_component = true;

    // Time section
    if (pos < s.size() && s[pos] == 'T') {
        pos++; // consume T

        // If we already have date components, T alone is valid (matches regex behavior).
        // If T is the only thing after P (i.e., "PT"), we need at least one time component.

        bool has_time_component = false;

        // Time components: H, M
        if (try_component('H')) has_time_component = true;
        if (try_component('M')) has_time_component = true;

        // Seconds: \d+(\.\d+)?S
        {
            size_t start = pos;
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
                pos++;
            }
            if (pos > start) {
                // Got digits — check for optional fractional part
                if (pos < s.size() && s[pos] == '.') {
                    pos++;
                    size_t frac_start = pos;
                    while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
                        pos++;
                    }
                    if (pos == frac_start) {
                        pos = start; // backtrack: dot but no fractional digits
                    } else if (pos < s.size() && s[pos] == 'S') {
                        pos++;
                        has_time_component = true;
                    } else {
                        pos = start; // backtrack
                    }
                } else if (pos < s.size() && s[pos] == 'S') {
                    pos++;
                    has_time_component = true;
                } else {
                    pos = start; // backtrack: digits but no S
                }
            }
        }

        if (!has_any_component && !has_time_component) return false; // "PT" alone
        if (has_time_component) has_any_component = true;
    }

    if (!has_any_component) return false; // "P" alone

    return pos == s.size();
}
```

Update the `test_format()` dispatch (line 238):

From: `if (format == "duration") return std::regex_match(value, duration_regex());`
To: `if (format == "duration") return is_duration(value);`

**Step 4: Build and run all duration tests**

Run: `cmake --build build && ctest --test-dir build -R "StringFormatDetectorTest.*Duration\|StringFormatDetectorTest.DetectsDuration" --output-on-failure`
Expected: All pass.

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "refactor(format): hand-roll is_duration matcher, remove duration regex"
```

---

### Task 5: Remove `#include <regex>`, run full test suite

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`

**Step 1: Remove the regex include**

In `src/analysis/string_format_detector.cpp`, remove line 4:

```cpp
#include <regex>
```

**Step 2: Build and run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (402 existing + new edge-case tests). Build succeeds without `<regex>`.

**Step 3: Verify zero regex usage in src/**

Run: `grep -r "std::regex\|#include <regex>" src/`
Expected: Zero matches.

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp
git commit -m "refactor(format): remove #include <regex>, all matchers hand-rolled"
```

---

## Completion Checklist

- [ ] `ipv6_regex()` replaced with `is_ipv6()` — 8-group loop with 1-4 hex digit validation
- [ ] `time_regex()` replaced with `is_time()` — reuses `are_digits()`, same structure as datetime tail
- [ ] `uri_regex()` replaced with `is_uri()` — scheme + `://` + non-whitespace scan
- [ ] `duration_regex()` replaced with `is_duration()` — state machine with backtracking for components
- [ ] `test_format()` dispatch updated to call `is_X()` instead of `std::regex_match()`
- [ ] `#include <regex>` removed from `string_format_detector.cpp`
- [ ] `grep -r "std::regex\|#include <regex>" src/` returns zero results
- [ ] All pre-existing tests pass with identical output (behavioral equivalence)
- [ ] New edge-case tests for ipv6, time, uri, duration
- [ ] `P1YT` (T with no time components) intentionally accepted to match existing regex behavior
- [ ] No new dependencies added
