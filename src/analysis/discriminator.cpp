// src/analysis/discriminator.cpp
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include <algorithm>
#include <set>

namespace autoschema {

std::map<std::string, std::vector<ObjectObservation>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    const std::string& field_name) {

    std::map<std::string, std::vector<ObjectObservation>> result;
    for (const auto& obs : objects) {
        auto it = obs.field_values.find(field_name);
        if (it == obs.field_values.end() || !it->second.is_string()) {
            result[""].push_back(obs);
        } else {
            result[it->second.get<std::string>()].push_back(obs);
        }
    }
    return result;
}

double measure_partition_distinctness(
    const std::map<std::string, std::vector<ObjectObservation>>& partitions) {

    if (partitions.size() < 2) return 0.0;

    // Compute the field-set union for each partition
    std::vector<std::set<std::string>> field_sets;
    for (const auto& [val, objects] : partitions) {
        std::set<std::string> fs;
        for (const auto& obs : objects) {
            fs.insert(obs.field_names.begin(), obs.field_names.end());
        }
        field_sets.push_back(std::move(fs));
    }

    // Average pairwise symmetric difference ratio:
    // For each pair, symmetric_diff_size / union_size.
    double total = 0.0;
    size_t pair_count = 0;
    for (size_t i = 0; i < field_sets.size(); ++i) {
        for (size_t j = i + 1; j < field_sets.size(); ++j) {
            double sim = jaccard_similarity(field_sets[i], field_sets[j]);
            total += (1.0 - sim);  // distance = 1 - similarity
            ++pair_count;
        }
    }
    return pair_count > 0 ? total / pair_count : 0.0;
}

std::optional<std::string> find_discriminator(
    const std::vector<ObjectObservation>& objects) {

    if (objects.size() < 2) return std::nullopt;

    // Collect all field names across all objects
    std::set<std::string> all_fields;
    for (const auto& obs : objects) {
        all_fields.insert(obs.field_names.begin(), obs.field_names.end());
    }

    std::string best_field;
    double best_distinctness = 0.0;
    double min_distinctness = 0.15;  // minimum threshold for "meaningfully different"

    for (const auto& field : all_fields) {
        // Check presence >= 95%
        size_t present_count = 0;
        for (const auto& obs : objects) {
            if (obs.field_names.count(field)) ++present_count;
        }
        double presence = static_cast<double>(present_count) / objects.size();
        if (presence < 0.95) continue;

        // Check all present values are strings
        bool all_strings = true;
        std::set<std::string> unique_values;
        for (const auto& obs : objects) {
            auto it = obs.field_values.find(field);
            if (it == obs.field_values.end()) continue;
            if (!it->second.is_string()) {
                all_strings = false;
                break;
            }
            unique_values.insert(it->second.get<std::string>());
        }
        if (!all_strings) continue;

        // Check cardinality: 2-50 unique values
        if (unique_values.size() < 2 || unique_values.size() > 50) continue;

        // Partition and measure distinctness (exclude objects missing this field)
        auto partitions = partition_by_field(objects, field);
        partitions.erase("");
        if (partitions.size() < 2) continue;
        double distinctness = measure_partition_distinctness(partitions);
        if (distinctness > best_distinctness) {
            best_distinctness = distinctness;
            best_field = field;
        }
    }

    if (best_distinctness >= min_distinctness) {
        return best_field;
    }
    return std::nullopt;
}

} // namespace autoschema
