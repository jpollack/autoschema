// src/analysis/type_equivalence.h
#pragma once

#include "analysis/type_cluster.h"
#include <set>
#include <string>

namespace autoschema {

// Compare two TypeClusters from different context paths.
// Equivalent if:
//   1. Jaccard similarity of field sets > 0.9
//   2. If both have discriminators, the discriminator field name is the same
// Returns true if the two clusters represent the same logical type.
bool types_are_equivalent(const TypeCluster& a, const TypeCluster& b,
                          double threshold = 0.9);

} // namespace autoschema
