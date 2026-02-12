#include <gtest/gtest.h>
#include "parser/parse_result.h"

TEST(ParseResultTest, DefaultConstruction) {
    autoschema::ParseResult result;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_TRUE(result.records.empty());
    EXPECT_TRUE(result.warnings.empty());
}
