#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include "parser/json_parser.h"

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

TEST(JsonParserTest, ParseNdjson) {
    std::string content =
        "{\"name\":\"Alice\",\"age\":30}\n"
        "{\"name\":\"Bob\",\"age\":25}\n";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 2u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[1]["name"], "Bob");
}

TEST(JsonParserTest, ParseNdjsonWithBlankLines) {
    std::string content =
        "{\"a\":1}\n"
        "\n"
        "{\"b\":2}\n"
        "\n";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 2u);
}

TEST(JsonParserTest, ParseNdjsonFromFile) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/simple.ndjson");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.records.size(), 5u);
}

TEST(JsonParserTest, ParseJsonArray) {
    std::string content = "[{\"name\":\"Alice\"},{\"name\":\"Bob\"}]";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    ASSERT_EQ(result.records.size(), 2u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[1]["name"], "Bob");
}

TEST(JsonParserTest, ParseJsonArrayFromFile) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/simple_array.json");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.records.size(), 5u);
}

TEST(JsonParserTest, ParseSingleObject) {
    std::string content = "{\"name\":\"Alice\",\"age\":30}";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::single_object);
    ASSERT_EQ(result.records.size(), 1u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
}

TEST(JsonParserTest, ParseSingleObjectFromFile) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/single_object.json");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::single_object);
    ASSERT_EQ(result.records.size(), 1u);
}

TEST(JsonParserTest, ParseJsonArrayOfScalars) {
    std::string content = "[1, 2, 3]";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    ASSERT_EQ(result.records.size(), 3u);
    EXPECT_EQ(result.records[0], 1);
}
