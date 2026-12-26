// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "elaborator_internal.hpp"
#include "hierarchy_sv_generate_internal.hpp"
#include "scoped_bindings.hpp"
#include "virtual_interface_definition.hpp"
#include "systemverilog_template_bindings.hpp"
#include "vhdl_actual_values.hpp"
#include "vhdl_lowering_index.hpp"
#include "../runtime/simir_process_program.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "elaboration_targets.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/project/configuration.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/vpi_types.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/lookup_verify.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <deque>
#include <string_view>

namespace fsim::elaboration {

class Lowerer;
struct SpecializationConstants;

using runtime::Logic4;
using runtime::PackedLogic4;
using namespace runtime::simir;
using namespace elaboration_detail;

/// The object `declaration` binds in the scoped map `map` (gate BE H6): by
/// its declaration's storage key; `local` keeps to the innermost layer. The
/// declared name only verifies it: a mismatch is a name that binds another
/// object, or that binds where the key finds none.
template <typename Map>
[[nodiscard]] std::optional<typename Map::mapped_type> bound_systemverilog_object(
    const Map& map, const std::optional<semantic::DeclarationId> declaration,
    const std::string_view name, const char* const site,
    const bool local = false)
{
    std::optional<typename Map::mapped_type> keyed;
    if (declaration) {
        const auto key = systemverilog_object_key(*declaration);
        if (const auto* const found
            = local ? map.find_storage_local(key) : map.find_storage(key)) {
            keyed = *found;
        }
    }
    if (semantic::lookup_verify_enabled() && !name.empty()) {
        const std::string spelled { name };
        const auto found = local ? map.find_local(spelled) : map.find(spelled);
        if (found != map.end() && (!keyed || found->second != *keyed)) {
            std::fprintf(stderr,
                "%s: '%s' declaration %d: keyed %s, name binds another\n",
                site, spelled.c_str(),
                declaration ? static_cast<int>(declaration->value()) : -1,
                keyed ? "found" : "none");
            semantic::lookup_mismatch(site);
        }
    }
    return keyed;
}

/// Whether a process's scope is that of an unlabeled process (IEEE 1800-2023
/// 9.2; IEEE 1076-2019 11.3), whose name the tool makes.
[[nodiscard]] inline bool unnamed_process_scope(
    const semantic::CompiledDesign& design, const semantic::ScopeId scope)
{
    const auto* record = design.find_scope(scope);
    return record != nullptr
        && record->role == semantic::ScopeRole::unnamed_process;
}

/// A package class-handle initializer that runs as a startup process, in
/// declaration order (IEEE 1800-2023 6.21, 8.7): every expression but `null`,
/// which is the handle's elaborated value. One the startup process cannot
/// lower is an error, never a null handle.
[[nodiscard]] inline bool package_class_handle_startup_initializer(
    const semantic::sv::Expression& expression) noexcept
{
    return expression.kind != semantic::sv::ExpressionKind::class_null;
}

/// A package variable's initializer whose value is always a class handle: a
/// `new` or a call of a native UVM singleton getter (`uvm_root::get()`).
[[nodiscard]] inline bool package_class_allocation_initializer(
    const semantic::sv::Expression& expression) noexcept
{
    using Kind = semantic::sv::ExpressionKind;
    return expression.kind == Kind::class_allocation
        || ((expression.kind == Kind::call
                || expression.kind == Kind::class_static_method_call)
            && expression.class_member_identity.starts_with(
                "@uvm-singleton:"));
}

enum class CompiledVhdlResolutionIssue : std::uint8_t {
    none,
    missing_body,
    invalid_profile,
    ambiguous_profile,
    unsupported_body,
};

struct CompiledVhdlResolutionBinding {
    std::string designator;
    std::optional<ResolutionKind> kind;
    // Set when the function is the native IEEE.STD_LOGIC_1164 RESOLVED
    // (IEEE 1076-2019 16.7), whose table is the project bindings' std_logic
    // resolver: the signal resolves natively, by no function body.
    std::optional<project::BindingResolver> native;
    CompiledVhdlResolutionIssue issue {
        CompiledVhdlResolutionIssue::none
    };
    semantic::SourceSpanId source;
    // The function body run by the signal's resolver program when `kind` is
    // vhdl_user_function.
    semantic::DeclarationId body;
};

struct CompiledVhdlResolutionDiagnostic {
    std::string code;
    std::string message;
    semantic::SourceSpanId source;
};

namespace hierarchy_vhdl_associations_detail {

    const char* generic_diagnostic_code(
        semantic::SpecializedHirAssociationDiagnostic diagnostic);

}

// A generate-block concurrent statement or process whose hierarchical
// reference named an instance not yet elaborated (a member of an interface
// instance inside the block); it is lowered again after the unit's children.
struct DeferredGeneratedSystemVerilogItem {
    std::size_t occurrence { };
    std::optional<semantic::StatementId> statement;
    std::optional<semantic::ProcessId> process;
    std::size_t order { };
    std::vector<semantic::DeclarationId> declarations;
};

// A scope as the names a hierarchical name gives it from a top-level
// instance (IEEE 1800-2023 23.6, 23.10.1; gate BE H3b): the root's name,
// then the name and indices (array element, loop generate iteration) of
// each scope below it that adds a name (27.5). The same scope in every
// elaboration pass; an occurrence's is occurrence_name_chain.
struct DefparamStep {
    support::SymbolId name;
    std::vector<std::int64_t> indices;

    bool operator==(const DefparamStep&) const = default;
    [[nodiscard]] bool operator<(const DefparamStep& other) const noexcept
    {
        return name.index() != other.name.index()
            ? name.index() < other.name.index()
            : indices < other.indices;
    }
};
using DefparamChain = std::vector<DefparamStep>;

// A parameter assignment's VPI record as elaboration makes it (IEEE
// 1800-2023 37.28), with what names its scopes (gate BE H5): the occurrence
// holding an override's instance statement; a defparam's target scope and
// the scope holding its statement by their name chains, resolved once the
// hierarchy is complete.
struct ElaboratedParamAssign {
    runtime::SystemVerilogVpiParamAssign record;
    std::optional<OccurrenceId> holder;
    DefparamChain parameter_chain;
    DefparamChain holder_chain;
};

// Whether `inner` names a scope strictly below `outer`.
[[nodiscard]] inline bool defparam_chain_below(
    const DefparamChain& inner, const DefparamChain& outer) noexcept
{
    return inner.size() > outer.size()
        && std::equal(outer.begin(), outer.end(), inner.begin());
}

// A defparam whose target lies outside the instance that holds it (an
// ancestor's, a sibling's or the instance's own parameter, IEEE 1800-2023
// 23.10.1): found by one elaboration pass and applied from the root by the
// next (the order of 23.10.4.1). `owner` evaluates the value in the scope
// of the defparam statement as the pass found it.
struct ExternalSystemVerilogDefparam {
    // The scope whose parameter it sets (base, then the path's scopes below
    // it), and the path as written, for messages (gate BE H3b).
    DefparamChain target;
    DefparamChain base;
    std::vector<std::string> below;
    std::string target_text;
    std::string parameter;
    semantic::ExpressionId expression;
    semantic::SourceSpanId source;
    std::shared_ptr<const semantic::SpecializedHirUnit> owner;
    // The scope that holds the defparam statement; its path is its full
    // name (37.28 vpiDefParam).
    DefparamChain owner_scope;
    std::string owner_path;
    // The value's canonical constant, empty when it is not a scalar
    // constant; compared between passes.
    std::string value_identity;
};

class HierarchyBuilder final {
public:
    HierarchyBuilder(
        semantic::ValidatedCompiledDesign compiled,
        ElaboratedDesign& design,
        std::vector<Diagnostic>& diagnostics,
        std::span<const Binding> bindings,
        std::span<const SystemCInstanceDescription> systemc_instances,
        SystemCFactoryProvider* systemc_provider,
        std::span<const std::string> search_libraries,
        const CoverageHirContext* coverage);

    void build(const SystemCInstanceDescription& root);
    void add_root(semantic::CompiledUnitView root, std::string path);
    // Where the non-failing messages of the elaboration go (the note and
    // warning reports of an elaboration-time evaluation,
    // issue_compiled_vhdl_elaboration_reports); dropped when null.
    void set_messages(std::vector<frontend::Diagnostic>* messages) noexcept
    {
        messages_ = messages;
    }
    // Generic overrides (`--generic NAME=VALUE`) for the next root added.
    void set_root_generic_overrides(
        std::vector<std::pair<std::string, std::string>> overrides)
    {
        root_generic_overrides_ = std::move(overrides);
    }
    // SDF backannotation of VITAL timing generics (IEEE 1076.4-2000 5.1.1)
    // for the instances below the next root added.
    void set_timing_generic_annotations(
        std::vector<TimingGenericAnnotation> annotations)
    {
        timing_generic_annotations_ = std::move(annotations);
    }
    void add_root(
        const SystemCInstanceDescription& root,
        std::string path);
    void finalize();

    [[nodiscard]] std::vector<SelectedSystemVerilogClass>
    take_selected_systemverilog_classes();
    // The class specializations lowering made for types whose actuals read
    // the parameters of their design element instance; call before
    // finalize(), which drops the index.
    [[nodiscard]] std::shared_ptr<
        const std::vector<semantic::sv::ClassSpecialization>>
    take_instance_class_specializations();
    std::vector<VitalWireLocations> take_vital_wire_locations()
    {
        return std::move(vital_wire_locations_);
    }
    // The names of the top-level instances (IEEE 1800-2023 23.3.1), which
    // the upward search of a defparam's first name ends at (23.8); set
    // before the first root.
    void set_top_level_names(std::vector<std::string> names)
    {
        top_level_names_ = std::move(names);
    }
    // The defparams a previous pass found targeting outside their
    // instance, applied from the root; set before the first root.
    void set_external_defparams(std::vector<ExternalSystemVerilogDefparam> externals);
    // The defparams of this pass whose targets lie outside their instance.
    [[nodiscard]] std::vector<ExternalSystemVerilogDefparam>
    take_deferred_external_defparams()
    {
        return std::move(deferred_external_defparams_);
    }
    // Reports the applied external defparams no instance of this pass took.
    void report_unmatched_external_defparams();

private:
    // A single root's object is also found by its name relative to the
    // root. That key names no hierarchical object (IEEE 1800-2023 21.7.2.3):
    // a key this call adds is recorded as a root-relative alias, which
    // traces leave out and lookups still find. `replace` overwrites a key
    // already present instead of keeping it.
    template<typename Map, typename Id>
    void note_root_relative_name(Map& map, std::string name, const Id id,
        const bool replace = true)
    {
        const bool added = replace
            ? map.insert_or_assign(name, id).second
            : map.emplace(name, id).second;
        if (added) {
            design_.root_relative_alias_paths_.insert(std::move(name));
        }
    }

    using SignalMap = elaboration_detail::SignalBindings;
    using StringMap = elaboration_detail::StringObjectBindings;
    using ContainerMap = elaboration_detail::ContainerObjectBindings;
    using ReadOnlySignalSet
        = elaboration_detail::ReadOnlySignalBindings;
    using ReadOnlyStringSet
        = elaboration_detail::ReadOnlyStringBindings;
    using ReadOnlyContainerSet
        = elaboration_detail::ReadOnlyContainerBindings;
    using ObjectMap = std::unordered_map<std::uint64_t, SignalId>;
    // Lowerer::VhdlDeclarationSignals.
    using VhdlDeclarationSignals
        = std::unordered_map<std::uint32_t, SignalId>;

    // Per-call inputs for synchronous compiled-HIR hierarchy recursion.
    // These contexts own their path, actuals, child-local port aliases, and
    // optional prepared specialization. Unit and instance identities are
    // handles into compiled_, whose lifetime encloses the entire build. The
    // active configuration selection remains builder-held borrowed state and
    // is restored around recursive calls by the current callers.
    struct CompiledVhdlInstantiationContext {
        semantic::CompiledUnitView unit;
        std::string path;
        std::vector<semantic::SpecializedHirActualIdentity> actuals;
        SignalMap port_aliases;
        std::optional<semantic::InstanceId> source_instance;
        std::optional<semantic::SpecializedHirUnit>
            prepared_specialization;
        bool vhdl_types_validated { };
        // The occurrence of the scope that holds the instantiation (Block
        // H1).
        std::optional<OccurrenceId> parent_occurrence { };
        // The SystemC module the instance stands for nests in (gate BE H5).
        std::optional<OccurrenceId> enclosing_occurrence { };
        // The processes made for its ports before its occurrence existed:
        // they belong to that occurrence (gate BE H5).
        std::vector<ProcessId> port_processes { };
    };

    // Inputs borrow the child state for one synchronous recursive activation.
    // The helper moves child data only after saving active configuration state.
    struct CompiledVhdlChildActivationContext {
        const semantic::CompiledUnitView& child;
        const std::string& path;
        std::vector<semantic::SpecializedHirActualIdentity>& actuals;
        SignalMap& port_aliases;
        std::optional<semantic::InstanceId> source_instance;
        std::optional<semantic::SpecializedHirUnit>&
            prepared_specialization;
        bool vhdl_types_validated { };
        const semantic::vhdl::Unit* configuration { };
        const semantic::vhdl::BlockConfiguration*
            inline_configuration { };
        std::string& configuration_identity;
        std::optional<semantic::SourceSpanId> configuration_source;
        std::string& component_identity;
        std::optional<semantic::SourceSpanId> component_source;
        std::optional<semantic::SourceSpanId>
            component_declaration_source;
        std::optional<OccurrenceId> parent_occurrence { };
    };

    // Child target/configuration selection borrows the current architecture,
    // instance, specialization, and compiled-unit storage synchronously. The
    // result's rule and unit pointers remain borrowed from those owners.
    struct CompiledVhdlChildSelectionContext {
        const semantic::vhdl::Unit& architecture;
        const semantic::vhdl::Instance& record;
        const semantic::CompiledInstanceView& instance;
        const std::string& child_path;
        const semantic::SpecializedHirUnit& working_specialization;
        const semantic::vhdl::Unit* applied_configuration { };
        const semantic::vhdl::BlockConfiguration*
            applied_inline_configuration { };
        const std::optional<semantic::CompiledUnitView>&
            explicitly_bound_child;
        std::optional<std::string> selected_systemc_target;
    };

    struct CompiledVhdlChildSelectionResult {
        enum class Status {
            failed,
            selected,
            // `use open`: the component instance is left unbound.
            unbound,
        };

        Status status { Status::failed };
        const semantic::vhdl::ComponentConfiguration* selected_rule { };
        const semantic::vhdl::Unit* child_configuration { };
        const semantic::vhdl::BlockConfiguration*
            child_inline_configuration { };
        std::optional<semantic::vhdl::ComponentConfiguration>
            effective_rule;
        std::string child_configuration_identity;
        std::optional<semantic::SourceSpanId>
            child_configuration_source;
        std::string child_component_identity;
        std::optional<semantic::SourceSpanId> child_component_source;
        std::optional<semantic::CompiledUnitView> child;
        std::optional<std::string> selected_systemc_target;
    };

    struct CompiledVhdlSystemVerilogParametersContext {
        const semantic::sv::Unit& child_unit;
        const semantic::vhdl::Instance& record;
        const semantic::vhdl::Instance& effective_instance;
        const semantic::SpecializedHirUnit& working_specialization;
        const std::string& child_path;
    };

    struct CompiledVhdlSystemVerilogParametersResult {
        enum class Status {
            fatal,
            ready,
        };

        Status status { Status::fatal };
        std::vector<semantic::SpecializedHirActualIdentity> child_actuals;
        std::optional<semantic::SpecializedHirUnit>
            child_specialization;
    };

    struct CompiledVhdlSystemVerilogPortMappingContext {
        const semantic::SpecializedHirUnit& child_specialization;
        const semantic::SpecializedHirAssociationResult& bindings;
        const semantic::SpecializedHirUnit& parent_specialization;
        const SignalMap& parent_signals;
        const std::string& parent_path;
        const std::string& child_path;
        const Binding* external_binding { };
    };

    // The objects made for a child's ports before the child's occurrence
    // exists (gate BE H5).
    // The names an interface port gives the members of its bound interface
    // instance (gate BE H5). A name that mirrors a member's name in the
    // instance carries the occurrence owning that name there; a modport
    // expression port (IEEE 1800-2023 25.5.4) is a name of the port itself.
    struct ForwardedInterfaceName {
        std::string name;
        std::optional<OccurrenceId> source_owner;
        bool expression_port { };
    };
    struct ForwardedInterfaceNames {
        semantic::DeclarationId formal;
        std::vector<std::int64_t> indices;
        std::string segment;
        std::optional<OccurrenceId> instance;
        std::vector<ForwardedInterfaceName> names;
    };
    // The occurrence owning the name `name` of an object whose storage
    // owner table is `owners`: its alias owner when the name is another name
    // of the storage, else the storage's owner (gate BE H5).
    [[nodiscard]] std::optional<OccurrenceId> name_owner(
        const std::string& name, const std::vector<OccurrenceId>& owners,
        std::size_t object) const;
    struct MadePortObjects {
        std::vector<SignalId> signals;
        std::vector<StringObjectId> strings;
        std::vector<ContainerObjectId> containers;
        std::vector<ForwardedInterfaceNames> interface_names;
    };
    // Collects the names forward_compiled_systemverilog_interface_port
    // gives while it is set (gate BE H5).
    ForwardedInterfaceNames* forwarded_interface_names_ { };
    // The scope of the bound interface instance's occurrence `member` seen
    // through the interface port scope `port` of `instance` (gate BE H5).
    std::optional<OccurrenceId> interface_port_view_scope(OccurrenceId port,
        OccurrenceId instance, std::optional<OccurrenceId> member);
    // Records `owner` for each of `made` (gate BE H5).
    void record_made_port_owners(
        const MadePortObjects& made, std::optional<OccurrenceId> owner);

    struct CompiledVhdlSystemVerilogPortMappingResult {
        enum class Status {
            fatal,
            ready,
        };

        Status status { Status::fatal };
        SignalMap signal_aliases;
        StringMap string_aliases;
        ContainerMap container_aliases;
        // The objects made for the child's ports, owned by the child's
        // occurrence once it is made (gate BE H5).
        std::vector<SignalId> made_signals;
        // The processes made for the ports (gate BE H5).
        std::vector<ProcessId> made_processes;
        std::vector<ContainerObjectId> made_containers;
    };

    // Port associations are consumed in binding order. Actual materialization
    // may append DesignIR state before a later binding fails, matching the
    // caller's existing partial-write behavior.
    // One port model (gate BE R4 V28): the port map of a component
    // instantiation statement and the port map of a block header bind their
    // formals by these same rules (IEEE 1076-2019 6.5.6.3, 6.5.7.1, 11.2).
    struct CompiledVhdlPortAssociationContext {
        const semantic::vhdl::Unit& architecture;
        // The instantiation statement; none for a block header.
        const semantic::vhdl::Instance* record { };
        // The instance's or the block's label, for messages.
        std::string_view label;
        const semantic::SpecializedHirAssociationResult& port_bindings;
        const semantic::SpecializedHirUnit& working_specialization;
        // With the component's generics, where an actual reads them.
        const semantic::SpecializedHirUnit* component_specialization { };
        std::optional<semantic::SpecializedHirUnit>&
            child_interface_specialization;
        const std::unordered_set<std::uint32_t>&
            component_defaulted_port_formals;
        const std::string& child_path;
        std::string_view working_path;
        const SignalMap& working_signals;
        const ReadOnlySignalSet& working_read_only_signals;
        StringMap& string_objects;
        ReadOnlyStringSet& read_only_strings;
        ContainerMap& container_objects;
        ReadOnlyContainerSet& read_only_containers;
        // The processes of the specialization the adapters join.
        std::vector<ProcessId>& specialization_processes;
        std::size_t& concurrent_order;
        SignalMap& child_aliases;
        // The signals the component's local ports denote when the instance
        // is bound with a port map (compiled_vhdl_component_port_signals).
        const VhdlDeclarationSignals* component_port_signals { };
        // The occurrence of the scope that holds the instance (Block H1).
        std::optional<OccurrenceId> parent_occurrence { };
        // The occurrence whose formals these are: the instance's, or the
        // block's (gate BE H5).
        std::optional<OccurrenceId> child_occurrence { };
    };

    // The formal conversions of a binding indication's port map
    // (`f(s) => d`, IEEE 1076-2019 6.5.7.1) of one component instance,
    // lowered once the bound design entity's ports exist.
    struct CompiledVhdlBindingConversionContext {
        const semantic::vhdl::Instance& record;
        std::span<const semantic::vhdl::Association* const> conversions;
        const VhdlDeclarationSignals& component_port_signals;
        const std::string& child_path;
        std::string_view working_path;
        // The occurrence of `working_path` (gate BE H5).
        std::optional<OccurrenceId> working_occurrence;
        const semantic::vhdl::Unit& architecture;
        const semantic::SpecializedHirUnit& working_specialization;
        const SignalMap& working_signals;
        const ReadOnlySignalSet& working_read_only_signals;
        StringMap& string_objects;
        ReadOnlyStringSet& read_only_strings;
        ContainerMap& container_objects;
        ReadOnlyContainerSet& read_only_containers;
        std::size_t specialization_id { };
    };
    bool lower_compiled_vhdl_binding_formal_conversions(
        CompiledVhdlBindingConversionContext context);
    // The formal conversions `f(s) => d` of an instance's own port map
    // (`context.conversions`; IEEE 1076-2019 6.5.7.1), lowered once the
    // instance exists: the port `s` of the instantiated entity keeps its own
    // signal (for a component instance, the entity port `selected_rule`'s
    // binding map or the default binding, 7.3.3, associates with the local
    // `s`), and drives `d` with `f(s)`; an inout port's effective value is
    // its actual's (14.7.3.3).
    bool lower_compiled_vhdl_instance_formal_conversions(
        CompiledVhdlBindingConversionContext context,
        const semantic::vhdl::ComponentConfiguration* selected_rule,
        const semantic::vhdl::Unit* target_entity);
    // The elements of the formal conversions `conversions` of one port map,
    // lowered with `lowerer`, whose signals bind each converted port: each
    // element drives its actual, an inout port's effective value first.
    // `label` names the instance or block in diagnostics.
    bool lower_compiled_vhdl_port_map_conversions(Lowerer& lowerer,
        const semantic::SpecializedHirUnit& specialization,
        std::span<const semantic::vhdl::Association* const> conversions,
        std::string_view path, const semantic::vhdl::Unit& owner,
        std::string_view label, semantic::SourceSpanId source);

    struct CompiledVhdlPortActual {
        SignalId signal { };
        std::optional<std::string> hir_type_identity;
        std::optional<PackedTypeMetadata> hir_type;
        std::optional<semantic::vhdl::SubtypeIndication> hir_subtype;
        std::optional<semantic::DeclarationId> hir_declaration;
        std::optional<semantic::ScopeId> hir_scope;
    };

    struct CompiledVhdlGenericActualResult {
        enum class Status {
            ready,
            invalid,
            fatal,
        };

        Status status { Status::ready };
        std::vector<semantic::SpecializedHirActualIdentity> actuals;
    };

    // Inputs borrow from one port-binding iteration. The fallback HIR type
    // view is the only mutable output used by the caller's later inference
    // and mode-view processing.
    struct CompiledVhdlPortCompatibilityContext {
        const semantic::vhdl::Declaration& formal_declaration;
        SignalId actual_signal { };
        std::optional<PackedTypeMetadata>& actual_hir_type;
        const std::optional<semantic::vhdl::SubtypeIndication>&
            actual_hir_subtype;
        const std::optional<semantic::DeclarationId>&
            actual_hir_declaration;
        const std::optional<semantic::ScopeId>& actual_hir_scope;
        const semantic::CompiledExpressionView* expression { };
        frontend::PortDirection direction;
        const std::string& child_path;
        const std::optional<semantic::SpecializedHirUnit>&
            child_interface_specialization;
        semantic::SourceSpanId binding_source;
        // A block header's port (one port model, gate BE R4 V28): a
        // mismatch is reported as the block's (FSIM-ELAB-VHBLOCK-003).
        bool block_port { };
    };

    struct VhdlHirMaterialization {
        const semantic::vhdl::GenerateRegion* region { };
        semantic::SpecializedHirUnit specialization;
        std::string path;
        SignalMap signals;
        ReadOnlySignalSet read_only_signals;
        std::unordered_set<std::string> declared_signal_names;
        // The processes the block's port map made (its ports' actual
        // adapters, one-port model: gate BE R4 V28), joined to the unit's
        // specialization with the region's own processes.
        std::vector<ProcessId> port_processes;
        std::string generate_relative_discriminator;
        // Declaration identities from all enclosing generated regions and
        // this region, retained so descendant processes can bind local reads.
        std::vector<semantic::DeclarationId> signal_declarations;
        // The elaborated occurrence this block is (Block H1).
        std::optional<OccurrenceId> occurrence { };
    };

    struct VhdlGeneratedBlockMaterializationContext {
        const semantic::vhdl::GenerateRegion& region;
        const std::string& occurrence_path;
        const std::string& root_path;
        semantic::SpecializedHirUnit working_specialization;
        const std::vector<semantic::SpecializedHirActualIdentity>&
            block_actuals;
        const semantic::SpecializedHirAssociationResult& block_bindings;
        const SignalMap* parent_signals { };
        const ReadOnlySignalSet* parent_read_only_signals { };
        const semantic::vhdl::Unit& architecture;
        ContainerMap& container_objects;
        std::vector<std::pair<std::string, std::string>>&
            vhdl_port_shape_identities;
        std::vector<VhdlHirMaterialization>& generated_materializations;
        std::span<const semantic::DeclarationId>
            ancestor_signal_declarations;
        std::optional<OccurrenceId> occurrence { };
        // The enclosing region's occurrence, where the port map's actuals
        // are evaluated (IEEE 1076-2019 11.2).
        std::optional<OccurrenceId> parent_occurrence { };
        StringMap& string_objects;
        ReadOnlyStringSet& read_only_strings;
        ReadOnlyContainerSet& read_only_containers;
    };

    enum class CompiledVhdlGeneratedOccurrenceStatus {
        skipped,
        materialized,
        failed,
    };

    // Borrowed inputs are consumed synchronously. Parent map pointers are
    // read before the materializer appends to generated_materializations.
    struct CompiledVhdlGeneratedOccurrenceContext {
        const semantic::SpecializedVhdlGenerateOccurrence& occurrence;
        const std::string& root_path;
        const semantic::SpecializedHirUnit& root_specialization;
        const SignalMap& root_signals;
        const ReadOnlySignalSet& root_read_only_signals;
        const semantic::vhdl::Unit& architecture;
        ContainerMap& container_objects;
        std::vector<std::pair<std::string, std::string>>&
            vhdl_port_shape_identities;
        std::vector<VhdlHirMaterialization>& generated_materializations;
        // The materialization of each materialized occurrence, by the
        // occurrence's position in the specializer's result (Block H1).
        std::unordered_map<std::size_t, std::size_t>& materialized_positions;
        std::size_t position { };
        StringMap& string_objects;
        ReadOnlyStringSet& read_only_strings;
        ReadOnlyContainerSet& read_only_containers;
    };

    // Entries borrow their specialization, binding maps, and path from the
    // enclosing architecture/generated materializations. They are consumed
    // synchronously before those owners leave scope or are mutated.
    struct CompiledVhdlInstanceMaterialization {
        semantic::CompiledInstanceView instance;
        const semantic::SpecializedHirUnit* specialization { };
        const SignalMap* signals { };
        const ReadOnlySignalSet* read_only_signals { };
        std::string_view path;
        bool generated { };
        // The occurrence of the scope that holds the instance (Block H1).
        std::optional<OccurrenceId> scope_occurrence { };
    };

    struct CompiledSystemVerilogInstantiationContext {
        semantic::CompiledUnitView unit;
        std::string path;
        std::vector<semantic::SpecializedHirActualIdentity> actuals;
        SignalMap port_aliases;
        StringMap string_port_aliases;
        ContainerMap container_port_aliases;
        std::optional<semantic::InstanceId> source_instance;
        std::optional<semantic::SpecializedHirUnit>
            prepared_specialization;
        // Borrowed parent-unit specializations let a type actual retain the
        // parameter context that owns a referenced typedef's member ranges.
        std::vector<const semantic::SpecializedHirUnit*>
            type_owner_contexts;
        // The overrides and defparams that set the instance's parameters
        // (SpecializationInfo::vpi_param_assigns).
        std::vector<ElaboratedParamAssign> param_assigns;
        // The scope of the parent SystemVerilog instance that holds the
        // instantiation (its path or a generate block's); empty for a
        // top-level instance or one a VHDL or SystemC parent holds.
        std::string instantiating_scope;
        // An element of an array of instances (IEEE 1800-2023 23.3.2).
        bool array_element { };
        // A top-level instance (IEEE 1800-2023 23.3.1).
        bool top_level { };
        // The occurrence of the scope that holds the instantiation (Block
        // H1), and the element's indices of an array of instances.
        std::optional<OccurrenceId> parent_occurrence { };
        std::vector<std::int64_t> occurrence_indices { };
        // The SystemC module the instance stands for nests in (gate BE H5).
        std::optional<OccurrenceId> enclosing_occurrence { };
        // The processes made for its ports before its occurrence existed:
        // they belong to that occurrence (gate BE H5).
        std::vector<ProcessId> port_processes { };
    };

    struct CompiledSystemVerilogParameterDiagnostic {
        std::string code;
        std::string message;
        semantic::SourceSpanId source;
    };

    struct CompiledSystemVerilogParameterResult {
        enum class Status {
            ready,
            fatal,
        };

        Status status { Status::ready };
        std::vector<semantic::SpecializedHirActualIdentity> actuals;
        std::vector<CompiledSystemVerilogParameterDiagnostic> diagnostics;
        // The overrides and defparams that set the child's parameters
        // (IEEE 1800-2023 37.28), for SpecializationInfo::vpi_param_assigns.
        std::vector<ElaboratedParamAssign> param_assigns;
    };

    struct CompiledSystemVerilogInterfaceDiagnostic {
        std::string code;
        std::string message;
        semantic::SourceSpanId source;
    };

    struct CompiledSystemVerilogBoundInstance {
        semantic::CompiledInstanceView instance;
        bool systemverilog_2023_bound { };
    };

    struct CompiledSystemVerilogBindDiagnostic {
        std::string code;
        std::string message;
        semantic::SourceSpanId source;
    };

    struct CompiledSystemVerilogBindCollectionResult {
        std::vector<CompiledSystemVerilogBoundInstance> instances;
        std::optional<CompiledSystemVerilogBindDiagnostic> diagnostic;
    };

    // These entries borrow compiled instance views, specializations,
    // signal/object maps, and path strings. The caller keeps those owners
    // alive and unchanged through synchronous dispatch.
    struct CompiledSystemVerilogInstanceMaterialization {
        semantic::CompiledInstanceView instance;
        const semantic::SpecializedHirUnit* specialization { };
        const SignalMap* signals { };
        const ReadOnlySignalSet* read_only_signals { };
        const StringMap* string_objects { };
        const ReadOnlyStringSet* read_only_strings { };
        const ContainerMap* container_objects { };
        const ReadOnlyContainerSet* read_only_containers { };
        std::string_view path;
        bool generated { };
        bool bound { };
        bool systemverilog_2023_bound { };
        std::optional<std::int64_t> array_index;
        // The indices of a multidimensional instance array's leading
        // dimensions, outermost first.
        std::vector<std::int64_t> outer_array_indices { };
        // Parent specializations are borrowed through synchronous child
        // instantiation and are matched to type declarations by owner unit.
        std::vector<const semantic::SpecializedHirUnit*>
            type_owner_contexts;
        // The occurrence of the scope that holds the instance (Block H1).
        std::optional<OccurrenceId> scope_occurrence { };
    };

    struct CompiledSystemVerilogInstanceWorklistResult {
        std::vector<CompiledSystemVerilogInstanceMaterialization> instances;
        std::optional<CompiledSystemVerilogBindDiagnostic> diagnostic;
    };

    struct CompiledSystemVerilogInstanceDispatchContext {
        const semantic::sv::Unit& unit;
        const semantic::CompiledInstanceView& instance;
        const semantic::sv::Instance& record;
        const semantic::SpecializedHirUnit& working_specialization;
        const std::string& child_path;
        std::string_view working_path;
        std::optional<std::int64_t> array_index;
        bool bound { };
        bool systemverilog_2023_bound { };
        const SignalMap& working_signals;
        const ReadOnlySignalSet& working_read_only_signals;
        const StringMap& working_strings;
        const ReadOnlyStringSet& working_read_only_strings;
        const ContainerMap& working_containers;
        const ReadOnlyContainerSet& working_read_only_containers;
        const Binding* external_binding { };
        // The instantiating occurrence (gate BE H5).
        std::optional<OccurrenceId> scope_occurrence { };
    };

    struct CompiledSystemVerilogInstanceDispatchResult {
        enum class Status {
            fatal,
            handled,
            selected_target,
        };

        Status status { Status::fatal };
        std::optional<semantic::CompiledUnitView> child;
        // Borrowed from compiled_; it remains valid throughout hierarchy build.
        const semantic::sv::Unit* nested_configuration { };
        std::optional<semantic::InstanceId> source_instance;
    };

    struct CompiledSystemVerilogVhdlChildContext {
        const std::optional<semantic::CompiledUnitView>& child;
        const semantic::CompiledInstanceView& instance;
        const semantic::sv::Instance& record;
        std::optional<semantic::InstanceId> source_instance;
        const std::string& child_path;
        std::string_view working_path;
        const semantic::SpecializedHirUnit& working_specialization;
        const SignalMap& working_signals;
        const Binding* external_binding { };
        // An expression actual of an input port lowers to an implicit
        // continuous assignment in the parent (IEEE 1800-2023 23.3.3).
        const semantic::sv::Unit& unit;
        const ReadOnlySignalSet& working_read_only_signals;
        const StringMap& working_strings;
        const ReadOnlyStringSet& working_read_only_strings;
        const ContainerMap& working_containers;
        const ReadOnlyContainerSet& working_read_only_containers;
        frontend::Language source_language;
        std::size_t& concurrent_order;
        std::optional<OccurrenceId> parent_occurrence { };
    };

    using CompiledSystemVerilogSpecializationFactory = std::optional<semantic::SpecializedHirUnit> (*)(
        const semantic::ValidatedCompiledDesign&,
        semantic::UnitId,
        std::vector<semantic::SpecializedHirActualIdentity>&);

    // Borrowed only during synchronous child-port binding. The caller owns
    // every referenced specialization, binding map, and alias output.
    struct CompiledSystemVerilogPortBindingContext {
        const semantic::sv::Unit& unit;
        const semantic::sv::Instance& record;
        const std::optional<semantic::CompiledUnitView>& child;
        const semantic::SpecializedHirUnit& working_specialization;
        const std::optional<semantic::SpecializedHirUnit>&
            child_interface_specialization;
        const semantic::SpecializedHirAssociationResult& port_bindings;
        const std::string& child_path;
        std::string_view working_path;
        const SignalMap& working_signals;
        const ReadOnlySignalSet& working_read_only_signals;
        const StringMap& working_strings;
        const ReadOnlyStringSet& working_read_only_strings;
        const ContainerMap& working_containers;
        const ReadOnlyContainerSet& working_read_only_containers;
        const Binding* external_binding { };
        frontend::Language source_language;
        std::size_t& concurrent_order;
        CompiledSystemVerilogSpecializationFactory specialize_interface;
        SignalMap& child_aliases;
        StringMap& child_string_aliases;
        ContainerMap& child_container_aliases;
        std::vector<ProcessId>& child_boundary_processes;
        bool& child_ports_valid;
        // The position (left to right) and count of an instance-array
        // occurrence, whose wide actuals are sliced (23.3.3.5).
        std::optional<std::pair<std::size_t, std::size_t>> array_position { };
        // The child occurrence's key (gate BE H3): its interface ports are
        // recorded by it.
        std::optional<OccurrenceChildKey> child_key { };
        // Package and `$unit` objects named by actuals (26.3), materialized
        // on first use like the instance's own processes do.
        std::function<std::optional<SignalId>(semantic::DeclarationId)>
            package_signal { };
        std::function<std::optional<ContainerObjectId>(semantic::DeclarationId)>
            package_container { };
        std::function<std::optional<StringObjectId>(semantic::DeclarationId)>
            package_string { };
        // Collects the objects made for the child's ports: the child's
        // occurrence, made when it is instantiated, owns them (gate BE H5).
        MadePortObjects* made_objects { };
    };

    void add_compiled_vhdl_root(
        semantic::CompiledUnitView root,
        std::string path);

    bool instantiate_compiled_vhdl_unit(
        CompiledVhdlInstantiationContext context);
    bool instantiate_compiled_vhdl_unit_in_stack(
        CompiledVhdlInstantiationContext context);

    bool instantiate_compiled_vhdl_child(
        CompiledVhdlChildActivationContext context);

    // One SystemC port association after language-specific normalization:
    // the formal spelling if named, and the actual signal name when the
    // actual is an expression (empty when it does not name a signal).
    struct SystemCPortAssociation {
        std::optional<std::string> formal;
        std::optional<std::string> actual_name;
        // VHDL: the whole object the actual denotes, as analysis stored it.
        std::optional<semantic::DeclarationId> actual_declaration;
        frontend::SourceSpan source;
    };
    // Connects a SystemC instance's ports and instantiates it; VHDL
    // formals use VHDL name matching, VHDL actuals their stored object.
    bool instantiate_systemc_ports(
        const SystemCInstanceDescription& description,
        std::span<const SystemCPortAssociation> associations,
        bool vhdl,
        const SignalMap& working_signals,
        std::string_view working_path,
        const std::string& child_path,
        const Binding* external_binding,
        const frontend::SourceSpan& instance_source,
        std::optional<OccurrenceId> parent_occurrence,
        semantic::InstanceId source_instance,
        std::vector<std::int64_t> indices);
    bool instantiate_compiled_vhdl_systemc_child(
        const semantic::vhdl::Instance& effective_instance,
        const semantic::SpecializedHirUnit& working_specialization,
        const std::string& child_path,
        std::string_view working_path,
        const std::string& selected_systemc_target,
        const Binding* external_binding,
        const SignalMap& working_signals,
        std::optional<OccurrenceId> parent_occurrence);

    CompiledVhdlSystemVerilogParametersResult
    prepare_compiled_vhdl_systemverilog_parameters(
        CompiledVhdlSystemVerilogParametersContext context);

    CompiledVhdlSystemVerilogPortMappingResult
    materialize_compiled_vhdl_systemverilog_port_mappings(
        CompiledVhdlSystemVerilogPortMappingContext context);

    CompiledVhdlChildSelectionResult select_compiled_vhdl_child(
        CompiledVhdlChildSelectionContext context);

    bool materialize_compiled_vhdl_port_associations(
        CompiledVhdlPortAssociationContext context);

    bool materialize_compiled_vhdl_generated_block(
        VhdlGeneratedBlockMaterializationContext context);

    CompiledVhdlGeneratedOccurrenceStatus
    process_compiled_vhdl_generated_occurrence(
        CompiledVhdlGeneratedOccurrenceContext context);

    // The signal bound to the whole VHDL object a name actual denotes: the
    // declaration analysis stored for the name (IEEE 1076-2019 12.3), found
    // by its identity in `signals`. A name of a part of an object (`r.f`)
    // or of no signal has none. A name without a stored declaration is an
    // analysis gap: recorded on the elab-binding trace channel, with no
    // signal (never a lookup by spelling).
    std::optional<SignalId> compiled_vhdl_name_signal(
        const SignalMap& signals,
        const semantic::vhdl::Expression& name,
        std::string_view site) const;

    // All maps, paths, and specialization data are borrowed and consumed
    // synchronously; declaration materialization retains no caller state.
    bool materialize_compiled_vhdl_declaration(
        const semantic::SpecializedHirUnit& working_specialization,
        const std::string& working_path,
        const std::string& root_path,
        SignalMap& working_signals,
        ReadOnlySignalSet& working_read_only_signals,
        std::unordered_set<std::string>& working_declared_signal_names,
        ContainerMap& container_objects,
        std::vector<std::pair<std::string, std::string>>&
            vhdl_port_shape_identities,
        std::string_view standard,
        std::string_view declaring_unit_compatibility_profile,
        const semantic::vhdl::Declaration& declaration,
        // The same unit when this region owns it: a constant whose value is
        // a null array gets the value's index range in its declaration.
        semantic::SpecializedHirUnit* region_unit = nullptr);
    // A report or assertion an elaboration-time evaluation issued (IEEE
    // 1076-2008 10.3, 10.4): its severity, message and place.
    struct VhdlElaborationReport {
        runtime::simir::AssertionSeverity severity {
            runtime::simir::AssertionSeverity::note
        };
        std::string message;
        runtime::simir::SourceLocation source;
        // A failed language check (FSIM-RUN-CHECK, F-K-V174), and whether
        // the report hook already issued the failure (F-K-V177).
        runtime::simir::RunTimeCheck check { runtime::simir::RunTimeCheck::none };
        bool reported { };
        // The failed check converts the evaluated value into its
        // destination's subtype (10.6.2.1, 14.4.2.5).
        bool value_conversion { };
    };
    // The reports of one evaluation in order; `failure` is the assertion
    // of severity failure that ended it, as the run-time diagnostic
    // (FSIM-RUN-ASSERT-0001) words it.
    struct VhdlElaborationReports {
        std::vector<VhdlElaborationReport> reports;
        std::optional<VhdlElaborationReport> failure;
    };
    // The value of `expression` computed by running it at elaboration, as
    // the initial value of `destination`; nullopt when it cannot run.
    // Runs `process`, a one-shot program lowered against the design's
    // signals, in `interpreter` with the objects elaborated so far, and keeps
    // the shared-variable state it leaves. Returns the interpreter's id of
    // design signal `result`. With `value`, stores there the value the run
    // leaves in `result`, taken from an earlier run of the same program on
    // the same values when there is one, in which case nothing runs.
    // `reports` holds the reports the interpreter's report hook issues in
    // this run; a value taken from an earlier run adds that run's reports.
    std::optional<SignalId> run_compiled_vhdl_elaboration_program(
        runtime::simir::Interpreter& interpreter,
        runtime::simir::Process process,
        std::optional<SignalId> result,
        std::optional<PackedLogic4>* value = nullptr,
        VhdlElaborationReports* reports = nullptr);
    // A guarded bus's value with no connected driver (IEEE 1076-2019
    // 14.7.3.2): one run of `program`, the signal's resolver program for
    // a null array, whose halt leaves the value in register `output`. The
    // resolution function is pure, so the value is a constant. nullopt
    // when the program cannot run at elaboration.
    std::optional<PackedLogic4> evaluate_vhdl_resolver_null_value(
        SignalId signal, runtime::simir::Process program, RegisterId output);
    // Keeps the shared-variable state an elaboration-time evaluation left;
    // `images` gives the interpreter's ids of the design signals it holds,
    // all of them under their own ids when null.
    void keep_compiled_vhdl_elaboration_state(
        const runtime::simir::Interpreter& interpreter,
        const std::map<SignalId, SignalId>* images);
    // Issues the reports of an evaluation as the same assertions at run
    // time report them (the lead's decision 11-27): note and warning as
    // messages, error and failure as diagnostics that stop elaboration.
    // Whether one did.
    bool issue_compiled_vhdl_elaboration_reports(
        const VhdlElaborationReports& reports);
    // The reports of an evaluation whose value a declaration's elaboration
    // uses (`value_used`) are issued; those of a value not used are not (it
    // is computed another way, which reports then), unless one stops
    // elaboration (a failure, or a report of severity error). Whether one
    // did (F-K-V183).
    bool issue_compiled_vhdl_value_reports(
        const VhdlElaborationReports& reports, bool value_used);
    // The initial value of `declaration`, an array object of a constrained
    // length `width` bits, evaluated at elaboration into `value` or failing
    // its conversion's length check (`reports`), whose length differs from
    // the object's: FSIM-ELAB-VHINIT-002 (IEEE 1076-2008 14.4.2.5, 6.4.2.x).
    // Whether it was reported.
    bool issue_vhdl_initial_value_length(
        const VhdlElaborationReports& reports,
        const std::optional<PackedLogic4>& value, std::size_t width,
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& declaration);
    // With `reports`, the reports the run issued are kept there, and an
    // assertion of severity failure that ends the run too (the value is
    // then nullopt); without, they are dropped.
    // With `result`, the expression is a call whose result has the bounds of
    // the value it returns (4.2.1): the run stores that value in the
    // container object `result` names, it is returned in `result`, and
    // `destination` is unused.
    struct VhdlElaborationResult {
        ContainerObjectId object { };
        runtime::simir::ContainerValue value;
    };
    std::optional<PackedLogic4> evaluate_compiled_vhdl_value(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId expression,
        SignalId destination,
        const std::optional<semantic::vhdl::SubtypeIndication>& subtype,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        VhdlElaborationReports* reports = nullptr,
        VhdlElaborationResult* result = nullptr);
    // The read-only signal holding the value elaboration gave `declaration`,
    // a composite generic of the instance at `path` whose actual is held by
    // its value (IEEE 1076-2019 14.4.2.1), made on its first use.
    std::optional<SignalId> compiled_vhdl_held_generic_signal(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& declaration,
        const semantic::SpecializedHirActualIdentity& actual,
        const semantic::vhdl::SubtypeIndication& subtype,
        const std::string& path,
        std::optional<OccurrenceId> owner,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    // Makes a held generic readable in `signals`, for an evaluation in the
    // generic's scope, and returns its signal; a generic held in another way
    // is left as it is.
    std::optional<SignalId> publish_compiled_vhdl_held_generic(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId id,
        const std::string& path,
        std::optional<OccurrenceId> owner,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    // What the expressions of a component declaration and of a binding
    // indication read: the enclosing region and the component's generics.
    struct CompiledVhdlComponentScope {
        semantic::SpecializedHirUnit specialization;
        SignalMap signals;
        ReadOnlySignalSet read_only_signals;
    };
    // Elaborates the generic clause of the component `record` instantiates
    // (IEEE 1076-2019 14.5.4) in the enclosing region `scope` holds, which
    // then reads its generics as well. False after a report.
    bool elaborate_compiled_vhdl_component_generics(
        const semantic::vhdl::Instance& record,
        const semantic::vhdl::Declaration& component,
        const std::string& child_path,
        std::string_view parent_path,
        ContainerMap& container_objects,
        VhdlActualValues& values,
        CompiledVhdlComponentScope& scope);
    // The default of a port of the instance at `path`, evaluated while its
    // parent, whose objects `signals` holds, is elaborated. The generic
    // clause is elaborated before the port clause (IEEE 1076-2019 14.3.2):
    // the default reads the instance's generics.
    std::optional<PackedLogic4> evaluate_compiled_vhdl_port_default(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId expression,
        SignalId destination,
        const std::optional<semantic::vhdl::SubtypeIndication>& subtype,
        const std::string& path,
        std::optional<OccurrenceId> owner,
        const SignalMap& signals,
        const ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        VhdlElaborationReports& reports);
    // An INTEGER-valued expression (an index bound) folded, or else run at
    // elaboration in a scratch signal of `width` bits.
    std::optional<std::int64_t> evaluate_compiled_vhdl_integer(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId expression,
        std::size_t width,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        frontend::ValueDomain domain = frontend::ValueDomain::Integer,
        VhdlElaborationReports* reports = nullptr);
    // Whether a range descends (IEEE 1076-2008 5.2.1): by the declarations,
    // else by its prefix's 'ASCENDING run at elaboration (16.2.3), as for a
    // constant that takes its range from its value. Asked while the range
    // still has its bounds' expressions.
    std::optional<bool> evaluate_compiled_vhdl_descending(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::RangeConstraint& range,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    // The value a call of a function whose result subtype is an
    // unconstrained one-dimensional array returns, and its index range, the
    // call run once, at elaboration (IEEE 1076-2008 4.2.1, 14.4.2.5), and
    // its reports issued; nullopt when it cannot be run then.
    std::optional<
        std::pair<semantic::vhdl::RangeConstraint, PackedLogic4>>
    evaluate_compiled_vhdl_call_result(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId call,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    // A subtype whose index bounds do not fold (a bound written from a call
    // result, `1 to f(x)'length`) with those bounds run at elaboration
    // (IEEE 1076-2008 14.4.2.1); nullopt when one cannot be run then.
    std::optional<semantic::vhdl::SubtypeIndication>
    evaluate_compiled_vhdl_residual_bounds(
        const semantic::SpecializedHirUnit& specialization,
        semantic::vhdl::SubtypeIndication subtype,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    // A composite VHDL constant whose elements are not single logic values,
    // materialized as a read-only signal named `name` holding its static
    // value; nullopt when the constant keeps the folding paths.
    std::optional<SignalId> add_compiled_vhdl_constant_signal(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& declaration,
        const std::string& name,
        // The occurrence that owns the new signal (gate BE H5).
        std::optional<OccurrenceId> owner);
    // A scalar VHDL constant or generic with a static value, materialized
    // as a read-only signal found only by its hierarchy path `name`, for the
    // external names of another block (IEEE 1076-2008 8.7); nullopt when
    // the design has no external names or the value does not fold. `value`
    // is a generic's actual, else the declaration's initializer is used.
    std::optional<SignalId> add_compiled_vhdl_external_constant_signal(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& declaration,
        const std::string& name,
        // The occurrence that owns the new signal (gate BE H5).
        std::optional<OccurrenceId> owner,
        std::optional<semantic::ExpressionId> value = std::nullopt);
    // The constant signals made for VHDL constant declarations, by owner
    // occurrence and declaration (gate BE H6): what a second elaboration of
    // the same declaration finds, never by its path name. `name` only
    // verifies the key.
    std::map<std::pair<std::uint64_t, std::uint64_t>, SignalId>
        vhdl_constant_signals_;
    [[nodiscard]] static std::pair<std::uint64_t, std::uint64_t>
    vhdl_constant_signal_key(const std::optional<OccurrenceId> owner,
        const semantic::vhdl::Declaration& declaration) noexcept
    {
        return { owner ? static_cast<std::uint64_t>(owner->value())
                       : ~std::uint64_t { },
            static_cast<std::uint64_t>(declaration.id.value()) };
    }
    [[nodiscard]] bool vhdl_constant_signal_made(
        std::optional<OccurrenceId> owner,
        const semantic::vhdl::Declaration& declaration,
        const std::string& name) const;
    void note_vhdl_constant_signal(std::optional<OccurrenceId> owner,
        const semantic::vhdl::Declaration& declaration, SignalId signal);
    // A scalar INTEGER or BOOLEAN constant whose initializer is computed
    // (not a literal), materialized as a read-only signal found only by its
    // hierarchy path `name` so a foreign interface can read its elaborated
    // value (IEEE 1076-2019 14.4.2.1, 19.4.3); nullopt when the value does
    // not evaluate. `reported` is set when the evaluation issued reports
    // (its call ran once, at elaboration): reads then use this value rather
    // than folding the initializer again (F-K-V183).
    std::optional<SignalId> add_compiled_vhdl_elaborated_scalar_constant_signal(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& declaration,
        const std::string& name,
        // The occurrence that owns the new signal (gate BE H5).
        std::optional<OccurrenceId> owner,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        bool& reported);
    // A composite constant of an architecture or block whose value does not
    // fold, computed when its declaration is elaborated into a read-only
    // signal whose subtype the value completes (IEEE 1076-2008 14.4.2.1,
    // 5.3.2.2); nullopt keeps the run-time paths.
    std::optional<SignalId> add_compiled_vhdl_evaluated_constant_signal(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& declaration,
        const std::string& name,
        // The occurrence that owns the new signal (gate BE H5).
        std::optional<OccurrenceId> owner,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        // Set, with no signal made, to the subtype a null value gives.
        std::optional<semantic::vhdl::SubtypeIndication>* null_subtype = nullptr);
    // A read-only signal named `name` of the constrained composite
    // `subtype` holding `known`, or else `expression` evaluated at
    // elaboration. It is not registered by name.
    std::optional<SignalId> add_compiled_vhdl_composite_value_signal(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId scope,
        semantic::SourceSpanId source,
        const std::string& name,
        // The occurrence that owns the new signal (gate BE H5).
        std::optional<OccurrenceId> owner,
        const std::optional<PackedLogic4>& known,
        std::optional<semantic::ExpressionId> expression,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        // The declaration whose initial value `expression` is.
        const semantic::vhdl::Declaration* initialized = nullptr);
    // A composite generic actual evaluated in the parent region once it is
    // elaborated (IEEE 1076-2008 14.4.2.1), as bits of `subtype`.
    std::optional<PackedLogic4> evaluate_compiled_vhdl_composite_actual(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId expression,
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId scope,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    /// Whether a STRING initial value folds as text and its index range is
    /// static: no evaluation is needed to have both.
    bool vhdl_text_range_static(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId value,
        const semantic::vhdl::SubtypeIndication& declared,
        semantic::ScopeId scope,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    /// The subtype an object of `declared`, whose index range is open, takes
    /// from its initial value (IEEE 1076-2008 5.3.2.2, 6.5.6.2): the static
    /// range of that value, or else the range it has when it is evaluated,
    /// with the value that run gave.
    [[nodiscard]] std::optional<std::pair<semantic::vhdl::SubtypeIndication,
        std::optional<PackedLogic4>>>
    compiled_vhdl_open_object(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId initializer,
        const semantic::vhdl::SubtypeIndication& declared,
        semantic::ScopeId scope,
        const std::string& path,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    // The declared subtype of an object completed by the shape of its
    // initial value; nullopt when that shape is not known.
    std::optional<semantic::vhdl::SubtypeIndication>
    compiled_vhdl_initialized_object_subtype(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId initializer,
        const semantic::vhdl::SubtypeIndication& declared,
        semantic::ScopeId scope,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects);
    // A non-generic package constant materialized once for the design.
    std::optional<SignalId> compiled_vhdl_package_constant_signal(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId declaration);
    // Shared variables and signals of non-generic packages are design-global
    // objects (IEEE 1076-2008 4.7): each is materialized once and bound by
    // name in every VHDL instance's signal and container maps.
    bool bind_compiled_vhdl_package_objects(
        const semantic::SpecializedHirUnit& specialization,
        SignalMap& signals,
        ContainerMap& container_objects);
    // The package object `id` materialized (once, on its first use: an
    // initial value may read another package's object, IEEE 1076-2008 14.2,
    // 14.4.2.5); null when it failed or is being materialized.
    struct PackageObjectBindings;
    const PackageObjectBindings* materialize_compiled_vhdl_package_object(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId id);
    // The protected anchor of a package shared variable `id` of a protected
    // type, materialized on its first use; nullopt for any other object.
    std::optional<ContainerObjectId> compiled_vhdl_package_protected_object(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId id);
    // The copies of the package instantiations declared directly in a block
    // or generate region (`declarations`): their objects are the region's
    // own, named below `path`, bound by the copy declaration. Those of a
    // design unit's instantiations are materialized with its declarations.
    bool materialize_compiled_vhdl_region_package_copies(
        const semantic::SpecializedHirUnit& specialization,
        const std::string& path,
        std::span<const semantic::DeclarationId> declarations,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        std::string_view standard,
        std::string_view compatibility_profile);

    // A declaration of the generic-mapped package copies (IEEE 1076-2019
    // 4.9) of `instances` (outermost first), declared in the region at
    // `path`: its objects are that instance's own, named below
    // `path.<instance>...` and bound by the copy declaration
    // (vhdl_package_object_key(declaration.id, name)), since every instance
    // of the template declares the same names.
    bool materialize_compiled_vhdl_instance_copy_declaration(
        const semantic::SpecializedHirUnit& specialization,
        const std::string& path,
        std::span<const semantic::vhdl::Declaration* const> instances,
        SignalMap& signals,
        ReadOnlySignalSet& read_only_signals,
        ContainerMap& container_objects,
        std::string_view standard,
        std::string_view compatibility_profile,
        const semantic::vhdl::Declaration& declaration);

    // Expression and path inputs borrow from the active binding worklist and
    // compiled HIR. They are consumed synchronously; returned metadata owns
    // its values while its IDs still refer to builder/compiled state.
    std::optional<CompiledVhdlPortActual>
    materialize_compiled_vhdl_port_actual(
        const semantic::SpecializedHirAssociationBinding& binding,
        const semantic::CompiledExpressionView* expression,
        const semantic::vhdl::Declaration& formal_declaration,
        const semantic::SpecializedHirUnit& port_actual_specialization,
        const semantic::SpecializedHirUnit& child_interface_specialization,
        frontend::PortDirection direction,
        const std::string& child_path,
        std::string_view working_path,
        const semantic::vhdl::Unit& architecture,
        const std::unordered_set<std::uint32_t>&
            component_defaulted_port_formals,
        const SignalMap& working_signals,
        const ReadOnlySignalSet& working_read_only_signals,
        StringMap& string_objects,
        ReadOnlyStringSet& read_only_strings,
        ContainerMap& container_objects,
        ReadOnlyContainerSet& read_only_containers,
        // The processes of the specialization the adapters belong to.
        std::vector<ProcessId>& specialization_processes,
        std::size_t& concurrent_order,
        const VhdlDeclarationSignals* component_port_signals,
        // The kind of the implicit signal of an expression actual:
        // `actual_adapter`, or `local_signal` for a local port of the
        // implied block of a bound component instance.
        support::GeneratedObjectOrigin implicit_signal_origin,
        // The child occurrence that owns the implicit signal (gate BE H5).
        std::optional<OccurrenceId> owner,
        // The occurrence of `working_path` (gate BE H5).
        std::optional<OccurrenceId> working_occurrence);

    // The component declaration the component name `target` of a component
    // instantiation denotes, as name analysis stored it (IEEE 1076-2019
    // 11.7.1, 12.3, 12.4; gate BD2 K3): one, or none when the name denotes
    // no component declaration. The pointer borrows from compiled HIR.
    std::vector<const semantic::vhdl::Declaration*>
    collect_visible_compiled_vhdl_components(
        const semantic::vhdl::Name& target) const;

    std::vector<CompiledVhdlInstanceMaterialization>
    collect_compiled_vhdl_instance_worklist(
        const semantic::vhdl::Unit& architecture,
        const semantic::SpecializedHirUnit& specialization,
        const SignalMap& signals,
        const ReadOnlySignalSet& read_only_signals,
        std::string_view path,
        const std::vector<VhdlHirMaterialization>& generated_materializations,
        std::optional<OccurrenceId> occurrence = std::nullopt);

    // A foreign architecture's instance gets one placeholder process whose
    // driver regions cover its signals and its out, inout and buffer ports
    // (IEEE 1076-2019 14.5.1, 20.4). The VHPI program that implements the
    // model drives them through the drivers it creates, so the signals stay
    // host-driven.
    void append_vhdl_foreign_architecture_process(
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture,
        const semantic::SpecializedHirUnit& specialized,
        const SignalMap& signals,
        std::string_view path,
        SpecializationInfo& specialization,
        std::optional<OccurrenceId> owner);

    bool lower_compiled_vhdl_generated_processes(
        std::vector<VhdlHirMaterialization>& materializations,
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture,
        StringMap& string_objects,
        ReadOnlyStringSet& read_only_strings,
        ContainerMap& container_objects,
        ReadOnlyContainerSet& read_only_containers,
        SpecializationInfo& specialization,
        std::size_t& concurrent_order,
        std::vector<std::size_t>* deferred = nullptr,
        const std::vector<std::size_t>* only = nullptr);

    // With `deferred`, architecture processes that use external names are
    // collected there instead of lowered; with `only`, just those processes
    // are lowered (after the child instances exist, IEEE 1076-2008 8.7,
    // 14.5).
    // Port-association conversions (IEEE 1076-2008 6.5.7.1) become
    // conversion programs of their target signals, run in the same
    // simulation cycle as their sources change. Each returns false when
    // the occurrence is not such a conversion or cannot be lowered so.
    bool lower_compiled_vhdl_formal_conversion(Lowerer& lowerer,
        semantic::ExpressionId target, semantic::ExpressionId value,
        bool effective, std::string_view path,
        const semantic::vhdl::Unit& owner);
    // Installs a lowered conversion of a formal's value as its
    // destination's conversion program: the resolver of an unresolved
    // destination, or one conversion driver (a halted stub) of a resolved
    // destination or of a subelement (`slice`) of either.
    // `process`, `input`, `output` and `sources` are the lowered
    // conversion program (Lowerer::HirVhdlConversionProgram).
    void install_compiled_vhdl_formal_conversion(Process&& process,
        RegisterId input, RegisterId output, std::vector<SignalId>&& sources,
        SignalId destination,
        const std::optional<std::pair<std::uint32_t, std::uint32_t>>& slice,
        bool resolved, const semantic::vhdl::Unit& owner,
        std::optional<OccurrenceId> occurrence);
    // Whether a conversion's destination resolves its sources (IEEE
    // 1076-2008 14.7.3.2): the converted value is then one of them.
    [[nodiscard]] bool vhdl_conversion_destination_resolved(
        SignalId destination);
    // Splits an inout formal that has a resolver program for its effective
    // value: a new mirror signal holds its driving value.
    SignalId add_vhdl_formal_driving_mirror(SignalId formal);
    // Points a process's reads (and `sources`) of split inout formals at
    // their driving values.
    void read_vhdl_formal_driving_values(
        Process& process, std::vector<SignalId>* sources = nullptr);
    // Gives `actual` a check of `range` for the values a port boundary
    // passes (see vhdl_port_check_signals_); false when the check could
    // not be lowered.
    bool install_compiled_vhdl_port_check(Lowerer& lowerer,
        const semantic::SpecializedHirUnit& actual_specialization,
        semantic::ExpressionId actual_expression, SignalId actual,
        const frontend::IntegerRange& range, const std::string& path,
        const std::optional<semantic::vhdl::SubtypeIndication>& context,
        const semantic::vhdl::Unit& owner,
        // The occurrence that owns the check signal (gate BE H5).
        std::optional<OccurrenceId> object_owner);
    bool lower_compiled_vhdl_input_conversion(Lowerer& lowerer,
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId actual, SignalId destination,
        std::string_view path,
        const std::optional<semantic::vhdl::SubtypeIndication>& context,
        const semantic::vhdl::Unit& owner);
    // An unresolved actual written only by output-port adapters takes the
    // formals' values in the same simulation cycle (IEEE 1076-2008
    // 14.7.3.2): its adapters become one composing conversion program. An
    // adapter that copies its formals over the whole of a resolved actual
    // becomes a conversion driver, one source of that actual.
    void compose_vhdl_output_routes();
    // Whether an out or buffer port is read in its design entity (IEEE
    // 1076-2019 14.7.3.3 e): its effective value is its driving value, so it
    // cannot share a resolved actual's signal.
    [[nodiscard]] bool vhdl_output_port_read(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId port);

    // The architecture's processes and concurrent statements that name
    // objects of its child instances through external names (IEEE
    // 1076-2008 8.7); they are lowered once those instances exist.
    // The source spans of the external names written in an architecture,
    // and whether a source span encloses one of them (IEEE 1076-2008 8.7).
    [[nodiscard]] std::vector<const semantic::SourceSpan*>
    compiled_vhdl_external_name_spans(
        const semantic::vhdl::Unit& architecture);
    [[nodiscard]] bool compiled_source_encloses(
        semantic::SourceSpanId outer,
        std::span<const semantic::SourceSpan* const> inner) const;
    struct CompiledVhdlDeferredOccurrences {
        std::vector<semantic::ProcessId> processes;
        std::vector<semantic::StatementId> statements;

        [[nodiscard]] bool empty() const noexcept
        {
            return processes.empty() && statements.empty();
        }
    };
    bool lower_compiled_vhdl_unit_processes(
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture,
        const semantic::SpecializedHirUnit& specialized,
        Lowerer& lowerer,
        std::string_view path,
        SpecializationInfo& specialization,
        std::size_t& concurrent_order,
        CompiledVhdlDeferredOccurrences* deferred = nullptr,
        const CompiledVhdlDeferredOccurrences* only = nullptr);
    // The PSL verification units of the design bound to `entity` (`vunit v
    // (e)`) or to `architecture` of it (`vunit v (e(a))`), in unit order
    // (IEEE 1850-2010 7.2).
    [[nodiscard]] const std::vector<const semantic::vhdl::Unit*>&
    bound_vhdl_verification_units(const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture);

    // A scalar constant whose value folds only at elaboration (`i(n)'length`
    // of a port) is evaluated in `path` and bound into `specialization`.
    bool validate_compiled_vhdl_generated_constants(
        std::span<const semantic::DeclarationId> declarations,
        semantic::SpecializedHirUnit& specialization,
        std::string_view path = { },
        const SignalMap* signals = nullptr,
        const ReadOnlySignalSet* read_only_signals = nullptr,
        const ContainerMap* container_objects = nullptr);

    // The component local port that is the actual of an entity port, by the
    // entity port's declaration.
    using VhdlLocalOfFormal
        = std::unordered_map<std::uint32_t, semantic::DeclarationId>;

    // `binding_formal_conversions` receives the formal conversions of the
    // binding indication's port map, which are no associations of the
    // entity (lower_compiled_vhdl_binding_formal_conversions).
    std::vector<semantic::SourceSpanId>
    prepare_compiled_vhdl_component_associations(
        const semantic::vhdl::Instance& record,
        const semantic::vhdl::ComponentConfiguration* selected_rule,
        const semantic::vhdl::Declaration* component,
        const semantic::vhdl::Unit* target_entity,
        semantic::vhdl::Instance& effective_instance,
        VhdlLocalOfFormal& port_local_of_formal,
        std::vector<const semantic::vhdl::Association*>*
            binding_formal_conversions = nullptr);
    // The local ports of a component instance bound with a port map: the
    // implied block's ports (IEEE 1076-2019 14.5.4).
    struct CompiledVhdlLocalPortContext {
        const semantic::vhdl::Instance& record;
        const semantic::vhdl::Declaration& component;
        const semantic::vhdl::Unit& architecture;
        const semantic::SpecializedHirUnit& working_specialization;
        const std::string& child_path;
        std::string_view working_path;
        const SignalMap& working_signals;
        const ReadOnlySignalSet& working_read_only_signals;
        StringMap& string_objects;
        ReadOnlyStringSet& read_only_strings;
        ContainerMap& container_objects;
        ReadOnlyContainerSet& read_only_containers;
        std::size_t specialization_id { };
        std::size_t& concurrent_order;
        // The component instance's occurrence (gate BE H5).
        std::optional<OccurrenceId> child_occurrence { };
        // The occurrence of `working_path` (gate BE H5).
        std::optional<OccurrenceId> working_occurrence { };
    };
    // The signal each local port denotes: the instance's signal-name
    // actual, or an implied-block signal connected to any other actual by
    // the expression-actual adapters. `failed` is set when such a signal
    // could not be made (reported).
    [[nodiscard]] VhdlDeclarationSignals compiled_vhdl_component_port_signals(
        CompiledVhdlLocalPortContext context, bool& failed);
    // Every local port is an actual of the binding indication's port map
    // (IEEE 1076-2019 6.5.7.3); reports FSIM-ELAB-VHCOMP-017 otherwise.
    [[nodiscard]] bool check_compiled_vhdl_binding_local_ports(
        const semantic::vhdl::Instance& record,
        const semantic::vhdl::ComponentConfiguration& rule,
        const semantic::vhdl::Declaration& component);
    // Every formal of a component instance's own maps is a local of the
    // component (IEEE 1076-2019 6.5.6.2, 6.5.6.3); reports
    // FSIM-ELAB-VHCOMP-008 otherwise. A binding indication with a map
    // associates the entity by that map alone, so this is where such a
    // formal is caught.
    [[nodiscard]] bool check_compiled_vhdl_instance_formals(
        const semantic::vhdl::Instance& record,
        const semantic::vhdl::Declaration& component);

    bool compiled_vhdl_component_subtype_compatible(
        const semantic::vhdl::Declaration& candidate,
        const semantic::vhdl::Declaration& entity_formal,
        const semantic::SpecializedHirUnit& working_specialization) const;

    // Whether a component's locals of one surface (generics or ports)
    // conform to the entity's formals under the default map aspect (IEEE
    // 1076-2008 7.3.3).
    bool compiled_vhdl_component_surface_matches(
        std::span<const semantic::DeclarationId> locals,
        std::span<const semantic::DeclarationId> formals,
        bool ports,
        const semantic::SpecializedHirUnit& working_specialization) const;

    struct CompiledVhdlComponentCandidateSelection {
        enum class Status {
            skip_instance,
            selected,
        };

        Status status { Status::skip_instance };
        const semantic::vhdl::Declaration* component { };
    };

    CompiledVhdlComponentCandidateSelection
    select_compiled_vhdl_component_candidate(
        const semantic::vhdl::Instance& record,
        const semantic::vhdl::Unit* target_entity,
        const semantic::SpecializedHirUnit& working_specialization,
        bool generic_map_written = false,
        bool port_map_written = false);

    std::unordered_set<std::uint32_t>
    materialize_compiled_vhdl_component_port_defaults(
        const semantic::vhdl::Instance& record,
        const semantic::vhdl::Declaration* component,
        const VhdlLocalOfFormal& local_of_formal,
        std::vector<semantic::SpecializedHirAssociationBinding>&
            port_bindings);

    struct CompiledVhdlAssociationDiagnostic {
        std::string code;
        std::string message;
        semantic::SourceSpanId source;
    };

    struct CompiledVhdlAssociationResolution {
        semantic::SpecializedHirAssociationResult generic_bindings;
        semantic::SpecializedHirAssociationResult port_bindings;
        std::vector<CompiledVhdlAssociationDiagnostic> diagnostics;
    };

    struct CompiledVhdlSubprogramDiagnostic {
        std::string code;
        std::string message;
        semantic::SourceSpanId source;
    };

    struct CompiledVhdlSubprogramValidationResult {
        bool valid { true };
        std::vector<CompiledVhdlSubprogramDiagnostic> diagnostics;
    };

    CompiledVhdlAssociationResolution
    resolve_compiled_vhdl_associations(
        semantic::UnitId child_id,
        const semantic::vhdl::Instance& record,
        const semantic::vhdl::Instance& effective_instance,
        const semantic::SpecializedHirUnit& working_specialization,
        const semantic::vhdl::ComponentConfiguration* selected_rule,
        const semantic::vhdl::Unit* target_entity,
        std::string_view instance_path);

    // The enclosing region whose objects a generic actual may read when it
    // is evaluated at elaboration (IEEE 1076-2008 14.4.2.1).
    struct CompiledVhdlGenericEvaluationScope {
        std::string_view path;
        const SignalMap* signals { };
        const ReadOnlySignalSet* read_only_signals { };
        const ContainerMap* container_objects { };
        // The values of the same instance's actuals.
        VhdlActualValues& values;
    };
    CompiledVhdlGenericActualResult
    materialize_compiled_vhdl_generic_actuals(
        const semantic::vhdl::Instance& record,
        const semantic::SpecializedHirAssociationResult& generic_bindings,
        const semantic::SpecializedHirUnit& working_specialization,
        const CompiledVhdlGenericEvaluationScope* evaluation = nullptr,
        std::optional<semantic::UnitId> target_unit = std::nullopt,
        const semantic::vhdl::Unit* target_entity = nullptr);

    bool validate_compiled_vhdl_port_actual_compatibility(
        CompiledVhdlPortCompatibilityContext context);

    CompiledVhdlSubprogramValidationResult
    validate_compiled_vhdl_subprograms(
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture,
        const semantic::SpecializedHirUnit& specialized);

    bool validate_compiled_vhdl_context_visibility(
        const semantic::vhdl::Unit* entity,
        const semantic::vhdl::Unit& architecture,
        const std::optional<semantic::SpecializedHirUnit>& specialized);

    // These HIR inputs are borrowed and consumed synchronously.
    bool validate_compiled_vhdl_access_type_declarations(
        const semantic::vhdl::Unit* entity,
        const semantic::vhdl::Unit& architecture,
        const std::optional<semantic::SpecializedHirUnit>& specialized);

    bool validate_compiled_vhdl_object_composite_types(
        const semantic::vhdl::Unit* entity,
        const semantic::vhdl::Unit& architecture,
        const std::optional<semantic::SpecializedHirUnit>& specialized);

    std::vector<const semantic::vhdl::Unit*>
    compiled_vhdl_package_template_candidates(
        const semantic::vhdl::Name& name,
        std::string_view owner_library);

    void validate_compiled_vhdl_package_instances(
        const std::string& path,
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture,
        const semantic::SpecializedHirUnit& specialized);

    void validate_compiled_vhdl_instantiated_package_cycles(
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture,
        const semantic::SpecializedHirUnit& specialized);

    bool validate_compiled_vhdl_predefined_subtype_attributes(
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture,
        const semantic::SpecializedHirUnit& specialized);

    std::optional<CompiledVhdlResolutionDiagnostic>
    register_compiled_vhdl_resolution(
        SignalId signal,
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::SourceSpanId declaration_source,
        const CompiledVhdlResolutionBinding& binding,
        const semantic::SpecializedHirUnit& specialization);
    // A signal of an unresolved record subtype with resolved elements
    // resolves each of them on its own (IEEE 1076-2008 14.7.3.2).
    void register_compiled_vhdl_record_resolution(SignalId signal,
        std::vector<VhdlResolverSegment> segments,
        semantic::SourceSpanId source,
        const semantic::SpecializedHirUnit& specialization);
    // Register the resolution of a port formal materialized as its own
    // signal, as for a declared signal of the formal's subtype.
    void register_compiled_vhdl_formal_resolution(SignalId signal,
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& formal);
    // Lower the resolver programs of signals resolved by a VHDL resolution
    // function, given each signal's driving processes in process order.
    void lower_compiled_vhdl_resolvers(
        const std::unordered_map<SignalId, std::vector<ProcessId>>& drivers);

    bool instantiate_compiled_systemverilog_unit(
        CompiledSystemVerilogInstantiationContext context);
    bool instantiate_compiled_systemverilog_unit_in_stack(
        CompiledSystemVerilogInstantiationContext context);
    bool compiled_systemverilog_concurrent_assertions_materialized(
        const semantic::sv::Unit& unit) const;

    bool materialize_compiled_systemverilog_string_declaration(
        const semantic::sv::Declaration& declaration,
        const semantic::SpecializedHirUnit& working_specialization,
        const std::string& materialized_path,
        StringMap& string_objects,
        ReadOnlyStringSet& read_only_strings,
        frontend::PortDirection direction,
        const frontend::SourceSpan& declaration_span,
        bool procedural_initializer,
        std::optional<DeclarationStorageKey> storage,
        // The occurrence that owns the string object (gate BE H5).
        std::optional<OccurrenceId> owner);

    // The `parameter` named `name` declared in the named block, task or
    // function of `child` at `scope_path` (IEEE 1800-2017 23.10.1).
    [[nodiscard]] std::optional<semantic::DeclarationId>
    compiled_systemverilog_scoped_parameter(
        const semantic::CompiledUnitView& child,
        std::span<const std::string> scope_names,
        std::string_view name) const;
    CompiledSystemVerilogParameterResult
    resolve_compiled_systemverilog_parameters(
        const semantic::CompiledUnitView& child,
        const semantic::sv::Instance& record,
        const semantic::CompiledInstanceView& instance,
        const semantic::SpecializedHirUnit& working_specialization,
        const DefparamChain& child_scope);
    void append_systemverilog_type_actual_context(
        const semantic::CompiledUnitView& child,
        const semantic::SpecializedHirUnit& parent,
        std::vector<semantic::SpecializedHirActualIdentity>& actuals) const;

    bool append_compiled_systemverilog_parameter_metadata(
        semantic::DeclarationId declaration_id,
        bool require_record,
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        std::unordered_set<std::string>& published_parameter_names,
        SpecializationInfo& specialization);

    std::vector<semantic::UnitId>
    collect_compiled_systemverilog_source_dependency_units(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        SpecializationInfo& specialization);

    void append_selected_systemverilog_classes(
        const semantic::SpecializedHirUnit& specialized,
        std::span<const semantic::DeclarationId> selected_generates,
        std::span<const hierarchy_sv_generate_detail::Occurrence>
            occurrences);
    void register_generated_class_specializations(std::string_view path,
        const semantic::SpecializedHirUnit& unit,
        std::span<const hierarchy_sv_generate_detail::Occurrence>
            occurrences);

    bool connect_compiled_systemverilog_interface_member(
        const std::string& source_name,
        std::string_view formal_name,
        std::string_view child_path,
        std::string_view member,
        bool input_direction,
        bool clocking_event,
        SignalMap& child_aliases,
        bool expression_port,
        // The member's signal by occurrence keys when the source instance
        // is known (gate BE H6): it decides; the path only verifies it.
        std::optional<std::optional<SignalId>> keyed_signal = std::nullopt,
        // The occurrence owning the member's name in the instance when it
        // is not its storage's owner: a clocking block named through a
        // modport (`p.cb`) is a member of the interface instance, whatever
        // signal its event reads (IEEE 1800-2023 14.3, 25.5; gate BE H5).
        std::optional<OccurrenceId> member_owner = std::nullopt);

    std::optional<CompiledSystemVerilogInterfaceDiagnostic>
    connect_compiled_systemverilog_modport_members(
        const semantic::sv::Unit& interface,
        const semantic::sv::Modport& modport,
        std::string_view source_path,
        std::string_view formal_name,
        std::string_view child_path,
        SignalMap& child_aliases,
        std::optional<OccurrenceId> source_occurrence = std::nullopt);

    bool forward_compiled_systemverilog_interface_port(
        const semantic::sv::Declaration& formal,
        const semantic::sv::Unit& child_unit,
        const semantic::SpecializedHirUnit& child_specialization,
        const std::string& source_path,
        const std::string& child_path,
        std::vector<CompiledSystemVerilogInterfaceDiagnostic>& diagnostics,
        CompiledSystemVerilogSpecializationFactory specialize,
        SignalMap& child_aliases,
        const InterfacePortKey* port_key = nullptr,
        std::optional<OccurrenceId> source_occurrence = std::nullopt,
        const std::string* source_restriction = nullptr);

    // The interface instance an interface port (or port array element) of
    // the instance occurrence `holder` is bound to (25.5; gate BE H6).
    [[nodiscard]] std::optional<OccurrenceId> bound_interface_port_occurrence(
        OccurrenceId holder, semantic::DeclarationId formal,
        const std::vector<std::int64_t>& element) const;
    // The occurrence the first `count` components of an SV hierarchical
    // name reach from `base` (23.6, 23.8; gate BE H6): the walk the lowering
    // takes, with `specialization` evaluating the selects.
    [[nodiscard]] std::optional<OccurrenceId> systemverilog_prefix_occurrence(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::sv::HierarchicalName& reference, std::size_t count,
        OccurrenceId base) const;
    // The signal an SV name expression denotes from the scope of `working`
    // (gate BE H6): a simple name by its declaration's key in `working`; a
    // hierarchical name by the occurrence its record reaches from `base`
    // and the declaration's storage there. `name` only verifies it.
    [[nodiscard]] std::optional<SignalId> systemverilog_named_signal(
        const semantic::SpecializedHirUnit& specialization,
        std::optional<semantic::ExpressionId> expression,
        const SignalMap& working, std::optional<OccurrenceId> base,
        std::string_view name, const char* site,
        std::optional<semantic::DeclarationId> associated
        = std::nullopt) const;
    // The interface instance an interface port actual names from the scope
    // of `base` (23.3.3, 25.5; gate BE H6): an instance, an element of an
    // instance array, an interface port of the instantiating module, or a
    // hierarchical name, by occurrences; with the modport the actual
    // selects (`bus.mp`). Nullopt when the actual names no single instance.
    struct InterfaceActual {
        OccurrenceId occurrence;
        std::string modport;
        // The modport an interface port actual restricts the instance to
        // (25.5): empty for an instance or an unrestricted port.
        std::string restriction;
    };
    [[nodiscard]] std::optional<InterfaceActual> interface_actual_occurrence(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId expression, OccurrenceId base) const;
    // The interface instance a simple name (`symbol`, elements `indices`)
    // denotes from the scope of `base`: the instance an interface port
    // `selected` of the enclosing instance is bound to, else the instance of
    // that name in the scope or an enclosing one (23.9). A `.*` association
    // (23.3.2.4) names the formal's own name this way.
    // The elements of the interface instance array or interface port array
    // a name (`symbol`, bound to `selected`) denotes from the scope of
    // `base`, with their indices, in element order (23.3.3.5, 25.5).
    [[nodiscard]] std::optional<
        std::vector<std::pair<std::vector<std::int64_t>, OccurrenceId>>>
    interface_array_named_elements(
        std::optional<semantic::DeclarationId> selected,
        support::SymbolId symbol, OccurrenceId base,
        std::string* restriction) const;
    [[nodiscard]] std::optional<InterfaceActual> interface_actual_named(
        std::optional<semantic::DeclarationId> selected,
        support::SymbolId symbol, const std::vector<std::int64_t>& indices,
        OccurrenceId base) const;
    // The interface instances an interface array actual denotes from the
    // scope of `base`, in element order (23.3.3.5, 25.5; gate BE H6): an
    // instance array or an interface port array of the instantiating
    // instance, after leading constant selects and a slice `[l:r]`,
    // `[b+:w]` or `[b-:w]`. Nullopt when it names no array; empty when a
    // slice leaves its elements. `restriction` receives the modport a port
    // array restricts its instances to.
    [[nodiscard]] std::optional<std::vector<OccurrenceId>>
    interface_array_actual_occurrences(
        const semantic::SpecializedHirUnit& specialization,
        semantic::ExpressionId expression, OccurrenceId base,
        std::string* restriction = nullptr) const;
    bool bind_compiled_systemverilog_ports(
        const CompiledSystemVerilogPortBindingContext& context);

    CompiledSystemVerilogBindCollectionResult
    collect_compiled_systemverilog_bound_instances(
        const semantic::sv::Unit& unit,
        const std::string& path);
    struct SystemVerilogHirMaterialization;
    CompiledSystemVerilogInstanceWorklistResult
    collect_compiled_systemverilog_instance_materializations(
        const semantic::sv::Unit& unit,
        const SystemVerilogHirMaterialization& root_materialization,
        const std::vector<hierarchy_sv_generate_detail::Occurrence>&
            generate_occurrences,
        const std::vector<SystemVerilogHirMaterialization>&
            generated_materializations,
        const std::string& path);
    void reserve_compiled_systemverilog_interface_occurrences(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        std::string_view path,
        const std::vector<hierarchy_sv_generate_detail::Occurrence>&
            generate_occurrences,
        std::string (*generated_path)(std::string_view, std::string_view),
        std::optional<OccurrenceId> instance_occurrence,
        const std::vector<SystemVerilogHirMaterialization>&
            generated_materializations);
    // The occurrence-keyed interface tables (gate BE H2/H3): an interface
    // instance's handle and type, and an instance's or loop generate
    // iteration's specialization, by OccurrenceId value.
    void record_occurrence_interface(OccurrenceId occurrence,
        std::uint64_t handle, const SystemVerilogInterfaceInstanceType& type);
    bool instantiate_compiled_systemverilog_instance_worklist(
        const semantic::sv::Unit& unit,
        const std::vector<CompiledSystemVerilogInstanceMaterialization>&
            instance_materializations,
        frontend::Language source_language,
        std::size_t& concurrent_order,
        std::string (*generated_path)(std::string_view, std::string_view));

    // handled means UDP/SystemC was instantiated; fatal leaves the caller.
    CompiledSystemVerilogInstanceDispatchResult
    dispatch_compiled_systemverilog_instance(
        const CompiledSystemVerilogInstanceDispatchContext& context);

    bool instantiate_compiled_systemverilog_vhdl_child(
        const CompiledSystemVerilogVhdlChildContext& context);

    std::string systemverilog_configuration_identity(
        const semantic::sv::Unit& configuration) const;
    void validate_systemverilog_extern_declarations();

    void validate_verilog_specify(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialization,
        const std::string& path,
        const SignalMap& signals,
        SpecializationInfo& specialization_info);

    // Record the gate, switch and pull instances of one scope for the VPI
    // primitive objects (IEEE 1800-2023 37.35).
    // The element a loop generate gives a gate instance array (IEEE 1800-2023
    // 28.3.6): the primitive belongs to the scope that holds the array.
    struct GateArrayElement {
        std::string name;
        std::int64_t index { };
        std::int64_t left { };
        std::int64_t right { };
        // The name of the processes of the element: its generate scope, then
        // the name of the gate in it.
        std::string driver_name;
    };
    void record_verilog_primitives(
        const std::vector<semantic::sv::PrimitiveInstance>& primitives,
        const semantic::SpecializedHirUnit& specialization,
        const std::string& scope_path,
        const SignalMap& signals,
        std::span<const runtime::simir::ProcessId> processes,
        const GateArrayElement* array_element = nullptr);

    void activate_compiled_systemverilog_defparams(
        std::span<const semantic::sv::Defparam> defparams,
        std::string_view hierarchy_prefix,
        const semantic::SpecializedHirUnit& specialization);

    [[nodiscard]] std::optional<VerilogSpecifyTerminalInfo>
    resolve_verilog_specify_selection(
        semantic::ExpressionId expression,
        SignalId signal,
        const SignalInfo& info,
        const semantic::SpecializedHirUnit& specialization) const;

    std::optional<ModulePathExpression>
    compile_verilog_specify_expression(
        semantic::ExpressionId expression,
        const SignalMap& signals,
        const semantic::SpecializedHirUnit& specialization,
        std::string_view role);

    void attach_verilog_specify_drivers(
        std::size_t first_path,
        std::span<const ProcessId> processes);

    /// FSIM_PROFILE_PHASES census: why a VHDL concurrent or process
    /// occurrence missed a template or was not stored as one.
    enum class TemplateCensusReason : std::uint8_t {
        lookup_no_entry,
        lookup_none,
        lookup_invocation_identity,
        lookup_exact_overlay,
        lookup_scalar_actuals,
        lookup_key_other,
        lookup_formals,
        lookup_replay,
        lookup_advance_invocation,
        store_not_lowered,
        store_diagnostics,
        store_generated_processes,
        store_instance_path,
        store_string_registers,
        store_startup_container_objects,
        store_trigger_regions,
        store_invocation_identity,
        store_process_shape,
        store_formals,
        store_formals_operation,
        store_instance_subprogram_invocation,
        count,
    };
    /// The first part of two overlays that differs when an exact entry's
    /// overlay does not equal the occurrence's (census, REPLAN R1).
    enum class OverlayDifference : std::uint8_t {
        unit,
        scope,
        language,
        hierarchy_identities,
        residual_expressions,
        dependent_generates,
        actual_count,
        actual_declaration,
        actual_identity,
        actual_binding,
        actual_expression,
        actual_source,
        actual_value,
        actual_type,
        actual_other,
        none,
        count,
    };
    [[nodiscard]] static OverlayDifference first_overlay_difference(
        const semantic::SpecializedHirOverlay& first,
        const semantic::SpecializedHirOverlay& second);
    void record_template_reason(const bool process_source,
        const TemplateCensusReason reason) noexcept
    {
        if (lowering_census_enabled_) {
            ++template_reason_counts_[process_source ? 1U : 0U]
                                     [static_cast<std::size_t>(reason)];
        }
    }

    void record_lowering_census(
        std::size_t& counter,
        std::size_t amount = 1U) noexcept
    {
        if (lowering_census_enabled_) {
            counter += amount;
        }
    }

    struct ElementNetRewriteCensus {
        std::size_t shape_qualified_families { };
        std::size_t shape_qualified_leaves { };
        std::size_t invalid_initial_cache_shape_fallback_families { };
        std::size_t resolver_fallback_families { };
        std::size_t ordinal_range_fallback_families { };
        std::size_t name_collision_fallback_families { };
        std::size_t candidate_families { };
        std::size_t candidate_leaves { };
        std::size_t terminal_fallback_families { };
        std::size_t terminal_fallback_leaves { };
        std::size_t projected_write_operations { };
        std::size_t projected_fallback_families { };
        std::size_t projected_fallback_leaves { };
        std::size_t eligible_families { };
        std::size_t eligible_leaves { };
        std::size_t capacity_fallback_families { };
        std::size_t capacity_fallback_leaves { };
        std::size_t physical_families { };
        std::size_t physical_leaves { };
        std::size_t proxy_read_operations { };
        std::size_t leaf_read_rewrites { };
        std::size_t read_no_extract_fallbacks { };
        std::size_t read_width_fallbacks { };
        std::size_t read_context_or_use_fallbacks { };
        std::size_t read_range_fallbacks { };
        std::size_t proxy_sensitivity_entries { };
        std::size_t leaf_sensitivity_rewrites { };
        std::size_t sensitivity_range_fallbacks { };
        std::size_t proxy_element_write_operations { };
        std::size_t leaf_element_write_rewrites { };
        std::size_t element_write_dynamic_fallbacks { };
        std::size_t element_write_transaction_fallbacks { };
        std::size_t element_write_index_fallbacks { };
        std::size_t element_write_width_fallbacks { };
        std::size_t element_write_context_fallbacks { };
        std::size_t proxy_slice_write_operations { };
        std::size_t leaf_slice_write_rewrites { };
        std::size_t slice_write_region_fallbacks { };
        std::size_t slice_write_width_fallbacks { };
        std::size_t slice_write_range_fallbacks { };
        std::size_t physical_families_with_leaf_writes { };
        std::size_t physical_alias_only_families { };
    };

    void finish();
    void initialize_constant_driven_nets();
    [[nodiscard]] ElementNetRewriteCensus
    rewrite_eligible_element_net_families();
    static ResolutionKind native_resolution(const SignalInfo& signal);
    std::optional<ResolutionKind> explicit_resolution(SignalId signal);
    void register_systemverilog_resolution_functions(
        const semantic::sv::Unit& unit);
    // The resolution function of user-defined nettype `nettype` (IEEE
    // 1800-2023 6.6.7), found in the nettype's scope, or of the nettype a
    // nettype alias renames; nullopt for a nettype without one. Reports an
    // invisible or ambiguous function once (SVNETTYPE-001/002) and gives
    // nullopt with `error` set.
    struct SystemVerilogNettypeFunction {
        std::optional<semantic::DeclarationId> function;
        // The nettype that names the function (the alias's target).
        const semantic::sv::TypeDefinition* nettype { };
        bool error { };
    };
    [[nodiscard]] SystemVerilogNettypeFunction systemverilog_nettype_function(
        semantic::TypeId nettype,
        const semantic::CompiledDesignResolver& resolver);
    // The user-defined nettype `type`, used in `scope`, names (IEEE
    // 1800-2023 6.6.7), by the identity of its declaration; a name of
    // another unit's nettype is resolved through `resolver`.
    [[nodiscard]] std::optional<semantic::TypeId> systemverilog_user_nettype(
        const semantic::sv::TypeReference& type,
        const semantic::CompiledDesignResolver& resolver,
        semantic::ScopeId scope) const;
    // A net of a user-defined nettype: binds its resolver program to the
    // nettype's function, or records an unresolved nettype net (6.6.7).
    void register_systemverilog_nettype_net(SignalId signal,
        const semantic::sv::Declaration& declaration,
        const SystemVerilogHirMaterialization& materialization);
    void lower_compiled_systemverilog_resolvers(
        const std::unordered_map<SignalId, std::vector<ProcessId>>& drivers,
        const std::unordered_map<SignalId,
            std::vector<std::vector<Process::DriverRegion>>>& array_regions);
    void set_resolution(SignalId signal, ResolutionKind resolution);
    void validate_process_drivers();
    // The hidden nets of a program's concurrent assertions run in the
    // Active region, as in design code (IEEE 1800-2023 24.3.1).
    void schedule_program_assertion_nets();
    void canonicalize_process_operations(Process& process);
    // Under code coverage, a toggle monitor process per covered object.
    void append_toggle_coverage_monitors();
    void append_fsm_coverage_monitors();
    // Under code coverage, whether a concurrent statement is an assignment
    // whose statements count, and the record of the statements that do.
    [[nodiscard]] bool covered_concurrent_assignment(
        const semantic::SpecializedHirUnit& specialized,
        semantic::StatementId statement) const;
    void record_coverage_concurrent_statements();
    void record_vhdl_toggle_coverage_signals(std::size_t specialization,
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& architecture, const SignalMap& signals);
    void canonicalize_process_operations(
        const std::shared_ptr<const ProcessProgramTemplate>& common,
        ProcessInstanceProgram& instance);
    struct VhdlProcessOccurrence {
        std::optional<Process> process;
        std::shared_ptr<const ProcessProgramTemplate> common;
        std::optional<ProcessInstanceProgram> instance;

        VhdlProcessOccurrence(Process value)
            : process { std::move(value) }
        {
        }
        VhdlProcessOccurrence(
            std::shared_ptr<const ProcessProgramTemplate> common_value,
            ProcessInstanceProgram instance_value)
            : common { std::move(common_value) }
            , instance { std::move(instance_value) }
        {
        }
    };

    [[nodiscard]] std::optional<VhdlProcessOccurrence>
    lower_cached_vhdl_occurrence(
        const semantic::vhdl::Unit& entity,
        const semantic::vhdl::Unit& owner,
        const semantic::SpecializedHirUnit& specialized,
        Lowerer& lowerer,
        semantic::StatementId statement,
        std::string_view path,
        std::size_t order,
        std::optional<semantic::ProcessId> process_source = std::nullopt,
        // Empty for ordinary VHDL; generated callers retain the unit-relative
        // generate path/index in this template discriminator.
        std::string_view generate_relative_discriminator = { },
        std::span<const semantic::DeclarationId> additional_declarations = { },
        // Bound after `additional_declarations`; lets a caller pass two
        // ranges without concatenating them.
        std::span<const semantic::DeclarationId> more_declarations = { });
    // Whether every iteration of the iterative generate bodies around a
    // concurrent statement lowers it alike, up to its signals and names.
    [[nodiscard]] bool vhdl_statement_iteration_invariant(
        const semantic::vhdl::Unit& owner,
        const semantic::SpecializedHirUnit& specialized,
        semantic::StatementId statement);
    struct SystemVerilogConcurrentProcessOccurrence {
        std::optional<Process> process;
        std::shared_ptr<const ProcessProgramTemplate> common;
        std::optional<ProcessInstanceProgram> instance;

        SystemVerilogConcurrentProcessOccurrence(Process value)
            : process { std::move(value) }
        {
        }
        SystemVerilogConcurrentProcessOccurrence(
            std::shared_ptr<const ProcessProgramTemplate> common_value,
            ProcessInstanceProgram instance_value)
            : common { std::move(common_value) }
            , instance { std::move(instance_value) }
        {
        }
    };

    [[nodiscard]] std::optional<SystemVerilogConcurrentProcessOccurrence>
    lower_cached_systemverilog_concurrent_statement(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        Lowerer& lowerer,
        semantic::StatementId statement,
        frontend::Language source_language,
        std::span<const semantic::DeclarationId> signal_declarations,
        std::string_view path,
        std::size_t order,
        std::optional<std::uint32_t> program_owner);
    struct SystemVerilogProcessReplay {
        std::shared_ptr<const ProcessProgramTemplate> common;
        ProcessInstanceProgram instance;
    };

    void verify_systemverilog_process_replay(
        const semantic::sv::Process& source, Lowerer& lowerer,
        frontend::Language source_language, std::string_view path,
        std::uint32_t invocation_before,
        const ProcessInstanceProgram& replay,
        std::span<const HierarchicalSignalRead> replay_reads);
    [[nodiscard]] std::optional<SystemVerilogProcessReplay>
    replay_systemverilog_process_template(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        const semantic::sv::Process& source,
        Lowerer& lowerer,
        std::span<const semantic::DeclarationId> signal_declarations,
        frontend::Language source_language,
        bool generated_occurrence,
        std::string_view module_hierarchy,
        std::string_view path,
        std::optional<std::uint32_t> program_owner);
    [[nodiscard]] bool remember_systemverilog_process_template(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        const semantic::sv::Process& source,
        const Lowerer& lowerer,
        std::span<const semantic::DeclarationId> signal_declarations,
        frontend::Language source_language,
        bool generated_occurrence,
        std::string_view module_hierarchy,
        std::string_view hierarchy,
        std::uint32_t callable_invocation_before,
        std::uint32_t callable_invocation_after,
        const Process& process);
    struct SystemVerilogGeneratedProcessIdentity {
        // Paths are relative to the owning module instance so repeated
        // instances can share the same generate occurrence.
        std::string relative_path;
        // Exact hierarchy-local constants, including enclosing genvars, keep
        // lanes with different specialized bodies in separate key entries.
        std::vector<std::pair<std::string, std::string>> constant_bindings;

        [[nodiscard]] bool operator<(
            const SystemVerilogGeneratedProcessIdentity& other) const
        {
            return std::tie(relative_path, constant_bindings)
                < std::tie(other.relative_path, other.constant_bindings);
        }
    };
    [[nodiscard]] std::optional<SystemVerilogGeneratedProcessIdentity>
    systemverilog_generated_process_identity(
        const semantic::SpecializedHirOverlay& overlay,
        std::string_view module_hierarchy,
        std::string_view occurrence_path) const;
    [[nodiscard]] std::optional<std::vector<
        SystemVerilogTemplateSignalRole>>
    systemverilog_process_signal_roles(
        const Process& process,
        const Lowerer& lowerer,
        const semantic::SpecializedHirUnit& specialized,
        std::span<const semantic::DeclarationId> signal_declarations) const;

    struct ConcurrentProcessTemplate {
        semantic::UnitId unit;
        semantic::StatementId statement;
        semantic::SpecializedHirOverlay overlay;
        std::string language_standard;
        std::string compatibility_profile;
        std::string hierarchy;
        // All admitted VHDL replay entries retain one shared template and
        // an instance-local row. Ineligible occurrences bypass this cache.
        std::shared_ptr<const ProcessProgramTemplate> common;
        ProcessInstanceProgram instance;
        std::uint32_t callable_invocation_before { };
        std::uint32_t callable_invocation_after { };
        std::vector<std::pair<semantic::DeclarationId, SignalId>> formals;
        std::vector<bool> read_only_roles;
        std::optional<semantic::ProcessId> process_source;
        std::string generate_relative_discriminator;
        // Branch-selected declaration identities distinguish otherwise
        // matching generated occurrences with different selected bodies.
        std::vector<semantic::DeclarationId> selected_generates;
        // Exact entries match only an equal specialization overlay, which
        // determines the lowering completely, so they admit any statement
        // or process whose operations remap.
        bool exact { };
        // The entry serves every iteration of its generate bodies: overlays
        // match up to the generate parameters' values.
        bool iteration_invariant { };
        // The occurrence the entry was lowered in. Its owner signals' shapes
        // are not all in the overlay (a subtype sized by 'PATH_NAME, IEEE
        // 1076-2008 16.2.5), and a folded attribute of one (s'LENGTH) names
        // no signal: another occurrence replays the entry only when every
        // owner signal has this occurrence's layout.
        std::optional<OccurrenceId> owner_occurrence;
        // A class entry (REPLAN R5 S3): the generics its lowering deferred
        // (sorted), which a lookup ignores in the overlay, and each context
        // load (instruction, name expression) a replay loads with the
        // instance's value of that expression.
        std::vector<semantic::DeclarationId> context;
        std::vector<std::pair<InstructionIndex, semantic::ExpressionId>>
            context_loads;
    };
    // REPLAN R5 S3: by (unit, statement, process + 1), the generic
    // constants of the unit that the statement's lowering reads only as
    // values (vhdl_context_generics), and the statements whose class
    // lowering failed.
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>,
        std::vector<semantic::DeclarationId>>
        vhdl_context_generic_statements_;
    std::set<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>>
        vhdl_class_lowering_refused_;
    // By callee declaration: which formals its body reads in a shape role
    // (vhdl_context_generics' call arguments).
    std::unordered_map<std::uint32_t, std::vector<bool>>
        vhdl_callee_formal_shapes_;
    // The class specializations of the instance being lowered (its own
    // with each context set deferred), by context; replays never read
    // them, so a new instance drops them.
    std::optional<semantic::SpecializedHirOverlay> vhdl_class_base_;
    std::vector<semantic::DeclarationId> vhdl_class_base_generates_;
    std::map<std::vector<semantic::DeclarationId>,
        std::unique_ptr<semantic::SpecializedHirUnit>>
        vhdl_class_specializations_;
    [[nodiscard]] std::vector<semantic::DeclarationId> vhdl_context_generics(
        const semantic::vhdl::Unit& entity, const semantic::vhdl::Unit& owner,
        const semantic::SpecializedHirUnit& specialized,
        semantic::StatementId statement,
        std::optional<semantic::ProcessId> process_source);
    [[nodiscard]] const semantic::SpecializedHirUnit& vhdl_class_specialization(
        const semantic::SpecializedHirUnit& specialized,
        std::span<const semantic::DeclarationId> context);
    // Signals each SystemVerilog generate region may name (the unit's and its
    // enclosing regions'), by unit then region; they depend only on the unit.
    std::unordered_map<const semantic::sv::Unit*,
        std::unordered_map<const semantic::sv::GenerateRegion*,
            std::vector<semantic::DeclarationId>>>
        systemverilog_generate_declarations_;
    // vhdl_statement_iteration_invariant results by statement.
    std::unordered_map<std::uint32_t, bool>
        vhdl_iteration_invariant_statements_;
    // concurrent_process_templates_ positions by unit, statement, process
    // and generate-relative discriminator.
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t,
                 std::string>,
        std::vector<std::size_t>>
        concurrent_process_template_index_;
    // The owner unit's signals of one occurrence by the declaration that
    // binds each (collect_formals in lower_cached_vhdl_occurrence): built
    // once per (occurrence, unit) instead of once per statement, whose
    // exact entry rebinds only the owner signals it names. Signals two
    // declarations bind are `shared` (an entry naming one is refused).
    struct OwnerSignalDeclarations {
        std::optional<OccurrenceId> occurrence;
        std::uint32_t unit { };
        std::unordered_map<SignalId, semantic::DeclarationId> declarations;
        std::unordered_set<SignalId> shared;
        // Each port or signal declaration with its signal, in declaration
        // order, and whether they have the layouts of another occurrence's
        // (owner_signal_layouts_), by that occurrence.
        std::vector<std::pair<semantic::DeclarationId, SignalId>> ordered;
        std::unordered_map<std::uint32_t, bool> layouts_match;
    };
    OwnerSignalDeclarations owner_signal_declarations_;
    // OwnerSignalDeclarations::ordered of each occurrence an entry was
    // lowered in (ConcurrentProcessTemplate::owner_occurrence).
    std::unordered_map<std::uint32_t,
        std::vector<std::pair<semantic::DeclarationId, SignalId>>>
        owner_signal_layouts_;

    struct SystemVerilogConcurrentProcessTemplate {
        std::string language_standard;
        std::string compatibility_profile;
        std::string hierarchy;
        // Every accepted concurrent template retains a shared body and an
        // instance row. Full Processes remain transient fallback values.
        std::shared_ptr<const ProcessProgramTemplate> common;
        ProcessInstanceProgram instance;
        std::vector<SystemVerilogTemplateSignalRole> signal_roles;
        /// overlay_class of the specialization it was lowered in.
        std::uint32_t overlay_class { no_overlay_class };
    };

    struct SystemVerilogProcessTemplate {
        semantic::sv::Process source;
        std::string language_standard;
        std::string compatibility_profile;
        std::string hierarchy;
        std::shared_ptr<const ProcessProgramTemplate> common;
        ProcessInstanceProgram program;
        std::vector<SystemVerilogTemplateSignalRole> signal_roles;
        std::uint32_t callable_invocation_before { };
        std::uint32_t callable_invocation_after { };
        /// overlay_class of the specialization it was lowered in.
        std::uint32_t overlay_class { no_overlay_class };
        /// The reads through hierarchical names its lowering published
        /// (HierarchicalSignalRead), each path relative to `hierarchy`: a
        /// replay publishes them for its own instance (REPLAN R5 S7).
        std::vector<HierarchicalSignalRead> hierarchical_reads { };
        /// The role (index in signal_roles) each read reads: the replay
        /// builds its path from that role in its own instance.
        std::vector<std::uint32_t> hierarchical_read_roles { };
    };

    struct ProcessOperationGroupingKey {
        std::size_t operation_count { };
        std::size_t register_count { };
        std::size_t string_register_count { };
        std::size_t container_register_count { };
        std::vector<ValueKind> register_value_kinds;
        std::vector<std::pair<std::size_t, std::size_t>> operation_kinds;
        std::vector<EdgeKind> sensitivity_edges;
        std::vector<std::tuple<
            InstructionIndex, InstructionIndex, std::uint64_t>>
            trigger_regions;
        std::string language_standard;
        std::string compatibility_profile;

        [[nodiscard]] bool operator<(
            const ProcessOperationGroupingKey& other) const
        {
            return std::tie(
                       operation_count,
                       register_count,
                       string_register_count,
                       container_register_count,
                       register_value_kinds,
                       operation_kinds,
                       sensitivity_edges,
                       trigger_regions,
                       language_standard,
                       compatibility_profile)
                < std::tie(
                    other.operation_count,
                    other.register_count,
                    other.string_register_count,
                    other.container_register_count,
                    other.register_value_kinds,
                    other.operation_kinds,
                    other.sensitivity_edges,
                    other.trigger_regions,
                    other.language_standard,
                    other.compatibility_profile);
        }
    };

    // A net an alias statement names (IEEE 1800-2023 10.11): found by its
    // declaration (gate BE H6); the name only verifies it.
    struct SystemVerilogAliasMember {
        semantic::DeclarationId declaration;
        std::string name;
    };
    struct SystemVerilogAliasConnection {
        std::string left;
        std::uint64_t left_offset { };
        std::string right;
        std::uint64_t right_offset { };
        semantic::DeclarationId left_declaration;
        semantic::DeclarationId right_declaration;
        std::uint64_t width { };
        frontend::SourceSpan source;
    };

    struct SystemVerilogAliasPlan {
        // Merged groups leave an empty group behind.
        std::vector<std::vector<SystemVerilogAliasMember>> whole_groups;
        // The group of each member, by its declaration.
        std::unordered_map<std::uint32_t, std::size_t> group_of;
        std::vector<SystemVerilogAliasConnection> connections;
        // Whole-net aliases of names already bound to distinct nets, such
        // as two port formals connected to different actuals: the nets are
        // joined (IEEE 1800-2017 10.11, 23.2.2.1).
        std::vector<std::pair<SignalId, SignalId>> joined_nets;
    };

    // Generated entries borrow their parent maps and occurrence
    // specialization; consume them synchronously before either owner ends.
    struct SystemVerilogHirMaterialization {
        const semantic::SpecializedHirUnit* specialization { };
        std::string path;
        SignalMap signals;
        StringMap string_objects;
        ContainerMap container_objects;
        ReadOnlyStringSet read_only_strings;
        ReadOnlyContainerSet read_only_containers;
        ReadOnlySignalSet read_only_signals;
        std::unordered_set<std::string> declared_signal_names;
        SystemVerilogAliasPlan alias_plan;
        // Overlay pointers in this map are borrowed from the owning root or
        // generated specialization for the synchronous lowering pass.
        ContainerDeclarationBindings container_declaration_bindings;
        // Parent specializations remain alive while this unit's children are
        // materialized; owner identity is checked before using any context.
        std::vector<const semantic::SpecializedHirUnit*>
            type_owner_contexts;
        // The static block and callable variables of this scope whose
        // initializers run as declaration-initializer processes (6.8).
        std::vector<semantic::DeclarationId> declaration_initializers;
        // The elaborated occurrence this scope is (Block H1).
        std::optional<OccurrenceId> occurrence { };
        // The block or callable scope inside `occurrence` whose static
        // storage is being made, which owns it (gate BE H5); none: the
        // occurrence owns it.
        std::optional<OccurrenceId> object_owner { };
    };
    // The owner of the objects `materialization` makes now (gate BE H5).
    [[nodiscard]] static std::optional<OccurrenceId> materialization_owner(
        const SystemVerilogHirMaterialization& materialization)
    {
        return materialization.object_owner ? materialization.object_owner
                                            : materialization.occurrence;
    }
    // Enters the block or callable scope `segment` of the static storage
    // being made (gate BE H5): sets `materialization.object_owner` to its
    // occurrence and restores the previous owner when it ends.
    struct LocalScopeOwner {
        SystemVerilogHirMaterialization& materialization;
        std::optional<OccurrenceId> saved;
        LocalScopeOwner(HierarchyBuilder& builder,
            SystemVerilogHirMaterialization& target, OccurrenceKind kind,
            std::uint32_t identity, const std::string& segment);
        ~LocalScopeOwner() { materialization.object_owner = saved; }
        LocalScopeOwner(const LocalScopeOwner&) = delete;
        LocalScopeOwner& operator=(const LocalScopeOwner&) = delete;
    };

    // Specialization pointers borrow root/generated owners and are drained
    // after child traversal while those owners and this queue remain alive.
    struct PendingVirtualInterfaceInitializer {
        SignalId signal { };
        std::string owner_path;
        std::string actual_name;
        semantic::sv::TypeReference target_type;
        std::optional<semantic::sv::TypeReference> source_type;
        semantic::SourceSpanId source;
        const semantic::SpecializedHirUnit* specialization { };
        // The scope the initializer is evaluated in, its expression and the
        // declaration a simple name in it is bound to (gate BE H6).
        std::optional<OccurrenceId> occurrence;
        std::optional<semantic::ExpressionId> initializer;
        std::optional<semantic::DeclarationId> source_declaration;
    };

    struct PendingSystemVerilogPackageInitializer {
        semantic::UnitId unit;
        semantic::DeclarationId declaration;
        semantic::ExpressionId initializer;
        runtime::simir::SignalId signal;
        // A class-handle allocation: its constructor may write the storage
        // of the packages the class depends on, as class static
        // initializers may.
        bool class_allocation { };
        // A string or container variable, whose initializer's value is
        // written to the object (the signal is the object's own).
        std::optional<runtime::simir::StringObjectId> string_object;
        std::optional<runtime::simir::ContainerObjectId> container_object;
    };

    void resolve_compiled_systemverilog_virtual_interface_initializers(
        const semantic::sv::Unit& unit,
        const std::vector<PendingVirtualInterfaceInitializer>& initializers);

    using SystemVerilogPackedTypeResolver = std::function<std::optional<PackedTypeMetadata>(
        const semantic::SpecializedHirUnit&,
        const semantic::sv::TypeReference&)>;
    using SystemVerilogPackedDefaultResolver = std::function<std::optional<PackedLogic4>(
        const semantic::SpecializedHirUnit&,
        const semantic::sv::TypeReference&,
        std::size_t)>;
    using SystemVerilogPackedFallbackResolver = std::function<PackedLogic4(
        const PackedTypeMetadata&,
        std::size_t)>;

    bool materialize_compiled_systemverilog_generated_scopes(
        const semantic::sv::Unit& unit,
        const SystemVerilogHirMaterialization& root_materialization,
        const std::vector<hierarchy_sv_generate_detail::Occurrence>&
            generate_occurrences,
        const std::string& path,
        semantic::sv::UnconnectedDrive unconnected_drive,
        std::vector<PendingVirtualInterfaceInitializer>&
            pending_virtual_interface_initializers,
        const SystemVerilogPackedTypeResolver& packed_type_resolver,
        const SystemVerilogPackedDefaultResolver& packed_default_resolver,
        const SystemVerilogPackedFallbackResolver& packed_fallback_resolver,
        std::vector<SystemVerilogHirMaterialization>&
            generated_materializations,
        std::vector<Process>& clocking_processes,
        const std::function<std::optional<SignalId>(
            semantic::DeclarationId)>& package_signal);

    [[nodiscard]] hierarchy_sv_generate_detail::CollectionResult
    collect_generate_occurrences(const semantic::sv::Unit& unit,
        const std::string& path,
        const semantic::SpecializedHirUnit& specialized);

    bool lower_compiled_systemverilog_processes(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        const std::string& path,
        frontend::Language source_language,
        const std::vector<semantic::StatementId>&
            active_concurrent_statements,
        const std::vector<semantic::ProcessId>& active_processes,
        const std::vector<semantic::DeclarationId>& declaration_initializers,
        const std::vector<hierarchy_sv_generate_detail::Occurrence>&
            generate_occurrences,
        std::vector<SystemVerilogHirMaterialization>&
            generated_materializations,
        Lowerer& lowerer,
        std::vector<Process>& clocking_processes,
        SpecializationInfo& specialization,
        std::optional<std::uint32_t> program_owner,
        std::size_t& concurrent_order,
        std::vector<semantic::ProcessId>* deferred_processes = nullptr,
        std::vector<std::pair<semantic::StatementId, std::size_t>>*
            deferred_statements = nullptr,
        std::vector<DeferredGeneratedSystemVerilogItem>*
            deferred_generated = nullptr);
    // Lower the generate-block statements and processes deferred by
    // lower_compiled_systemverilog_processes once the unit's children,
    // including interface instances inside generate blocks, exist.
    bool lower_deferred_generated_systemverilog(
        const semantic::sv::Unit& unit,
        frontend::Language source_language,
        const std::vector<hierarchy_sv_generate_detail::Occurrence>&
            generate_occurrences,
        std::vector<SystemVerilogHirMaterialization>&
            generated_materializations,
        const std::vector<DeferredGeneratedSystemVerilogItem>& deferred,
        std::size_t specialization_index,
        std::optional<std::uint32_t> program_owner,
        const Lowerer& package_storage);
    // Lower processes and concurrent statements whose hierarchical
    // references named instances that did not exist yet (an interface
    // instance's members); called once the unit's children are
    // instantiated.
    // With `missed`, an item whose hierarchical reference still names an
    // occurrence not yet elaborated is returned there instead of reported.
    struct ForwardDeferredSystemVerilogItems {
        std::vector<semantic::ProcessId> processes;
        std::vector<std::pair<semantic::StatementId, std::size_t>>
            statements;
        /// The UVM dispatch process waits for a later pass too.
        bool uvm_api { };
    };
    bool lower_deferred_systemverilog_processes(
        const semantic::sv::Unit& unit,
        const semantic::SpecializedHirUnit& specialized,
        const std::string& path,
        frontend::Language source_language,
        const std::vector<semantic::ProcessId>& deferred_processes,
        Lowerer& lowerer,
        std::size_t specialization_index,
        std::optional<std::uint32_t> program_owner,
        const std::vector<std::pair<semantic::StatementId, std::size_t>>&
            deferred_statements = { },
        ForwardDeferredSystemVerilogItems* missed = nullptr);
    // A hierarchical name may reach an occurrence elaborated after the
    // referencing instance, such as a later sibling or an upward name
    // resolved through an ancestor (IEEE 1800-2017 23.6, 23.8). Such items
    // keep their instance's materialization and the specializations of its
    // ancestors alive until an enclosing instance completes, or the whole
    // design at finalize().
    // Everything lower_compiled_systemverilog_processes takes for one
    // instance, kept until the hierarchy is complete.
    struct DeferredUnitLowering {
        std::vector<semantic::StatementId> concurrent_statements;
        std::vector<semantic::ProcessId> processes;
        std::shared_ptr<std::vector<hierarchy_sv_generate_detail::Occurrence>>
            occurrences;
        std::shared_ptr<std::vector<SystemVerilogHirMaterialization>>
            generated;
        std::vector<Process> clocking_processes;
        std::size_t concurrent_order { };
        std::size_t specify_path_begin { };
        std::uint64_t sequence { };
    };
    struct ForwardDeferredSystemVerilogLowering {
        const semantic::sv::Unit* unit { };
        std::shared_ptr<SystemVerilogHirMaterialization> materialization;
        std::vector<std::shared_ptr<const void>> owners;
        std::string path;
        frontend::Language source_language {
            frontend::Language::SystemVerilog2017
        };
        ForwardDeferredSystemVerilogItems items;
        std::size_t specialization_index { };
        std::optional<std::uint32_t> program_owner;
        std::function<std::optional<SignalId>(semantic::DeclarationId)>
            package_signal;
        std::function<std::optional<ContainerObjectId>(
            semantic::DeclarationId)>
            package_container;
        std::function<std::optional<StringObjectId>(semantic::DeclarationId)>
            package_string;
        // Set for an instance whose processes are all lowered after the
        // whole hierarchy exists (see systemverilog_defers_process_lowering).
        std::shared_ptr<DeferredUnitLowering> unit_lowering;
    };
    // Retries the forward-deferred items of instances below `ancestor`, or
    // all of them with an empty ancestor; `final` reports what still misses.
    void lower_forward_deferred_systemverilog(
        std::string_view ancestor, bool final);
    std::vector<ForwardDeferredSystemVerilogLowering>
        forward_deferred_systemverilog_;
    // True when a design declares DPI exports. A call to a context import
    // then serves the exports of every instance of the design (IEEE
    // 1800-2023 35.5.3, 35.7), so each instance's SystemVerilog processes
    // are lowered in one pass once every instance, signal and
    // specialization exists, in hierarchy (pre-)order, instead of being
    // lowered while the hierarchy is built and retried.
    [[nodiscard]] bool systemverilog_defers_process_lowering();
    bool lower_deferred_unit_lowerings();
    std::optional<bool> systemverilog_defers_lowering_;
    std::uint64_t systemverilog_unit_sequence_ { };
    std::vector<ForwardDeferredSystemVerilogLowering>
        deferred_unit_lowerings_;
    std::vector<std::shared_ptr<const void>>
        systemverilog_specialization_owners_;
    // Append a lowered SystemVerilog concurrent statement to the
    // specialization's processes; a program's statements are reactive.
    void publish_systemverilog_concurrent_occurrence(
        SystemVerilogConcurrentProcessOccurrence& lowered,
        const semantic::sv::Unit& unit,
        SpecializationInfo& specialization,
        std::optional<std::uint32_t> program_owner,
        semantic::SourceSpanId statement_source,
        std::uint64_t source_order,
        std::optional<OccurrenceId> owner);
    // Append a lowered SystemVerilog process; concurrent assertions run in
    // the observed region. Canonicalization is skipped for a process
    // remembered as a template, which must keep the prototype's body.
    void publish_systemverilog_process(Process& lowered,
        const semantic::sv::Unit& unit,
        bool concurrent_assertion,
        SpecializationInfo& specialization,
        semantic::ProcessId process_id,
        std::optional<std::uint32_t> program_owner,
        std::optional<OccurrenceId> owner,
        bool canonicalize = true);
    // Append the processes `source` generated while lowering (fork
    // branches, assertion threads) to the specialization.
    // The design's one dormant UVM dispatch process (the simulation's UVM
    // phase services call components through it); emitted with the first
    // lowered process of a design that declares a uvm_component. With
    // `retry`, a hierarchical reference its bodies miss (a virtual interface
    // member whose interface instance is bound later) defers it to a later
    // pass of the same instance, as a process is deferred
    // (uvm_api_process_deferred_path_).
    enum class UvmApiEmission : std::uint8_t { done, deferred, failed };
    [[nodiscard]] UvmApiEmission emit_uvm_api_process(Lowerer& source,
        const semantic::sv::Unit& unit, SpecializationInfo& specialization,
        std::optional<std::uint32_t> program_owner,
        frontend::Language language, const std::string& path, bool retry);
    bool uvm_api_process_emitted_ { };
    // Whether the design uses the UVM library (Lowerer::
    // design_has_uvm_component), asked once: a property of the compiled
    // design, which every instance's lowerer shares (REPLAN R5 S7).
    std::optional<bool> design_has_uvm_component_;
    /// The instance whose later pass retries the deferred dispatch process.
    std::optional<std::string> uvm_api_process_deferred_path_;
    void append_generated_systemverilog_processes(Lowerer& source,
        const semantic::sv::Unit& unit,
        SpecializationInfo& specialization,
        std::optional<std::uint32_t> program_owner);
    void append_generated_vhdl_processes(Lowerer& source,
        const semantic::vhdl::Unit& owner,
        SpecializationInfo& specialization);
    // Reports a VHDL-2019 unspecified interface type that a callable
    // profile cannot infer; true when one was reported.
    bool report_vhdl_unspecified_inference(
        std::optional<semantic::SourceSpanId> failure);

    // The scope path of a process body's own static storage: a body that
    // declares items is a scope (IEEE 1800-2023 9.3.5, 37.12 detail 1) whose
    // static variables are design objects (6.21); empty otherwise.
    [[nodiscard]] static std::string process_static_scope(
        const semantic::sv::Process& process);

    bool materialize_compiled_systemverilog_static_storage(
        const semantic::sv::Unit& unit,
        SystemVerilogHirMaterialization& materialization,
        std::span<const semantic::DeclarationId> declarations,
        std::span<const semantic::StatementId> statements,
        const std::string& scope_path,
        bool automatic,
        const std::string& path,
        std::vector<PendingVirtualInterfaceInitializer>& initializers,
        const SystemVerilogPackedTypeResolver& packed_type_resolver,
        const SystemVerilogPackedDefaultResolver& packed_default_resolver,
        const SystemVerilogPackedFallbackResolver& packed_fallback_resolver);

    // A class typespec named after the specialization its declaration's
    // parameterized class type selects (IEEE 1800-2023 8.25, 37.32).
    [[nodiscard]] std::shared_ptr<const runtime::SystemVerilogVpiTypespec>
    specialized_class_typespec(const semantic::SpecializedHirUnit& instance,
        const semantic::sv::Declaration& declaration,
        std::shared_ptr<const runtime::SystemVerilogVpiTypespec> typespec);

    bool materialize_compiled_systemverilog_declaration(
        const semantic::sv::Unit& unit,
        semantic::DeclarationId declaration_id,
        SystemVerilogHirMaterialization& materialization,
        const semantic::sv::Declaration& declaration,
        const std::string& path,
        semantic::sv::UnconnectedDrive unconnected_drive,
        std::vector<PendingVirtualInterfaceInitializer>&
            pending_virtual_interface_initializers,
        const SystemVerilogPackedTypeResolver& packed_type_resolver,
        const SystemVerilogPackedDefaultResolver& packed_default_resolver,
        const SystemVerilogPackedFallbackResolver&
            packed_fallback_resolver,
        bool runtime_package_initializer = false);

    // The element indices of an instance array in declared order: literal
    // bounds from the parser, or bounds evaluated in the specialization.
    std::vector<std::int64_t> compiled_instance_array_indices(
        const semantic::sv::Instance& instance,
        const semantic::SpecializedHirUnit& specialization);
    // Every combination of a multidimensional instance array's leading
    // indices, outermost first; one empty combination otherwise.
    std::vector<std::vector<std::int64_t>> compiled_instance_outer_indices(
        const semantic::sv::Instance& instance,
        const semantic::SpecializedHirUnit& specialization);
    std::optional<SystemVerilogAliasPlan>
    build_systemverilog_alias_plan(
        const semantic::SpecializedHirUnit& specialization,
        std::span<const semantic::DeclarationId> declarations,
        std::span<const semantic::sv::Alias> aliases);
    // A package variable is one design-global object (IEEE 1800-2017
    // 26.2): it is materialized once, as `package.name`, when first
    // referenced.
    std::optional<SignalId> compiled_systemverilog_package_variable_signal(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId declaration,
        const SystemVerilogPackedTypeResolver& packed_type_resolver,
        const SystemVerilogPackedDefaultResolver& packed_default_resolver,
        const SystemVerilogPackedFallbackResolver& packed_fallback_resolver);
    bool materialize_compiled_systemverilog_package_initializers();
    // The design-global container object of a package unpacked-array
    // variable, materialized on its first use.
    std::optional<ContainerObjectId>
    compiled_systemverilog_package_container_object(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId declaration,
        const SystemVerilogPackedTypeResolver& packed_type_resolver,
        const SystemVerilogPackedDefaultResolver& packed_default_resolver,
        const SystemVerilogPackedFallbackResolver& packed_fallback_resolver);
    // The design-global string object of a package or `$unit` string
    // variable, materialized on its first use.
    std::optional<StringObjectId>
    compiled_systemverilog_package_string_object(
        const semantic::SpecializedHirUnit& specialization,
        semantic::DeclarationId declaration,
        const SystemVerilogPackedTypeResolver& packed_type_resolver,
        const SystemVerilogPackedDefaultResolver& packed_default_resolver,
        const SystemVerilogPackedFallbackResolver& packed_fallback_resolver);
    void finalize_systemverilog_whole_aliases(
        SystemVerilogHirMaterialization& materialization);
    // The clocking blocks `blocks` of the unit or of one of its generated
    // scopes, materialized beneath `path`.
    void materialize_systemverilog_clocking_blocks(
        const semantic::sv::Unit& unit,
        std::span<const semantic::sv::ClockingBlock> blocks,
        const semantic::SpecializedHirUnit& specialization,
        const std::string& path,
        SignalMap& signals,
        std::vector<Process>& clocking_processes,
        const std::function<std::optional<SignalId>(
            semantic::DeclarationId)>& package_signal = { },
        std::optional<OccurrenceId> occurrence = std::nullopt);

    void add_systemverilog_alias_connections(
        const SystemVerilogAliasPlan& plan,
        std::string_view path,
        const SignalMap& signals,
        SpecializationInfo& specialization,
        std::optional<OccurrenceId> owner);

    struct CompiledBoundaryPort {
        std::string name;
        std::string type_name;
        // A VHDL port of STD_LOGIC or STD_LOGIC_VECTOR, by native identity
        // (PackedTypeMetadata::vhdl_std_logic_resolved).
        bool vhdl_std_logic_resolved { };
        // The STD.STANDARD type or subtype the port's type mark denotes
        // (SignalInfo::vhdl_standard_mark).
        support::StandardDeclaration vhdl_standard_mark {
            support::StandardDeclaration::none
        };
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        frontend::SystemVerilogScalarKind systemverilog_scalar {
            frontend::SystemVerilogScalarKind::None
        };
        bool signed_value { };
        bool packed_aggregate { };
        std::shared_ptr<VhdlArrayMetadata> vhdl_array;
        std::optional<frontend::PackedRange> packed_range;
        std::optional<frontend::IntegerRange> integer_range;
        frontend::PortDirection direction {
            frontend::PortDirection::Unknown
        };
        frontend::SourceSpan declaration_source;
        PackedLogic4 initial;
        // A SystemVerilog variable port keeps its own storage; it drives a
        // resolved actual as one source instead of aliasing it.
        bool variable_output { };
        // A SystemVerilog net port: with no driver its value is z (IEEE
        // 1800-2017 6.6), which it contributes to a resolved actual.
        bool systemverilog_net { };
    };

    std::optional<CompiledBoundaryPort>
    compiled_systemverilog_formal_boundary_port(
        const semantic::SpecializedHirUnit& child,
        const semantic::sv::Declaration& formal_declaration);
    std::optional<CompiledBoundaryPort> compiled_vhdl_formal_boundary_port(
        const semantic::SpecializedHirUnit& child,
        const semantic::vhdl::Declaration& declaration,
        frontend::PortDirection direction);

    // A native SystemC child marked as an HDL instance (mark_hdl_module):
    // instantiate its unit with the child's ports as the port map.
    // `enclosing`: the occurrence of the SystemC module whose child it is.
    void instantiate_systemc_hdl_child(
        const SystemCInstanceDescription& child,
        const ObjectMap& objects,
        OccurrenceId enclosing);
    // While a SystemC root is built, the channels its HDL descendants drive.
    std::vector<SignalId>* systemc_hdl_wakes_ { };

    // `owner`: the occurrence that owns a formal signal made for the port
    // (gate BE H5); none when that occurrence does not exist yet (the
    // caller records it) or the child is a SystemC module.
    std::optional<SignalId> connect_compiled_boundary_port(
        const CompiledBoundaryPort& port,
        SignalId actual,
        const std::string& path,
        frontend::SourceSpan connection_source,
        const Binding* binding,
        std::optional<OccurrenceId> owner);

    void note_boundary_driver(
        SignalId signal,
        const Binding* binding,
        const std::string& path,
        const frontend::SourceSpan& source);

    // The language of the design unit an instance statement stands in: the
    // language of the names of an instance path that unit declares.
    enum class BindingPartLanguage : std::uint8_t {
        vhdl,
        systemverilog,
        systemc,
    };
    // The project binding that names an elaborated instance path.
    struct BindingLookup {
        // The one binding that names the path, or nullptr.
        const Binding* binding { };
        // Two or more bindings name the path: FSIM-ELAB-BIND-010 is
        // reported (once per path), and the instance is not elaborated.
        bool duplicate { };
    };
    // The project binding of the elaborated instance path `path`, whose
    // parts after the nearest instance path above are names declared in a
    // design unit of `language` (the top unit's name included when there is
    // no instance path above). A binding names the path when each of its
    // parts names the path's part (support::binding_path_part_names): a
    // VHDL basic identifier ignoring case, a VHDL extended identifier and a
    // SystemVerilog or SystemC name exactly. The candidates are the bindings
    // of the path's folded key (support::binding_path_key), the case
    // variants of one path only.
    BindingLookup binding_for(
        const std::string& path, BindingPartLanguage language);
    // Whether `binding`, of the folded key of the elaborated path `path`,
    // names it: each part of the binding names the path's part as a name of
    // the language recorded for it (binding_path_parts_).
    [[nodiscard]] bool binding_names_path(
        const Binding& binding, const std::string& path) const;
    std::optional<UnitResolutionCandidate> compiled_instance_target(
        std::string_view parent_library,
        std::string_view name,
        const std::string& path,
        frontend::SourceSpan source,
        const Binding* binding,
        std::optional<semantic::CompiledUnitView> linked_target,
        bool linked_target_authoritative = false);

    const SystemCInstanceDescription* systemc_description(
        const std::string& path,
        std::string_view target,
        const frontend::SourceSpan& source);

    const SystemCInstanceDescription* construct_systemc_description(
        const semantic::sv::Instance& instance,
        const semantic::SpecializedHirUnit& parent,
        const std::string& path,
        std::string_view target);
    const SystemCInstanceDescription* construct_systemc_description(
        const semantic::vhdl::Instance& instance,
        const semantic::SpecializedHirUnit& parent,
        const std::string& path,
        std::string_view target);
    const SystemCInstanceDescription* construct_systemc_instance(
        const std::string& path,
        std::string_view target,
        const std::vector<SystemCConstructionParameter>& schema,
        const std::vector<std::optional<std::int64_t>>& actuals,
        std::size_t diagnostics_before,
        const frontend::SourceSpan& instance_source,
        std::string_view missing_actual_code,
        std::string_view invalid_value_code);
    // `occurrence`: the instance's own occurrence (gate BE H5).
    void instantiate_systemc(
        const SystemCInstanceDescription& instance,
        const std::string& path,
        SignalMap aliases,
        ObjectMap objects,
        OccurrenceId occurrence,
        bool native_child = false);

    bool instantiate_compiled_udp(
        const semantic::sv::UdpDeclaration& declaration,
        const semantic::sv::Instance& instance,
        const semantic::SpecializedHirUnit& specialization,
        const std::string& path,
        std::optional<std::int64_t> array_index,
        const SignalMap& parent_signals,
        const ReadOnlySignalSet& read_only_signals,
        const StringMap& parent_strings,
        const ReadOnlyStringSet& read_only_strings,
        const ContainerMap& parent_containers,
        const ReadOnlyContainerSet& read_only_containers,
        const Binding* binding,
        // The instantiating occurrence (gate BE H5).
        std::optional<OccurrenceId> owner);
    UdpTableId register_udp_table(UdpTableInfo table);
    UdpTableId normalized_udp_table(
        const semantic::sv::UdpDeclaration& declaration);

    void report(
        std::string code,
        std::string message,
        frontend::SourceSpan source,
        std::source_location where = std::source_location::current());
    // A warning (the design is accepted); dropped without a message list.
    void report_warning(
        std::string code, std::string message, frontend::SourceSpan source)
    {
        if (messages_ != nullptr) {
            messages_->push_back(frontend::Diagnostic {
                frontend::DiagnosticSeverity::Warning,
                std::move(code),
                std::move(message),
                std::move(source),
                { },
            });
        }
    }
    // FSIM-ELAB-HIR-001 for a statement or process the lowering failed
    // (`message` + the lowerer's rejection `detail`), except when it has no
    // rejection detail and the lowering already reported its error (every
    // elaboration diagnostic is an error) after `diagnostics_before`: that
    // line would only repeat it (F-K-V160).
    void report_hir_lowering_failure(
        std::size_t diagnostics_before,
        std::string message,
        const std::string& detail,
        frontend::SourceSpan source);

    semantic::ValidatedCompiledDesign validated_compiled_;
    const semantic::CompiledDesign* compiled_ { };
    // Whether any VHDL expression is an external name; computed once.
    std::optional<bool> compiled_vhdl_external_names_;
    ElaboratedDesign& design_;
    const CoverageHirContext* coverage_ { };
    // Per VHDL specialization, the signals its toggle-covered ports and
    // signals name.
    std::unordered_map<std::size_t, std::unordered_map<std::string, SignalId>>
        vhdl_toggle_coverage_signals_;
    // Under code coverage, the state machines each lowered process infers.
    CoverageFsmDrafts coverage_fsm_drafts_;
    // Under code coverage, the covered concurrent assignment each lowered
    // process evaluates.
    std::map<ProcessId, semantic::StatementId> coverage_concurrent_statements_;
    std::vector<Diagnostic>& diagnostics_;
    std::vector<frontend::Diagnostic>* messages_ { };
    // By folded instance path key (support::binding_path_key): the project
    // bindings of the paths that differ at most in the case of a part, in
    // the order given. A second binding of one exact path is reported when
    // the builder is made (FSIM-ELAB-BIND-010) and left out.
    std::unordered_map<std::string, std::vector<const Binding*>> bindings_;
    // The bindings kept in bindings_, in the order given.
    std::vector<const Binding*> binding_order_;
    // The bindings that named an elaborated path.
    std::unordered_set<const Binding*> used_bindings_;
    // The elaborated paths two or more bindings name (FSIM-ELAB-BIND-010).
    std::unordered_set<std::string> duplicate_bound_paths_;
    // Each binding's folded key and its prefixes that end at a part.
    std::unordered_set<std::string> binding_key_prefixes_;
    // Per elaborated instance path whose folded key is in
    // binding_key_prefixes_: the offset of its first part declared in the
    // unit holding its instance statement (0, the top unit's name, when no
    // recorded instance path is above it), and that unit's language.
    struct BindingPathParts {
        std::size_t start { };
        BindingPartLanguage language { };
    };
    std::unordered_map<std::string, BindingPathParts> binding_path_parts_;

    const semantic::sv::Unit*
        active_compiled_systemverilog_configuration_ { };
    std::string active_compiled_systemverilog_configuration_root_;
    // The design-statement cell the active configuration's root instance
    // instantiates; instance selectors name it as their first component
    // (IEEE 1800-2023 33.4.1.1).
    std::string active_compiled_systemverilog_configuration_cell_;
    // The library list a liblist clause of a configuration selected for an
    // instance, by configuration and configured instance path: the
    // instance's descendants inherit it (IEEE 1800-2023 33.4.1.5).
    std::map<std::pair<const semantic::sv::Unit*, std::string>,
        std::vector<std::string>>
        compiled_systemverilog_inherited_liblists_;
    struct ActiveCompiledSystemVerilogDefparam {
        DefparamChain target;
        std::string parameter;
        semantic::ExpressionId expression;
        semantic::SourceSpanId source;
        const semantic::SpecializedHirUnit* owner { };
        bool matched { };
        // The path of the scope whose body holds the defparam statement:
        // the scope of its value and of its VPI object (37.28 vpiDefParam).
        std::string owner_path;
        // The scope the path's first name resolves to, and the names of the
        // path's scopes below it (target is them, gate BE H3b).
        DefparamChain base;
        std::vector<std::string> below;
        // The path's scopes as written, for messages.
        std::string target_text;
        // The scope holding the defparam statement, by its names (gate BE
        // H5).
        DefparamChain owner_scope;
    };
    // A SystemVerilog instance being elaborated, as the upward search of a
    // defparam's first name sees it (IEEE 1800-2023 23.8, 23.10.1): its
    // scopes are its own path and its generate blocks' occurrences.
    struct DefparamScopeFrame {
        std::string path;
        const semantic::sv::Unit* unit { };
        const std::vector<hierarchy_sv_generate_detail::Occurrence>*
            occurrences { };
        std::string instantiating_scope;
        bool array_element { };
        bool top_level { };
        // The instance's occurrence (gate BE H3b).
        OccurrenceId occurrence;
        // The position of each generate block occurrence in `occurrences`
        // by its path (paths of one instance's collection are unique).
        std::unordered_map<std::string_view, std::size_t> generate_positions;
    };
    struct DefparamSegment {
        std::string name;
        std::vector<std::int64_t> indices;
        // The segment as a path component: the name and its indices.
        std::string text;
    };
    // The scope a defparam path's first name resolves to (its path and its
    // names, gate BE H3b), or nullopt when it names no scope.
    struct DefparamScope {
        std::string path;
        DefparamChain chain;
    };
    [[nodiscard]] std::optional<DefparamScope> resolve_defparam_target_scope(
        std::span<const DefparamSegment> segments,
        std::string_view defparam_scope) const;
    // The innermost generate block instance or instance array element that
    // holds a defparam of `defparam_scope` (IEEE 1800-2023 23.10.1), if any.
    [[nodiscard]] std::optional<DefparamScope> defparam_enclosing_hierarchy(
        std::string_view defparam_scope) const;
    // The names of occurrence `id` from its root (gate BE H3b).
    [[nodiscard]] DefparamChain occurrence_name_chain(OccurrenceId id) const;
    // The occurrence a name chain names from its root, as far as its
    // steps name occurrences (gate BE H5); `resolved` counts those steps.
    [[nodiscard]] std::optional<OccurrenceId> chain_occurrence(
        const DefparamChain& chain, std::size_t* resolved = nullptr) const;
    // The defparams' VPI records whose scopes are named by chains, resolved
    // by finalize() (gate BE H5).
    struct PendingParamAssignChains {
        std::uint32_t specialization { };
        std::size_t index { };
        DefparamChain parameter;
        DefparamChain holder;
    };
    std::vector<PendingParamAssignChains> pending_param_assign_chains_;
    // The names of the scope `scope` of the instance of frame `level`: the
    // instance's own path, or the path of one of its generate block
    // occurrences.
    [[nodiscard]] DefparamChain defparam_frame_scope_chain(
        std::size_t level, std::string_view scope) const;
    struct ActiveCompiledSystemVerilogBind {
        const semantic::sv::BindDirective* directive { };
        const semantic::sv::Unit* owner { };
    };
    std::vector<ActiveCompiledSystemVerilogDefparam>
        active_compiled_systemverilog_defparams_;
    // The binds in effect (BD2 E1 R2c): a stack the elaboration of each unit
    // pushes onto and truncates back (CompiledHierarchyContainerGuard), with
    // the positions of the binds by target spelling kept current by both
    // operations. The spelling views point into the bind directives, which
    // live in the compiled design.
    class ActiveBindStack final {
    public:
        using const_iterator
            = std::vector<ActiveCompiledSystemVerilogBind>::const_iterator;
        void push_back(const ActiveCompiledSystemVerilogBind& bind)
        {
            const auto position = items_.size();
            items_.push_back(bind);
            if (bind.directive != nullptr) {
                const std::string_view spelling {
                    bind.directive->target.spelling
                };
                by_spelling_[spelling].push_back(position);
                keys_.push_back(spelling);
            } else {
                keys_.push_back(std::nullopt);
            }
            verify();
        }
        // Truncates only: the guard restores the size it saw.
        void resize(const std::size_t size)
        {
            while (items_.size() > size) {
                if (keys_.back()) {
                    const auto found = by_spelling_.find(*keys_.back());
                    found->second.pop_back();
                    if (found->second.empty()) {
                        by_spelling_.erase(found);
                    }
                }
                keys_.pop_back();
                items_.pop_back();
            }
            verify();
        }
        [[nodiscard]] std::size_t size() const noexcept
        {
            return items_.size();
        }
        [[nodiscard]] const ActiveCompiledSystemVerilogBind& operator[](
            const std::size_t position) const noexcept
        {
            return items_[position];
        }
        /// The positions (increasing) of the binds whose target spelling is
        /// `spelling`; null when none.
        [[nodiscard]] const std::vector<std::size_t>* positions_with_spelling(
            const std::string_view spelling) const
        {
            const auto found = by_spelling_.find(spelling);
            return found == by_spelling_.end() ? nullptr : &found->second;
        }

    private:
        // Verify mode, after each change: the spelling index equals one built
        // again from the stack (gate BD2 K6, the one check of this index).
        void verify() const
        {
            if (!semantic::lookup_verify_enabled()) {
                return;
            }
            auto held = by_spelling_;
            if (semantic::lookup_corrupt_requested("active-binds")) {
                held[std::string_view { }].push_back(0U);
            }
            semantic::verify_index(
                "ActiveBindStack::by_spelling_", held, [&] {
                    std::unordered_map<std::string_view,
                        std::vector<std::size_t>>
                        fresh;
                    for (std::size_t position { }; position < items_.size();
                        ++position) {
                        if (items_[position].directive != nullptr) {
                            fresh[std::string_view {
                                items_[position].directive->target.spelling }]
                                .push_back(position);
                        }
                    }
                    return fresh;
                });
        }
        std::vector<ActiveCompiledSystemVerilogBind> items_;
        std::vector<std::optional<std::string_view>> keys_;
        std::unordered_map<std::string_view, std::vector<std::size_t>>
            by_spelling_;
    };
    ActiveBindStack active_compiled_systemverilog_binds_;

    const semantic::vhdl::Unit* active_compiled_vhdl_configuration_ { };
    const semantic::vhdl::BlockConfiguration*
        active_compiled_vhdl_inline_configuration_ { };
    std::string active_compiled_vhdl_configuration_identity_;
    std::optional<semantic::SourceSpanId>
        active_compiled_vhdl_configuration_source_;
    std::string active_compiled_vhdl_component_identity_;
    std::optional<semantic::SourceSpanId>
        active_compiled_vhdl_component_source_;
    std::optional<semantic::SourceSpanId>
        active_compiled_vhdl_component_declaration_source_;

    std::unordered_map<std::string, const SystemCInstanceDescription*>
        systemc_instances_;
    std::deque<SystemCInstanceDescription> owned_systemc_instances_;
    SystemCFactoryProvider* systemc_provider_ { };
    const std::vector<SystemCFactoryCandidate> systemc_candidates_;
    const std::vector<std::string> systemc_libraries_;
    const std::vector<std::string> search_libraries_;
    std::string active_root_;
    // The specialization classes (overlay_class) whose unit legality was
    // validated, and the diagnostics reported for them.
    std::unordered_set<std::uint32_t> validated_systemverilog_overlay_classes_;
    std::set<std::tuple<std::string, std::uint32_t, std::string>>
        reported_systemverilog_unit_diagnostics_;

    std::vector<SelectedSystemVerilogClass>
        selected_systemverilog_classes_;
    std::unordered_set<std::string> used_systemc_instances_;
    std::unordered_set<std::string> instance_paths_;
    std::unordered_map<std::string, UdpTableId> udp_table_by_identity_;

    SystemVerilogInterfaceHandleMap systemverilog_interface_handles_;
    // The occurrence of the VHDL design entity instance being elaborated,
    // and the occurrence whose declarations materialize_compiled_vhdl_
    // declaration is making now (none for a package instance copy, whose
    // objects are keyed by the package instance; Block H1/H2).
    std::optional<OccurrenceId> active_vhdl_instance_occurrence_;
    std::optional<OccurrenceId> vhdl_storage_occurrence_;
    // The occurrence that owns the objects materialize_compiled_vhdl_
    // declaration makes now (gate BE H5): the region's occurrence, a
    // package's, or a package instance scope inside either. Set with
    // vhdl_storage_occurrence_ by each region materializer; it stays set
    // where storage keys drop the occurrence (package instance copies).
    std::optional<OccurrenceId> vhdl_object_owner_;
    // Sets an occurrence slot for one synchronous activation.
    struct OccurrenceSlotScope {
        std::optional<OccurrenceId>& slot;
        std::optional<OccurrenceId> saved;
        OccurrenceSlotScope(std::optional<OccurrenceId>& target,
            const std::optional<OccurrenceId> value)
            : slot(target), saved(target)
        {
            slot = value;
        }
        OccurrenceSlotScope(const OccurrenceSlotScope&) = delete;
        OccurrenceSlotScope& operator=(const OccurrenceSlotScope&) = delete;
        ~OccurrenceSlotScope() { slot = saved; }
    };
    // The occurrence of each package unit (by UnitId value; Block H1).
    std::unordered_map<std::uint32_t, OccurrenceId> package_occurrences_;
    // The occurrence of `unit`, a package, made on first use.
    OccurrenceId package_occurrence(semantic::UnitId unit, std::string_view path);
    // The instance that defines each subroutine a modport exports, keyed
    // "<interface handle>:<name>" (IEEE 1800-2017 25.7.3).
    InterfaceExportMap systemverilog_interface_exports_;
    std::unordered_map<std::string,
        std::vector<std::pair<std::string, std::string>>>
        systemverilog_interface_parameter_identities_;
    // Each interface instance's type parameter actuals, by parameter name,
    // for the hidden type parameters bound through an interface port.
    std::unordered_map<std::string,
        std::unordered_map<std::string, semantic::SpecializedHirActualIdentity>>
        systemverilog_interface_type_actuals_;
    std::unordered_map<std::string, SystemVerilogInterfaceInstanceType>
        systemverilog_interface_types_;
    // Each instance's and loop-generate iteration's specialization; an
    // interface's is reserved before the instantiating unit's processes
    // lower calls through it.
    std::unordered_map<std::string,
        std::shared_ptr<const semantic::SpecializedHirUnit>>
        systemverilog_instance_specializations_;
    // The same tables by occurrence (gate BE H2/H3).
    OccurrenceInterfaceTables occurrence_interface_tables_;
    // The elements of each interface instance array, by the array's naming
    // parent and name, in elaboration order: row-major, leftmost first
    // (IEEE 1800-2023 23.3.3.5; gate BE H6).
    std::unordered_map<OccurrenceNameKey, std::vector<OccurrenceId>,
        OccurrenceNameKeyHash>
        interface_array_elements_;
    // The element indices of each interface port array, in element order,
    // by its port (25.5; gate BE H6).
    std::unordered_map<InterfacePortKey,
        std::vector<std::vector<std::int64_t>>, InterfacePortKeyHash>
        interface_port_array_indices_;
    // The modport each interface port restricts its instance to (25.5;
    // empty when unrestricted), by its port (gate BE H6).
    std::unordered_map<InterfacePortKey, std::string, InterfacePortKeyHash>
        interface_port_views_;
    // The source-token ordinal of the continuous assignment each concurrent
    // process was lowered from, by process: its place among the static
    // processes of its instance (IEEE 1800-2023 18.14.1).
    std::unordered_map<runtime::simir::ProcessId, std::uint64_t>
        concurrent_source_orders_;
    // The paths of the module, interface and program instances (not of
    // generated scopes): each has classes of its own (IEEE 1800-2023 6.22).
    std::unordered_set<std::string> systemverilog_design_element_instances_;
    // The classes declared directly in each unit (outside generates and
    // without parameters of their own), by unit id.
    std::optional<std::unordered_map<std::uint32_t, std::vector<std::string>>>
        systemverilog_unit_classes_;
    // The classes of selected generate alternatives already reported as
    // dropped by the class specializer (FSIM-SV-CLASS-033).
    std::unordered_set<std::string> dropped_generated_classes_reported_;
    // The last name component of every SystemVerilog disable target, and
    // the labels of named blocks and tasks it may name.
    struct SystemVerilogDisableLabels {
        std::unordered_set<std::string> targets;
        std::unordered_set<std::string> declared;
    };
    std::optional<SystemVerilogDisableLabels> systemverilog_disable_labels_;
    [[nodiscard]] const SystemVerilogDisableLabels&
    systemverilog_disable_labels();
    std::uint64_t next_systemverilog_interface_handle_ { 1 };
    std::unordered_set<std::string>
        systemverilog_interface_port_paths_;
    // The element index suffixes (`[i][j]`), left to right, of an
    // interface port array.
    std::unordered_map<std::string, std::vector<std::string>>
        systemverilog_interface_array_indices_;
    std::unordered_map<std::string, std::string>
        systemverilog_interface_modport_views_;
    std::unordered_map<std::string, SignalId>
        systemverilog_clocking_event_signals_;
    // Each clocking block's clocking event signal, by its occurrence and
    // name (the clockvar key with no member; gate BE H6).
    std::unordered_map<ClockvarKey, SignalId, ClockvarKeyHash>
        clocking_block_events_;
    std::unordered_set<std::string>
        systemverilog_read_only_interface_member_paths_;

    std::vector<std::string> stack_;
    // The SystemVerilog instances being elaborated, outermost first.
    std::vector<DefparamScopeFrame> defparam_scope_frames_;
    std::vector<std::string> top_level_names_;
    // The applied external defparams (the first entries of
    // active_compiled_systemverilog_defparams_) and their owners.
    std::vector<ExternalSystemVerilogDefparam> external_defparams_;
    std::vector<ExternalSystemVerilogDefparam> deferred_external_defparams_;
    // Every instantiation is charged to this budget, so a recursion whose
    // actuals change on every level still stops.
    static constexpr std::uint64_t maximum_instance_work_units
        = 64U * 1024U * 1024U;
    std::uint64_t instance_work_units_used_ { };
    std::unordered_map<SignalId, std::vector<std::string>>
        boundary_driver_paths_;
    std::unordered_set<SignalId> vhdl_unprotected_shared_signals_;
    // A one-shot elaboration program already run: its operations with the
    // signals renumbered densely, the renumbered signals in the order the
    // operations name them, the values and kinds of those signals before
    // the run, and the value it left in its result. The interpreter is
    // deterministic, so the same program run on the same values leaves the
    // same value; an instance of a unit evaluates the same constant
    // initializer as every other instance with the same generic values.
    struct VhdlElaborationProgramMemo {
        runtime::simir::Process program;
        std::vector<SignalId> signal_sequence;
        std::vector<std::pair<PackedLogic4, runtime::simir::ValueKind>> inputs;
        SignalId result { };
        PackedLogic4 value;
        // The error of a run that failed (its operation budget exhausted):
        // the same program on the same inputs fails again.
        std::optional<std::string> failure;
        // The reports the run issued (a kept program whose reports are
        // collected), issued again by each hit.
        std::vector<VhdlElaborationReport> reports;
    };
    // By operation count, signal count and register count.
    std::map<std::tuple<std::size_t, std::size_t, std::size_t>,
        std::vector<VhdlElaborationProgramMemo>>
        vhdl_elaboration_program_memo_;
    std::size_t vhdl_elaboration_program_memo_entries_ { };
    // Static storage of SystemVerilog task and function locals and formals:
    // every caller writes it procedurally, whatever the calling context.
    std::unordered_set<SignalId> static_callable_signals_;
    std::unordered_map<std::uint32_t, std::optional<SignalId>>
        vhdl_package_constant_signals_;
    // The signals of compiled_vhdl_held_generic_signal, by instance path and
    // generic.
    std::map<std::pair<std::string, semantic::DeclarationId>, SignalId>
        vhdl_held_generic_signals_;
    std::unordered_map<std::uint32_t, std::optional<SignalId>>
        systemverilog_package_variable_signals_;
    std::vector<semantic::UnitId> systemverilog_package_units_;
    // Whether the packages' parameters were recorded for VPI with an
    // earlier specialization (IEEE 1800-2023 37.10).
    bool vpi_package_parameters_recorded_ { };
    // The HIR cast expressions to a named type, collected once for the VPI
    // typespec of each cast (IEEE 1800-2023 6.24.1, 37.59).
    bool vpi_cast_expressions_collected_ { };
    std::vector<const semantic::sv::Expression*> vpi_cast_expressions_;
    // The HIR calls and names that spell the name of a let declaration of
    // the design, collected with the casts; each is resolved per
    // specialization (IEEE 1800-2023 11.12, 37.57).
    std::vector<const semantic::sv::Expression*> vpi_let_candidates_;
    std::vector<PendingSystemVerilogPackageInitializer>
        systemverilog_package_initializers_;
    // Set by the string and container declaration materializers when a
    // package variable's initializer is not an elaboration constant: it
    // then runs as a package startup action.
    bool package_object_initializer_pending_ { };
    // Set while a package variable that is not a packed value is
    // materialized: its initializer may run as a package startup action.
    bool package_object_initializer_allowed_ { };
    // The initializer reads a variable or calls a function, so the
    // materializers do not fold it (IEEE 1800-2023 6.8, 10.5).
    bool package_object_initializer_forced_ { };
    std::unordered_map<std::uint32_t, ContainerObjectId>
        systemverilog_package_container_objects_;
    std::unordered_map<std::uint32_t, StringObjectId>
        systemverilog_package_string_objects_;
    std::vector<std::pair<std::string, std::string>> root_generic_overrides_;
    std::vector<TimingGenericAnnotation> timing_generic_annotations_;
    std::vector<VitalWireLocations> vital_wire_locations_;
    // Applies the timing generic annotations of the instance `path` to the
    // generic actuals of its VHDL entity (hierarchy_packages.cpp).
    void apply_compiled_vhdl_timing_annotations(const std::string& path,
        const semantic::vhdl::Unit& entity,
        std::vector<semantic::SpecializedHirActualIdentity>& actuals);
    // None when a generic has no value (FSIM-ELAB-GENERIC-012 reported):
    // the root is not elaborated further.
    std::optional<std::vector<semantic::SpecializedHirActualIdentity>>
    compiled_vhdl_root_generic_actuals(const semantic::vhdl::Unit& root);
    [[nodiscard]] std::vector<semantic::SpecializedHirActualIdentity>
    compiled_systemverilog_root_parameter_actuals(
        const semantic::sv::Unit& root);
    struct PackageObjectBindings {
        SignalMap signals;
        ContainerMap containers;
        // Objects of a generic-mapped package copy in the package (4.9):
        // bound by this declaration (vhdl_package_object_key).
        std::optional<semantic::DeclarationId> copy;
    };
    std::optional<std::vector<semantic::DeclarationId>>
        vhdl_package_objects_;
    std::unordered_map<std::uint32_t, PackageObjectBindings>
        vhdl_package_object_bindings_;
    // Package objects being materialized, or whose materialization failed.
    std::unordered_set<std::uint32_t> vhdl_package_objects_pending_;
    // A signal's resolver: a native resolution (a project binding's
    // resolver, or IEEE.STD_LOGIC_1164 RESOLVED, IEEE 1076-2019 16.7), a
    // VHDL resolution function designator, or a VHDL record subtype's
    // element resolutions (IEEE 1076-2008 6.3), which have no designator.
    struct SignalResolver {
        std::optional<project::BindingResolver> native;
        std::string designator;
        bool record_resolution { };
    };
    std::unordered_map<SignalId, SignalResolver> resolver_by_signal_;
    // The out and buffer ports some expression reads, found on first use.
    std::optional<std::unordered_set<std::uint32_t>> vhdl_read_output_ports_;
    // An inout formal whose effective value is converted from its actual,
    // and the signal holding its driving value (IEEE 1076-2008 14.7.3.2):
    // the formal's out-side conversion reads that signal.
    std::unordered_map<SignalId, SignalId> vhdl_formal_driving_mirrors_;
    // An out or inout port associated with a resolved VHDL actual: the
    // instance it belongs to and its default, which is the initial value of
    // the port's drivers (IEEE 1076-2008 6.5.2, 14.7.3.2).
    // The two adapters of an inout formal materialized as its own signal:
    // the input adapter copies the actual's effective value into the formal,
    // the output adapter drives the actual with the formal's value.
    struct VhdlInoutAdapters {
        SignalId formal { };
        ProcessId input { };
        ProcessId output { };
    };
    std::vector<VhdlInoutAdapters> vhdl_inout_adapters_;
    // An out, inout or buffer formal that shares its actual's storage: the
    // instance path (output text only), the port's default, and the
    // elaborated instance of the port (its specialization), which decides
    // the drivers inside it (IEEE 1076-2019 14.7.2).
    struct VhdlPortSource {
        std::string instance;
        std::optional<PackedLogic4> initial;
        // The instance's occurrence (gate BE H5).
        std::optional<OccurrenceId> occurrence;
        SpecializationId specialization {
            std::numeric_limits<SpecializationId>::max()
        };
    };
    std::unordered_map<SignalId, std::vector<VhdlPortSource>>
        vhdl_port_sources_;
    // The port sources in the order they were recorded (signal, position in
    // its vector). The instance being elaborated next takes the ones from
    // `vhdl_port_sources_untagged_` on: they are its ports
    // (tag_vhdl_port_sources).
    std::vector<std::pair<SignalId, std::size_t>> vhdl_port_source_log_;
    std::size_t vhdl_port_sources_untagged_ { };
    void record_vhdl_port_source(SignalId actual, VhdlPortSource source);
    void tag_vhdl_port_sources(SpecializationId specialization);
    // The instance each VHDL instance was elaborated in (its parent), by
    // specialization; the maximum for a root. The instances being
    // elaborated, innermost last.
    std::vector<SpecializationId> vhdl_specialization_parents_;
    std::vector<SpecializationId> vhdl_instantiation_stack_;
    // Whether a package declares a generic clause (an uninstantiated
    // package, IEEE 1076-2019 4.7), by unit, decided once per package
    // (vhdl_generic_package).
    std::unordered_map<std::uint32_t, bool> vhdl_generic_packages_;
    [[nodiscard]] bool vhdl_generic_package(const semantic::vhdl::Unit& package);
    // SystemVerilog nets on a VHDL std_logic inout, kept in nine values so a
    // VHDL 'L', 'H' or 'W' is weak on them (connect_compiled_boundary_port).
    std::vector<SignalId> vhdl_inout_nine_value_nets_;
    struct PendingVhdlResolver {
        semantic::DeclarationId body;
        semantic::SourceSpanId source;
        std::shared_ptr<const semantic::SpecializedHirUnit> specialization;
        // A record of resolved elements resolves each on its own.
        std::vector<VhdlResolverSegment> segments;
    };
    std::map<SignalId, PendingVhdlResolver> vhdl_function_resolvers_;
    // A scalar port whose subtype's range is not alias-safe for its
    // association's direction stays its actual's signal; the values the
    // boundary passes are checked by a check signal (no readers) whose
    // port conversion reads the actual in each update phase and checks the
    // range the boundary requires: the formal's for values passed in, the
    // actual's for values passed out (IEEE 1076-2008 14.7.3; owner 11-23:
    // a run-time check, never a rejection). One per actual and range; the
    // checks are ordinary conversions, no per-write kernel hook.
    std::unordered_set<SignalId> vhdl_port_check_signals_;
    std::map<std::tuple<SignalId, std::int64_t, std::int64_t, bool>, SignalId>
        vhdl_port_check_of_;
    // The boundaries (child path, formal) given such a check: their port
    // validation reports no static range error.
    std::unordered_set<std::string> vhdl_checked_port_boundaries_;
    // The anchor of the shared variable each VHDL variable port (keyed by
    // its lowercase instance path and name) denotes.
    std::unordered_map<std::string, ContainerObjectId>
        vhdl_variable_port_anchors_;
    // The same by the port's occurrence and formal declaration (Block H2).
    std::unordered_map<DeclarationStorageKey, ContainerObjectId,
        DeclarationStorageKeyHash>
        vhdl_variable_port_anchor_by_formal_;
    // Guarded signals: 1 for bus, 2 for register (IEEE 1076-2008 6.4.2.3).
    std::unordered_map<SignalId, std::uint8_t> vhdl_guarded_signal_kinds_;
    std::unordered_map<std::string, ResolutionKind>
        vhdl_resolution_kinds_;
    // Nets of user-defined nettypes with a resolution function (IEEE
    // 1800-2023 6.6.7): the function and the specialization it is lowered
    // in, shared by the nets of one instance.
    struct PendingSystemVerilogResolver {
        semantic::DeclarationId function;
        semantic::SourceSpanId source;
        std::shared_ptr<const semantic::SpecializedHirUnit> specialization;
        // The net is an array of nets of the nettype, which resolve only as
        // its elements (rewrite_eligible_element_net_families, or each from
        // its own drivers in one program), `elements` of them (0 when its
        // dimensions are not known).
        bool array { };
        std::size_t elements { };
    };
    std::map<SignalId, PendingSystemVerilogResolver>
        systemverilog_function_resolvers_;
    // Arrays of such nets, split into their elements: their aggregate
    // views (rewrite_eligible_element_net_families).
    std::set<SignalId> systemverilog_nettype_array_proxies_;
    // Nets of nettypes without one: at most one driver each.
    std::map<SignalId, semantic::SourceSpanId>
        systemverilog_unresolved_nettype_nets_;
    std::unordered_map<std::uint32_t, SystemVerilogNettypeFunction>
        systemverilog_nettype_functions_;
    const semantic::SpecializedHirUnit*
        systemverilog_resolver_specialization_key_ { };
    std::string systemverilog_resolver_specialization_path_;
    std::shared_ptr<const semantic::SpecializedHirUnit>
        systemverilog_resolver_specialization_;
    // The units whose nettype functions are registered (BD2 E1 R2: a set).
    std::unordered_set<std::uint32_t>
        systemverilog_resolution_unit_registrations_;

    struct ContainerBoundaryDriver {
        std::string path;
        std::optional<std::pair<std::int32_t, std::int32_t>>
            selected_interval;
    };
    std::unordered_map<ContainerObjectId,
        std::vector<ContainerBoundaryDriver>>
        container_boundary_driver_paths_;
    std::unordered_map<StringObjectId, std::vector<std::string>>
        string_boundary_driver_paths_;

    struct ProcessOperationRepresentatives {
        std::vector<ProcessId> all;
        // The same, by a hash of the template fields
        // ProcessProgramTemplate::matches compares (equal templates hash
        // alike): a template instance can share only with a representative
        // its template matches, and distinct source statements never match
        // (their expression profiles hold their source locations).
        std::unordered_map<std::size_t, std::vector<ProcessId>> by_template;
    };
    std::map<ProcessOperationGroupingKey, ProcessOperationRepresentatives>
        process_operation_representatives_;
    // The representative an instance of each template last shared with;
    // tried first (instances of one template almost always share with it).
    std::unordered_map<const runtime::simir::ProcessProgramTemplate*, ProcessId>
        representative_of_template_;
    OperationList::Storage operation_scratch_;
    std::vector<ConcurrentProcessTemplate> concurrent_process_templates_;
    bool lowering_census_enabled_ { };
    bool merge_constant_drivers_ { true };
    // VHDL validation depends only on the unit, its entity and the
    // specialization actuals. Combinations that validated without any
    // diagnostic skip validation when another instance repeats them.
    // Value actuals that differ only in their association's source span and
    // expression are the same here (the identity encodes the value; each
    // instance's association has its own ids). Hashed by unit, entity,
    // declarations and the actuals' declarations, identities and forms.
    struct CleanVhdlValidation {
        std::uint32_t unit { };
        const semantic::vhdl::Unit* entity { };
        std::vector<semantic::SpecializedHirActualIdentity> actuals;
        // Type validation alone (interface step) or the full declaration set.
        bool declarations { };
    };
    [[nodiscard]] bool clean_vhdl_validation(semantic::UnitId unit,
        const semantic::vhdl::Unit* entity,
        const std::vector<semantic::SpecializedHirActualIdentity>& actuals,
        bool declarations) const;
    void record_clean_vhdl_validation(semantic::UnitId unit,
        const semantic::vhdl::Unit* entity,
        const std::vector<semantic::SpecializedHirActualIdentity>& actuals,
        bool declarations);
    std::unordered_map<std::size_t, std::vector<CleanVhdlValidation>>
        clean_vhdl_validations_;
    // VHDL interface specializations kept as made (copies share their
    // memos), the most recently used first, at most
    // vhdl_specialization_memo_donor_limit per unit: a later one equal to one
    // of them up to the provenance of value actuals takes its resolution
    // memos, so equal instances resolve each subtype once
    // (share_resolution_memos). The bound keeps distinct instances from
    // holding every specialization's memos for the whole elaboration.
    static constexpr std::size_t vhdl_specialization_memo_donor_limit { 8U };
    struct VhdlSpecializationMemoDonor {
        std::size_t hash { };
        semantic::SpecializedHirUnit unit;
    };
    std::unordered_map<std::uint32_t, std::vector<VhdlSpecializationMemoDonor>>
        vhdl_specialization_memo_donors_;
    void share_vhdl_specialization_memos(
        semantic::SpecializedHirUnit& specialization);
    // The package template spec/body diagnostics of
    // validate_compiled_vhdl_subprograms, which no instance changes.
    std::optional<std::vector<CompiledVhdlSubprogramDiagnostic>>
        package_template_diagnostics_;
    std::size_t vhdl_process_lower_requests_ { };
    std::size_t vhdl_process_template_occurrences_ { };
    std::size_t vhdl_process_template_hits_ { };
    std::size_t vhdl_process_template_misses_ { };
    std::size_t vhdl_process_template_rejections_ { };
    // REPLAN R5 S3 census: class lowerings, class replays, refusals.
    std::size_t vhdl_class_lowerings_ { };
    std::size_t vhdl_class_replays_ { };
    std::size_t vhdl_class_refusals_ { };
    std::size_t vhdl_class_unverified_ { };
    /// Verify mode: ordinary VHDL template replays compared with the
    /// occurrence's own lowering, and those holding an operation the
    /// comparison cannot follow (vhdl_replay_difference).
    std::size_t vhdl_replay_verified_ { };
    std::size_t vhdl_replay_unverified_ { };
    std::uint64_t vhdl_process_template_lower_cpu_ns_ { };
    std::size_t vhdl_generated_process_lower_requests_ { };
    std::size_t systemverilog_process_lower_requests_ { };
    std::size_t systemverilog_generated_process_lower_requests_ { };
    std::size_t systemverilog_generated_process_occurrences_ { };
    std::size_t systemverilog_generated_process_templates_lowered_ { };
    std::size_t systemverilog_generated_process_template_replays_ { };
    std::size_t systemverilog_generated_process_template_rejections_ { };
    std::size_t systemverilog_ordinary_process_template_occurrences_ { };
    std::size_t systemverilog_ordinary_process_template_lower_requests_ { };
    std::size_t systemverilog_ordinary_process_templates_lowered_ { };
    std::size_t systemverilog_ordinary_process_template_replays_ { };
    std::size_t systemverilog_ordinary_process_template_rejections_ { };
    std::size_t systemverilog_clocking_process_occurrences_ { };
    std::size_t vhdl_lowerer_generated_processes_ { };
    std::size_t systemverilog_lowerer_generated_processes_ { };
    std::size_t vhdl_port_input_actual_occurrences_ { };
    std::size_t vhdl_port_output_actual_occurrences_ { };
    std::size_t vhdl_generated_concurrent_occurrences_ { };
    std::size_t vhdl_concurrent_template_occurrences_ { };
    std::size_t systemverilog_concurrent_occurrences_ { };
    std::size_t systemverilog_generated_concurrent_occurrences_ { };
    std::size_t systemverilog_generated_concurrent_replays_ { };
    std::size_t concurrent_template_misses_ { };
    std::size_t concurrent_template_hits_ { };
    std::size_t concurrent_template_iteration_hits_ { };
    std::size_t concurrent_template_rejections_ { };
    std::uint64_t concurrent_template_lower_cpu_ns_ { };
    /// The template census (record_template_reason), by concurrent (0) or
    /// process (1) occurrence; and the operations exact entries refused, by
    /// occurrence kind and operation group and alternative, with the
    /// operation's type name for the report.
    std::array<std::array<std::size_t,
                   static_cast<std::size_t>(TemplateCensusReason::count)>, 2>
        template_reason_counts_ { };
    std::array<std::array<std::size_t,
                   static_cast<std::size_t>(OverlayDifference::count)>, 2>
        template_overlay_differences_ { };
    std::map<std::tuple<bool, std::size_t, std::size_t>,
        std::pair<std::string, std::size_t>>
        template_refused_operations_;
    /// The last element is the overlay class: only templates lowered in the
    /// same overlay class can be replayed, so lookups never scan the others.
    using SystemVerilogConcurrentProcessTemplateKey = std::tuple<
        semantic::UnitId,
        semantic::StatementId,
        frontend::Language,
        std::uint32_t>;
    std::map<SystemVerilogConcurrentProcessTemplateKey,
        std::vector<SystemVerilogConcurrentProcessTemplate>>
        systemverilog_concurrent_process_templates_;
    using SystemVerilogProcessTemplateKey = std::tuple<
        semantic::UnitId,
        semantic::ProcessId,
        frontend::Language,
        bool,
        SystemVerilogGeneratedProcessIdentity>;
    std::map<SystemVerilogProcessTemplateKey,
        std::vector<SystemVerilogProcessTemplate>>
        systemverilog_process_templates_;
    // Generate occurrences of one unit under one template-equivalent overlay,
    // with paths relative to the instance (collect_generate_occurrences).
    struct GenerateOccurrenceTemplate {
        std::uint32_t overlay_class { };
        std::vector<hierarchy_sv_generate_detail::Occurrence> occurrences;
    };
    // Template-equivalence classes of overlays
    // (same_systemverilog_template_overlay); overlay_class gives a
    // specialization's class, or no_overlay_class when it matches nothing.
    static constexpr std::uint32_t no_overlay_class = 0xffffffffU;
    // Shared by the VHDL lowerers this builder creates.
    VhdlLoweringIndex vhdl_lowering_index_;
    // By bound_vhdl_verification_key: the verification units bound to that
    // entity or entity and architecture; built on first use.
    std::optional<std::unordered_map<std::string,
        std::vector<const semantic::vhdl::Unit*>>> vhdl_verification_units_;
    std::vector<semantic::SpecializedHirOverlay> overlay_classes_;
    // Per class, the constant results its specializations share when their
    // overlay determines them (null otherwise).
    std::vector<std::shared_ptr<SpecializationConstants>>
        overlay_class_constants_;
    // The classes of each unit, by unit ID.
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>>
        overlay_classes_of_unit_;
    [[nodiscard]] std::uint32_t overlay_class(
        const semantic::SpecializedHirUnit& specialized);
    std::map<semantic::UnitId, std::vector<GenerateOccurrenceTemplate>>
        generate_occurrence_templates_;
    std::size_t systemverilog_concurrent_template_misses_ { };
    std::size_t systemverilog_concurrent_template_hits_ { };
    std::size_t systemverilog_concurrent_template_rejections_ { };
    std::size_t systemverilog_concurrent_templates_lowered_ { };
    std::size_t systemverilog_concurrent_templates_replayed_ { };

    // BD2 E1 R2 (worker W3). A UDP-holder unit by (primitive, normalized
    // library, source), built once from the unit table.
    std::map<std::tuple<std::string, std::string, std::uint32_t>,
        semantic::UnitId>
        udp_holder_unit_by_key_;
    bool udp_holder_units_built_ { };
    // The first external defparam by (source, owner scope); rebuilt by
    // set_external_defparams, the only writer of external_defparams_.
    std::map<std::pair<std::uint32_t, DefparamChain>, std::size_t>
        external_defparam_first_by_key_;
    // The elaborated info record of a container object. Object ids are
    // positions of the info table (each writer pushes an info record whose
    // id is container_objects_.size(), next to the object itself, and the
    // direct readers of container_object_info_ index by id); null when the
    // id is outside the table or the record there has another id.
    [[nodiscard]] const ContainerObjectInfo* container_object_info_for(
        const ContainerObjectId id) const noexcept
    {
        const auto position = static_cast<std::size_t>(id);
        return position < design_.container_object_info_.size()
                && design_.container_object_info_[position].id == id
            ? &design_.container_object_info_[position]
            : nullptr;
    }
};

} // namespace fsim::elaboration
