// tests/analysis/context_splitting_test.cpp
#include <gtest/gtest.h>
#include "analysis/refiner.h"
#include "analysis/variant_detector.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using namespace autoschema;
using json = nlohmann::json;

// Scenario: Two different array fields at the root contain objects with
// the same field set {name, qty}, so the Refiner merges them into one type.
// But their value distributions differ drastically:
//   - root.orders[] items have qty 100-500
//   - root.returns[] items have qty 1-3
// After merging, the combined type's objects have different source_contexts
// (root.orders vs root.returns). Context splitting should split them.
TEST(ContextSplittingTest, DivergentValueDistributions_ShouldSplit) {
    std::vector<json> records;

    // 10 records, each with orders[] (high qty) and returns[] (low qty)
    for (int i = 0; i < 10; ++i) {
        json orders = json::array();
        for (int j = 0; j < 3; ++j) {
            orders.push_back({{"name", "product_" + std::to_string(j)},
                              {"qty", 100 + i * 40 + j * 10}});
        }
        json returns = json::array();
        for (int j = 0; j < 2; ++j) {
            returns.push_back({{"name", "product_" + std::to_string(j)},
                               {"qty", 1 + j}});
        }
        records.push_back({{"id", i}, {"orders", orders}, {"returns", returns}});
    }

    StringInternTable intern;
    Collector collector(intern);
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd(intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(intern);
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    const auto& reg = refiner.registry();

    // Count types whose field_union is exactly {name, qty}
    // (the item types -- not the root type which has {id, orders, returns})
    size_t item_types = 0;
    for (size_t i = 0; i < reg.size(); ++i) {
        const auto& rt = reg.at(i);
        if (test::has_field(rt.field_union, "name", intern) &&
            test::has_field(rt.field_union, "qty", intern) &&
            rt.field_union.size() == 2) {
            item_types++;
        }
    }

    // With context splitting, the merged item type should be split back into 2
    // because the qty distributions are fundamentally different.
    EXPECT_EQ(item_types, 2u);
}

// Scenario: Two array fields at root contain objects with the same field set
// and IDENTICAL value distributions. Context splitting should NOT split them.
TEST(ContextSplittingTest, IdenticalDistributions_ShouldNotSplit) {
    std::vector<json> records;

    for (int i = 0; i < 10; ++i) {
        json orders = json::array();
        orders.push_back({{"name", "product"}, {"qty", 10 + i}});
        json returns = json::array();
        returns.push_back({{"name", "product"}, {"qty", 10 + i}});
        records.push_back({{"id", i}, {"orders", orders}, {"returns", returns}});
    }

    StringInternTable intern;
    Collector collector(intern);
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd(intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(intern);
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    const auto& reg = refiner.registry();

    size_t item_types = 0;
    for (size_t i = 0; i < reg.size(); ++i) {
        const auto& rt = reg.at(i);
        if (test::has_field(rt.field_union, "name", intern) &&
            test::has_field(rt.field_union, "qty", intern) &&
            rt.field_union.size() == 2) {
            item_types++;
        }
    }

    // Identical distributions: should remain merged as 1 type
    EXPECT_EQ(item_types, 1u);
}

// Scenario: Objects at the same context with a discriminator should NOT be split
// by context. Discriminator-based splitting is a different mechanism.
TEST(ContextSplittingTest, WithDiscriminator_ShouldNotSplit) {
    std::vector<json> records;

    // Two array fields with entries that have a "kind" discriminator
    for (int i = 0; i < 10; ++i) {
        json entries_a = json::array();
        entries_a.push_back({{"kind", "credit"}, {"amount", 100 + i}});
        entries_a.push_back({{"kind", "debit"}, {"amount", -(50 + i)}, {"reason", "fee"}});

        json entries_b = json::array();
        entries_b.push_back({{"kind", "credit"}, {"amount", 200 + i}});
        entries_b.push_back({{"kind", "debit"}, {"amount", -(10 + i)}, {"reason", "refund"}});

        records.push_back({{"account_a", entries_a}, {"account_b", entries_b}});
    }

    StringInternTable intern;
    Collector collector(intern);
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd(intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(intern);
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    const auto& reg = refiner.registry();

    // Count discriminator-split types (credit and debit have different field sets)
    size_t entry_types_with_disc = 0;
    for (size_t i = 0; i < reg.size(); ++i) {
        if (reg.at(i).discriminator.has_value()) {
            entry_types_with_disc++;
        }
    }

    // Should be exactly 2 (credit and debit), not further split by context
    EXPECT_EQ(entry_types_with_disc, 2u);
}
