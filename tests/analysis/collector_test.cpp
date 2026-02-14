// tests/analysis/collector_test.cpp
#include <gtest/gtest.h>
#include "analysis/collector.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>

using autoschema::Collector;
using json = nlohmann::json;

TEST(CollectorTest, EmptyRecords) {
    autoschema::StringInternTable intern;
    Collector c(intern);
    int rc = c.collect({});
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 0u);
    EXPECT_TRUE(c.root().objects().empty());
}

TEST(CollectorTest, SingleFlatObject) {
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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

TEST(CollectorTest, NestedObjects) {
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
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
    autoschema::StringInternTable intern;
    Collector c(intern);
    std::vector<json> records = {json::array({1, 2, 3})};
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 1u);
    EXPECT_TRUE(c.root().has_element_child());
    auto& elem = c.root().element_child();
    EXPECT_EQ(elem.scalars().number_count(), 3u);
}

TEST(CollectorTest, DepthLimitPreventsInfiniteRecursion) {
    // Build a deeply nested JSON: {"a": {"a": {"a": ... }}} to depth 100
    nlohmann::json deep = nlohmann::json::object();
    nlohmann::json* current = &deep;
    for (int i = 0; i < 100; ++i) {
        (*current)["a"] = nlohmann::json::object();
        current = &((*current)["a"]);
    }
    (*current)["leaf"] = "value";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    collector.set_max_depth(10);
    int rc = collector.collect({deep});
    ASSERT_EQ(rc, 0);

    // The walk should stop at depth 10. Check that field children exist
    // only up to depth 10 (root = depth 0, so 10 levels of "a").
    const autoschema::CollectionNode* node = &collector.root();
    int depth = 0;
    while (node->field_children().count("a") && depth < 20) {
        node = &node->field_children().at("a");
        ++depth;
    }
    // Should stop at depth 10 — the walk does not go deeper
    EXPECT_EQ(depth, 10);
}

TEST(CollectorTest, AbsentFieldTracking) {
    autoschema::StringInternTable intern;
    Collector c(intern);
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

    // "email" is absent from record 1 — post-collection absent count computation
    // correctly determines absent = parent_objects(2) - child_visits(1) = 1
    auto& email_node = c.root().field_children().at("email");
    EXPECT_EQ(email_node.visit_count(), 1u);
    EXPECT_EQ(email_node.absent_count(), 1u);

    // "name" is present in both records
    auto& name_node = c.root().field_children().at("name");
    EXPECT_EQ(name_node.visit_count(), 2u);
    EXPECT_EQ(name_node.absent_count(), 0u);
}

TEST(CollectorTest, AbsentCountAsDifference) {
    // Two records: first has fields a,b; second has only a.
    // Field 'b' should have absent_count = 1 (visited 2 times as parent, present 1 time).
    std::vector<json> records = {
        {{"a", 1}, {"b", 2}},
        {{"a", 3}}
    };

    autoschema::StringInternTable intern;
    Collector collector(intern);
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    const auto& root = collector.root();
    ASSERT_TRUE(root.field_children().count("b"));
    const auto& b_node = root.field_children().at("b");

    // b was visited once (present in first record only)
    EXPECT_EQ(b_node.visit_count(), 1u);
    // The root was visited 2 times (both records)
    EXPECT_EQ(root.visit_count(), 2u);
    // Absent count should reflect this
    EXPECT_EQ(b_node.absent_count(), 1u);
}
