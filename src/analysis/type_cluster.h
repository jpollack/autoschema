// src/analysis/type_cluster.h
#pragma once

#include "analysis/collection_node.h"
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace autoschema {

// Identifies a discriminator field and the value for this cluster.
struct Discriminator {
    std::string field;
    std::string value;
};

// A cluster of objects that share a common type.
struct TypeCluster {
    std::vector<ObjectObservation> objects;
    std::set<std::string> field_union;  // union of all field names in cluster
    std::optional<Discriminator> discriminator;
    double confidence = 1.0;  // 1.0 = high confidence (discriminator), lower for Jaccard
    bool confidence_is_set = false;  // true = confidence was explicitly set (e.g., value refinement)

    // Compute field_union from objects.
    void compute_field_union();
};

} // namespace autoschema
