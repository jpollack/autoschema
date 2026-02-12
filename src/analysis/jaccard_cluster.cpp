// src/analysis/jaccard_cluster.cpp
#include "analysis/jaccard_cluster.h"
#include <algorithm>

namespace autoschema {

double jaccard_similarity(const std::set<std::string>& a, const std::set<std::string>& b) {
    if (a.empty() && b.empty()) return 1.0;

    size_t intersection_size = 0;
    for (const auto& s : a) {
        if (b.count(s)) ++intersection_size;
    }

    size_t union_size = a.size() + b.size() - intersection_size;
    if (union_size == 0) return 1.0;

    return static_cast<double>(intersection_size) / static_cast<double>(union_size);
}

} // namespace autoschema
