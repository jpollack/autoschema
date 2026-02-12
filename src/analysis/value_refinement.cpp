// src/analysis/value_refinement.cpp
#include "analysis/value_refinement.h"
#include "analysis/discriminator.h"
#include <set>
#include <map>

namespace autoschema {

std::vector<TypeCluster> refine_by_values(const TypeCluster& cluster,
                                          const DiscriminatorConfig& dc) {
    if (cluster.objects.size() < 2) {
        return {cluster};
    }

    // For each string field with low cardinality, check if partitions have different field sets
    for (const auto& field : cluster.field_union) {
        // Count how many objects have this field as a string
        std::set<std::string> unique_values;
        for (const auto& obs : cluster.objects) {
            auto it = obs.field_values.find(field);
            if (it == obs.field_values.end()) continue;
            if (!it->second.is_string()) continue;
            unique_values.insert(it->second.get<std::string>());
            if (unique_values.size() > dc.max_cardinality) break;
        }

        // Skip if not low cardinality or not enough values
        if (unique_values.size() < 2 || unique_values.size() > dc.max_cardinality) continue;

        // Skip if too many unique values relative to total objects (not enum-like)
        double ratio = static_cast<double>(unique_values.size()) / cluster.objects.size();
        if (ratio > 0.5) continue;

        // Partition by this field
        auto partitions = partition_by_field(cluster.objects, field);

        // Extract and remove the "" (missing/non-string) partition from consideration
        std::vector<ObjectObservation> missing_objects;
        auto empty_it = partitions.find("");
        if (empty_it != partitions.end()) {
            missing_objects = std::move(empty_it->second);
            partitions.erase(empty_it);
        }

        if (partitions.size() < 2) continue;

        // Measure distinctness
        double distinctness = measure_partition_distinctness(partitions);
        if (distinctness >= dc.min_distinctness) {
            // Split the cluster
            std::vector<TypeCluster> result;
            for (auto& [val, obs_list] : partitions) {
                TypeCluster tc;
                tc.objects = std::move(obs_list);
                tc.compute_field_union();
                tc.confidence = 1.0;
                tc.confidence_is_set = true;
                result.push_back(std::move(tc));
            }
            // Add back objects from the "" group (if any) to the largest cluster
            if (!missing_objects.empty() && !result.empty()) {
                size_t largest = 0;
                for (size_t i = 1; i < result.size(); ++i) {
                    if (result[i].objects.size() > result[largest].objects.size()) {
                        largest = i;
                    }
                }
                for (auto& obs : missing_objects) {
                    result[largest].objects.push_back(std::move(obs));
                }
                result[largest].compute_field_union();
            }
            return result;
        }
    }

    return {cluster};
}

} // namespace autoschema
