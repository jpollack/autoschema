// src/analysis/discriminator.cpp
#include "analysis/discriminator.h"
#include "analysis/extracted_value.h"
#include "analysis/jaccard_cluster.h"
#include <algorithm>
#include <set>

namespace autoschema {

std::unordered_map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    uint32_t field_id) {

    std::unordered_map<std::string, std::vector<size_t>> result;
    for (size_t i = 0; i < objects.size(); ++i) {
        auto it = ev_find(objects[i].field_values, field_id);
        if (it == objects[i].field_values.end() || !ev_is_string(it->second)) {
            result[""].push_back(i);
        } else {
            result[std::string(ev_get_string(it->second))].push_back(i);
        }
    }
    return result;
}

double measure_partition_distinctness(
    const std::unordered_map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects) {

    if (partitions.size() < 2) return 0.0;

    // Compute the field-set union for each partition as sorted vector<uint32_t>
    std::vector<std::vector<uint32_t>> field_sets;
    for (const auto& [val, indices] : partitions) {
        std::set<uint32_t> fs;
        for (size_t idx : indices) {
            fs.insert(objects[idx].field_ids.begin(), objects[idx].field_ids.end());
        }
        field_sets.emplace_back(fs.begin(), fs.end());
    }

    // Average pairwise distance
    double total = 0.0;
    size_t pair_count = 0;
    for (size_t i = 0; i < field_sets.size(); ++i) {
        for (size_t j = i + 1; j < field_sets.size(); ++j) {
            double sim = jaccard_similarity(field_sets[i], field_sets[j]);
            total += (1.0 - sim);
            ++pair_count;
        }
    }
    return pair_count > 0 ? total / pair_count : 0.0;
}

std::optional<uint32_t> find_discriminator(
    const std::vector<ObjectObservation>& objects,
    const StringInternTable& intern,
    const DiscriminatorConfig& dc) {

    if (objects.size() < 2) return std::nullopt;

    // Collect all field IDs across all objects
    std::set<uint32_t> all_fields;
    for (const auto& obs : objects) {
        all_fields.insert(obs.field_ids.begin(), obs.field_ids.end());
    }

    uint32_t best_field_id = UINT32_MAX;
    double best_distinctness = 0.0;

    for (uint32_t field_id : all_fields) {
        // Check presence >= min_presence
        size_t present_count = 0;
        for (const auto& obs : objects) {
            if (std::binary_search(obs.field_ids.begin(), obs.field_ids.end(), field_id))
                ++present_count;
        }
        double presence = static_cast<double>(present_count) / objects.size();
        if (presence < dc.min_presence) continue;

        // Check all present values are strings
        bool all_strings = true;
        std::set<std::string> unique_values;
        for (const auto& obs : objects) {
            auto it = ev_find(obs.field_values, field_id);
            if (it == obs.field_values.end()) continue;
            if (!ev_is_string(it->second)) {
                all_strings = false;
                break;
            }
            unique_values.insert(std::string(ev_get_string(it->second)));
        }
        if (!all_strings) continue;

        // Check cardinality
        if (unique_values.size() < 2 || unique_values.size() > dc.max_cardinality) continue;

        auto partitions = partition_by_field(objects, field_id);
        partitions.erase("");
        if (partitions.size() < 2) continue;
        double distinctness = measure_partition_distinctness(partitions, objects);
        if (distinctness > best_distinctness) {
            best_distinctness = distinctness;
            best_field_id = field_id;
        }
    }

    if (best_distinctness >= dc.min_distinctness && best_field_id != UINT32_MAX) {
        return best_field_id;
    }
    return std::nullopt;
}

} // namespace autoschema
