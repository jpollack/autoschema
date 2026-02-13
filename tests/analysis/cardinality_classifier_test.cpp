// tests/analysis/cardinality_classifier_test.cpp
#include <gtest/gtest.h>
#include "analysis/cardinality_classifier.h"

using autoschema::CardinalityClassifier;
using autoschema::Cardinality;

TEST(CardinalityClassifierTest, EmptyValues) {
    EXPECT_EQ(CardinalityClassifier::classify(0, 0), Cardinality::empty);
}

TEST(CardinalityClassifierTest, ConstantField) {
    EXPECT_EQ(CardinalityClassifier::classify(1, 100), Cardinality::constant);
}

TEST(CardinalityClassifierTest, UniqueIdentifier) {
    EXPECT_EQ(CardinalityClassifier::classify(5, 5), Cardinality::unique);
}

TEST(CardinalityClassifierTest, Categorical) {
    EXPECT_EQ(CardinalityClassifier::classify(3, 100), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, Freeform) {
    EXPECT_EQ(CardinalityClassifier::classify(30, 50), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, HighCardinalityButLowRatio) {
    EXPECT_EQ(CardinalityClassifier::classify(40, 1000), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, OverFiftyUniqueValues) {
    EXPECT_EQ(CardinalityClassifier::classify(51, 5000), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesSmallDataset) {
    EXPECT_EQ(CardinalityClassifier::classify(2, 4), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesMediumDataset) {
    EXPECT_EQ(CardinalityClassifier::classify(2, 100), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, CustomThreshold) {
    // Default threshold (50): 6 unique, ratio 6/200=0.03 < 0.05, cardinality 6 <= 50 → categorical
    EXPECT_EQ(CardinalityClassifier::classify(6, 200),
              Cardinality::categorical);
    // Custom threshold (5): 6 unique > 5 → freeform
    EXPECT_EQ(CardinalityClassifier::classify(6, 200, 5),
              Cardinality::freeform);
}

TEST(CardinalityClassifierTest, CountBasedClassify) {
    // Verify same behavior using count-based API directly
    EXPECT_EQ(CardinalityClassifier::classify(3, 100), Cardinality::categorical);
    EXPECT_EQ(CardinalityClassifier::classify(0, 0), Cardinality::empty);
    EXPECT_EQ(CardinalityClassifier::classify(1, 50), Cardinality::constant);
    EXPECT_EQ(CardinalityClassifier::classify(5, 5), Cardinality::unique);
    EXPECT_EQ(CardinalityClassifier::classify(30, 50), Cardinality::freeform);
}
