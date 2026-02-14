// src/analysis/variant_detector.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/string_intern.h"
#include "analysis/context_path.h"
#include "config.h"
#include <vector>

namespace autoschema {

// Result of variant detection at a single collection node.
struct NodeVariants {
    ContextPath context;
    std::vector<IndexCluster> clusters;
};

// Pass 2 driver: runs variant detection at every collection node with objects.
class VariantDetector {
public:
    explicit VariantDetector(const StringInternTable& intern,
                             double jaccard_threshold = 0.8, size_t max_depth = 64,
                             const DiscriminatorConfig& dc = {});

    // Detect variants for a set of objects at a single collection node.
    std::vector<IndexCluster> detect_variants(
        const std::vector<ObjectObservation>& objects) const;

    // Run variant detection recursively over the entire collection tree.
    std::vector<NodeVariants> detect_all(const CollectionNode& root) const;

private:
    void detect_recursive(const CollectionNode& node,
                          std::vector<NodeVariants>& results,
                          size_t depth) const;
    const StringInternTable& intern_;
    double threshold_;
    size_t max_depth_;
    DiscriminatorConfig disc_config_;
};

} // namespace autoschema
