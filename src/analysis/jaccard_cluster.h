// src/analysis/jaccard_cluster.h
#pragma once

#include "analysis/type_cluster.h"
#include "analysis/collection_node.h"
#include <set>
#include <string>
#include <vector>
#include <map>

namespace autoschema {

// Compute Jaccard similarity between two field sets: |intersection| / |union|.
double jaccard_similarity(const std::set<std::string>& a, const std::set<std::string>& b);

// Cluster objects by field-set similarity using agglomerative clustering.
// Optimization: groups objects with identical field sets first, then clusters the groups.
// threshold: minimum Jaccard similarity for merging (default 0.8).
std::vector<TypeCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                          double threshold = 0.8);

} // namespace autoschema
