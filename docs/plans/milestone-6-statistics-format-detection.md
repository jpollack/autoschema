# Milestone 6: Pass 4 — Statistics & Format Detection Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** With types finalized in the TypeRegistry (from Pass 3), compute per-type, per-field statistics: presence rate, type frequencies, string format detection, cardinality classification, numeric/boolean/array statistics, and JSON-in-string detection.

**Architecture:** Three new components feed into a Pass 4 driver. The `StringFormatDetector` checks string values against priority-ordered regex patterns with early elimination. The `CardinalityClassifier` categorizes string fields as constant/categorical/unique/freeform. The `StatisticsComputer` (Pass 4 driver) iterates over each type in the TypeRegistry, computes per-field stats using the member objects, and stores results in a `FieldDescriptor` map on each RegisteredType.

**Tech Stack:** C++20, `<regex>` for format patterns, nlohmann/json for JSON-in-string detection.

---

## Naming Note

The parser already has `src/parser/format_detector.{h,cpp}` for input format detection (NDJSON/JSON array/single object). This milestone's string format detector lives in `src/analysis/string_format_detector.{h,cpp}` to avoid confusion.

---

## Task 1: Add FieldDescriptor data structure

**Files:**
- Create: `src/analysis/field_descriptor.h`

**Step 1: Write the header**

```cpp
// src/analysis/field_descriptor.h
#pragma once

#include <map>
#include <string>
#include <vector>
#include <cstddef>

namespace autoschema {

// Describes a type reference: either a primitive type name or an index into the types array.
struct TypeRef {
    bool is_primitive = true;
    std::string primitive_name;  // "string", "number", "integer", "boolean", "null", "array"
    size_t type_index = 0;       // valid when !is_primitive
};

// Frequency of a type in a mixed-type field.
struct TypeFrequency {
    TypeRef type_ref;
    double frequency = 0.0;      // fraction of observations with this type
};

// Per-field statistics computed by Pass 4.
struct FieldDescriptor {
    double presence = 0.0;       // fraction of parent objects containing this field
    size_t count = 0;            // total non-null observations

    // Type information
    bool is_uniform_type = true;
    TypeRef uniform_type;                   // valid when is_uniform_type
    std::vector<TypeFrequency> mixed_types; // valid when !is_uniform_type

    // String stats (populated when has_string_stats)
    size_t unique_values = 0;
    size_t min_length = 0;
    size_t max_length = 0;
    std::string format;                          // empty if no format detected
    std::map<std::string, double> value_distribution; // empty if not categorical
    std::vector<std::string> sample_values;      // capped at sample_count

    // Number stats (populated when has_number_stats)
    double num_min = 0.0;
    double num_max = 0.0;
    double num_mean = 0.0;
    bool is_integer = false;
    size_t num_unique_values = 0;

    // Boolean stats (populated when has_boolean_stats)
    double true_rate = -1.0;     // -1.0 if not applicable

    // Array stats (populated when has_array_stats)
    size_t length_min = 0;
    size_t length_max = 0;
    double length_mean = 0.0;
    bool has_uniform_element_type = true;
    TypeRef uniform_element_type;
    std::vector<TypeFrequency> mixed_element_types;

    // Flags for which stat groups are populated
    bool has_string_stats = false;
    bool has_number_stats = false;
    bool has_boolean_stats = false;
    bool has_array_stats = false;
};

} // namespace autoschema
```

**Step 2: Verify it compiles**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Compiles (header-only, no source file needed yet). This is just a data structure — it will be included by later files.

**Step 3: Commit**

```bash
git add src/analysis/field_descriptor.h
git commit -m "feat: add FieldDescriptor data structure for Pass 4 statistics"
```

---

## Task 2: Add field_descriptors to RegisteredType

**Files:**
- Modify: `src/analysis/type_registry.h`

**Step 1: Write the failing test**

Create `tests/analysis/field_descriptor_test.cpp`:

```cpp
// tests/analysis/field_descriptor_test.cpp
#include <gtest/gtest.h>
#include "analysis/type_registry.h"

using autoschema::RegisteredType;
using autoschema::FieldDescriptor;
using autoschema::TypeRef;
using autoschema::TypeFrequency;

TEST(FieldDescriptorTest, DefaultValues) {
    FieldDescriptor fd;
    EXPECT_DOUBLE_EQ(fd.presence, 0.0);
    EXPECT_EQ(fd.count, 0u);
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_TRUE(fd.format.empty());
    EXPECT_TRUE(fd.value_distribution.empty());
    EXPECT_TRUE(fd.sample_values.empty());
    EXPECT_FALSE(fd.has_string_stats);
    EXPECT_FALSE(fd.has_number_stats);
    EXPECT_FALSE(fd.has_boolean_stats);
    EXPECT_FALSE(fd.has_array_stats);
    EXPECT_DOUBLE_EQ(fd.true_rate, -1.0);
}

TEST(FieldDescriptorTest, TypeRefPrimitive) {
    TypeRef tr;
    tr.is_primitive = true;
    tr.primitive_name = "string";
    EXPECT_TRUE(tr.is_primitive);
    EXPECT_EQ(tr.primitive_name, "string");
}

TEST(FieldDescriptorTest, TypeRefIndex) {
    TypeRef tr;
    tr.is_primitive = false;
    tr.type_index = 3;
    EXPECT_FALSE(tr.is_primitive);
    EXPECT_EQ(tr.type_index, 3u);
}

TEST(FieldDescriptorTest, RegisteredTypeHasFieldDescriptors) {
    RegisteredType rt;
    rt.field_descriptors["name"] = FieldDescriptor{};
    rt.field_descriptors["name"].presence = 1.0;
    rt.field_descriptors["name"].count = 5;
    EXPECT_EQ(rt.field_descriptors.size(), 1u);
    EXPECT_DOUBLE_EQ(rt.field_descriptors.at("name").presence, 1.0);
    EXPECT_EQ(rt.field_descriptors.at("name").count, 5u);
}
```

**Step 2: Run test to verify it fails**

Add to `tests/CMakeLists.txt`:
```
    analysis/field_descriptor_test.cpp
```

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R FieldDescriptor`
Expected: FAIL — `RegisteredType` has no `field_descriptors` member.

**Step 3: Add field_descriptors to RegisteredType**

In `src/analysis/type_registry.h`, add the include and the member:

```cpp
#include "analysis/field_descriptor.h"
```

Add to `RegisteredType` struct:

```cpp
    // Per-field statistics computed by Pass 4.
    std::map<std::string, FieldDescriptor> field_descriptors;
```

**Step 4: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R FieldDescriptor`
Expected: All 4 tests PASS.

**Step 5: Commit**

```bash
git add src/analysis/field_descriptor.h src/analysis/type_registry.h tests/analysis/field_descriptor_test.cpp tests/CMakeLists.txt
git commit -m "feat: add field_descriptors map to RegisteredType"
```

---

## Task 3: StringFormatDetector — UUID and email formats

**Files:**
- Create: `src/analysis/string_format_detector.h`
- Create: `src/analysis/string_format_detector.cpp`
- Create: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write the failing tests**

```cpp
// tests/analysis/string_format_detector_test.cpp
#include <gtest/gtest.h>
#include "analysis/string_format_detector.h"

using autoschema::StringFormatDetector;

TEST(StringFormatDetectorTest, DetectsUUID) {
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000",
        "6ba7b810-9dad-11d1-80b4-00c04fd430c8"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "uuid");
}

TEST(StringFormatDetectorTest, DetectsEmail) {
    std::vector<std::string> values = {
        "alice@example.com",
        "bob.smith@company.org"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "email");
}

TEST(StringFormatDetectorTest, MixedUUIDAndNonUUID_NoFormat) {
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000",
        "not-a-uuid"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, EmptyValues_NoFormat) {
    std::vector<std::string> values = {};
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, SingleUUID) {
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "uuid");
}
```

**Step 2: Run test to verify it fails**

Add to `tests/CMakeLists.txt`:
```
    analysis/string_format_detector_test.cpp
```

Add to root `CMakeLists.txt` library sources:
```
    src/analysis/string_format_detector.cpp
```

Run: `cmake --build build 2>&1 | tail -20`
Expected: FAIL — files don't exist yet.

**Step 3: Write the implementation**

```cpp
// src/analysis/string_format_detector.h
#pragma once

#include <string>
#include <vector>

namespace autoschema {

// Detects string formats by testing values against priority-ordered patterns.
// Returns the most specific matching format, or empty string if none matches all values.
// Priority: uuid, email, ipv4, ipv6, date-time, date, time, duration, uri, json.
class StringFormatDetector {
public:
    // Test all values against all format candidates with early elimination.
    // Returns format name or empty string.
    static std::string detect(const std::vector<std::string>& values);

    // Test a single value against a specific format.
    static bool matches_format(const std::string& value, const std::string& format);

    // All supported formats in priority order.
    static const std::vector<std::string>& format_priority();
};

} // namespace autoschema
```

```cpp
// src/analysis/string_format_detector.cpp
#include "analysis/string_format_detector.h"
#include <nlohmann/json.hpp>
#include <regex>
#include <set>

namespace autoschema {

namespace {

// Compiled regex patterns (lazily initialized via static locals).
const std::regex& uuid_regex() {
    static const std::regex r(
        "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$");
    return r;
}

const std::regex& email_regex() {
    static const std::regex r(
        "^[a-zA-Z0-9._%+\\-]+@[a-zA-Z0-9.\\-]+\\.[a-zA-Z]{2,}$");
    return r;
}

const std::regex& ipv4_regex() {
    static const std::regex r(
        "^((25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\\.){3}(25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)$");
    return r;
}

const std::regex& ipv6_regex() {
    static const std::regex r(
        "^([0-9a-fA-F]{1,4}:){7}[0-9a-fA-F]{1,4}$");
    return r;
}

const std::regex& datetime_regex() {
    static const std::regex r(
        "^\\d{4}-\\d{2}-\\d{2}[T ]\\d{2}:\\d{2}:\\d{2}(\\.\\d+)?(Z|[+\\-]\\d{2}:\\d{2})?$");
    return r;
}

const std::regex& date_regex() {
    static const std::regex r("^\\d{4}-\\d{2}-\\d{2}$");
    return r;
}

const std::regex& time_regex() {
    static const std::regex r(
        "^\\d{2}:\\d{2}:\\d{2}(\\.\\d+)?(Z|[+\\-]\\d{2}:\\d{2})?$");
    return r;
}

const std::regex& duration_regex() {
    static const std::regex r(
        "^P(\\d+Y)?(\\d+M)?(\\d+D)?(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?$");
    return r;
}

const std::regex& uri_regex() {
    static const std::regex r("^[a-zA-Z][a-zA-Z0-9+\\-.]*://[^\\s]+$");
    return r;
}

bool is_valid_json(const std::string& value) {
    // Must be a compound type (object or array) to count as JSON-in-string.
    // Plain strings, numbers, booleans, null are not interesting.
    if (value.empty()) return false;
    char first = value[0];
    if (first != '{' && first != '[') return false;
    return nlohmann::json::accept(value);
}

bool test_format(const std::string& value, const std::string& format) {
    if (format == "uuid") return std::regex_match(value, uuid_regex());
    if (format == "email") return std::regex_match(value, email_regex());
    if (format == "ipv4") return std::regex_match(value, ipv4_regex());
    if (format == "ipv6") return std::regex_match(value, ipv6_regex());
    if (format == "date-time") return std::regex_match(value, datetime_regex());
    if (format == "date") return std::regex_match(value, date_regex());
    if (format == "time") return std::regex_match(value, time_regex());
    if (format == "duration") return std::regex_match(value, duration_regex());
    if (format == "uri") return std::regex_match(value, uri_regex());
    if (format == "json") return is_valid_json(value);
    return false;
}

} // anonymous namespace

const std::vector<std::string>& StringFormatDetector::format_priority() {
    static const std::vector<std::string> formats = {
        "uuid", "email", "ipv4", "ipv6", "date-time",
        "date", "time", "duration", "uri", "json"
    };
    return formats;
}

bool StringFormatDetector::matches_format(const std::string& value,
                                           const std::string& format) {
    return test_format(value, format);
}

std::string StringFormatDetector::detect(const std::vector<std::string>& values) {
    if (values.empty()) return "";

    // Initialize candidate set with all formats
    std::set<std::string> candidates(format_priority().begin(),
                                      format_priority().end());

    for (const auto& value : values) {
        std::set<std::string> still_valid;
        for (const auto& format : candidates) {
            if (test_format(value, format)) {
                still_valid.insert(format);
            }
        }
        candidates = std::move(still_valid);
        if (candidates.empty()) return "";
    }

    // Return the most specific matching format (first in priority order)
    for (const auto& format : format_priority()) {
        if (candidates.count(format)) {
            return format;
        }
    }
    return "";
}

} // namespace autoschema
```

**Step 4: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StringFormatDetector`
Expected: All 5 tests PASS.

**Step 5: Commit**

```bash
git add src/analysis/string_format_detector.h src/analysis/string_format_detector.cpp tests/analysis/string_format_detector_test.cpp tests/CMakeLists.txt CMakeLists.txt
git commit -m "feat: add StringFormatDetector with UUID and email format detection"
```

---

## Task 4: StringFormatDetector — remaining formats (IPv4, IPv6, date-time, date, time, duration, URI, JSON)

**Files:**
- Modify: `tests/analysis/string_format_detector_test.cpp`

**Step 1: Write the failing tests**

Append to `tests/analysis/string_format_detector_test.cpp`:

```cpp
TEST(StringFormatDetectorTest, DetectsIPv4) {
    std::vector<std::string> values = {"192.168.1.1", "10.0.0.255"};
    EXPECT_EQ(StringFormatDetector::detect(values), "ipv4");
}

TEST(StringFormatDetectorTest, DetectsIPv6) {
    std::vector<std::string> values = {
        "2001:0db8:85a3:0000:0000:8a2e:0370:7334",
        "fe80:0000:0000:0000:0000:0000:0000:0001"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "ipv6");
}

TEST(StringFormatDetectorTest, DetectsDateTime) {
    std::vector<std::string> values = {
        "2024-01-15T10:30:00Z",
        "2024-02-20T14:45:30+05:00"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "date-time");
}

TEST(StringFormatDetectorTest, DetectsDateTimeWithSpace) {
    std::vector<std::string> values = {
        "2024-01-15 10:30:00",
        "2024-02-20 14:45:30"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "date-time");
}

TEST(StringFormatDetectorTest, DetectsDate) {
    std::vector<std::string> values = {"2024-01-15", "2024-02-20"};
    EXPECT_EQ(StringFormatDetector::detect(values), "date");
}

TEST(StringFormatDetectorTest, DetectsTime) {
    std::vector<std::string> values = {"10:30:00", "14:45:30.123"};
    EXPECT_EQ(StringFormatDetector::detect(values), "time");
}

TEST(StringFormatDetectorTest, DetectsDuration) {
    std::vector<std::string> values = {"P1Y2M3D", "PT1H30M"};
    EXPECT_EQ(StringFormatDetector::detect(values), "duration");
}

TEST(StringFormatDetectorTest, DetectsURI) {
    std::vector<std::string> values = {
        "https://example.com/path",
        "http://api.example.org/v2/users"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "uri");
}

TEST(StringFormatDetectorTest, DetectsJSON) {
    std::vector<std::string> values = {
        R"({"key": "value"})",
        R"({"nested": {"a": 1}})"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "json");
}

TEST(StringFormatDetectorTest, JSONArray) {
    std::vector<std::string> values = {
        R"([1, 2, 3])",
        R"(["a", "b"])"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "json");
}

TEST(StringFormatDetectorTest, PlainStringNotJSON) {
    // Plain string values like "hello" should not be detected as JSON
    std::vector<std::string> values = {"hello", "world"};
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, DateTimePriorityOverDate) {
    // date-time is more specific than date; a value that matches date-time
    // also matches date only if it's just the date part
    // But "2024-01-15T10:30:00Z" does NOT match date regex (has time part)
    // So this tests that when all values are date-time, we get date-time
    std::vector<std::string> values = {
        "2024-01-15T10:30:00Z",
        "2024-02-20T14:45:30Z"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "date-time");
}

TEST(StringFormatDetectorTest, EarlyElimination) {
    // First value is a UUID, second is not — no format
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000",
        "just a regular string"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, MatchesFormatSingle) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-446655440000", "uuid"));
    EXPECT_FALSE(StringFormatDetector::matches_format("not-uuid", "uuid"));
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "alice@example.com", "email"));
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "192.168.1.1", "ipv4"));
}

TEST(StringFormatDetectorTest, FormatPriorityOrder) {
    const auto& prio = StringFormatDetector::format_priority();
    ASSERT_EQ(prio.size(), 10u);
    EXPECT_EQ(prio[0], "uuid");
    EXPECT_EQ(prio[1], "email");
    EXPECT_EQ(prio[9], "json");
}

TEST(StringFormatDetectorTest, DurationRequiresP) {
    // "PT" alone is not a valid duration
    std::vector<std::string> values = {"PT"};
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, DurationWithSeconds) {
    std::vector<std::string> values = {"PT30S", "PT1H30M45.5S"};
    EXPECT_EQ(StringFormatDetector::detect(values), "duration");
}
```

**Step 2: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StringFormatDetector`
Expected: All tests PASS (implementation already handles all formats).

**Step 3: Commit**

```bash
git add tests/analysis/string_format_detector_test.cpp
git commit -m "test: add comprehensive format detection tests for all 10 formats"
```

---

## Task 5: CardinalityClassifier

**Files:**
- Create: `src/analysis/cardinality_classifier.h`
- Create: `src/analysis/cardinality_classifier.cpp`
- Create: `tests/analysis/cardinality_classifier_test.cpp`

**Step 1: Write the failing tests**

```cpp
// tests/analysis/cardinality_classifier_test.cpp
#include <gtest/gtest.h>
#include "analysis/cardinality_classifier.h"

using autoschema::CardinalityClassifier;
using autoschema::Cardinality;

TEST(CardinalityClassifierTest, EmptyValues) {
    EXPECT_EQ(CardinalityClassifier::classify({}, 0), Cardinality::empty);
}

TEST(CardinalityClassifierTest, ConstantField) {
    std::set<std::string> values = {"active"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 100), Cardinality::constant);
}

TEST(CardinalityClassifierTest, UniqueIdentifier) {
    // All values unique and cardinality == total_count
    std::set<std::string> values = {"a", "b", "c", "d", "e"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 5), Cardinality::unique);
}

TEST(CardinalityClassifierTest, Categorical) {
    // 3 unique values out of 100 records, ratio = 0.03 < 0.05, cardinality <= 50
    std::set<std::string> values = {"active", "inactive", "pending"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 100), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, Freeform) {
    // 30 unique values out of 50 records, ratio = 0.6 > 0.05
    std::set<std::string> values;
    for (int i = 0; i < 30; ++i) {
        values.insert("value_" + std::to_string(i));
    }
    EXPECT_EQ(CardinalityClassifier::classify(values, 50), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, HighCardinalityButLowRatio) {
    // 40 unique values out of 1000 records, ratio = 0.04 < 0.05, cardinality <= 50
    std::set<std::string> values;
    for (int i = 0; i < 40; ++i) {
        values.insert("cat_" + std::to_string(i));
    }
    EXPECT_EQ(CardinalityClassifier::classify(values, 1000), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, OverFiftyUniqueValues) {
    // 51 unique values => not categorical even if ratio < 0.05
    std::set<std::string> values;
    for (int i = 0; i < 51; ++i) {
        values.insert("val_" + std::to_string(i));
    }
    EXPECT_EQ(CardinalityClassifier::classify(values, 5000), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesSmallDataset) {
    // 2 unique values out of 4 records, ratio = 0.5 > 0.05 => freeform
    std::set<std::string> values = {"yes", "no"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 4), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesMediumDataset) {
    // 2 unique values out of 100 records, ratio = 0.02 < 0.05 => categorical
    std::set<std::string> values = {"yes", "no"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 100), Cardinality::categorical);
}
```

**Step 2: Run test to verify it fails**

Add to `tests/CMakeLists.txt`:
```
    analysis/cardinality_classifier_test.cpp
```

Add to root `CMakeLists.txt` library sources:
```
    src/analysis/cardinality_classifier.cpp
```

Run: `cmake --build build 2>&1 | tail -20`
Expected: FAIL — files don't exist yet.

**Step 3: Write the implementation**

```cpp
// src/analysis/cardinality_classifier.h
#pragma once

#include <set>
#include <string>
#include <cstddef>

namespace autoschema {

enum class Cardinality {
    empty,        // no values
    constant,     // exactly 1 unique value
    categorical,  // low cardinality, enum-like
    unique,       // every value is unique (likely an identifier)
    freeform      // high cardinality, free-form string
};

class CardinalityClassifier {
public:
    // Classify a string field based on its unique values and total count.
    // values: the set of unique string values observed
    // total_count: total number of non-null string observations
    static Cardinality classify(const std::set<std::string>& values,
                                 size_t total_count);
};

} // namespace autoschema
```

```cpp
// src/analysis/cardinality_classifier.cpp
#include "analysis/cardinality_classifier.h"

namespace autoschema {

Cardinality CardinalityClassifier::classify(const std::set<std::string>& values,
                                             size_t total_count) {
    size_t cardinality = values.size();

    if (cardinality == 0) return Cardinality::empty;
    if (cardinality == 1) return Cardinality::constant;
    if (total_count > 0 && cardinality == total_count) return Cardinality::unique;

    if (total_count > 0) {
        double ratio = static_cast<double>(cardinality) / static_cast<double>(total_count);
        if (cardinality <= 50 && ratio < 0.05) {
            return Cardinality::categorical;
        }
    }

    return Cardinality::freeform;
}

} // namespace autoschema
```

**Step 4: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R CardinalityClassifier`
Expected: All 9 tests PASS.

**Step 5: Commit**

```bash
git add src/analysis/cardinality_classifier.h src/analysis/cardinality_classifier.cpp tests/analysis/cardinality_classifier_test.cpp tests/CMakeLists.txt CMakeLists.txt
git commit -m "feat: add CardinalityClassifier for string field categorization"
```

---

## Task 6: StatisticsComputer — scaffold and presence rate

**Files:**
- Create: `src/analysis/statistics.h`
- Create: `src/analysis/statistics.cpp`
- Create: `tests/analysis/statistics_test.cpp`

**Step 1: Write the failing tests**

```cpp
// tests/analysis/statistics_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include <nlohmann/json.hpp>

using autoschema::StatisticsComputer;
using autoschema::TypeRegistry;
using autoschema::RegisteredType;
using autoschema::ObjectObservation;
using autoschema::ContextPath;
using autoschema::FieldDescriptor;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

TEST(StatisticsComputerTest, EmptyRegistry) {
    TypeRegistry reg;
    StatisticsComputer sc;
    int rc = sc.compute(reg);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(reg.size(), 0u);
}

TEST(StatisticsComputerTest, PresenceRate_AllPresent) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"name", "age"};
    rt.objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}})
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd_name = reg.at(0).field_descriptors.at("name");
    EXPECT_DOUBLE_EQ(fd_name.presence, 1.0);
    EXPECT_EQ(fd_name.count, 2u);

    const auto& fd_age = reg.at(0).field_descriptors.at("age");
    EXPECT_DOUBLE_EQ(fd_age.presence, 1.0);
    EXPECT_EQ(fd_age.count, 2u);
}

TEST(StatisticsComputerTest, PresenceRate_OptionalField) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"name", "phone"};
    rt.objects = {
        make_obs({"name", "phone"}, {{"name", "Alice"}, {"phone", "+1-555"}}),
        make_obs({"name"}, {{"name", "Bob"}}),
        make_obs({"name"}, {{"name", "Carol"}}),
        make_obs({"name", "phone"}, {{"name", "Dave"}, {"phone", "+1-666"}})
    };
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    EXPECT_DOUBLE_EQ(reg.at(0).field_descriptors.at("name").presence, 1.0);
    EXPECT_DOUBLE_EQ(reg.at(0).field_descriptors.at("phone").presence, 0.5);
}

TEST(StatisticsComputerTest, NullValuesNotCounted) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"name"};
    rt.objects = {
        make_obs({"name"}, {{"name", "Alice"}}),
        make_obs({"name"}, {{"name", nullptr}})
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    // Presence is 1.0 (field present in both), but count is 1 (only non-null)
    EXPECT_DOUBLE_EQ(reg.at(0).field_descriptors.at("name").presence, 1.0);
    EXPECT_EQ(reg.at(0).field_descriptors.at("name").count, 1u);
}
```

**Step 2: Run test to verify it fails**

Add to `tests/CMakeLists.txt`:
```
    analysis/statistics_test.cpp
```

Add to root `CMakeLists.txt` library sources:
```
    src/analysis/statistics.cpp
```

Run: `cmake --build build 2>&1 | tail -20`
Expected: FAIL — files don't exist.

**Step 3: Write the implementation**

```cpp
// src/analysis/statistics.h
#pragma once

#include "analysis/type_registry.h"

namespace autoschema {

// Pass 4 driver: computes per-type, per-field statistics.
// Enriches the TypeRegistry with FieldDescriptors on each RegisteredType.
class StatisticsComputer {
public:
    StatisticsComputer() = default;

    // Compute statistics for all types in the registry.
    // Populates field_descriptors on each RegisteredType.
    // Returns 0 on success.
    int compute(TypeRegistry& registry);

    // Configuration
    void set_sample_count(size_t n) { sample_count_ = n; }
    size_t sample_count() const { return sample_count_; }

private:
    void compute_field_stats(RegisteredType& type, const std::string& field_name);

    size_t sample_count_ = 10;
};

} // namespace autoschema
```

```cpp
// src/analysis/statistics.cpp
#include "analysis/statistics.h"
#include "analysis/string_format_detector.h"
#include "analysis/cardinality_classifier.h"
#include <nlohmann/json.hpp>
#include <set>
#include <map>
#include <cmath>
#include <algorithm>

using json = nlohmann::json;

namespace autoschema {

int StatisticsComputer::compute(TypeRegistry& registry) {
    for (size_t i = 0; i < registry.size(); ++i) {
        auto& type = registry.at_mut(i);
        for (const auto& field_name : type.field_union) {
            compute_field_stats(type, field_name);
        }
    }
    return 0;
}

void StatisticsComputer::compute_field_stats(RegisteredType& type,
                                              const std::string& field_name) {
    FieldDescriptor fd;

    // Count presence and collect values by JSON type
    size_t present_count = 0;
    size_t null_count = 0;
    size_t string_count = 0;
    size_t number_count = 0;
    size_t boolean_count = 0;
    size_t array_count = 0;
    size_t object_count = 0;

    for (const auto& obs : type.objects) {
        if (obs.field_names.count(field_name) == 0) continue;
        present_count++;

        auto vit = obs.field_values.find(field_name);
        if (vit == obs.field_values.end()) continue;

        const auto& val = vit->second;
        if (val.is_null()) { null_count++; }
        else if (val.is_string()) { string_count++; }
        else if (val.is_number()) { number_count++; }
        else if (val.is_boolean()) { boolean_count++; }
        else if (val.is_array()) { array_count++; }
        else if (val.is_object()) { object_count++; }
    }

    fd.presence = type.count > 0
        ? static_cast<double>(present_count) / static_cast<double>(type.count)
        : 0.0;
    fd.count = present_count - null_count;  // non-null observations

    // Determine type(s)
    size_t non_null = fd.count;
    std::vector<std::pair<std::string, size_t>> type_counts;
    if (string_count > 0) type_counts.push_back({"string", string_count});
    if (number_count > 0) type_counts.push_back({"number", number_count});
    if (boolean_count > 0) type_counts.push_back({"boolean", boolean_count});
    if (array_count > 0) type_counts.push_back({"array", array_count});
    if (object_count > 0) type_counts.push_back({"object", object_count});
    if (null_count > 0) type_counts.push_back({"null", null_count});

    if (type_counts.size() <= 1 && null_count == 0) {
        fd.is_uniform_type = true;
        if (type_counts.empty()) {
            fd.uniform_type.is_primitive = true;
            fd.uniform_type.primitive_name = "null";
        } else {
            fd.uniform_type.is_primitive = true;
            fd.uniform_type.primitive_name = type_counts[0].first;
            // Check if type_ref should be an integer type index
            if (type_counts[0].first == "object") {
                auto ref_it = type.field_type_refs.find(field_name);
                if (ref_it != type.field_type_refs.end()) {
                    fd.uniform_type.is_primitive = false;
                    fd.uniform_type.type_index = ref_it->second;
                }
            }
        }
    } else if (type_counts.size() == 1 && null_count > 0) {
        // One type + null => mixed types
        fd.is_uniform_type = false;
        size_t total_with_null = non_null + null_count;
        TypeFrequency tf;
        tf.type_ref.is_primitive = true;
        tf.type_ref.primitive_name = type_counts[0].first;
        if (type_counts[0].first == "object") {
            auto ref_it = type.field_type_refs.find(field_name);
            if (ref_it != type.field_type_refs.end()) {
                tf.type_ref.is_primitive = false;
                tf.type_ref.type_index = ref_it->second;
            }
        }
        tf.frequency = total_with_null > 0
            ? static_cast<double>(non_null) / static_cast<double>(total_with_null)
            : 0.0;
        fd.mixed_types.push_back(tf);

        TypeFrequency tf_null;
        tf_null.type_ref.is_primitive = true;
        tf_null.type_ref.primitive_name = "null";
        tf_null.frequency = total_with_null > 0
            ? static_cast<double>(null_count) / static_cast<double>(total_with_null)
            : 0.0;
        fd.mixed_types.push_back(tf_null);
    } else if (type_counts.size() > 1) {
        fd.is_uniform_type = false;
        size_t total = non_null + null_count;
        for (const auto& [tname, tcount] : type_counts) {
            TypeFrequency tf;
            tf.type_ref.is_primitive = true;
            tf.type_ref.primitive_name = tname;
            tf.frequency = total > 0
                ? static_cast<double>(tcount) / static_cast<double>(total)
                : 0.0;
            fd.mixed_types.push_back(tf);
        }
    }

    // String stats
    if (string_count > 0) {
        fd.has_string_stats = true;
        std::set<std::string> unique_strings;
        std::vector<std::string> all_strings;
        size_t min_len = SIZE_MAX;
        size_t max_len = 0;

        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_string()) continue;
            const std::string& s = vit->second.get_ref<const std::string&>();
            all_strings.push_back(s);
            unique_strings.insert(s);
            if (s.size() < min_len) min_len = s.size();
            if (s.size() > max_len) max_len = s.size();
        }

        fd.unique_values = unique_strings.size();
        fd.min_length = min_len == SIZE_MAX ? 0 : min_len;
        fd.max_length = max_len;

        // Format detection
        fd.format = StringFormatDetector::detect(all_strings);

        // Cardinality classification
        Cardinality card = CardinalityClassifier::classify(unique_strings, string_count);
        if (card == Cardinality::constant || card == Cardinality::categorical) {
            // Compute value distribution
            std::map<std::string, size_t> counts;
            for (const auto& s : all_strings) {
                counts[s]++;
            }
            for (const auto& [val, cnt] : counts) {
                fd.value_distribution[val] =
                    static_cast<double>(cnt) / static_cast<double>(string_count);
            }
        }

        // Sample values (up to sample_count_ unique values)
        size_t samples_to_take = std::min(unique_strings.size(), sample_count_);
        auto it = unique_strings.begin();
        for (size_t i = 0; i < samples_to_take; ++i, ++it) {
            fd.sample_values.push_back(*it);
        }
    }

    // Number stats
    if (number_count > 0) {
        fd.has_number_stats = true;
        double nmin = std::numeric_limits<double>::infinity();
        double nmax = -std::numeric_limits<double>::infinity();
        double nsum = 0.0;
        bool all_int = true;
        std::set<double> unique_nums;

        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_number()) continue;
            double v = vit->second.get<double>();
            if (v < nmin) nmin = v;
            if (v > nmax) nmax = v;
            nsum += v;
            unique_nums.insert(v);
            if (std::floor(v) != v) all_int = false;
        }

        fd.num_min = nmin;
        fd.num_max = nmax;
        fd.num_mean = number_count > 0 ? nsum / static_cast<double>(number_count) : 0.0;
        fd.is_integer = all_int;
        fd.num_unique_values = unique_nums.size();
    }

    // Boolean stats
    if (boolean_count > 0) {
        fd.has_boolean_stats = true;
        size_t true_count = 0;
        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_boolean()) continue;
            if (vit->second.get<bool>()) true_count++;
        }
        fd.true_rate = boolean_count > 0
            ? static_cast<double>(true_count) / static_cast<double>(boolean_count)
            : 0.0;
    }

    // Array stats
    if (array_count > 0) {
        fd.has_array_stats = true;
        size_t lmin = SIZE_MAX;
        size_t lmax = 0;
        size_t lsum = 0;

        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_array()) continue;
            size_t len = vit->second.size();
            if (len < lmin) lmin = len;
            if (len > lmax) lmax = len;
            lsum += len;
        }

        fd.length_min = lmin == SIZE_MAX ? 0 : lmin;
        fd.length_max = lmax;
        fd.length_mean = array_count > 0
            ? static_cast<double>(lsum) / static_cast<double>(array_count)
            : 0.0;

        // Determine element types
        std::map<std::string, size_t> elem_type_counts;
        size_t total_elements = 0;
        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_array()) continue;
            for (const auto& elem : vit->second) {
                total_elements++;
                if (elem.is_string()) elem_type_counts["string"]++;
                else if (elem.is_number()) elem_type_counts["number"]++;
                else if (elem.is_boolean()) elem_type_counts["boolean"]++;
                else if (elem.is_null()) elem_type_counts["null"]++;
                else if (elem.is_object()) elem_type_counts["object"]++;
                else if (elem.is_array()) elem_type_counts["array"]++;
            }
        }

        if (elem_type_counts.size() == 1) {
            fd.has_uniform_element_type = true;
            fd.uniform_element_type.is_primitive = true;
            fd.uniform_element_type.primitive_name = elem_type_counts.begin()->first;
            // If objects, check field_type_refs for array element type
            // (This is handled when field_type_refs includes array element refs)
        } else if (elem_type_counts.size() > 1) {
            fd.has_uniform_element_type = false;
            for (const auto& [tname, tcount] : elem_type_counts) {
                TypeFrequency tf;
                tf.type_ref.is_primitive = true;
                tf.type_ref.primitive_name = tname;
                tf.frequency = total_elements > 0
                    ? static_cast<double>(tcount) / static_cast<double>(total_elements)
                    : 0.0;
                fd.mixed_element_types.push_back(tf);
            }
        }
    }

    // Also handle the "number" -> "integer" refinement for uniform type
    if (fd.is_uniform_type && fd.has_number_stats && fd.is_integer) {
        fd.uniform_type.primitive_name = "integer";
    }

    type.field_descriptors[field_name] = std::move(fd);
}

} // namespace autoschema
```

**Step 4: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputer`
Expected: All 4 tests PASS.

**Step 5: Commit**

```bash
git add src/analysis/statistics.h src/analysis/statistics.cpp tests/analysis/statistics_test.cpp tests/CMakeLists.txt CMakeLists.txt
git commit -m "feat: add StatisticsComputer scaffold with presence rate computation"
```

---

## Task 7: StatisticsComputer — string statistics tests

**Files:**
- Modify: `tests/analysis/statistics_test.cpp`

**Step 1: Write the failing tests**

Append to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, StringStats_Basic) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"name"};
    rt.objects = {
        make_obs({"name"}, {{"name", "Alice"}}),
        make_obs({"name"}, {{"name", "Bob"}}),
        make_obs({"name"}, {{"name", "Carol"}})
    };
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("name");
    EXPECT_TRUE(fd.has_string_stats);
    EXPECT_EQ(fd.unique_values, 3u);
    EXPECT_EQ(fd.min_length, 3u);  // "Bob"
    EXPECT_EQ(fd.max_length, 5u);  // "Alice" or "Carol"
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_EQ(fd.uniform_type.primitive_name, "string");
}

TEST(StatisticsComputerTest, StringStats_FormatDetection) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"email"};
    rt.objects = {
        make_obs({"email"}, {{"email", "alice@example.com"}}),
        make_obs({"email"}, {{"email", "bob@example.com"}})
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("email");
    EXPECT_EQ(fd.format, "email");
}

TEST(StatisticsComputerTest, StringStats_Categorical) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"status"};
    // 100 objects: 60 active, 30 inactive, 10 pending
    for (int i = 0; i < 60; ++i)
        rt.objects.push_back(make_obs({"status"}, {{"status", "active"}}));
    for (int i = 0; i < 30; ++i)
        rt.objects.push_back(make_obs({"status"}, {{"status", "inactive"}}));
    for (int i = 0; i < 10; ++i)
        rt.objects.push_back(make_obs({"status"}, {{"status", "pending"}}));
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("status");
    EXPECT_EQ(fd.unique_values, 3u);
    // Categorical: 3 unique values in 100 records, ratio = 0.03 < 0.05
    EXPECT_FALSE(fd.value_distribution.empty());
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("active"), 0.6);
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("inactive"), 0.3);
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("pending"), 0.1);
}

TEST(StatisticsComputerTest, StringStats_SampleValues) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"id"};
    for (int i = 0; i < 20; ++i) {
        std::string id = "id_" + std::to_string(i);
        rt.objects.push_back(make_obs({"id"}, {{"id", id}}));
    }
    rt.count = 20;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    sc.set_sample_count(5);
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("id");
    EXPECT_EQ(fd.sample_values.size(), 5u);
    // Freeform: 20 unique values, no value_distribution
    EXPECT_TRUE(fd.value_distribution.empty());
}

TEST(StatisticsComputerTest, StringStats_Constant) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"type"};
    rt.objects = {
        make_obs({"type"}, {{"type", "user"}}),
        make_obs({"type"}, {{"type", "user"}}),
        make_obs({"type"}, {{"type", "user"}})
    };
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("type");
    EXPECT_EQ(fd.unique_values, 1u);
    EXPECT_FALSE(fd.value_distribution.empty());
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("user"), 1.0);
}
```

**Step 2: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputer`
Expected: All tests PASS.

**Step 3: Commit**

```bash
git add tests/analysis/statistics_test.cpp
git commit -m "test: add string statistics tests (format, cardinality, samples)"
```

---

## Task 8: StatisticsComputer — number, boolean, and type detection tests

**Files:**
- Modify: `tests/analysis/statistics_test.cpp`

**Step 1: Write the tests**

Append to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, NumberStats_Integer) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"age"};
    rt.objects = {
        make_obs({"age"}, {{"age", 30}}),
        make_obs({"age"}, {{"age", 25}}),
        make_obs({"age"}, {{"age", 35}})
    };
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("age");
    EXPECT_TRUE(fd.has_number_stats);
    EXPECT_DOUBLE_EQ(fd.num_min, 25.0);
    EXPECT_DOUBLE_EQ(fd.num_max, 35.0);
    EXPECT_DOUBLE_EQ(fd.num_mean, 30.0);
    EXPECT_TRUE(fd.is_integer);
    EXPECT_EQ(fd.num_unique_values, 3u);
    // Since all integers, uniform type should be "integer"
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_EQ(fd.uniform_type.primitive_name, "integer");
}

TEST(StatisticsComputerTest, NumberStats_Float) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"score"};
    rt.objects = {
        make_obs({"score"}, {{"score", 1.5}}),
        make_obs({"score"}, {{"score", 2.5}}),
        make_obs({"score"}, {{"score", 3.0}})
    };
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("score");
    EXPECT_TRUE(fd.has_number_stats);
    EXPECT_DOUBLE_EQ(fd.num_min, 1.5);
    EXPECT_DOUBLE_EQ(fd.num_max, 3.0);
    EXPECT_FALSE(fd.is_integer);
    EXPECT_EQ(fd.uniform_type.primitive_name, "number");
}

TEST(StatisticsComputerTest, BooleanStats) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"active"};
    rt.objects = {
        make_obs({"active"}, {{"active", true}}),
        make_obs({"active"}, {{"active", true}}),
        make_obs({"active"}, {{"active", false}}),
        make_obs({"active"}, {{"active", true}})
    };
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("active");
    EXPECT_TRUE(fd.has_boolean_stats);
    EXPECT_DOUBLE_EQ(fd.true_rate, 0.75);
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_EQ(fd.uniform_type.primitive_name, "boolean");
}

TEST(StatisticsComputerTest, MixedTypes_StringAndNull) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"nickname"};
    rt.objects = {
        make_obs({"nickname"}, {{"nickname", "Al"}}),
        make_obs({"nickname"}, {{"nickname", nullptr}}),
        make_obs({"nickname"}, {{"nickname", "Bob"}})
    };
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("nickname");
    EXPECT_FALSE(fd.is_uniform_type);
    ASSERT_EQ(fd.mixed_types.size(), 2u);
    // First should be string, second null (by construction in the code)
    EXPECT_EQ(fd.mixed_types[0].type_ref.primitive_name, "string");
    EXPECT_NEAR(fd.mixed_types[0].frequency, 2.0 / 3.0, 0.001);
    EXPECT_EQ(fd.mixed_types[1].type_ref.primitive_name, "null");
    EXPECT_NEAR(fd.mixed_types[1].frequency, 1.0 / 3.0, 0.001);
    // String stats should still be populated
    EXPECT_TRUE(fd.has_string_stats);
    EXPECT_EQ(fd.unique_values, 2u);
}

TEST(StatisticsComputerTest, MixedTypes_StringAndNumber) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"value"};
    rt.objects = {
        make_obs({"value"}, {{"value", "text"}}),
        make_obs({"value"}, {{"value", 42}})
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("value");
    EXPECT_FALSE(fd.is_uniform_type);
    ASSERT_EQ(fd.mixed_types.size(), 2u);
    // Both string and number stats populated
    EXPECT_TRUE(fd.has_string_stats);
    EXPECT_TRUE(fd.has_number_stats);
}

TEST(StatisticsComputerTest, ObjectFieldWithTypeRef) {
    TypeRegistry reg;

    // Type 0: parent with an "address" field pointing to type 1
    RegisteredType parent;
    parent.field_union = {"name", "address"};
    parent.objects = {
        make_obs({"name", "address"}, {
            {"name", "Alice"},
            {"address", json::object({{"street", "123 Main"}, {"city", "NY"}})}
        })
    };
    parent.count = 1;
    parent.field_type_refs["address"] = 1;
    reg.add_type(std::move(parent));

    // Type 1: address
    RegisteredType addr;
    addr.field_union = {"street", "city"};
    addr.objects = {
        make_obs({"street", "city"}, {{"street", "123 Main"}, {"city", "NY"}})
    };
    addr.count = 1;
    reg.add_type(std::move(addr));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("address");
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_FALSE(fd.uniform_type.is_primitive);
    EXPECT_EQ(fd.uniform_type.type_index, 1u);
}
```

**Step 2: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputer`
Expected: All tests PASS.

**Step 3: Commit**

```bash
git add tests/analysis/statistics_test.cpp
git commit -m "test: add number, boolean, mixed-type, and object ref statistics tests"
```

---

## Task 9: StatisticsComputer — array statistics tests

**Files:**
- Modify: `tests/analysis/statistics_test.cpp`

**Step 1: Write the tests**

Append to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, ArrayStats_LengthStats) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"tags"};
    rt.objects = {
        make_obs({"tags"}, {{"tags", json::array({"a", "b"})}}),
        make_obs({"tags"}, {{"tags", json::array({"c", "d", "e"})}}),
        make_obs({"tags"}, {{"tags", json::array({"f"})}})
    };
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("tags");
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_EQ(fd.length_min, 1u);
    EXPECT_EQ(fd.length_max, 3u);
    EXPECT_DOUBLE_EQ(fd.length_mean, 2.0);
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_EQ(fd.uniform_element_type.primitive_name, "string");
}

TEST(StatisticsComputerTest, ArrayStats_MixedElementTypes) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"data"};
    rt.objects = {
        make_obs({"data"}, {{"data", json::array({1, "two", true})}})
    };
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("data");
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_FALSE(fd.has_uniform_element_type);
    EXPECT_EQ(fd.mixed_element_types.size(), 3u);  // number, string, boolean
}

TEST(StatisticsComputerTest, ArrayStats_EmptyArrays) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"items"};
    rt.objects = {
        make_obs({"items"}, {{"items", json::array()}}),
        make_obs({"items"}, {{"items", json::array()}})
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("items");
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_EQ(fd.length_min, 0u);
    EXPECT_EQ(fd.length_max, 0u);
    EXPECT_DOUBLE_EQ(fd.length_mean, 0.0);
}

TEST(StatisticsComputerTest, ArrayStats_NumberElements) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"scores"};
    rt.objects = {
        make_obs({"scores"}, {{"scores", json::array({95, 87, 92})}}),
        make_obs({"scores"}, {{"scores", json::array({78, 88})}})
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("scores");
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_EQ(fd.uniform_element_type.primitive_name, "number");
    EXPECT_EQ(fd.length_min, 2u);
    EXPECT_EQ(fd.length_max, 3u);
    EXPECT_DOUBLE_EQ(fd.length_mean, 2.5);
}
```

**Step 2: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputer`
Expected: All tests PASS.

**Step 3: Commit**

```bash
git add tests/analysis/statistics_test.cpp
git commit -m "test: add array statistics tests (length, element types, empty arrays)"
```

---

## Task 10: Integration test — design doc example

**Files:**
- Create: `tests/analysis/statistics_integration_test.cpp`

**Step 1: Write the test**

```cpp
// tests/analysis/statistics_integration_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "parser/json_parser.h"
#include "parser/input_reader.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <string>

using namespace autoschema;
using json = nlohmann::json;

TEST(StatisticsIntegrationTest, DesignDocExample) {
    // Read the design doc example
    std::string content, error;
    ASSERT_EQ(read_file(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
                         content, error), 0) << error;

    ParseResult result;
    ASSERT_EQ(parse_json(content, result, error), 0) << error;
    ASSERT_EQ(result.records.size(), 4u);

    // Pass 1: Collect
    Collector collector;
    ASSERT_EQ(collector.collect(result.records), 0);

    // Pass 2: Variant detection
    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refinement
    Refiner refiner;
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    // Pass 4: Statistics
    TypeRegistry& reg = const_cast<TypeRegistry&>(refiner.registry());
    StatisticsComputer sc;
    ASSERT_EQ(sc.compute(reg), 0);

    // Should have 2 types (user and org)
    ASSERT_EQ(reg.size(), 2u);

    // Find user and org types by discriminator
    size_t user_idx = SIZE_MAX;
    size_t org_idx = SIZE_MAX;
    for (size_t i = 0; i < reg.size(); ++i) {
        if (reg.at(i).discriminator.has_value()) {
            if (reg.at(i).discriminator->value == "user") user_idx = i;
            if (reg.at(i).discriminator->value == "org") org_idx = i;
        }
    }
    ASSERT_NE(user_idx, SIZE_MAX);
    ASSERT_NE(org_idx, SIZE_MAX);

    // User type checks
    const auto& user = reg.at(user_idx);
    EXPECT_EQ(user.count, 2u);

    // email field should have format "email"
    ASSERT_TRUE(user.field_descriptors.count("email"));
    EXPECT_EQ(user.field_descriptors.at("email").format, "email");
    EXPECT_DOUBLE_EQ(user.field_descriptors.at("email").presence, 1.0);

    // age field should be integer with correct stats
    ASSERT_TRUE(user.field_descriptors.count("age"));
    const auto& age_fd = user.field_descriptors.at("age");
    EXPECT_TRUE(age_fd.has_number_stats);
    EXPECT_TRUE(age_fd.is_integer);
    EXPECT_DOUBLE_EQ(age_fd.num_min, 25.0);
    EXPECT_DOUBLE_EQ(age_fd.num_max, 30.0);
    EXPECT_DOUBLE_EQ(age_fd.num_mean, 27.5);
    EXPECT_TRUE(age_fd.is_uniform_type);
    EXPECT_EQ(age_fd.uniform_type.primitive_name, "integer");

    // phone field: present in 1 of 2 users
    ASSERT_TRUE(user.field_descriptors.count("phone"));
    EXPECT_DOUBLE_EQ(user.field_descriptors.at("phone").presence, 0.5);

    // type field: constant "user"
    ASSERT_TRUE(user.field_descriptors.count("type"));
    EXPECT_EQ(user.field_descriptors.at("type").unique_values, 1u);

    // Org type checks
    const auto& org = reg.at(org_idx);
    EXPECT_EQ(org.count, 2u);

    // employee_count should be integer
    ASSERT_TRUE(org.field_descriptors.count("employee_count"));
    const auto& ec_fd = org.field_descriptors.at("employee_count");
    EXPECT_TRUE(ec_fd.has_number_stats);
    EXPECT_TRUE(ec_fd.is_integer);
    EXPECT_DOUBLE_EQ(ec_fd.num_min, 50.0);
    EXPECT_DOUBLE_EQ(ec_fd.num_max, 500.0);
    EXPECT_DOUBLE_EQ(ec_fd.num_mean, 275.0);

    // tax_id should be a string
    ASSERT_TRUE(org.field_descriptors.count("tax_id"));
    EXPECT_TRUE(org.field_descriptors.at("tax_id").has_string_stats);
    EXPECT_EQ(org.field_descriptors.at("tax_id").unique_values, 2u);
}

TEST(StatisticsIntegrationTest, NestedObjectWithArrays) {
    // Test nested structure with arrays
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}],"total":150.50})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}],"total":75.25})")
    };

    Collector collector;
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    TypeRegistry& reg = const_cast<TypeRegistry&>(refiner.registry());
    StatisticsComputer sc;
    ASSERT_EQ(sc.compute(reg), 0);

    // Should have 2 types: order and item
    ASSERT_EQ(reg.size(), 2u);

    // Find the order type (at root context)
    size_t order_idx = SIZE_MAX;
    for (size_t i = 0; i < reg.size(); ++i) {
        for (const auto& ctx : reg.at(i).contexts) {
            if (ctx.str() == "root") { order_idx = i; break; }
        }
    }
    ASSERT_NE(order_idx, SIZE_MAX);

    // items field should have array stats
    const auto& items_fd = reg.at(order_idx).field_descriptors.at("items");
    EXPECT_TRUE(items_fd.has_array_stats);
    EXPECT_EQ(items_fd.length_min, 1u);
    EXPECT_EQ(items_fd.length_max, 2u);
    EXPECT_DOUBLE_EQ(items_fd.length_mean, 1.5);

    // total field should be number (float)
    const auto& total_fd = reg.at(order_idx).field_descriptors.at("total");
    EXPECT_TRUE(total_fd.has_number_stats);
    EXPECT_FALSE(total_fd.is_integer);
    EXPECT_DOUBLE_EQ(total_fd.num_min, 75.25);
    EXPECT_DOUBLE_EQ(total_fd.num_max, 150.50);
}

TEST(StatisticsIntegrationTest, AllFieldTypesPresent) {
    // A record with every field type: string, number, boolean, null, array, object
    std::vector<json> records = {
        json::parse(R"({
            "name": "test",
            "score": 95,
            "active": true,
            "tags": ["a", "b"],
            "meta": {"k": "v"},
            "note": null
        })"),
        json::parse(R"({
            "name": "test2",
            "score": 88,
            "active": false,
            "tags": ["c"],
            "meta": {"k": "v2"},
            "note": "something"
        })")
    };

    Collector collector;
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    TypeRegistry& reg = const_cast<TypeRegistry&>(refiner.registry());
    StatisticsComputer sc;
    ASSERT_EQ(sc.compute(reg), 0);

    // Find root type
    size_t root_idx = SIZE_MAX;
    for (size_t i = 0; i < reg.size(); ++i) {
        for (const auto& ctx : reg.at(i).contexts) {
            if (ctx.str() == "root") { root_idx = i; break; }
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);

    const auto& rt = reg.at(root_idx);
    EXPECT_TRUE(rt.field_descriptors.at("name").has_string_stats);
    EXPECT_TRUE(rt.field_descriptors.at("score").has_number_stats);
    EXPECT_TRUE(rt.field_descriptors.at("active").has_boolean_stats);
    EXPECT_TRUE(rt.field_descriptors.at("tags").has_array_stats);

    // note: null in first record, string in second => mixed types
    const auto& note_fd = rt.field_descriptors.at("note");
    EXPECT_FALSE(note_fd.is_uniform_type);
    EXPECT_TRUE(note_fd.has_string_stats);
}
```

**Step 2: Run test to verify it fails**

Add to `tests/CMakeLists.txt`:
```
    analysis/statistics_integration_test.cpp
```

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsIntegration`
Expected: Tests should PASS if the implementation is correct; if any fail, debug and fix.

**Step 3: Commit**

```bash
git add tests/analysis/statistics_integration_test.cpp tests/CMakeLists.txt
git commit -m "test: add Pass 4 integration tests including design doc example"
```

---

## Task 11: JSON-in-string format detection test

**Files:**
- Modify: `tests/analysis/statistics_test.cpp`

**Step 1: Write the test**

Append to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, JSONInStringDetection) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"payload"};
    rt.objects = {
        make_obs({"payload"}, {{"payload", R"({"key":"value"})"}}),
        make_obs({"payload"}, {{"payload", R"({"other":123})"}}),
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("payload");
    EXPECT_EQ(fd.format, "json");
}

TEST(StatisticsComputerTest, AllNullField) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"deleted_at"};
    rt.objects = {
        make_obs({"deleted_at"}, {{"deleted_at", nullptr}}),
        make_obs({"deleted_at"}, {{"deleted_at", nullptr}})
    };
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("deleted_at");
    EXPECT_EQ(fd.count, 0u);  // non-null count
    EXPECT_DOUBLE_EQ(fd.presence, 1.0);
    EXPECT_FALSE(fd.has_string_stats);
    EXPECT_FALSE(fd.has_number_stats);
    EXPECT_FALSE(fd.has_boolean_stats);
}

TEST(StatisticsComputerTest, MultipleTypes) {
    // Verify statistics work correctly across multiple types in the registry
    TypeRegistry reg;

    RegisteredType rt1;
    rt1.field_union = {"name"};
    rt1.objects = {make_obs({"name"}, {{"name", "Alice"}})};
    rt1.count = 1;
    reg.add_type(std::move(rt1));

    RegisteredType rt2;
    rt2.field_union = {"score"};
    rt2.objects = {make_obs({"score"}, {{"score", 100}})};
    rt2.count = 1;
    reg.add_type(std::move(rt2));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    EXPECT_TRUE(reg.at(0).field_descriptors.at("name").has_string_stats);
    EXPECT_TRUE(reg.at(1).field_descriptors.at("score").has_number_stats);
}
```

**Step 2: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputer`
Expected: All tests PASS.

**Step 3: Commit**

```bash
git add tests/analysis/statistics_test.cpp
git commit -m "test: add JSON-in-string, all-null, and multi-type statistics tests"
```

---

## Task 12: Verify full test suite and run all tests

**Step 1: Build everything and run all tests**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (174 existing + ~40 new = ~214 tests).

**Step 2: Commit if needed**

If any fixes were needed, commit them.

---

## Completion Checklist

- [ ] `FieldDescriptor` data structure defined with all stat groups
- [ ] `field_descriptors` map added to `RegisteredType`
- [ ] `StringFormatDetector` detects all 10 formats (UUID, email, IPv4, IPv6, date-time, date, time, duration, URI, JSON)
- [ ] `StringFormatDetector` uses early elimination (rejects format as soon as one value fails)
- [ ] `StringFormatDetector` returns most specific format (priority order)
- [ ] `CardinalityClassifier` classifies: empty, constant, categorical, unique, freeform
- [ ] `StatisticsComputer` computes presence rate for all fields
- [ ] `StatisticsComputer` computes string stats: unique_values, min_length, max_length, format, value_distribution, sample_values
- [ ] `StatisticsComputer` computes number stats: min, max, mean, is_integer, unique_values
- [ ] `StatisticsComputer` computes boolean stats: true_rate
- [ ] `StatisticsComputer` computes array stats: length min/max/mean, element type(s)
- [ ] `StatisticsComputer` detects uniform vs mixed types per field
- [ ] `StatisticsComputer` resolves object field type refs from `field_type_refs`
- [ ] `StatisticsComputer` refines "number" to "integer" when all values are whole numbers
- [ ] JSON-in-string detected as `format: "json"`
- [ ] Null values excluded from format/cardinality analysis but counted in presence
- [ ] Design doc example produces correct stats (email format, age min/max/mean, phone presence 0.5)
- [ ] Integration tests pass with nested structures and mixed types
- [ ] All existing tests still pass
- [ ] CMakeLists.txt updated with new source files
- [ ] tests/CMakeLists.txt updated with new test files

## File Summary

### New Files
- `src/analysis/field_descriptor.h` — FieldDescriptor, TypeRef, TypeFrequency data structures
- `src/analysis/string_format_detector.h` — StringFormatDetector class declaration
- `src/analysis/string_format_detector.cpp` — Format detection with 10 regex patterns
- `src/analysis/cardinality_classifier.h` — CardinalityClassifier and Cardinality enum
- `src/analysis/cardinality_classifier.cpp` — Cardinality classification logic
- `src/analysis/statistics.h` — StatisticsComputer class declaration
- `src/analysis/statistics.cpp` — Pass 4 driver implementation
- `tests/analysis/field_descriptor_test.cpp` — FieldDescriptor unit tests
- `tests/analysis/string_format_detector_test.cpp` — Format detection unit tests
- `tests/analysis/cardinality_classifier_test.cpp` — Cardinality classification tests
- `tests/analysis/statistics_test.cpp` — StatisticsComputer unit tests
- `tests/analysis/statistics_integration_test.cpp` — Pass 4 integration tests

### Modified Files
- `src/analysis/type_registry.h` — add `#include "analysis/field_descriptor.h"` and `field_descriptors` member
- `CMakeLists.txt` — add new .cpp files to autoschema_lib
- `tests/CMakeLists.txt` — add new test files
