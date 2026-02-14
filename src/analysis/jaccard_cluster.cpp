// src/analysis/jaccard_cluster.cpp
#include "analysis/jaccard_cluster.h"
#include "analysis/dynamic_bitset.h"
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
                                           double threshold,
                                           size_t num_fields) {
    if (objects.empty()) return {};

    // Step 1: Group objects with identical field sets (deduplication optimization).
    std::map<std::vector<uint32_t>, std::vector<size_t>> field_set_map;
    for (size_t i = 0; i < objects.size(); ++i) {
        field_set_map[objects[i].field_ids].push_back(i);
    }

    struct FieldSetGroup {
        std::vector<uint32_t> field_set;  // sorted
        std::vector<size_t> object_indices;
    };

    std::vector<FieldSetGroup> groups;
    groups.reserve(field_set_map.size());
    for (auto& [field_set, indices] : field_set_map) {
        groups.push_back({field_set, std::move(indices)});
    }

    // Step 2: Heap-based agglomerative clustering on the distinct groups.
    const size_t n = groups.size();

    std::vector<bool> active(n, true);

    std::vector<std::vector<size_t>> cluster_members(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_members[i] = {i};
    }

    // Field-set unions (sorted vectors) — maintained for output.
    std::vector<std::vector<uint32_t>> cluster_field_unions(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_field_unions[i] = groups[i].field_set;
    }

    // Build bitsets for fast Jaccard computation.
    const bool use_bitset = (num_fields > 0);
    std::vector<DynamicBitset> bitsets;
    std::vector<size_t> popcounts;
    if (use_bitset) {
        bitsets.reserve(n);
        popcounts.resize(n);
        for (size_t i = 0; i < n; ++i) {
            DynamicBitset bs(num_fields);
            for (uint32_t id : cluster_field_unions[i]) {
                bs.set(id);
            }
            popcounts[i] = bs.popcount();
            bitsets.push_back(std::move(bs));
        }
    }

    // Jaccard helper — dispatches to bitset or merge-scan.
    auto compute_jaccard = [&](size_t i, size_t j) -> double {
        if (use_bitset) {
            return DynamicBitset::jaccard(bitsets[i], bitsets[j]);
        }
        return jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
    };

    // Early filter: Jaccard(a,b) <= min(|a|,|b|)/max(|a|,|b|), so skip if that < threshold.
    auto passes_size_filter = [&](size_t i, size_t j) -> bool {
        if (!use_bitset) return true;  // no filter without bitsets
        size_t pi = popcounts[i], pj = popcounts[j];
        if (pi > pj) std::swap(pi, pj);
        if (pj == 0) return true;  // both empty
        return static_cast<double>(pi) / static_cast<double>(pj) >= threshold;
    };

    struct HeapEntry {
        double similarity;
        size_t i;
        size_t j;
        bool operator<(const HeapEntry& other) const {
            return similarity < other.similarity;
        }
    };

    std::priority_queue<HeapEntry> heap;

    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            if (!passes_size_filter(i, j)) continue;
            double sim = compute_jaccard(i, j);
            if (sim >= threshold) {
                heap.push({sim, i, j});
            }
        }
    }

    while (!heap.empty()) {
        auto [sim, ci, cj] = heap.top();
        heap.pop();

        if (!active[ci] || !active[cj]) continue;

        double current_sim = compute_jaccard(ci, cj);
        if (current_sim < threshold) continue;

        // Merge cj into ci.
        for (size_t gi : cluster_members[cj]) {
            cluster_members[ci].push_back(gi);
        }

        // Union of sorted vectors (for output).
        std::vector<uint32_t> merged;
        std::set_union(cluster_field_unions[ci].begin(), cluster_field_unions[ci].end(),
                       cluster_field_unions[cj].begin(), cluster_field_unions[cj].end(),
                       std::back_inserter(merged));
        cluster_field_unions[ci] = std::move(merged);

        // Merge bitsets.
        if (use_bitset) {
            bitsets[ci] |= bitsets[cj];
            popcounts[ci] = bitsets[ci].popcount();
        }

        active[cj] = false;

        for (size_t k = 0; k < n; ++k) {
            if (k == ci || !active[k]) continue;
            if (!passes_size_filter(ci, k)) continue;
            double new_sim = compute_jaccard(ci, k);
            if (new_sim >= threshold) {
                heap.push({new_sim, std::min(ci, k), std::max(ci, k)});
            }
        }
    }

    // Step 3: Build IndexCluster results.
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
