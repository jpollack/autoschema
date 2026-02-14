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

TEST(CollectionNodeTest, SetAbsentCount) {
    ContextPath root;
    CollectionNode node(root);
    node.set_absent_count(3);
    EXPECT_EQ(node.absent_count(), 3u);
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
