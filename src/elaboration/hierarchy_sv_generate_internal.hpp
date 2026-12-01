// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::elaboration::hierarchy_sv_generate_detail {

struct Occurrence {
    // The region is borrowed from the compiled unit; the caller must keep the
    // compiled design alive while consuming the result.
    const semantic::sv::GenerateRegion* region { };
    std::string path;
    // Shared: occurrences of identical instance templates reuse one
    // specialization (see HierarchyBuilder::cached_generate_occurrences).
    std::shared_ptr<const semantic::SpecializedHirUnit> specialization;
    // Of an iteration of a loop generate: the genvar value and the path of
    // the scope that holds the generate.
    std::int64_t genvar_value { };
    std::string parent_path;
    // The position of the occurrence of the generate block that encloses
    // this one in the collection; none for one directly in the unit. An
    // unnamed `else` that adds no scope (IEEE 1800-2023 27.5) is still the
    // enclosing occurrence of the blocks nested in it.
    std::optional<std::size_t> parent;
    // The block's name segment (its label; empty for an unnamed `else` that
    // adds no scope) and whether it adds a scope (gate BE H3).
    std::string name;
    bool adds_scope { true };
};

struct Diagnostic {
    std::string code;
    std::string message;
    semantic::SourceSpanId source;
};

struct CollectionResult {
    std::vector<Occurrence> occurrences;
    std::optional<Diagnostic> diagnostic;
};

struct ValidationResult {
    std::optional<Diagnostic> diagnostic;

    [[nodiscard]] bool valid() const noexcept
    {
        return !diagnostic.has_value();
    }
};

[[nodiscard]] CollectionResult collect_occurrences(
    const semantic::sv::Unit& unit,
    std::string_view parent_path,
    const semantic::SpecializedHirUnit& specialization);

[[nodiscard]] ValidationResult validate_generated_constant(
    const Occurrence& occurrence,
    semantic::DeclarationId declaration_id);

} // namespace fsim::elaboration::hierarchy_sv_generate_detail
