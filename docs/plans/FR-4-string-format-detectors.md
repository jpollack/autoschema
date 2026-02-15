# String Format Detectors Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan.

**Goal:** Expand StringFormatDetector from 10 to 19 string format detectors, covering high-frequency patterns in real-world JSON data.

**Architecture:** All detectors are hand-rolled `bool is_FORMAT(std::string_view)` functions in `src/analysis/string_format_detector.cpp`, added to the priority chain. ISO country/language codes use `constexpr` lookup tables and set-level detection (95%+ match rate threshold). The existing early-elimination `detect()` loop handles the per-value formats unchanged. A new post-hoc path handles the set-level ISO codes.

**Tech Stack:** C++20, no exceptions, no regex. GoogleTest for tests. All detectors are pure functions with no state.

**Files touched:**
- `src/analysis/string_format_detector.h` — add set-level detection API
- `src/analysis/string_format_detector.cpp` — all new detectors + priority chain update
- `tests/analysis/string_format_detector_test.cpp` — all new tests
- `src/output/json_schema_serializer.cpp` — update `map_format()` for new formats
- `test_data/string_formats.ndjson` — add test data for new formats
- `test_data/expected/string_formats.expected.json` — update golden file

**Current format priority chain (10 formats):**
```
uuid > email > ipv4 > ipv6 > date-time > date > time > duration > uri > json
```

**Target priority chain (17 per-value formats + 2 set-level):**
```
uuid > email > cidr > ipv4 > ipv6 > date-time > date > time > duration > uri
> semver > phone > cron > hex > path > base64 > json
```
Set-level (not in chain): `iso-country-2`, `iso-language-2`

**Performance budget:** New format detection must add < 50ms to providers.json benchmark.

---

### Task 1: Improved IPv6 — abbreviated forms

Replace the full-form-only IPv6 detector with one that handles `::` zero-compression, `::1`, `fe80::1`, and mixed IPv4 suffix `::ffff:192.168.1.1`.

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (replace `is_ipv6()`)
- Modify: `tests/analysis/string_format_detector_test.cpp` (update existing IPv6 tests, add new)

**Step 1: Update existing tests and add new IPv6 tests**

Change the `IPv6Abbreviated_NotSupported` test to expect `true`. Add tests for:
- `::1` (loopback) → true
- `::` (all zeros compressed) → true
- `fe80::1` (link-local) → true
- `2001:db8::1` (single group compressed) → true
- `::ffff:192.168.1.1` (IPv4-mapped) → true
- `2001:db8:85a3::8a2e:370:7334` (middle compression) → true
- `:::1` (triple colon) → false
- `2001:db8::85a3::1` (double `::`) → false
- `12345::1` (group > 4 hex) → false
- All existing full-form tests still pass

**Step 2: Implement improved `is_ipv6()`**

Algorithm: parse colon-separated groups. Track whether `::` has been seen (at most once). Each group is 1-4 hex chars or empty (only at `::` boundaries). Total expanded groups must be exactly 8. Optionally handle trailing IPv4 suffix after the last colon group (when last segment is a valid IPv4 address, it counts as 2 groups).

```cpp
bool is_ipv6(std::string_view s) {
    if (s.empty() || s.size() > 45) return false;  // max: 39 for full, 45 for IPv4-mapped

    bool seen_double_colon = false;
    int group_count = 0;
    size_t i = 0;

    // Handle leading ::
    if (s.size() >= 2 && s[0] == ':' && s[1] == ':') {
        seen_double_colon = true;
        i = 2;
        if (i == s.size()) return true;  // "::" alone = all zeros
    }

    while (i < s.size()) {
        // Try to read a hex group
        size_t hex_start = i;
        while (i < s.size() && is_hex_char(s[i])) i++;
        size_t hex_len = i - hex_start;

        if (hex_len == 0) {
            // Empty group — only valid as part of ::
            return false;
        }
        if (hex_len > 4) {
            // Could be IPv4-mapped suffix — check if remaining is valid IPv4
            // Backtrack and try IPv4 parse
            if (is_ipv4_segment(s.substr(hex_start))) {
                group_count += 2;  // IPv4 = 2 groups
                break;
            }
            return false;
        }

        group_count++;

        if (i == s.size()) break;  // end of string

        if (s[i] == ':') {
            i++;
            if (i < s.size() && s[i] == ':') {
                if (seen_double_colon) return false;  // only one :: allowed
                seen_double_colon = true;
                i++;
                if (i == s.size()) break;  // trailing ::
            }
        } else if (s[i] == '.') {
            // This group was start of an IPv4 suffix — reparse from hex_start
            if (is_ipv4_segment(s.substr(hex_start))) {
                group_count += 1;  // already counted 1 for the hex, add 1 more (IPv4 = 2 groups)
                break;
            }
            return false;
        } else {
            return false;  // unexpected character
        }
    }

    if (seen_double_colon) return group_count <= 7;  // :: fills remaining groups
    return group_count == 8;
}
```

Use a helper `is_ipv4_segment(string_view)` that validates a dotted-decimal IPv4 address (reuse `is_ipv4` logic but on a `string_view`).

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: improve IPv6 detector to handle abbreviated forms"
```

---

### Task 2: CIDR notation detector

Detect IPv4 CIDR ranges: valid IPv4 address followed by `/N` where N is 0-32. Must be higher priority than IPv4 (more specific).

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (add `is_cidr()`, insert in priority chain before `ipv4`)
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, CIDRValid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("192.168.1.0/24", "cidr"));
    EXPECT_TRUE(StringFormatDetector::matches_format("10.0.0.0/8", "cidr"));
    EXPECT_TRUE(StringFormatDetector::matches_format("0.0.0.0/0", "cidr"));
    EXPECT_TRUE(StringFormatDetector::matches_format("255.255.255.255/32", "cidr"));
}

TEST(StringFormatDetectorTest, CIDRInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.0/33", "cidr"));  // prefix > 32
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.0/", "cidr"));    // no prefix
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.0", "cidr"));     // no slash
    EXPECT_FALSE(StringFormatDetector::matches_format("256.0.0.0/24", "cidr"));    // bad IP
    EXPECT_FALSE(StringFormatDetector::matches_format("", "cidr"));
}

TEST(StringFormatDetectorTest, DetectsCIDR) {
    std::vector<std::string> values = {"10.0.0.0/8", "192.168.0.0/16"};
    EXPECT_EQ(StringFormatDetector::detect(values), "cidr");
}

TEST(StringFormatDetectorTest, CIDRNotIPv4) {
    // CIDR has higher priority than IPv4
    std::vector<std::string> values = {"10.0.0.0/8", "192.168.0.0/16"};
    EXPECT_NE(StringFormatDetector::detect(values), "ipv4");
}
```

**Step 2: Implement `is_cidr()`**

Algorithm: find the `/`, validate everything before it as IPv4, parse prefix length (0-32) after it.

```cpp
bool is_cidr(std::string_view s) {
    auto slash = s.find('/');
    if (slash == std::string_view::npos || slash == 0 || slash == s.size() - 1) return false;
    if (!is_ipv4(s.substr(0, slash))) return false;
    auto prefix = s.substr(slash + 1);
    if (prefix.empty() || prefix.size() > 2) return false;
    int val = 0;
    for (char c : prefix) {
        if (c < '0' || c > '9') return false;
        val = val * 10 + (c - '0');
    }
    return val <= 32;
}
```

Update priority chain: insert `"cidr"` before `"ipv4"`.

Update `test_format()` dispatcher: add `if (format == "cidr") return is_cidr(value);`

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: add CIDR notation format detector"
```

---

### Task 3: Hex string detector

Detect fixed-length hexadecimal strings: all chars `[0-9a-fA-F]`, even length, >= 8 characters. Covers MD5 (32), SHA-1 (40), SHA-256 (64), MongoDB ObjectID (24). Priority: after URI, before path (UUID has higher priority so UUIDs won't be detected as hex).

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (add `is_hex()`)
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, HexValid) {
    // MD5
    EXPECT_TRUE(StringFormatDetector::matches_format("d41d8cd98f00b204e9800998ecf8427e", "hex"));
    // SHA-1
    EXPECT_TRUE(StringFormatDetector::matches_format("da39a3ee5e6b4b0d3255bfef95601890afd80709", "hex"));
    // SHA-256
    EXPECT_TRUE(StringFormatDetector::matches_format("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "hex"));
    // MongoDB ObjectID
    EXPECT_TRUE(StringFormatDetector::matches_format("507f1f77bcf86cd799439011", "hex"));
    // 8-char hex
    EXPECT_TRUE(StringFormatDetector::matches_format("deadbeef", "hex"));
    // uppercase
    EXPECT_TRUE(StringFormatDetector::matches_format("DEADBEEF01234567", "hex"));
}

TEST(StringFormatDetectorTest, HexInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("abcdef", "hex"));      // too short (6)
    EXPECT_FALSE(StringFormatDetector::matches_format("abcdefg", "hex"));     // odd length (7)
    EXPECT_FALSE(StringFormatDetector::matches_format("abcdefgh", "hex"));    // non-hex char 'g','h'
    EXPECT_FALSE(StringFormatDetector::matches_format("", "hex"));
    EXPECT_FALSE(StringFormatDetector::matches_format("abcde", "hex"));       // odd length, too short
}

TEST(StringFormatDetectorTest, UUIDNotDetectedAsHex) {
    // UUID has higher priority than hex
    std::vector<std::string> values = {"550e8400-e29b-41d4-a716-446655440000"};
    EXPECT_EQ(StringFormatDetector::detect(values), "uuid");
}

TEST(StringFormatDetectorTest, DetectsHex) {
    std::vector<std::string> values = {
        "d41d8cd98f00b204e9800998ecf8427e",
        "098f6bcd4621d373cade4e832627b4f6"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "hex");
}
```

**Step 2: Implement `is_hex()`**

```cpp
bool is_hex(std::string_view s) {
    if (s.size() < 8 || s.size() % 2 != 0) return false;
    for (char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}
```

Add to priority chain after `uri`, before `json`: `"hex"`.

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: add hex string format detector"
```

---

### Task 4: Semantic versioning detector

Detect `MAJOR.MINOR.PATCH` with optional pre-release (`-alpha.1`) and build metadata (`+build.123`). Each version component is a non-negative integer. No leading zeros on major/minor/patch (except `0` itself).

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (add `is_semver()`)
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, SemverValid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("1.0.0", "semver"));
    EXPECT_TRUE(StringFormatDetector::matches_format("0.1.0", "semver"));
    EXPECT_TRUE(StringFormatDetector::matches_format("10.20.30", "semver"));
    EXPECT_TRUE(StringFormatDetector::matches_format("1.0.0-alpha", "semver"));
    EXPECT_TRUE(StringFormatDetector::matches_format("1.0.0-alpha.1", "semver"));
    EXPECT_TRUE(StringFormatDetector::matches_format("1.0.0+build.123", "semver"));
    EXPECT_TRUE(StringFormatDetector::matches_format("1.0.0-beta.2+build.456", "semver"));
    EXPECT_TRUE(StringFormatDetector::matches_format("0.0.0", "semver"));
}

TEST(StringFormatDetectorTest, SemverInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("1.0", "semver"));       // missing patch
    EXPECT_FALSE(StringFormatDetector::matches_format("1", "semver"));         // just major
    EXPECT_FALSE(StringFormatDetector::matches_format("1.0.0.0", "semver"));   // too many
    EXPECT_FALSE(StringFormatDetector::matches_format("v1.0.0", "semver"));    // leading v
    EXPECT_FALSE(StringFormatDetector::matches_format("01.0.0", "semver"));    // leading zero
    EXPECT_FALSE(StringFormatDetector::matches_format("1.00.0", "semver"));    // leading zero
    EXPECT_FALSE(StringFormatDetector::matches_format("", "semver"));
    EXPECT_FALSE(StringFormatDetector::matches_format("abc", "semver"));
}

TEST(StringFormatDetectorTest, DetectsSemver) {
    std::vector<std::string> values = {"1.0.0", "2.1.3", "0.9.12"};
    EXPECT_EQ(StringFormatDetector::detect(values), "semver");
}
```

**Step 2: Implement `is_semver()`**

Algorithm: parse three dot-separated non-negative integers (no leading zeros unless the integer is `0`), then optional `-prerelease` (dot-separated alphanumeric identifiers), then optional `+build` (dot-separated alphanumeric identifiers).

```cpp
bool is_semver(std::string_view s) {
    if (s.empty()) return false;
    size_t pos = 0;
    // Parse major.minor.patch
    for (int part = 0; part < 3; part++) {
        if (part > 0) {
            if (pos >= s.size() || s[pos] != '.') return false;
            pos++;
        }
        if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return false;
        size_t num_start = pos;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') pos++;
        // No leading zeros (except "0" itself)
        if (pos - num_start > 1 && s[num_start] == '0') return false;
    }
    // Optional prerelease: -identifier.identifier...
    if (pos < s.size() && s[pos] == '-') {
        pos++;
        // dot-separated identifiers: [0-9a-zA-Z-]+
        if (pos >= s.size()) return false;
        while (pos < s.size() && s[pos] != '+') {
            if (s[pos] == '.') { pos++; if (pos >= s.size() || s[pos] == '.' || s[pos] == '+') return false; continue; }
            if (!((s[pos] >= '0' && s[pos] <= '9') || (s[pos] >= 'a' && s[pos] <= 'z') ||
                  (s[pos] >= 'A' && s[pos] <= 'Z') || s[pos] == '-')) return false;
            pos++;
        }
    }
    // Optional build metadata: +identifier.identifier...
    if (pos < s.size() && s[pos] == '+') {
        pos++;
        if (pos >= s.size()) return false;
        while (pos < s.size()) {
            if (s[pos] == '.') { pos++; if (pos >= s.size()) return false; continue; }
            if (!((s[pos] >= '0' && s[pos] <= '9') || (s[pos] >= 'a' && s[pos] <= 'z') ||
                  (s[pos] >= 'A' && s[pos] <= 'Z') || s[pos] == '-')) return false;
            pos++;
        }
    }
    return pos == s.size();
}
```

Add to priority chain after `uri`, before `hex`: `"semver"`.

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: add semver format detector"
```

---

### Task 5: Phone number detector

Detect phone numbers in E.164 (`+14155551234`) and common notations (`+1-415-555-1234`, `(415) 555-1234`). Structural matching only — no country database. Requirements: starts with `+` or `(`, contains 7-15 digits total, allows `-`, `.`, ` `, `(`, `)` as separators.

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (add `is_phone()`)
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, PhoneValid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("+14155551234", "phone"));
    EXPECT_TRUE(StringFormatDetector::matches_format("+1-415-555-1234", "phone"));
    EXPECT_TRUE(StringFormatDetector::matches_format("+44 20 7946 0958", "phone"));
    EXPECT_TRUE(StringFormatDetector::matches_format("(415) 555-1234", "phone"));
    EXPECT_TRUE(StringFormatDetector::matches_format("+1.415.555.1234", "phone"));
    EXPECT_TRUE(StringFormatDetector::matches_format("+491234567", "phone"));  // 9 digits
}

TEST(StringFormatDetectorTest, PhoneInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("1234567890", "phone"));  // no + or (
    EXPECT_FALSE(StringFormatDetector::matches_format("+123", "phone"));        // too few digits
    EXPECT_FALSE(StringFormatDetector::matches_format("+1234567890123456", "phone")); // > 15 digits
    EXPECT_FALSE(StringFormatDetector::matches_format("hello", "phone"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "phone"));
    EXPECT_FALSE(StringFormatDetector::matches_format("()", "phone"));
}

TEST(StringFormatDetectorTest, DetectsPhone) {
    std::vector<std::string> values = {"+14155551234", "+442079460958"};
    EXPECT_EQ(StringFormatDetector::detect(values), "phone");
}
```

**Step 2: Implement `is_phone()`**

```cpp
bool is_phone(std::string_view s) {
    if (s.empty()) return false;
    if (s[0] != '+' && s[0] != '(') return false;
    int digit_count = 0;
    for (char c : s) {
        if (c >= '0' && c <= '9') digit_count++;
        else if (c == '+' || c == '-' || c == '.' || c == ' ' || c == '(' || c == ')') continue;
        else return false;
    }
    return digit_count >= 7 && digit_count <= 15;
}
```

Add to priority chain after `semver`, before `cron`: `"phone"`.

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: add phone number format detector"
```

---

### Task 6: Cron expression detector

Detect 5-field or 6-field cron expressions. Each field is space-separated, containing digits, `*`, `,`, `-`, `/`.

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (add `is_cron()`)
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, CronValid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("* * * * *", "cron"));
    EXPECT_TRUE(StringFormatDetector::matches_format("0 12 * * 1-5", "cron"));
    EXPECT_TRUE(StringFormatDetector::matches_format("*/15 * * * *", "cron"));
    EXPECT_TRUE(StringFormatDetector::matches_format("0 0 1,15 * *", "cron"));
    EXPECT_TRUE(StringFormatDetector::matches_format("0 0 * * * *", "cron"));  // 6-field
    EXPECT_TRUE(StringFormatDetector::matches_format("30 4 1-7 * 2", "cron"));
}

TEST(StringFormatDetectorTest, CronInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("* * * *", "cron"));     // only 4 fields
    EXPECT_FALSE(StringFormatDetector::matches_format("* * * * * * *", "cron")); // 7 fields
    EXPECT_FALSE(StringFormatDetector::matches_format("hello world", "cron"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "cron"));
    EXPECT_FALSE(StringFormatDetector::matches_format("0 12 * * abc", "cron")); // non-cron chars
}

TEST(StringFormatDetectorTest, DetectsCron) {
    std::vector<std::string> values = {"0 12 * * 1-5", "*/5 * * * *"};
    EXPECT_EQ(StringFormatDetector::detect(values), "cron");
}
```

**Step 2: Implement `is_cron()`**

```cpp
bool is_cron(std::string_view s) {
    if (s.empty()) return false;
    int field_count = 1;
    // Validate characters and count fields
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == ' ') {
            if (i == 0 || i == s.size() - 1 || s[i-1] == ' ') return false; // leading/trailing/double space
            field_count++;
        } else if (!((c >= '0' && c <= '9') || c == '*' || c == ',' || c == '-' || c == '/')) {
            return false;
        }
    }
    return field_count == 5 || field_count == 6;
}
```

Add to priority chain after `phone`, before `hex`: `"cron"`.

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: add cron expression format detector"
```

---

### Task 7: File path detector

Detect Unix (`/usr/local/bin/tool`) and Windows (`C:\Users\name\file.txt`) paths. Unix: starts with `/`, contains at least one more path segment. Windows: starts with drive letter + `:\`.

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (add `is_path()`)
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, PathValid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("/usr/local/bin/tool", "path"));
    EXPECT_TRUE(StringFormatDetector::matches_format("/var/log/syslog", "path"));
    EXPECT_TRUE(StringFormatDetector::matches_format("/home/user/.config", "path"));
    EXPECT_TRUE(StringFormatDetector::matches_format("C:\\Users\\name\\file.txt", "path"));
    EXPECT_TRUE(StringFormatDetector::matches_format("D:\\data\\output.csv", "path"));
    EXPECT_TRUE(StringFormatDetector::matches_format("/a/b", "path"));  // minimal Unix path
}

TEST(StringFormatDetectorTest, PathInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("/", "path"));           // root alone
    EXPECT_FALSE(StringFormatDetector::matches_format("relative/path", "path")); // no leading /
    EXPECT_FALSE(StringFormatDetector::matches_format("", "path"));
    EXPECT_FALSE(StringFormatDetector::matches_format("hello", "path"));
    EXPECT_FALSE(StringFormatDetector::matches_format("C:", "path"));          // drive letter only
    EXPECT_FALSE(StringFormatDetector::matches_format("C:\\", "path"));        // drive + slash only
}

// URI has higher priority, so file:///path is detected as URI not path
TEST(StringFormatDetectorTest, URINotPath) {
    std::vector<std::string> values = {"file:///usr/local/bin"};
    EXPECT_EQ(StringFormatDetector::detect(values), "uri");
}

TEST(StringFormatDetectorTest, DetectsPath) {
    std::vector<std::string> values = {"/usr/local/bin/tool", "/var/log/syslog"};
    EXPECT_EQ(StringFormatDetector::detect(values), "path");
}
```

**Step 2: Implement `is_path()`**

```cpp
bool is_path(std::string_view s) {
    if (s.size() < 3) return false;
    // Unix path: starts with /, has at least one more segment
    if (s[0] == '/') {
        // Must have at least one non-slash char after the first /
        size_t second_component = s.find_first_not_of('/', 1);
        if (second_component == std::string_view::npos) return false;
        // Must contain another separator or segment
        return s.find('/', second_component) != std::string_view::npos ||
               second_component < s.size();
    }
    // Windows path: drive letter + :\  + at least one more char
    if (s.size() >= 4 && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z'))
        && s[1] == ':' && s[2] == '\\') {
        return s.size() > 3;  // must have content after C:\
    }
    return false;
}
```

Add to priority chain after `hex`, before `base64`: `"path"`.

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: add file path format detector"
```

---

### Task 8: Base64 detector

Detect Base64-encoded strings: chars in `[A-Za-z0-9+/]` with optional `=` padding, minimum length 16. Low priority (after all other detectors) since many formats are valid Base64 subsets.

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (add `is_base64()`)
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, Base64Valid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("SGVsbG8gV29ybGQh", "base64"));  // "Hello World!"
    EXPECT_TRUE(StringFormatDetector::matches_format("dGVzdCBzdHJpbmc=", "base64"));   // with padding
    EXPECT_TRUE(StringFormatDetector::matches_format("YWJjZGVmZ2hpag==", "base64"));   // double padding
    EXPECT_TRUE(StringFormatDetector::matches_format("QUJDREVGR0hJSktM", "base64"));   // uppercase
    EXPECT_TRUE(StringFormatDetector::matches_format("0123456789+/ABCD", "base64"));   // all char types
}

TEST(StringFormatDetectorTest, Base64Invalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("short", "base64"));              // too short
    EXPECT_FALSE(StringFormatDetector::matches_format("SGVsbG8gV29ybA!", "base64"));    // invalid char !
    EXPECT_FALSE(StringFormatDetector::matches_format("", "base64"));
    EXPECT_FALSE(StringFormatDetector::matches_format("abcdefghijklmn=", "base64"));    // padding not at end (15 chars)
    EXPECT_FALSE(StringFormatDetector::matches_format("abc=defghijklmno", "base64"));   // = in middle
}

TEST(StringFormatDetectorTest, DetectsBase64) {
    std::vector<std::string> values = {
        "SGVsbG8gV29ybGQh",
        "dGVzdCBzdHJpbmc="
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "base64");
}
```

**Step 2: Implement `is_base64()`**

```cpp
bool is_base64(std::string_view s) {
    if (s.size() < 16) return false;
    size_t pad_start = s.size();
    // Check for trailing padding (max 2 '=' chars)
    if (s.back() == '=') {
        pad_start = s.size() - 1;
        if (pad_start > 0 && s[pad_start - 1] == '=') pad_start--;
    }
    if (s.size() - pad_start > 2) return false;  // max 2 padding chars
    // All chars before padding must be [A-Za-z0-9+/]
    for (size_t i = 0; i < pad_start; i++) {
        char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '+' || c == '/'))
            return false;
    }
    return true;
}
```

Add to priority chain after `path`, before `json`: `"base64"`.

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 4: Commit**

```bash
git add src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp
git commit -m "feat: add base64 format detector"
```

---

### Task 9: ISO country and language code detectors (set-level)

Detect ISO 3166-1 alpha-2 country codes (uppercase 2-letter: `US`, `GB`) and ISO 639-1 language codes (lowercase 2-letter: `en`, `fr`) via small `constexpr` lookup sets. These are set-level detectors: they run on the full value set, not per-value. Gate on 95%+ match rate to avoid false positives on random 2-character categorical strings.

**Files:**
- Modify: `src/analysis/string_format_detector.h` — add `detect_set_level()` method
- Modify: `src/analysis/string_format_detector.cpp` — add lookup tables + set-level detection
- Modify: `tests/analysis/string_format_detector_test.cpp`
- Modify: `src/analysis/statistics.cpp` — call `detect_set_level()` after per-value `detect()`

**Step 1: Write tests**

```cpp
TEST(StringFormatDetectorTest, ISOCountryValid) {
    EXPECT_TRUE(StringFormatDetector::is_iso_country_2("US"));
    EXPECT_TRUE(StringFormatDetector::is_iso_country_2("GB"));
    EXPECT_TRUE(StringFormatDetector::is_iso_country_2("DE"));
    EXPECT_TRUE(StringFormatDetector::is_iso_country_2("JP"));
}

TEST(StringFormatDetectorTest, ISOCountryInvalid) {
    EXPECT_FALSE(StringFormatDetector::is_iso_country_2("XX"));
    EXPECT_FALSE(StringFormatDetector::is_iso_country_2("us"));  // must be uppercase
    EXPECT_FALSE(StringFormatDetector::is_iso_country_2("USA")); // 3 chars
    EXPECT_FALSE(StringFormatDetector::is_iso_country_2(""));
}

TEST(StringFormatDetectorTest, ISOLanguageValid) {
    EXPECT_TRUE(StringFormatDetector::is_iso_language_2("en"));
    EXPECT_TRUE(StringFormatDetector::is_iso_language_2("fr"));
    EXPECT_TRUE(StringFormatDetector::is_iso_language_2("de"));
    EXPECT_TRUE(StringFormatDetector::is_iso_language_2("ja"));
}

TEST(StringFormatDetectorTest, ISOLanguageInvalid) {
    EXPECT_FALSE(StringFormatDetector::is_iso_language_2("xx"));
    EXPECT_FALSE(StringFormatDetector::is_iso_language_2("EN"));  // must be lowercase
    EXPECT_FALSE(StringFormatDetector::is_iso_language_2("eng")); // 3 chars
    EXPECT_FALSE(StringFormatDetector::is_iso_language_2(""));
}

TEST(StringFormatDetectorTest, DetectSetLevelCountry) {
    std::vector<std::string> values = {"US", "GB", "DE", "JP", "FR"};
    EXPECT_EQ(StringFormatDetector::detect_set_level(values), "iso-country-2");
}

TEST(StringFormatDetectorTest, DetectSetLevelLanguage) {
    std::vector<std::string> values = {"en", "fr", "de", "ja", "es"};
    EXPECT_EQ(StringFormatDetector::detect_set_level(values), "iso-language-2");
}

TEST(StringFormatDetectorTest, SetLevelBelowThreshold) {
    // Mix of valid and invalid — below 95% threshold
    std::vector<std::string> values = {"US", "GB", "XX", "YY", "ZZ"};
    EXPECT_EQ(StringFormatDetector::detect_set_level(values), "");
}

TEST(StringFormatDetectorTest, SetLevelNotForPerValue) {
    // Per-value detect should NOT detect ISO codes
    std::vector<std::string> values = {"US", "GB", "DE"};
    EXPECT_NE(StringFormatDetector::detect(values), "iso-country-2");
}
```

**Step 2: Implement ISO lookup tables and `detect_set_level()`**

Add to `string_format_detector.h`:
```cpp
static bool is_iso_country_2(const std::string& value);
static bool is_iso_language_2(const std::string& value);
static std::string detect_set_level(const std::vector<std::string>& values);
```

In `string_format_detector.cpp`, add `constexpr` arrays (or sorted `string_view` arrays) for:
- ISO 3166-1 alpha-2 (249 codes)
- ISO 639-1 (about 184 codes)

Use `std::binary_search` on sorted arrays for O(log n) lookup.

`detect_set_level()` algorithm:
1. If values are empty, return "".
2. Count matches against country codes. If >= 95% match, return `"iso-country-2"`.
3. Count matches against language codes. If >= 95% match, return `"iso-language-2"`.
4. Return "".

**Step 3: Wire into statistics**

In `src/analysis/statistics.cpp`, after the existing `StringFormatDetector::detect()` call (line ~242):
```cpp
fd.format = StringFormatDetector::detect(unique_strings_vec);
// If no per-value format, try set-level detection
if (fd.format.empty()) {
    fd.format = StringFormatDetector::detect_set_level(unique_strings_vec);
}
```

**Step 4: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build -R StringFormatDetector --output-on-failure
```

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.h src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp src/analysis/statistics.cpp
git commit -m "feat: add ISO country and language code set-level detectors"
```

---

### Task 10: Update JSON Schema format mapping

Add new formats to `map_format()` in `src/output/json_schema_serializer.cpp`. JSON Schema Draft 2020-12 doesn't define all of these as standard formats, but custom format values are allowed by the spec. Map the standard ones directly and use `x-autoschema-format` for non-standard.

**Files:**
- Modify: `src/output/json_schema_serializer.cpp` (update `map_format()`)
- Modify: `tests/output/json_schema_serializer_test.cpp` (add tests for new format mappings)

**Step 1: Write test**

```cpp
TEST(JsonSchemaSerializerTest, NewFormatMappings) {
    // Standard JSON Schema formats pass through
    // Non-standard get x-autoschema-format extension
    // Test via primitive_to_schema for a string field with each new format
    // ... set up type with format = "semver", verify output has format or x-autoschema-format
}
```

**Step 2: Update `map_format()`**

JSON Schema standard formats (pass through): `ipv4`, `ipv6`, `uri`, `email`, `uuid`, `date`, `time`, `date-time`, `duration`.

Non-standard formats (map to empty, use custom extension): `hex`, `semver`, `phone`, `cron`, `path`, `base64`, `cidr`, `iso-country-2`, `iso-language-2`, `json`.

Update `map_format()`:
```cpp
std::string JsonSchemaSerializer::map_format(const std::string& format) {
    // Standard JSON Schema Draft 2020-12 formats
    if (format == "uuid") return "uuid";
    if (format == "email") return "email";
    if (format == "ipv4") return "ipv4";
    if (format == "ipv6") return "ipv6";
    if (format == "date-time") return "date-time";
    if (format == "date") return "date";
    if (format == "time") return "time";
    if (format == "duration") return "duration";
    if (format == "uri") return "uri";
    return "";  // non-standard formats handled by x-autoschema-format
}
```

Also update `primitive_to_schema()` to emit `x-autoschema-format` for non-standard formats:
```cpp
std::string mapped = map_format(fd.format);
if (!mapped.empty()) {
    schema["format"] = mapped;
} else if (!fd.format.empty()) {
    schema["x-autoschema-format"] = fd.format;
}
```

**Step 3: Build and run tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build --output-on-failure
```

**Step 4: Commit**

```bash
git add src/output/json_schema_serializer.cpp tests/output/json_schema_serializer_test.cpp
git commit -m "feat: emit x-autoschema-format for non-standard string formats in JSON Schema"
```

---

### Task 11: Update priority chain and FormatPriorityOrder test

The `format_priority()` function and the `FormatPriorityOrder` test both need to match the new 17-format chain.

**Files:**
- Modify: `src/analysis/string_format_detector.cpp` (update `format_priority()`)
- Modify: `tests/analysis/string_format_detector_test.cpp` (update `FormatPriorityOrder` test)

Note: This task is done incrementally as each detector is added in Tasks 1-8. The purpose of this task is a final sweep to ensure the priority chain is correct and the test verifies the full chain.

**Step 1: Verify `format_priority()` returns**

```cpp
static const std::vector<std::string> formats = {
    "uuid", "email", "cidr", "ipv4", "ipv6", "date-time",
    "date", "time", "duration", "uri", "semver", "phone",
    "cron", "hex", "path", "base64", "json"
};
```

**Step 2: Update `FormatPriorityOrder` test**

```cpp
TEST(StringFormatDetectorTest, FormatPriorityOrder) {
    const auto& prio = StringFormatDetector::format_priority();
    ASSERT_EQ(prio.size(), 17u);
    EXPECT_EQ(prio[0], "uuid");
    EXPECT_EQ(prio[1], "email");
    EXPECT_EQ(prio[2], "cidr");
    EXPECT_EQ(prio[3], "ipv4");
    // ... etc
    EXPECT_EQ(prio[16], "json");
}
```

**Step 3: Build and run all tests**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build && taskset -c 0,1,2,6,7,8 ctest --test-dir build --output-on-failure
```

**Step 4: Commit** (if not already committed as part of earlier tasks)

---

### Task 12: Update golden files and test data

Add test data for new formats to `test_data/string_formats.ndjson` and regenerate `test_data/expected/string_formats.expected.json`. Also regenerate any other golden files that may be affected (e.g., if providers.json contains fields that now get detected as new formats).

**Files:**
- Modify: `test_data/string_formats.ndjson` — add fields for new formats
- Regenerate: `test_data/expected/string_formats.expected.json`
- Regenerate: any other affected golden files in `test_data/expected/`

**Step 1: Update test data**

Add new fields to each record in `test_data/string_formats.ndjson`:
- `hex_field`: MD5 hashes
- `semver_field`: version strings
- `phone_field`: E.164 phone numbers
- `cidr_field`: CIDR ranges
- `cron_field`: cron expressions
- `path_field`: Unix paths
- `base64_field`: Base64 strings

**Step 2: Regenerate golden files**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build
./build/autoschema test_data/string_formats.ndjson > test_data/expected/string_formats.expected.json
```

Then manually diff the old vs new to verify only the new format fields were added.

Also regenerate any other golden files that changed:
```bash
for f in test_data/*.ndjson test_data/*.json; do
    base=$(basename "$f" | sed 's/\.[^.]*$//')
    expected="test_data/expected/${base}.expected.json"
    if [ -f "$expected" ]; then
        ./build/autoschema "$f" > "$expected"
    fi
done
```

**Step 3: Run full test suite**

```bash
taskset -c 0,1,2,6,7,8 ctest --test-dir build --output-on-failure
```

**Step 4: Commit**

```bash
git add test_data/
git commit -m "test: update golden files and test data for new string format detectors"
```

---

### Task 13: Performance verification

Verify that format detection on providers.json hasn't regressed beyond the 50ms budget, and overall runtime stays under 2s.

**Files:** None (validation only)

**Step 1: Build Release**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && taskset -c 0,1,2,6,7,8 cmake --build build
```

**Step 2: Run performance check**

```bash
taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
```

Run 3 times, take the median. Compare stats phase time against the FR-3 baseline (~0.36-0.40s).

**Step 3: If performance exceeds budget**

Focus optimization on the `detect()` loop — the early-elimination pattern means most values only test against 2-3 formats before all candidates are eliminated. If the additional formats cause measurable slowdown, consider:
1. Short-circuit: if value length doesn't match any remaining format's valid range, skip it
2. First-char dispatch: group formats by valid first characters

**Step 4: Record results**

No commit needed — performance results go in the review phase history.

---

## Summary

| Task | Format | Type | Priority Position |
|------|--------|------|-------------------|
| 1 | IPv6 (improved) | per-value | 5 (unchanged) |
| 2 | CIDR | per-value | 3 (before IPv4) |
| 3 | hex | per-value | 14 (after cron) |
| 4 | semver | per-value | 11 (after URI) |
| 5 | phone | per-value | 12 (after semver) |
| 6 | cron | per-value | 13 (after phone) |
| 7 | path | per-value | 15 (after hex) |
| 8 | base64 | per-value | 16 (after path) |
| 9 | ISO country/language | set-level | N/A (post-hoc) |
| 10 | JSON Schema mapping | serializer | N/A |
| 11 | Priority chain test | test | N/A |
| 12 | Golden files | test data | N/A |
| 13 | Performance | validation | N/A |

**Total new tests:** ~60-70 (positive + negative + detection + priority tests per format)
**Total new formats:** 9 (7 per-value + 2 set-level)
