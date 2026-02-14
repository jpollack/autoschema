// src/analysis/variant_detector.cpp
#include "analysis/variant_detector.h"
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/value_refinement.h"
#include <algorithm>

namespace autoschema {

VariantDetector::VariantDetector(const StringInternTable& intern,
                                 double jaccard_threshold, size_t max_depth,
                                 const DiscriminatorConfig& dc)
    : intern_(intern), threshold_(jaccard_threshold), max_depth_(max_depth), disc_config_(dc) {}

std::vector<IndexCluster> VariantDetector::detect_variants(
    const std::vector<ObjectObservation>& objects) const {

    if (objects.empty()) return {};

    // Step 1: Try discriminator detection (the clean case)
    auto disc_field_id = find_discriminator(objects, intern_, disc_config_);
    if (disc_field_id.has_value()) {
        auto partitions = partition_by_field(objects, *disc_field_id);
        const std::string& disc_field_name = intern_.resolve(*disc_field_id);
        std::vector<IndexCluster> clusters;
        for (auto& [value, group_indices] : partitions) {
            if (value.empty()) continue;  // skip objects missing the discriminator
            IndexCluster ic;
            ic.object_indices = std::move(group_indices);
            ic.discriminator = Discriminator{disc_field_name, value};
            ic.compute_field_union(objects);
            clusters.push_back(std::move(ic));
        }
        // Add objects missing the discriminator to the largest cluster
        auto missing_it = partitions.find("");
        if (missing_it != partitions.end() && !missing_it->second.empty() && !clusters.empty()) {
            size_t largest = 0;
            for (size_t i = 1; i < clusters.size(); ++i) {
                if (clusters[i].object_indices.size() > clusters[largest].object_indices.size()) {
                    largest = i;
                }
            }
            for (size_t idx : missing_it->second) {
                clusters[largest].object_indices.push_back(idx);
            }
            clusters[largest].compute_field_union(objects);
        }
        // Sort by discriminator value for deterministic output
        std::sort(clusters.begin(), clusters.end(),
                  [](const IndexCluster& a, const IndexCluster& b) {
                      if (a.discriminator.has_value() && b.discriminator.has_value())
                          return a.discriminator->value < b.discriminator->value;
                      return false;
                  });
        return clusters;
    }

    // Step 2: No discriminator — cluster by field-set similarity
    auto clusters = jaccard_cluster(objects, threshold_, intern_.size());

    // Step 3: Value-based refinement within each cluster
    std::vector<IndexCluster> refined;
    for (const auto& cluster : clusters) {
        auto sub_clusters = refine_by_values(cluster, objects, intern_, disc_config_);
        for (auto& sc : sub_clusters) {
            refined.push_back(std::move(sc));
        }
    }

    // Compute confidence for Jaccard-clustered results
    if (refined.size() == 1) {
        refined[0].confidence = 1.0;  // single cluster = no ambiguity
    } else {
        for (size_t i = 0; i < refined.size(); ++i) {
            if (refined[i].confidence_is_set) continue;
            double min_distance = 1.0;
            for (size_t j = 0; j < refined.size(); ++j) {
                if (i == j) continue;
                double sim = jaccard_similarity(refined[i].field_union, refined[j].field_union);
                double dist = 1.0 - sim;
                if (dist < min_distance) min_distance = dist;
            }
            double threshold_distance = 1.0 - threshold_;
            if (threshold_distance > 0.0) {
                refined[i].confidence = std::min(1.0, min_distance / threshold_distance);
            } else {
                refined[i].confidence = 1.0;
            }
        }
    }

    return refined;
}

std::vector<NodeVariants> VariantDetector::detect_all(const CollectionNode& root) const {
    std::vector<NodeVariants> results;
    detect_recursive(root, results, 0);
    return results;
}

void VariantDetector::detect_recursive(const CollectionNode& node,
                                        std::vector<NodeVariants>& results,
                                        size_t depth) const {
    if (depth >= max_depth_) return;

    // If this node has objects, run variant detection
    if (!node.objects().empty()) {
        NodeVariants nv;
        nv.context = node.context();
        nv.clusters = detect_variants(node.objects());
        results.push_back(std::move(nv));
    }

    // Recurse into field children
    for (const auto& [field_name, child] : node.field_children()) {
        detect_recursive(child, results, depth + 1);
    }

    // Recurse into element child
    if (node.has_element_child()) {
        detect_recursive(node.element_child(), results, depth + 1);
    }
}

} // namespace autoschema
