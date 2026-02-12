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
