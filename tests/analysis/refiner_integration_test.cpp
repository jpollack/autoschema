// tests/analysis/refiner_integration_test.cpp
#include <gtest/gtest.h>
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include <nlohmann/json.hpp>

using autoschema::Collector;
using autoschema::VariantDetector;
using autoschema::Refiner;
using json = nlohmann::json;

TEST(RefinerIntegrationTest, DesignDocUserOrgExample) {
    // The 4-record user/org example from design doc Section 5.6
    std::vector<json> records = {
        json::parse(R"({"type":"user","id":"u-001","name":"Alice","email":"alice@example.com","age":30})"),
        json::parse(R"({"type":"user","id":"u-002","name":"Bob","email":"bob@example.com","age":25,"phone":"+1-555-0102"})"),
        json::parse(R"({"type":"org","id":"o-001","name":"Acme Corp","tax_id":"12-3456789","employee_count":500})"),
        json::parse(R"({"type":"org","id":"o-002","name":"Widgets Inc","tax_id":"98-7654321","employee_count":50})")
    };

    // Pass 1: Collect
    Collector collector;
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    // Pass 2: Variant Detection
    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refine
    Refiner refiner;
    rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    const auto& registry = refiner.registry();

    // Should produce exactly 2 types
    ASSERT_EQ(registry.size(), 2u);

    // Both at context "root"
    EXPECT_EQ(registry.at(0).contexts.size(), 1u);
    EXPECT_EQ(registry.at(0).contexts[0].str(), "root");
    EXPECT_EQ(registry.at(1).contexts.size(), 1u);
    EXPECT_EQ(registry.at(1).contexts[0].str(), "root");

    // Find user and org types by discriminator
    size_t user_idx = SIZE_MAX;
    size_t org_idx = SIZE_MAX;
    for (size_t i = 0; i < registry.size(); ++i) {
        if (registry.at(i).discriminator.has_value()) {
            if (registry.at(i).discriminator->value == "user") user_idx = i;
            if (registry.at(i).discriminator->value == "org") org_idx = i;
        }
    }
    ASSERT_NE(user_idx, SIZE_MAX);
    ASSERT_NE(org_idx, SIZE_MAX);

    // User type: 2 objects, fields include type, id, name, email, age, phone
    EXPECT_EQ(registry.at(user_idx).count, 2u);
    EXPECT_TRUE(registry.at(user_idx).field_union.count("type"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("id"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("name"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("email"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("age"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("phone"));
    EXPECT_EQ(registry.at(user_idx).discriminator->field, "type");
    EXPECT_EQ(registry.at(user_idx).discriminator->value, "user");

    // Org type: 2 objects, fields include type, id, name, tax_id, employee_count
    EXPECT_EQ(registry.at(org_idx).count, 2u);
    EXPECT_TRUE(registry.at(org_idx).field_union.count("type"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("id"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("name"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("tax_id"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("employee_count"));
    EXPECT_EQ(registry.at(org_idx).discriminator->field, "type");
    EXPECT_EQ(registry.at(org_idx).discriminator->value, "org");
}

TEST(RefinerIntegrationTest, NestedObjectsWithArrays) {
    // Orders with line_items array, each item has product sub-object
    std::vector<json> records = {
        json::parse(R"({
            "order_id": "ord-1",
            "customer": "Alice",
            "items": [
                {"sku": "A1", "qty": 2, "product": {"name": "Widget", "price": 9.99}},
                {"sku": "B2", "qty": 1, "product": {"name": "Gadget", "price": 19.99}}
            ]
        })"),
        json::parse(R"({
            "order_id": "ord-2",
            "customer": "Bob",
            "items": [
                {"sku": "C3", "qty": 5, "product": {"name": "Doohickey", "price": 4.99}}
            ]
        })")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    // Should have 3 types: order, item, product
    ASSERT_EQ(refiner.registry().size(), 3u);

    // Verify each type exists at the right context path
    bool found_root = false, found_items = false, found_product = false;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") found_root = true;
            if (ctx.str() == "root.items[]") found_items = true;
            if (ctx.str() == "root.items[].product") found_product = true;
        }
    }
    EXPECT_TRUE(found_root);
    EXPECT_TRUE(found_items);
    EXPECT_TRUE(found_product);
}

TEST(RefinerIntegrationTest, SameAddressTypeMergedAcrossContexts) {
    // Objects with shipping_address and billing_address having identical structure
    std::vector<json> records = {
        json::parse(R"({
            "name": "Alice",
            "shipping_address": {"street": "123 Main", "city": "NY", "zip": "10001"},
            "billing_address": {"street": "456 Oak", "city": "LA", "zip": "90001"}
        })"),
        json::parse(R"({
            "name": "Bob",
            "shipping_address": {"street": "789 Pine", "city": "SF", "zip": "94102"},
            "billing_address": {"street": "321 Elm", "city": "SD", "zip": "92101"}
        })")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    // Should have 2 types: root type and a merged address type
    ASSERT_EQ(refiner.registry().size(), 2u);

    // Find the address type — it should have 2 contexts
    bool found_address_type = false;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        if (refiner.registry().at(i).contexts.size() == 2) {
            found_address_type = true;
            // Should have 4 objects total (2 shipping + 2 billing)
            EXPECT_EQ(refiner.registry().at(i).count, 4u);
            // Should have street, city, zip
            EXPECT_TRUE(refiner.registry().at(i).field_union.count("street"));
            EXPECT_TRUE(refiner.registry().at(i).field_union.count("city"));
            EXPECT_TRUE(refiner.registry().at(i).field_union.count("zip"));
        }
    }
    EXPECT_TRUE(found_address_type);
}

TEST(RefinerIntegrationTest, ArrayElementTypeRefsPopulated) {
    // Same nested orders data as the E2E test, but verifying the full
    // pipeline produces array_element_type_refs correctly.
    std::vector<json> records = {
        json::parse(R"({
            "customer": "Alice",
            "orders": [
                {"id": 1, "items": [{"product": "Widget", "qty": 2}]},
                {"id": 2, "items": [{"product": "Gadget", "qty": 1}]}
            ]
        })"),
        json::parse(R"({
            "customer": "Bob",
            "orders": [
                {"id": 3, "items": [{"product": "Gizmo", "qty": 3}]}
            ]
        })")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    // Find root type and order type
    size_t root_idx = SIZE_MAX;
    size_t order_idx = SIZE_MAX;
    size_t item_idx = SIZE_MAX;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") root_idx = i;
            if (ctx.str() == "root.orders[]") order_idx = i;
            if (ctx.str() == "root.orders[].items[]") item_idx = i;
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);
    ASSERT_NE(order_idx, SIZE_MAX);
    ASSERT_NE(item_idx, SIZE_MAX);

    // Root type: array_element_type_refs["orders"] = {order_idx}
    auto root_ref = refiner.registry().at(root_idx).array_element_type_refs.find("orders");
    ASSERT_NE(root_ref, refiner.registry().at(root_idx).array_element_type_refs.end());
    ASSERT_EQ(root_ref->second.size(), 1u);
    EXPECT_EQ(root_ref->second[0], order_idx);

    // Order type: array_element_type_refs["items"] = {item_idx}
    auto order_ref = refiner.registry().at(order_idx).array_element_type_refs.find("items");
    ASSERT_NE(order_ref, refiner.registry().at(order_idx).array_element_type_refs.end());
    ASSERT_EQ(order_ref->second.size(), 1u);
    EXPECT_EQ(order_ref->second[0], item_idx);
}
