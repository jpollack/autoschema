# Milestone 3: Pass 1 — Recursive Data Collection Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Walk all parsed records recursively, building collection nodes at each tree location that accumulate raw observations — type counts, value sets, min/max/sum statistics, field-presence sets, and visit/null/absent counts. No classification or clustering. Pure observation.

**Architecture:** Four new components under `src/analysis/`: ContextPath (location in tree), ScalarAccumulator (scalar stats), CollectionNode (observation tree node), and Collector (Pass 1 driver). The Collector takes `std::vector<nlohmann::json>` from Milestone 2's ParseResult and produces a tree of CollectionNodes keyed by context paths.

**Tech Stack:** C++20, nlohmann/json, GoogleTest

---

## Task 1: ContextPath — Header and Tests

**Files:**
- Create: `src/analysis/context_path.h`
- Create: `tests/analysis/context_path_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header**

```cpp
// src/analysis/context_path.h
#pragma once

#include <string>
#include <vector>
#include <functional>

namespace autoschema {

// Represents a location in the data tree.
// Examples: "root", "root.orders[]", "root.orders[].line_items[].product"
class ContextPath {
public:
    ContextPath();  // creates "root"
    ContextPath child_field(const std::string& field_name) const;
    ContextPath child_element() const;  // appends "[]"

    const std::string& str() const { return path_; }

    bool operator==(const ContextPath& other) const { return path_ == other.path_; }
    bool operator!=(const ContextPath& other) const { return path_ != other.path_; }
    bool operator<(const ContextPath& other) const { return path_ < other.path_; }

    struct Hash {
        size_t operator()(const ContextPath& cp) const {
            return std::hash<std::string>{}(cp.path_);
        }
    };

private:
    explicit ContextPath(std::string path);
    std::string path_;
};

} // namespace autoschema
```

**Step 2: Write the failing tests**

```cpp
// tests/analysis/context_path_test.cpp
#include <gtest/gtest.h>
#include "analysis/context_path.h"
#include <unordered_set>

using autoschema::ContextPath;

TEST(ContextPathTest, DefaultIsRoot) {
    ContextPath cp;
    EXPECT_EQ(cp.str(), "root");
}

TEST(ContextPathTest, ChildField) {
    ContextPath root;
    auto child = root.child_field("orders");
    EXPECT_EQ(child.str(), "root.orders");
}

TEST(ContextPathTest, ChildElement) {
    ContextPath root;
    auto orders = root.child_field("orders");
    auto elem = orders.child_element();
    EXPECT_EQ(elem.str(), "root.orders[]");
}

TEST(ContextPathTest, DeeplyNested) {
    ContextPath root;
    auto path = root.child_field("orders").child_element()
                    .child_field("line_items").child_element()
                    .child_field("product");
    EXPECT_EQ(path.str(), "root.orders[].line_items[].product");
}

TEST(ContextPathTest, Equality) {
    ContextPath a;
    ContextPath b;
    EXPECT_EQ(a, b);
    EXPECT_EQ(a.child_field("x"), b.child_field("x"));
    EXPECT_NE(a.child_field("x"), a.child_field("y"));
}

TEST(ContextPathTest, Hashable) {
    std::unordered_set<ContextPath, ContextPath::Hash> set;
    ContextPath root;
    set.insert(root);
    set.insert(root.child_field("x"));
    set.insert(root.child_field("x"));  // duplicate
    EXPECT_EQ(set.size(), 2u);
}

TEST(ContextPathTest, Orderable) {
    ContextPath a;
    auto b = a.child_field("z");
    auto c = a.child_field("a");
    EXPECT_TRUE(c < b);  // "root.a" < "root.z"
}
```

**Step 3: Add test file to CMake**

Add `analysis/context_path_test.cpp` to `tests/CMakeLists.txt` in the `autoschema_tests` target.

**Step 4: Run tests to verify they fail**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build 2>&1
```
Expected: Compilation fails — `analysis/context_path.h` not found (header exists but no `.cpp`, and the test includes a header that has no implementation).

---

## Task 2: ContextPath — Implementation

**Files:**
- Create: `src/analysis/context_path.cpp`
- Modify: `CMakeLists.txt` (add to autoschema_lib)

**Step 1: Write the implementation**

```cpp
// src/analysis/context_path.cpp
#include "analysis/context_path.h"

namespace autoschema {

ContextPath::ContextPath() : path_("root") {}

ContextPath::ContextPath(std::string path) : path_(std::move(path)) {}

ContextPath ContextPath::child_field(const std::string& field_name) const {
    return ContextPath(path_ + "." + field_name);
}

ContextPath ContextPath::child_element() const {
    return ContextPath(path_ + "[]");
}

} // namespace autoschema
```

**Step 2: Add source file to CMake**

Add `src/analysis/context_path.cpp` to `autoschema_lib` in root `CMakeLists.txt`.

**Step 3: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: All context_path tests PASS. All previous tests still PASS.

**Step 4: Commit**

```bash
git add src/analysis/context_path.h src/analysis/context_path.cpp tests/analysis/context_path_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add ContextPath for tree location tracking"
```

---

## Task 3: ScalarAccumulator — Header and Tests

**Files:**
- Create: `src/analysis/scalar_accumulator.h`
- Create: `tests/analysis/scalar_accumulator_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header**

```cpp
// src/analysis/scalar_accumulator.h
#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <set>
#include <cstddef>
#include <cmath>
#include <limits>

namespace autoschema {

// Accumulates statistics for scalar values observed at a tree location.
// Tracks type counts, string values, numeric min/max/sum, integer-only flag.
class ScalarAccumulator {
public:
    ScalarAccumulator();

    // Observe a scalar JSON value. Ignores objects and arrays.
    void observe(const nlohmann::json& value);

    // Type counts
    size_t string_count() const { return string_count_; }
    size_t number_count() const { return number_count_; }
    size_t boolean_count() const { return boolean_count_; }
    size_t null_count() const { return null_count_; }
    size_t total_count() const { return string_count_ + number_count_ + boolean_count_ + null_count_; }

    // String stats
    const std::set<std::string>& string_values() const { return string_values_; }
    bool string_values_capped() const { return string_values_capped_; }

    // Numeric stats (valid only when number_count > 0)
    double numeric_min() const { return num_min_; }
    double numeric_max() const { return num_max_; }
    double numeric_sum() const { return num_sum_; }
    size_t numeric_count() const { return number_count_; }
    bool all_integers() const { return all_integers_; }

    // Boolean stats (valid only when boolean_count > 0)
    size_t true_count() const { return true_count_; }

    // Configuration
    static constexpr size_t kMaxStringValues = 10000;

private:
    size_t string_count_ = 0;
    size_t number_count_ = 0;
    size_t boolean_count_ = 0;
    size_t null_count_ = 0;

    std::set<std::string> string_values_;
    bool string_values_capped_ = false;

    double num_min_ = std::numeric_limits<double>::infinity();
    double num_max_ = -std::numeric_limits<double>::infinity();
    double num_sum_ = 0.0;
    bool all_integers_ = true;

    size_t true_count_ = 0;
};

} // namespace autoschema
```

**Step 2: Write the failing tests**

```cpp
// tests/analysis/scalar_accumulator_test.cpp
#include <gtest/gtest.h>
#include "analysis/scalar_accumulator.h"
#include <nlohmann/json.hpp>

using autoschema::ScalarAccumulator;
using json = nlohmann::json;

TEST(ScalarAccumulatorTest, DefaultEmpty) {
    ScalarAccumulator acc;
    EXPECT_EQ(acc.total_count(), 0u);
    EXPECT_EQ(acc.string_count(), 0u);
    EXPECT_EQ(acc.number_count(), 0u);
    EXPECT_EQ(acc.boolean_count(), 0u);
    EXPECT_EQ(acc.null_count(), 0u);
}

TEST(ScalarAccumulatorTest, StringValues) {
    ScalarAccumulator acc;
    acc.observe(json("hello"));
    acc.observe(json("world"));
    acc.observe(json("hello"));  // duplicate
    EXPECT_EQ(acc.string_count(), 3u);
    EXPECT_EQ(acc.string_values().size(), 2u);  // unique
    EXPECT_TRUE(acc.string_values().count("hello"));
    EXPECT_TRUE(acc.string_values().count("world"));
}

TEST(ScalarAccumulatorTest, NumericStats) {
    ScalarAccumulator acc;
    acc.observe(json(10));
    acc.observe(json(20));
    acc.observe(json(30));
    EXPECT_EQ(acc.number_count(), 3u);
    EXPECT_DOUBLE_EQ(acc.numeric_min(), 10.0);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 30.0);
    EXPECT_DOUBLE_EQ(acc.numeric_sum(), 60.0);
    EXPECT_TRUE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, NumericWithFloats) {
    ScalarAccumulator acc;
    acc.observe(json(1));
    acc.observe(json(2.5));
    EXPECT_EQ(acc.number_count(), 2u);
    EXPECT_DOUBLE_EQ(acc.numeric_min(), 1.0);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 2.5);
    EXPECT_FALSE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, BooleanStats) {
    ScalarAccumulator acc;
    acc.observe(json(true));
    acc.observe(json(true));
    acc.observe(json(false));
    EXPECT_EQ(acc.boolean_count(), 3u);
    EXPECT_EQ(acc.true_count(), 2u);
}

TEST(ScalarAccumulatorTest, NullCounting) {
    ScalarAccumulator acc;
    acc.observe(json(nullptr));
    acc.observe(json(nullptr));
    EXPECT_EQ(acc.null_count(), 2u);
    EXPECT_EQ(acc.total_count(), 2u);
}

TEST(ScalarAccumulatorTest, MixedTypes) {
    ScalarAccumulator acc;
    acc.observe(json("text"));
    acc.observe(json(42));
    acc.observe(json(true));
    acc.observe(json(nullptr));
    EXPECT_EQ(acc.string_count(), 1u);
    EXPECT_EQ(acc.number_count(), 1u);
    EXPECT_EQ(acc.boolean_count(), 1u);
    EXPECT_EQ(acc.null_count(), 1u);
    EXPECT_EQ(acc.total_count(), 4u);
}

TEST(ScalarAccumulatorTest, IgnoresObjectsAndArrays) {
    ScalarAccumulator acc;
    acc.observe(json::object({{"key", "val"}}));
    acc.observe(json::array({1, 2, 3}));
    EXPECT_EQ(acc.total_count(), 0u);
}

TEST(ScalarAccumulatorTest, StringValuesCapped) {
    ScalarAccumulator acc;
    // Observe more unique strings than the cap
    for (size_t i = 0; i < ScalarAccumulator::kMaxStringValues + 10; ++i) {
        acc.observe(json("val_" + std::to_string(i)));
    }
    EXPECT_EQ(acc.string_count(), ScalarAccumulator::kMaxStringValues + 10);
    EXPECT_EQ(acc.string_values().size(), ScalarAccumulator::kMaxStringValues);
    EXPECT_TRUE(acc.string_values_capped());
}

TEST(ScalarAccumulatorTest, NegativeNumbers) {
    ScalarAccumulator acc;
    acc.observe(json(-5));
    acc.observe(json(10));
    EXPECT_DOUBLE_EQ(acc.numeric_min(), -5.0);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 10.0);
    EXPECT_DOUBLE_EQ(acc.numeric_sum(), 5.0);
}
```

**Step 3: Add test file to CMake**

Add `analysis/scalar_accumulator_test.cpp` to `tests/CMakeLists.txt`.

**Step 4: Run tests to verify they fail**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build 2>&1
```
Expected: Compilation fails — no implementation for ScalarAccumulator methods.

---

## Task 4: ScalarAccumulator — Implementation

**Files:**
- Create: `src/analysis/scalar_accumulator.cpp`
- Modify: `CMakeLists.txt` (add to autoschema_lib)

**Step 1: Write the implementation**

```cpp
// src/analysis/scalar_accumulator.cpp
#include "analysis/scalar_accumulator.h"
#include <cmath>

namespace autoschema {

ScalarAccumulator::ScalarAccumulator() = default;

void ScalarAccumulator::observe(const nlohmann::json& value) {
    if (value.is_string()) {
        ++string_count_;
        if (!string_values_capped_) {
            string_values_.insert(value.get<std::string>());
            if (string_values_.size() >= kMaxStringValues) {
                string_values_capped_ = true;
            }
        }
    } else if (value.is_number()) {
        ++number_count_;
        double v = value.get<double>();
        if (v < num_min_) num_min_ = v;
        if (v > num_max_) num_max_ = v;
        num_sum_ += v;
        if (all_integers_ && std::floor(v) != v) {
            all_integers_ = false;
        }
    } else if (value.is_boolean()) {
        ++boolean_count_;
        if (value.get<bool>()) {
            ++true_count_;
        }
    } else if (value.is_null()) {
        ++null_count_;
    }
    // Ignore objects and arrays — they're handled structurally, not as scalars
}

} // namespace autoschema
```

**Step 2: Add source file to CMake**

Add `src/analysis/scalar_accumulator.cpp` to `autoschema_lib` in root `CMakeLists.txt`.

**Step 3: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: All scalar_accumulator tests PASS. All previous tests still PASS.

**Step 4: Commit**

```bash
git add src/analysis/scalar_accumulator.h src/analysis/scalar_accumulator.cpp tests/analysis/scalar_accumulator_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add ScalarAccumulator for scalar value statistics"
```

---

## Task 5: CollectionNode — Header and Tests

**Files:**
- Create: `src/analysis/collection_node.h`
- Create: `tests/analysis/collection_node_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header**

```cpp
// src/analysis/collection_node.h
#pragma once

#include "analysis/context_path.h"
#include "analysis/scalar_accumulator.h"
#include <nlohmann/json.hpp>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <memory>

namespace autoschema {

// An observation of a single object: its field names and raw field values.
struct ObjectObservation {
    std::set<std::string> field_names;
    std::map<std::string, nlohmann::json> field_values;
};

// Represents all observations at one tree location.
class CollectionNode {
public:
    explicit CollectionNode(ContextPath context);

    // Record that this location was visited with an object value.
    void observe_object(const nlohmann::json& obj);

    // Record that this location was visited with a scalar value.
    void observe_scalar(const nlohmann::json& value);

    // Record that this location was visited with a null value.
    void observe_null();

    // Record that this location was absent from the parent object.
    void observe_absent();

    // Record that this location was visited (called for any visit, including null/absent).
    void increment_visit();

    // Get or create a child collection node for a named field.
    CollectionNode& get_field_child(const std::string& field_name);

    // Get or create the child collection node for array elements.
    CollectionNode& get_element_child();

    // Accessors
    const ContextPath& context() const { return context_; }
    size_t visit_count() const { return visit_count_; }
    size_t null_count() const { return null_count_; }
    size_t absent_count() const { return absent_count_; }
    const std::vector<ObjectObservation>& objects() const { return objects_; }
    const ScalarAccumulator& scalars() const { return scalars_; }
    const std::map<std::string, CollectionNode>& field_children() const { return field_children_; }
    bool has_element_child() const { return element_child_ != nullptr; }
    const CollectionNode& element_child() const { return *element_child_; }
    CollectionNode& element_child_mut() { return *element_child_; }

private:
    ContextPath context_;
    size_t visit_count_ = 0;
    size_t null_count_ = 0;
    size_t absent_count_ = 0;

    std::vector<ObjectObservation> objects_;
    ScalarAccumulator scalars_;
    std::map<std::string, CollectionNode> field_children_;
    std::unique_ptr<CollectionNode> element_child_;
};

} // namespace autoschema
```

**Step 2: Write the failing tests**

```cpp
// tests/analysis/collection_node_test.cpp
#include <gtest/gtest.h>
#include "analysis/collection_node.h"
#include <nlohmann/json.hpp>

using autoschema::CollectionNode;
using autoschema::ContextPath;
using json = nlohmann::json;

TEST(CollectionNodeTest, DefaultState) {
    ContextPath root;
    CollectionNode node(root);
    EXPECT_EQ(node.context().str(), "root");
    EXPECT_EQ(node.visit_count(), 0u);
    EXPECT_EQ(node.null_count(), 0u);
    EXPECT_EQ(node.absent_count(), 0u);
    EXPECT_TRUE(node.objects().empty());
    EXPECT_EQ(node.scalars().total_count(), 0u);
    EXPECT_TRUE(node.field_children().empty());
    EXPECT_FALSE(node.has_element_child());
}

TEST(CollectionNodeTest, ObserveObject) {
    ContextPath root;
    CollectionNode node(root);
    json obj = {{"name", "Alice"}, {"age", 30}};
    node.observe_object(obj);
    ASSERT_EQ(node.objects().size(), 1u);
    EXPECT_EQ(node.objects()[0].field_names.size(), 2u);
    EXPECT_TRUE(node.objects()[0].field_names.count("name"));
    EXPECT_TRUE(node.objects()[0].field_names.count("age"));
    EXPECT_EQ(node.objects()[0].field_values.at("name"), "Alice");
    EXPECT_EQ(node.objects()[0].field_values.at("age"), 30);
}

TEST(CollectionNodeTest, ObserveScalar) {
    ContextPath root;
    CollectionNode node(root);
    node.observe_scalar(json("hello"));
    node.observe_scalar(json(42));
    EXPECT_EQ(node.scalars().string_count(), 1u);
    EXPECT_EQ(node.scalars().number_count(), 1u);
}

TEST(CollectionNodeTest, ObserveNull) {
    ContextPath root;
    CollectionNode node(root);
    node.observe_null();
    node.observe_null();
    EXPECT_EQ(node.null_count(), 2u);
}

TEST(CollectionNodeTest, ObserveAbsent) {
    ContextPath root;
    CollectionNode node(root);
    node.observe_absent();
    EXPECT_EQ(node.absent_count(), 1u);
}

TEST(CollectionNodeTest, IncrementVisit) {
    ContextPath root;
    CollectionNode node(root);
    node.increment_visit();
    node.increment_visit();
    EXPECT_EQ(node.visit_count(), 2u);
}

TEST(CollectionNodeTest, FieldChildren) {
    ContextPath root;
    CollectionNode node(root);
    auto& child = node.get_field_child("orders");
    EXPECT_EQ(child.context().str(), "root.orders");
    // Getting same child again returns the same node
    auto& child2 = node.get_field_child("orders");
    EXPECT_EQ(&child, &child2);
    EXPECT_EQ(node.field_children().size(), 1u);
}

TEST(CollectionNodeTest, ElementChild) {
    ContextPath root;
    auto orders_path = root.child_field("orders");
    CollectionNode node(orders_path);
    EXPECT_FALSE(node.has_element_child());
    auto& elem = node.get_element_child();
    EXPECT_TRUE(node.has_element_child());
    EXPECT_EQ(elem.context().str(), "root.orders[]");
    // Getting element child again returns the same node
    auto& elem2 = node.get_element_child();
    EXPECT_EQ(&elem, &elem2);
}
```

**Step 3: Add test file to CMake**

Add `analysis/collection_node_test.cpp` to `tests/CMakeLists.txt`.

**Step 4: Run tests to verify they fail**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build 2>&1
```
Expected: Linker error — CollectionNode methods not defined.

---

## Task 6: CollectionNode — Implementation

**Files:**
- Create: `src/analysis/collection_node.cpp`
- Modify: `CMakeLists.txt` (add to autoschema_lib)

**Step 1: Write the implementation**

```cpp
// src/analysis/collection_node.cpp
#include "analysis/collection_node.h"

namespace autoschema {

CollectionNode::CollectionNode(ContextPath context) : context_(std::move(context)) {}

void CollectionNode::observe_object(const nlohmann::json& obj) {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        obs.field_names.insert(key);
        obs.field_values[key] = val;
    }
    objects_.push_back(std::move(obs));
}

void CollectionNode::observe_scalar(const nlohmann::json& value) {
    scalars_.observe(value);
}

void CollectionNode::observe_null() {
    ++null_count_;
}

void CollectionNode::observe_absent() {
    ++absent_count_;
}

void CollectionNode::increment_visit() {
    ++visit_count_;
}

CollectionNode& CollectionNode::get_field_child(const std::string& field_name) {
    auto it = field_children_.find(field_name);
    if (it != field_children_.end()) {
        return it->second;
    }
    auto [inserted, _] = field_children_.emplace(
        field_name, CollectionNode(context_.child_field(field_name)));
    return inserted->second;
}

CollectionNode& CollectionNode::get_element_child() {
    if (!element_child_) {
        element_child_ = std::make_unique<CollectionNode>(context_.child_element());
    }
    return *element_child_;
}

} // namespace autoschema
```

**Step 2: Add source file to CMake**

Add `src/analysis/collection_node.cpp` to `autoschema_lib` in root `CMakeLists.txt`.

**Step 3: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: All collection_node tests PASS. All previous tests still PASS.

**Step 4: Commit**

```bash
git add src/analysis/collection_node.h src/analysis/collection_node.cpp tests/analysis/collection_node_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add CollectionNode for tree observation storage"
```

---

## Task 7: Collector — Header and Tests (flat objects)

**Files:**
- Create: `src/analysis/collector.h`
- Create: `tests/analysis/collector_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header**

```cpp
// src/analysis/collector.h
#pragma once

#include "analysis/collection_node.h"
#include <nlohmann/json.hpp>
#include <vector>

namespace autoschema {

// Pass 1 driver: walks parsed records recursively, building a tree of CollectionNodes.
class Collector {
public:
    Collector();

    // Collect observations from all records. Returns 0 on success.
    int collect(const std::vector<nlohmann::json>& records);

    // Access the root collection node after collection.
    const CollectionNode& root() const { return root_; }
    CollectionNode& root_mut() { return root_; }

private:
    void walk(const nlohmann::json& value, CollectionNode& node);
    CollectionNode root_;
};

} // namespace autoschema
```

**Step 2: Write the first batch of tests (flat objects)**

```cpp
// tests/analysis/collector_test.cpp
#include <gtest/gtest.h>
#include "analysis/collector.h"
#include <nlohmann/json.hpp>

using autoschema::Collector;
using json = nlohmann::json;

TEST(CollectorTest, EmptyRecords) {
    Collector c;
    int rc = c.collect({});
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 0u);
    EXPECT_TRUE(c.root().objects().empty());
}

TEST(CollectorTest, SingleFlatObject) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 1u);
    ASSERT_EQ(c.root().objects().size(), 1u);

    // Root should have field children for "name" and "age"
    auto& children = c.root().field_children();
    EXPECT_EQ(children.size(), 2u);
    EXPECT_TRUE(children.count("name"));
    EXPECT_TRUE(children.count("age"));

    // "name" child should have one string observation
    auto& name_node = children.at("name");
    EXPECT_EQ(name_node.visit_count(), 1u);
    EXPECT_EQ(name_node.scalars().string_count(), 1u);
    EXPECT_TRUE(name_node.scalars().string_values().count("Alice"));

    // "age" child should have one number observation
    auto& age_node = children.at("age");
    EXPECT_EQ(age_node.visit_count(), 1u);
    EXPECT_EQ(age_node.scalars().number_count(), 1u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 30.0);
}

TEST(CollectorTest, UniformFlatObjects) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}, {"age", 25}},
        {{"name", "Charlie"}, {"age", 35}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 3u);
    EXPECT_EQ(c.root().objects().size(), 3u);

    auto& name_node = c.root().field_children().at("name");
    EXPECT_EQ(name_node.visit_count(), 3u);
    EXPECT_EQ(name_node.scalars().string_count(), 3u);
    EXPECT_EQ(name_node.scalars().string_values().size(), 3u);

    auto& age_node = c.root().field_children().at("age");
    EXPECT_EQ(age_node.visit_count(), 3u);
    EXPECT_EQ(age_node.scalars().number_count(), 3u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 25.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_max(), 35.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_sum(), 90.0);
}

TEST(CollectorTest, OptionalFields) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}},
        {{"name", "Charlie"}, {"age", 35}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 3u);

    auto& age_node = c.root().field_children().at("age");
    EXPECT_EQ(age_node.visit_count(), 2u);
    EXPECT_EQ(age_node.absent_count(), 1u);
    EXPECT_EQ(age_node.scalars().number_count(), 2u);
}

TEST(CollectorTest, NullValues) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"email", nullptr}},
        {{"name", "Bob"}, {"email", "bob@example.com"}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    auto& email_node = c.root().field_children().at("email");
    EXPECT_EQ(email_node.visit_count(), 2u);
    EXPECT_EQ(email_node.null_count(), 1u);
    EXPECT_EQ(email_node.scalars().string_count(), 1u);
}

TEST(CollectorTest, ScalarRecords) {
    // Records that aren't objects — they're scalars at root
    Collector c;
    std::vector<json> records = {json(42), json("hello"), json(true)};
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 3u);
    EXPECT_EQ(c.root().scalars().number_count(), 1u);
    EXPECT_EQ(c.root().scalars().string_count(), 1u);
    EXPECT_EQ(c.root().scalars().boolean_count(), 1u);
    EXPECT_TRUE(c.root().objects().empty());
}

TEST(CollectorTest, MixedTypesAtSameLocation) {
    // A field that has different types across records
    Collector c;
    std::vector<json> records = {
        {{"value", "text"}},
        {{"value", 42}},
        {{"value", true}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    auto& val_node = c.root().field_children().at("value");
    EXPECT_EQ(val_node.scalars().string_count(), 1u);
    EXPECT_EQ(val_node.scalars().number_count(), 1u);
    EXPECT_EQ(val_node.scalars().boolean_count(), 1u);
}
```

**Step 3: Add test file to CMake**

Add `analysis/collector_test.cpp` to `tests/CMakeLists.txt`.

**Step 4: Run tests to verify they fail**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build 2>&1
```
Expected: Linker error — Collector methods not defined.

---

## Task 8: Collector — Implementation (flat objects)

**Files:**
- Create: `src/analysis/collector.cpp`
- Modify: `CMakeLists.txt` (add to autoschema_lib)

**Step 1: Write the implementation**

```cpp
// src/analysis/collector.cpp
#include "analysis/collector.h"

namespace autoschema {

Collector::Collector() : root_(ContextPath()) {}

int Collector::collect(const std::vector<nlohmann::json>& records) {
    for (const auto& record : records) {
        walk(record, root_);
    }
    return 0;
}

void Collector::walk(const nlohmann::json& value, CollectionNode& node) {
    node.increment_visit();

    if (value.is_null()) {
        node.observe_null();
        return;
    }

    if (value.is_object()) {
        node.observe_object(value);
        // Recurse into each field
        auto& field_names_in_obj = value.items();
        // Track which fields are present in this object
        std::set<std::string> present_fields;
        for (auto& [key, val] : value.items()) {
            present_fields.insert(key);
            auto& child = node.get_field_child(key);
            walk(val, child);
        }
        // Mark absent fields: any field_children that exist but weren't in this object
        for (auto& [field_name, child_node] : node.field_children()) {
            if (!present_fields.count(field_name)) {
                child_node.observe_absent();
            }
        }
        return;
    }

    if (value.is_array()) {
        auto& elem_node = node.get_element_child();
        for (const auto& elem : value) {
            walk(elem, elem_node);
        }
        return;
    }

    // Scalar (string, number, boolean)
    node.observe_scalar(value);
}

} // namespace autoschema
```

**Step 2: Add source file to CMake**

Add `src/analysis/collector.cpp` to `autoschema_lib` in root `CMakeLists.txt`.

**Step 3: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: All collector tests PASS. All previous tests still PASS.

**Step 4: Commit**

```bash
git add src/analysis/collector.h src/analysis/collector.cpp tests/analysis/collector_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add Collector (Pass 1 driver) for flat object walking"
```

---

## Task 9: Collector — Nested Objects and Arrays Tests

**Files:**
- Modify: `tests/analysis/collector_test.cpp` (add tests)

**Step 1: Add tests for nested structures**

Append to `tests/analysis/collector_test.cpp`:

```cpp
TEST(CollectorTest, NestedObjects) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"address", {{"city", "NYC"}, {"zip", "10001"}}}},
        {{"name", "Bob"}, {"address", {{"city", "LA"}, {"zip", "90001"}}}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 2u);

    // address child should be an object observation
    auto& addr_node = c.root().field_children().at("address");
    EXPECT_EQ(addr_node.visit_count(), 2u);
    EXPECT_EQ(addr_node.objects().size(), 2u);

    // address should have field children for city and zip
    auto& city_node = addr_node.field_children().at("city");
    EXPECT_EQ(city_node.scalars().string_count(), 2u);
    EXPECT_TRUE(city_node.scalars().string_values().count("NYC"));
    EXPECT_TRUE(city_node.scalars().string_values().count("LA"));

    auto& zip_node = addr_node.field_children().at("zip");
    EXPECT_EQ(zip_node.scalars().string_count(), 2u);
}

TEST(CollectorTest, ArrayOfObjects) {
    Collector c;
    std::vector<json> records = {
        {{"orders", json::array({{{"id", 1}, {"total", 100}}, {{"id", 2}, {"total", 200}}})}},
        {{"orders", json::array({{{"id", 3}, {"total", 300}}})}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    auto& orders_node = c.root().field_children().at("orders");
    EXPECT_EQ(orders_node.visit_count(), 2u);

    // Array elements accumulated into one element child
    EXPECT_TRUE(orders_node.has_element_child());
    auto& elem = orders_node.element_child();
    EXPECT_EQ(elem.context().str(), "root.orders[]");
    EXPECT_EQ(elem.visit_count(), 3u);  // 3 total array elements
    EXPECT_EQ(elem.objects().size(), 3u);

    auto& id_node = elem.field_children().at("id");
    EXPECT_EQ(id_node.scalars().number_count(), 3u);
    EXPECT_DOUBLE_EQ(id_node.scalars().numeric_min(), 1.0);
    EXPECT_DOUBLE_EQ(id_node.scalars().numeric_max(), 3.0);
}

TEST(CollectorTest, DeeplyNested) {
    Collector c;
    std::vector<json> records = {
        {{"a", json::array({
            {{"b", {{"c", json::array({
                {{"d", 1}}, {{"d", 2}}
            })}}}}
        })}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    // Verify context path: root.a[].b.c[].d
    auto& a_node = c.root().field_children().at("a");
    EXPECT_TRUE(a_node.has_element_child());
    auto& a_elem = a_node.element_child();
    EXPECT_EQ(a_elem.context().str(), "root.a[]");

    auto& b_node = a_elem.field_children().at("b");
    EXPECT_EQ(b_node.context().str(), "root.a[].b");

    auto& c_node = b_node.field_children().at("c");
    EXPECT_TRUE(c_node.has_element_child());
    auto& c_elem = c_node.element_child();
    EXPECT_EQ(c_elem.context().str(), "root.a[].b.c[]");

    auto& d_node = c_elem.field_children().at("d");
    EXPECT_EQ(d_node.context().str(), "root.a[].b.c[].d");
    EXPECT_EQ(d_node.scalars().number_count(), 2u);
    EXPECT_DOUBLE_EQ(d_node.scalars().numeric_min(), 1.0);
    EXPECT_DOUBLE_EQ(d_node.scalars().numeric_max(), 2.0);
}

TEST(CollectorTest, ArrayOfScalars) {
    Collector c;
    std::vector<json> records = {
        {{"tags", json::array({"a", "b", "c"})}},
        {{"tags", json::array({"d", "e"})}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    auto& tags_node = c.root().field_children().at("tags");
    EXPECT_TRUE(tags_node.has_element_child());
    auto& elem = tags_node.element_child();
    EXPECT_EQ(elem.scalars().string_count(), 5u);
    EXPECT_EQ(elem.scalars().string_values().size(), 5u);
}

TEST(CollectorTest, EmptyArray) {
    Collector c;
    std::vector<json> records = {
        {{"items", json::array()}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    auto& items_node = c.root().field_children().at("items");
    EXPECT_EQ(items_node.visit_count(), 1u);
    // Empty array: element child should not exist (no elements to walk)
    EXPECT_FALSE(items_node.has_element_child());
}

TEST(CollectorTest, ArrayAtRoot) {
    // A single record that IS an array (parsed from [1, 2, 3])
    Collector c;
    std::vector<json> records = {json::array({1, 2, 3})};
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 1u);
    EXPECT_TRUE(c.root().has_element_child());
    auto& elem = c.root().element_child();
    EXPECT_EQ(elem.scalars().number_count(), 3u);
}
```

**Step 2: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: All new tests PASS (the implementation from Task 8 already handles nesting and arrays).

**Step 3: Commit**

```bash
git add tests/analysis/collector_test.cpp
git commit -m "test: add nested objects and arrays tests for Collector"
```

---

## Task 10: Collector — Absent Field Tracking Across Records

**Files:**
- Modify: `tests/analysis/collector_test.cpp` (add test)

This tests a subtle behavior: when record 1 has field "x" and record 2 doesn't, the field_child for "x" should have absent_count == 1. But if record 2 also introduces a new field "y", the field_child for "y" should have absent_count == 1 (absent from record 1).

The current implementation only marks absent fields for children that already exist at the time of processing. This means a field introduced by record 2 won't get an absent_count for record 1. This is actually correct behavior for our purposes — absent_count tracks "how many times this field was absent from objects that contain sibling fields at this node." We just need to verify the behavior.

**Step 1: Add the test**

Append to `tests/analysis/collector_test.cpp`:

```cpp
TEST(CollectorTest, AbsentFieldTracking) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}, {"email", "bob@example.com"}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    // "age" is present in record 1, absent from record 2
    auto& age_node = c.root().field_children().at("age");
    EXPECT_EQ(age_node.visit_count(), 1u);
    EXPECT_EQ(age_node.absent_count(), 1u);

    // "email" is absent from record 1 (but field_child didn't exist yet when record 1 was processed)
    // So absent_count is 0 — it was only created when record 2 was processed.
    // This is acceptable: we can compute true presence rate from visit_count / parent visit_count.
    auto& email_node = c.root().field_children().at("email");
    EXPECT_EQ(email_node.visit_count(), 1u);
    EXPECT_EQ(email_node.absent_count(), 0u);

    // "name" is present in both records
    auto& name_node = c.root().field_children().at("name");
    EXPECT_EQ(name_node.visit_count(), 2u);
    EXPECT_EQ(name_node.absent_count(), 0u);
}
```

**Step 2: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: PASS. The absent tracking works as documented — it only tracks absences from objects processed after the field_child was created.

**Step 3: Commit**

```bash
git add tests/analysis/collector_test.cpp
git commit -m "test: add absent field tracking test for Collector"
```

---

## Task 11: Integration Test — Design Doc Example

**Files:**
- Create: `tests/analysis/collector_integration_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

This test uses the design doc's 4-record user/org example (already in `test_data/design_doc_example.ndjson`) and verifies the collection tree structure.

**Step 1: Write the integration test**

```cpp
// tests/analysis/collector_integration_test.cpp
#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include <nlohmann/json.hpp>

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

using autoschema::Collector;
using autoschema::ParseResult;
using json = nlohmann::json;

TEST(CollectorIntegrationTest, DesignDocExample) {
    // Read and parse the design doc example
    std::ifstream file(kTestDataDir + "/design_doc_example.ndjson");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 4u);

    // Run collector
    Collector c;
    rc = c.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Root: 4 objects
    EXPECT_EQ(c.root().visit_count(), 4u);
    EXPECT_EQ(c.root().objects().size(), 4u);

    // Root should have field children: type, id, name, email, age, phone, tax_id, employee_count
    auto& children = c.root().field_children();
    EXPECT_EQ(children.size(), 8u);

    // "type" field: present in all 4, values "user" and "org"
    auto& type_node = children.at("type");
    EXPECT_EQ(type_node.visit_count(), 4u);
    EXPECT_EQ(type_node.absent_count(), 0u);
    EXPECT_EQ(type_node.scalars().string_count(), 4u);
    EXPECT_EQ(type_node.scalars().string_values().size(), 2u);
    EXPECT_TRUE(type_node.scalars().string_values().count("user"));
    EXPECT_TRUE(type_node.scalars().string_values().count("org"));

    // "id" field: present in all 4
    auto& id_node = children.at("id");
    EXPECT_EQ(id_node.visit_count(), 4u);
    EXPECT_EQ(id_node.scalars().string_count(), 4u);

    // "name" field: present in all 4
    auto& name_node = children.at("name");
    EXPECT_EQ(name_node.visit_count(), 4u);
    EXPECT_EQ(name_node.scalars().string_count(), 4u);

    // "email" field: present in 2 users only
    auto& email_node = children.at("email");
    EXPECT_EQ(email_node.visit_count(), 2u);
    EXPECT_EQ(email_node.scalars().string_count(), 2u);

    // "age" field: present in 2 users only
    auto& age_node = children.at("age");
    EXPECT_EQ(age_node.visit_count(), 2u);
    EXPECT_EQ(age_node.scalars().number_count(), 2u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 25.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_max(), 30.0);
    EXPECT_TRUE(age_node.scalars().all_integers());

    // "phone" field: present in 1 user only
    auto& phone_node = children.at("phone");
    EXPECT_EQ(phone_node.visit_count(), 1u);
    EXPECT_EQ(phone_node.scalars().string_count(), 1u);

    // "tax_id" field: present in 2 orgs only
    auto& tax_id_node = children.at("tax_id");
    EXPECT_EQ(tax_id_node.visit_count(), 2u);
    EXPECT_EQ(tax_id_node.scalars().string_count(), 2u);

    // "employee_count" field: present in 2 orgs only
    auto& emp_node = children.at("employee_count");
    EXPECT_EQ(emp_node.visit_count(), 2u);
    EXPECT_EQ(emp_node.scalars().number_count(), 2u);
    EXPECT_DOUBLE_EQ(emp_node.scalars().numeric_min(), 50.0);
    EXPECT_DOUBLE_EQ(emp_node.scalars().numeric_max(), 500.0);
    EXPECT_TRUE(emp_node.scalars().all_integers());
}

TEST(CollectorIntegrationTest, SimpleNdjson) {
    // Use simple.ndjson: 5 records, some with optional "email" field
    std::ifstream file(kTestDataDir + "/simple.ndjson");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 5u);

    Collector c;
    rc = c.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    EXPECT_EQ(c.root().visit_count(), 5u);
    EXPECT_EQ(c.root().objects().size(), 5u);

    // "name": present in all 5
    auto& name_node = c.root().field_children().at("name");
    EXPECT_EQ(name_node.visit_count(), 5u);
    EXPECT_EQ(name_node.scalars().string_count(), 5u);

    // "email": present in 2 of 5
    auto& email_node = c.root().field_children().at("email");
    EXPECT_EQ(email_node.visit_count(), 2u);
    EXPECT_EQ(email_node.scalars().string_count(), 2u);

    // "active": present in all 5, boolean type
    auto& active_node = c.root().field_children().at("active");
    EXPECT_EQ(active_node.visit_count(), 5u);
    EXPECT_EQ(active_node.scalars().boolean_count(), 5u);
    EXPECT_EQ(active_node.scalars().true_count(), 3u);  // Alice, Charlie, Diana

    // "age": present in all 5, numeric
    auto& age_node = c.root().field_children().at("age");
    EXPECT_EQ(age_node.visit_count(), 5u);
    EXPECT_EQ(age_node.scalars().number_count(), 5u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 22.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_max(), 35.0);
}
```

**Step 2: Add test file to CMake**

Add `analysis/collector_integration_test.cpp` to `tests/CMakeLists.txt`.

**Step 3: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: All integration tests PASS.

**Step 4: Commit**

```bash
git add tests/analysis/collector_integration_test.cpp tests/CMakeLists.txt
git commit -m "test: add integration tests for Collector with real test data"
```

---

## Task 12: Test Data — Complex Nested Fixture

**Files:**
- Create: `test_data/nested_orders.json`

This fixture exercises deeply nested structures with arrays of objects.

**Step 1: Create the test data file**

```json
[
  {
    "customer": "Alice",
    "orders": [
      {
        "id": 1,
        "items": [
          {"product": "Widget", "qty": 2, "price": 9.99},
          {"product": "Gadget", "qty": 1, "price": 24.99}
        ],
        "shipping": {"city": "NYC", "zip": "10001"}
      },
      {
        "id": 2,
        "items": [
          {"product": "Widget", "qty": 5, "price": 9.99}
        ],
        "shipping": {"city": "NYC", "zip": "10001"}
      }
    ]
  },
  {
    "customer": "Bob",
    "orders": [
      {
        "id": 3,
        "items": [
          {"product": "Gizmo", "qty": 1, "price": 49.99}
        ],
        "shipping": {"city": "LA", "zip": "90001"}
      }
    ]
  }
]
```

**Step 2: Commit**

```bash
git add test_data/nested_orders.json
git commit -m "test: add nested_orders.json fixture for deep structure testing"
```

---

## Task 13: Integration Test — Deeply Nested Structure

**Files:**
- Modify: `tests/analysis/collector_integration_test.cpp` (add test)

**Step 1: Add the deeply nested test**

Append to `tests/analysis/collector_integration_test.cpp`:

```cpp
TEST(CollectorIntegrationTest, NestedOrders) {
    std::ifstream file(kTestDataDir + "/nested_orders.json");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 2u);

    Collector c;
    rc = c.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Root: 2 customer records
    EXPECT_EQ(c.root().visit_count(), 2u);
    EXPECT_EQ(c.root().objects().size(), 2u);
    EXPECT_EQ(c.root().field_children().size(), 2u);  // customer, orders

    // orders: array visited twice (once per customer)
    auto& orders_node = c.root().field_children().at("orders");
    EXPECT_EQ(orders_node.visit_count(), 2u);
    EXPECT_TRUE(orders_node.has_element_child());

    // orders[]: 3 total order objects (2 from Alice, 1 from Bob)
    auto& order_elem = orders_node.element_child();
    EXPECT_EQ(order_elem.context().str(), "root.orders[]");
    EXPECT_EQ(order_elem.visit_count(), 3u);
    EXPECT_EQ(order_elem.objects().size(), 3u);

    // orders[].items: array visited 3 times
    auto& items_node = order_elem.field_children().at("items");
    EXPECT_EQ(items_node.visit_count(), 3u);
    EXPECT_TRUE(items_node.has_element_child());

    // orders[].items[]: 4 total line items
    auto& item_elem = items_node.element_child();
    EXPECT_EQ(item_elem.context().str(), "root.orders[].items[]");
    EXPECT_EQ(item_elem.visit_count(), 4u);
    EXPECT_EQ(item_elem.objects().size(), 4u);

    // orders[].items[].price: 4 numeric values
    auto& price_node = item_elem.field_children().at("price");
    EXPECT_EQ(price_node.scalars().number_count(), 4u);
    EXPECT_DOUBLE_EQ(price_node.scalars().numeric_min(), 9.99);
    EXPECT_DOUBLE_EQ(price_node.scalars().numeric_max(), 49.99);

    // orders[].shipping: nested object
    auto& shipping_node = order_elem.field_children().at("shipping");
    EXPECT_EQ(shipping_node.visit_count(), 3u);
    EXPECT_EQ(shipping_node.objects().size(), 3u);
    EXPECT_EQ(shipping_node.context().str(), "root.orders[].shipping");

    // orders[].shipping.city: 3 string values
    auto& city_node = shipping_node.field_children().at("city");
    EXPECT_EQ(city_node.scalars().string_count(), 3u);
    EXPECT_EQ(city_node.scalars().string_values().size(), 2u);  // NYC, LA
}
```

**Step 2: Run tests to verify they pass**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
```
Expected: All tests PASS.

**Step 3: Commit**

```bash
git add tests/analysis/collector_integration_test.cpp
git commit -m "test: add deeply nested integration test for Collector"
```

---

## Completion Checklist

- [ ] **ContextPath**: Creates "root", supports `child_field()` and `child_element()`, equality, hashing, ordering. 7 unit tests.
- [ ] **ScalarAccumulator**: Tracks string/number/boolean/null counts, string value set with cap, numeric min/max/sum, integer flag, boolean true_count. Ignores objects/arrays. 10 unit tests.
- [ ] **CollectionNode**: Stores objects (field names + raw values), scalar accumulator, visit/null/absent counts, field children and element child with correct context paths. 9 unit tests.
- [ ] **Collector**: Walks `vector<json>` recursively — objects record field presence and recurse into field values; arrays delegate elements to a single element child; scalars feed the accumulator; null and absent values tracked. 14 unit tests (7 flat + 7 nested/integration).
- [ ] **CMake**: All 4 source files added to `autoschema_lib`; all test files added to `autoschema_tests`.
- [ ] **Integration**: Design doc example (4 user/org records) and nested orders fixture produce correct collection trees.
- [ ] **All previous milestone tests still pass** (46 tests from M1/M2).
- [ ] Total new tests: ~40 assertions across ~18 test cases.
