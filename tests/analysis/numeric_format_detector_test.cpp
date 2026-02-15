// tests/analysis/numeric_format_detector_test.cpp
#include <gtest/gtest.h>
#include "analysis/numeric_format_detector.h"

using namespace autoschema;

// --- Percentage fraction: all values in [0.0, 1.0], not all integers ---

TEST(NumericFormatDetectorTest, PercentageFraction_AllInRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 1.0, false, 100, "rate"),
              "percentage_fraction");
}

TEST(NumericFormatDetectorTest, PercentageFraction_PartialRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.15, 0.85, false, 50, "score"),
              "percentage_fraction");
}

TEST(NumericFormatDetectorTest, PercentageFraction_NotWhenInteger) {
    // All integers 0 and 1 — this is binary, not percentage
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 1.0, true, 100, "flag"), "");
}

TEST(NumericFormatDetectorTest, PercentageFraction_NotWhenOutOfRange) {
    EXPECT_EQ(NumericFormatDetector::detect(-0.1, 1.0, false, 100, "rate"), "");
}

TEST(NumericFormatDetectorTest, PercentageFraction_NotWhenMaxExceeds1) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 1.5, false, 100, "rate"), "");
}

// --- Percentage whole: all values in [0, 100], integers ---

TEST(NumericFormatDetectorTest, PercentageWhole_AllInRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 100.0, true, 200, "pct"),
              "percentage_whole");
}

TEST(NumericFormatDetectorTest, PercentageWhole_PartialRange) {
    EXPECT_EQ(NumericFormatDetector::detect(5.0, 95.0, true, 50, "completion"),
              "percentage_whole");
}

TEST(NumericFormatDetectorTest, PercentageWhole_NotWhenFloat) {
    // Non-integer values in [0, 100] — could be scores, not percentages
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 100.0, false, 100, "val"), "");
}

TEST(NumericFormatDetectorTest, PercentageWhole_NotWhenMaxExceeds100) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 150.0, true, 100, "pct"), "");
}

TEST(NumericFormatDetectorTest, PercentageWhole_NameHintBoosts) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 100.0, true, 5, "percent"),
              "percentage_whole");
}

// --- Epoch seconds: integer values in [1e9, 2e9] ---

TEST(NumericFormatDetectorTest, EpochSeconds_TypicalRange) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1710000000.0, true, 1000, "ts"),
              "epoch_seconds");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NameHint_CreatedAt) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1700100000.0, true, 50, "created_at"),
              "epoch_seconds");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NameHint_Timestamp) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1700100000.0, true, 50, "timestamp"),
              "epoch_seconds");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NotWhenFloat) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1710000000.0, false, 100, "val"), "");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NotWhenOutOfRange) {
    EXPECT_EQ(NumericFormatDetector::detect(100.0, 200.0, true, 100, "ts"), "");
}

// --- Epoch milliseconds: integer values in [1e12, 2e12] ---

TEST(NumericFormatDetectorTest, EpochMillis_TypicalRange) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000000.0, 1710000000000.0, true, 500, "ts_ms"),
              "epoch_millis");
}

TEST(NumericFormatDetectorTest, EpochMillis_NameHint) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000000.0, 1700100000000.0, true, 50, "updated_at"),
              "epoch_millis");
}

TEST(NumericFormatDetectorTest, EpochMillis_NotWhenFloat) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000000.0, 1710000000000.0, false, 100, "val"), "");
}

// --- Port number: integer values in [0, 65535] ---

TEST(NumericFormatDetectorTest, Port_TypicalRange) {
    EXPECT_EQ(NumericFormatDetector::detect(80.0, 8080.0, true, 100, "port"),
              "port");
}

TEST(NumericFormatDetectorTest, Port_FullRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 65535.0, true, 1000, "src_port"),
              "port");
}

TEST(NumericFormatDetectorTest, Port_NotWithoutNameHint) {
    // [0, 65535] integer range without port-like name — too ambiguous
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 65535.0, true, 1000, "count"), "");
}

TEST(NumericFormatDetectorTest, Port_NotWhenFloat) {
    EXPECT_EQ(NumericFormatDetector::detect(80.0, 8080.0, false, 100, "port"), "");
}

TEST(NumericFormatDetectorTest, Port_NotWhenOutOfRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 70000.0, true, 100, "port"), "");
}

// --- No format detected ---

TEST(NumericFormatDetectorTest, NoFormat_GenericIntegers) {
    EXPECT_EQ(NumericFormatDetector::detect(1.0, 500.0, true, 200, "count"), "");
}

TEST(NumericFormatDetectorTest, NoFormat_GenericFloats) {
    EXPECT_EQ(NumericFormatDetector::detect(-100.5, 100.5, false, 200, "value"), "");
}

TEST(NumericFormatDetectorTest, NoFormat_NegativeRange) {
    EXPECT_EQ(NumericFormatDetector::detect(-50.0, 50.0, true, 200, "offset"), "");
}

TEST(NumericFormatDetectorTest, NoFormat_TooFewObservations) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 1.0, false, 1, "rate"), "");
}
