// src/analysis/discriminator.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/type_cluster.h"
#include "config.h"
#include <unordered_map>
#include <optional>
#include <string>
#include <vector>

namespace autoschema {

// Find the best discriminator field for a collection of objects.
// A discriminator is a field that:
//   1. Present in >= min_presence of objects
//   2. Has string values with low cardinality (2-max_cardinality unique values)
//   3. Partitions the objects into groups with meaningfully different field sets
// Returns the field name, or nullopt if none found.
std::optional<std::string> find_discriminator(
    const std::vector<ObjectObservation>& objects,
    const DiscriminatorConfig& dc = {});

// Partition objects by the value of a given field.
// Objects missing the field or with non-string values are placed in a group keyed "".
// Returns indices into the objects vector.
std::unordered_map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    const std::string& field_name);

// Measure how distinct the field sets are across partitions.
// Returns a score in [0.0, 1.0] where 1.0 means perfectly distinct.
// Uses the average pairwise "symmetric difference ratio" across partition field-set unions.
double measure_partition_distinctness(
    const std::unordered_map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects);

} // namespace autoschema
