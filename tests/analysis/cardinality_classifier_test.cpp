// tests/analysis/cardinality_classifier_test.cpp
#include <gtest/gtest.h>
#include "analysis/cardinality_classifier.h"

using autoschema::CardinalityClassifier;
using autoschema::Cardinality;

TEST(CardinalityClassifierTest, EmptyValues) {
    EXPECT_EQ(CardinalityClassifier::classify({}, 0), Cardinality::empty);
}

TEST(CardinalityClassifierTest, ConstantField) {
    std::set<std::string> values = {"active"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 100), Cardinality::constant);
}

TEST(CardinalityClassifierTest, UniqueIdentifier) {
    // All values unique and cardinality == total_count
    std::set<std::string> values = {"a", "b", "c", "d", "e"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 5), Cardinality::unique);
}

TEST(CardinalityClassifierTest, Categorical) {
    // 3 unique values out of 100 records, ratio = 0.03 < 0.05, cardinality <= 50
    std::set<std::string> values = {"active", "inactive", "pending"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 100), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, Freeform) {
    // 30 unique values out of 50 records, ratio = 0.6 > 0.05
    std::set<std::string> values;
    for (int i = 0; i < 30; ++i) {
        values.insert("value_" + std::to_string(i));
    }
    EXPECT_EQ(CardinalityClassifier::classify(values, 50), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, HighCardinalityButLowRatio) {
    // 40 unique values out of 1000 records, ratio = 0.04 < 0.05, cardinality <= 50
    std::set<std::string> values;
    for (int i = 0; i < 40; ++i) {
        values.insert("cat_" + std::to_string(i));
    }
    EXPECT_EQ(CardinalityClassifier::classify(values, 1000), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, OverFiftyUniqueValues) {
    // 51 unique values => not categorical even if ratio < 0.05
    std::set<std::string> values;
    for (int i = 0; i < 51; ++i) {
        values.insert("val_" + std::to_string(i));
    }
    EXPECT_EQ(CardinalityClassifier::classify(values, 5000), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesSmallDataset) {
    // 2 unique values out of 4 records, ratio = 0.5 > 0.05 => freeform
    std::set<std::string> values = {"yes", "no"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 4), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesMediumDataset) {
    // 2 unique values out of 100 records, ratio = 0.02 < 0.05 => categorical
    std::set<std::string> values = {"yes", "no"};
    EXPECT_EQ(CardinalityClassifier::classify(values, 100), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, CustomThreshold) {
    // With threshold=5, 6 unique values out of 200 should be freeform (not categorical)
    std::set<std::string> values;
    for (int i = 0; i < 6; ++i) {
        values.insert("val" + std::to_string(i));
    }
    // Default threshold (50): 6 unique, ratio 6/200=0.03 < 0.05, cardinality 6 <= 50 → categorical
    EXPECT_EQ(CardinalityClassifier::classify(values, 200),
              Cardinality::categorical);
    // Custom threshold (5): 6 unique > 5 → freeform
    EXPECT_EQ(CardinalityClassifier::classify(values, 200, 5),
              Cardinality::freeform);
}
