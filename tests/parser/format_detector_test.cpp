#include <gtest/gtest.h>
#include "parser/format_detector.h"

using autoschema::InputFormat;
using autoschema::detect_format;

TEST(FormatDetectorTest, EmptyInput) {
    EXPECT_EQ(detect_format(""), InputFormat::empty);
}

TEST(FormatDetectorTest, WhitespaceOnly) {
    EXPECT_EQ(detect_format("  \n\t\n  "), InputFormat::empty);
}

TEST(FormatDetectorTest, JsonArray) {
    EXPECT_EQ(detect_format("[{\"a\":1},{\"b\":2}]"), InputFormat::json_array);
}

TEST(FormatDetectorTest, JsonArrayWithLeadingWhitespace) {
    EXPECT_EQ(detect_format("  \n  [{\"a\":1}]"), InputFormat::json_array);
}

TEST(FormatDetectorTest, Ndjson) {
    EXPECT_EQ(detect_format("{\"a\":1}\n{\"b\":2}\n"), InputFormat::ndjson);
}

TEST(FormatDetectorTest, NdjsonWithBlankLines) {
    EXPECT_EQ(detect_format("{\"a\":1}\n\n{\"b\":2}\n"), InputFormat::ndjson);
}

TEST(FormatDetectorTest, NdjsonMixedValues) {
    EXPECT_EQ(detect_format("123\n456\n"), InputFormat::ndjson);
}

TEST(FormatDetectorTest, SingleObject) {
    EXPECT_EQ(detect_format("{\"a\":1}"), InputFormat::single_object);
}

TEST(FormatDetectorTest, SingleObjectWithTrailingNewline) {
    EXPECT_EQ(detect_format("{\"a\":1}\n"), InputFormat::single_object);
}

TEST(FormatDetectorTest, SingleObjectMultiline) {
    EXPECT_EQ(detect_format("{\n  \"a\": 1\n}"), InputFormat::single_object);
}

TEST(FormatDetectorTest, SingleScalar) {
    EXPECT_EQ(detect_format("\"hello\""), InputFormat::single_object);
}
