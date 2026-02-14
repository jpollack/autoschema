// src/analysis/discriminator.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include "analysis/type_cluster.h"
#include "config.h"
#include <unordered_map>
#include <optional>
#include <string>
#include <vector>

namespace autoschema {

// Find the best discriminator field (returns interned field ID).
std::optional<uint32_t> find_discriminator(
    const std::vector<ObjectObservation>& objects,
    const StringInternTable& intern,
    const DiscriminatorConfig& dc = {});

// Partition objects by the string value of a given field (by ID).
std::unordered_map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    uint32_t field_id);

// Measure how distinct the field sets are across partitions.
double measure_partition_distinctness(
    const std::unordered_map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects);

} // namespace autoschema
