// src/analysis/statistics.h
#pragma once

#include "analysis/type_registry.h"
#include "analysis/string_intern.h"

namespace autoschema {

// Pass 4 driver: computes per-type, per-field statistics.
// Enriches the TypeRegistry with FieldDescriptors on each RegisteredType.
class StatisticsComputer {
public:
    StatisticsComputer() = default;

    // Compute statistics for all types in the registry.
    // Populates field_descriptors on each RegisteredType.
    // Returns 0 on success.
    int compute(TypeRegistry& registry, const StringInternTable& intern);

    // Configuration
    void set_sample_count(size_t n) { sample_count_ = n; }
    size_t sample_count() const { return sample_count_; }
    void set_cardinality_threshold(size_t n) { cardinality_threshold_ = n; }
    size_t cardinality_threshold() const { return cardinality_threshold_; }
    void set_categorical_ratio(double r) { categorical_ratio_ = r; }
    double categorical_ratio() const { return categorical_ratio_; }
    void set_parallel_threshold(size_t n) { parallel_threshold_ = n; }
    size_t parallel_threshold() const { return parallel_threshold_; }

    // Generate type signatures (call after compute())
    static void generate_signatures(TypeRegistry& registry, const StringInternTable& intern);

private:
    void compute_field_stats(RegisteredType& type, uint32_t field_id,
                             const StringInternTable& intern,
                             const TypeRegistry& registry);
    static void detect_sparse_fields(RegisteredType& type);

    size_t sample_count_ = 10;
    size_t cardinality_threshold_ = 50;
    double categorical_ratio_ = 0.05;
    size_t parallel_threshold_ = 3;
};

} // namespace autoschema
