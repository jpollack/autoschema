// src/analysis/variant_detector.cpp
#include "analysis/variant_detector.h"
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/value_refinement.h"

namespace autoschema {

VariantDetector::VariantDetector(double jaccard_threshold)
    : threshold_(jaccard_threshold) {}

std::vector<TypeCluster> VariantDetector::detect_variants(
    const std::vector<ObjectObservation>& objects) const {

    if (objects.empty()) return {};

    // Step 1: Try discriminator detection (the clean case)
    auto disc_field = find_discriminator(objects);
    if (disc_field.has_value()) {
        auto partitions = partition_by_field(objects, *disc_field);
        std::vector<TypeCluster> clusters;
        for (auto& [value, group_objects] : partitions) {
            if (value.empty()) continue;  // skip objects missing the discriminator
            TypeCluster tc;
            tc.objects = std::move(group_objects);
            tc.discriminator = Discriminator{*disc_field, value};
            tc.compute_field_union();
            clusters.push_back(std::move(tc));
        }
        // Add objects missing the discriminator to the largest cluster
        auto full_partitions = partition_by_field(objects, *disc_field);
        auto missing_it = full_partitions.find("");
        if (missing_it != full_partitions.end() && !missing_it->second.empty() && !clusters.empty()) {
            size_t largest = 0;
            for (size_t i = 1; i < clusters.size(); ++i) {
                if (clusters[i].objects.size() > clusters[largest].objects.size()) {
                    largest = i;
                }
            }
            for (auto& obs : missing_it->second) {
                clusters[largest].objects.push_back(std::move(obs));
            }
            clusters[largest].compute_field_union();
        }
        return clusters;
    }

    // Step 2: No discriminator — cluster by field-set similarity
    auto clusters = jaccard_cluster(objects, threshold_);

    // Step 3: Value-based refinement within each cluster
    std::vector<TypeCluster> refined;
    for (const auto& cluster : clusters) {
        auto sub_clusters = refine_by_values(cluster);
        for (auto& sc : sub_clusters) {
            refined.push_back(std::move(sc));
        }
    }

    return refined;
}

std::vector<NodeVariants> VariantDetector::detect_all(const CollectionNode& root) const {
    std::vector<NodeVariants> results;
    detect_recursive(root, results);
    return results;
}

void VariantDetector::detect_recursive(const CollectionNode& node,
                                        std::vector<NodeVariants>& results) const {
    // If this node has objects, run variant detection
    if (!node.objects().empty()) {
        NodeVariants nv;
        nv.context = node.context();
        nv.clusters = detect_variants(node.objects());
        results.push_back(std::move(nv));
    }

    // Recurse into field children
    for (const auto& [field_name, child] : node.field_children()) {
        detect_recursive(child, results);
    }

    // Recurse into element child
    if (node.has_element_child()) {
        detect_recursive(node.element_child(), results);
    }
}

} // namespace autoschema
