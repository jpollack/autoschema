// src/analysis/statistics.cpp
#include "analysis/statistics.h"
#include "analysis/extracted_value.h"
#include "analysis/string_format_detector.h"
#include "analysis/cardinality_classifier.h"
#include "analysis/numeric_format_detector.h"
#include "analysis/field_role_detector.h"
#include <unordered_set>
#include <unordered_map>
#include <array>
#include <cmath>
#include <algorithm>
#include <limits>
#include <future>

namespace autoschema {

int StatisticsComputer::compute(TypeRegistry& registry, const StringInternTable& intern) {
    size_t n = registry.size();

    if (n < parallel_threshold_ || n <= 1) {
        // Sequential path
        for (size_t i = 0; i < n; ++i) {
            auto& type = registry.at_mut(i);
            for (uint32_t field_id : type.field_union) {
                compute_field_stats(type, field_id, intern, registry);
            }
            detect_sparse_fields(type);
        }
        return 0;
    }

    // Parallel path: one async task per type
    std::vector<std::future<void>> futures;
    futures.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        futures.push_back(std::async(std::launch::async, [this, &registry, &intern, i]() {
            auto& type = registry.at_mut(i);
            for (uint32_t field_id : type.field_union) {
                compute_field_stats(type, field_id, intern, registry);
            }
            detect_sparse_fields(type);
        }));
    }
    for (auto& f : futures) {
        f.get();
    }

    return 0;
}

void StatisticsComputer::compute_field_stats(RegisteredType& type,
                                              uint32_t field_id,
                                              const StringInternTable& intern,
                                              const TypeRegistry& registry) {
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
    size_t empty_str_count = 0;

    // Number accumulators
    double nmin = std::numeric_limits<double>::infinity();
    double nmax = -std::numeric_limits<double>::infinity();
    double nsum = 0.0;
    bool all_int = true;
    std::unordered_set<double> unique_nums;

    // Welford's online algorithm accumulators
    double welford_mean = 0.0;
    double welford_m2 = 0.0;
    size_t welford_n = 0;

    // Reservoir sampling for percentiles
    static constexpr size_t RESERVOIR_SIZE = 1000;
    std::vector<double> reservoir;
    reservoir.reserve(RESERVOIR_SIZE);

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
        auto vit = ev_find(obs.field_values, field_id);
        if (vit == obs.field_values.end()) continue;
        present_count++;

        const auto& val = vit->second;

        if (ev_is_null(val)) {
            null_count++;
        } else if (ev_is_string(val)) {
            string_count++;
            const std::string& s = ev_get_string(val);
            string_counts[s]++;
            if (s.empty()) empty_str_count++;
            if (s.size() < min_str_len) min_str_len = s.size();
            if (s.size() > max_str_len) max_str_len = s.size();
        } else if (ev_is_number(val)) {
            number_count++;
            double v = ev_get_number(val);
            if (v < nmin) nmin = v;
            if (v > nmax) nmax = v;
            nsum += v;
            unique_nums.insert(v);
            welford_n++;
            double delta = v - welford_mean;
            welford_mean += delta / static_cast<double>(welford_n);
            double delta2 = v - welford_mean;
            welford_m2 += delta * delta2;
            if (!std::isfinite(v) || std::floor(v) != v) all_int = false;
            // Reservoir sampling (Algorithm R)
            if (reservoir.size() < RESERVOIR_SIZE) {
                reservoir.push_back(v);
            } else {
                size_t hash = static_cast<size_t>(number_count) * 2654435761ULL;
                size_t j = hash % number_count;
                if (j < RESERVOIR_SIZE) {
                    reservoir[j] = v;
                }
            }
        } else if (ev_is_boolean(val)) {
            boolean_count++;
            if (ev_get_boolean(val)) true_count++;
        } else if (ev_is_array(val)) {
            array_count++;
            const auto& arr = ev_get_array(val);
            size_t len = arr.length;
            if (len < lmin) lmin = len;
            if (len > lmax) lmax = len;
            lsum += len;
            for (size_t k = 0; k < 6; ++k) {
                elem_type_counts[k] += arr.type_counts[k];
                total_elements += arr.type_counts[k];
            }
        } else if (ev_is_object(val)) {
            object_count++;
        }
    }

    // --- Post-loop: compute derived statistics ---

    fd.presence = type.count > 0
        ? static_cast<double>(present_count) / static_cast<double>(type.count)
        : 0.0;
    fd.count = present_count - null_count;
    fd.null_count = null_count;
    fd.null_rate = present_count > 0
        ? static_cast<double>(null_count) / static_cast<double>(present_count)
        : 0.0;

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
            auto ref_it = type.field_type_refs.find(field_id);
            if (ref_it != type.field_type_refs.end() && ref_it->second.size() == 1) {
                fd.uniform_type.is_primitive = false;
                fd.uniform_type.type_index = ref_it->second[0];
            } else if (ref_it != type.field_type_refs.end() && ref_it->second.size() > 1) {
                // Multi-type object field: emit mixed_types with count-based frequencies
                fd.is_uniform_type = false;
                size_t sum_counts = 0;
                for (size_t tidx : ref_it->second) {
                    sum_counts += registry.at(tidx).count;
                }
                for (size_t tidx : ref_it->second) {
                    TypeFrequency tf;
                    tf.type_ref.is_primitive = false;
                    tf.type_ref.type_index = tidx;
                    tf.frequency = sum_counts > 0
                        ? static_cast<double>(registry.at(tidx).count) / static_cast<double>(sum_counts)
                        : 0.0;
                    fd.mixed_types.push_back(tf);
                }
            }
        }
    } else if (type_counts.size() == 1 && null_count > 0) {
        fd.is_uniform_type = false;
        size_t total_with_null = non_null + null_count;
        TypeFrequency tf;
        tf.type_ref.is_primitive = true;
        tf.type_ref.primitive_name = type_counts[0].first;
        if (type_counts[0].first == "object") {
            auto ref_it = type.field_type_refs.find(field_id);
            if (ref_it != type.field_type_refs.end() && ref_it->second.size() == 1) {
                tf.type_ref.is_primitive = false;
                tf.type_ref.type_index = ref_it->second[0];
            } else if (ref_it != type.field_type_refs.end() && ref_it->second.size() > 1) {
                // Multi-type object + null: emit per-child-type entries plus null
                size_t sum_counts = 0;
                for (size_t tidx : ref_it->second) {
                    sum_counts += registry.at(tidx).count;
                }
                for (size_t tidx : ref_it->second) {
                    TypeFrequency child_tf;
                    child_tf.type_ref.is_primitive = false;
                    child_tf.type_ref.type_index = tidx;
                    double child_share = sum_counts > 0
                        ? static_cast<double>(registry.at(tidx).count) / static_cast<double>(sum_counts)
                        : 0.0;
                    child_tf.frequency = total_with_null > 0
                        ? child_share * static_cast<double>(non_null) / static_cast<double>(total_with_null)
                        : 0.0;
                    fd.mixed_types.push_back(child_tf);
                }
                TypeFrequency tf_null;
                tf_null.type_ref.is_primitive = true;
                tf_null.type_ref.primitive_name = "null";
                tf_null.frequency = total_with_null > 0
                    ? static_cast<double>(null_count) / static_cast<double>(total_with_null)
                    : 0.0;
                fd.mixed_types.push_back(tf_null);
                goto after_type_detection;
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
            if (tname == "object") {
                auto ref_it = type.field_type_refs.find(field_id);
                if (ref_it != type.field_type_refs.end() && !ref_it->second.empty()) {
                    // Expand object count into per-child-type entries
                    size_t sum_child_counts = 0;
                    for (size_t tidx : ref_it->second) {
                        sum_child_counts += registry.at(tidx).count;
                    }
                    for (size_t tidx : ref_it->second) {
                        TypeFrequency tf;
                        tf.type_ref.is_primitive = false;
                        tf.type_ref.type_index = tidx;
                        double child_share = sum_child_counts > 0
                            ? static_cast<double>(registry.at(tidx).count) / static_cast<double>(sum_child_counts)
                            : 0.0;
                        tf.frequency = total > 0
                            ? child_share * static_cast<double>(tcount) / static_cast<double>(total)
                            : 0.0;
                        fd.mixed_types.push_back(tf);
                    }
                    continue;
                }
            }
            TypeFrequency tf;
            tf.type_ref.is_primitive = true;
            tf.type_ref.primitive_name = tname;
            tf.frequency = total > 0
                ? static_cast<double>(tcount) / static_cast<double>(total)
                : 0.0;
            fd.mixed_types.push_back(tf);
        }
    }

    after_type_detection:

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

        // Empty string rate
        fd.empty_string_count = empty_str_count;
        fd.empty_string_rate = string_count > 0
            ? static_cast<double>(empty_str_count) / static_cast<double>(string_count)
            : 0.0;
    }

    // Number stats (post-loop)
    if (number_count > 0) {
        fd.has_number_stats = true;
        fd.num_min = nmin;
        fd.num_max = nmax;
        fd.num_mean = nsum / static_cast<double>(number_count);
        fd.is_integer = all_int;
        fd.num_unique_values = unique_nums.size();
        fd.stddev = (welford_n > 1)
            ? std::sqrt(welford_m2 / static_cast<double>(welford_n))
            : 0.0;

        // Numeric cardinality classification
        if (unique_nums.size() == 1) {
            fd.num_cardinality = "constant";
        } else if (unique_nums.size() == 2) {
            fd.num_cardinality = "binary";
        } else if (unique_nums.size() <= cardinality_threshold_ &&
                   static_cast<double>(unique_nums.size()) / static_cast<double>(number_count) <= categorical_ratio_) {
            fd.num_cardinality = "categorical";
        } else {
            fd.num_cardinality = "continuous";
        }

        // Numeric format detection
        std::string field_name = intern.resolve(field_id);
        fd.num_format = NumericFormatDetector::detect(
            fd.num_min, fd.num_max, fd.is_integer,
            number_count, field_name);

        // Percentile computation from reservoir
        if (!reservoir.empty()) {
            std::sort(reservoir.begin(), reservoir.end());
            size_t n = reservoir.size();
            fd.has_percentiles = true;
            fd.p50 = reservoir[n / 2];
            fd.p95 = reservoir[std::min(n - 1, static_cast<size_t>(n * 0.95))];
            fd.p99 = reservoir[std::min(n - 1, static_cast<size_t>(n * 0.99))];

            // Outlier detection: fraction of reservoir values > 3 stddev from mean
            if (welford_n >= 30 && fd.stddev > 0.0) {
                size_t outlier_count = 0;
                double threshold = 3.0 * fd.stddev;
                for (double v : reservoir) {
                    if (std::abs(v - welford_mean) > threshold) {
                        outlier_count++;
                    }
                }
                fd.estimated_outlier_rate = static_cast<double>(outlier_count) /
                                            static_cast<double>(n);
            }
        }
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
                auto ref_it = type.array_element_type_refs.find(field_id);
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
                    auto ref_it = type.array_element_type_refs.find(field_id);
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

    // Field role detection
    {
        std::string fname = intern.resolve(field_id);
        fd.field_role = FieldRoleDetector::detect(fname, fd);
    }

    type.field_descriptors[field_id] = std::move(fd);
}

void StatisticsComputer::detect_sparse_fields(RegisteredType& type) {
    if (type.field_descriptors.size() < 2) return;

    // Collect presences and compute median
    std::vector<double> presences;
    presences.reserve(type.field_descriptors.size());
    for (const auto& [fid, fd] : type.field_descriptors) {
        presences.push_back(fd.presence);
    }
    std::sort(presences.begin(), presences.end());
    double median = presences[presences.size() / 2];

    // Guard: only run when median >= 0.5 (skip when most fields have low presence)
    if (median < 0.5) return;

    double threshold = median * 0.3;
    for (auto& [fid, fd] : type.field_descriptors) {
        if (fd.presence < threshold) {
            fd.is_sparse = true;
        }
    }
}

void StatisticsComputer::generate_signatures(TypeRegistry& registry,
                                              const StringInternTable& intern) {
    constexpr size_t MAX_DISPLAY_FIELDS = 8;

    for (size_t i = 0; i < registry.size(); ++i) {
        auto& type = registry.at_mut(i);
        if (type.field_union.empty()) {
            type.signature = "{}";
            continue;
        }

        // Collect field names, sort by presence (descending), then alphabetically
        struct FieldEntry {
            std::string name;
            double presence;
        };
        std::vector<FieldEntry> entries;
        entries.reserve(type.field_union.size());
        for (uint32_t fid : type.field_union) {
            double pres = 0.0;
            auto it = type.field_descriptors.find(fid);
            if (it != type.field_descriptors.end()) {
                pres = it->second.presence;
            }
            entries.push_back({intern.resolve(fid), pres});
        }
        std::sort(entries.begin(), entries.end(), [](const FieldEntry& a, const FieldEntry& b) {
            if (a.presence != b.presence) return a.presence > b.presence;
            return a.name < b.name;
        });

        std::string sig = "{";
        size_t show = std::min(entries.size(), MAX_DISPLAY_FIELDS);
        for (size_t j = 0; j < show; ++j) {
            if (j > 0) sig += ", ";
            sig += entries[j].name;
        }
        if (entries.size() > MAX_DISPLAY_FIELDS) {
            sig += ", ...+" + std::to_string(entries.size() - MAX_DISPLAY_FIELDS);
        }
        sig += "}";
        type.signature = std::move(sig);
    }
}

} // namespace autoschema
