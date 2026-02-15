// src/analysis/field_descriptor.h
#pragma once

#include <map>
#include <string>
#include <vector>
#include <cstddef>
#include <optional>
#include "analysis/cardinality_classifier.h"

namespace autoschema {

// Describes a type reference: either a primitive type name or an index into the types array.
struct TypeRef {
    bool is_primitive = true;
    std::string primitive_name;  // "string", "number", "integer", "boolean", "null", "array"
    size_t type_index = 0;       // valid when !is_primitive
};

// Frequency of a type in a mixed-type field.
struct TypeFrequency {
    TypeRef type_ref;
    double frequency = 0.0;      // fraction of observations with this type
};

// Per-field statistics computed by Pass 4.
struct FieldDescriptor {
    double presence = 0.0;       // fraction of parent objects containing this field
    size_t count = 0;            // total non-null observations
    size_t null_count = 0;       // number of null observations
    double null_rate = 0.0;      // null_count / present_count (0.0 if no nulls)

    // Type information
    bool is_uniform_type = true;
    TypeRef uniform_type;                   // valid when is_uniform_type
    std::vector<TypeFrequency> mixed_types; // valid when !is_uniform_type

    // String stats (populated when has_string_stats)
    Cardinality cardinality = Cardinality::empty;
    size_t unique_values = 0;
    size_t min_length = 0;
    size_t max_length = 0;
    std::string format;                          // empty if no format detected
    std::map<std::string, double> value_distribution; // empty if not categorical
    std::vector<std::string> sample_values;      // capped at sample_count

    // Number stats (populated when has_number_stats)
    double num_min = 0.0;
    double num_max = 0.0;
    double num_mean = 0.0;
    bool is_integer = false;
    size_t num_unique_values = 0;
    double stddev = 0.0;             // population standard deviation (Welford's)
    std::string num_cardinality;     // "constant", "binary", "categorical", "continuous"
    std::string num_format;          // "epoch_seconds", "epoch_millis", "percentage_fraction", "percentage_whole", "port", or empty
    double p50 = 0.0;               // 50th percentile (median), approximate
    double p95 = 0.0;               // 95th percentile, approximate
    double p99 = 0.0;               // 99th percentile, approximate
    bool has_percentiles = false;    // true when enough observations for percentiles

    // Boolean stats (populated when has_boolean_stats)
    double true_rate = -1.0;     // -1.0 if not applicable

    // Array stats (populated when has_array_stats)
    size_t length_min = 0;
    size_t length_max = 0;
    double length_mean = 0.0;
    bool has_uniform_element_type = true;
    TypeRef uniform_element_type;
    std::vector<TypeFrequency> mixed_element_types;

    // Flags for which stat groups are populated
    bool has_string_stats = false;
    bool has_number_stats = false;
    bool has_boolean_stats = false;
    bool has_array_stats = false;

    // Quality annotations (always computed, serialized only with --quality-annotations)
    std::string field_role;             // "identifier", "timestamp", or empty
    size_t empty_string_count = 0;
    double empty_string_rate = 0.0;     // fraction of string values that are ""
    double estimated_outlier_rate = 0.0; // fraction of reservoir values > 3 stddev from mean
    bool is_sparse = false;             // presence significantly below type median
};

} // namespace autoschema
