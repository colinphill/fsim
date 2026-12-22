// SPDX-License-Identifier: Apache-2.0
#pragma once

#define FSIM_DESIGN_ARTIFACT_CODEC_RUNTIME
#define FSIM_DESIGN_ARTIFACT_CODEC_COVERAGE_UVM
#define FSIM_DESIGN_ARTIFACT_CODEC_DESIGN_IR
#define FSIM_DESIGN_ARTIFACT_CODEC_SEMANTIC
#define FSIM_DESIGN_ARTIFACT_CODEC_SV_HIR
#define FSIM_DESIGN_ARTIFACT_CODEC_VHDL_HIR
#include "../runtime/simir_operation_list_sharing.hpp"
#include "fsim/app/design_artifact.hpp"
#include "fsim/semantic/hierarchy_path.hpp"
#include "fsim/support/teardown.hpp"
#include "fsim/support/dpi_identity.hpp"
#include "fsim/support/gate_driver.hpp"
#include "fsim/support/generated_object_origin.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/trace.hpp"

#include "../diagnostic/artifact_identity.hpp"
#include "../elaboration/elaborated_design_process_access.hpp"

#include <cstdio>
#include <boost/pfr/core.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iterator>
#include <istream>
#include <limits>
#include <memory>
#include <new>
#include <ostream>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace fsim::app {
namespace codec_detail {

    constexpr std::string_view kCode = "FSIM-ART-0013";

    // A decoded element is backed by at least one byte of its payload, and
    // a decoded HIR node takes a few times its encoded size in memory (a
    // VHDL expression: 1016 bytes for about 300 encoded). A payload may
    // therefore allocate this multiple of its own size: a large design's
    // HIR (X_DSP48E1's 154 MB of VITAL path aggregates) decodes, while the
    // allocations stay linear in the input bytes.
    // Sparse aggregates (12-13) leave out value-initialized fields, so a
    // record can take a few bytes for its whole sizeof: the multiple is 32.
    inline constexpr std::size_t kDecodeAllocationBytesPerPayloadByte = 32U;

    class DecodeBudget final {
    public:
        explicit DecodeBudget(const std::size_t maximum
            = kCompiledHirDecodeBudgetBytes)
            : remaining_(maximum)
        {
        }

        // The budget of decoding `payload_bytes`: the fixed floor, or the
        // payload's size times kDecodeAllocationBytesPerPayloadByte.
        [[nodiscard]] static DecodeBudget for_payload(
            const std::size_t payload_bytes) noexcept
        {
            const auto limit = std::numeric_limits<std::size_t>::max()
                / kDecodeAllocationBytesPerPayloadByte;
            const auto scaled = payload_bytes > limit
                ? std::numeric_limits<std::size_t>::max()
                : payload_bytes * kDecodeAllocationBytesPerPayloadByte;
            return DecodeBudget {
                std::max(kCompiledHirDecodeBudgetBytes, scaled) };
        }

        [[nodiscard]] bool consume(const std::uint64_t count,
            const std::size_t element_size) noexcept
        {
            if (element_size != 0U
                && count > remaining_ / element_size) {
                return false;
            }
            remaining_ -= static_cast<std::size_t>(count) * element_size;
            return true;
        }

    private:
        std::size_t remaining_ { };
    };

    template <typename Result, typename Operation>
    std::optional<Result> translate_decode_allocation_failure(
        const std::string_view source_name,
        diagnostic::Engine& diagnostics,
        Operation&& operation)
    {
        try {
            return std::invoke(std::forward<Operation>(operation));
        } catch (const std::bad_alloc&) {
            diagnostics.error(
                std::string { kCode },
                "design state allocation failed while decoding",
                { std::string { source_name }, { 1, 1, 0 }, { 1, 1, 0 } });
        } catch (const std::length_error&) {
            diagnostics.error(
                std::string { kCode },
                "design state allocation exceeds the host container limit",
                { std::string { source_name }, { 1, 1, 0 }, { 1, 1, 0 } });
        }
        return std::nullopt;
    }

    struct SystemVerilogConstraintHirState {
        std::vector<semantic::sv::Unit> units;
        std::vector<semantic::sv::Declaration> declarations;
        std::vector<semantic::sv::TypeDefinition> types;
        std::vector<semantic::sv::Expression> expressions;
        std::vector<semantic::sv::Statement> statements;
        std::vector<semantic::sv::Process> processes;
        std::vector<semantic::sv::ClassDeclaration> classes;
        std::vector<semantic::sv::Instance> instances;
        std::vector<semantic::sv::UdpDeclaration> udps;
        std::vector<semantic::sv::DpiDeclaration> dpi_declarations;
        std::vector<semantic::sv::CovergroupInstance> covergroup_instances;
    };

    template <typename T>
    class ProjectedHirRecords final {
    public:
        using value_type = T;

        class ConstIterator final {
        public:
            using value_type = T;
            using difference_type = std::ptrdiff_t;
            using iterator_category = std::forward_iterator_tag;

            ConstIterator() = default;

            [[nodiscard]] const T& operator*() const
            {
                return records_->at(index_);
            }

            ConstIterator& operator++()
            {
                ++index_;
                return *this;
            }

            ConstIterator operator++(int)
            {
                auto previous = *this;
                ++*this;
                return previous;
            }

            friend bool operator==(
                const ConstIterator&, const ConstIterator&) = default;

        private:
            friend class ProjectedHirRecords;

            ConstIterator(
                const ProjectedHirRecords* records, const std::size_t index)
                : records_(records)
                , index_(index)
            {
            }

            const ProjectedHirRecords* records_ { };
            std::size_t index_ { };
        };

        ProjectedHirRecords() = default;

        ProjectedHirRecords(const std::span<const T> source)
            : source_(source)
        {
        }

        ProjectedHirRecords(const std::vector<T>& source)
            : source_(source)
        {
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return source_.size();
        }

        [[nodiscard]] const T& at(const std::size_t index) const noexcept
        {
            const auto replacement = std::ranges::lower_bound(
                replacements_, index, { }, &Replacement::index);
            if (replacement != replacements_.end()
                && replacement->index == index) {
                return replacement->value;
            }
            return source_[index];
        }

        [[nodiscard]] const T& operator[](const std::size_t index) const noexcept
        {
            return at(index);
        }

        [[nodiscard]] T& project(const std::size_t index)
        {
            auto replacement = std::ranges::lower_bound(
                replacements_, index, { }, &Replacement::index);
            if (replacement == replacements_.end()
                || replacement->index != index) {
                replacement = replacements_.insert(
                    replacement, Replacement { index, source_[index] });
            }
            return replacement->value;
        }

        [[nodiscard]] std::span<const T> source() const noexcept
        {
            return source_;
        }

        [[nodiscard]] ConstIterator begin() const noexcept
        {
            return { this, 0U };
        }

        [[nodiscard]] ConstIterator end() const noexcept
        {
            return { this, size() };
        }

    private:
        struct Replacement {
            std::size_t index { };
            T value;
        };

        std::span<const T> source_;
        std::vector<Replacement> replacements_;
    };

    struct SystemVerilogConstraintHirView {
        ProjectedHirRecords<semantic::sv::Unit> units;
        ProjectedHirRecords<semantic::sv::Declaration> declarations;
        ProjectedHirRecords<semantic::sv::TypeDefinition> types;
        ProjectedHirRecords<semantic::sv::Expression> expressions;
        ProjectedHirRecords<semantic::sv::Statement> statements;
        ProjectedHirRecords<semantic::sv::Process> processes;
        ProjectedHirRecords<semantic::sv::ClassDeclaration> classes;
        ProjectedHirRecords<semantic::sv::Instance> instances;
        ProjectedHirRecords<semantic::sv::UdpDeclaration> udps;
        ProjectedHirRecords<semantic::sv::DpiDeclaration> dpi_declarations;
        ProjectedHirRecords<semantic::sv::CovergroupInstance>
            covergroup_instances;
    };

    struct VhdlHirState {
        std::vector<semantic::vhdl::Unit> units;
        std::vector<semantic::vhdl::Declaration> declarations;
        std::vector<semantic::vhdl::TypeDefinition> types;
        std::vector<semantic::vhdl::OverloadSet> overload_sets;
        std::vector<semantic::vhdl::Expression> expressions;
        std::vector<semantic::vhdl::Statement> statements;
        std::vector<semantic::vhdl::Process> processes;
        std::vector<semantic::vhdl::Instance> instances;
    };

    struct VhdlHirView {
        std::span<const semantic::vhdl::Unit> units;
        std::span<const semantic::vhdl::Declaration> declarations;
        std::span<const semantic::vhdl::TypeDefinition> types;
        std::span<const semantic::vhdl::OverloadSet> overload_sets;
        std::span<const semantic::vhdl::Expression> expressions;
        std::span<const semantic::vhdl::Statement> statements;
        std::span<const semantic::vhdl::Process> processes;
        std::span<const semantic::vhdl::Instance> instances;
    };

    // Serialization-only view of a Model's records; the fields mirror
    // semantic::ModelRecords one for one, so the wire bytes are identical to
    // serializing a ModelRecords copy (a sparse aggregate's mask treats an
    // empty span as an empty vector).
    struct ModelRecordsView {
        std::span<const semantic::SourceFile> source_files;
        std::span<const semantic::Expansion> expansions;
        std::span<const semantic::SourceSpan> source_spans;
        std::span<const semantic::Origin> origins;
        std::span<const semantic::Scope> scopes;
        std::span<const semantic::Unit> units;
        std::span<const semantic::Type> types;
        std::span<const semantic::Value> values;
        std::span<const semantic::Instance> instances;
        std::span<const semantic::Declaration> declarations;
        std::span<const semantic::ExpressionIdentity> expression_identities;
        std::span<const semantic::StatementIdentity> statement_identities;
        std::span<const semantic::ProcessIdentity> process_identities;
    };

    [[nodiscard]] inline ModelRecordsView model_records_view(
        const semantic::Model& model) noexcept
    {
        return {
            model.source_files(), model.expansions(), model.source_spans(),
            model.origins(), model.scopes(), model.units(), model.types(),
            model.values(), model.instances(), model.declarations(),
            model.expression_identities(), model.statement_identities(),
            model.process_identities()
        };
    }

    // The decoded tail of a compiled-HIR bundle (after its three states).
    struct CompiledHirBundleDecoded {
        std::vector<semantic::CompiledDependency> dependencies;
        std::vector<semantic::CompiledReference> references;
    };

    template <typename T>
    struct IsVector : std::false_type { };
    template <typename T, typename Allocator>
    struct IsVector<std::vector<T, Allocator>> : std::true_type { };
    template <typename T>
    struct IsVector<support::RareVector<T>> : std::true_type { };
    template <typename T>
    struct IsVector<ProjectedHirRecords<T>> : std::true_type { };

    template <typename T>
    struct IsSpan : std::false_type { };
    template <typename T, std::size_t Extent>
    struct IsSpan<std::span<T, Extent>> : std::true_type { };

    template <typename T>
    struct IsOptional : std::false_type { };
    template <typename T>
    struct IsOptional<std::optional<T>> : std::true_type { };
    template <typename T>
    struct IsOptional<support::RareOptional<T>> : std::true_type { };

    template <typename T>
    struct IsVariant : std::false_type { };
    template <typename... Values>
    struct IsVariant<std::variant<Values...>> : std::true_type { };

    template <typename T>
    struct IsPair : std::false_type { };
    template <typename First, typename Second>
    struct IsPair<std::pair<First, Second>> : std::true_type { };

    template <typename T>
    struct IsArray : std::false_type { };
    template <typename Value, std::size_t Size>
    struct IsArray<std::array<Value, Size>> : std::true_type { };

    template <typename T>
    struct IsSharedPtr : std::false_type { };
    template <typename T>
    struct IsSharedPtr<std::shared_ptr<T>> : std::true_type { };

    template <typename T>
    constexpr bool valid_archive_enum(const T value) noexcept
    {
        if constexpr (
            std::same_as<T, runtime::simir::SignalUpdateDomain>) {
            return value >= runtime::simir::SignalUpdateDomain::generic
                && value
                    <= runtime::simir::SignalUpdateDomain::systemverilog_nba;
        } else if constexpr (std::same_as<T, runtime::simir::EdgeKind>) {
            return value >= runtime::simir::EdgeKind::any
                && value <= runtime::simir::EdgeKind::falling;
        } else if constexpr (
            std::same_as<T, runtime::simir::ProcessSchedulingDomain>) {
            return value
                    >= runtime::simir::ProcessSchedulingDomain::generic
                && value
                    <= runtime::simir::ProcessSchedulingDomain::systemverilog;
        } else if constexpr (
            std::same_as<T, runtime::simir::ProcessStartupPhase>) {
            return value
                    >= runtime::simir::ProcessStartupPhase::ordinary
                && value
                    <= runtime::simir::ProcessStartupPhase::
                        declaration_initializer;
        } else if constexpr (
            std::same_as<T, support::GeneratedObjectOrigin>) {
            return value >= support::GeneratedObjectOrigin::none
                && value <= support::GeneratedObjectOrigin::primitive_assign;
        } else if constexpr (std::same_as<T, support::GateDriverSlot>) {
            return value >= support::GateDriverSlot::none
                && value <= support::GateDriverSlot::switch_right;
        } else if constexpr (std::same_as<T, semantic::CompiledReferenceKind>) {
            return value >= semantic::CompiledReferenceKind::package
                && value <= semantic::CompiledReferenceKind::context;
        } else if constexpr (
            std::same_as<T, semantic::sv::DeclarationForm>) {
            return value >= semantic::sv::DeclarationForm::parameter
                && value <= semantic::sv::DeclarationForm::nettype_declaration;
        } else if constexpr (std::same_as<T, frontend::SystemVerilogScalarKind>) {
            return value >= frontend::SystemVerilogScalarKind::None
                && value <= frontend::SystemVerilogScalarKind::Chandle;
        } else if constexpr (
            std::same_as<T, frontend::SystemVerilogDecimalLiteralKind>) {
            return value >= frontend::SystemVerilogDecimalLiteralKind::Real
                && value <= frontend::SystemVerilogDecimalLiteralKind::Time;
        } else if constexpr (std::same_as<T, frontend::PackedAggregateKind>) {
            return value >= frontend::PackedAggregateKind::None
                && value <= frontend::PackedAggregateKind::TaggedUnion;
        } else if constexpr (
            std::same_as<T, frontend::VhdlUnspecifiedTypeClass>) {
            return value >= frontend::VhdlUnspecifiedTypeClass::None
                && value <= frontend::VhdlUnspecifiedTypeClass::File;
        } else if constexpr (
            std::same_as<T, frontend::VhdlPredefinedSubtypeAttribute>) {
            return value >= frontend::VhdlPredefinedSubtypeAttribute::None
                && value
                    <= frontend::VhdlPredefinedSubtypeAttribute::Element;
        } else if constexpr (
            std::same_as<T, frontend::VhdlModeViewElementKind>) {
            return value >= frontend::VhdlModeViewElementKind::direction
                && value <= frontend::VhdlModeViewElementKind::array_view;
        } else if constexpr (
            std::same_as<T, frontend::VhdlModeViewIndicationKind>) {
            return value >= frontend::VhdlModeViewIndicationKind::record
                && value <= frontend::VhdlModeViewIndicationKind::array;
        } else if constexpr (
            std::same_as<T, frontend::SystemVerilogModportMemberKind>) {
            return value >= frontend::SystemVerilogModportMemberKind::Signal
                && value <= frontend::SystemVerilogModportMemberKind::Clocking;
        } else if constexpr (
            std::same_as<T, semantic::sv::ModportMemberKind>) {
            return value >= semantic::sv::ModportMemberKind::signal
                && value <= semantic::sv::ModportMemberKind::clocking;
        } else if constexpr (std::same_as<T, semantic::sv::UnitKind>) {
            return value >= semantic::sv::UnitKind::module
                && value <= semantic::sv::UnitKind::compilation_unit;
        } else if constexpr (std::same_as<T, semantic::sv::ActualKind>) {
            return value >= semantic::sv::ActualKind::expression
                && value <= semantic::sv::ActualKind::open;
        } else if constexpr (
            std::same_as<T, semantic::sv::ConfigurationRuleKind>) {
            return value >= semantic::sv::ConfigurationRuleKind::instance
                && value <= semantic::sv::ConfigurationRuleKind::cell;
        } else if constexpr (
            std::same_as<T, semantic::sv::ConfigurationSelectionKind>) {
            return value >= semantic::sv::ConfigurationSelectionKind::use
                && value
                    <= semantic::sv::ConfigurationSelectionKind::liblist;
        } else if constexpr (std::same_as<T, support::UvmRole>) {
            return support::valid_uvm_role(value);
        } else if constexpr (std::same_as<T, semantic::sv::ClassLifetime>) {
            return value >= semantic::sv::ClassLifetime::inherited
                && value <= semantic::sv::ClassLifetime::automatic;
        } else if constexpr (std::same_as<T, semantic::sv::ClassMethodKind>) {
            return value >= semantic::sv::ClassMethodKind::constructor
                && value <= semantic::sv::ClassMethodKind::task;
        } else if constexpr (
            std::same_as<T, semantic::sv::UnconnectedDrive>) {
            return value >= semantic::sv::UnconnectedDrive::none
                && value <= semantic::sv::UnconnectedDrive::pull_one;
        } else if constexpr (std::same_as<T, semantic::sv::UdpLevel>) {
            return value >= semantic::sv::UdpLevel::zero
                && value <= semantic::sv::UdpLevel::binary;
        } else if constexpr (std::same_as<T, semantic::sv::UdpEdge>) {
            return value >= semantic::sv::UdpEdge::none
                && value <= semantic::sv::UdpEdge::explicit_edge;
        } else if constexpr (std::same_as<T, semantic::sv::UdpOutput>) {
            return value >= semantic::sv::UdpOutput::zero
                && value <= semantic::sv::UdpOutput::no_change;
        } else if constexpr (std::same_as<T, semantic::sv::DpiDirection>) {
            return value >= semantic::sv::DpiDirection::import
                && value <= semantic::sv::DpiDirection::export_declaration;
        } else if constexpr (std::same_as<T, semantic::sv::DpiOwnerKind>) {
            return value >= semantic::sv::DpiOwnerKind::compilation_unit
                && value <= semantic::sv::DpiOwnerKind::design_unit;
        } else if constexpr (std::same_as<T, semantic::sv::DpiQualifier>) {
            return value >= semantic::sv::DpiQualifier::none
                && value <= semantic::sv::DpiQualifier::context;
        } else if constexpr (std::same_as<T, semantic::sv::DpiCallableKind>) {
            return value >= semantic::sv::DpiCallableKind::function
                && value <= semantic::sv::DpiCallableKind::task;
        } else if constexpr (
            std::same_as<T, semantic::sv::AssertionDeclarationKind>) {
            return value >= semantic::sv::AssertionDeclarationKind::sequence
                && value <= semantic::sv::AssertionDeclarationKind::checker;
        } else if constexpr (
            std::same_as<T, semantic::sv::AssertionFormalKind>) {
            return value >= semantic::sv::AssertionFormalKind::value
                && value <= semantic::sv::AssertionFormalKind::untyped;
        } else if constexpr (
            std::same_as<T, semantic::sv::AssertionReferenceKind>) {
            return value >= semantic::sv::AssertionReferenceKind::formal
                && value <= semantic::sv::AssertionReferenceKind::package;
        } else if constexpr (
            std::same_as<T, semantic::sv::SequenceRepetitionKind>) {
            return value >= semantic::sv::SequenceRepetitionKind::none
                && value
                    <= semantic::sv::SequenceRepetitionKind::goto_repetition;
        } else if constexpr (
            std::same_as<T, semantic::sv::SequenceBinaryKind>) {
            return value >= semantic::sv::SequenceBinaryKind::throughout
                && value <= semantic::sv::SequenceBinaryKind::within;
        } else if constexpr (
            std::same_as<T, semantic::sv::SequenceEndpointKind>) {
            return value >= semantic::sv::SequenceEndpointKind::matched
                && value <= semantic::sv::SequenceEndpointKind::triggered;
        } else if constexpr (
            std::same_as<T, semantic::sv::PropertyImplicationKind>) {
            return value >= semantic::sv::PropertyImplicationKind::overlapped
                && value
                    <= semantic::sv::PropertyImplicationKind::nonoverlapped;
        } else if constexpr (
            std::same_as<T, semantic::sv::PropertyUntilKind>) {
            return value >= semantic::sv::PropertyUntilKind::until
                && value <= semantic::sv::PropertyUntilKind::strong_until_with;
        } else if constexpr (
            std::same_as<T, semantic::sv::PropertyNexttimeKind>) {
            return value >= semantic::sv::PropertyNexttimeKind::nexttime
                && value <= semantic::sv::PropertyNexttimeKind::strong_nexttime;
        } else if constexpr (
            std::same_as<T, semantic::sv::PropertyRecurrenceKind>) {
            return value >= semantic::sv::PropertyRecurrenceKind::always
                && value
                    <= semantic::sv::PropertyRecurrenceKind::strong_eventually;
        } else if constexpr (
            std::same_as<T,
                semantic::sv::PropertySequenceStrengthKind>) {
            return value
                    >= semantic::sv::PropertySequenceStrengthKind::strong
                && value <= semantic::sv::PropertySequenceStrengthKind::weak;
        } else if constexpr (
            std::same_as<T, semantic::sv::PropertyAbortOutcome>) {
            return value >= semantic::sv::PropertyAbortOutcome::vacuous_success
                && value <= semantic::sv::PropertyAbortOutcome::failure;
        } else if constexpr (
            std::same_as<T, semantic::sv::CovergroupOwnerKind>) {
            return value >= semantic::sv::CovergroupOwnerKind::design_unit
                && value
                    <= semantic::sv::CovergroupOwnerKind::class_declaration;
        } else if constexpr (
            std::same_as<T, semantic::sv::CovergroupSamplingKind>) {
            return value >= semantic::sv::CovergroupSamplingKind::event
                && value
                    <= semantic::sv::CovergroupSamplingKind::with_function_sample;
        } else if constexpr (
            std::same_as<T, semantic::sv::CovergroupOptionScope>) {
            return value >= semantic::sv::CovergroupOptionScope::instance
                && value <= semantic::sv::CovergroupOptionScope::type;
        } else if constexpr (
            std::same_as<T, semantic::sv::CoverageItemKind>) {
            return value >= semantic::sv::CoverageItemKind::coverpoint
                && value <= semantic::sv::CoverageItemKind::cross;
        } else if constexpr (
            std::same_as<T, semantic::sv::CoverageReferenceKind>) {
            return value
                    >= semantic::sv::CoverageReferenceKind::constructor_formal
                && value <= semantic::sv::CoverageReferenceKind::qualified;
        } else if constexpr (
            std::same_as<T, semantic::sv::CoverageBinKind>) {
            return value >= semantic::sv::CoverageBinKind::regular
                && value <= semantic::sv::CoverageBinKind::illegal;
        } else if constexpr (
            std::same_as<T, semantic::sv::CoverageBinSelection>) {
            return value
                    >= semantic::sv::CoverageBinSelection::explicit_selection
                && value
                    <= semantic::sv::CoverageBinSelection::default_sequence;
        } else if constexpr (
            std::same_as<T,
                semantic::sv::CoverageTransitionRepetitionKind>) {
            return value
                    >= semantic::sv::CoverageTransitionRepetitionKind::none
                && value <= semantic::sv::CoverageTransitionRepetitionKind::nonconsecutive;
        } else if constexpr (
            std::same_as<T, semantic::sv::CoverageScalarKind>) {
            return value >= semantic::sv::CoverageScalarKind::none
                && value <= semantic::sv::CoverageScalarKind::chandle;
        } else if constexpr (std::same_as<T, semantic::sv::OutputFormat>) {
            return value >= semantic::sv::OutputFormat::binary
                && value <= semantic::sv::OutputFormat::library;
        } else if constexpr (std::same_as<T, semantic::sv::TypeForm>) {
            return value >= semantic::sv::TypeForm::unresolved
                && value <= semantic::sv::TypeForm::unpacked_union;
        } else if constexpr (
            std::same_as<T, runtime::simir::ContainerOrderingOperator>) {
            return value >= runtime::simir::ContainerOrderingOperator::reverse
                && value <= runtime::simir::ContainerOrderingOperator::shuffle;
        } else if constexpr (
            std::same_as<T, runtime::simir::FileTextTargetKind>) {
            return value >= runtime::simir::FileTextTargetKind::string_register
                && value <= runtime::simir::FileTextTargetKind::packed_signal;
        } else if constexpr (
            std::same_as<T, runtime::simir::InputScanFormat>) {
            return value >= runtime::simir::InputScanFormat::binary
                && value <= runtime::simir::InputScanFormat::vhdl_logic9_hexadecimal;
        } else if constexpr (
            std::same_as<T, runtime::simir::VhdlTextioRead>) {
            return value >= runtime::simir::VhdlTextioRead::none
                && value <= runtime::simir::VhdlTextioRead::logic9_synopsys;
        } else if constexpr (
            std::same_as<T, runtime::simir::ScopeTaskKind>) {
            return value >= runtime::simir::ScopeTaskKind::scope
                && value <= runtime::simir::ScopeTaskKind::showvars;
        } else if constexpr (
            std::same_as<T, runtime::simir::SimulationControlKind>) {
            return value >= runtime::simir::SimulationControlKind::save
                && value <= runtime::simir::SimulationControlKind::reset;
        } else if constexpr (
            std::same_as<T, runtime::simir::AssertionControlTask>) {
            return value >= runtime::simir::AssertionControlTask::assertcontrol
                && value <= runtime::simir::AssertionControlTask::assertvacuousoff;
        } else if constexpr (std::same_as<T, runtime::simir::OutputFormat>) {
            return value >= runtime::simir::OutputFormat::binary
                && value <= runtime::simir::OutputFormat::vhdl_characters;
        } else if constexpr (
            std::same_as<T, runtime::simir::SvaKind>) {
            return value >= runtime::simir::SvaKind::tick
                && value <= runtime::simir::SvaKind::call;
        } else if constexpr (
            std::same_as<T, runtime::simir::DynamicEventOperation>) {
            return value >= runtime::simir::DynamicEventOperation::create
                && value <= runtime::simir::DynamicEventOperation::count;
        } else if constexpr (
            std::same_as<T, runtime::simir::EventArrayOperation>) {
            return value >= runtime::simir::EventArrayOperation::wait
                && value <= runtime::simir::EventArrayOperation::object;
        } else if constexpr (
            std::same_as<T, runtime::simir::VhdlShapedOperation>) {
            return value >= runtime::simir::VhdlShapedOperation::create
                && value
                    <= runtime::simir::VhdlShapedOperation::slice_result;
        } else if constexpr (
            std::same_as<T, runtime::simir::VhdlShapedNumeric>) {
            return value >= runtime::simir::VhdlShapedNumeric::none
                && value <= runtime::simir::VhdlShapedNumeric::to_vector;
        } else if constexpr (
            std::same_as<T, runtime::simir::VhdlShapedNumericOperands>) {
            return value >= runtime::simir::VhdlShapedNumericOperands::vectors
                && value <= runtime::simir::VhdlShapedNumericOperands::integer;
        } else if constexpr (
            std::same_as<T, runtime::simir::VhdlShapedAttribute>) {
            return value >= runtime::simir::VhdlShapedAttribute::left
                && value <= runtime::simir::VhdlShapedAttribute::ascending;
        } else if constexpr (
            std::same_as<T, runtime::simir::StringMethodOperator>) {
            return value >= runtime::simir::StringMethodOperator::getc
                && value
                    <= runtime::simir::StringMethodOperator::vhdl_string_image;
        } else if constexpr (
            std::same_as<T, runtime::simir::VhdlReflectionClass>) {
            return value >= runtime::simir::VhdlReflectionClass::enumeration
                && value
                    <= runtime::simir::VhdlReflectionClass::protected_type;
        } else if constexpr (
            std::same_as<T, runtime::simir::VhdlReflectionApiKind>) {
            return value
                    >= runtime::simir::VhdlReflectionApiKind::create_subtype
                && value
                    <= runtime::simir::VhdlReflectionApiKind::file_open_kind;
        } else if constexpr (
            std::same_as<T, runtime::simir::CoverageSampleTrigger>) {
            return value >= runtime::simir::CoverageSampleTrigger::explicit_sample
                && value <= runtime::simir::CoverageSampleTrigger::event;
        } else if constexpr (
            std::same_as<T, runtime::simir::MailboxElementKind>) {
            return value >= runtime::simir::MailboxElementKind::packed
                && value <= runtime::simir::MailboxElementKind::container;
        } else if constexpr (
            std::same_as<T, runtime::CodeCoverageMetric>) {
            return value >= runtime::CodeCoverageMetric::Statement
                && value <= runtime::CodeCoverageMetric::FsmTransition;
        } else if constexpr (
            std::same_as<T,
                runtime::simir::CoverageDatabaseControlKind>) {
            return value
                >= runtime::simir::CoverageDatabaseControlKind::set_name
                && value
                <= runtime::simir::CoverageDatabaseControlKind::load;
        } else if constexpr (
            std::same_as<T,
                runtime::simir::SystemVerilogCoverageAccessKind>) {
            return value
                >= runtime::simir::SystemVerilogCoverageAccessKind::get
                && value
                <= runtime::simir::SystemVerilogCoverageAccessKind::save;
        } else if constexpr (
            std::same_as<T, runtime::SystemVerilogConstraintDomainKind>) {
            return value >= runtime::SystemVerilogConstraintDomainKind::BitVector
                && value
                <= runtime::SystemVerilogConstraintDomainKind::Enumeration;
        } else if constexpr (
            std::same_as<T, runtime::SystemVerilogConstraintTemplateKind>) {
            return value >= runtime::SystemVerilogConstraintTemplateKind::Name
                && value
                <= runtime::SystemVerilogConstraintTemplateKind::last;
        } else if constexpr (
            std::same_as<T, runtime::SystemVerilogConstraintTemplateRole>) {
            return value >= runtime::SystemVerilogConstraintTemplateRole::none
                && value <= runtime::SystemVerilogConstraintTemplateRole::last;
        } else if constexpr (
            std::same_as<T,
                runtime::SystemVerilogConstraintDistributionWeight>) {
            return value
                >= runtime::SystemVerilogConstraintDistributionWeight::PerValue
                && value
                <= runtime::SystemVerilogConstraintDistributionWeight::
                    AcrossRange;
        } else if constexpr (std::same_as<T, semantic::vhdl::NameEntity>) {
            return value >= semantic::vhdl::NameEntity::none
                && value <= semantic::vhdl::NameEntity::last;
        } else if constexpr (std::same_as<T, semantic::vhdl::AnchoredSlot>) {
            return value >= semantic::vhdl::AnchoredSlot::expression_resolved_declaration
                && value <= semantic::vhdl::AnchoredSlot::last;
        } else if constexpr (std::same_as<T, semantic::vhdl::ConstructKind>) {
            return value >= semantic::vhdl::ConstructKind::none
                && value <= semantic::vhdl::ConstructKind::last;
        } else if constexpr (std::same_as<T, support::VhdlStandardPackageForm>) {
            return value >= support::VhdlStandardPackageForm::none
                && value <= support::VhdlStandardPackageForm::projection;
        } else if constexpr (std::same_as<T, semantic::vhdl::AnchorSpace>) {
            return value >= semantic::vhdl::AnchorSpace::declarations
                && value <= semantic::vhdl::AnchorSpace::scopes;
        } else if constexpr (std::same_as<T, semantic::vhdl::UnitKind>) {
            return value >= semantic::vhdl::UnitKind::entity
                && value <= semantic::vhdl::UnitKind::psl_verification_unit;
        } else if constexpr (std::same_as<T, semantic::vhdl::Direction>) {
            return value >= semantic::vhdl::Direction::unknown
                && value <= semantic::vhdl::Direction::buffer;
        } else if constexpr (std::same_as<T, semantic::vhdl::ObjectClass>) {
            return value >= semantic::vhdl::ObjectClass::constant
                && value <= semantic::vhdl::ObjectClass::file;
        } else if constexpr (std::same_as<T, semantic::vhdl::DeclarationForm>) {
            return value >= semantic::vhdl::DeclarationForm::type
                && value <= semantic::vhdl::DeclarationForm::package_body;
        } else if constexpr (std::same_as<T, semantic::vhdl::TypeForm>) {
            return value >= semantic::vhdl::TypeForm::unresolved
                && value <= semantic::vhdl::TypeForm::alias;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::UnspecifiedTypeClass>) {
            return value >= semantic::vhdl::UnspecifiedTypeClass::none
                && value <= semantic::vhdl::UnspecifiedTypeClass::file;
        } else if constexpr (std::same_as<T, semantic::vhdl::RangeKind>) {
            return value >= semantic::vhdl::RangeKind::integer
                && value <= semantic::vhdl::RangeKind::array_index;
        } else if constexpr (std::same_as<T, semantic::vhdl::ContextKind>) {
            return value >= semantic::vhdl::ContextKind::library_clause
                && value <= semantic::vhdl::ContextKind::context_reference;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PslVerificationUnitKind>) {
            return value >= semantic::vhdl::PslVerificationUnitKind::unit
                && value <= semantic::vhdl::PslVerificationUnitKind::mode;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PslDeclarationKind>) {
            return value >= semantic::vhdl::PslDeclarationKind::default_clock
                && value <= semantic::vhdl::PslDeclarationKind::endpoint;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PslDirectiveKind>) {
            return value >= semantic::vhdl::PslDirectiveKind::assert_directive
                && value <= semantic::vhdl::PslDirectiveKind::cover;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PslExpressionClass>) {
            return value >= semantic::vhdl::PslExpressionClass::invalid
                && value <= semantic::vhdl::PslExpressionClass::static_integer;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PslTemporalOperatorKind>) {
            return value
                >= semantic::vhdl::PslTemporalOperatorKind::sequence_concatenation
                && value <= semantic::vhdl::PslTemporalOperatorKind::within;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PslUnknownPolicy>) {
            return value == semantic::vhdl::PslUnknownPolicy::false_value;
        } else if constexpr (std::same_as<T, semantic::vhdl::AssociationKind>) {
            return value >= semantic::vhdl::AssociationKind::expression
                && value <= semantic::vhdl::AssociationKind::implied;
        } else if constexpr (std::same_as<T, semantic::vhdl::BindingKind>) {
            return value >= semantic::vhdl::BindingKind::entity
                && value <= semantic::vhdl::BindingKind::open;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::InstanceSelection>) {
            return value >= semantic::vhdl::InstanceSelection::labels
                && value <= semantic::vhdl::InstanceSelection::others;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::DisconnectionSelection>) {
            return value
                    >= semantic::vhdl::DisconnectionSelection::explicit_names
                && value <= semantic::vhdl::DisconnectionSelection::others;
        } else if constexpr (std::same_as<T, semantic::vhdl::GenerateKind>) {
            return value >= semantic::vhdl::GenerateKind::block
                && value <= semantic::vhdl::GenerateKind::selection;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PredefinedAttribute>) {
            return value >= semantic::vhdl::PredefinedAttribute::left
                && value <= semantic::vhdl::PredefinedAttribute::structure;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::WrittenRangeDirection>) {
            return value <= semantic::vhdl::WrittenRangeDirection::downto;
        } else if constexpr (std::same_as<T, support::VhdlOperator>) {
            return value <= support::VhdlOperator::last;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::PredefinedOperation>) {
            return value <= semantic::vhdl::PredefinedOperation::last;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::Interpretation>) {
            return value <= semantic::vhdl::Interpretation::last;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::TypeIdentity::Kind>) {
            return value <= semantic::vhdl::TypeIdentity::Kind::last;
        } else if constexpr (
            std::same_as<T, support::VhdlReflectionMember>) {
            return value <= support::VhdlReflectionMember::last;
        } else if constexpr (
            std::same_as<T, support::StandardDeclaration>) {
            return static_cast<std::size_t>(value)
                <= support::standard_declaration_count();
        } else if constexpr (std::same_as<T, semantic::vhdl::ExpressionKind>) {
            return value >= semantic::vhdl::ExpressionKind::invalid
                && value <= semantic::vhdl::ExpressionKind::conditional;
        } else if constexpr (std::same_as<T, semantic::vhdl::StatementKind>) {
            return value >= semantic::vhdl::StatementKind::signal_assignment
                && value <= semantic::vhdl::StatementKind::null_statement;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::ModeViewElementForm>) {
            return value >= semantic::vhdl::ModeViewElementForm::direction
                && value <= semantic::vhdl::ModeViewElementForm::array_view;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::ModeViewCompositionState>) {
            return value
                    >= semantic::vhdl::ModeViewCompositionState::uncomposed
                && value
                    <= semantic::vhdl::ModeViewCompositionState::recursive;
        } else if constexpr (std::same_as<T, semantic::vhdl::DelayMechanism>) {
            return value >= semantic::vhdl::DelayMechanism::implicit_inertial
                && value <= semantic::vhdl::DelayMechanism::transport;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::BuiltinTypeIdentity>) {
            return value >= semantic::vhdl::BuiltinTypeIdentity::none
                && value <= semantic::vhdl::BuiltinTypeIdentity::
                    std_standard_time_vector;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::ProvidedType>) {
            return value >= semantic::vhdl::ProvidedType::none
                && value <= semantic::vhdl::ProvidedType::std_logic_arith_signed;
        } else if constexpr (
            std::same_as<T, semantic::vhdl::BuiltinOperatorIdentity>) {
            return value >= semantic::vhdl::BuiltinOperatorIdentity::none
                && value <= semantic::vhdl::BuiltinOperatorIdentity::
                    ieee_std_logic_1164_xnor;
        } else if constexpr (std::same_as<T, support::SvaMarkerKind>) {
            return support::sva_marker_kind_valid(value);
        } else if constexpr (std::same_as<T, support::SvaDirective>) {
            return support::sva_directive_valid(value);
        } else if constexpr (std::same_as<T, support::SvaOutcome>) {
            return value >= support::SvaOutcome::pass
                && value <= support::SvaOutcome::obligation_vacuous;
        } else if constexpr (
            std::same_as<T, support::GeneratedStatementRole>) {
            return support::generated_statement_role_valid(value);
        } else if constexpr (std::same_as<T, fsim::elaboration::BoundaryConversionKind>) {
            return value >= fsim::elaboration::BoundaryConversionKind::ordinal_alias
                && value <= fsim::elaboration::BoundaryConversionKind::state_domain_alias;
        } else if constexpr (std::same_as<T, fsim::elaboration::SdfNetDelayKind>) {
            return value >= fsim::elaboration::SdfNetDelayKind::interconnect
                && value <= fsim::elaboration::SdfNetDelayKind::port;
        } else if constexpr (std::same_as<T, fsim::elaboration::SystemCNamedObjectKind>) {
            return value >= fsim::elaboration::SystemCNamedObjectKind::module
                && value <= fsim::elaboration::SystemCNamedObjectKind::export_object;
        } else if constexpr (std::same_as<T, fsim::elaboration::VerilogPrimitiveKind>) {
            return value >= fsim::elaboration::VerilogPrimitiveKind::gate
                && value <= fsim::elaboration::VerilogPrimitiveKind::udp;
        } else if constexpr (std::same_as<T, fsim::frontend::Language>) {
            return value >= fsim::frontend::Language::Vhdl2008
                && value <= fsim::frontend::Language::SystemVerilog2017;
        } else if constexpr (std::same_as<T, fsim::frontend::PortDirection>) {
            return value >= fsim::frontend::PortDirection::Unknown
                && value <= fsim::frontend::PortDirection::Buffer;
        } else if constexpr (std::same_as<T, fsim::frontend::SystemVerilogCoverageBinKind>) {
            return value >= fsim::frontend::SystemVerilogCoverageBinKind::Regular
                && value <= fsim::frontend::SystemVerilogCoverageBinKind::Illegal;
        } else if constexpr (std::same_as<T, fsim::frontend::SystemVerilogCoverageCallbackKind>) {
            return value >= fsim::frontend::SystemVerilogCoverageCallbackKind::PreSample
                && value <= fsim::frontend::SystemVerilogCoverageCallbackKind::PostSample;
        } else if constexpr (std::same_as<T, fsim::frontend::SystemVerilogCoverageDeclarationKind>) {
            return value >= fsim::frontend::SystemVerilogCoverageDeclarationKind::Coverpoint
                && value <= fsim::frontend::SystemVerilogCoverageDeclarationKind::Cross;
        } else if constexpr (std::same_as<T, fsim::frontend::SystemVerilogCoverageExecutionMode>) {
            return value >= fsim::frontend::SystemVerilogCoverageExecutionMode::Interpreter
                && value <= fsim::frontend::SystemVerilogCoverageExecutionMode::LlvmO2;
        } else if constexpr (std::same_as<T, fsim::frontend::SystemVerilogCoverageSampleTrigger>) {
            return value >= fsim::frontend::SystemVerilogCoverageSampleTrigger::Explicit
                && value <= fsim::frontend::SystemVerilogCoverageSampleTrigger::Procedural;
        } else if constexpr (std::same_as<T, fsim::frontend::ValueDomain>) {
            return value >= fsim::frontend::ValueDomain::Unknown
                && value <= fsim::frontend::ValueDomain::String;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogModulePathKind>) {
            return value >= fsim::frontend::VerilogModulePathKind::Parallel
                && value <= fsim::frontend::VerilogModulePathKind::Full;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogPathPolarity>) {
            return value >= fsim::frontend::VerilogPathPolarity::None
                && value <= fsim::frontend::VerilogPathPolarity::Negative;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogPrimitiveTerminalDirection>) {
            return value >= fsim::frontend::VerilogPrimitiveTerminalDirection::Output
                && value <= fsim::frontend::VerilogPrimitiveTerminalDirection::Input;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogPulseStyle>) {
            return value >= fsim::frontend::VerilogPulseStyle::Onevent
                && value <= fsim::frontend::VerilogPulseStyle::Ondetect;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogSpecifyEdge>) {
            return value >= fsim::frontend::VerilogSpecifyEdge::None
                && value <= fsim::frontend::VerilogSpecifyEdge::Edge;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogUdpEdgeSymbol>) {
            return value >= fsim::frontend::VerilogUdpEdgeSymbol::None
                && value <= fsim::frontend::VerilogUdpEdgeSymbol::Explicit;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogUdpLevelSymbol>) {
            return value >= fsim::frontend::VerilogUdpLevelSymbol::Zero
                && value <= fsim::frontend::VerilogUdpLevelSymbol::Binary;
        } else if constexpr (std::same_as<T, fsim::frontend::VerilogUdpOutputSymbol>) {
            return value >= fsim::frontend::VerilogUdpOutputSymbol::Zero
                && value <= fsim::frontend::VerilogUdpOutputSymbol::NoChange;
        } else if constexpr (std::same_as<T, fsim::runtime::Logic4>) {
            return value == fsim::runtime::Logic4::zero
                || value == fsim::runtime::Logic4::one
                || value == fsim::runtime::Logic4::x
                || value == fsim::runtime::Logic4::z;
        } else if constexpr (std::same_as<T, fsim::runtime::SchedulerPhase>) {
            return value == fsim::runtime::SchedulerPhase::active
                || value == fsim::runtime::SchedulerPhase::inactive
                || value == fsim::runtime::SchedulerPhase::update
                || value == fsim::runtime::SchedulerPhase::observed
                || value == fsim::runtime::SchedulerPhase::reactive
                || value == fsim::runtime::SchedulerPhase::re_inactive
                || value == fsim::runtime::SchedulerPhase::re_update
                || value == fsim::runtime::SchedulerPhase::postponed;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::AssertionSeverity>) {
            return value >= fsim::runtime::simir::AssertionSeverity::note
                && value <= fsim::runtime::simir::AssertionSeverity::failure;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::RunTimeCheck>) {
            return value >= fsim::runtime::simir::RunTimeCheck::none
                && value <= fsim::runtime::simir::RunTimeCheck::function_return;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::BinaryOperator>) {
            return value >= fsim::runtime::simir::BinaryOperator::bit_and
                && value <= fsim::runtime::simir::BinaryOperator::vhdl_match_equal;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerBitstreamOperation>) {
            return value >= fsim::runtime::simir::ContainerBitstreamOperation::clear
                && value <= fsim::runtime::simir::ContainerBitstreamOperation::take_container;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerElementKind>) {
            return value >= fsim::runtime::simir::ContainerElementKind::Packed
                && value <= fsim::runtime::simir::ContainerElementKind::Aggregate;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerElementSourceKind>) {
            return value >= fsim::runtime::simir::ContainerElementSourceKind::text
                && value <= fsim::runtime::simir::ContainerElementSourceKind::container;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerLocatorOperator>) {
            return value >= fsim::runtime::simir::ContainerLocatorOperator::minimum
                && value <= fsim::runtime::simir::ContainerLocatorOperator::find_last_index;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerPredicateOperator>) {
            return value >= fsim::runtime::simir::ContainerPredicateOperator::item
                && value <= fsim::runtime::simir::ContainerPredicateOperator::conditional;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerPredicateValueKind>) {
            return value >= fsim::runtime::simir::ContainerPredicateValueKind::element
                && value <= fsim::runtime::simir::ContainerPredicateValueKind::logical;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerReductionOperator>) {
            return value >= fsim::runtime::simir::ContainerReductionOperator::sum
                && value <= fsim::runtime::simir::ContainerReductionOperator::bit_xor;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ContainerTraversal>) {
            return value >= fsim::runtime::simir::ContainerTraversal::first
                && value <= fsim::runtime::simir::ContainerTraversal::previous;
        } else if constexpr (std::same_as<T, fsim::support::CoverageOption>) {
            return value >= fsim::support::CoverageOption::name
                && value <= fsim::support::last_coverage_option;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::CoverageQueryKind>) {
            return value >= fsim::runtime::simir::CoverageQueryKind::overall_type
                && value <= fsim::runtime::simir::CoverageQueryKind::covergroup_instance;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::DebugLocalStorage>) {
            return value >= fsim::runtime::simir::DebugLocalStorage::packed
                && value <= fsim::runtime::simir::DebugLocalStorage::container;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::DebugLocalRole>) {
            return value >= fsim::runtime::simir::DebugLocalRole::variable
                && value <= fsim::runtime::simir::DebugLocalRole::frame_local;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::DebugFrameRole>) {
            return value >= fsim::runtime::simir::DebugFrameRole::none
                && value <= fsim::runtime::simir::DebugFrameRole::result;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::DebugPointKind>) {
            return value >= fsim::runtime::simir::DebugPointKind::statement
                && value <= fsim::runtime::simir::DebugPointKind::call_value;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ExpressionSizingKind>) {
            return value >= fsim::runtime::simir::ExpressionSizingKind::self_determined
                && value <= fsim::runtime::simir::ExpressionSizingKind::context_determined;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ExpressionValueDomain>) {
            return value >= fsim::runtime::simir::ExpressionValueDomain::two_state
                && value <= fsim::runtime::simir::ExpressionValueDomain::boolean;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::FileBinaryTargetKind>) {
            return value >= fsim::runtime::simir::FileBinaryTargetKind::packed_register
                && value <= fsim::runtime::simir::FileBinaryTargetKind::container_object;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::FilePositionKind>) {
            return value >= fsim::runtime::simir::FilePositionKind::seek
                && value <= fsim::runtime::simir::FilePositionKind::canseek;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::FileReadKind>) {
            return value >= fsim::runtime::simir::FileReadKind::line
                && value <= fsim::runtime::simir::FileReadKind::unget;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ForkJoinKind>) {
            return value >= fsim::runtime::simir::ForkJoinKind::all
                && value <= fsim::runtime::simir::ForkJoinKind::none;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::FrameLocalStorage>) {
            return value >= fsim::runtime::simir::FrameLocalStorage::packed
                && value <= fsim::runtime::simir::FrameLocalStorage::container;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::InputScanTargetKind>) {
            return value >= fsim::runtime::simir::InputScanTargetKind::packed_register
                && value <= fsim::runtime::simir::InputScanTargetKind::string_object;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::IntegerBinaryOperator>) {
            return value >= fsim::runtime::simir::IntegerBinaryOperator::add
                && value <= fsim::runtime::simir::IntegerBinaryOperator::modulo;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::IntegerUnaryOperator>) {
            return value >= fsim::runtime::simir::IntegerUnaryOperator::negate
                && value <= fsim::runtime::simir::IntegerUnaryOperator::absolute;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::LogicalBinaryOperator>) {
            return value >= fsim::runtime::simir::LogicalBinaryOperator::logical_and
                && value <= fsim::runtime::simir::LogicalBinaryOperator::logical_or;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ModulePathEdge>) {
            return value >= fsim::runtime::simir::ModulePathEdge::none
                && value <= fsim::runtime::simir::ModulePathEdge::edge;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ModulePathExpressionOperator>) {
            return value >= fsim::runtime::simir::ModulePathExpressionOperator::constant
                && value <= fsim::runtime::simir::ModulePathExpressionOperator::concatenate;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ModuleTimingCheckKind>) {
            return value >= fsim::runtime::simir::ModuleTimingCheckKind::setup
                && value <= fsim::runtime::simir::ModuleTimingCheckKind::nochange;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::MonitorValueKind>) {
            return value >= fsim::runtime::simir::MonitorValueKind::signal
                && value <= fsim::runtime::simir::MonitorValueKind::simulation_time;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::PlaLogicKind>) {
            return value >= fsim::runtime::simir::PlaLogicKind::and_logic
                && value <= fsim::runtime::simir::PlaLogicKind::nor_logic;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ProjectedDelayMode>) {
            return value >= fsim::runtime::simir::ProjectedDelayMode::transport
                && value <= fsim::runtime::simir::ProjectedDelayMode::inertial;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::RandomDistributionKind>) {
            return value >= fsim::runtime::simir::RandomDistributionKind::uniform
                && value <= fsim::runtime::simir::RandomDistributionKind::erlang;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::RandomKind>) {
            return value >= fsim::runtime::simir::RandomKind::urandom
                && value <= fsim::runtime::simir::RandomKind::urandom_range;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ReductionOperator>) {
            return value >= fsim::runtime::simir::ReductionOperator::bit_and
                && value <= fsim::runtime::simir::ReductionOperator::one_hot_or_zero;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ResolutionKind>) {
            return value >= fsim::runtime::simir::ResolutionKind::none
                && value <= fsim::runtime::simir::ResolutionKind::user_function;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SampledClockEdge>) {
            return value >= fsim::runtime::simir::SampledClockEdge::any
                && value <= fsim::runtime::simir::SampledClockEdge::negative;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ScopeRandomizeDomainKind>) {
            return value >= fsim::runtime::simir::ScopeRandomizeDomainKind::bit_vector
                && value <= fsim::runtime::simir::ScopeRandomizeDomainKind::enumeration;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ShiftOperator>) {
            return value >= fsim::runtime::simir::ShiftOperator::logical_left
                && value <= fsim::runtime::simir::ShiftOperator::rotate_right;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SignalDriverInventoryDriverClass>) {
            return value >= fsim::runtime::simir::SignalDriverInventoryDriverClass::undriven
                && value <= fsim::runtime::simir::SignalDriverInventoryDriverClass::unknown;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SignalDriverInventoryEdge>) {
            return value >= fsim::runtime::simir::SignalDriverInventoryEdge::any
                && value <= fsim::runtime::simir::SignalDriverInventoryEdge::falling;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SignalDriverInventoryResolution>) {
            return value >= fsim::runtime::simir::SignalDriverInventoryResolution::none
                && value <= fsim::runtime::simir::SignalDriverInventoryResolution::user_function;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SignalDriverInventoryValueKind>) {
            return value >= fsim::runtime::simir::SignalDriverInventoryValueKind::logic4
                && value <= fsim::runtime::simir::SignalDriverInventoryValueKind::logic9;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SignalDriverStorageClass>) {
            return value >= fsim::runtime::simir::SignalDriverStorageClass::resolved_table
                && value <= fsim::runtime::simir::SignalDriverStorageClass::disjoint_owner;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SignalReadKind>) {
            return value >= fsim::runtime::simir::SignalReadKind::current
                && value <= fsim::runtime::simir::SignalReadKind::changing;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::StochasticQueueKind>) {
            return value >= fsim::runtime::simir::StochasticQueueKind::initialize
                && value <= fsim::runtime::simir::StochasticQueueKind::examine;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::StrengthRank>) {
            return value >= fsim::runtime::simir::StrengthRank::highz
                && value <= fsim::runtime::simir::StrengthRank::supply;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::SubprogramRegisterKind>) {
            return value >= fsim::runtime::simir::SubprogramRegisterKind::packed
                && value <= fsim::runtime::simir::SubprogramRegisterKind::last;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::UnknownBranchPolicy>) {
            return value >= fsim::runtime::simir::UnknownBranchPolicy::error
                && value <= fsim::runtime::simir::UnknownBranchPolicy::when_false;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ValueKind>) {
            return value >= fsim::runtime::simir::ValueKind::logic4
                && value <= fsim::runtime::simir::ValueKind::logic9;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VcdControlKind>) {
            return value >= fsim::runtime::simir::VcdControlKind::file
                && value <= fsim::runtime::simir::VcdControlKind::ports_flush;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VhdlAssertApiKind>) {
            return value >= fsim::runtime::simir::VhdlAssertApiKind::is_failed
                && value <= fsim::runtime::simir::VhdlAssertApiKind::record_read_failure;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VhdlEnvironmentDirectoryKind>) {
            return value >= fsim::runtime::simir::VhdlEnvironmentDirectoryKind::open
                && value <= fsim::runtime::simir::VhdlEnvironmentDirectoryKind::delete_file;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VhdlEnvironmentTimeKind>) {
            return value >= fsim::runtime::simir::VhdlEnvironmentTimeKind::current_local
                && value <= fsim::runtime::simir::VhdlEnvironmentTimeKind::seconds_to_time;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VhdlPslApiKind>) {
            return value >= fsim::runtime::simir::VhdlPslApiKind::assert_failed
                && value <= fsim::runtime::simir::VhdlPslApiKind::clear_state;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VitalDelayKind>) {
            return value >= fsim::runtime::simir::VitalDelayKind::signal
                && value <= fsim::runtime::simir::VitalDelayKind::primitive;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VitalDelayShape>) {
            return value >= fsim::runtime::simir::VitalDelayShape::single
                && value <= fsim::runtime::simir::VitalDelayShape::delay01z;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VitalGlitchMode>) {
            return value >= fsim::runtime::simir::VitalGlitchMode::on_event
                && value <= fsim::runtime::simir::VitalGlitchMode::transport;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::VitalTimingCheckKind>) {
            return value >= fsim::runtime::simir::VitalTimingCheckKind::setup_hold
                && value <= fsim::runtime::simir::VitalTimingCheckKind::out_phase_skew;
        } else if constexpr (std::same_as<T, fsim::runtime::SystemVerilogMathFunction>) {
            return value >= fsim::runtime::SystemVerilogMathFunction::Rtoi
                && value <= fsim::runtime::SystemVerilogMathFunction::Realtime;
        } else if constexpr (std::same_as<T, fsim::runtime::SystemVerilogScalarBinaryOperator>) {
            return value >= fsim::runtime::SystemVerilogScalarBinaryOperator::Add
                && value <= fsim::runtime::SystemVerilogScalarBinaryOperator::Convert;
        } else if constexpr (std::same_as<T, fsim::runtime::SystemVerilogTimeFunction>) {
            return value >= fsim::runtime::SystemVerilogTimeFunction::Time
                && value <= fsim::runtime::SystemVerilogTimeFunction::Realtime;
        } else if constexpr (std::same_as<T, fsim::runtime::SystemVerilogVpiArrayKind>) {
            return value >= fsim::runtime::SystemVerilogVpiArrayKind::Static
                && value <= fsim::runtime::SystemVerilogVpiArrayKind::Queue;
        } else if constexpr (std::same_as<T, fsim::runtime::SystemVerilogVpiDescriptorKind>) {
            return value >= fsim::runtime::SystemVerilogVpiDescriptorKind::Scalar
                && value <= fsim::runtime::SystemVerilogVpiDescriptorKind::ClassHandle;
        } else if constexpr (std::same_as<T, fsim::runtime::SystemVerilogVpiTypespecKind>) {
            return value >= fsim::runtime::SystemVerilogVpiTypespecKind::Logic
                && value <= fsim::runtime::SystemVerilogVpiTypespecKind::Interface;
        } else if constexpr (std::same_as<T, fsim::runtime::SystemVerilogVpiValueCategory>) {
            return value >= fsim::runtime::SystemVerilogVpiValueCategory::None
                && value <= fsim::runtime::SystemVerilogVpiValueCategory::Event;
        } else if constexpr (std::same_as<T, fsim::semantic::DeclarationKind>) {
            return value >= fsim::semantic::DeclarationKind::type
                && value <= fsim::semantic::DeclarationKind::package;
        } else if constexpr (std::same_as<T,
                                 fsim::semantic::design::HierarchyScopeKind>) {
            return value >= fsim::semantic::design::HierarchyScopeKind::root
                && value <= fsim::semantic::design::HierarchyScopeKind::
                    clocking_block;
        } else if constexpr (std::same_as<T, fsim::semantic::design::BoundaryKind>) {
            return value >= fsim::semantic::design::BoundaryKind::language_conversion
                && value <= fsim::semantic::design::BoundaryKind::systemc_process;
        } else if constexpr (std::same_as<T, fsim::semantic::design::ConversionKind>) {
            return value >= fsim::semantic::design::ConversionKind::ordinal_alias
                && value <= fsim::semantic::design::ConversionKind::state_domain_alias;
        } else if constexpr (std::same_as<T, fsim::semantic::design::Direction>) {
            return value >= fsim::semantic::design::Direction::unknown
                && value <= fsim::semantic::design::Direction::buffer;
        } else if constexpr (std::same_as<T, fsim::semantic::design::EdgeKind>) {
            return value >= fsim::semantic::design::EdgeKind::any
                && value <= fsim::semantic::design::EdgeKind::transaction;
        } else if constexpr (std::same_as<T, fsim::semantic::design::ObjectKind>) {
            return value >= fsim::semantic::design::ObjectKind::signal
                && value <= fsim::semantic::design::ObjectKind::systemc_export;
        } else if constexpr (std::same_as<T, fsim::semantic::design::TransactionKind>) {
            return value >= fsim::semantic::design::TransactionKind::procedural
                && value <= fsim::semantic::design::TransactionKind::systemc_update;
        } else if constexpr (std::same_as<T, fsim::semantic::Language>) {
            return value >= fsim::semantic::Language::vhdl
                && value <= fsim::semantic::Language::systemc;
        } else if constexpr (std::same_as<T, fsim::semantic::OriginKind>) {
            return value >= fsim::semantic::OriginKind::parsed
                && value <= fsim::semantic::OriginKind::systemc;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::AssertionOperator>) {
            return value >= fsim::semantic::sv::AssertionOperator::not_operator
                && value <= fsim::semantic::sv::AssertionOperator::within;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::AssertionRegion>) {
            return value >= fsim::semantic::sv::AssertionRegion::preponed
                && value <= fsim::semantic::sv::AssertionRegion::reactive;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::AssertionSeverity>) {
            return value >= fsim::semantic::sv::AssertionSeverity::note
                && value <= fsim::semantic::sv::AssertionSeverity::failure;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::AssertionTreeNode::Kind>) {
            return value >= fsim::semantic::sv::AssertionTreeNode::Kind::operation
                && value <= fsim::semantic::sv::AssertionTreeNode::Kind::case_item;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::AssignmentControl>) {
            return value >= fsim::semantic::sv::AssignmentControl::none
                && value <= fsim::semantic::sv::AssignmentControl::event;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::AssignmentKind>) {
            return value >= fsim::semantic::sv::AssignmentKind::blocking
                && value <= fsim::semantic::sv::AssignmentKind::continuous;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::CaseMatchKind>) {
            return value >= fsim::semantic::sv::CaseMatchKind::exact
                && value <= fsim::semantic::sv::CaseMatchKind::matches;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::CaseQualifier>) {
            return value >= fsim::semantic::sv::CaseQualifier::none
                && value <= fsim::semantic::sv::CaseQualifier::priority;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ClassRandomKind>) {
            return value >= fsim::semantic::sv::ClassRandomKind::none
                && value <= fsim::semantic::sv::ClassRandomKind::randc;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ClassVisibility>) {
            return value >= fsim::semantic::sv::ClassVisibility::public_access
                && value <= fsim::semantic::sv::ClassVisibility::local_access;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ConcurrentAssertionForm>) {
            return value >= fsim::semantic::sv::ConcurrentAssertionForm::property
                && value <= fsim::semantic::sv::ConcurrentAssertionForm::sequence;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ConcurrentAssertionKind>) {
            return value >= fsim::semantic::sv::ConcurrentAssertionKind::assertion
                && value <= fsim::semantic::sv::ConcurrentAssertionKind::restriction;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ConstraintExpressionKind>) {
            return value >= fsim::semantic::sv::ConstraintExpressionKind::invalid
                && value <= fsim::semantic::sv::ConstraintExpressionKind::unique_constraint;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ConstraintReferenceKind>) {
            return value >= fsim::semantic::sv::ConstraintReferenceKind::property
                && value <= fsim::semantic::sv::ConstraintReferenceKind::state;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::DecimalLiteralKind>) {
            return value >= fsim::semantic::sv::DecimalLiteralKind::real
                && value <= fsim::semantic::sv::DecimalLiteralKind::time;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::DesignProcessRegion>) {
            return value >= fsim::semantic::sv::DesignProcessRegion::active
                && value <= fsim::semantic::sv::DesignProcessRegion::reactive;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::Direction>) {
            return value >= fsim::semantic::sv::Direction::unknown
                && value <= fsim::semantic::sv::Direction::ref;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::EdgeKind>) {
            return value >= fsim::semantic::sv::EdgeKind::any
                && value <= fsim::semantic::sv::EdgeKind::negative;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::PatternKind>) {
            return value >= fsim::semantic::sv::PatternKind::none
                && value <= fsim::semantic::sv::PatternKind::unsupported;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ExpressionKind>) {
            return value >= fsim::semantic::sv::ExpressionKind::invalid
                && value <= fsim::semantic::sv::ExpressionKind::pattern;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ForkJoinKind>) {
            return value >= fsim::semantic::sv::ForkJoinKind::all
                && value <= fsim::semantic::sv::ForkJoinKind::none;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::GeneratedTextKind>) {
            return value >= fsim::semantic::sv::GeneratedTextKind::none
                && value <= fsim::semantic::sv::GeneratedTextKind::systemverilog_file_macro_derived;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::GenerateKind>) {
            return value >= fsim::semantic::sv::GenerateKind::block
                && value <= fsim::semantic::sv::GenerateKind::selection;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::Lifetime>) {
            return value >= fsim::semantic::sv::Lifetime::implicit
                && value <= fsim::semantic::sv::Lifetime::automatic;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ModulePathKind>) {
            return value >= fsim::semantic::sv::ModulePathKind::parallel
                && value <= fsim::semantic::sv::ModulePathKind::full;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::PathPolarity>) {
            return value >= fsim::semantic::sv::PathPolarity::none
                && value <= fsim::semantic::sv::PathPolarity::negative;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::PrimitiveKind>) {
            return value >= fsim::semantic::sv::PrimitiveKind::gate
                && value <= fsim::semantic::sv::PrimitiveKind::udp;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::PrimitiveTerminalDirection>) {
            return value >= fsim::semantic::sv::PrimitiveTerminalDirection::output
                && value <= fsim::semantic::sv::PrimitiveTerminalDirection::input;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ProcessKind>) {
            return value >= fsim::semantic::sv::ProcessKind::always
                && value <= fsim::semantic::sv::ProcessKind::final;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::PulseStyle>) {
            return value >= fsim::semantic::sv::PulseStyle::onevent
                && value <= fsim::semantic::sv::PulseStyle::ondetect;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::ScalarKind>) {
            return value >= fsim::semantic::sv::ScalarKind::none
                && value <= fsim::semantic::sv::ScalarKind::chandle;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::SpecifyEdge>) {
            return value >= fsim::semantic::sv::SpecifyEdge::none
                && value <= fsim::semantic::sv::SpecifyEdge::any;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::Statement::ImmediateDirective>) {
            return value >= fsim::semantic::sv::Statement::ImmediateDirective::none
                && value <= fsim::semantic::sv::Statement::ImmediateDirective::cover;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::StatementKind>) {
            return value >= fsim::semantic::sv::StatementKind::assignment
                && value <= fsim::semantic::sv::StatementKind::sva_marker;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::TimingCheckKind>) {
            return value >= fsim::semantic::sv::TimingCheckKind::setup
                && value <= fsim::semantic::sv::TimingCheckKind::no_change;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::UpdateKind>) {
            return value >= fsim::semantic::sv::UpdateKind::none
                && value <= fsim::semantic::sv::UpdateKind::postfix;
        } else if constexpr (std::same_as<T, fsim::semantic::TypeKind>) {
            return value >= fsim::semantic::TypeKind::declaration
                && value <= fsim::semantic::TypeKind::implicit;
        } else if constexpr (std::same_as<T, fsim::semantic::UnitKind>) {
            return value >= fsim::semantic::UnitKind::vhdl_entity
                && value <= fsim::semantic::UnitKind::systemverilog_compilation_unit;
        } else if constexpr (std::same_as<T, fsim::semantic::ValueKind>) {
            return value >= fsim::semantic::ValueKind::parameter
                && value <= fsim::semantic::ValueKind::constant;
        } else if constexpr (std::same_as<T, fsim::semantic::vhdl::ValueDomain>) {
            return value >= fsim::semantic::vhdl::ValueDomain::unknown
                && value <= fsim::semantic::vhdl::ValueDomain::string;
        } else if constexpr (std::same_as<T, fsim::support::SystemVerilogBuiltinType>) {
            return value >= fsim::support::SystemVerilogBuiltinType::none
                && value <= fsim::support::SystemVerilogBuiltinType::void_type;
        } else if constexpr (std::same_as<T, fsim::support::SystemVerilogCastTarget>) {
            return value >= fsim::support::SystemVerilogCastTarget::none
                && value <= fsim::support::SystemVerilogCastTarget::type_operator;
        } else if constexpr (std::same_as<T, fsim::support::SystemVerilogTypeWord>) {
            return value >= fsim::support::SystemVerilogTypeWord::none
                && value <= fsim::support::SystemVerilogTypeWord::var_keyword;
        } else if constexpr (std::same_as<T, fsim::support::SystemVerilogStandardClass>) {
            return value >= fsim::support::SystemVerilogStandardClass::none
                && value <= fsim::support::SystemVerilogStandardClass::weak_reference;
        } else if constexpr (std::same_as<T, fsim::support::SystemVerilogNetKind>) {
            return value >= fsim::support::SystemVerilogNetKind::none
                && value <= fsim::support::SystemVerilogNetKind::uwire;
        } else if constexpr (std::same_as<T, fsim::support::ExpressionMarker>) {
            return fsim::support::expression_marker_valid(value);
        } else if constexpr (std::same_as<T, fsim::support::BuiltinMethod>) {
            return value >= fsim::support::BuiltinMethod::none
                && value <= fsim::support::BuiltinMethod::triggered;
        } else if constexpr (std::same_as<T, fsim::support::SystemTf>) {
            return value >= fsim::support::SystemTf::none
                && value <= fsim::support::kLastSystemTf;
        } else if constexpr (std::same_as<T, fsim::support::VhdlEntityClass>) {
            return value >= fsim::support::VhdlEntityClass::none
                && value <= fsim::support::kLastVhdlEntityClass;
        } else if constexpr (std::same_as<T, fsim::support::VhdlEntityNameList>) {
            return value >= fsim::support::VhdlEntityNameList::designators
                && value <= fsim::support::VhdlEntityNameList::others;
        } else if constexpr (std::same_as<T, fsim::support::UnbasedUnsizedLiteral>) {
            return value >= fsim::support::UnbasedUnsizedLiteral::none
                && value <= fsim::support::UnbasedUnsizedLiteral::high_impedance;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::CallResultValues>) {
            return value >= fsim::semantic::sv::CallResultValues::none
                && value <= fsim::semantic::sv::CallResultValues::string;
        } else if constexpr (std::same_as<T, fsim::semantic::sv::CallKind>) {
            return value >= fsim::semantic::sv::CallKind::user
                && value <= fsim::semantic::sv::CallKind::system;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ClassMethodHook>) {
            return value >= fsim::runtime::simir::ClassMethodHook::none
                && value <= fsim::runtime::simir::ClassMethodHook::last;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::StaticCallKind>) {
            return value >= fsim::runtime::simir::StaticCallKind::class_method
                && value <= fsim::runtime::simir::StaticCallKind::last;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::DpiCallPhase>) {
            return value >= fsim::runtime::simir::DpiCallPhase::call
                && value <= fsim::runtime::simir::DpiCallPhase::last;
        } else if constexpr (std::same_as<T, fsim::support::DpiCTypeCode>) {
            return value >= fsim::support::DpiCTypeCode::none
                && value <= fsim::support::DpiCTypeCode::last;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::DpiArrayKind>) {
            return value >= fsim::runtime::simir::DpiArrayKind::none
                && value <= fsim::runtime::simir::DpiArrayKind::last;
        } else if constexpr (std::same_as<T, fsim::support::DpiHiddenImportRole>) {
            return value >= fsim::support::DpiHiddenImportRole::none
                && value <= fsim::support::DpiHiddenImportRole::last;
        } else if constexpr (std::same_as<T, fsim::support::DpiExportFlow>) {
            return value >= fsim::support::DpiExportFlow::input
                && value <= fsim::support::DpiExportFlow::last;
        } else if constexpr (std::same_as<T, fsim::support::DpiExportCallableRole>) {
            return value >= fsim::support::DpiExportCallableRole::none
                && value <= fsim::support::DpiExportCallableRole::last;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::CallActualRole>) {
            return value >= fsim::runtime::simir::CallActualRole::argument
                && value <= fsim::runtime::simir::CallActualRole::last;
        } else if constexpr (std::same_as<T, fsim::runtime::simir::ClassConstruction>) {
            return value >= fsim::runtime::simir::ClassConstruction::run_constructor
                && value <= fsim::runtime::simir::ClassConstruction::last;
        } else if constexpr (std::same_as<T, fsim::semantic::ScopeRole>) {
            return value >= fsim::semantic::ScopeRole::named
                && value <= fsim::semantic::ScopeRole::last;
        } else if constexpr (std::same_as<T,
                                 fsim::semantic::SystemVerilogForeachForm>) {
            return value >= fsim::semantic::SystemVerilogForeachForm::bounded
                && value <= fsim::semantic::SystemVerilogForeachForm::skipped;
        } else if constexpr (std::same_as<T,
                                 fsim::semantic::sv::HierarchicalStart>) {
            return fsim::semantic::sv::hierarchical_start_valid(value);
        } else {
            // Every enumeration a saved record holds has its range checked
            // when it is read back: one without a branch fails the build.
            static_assert(sizeof(T) == 0U,
                "enumeration saved in a design artifact has no range check");
            return false;
        }
    }

    // Keep nested component configurations explicit in both codec directions;
    // this recursive wire shape is covered by the VHDL HIR schema version.
    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, semantic::vhdl::BlockConfiguration>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4] = value;
        return std::tie(
            value.block, value.generate_index, value.components,
            value.blocks, value.source);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, semantic::vhdl::ComponentConfiguration>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = value;
        return std::tie(
            value.selection, value.labels, value.component, value.binding,
            value.block_configuration, value.source);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, elaboration::PackedMemberMetadata>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8] = value;
        return std::tie(
            value.name, value.domain, value.spelling, value.packed_range,
            value.is_signed, value.lsb_offset, value.span,
            value.nested_types, value.vhdl_std_logic_resolved);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, elaboration::VhdlArrayDimensionMetadata>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6] = value;
        return std::tie(
            value.index_subtype, value.index_span, value.index_base_range,
            value.range, value.null, value.stride, value.unconstrained);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, elaboration::VhdlArrayMetadata>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10] = value;
        return std::tie(
            value.index_subtype, value.index_span, value.index_base_range,
            value.element_spelling, value.element_named_type,
            value.element_span, value.element_domain, value.unconstrained,
            value.flat_width, value.dimensions, value.element_types);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, elaboration::VhdlAccessMetadata>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8] = value;
        return std::tie(
            value.designated_types, value.designated_span,
            value.handle_width, value.maximum_objects, value.nullable,
            value.owns_designated_object,
            value.deallocate_releases_storage,
            value.reclaim_when_unreachable, value.simulation_lifetime);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, elaboration::VhdlPhysicalUnitMetadata>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2] = value;
        return std::tie(value.name, value.scale_factor, value.span);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, elaboration::VhdlPhysicalMetadata>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1] = value;
        return std::tie(value.units, value.resolved_range);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, elaboration::PackedTypeMetadata>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        // systemverilog_packed_aggregate (m28) and vhdl_standard_row (m29)
        // decide only the default value elaboration gives an object; the
        // artifact does not carry them.
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14, m15, m16, m17, m18, m19, m20, m21, m22, m23, m24, m25, m26, m27, m28, m29] = value;
        return std::tie(
            value.domain, value.spelling, value.systemverilog_scalar,
            value.systemverilog_net_type,
            value.systemverilog_net_type_kind,
            value.systemverilog_resolution_function, value.packed_range,
            value.is_signed, value.named_type, value.named_type_span,
            value.integer_range, value.integer_base_range,
            value.vhdl_integer_storage_width, value.nominal_type,
            value.builtin_nominal, value.hir_type, value.vhdl_type_declaration,
            value.builtin_declaration, value.vhdl_resolution_function,
            value.vhdl_std_logic_resolved, value.enumeration_literals, value.enumeration_range,
            value.enumeration_base_range,
            value.vhdl_array, value.vhdl_access, value.vhdl_physical,
            value.packed_members, value.packed_aggregate);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::ContainerValue>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9] = value;
        return std::tie(
            value.type,
            value.elements,
            value.string_elements,
            value.nested_elements,
            value.keys,
            value.string_keys,
            value.shape,
            value.associative_default,
            value.associative_default_text,
            value.compact_planes);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::Signal>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14]
            = value;
        return std::tie(
            value.name, value.initial_value, value.resolution, value.value_kind,
            value.implicit_driver, value.implicit_drive_strength,
            value.charge_strength, value.charge_decay,
            value.systemverilog_scalar, value.event_variable,
            value.vhdl_resolver, value.vhdl_scalar_runs,
            value.vhdl_conversion_drivers, value.sampled_property,
            value.vhdl_driver_initials);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::VhdlScalarRun>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3] = value;
        return std::tie(value.low, value.width, value.count, value.stride);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::VhdlDriverInitialValue>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1] = value;
        return std::tie(value.process, value.value);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::SampledPropertyChain>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2] = value;
        return std::tie(value.receiver, value.properties, value.width);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::VhdlConversionDriver>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4] = value;
        return std::tie(
            value.stub, value.program, value.output, value.sources,
            value.offset);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::VhdlSignalResolver>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11] = value;
        return std::tie(
            value.process, value.input, value.output, value.drivers,
            value.guarded_kind, value.variants, value.sources,
            value.driving_mirror, value.null_value, value.driving_resolver,
            value.driving_drivers, value.systemverilog_nettype);
    }

    template <typename T>
        requires std::same_as<
            std::remove_cv_t<T>, runtime::simir::VhdlResolverVariant>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2] = value;
        return std::tie(value.process, value.input, value.output);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>,
            runtime::simir::ProcessProgramTemplate>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14, m15] = value;
        return std::tie(
            value.language_standard, value.compatibility_profile,
            value.register_count, value.string_register_count,
            value.container_register_count, value.debug_locals,
            value.call_results, value.frame_locals, value.call_frames,
            value.debug_string_locals,
            value.debug_container_locals,
            value.container_register_types, value.static_trigger_regions,
            value.register_value_kinds, value.expression_profiles,
            value.scheduling_domain);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, elaboration::SpecializationInfo>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member). The VPI tables
        // (vpi_*) are not part of the runtime state: a design file keeps
        // them in their own payload (Q-C4-7 s2a, SpecializationVpiTables).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14, m15, m16, m17, m18, m19, m20, m21, m22, m23, m24, m25, m26, m27, m28, m29, m30, m31, m32, m33, m34, m35, m36, m37, m38, m39, m40, m41] = value;
        return std::tie(
            value.id,
            value.unit,
            value.instance,
            value.source_unit,
            value.source_instance,
            value.occurrence,
            value.source_span,
            value.origin,
            value.processes,
            value.source,
            value.source_dependencies,
            value.language,
            value.library,
            value.is_cell,
            value.parameter_values,
            value.parameter_identity_values,
            value.configuration_identity,
            value.aggregate_parameter_identities,
            value.specparam_identities,
            value.semantic_processes,
            value.statement_sources,
            value.coverage_toggle_objects,
            value.coverage_fsm_machines,
            value.coverage_concurrent_statements,
            value.vhdl_generate_occurrences);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>,
            runtime::simir::ProcessInstanceProgram>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member). The fields few
        // processes set are one optional record (Q-C4-7 s1).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14, m15] = value;
        return std::tie(
            value.id, value.name, value.static_sensitivity,
            value.operations, value.driver_regions, value.drive_strength,
            value.rare,
            value.initialize, value.observed, value.reactive,
            value.program_owner, value.postponed, value.final,
            value.startup_phase, value.origin, value.gate_driver_slot);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>,
            elaboration::detail::RuntimeProcessProgramRow>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1] = value;
        return std::tie(value.template_id, value.instance);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>,
            elaboration::detail::RuntimeProcessProgramTable>
    auto archive_fields(T& value)
    {
        // The templates and rows; the last two members are caches derived
        // from them (the region graph and its key). A member added to the
        // record fails the build here until it is listed or excluded.
        [[maybe_unused]] auto& [m0, m1, m2, m3] = value;
        return std::tie(value.templates, value.rows);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::FileOpen>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = value;
        return std::tie(value.destination, value.path, value.mode,
            value.status, value.vhdl, value.multichannel);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::FileClose>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2] = value;
        return std::tie(value.handle, value.clear_handle, value.ignore_zero);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::FileEndOfFile>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2] = value;
        return std::tie(value.destination, value.handle, value.lookahead);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::FileScan>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13] = value;
        return std::tie(
            value.destination, value.handle, value.source, value.string_source,
            value.conversions, value.trailing_text, value.require_assignments,
            value.success, value.consume_string_source,
            value.hierarchy_path, value.time_unit_femtoseconds,
            value.runtime_format, value.plusarg_value, value.diagnostic);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::WaitFor>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = value;
        return std::tie(
            value.delay, value.source, value.source_width, value.source_kind,
            value.source_signed, value.rounding_quantum);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::WaitRegion>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0] = value;
        return std::tie(value.phase);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::WaitOn>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6] = value;
        return std::tie(
            value.signals, value.edges, value.timeout, value.timeout_result,
            value.timeout_origin, value.timeout_source,
            value.timeout_source_width);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::WaitOrder>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1] = value;
        return std::tie(value.events, value.result);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::EventTriggered>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1] = value;
        return std::tie(value.destination, value.event);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::EventAlias>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2] = value;
        return std::tie(value.target, value.source, value.has_source);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>,
            runtime::simir::EventArrayElement>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8] = value;
        return std::tie(value.operation, value.index, value.index_width,
            value.index_signed, value.descending, value.left, value.elements,
            value.destination, value.delay);
    }

    template <typename T>
        requires std::same_as<std::remove_cv_t<T>, runtime::simir::DebugPoint>
    auto archive_fields(T& value)
    {
        // Every member is listed: one added to the record and not here
        // fails the build (the binding names each member).
        [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7] = value;
        return std::tie(value.kind, value.source, value.scope, value.callee,
            value.callee_declaration, value.callee_receiver,
            value.callee_receiver_instance, value.callee_lowering);
    }

    template <typename T>
    concept DenseId = requires(T value, std::uint32_t index) {
        { value.valid() } -> std::same_as<bool>;
        { value.value() } -> std::same_as<std::uint32_t>;
        { T::from_index(index) } -> std::same_as<T>;
    };

    // Sparse aggregates: an aggregate of four or more fields is written as
    // a mask of which fields are not value-initialized (`Field{}`), then
    // those fields only (analysis plan step A, 12-13: an object spent most of
    // its bytes and decode time on empty names, vectors and strings). The
    // test is value-initialization, never the record's default member
    // initializers: a default such as a version constant is written, so the
    // wire format does not depend on the reading build's defaults (audit
    // S1/S2 12-13).
    template <typename Value>
    concept SparseAggregate = std::is_aggregate_v<Value>
        && std::is_default_constructible_v<Value>
        && boost::pfr::tuple_size_v<Value> >= 4U;

    // Whether a field is value-initialized, for the kinds that can be left
    // out; a kind not listed here (a nested aggregate, a variant, ...) is
    // always written, and its own mask leaves out its fields.
    template <typename Field>
    [[nodiscard]] bool sparse_value_initialized(const Field& field) noexcept
    {
        if constexpr (std::is_floating_point_v<Field>) {
            if constexpr (sizeof(Field) == sizeof(std::uint64_t)) {
                return std::bit_cast<std::uint64_t>(field) == 0U;
            } else if constexpr (sizeof(Field) == sizeof(std::uint32_t)) {
                return std::bit_cast<std::uint32_t>(field) == 0U;
            } else {
                return false;
            }
        } else if constexpr (std::is_integral_v<Field> || std::is_enum_v<Field>) {
            return field == Field {};
        } else if constexpr (DenseId<Field>) {
            return field.value() == Field {}.value();
        } else if constexpr (std::same_as<Field, std::string>
            || std::same_as<Field, support::InternedText>
            || IsVector<Field>::value || IsSpan<Field>::value) {
            if constexpr (requires { field.size(); }) {
                return field.size() == 0U;
            } else {
                return false;
            }
        } else if constexpr (IsOptional<Field>::value || IsSharedPtr<Field>::value) {
            return !field;
        } else {
            return false;
        }
    }

    // Whether a field of this kind may be left out at all.
    template <typename Field>
    inline constexpr bool sparse_omissible = std::is_floating_point_v<Field>
        || std::is_integral_v<Field> || std::is_enum_v<Field> || DenseId<Field>
        || std::same_as<Field, std::string>
        || std::same_as<Field, support::InternedText> || IsVector<Field>::value
        || IsSpan<Field>::value || IsOptional<Field>::value || IsSharedPtr<Field>::value;

    template <typename T>
    concept StorageWrapper = requires(T value) {
        value.storage;
    } && IsVariant<std::remove_cvref_t<decltype(std::declval<T>().storage)>>::value;

    template <typename T>
    struct RuntimeProcessLayoutVectorTraits : std::false_type {
    };

    template <typename T>
    struct RuntimeProcessLayoutVectorTraits<
        runtime::simir::CopyOnWriteVector<T>>
        : std::bool_constant<
              std::same_as<T, runtime::simir::ValueKind>
              || std::same_as<T, runtime::simir::ContainerType>
              || std::same_as<T,
                  runtime::simir::Process::StaticTriggerRegion>> {
    };

    class ProcessLayoutValueHasher {
    public:
        void add_u64(const std::uint64_t value) noexcept
        {
            for (unsigned shift = 0; shift < 64U; shift += 8U) {
                state_ ^= static_cast<std::uint8_t>(value >> shift);
                state_ *= UINT64_C(1099511628211);
            }
        }

        void add_bool(const bool value) noexcept
        {
            add_u64(value ? 1U : 0U);
        }

        void add_string(const std::string_view value) noexcept
        {
            add_u64(value.size());
            for (const auto byte : value) {
                state_ ^= static_cast<std::uint8_t>(
                    static_cast<unsigned char>(byte));
                state_ *= UINT64_C(1099511628211);
            }
        }

        [[nodiscard]] std::uint64_t value() const noexcept
        {
            return state_;
        }

    private:
        std::uint64_t state_ { UINT64_C(1469598103934665603) };
    };

    template <typename T>
    void append_process_layout_hash(
        ProcessLayoutValueHasher& hasher, const T& value);

    inline void append_process_layout_hash(
        ProcessLayoutValueHasher& hasher,
        const runtime::simir::ValueKind value)
    {
        hasher.add_u64(static_cast<std::uint64_t>(value));
    }

    inline void append_process_layout_hash(
        ProcessLayoutValueHasher& hasher,
        const runtime::simir::Process::StaticTriggerRegion& value)
    {
        hasher.add_u64(value.begin);
        hasher.add_u64(value.end);
        hasher.add_u64(value.mask);
    }

    inline void append_process_layout_hash(
        ProcessLayoutValueHasher& hasher,
        const runtime::simir::ContainerType& value)
    {
        hasher.add_u64(static_cast<std::uint64_t>(value.element_kind));
        hasher.add_u64(static_cast<std::uint64_t>(value.scalar_kind));
        hasher.add_u64(value.element_width);
        hasher.add_bool(value.two_state);
        hasher.add_bool(value.logic9_elements);
        hasher.add_bool(value.signed_elements);
        hasher.add_bool(value.union_aggregate);
        hasher.add_bool(value.tagged_union);
        hasher.add_bool(value.aggregate_value);
        hasher.add_bool(value.queue);
        hasher.add_bool(value.associative);
        hasher.add_bool(value.fixed);
        hasher.add_u64(value.index_width);
        hasher.add_bool(value.two_state_indices);
        hasher.add_bool(value.signed_indices);
        hasher.add_bool(value.string_indices);
        hasher.add_u64(static_cast<std::uint64_t>(
            static_cast<std::int64_t>(value.index_left)));
        hasher.add_u64(static_cast<std::uint64_t>(
            static_cast<std::int64_t>(value.index_right)));
        hasher.add_bool(value.maximum_elements.has_value());
        if (value.maximum_elements) {
            hasher.add_u64(*value.maximum_elements);
        }
        hasher.add_u64(value.dimensions.size());
        for (const auto& [left, right] : value.dimensions) {
            hasher.add_u64(static_cast<std::uint64_t>(
                static_cast<std::int64_t>(left)));
            hasher.add_u64(static_cast<std::uint64_t>(
                static_cast<std::int64_t>(right)));
        }
        hasher.add_string(value.element_nominal_type);
        hasher.add_bool(value.element_builtin_nominal);
        hasher.add_bool(value.element_nominal_type_id.has_value());
        hasher.add_u64(value.element_nominal_type_id.value_or(0U));
        hasher.add_bool(value.vhdl_shaped);
        hasher.add_u64(value.vhdl_rank);
        hasher.add_bool(value.sparse);
        hasher.add_u64(value.element_types.size());
        for (const auto& element_type : value.element_types) {
            append_process_layout_hash(hasher, element_type);
        }
        hasher.add_u64(value.member_names.size());
        for (const auto& name : value.member_names) {
            hasher.add_string(name);
        }
    }

    template <typename T>
    [[nodiscard]] std::uint64_t process_layout_vector_hash(
        const std::vector<T>& values)
    {
        ProcessLayoutValueHasher hasher;
        hasher.add_u64(values.size());
        for (const auto& value : values) {
            append_process_layout_hash(hasher, value);
        }
        return hasher.value();
    }

    template <typename T>
    struct RuntimeProcessLayoutBodies {
        std::vector<runtime::simir::CopyOnWriteVector<T>> definitions;
        // Hashes only select equality-check buckets. They never enter the
        // artifact and cannot make unequal layouts share a definition.
        std::unordered_map<std::uint64_t, std::vector<std::uint64_t>>
            ids_by_hash;
    };

    class Writer;
    class Reader;

    // On a new stack segment: the segment's room limit, and the caller's
    // again when the segment's work returns.
    class StackLimitScope {
    public:
        explicit StackLimitScope(std::uintptr_t& limit) noexcept
            : limit_ { limit }
            , saved_ { limit }
        {
            limit_ = support::stack_growth_detail::room_limit();
        }
        StackLimitScope(const StackLimitScope&) = delete;
        StackLimitScope& operator=(const StackLimitScope&) = delete;
        ~StackLimitScope() { limit_ = saved_; }

    private:
        std::uintptr_t& limit_;
        std::uintptr_t saved_;
    };

    void write_operation(Writer& writer, const runtime::simir::Operation& operation);
    bool read_operation(Reader& reader, runtime::simir::Operation& operation);

    void write_operation_group(Writer& writer, const runtime::simir::ValueOperationGroup& group);
    void write_operation_group(Writer& writer, const runtime::simir::SignalOperationGroup& group);
    void write_operation_group(Writer& writer, const runtime::simir::StringOperationGroup& group);
    void write_operation_group(
        Writer& writer, const runtime::simir::ContainerOperationGroup& group);
    void write_operation_group(Writer& writer, const runtime::simir::FileOperationGroup& group);
    void write_operation_group(
        Writer& writer, const runtime::simir::SchedulingOperationGroup& group);
    void write_operation_group(Writer& writer, const runtime::simir::ControlOperationGroup& group);
    void write_operation_group(Writer& writer, const runtime::simir::OutputOperationGroup& group);
    void write_operation_group(Writer& writer, const runtime::simir::ClassOperationGroup& group);
    void write_operation_group(Writer& writer, const runtime::simir::VitalOperationGroup& group);

    bool read_operation_group(Reader& reader, runtime::simir::ValueOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::SignalOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::StringOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::ContainerOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::FileOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::SchedulingOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::ControlOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::OutputOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::ClassOperationGroup& group);
    bool read_operation_group(Reader& reader, runtime::simir::VitalOperationGroup& group);

    // Keep the initial allocation bounded: the hint is intended to eliminate
    // geometric string growth for the common artifact payload, not to reserve
    // an arbitrarily large amount of address space for a malformed model.
    constexpr std::size_t kMaximumSerializationReserve = 8U * 1024U * 1024U;

    [[nodiscard]] constexpr std::size_t add_serialization_capacity(
        const std::size_t left, const std::size_t right) noexcept
    {
        if (left >= kMaximumSerializationReserve
            || right >= kMaximumSerializationReserve - left) {
            return kMaximumSerializationReserve;
        }
        return left + right;
    }

    [[nodiscard]] constexpr std::size_t multiply_serialization_capacity(
        const std::size_t count, const std::size_t width) noexcept
    {
        if (count != 0U
            && width >= kMaximumSerializationReserve / count) {
            return kMaximumSerializationReserve;
        }
        return count * width;
    }

    template <typename T>
    [[nodiscard]] std::size_t serialization_capacity_hint(const T& value)
    {
        using Value = std::remove_cvref_t<T>;
        if constexpr (std::same_as<Value, bool>) {
            return 1U;
        } else if constexpr (std::is_enum_v<Value>) {
            return sizeof(std::underlying_type_t<Value>);
        } else if constexpr (std::is_integral_v<Value>) {
            return sizeof(Value);
        } else if constexpr (
            std::same_as<Value, runtime::simir::InternedString>
            || std::same_as<Value, frontend::SourceName>
            || std::same_as<Value, support::InternedText>) {
            return add_serialization_capacity(sizeof(std::uint64_t),
                std::min(value.str().size(), kMaximumSerializationReserve));
        } else if constexpr (std::same_as<Value, support::SymbolId>) {
            // Written as its text (ids are process-local).
            return add_serialization_capacity(sizeof(std::uint64_t),
                std::min(support::SymbolTable::global().text(value).size(),
                    kMaximumSerializationReserve));
        } else if constexpr (std::same_as<Value, std::string>) {
            return add_serialization_capacity(sizeof(std::uint64_t),
                std::min(value.size(), kMaximumSerializationReserve));
        } else if constexpr (DenseId<Value>) {
            return sizeof(value.value());
        } else if constexpr (requires {
            typename Value::rare_optional_value_type;
        }) {
            return add_serialization_capacity(1U,
                value ? serialization_capacity_hint(*value) : 0U);
        } else if constexpr (
            IsVector<Value>::value || IsSpan<Value>::value) {
            return add_serialization_capacity(sizeof(std::uint64_t),
                multiply_serialization_capacity(
                    value.size(), sizeof(typename Value::value_type)));
        } else if constexpr (IsOptional<Value>::value) {
            return add_serialization_capacity(1U,
                value ? serialization_capacity_hint(*value) : 0U);
        } else if constexpr (IsVariant<Value>::value) {
            return add_serialization_capacity(sizeof(std::uint64_t),
                std::visit([](const auto& item) {
                    return serialization_capacity_hint(item);
                }, value));
        } else if constexpr (IsPair<Value>::value) {
            return add_serialization_capacity(
                serialization_capacity_hint(value.first),
                serialization_capacity_hint(value.second));
        } else if constexpr (IsArray<Value>::value) {
            std::size_t result { };
            for (const auto& item : value) {
                result = add_serialization_capacity(
                    result, serialization_capacity_hint(item));
            }
            return result;
        } else if constexpr (IsSharedPtr<Value>::value) {
            return add_serialization_capacity(1U, sizeof(Value));
        } else if constexpr (
            std::is_same_v<Value, runtime::simir::VitalWireCallBox>) {
            return add_serialization_capacity(1U,
                value.has_value() ? serialization_capacity_hint(*value) : 0U);
        } else if constexpr (StorageWrapper<Value>) {
            return serialization_capacity_hint(value.storage);
        } else if constexpr (requires { archive_fields(value); }) {
            std::size_t result { };
            std::apply([&](const auto&... fields) {
                ((result = add_serialization_capacity(
                      result, serialization_capacity_hint(fields))), ...);
            }, archive_fields(value));
            return result;
        } else if constexpr (std::is_aggregate_v<Value>) {
            std::size_t result { };
            boost::pfr::for_each_field(value, [&](const auto& field) {
                result = add_serialization_capacity(
                    result, serialization_capacity_hint(field));
            });
            return result;
        } else {
            return std::min(sizeof(Value), kMaximumSerializationReserve);
        }
    }

    class Writer {
    public:
        Writer() = default;
        explicit Writer(const std::size_t output_capacity)
        {
            reserve_memory(output_capacity);
        }
        Writer(std::ostream* output, support::Sha256* checksum)
            : output_(output)
            , checksum_(checksum)
        {
        }

        void set_runtime_path_projection(const bool enabled) noexcept
        {
            runtime_path_projection_ = enabled;
        }

        // The shared-body representation is part of the runtime-state wire
        // format. Other Writer users, including in-memory cache keys, retain
        // the legacy expanded-operation encoding.
        void set_runtime_operation_body_sharing(const bool enabled) noexcept
        {
            runtime_operation_body_sharing_ = enabled;
        }

        // Runtime state: each distinct interned string (source paths, debug
        // scopes) is written once and referenced by index afterwards.
        void set_runtime_string_table(const bool enabled) noexcept
        {
            runtime_string_table_ = enabled;
        }

        // With an external hierarchy path table, a new string-table entry
        // that spells one of its paths is written as that path's ID, so shared
        // bodies keep no hierarchy paths on the wire.
        void set_runtime_path_strings(
            const semantic::HierarchyPathTable* paths) noexcept
        {
            runtime_path_strings_ = paths;
        }

        void set_runtime_process_layout_sharing(
            const bool enabled) noexcept
        {
            runtime_process_layout_sharing_ = enabled;
        }

        void raw(std::string_view bytes)
        {
            total_written_ += bytes.size();
            if (output_ == nullptr && checksum_ == nullptr) [[likely]] {
                append_memory(bytes.data(), bytes.size());
                return;
            }
            raw_stream(bytes);
        }

        // A length-prefixed nested payload (a string field on the wire)
        // written in place: begin reserves the u64 length, end patches it.
        // In-memory output only.
        [[nodiscard]] std::size_t begin_length_prefixed()
        {
            const auto at = memory_size_;
            u64(0U);
            return at;
        }

        void end_length_prefixed(const std::size_t at)
        {
            if (output_ != nullptr || checksum_ != nullptr
                || at + sizeof(std::uint64_t) > memory_size_) {
                if (failure_.empty()) {
                    failure_ = "design state nested payload is not in memory";
                }
                return;
            }
            const std::uint64_t size
                = memory_size_ - at - sizeof(std::uint64_t);
            for (unsigned shift = 0; shift < 64; shift += 8) {
                memory_[at + shift / 8U]
                    = static_cast<char>((size >> shift) & 0xffU);
            }
        }

        void raw_stream(std::string_view bytes)
        {
            while (!bytes.empty() && failure_.empty()) {
                const auto available = buffer_.size() - buffered_;
                const auto count = std::min(available, bytes.size());
                std::ranges::copy_n(bytes.begin(),
                    static_cast<std::ptrdiff_t>(count),
                    buffer_.begin() + static_cast<std::ptrdiff_t>(buffered_));
                buffered_ += count;
                bytes.remove_prefix(count);
                if (buffered_ == buffer_.size()) {
                    flush();
                }
            }
        }

        void byte(const char value)
        {
            if (output_ == nullptr && checksum_ == nullptr) [[likely]] {
                append_memory(&value, 1U);
                return;
            }
            if (!failure_.empty()) {
                return;
            }
            buffer_[buffered_++] = value;
            if (buffered_ == buffer_.size()) {
                flush();
            }
        }

        void u64(const std::uint64_t value)
        {
            std::array<char, sizeof(value)> bytes { };
            for (unsigned shift = 0; shift < 64; shift += 8) {
                bytes[shift / 8U]
                    = static_cast<char>((value >> shift) & 0xffU);
            }
            raw(std::string_view { bytes.data(), bytes.size() });
        }

        template <typename T>
        void write(const T& value)
        {
            if (!failure_.empty()) {
                return;
            }
            using Value = std::remove_cv_t<T>;
            // Nested values continue on a new stack segment when the stack
            // is nearly used up, so the nesting depth is bounded by memory.
            // A scalar or string does not nest: only the others are checked
            // (the check ran per value, 4-14% of each command: redundant-work
            // deep dive F3).
            if constexpr (!(std::same_as<Value, bool> || std::is_enum_v<Value>
                              || std::is_integral_v<Value>
                              || std::same_as<Value, std::string>)) {
                // The room limit is read once per stack or segment (the
                // per-value thread-local read was 18% of an object's
                // serialization, probe 12-13).
                if (stack_limit_ == 0U) {
                    stack_limit_ = support::stack_growth_detail::room_limit();
                }
                if (!support::stack_growth_detail::has_room(stack_limit_)) {
                    support::with_stack([&] { const StackLimitScope scope { stack_limit_ }; write(value); });
                    return;
                }
            }
            if constexpr (std::same_as<Value, bool>) {
                byte(value ? '\1' : '\0');
            } else if constexpr (std::is_enum_v<Value>) {
                if (!valid_archive_enum(value)) {
                    failure_ = "design state contains an invalid scalar enumeration";
                    return;
                }
                write(static_cast<std::underlying_type_t<Value>>(value));
            } else if constexpr (std::is_integral_v<Value>) {
                // Integral fields dominate elaborated runtime payloads.  Their
                // C++ types already define the portable artifact width, so do
                // not inflate every uint8/uint32 field to eight bytes.  Keep
                // the byte order explicit and retain u64 for sequence/string
                // lengths, whose archive width is intentionally fixed.
                using Unsigned = std::make_unsigned_t<Value>;
                const auto encoded = std::bit_cast<Unsigned>(value);
                std::array<char, sizeof(Value)> bytes { };
                for (unsigned shift = 0;
                     shift < sizeof(Value) * 8U; shift += 8U) {
                    bytes[shift / 8U] = static_cast<char>(
                        (encoded >> shift) & static_cast<Unsigned>(0xffU));
                }
                raw(std::string_view { bytes.data(), bytes.size() });
            } else if constexpr (
                std::same_as<Value, runtime::simir::InternedString>) {
                if (!runtime_string_table_) {
                    write(value.str());
                } else {
                    // 0 introduces a new string; n refers to string n - 1.
                    const std::string& text = value.str();
                    const auto [entry, inserted] = string_ids_.try_emplace(
                        std::string_view { text },
                        static_cast<std::uint64_t>(string_ids_.size()));
                    if (inserted) {
                        u64(0U);
                        write(text);
                    } else {
                        u64(entry->second + 1U);
                    }
                }
            } else if constexpr (
                std::same_as<Value, frontend::SourceName>
                || std::same_as<Value, support::InternedText>) {
                // Written as its text, as a plain string is.
                write(value.str());
            } else if constexpr (std::same_as<Value, support::SymbolId>) {
                // A symbol is written as its text: ids are process-local and
                // never reach an artifact.
                const std::string text {
                    support::SymbolTable::global().text(value) };
                write(text);
            } else if constexpr (std::same_as<Value, std::string>) {
                // Plain strings (source names, type spellings, value
                // spellings) repeat across signals and processes: with the
                // runtime string table, 0 introduces a new string and n
                // refers to string n - 1.
                const auto found = runtime_string_table_
                    ? plain_string_ids_.find(std::string_view { value })
                    : plain_string_ids_.end();
                if (found != plain_string_ids_.end()) {
                    u64(found->second + 1U);
                } else {
                    std::optional<semantic::HierarchyPathId> path;
                    if (runtime_string_table_) {
                        plain_string_ids_.emplace(value,
                            static_cast<std::uint64_t>(plain_string_ids_.size()));
                        u64(0U);
                        if (runtime_path_strings_ != nullptr) {
                            // 0 introduces spelled text; n is path n - 1.
                            if (!value.empty()) {
                                path = runtime_path_strings_->find(value);
                            }
                            u64(path ? std::uint64_t { path->value() } + 1U
                                     : 0U);
                        }
                    }
                    // No early return: write() keeps nesting-depth state.
                    if (!path) {
                        u64(value.size());
                        raw(value);
                    }
                }
            } else if constexpr (std::same_as<Value, std::filesystem::path>) {
                write(value.generic_string());
            } else if constexpr (std::same_as<Value, runtime::PackedLogic4>) {
                // Width plus the raw bit planes: two for four-state values,
                // four for logic9. Unused high bits are rebuilt as zero.
                const bool logic9 = value.is_logic9();
                write(logic9);
                u64(value.width());
                if (logic9) {
                    for (std::size_t plane = 0; plane < 4U; ++plane) {
                        for (const auto word : value.logic9_plane_words(plane)) {
                            u64(word);
                        }
                    }
                } else {
                    for (const auto word : value.aval_words()) {
                        u64(word);
                    }
                    for (const auto word : value.bval_words()) {
                        u64(word);
                    }
                }
            } else if constexpr (std::same_as<Value, runtime::simir::Operation>) {
                write_operation(*this, value);
            } else if constexpr (
                std::same_as<Value, runtime::simir::OperationList>) {
                if (runtime_operation_body_sharing_) {
                    write_operation_list(value);
                } else {
                    u64(value.size());
                    for (std::size_t index = 0; index < value.size(); ++index) {
                        write(value.expanded(index));
                    }
                }
            } else if constexpr (std::same_as<Value,
                                  elaboration::detail::RuntimeProcessProgramTable>) {
                write_runtime_process_table(value);
            } else if constexpr (
                std::same_as<Value,
                    runtime::simir::ExpressionProfileList>) {
                u64(value.size());
                for (const auto& profile : value) {
                    write(profile);
                }
            } else if constexpr (
                RuntimeProcessLayoutVectorTraits<Value>::value) {
                if (runtime_process_layout_sharing_) {
                    write_process_layout_vector(value);
                } else {
                    const auto view
                        = runtime::simir::process_layout_detail::
                            ProcessLayoutAccess::view(value);
                    write(view.vector());
                }
            } else if constexpr (DenseId<Value>) {
                write(value.value());
            } else if constexpr (requires {
                typename Value::rare_optional_value_type;
            }) {
                write(value.has_value());
                if (value) {
                    write(*value);
                }
            } else if constexpr (
                std::same_as<Value, std::vector<runtime::PackedLogic4>>) {
                // Runtime state: memories of narrow Logic4 elements of one
                // width (the common case) are two dense bit planes.
                u64(value.size());
                const auto width = value.empty() ? 0U : value.front().width();
                const bool dense = runtime_operation_body_sharing_
                    && width != 0U && width <= 64U
                    && std::ranges::all_of(value, [&](const runtime::PackedLogic4& item) {
                           return item.width() == width && !item.is_logic9();
                       });
                if (runtime_operation_body_sharing_) {
                    write(dense);
                }
                if (dense) {
                    u64(width);
                    const auto words = (value.size() * width + 63U) / 64U;
                    const auto mask = width == 64U ? ~std::uint64_t { 0 }
                                                   : (std::uint64_t { 1 } << width) - 1U;
                    const auto plane = [&](const bool unknown) {
                        std::vector<std::uint64_t> bits(words, 0U);
                        bool any { };
                        for (std::size_t index = 0U; index < value.size(); ++index) {
                            const auto word = value[index].low_word();
                            const auto field = (unknown ? word.bval : word.aval) & mask;
                            any |= field != 0U;
                            const auto at = index * width;
                            bits[at / 64U] |= field << (at % 64U);
                            if (at % 64U + width > 64U) {
                                bits[at / 64U + 1U] |= field >> (64U - at % 64U);
                            }
                        }
                        return std::pair { std::move(bits), any };
                    };
                    const auto [aval, aval_any] = plane(false);
                    for (const auto word : aval) {
                        u64(word);
                    }
                    const auto [bval, bval_any] = plane(true);
                    write(bval_any);
                    if (bval_any) {
                        for (const auto word : bval) {
                            u64(word);
                        }
                    }
                } else {
                    for (const auto& item : value) {
                        write(item);
                    }
                }
            } else if constexpr (
                IsVector<Value>::value || IsSpan<Value>::value) {
                u64(value.size());
                for (const auto& item : value) {
                    write(item);
                }
            } else if constexpr (IsOptional<Value>::value) {
                write(value.has_value());
                if (value) {
                    write(*value);
                }
            } else if constexpr (IsVariant<Value>::value) {
                u64(value.index());
                std::visit([&](const auto& item) { write(item); }, value);
            } else if constexpr (IsPair<Value>::value) {
                write(value.first);
                write(value.second);
            } else if constexpr (IsArray<Value>::value) {
                for (const auto& item : value) {
                    write(item);
                }
            } else if constexpr (IsSharedPtr<Value>::value) {
                write(static_cast<bool>(value));
                if (value) {
                    write(*value);
                }
            } else if constexpr (
                std::is_same_v<Value, runtime::simir::VitalWireCallBox>) {
                write(value.has_value());
                if (value.has_value()) {
                    write(*value);
                }
            } else if constexpr (StorageWrapper<Value>) {
                write(value.storage);
            } else if constexpr (requires { archive_fields(value); }) {
                std::apply(
                    [&](const auto&... fields) { (write(fields), ...); },
                    archive_fields(value));
            } else if constexpr (SparseAggregate<Value>) {
                constexpr std::size_t count = boost::pfr::tuple_size_v<Value>;
                std::array<std::uint8_t, (count + 7U) / 8U> mask { };
                [&]<std::size_t... Index>(std::index_sequence<Index...>) {
                    ((sparse_value_initialized(boost::pfr::get<Index>(value))
                         ? void()
                         : void(mask[Index / 8U] |= static_cast<std::uint8_t>(
                               1U << (Index % 8U)))),
                        ...);
                }(std::make_index_sequence<count> { });
                for (const auto byte_of_mask : mask) {
                    write(byte_of_mask);
                }
                [&]<std::size_t... Index>(std::index_sequence<Index...>) {
                    ((((mask[Index / 8U] >> (Index % 8U)) & 1U) != 0U
                         ? write(boost::pfr::get<Index>(value))
                         : void()),
                        ...);
                }(std::make_index_sequence<count> { });
            } else if constexpr (std::is_aggregate_v<Value>) {
                boost::pfr::for_each_field(
                    value, [&](const auto& field) { write(field); });
            } else {
                static_assert(sizeof(Value) == 0, "unsupported design-state field");
            }
        }

        // The output moves out: the payload is not held twice at the
        // design artifact's peak (C4).
        std::string finish() &&
        {
            memory_.resize(memory_size_);
            memory_capacity_ = 0U;
            memory_size_ = 0U;
            return std::move(memory_);
        }
        bool complete()
        {
            flush();
            return failure_.empty();
        }
        const std::string& failure() const noexcept { return failure_; }

    private:
        void write_runtime_process_table(
            const elaboration::detail::RuntimeProcessProgramTable& table)
        {
            const auto table_start = total_written_;
            write(table.templates);
            const auto templates_end = total_written_;
            std::size_t operation_bytes = 0U;
            std::size_t sensitivity_bytes = 0U;
            u64(table.rows.size());
            for (const auto& row : table.rows) {
                write(row.template_id);
                const auto& instance = row.instance;
                write(instance.id);
                // The name is restored from the ordered path-ID vector.
                auto mark = total_written_;
                write(instance.static_sensitivity);
                sensitivity_bytes += total_written_ - mark;
                mark = total_written_;
                write(instance.operations);
                operation_bytes += total_written_ - mark;
                write(instance.driver_regions);
                write(instance.drive_strength);
                write(instance.rare);
                write(instance.initialize);
                write(instance.observed);
                write(instance.reactive);
                write(instance.program_owner);
                write(instance.postponed);
                write(instance.final);
                write(instance.startup_phase);
                write(instance.origin);
                write(instance.gate_driver_slot);
            }
            if (fsim::support::trace_enabled(fsim::support::TraceChannel::artifact_bytes)) {
                fsim::support::trace(fsim::support::TraceChannel::artifact_bytes,
                    "process_table=" + std::to_string(total_written_ - table_start)
                        + " templates=" + std::to_string(templates_end - table_start)
                        + " rows=" + std::to_string(table.rows.size())
                        + " row_operations=" + std::to_string(operation_bytes)
                        + " row_sensitivity=" + std::to_string(sensitivity_bytes)
                        + " template_count=" + std::to_string(table.templates.size()));
            }
        }

        template <typename T>
        RuntimeProcessLayoutBodies<T>& process_layout_bodies()
        {
            if constexpr (std::same_as<T, runtime::simir::ValueKind>) {
                return register_value_kind_bodies_;
            } else if constexpr (
                std::same_as<T, runtime::simir::ContainerType>) {
                return container_register_type_bodies_;
            } else {
                static_assert(std::same_as<T,
                    runtime::simir::Process::StaticTriggerRegion>);
                return static_trigger_region_bodies_;
            }
        }

        template <typename T>
        void write_process_layout_vector(
            const runtime::simir::CopyOnWriteVector<T>& source)
        {
            const auto view
                = runtime::simir::process_layout_detail::ProcessLayoutAccess::
                    view(source);
            auto& table = process_layout_bodies<T>();
            const auto hash = process_layout_vector_hash(view.vector());
            const auto bucket = table.ids_by_hash.find(hash);
            if (bucket != table.ids_by_hash.end()) {
                for (const auto candidate : bucket->second) {
                    const auto index = static_cast<std::size_t>(candidate);
                    const auto candidate_view
                        = runtime::simir::process_layout_detail::
                            ProcessLayoutAccess::view(
                                table.definitions[index]);
                    if (candidate_view.vector() == view.vector()) {
                        u64(candidate);
                        write(false);
                        return;
                    }
                }
            }

            // IDs follow first logical-value encounter order. The retained
            // COW copy snapshots an exposed facade while sharing immutable
            // backing for an unexposed source.
            const auto body_id
                = static_cast<std::uint64_t>(table.definitions.size());
            u64(body_id);
            write(true);
            u64(view.size());
            for (const auto& value : view) {
                write(value);
            }
            table.definitions.push_back(source);
            table.ids_by_hash[hash].push_back(body_id);
        }

        void write_operation_list(
            const runtime::simir::OperationList& operations)
        {
            const auto* const identity = operations.body_identity();
            std::uint64_t body_id { };
            const auto [entry, inserted]
                = operation_body_ids_.try_emplace(
                    identity, next_operation_body_id_);
            body_id = entry->second;
            const bool definition = inserted;
            if (inserted) {
                ++next_operation_body_id_;
            }
            u64(body_id);
            write(definition);
            if (definition) {
                // A shared body keeps its canonical debug scopes: instances
                // remap them (below), so they are written verbatim.
                u64(operations.size());
                for (std::size_t index = 0;
                     index < operations.size(); ++index) {
                    write(operations.data()[index]);
                }
            }

            // The instance's binding record (REPLAN R5 S2): the signal remap
            // of the body's signal operands, then only the overrides it does
            // not explain; a list no remap explains writes its overrides.
            using Share = runtime::simir::operation_list_detail::ShareAccess;
            std::vector<std::pair<runtime::simir::SignalId,
                runtime::simir::SignalId>> remap;
            std::vector<runtime::simir::OperationList::size_type> indices;
            if (!Share::binding_record(operations, remap, indices)) {
                remap.clear();
                indices = Share::instance_override_indices(operations);
            }
            u64(remap.size());
            for (const auto& [canonical, instance] : remap) {
                write(canonical);
                write(instance);
            }
            u64(indices.size());
            for (const auto index : indices) {
                u64(index);
                write_operation_for_runtime_state(operations.expanded(index));
            }
            // Debug-scope remaps: the instance scope is a hierarchy path,
            // projected like the others.
            const auto scopes = Share::debug_scope_count(operations);
            u64(scopes);
            for (std::size_t index = 0; index < scopes; ++index) {
                write(Share::debug_scope_canonical(operations, index));
                write(runtime_path_projection_
                        ? runtime::simir::InternedString { }
                        : Share::debug_scope_instance(operations, index));
            }
        }

        void write_operation_for_runtime_state(
            const runtime::simir::Operation& operation)
        {
            if (!runtime_path_projection_) {
                write(operation);
                return;
            }

            if (runtime::simir::operation_get_if<
                    runtime::simir::CoverageControl>(&operation) != nullptr) {
                auto projected = operation;
                auto* control
                    = runtime::simir::operation_get_if<
                        runtime::simir::CoverageControl>(&projected);
                control->instance_context.clear();
                write(projected);
            } else if (runtime::simir::operation_get_if<
                           runtime::simir::CoverageAccess>(&operation)
                != nullptr) {
                auto projected = operation;
                auto* access
                    = runtime::simir::operation_get_if<
                        runtime::simir::CoverageAccess>(&projected);
                access->instance_context.clear();
                write(projected);
            } else if (runtime::simir::operation_get_if<
                           runtime::simir::DebugPoint>(&operation)
                != nullptr) {
                auto projected = operation;
                auto* point
                    = runtime::simir::operation_get_if<
                        runtime::simir::DebugPoint>(&projected);
                point->scope = std::string_view { };
                write(projected);
            } else {
                write(operation);
            }
        }

        void flush()
        {
            if (buffered_ == 0 || !failure_.empty()) {
                return;
            }
            const std::string_view bytes { buffer_.data(), buffered_ };
            if (checksum_ != nullptr) {
                checksum_->update(bytes);
            }
            if (output_ != nullptr) {
                output_->write(bytes.data(),
                    static_cast<std::streamsize>(bytes.size()));
                if (!*output_) {
                    failure_ = "could not write design state";
                }
            }
            buffered_ = 0;
        }

        // The in-memory output (no stream or checksum): appends of a few
        // bytes, most of them fixed-size fields, copy without std::string's
        // per-call checks.
        void append_memory(const char* const data, const std::size_t count)
        {
            if (count > memory_capacity_ - memory_size_) [[unlikely]] {
                reserve_memory(std::max(memory_size_ + count,
                    std::max<std::size_t>(memory_capacity_ * 2U, 4096U)));
            }
            std::memcpy(memory_.data() + memory_size_, data, count);
            memory_size_ += count;
        }
        void reserve_memory(const std::size_t capacity)
        {
            if (capacity <= memory_capacity_) {
                return;
            }
            // The written bytes are kept; the rest is overwritten by the
            // appends before finish() trims the string to them.
            const auto released = memory_capacity_;
#if defined(__cpp_lib_string_resize_and_overwrite)
            memory_.resize_and_overwrite(capacity,
                [](char*, const std::size_t size) { return size; });
#else
            memory_.resize(capacity);
#endif
            memory_capacity_ = capacity;
            // A large payload outgrows its (bounded) capacity hint a few
            // times; each outgrown buffer goes back to the system now, not
            // after the allocator's purge delay, which outlasts the encode
            // (C4: 8+16+32 MB of the 60 MB cr_fc compiled-HIR payload stayed
            // resident at the elaboration's peak).
            if (released >= kMaximumSerializationReserve) {
                support::release_freed_heap();
            }
        }
        std::string memory_;
        std::size_t memory_size_ { };
        std::size_t memory_capacity_ { };
        std::size_t total_written_ { };
        bool runtime_string_table_ { };
        // Keys view interned storage, which lives as long as the process.
        std::unordered_map<std::string_view, std::uint64_t> string_ids_;
        struct PlainStringHash {
            using is_transparent = void;
            std::size_t operator()(const std::string_view text) const noexcept
            {
                return std::hash<std::string_view> { }(text);
            }
        };
        std::unordered_map<std::string, std::uint64_t, PlainStringHash,
            std::equal_to<>> plain_string_ids_;
        const semantic::HierarchyPathTable* runtime_path_strings_ { };
        std::ostream* output_ { };
        support::Sha256* checksum_ { };
        std::array<char, 64 * 1024> buffer_ { };
        std::size_t buffered_ { };
        std::string failure_;
        // The running stack's room limit (0: not read yet).
        std::uintptr_t stack_limit_ { };
        bool runtime_path_projection_ { };
        bool runtime_operation_body_sharing_ { };
        bool runtime_process_layout_sharing_ { };
        std::uint64_t next_operation_body_id_ { };
        std::unordered_map<const void*, std::uint64_t>
            operation_body_ids_;
        RuntimeProcessLayoutBodies<runtime::simir::ValueKind>
            register_value_kind_bodies_;
        RuntimeProcessLayoutBodies<runtime::simir::ContainerType>
            container_register_type_bodies_;
        RuntimeProcessLayoutBodies<
            runtime::simir::Process::StaticTriggerRegion>
            static_trigger_region_bodies_;
    };

    class Reader {
    public:
        explicit Reader(
            const std::string_view bytes, DecodeBudget* const budget = nullptr)
            : bytes_(bytes)
            , remaining_(bytes.size())
            , budget_(budget)
        {
        }

        Reader(std::istream& input, const std::uint64_t size,
            DecodeBudget* const budget = nullptr)
            : input_(&input)
            , remaining_(size)
            , budget_(budget)
        {
        }

        // Keep generic artifact decoders on the legacy format. Runtime-state
        // decoding enables body references only after its schema is accepted.
        void set_runtime_operation_body_sharing(const bool enabled) noexcept
        {
            runtime_operation_body_sharing_ = enabled;
        }

        // Enabled only after the runtime-state schema check (see Writer).
        void set_runtime_string_table(const bool enabled) noexcept
        {
            runtime_string_table_ = enabled;
        }

        // Mirrors Writer::set_runtime_path_strings.
        void set_runtime_path_strings(
            const semantic::HierarchyPathTable* paths) noexcept
        {
            runtime_path_strings_ = paths;
        }

        // This format is enabled only after the runtime-state schema check.
        void set_runtime_process_layout_sharing(
            const bool enabled) noexcept
        {
            runtime_process_layout_sharing_ = enabled;
        }

        bool raw(const std::string_view expected)
        {
            if (remaining() < expected.size()) {
                return fail("design state has an invalid magic header");
            }
            for (const auto expected_byte : expected) {
                unsigned char actual { };
                if (!read_byte(actual)
                    || actual != static_cast<unsigned char>(expected_byte)) {
                    return fail("design state has an invalid magic header");
                }
            }
            return true;
        }

        bool u64(std::uint64_t& value)
        {
            if (remaining() < 8) {
                return fail("design state is truncated");
            }
            std::array<char, sizeof(value)> bytes { };
            if (!read_exact(bytes.data(), bytes.size())) {
                return false;
            }
            value = 0;
            for (unsigned shift = 0; shift < 64; shift += 8) {
                const auto byte = static_cast<unsigned char>(bytes[shift / 8U]);
                value |= static_cast<std::uint64_t>(byte) << shift;
            }
            return true;
        }

        // Reads a length-prefixed string field as a view into the input
        // buffer instead of copying it. In-memory input only; charges the
        // decode budget exactly as reading a std::string does.
        bool string_slice(std::string_view& slice)
        {
            std::uint64_t size { };
            if (input_ != nullptr || !u64(size) || size > remaining()
                || !consume_allocation(size, sizeof(char))) {
                return fail("design state string exceeds the payload");
            }
            slice = bytes_.substr(position_, static_cast<std::size_t>(size));
            position_ += static_cast<std::size_t>(size);
            remaining_ -= size;
            return true;
        }

        template <std::size_t Index = 0, typename... Values>
        bool read_variant(
            std::variant<Values...>& value,
            const std::size_t selected)
        {
            if constexpr (Index == sizeof...(Values)) {
                return fail("design state contains an invalid variant alternative");
            } else {
                if (selected == Index) {
                    value.template emplace<Index>();
                    return read(std::get<Index>(value));
                }
                return read_variant<Index + 1>(value, selected);
            }
        }

        template <typename T>
        bool read(T& value)
        {
            using Value = std::remove_cv_t<T>;
            if constexpr (std::same_as<Value, bool>
                || (std::is_integral_v<Value> && !std::is_enum_v<Value>)) {
                return read_scalar(value);
            } else {
                return read_structured(value);
            }
        }

        template <typename T>
        bool read_structured(T& value)
        {
            using Value = std::remove_cv_t<T>;
            // Nested values continue on a new stack segment when the stack
            // is nearly used up, so the nesting depth is bounded by memory.
            // An enumeration or string does not nest (deep dive F3).
            if constexpr (!(std::is_enum_v<Value> || std::same_as<Value, std::string>)) {
                if (stack_limit_ == 0U) {
                    stack_limit_ = support::stack_growth_detail::room_limit();
                }
                if (!support::stack_growth_detail::has_room(stack_limit_)) {
                    return support::with_stack([&] {
                        const StackLimitScope scope { stack_limit_ };
                        return read_structured(value);
                    });
                }
            }
            const bool result = [&]() {
                if constexpr (std::is_enum_v<Value>) {
                    std::underlying_type_t<Value> decoded { };
                    if (!read(decoded)) {
                        return false;
                    }
                    value = static_cast<Value>(decoded);
                    return valid_archive_enum(value)
                        || fail("design state contains an invalid scalar enumeration");
                } else if constexpr (
                    std::same_as<Value, runtime::simir::InternedString>) {
                    if (runtime_string_table_) {
                        std::uint64_t reference { };
                        if (!u64(reference)) {
                            return false;
                        }
                        if (reference != 0U) {
                            if (reference > strings_.size()) {
                                return fail("design state string reference is invalid");
                            }
                            value = strings_[reference - 1U];
                            return true;
                        }
                    }
                    std::string decoded;
                    if (!read(decoded)) {
                        return false;
                    }
                    value = std::move(decoded);
                    if (runtime_string_table_) {
                        strings_.push_back(value);
                    }
                    return true;
                } else if constexpr (
                    std::same_as<Value, frontend::SourceName>
                    || std::same_as<Value, support::InternedText>) {
                    std::string decoded;
                    if (!read(decoded)) {
                        return false;
                    }
                    value = std::move(decoded);
                    return true;
                } else if constexpr (std::same_as<Value, support::SymbolId>) {
                    // Re-interned from its text; an empty text is no symbol.
                    std::string text;
                    if (!read(text)) {
                        return false;
                    }
                    value = text.empty()
                        ? support::SymbolId { }
                        : support::SymbolTable::global().intern(text);
                    return true;
                } else if constexpr (std::same_as<Value, std::string>) {
                    if (runtime_string_table_) {
                        std::uint64_t reference { };
                        if (!u64(reference)) {
                            return false;
                        }
                        if (reference != 0U) {
                            if (reference > plain_strings_.size()) {
                                return fail("design state string reference is invalid");
                            }
                            const auto& text = plain_strings_[reference - 1U];
                            if (!consume_allocation(text.size(), sizeof(char))) {
                                return fail("design state string exceeds the payload");
                            }
                            value = text;
                            return true;
                        }
                        if (runtime_path_strings_ != nullptr) {
                            std::uint64_t path { };
                            if (!u64(path)) {
                                return false;
                            }
                            if (path != 0U) {
                                if (path > runtime_path_strings_->size()) {
                                    return fail("design state path reference is invalid");
                                }
                                const auto text = runtime_path_strings_->view(
                                    semantic::HierarchyPathId::from_index(
                                        static_cast<std::uint32_t>(path - 1U)));
                                if (!consume_allocation(text.size(), sizeof(char))) {
                                    return fail("design state string exceeds the payload");
                                }
                                value = text;
                                plain_strings_.push_back(value);
                                return true;
                            }
                        }
                    }
                    std::uint64_t size { };
                    if (!u64(size) || size > remaining()
                        || !consume_allocation(size, sizeof(char))) {
                        return fail("design state string exceeds the payload");
                    }
                    value.resize(static_cast<std::size_t>(size));
                    if (!read_exact(value.data(), value.size())) {
                        return false;
                    }
                    if (runtime_string_table_) {
                        plain_strings_.push_back(value);
                    }
                    return true;
                } else if constexpr (std::same_as<Value, std::filesystem::path>) {
                    std::string spelling;
                    if (!read(spelling)) {
                        return false;
                    }
                    if (!consume_allocation(spelling.size(), sizeof(char))) {
                        return false;
                    }
                    value = std::filesystem::path { spelling };
                    return true;
                } else if constexpr (std::same_as<Value, runtime::PackedLogic4>) {
                    bool logic9 { };
                    std::uint64_t width { };
                    if (!read(logic9) || !u64(width)) {
                        return false;
                    }
                    constexpr std::uint64_t bits_per_word
                        = std::numeric_limits<std::uint64_t>::digits;
                    if (width == 0U) {
                        value = logic9
                            ? runtime::PackedLogic4::from_logic9_msb_string({ })
                            : runtime::PackedLogic4::from_msb_string({ });
                        return true;
                    }
                    const std::uint64_t words = width / bits_per_word
                        + (width % bits_per_word != 0U ? 1U : 0U);
                    const std::uint64_t planes = logic9 ? 4U : 2U;
                    // Check the bytes exist before any width-sized allocation.
                    if (width > static_cast<std::uint64_t>(remaining()) * 8U
                        || words > static_cast<std::uint64_t>(remaining()) / 8U
                            / planes) {
                        return fail("design state vector exceeds the payload");
                    }
                    if (words > 1U
                        && !consume_allocation(
                            words, planes * sizeof(std::uint64_t))) {
                        return false;
                    }
                    if (words == 1U && !logic9) {
                        // Single-word two-plane value: same masking as
                        // from_word_planes, without the plane spans.
                        std::uint64_t aval { };
                        std::uint64_t bval { };
                        if (!u64(aval) || !u64(bval)) {
                            return false;
                        }
                        value = runtime::PackedLogic4::from_aval_bval(
                            static_cast<std::size_t>(width), aval, bval);
                        return true;
                    }
                    std::array<std::uint64_t, 4U> narrow { };
                    std::vector<std::uint64_t> wide;
                    std::uint64_t* storage = narrow.data();
                    if (words > 1U) {
                        wide.resize(static_cast<std::size_t>(words * planes));
                        storage = wide.data();
                    }
                    for (std::uint64_t index = 0; index < words * planes; ++index) {
                        if (!u64(storage[index])) {
                            return false;
                        }
                    }
                    const auto plane = [&](const std::uint64_t index) {
                        return std::span<const std::uint64_t> {
                            storage + index * words,
                            static_cast<std::size_t>(words) };
                    };
                    value = logic9
                        ? runtime::PackedLogic4::from_logic9_word_planes(
                            static_cast<std::size_t>(width), plane(0U),
                            plane(1U), plane(2U), plane(3U))
                        : runtime::PackedLogic4::from_word_planes(
                            static_cast<std::size_t>(width), plane(0U),
                            plane(1U));
                    return true;
                } else if constexpr (std::same_as<Value, runtime::simir::Operation>) {
                    return read_operation(*this, value);
                } else if constexpr (
                    std::same_as<Value, runtime::simir::OperationList>) {
                    if (runtime_operation_body_sharing_) {
                        return read_operation_list(value);
                    }
                    std::uint64_t size { };
                    auto operations = std::move(operation_scratch_);
                    operations.clear();
                    if (!u64(size)
                        || size > static_cast<std::uint64_t>(remaining()) + 1U
                        || size > operations.max_size()
                        || !consume_allocation(size,
                            sizeof(runtime::simir::Operation))) {
                        return fail("design state vector exceeds the payload");
                    }
                    operations.reserve(static_cast<std::size_t>(size));
                    for (std::uint64_t index = 0; index < size; ++index) {
                        operations.emplace_back();
                        if (!read(operations.back())) {
                            return false;
                        }
                    }
                    value = std::move(operations);
                    return true;
                } else if constexpr (std::same_as<Value,
                                      elaboration::detail::RuntimeProcessProgramTable>) {
                    return read_runtime_process_table(value);
                } else if constexpr (
                    std::same_as<Value,
                        runtime::simir::ExpressionProfileList>) {
                    std::uint64_t size { };
                    runtime::simir::ExpressionProfileList::Storage profiles;
                    if (!u64(size)
                        || size > static_cast<std::uint64_t>(remaining()) + 1U
                        || size > profiles.max_size()
                        || !consume_allocation(size,
                            sizeof(runtime::simir::ExpressionProfile))) {
                        return fail("design state vector exceeds the payload");
                    }
                    profiles.reserve(static_cast<std::size_t>(size));
                    for (std::uint64_t index = 0; index < size; ++index) {
                        profiles.emplace_back();
                        if (!read(profiles.back())) {
                            return false;
                        }
                    }
                    value = runtime::simir::ExpressionProfileList {
                        std::move(profiles) };
                    return true;
                } else if constexpr (DenseId<Value>) {
                    std::uint32_t index { };
                    if (!read(index)) {
                        return false;
                    }
                    value = Value::from_index(index);
                    return true;
                } else if constexpr (requires {
                    typename Value::rare_optional_value_type;
                }) {
                    bool present { };
                    if (!read(present)) {
                        return false;
                    }
                    if (!present) {
                        value.reset();
                        return true;
                    }
                    typename Value::rare_optional_value_type decoded { };
                    if (!read(decoded)) {
                        return false;
                    }
                    value = decoded;
                    return true;
                } else if constexpr (
                    std::same_as<Value, std::vector<runtime::PackedLogic4>>) {
                    std::uint64_t size { };
                    if (!u64(size) || size > value.max_size()
                        || !consume_allocation(size, sizeof(runtime::PackedLogic4))) {
                        return fail("design state vector exceeds the payload");
                    }
                    bool dense { };
                    if (runtime_operation_body_sharing_ && !read(dense)) {
                        return false;
                    }
                    value.clear();
                    if (!dense) {
                        if (size > static_cast<std::uint64_t>(remaining()) + 1U) {
                            return fail("design state vector exceeds the payload");
                        }
                        value.reserve(static_cast<std::size_t>(size));
                        for (std::uint64_t index = 0; index < size; ++index) {
                            value.emplace_back();
                            if (!read(value.back())) {
                                return false;
                            }
                        }
                        return true;
                    }
                    std::uint64_t width { };
                    if (!u64(width) || width == 0U || width > 64U
                        || size > (std::numeric_limits<std::uint64_t>::max() - 63U) / width) {
                        return fail("design state packed memory is malformed");
                    }
                    const auto words = (size * width + 63U) / 64U;
                    if (words > static_cast<std::uint64_t>(remaining()) / 8U) {
                        return fail("design state vector exceeds the payload");
                    }
                    std::vector<std::uint64_t> aval(static_cast<std::size_t>(words));
                    for (auto& word : aval) {
                        if (!u64(word)) {
                            return false;
                        }
                    }
                    bool bval_any { };
                    if (!read(bval_any)) {
                        return false;
                    }
                    std::vector<std::uint64_t> bval;
                    if (bval_any) {
                        if (words > static_cast<std::uint64_t>(remaining()) / 8U) {
                            return fail("design state vector exceeds the payload");
                        }
                        bval.resize(static_cast<std::size_t>(words));
                        for (auto& word : bval) {
                            if (!u64(word)) {
                                return false;
                            }
                        }
                    }
                    const auto mask = width == 64U ? ~std::uint64_t { 0 }
                                                   : (std::uint64_t { 1 } << width) - 1U;
                    const auto field = [&](const std::vector<std::uint64_t>& bits,
                                           const std::uint64_t at) {
                        auto result = bits[at / 64U] >> (at % 64U);
                        if (at % 64U + width > 64U) {
                            result |= bits[at / 64U + 1U] << (64U - at % 64U);
                        }
                        return result & mask;
                    };
                    value.reserve(static_cast<std::size_t>(size));
                    for (std::uint64_t index = 0; index < size; ++index) {
                        const auto at = index * width;
                        value.push_back(runtime::PackedLogic4::from_aval_bval(
                            static_cast<std::size_t>(width), field(aval, at),
                            bval_any ? field(bval, at) : 0U));
                    }
                    return true;
                } else if constexpr (IsVector<Value>::value) {
                    std::uint64_t size { };
                    if (!u64(size) || size > static_cast<std::uint64_t>(remaining()) + 1U
                        || size > value.max_size()
                        || !consume_allocation(
                            size, sizeof(typename Value::value_type))) {
                        return fail("design state vector exceeds the payload");
                    }
                    value.clear();
                    using Element = typename Value::value_type;
                    if constexpr (std::is_integral_v<Element>
                        && !std::same_as<Element, bool>
                        && std::endian::native == std::endian::little) {
                        // Little-endian wire integers: one bulk copy. A
                        // truncated payload reports the same diagnostic the
                        // per-element read would.
                        if (size > remaining() / sizeof(Element)) {
                            return fail("design state is truncated");
                        }
                        value.resize(static_cast<std::size_t>(size));
                        return size == 0U
                            || read_exact(
                                reinterpret_cast<char*>(value.data()),
                                static_cast<std::size_t>(size) * sizeof(Element));
                    }
                    value.reserve(static_cast<std::size_t>(size));
                    for (std::uint64_t index = 0; index < size; ++index) {
                        value.emplace_back();
                        if (!read(value.back())) {
                            return false;
                        }
                        if constexpr (std::same_as<
                                          typename Value::value_type,
                                          runtime::simir::Process>) {
                            if (!runtime_operation_body_sharing_) {
                                canonicalize_process(value.back());
                            }
                        }
                    }
                    if constexpr (std::same_as<
                                      typename Value::value_type,
                                      runtime::simir::Signal>) {
                        signals_ = &value;
                    }
                    return true;
                } else if constexpr (IsOptional<Value>::value) {
                    bool present { };
                    if (!read(present)) {
                        return false;
                    }
                    if (!present) {
                        value.reset();
                        return true;
                    }
                    value.emplace();
                    return read(*value);
                } else if constexpr (IsVariant<Value>::value) {
                    std::uint64_t selected { };
                    if (!u64(selected)) {
                        return false;
                    }
                    if (selected >= std::variant_size_v<Value>) {
                        return invalid_variant();
                    }
                    return read_variant(
                        value, static_cast<std::size_t>(selected));
                } else if constexpr (IsPair<Value>::value) {
                    return read(value.first) && read(value.second);
                } else if constexpr (IsArray<Value>::value) {
                    for (auto& item : value) {
                        if (!read(item)) {
                            return false;
                        }
                    }
                    return true;
                } else if constexpr (IsSharedPtr<Value>::value) {
                    bool present { };
                    if (!read(present)) {
                        return false;
                    }
                    if (!present) {
                        value.reset();
                        return true;
                    }
                    if (!consume_allocation(1U,
                            sizeof(std::remove_const_t<
                                typename Value::element_type>)
                                + 2U * sizeof(void*))) {
                        return false;
                    }
                    using Element = std::remove_const_t<
                        typename Value::element_type>;
                    auto decoded = std::make_shared<Element>();
                    if (!read(*decoded)) {
                        return false;
                    }
                    value = std::move(decoded);
                    return true;
                } else if constexpr (
                    std::is_same_v<Value, runtime::simir::VitalWireCallBox>) {
                    bool present { };
                    if (!read(present)) {
                        return false;
                    }
                    if (!present) {
                        value = {};
                        return true;
                    }
                    if (!consume_allocation(1U,
                            sizeof(runtime::simir::VitalWireCall))) {
                        return false;
                    }
                    return read(value.edit());
                } else if constexpr (StorageWrapper<Value>) {
                    return read(value.storage);
                } else if constexpr (requires { archive_fields(value); }) {
                    if constexpr (
                        RuntimeProcessLayoutVectorTraits<Value>::value) {
                        if (runtime_process_layout_sharing_) {
                            return read_process_layout_vector(value);
                        }
                    }
                    bool ok = true;
                    std::apply(
                        [&](auto&... fields) { ((ok = ok && read(fields)), ...); },
                        archive_fields(value));
                    return ok;
                } else if constexpr (std::is_aggregate_v<Value>) {
                    bool ok = true;
                    if constexpr (SparseAggregate<Value>) {
                        constexpr std::size_t count = boost::pfr::tuple_size_v<Value>;
                        std::array<std::uint8_t, (count + 7U) / 8U> mask { };
                        for (auto& byte_of_mask : mask) {
                            ok = ok && read(byte_of_mask);
                        }
                        if (ok && count % 8U != 0U
                            && (mask.back() >> (count % 8U)) != 0U) {
                            return fail("design state contains an invalid field mask");
                        }
                        // A canonical encoding only: a present field is
                        // not value-initialized, and only an omissible kind
                        // is absent (it is then value-initialized here).
                        [&]<std::size_t... Index>(std::index_sequence<Index...>) {
                            ((ok = ok
                                  && ([&](auto& field) {
                                         using Field = std::remove_cvref_t<decltype(field)>;
                                         if (((mask[Index / 8U] >> (Index % 8U)) & 1U) != 0U) {
                                             if (!read(field)) {
                                                 return false;
                                             }
                                             if constexpr (sparse_omissible<Field>) {
                                                 if (sparse_value_initialized(field)) {
                                                     return fail("design state writes a field it must leave out");
                                                 }
                                             }
                                             return true;
                                         }
                                         if constexpr (sparse_omissible<Field>) {
                                             if (!sparse_value_initialized(field)) {
                                                 field = Field {};
                                             }
                                             return true;
                                         } else {
                                             return fail("design state omits a field it must write");
                                         }
                                     })(boost::pfr::get<Index>(value))),
                                ...);
                        }(std::make_index_sequence<count> { });
                    } else {
                        boost::pfr::for_each_field(
                            value, [&](auto& field) { ok = ok && read(field); });
                    }
                    if constexpr (std::same_as<
                                      Value, runtime::simir::Process>) {
                        if (ok && runtime_process_layout_sharing_) {
                            const auto register_value_kinds
                                = runtime::simir::process_layout_detail::
                                    ProcessLayoutAccess::view(
                                        value.register_value_kinds);
                            const auto container_register_types
                                = runtime::simir::process_layout_detail::
                                    ProcessLayoutAccess::view(
                                        value.container_register_types);
                            if ((!register_value_kinds.empty()
                                    && register_value_kinds.size()
                                        != value.register_count)
                                || container_register_types.size()
                                    != value.container_register_count) {
                                return fail(
                                    "design state process layout vector has "
                                    "an invalid register shape");
                            }
                        }
                    }
                    return ok;
                } else {
                    static_assert(sizeof(Value) == 0, "unsupported design-state field");
                }
            }();
            return result;
        }

        std::size_t remaining() const noexcept
        {
            return static_cast<std::size_t>(remaining_);
        }
        const std::string& failure() const noexcept { return failure_; }
        bool invalid_variant()
        {
            return fail("design state contains an invalid variant alternative");
        }

    private:
        template <typename Value>
        bool read_scalar(Value& value)
        {
            if constexpr (std::same_as<Value, bool>) {
                unsigned char byte { };
                if (!read_byte(byte) || byte > 1) {
                    return fail("design state contains an invalid boolean");
                }
                value = byte != 0;
                return true;
            } else {
                if (remaining() < sizeof(Value)) {
                    return fail("design state is truncated");
                }
                using Unsigned = std::make_unsigned_t<Value>;
                static_assert(sizeof(Value) <= sizeof(std::uint64_t));
                std::array<char, sizeof(Value)> bytes { };
                if (!read_exact(bytes.data(), bytes.size())) {
                    return false;
                }
                std::uint64_t encoded { };
                for (unsigned shift = 0;
                     shift < sizeof(Value) * 8U; shift += 8U) {
                    const auto byte = static_cast<unsigned char>(
                        bytes[shift / 8U]);
                    encoded |= static_cast<std::uint64_t>(byte) << shift;
                }
                value = std::bit_cast<Value>(
                    static_cast<Unsigned>(encoded));
                return true;
            }
        }

        bool read_runtime_process_table(
            elaboration::detail::RuntimeProcessProgramTable& table)
        {
            if (!read(table.templates)) {
                return false;
            }
            std::uint64_t count { };
            if (!u64(count) || count > remaining() + 1U
                || count > table.rows.max_size()
                || !consume_allocation(
                    count,
                    sizeof(elaboration::detail::RuntimeProcessProgramRow))) {
                return fail("runtime process rows exceed the payload");
            }
            table.rows.clear();
            table.rows.reserve(static_cast<std::size_t>(count));
            for (std::uint64_t index = 0; index < count; ++index) {
                table.rows.emplace_back();
                auto& row = table.rows.back();
                if (!read(row.template_id)) {
                    return false;
                }
                auto& instance = row.instance;
                if (!read(instance.id)
                    // The instance name is reconstructed from the ordered
                    // path-ID table after the complete DTO is read.
                    || !read(instance.static_sensitivity)
                    || !read(instance.operations)
                    || !read(instance.driver_regions)
                    || !read(instance.drive_strength)
                    || !read(instance.rare)
                    || !read(instance.initialize)
                    || !read(instance.observed)
                    || !read(instance.reactive)
                    || !read(instance.program_owner)
                    || !read(instance.postponed)
                    || !read(instance.final)
                    || !read(instance.startup_phase)
                    || !read(instance.origin)
                    || !read(instance.gate_driver_slot)) {
                    return false;
                }
            }
            return true;
        }

        template <typename T>
        std::vector<runtime::simir::CopyOnWriteVector<T>>&
        process_layout_bodies()
        {
            if constexpr (std::same_as<T, runtime::simir::ValueKind>) {
                return register_value_kind_bodies_;
            } else if constexpr (
                std::same_as<T, runtime::simir::ContainerType>) {
                return container_register_type_bodies_;
            } else {
                static_assert(std::same_as<T,
                    runtime::simir::Process::StaticTriggerRegion>);
                return static_trigger_region_bodies_;
            }
        }

        template <typename T>
        bool read_process_layout_vector(
            runtime::simir::CopyOnWriteVector<T>& value)
        {
            if (value.references_escaped()) {
                return fail(
                    "design state shared process-layout destination is "
                    "already exposed");
            }

            std::uint64_t body_id { };
            bool definition { };
            if (!u64(body_id) || !read(definition)) {
                return false;
            }

            auto& bodies = process_layout_bodies<T>();
            if (definition) {
                if (body_id != bodies.size()) {
                    return fail(
                        "design state process-layout definition is "
                        "duplicated or out of order");
                }
                // Reserve budget for this table entry, its geometric vector
                // growth, and the shared COW control/vector storage.
                if (!consume_allocation(1U,
                        2U * sizeof(runtime::simir::CopyOnWriteVector<T>)
                            + sizeof(std::vector<T>)
                            + 2U * sizeof(void*))) {
                    return false;
                }
                std::uint64_t size { };
                std::vector<T> decoded;
                if (!u64(size) || size > remaining()
                    || size > decoded.max_size()
                    || !consume_allocation(size, sizeof(T))) {
                    return fail(
                        "design state process-layout vector exceeds the "
                        "payload");
                }
                decoded.reserve(static_cast<std::size_t>(size));
                for (std::uint64_t index = 0; index < size; ++index) {
                    decoded.emplace_back();
                    if (!read(decoded.back())) {
                        return false;
                    }
                }
                bodies.emplace_back(std::move(decoded));
            } else if (body_id >= bodies.size()) {
                return fail(
                    "design state references an unknown process-layout "
                    "vector");
            }

            value = bodies[static_cast<std::size_t>(body_id)];
            return true;
        }

        void canonicalize_process(runtime::simir::Process& process)
        {
            if (signals_ == nullptr
                || !runtime::simir::process_operations_shareable(process)) {
                return;
            }
            std::uint64_t bucket = UINT64_C(1469598103934665603);
            const auto mix = [&](const std::uint64_t value) {
                bucket ^= value;
                bucket *= UINT64_C(1099511628211);
            };
            mix(process.operations.size());
            mix(process.register_count);
            mix(process.string_register_count);
            mix(process.container_register_count);
            const auto register_value_kinds
                = runtime::simir::process_layout_detail::ProcessLayoutAccess::view(
                    process.register_value_kinds);
            for (const auto kind : register_value_kinds) {
                mix(static_cast<std::uint64_t>(kind));
            }
            for (const auto& operation : process.operations) {
                mix(runtime::simir::operation_group_index(operation));
                mix(runtime::simir::operation_alternative_index(operation));
            }
            auto& representatives = process_bodies_[bucket];
            for (const auto* representative : representatives) {
                if (runtime::simir::share_process_operations(
                        *representative, process, *signals_,
                        &operation_scratch_)) {
                    return;
                }
            }
            representatives.push_back(&process);
        }

        bool read_operation_list(
            runtime::simir::OperationList& value)
        {
            std::uint64_t body_id { };
            bool definition { };
            if (!u64(body_id) || !read(definition)) {
                return false;
            }
            if (definition) {
                if (body_id != operation_bodies_.size()
                    || !consume_allocation(
                        1U, sizeof(runtime::simir::OperationList))) {
                    return fail(
                        "design state operation body definition is out of order");
                }
                std::uint64_t size { };
                runtime::simir::OperationList::Storage operations;
                if (!u64(size)
                    || size > static_cast<std::uint64_t>(remaining()) + 1U
                    || size > operations.max_size()
                    || !consume_allocation(size,
                        sizeof(runtime::simir::Operation))) {
                    return fail(
                        "design state operation body exceeds the payload");
                }
                operations.reserve(static_cast<std::size_t>(size));
                for (std::uint64_t index = 0; index < size; ++index) {
                    operations.emplace_back();
                    if (!read(operations.back())) {
                        return false;
                    }
                }
                operation_bodies_.emplace_back(std::move(operations));
            } else if (body_id >= operation_bodies_.size()) {
                return fail(
                    "design state references an unknown operation body");
            }

            value = operation_bodies_[static_cast<std::size_t>(body_id)];
            std::uint64_t remap_count { };
            if (!u64(remap_count)
                || remap_count > static_cast<std::uint64_t>(remaining()) / 8U
                || !consume_allocation(remap_count,
                    sizeof(std::pair<runtime::simir::SignalId,
                        runtime::simir::SignalId>))) {
                return fail(
                    "design state signal remaps exceed the payload");
            }
            std::vector<std::pair<runtime::simir::SignalId,
                runtime::simir::SignalId>> remap(
                static_cast<std::size_t>(remap_count));
            for (auto& [canonical, instance] : remap) {
                if (!read(canonical) || !read(instance)) {
                    return false;
                }
            }
            std::uint64_t override_count { };
            if (!u64(override_count)
                || override_count > value.size()
                || override_count
                    > static_cast<std::uint64_t>(remaining()) / 16U
                || override_count
                    > std::vector<std::pair<std::uint64_t,
                           runtime::simir::Operation>> {}.max_size()
                || !consume_allocation(override_count,
                    sizeof(std::pair<std::uint64_t,
                        runtime::simir::Operation>))) {
                return fail(
                    "design state operation overrides exceed the payload");
            }

            std::vector<std::pair<runtime::simir::OperationList::size_type,
                runtime::simir::Operation>> overrides;
            overrides.reserve(static_cast<std::size_t>(override_count));
            for (std::uint64_t override_index = 0;
                 override_index < override_count; ++override_index) {
                std::uint64_t index { };
                auto& [at, operation] = overrides.emplace_back();
                if (!u64(index) || !read(operation)) {
                    return false;
                }
                if (index >= value.size()
                    || index
                        > std::numeric_limits<runtime::simir::InstructionIndex>::max()
                    || (override_index != 0U && index <= overrides[
                            static_cast<std::size_t>(override_index) - 1U].first)) {
                    return fail(
                        "design state operation overrides are not canonical");
                }
                at = static_cast<std::size_t>(index);
            }
            if (!runtime::simir::operation_list_detail::ShareAccess::
                    apply_binding_record(value, remap, std::move(overrides))) {
                return fail("design state signal remaps are not canonical");
            }
            std::uint64_t scope_count { };
            if (!u64(scope_count)
                || scope_count > static_cast<std::uint64_t>(remaining()) / 2U
                || !consume_allocation(scope_count,
                    2U * sizeof(runtime::simir::InternedString))) {
                return fail(
                    "design state debug-scope remaps exceed the payload");
            }
            std::vector<std::pair<runtime::simir::InternedString,
                runtime::simir::InternedString>> scopes;
            scopes.reserve(static_cast<std::size_t>(scope_count));
            for (std::uint64_t scope = 0; scope < scope_count; ++scope) {
                auto& entry = scopes.emplace_back();
                if (!read(entry.first) || !read(entry.second)) {
                    return false;
                }
            }
            if (!runtime::simir::operation_list_detail::ShareAccess::
                    set_debug_scopes(value, std::move(scopes))) {
                return fail("design state debug-scope remaps are not canonical");
            }
            return true;
        }

        bool fail(std::string message)
        {
            if (failure_.empty()) {
                failure_ = std::move(message);
            }
            return false;
        }

        bool consume_allocation(
            const std::uint64_t count, const std::size_t element_size)
        {
            if (budget_ == nullptr || budget_->consume(count, element_size)) {
                return true;
            }
            return fail(
                "design state exceeds the aggregate decode allocation budget");
        }

        bool read_byte(unsigned char& value)
        {
            char byte { };
            if (!read_exact(&byte, 1)) {
                return false;
            }
            value = static_cast<unsigned char>(byte);
            return true;
        }

        bool read_exact(char* destination, const std::size_t size)
        {
            // Most reads are a few bytes from the current buffer: inline.
            if (size <= remaining_) [[likely]] {
                const char* source = input_ == nullptr
                    ? bytes_.data() + position_
                    : size <= buffer_size_ - buffer_position_
                    ? buffer_.data() + buffer_position_
                    : nullptr;
                if (source != nullptr) [[likely]] {
                    std::memcpy(destination, source, size);
                    (input_ == nullptr ? position_ : buffer_position_) += size;
                    remaining_ -= size;
                    return true;
                }
            }
            return read_exact_refill(destination, size);
        }

        [[gnu::noinline]] bool read_exact_refill(char* destination, std::size_t size)
        {
            if (size > remaining_) {
                return fail("design state is truncated");
            }
            if (input_ == nullptr) {
                std::ranges::copy_n(
                    bytes_.begin() + static_cast<std::ptrdiff_t>(position_),
                    static_cast<std::ptrdiff_t>(size), destination);
                position_ += size;
                remaining_ -= size;
                return true;
            }
            while (size > 0) {
                if (buffer_position_ == buffer_size_) {
                    const auto request = static_cast<std::streamsize>(
                        std::min<std::uint64_t>(buffer_.size(), remaining_));
                    input_->read(buffer_.data(), request);
                    buffer_size_ = static_cast<std::size_t>(input_->gcount());
                    buffer_position_ = 0;
                    if (buffer_size_ == 0) {
                        return fail("design state is truncated");
                    }
                }
                const auto count = std::min(
                    size, buffer_size_ - buffer_position_);
                std::ranges::copy_n(
                    buffer_.begin()
                        + static_cast<std::ptrdiff_t>(buffer_position_),
                    static_cast<std::ptrdiff_t>(count), destination);
                destination += count;
                size -= count;
                buffer_position_ += count;
                remaining_ -= count;
            }
            return true;
        }

        std::string_view bytes_;
        std::istream* input_ { };
        std::uint64_t remaining_ { };
        std::size_t position_ { };
        std::array<char, 64 * 1024> buffer_ { };
        std::size_t buffer_position_ { };
        std::size_t buffer_size_ { };
        std::string failure_;
        // The running stack's room limit (0: not read yet).
        std::uintptr_t stack_limit_ { };
        DecodeBudget* budget_ { };
        bool runtime_operation_body_sharing_ { };
        bool runtime_process_layout_sharing_ { };
        bool runtime_string_table_ { };
        std::vector<runtime::simir::InternedString> strings_;
        std::vector<std::string> plain_strings_;
        const semantic::HierarchyPathTable* runtime_path_strings_ { };
        std::vector<runtime::simir::OperationList> operation_bodies_;
        std::vector<runtime::simir::CopyOnWriteVector<
            runtime::simir::ValueKind>> register_value_kind_bodies_;
        std::vector<runtime::simir::CopyOnWriteVector<
            runtime::simir::ContainerType>> container_register_type_bodies_;
        std::vector<runtime::simir::CopyOnWriteVector<
            runtime::simir::Process::StaticTriggerRegion>>
            static_trigger_region_bodies_;
        const std::vector<runtime::simir::Signal>* signals_ { };
        std::unordered_map<std::uint64_t,
            std::vector<const runtime::simir::Process*>> process_bodies_;
        runtime::simir::OperationList::Storage operation_scratch_;
    };

#if defined(FSIM_DESIGN_ARTIFACT_CODEC_DESIGN_IR)
    struct DesignIrRecords {
        std::uint8_t path_mode { };
        std::string path_binding;
        semantic::HierarchyPathId top;
        std::vector<semantic::HierarchyPathId> roots;
        std::vector<semantic::design::Specialization> specializations;
        std::vector<semantic::design::InstanceOccurrence> instances;
        std::vector<semantic::design::Object> objects;
        std::vector<semantic::design::Port> ports;
        std::vector<semantic::design::ProcessOccurrence> processes;
        std::vector<semantic::design::Sensitivity> sensitivities;
        std::vector<semantic::design::Driver> drivers;
        std::vector<semantic::design::Transaction> transactions;
        std::vector<semantic::design::Conversion> conversions;
        std::vector<semantic::design::Boundary> boundaries;
        std::vector<semantic::design::HierarchyScope> scopes;
        std::vector<semantic::design::ProcessAssertionControls>
            assertion_controls;
        semantic::design::VhdlRunFacts vhdl_run_facts;
    };
#endif

    template <typename Value>
    std::optional<std::string> serialize(
        const std::string_view magic,
        const std::uint32_t schema,
        const Value& value,
        diagnostic::Engine& diagnostics)
    {
        const auto output_capacity = add_serialization_capacity(
            add_serialization_capacity(magic.size(), sizeof(schema)),
            serialization_capacity_hint(value));
        Writer writer { output_capacity };
        writer.raw(magic);
        writer.write(schema);
        writer.write(value);
        if (!writer.failure().empty()) {
            diagnostics.error(std::string { kCode }, writer.failure());
            return std::nullopt;
        }
        return std::move(writer).finish();
    }

    template <typename Value>
    std::optional<std::string> serialized_checksum(
        const std::string_view magic,
        const std::uint32_t schema,
        const Value& value,
        diagnostic::Engine& diagnostics)
    {
        support::Sha256 checksum;
        Writer writer { nullptr, &checksum };
        writer.raw(magic);
        writer.write(schema);
        writer.write(value);
        if (!writer.complete()) {
            diagnostics.error(std::string { kCode }, writer.failure());
            return std::nullopt;
        }
        return support::Sha256::hex(checksum.finish());
    }

    template <typename Value>
    bool serialize_to_stream(
        const std::string_view magic,
        const std::uint32_t schema,
        const Value& value,
        std::ostream& output,
        diagnostic::Engine& diagnostics)
    {
        Writer writer { &output, nullptr };
        writer.raw(magic);
        writer.write(schema);
        writer.write(value);
        if (!writer.complete()) {
            diagnostics.error(std::string { kCode }, writer.failure());
            return false;
        }
        return true;
    }

    template <typename Value>
    std::optional<Value> deserialize(
        const std::string_view magic,
        const std::uint32_t expected_schema,
        const std::string_view bytes,
        std::string source_name,
        diagnostic::Engine& diagnostics,
        DecodeBudget* const budget = nullptr,
        const std::string_view regeneration_artifact = ".fsimdesign")
    {
        Reader reader { bytes, budget };
        std::uint32_t schema { };
        Value value {};
        if (!reader.raw(magic) || !reader.read(schema)
            || schema != expected_schema || !reader.read(value)
            || reader.remaining() != 0) {
            auto message = reader.failure();
            if (message.empty() && schema != expected_schema) {
                message = diagnostic::unsupported_artifact_identity(
                    "design state " + std::string { magic },
                    "schema " + std::to_string(schema),
                    "schema " + std::to_string(expected_schema),
                    regeneration_artifact);
            } else if (message.empty()) {
                message = "design state contains trailing bytes";
            }
            diagnostics.error(
                std::string { kCode }, std::move(message),
                { std::move(source_name), { 1, 1, 0 }, { 1, 1, 0 } });
            return std::nullopt;
        }
        return value;
    }

    template <typename Value>
    std::optional<Value> deserialize(
        const std::string_view magic,
        const std::uint32_t expected_schema,
        std::istream& input,
        const std::uint64_t size,
        std::string source_name,
        diagnostic::Engine& diagnostics,
        DecodeBudget* const budget = nullptr,
        const std::string_view regeneration_artifact = ".fsimdesign")
    {
        Reader reader { input, size, budget };
        std::uint32_t schema { };
        Value value {};
        if (!reader.raw(magic) || !reader.read(schema)
            || schema != expected_schema || !reader.read(value)
            || reader.remaining() != 0) {
            auto message = reader.failure();
            if (message.empty() && schema != expected_schema) {
                message = diagnostic::unsupported_artifact_identity(
                    "design state " + std::string { magic },
                    "schema " + std::to_string(schema),
                    "schema " + std::to_string(expected_schema),
                    regeneration_artifact);
            } else if (message.empty()) {
                message = "design state contains trailing bytes";
            }
            diagnostics.error(
                std::string { kCode }, std::move(message),
                { std::move(source_name), { 1, 1, 0 }, { 1, 1, 0 } });
            return std::nullopt;
        }
        return value;
    }

    std::optional<semantic::Model> deserialize_semantic_state_with_budget(
        std::string_view bytes,
        std::string source_name,
        diagnostic::Engine& diagnostics,
        DecodeBudget& budget);
    bool portable_semantics(
        std::span<const semantic::SourceFile> source_files,
        diagnostic::Engine& diagnostics);
    /// Serialize after the enclosing CompiledDesign has validated its model.
    std::optional<std::string> serialize_validated_semantic_state(
        const semantic::Model& model,
        diagnostic::Engine& diagnostics);
    std::optional<semantic::sv::Hir>
    deserialize_systemverilog_constraint_hir_state_with_budget(
        std::string_view bytes,
        std::string source_name,
        const semantic::Model& semantics,
        diagnostic::Engine& diagnostics,
        DecodeBudget& budget);
    std::optional<semantic::vhdl::Hir> deserialize_vhdl_hir_state_with_budget(
        std::string_view bytes,
        std::string source_name,
        const semantic::Model& semantics,
        diagnostic::Engine& diagnostics,
        DecodeBudget& budget);
    /// One-pass FSIMCHIR writer shared by the publish and cache paths.
    std::optional<std::string> serialize_compiled_hir_bundle_parts(
        const semantic::Model& semantics,
        const SystemVerilogConstraintHirView& systemverilog,
        const VhdlHirView& vhdl,
        std::span<const semantic::CompiledDependency> dependencies,
        std::span<const semantic::CompiledReference> references,
        diagnostic::Engine& diagnostics,
        bool check_states = true);
    std::optional<semantic::CompiledDesign>
    deserialize_compiled_hir_bundle_with_budget(
        std::string_view bytes,
        const std::string& source_name,
        diagnostic::Engine& diagnostics,
        DecodeBudget& budget,
        bool decode_vhdl = true);

} // namespace codec_detail

} // namespace fsim::app
