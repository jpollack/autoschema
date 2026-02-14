// src/analysis/statistics.cpp
#include "analysis/statistics.h"
#include "analysis/string_format_detector.h"
#include "analysis/cardinality_classifier.h"
#include <nlohmann/json.hpp>
#include <unordered_set>
#include <unordered_map>
#include <array>
#include <cmath>
#include <algorithm>
#include <limits>

using json = nlohmann::json;

namespace autoschema {

int StatisticsComputer::compute(TypeRegistry& registry) {
    for (size_t i = 0; i < registry.size(); ++i) {
        auto& type = registry.at_mut(i);
        for (const auto& field_name : type.field_union) {
            compute_field_stats(type, field_name);
        }
    }
    return 0;
}

void StatisticsComputer::compute_field_stats(RegisteredType& type,
                                              const std::string& field_name) {
    FieldDescriptor fd;

    // --- Single-pass accumulators ---
    size_t present_count = 0;
    size_t null_count = 0;
    size_t string_count = 0;
    size_t number_count = 0;
    size_t boolean_count = 0;
    size_t array_count = 0;
    size_t object_count = 0;

    // String accumulators
    std::unordered_map<std::string, size_t> string_counts;
    size_t min_str_len = SIZE_MAX;
    size_t max_str_len = 0;

    // Number accumulators
    double nmin = std::numeric_limits<double>::infinity();
    double nmax = -std::numeric_limits<double>::infinity();
    double nsum = 0.0;
    bool all_int = true;
    std::unordered_set<double> unique_nums;

    // Boolean accumulator
    size_t true_count = 0;

    // Array accumulators
    size_t lmin = SIZE_MAX;
    size_t lmax = 0;
    size_t lsum = 0;
    std::array<size_t, 6> elem_type_counts = {};  // string=0,number=1,boolean=2,null=3,array=4,object=5
    size_t total_elements = 0;

    // --- Single pass over type.object_ptrs ---
    for (const auto* obs_ptr : type.object_ptrs) {
        const auto& obs = *obs_ptr;
        if (obs.field_names.count(field_name) == 0) continue;
        present_count++;

        auto vit = obs.field_values.find(field_name);
        if (vit == obs.field_values.end()) continue;

        const auto& val = vit->second;

        if (val.is_null()) {
            null_count++;
        } else if (val.is_string()) {
            string_count++;
            const std::string& s = val.get_ref<const std::string&>();
            string_counts[s]++;
            if (s.size() < min_str_len) min_str_len = s.size();
            if (s.size() > max_str_len) max_str_len = s.size();
        } else if (val.is_number()) {
            number_count++;
            double v = val.get<double>();
            if (v < nmin) nmin = v;
            if (v > nmax) nmax = v;
            nsum += v;
            unique_nums.insert(v);
            if (!std::isfinite(v) || std::floor(v) != v) all_int = false;
        } else if (val.is_boolean()) {
            boolean_count++;
            if (val.get<bool>()) true_count++;
        } else if (val.is_array()) {
            array_count++;
            size_t len = val.size();
            if (len < lmin) lmin = len;
            if (len > lmax) lmax = len;
            lsum += len;
            for (const auto& elem : val) {
                total_elements++;
                if (elem.is_string()) elem_type_counts[0]++;
                else if (elem.is_number()) elem_type_counts[1]++;
                else if (elem.is_boolean()) elem_type_counts[2]++;
                else if (elem.is_null()) elem_type_counts[3]++;
                else if (elem.is_array()) elem_type_counts[4]++;
                else if (elem.is_object()) elem_type_counts[5]++;
            }
        } else if (val.is_object()) {
            object_count++;
        }
    }

    // --- Post-loop: compute derived statistics ---

    fd.presence = type.count > 0
        ? static_cast<double>(present_count) / static_cast<double>(type.count)
        : 0.0;
    fd.count = present_count - null_count;

    // Determine type(s)
    size_t non_null = fd.count;
    std::vector<std::pair<std::string, size_t>> type_counts;
    if (string_count > 0) type_counts.push_back({"string", string_count});
    if (number_count > 0) type_counts.push_back({"number", number_count});
    if (boolean_count > 0) type_counts.push_back({"boolean", boolean_count});
    if (array_count > 0) type_counts.push_back({"array", array_count});
    if (object_count > 0) type_counts.push_back({"object", object_count});

    if (type_counts.empty()) {
        fd.is_uniform_type = true;
        fd.uniform_type.is_primitive = true;
        fd.uniform_type.primitive_name = "null";
    } else if (type_counts.size() == 1 && null_count == 0) {
        fd.is_uniform_type = true;
        fd.uniform_type.is_primitive = true;
        fd.uniform_type.primitive_name = type_counts[0].first;
        if (type_counts[0].first == "object") {
            auto ref_it = type.field_type_refs.find(field_name);
            if (ref_it != type.field_type_refs.end()) {
                fd.uniform_type.is_primitive = false;
                fd.uniform_type.type_index = ref_it->second;
            }
        }
    } else if (type_counts.size() == 1 && null_count > 0) {
        fd.is_uniform_type = false;
        size_t total_with_null = non_null + null_count;
        TypeFrequency tf;
        tf.type_ref.is_primitive = true;
        tf.type_ref.primitive_name = type_counts[0].first;
        if (type_counts[0].first == "object") {
            auto ref_it = type.field_type_refs.find(field_name);
            if (ref_it != type.field_type_refs.end()) {
                tf.type_ref.is_primitive = false;
                tf.type_ref.type_index = ref_it->second;
            }
        }
        tf.frequency = total_with_null > 0
            ? static_cast<double>(non_null) / static_cast<double>(total_with_null)
            : 0.0;
        fd.mixed_types.push_back(tf);

        TypeFrequency tf_null;
        tf_null.type_ref.is_primitive = true;
        tf_null.type_ref.primitive_name = "null";
        tf_null.frequency = total_with_null > 0
            ? static_cast<double>(null_count) / static_cast<double>(total_with_null)
            : 0.0;
        fd.mixed_types.push_back(tf_null);
    } else if (type_counts.size() > 1) {
        fd.is_uniform_type = false;
        size_t total = non_null + null_count;
        for (const auto& [tname, tcount] : type_counts) {
            TypeFrequency tf;
            tf.type_ref.is_primitive = true;
            tf.type_ref.primitive_name = tname;
            tf.frequency = total > 0
                ? static_cast<double>(tcount) / static_cast<double>(total)
                : 0.0;
            fd.mixed_types.push_back(tf);
        }
    }

    // String stats (post-loop)
    if (string_count > 0) {
        fd.has_string_stats = true;
        fd.unique_values = string_counts.size();
        fd.min_length = min_str_len == SIZE_MAX ? 0 : min_str_len;
        fd.max_length = max_str_len;

        // Build unique keys vector for format detection — if all unique values
        // match a format, all duplicates trivially match too.
        std::vector<std::string> unique_strings_vec;
        unique_strings_vec.reserve(string_counts.size());
        for (const auto& [s, _] : string_counts) {
            unique_strings_vec.push_back(s);
        }
        fd.format = StringFormatDetector::detect(unique_strings_vec);

        Cardinality card = CardinalityClassifier::classify(
            string_counts.size(), string_count, cardinality_threshold_, categorical_ratio_);
        fd.cardinality = card;
        if (card == Cardinality::constant || card == Cardinality::categorical) {
            for (const auto& [val, cnt] : string_counts) {
                fd.value_distribution[val] =
                    static_cast<double>(cnt) / static_cast<double>(string_count);
            }
        }

        size_t samples_to_take = std::min(string_counts.size(), sample_count_);
        fd.sample_values.reserve(samples_to_take);
        auto it = string_counts.begin();
        for (size_t i = 0; i < samples_to_take; ++i, ++it) {
            fd.sample_values.push_back(it->first);
        }
        std::sort(fd.sample_values.begin(), fd.sample_values.end());
    }

    // Number stats (post-loop)
    if (number_count > 0) {
        fd.has_number_stats = true;
        fd.num_min = nmin;
        fd.num_max = nmax;
        fd.num_mean = nsum / static_cast<double>(number_count);
        fd.is_integer = all_int;
        fd.num_unique_values = unique_nums.size();
    }

    // Boolean stats (post-loop)
    if (boolean_count > 0) {
        fd.has_boolean_stats = true;
        fd.true_rate = static_cast<double>(true_count) / static_cast<double>(boolean_count);
    }

    // Array stats (post-loop)
    if (array_count > 0) {
        fd.has_array_stats = true;
        fd.length_min = lmin == SIZE_MAX ? 0 : lmin;
        fd.length_max = lmax;
        fd.length_mean = static_cast<double>(lsum) / static_cast<double>(array_count);

        // Map array index back to type name
        static const char* type_names[] = {"string", "number", "boolean", "null", "array", "object"};

        // Count how many distinct element types exist
        size_t distinct_types = 0;
        for (size_t k = 0; k < 6; ++k) {
            if (elem_type_counts[k] > 0) distinct_types++;
        }

        if (distinct_types == 0) {
            fd.has_uniform_element_type = true;
            fd.uniform_element_type.is_primitive = true;
            fd.uniform_element_type.primitive_name = "unknown";
        } else if (distinct_types == 1) {
            fd.has_uniform_element_type = true;
            // Find the single type
            size_t type_idx = 0;
            for (size_t k = 0; k < 6; ++k) {
                if (elem_type_counts[k] > 0) { type_idx = k; break; }
            }
            const std::string elem_type_name = type_names[type_idx];
            if (elem_type_name == "object") {
                auto ref_it = type.array_element_type_refs.find(field_name);
                if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() == 1) {
                    fd.uniform_element_type.is_primitive = false;
                    fd.uniform_element_type.type_index = ref_it->second[0];
                } else if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() > 1) {
                    fd.has_uniform_element_type = false;
                    for (size_t tidx : ref_it->second) {
                        TypeFrequency tf;
                        tf.type_ref.is_primitive = false;
                        tf.type_ref.type_index = tidx;
                        tf.frequency = 1.0 / static_cast<double>(ref_it->second.size());
                        fd.mixed_element_types.push_back(tf);
                    }
                } else {
                    fd.uniform_element_type.is_primitive = true;
                    fd.uniform_element_type.primitive_name = "object";
                }
            } else {
                fd.uniform_element_type.is_primitive = true;
                fd.uniform_element_type.primitive_name = elem_type_name;
            }
        } else {
            fd.has_uniform_element_type = false;
            for (size_t k = 0; k < 6; ++k) {
                if (elem_type_counts[k] == 0) continue;
                const std::string tname = type_names[k];
                if (tname == "object") {
                    auto ref_it = type.array_element_type_refs.find(field_name);
                    if (ref_it != type.array_element_type_refs.end()) {
                        double per_type_count = static_cast<double>(elem_type_counts[k]) /
                                                static_cast<double>(ref_it->second.size());
                        for (size_t tidx : ref_it->second) {
                            TypeFrequency tf;
                            tf.type_ref.is_primitive = false;
                            tf.type_ref.type_index = tidx;
                            tf.frequency = total_elements > 0
                                ? per_type_count / static_cast<double>(total_elements)
                                : 0.0;
                            fd.mixed_element_types.push_back(tf);
                        }
                        continue;
                    }
                }
                TypeFrequency tf;
                tf.type_ref.is_primitive = true;
                tf.type_ref.primitive_name = tname;
                tf.frequency = total_elements > 0
                    ? static_cast<double>(elem_type_counts[k]) / static_cast<double>(total_elements)
                    : 0.0;
                fd.mixed_element_types.push_back(tf);
            }
        }
    }

    // Refine "number" to "integer" when all values are whole numbers
    if (fd.is_uniform_type && fd.has_number_stats && fd.is_integer) {
        fd.uniform_type.primitive_name = "integer";
    }

    type.field_descriptors[field_name] = std::move(fd);
}

} // namespace autoschema
