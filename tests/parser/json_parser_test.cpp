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
