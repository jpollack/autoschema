// src/analysis/value_refinement.cpp
#include "analysis/value_refinement.h"
#include "analysis/extracted_value.h"
#include "analysis/discriminator.h"
#include <algorithm>
#include <set>

namespace autoschema {

std::vector<IndexCluster> refine_by_values(const IndexCluster& cluster,
                                            const std::vector<ObjectObservation>& objects,
                                            const StringInternTable& intern,
                                            const DiscriminatorConfig& dc) {
    if (cluster.object_indices.size() < 2) {
        return {cluster};
    }

    for (uint32_t field_id : cluster.field_union) {
        // Count how many cluster objects have this field as a string
        std::set<std::string> unique_values;
        for (size_t idx : cluster.object_indices) {
            auto it = ev_find(objects[idx].field_values, field_id);
            if (it == objects[idx].field_values.end()) continue;
            if (!ev_is_string(it->second)) continue;
            unique_values.insert(std::string(ev_get_string(it->second)));
            if (unique_values.size() > dc.max_cardinality) break;
        }

        if (unique_values.size() < 2 || unique_values.size() > dc.max_cardinality) continue;

        double ratio = static_cast<double>(unique_values.size()) / cluster.object_indices.size();
        if (ratio > 0.5) continue;

        // Partition this cluster's indices by the field value
        std::unordered_map<std::string, std::vector<size_t>> partitions;
        for (size_t idx : cluster.object_indices) {
            auto it = ev_find(objects[idx].field_values, field_id);
            if (it == objects[idx].field_values.end() || !ev_is_string(it->second)) {
                partitions[""].push_back(idx);
            } else {
                partitions[std::string(ev_get_string(it->second))].push_back(idx);
            }
        }

        // Extract missing partition
        std::vector<size_t> missing_indices;
        auto empty_it = partitions.find("");
        if (empty_it != partitions.end()) {
            missing_indices = std::move(empty_it->second);
            partitions.erase(empty_it);
        }

        if (partitions.size() < 2) continue;

        // Measure distinctness
        double distinctness = measure_partition_distinctness(partitions, objects);
        if (distinctness >= dc.min_distinctness) {
            std::vector<IndexCluster> result;
            for (auto& [val, indices] : partitions) {
                IndexCluster ic;
                ic.object_indices = std::move(indices);
                ic.compute_field_union(objects);
                ic.confidence = 1.0;
                ic.confidence_is_set = true;
                result.push_back(std::move(ic));
            }
            // Sort clusters by first object index for deterministic output
            std::sort(result.begin(), result.end(),
                      [](const IndexCluster& a, const IndexCluster& b) {
                          if (a.object_indices.empty()) return false;
                          if (b.object_indices.empty()) return true;
                          return a.object_indices[0] < b.object_indices[0];
                      });
            // Add missing indices to largest cluster
            if (!missing_indices.empty() && !result.empty()) {
                size_t largest = 0;
                for (size_t i = 1; i < result.size(); ++i) {
                    if (result[i].object_indices.size() > result[largest].object_indices.size()) {
                        largest = i;
                    }
                }
                for (size_t idx : missing_indices) {
                    result[largest].object_indices.push_back(idx);
                }
                result[largest].compute_field_union(objects);
            }
            return result;
        }
    }

    return {cluster};
}

} // namespace autoschema
