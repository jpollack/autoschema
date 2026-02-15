// src/analysis/type_registry.h
#pragma once

#include "analysis/type_cluster.h"
#include "analysis/context_path.h"
#include "analysis/collection_node.h"
#include "analysis/field_descriptor.h"
#include <cassert>
#include <unordered_map>
#include <string>
#include <vector>

namespace autoschema {

// A finalized type in the registry with an integer index.
struct RegisteredType {
    size_t index = 0;                               // position in the types array
    std::vector<ContextPath> contexts;              // where in the tree this type was found
    size_t count = 0;                               // how many objects of this type
    std::vector<uint32_t> field_union;              // sorted interned IDs
    std::optional<Discriminator> discriminator;     // discriminator if detected
    std::vector<const ObjectObservation*> object_ptrs;  // pointers into collector's data (for stats in Pass 4)

    // Field-to-child-type mappings keyed by interned field ID.
    std::unordered_map<uint32_t, std::vector<size_t>> field_type_refs;

    // Array-element-to-child-type mappings keyed by interned field ID.
    std::unordered_map<uint32_t, std::vector<size_t>> array_element_type_refs;

    // Clustering confidence: 1.0 = high (clean discriminator or clear clusters),
    // lower values indicate ambiguous variant boundaries.
    double confidence = 1.0;

    // Compact type description: "{field1, field2, ...+N}"
    std::string signature;

    // Per-field statistics computed by Pass 4, keyed by interned field ID.
    std::unordered_map<uint32_t, FieldDescriptor> field_descriptors;
};

// Flat array of finalized types. The Milestone 5 output.
class TypeRegistry {
public:
    TypeRegistry() = default;

    // Add a type to the registry. Returns the assigned index.
    size_t add_type(RegisteredType type);

    // Access types
    const std::vector<RegisteredType>& types() const { return types_; }
    std::vector<RegisteredType>& types_mut() { return types_; }
    size_t size() const { return types_.size(); }
    const RegisteredType& at(size_t index) const { assert(index < types_.size()); return types_[index]; }
    RegisteredType& at_mut(size_t index) { assert(index < types_.size()); return types_[index]; }

    // Free all ObjectObservation memory. Call after statistics (Pass 4)
    // are computed — the serializer never reads objects.
    void clear_objects() {
        for (auto& rt : types_) {
            rt.object_ptrs.clear();
            rt.object_ptrs.shrink_to_fit();
        }
    }

private:
    std::vector<RegisteredType> types_;
};

} // namespace autoschema
