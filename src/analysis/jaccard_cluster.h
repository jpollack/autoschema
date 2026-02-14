// src/analysis/jaccard_cluster.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/type_cluster.h"
#include <optional>
#include <string>
#include <vector>

namespace autoschema {

// A cluster of object indices with metadata. Indices reference the objects vector
// passed to the clustering/detection functions.
struct IndexCluster {
    std::vector<size_t> object_indices;
    std::vector<uint32_t> field_union;  // sorted interned IDs
    std::optional<Discriminator> discriminator;
    double confidence = 1.0;
    bool confidence_is_set = false;

    // Compute field_union from the referenced objects.
    void compute_field_union(const std::vector<ObjectObservation>& objects);
};

// Compute Jaccard similarity between two sorted integer vectors.
double jaccard_similarity(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b);

// Cluster objects by field-set similarity using agglomerative clustering.
// Returns IndexClusters with indices into the objects vector.
// threshold: minimum Jaccard similarity for merging (default 0.8).
// num_fields: total number of interned field IDs (for bitset sizing).
//   If 0, falls back to merge-scan Jaccard (backwards compatible).
std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold = 0.8,
                                           size_t num_fields = 0);

} // namespace autoschema
