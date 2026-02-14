// src/analysis/jaccard_cluster.cpp
#include "analysis/jaccard_cluster.h"
#include <algorithm>
#include <map>
#include <queue>
#include <set>

namespace autoschema {

void IndexCluster::compute_field_union(const std::vector<ObjectObservation>& objects) {
    std::set<uint32_t> ids;
    for (size_t idx : object_indices) {
        ids.insert(objects[idx].field_ids.begin(),
                   objects[idx].field_ids.end());
    }
    field_union.assign(ids.begin(), ids.end());
}

double jaccard_similarity(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.empty() && b.empty()) return 1.0;

    // Merge-style scan on sorted integer vectors
    size_t intersection_size = 0;
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) {
            ++intersection_size;
            ++i;
            ++j;
        } else if (a[i] < b[j]) {
            ++i;
        } else {
            ++j;
        }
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
        std::vector<uint32_t> field_set;  // sorted
        std::vector<size_t> object_indices;
    };

    std::map<std::vector<uint32_t>, std::vector<size_t>> field_set_map;
    for (size_t i = 0; i < objects.size(); ++i) {
        field_set_map[objects[i].field_ids].push_back(i);
    }

    // Build groups
    std::vector<FieldSetGroup> groups;
    groups.reserve(field_set_map.size());
    for (auto& [field_set, indices] : field_set_map) {
        groups.push_back({field_set, std::move(indices)});
    }

    // Step 2: Heap-based agglomerative clustering on the distinct groups.
    const size_t n = groups.size();

    // Track which clusters are still active (not merged into another).
    std::vector<bool> active(n, true);

    // Each cluster's current member group indices.
    std::vector<std::vector<size_t>> cluster_members(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_members[i] = {i};
    }

    // Each cluster's current field-set union.
    std::vector<std::vector<uint32_t>> cluster_field_unions(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_field_unions[i] = groups[i].field_set;
    }

    // Max-heap of (similarity, i, j) where i < j.
    struct HeapEntry {
        double similarity;
        size_t i;
        size_t j;
        bool operator<(const HeapEntry& other) const {
            return similarity < other.similarity; // max-heap by similarity
        }
    };

    std::priority_queue<HeapEntry> heap;

    // Pre-compute all above-threshold pairwise similarities.
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            double sim = jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
            if (sim >= threshold) {
                heap.push({sim, i, j});
            }
        }
    }

    // Merge loop: pop best pair, skip stale entries, merge, push updates.
    while (!heap.empty()) {
        auto [sim, ci, cj] = heap.top();
        heap.pop();

        // Skip if either cluster was already merged away.
        if (!active[ci] || !active[cj]) continue;

        // Stale check: recompute and verify.
        double current_sim = jaccard_similarity(cluster_field_unions[ci], cluster_field_unions[cj]);
        if (current_sim < threshold) continue;

        // Merge cj into ci.
        for (size_t gi : cluster_members[cj]) {
            cluster_members[ci].push_back(gi);
        }
        // Union of sorted vectors
        std::vector<uint32_t> merged;
        std::set_union(cluster_field_unions[ci].begin(), cluster_field_unions[ci].end(),
                       cluster_field_unions[cj].begin(), cluster_field_unions[cj].end(),
                       std::back_inserter(merged));
        cluster_field_unions[ci] = std::move(merged);
        active[cj] = false;

        // Push updated similarities between merged ci and all other active clusters.
        for (size_t k = 0; k < n; ++k) {
            if (k == ci || !active[k]) continue;
            double new_sim = jaccard_similarity(cluster_field_unions[ci], cluster_field_unions[k]);
            if (new_sim >= threshold) {
                heap.push({new_sim, std::min(ci, k), std::max(ci, k)});
            }
        }
    }

    // Step 3: Build IndexCluster results from active clusters.
    std::vector<IndexCluster> result;
    for (size_t ci = 0; ci < n; ++ci) {
        if (!active[ci]) continue;
        IndexCluster ic;
        for (size_t gi : cluster_members[ci]) {
            for (size_t oi : groups[gi].object_indices) {
                ic.object_indices.push_back(oi);
            }
        }
        ic.field_union = std::move(cluster_field_unions[ci]);
        result.push_back(std::move(ic));
    }

    return result;
}

} // namespace autoschema
