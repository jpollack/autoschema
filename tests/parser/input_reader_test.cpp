#include <gtest/gtest.h>
#include "parser/input_reader.h"

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

TEST(InputReaderTest, ReadFileSuccess) {
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/single_object.json", content, error);
    ASSERT_EQ(rc, 0) << error;
    EXPECT_FALSE(content.empty());
    EXPECT_NE(content.find("Alice"), std::string::npos);
}

TEST(InputReaderTest, ReadFileMissing) {
    std::string content, error;
    int rc = autoschema::read_file("/nonexistent/path/file.json", content, error);
    EXPECT_NE(rc, 0);
    EXPECT_FALSE(error.empty());
}

TEST(InputReaderTest, ReadEmptyFile) {
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/empty.json", content, error);
    ASSERT_EQ(rc, 0) << error;
    EXPECT_TRUE(content.empty());
}

TEST(InputReaderTest, StripBomPresent) {
    std::string content = "\xEF\xBB\xBF{\"key\":\"value\"}";
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_TRUE(had_bom);
    EXPECT_EQ(content, "{\"key\":\"value\"}");
}

TEST(InputReaderTest, StripBomAbsent) {
    std::string content = "{\"key\":\"value\"}";
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_FALSE(had_bom);
    EXPECT_EQ(content, "{\"key\":\"value\"}");
}

TEST(InputReaderTest, StripBomEmptyString) {
    std::string content;
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_FALSE(had_bom);
    EXPECT_TRUE(content.empty());
}

TEST(InputReaderTest, ReadBomFile) {
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/with_bom.json", content, error);
    ASSERT_EQ(rc, 0) << error;
    // File has BOM prefix
    EXPECT_EQ(static_cast<unsigned char>(content[0]), 0xEF);
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_TRUE(had_bom);
    EXPECT_NE(content.find("Alice"), std::string::npos);
}
