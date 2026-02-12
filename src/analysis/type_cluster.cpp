// src/analysis/type_cluster.cpp
#include "analysis/type_cluster.h"

namespace autoschema {

void TypeCluster::compute_field_union() {
    field_union.clear();
    for (const auto& obs : objects) {
        field_union.insert(obs.field_names.begin(), obs.field_names.end());
    }
}

} // namespace autoschema
