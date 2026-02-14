// tests/analysis/refiner_integration_test.cpp
#include <gtest/gtest.h>
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using autoschema::Collector;
using autoschema::VariantDetector;
using autoschema::Refiner;
using json = nlohmann::json;

static autoschema::StringInternTable g_intern;

TEST(RefinerIntegrationTest, DesignDocUserOrgExample) {
    // The 4-record user/org example from design doc Section 5.6
    std::vector<json> records = {
        json::parse(R"({"type":"user","id":"u-001","name":"Alice","email":"alice@example.com","age":30})"),
        json::parse(R"({"type":"user","id":"u-002","name":"Bob","email":"bob@example.com","age":25,"phone":"+1-555-0102"})"),
        json::parse(R"({"type":"org","id":"o-001","name":"Acme Corp","tax_id":"12-3456789","employee_count":500})"),
        json::parse(R"({"type":"org","id":"o-002","name":"Widgets Inc","tax_id":"98-7654321","employee_count":50})")
    };

    // Pass 1: Collect
    Collector collector(g_intern);
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    // Pass 2: Variant Detection
    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refine
    Refiner refiner(g_intern);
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
    const auto& user_rt = registry.at(user_idx);
    EXPECT_EQ(user_rt.count, 2u);
    EXPECT_TRUE(autoschema::test::has_field(user_rt.field_union, "type", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(user_rt.field_union, "id", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(user_rt.field_union, "name", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(user_rt.field_union, "email", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(user_rt.field_union, "age", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(user_rt.field_union, "phone", g_intern));
    EXPECT_EQ(user_rt.discriminator->field, "type");
    EXPECT_EQ(user_rt.discriminator->value, "user");

    // Org type: 2 objects, fields include type, id, name, tax_id, employee_count
    const auto& org_rt = registry.at(org_idx);
    EXPECT_EQ(org_rt.count, 2u);
    EXPECT_TRUE(autoschema::test::has_field(org_rt.field_union, "type", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(org_rt.field_union, "id", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(org_rt.field_union, "name", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(org_rt.field_union, "tax_id", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(org_rt.field_union, "employee_count", g_intern));
    EXPECT_EQ(org_rt.discriminator->field, "type");
    EXPECT_EQ(org_rt.discriminator->value, "org");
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

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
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

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
    int rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    // Should have 2 types: root type and a merged address type
    ASSERT_EQ(refiner.registry().size(), 2u);

    // Find the address type — it should have 2 contexts
    bool found_address_type = false;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        const auto& rt = refiner.registry().at(i);
        if (rt.contexts.size() == 2) {
            found_address_type = true;
            // Should have 4 objects total (2 shipping + 2 billing)
            EXPECT_EQ(rt.count, 4u);
            // Should have street, city, zip
            EXPECT_TRUE(autoschema::test::has_field(rt.field_union, "street", g_intern));
            EXPECT_TRUE(autoschema::test::has_field(rt.field_union, "city", g_intern));
            EXPECT_TRUE(autoschema::test::has_field(rt.field_union, "zip", g_intern));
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

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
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
    auto root_ref = refiner.registry().at(root_idx).array_element_type_refs.find(g_intern.find("orders"));
    ASSERT_NE(root_ref, refiner.registry().at(root_idx).array_element_type_refs.end());
    ASSERT_EQ(root_ref->second.size(), 1u);
    EXPECT_EQ(root_ref->second[0], order_idx);

    // Order type: array_element_type_refs["items"] = {item_idx}
    auto order_ref = refiner.registry().at(order_idx).array_element_type_refs.find(g_intern.find("items"));
    ASSERT_NE(order_ref, refiner.registry().at(order_idx).array_element_type_refs.end());
    ASSERT_EQ(order_ref->second.size(), 1u);
    EXPECT_EQ(order_ref->second[0], item_idx);
}
