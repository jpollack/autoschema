#include <gtest/gtest.h>
#include "parser/simdjson_parser.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"

TEST(SimdjsonParserTest, ParseNdjson) {
    std::string content =
        "{\"name\":\"Alice\",\"age\":30}\n"
        "{\"name\":\"Bob\",\"age\":25}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.record_count, 2u);

    const auto& root = collector.root();
    EXPECT_EQ(root.objects().size(), 2u);
}

TEST(SimdjsonParserTest, NdjsonWithBlankLines) {
    std::string content =
        "{\"a\":1}\n"
        "\n"
        "{\"b\":2}\n"
        "\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.record_count, 2u);
}

TEST(SimdjsonParserTest, NdjsonFieldValues) {
    std::string content =
        "{\"name\":\"Alice\",\"age\":30,\"active\":true}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);

    const auto& obs = collector.root().objects()[0];
    EXPECT_EQ(obs.field_ids.size(), 3u);
    EXPECT_EQ(obs.field_values.size(), 3u);

    uint32_t name_id = intern.find("name");
    auto it = autoschema::ev_find(obs.field_values, name_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_string(it->second));
    EXPECT_EQ(autoschema::ev_get_string(it->second), "Alice");

    uint32_t age_id = intern.find("age");
    it = autoschema::ev_find(obs.field_values, age_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_number(it->second));
    EXPECT_DOUBLE_EQ(autoschema::ev_get_number(it->second), 30.0);

    uint32_t active_id = intern.find("active");
    it = autoschema::ev_find(obs.field_values, active_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_boolean(it->second));
    EXPECT_TRUE(autoschema::ev_get_boolean(it->second));
}

TEST(SimdjsonParserTest, ParseJsonArray) {
    std::string content = "[{\"name\":\"Alice\"},{\"name\":\"Bob\"}]";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.record_count, 2u);
    EXPECT_EQ(collector.root().objects().size(), 2u);
}

TEST(SimdjsonParserTest, ParseSingleObject) {
    std::string content = "{\"name\":\"Alice\",\"age\":30}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::single_object);
    EXPECT_EQ(result.record_count, 1u);
    EXPECT_EQ(collector.root().objects().size(), 1u);
}

TEST(SimdjsonParserTest, ParseJsonArrayOfScalars) {
    std::string content = "[1, 2, 3]";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.record_count, 3u);
}

TEST(SimdjsonParserTest, EmptyInput) {
    std::string content;

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_EQ(result.record_count, 0u);
}

TEST(SimdjsonParserTest, EmptyArray) {
    std::string content = "[]";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.record_count, 0u);
}

TEST(SimdjsonParserTest, BomStripping) {
    std::string content = "\xEF\xBB\xBF{\"name\":\"Alice\"}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);
    bool has_bom_warning = false;
    for (const auto& w : result.warnings) {
        if (w.find("BOM") != std::string::npos) { has_bom_warning = true; break; }
    }
    EXPECT_TRUE(has_bom_warning);
}

TEST(SimdjsonParserTest, LenientFallback_Comments) {
    std::string content =
        "{\n"
        "  // This is a comment\n"
        "  \"name\": \"Alice\",\n"
        "  \"age\": 30\n"
        "}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);
}

TEST(SimdjsonParserTest, LenientFallback_TrailingCommas) {
    std::string content = "{\"a\": 1, \"b\": 2,}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);
}

TEST(SimdjsonParserTest, NestedObjects) {
    std::string content =
        "{\"user\":{\"name\":\"Alice\",\"address\":{\"city\":\"NYC\"}},\"active\":true}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);

    const auto& root = collector.root();
    EXPECT_EQ(root.objects().size(), 1u);

    const auto& user_child = root.field_children().at("user");
    EXPECT_EQ(user_child.objects().size(), 1u);

    const auto& addr_child = user_child.field_children().at("address");
    EXPECT_EQ(addr_child.objects().size(), 1u);
}

TEST(SimdjsonParserTest, ArrayOfObjects) {
    std::string content =
        "{\"items\":[{\"id\":1},{\"id\":2}]}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);

    const auto& items_child = collector.root().field_children().at("items");
    ASSERT_TRUE(items_child.has_element_child());

    const auto& elem_child = items_child.element_child();
    EXPECT_EQ(elem_child.objects().size(), 2u);
}

TEST(SimdjsonParserTest, NullFieldValues) {
    std::string content = "{\"name\":\"Alice\",\"phone\":null}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    const auto& obs = collector.root().objects()[0];

    uint32_t phone_id = intern.find("phone");
    auto it = autoschema::ev_find(obs.field_values, phone_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_null(it->second));
}
