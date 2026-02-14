// src/analysis/value_refinement.h
#pragma once

#include "analysis/jaccard_cluster.h"
#include "analysis/string_intern.h"
#include "config.h"
#include <vector>

namespace autoschema {

// Within a cluster, check low-cardinality string fields for sub-populations
// with meaningfully different field sets. If found, split the cluster.
// Returns a vector of refined clusters (may be 1 if no refinement needed).
std::vector<IndexCluster> refine_by_values(const IndexCluster& cluster,
                                            const std::vector<ObjectObservation>& objects,
                                            const StringInternTable& intern,
                                            const DiscriminatorConfig& dc = {});

} // namespace autoschema
