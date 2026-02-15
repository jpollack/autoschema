// tests/analysis/parallel_statistics_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using namespace autoschema;
using json = nlohmann::json;

static StringInternTable g_intern;

static ObjectObservation make_obs_local(const json& obj) {
    return test::make_obs(obj, g_intern);
}

static void set_ptrs(RegisteredType& rt, const std::vector<ObjectObservation>& owned) {
    rt.object_ptrs.clear();
    for (const auto& o : owned) {
        rt.object_ptrs.push_back(&o);
    }
}

// Build a registry with multiple types, compute stats in parallel,
// then verify results match sequential computation.
TEST(ParallelStatisticsTest, ParallelMatchesSequential) {
    // Build 4 types with different field shapes
    std::vector<std::vector<ObjectObservation>> all_owned(4);

    // Type 0: users with name, age
    for (int i = 0; i < 20; ++i) {
        all_owned[0].push_back(make_obs_local({{"name", "user" + std::to_string(i)}, {"age", 20 + i}}));
    }
    // Type 1: products with title, price
    for (int i = 0; i < 15; ++i) {
        all_owned[1].push_back(make_obs_local({{"title", "prod" + std::to_string(i)}, {"price", 9.99 + i}}));
    }
    // Type 2: events with type, timestamp
    for (int i = 0; i < 25; ++i) {
        all_owned[2].push_back(make_obs_local({{"type", "click"}, {"timestamp", "2024-01-01"}}));
    }
    // Type 3: mixed with flag, value, label
    for (int i = 0; i < 10; ++i) {
        all_owned[3].push_back(make_obs_local({{"flag", i % 2 == 0}, {"value", static_cast<double>(i)}, {"label", "l" + std::to_string(i)}}));
    }

    // Build sequential registry
    TypeRegistry seq_reg;
    for (size_t t = 0; t < 4; ++t) {
        RegisteredType rt;
        std::set<uint32_t> field_set;
        for (const auto& obs : all_owned[t]) {
            for (uint32_t id : obs.field_ids) field_set.insert(id);
        }
        rt.field_union.assign(field_set.begin(), field_set.end());
        rt.count = all_owned[t].size();
        set_ptrs(rt, all_owned[t]);
        seq_reg.add_type(std::move(rt));
    }

    // Build parallel registry (copy)
    TypeRegistry par_reg;
    for (size_t t = 0; t < 4; ++t) {
        RegisteredType rt;
        std::set<uint32_t> field_set;
        for (const auto& obs : all_owned[t]) {
            for (uint32_t id : obs.field_ids) field_set.insert(id);
        }
        rt.field_union.assign(field_set.begin(), field_set.end());
        rt.count = all_owned[t].size();
        set_ptrs(rt, all_owned[t]);
        par_reg.add_type(std::move(rt));
    }

    // Compute sequential (force sequential by using high threshold)
    StatisticsComputer seq_sc;
    seq_sc.set_parallel_threshold(1000);
    EXPECT_EQ(seq_sc.compute(seq_reg, g_intern), 0);

    // Compute parallel (force parallel by using low threshold)
    StatisticsComputer par_sc;
    par_sc.set_parallel_threshold(2);
    EXPECT_EQ(par_sc.compute(par_reg, g_intern), 0);

    // Compare results
    ASSERT_EQ(seq_reg.size(), par_reg.size());
    for (size_t i = 0; i < seq_reg.size(); ++i) {
        const auto& seq_type = seq_reg.at(i);
        const auto& par_type = par_reg.at(i);
        ASSERT_EQ(seq_type.field_descriptors.size(), par_type.field_descriptors.size())
            << "Type " << i << " field_descriptors size mismatch";
        for (const auto& [fid, seq_fd] : seq_type.field_descriptors) {
            auto par_it = par_type.field_descriptors.find(fid);
            ASSERT_NE(par_it, par_type.field_descriptors.end())
                << "Type " << i << " missing field " << fid << " in parallel result";
            const auto& par_fd = par_it->second;
            EXPECT_DOUBLE_EQ(seq_fd.presence, par_fd.presence)
                << "Type " << i << " field " << fid << " presence mismatch";
            EXPECT_EQ(seq_fd.count, par_fd.count)
                << "Type " << i << " field " << fid << " count mismatch";
            EXPECT_EQ(seq_fd.is_uniform_type, par_fd.is_uniform_type)
                << "Type " << i << " field " << fid << " uniform_type mismatch";
            if (seq_fd.has_number_stats) {
                EXPECT_DOUBLE_EQ(seq_fd.num_min, par_fd.num_min);
                EXPECT_DOUBLE_EQ(seq_fd.num_max, par_fd.num_max);
                EXPECT_DOUBLE_EQ(seq_fd.num_mean, par_fd.num_mean);
            }
            if (seq_fd.has_string_stats) {
                EXPECT_EQ(seq_fd.unique_values, par_fd.unique_values);
                EXPECT_EQ(seq_fd.min_length, par_fd.min_length);
                EXPECT_EQ(seq_fd.max_length, par_fd.max_length);
            }
            if (seq_fd.has_boolean_stats) {
                EXPECT_DOUBLE_EQ(seq_fd.true_rate, par_fd.true_rate);
            }
        }
    }
}

TEST(ParallelStatisticsTest, SequentialFallbackForFewTypes) {
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 5; ++i) {
        owned.push_back(make_obs_local({{"x", i * 1.0}}));
    }

    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = test::intern_fields({"x"}, g_intern);
    rt.count = 5;
    set_ptrs(rt, owned);
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    sc.set_parallel_threshold(2);  // 1 type < 2, so sequential
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    uint32_t x_id = g_intern.find("x");
    const auto& fd = reg.at(0).field_descriptors.at(x_id);
    EXPECT_DOUBLE_EQ(fd.presence, 1.0);
    EXPECT_TRUE(fd.has_number_stats);
    EXPECT_DOUBLE_EQ(fd.num_min, 0.0);
    EXPECT_DOUBLE_EQ(fd.num_max, 4.0);
}
