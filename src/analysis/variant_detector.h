// src/analysis/variant_detector.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/type_cluster.h"
#include "analysis/context_path.h"
#include "config.h"
#include <vector>

namespace autoschema {

// Result of variant detection at a single collection node.
struct NodeVariants {
    ContextPath context;
    std::vector<TypeCluster> clusters;
};

// Pass 2 driver: runs variant detection at every collection node with objects.
class VariantDetector {
public:
    // Configure the Jaccard clustering threshold (default 0.8) and max recursion depth.
    explicit VariantDetector(double jaccard_threshold = 0.8, size_t max_depth = 64,
                             const DiscriminatorConfig& dc = {});

    // Detect variants for a set of objects at a single collection node.
    // This is the core algorithm from design doc Section 6.1.
    std::vector<TypeCluster> detect_variants(
        const std::vector<ObjectObservation>& objects) const;

    // Run variant detection recursively over the entire collection tree.
    // Returns results for every node that contains objects.
    std::vector<NodeVariants> detect_all(const CollectionNode& root) const;

private:
    void detect_recursive(const CollectionNode& node,
                          std::vector<NodeVariants>& results,
                          size_t depth) const;
    double threshold_;
    size_t max_depth_;
    DiscriminatorConfig disc_config_;
};

} // namespace autoschema
