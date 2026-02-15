// tests/parser/max_string_length_test.cpp
#include <gtest/gtest.h>
#include "parser/simdjson_parser.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"
#include "analysis/extracted_value.h"
#include "analysis/collection_node.h"

using namespace autoschema;

TEST(MaxStringLengthTest, SimdjsonTruncatesLongStrings) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);

    std::string content = R"({"name": "abcdefghijklmnopqrstuvwxyz"})";
    SimdjsonParseResult result;
    std::string error;

    ParseOptions opts;
    opts.max_string_length = 10;
    int rc = simdjson_parse_and_collect(content, collector, intern, result, error, opts);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(result.record_count, 1u);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    ASSERT_NE(name_id, UINT32_MAX);

    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_NE(vit, obs.field_values.end());
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abcdefghij");
    EXPECT_EQ(ev_get_string(vit->second).size(), 10u);
}

TEST(MaxStringLengthTest, SimdjsonNoTruncationWhenZero) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);

    std::string content = R"({"name": "abcdefghijklmnopqrstuvwxyz"})";
    SimdjsonParseResult result;
    std::string error;

    int rc = simdjson_parse_and_collect(content, collector, intern, result, error);
    EXPECT_EQ(rc, 0);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abcdefghijklmnopqrstuvwxyz");
}

TEST(MaxStringLengthTest, SimdjsonShortStringsUnchanged) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);

    std::string content = R"({"name": "abc"})";
    SimdjsonParseResult result;
    std::string error;

    ParseOptions opts;
    opts.max_string_length = 10;
    int rc = simdjson_parse_and_collect(content, collector, intern, result, error, opts);
    EXPECT_EQ(rc, 0);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abc");
}

TEST(MaxStringLengthTest, NlohmannFallbackTruncatesLongStrings) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);
    collector.set_max_string_length(10);

    // JSONC triggers nlohmann fallback
    std::string content = "// comment\n{\"name\": \"abcdefghijklmnopqrstuvwxyz\"}";
    SimdjsonParseResult result;
    std::string error;

    ParseOptions opts;
    opts.max_string_length = 10;
    int rc = simdjson_parse_and_collect(content, collector, intern, result, error, opts);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(result.record_count, 1u);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abcdefghij");
}
