// src/analysis/value_refinement.h
#pragma once

#include "analysis/type_cluster.h"
#include "config.h"
#include <vector>

namespace autoschema {

// Within a cluster, check low-cardinality string fields for sub-populations
// with meaningfully different field sets. If found, split the cluster.
// Returns a vector of refined clusters (may be 1 if no refinement needed).
std::vector<TypeCluster> refine_by_values(const TypeCluster& cluster,
                                          const DiscriminatorConfig& dc = {});

} // namespace autoschema
