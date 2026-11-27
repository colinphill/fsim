// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "application_design_artifact_codec_internal.hpp"
#include "application_standard_library_artifact.hpp"

#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"

#include <boost/pfr/core.hpp>

#include <map>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace fsim::app::application_detail {
namespace {

struct SourceIdentity {
    std::string physical_name;
    std::string content_digest;

    friend bool operator==(const SourceIdentity&, const SourceIdentity&)
        = default;
};

struct SourceMappingIndex {
    std::vector<library::SourceNameMapping> ordered;
    // The producer paths of `ordered` by position (BD2 E1 R2b), built on the
    // first query (BD2 E2, V8: a relocation whose names all map exactly by
    // `producers` never resolves the paths' equivalence keys).
    mutable std::optional<SourcePathIndex> producer_path_index;
    [[nodiscard]] const SourcePathIndex& producer_paths() const
    {
        if (!producer_path_index) {
            auto& index = producer_path_index.emplace();
            for (const auto& mapping : ordered) {
                index.add(support::path_from_utf8(mapping.producer_name));
            }
        }
        return *producer_path_index;
    }
    std::map<std::string, std::string, std::less<>> producers;
    std::set<std::string, std::less<>> logical_names;
    // Projections by input name: source spans repeat a few names, and an
    // unmapped name otherwise compares against every mapping each time.
    mutable std::unordered_map<std::string, std::pair<std::string, bool>>
        projections;
    // The mapping each embedded source path is equivalent to, if any.
    mutable std::unordered_map<std::string, std::optional<std::size_t>>
        equivalent_producers;
};

std::string normalized_source_name(const std::string_view name)
{
    return source_path_key(support::path_from_utf8(name));
}

// One file reached under two spellings (a library's recorded path and a
// consumer's include path, a Windows 8.3 short name and its long name) is
// one source, so identities use canonical paths where they resolve.
SourceIdentity source_identity(const semantic::SourceFile& file)
{
    const auto path = support::path_from_utf8(file.physical_name);
    std::error_code error;
    auto absolute = std::filesystem::absolute(path, error);
    if (error) {
        return { source_path_key(path), file.content_digest };
    }
    auto canonical = support::native_fs::weakly_canonical(absolute, error);
    return { source_path_key(error ? absolute : canonical),
        file.content_digest };
}

std::optional<SourceMappingIndex> prepare_source_mappings(
    const std::span<const library::SourceNameMapping> mappings,
    diagnostic::Engine& diagnostics)
{
    SourceMappingIndex result;
    result.ordered.reserve(mappings.size());
    for (const auto& mapping : mappings) {
        const auto producer = normalized_source_name(mapping.producer_name);
        const auto logical = normalized_source_name(mapping.logical_name);
        const auto producer_inserted = !producer.empty()
            && result.producers.try_emplace(
                producer, mapping.logical_name).second;
        const auto logical_inserted = !logical.empty()
            && result.logical_names.insert(logical).second;
        if (!producer_inserted || !logical_inserted) {
            diagnostics.error(
                "FSIM-ART-HIR-001",
                "compiled-HIR source relocation mapping is not bijective");
            return std::nullopt;
        }
        result.ordered.push_back({
            support::path_to_utf8(
                support::path_from_utf8(mapping.producer_name)
                    .lexically_normal()),
            support::path_to_utf8(
                support::path_from_utf8(mapping.logical_name)
                    .lexically_normal())
        });
    }
    return result;
}

bool is_embedded_source_boundary(const char value)
{
    switch (value) {
    case ' ':
    case '\'':
    case '"':
    case '(':
    case ')':
    case '[':
    case ']':
    case '{':
    case '}':
    case '<':
    case '>':
    case ',':
    case ':':
        return true;
    default:
        return false;
    }
}

bool decimal_location_component(const std::string_view value)
{
    return !value.empty()
        && std::ranges::all_of(value, [](const unsigned char character) {
            return std::isdigit(character) != 0;
        });
}

std::optional<std::filesystem::path> source_path_from_location(
    const std::string_view location)
{
    const auto column_separator = location.rfind(':');
    if (column_separator == std::string_view::npos
        || !decimal_location_component(
            location.substr(column_separator + 1U))) {
        return std::nullopt;
    }
    const auto line_separator = location.rfind(':', column_separator - 1U);
    if (line_separator == std::string_view::npos
        || !decimal_location_component(location.substr(
            line_separator + 1U,
            column_separator - line_separator - 1U))) {
        return std::nullopt;
    }
    return support::path_from_utf8(location.substr(0, line_separator));
}

std::vector<std::filesystem::path> expansion_source_paths(
    const std::string_view description)
{
    std::vector<std::filesystem::path> result;
    constexpr std::string_view included_marker { "included '" };
    if (const auto included = description.find(included_marker);
        included != std::string_view::npos) {
        const auto begin = included + included_marker.size();
        if (const auto end = description.find('\'', begin);
            end != std::string_view::npos) {
            result.push_back(
                support::path_from_utf8(description.substr(begin, end - begin)));
        }
    }
    constexpr std::array location_markers {
        std::string_view { " from " },
        std::string_view { " defined at " },
        std::string_view { ", expanded at " },
    };
    for (const auto marker : location_markers) {
        std::size_t search_offset = 0;
        while (true) {
            const auto marker_offset
                = description.find(marker, search_offset);
            if (marker_offset == std::string_view::npos) {
                break;
            }
            const auto begin = marker_offset + marker.size();
            auto end = description.size();
            if (marker == " defined at ") {
                const auto expanded = description.find(
                    ", expanded at ", begin);
                if (expanded != std::string_view::npos) {
                    end = expanded;
                }
            }
            if (const auto path = source_path_from_location(
                    description.substr(begin, end - begin))) {
                result.push_back(*path);
            }
            search_offset = begin;
        }
    }
    return result;
}

template <typename T>
struct IsVector : std::false_type { };

template <typename T, typename Allocator>
struct IsVector<std::vector<T, Allocator>> : std::true_type { };

template <typename T>
struct IsOptional : std::false_type { };

template <typename T>
struct IsOptional<std::optional<T>> : std::true_type { };

template <typename T>
struct IsOptional<support::RareOptional<T>> : std::true_type { };

template <typename T>
struct IsPair : std::false_type { };

template <typename First, typename Second>
struct IsPair<std::pair<First, Second>> : std::true_type { };

template <typename Value>
void relocate_generated_text(
    Value& value,
    const std::span<const std::string> producer_source_names,
    const std::span<const semantic::SourceSpan> relocated_spans,
    bool& valid);

std::optional<std::pair<std::string_view, std::string_view>>
generated_text_source_names(
    const semantic::SourceSpanId source,
    const std::span<const std::string> producer_source_names,
    const std::span<const semantic::SourceSpan> relocated_spans)
{
    if (!source.valid() || source.value() >= producer_source_names.size()
        || source.value() >= relocated_spans.size()) {
        return std::nullopt;
    }
    return std::pair {
        std::string_view { producer_source_names[source.value()] },
        std::string_view { relocated_spans[source.value()].logical_name }
    };
}

void replace_all(
    std::string& value,
    const std::string_view producer,
    const std::string_view relocated)
{
    if (producer.empty() || producer == relocated) {
        return;
    }
    std::size_t offset = 0;
    while ((offset = value.find(producer, offset)) != std::string::npos) {
        value.replace(offset, producer.size(), relocated);
        offset += relocated.size();
    }
}

template <typename Value>
bool contains_relocatable_generated_text(const Value& value)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<Type, semantic::sv::SourceToken>) {
        return value.generated_text
            != semantic::sv::GeneratedTextKind::none;
    } else if constexpr (std::same_as<Type, semantic::sv::Expression>) {
        return value.generated_text
            != semantic::sv::GeneratedTextKind::none;
    } else if constexpr (std::same_as<Type, semantic::sv::Statement>) {
        return value.output_generated_text
                != semantic::sv::GeneratedTextKind::none
            || (value.sva_marker
                && std::ranges::any_of(value.sva_marker->actions,
                    [](const semantic::sv::SvaReplayedAction& action) {
                        return action.generated_text
                            != semantic::sv::GeneratedTextKind::none;
                    }));
    } else if constexpr (IsVector<Type>::value) {
        return std::ranges::any_of(value, [](const auto& item) {
            return contains_relocatable_generated_text(item);
        });
    } else if constexpr (IsOptional<Type>::value) {
        return value && contains_relocatable_generated_text(*value);
    } else if constexpr (IsPair<Type>::value) {
        return contains_relocatable_generated_text(value.first)
            || contains_relocatable_generated_text(value.second);
    } else if constexpr (std::is_aggregate_v<Type>) {
        bool found = false;
        boost::pfr::for_each_field(value, [&](const auto& field) {
            found = found || contains_relocatable_generated_text(field);
        });
        return found;
    } else {
        return false;
    }
}

template <typename T, typename Visitor>
void visit_projected_generated_records(
    codec_detail::ProjectedHirRecords<T>& records, Visitor&& visitor)
{
    for (std::size_t index = 0; index < records.size(); ++index) {
        if (contains_relocatable_generated_text(records.at(index))) {
            std::invoke(visitor, records.project(index));
        }
    }
}

bool relocate_generated_literal(
    std::string& spelling,
    std::optional<std::string>* decoded,
    const semantic::sv::GeneratedTextKind kind,
    const semantic::SourceSpanId source,
    const std::span<const std::string> producer_source_names,
    const std::span<const semantic::SourceSpan> relocated_spans)
{
    if (kind == semantic::sv::GeneratedTextKind::none) {
        return true;
    }
    const auto names = generated_text_source_names(
        source, producer_source_names, relocated_spans);
    if (!names) {
        return false;
    }
    std::string value;
    if (kind == semantic::sv::GeneratedTextKind::systemverilog_file_macro) {
        value = names->second;
    } else {
        if (decoded && *decoded) {
            value = **decoded;
        } else {
            auto decoded_spelling
                = frontend::decode_systemverilog_string_literal(spelling);
            if (!decoded_spelling) {
                return false;
            }
            value = std::move(*decoded_spelling);
        }
        replace_all(value, names->first, names->second);
    }
    spelling = frontend::systemverilog_string_literal_spelling(value);
    if (decoded) {
        *decoded = std::move(value);
    }
    return true;
}

void relocate_generated_statement(
    semantic::sv::Statement& statement,
    const std::span<const std::string> producer_source_names,
    const std::span<const semantic::SourceSpan> relocated_spans,
    bool& valid)
{
    if (statement.sva_marker) {
        // A replayed action's text derived from `__FILE__` (16.12.2
        // replay of a pending attempt's actions).
        for (auto& action : statement.sva_marker->actions) {
            if (action.generated_text
                == semantic::sv::GeneratedTextKind::none) {
                continue;
            }
            const auto names = generated_text_source_names(
                action.source, producer_source_names, relocated_spans);
            if (!names) {
                valid = false;
                return;
            }
            if (action.generated_text
                == semantic::sv::GeneratedTextKind::systemverilog_file_macro) {
                action.text = names->second;
            } else {
                replace_all(action.text, names->first, names->second);
            }
        }
    }
    if (statement.output_generated_text
        == semantic::sv::GeneratedTextKind::none) {
        return;
    }
    const auto names = generated_text_source_names(
        statement.source, producer_source_names, relocated_spans);
    if (!names) {
        valid = false;
        return;
    }
    replace_all(statement.output_text, names->first, names->second);
    replace_all(statement.output_prefix, names->first, names->second);
    replace_all(statement.output_suffix, names->first, names->second);
    replace_all(statement.output_trailing_text, names->first, names->second);
    for (auto& output : statement.output_values) {
        replace_all(output.prefix, names->first, names->second);
    }
}

template <typename Value>
void relocate_generated_text(
    Value& value,
    const std::span<const std::string> producer_source_names,
    const std::span<const semantic::SourceSpan> relocated_spans,
    bool& valid)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<Type, semantic::sv::SourceToken>) {
        valid = relocate_generated_literal(
                    value.text, nullptr, value.generated_text, value.source,
                    producer_source_names, relocated_spans)
            && valid;
    } else if constexpr (std::same_as<Type, semantic::sv::Expression>) {
        valid = relocate_generated_literal(
                    value.text, &value.decoded_string,
                    value.generated_text, value.source,
                    producer_source_names, relocated_spans)
            && valid;
    } else if constexpr (std::same_as<Type, semantic::sv::Statement>) {
        relocate_generated_statement(value, producer_source_names,
            relocated_spans, valid);
    } else if constexpr (IsVector<Type>::value) {
        for (auto& item : value) {
            relocate_generated_text(item, producer_source_names,
                relocated_spans, valid);
        }
    } else if constexpr (IsOptional<Type>::value) {
        if (value) {
            relocate_generated_text(*value, producer_source_names,
                relocated_spans, valid);
        }
    } else if constexpr (IsPair<Type>::value) {
        relocate_generated_text(value.first, producer_source_names,
            relocated_spans, valid);
        relocate_generated_text(value.second, producer_source_names,
            relocated_spans, valid);
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(value, [&](auto& field) {
            relocate_generated_text(field, producer_source_names,
                relocated_spans, valid);
        });
    }
}

// A VHDL declaration identity is `<source>:<offset>[...]` (the parser's
// vhdl_declaration_identity): the source is a producer path and is relocated
// with the spans. Only a prefix that is a mapped producer path, followed by
// `:` and the offset's digits, is rewritten.
void relocate_vhdl_identity(
    std::string& value, const SourceMappingIndex& mappings)
{
    for (std::size_t colon = value.find(':'); colon != std::string::npos;
         colon = value.find(':', colon + 1U)) {
        if (colon + 1U >= value.size() || value[colon + 1U] < '0'
            || value[colon + 1U] > '9') {
            continue;
        }
        const auto found = mappings.producers.find(
            normalized_source_name(std::string_view { value }.substr(0U, colon)));
        if (found != mappings.producers.end()) {
            value.replace(0U, colon, found->second);
            return;
        }
    }
}

template <typename Value>
void relocate_vhdl_identities(Value& value, const SourceMappingIndex& mappings)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<Type, std::string>) {
        relocate_vhdl_identity(value, mappings);
    } else if constexpr (IsVector<Type>::value) {
        for (auto& item : value) {
            relocate_vhdl_identities(item, mappings);
        }
    } else if constexpr (IsOptional<Type>::value) {
        if (value) {
            relocate_vhdl_identities(*value, mappings);
        }
    } else if constexpr (IsPair<Type>::value) {
        relocate_vhdl_identities(value.first, mappings);
        relocate_vhdl_identities(value.second, mappings);
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(value, [&](auto& field) {
            relocate_vhdl_identities(field, mappings);
        });
    }
}

bool relocate_embedded_source_names(
    std::string& name,
    const SourceMappingIndex& mappings)
{
    const auto find_source = [&](const std::string_view producer,
                                 const std::size_t begin) {
#if defined(_WIN32)
        for (auto offset = begin;
             offset + producer.size() <= name.size(); ++offset) {
            const auto matches = std::ranges::equal(
                producer,
                std::string_view { name }.substr(offset, producer.size()),
                [](const char left, const char right) {
                    const auto fold = [](const char character) {
                        return character >= 'A' && character <= 'Z'
                            ? static_cast<char>(character - 'A' + 'a')
                            : character;
                    };
                    return fold(left) == fold(right);
                });
            if (matches) {
                return offset;
            }
        }
        return std::string::npos;
#else
        return name.find(producer, begin);
#endif
    };
    bool relocated = false;
    for (const auto& mapping : mappings.ordered) {
        const auto& producer = mapping.producer_name;
        const auto& logical = mapping.logical_name;
        std::size_t offset = 0;
        while (!producer.empty()
            && (offset = find_source(producer, offset)) != std::string::npos) {
            const auto end = offset + producer.size();
            const auto bounded_before = offset == 0
                || is_embedded_source_boundary(name[offset - 1]);
            const auto bounded_after = end == name.size()
                || is_embedded_source_boundary(name[end]);
            if (!bounded_before || !bounded_after) {
                offset = end;
                continue;
            }
            name.replace(offset, producer.size(), logical);
            offset += logical.size();
            relocated = true;
        }
    }
    return relocated;
}

bool relocate_equivalent_embedded_source_names(
    std::string& name,
    const SourceMappingIndex& mappings)
{
    bool relocated = false;
    for (const auto& embedded : expansion_source_paths(name)) {
        const auto encoded = support::path_to_utf8(embedded);
        auto known = mappings.equivalent_producers.find(encoded);
        if (known == mappings.equivalent_producers.end()) {
            const auto found = mappings.producer_paths().find(embedded);
            known = mappings.equivalent_producers.emplace(encoded,
                found == SourcePathIndex::npos
                    ? std::nullopt
                    : std::optional { found }).first;
        }
        if (!known->second) {
            continue;
        }
        const auto mapping = mappings.ordered.begin()
            + static_cast<std::ptrdiff_t>(*known->second);
        std::size_t offset = 0;
        while (!encoded.empty()
            && (offset = name.find(encoded, offset)) != std::string::npos) {
            name.replace(offset, encoded.size(), mapping->logical_name);
            offset += mapping->logical_name.size();
            relocated = true;
        }
    }
    return relocated;
}

struct SourceNameProjection {
    std::string value;
    bool valid { true };
};

struct ProjectedSourceNames {
    std::vector<std::string> values;
    bool valid { true };
};

struct ProjectedSemanticSourceRecords {
    semantic::ModelRecords records;
    std::vector<SourceIdentity> source_identities;
    bool valid { true };
};

bool validate_relocated_source_identities(
    const std::span<const SourceIdentity> source_identities,
    const std::span<const semantic::SourceFile> relocated_sources,
    diagnostic::Engine& diagnostics)
{
    if (source_identities.size() != relocated_sources.size()) {
        return false;
    }
    std::map<std::string, SourceIdentity, std::less<>> unique_sources;
    for (std::size_t index = 0; index < relocated_sources.size(); ++index) {
        const auto& file = relocated_sources[index];
        const auto [position, inserted] = unique_sources.try_emplace(
            normalized_source_name(file.physical_name), source_identities[index]);
        if (!inserted && position->second != source_identities[index]) {
            diagnostics.error(
                "FSIM-ART-HIR-001",
                "compiled-HIR source relocation produced colliding source "
                "identities for '"
                    + file.physical_name + "'");
            return false;
        }
    }
    return true;
}

SourceNameProjection project_uncached_source_name(
    const std::string_view name,
    const SourceMappingIndex& mappings)
{
    const auto path = normalized_source_name(name);
    if (const auto mapping = mappings.producers.find(path);
        mapping != mappings.producers.end()) {
        return { mapping->second, true };
    }
    const auto native_name = support::path_from_utf8(name);
    const auto equivalent = mappings.producer_paths().find(native_name);
    if (equivalent != SourcePathIndex::npos) {
        return { mappings.ordered[equivalent].logical_name, true };
    }
    std::string projected { name };
    (void)relocate_embedded_source_names(projected, mappings);
    (void)relocate_equivalent_embedded_source_names(projected, mappings);
    const auto relocated_path = std::filesystem::path { projected };
    const auto mapped_destination = [&](const auto& candidate) {
        return mappings.logical_names.contains(
            source_path_key(candidate));
    };
    const auto embedded_absolute = std::ranges::any_of(
        expansion_source_paths(projected), [&](const auto& embedded) {
            return support::path_is_portably_absolute(embedded)
                && !mapped_destination(embedded);
        });
    if ((!support::path_is_portably_absolute(relocated_path)
            || mapped_destination(relocated_path))
        && !embedded_absolute) {
        return { std::move(projected), true };
    }
    return { std::move(projected), false };
}

SourceNameProjection project_source_name(
    const std::string_view name,
    const SourceMappingIndex& mappings)
{
    if (name.empty()) {
        return { std::string { name }, true };
    }
    std::string key { name };
    if (const auto cached = mappings.projections.find(key);
        cached != mappings.projections.end()) {
        return { cached->second.first, cached->second.second };
    }
    auto projection = project_uncached_source_name(name, mappings);
    mappings.projections.emplace(std::move(key),
        std::pair { projection.value, projection.valid });
    return projection;
}

bool relocate_name(
    std::string& name,
    const SourceMappingIndex& mappings,
    diagnostic::Engine& diagnostics)
{
    auto projection = project_source_name(name, mappings);
    name = std::move(projection.value);
    if (projection.valid) {
        return true;
    }
    diagnostics.error(
        "FSIM-ART-HIR-001",
        "compiled HIR retains an unmapped producer source path: " + name);
    return false;
}

// An expansion description is text that embeds source locations
// ("... defined at <path>:<line>:<column>, expanded at ..."): only its
// embedded paths are relocated, never the description as a whole name.
SourceNameProjection project_expansion_description(
    const std::string_view description,
    const SourceMappingIndex& mappings)
{
    if (expansion_source_paths(description).empty()) {
        return project_source_name(description, mappings);
    }
    std::string projected { description };
    (void)relocate_embedded_source_names(projected, mappings);
    (void)relocate_equivalent_embedded_source_names(projected, mappings);
    const auto unmapped = std::ranges::any_of(
        expansion_source_paths(projected), [&](const auto& embedded) {
            return support::path_is_portably_absolute(embedded)
                && !mappings.logical_names.contains(
                    source_path_key(embedded));
        });
    return { std::move(projected), !unmapped };
}

bool relocate_expansion_description(
    std::string& description,
    const SourceMappingIndex& mappings,
    diagnostic::Engine& diagnostics)
{
    auto projection = project_expansion_description(description, mappings);
    description = std::move(projection.value);
    if (projection.valid) {
        return true;
    }
    diagnostics.error(
        "FSIM-ART-HIR-001",
        "compiled HIR retains an unmapped producer source path: "
            + description);
    return false;
}

std::optional<std::filesystem::path> relative_within_base(
    const std::filesystem::path& path,
    const std::filesystem::path& base_directory)
{
    if (path.empty() || base_directory.empty()) {
        return std::nullopt;
    }
    const auto normalized
        = support::detail::normalized_absolute_path(path);
    const auto normalized_base
        = support::detail::normalized_absolute_path(base_directory);
    auto path_component = normalized.begin();
    auto base_component = normalized_base.begin();
    while (path_component != normalized.end()
        && base_component != normalized_base.end()
        && source_path_key(*path_component)
            == source_path_key(*base_component)) {
        ++path_component;
        ++base_component;
    }
    if (base_component != normalized_base.end()) {
        return std::nullopt;
    }
    std::filesystem::path relative;
    for (; path_component != normalized.end(); ++path_component) {
        relative /= *path_component;
    }
    return relative.empty() ? std::filesystem::path { "." }
                            : std::move(relative);
}

std::string fallback_logical_name(
    const std::string_view category,
    const std::string_view digest,
    const std::filesystem::path& path)
{
    auto result = std::filesystem::path { "cache-sources" }
        / std::string { category };
    if (!digest.empty()) {
        result /= std::string { digest };
    }
    const auto filename = path.filename();
    result /= filename.empty() ? std::filesystem::path { "source" }
                               : filename;
    return support::path_to_utf8(result);
}

ProjectedSourceNames project_source_names(
    const std::span<const std::string_view> names,
    const SourceMappingIndex& mappings,
    diagnostic::Engine& diagnostics)
{
    ProjectedSourceNames projected_names;
    projected_names.values.reserve(names.size());
    for (const auto name : names) {
        auto projection = project_source_name(name, mappings);
        if (!projection.valid) {
            diagnostics.error(
                "FSIM-ART-HIR-001",
                "compiled HIR retains an unmapped producer source path: "
                    + projection.value);
            projected_names.valid = false;
        }
        projected_names.values.push_back(std::move(projection.value));
    }
    return projected_names;
}

ProjectedSemanticSourceRecords project_semantic_source_names(
    const semantic::Model& semantics,
    const SourceMappingIndex& mappings,
    diagnostic::Engine& diagnostics)
{
    ProjectedSemanticSourceRecords projected_semantics;
    projected_semantics.records = semantics.records();
    auto& records = projected_semantics.records;
    auto& source_identities = projected_semantics.source_identities;
    source_identities.reserve(records.source_files.size());
    for (const auto& file : records.source_files) {
        source_identities.push_back(source_identity(file));
    }

    std::vector<std::string_view> source_names;
    source_names.reserve(
        records.source_files.size() + records.source_spans.size());
    for (const auto& file : records.source_files) {
        source_names.push_back(file.physical_name);
    }
    for (const auto& span : records.source_spans) {
        source_names.push_back(span.logical_name);
    }
    auto projected_names = project_source_names(
        source_names, mappings, diagnostics);
    projected_semantics.valid = projected_names.valid;
    for (auto& expansion : records.expansions) {
        projected_semantics.valid = relocate_expansion_description(
                expansion.description, mappings, diagnostics)
            && projected_semantics.valid;
    }

    auto projected_name = projected_names.values.begin();
    for (auto& file : records.source_files) {
        file.physical_name = std::move(*projected_name++);
    }
    for (auto& span : records.source_spans) {
        span.logical_name = std::move(*projected_name++);
    }
    return projected_semantics;
}

} // namespace

std::string display_source_name(std::string name)
{
    const auto logical = support::path_from_utf8(name);
    if (const auto file = standard_library_source_file(logical)) {
        std::error_code error;
        if (support::native_fs::is_regular_file(*file, error)) {
            return support::path_to_utf8(*file);
        }
    }
    return name;
}

std::string display_expansion_description(std::string description)
{
    for (const auto& embedded : expansion_source_paths(description)) {
        if (!is_standard_library_source_name(embedded)) {
            continue;
        }
        const auto logical = support::path_to_utf8(embedded);
        const auto file = display_source_name(logical);
        if (file == logical) {
            continue;
        }
        // Only whole embedded names: one starts the text or follows a
        // space or quote.
        std::size_t offset = 0;
        while ((offset = description.find(logical, offset))
            != std::string::npos) {
            if (offset != 0U && description[offset - 1U] != ' '
                && description[offset - 1U] != '\'') {
                offset += logical.size();
                continue;
            }
            description.replace(offset, logical.size(), file);
            offset += file.size();
        }
    }
    return description;
}

std::string stable_cache_source_name(
    const std::filesystem::path& path,
    const std::filesystem::path& base_directory)
{
    const auto normalized = path.lexically_normal();
    if (const auto relative = relative_within_base(
            normalized, base_directory)) {
        return support::path_to_utf8(
            std::filesystem::path { "project" } / *relative);
    }
    // A file in fsim's standard library directory (a UVM include file) is
    // named logically, so fsim's install location does not change the
    // identity ($unit names, cache keys).
    if (const auto standard = standard_library_source_name(normalized)) {
        return support::path_to_utf8(*standard);
    }
    return support::path_to_utf8(normalized);
}

std::optional<std::vector<std::string>>
project_compiled_design_source_names(
    const std::span<const std::string_view> names,
    const std::span<const library::SourceNameMapping> mappings,
    diagnostic::Engine& diagnostics)
{
    const auto mapping_index = prepare_source_mappings(mappings, diagnostics);
    if (!mapping_index) {
        return std::nullopt;
    }
    auto projected_names = project_source_names(
        names, *mapping_index, diagnostics);
    if (!projected_names.valid) {
        return std::nullopt;
    }
    return std::move(projected_names.values);
}

std::optional<semantic::ModelRecords> project_compiled_semantic_source_names(
    const semantic::Model& semantics,
    const std::span<const library::SourceNameMapping> mappings,
    diagnostic::Engine& diagnostics)
{
    const auto mapping_index = prepare_source_mappings(mappings, diagnostics);
    if (!mapping_index) {
        return std::nullopt;
    }
    auto projected_semantics = project_semantic_source_names(
        semantics, *mapping_index, diagnostics);
    if (!projected_semantics.valid
        || !validate_relocated_source_identities(
            projected_semantics.source_identities,
            projected_semantics.records.source_files, diagnostics)) {
        return std::nullopt;
    }
    auto validated_semantics = semantic::Model::from_records(
        std::move(projected_semantics.records));
    if (!validated_semantics) {
        diagnostics.error(
            "FSIM-ART-HIR-001",
            "compiled-HIR source relocation invalidated semantic identities");
        return std::nullopt;
    }
    return std::move(*validated_semantics).take_records();
}

std::optional<std::string>
serialize_cache_compiled_hir_bundle_with_source_projection(
    const semantic::CompiledDesign& design,
    const std::span<const library::SourceNameMapping> mappings,
    diagnostic::Engine& diagnostics)
{
    const auto mapping_index = prepare_source_mappings(mappings, diagnostics);
    if (!mapping_index) {
        return std::nullopt;
    }
    std::vector<std::string> producer_source_names;
    producer_source_names.reserve(design.semantics.source_spans().size());
    for (const auto& span : design.semantics.source_spans()) {
        producer_source_names.push_back(span.logical_name);
    }
    auto projected_semantics = project_semantic_source_names(
        design.semantics, *mapping_index, diagnostics);

    std::vector<semantic::CompiledDependency> projected_dependencies {
        design.dependencies().begin(), design.dependencies().end() };
    std::vector<semantic::sv::Unit> projected_systemverilog_units {
        design.systemverilog_hir.units().begin(),
        design.systemverilog_hir.units().end() };
    std::vector<semantic::vhdl::Unit> projected_vhdl_units {
        design.vhdl_hir.units().begin(), design.vhdl_hir.units().end() };

    codec_detail::SystemVerilogConstraintHirView projected_systemverilog {
        std::span<const semantic::sv::Unit> { projected_systemverilog_units },
        design.systemverilog_hir.declarations(),
        design.systemverilog_hir.types(),
        design.systemverilog_hir.expressions(),
        design.systemverilog_hir.statements(),
        design.systemverilog_hir.processes(),
        design.systemverilog_hir.classes(),
        design.systemverilog_hir.instances(),
        design.systemverilog_hir.udps(),
        design.systemverilog_hir.dpi_declarations(),
        design.systemverilog_hir.covergroup_instances()
    };

    std::vector<std::string_view> dependency_names;
    dependency_names.reserve(design.dependencies().size());
    for (const auto& dependency : design.dependencies()) {
        dependency_names.push_back(dependency.logical_name);
    }
    for (const auto& unit : design.systemverilog_hir.units()) {
        for (const auto& dependency : unit.source_dependencies) {
            dependency_names.push_back(dependency);
        }
    }
    for (const auto& unit : design.vhdl_hir.units()) {
        for (const auto& dependency : unit.source_dependencies) {
            dependency_names.push_back(dependency);
        }
    }
    auto projected_names = project_source_names(
        dependency_names, *mapping_index, diagnostics);

    auto projected_name = projected_names.values.begin();
    for (auto& dependency : projected_dependencies) {
        dependency.logical_name = std::move(*projected_name++);
    }
    for (auto& unit : projected_systemverilog_units) {
        for (auto& dependency : unit.source_dependencies) {
            dependency = std::move(*projected_name++);
        }
    }
    for (auto& unit : projected_vhdl_units) {
        for (auto& dependency : unit.source_dependencies) {
            dependency = std::move(*projected_name++);
        }
    }

    if (!projected_semantics.valid || !projected_names.valid) {
        return std::nullopt;
    }

    bool valid = true;
    const auto relocate_projected_records = [&](auto& records) {
        visit_projected_generated_records(records, [&](auto& record) {
            relocate_generated_text(record, producer_source_names,
                projected_semantics.records.source_spans, valid);
        });
    };
    relocate_projected_records(projected_systemverilog.units);
    relocate_projected_records(projected_systemverilog.declarations);
    relocate_projected_records(projected_systemverilog.types);
    relocate_projected_records(projected_systemverilog.expressions);
    relocate_projected_records(projected_systemverilog.statements);
    relocate_projected_records(projected_systemverilog.processes);
    relocate_projected_records(projected_systemverilog.classes);
    relocate_projected_records(projected_systemverilog.instances);
    relocate_projected_records(projected_systemverilog.udps);
    relocate_projected_records(projected_systemverilog.dpi_declarations);
    relocate_projected_records(
        projected_systemverilog.covergroup_instances);
    if (!valid) {
        diagnostics.error(
            "FSIM-ART-HIR-001",
            "compiled-HIR generated source-name text has invalid provenance");
        return std::nullopt;
    }

    if (!validate_relocated_source_identities(
            projected_semantics.source_identities,
            projected_semantics.records.source_files, diagnostics)) {
        return std::nullopt;
    }
    auto validated_semantics = semantic::Model::from_records(
        std::move(projected_semantics.records));
    if (!validated_semantics) {
        diagnostics.error(
            "FSIM-ART-HIR-001",
            "compiled-HIR source relocation invalidated semantic identities");
        return std::nullopt;
    }

    return serialize_cache_compiled_hir_bundle_with_projected_sources(
        design, std::move(*validated_semantics), projected_dependencies,
        projected_systemverilog, projected_vhdl_units, diagnostics);
}

std::optional<std::vector<library::SourceNameMapping>>
compiled_cache_source_mappings(
    const CheckedProject& checked,
    const std::filesystem::path& base_directory,
    diagnostic::Engine& diagnostics)
{
    std::vector<library::SourceNameMapping> result;
    std::set<std::string> producer_keys;
    // One canonical identity per producer instead of comparing every pair
    // of producers on the file system.
    std::set<std::string> canonical_producers;
    // Hard links share no canonical path: producers of one size are
    // compared as files.
    std::map<std::uintmax_t, std::vector<std::filesystem::path>>
        producers_by_size;
    std::set<std::string> logical_names;
    bool valid = true;
    const auto add = [&](const std::filesystem::path& path,
                         auto&& make_logical) {
        if (path.empty()) {
            return;
        }
        const auto producer_key = source_path_key(path);
        if (producer_keys.contains(producer_key)) {
            return;
        }
        std::error_code canonical_error;
        const auto canonical = support::native_fs::weakly_canonical(
            path, canonical_error);
        const auto canonical_key = canonical_error
            ? producer_key : source_path_key(canonical);
        if (!canonical_producers.insert(canonical_key).second) {
            return;
        }
        std::error_code size_error;
        const auto size = support::native_fs::file_size(path, size_error);
        if (!size_error) {
            auto& peers = producers_by_size[size];
            if (std::ranges::any_of(peers, [&](const auto& peer) {
                    std::error_code equivalent_error;
                    return support::native_fs::equivalent(
                               path, peer, equivalent_error)
                        && !equivalent_error;
                })) {
                return;
            }
            peers.push_back(path);
        }
        const auto producer = support::path_to_utf8(path.lexically_normal());
        producer_keys.insert(producer_key);
        auto logical = support::path_to_utf8(
            std::filesystem::path { make_logical() }.lexically_normal());
        if (logical.empty()
            || !logical_names.insert(source_path_key(
                    support::path_from_utf8(logical))).second) {
            diagnostics.error(
                "FSIM-CACHE-0001",
                "compiled-HIR cache source relocation is not bijective for '"
                    + producer + "'");
            valid = false;
            return;
        }
        result.push_back({ producer, std::move(logical) });
    };
    const auto logical_name = [&](const std::string_view role,
                                  const std::size_t ordinal,
                                  const std::filesystem::path& path,
                                  const std::string_view digest) {
        const auto category = std::string { role } + "/"
            + std::to_string(ordinal);
        const auto stable = stable_cache_source_name(path, base_directory);
        if (support::path_is_portably_absolute(
                support::path_from_utf8(stable))) {
            return fallback_logical_name(category, digest, path);
        }
        return support::path_to_utf8(
            std::filesystem::path { "cache-sources" }
            / category / stable);
    };
    const auto add_source = [&](const CheckedSource& source,
                                const std::string_view category,
                                const std::size_t source_index) {
        add(source.path, [&] {
            return logical_name(category, source_index,
                source.path, source.content_digest);
        });
        for (std::size_t index = 0;
             index < source.dependencies.size(); ++index) {
            const auto& dependency = source.dependencies[index];
            const auto role = std::string { category } + "/"
                + std::to_string(source_index) + "/dependency";
            add(dependency.path, [&] {
                return logical_name(role, index, dependency.path,
                    dependency.content_digest);
            });
        }
    };
    for (std::size_t index = 0; index < checked.hdl_sources.size(); ++index) {
        add_source(checked.hdl_sources[index], "hdl", index);
    }
    for (std::size_t index = 0;
         index < checked.systemc_sources.size(); ++index) {
        add_source(checked.systemc_sources[index], "systemc", index);
    }
    for (std::size_t index = 0;
         index < checked.standard_sources.size(); ++index) {
        add_source(checked.standard_sources[index], "standard", index);
    }

    for (std::size_t index = 0;
         index < checked.semantics.source_files().size(); ++index) {
        const auto& file = checked.semantics.source_files()[index];
        const auto path = support::path_from_utf8(file.physical_name);
        if (support::path_is_portably_absolute(path)) {
            add(path, [&] {
                return logical_name(
                    "semantic", index, path, file.content_digest);
            });
        }
    }
    // Spans repeat a few file names; a name already handled adds nothing.
    std::unordered_set<std::string_view> span_names;
    for (const auto& span : checked.semantics.source_spans()) {
        if (!span_names.insert(span.logical_name).second) {
            continue;
        }
        const auto path = support::path_from_utf8(span.logical_name);
        if (support::path_is_portably_absolute(path)) {
            const auto& file = checked.semantics.source_files().at(
                span.file.value());
            add(path, [&] {
                return logical_name(
                    "span", span.id.value(), path, file.content_digest);
            });
        }
    }
    for (std::size_t index = 0;
         index < checked.semantics.expansions().size(); ++index) {
        const auto& expansion = checked.semantics.expansions()[index];
        std::size_t source_index = 0;
        for (const auto& path : expansion_source_paths(
                 expansion.description)) {
            if (support::path_is_portably_absolute(path)) {
                const auto role = std::string { "expansion/" }
                    + std::to_string(index);
                const auto ordinal = source_index++;
                add(path, [&] {
                    return logical_name(role, ordinal, path,
                        std::string_view { });
                });
            }
        }
    }
    for (std::size_t index = 0;
         index < checked.dependencies().size(); ++index) {
        const auto& dependency = checked.dependencies()[index];
        const auto path = support::path_from_utf8(
            dependency.logical_name);
        if (support::path_is_portably_absolute(path)) {
            add(path, [&] {
                return logical_name(
                    "dependency", index, path,
                    dependency.content_digest);
            });
        }
    }
    const auto add_dependencies = [&](const auto& units,
                                      const std::string_view language) {
        for (std::size_t unit_index = 0;
             unit_index < units.size(); ++unit_index) {
            for (std::size_t dependency_index = 0;
                 dependency_index
                     < units[unit_index].source_dependencies.size();
                 ++dependency_index) {
                const auto path = support::path_from_utf8(
                    units[unit_index]
                        .source_dependencies[dependency_index]);
                if (!support::path_is_portably_absolute(path)) {
                    continue;
                }
                const auto role = std::string { language } + "/"
                    + std::to_string(unit_index) + "/dependency";
                add(path, [&] {
                    return logical_name(role, dependency_index, path,
                        std::string_view { });
                });
            }
        }
    };
    add_dependencies(checked.systemverilog_hir.units(), "systemverilog");
    add_dependencies(checked.vhdl_hir.units(), "vhdl");
    return valid
        ? std::optional { std::move(result) }
        : std::nullopt;
}

bool normalize_compiled_design_source_paths(
    CheckedProject& checked,
    const std::filesystem::path& base_directory,
    diagnostic::Engine& diagnostics)
{
    const auto mappings = compiled_cache_source_mappings(
        checked, base_directory, diagnostics);
    if (!mappings) {
        return false;
    }
    std::vector<library::SourceNameMapping> normalized;
    normalized.reserve(mappings->size());
    for (const auto& mapping : *mappings) {
        normalized.push_back(
            { mapping.producer_name, mapping.producer_name });
    }
    return relocate_compiled_design_sources(
        checked, normalized, diagnostics);
}

semantic::CompiledLinkResult install_linked_compiled_design(
    CheckedProject& checked,
    std::vector<semantic::CompiledDesign> inputs)
{
    auto linked = semantic::link_compiled_designs(std::move(inputs));
    if (!linked.ok()) {
        return linked;
    }
    // The analysis order is the checked inputs', not the linked HIR's.
    linked.design->set_vhdl_analysis_order(checked.vhdl_analysis_order());
    static_cast<semantic::CompiledDesign&>(checked) = std::move(*linked.design);
    return linked;
}

bool relocate_compiled_design_sources(
    semantic::CompiledDesign& design,
    const std::span<const library::SourceNameMapping> mappings,
    diagnostic::Engine& diagnostics)
{
    const auto mapping_index = prepare_source_mappings(mappings, diagnostics);
    if (!mapping_index) {
        return false;
    }
    auto records = std::move(design.semantics).take_records();
    std::vector<std::string> producer_source_names;
    producer_source_names.reserve(records.source_spans.size());
    for (const auto& span : records.source_spans) {
        producer_source_names.push_back(span.logical_name);
    }
    std::vector<SourceIdentity> source_identities;
    source_identities.reserve(records.source_files.size());
    for (const auto& file : records.source_files) {
        source_identities.push_back(source_identity(file));
    }
    bool valid = true;
    for (auto& file : records.source_files) {
        valid = relocate_name(
                    file.physical_name, *mapping_index, diagnostics)
            && valid;
    }
    for (auto& expansion : records.expansions) {
        valid = relocate_expansion_description(
                    expansion.description, *mapping_index, diagnostics)
            && valid;
    }
    for (auto& span : records.source_spans) {
        valid = relocate_name(
                    span.logical_name, *mapping_index, diagnostics)
            && valid;
    }
    for (auto& dependency : design.mutable_dependencies()) {
        valid = relocate_name(
                    dependency.logical_name, *mapping_index, diagnostics)
            && valid;
    }
    for (auto& unit : design.mutable_systemverilog().mutable_units()) {
        for (auto& dependency : unit.source_dependencies) {
            valid = relocate_name(dependency, *mapping_index, diagnostics)
                && valid;
        }
    }
    for (auto& unit : design.mutable_vhdl().mutable_units()) {
        for (auto& dependency : unit.source_dependencies) {
            valid = relocate_name(dependency, *mapping_index, diagnostics)
                && valid;
        }
    }
    if (!valid) {
        return false;
    }
    const auto relocate_generated_collection = [&](auto& collection) {
        relocate_generated_text(collection, producer_source_names,
            records.source_spans, valid);
    };
    auto& vhdl = design.mutable_vhdl();
    relocate_vhdl_identities(vhdl.mutable_units(), *mapping_index);
    relocate_vhdl_identities(vhdl.mutable_declarations(), *mapping_index);
    relocate_vhdl_identities(vhdl.mutable_types(), *mapping_index);
    relocate_vhdl_identities(vhdl.mutable_overload_sets(), *mapping_index);
    relocate_vhdl_identities(vhdl.mutable_expressions(), *mapping_index);
    relocate_vhdl_identities(vhdl.mutable_statements(), *mapping_index);
    relocate_vhdl_identities(vhdl.mutable_processes(), *mapping_index);
    relocate_vhdl_identities(vhdl.mutable_instances(), *mapping_index);
    // The semantic model's type marks carry the same VHDL declaration
    // identities (a type's base, a value's type): a declaration copied from
    // a standard-library template (package instance, 4.9) names the
    // template's producer path there too.
    // A design without VHDL units holds no VHDL declaration identity.
    if (!vhdl.units().empty()) {
        for (auto& type : records.types) {
            relocate_vhdl_identity(type.base.spelling, *mapping_index);
        }
        for (auto& value : records.values) {
            relocate_vhdl_identity(value.type.spelling, *mapping_index);
        }
    }
    auto& systemverilog = design.mutable_systemverilog();
    relocate_generated_collection(systemverilog.mutable_units());
    relocate_generated_collection(systemverilog.mutable_declarations());
    relocate_generated_collection(systemverilog.mutable_types());
    relocate_generated_collection(systemverilog.mutable_expressions());
    relocate_generated_collection(systemverilog.mutable_statements());
    relocate_generated_collection(systemverilog.mutable_processes());
    relocate_generated_collection(systemverilog.mutable_classes());
    relocate_generated_collection(systemverilog.mutable_instances());
    relocate_generated_collection(systemverilog.mutable_udps());
    relocate_generated_collection(
        systemverilog.mutable_dpi_declarations());
    relocate_generated_collection(
        systemverilog.mutable_covergroup_instances());
    if (!valid) {
        diagnostics.error(
            "FSIM-ART-HIR-001",
            "compiled-HIR generated source-name text has invalid provenance");
        return false;
    }
    if (!validate_relocated_source_identities(
            source_identities, records.source_files, diagnostics)) {
        return false;
    }
    auto semantics = semantic::Model::from_records(std::move(records));
    if (!semantics) {
        diagnostics.error(
            "FSIM-ART-HIR-001",
            "compiled-HIR source relocation invalidated semantic identities");
        return false;
    }
    design.semantics = std::move(*semantics);
    if (!design.valid()) {
        diagnostics.error(
            "FSIM-ART-HIR-001",
            "compiled-HIR source relocation produced an invalid bundle");
        return false;
    }
    design.refresh_lookup_indexes();
    return true;
}

} // namespace fsim::app::application_detail
