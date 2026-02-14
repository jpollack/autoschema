#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include <nlohmann/json.hpp>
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

TEST(StripCommentsTest, SingleLineComment) {
    std::string input = "{\n  \"a\": 1 // comment\n}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_EQ(result.find("//"), std::string::npos);
    EXPECT_NE(result.find("\"a\""), std::string::npos);
}

TEST(StripCommentsTest, MultiLineComment) {
    std::string input = "{\n  /* comment */\n  \"a\": 1\n}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_EQ(result.find("/*"), std::string::npos);
    EXPECT_NE(result.find("\"a\""), std::string::npos);
}

TEST(StripCommentsTest, PreservesStringContents) {
    std::string input = "{\"url\": \"http://example.com\"}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_NE(result.find("http://example.com"), std::string::npos);
}

TEST(StripCommentsTest, PreservesSlashInString) {
    std::string input = "{\"path\": \"a/b/* not a comment */c\"}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_NE(result.find("a/b/* not a comment */c"), std::string::npos);
}

TEST(RemoveTrailingCommasTest, TrailingCommaInObject) {
    std::string input = "{\"a\": 1, \"b\": 2,}";
    std::string result = autoschema::remove_trailing_commas(input);
    auto parsed = nlohmann::json::parse(result, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
    EXPECT_EQ(parsed["a"], 1);
    EXPECT_EQ(parsed["b"], 2);
}

TEST(RemoveTrailingCommasTest, TrailingCommaInArray) {
    std::string input = "[1, 2, 3,]";
    std::string result = autoschema::remove_trailing_commas(input);
    auto parsed = nlohmann::json::parse(result, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
    EXPECT_EQ(parsed.size(), 3u);
}

TEST(RemoveTrailingCommasTest, PreservesCommaInString) {
    std::string input = "{\"msg\": \"hello,\"}";
    std::string result = autoschema::remove_trailing_commas(input);
    auto parsed = nlohmann::json::parse(result, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
    EXPECT_EQ(parsed["msg"], "hello,");
}

TEST(JsonParserTest, ParseWithComments) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/with_comments.jsonc");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(result.records.size(), 1u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[0]["age"], 30);
    EXPECT_EQ(result.records[0]["active"], true);
    // Should have warnings about comments and trailing commas
    EXPECT_FALSE(result.warnings.empty());
}

TEST(JsonParserTest, EmptyInput) {
    autoschema::ParseResult result;
    std::string error;
    std::string content;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_TRUE(result.records.empty());
}

TEST(JsonParserTest, WhitespaceOnly) {
    autoschema::ParseResult result;
    std::string error;
    std::string content = "  \n\t\n  ";
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_TRUE(result.records.empty());
}

TEST(JsonParserTest, InvalidJson) {
    autoschema::ParseResult result;
    std::string error;
    std::string content = "{not valid json at all}";
    int rc = autoschema::parse_json(content, result, error);

    EXPECT_NE(rc, 0);
    EXPECT_FALSE(error.empty());
}

TEST(JsonParserTest, BomStripping) {
    std::string content = "\xEF\xBB\xBF{\"name\":\"Alice\"}";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(result.records.size(), 1u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    // Should have a BOM warning
    bool has_bom_warning = false;
    for (const auto& w : result.warnings) {
        if (w.find("BOM") != std::string::npos) {
            has_bom_warning = true;
            break;
        }
    }
    EXPECT_TRUE(has_bom_warning);
}

TEST(JsonParserTest, BomPrefixedNdjson) {
    std::string content = "\xEF\xBB\xBF{\"a\":1}\n{\"b\":2}\n";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.records.size(), 2u);
}

TEST(JsonParserTest, MutableReferenceModifiesInput) {
    std::string content = "\xEF\xBB\xBF{\"name\":\"Alice\"}";
    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(result.records.size(), 1u);
    // parse_json takes std::string& — BOM stripping modifies the input in place
    EXPECT_EQ(content.substr(0, 1), "{");
}

TEST(JsonParserTest, EmptyArray) {
    autoschema::ParseResult result;
    std::string error;
    std::string content = "[]";
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_TRUE(result.records.empty());
}

TEST(JsonParserTest, DesignDocExample) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/design_doc_example.ndjson");
        ASSERT_TRUE(f.is_open()) << "Cannot open design_doc_example.ndjson";
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 4u);

    // First two are users
    EXPECT_EQ(result.records[0]["type"], "user");
    EXPECT_EQ(result.records[1]["type"], "user");
    // Last two are orgs
    EXPECT_EQ(result.records[2]["type"], "org");
    EXPECT_EQ(result.records[3]["type"], "org");

    // Verify specific fields
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[0]["email"], "alice@example.com");
    EXPECT_EQ(result.records[0]["age"], 30);
    EXPECT_EQ(result.records[2]["name"], "Acme Corp");
    EXPECT_EQ(result.records[2]["employee_count"], 500);
}

TEST(JsonParserTest, NdjsonZeroCopy_WhitespaceHandling) {
    // Lines with leading/trailing whitespace, tabs, \r, and blank lines
    std::string content =
        "  {\"a\":1}  \n"
        "\t{\"b\":2}\t\n"
        "\n"
        "  \t  \n"
        "{\"c\":3}\r\n"
        "{\"d\":4}";  // no trailing newline

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 4u);
    EXPECT_EQ(result.records[0]["a"], 1);
    EXPECT_EQ(result.records[1]["b"], 2);
    EXPECT_EQ(result.records[2]["c"], 3);
    EXPECT_EQ(result.records[3]["d"], 4);
}
