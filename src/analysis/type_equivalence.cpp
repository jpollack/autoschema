// src/analysis/type_equivalence.cpp
#include "analysis/type_equivalence.h"
#include "analysis/jaccard_cluster.h"  // for jaccard_similarity

namespace autoschema {

bool types_are_equivalent(const TypeCluster& a, const TypeCluster& b,
                          double threshold) {
    // Both empty field sets => equivalent (both are empty object types)
    if (a.field_union.empty() && b.field_union.empty()) {
        return true;
    }

    // Check Jaccard similarity of field sets > threshold
    double sim = jaccard_similarity(a.field_union, b.field_union);
    if (sim <= threshold) {
        return false;
    }

    // If both have discriminators, the field name must match
    if (a.discriminator.has_value() && b.discriminator.has_value()) {
        if (a.discriminator->field != b.discriminator->field) {
            return false;
        }
    }

    return true;
}

} // namespace autoschema
