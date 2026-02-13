// src/analysis/jaccard_cluster.cpp
#include "analysis/jaccard_cluster.h"
#include <map>

namespace autoschema {

void IndexCluster::compute_field_union(const std::vector<ObjectObservation>& objects) {
    field_union.clear();
    for (size_t idx : object_indices) {
        field_union.insert(objects[idx].field_names.begin(),
                           objects[idx].field_names.end());
    }
}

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

std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold) {
    if (objects.empty()) return {};

    // Step 1: Group objects with identical field sets (deduplication optimization).
    struct FieldSetGroup {
        std::set<std::string> field_set;
        std::vector<size_t> object_indices;
    };

    std::map<std::set<std::string>, std::vector<size_t>> field_set_map;
    for (size_t i = 0; i < objects.size(); ++i) {
        field_set_map[objects[i].field_names].push_back(i);
    }

    // Build groups
    std::vector<FieldSetGroup> groups;
    groups.reserve(field_set_map.size());
    for (auto& [field_set, indices] : field_set_map) {
        groups.push_back({field_set, std::move(indices)});
    }

    // Step 2: Agglomerative clustering on the distinct groups.
    std::vector<std::vector<size_t>> cluster_groups;
    cluster_groups.reserve(groups.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        cluster_groups.push_back({i});
    }

    // Cache the field-set union for each cluster
    std::vector<std::set<std::string>> cluster_field_unions;
    cluster_field_unions.reserve(groups.size());
    for (const auto& g : groups) {
        cluster_field_unions.push_back(g.field_set);
    }

    while (cluster_groups.size() > 1) {
        double best_sim = 0.0;
        size_t best_i = 0, best_j = 0;

        for (size_t i = 0; i < cluster_groups.size(); ++i) {
            for (size_t j = i + 1; j < cluster_groups.size(); ++j) {
                double sim = jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
                if (sim > best_sim) {
                    best_sim = sim;
                    best_i = i;
                    best_j = j;
                }
            }
        }

        if (best_sim < threshold) break;

        // Merge best_j into best_i
        for (size_t gi : cluster_groups[best_j]) {
            cluster_groups[best_i].push_back(gi);
        }
        // Update field-set union
        cluster_field_unions[best_i].insert(
            cluster_field_unions[best_j].begin(),
            cluster_field_unions[best_j].end());

        // Remove best_j
        cluster_groups.erase(cluster_groups.begin() + static_cast<ptrdiff_t>(best_j));
        cluster_field_unions.erase(cluster_field_unions.begin() + static_cast<ptrdiff_t>(best_j));
    }

    // Step 3: Build IndexCluster results — just collect indices, no copies.
    std::vector<IndexCluster> result;
    result.reserve(cluster_groups.size());
    for (size_t ci = 0; ci < cluster_groups.size(); ++ci) {
        IndexCluster ic;
        for (size_t gi : cluster_groups[ci]) {
            for (size_t oi : groups[gi].object_indices) {
                ic.object_indices.push_back(oi);
            }
        }
        ic.field_union = cluster_field_unions[ci];
        result.push_back(std::move(ic));
    }

    return result;
}

} // namespace autoschema
