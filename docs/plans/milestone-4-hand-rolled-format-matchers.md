# Hand-Rolled Format Matchers Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace `std::regex_match()` with hand-written character-by-character parsers for the 5 highest-frequency string formats (UUID, email, IPv4, date-time, date), keeping `std::regex` for rare/complex formats (IPv6, time, duration, URI).

**Architecture:** Add 5 `static bool is_*()` functions in the anonymous namespace of `string_format_detector.cpp`. Each validates its format with O(n) character scanning. Update `test_format()` dispatch to call the hand-rolled functions instead of `std::regex_match()`. No header changes — the public API is unchanged. No new files.

**Tech Stack:** C++20, GoogleTest. No new dependencies.

---

## Completion Checklist

- [ ] All 5 hand-rolled matchers implemented: `is_uuid`, `is_email_hand_rolled`, `is_ipv4_hand_rolled`, `is_datetime_hand_rolled`, `is_date_hand_rolled`
- [ ] `test_format()` dispatches to hand-rolled matchers for uuid, email, ipv4, date-time, date
- [ ] `std::regex` retained for ipv6, time, duration, uri
- [ ] All existing 351 tests pass with zero behavior changes
- [ ] New edge-case tests for each hand-rolled matcher (at least 3 new tests per matcher)
- [ ] Unused regex functions removed (`uuid_regex()`, `email_regex()`, `ipv4_regex()`, `datetime_regex()`, `date_regex()`)
- [ ] Build clean (no warnings from hand-rolled code)

---

### Task 1: Hand-rolled UUID matcher — failing tests

**Files:**
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write failing edge-case tests for UUID**

Add these tests after the existing `SingleUUID` test:

```cpp
TEST(StringFormatDetectorTest, UUIDUpperCase) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "550E8400-E29B-41D4-A716-446655440000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDMixedCase) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "550e8400-E29B-41d4-a716-446655440000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDWrongLength) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-44665544000", "uuid"));
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-4466554400000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDWrongHyphenPositions) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e840-0e29b-41d4-a716-446655440000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDNonHexChar) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-44665544000g", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "uuid"));
}
```

**Step 2: Run tests to verify they pass (these should already pass with regex)**

Run: `cmake --build build && ctest --test-dir build -R "UUID" --output-on-failure`
Expected: All PASS (the regex handles these already — these are regression guards)

---

### Task 2: Hand-rolled UUID matcher — implementation

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`

**Step 1: Add `is_uuid()` hand-rolled function**

Replace the `uuid_regex()` function with:

```cpp
bool is_uuid(const std::string& s) {
    // UUID format: 8-4-4-4-12 hex chars with hyphens at positions 8,13,18,23
    if (s.size() != 36) return false;
    for (size_t i = 0; i < 36; ++i) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                return false;
        }
    }
    return true;
}
```

**Step 2: Update `test_format()` dispatch**

Change:
```cpp
    if (format == "uuid") return std::regex_match(value, uuid_regex());
```
To:
```cpp
    if (format == "uuid") return is_uuid(value);
```

**Step 3: Remove the `uuid_regex()` function**

Delete the `uuid_regex()` function (lines 12-16 of the original).

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All 357+ tests PASS

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: replace std::regex with hand-rolled UUID matcher"
```

---

### Task 3: Hand-rolled email matcher — failing tests

**Files:**
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write edge-case tests for email**

```cpp
TEST(StringFormatDetectorTest, EmailWithPlus) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "user+tag@example.com", "email"));
}

TEST(StringFormatDetectorTest, EmailWithDots) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "first.last@sub.domain.org", "email"));
}

TEST(StringFormatDetectorTest, EmailNoAt) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "userexample.com", "email"));
}

TEST(StringFormatDetectorTest, EmailNoDomain) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@", "email"));
}

TEST(StringFormatDetectorTest, EmailNoLocal) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "@example.com", "email"));
}

TEST(StringFormatDetectorTest, EmailNoTLD) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@example", "email"));
}

TEST(StringFormatDetectorTest, EmailShortTLD) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@example.a", "email"));
}

TEST(StringFormatDetectorTest, EmailEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "email"));
}

TEST(StringFormatDetectorTest, EmailMultipleAts) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@@example.com", "email"));
}

TEST(StringFormatDetectorTest, EmailHyphenInDomain) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "user@my-domain.com", "email"));
}
```

**Step 2: Run tests to verify they pass (regression guards)**

Run: `cmake --build build && ctest --test-dir build -R "Email" --output-on-failure`
Expected: All PASS

---

### Task 4: Hand-rolled email matcher — implementation

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`

**Step 1: Add `is_email_hand_rolled()` function**

Replace the `email_regex()` function with:

```cpp
bool is_email_hand_rolled(const std::string& s) {
    // Email: local@domain.tld
    // Local: [a-zA-Z0-9._%+-]+
    // Domain: [a-zA-Z0-9.-]+ with at least one dot
    // TLD: [a-zA-Z]{2,}
    if (s.empty()) return false;

    // Find the @ sign (must be exactly one)
    size_t at_pos = std::string::npos;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '@') {
            if (at_pos != std::string::npos) return false; // multiple @
            at_pos = i;
        }
    }
    if (at_pos == std::string::npos || at_pos == 0) return false;

    // Validate local part: [a-zA-Z0-9._%+-]+
    for (size_t i = 0; i < at_pos; ++i) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == '%' || c == '+' || c == '-'))
            return false;
    }

    // Validate domain part
    size_t domain_start = at_pos + 1;
    if (domain_start >= s.size()) return false;

    // Find last dot for TLD check
    size_t last_dot = std::string::npos;
    for (size_t i = domain_start; i < s.size(); ++i) {
        char c = s[i];
        if (c == '.') {
            last_dot = i;
        } else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
    }

    // Must have at least one dot in domain
    if (last_dot == std::string::npos || last_dot <= domain_start) return false;

    // TLD must be >= 2 alpha characters
    size_t tld_start = last_dot + 1;
    size_t tld_len = s.size() - tld_start;
    if (tld_len < 2) return false;
    for (size_t i = tld_start; i < s.size(); ++i) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
            return false;
    }

    return true;
}
```

**Step 2: Update `test_format()` dispatch**

Change:
```cpp
    if (format == "email") return std::regex_match(value, email_regex());
```
To:
```cpp
    if (format == "email") return is_email_hand_rolled(value);
```

**Step 3: Remove the `email_regex()` function**

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: replace std::regex with hand-rolled email matcher"
```

---

### Task 5: Hand-rolled IPv4 matcher — failing tests

**Files:**
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write edge-case tests for IPv4**

```cpp
TEST(StringFormatDetectorTest, IPv4AllZeros) {
    EXPECT_TRUE(StringFormatDetector::matches_format("0.0.0.0", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4MaxValues) {
    EXPECT_TRUE(StringFormatDetector::matches_format("255.255.255.255", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4OctetTooHigh) {
    EXPECT_FALSE(StringFormatDetector::matches_format("256.0.0.1", "ipv4"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1.2.3.999", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4TooFewOctets) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4TooManyOctets) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.1.1", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4LeadingZeros) {
    // The regex allows leading zeros like 01, 001 — hand-rolled must match
    EXPECT_TRUE(StringFormatDetector::matches_format("192.168.01.1", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4NonDigit) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.a", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4Empty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4TrailingDot) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.1.", "ipv4"));
}
```

**Step 2: Run tests**

Run: `cmake --build build && ctest --test-dir build -R "IPv4" --output-on-failure`
Expected: All PASS (regression guards)

Note: The `IPv4LeadingZeros` test may reveal a behavior difference. Check what the regex does with "192.168.01.1" — the regex `[01]?[0-9][0-9]?` accepts leading zeros. The hand-rolled matcher must match this behavior.

---

### Task 6: Hand-rolled IPv4 matcher — implementation

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`

**Step 1: Add `is_ipv4_hand_rolled()` function**

Replace the `ipv4_regex()` function with:

```cpp
bool is_ipv4_hand_rolled(const std::string& s) {
    // IPv4: four dot-separated decimal octets, each 0-255
    if (s.empty()) return false;

    int octet_count = 0;
    int current_octet = 0;
    int digit_count = 0;

    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            current_octet = current_octet * 10 + (c - '0');
            digit_count++;
            if (digit_count > 3) return false;
        } else if (c == '.') {
            if (digit_count == 0) return false;
            if (current_octet > 255) return false;
            octet_count++;
            if (octet_count > 3) return false;
            current_octet = 0;
            digit_count = 0;
        } else {
            return false;
        }
    }

    // Check final octet
    if (digit_count == 0) return false;
    if (current_octet > 255) return false;
    octet_count++;

    return octet_count == 4;
}
```

**Step 2: Update `test_format()` dispatch**

Change:
```cpp
    if (format == "ipv4") return std::regex_match(value, ipv4_regex());
```
To:
```cpp
    if (format == "ipv4") return is_ipv4_hand_rolled(value);
```

**Step 3: Remove the `ipv4_regex()` function**

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: replace std::regex with hand-rolled IPv4 matcher"
```

---

### Task 7: Hand-rolled date-time matcher — failing tests

**Files:**
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write edge-case tests for date-time**

```cpp
TEST(StringFormatDetectorTest, DateTimeFractionalSeconds) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15T10:30:00.123456Z", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeNoTimezone) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15T10:30:00", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeNegativeOffset) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15T10:30:00-05:00", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeSpaceSeparator) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15 10:30:00Z", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeTooShort) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2024-01-15T10:30", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeBadSeparator) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2024-01-15X10:30:00", "date-time"));
}
```

**Step 2: Run tests**

Run: `cmake --build build && ctest --test-dir build -R "DateTime" --output-on-failure`
Expected: All PASS (regression guards)

---

### Task 8: Hand-rolled date-time matcher — implementation

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`

**Step 1: Add helper and `is_datetime_hand_rolled()` function**

Replace the `datetime_regex()` function with:

```cpp
// Helper: check that N chars starting at pos are all digits
bool are_digits(const std::string& s, size_t pos, size_t count) {
    if (pos + count > s.size()) return false;
    for (size_t i = pos; i < pos + count; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

bool is_datetime_hand_rolled(const std::string& s) {
    // Minimum: YYYY-MM-DDThh:mm:ss (19 chars)
    if (s.size() < 19) return false;

    // YYYY-MM-DD
    if (!are_digits(s, 0, 4)) return false;
    if (s[4] != '-') return false;
    if (!are_digits(s, 5, 2)) return false;
    if (s[7] != '-') return false;
    if (!are_digits(s, 8, 2)) return false;

    // T or space separator
    if (s[10] != 'T' && s[10] != ' ') return false;

    // hh:mm:ss
    if (!are_digits(s, 11, 2)) return false;
    if (s[13] != ':') return false;
    if (!are_digits(s, 14, 2)) return false;
    if (s[16] != ':') return false;
    if (!are_digits(s, 17, 2)) return false;

    size_t pos = 19;

    // Optional fractional seconds: .digits
    if (pos < s.size() && s[pos] == '.') {
        pos++;
        if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return false;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            pos++;
        }
    }

    // Optional timezone: Z or +/-hh:mm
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
            return false; // unexpected char after time
        }
    }

    return pos == s.size();
}
```

**Step 2: Update `test_format()` dispatch**

Change:
```cpp
    if (format == "date-time") return std::regex_match(value, datetime_regex());
```
To:
```cpp
    if (format == "date-time") return is_datetime_hand_rolled(value);
```

**Step 3: Remove the `datetime_regex()` function**

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: replace std::regex with hand-rolled date-time matcher"
```

---

### Task 9: Hand-rolled date matcher — failing tests

**Files:**
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write edge-case tests for date**

```cpp
TEST(StringFormatDetectorTest, DateValid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("2024-01-15", "date"));
    EXPECT_TRUE(StringFormatDetector::matches_format("1999-12-31", "date"));
}

TEST(StringFormatDetectorTest, DateWrongLength) {
    EXPECT_FALSE(StringFormatDetector::matches_format("2024-01-1", "date"));
    EXPECT_FALSE(StringFormatDetector::matches_format("2024-01-150", "date"));
}

TEST(StringFormatDetectorTest, DateNonDigit) {
    EXPECT_FALSE(StringFormatDetector::matches_format("20X4-01-15", "date"));
}

TEST(StringFormatDetectorTest, DateWrongSeparator) {
    EXPECT_FALSE(StringFormatDetector::matches_format("2024/01/15", "date"));
}

TEST(StringFormatDetectorTest, DateEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "date"));
}
```

**Step 2: Run tests**

Run: `cmake --build build && ctest --test-dir build -R "Date" --output-on-failure`
Expected: All PASS (regression guards)

---

### Task 10: Hand-rolled date matcher — implementation

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`

**Step 1: Add `is_date_hand_rolled()` function**

Replace the `date_regex()` function with:

```cpp
bool is_date_hand_rolled(const std::string& s) {
    // Exactly YYYY-MM-DD (10 chars)
    if (s.size() != 10) return false;
    if (!are_digits(s, 0, 4)) return false;
    if (s[4] != '-') return false;
    if (!are_digits(s, 5, 2)) return false;
    if (s[7] != '-') return false;
    if (!are_digits(s, 8, 2)) return false;
    return true;
}
```

Note: `are_digits()` was already added in Task 8.

**Step 2: Update `test_format()` dispatch**

Change:
```cpp
    if (format == "date") return std::regex_match(value, date_regex());
```
To:
```cpp
    if (format == "date") return is_date_hand_rolled(value);
```

**Step 3: Remove the `date_regex()` function**

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: replace std::regex with hand-rolled date matcher"
```

---

### Task 11: Clean up removed regex includes

**Files:**
- Modify: `src/analysis/string_format_detector.cpp`

**Step 1: Verify `<regex>` is still needed**

After removing 5 of 9 regex functions, the remaining regex-based matchers are: `ipv6_regex()`, `time_regex()`, `duration_regex()`, `uri_regex()`. All still use `<regex>`, so the include stays.

**Step 2: Verify no unused regex functions remain**

All 5 removed regex functions (`uuid_regex`, `email_regex`, `ipv4_regex`, `datetime_regex`, `date_regex`) should already be gone from previous tasks. If any remain, remove them now.

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS (351 original + new edge-case tests)

**Step 4: Commit (only if changes were made)**

```bash
git add src/analysis/string_format_detector.cpp
git commit -m "chore: clean up unused regex functions after hand-rolled replacements"
```

---

### Task 12: Final integration verification

**Files:**
- None modified (verification only)

**Step 1: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS (351 original + ~35 new edge-case tests ≈ 386+)

**Step 2: Run E2E tests specifically**

Run: `ctest --test-dir build -R "e2e" --output-on-failure`
Expected: All E2E tests PASS (format detection behavior unchanged)

**Step 3: Verify with a quick benchmark**

Run: `time ./build/autoschema test_data/large_input.ndjson > /dev/null`

This gives a rough baseline. The performance improvement will be visible in Milestone 5's single-pass work, but the regex removal should show measurable improvement on format-heavy fields.

**Step 4: Update status.md**

Set Phase to REVIEW.
