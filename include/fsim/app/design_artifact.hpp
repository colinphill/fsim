// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/design_ir.hpp"
#include "fsim/semantic/model.hpp"

#include <cstddef>
#include <optional>
#include <istream>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::app {

// The payload schema constants are in fsim/app/artifact_schema.hpp.
// A UVM testbench's compiled HIR decodes to about 270 MiB.
inline constexpr std::size_t kCompiledHirDecodeBudgetBytes
    = 512U * 1024U * 1024U;

[[nodiscard]] std::optional<std::string> serialize_runtime_state(
    const elaboration::ElaboratedDesign& design,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::string> serialize_runtime_state(
    const elaboration::ElaboratedDesign& design,
    const semantic::HierarchyPathTable& paths,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::string> serialize_runtime_state(
    elaboration::ElaboratedDesign&& design,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::string> serialize_runtime_state(
    elaboration::ElaboratedDesign&& design,
    const semantic::HierarchyPathTable& paths,
    diagnostic::Engine& diagnostics);
// The design's runtime state streamed to `output` (the same bytes as the
// string forms; C4: the snapshot stores it without holding it whole).
[[nodiscard]] bool serialize_runtime_state(
    const elaboration::ElaboratedDesign& design,
    const semantic::HierarchyPathTable& paths,
    std::ostream& output,
    diagnostic::Engine& diagnostics);
[[nodiscard]] bool serialize_runtime_state(
    elaboration::ElaboratedDesign&& design,
    const semantic::HierarchyPathTable& paths,
    std::ostream& output,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::string> runtime_state_checksum(
    const elaboration::ElaboratedDesignState& state,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::string> runtime_state_checksum(
    const elaboration::ElaboratedDesignState& state,
    const semantic::HierarchyPathTable& paths,
    diagnostic::Engine& diagnostics);
[[nodiscard]] bool serialize_runtime_state(
    const elaboration::ElaboratedDesignState& state,
    std::ostream& output,
    diagnostic::Engine& diagnostics);
[[nodiscard]] bool serialize_runtime_state(
    const elaboration::ElaboratedDesignState& state,
    const semantic::HierarchyPathTable& paths,
    std::ostream& output,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<elaboration::ElaboratedDesign>
deserialize_runtime_state(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<elaboration::ElaboratedDesign>
deserialize_runtime_state(
    std::string_view bytes,
    std::string source_name,
    const semantic::HierarchyPathTable& paths,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<elaboration::ElaboratedDesign>
deserialize_runtime_state(
    std::istream& input,
    std::uint64_t size,
    std::string source_name,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<elaboration::ElaboratedDesign>
deserialize_runtime_state(
    std::istream& input,
    std::uint64_t size,
    std::string source_name,
    const semantic::HierarchyPathTable& paths,
    diagnostic::Engine& diagnostics);

[[nodiscard]] std::optional<std::string> serialize_semantic_state(
    const semantic::Model& model,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<semantic::Model> deserialize_semantic_state(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);

[[nodiscard]] std::optional<std::string> serialize_compiled_hir_bundle(
    const semantic::CompiledDesign& design,
    diagnostic::Engine& diagnostics);
/// Publish-side encode of the design this process just elaborated: the
/// structural HIR checks run only when FSIM_VERIFY_ARTIFACT=1.
[[nodiscard]] std::optional<std::string> serialize_elaborated_compiled_hir_bundle(
    const semantic::CompiledDesign& design,
    diagnostic::Engine& diagnostics);
// The same bytes streamed to `output` (C4): only the VHDL state's size is
// computed ahead (a counting pass); the state itself is never held whole.
[[nodiscard]] bool serialize_elaborated_compiled_hir_bundle(
    const semantic::CompiledDesign& design,
    std::ostream& output,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<semantic::CompiledDesign>
deserialize_compiled_hir_bundle(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);
/// The bundle without its VHDL HIR (left empty), for a trusted load that
/// decodes that HIR on demand with deserialize_compiled_hir_bundle_vhdl.
[[nodiscard]] std::optional<semantic::CompiledDesign>
deserialize_compiled_hir_bundle_without_vhdl(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);
/// The bundle's serialized VHDL HIR state (a view into `bytes`), or nothing
/// when the bundle's layout cannot be read.
[[nodiscard]] std::optional<std::string_view>
compiled_hir_bundle_vhdl_state(std::string_view bytes);
/// A VHDL HIR state taken from a bundle by compiled_hir_bundle_vhdl_state,
/// trusted (no structural checks against the semantic state, which the
/// bundle's trusted load skipped as well).
[[nodiscard]] std::optional<semantic::vhdl::Hir>
deserialize_trusted_vhdl_hir_state(
    std::string_view state,
    std::string source_name,
    diagnostic::Engine& diagnostics);

/// The SystemVerilog HIR expression table of a compiled-HIR bundle, decoded
/// trusted: a trusted load reads it again on first use (Q-C4-7 s2).
[[nodiscard]] std::optional<std::vector<semantic::sv::Expression>>
deserialize_trusted_systemverilog_hir_expressions(
    std::string_view bundle,
    std::string source_name,
    diagnostic::Engine& diagnostics);

/// Reads only the identity headers of a compiled-HIR bundle: a description
/// of the first schema (bundle or inner state) that differs from this
/// build's, or nullopt when every header is current or the bytes are not a
/// bundle at all (a corrupt payload stays a decode error).
[[nodiscard]] std::optional<std::string> compiled_hir_bundle_outdated(
    std::string_view bytes);

[[nodiscard]] std::optional<std::string> serialize_design_ir_state(
    const semantic::design::DesignIr& design,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::string> serialize_design_ir_state(
    const semantic::design::DesignIr& design,
    const semantic::HierarchyPathTable& paths,
    diagnostic::Engine& diagnostics);
// Streamed to `output` (the same bytes; C4 M2).
[[nodiscard]] bool serialize_design_ir_state(
    const semantic::design::DesignIr& design,
    const semantic::HierarchyPathTable& paths,
    std::ostream& output,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<semantic::design::DesignIr>
deserialize_design_ir_state(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<semantic::design::DesignIr>
deserialize_design_ir_state(
    std::string_view bytes,
    std::string source_name,
    const semantic::HierarchyPathTable& paths,
    diagnostic::Engine& diagnostics);

[[nodiscard]] std::optional<std::string>
serialize_systemverilog_constraint_hir_state(
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<semantic::sv::Hir>
deserialize_systemverilog_constraint_hir_state(
    std::string_view bytes,
    std::string source_name,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics);

[[nodiscard]] std::optional<std::string>
serialize_systemverilog_coverage_state(
    const runtime::SystemVerilogCoverageState& state,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<runtime::SystemVerilogCoverageState>
deserialize_systemverilog_coverage_state(
    std::string_view bytes,
    std::string source_name,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics);

[[nodiscard]] std::optional<std::string>
serialize_systemverilog_uvm_state(
    const runtime::SystemVerilogUvmCheckpointArtifact& state,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<runtime::SystemVerilogUvmCheckpointArtifact>
deserialize_systemverilog_uvm_state(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);

/// The specializations' VPI tables, one record per specialization in its
/// order: a design file's own payload, which a trusted load decodes on first
/// VPI use (Q-C4-7 s2a).
[[nodiscard]] std::optional<std::string> serialize_vpi_tables(
    std::span<const elaboration::SpecializationVpiTables> tables,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::vector<elaboration::SpecializationVpiTables>>
deserialize_vpi_tables(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);

/// The compiled class specializations a design was elaborated with, so a
/// simulate of the artifact need not re-run specialize_classes.
[[nodiscard]] std::optional<std::string>
serialize_systemverilog_class_specializations(
    std::span<const semantic::sv::ClassSpecialization> specializations,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<std::vector<semantic::sv::ClassSpecialization>>
deserialize_systemverilog_class_specializations(
    std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics);

[[nodiscard]] std::optional<std::string> serialize_vhdl_hir_state(
    const semantic::vhdl::Hir& hir,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics);
[[nodiscard]] std::optional<semantic::vhdl::Hir> deserialize_vhdl_hir_state(
    std::string_view bytes,
    std::string source_name,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics);

[[nodiscard]] bool publish_design_artifact(
    const project::Config& config,
    const BuiltProject& project,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics);
[[nodiscard]] bool publish_design_artifact(
    const project::Config& config,
    BuiltProject&& project,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics);

[[nodiscard]] std::optional<BuiltProject> load_design_artifact(
    const std::filesystem::path& directory,
    diagnostic::Engine& diagnostics);

} // namespace fsim::app
