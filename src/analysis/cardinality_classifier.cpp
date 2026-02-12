// src/analysis/cardinality_classifier.cpp
#include "analysis/cardinality_classifier.h"

namespace autoschema {

Cardinality CardinalityClassifier::classify(const std::set<std::string>& values,
                                             size_t total_count,
                                             size_t max_cardinality,
                                             double categorical_ratio) {
    size_t cardinality = values.size();

    if (cardinality == 0) return Cardinality::empty;
    if (cardinality == 1) return Cardinality::constant;
    if (total_count > 0 && cardinality == total_count) return Cardinality::unique;

    if (total_count > 0) {
        double ratio = static_cast<double>(cardinality) / static_cast<double>(total_count);
        if (cardinality <= max_cardinality && ratio < categorical_ratio) {
            return Cardinality::categorical;
        }
    }

    return Cardinality::freeform;
}

} // namespace autoschema
