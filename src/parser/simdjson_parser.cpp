// src/parser/simdjson_parser.cpp
#include "parser/simdjson_parser.h"
#include "parser/format_detector.h"
#include "parser/input_reader.h"
#include "parser/json_parser.h"
#include "analysis/collection_node.h"
#include "analysis/extracted_value.h"
#include <simdjson.h>
#include <algorithm>

namespace autoschema {

static void walk_simdjson_element(simdjson::dom::element value,
                                   CollectionNode& node,
                                   StringInternTable& intern,
                                   const std::string& parent_context,
                                   size_t depth, size_t max_depth,
                                   size_t max_string_length);

static void observe_object_simdjson(simdjson::dom::object obj,
                                     CollectionNode& node,
                                     StringInternTable& intern,
                                     const std::string& source_context,
                                     size_t max_string_length) {
    ObjectObservation obs;
    obs.source_context = source_context;
    for (auto [key, val] : obj) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);

        switch (val.type()) {
        case simdjson::dom::element_type::STRING: {
            std::string_view sv = val.get_string().value();
            if (max_string_length > 0 && sv.size() > max_string_length) {
                obs.field_values.emplace_back(id, ExtractedValue{std::string(sv.substr(0, max_string_length))});
            } else {
                obs.field_values.emplace_back(id, ExtractedValue{std::string(sv)});
            }
            break;
        }
        case simdjson::dom::element_type::INT64:
        case simdjson::dom::element_type::UINT64:
        case simdjson::dom::element_type::DOUBLE: {
            double d = val.get_double().value();
            obs.field_values.emplace_back(id, ExtractedValue{d});
            break;
        }
        case simdjson::dom::element_type::BOOL: {
            bool b = val.get_bool().value();
            obs.field_values.emplace_back(id, ExtractedValue{b});
            break;
        }
        case simdjson::dom::element_type::NULL_VALUE:
            obs.field_values.emplace_back(id, ExtractedValue{std::monostate{}});
            break;
        case simdjson::dom::element_type::ARRAY: {
            simdjson::dom::array arr = val.get_array().value();
            ArrayInfo info;
            info.length = arr.size();
            info.type_counts = {};
            for (auto elem : arr) {
                switch (elem.type()) {
                case simdjson::dom::element_type::STRING:  info.type_counts[0]++; break;
                case simdjson::dom::element_type::INT64:
                case simdjson::dom::element_type::UINT64:
                case simdjson::dom::element_type::DOUBLE:  info.type_counts[1]++; break;
                case simdjson::dom::element_type::BOOL:    info.type_counts[2]++; break;
                case simdjson::dom::element_type::NULL_VALUE: info.type_counts[3]++; break;
                case simdjson::dom::element_type::ARRAY:   info.type_counts[4]++; break;
                case simdjson::dom::element_type::OBJECT:  info.type_counts[5]++; break;
                }
            }
            obs.field_values.emplace_back(id, ExtractedValue{std::move(info)});
            break;
        }
        case simdjson::dom::element_type::OBJECT:
            obs.field_values.emplace_back(id, ExtractedValue{ObjectTag{}});
            break;
        }
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    std::sort(obs.field_values.begin(), obs.field_values.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    node.add_observation(std::move(obs));
}

static void walk_simdjson_element(simdjson::dom::element value,
                                   CollectionNode& node,
                                   StringInternTable& intern,
                                   const std::string& parent_context,
                                   size_t depth, size_t max_depth,
                                   size_t max_string_length) {
    if (depth >= max_depth) return;

    node.increment_visit();

    switch (value.type()) {
    case simdjson::dom::element_type::NULL_VALUE:
        node.observe_null();
        break;

    case simdjson::dom::element_type::OBJECT: {
        simdjson::dom::object obj = value.get_object().value();
        observe_object_simdjson(obj, node, intern, parent_context, max_string_length);
        const std::string& this_context = node.context().str();
        for (auto [key, val] : obj) {
            auto& child = node.get_field_child(std::string(key));
            walk_simdjson_element(val, child, intern, this_context, depth + 1, max_depth, max_string_length);
        }
        break;
    }

    case simdjson::dom::element_type::ARRAY: {
        simdjson::dom::array arr = value.get_array().value();
        if (arr.size() > 0) {
            auto& elem_node = node.get_element_child();
            const std::string& this_context = node.context().str();
            for (auto elem : arr) {
                walk_simdjson_element(elem, elem_node, intern, this_context, depth + 1, max_depth, max_string_length);
            }
        }
        break;
    }

    case simdjson::dom::element_type::STRING: {
        std::string_view sv = value.get_string().value();
        node.observe_scalar_string(sv);
        break;
    }
    case simdjson::dom::element_type::INT64: {
        node.observe_scalar_number(static_cast<double>(value.get_int64().value()));
        break;
    }
    case simdjson::dom::element_type::UINT64: {
        node.observe_scalar_number(static_cast<double>(value.get_uint64().value()));
        break;
    }
    case simdjson::dom::element_type::DOUBLE: {
        node.observe_scalar_number(value.get_double().value());
        break;
    }
    case simdjson::dom::element_type::BOOL: {
        node.observe_scalar_boolean(value.get_bool().value());
        break;
    }
    }
}

static int parse_ndjson_simdjson(std::string& content, Collector& collector,
                                  StringInternTable& intern,
                                  SimdjsonParseResult& out_result,
                                  std::string& out_error,
                                  size_t max_string_length) {
    if (content.capacity() < content.size() + simdjson::SIMDJSON_PADDING) {
        content.reserve(content.size() + simdjson::SIMDJSON_PADDING);
    }

    simdjson::dom::parser parser;
    simdjson::dom::document_stream docs;
    auto err = parser.parse_many(
        simdjson::padded_string_view(content.data(), content.size(),
                                      content.capacity())).get(docs);
    if (err) {
        out_error = "simdjson NDJSON parse error: " + std::string(simdjson::error_message(err));
        return 1;
    }

    size_t max_depth = collector.max_depth();
    size_t record_count = 0;
    for (auto doc_result : docs) {
        simdjson::dom::element doc;
        auto doc_err = doc_result.get(doc);
        if (doc_err) {
            out_error = "simdjson error on record " + std::to_string(record_count + 1) +
                        ": " + std::string(simdjson::error_message(doc_err));
            return 1;
        }
        walk_simdjson_element(doc, collector.root_mut(), intern, "", 0, max_depth, max_string_length);
        record_count++;
    }

    out_result.record_count = record_count;
    out_result.format = InputFormat::ndjson;
    return 0;
}

static int parse_json_array_simdjson(std::string& content, Collector& collector,
                                      StringInternTable& intern,
                                      SimdjsonParseResult& out_result,
                                      std::string& out_error,
                                      size_t max_string_length) {
    if (content.capacity() < content.size() + simdjson::SIMDJSON_PADDING) {
        content.reserve(content.size() + simdjson::SIMDJSON_PADDING);
    }

    simdjson::dom::parser parser;
    simdjson::dom::element doc;
    auto err = parser.parse(
        simdjson::padded_string_view(content.data(), content.size(),
                                      content.capacity())).get(doc);
    if (err) {
        out_error = "simdjson parse error: " + std::string(simdjson::error_message(err));
        return 1;
    }

    simdjson::dom::array arr;
    auto arr_err = doc.get_array().get(arr);
    if (arr_err) {
        out_error = "Expected JSON array";
        return 1;
    }

    size_t max_depth = collector.max_depth();
    size_t record_count = 0;
    for (auto elem : arr) {
        walk_simdjson_element(elem, collector.root_mut(), intern, "", 0, max_depth, max_string_length);
        record_count++;
    }

    out_result.record_count = record_count;
    out_result.format = InputFormat::json_array;
    return 0;
}

static int parse_single_simdjson(std::string& content, Collector& collector,
                                  StringInternTable& intern,
                                  SimdjsonParseResult& out_result,
                                  std::string& out_error,
                                  size_t max_string_length) {
    if (content.capacity() < content.size() + simdjson::SIMDJSON_PADDING) {
        content.reserve(content.size() + simdjson::SIMDJSON_PADDING);
    }

    simdjson::dom::parser parser;
    simdjson::dom::element doc;
    auto err = parser.parse(
        simdjson::padded_string_view(content.data(), content.size(),
                                      content.capacity())).get(doc);
    if (err) {
        out_error = "simdjson parse error: " + std::string(simdjson::error_message(err));
        return 1;
    }

    size_t max_depth = collector.max_depth();
    walk_simdjson_element(doc, collector.root_mut(), intern, "", 0, max_depth, max_string_length);

    out_result.record_count = 1;
    out_result.format = InputFormat::single_object;
    return 0;
}

static int nlohmann_fallback_parse_and_collect(std::string& content,
                                                Collector& collector,
                                                StringInternTable& /*intern*/,
                                                SimdjsonParseResult& out_result,
                                                std::string& out_error,
                                                size_t max_string_length,
                                                bool finalize) {
    collector.set_max_string_length(max_string_length);
    ParseResult parse_result;
    int rc = parse_json(content, parse_result, out_error);
    if (rc != 0) return rc;

    out_result.format = parse_result.format;
    out_result.warnings = std::move(parse_result.warnings);

    if (parse_result.format == InputFormat::empty) {
        out_result.record_count = 0;
        return 0;
    }

    rc = collector.collect(parse_result.records, finalize);
    if (rc != 0) {
        out_error = "Collection failed during lenient fallback";
        return 1;
    }

    out_result.record_count = parse_result.records.size();
    return 0;
}

int simdjson_parse_and_collect(std::string& content,
                                Collector& collector,
                                StringInternTable& intern_table,
                                SimdjsonParseResult& out_result,
                                std::string& out_error,
                                size_t max_string_length,
                                bool finalize) {
    // Strip BOM
    if (strip_bom(content)) {
        out_result.warnings.push_back("Stripped UTF-8 BOM from input");
    }

    // Detect format
    InputFormat format = detect_format(content);
    if (format == InputFormat::empty) {
        out_result.format = InputFormat::empty;
        out_result.record_count = 0;
        return 0;
    }

    // Save visit count before attempting parse — used to detect partial collection
    const size_t visit_count_before = collector.root().visit_count();

    // Try simdjson fast path
    int rc = 1;
    std::string simdjson_error;
    switch (format) {
    case InputFormat::ndjson:
        rc = parse_ndjson_simdjson(content, collector, intern_table, out_result, simdjson_error, max_string_length);
        break;
    case InputFormat::json_array:
        rc = parse_json_array_simdjson(content, collector, intern_table, out_result, simdjson_error, max_string_length);
        break;
    case InputFormat::single_object:
        rc = parse_single_simdjson(content, collector, intern_table, out_result, simdjson_error, max_string_length);
        break;
    case InputFormat::empty:
    case InputFormat::multi_file:
        break;  // already handled above / not applicable
    }

    if (rc == 0) {
        // simdjson succeeded — compute absent counts (unless caller defers)
        if (finalize) collector.finalize();
        return 0;
    }

    // simdjson failed — fall back to nlohmann lenient parsing.
    // Only safe if simdjson failed before collecting any records from THIS call
    // (e.g., syntax error on first record due to comments or trailing commas).
    // If partial data was collected, the fallback would double-count, so we
    // report the simdjson error.
    if (collector.root().visit_count() > visit_count_before) {
        out_error = simdjson_error;
        return 1;
    }
    rc = nlohmann_fallback_parse_and_collect(content, collector, intern_table, out_result, out_error, max_string_length, finalize);
    return rc;
}

} // namespace autoschema
