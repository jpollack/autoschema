// src/analysis/refiner.h
#pragma once

#include "analysis/variant_detector.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include <unordered_map>
#include <vector>

namespace autoschema {

// Pass 3 driver: collects all IndexClusters from Pass 2, runs pairwise
// equivalence checks across different contexts, merges equivalent types,
// records structural relationships, and populates the type registry.
class Refiner {
public:
    explicit Refiner(const StringInternTable& intern);

    // Run Pass 3 on the output of Pass 2.
    int refine(const std::vector<NodeVariants>& node_variants,
               const CollectionNode& root);

    // Access the resulting type registry.
    const TypeRegistry& registry() const { return registry_; }
    TypeRegistry& registry_mut() { return registry_; }

    void set_max_depth(size_t d) { max_depth_ = d; }
    void set_equivalence_threshold(double t) { equivalence_threshold_ = t; }

private:
    using ContextTypeMap = std::unordered_map<std::string, std::vector<size_t>>;

    void detect_structural_refs(const CollectionNode& node,
                                const ContextTypeMap& context_to_types,
                                size_t depth = 0);
    void split_by_context();

    const StringInternTable& intern_;
    TypeRegistry registry_;
    size_t max_depth_ = 64;
    double equivalence_threshold_ = 0.9;
};

} // namespace autoschema
