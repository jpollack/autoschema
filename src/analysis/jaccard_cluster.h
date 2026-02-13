// src/analysis/jaccard_cluster.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/type_cluster.h"
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace autoschema {

// A cluster of object indices with metadata. Indices reference the objects vector
// passed to the clustering/detection functions.
struct IndexCluster {
    std::vector<size_t> object_indices;
    std::set<std::string> field_union;
    std::optional<Discriminator> discriminator;
    double confidence = 1.0;
    bool confidence_is_set = false;

    // Compute field_union from the referenced objects.
    void compute_field_union(const std::vector<ObjectObservation>& objects);
};

// Compute Jaccard similarity between two field sets: |intersection| / |union|.
double jaccard_similarity(const std::set<std::string>& a, const std::set<std::string>& b);

// Cluster objects by field-set similarity using agglomerative clustering.
// Returns IndexClusters with indices into the objects vector.
// threshold: minimum Jaccard similarity for merging (default 0.8).
std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold = 0.8);

} // namespace autoschema
