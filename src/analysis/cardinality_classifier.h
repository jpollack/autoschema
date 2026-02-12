// src/analysis/cardinality_classifier.h
#pragma once

#include <set>
#include <string>
#include <cstddef>

namespace autoschema {

enum class Cardinality {
    empty,        // no values
    constant,     // exactly 1 unique value
    categorical,  // low cardinality, enum-like
    unique,       // every value is unique (likely an identifier)
    freeform      // high cardinality, free-form string
};

class CardinalityClassifier {
public:
    // Classify a string field based on its unique values and total count.
    // values: the set of unique string values observed
    // total_count: total number of non-null string observations
    static Cardinality classify(const std::set<std::string>& values,
                                 size_t total_count,
                                 size_t max_cardinality = 50,
                                 double categorical_ratio = 0.05);
};

} // namespace autoschema
