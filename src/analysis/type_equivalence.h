// src/analysis/type_equivalence.h
#pragma once

#include "analysis/jaccard_cluster.h"
#include <set>
#include <string>

namespace autoschema {

// Compare two IndexClusters from different context paths.
// Equivalent if:
//   1. Jaccard similarity of field sets > threshold
//   2. If both have discriminators, the discriminator field name is the same
bool types_are_equivalent(const IndexCluster& a, const IndexCluster& b,
                          double threshold = 0.9);

} // namespace autoschema
