// src/analysis/statistics.cpp
#include "analysis/statistics.h"
#include "analysis/string_format_detector.h"
#include "analysis/cardinality_classifier.h"
#include <nlohmann/json.hpp>
#include <set>
#include <map>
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

    // Count presence and collect values by JSON type
    size_t present_count = 0;
    size_t null_count = 0;
    size_t string_count = 0;
    size_t number_count = 0;
    size_t boolean_count = 0;
    size_t array_count = 0;
    size_t object_count = 0;

    for (const auto& obs : type.objects) {
        if (obs.field_names.count(field_name) == 0) continue;
        present_count++;

        auto vit = obs.field_values.find(field_name);
        if (vit == obs.field_values.end()) continue;

        const auto& val = vit->second;
        if (val.is_null()) { null_count++; }
        else if (val.is_string()) { string_count++; }
        else if (val.is_number()) { number_count++; }
        else if (val.is_boolean()) { boolean_count++; }
        else if (val.is_array()) { array_count++; }
        else if (val.is_object()) { object_count++; }
    }

    fd.presence = type.count > 0
        ? static_cast<double>(present_count) / static_cast<double>(type.count)
        : 0.0;
    fd.count = present_count - null_count;  // non-null observations

    // Determine type(s)
    size_t non_null = fd.count;
    std::vector<std::pair<std::string, size_t>> type_counts;
    if (string_count > 0) type_counts.push_back({"string", string_count});
    if (number_count > 0) type_counts.push_back({"number", number_count});
    if (boolean_count > 0) type_counts.push_back({"boolean", boolean_count});
    if (array_count > 0) type_counts.push_back({"array", array_count});
    if (object_count > 0) type_counts.push_back({"object", object_count});

    if (type_counts.empty()) {
        // All values are null (or field never present with a non-null value)
        fd.is_uniform_type = true;
        fd.uniform_type.is_primitive = true;
        fd.uniform_type.primitive_name = "null";
    } else if (type_counts.size() == 1 && null_count == 0) {
        fd.is_uniform_type = true;
        {
            fd.uniform_type.is_primitive = true;
            fd.uniform_type.primitive_name = type_counts[0].first;
            if (type_counts[0].first == "object") {
                auto ref_it = type.field_type_refs.find(field_name);
                if (ref_it != type.field_type_refs.end()) {
                    fd.uniform_type.is_primitive = false;
                    fd.uniform_type.type_index = ref_it->second;
                }
            }
        }
    } else if (type_counts.size() == 1 && null_count > 0) {
        // One type + null => mixed types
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

    // String stats
    if (string_count > 0) {
        fd.has_string_stats = true;
        std::set<std::string> unique_strings;
        std::vector<std::string> all_strings;
        size_t min_len = SIZE_MAX;
        size_t max_len = 0;

        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_string()) continue;
            const std::string& s = vit->second.get_ref<const std::string&>();
            all_strings.push_back(s);
            unique_strings.insert(s);
            if (s.size() < min_len) min_len = s.size();
            if (s.size() > max_len) max_len = s.size();
        }

        fd.unique_values = unique_strings.size();
        fd.min_length = min_len == SIZE_MAX ? 0 : min_len;
        fd.max_length = max_len;

        // Format detection
        fd.format = StringFormatDetector::detect(all_strings);

        // Cardinality classification
        Cardinality card = CardinalityClassifier::classify(unique_strings, string_count, cardinality_threshold_, categorical_ratio_);
        fd.cardinality = card;
        if (card == Cardinality::constant || card == Cardinality::categorical) {
            // Compute value distribution
            std::map<std::string, size_t> counts;
            for (const auto& s : all_strings) {
                counts[s]++;
            }
            for (const auto& [val, cnt] : counts) {
                fd.value_distribution[val] =
                    static_cast<double>(cnt) / static_cast<double>(string_count);
            }
        }

        // Sample values (up to sample_count_ unique values)
        size_t samples_to_take = std::min(unique_strings.size(), sample_count_);
        auto it = unique_strings.begin();
        for (size_t i = 0; i < samples_to_take; ++i, ++it) {
            fd.sample_values.push_back(*it);
        }
    }

    // Number stats
    if (number_count > 0) {
        fd.has_number_stats = true;
        double nmin = std::numeric_limits<double>::infinity();
        double nmax = -std::numeric_limits<double>::infinity();
        double nsum = 0.0;
        bool all_int = true;
        std::set<double> unique_nums;

        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_number()) continue;
            double v = vit->second.get<double>();
            if (v < nmin) nmin = v;
            if (v > nmax) nmax = v;
            nsum += v;
            unique_nums.insert(v);
            if (!std::isfinite(v) || std::floor(v) != v) all_int = false;
        }

        fd.num_min = nmin;
        fd.num_max = nmax;
        fd.num_mean = number_count > 0 ? nsum / static_cast<double>(number_count) : 0.0;
        fd.is_integer = all_int;
        fd.num_unique_values = unique_nums.size();
    }

    // Boolean stats
    if (boolean_count > 0) {
        fd.has_boolean_stats = true;
        size_t true_count = 0;
        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_boolean()) continue;
            if (vit->second.get<bool>()) true_count++;
        }
        fd.true_rate = boolean_count > 0
            ? static_cast<double>(true_count) / static_cast<double>(boolean_count)
            : 0.0;
    }

    // Array stats
    if (array_count > 0) {
        fd.has_array_stats = true;
        size_t lmin = SIZE_MAX;
        size_t lmax = 0;
        size_t lsum = 0;

        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_array()) continue;
            size_t len = vit->second.size();
            if (len < lmin) lmin = len;
            if (len > lmax) lmax = len;
            lsum += len;
        }

        fd.length_min = lmin == SIZE_MAX ? 0 : lmin;
        fd.length_max = lmax;
        fd.length_mean = array_count > 0
            ? static_cast<double>(lsum) / static_cast<double>(array_count)
            : 0.0;

        // Determine element types
        std::map<std::string, size_t> elem_type_counts;
        size_t total_elements = 0;
        for (const auto& obs : type.objects) {
            auto vit = obs.field_values.find(field_name);
            if (vit == obs.field_values.end()) continue;
            if (!vit->second.is_array()) continue;
            for (const auto& elem : vit->second) {
                total_elements++;
                if (elem.is_string()) elem_type_counts["string"]++;
                else if (elem.is_number()) elem_type_counts["number"]++;
                else if (elem.is_boolean()) elem_type_counts["boolean"]++;
                else if (elem.is_null()) elem_type_counts["null"]++;
                else if (elem.is_object()) elem_type_counts["object"]++;
                else if (elem.is_array()) elem_type_counts["array"]++;
            }
        }

        if (elem_type_counts.empty()) {
            // Always-empty arrays: no elements observed, element type is unknown
            fd.has_uniform_element_type = true;
            fd.uniform_element_type.is_primitive = true;
            fd.uniform_element_type.primitive_name = "unknown";
        } else if (elem_type_counts.size() == 1) {
            fd.has_uniform_element_type = true;
            const std::string& elem_type_name = elem_type_counts.begin()->first;
            if (elem_type_name == "object") {
                auto ref_it = type.array_element_type_refs.find(field_name);
                if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() == 1) {
                    fd.uniform_element_type.is_primitive = false;
                    fd.uniform_element_type.type_index = ref_it->second[0];
                } else if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() > 1) {
                    // Polymorphic: multiple registered types in this array.
                    // Frequency is an equal-split approximation — we know the total
                    // "object" count but not per-type counts without re-examining elements.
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
        } else if (elem_type_counts.size() > 1) {
            fd.has_uniform_element_type = false;
            for (const auto& [tname, tcount] : elem_type_counts) {
                if (tname == "object") {
                    auto ref_it = type.array_element_type_refs.find(field_name);
                    if (ref_it != type.array_element_type_refs.end()) {
                        // Equal-split approximation: total object count divided evenly
                        // among registered types (actual per-type counts not available).
                        double per_type_count = static_cast<double>(tcount) / static_cast<double>(ref_it->second.size());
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
                    ? static_cast<double>(tcount) / static_cast<double>(total_elements)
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
