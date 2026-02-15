// tests/analysis/field_role_detector_test.cpp
#include <gtest/gtest.h>
#include "analysis/field_role_detector.h"
#include "analysis/cardinality_classifier.h"

using autoschema::FieldRoleDetector;
using autoschema::FieldDescriptor;
using autoschema::Cardinality;

// --- Identifier detection tests ---

TEST(FieldRoleDetectorTest, Identifier_IdFieldWithUniqueStrings) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::unique;
    EXPECT_EQ(FieldRoleDetector::detect("id", fd), "identifier");
}

TEST(FieldRoleDetectorTest, Identifier_UserIdSuffix) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::unique;
    EXPECT_EQ(FieldRoleDetector::detect("user_id", fd), "identifier");
}

TEST(FieldRoleDetectorTest, Identifier_CamelCaseId) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::unique;
    EXPECT_EQ(FieldRoleDetector::detect("userId", fd), "identifier");
}

TEST(FieldRoleDetectorTest, Identifier_KeySuffix) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::unique;
    EXPECT_EQ(FieldRoleDetector::detect("primary_key", fd), "identifier");
}

TEST(FieldRoleDetectorTest, Identifier_PkExact) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.is_integer = true;
    fd.num_cardinality = "continuous";
    EXPECT_EQ(FieldRoleDetector::detect("pk", fd), "identifier");
}

TEST(FieldRoleDetectorTest, Identifier_IntegerContinuous) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.is_integer = true;
    fd.num_cardinality = "continuous";
    EXPECT_EQ(FieldRoleDetector::detect("id", fd), "identifier");
}

TEST(FieldRoleDetectorTest, Identifier_NoMatch_NameButCategoricalString) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::categorical;
    EXPECT_EQ(FieldRoleDetector::detect("id", fd), "");
}

TEST(FieldRoleDetectorTest, Identifier_NoMatch_WrongName) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::unique;
    EXPECT_EQ(FieldRoleDetector::detect("name", fd), "");
}

// --- Timestamp detection tests ---

TEST(FieldRoleDetectorTest, Timestamp_CreatedAtWithEpoch) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.num_format = "epoch_seconds";
    EXPECT_EQ(FieldRoleDetector::detect("created_at", fd), "timestamp");
}

TEST(FieldRoleDetectorTest, Timestamp_UpdatedAtWithEpochMillis) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.num_format = "epoch_millis";
    EXPECT_EQ(FieldRoleDetector::detect("updated_at", fd), "timestamp");
}

TEST(FieldRoleDetectorTest, Timestamp_TimestampFieldWithDateTime) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.format = "date-time";
    EXPECT_EQ(FieldRoleDetector::detect("timestamp", fd), "timestamp");
}

TEST(FieldRoleDetectorTest, Timestamp_DateSuffix) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.format = "date";
    EXPECT_EQ(FieldRoleDetector::detect("birth_date", fd), "timestamp");
}

TEST(FieldRoleDetectorTest, Timestamp_TsSuffix) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.num_format = "epoch_seconds";
    EXPECT_EQ(FieldRoleDetector::detect("event_ts", fd), "timestamp");
}

TEST(FieldRoleDetectorTest, Timestamp_TimeContains) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.format = "time";
    EXPECT_EQ(FieldRoleDetector::detect("start_time", fd), "timestamp");
}

TEST(FieldRoleDetectorTest, Timestamp_NoMatch_NameButNoFormat) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.num_format = "";  // no epoch format detected
    EXPECT_EQ(FieldRoleDetector::detect("created_at", fd), "");
}

TEST(FieldRoleDetectorTest, Timestamp_NoMatch_WrongName) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.num_format = "epoch_seconds";
    EXPECT_EQ(FieldRoleDetector::detect("score", fd), "");
}

// --- Case insensitivity tests ---

TEST(FieldRoleDetectorTest, CaseInsensitive_ID) {
    FieldDescriptor fd;
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::unique;
    EXPECT_EQ(FieldRoleDetector::detect("ID", fd), "identifier");
}

TEST(FieldRoleDetectorTest, CaseInsensitive_CreatedAt) {
    FieldDescriptor fd;
    fd.has_number_stats = true;
    fd.num_format = "epoch_seconds";
    EXPECT_EQ(FieldRoleDetector::detect("CREATED_AT", fd), "timestamp");
}

// --- Empty/no-stats cases ---

TEST(FieldRoleDetectorTest, NoStats_ReturnsEmpty) {
    FieldDescriptor fd;
    EXPECT_EQ(FieldRoleDetector::detect("id", fd), "");
    EXPECT_EQ(FieldRoleDetector::detect("created_at", fd), "");
}
