// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/support/dpi_identity.hpp"
#include "fsim/support/rare_vector.hpp"
#include "fsim/support/uvm_role.hpp"
#include "fsim/support/vhdl_standard_package_form.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::frontend {

/// Owning HIR for one SystemVerilog covergroup declaration.
///
/// Covergroups remain declarations within compilation-unit, package, module,
/// interface, program, or class scopes. Semantic passes populate canonical
/// identities and per-instance specialization state without replacing source
/// spellings.
enum class SystemVerilogCovergroupOwnerKind { DesignUnit,
    Class };

struct SystemVerilogCovergroupFormal {
    PortDirection direction { PortDirection::Unknown };
    bool const_ref { };
    std::vector<Token> type_tokens;
    std::string name;
    std::optional<Token> name_token;
    SourceSpan name_span;
    std::vector<Token> default_tokens;
    SourceSpan span;
};

enum class SystemVerilogCovergroupSamplingKind { Event,
    WithFunctionSample };

struct SystemVerilogCovergroupSampling {
    SystemVerilogCovergroupSamplingKind kind {
        SystemVerilogCovergroupSamplingKind::Event
    };
    std::vector<Token> tokens;
    // The events of a sampling event, read as an event control's (19.3,
    // 9.4.2).
    std::vector<Sensitivity> events;
    // The `iff` guard of a sampling control of one event (9.4.2.3).
    std::optional<Expression> event_guard;
    std::vector<SystemVerilogCovergroupFormal> formals;
    SourceSpan span;
};

enum class SystemVerilogCovergroupOptionScope { Instance,
    Type };

struct SystemVerilogCovergroupOptionAssignment {
    SystemVerilogCovergroupOptionScope scope {
        SystemVerilogCovergroupOptionScope::Instance
    };
    std::string name;
    std::optional<Token> name_token;
    SourceSpan name_span;
    std::vector<Token> value_tokens;
    std::optional<std::uint64_t> evaluated_value;
    std::optional<std::uint64_t> evaluated_real_bits;
    // The value of a string option (name, comment) given as a string
    // literal.
    std::optional<std::string> evaluated_text;
    // The value of an instance option the definition assigns from a
    // non-constant expression, evaluated when the covergroup is
    // instantiated (IEEE 1800-2023 19.7).
    Expression value_expression;
    bool inherited { };
    SourceSpan span;
};

enum class SystemVerilogCoverageDeclarationKind { Coverpoint,
    Cross };

enum class SystemVerilogCoverageReferenceKind {
    ConstructorFormal,
    SampleFormal,
    OwnerObject,
    Coverpoint,
    Qualified
};

struct SystemVerilogCoverageReference {
    SystemVerilogCoverageReferenceKind kind {
        SystemVerilogCoverageReferenceKind::OwnerObject
    };
    std::string canonical_name;
    std::vector<Token> tokens;
    SourceSpan span;
};

struct SystemVerilogCoverageCrossOperand {
    std::string name;
    std::vector<Token> tokens;
    SourceSpan span;
    std::optional<std::size_t> resolved_declaration_index;
    bool implicit_coverpoint { };
};

enum class SystemVerilogCoverageBinKind {
    Regular,
    Ignore,
    Illegal,
};

enum class SystemVerilogCoverageBinSelection {
    Explicit,
    Automatic,
    Default,
    DefaultSequence,
};

struct SystemVerilogCoverageBinValue {
    std::vector<Token> tokens;
    std::optional<std::int64_t> exact_value;
    std::optional<std::int64_t> range_left;
    std::optional<std::int64_t> range_right;
    std::uint64_t wildcard_value { };
    std::uint64_t wildcard_mask { };
    std::uint32_t width { };
    bool wildcard { };
    SourceSpan span;
    // Canonical MSB-first planes for values wider than the legacy scalar
    // projection. Empty planes select the scalar fields above.
    std::string exact_bits;
    std::string exact_unknown_bits;
    std::string range_left_bits;
    std::string range_right_bits;
    std::string wildcard_value_bits;
    std::string wildcard_mask_bits;
    bool exact_signed { };
    bool range_left_signed { };
    bool range_right_signed { };
    std::optional<std::uint64_t> exact_real_bits;
    std::optional<std::uint64_t> range_left_real_bits;
    std::optional<std::uint64_t> range_right_real_bits;
    bool range_left_inclusive { true };
    bool range_right_inclusive { true };
    // A `$` bound is the coverpoint's minimum or maximum value (19.5.1);
    // the matching bound then holds the other end.
    bool range_left_open { };
    bool range_right_open { };
};

enum class SystemVerilogCoverageTransitionRepetitionKind {
    None,
    Consecutive,
    Goto,
    Nonconsecutive,
};

struct SystemVerilogCoverageTransitionRepetition {
    SystemVerilogCoverageTransitionRepetitionKind kind {
        SystemVerilogCoverageTransitionRepetitionKind::None
    };
    std::uint32_t minimum { 1U };
    std::optional<std::uint32_t> maximum { 1U };
    SourceSpan span;
};

struct SystemVerilogCoverageTransitionStep {
    std::vector<SystemVerilogCoverageBinValue> values;
    SystemVerilogCoverageTransitionRepetition repetition;
    SourceSpan span;
};

struct SystemVerilogCoverageTransitionDelay {
    std::uint32_t minimum { 1U };
    std::uint32_t maximum { 1U };
    SourceSpan span;
};

struct SystemVerilogCoverageTransitionSequence {
    std::vector<SystemVerilogCoverageTransitionStep> steps;
    std::vector<SystemVerilogCoverageTransitionDelay> delays;
    SourceSpan span;
};

struct SystemVerilogCoverageBin {
    SystemVerilogCoverageBinKind kind { SystemVerilogCoverageBinKind::Regular };
    SystemVerilogCoverageBinSelection selection {
        SystemVerilogCoverageBinSelection::Explicit
    };
    std::string name;
    std::optional<Token> name_token;
    std::size_t declaration_index { };
    std::string source_name;
    std::optional<std::size_t> array_index;
    std::optional<std::size_t> declared_array_size;
    bool wildcard { };
    std::vector<SystemVerilogCoverageBinValue> values;
    std::vector<SystemVerilogCoverageTransitionSequence> transitions;
    std::vector<Token> cross_selection_tokens;
    // A coverpoint `with` clause filters candidate values through `item`.
    // Cross bins retain their full select expression above because `with` and
    // `matches` can be nested at multiple select-expression levels.
    std::vector<Token> with_tokens;
    SourceSpan with_span;
    std::vector<Token> iff_tokens;
    SourceSpan iff_span;
    std::uint32_t weight { 1U };
    std::uint32_t goal { 100U };
    std::uint64_t at_least { 1U };
    SourceSpan span;
};

struct SystemVerilogCoverageDeclaration {
    SystemVerilogCoverageDeclarationKind kind {
        SystemVerilogCoverageDeclarationKind::Coverpoint
    };
    std::string name;
    std::optional<Token> name_token;
    SourceSpan name_span;
    bool explicit_name { };
    std::size_t declaration_index { };
    std::string origin_covergroup_identity;
    bool inherited { };
    SystemVerilogScalarKind sampled_scalar_kind {
        SystemVerilogScalarKind::None
    };
    std::optional<std::uint64_t> effective_real_interval_bits;
    std::vector<Token> expression_tokens;
    SourceSpan expression_span;
    // The expression expression_tokens spell, and those of the item's `iff`
    // guards in the order of systemverilog_coverage_guards.
    std::optional<Expression> expression;
    std::vector<Expression> guards;
    std::vector<SystemVerilogCoverageCrossOperand> cross_operands;
    std::vector<Token> iff_tokens;
    SourceSpan iff_span;
    std::vector<Token> body_tokens;
    SourceSpan body_span;
    std::vector<SystemVerilogCovergroupOptionAssignment> option_assignments;
    std::uint32_t effective_weight { 1U };
    std::uint32_t effective_goal { 100U };
    std::uint64_t effective_at_least { 1U };
    std::vector<SystemVerilogCoverageBin> bins;
    std::vector<SystemVerilogCoverageReference> references;
    SourceSpan span;
};

// Raw covergroup ownership is deliberately independent of parser storage.
// Later coverage passes structure the retained header and body tokens without
// losing exact source and macro-expansion provenance.
struct SystemVerilogCovergroupDeclaration {
    SystemVerilogCovergroupOwnerKind owner_kind {
        SystemVerilogCovergroupOwnerKind::DesignUnit
    };
    StandardRevision standard_revision {
        StandardRevision::SystemVerilog2017
    };
    std::string name;
    bool extends_parent { };
    std::string resolved_base_identity;
    std::string owner_identity;
    std::string canonical_identity;
    std::string specialization_identity;
    std::string runtime_identity_prefix;
    std::optional<Token> name_token;
    SourceSpan name_span;
    std::vector<Token> header_tokens;
    SourceSpan header_span;
    std::vector<SystemVerilogCovergroupFormal> formals;
    std::optional<SystemVerilogCovergroupSampling> sampling;
    // Functions without a body whose formals are the constructor's and the
    // sample method's (19.3: the syntax of a tf port list).
    std::optional<FunctionDeclaration> constructor_function;
    std::optional<FunctionDeclaration> sample_function;
    std::vector<Token> body_tokens;
    SourceSpan body_span;
    std::vector<SystemVerilogCovergroupOptionAssignment> option_assignments;
    std::uint32_t effective_instance_weight { 1U };
    std::uint32_t effective_instance_goal { 100U };
    std::uint32_t effective_type_weight { 1U };
    std::uint32_t effective_type_goal { 100U };
    bool effective_per_instance { };
    bool effective_merge_instances { };
    bool effective_cross_retain_auto_bins { true };
    std::optional<std::uint64_t> effective_real_interval_bits;
    std::vector<SystemVerilogCoverageDeclaration> coverage_declarations;
    std::optional<std::string> end_name;
    std::optional<Token> end_name_token;
    SourceSpan end_name_span;
    SourceSpan span;
};

/// Compile-local syntax captured for one procedural covergroup sample call.
/// The SystemVerilog HIR builder replaces every actual with an ExpressionId
/// before ParsedDesign storage is destroyed.
struct SystemVerilogCovergroupSampleSyntax {
    std::string declaration_identity;
    std::string instance_identity;
    std::vector<Expression> actuals;
    SourceSpan span;
};

struct SystemVerilogCoverageBinHit {
    std::size_t coverage_declaration_index { };
    std::size_t bin_declaration_index { };
    std::string identity;
    std::optional<std::int64_t> automatic_value;
    std::string automatic_value_bits;
    std::string automatic_unknown_bits;
    std::uint32_t automatic_width { 64U };
    bool automatic_signed { };
    std::uint64_t hit_count { };
    std::uint64_t at_least { 1U };
    bool covered { };
};

struct SystemVerilogCoverageTransitionProgress {
    std::size_t coverage_declaration_index { };
    std::size_t bin_declaration_index { };
    std::size_t sequence_index { };
    std::size_t step_index { };
    std::uint32_t repetition_count { };
    std::uint32_t samples_since_step { };
};

struct SystemVerilogCoveragePreviousSample {
    std::size_t coverage_declaration_index { };
    std::int64_t value { };
    std::uint64_t unknown_mask { };
    std::uint32_t width { 64U };
    std::string value_bits;
    std::string unknown_bits;
    bool signed_value { };
};

struct SystemVerilogCoverageCrossBinState {
    std::size_t coverage_declaration_index { };
    std::optional<std::size_t> bin_declaration_index;
    std::string identity;
    std::vector<std::string> operand_bin_identities;
    std::uint64_t hit_count { };
    std::uint64_t exclusion_count { };
    std::uint32_t weight { 1U };
    std::uint32_t goal { 100U };
    std::uint64_t at_least { 1U };
    bool covered { };
    bool excluded { };
};

struct SystemVerilogCoverageIllegalBinReport {
    std::string bin_identity;
    std::int64_t sampled_value { };
    std::uint64_t sampled_unknown_mask { };
    std::uint32_t sampled_width { 64U };
    std::string sampled_value_bits;
    std::string sampled_unknown_bits;
    bool sampled_signed { };
    SystemVerilogScalarKind sampled_scalar_kind {
        SystemVerilogScalarKind::None
    };
    std::uint64_t sampled_scalar_bits { };
    SourceSpan span;
};

/// The instance option values of a covergroup, or of one of its coverpoints
/// or crosses, in one instance (IEEE 1800-2023 19.7, Table 19-1).
struct SystemVerilogCoverageOptionValues {
    std::uint32_t weight { 1U };
    std::uint32_t goal { 100U };
    std::uint64_t at_least { 1U };
    std::uint32_t auto_bin_max { 64U };
    std::uint32_t cross_num_print_missing { };
    bool cross_retain_auto_bins { true };
    bool detect_overlap { };
    std::string comment;
};

/// The instance options of one covergroup instance as its construction and
/// later procedural assignments left them (19.7): the covergroup's own, then
/// one entry per coverage declaration, in declaration order.
struct SystemVerilogCovergroupInstanceOptions {
    std::string name;
    bool per_instance { };
    bool get_inst_coverage { };
    SystemVerilogCoverageOptionValues covergroup;
    std::vector<SystemVerilogCoverageOptionValues> items;
};

struct SystemVerilogCovergroupInstance {
    std::string name;
    std::string owner_identity;
    std::string declaration_identity;
    std::string specialization_identity;
    std::string runtime_identity;
    std::vector<SystemVerilogCovergroupOptionAssignment> initial_option_state;
    // The instance's option values; none before the run records them, when
    // they are the definition's (systemverilog_covergroup_initial_options).
    std::optional<SystemVerilogCovergroupInstanceOptions> options;
    std::vector<SystemVerilogCoverageBinHit> bin_hits;
    std::vector<SystemVerilogCoverageTransitionProgress> transition_progress;
    std::vector<SystemVerilogCoveragePreviousSample> previous_samples;
    std::vector<SystemVerilogCoverageCrossBinState> cross_bin_state;
    std::vector<SystemVerilogCoverageIllegalBinReport> illegal_bin_reports;
    bool class_member_template { };
    bool cross_inventory_initialized { };
    SourceSpan span;
};

/// Compile-local structural syntax associated with one covergroup instance.
/// runtime_identity joins this sidecar to the leaf-only instance state without
/// making Expression nodes reachable from post-compilation coverage owners.
struct SystemVerilogCovergroupInstanceSyntax {
    std::string runtime_identity;
    std::vector<Expression> constructor_actuals;
    std::vector<SystemVerilogCovergroupSampleSyntax> sample_calls;
    // The unit has the function the instance's sample method is.
    bool sample_function { };
};

/// Owning HIR for one SystemVerilog class declaration.
///
/// Classes remain declarations within compilation-unit, package, module,
/// interface, or class scopes and deliberately are not UnitKind values. This
/// makes them impossible to select as simulation tops. Nested declarations
/// are recursively owned by their lexical parent; semantic passes populate
/// canonical_identity and the resolved base declaration without replacing
/// source spellings.
struct SystemVerilogImport;

struct SystemVerilogClassDeclaration {
    std::string name;
    std::string canonical_identity;
    std::string enclosing_scope;
    // canonical_identity and enclosing_scope as identifiers (the library,
    // unit, enclosing scopes and the class's own name); the strings spell
    // them, readers take the parts from here (gate BE R5).
    support::ScopedName identity_path;
    support::ScopedName enclosing_path;
    std::string library;
    std::string compilation_unit_identity;
    // Package imports in effect where a compilation-unit ($unit) class is
    // declared (IEEE 1800-2017 26.3); empty for other classes.
    std::vector<SystemVerilogImport> compilation_unit_imports;
    // The $unit time unit and precision where such a class is declared
    // (IEEE 1800-2023 3.14.2.3); empty for other classes.
    std::string time_unit;
    std::string time_precision;
    StandardRevision standard_revision {
        StandardRevision::SystemVerilog2017
    };
    std::string verilog_compatibility_profile { "none" };
    std::vector<ParameterDeclaration> parameters;
    std::optional<SystemVerilogClassBase> base;
    std::vector<SystemVerilogClassBase> extended_interfaces;
    std::vector<SystemVerilogClassBase> implemented_interfaces;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<SystemVerilogClassProperty> properties;
    std::vector<SystemVerilogClassMethod> methods;
    std::vector<SystemVerilogClassConstraint> constraints;
    std::vector<SystemVerilogCovergroupDeclaration> covergroups;
    std::vector<SystemVerilogClassDeclaration> nested_classes;
    SystemVerilogClassLifetime lifetime { SystemVerilogClassLifetime::Inherited };
    bool is_virtual { };
    bool is_interface { };
    bool is_forward_declaration { };
    std::optional<std::string> end_name;
    SourceSpan span;
    // The class's role in the governed UVM library (none outside it),
    // recorded when the library package is parsed.
    support::UvmRole uvm_role { };
};

/// Typed source-level VHDL procedure.
///
/// Procedures are retained independently from functions and SystemVerilog
/// tasks. The bounded v1 slice is same-language, scalar, time-free, and uses
/// deterministic copy-in/copy-out for variable-class formals.
struct ProcedureDeclaration {
    std::string name;
    std::vector<ProcedureArgument> arguments;
    std::vector<ParameterDeclaration> constants;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<SignalAliasDeclaration> signal_aliases;
    std::vector<PackageInstantiation> package_instances;
    // VHDL-2008 package declarations and package bodies of this declarative
    // part (IEEE 1076-2008 4.7, 4.8, 11.3; 4.3 for a subprogram body): each
    // a declaration of the region with its own nested declarative region.
    std::vector<DesignUnit> vhdl_local_packages;
    std::vector<FunctionDeclaration> functions;
    std::vector<ProcedureDeclaration> procedures;
    std::vector<VariableDeclaration> variables;
    std::vector<Statement> statements;
    Language language { Language::Vhdl2008 };
    bool defined { true };
    // The lexical elements of the specification from its designator,
    // case-folded, for conformance (IEEE 1076-1993 2.7).
    std::string vhdl_specification_lexemes;
    // Nonempty only for an elaborated generic-subprogram instance.
    std::string specialization_identity;
    SourceSpan span;
    // Package/body/context sources required to specialize this callable.
    std::vector<std::string> source_dependencies;
    // Nonempty on an elaboration copy made visible through a package. Used to
    // distinguish use-visible homographs from duplicates in one local region.
    std::string visibility_owner;
    std::vector<VhdlAttributeDeclaration> vhdl_attributes;
    std::vector<VhdlGroupDeclaration> vhdl_groups;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

/// Source-ordered private state and methods retained from one VHDL protected
/// type declaration or body. Declaration/body conformance and execution-time
/// mutual exclusion are semantic phases, not parser guesses.
struct VhdlProtectedInfo {
    bool body { };
    // Semantic analysis folds a conforming body into its declaration. The
    // public declaration retains nominal identity while these fields record
    // that executable private state and method bodies are available.
    bool has_body { };
    bool body_conformant { };
    // VHDL-2019 protected type declarations may own the same bounded generic
    // interface forms as other generic regions.
    std::vector<ParameterDeclaration> generic_parameters;
    std::vector<VariableDeclaration> variables;
    std::vector<FunctionDeclaration> functions;
    std::vector<ProcedureDeclaration> procedures;
    // Method aliases are untyped aliases whose targets and optional overload
    // signatures are resolved in the protected member scope.
    std::vector<SignalAliasDeclaration> method_aliases;
    // Static declarations of a protected body (IEEE 1076-2008 5.6.3):
    // types, subtypes, constants and object aliases of the member scope.
    std::vector<ParameterDeclaration> constants;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<SignalAliasDeclaration> object_aliases;
    // Attribute declarations and specifications and group template and
    // group declarations of a protected body (IEEE 1076-2008 5.6.3).
    std::vector<VhdlAttributeDeclaration> vhdl_attributes;
    std::vector<VhdlGroupDeclaration> vhdl_groups;
    // Package declarations and bodies of a protected body (IEEE 1076-2019
    // 5.6.3 protected_type_body_declarative_item), each with its own nested
    // declarative region (4.7, 4.8).
    std::vector<DesignUnit> vhdl_local_packages;
    // Source-ordered packed offsets for private variables after resolution.
    // Each member remains independently stored at runtime; this layout is the
    // stable debugger/provenance view and validates the bounded representation.
    std::vector<std::size_t> variable_offsets;
    std::size_t storage_width { };
    SourceSpan span;
};

/// Retained VHDL-2008 generic function template.
///
/// A template is not callable. Its ordinary function declaration/body is
/// retained separately so elaboration can specialize it with the generic
/// interface before publishing a callable instance.
struct GenericFunctionTemplate {
    std::vector<ParameterDeclaration> generic_parameters;
    FunctionDeclaration function;
    // The complete generic-clause plus subprogram span. The nested function
    // span may instead identify a matching package-body implementation.
    SourceSpan span;
};

/// Retained VHDL-2008 generic procedure template.
struct GenericProcedureTemplate {
    std::vector<ParameterDeclaration> generic_parameters;
    ProcedureDeclaration procedure;
    SourceSpan span;
};

enum class GenerateKind {
    StaticBlock,
    Conditional,
    Iterative,
    Selection,
};

struct GenerateRegion;

struct VerilogDefparamPathSegment {
    std::string name;
    // Hierarchical instance and generate-array selections remain expressions
    // until specialization supplies the declaring scope's constant values.
    std::vector<Expression> indices;
    SourceSpan span;
};

struct VerilogDefparamDeclaration {
    // The final segment names the target parameter. All preceding segments
    // name an instance path relative to the declaring module or generate
    // scope. Generate expansion prefixes the selected lexical scope.
    std::vector<VerilogDefparamPathSegment> path;
    Expression value;
    SourceSpan span;
};

struct SystemVerilogAssertionDeclaration;
struct SystemVerilogConcurrentAssertion;

struct SystemVerilogClockingSkew {
    EdgeKind edge { EdgeKind::Any };
    std::optional<Delay> delay;
    bool one_step { };
    SourceSpan span;
};

struct SystemVerilogClockingSignal {
    std::string name;
    PortDirection direction { PortDirection::Unknown };
    std::optional<SystemVerilogClockingSkew> skew;
    // `input [skew] output [skew]` declares an inout clockvar whose output
    // skew is held here; `skew` is then its input skew (IEEE 1800-2017 14.3).
    std::optional<SystemVerilogClockingSkew> output_skew;
    std::optional<Expression> expression;
    SourceSpan span;
};

struct SystemVerilogClockingBlock {
    std::string name;
    std::vector<Sensitivity> event;
    // The clocking event as written after `@`: what a concurrent assertion
    // clocked by the block (`@(cb)`) resolves as its clock (IEEE 1800-2023
    // 14.13, 16.16).
    std::vector<Token> event_tokens;
    std::optional<SystemVerilogClockingSkew> default_input_skew;
    std::optional<SystemVerilogClockingSkew> default_output_skew;
    std::vector<SystemVerilogClockingSignal> signals;
    SourceSpan span;
    // A `global clocking` declaration (IEEE 1800-2023 14.14).
    bool global { };
};

/// The kind of a built-in primitive instance (IEEE 1800-2023 28, 37.35).
enum class VerilogPrimitiveClass : std::uint8_t {
    Gate,
    Switch,
    Pull,
};

/// The direction of a primitive terminal (IEEE 1800-2023 28.3 to 28.10).
enum class VerilogPrimitiveTerminalDirection : std::uint8_t {
    Output,
    Inout,
    Input,
};

struct VerilogPrimitiveTerminal {
    VerilogPrimitiveTerminalDirection direction {
        VerilogPrimitiveTerminalDirection::Input
    };
    Expression expression;
};

/// One gate, switch or pull primitive instance, kept beside the continuous
/// assignments it is lowered to so that the terminal list, array membership
/// and delays survive for the VPI primitive objects (IEEE 1800-2023 37.35).
/// An instance array has one record per element.
struct VerilogPrimitiveInstance {
    VerilogPrimitiveClass kind { VerilogPrimitiveClass::Gate };
    // The lower-case primitive keyword, such as "and" or "tranif0".
    std::string keyword;
    // Empty for an unnamed instance.
    std::string name;
    // An element of an instance array: its index and the declared bounds.
    bool array_member { };
    std::int64_t array_index { };
    std::int64_t array_left { };
    std::int64_t array_right { };
    // The terminals in LRM order, outputs first.
    std::vector<VerilogPrimitiveTerminal> terminals;
    std::optional<Delay> delay;
    std::optional<VerilogDriveStrength> drive_strength;
    SourceSpan span;
};

struct DesignUnit;

struct GenerateBody {
    // Locally static VHDL constants and SystemVerilog parameters/localparams.
    // These are evaluated in declaration order during generate expansion and
    // are not externally overridable specialization parameters.
    std::vector<ParameterDeclaration> constants;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<SignalDeclaration> signals;
    std::vector<SignalAliasDeclaration> signal_aliases;
    std::vector<SystemVerilogAliasDeclaration> systemverilog_aliases;
    std::vector<SystemVerilogLetDeclaration> systemverilog_lets;
    std::vector<SystemVerilogClassDeclaration> systemverilog_classes;
    std::vector<VariableDeclaration> variables;
    std::vector<FunctionDeclaration> functions;
    std::vector<TaskDeclaration> tasks;
    std::vector<ProcedureDeclaration> procedures;
    std::vector<GenericFunctionTemplate> generic_function_templates;
    std::vector<GenericProcedureTemplate> generic_procedure_templates;
    std::vector<GenericSubprogramInstantiation> generic_function_instances;
    std::vector<GenericSubprogramInstantiation> generic_procedure_instances;
    std::vector<PackageInstantiation> package_instances;
    // VHDL-2008 package declarations of this block or generate declarative
    // part (IEEE 1076-2019 3.3.2, 11.2, 11.8): declarations of the region,
    // each with its own nested declarative region (4.7).
    std::vector<DesignUnit> vhdl_local_packages;
    std::vector<VhdlComponentDeclaration> vhdl_component_declarations;
    std::vector<VhdlAttributeDeclaration> vhdl_attributes;
    std::vector<VhdlGroupDeclaration> vhdl_groups;
    std::vector<VhdlDisconnectionSpecification> vhdl_disconnections;
    std::vector<Statement> concurrent_statements;
    std::vector<Process> processes;
    std::vector<Instance> instances;
    std::vector<VerilogPrimitiveInstance> verilog_primitives;
    std::vector<VerilogDefparamDeclaration> verilog_defparams;
    std::vector<GenerateRegion> generate_regions;
    // Concurrent assertions of a SystemVerilog generate block (IEEE
    // 1800-2017 27.3, 16.14), resolved into processes of the block.
    std::vector<SystemVerilogAssertionDeclaration>
        systemverilog_assertion_declarations;
    std::vector<SystemVerilogConcurrentAssertion>
        systemverilog_concurrent_assertions;
    // The block's concurrent assertions as resolved into its processes
    // (resolve_generate_assertion_references moves the originals out): the
    // semantic HIR publishes them as the block's assertion statements (IEEE
    // 1800-2023 27.3, 37.49).
    std::vector<SystemVerilogConcurrentAssertion>
        published_concurrent_assertions;
    // Clocking blocks of a SystemVerilog generate block (IEEE 1800-2023
    // 14.3, 27.3), one set per generated scope.
    std::vector<SystemVerilogClockingBlock> systemverilog_clocking_blocks;
    // The innermost `default disable iff` condition of this block (16.15).
    std::vector<Token> systemverilog_default_disable_tokens;
};

struct GenerateChoice {
    Expression left;
    std::optional<Expression> right;
    bool descending { };
    SourceSpan span;
};

struct GenerateAlternative {
    std::string scope;
    // VHDL: the written alternative label of `scope` when it is not its
    // decoded name, else empty (15.4).
    std::string vhdl_scope_spelling { };
    // The ordinal of the implicit block name (IEEE 1800-2023 27.6) this
    // branch takes while the unit is parsed, 0 for a labeled branch or one
    // that nests a direct conditional; the parser replaces it by a `genblkN`
    // scope name when the unit is complete.
    std::size_t implicit_scope_ordinal { };
    // VHDL: the alternative label as written (`when l : c =>`, IEEE
    // 1076-2008 11.8), decoded; empty for an unlabeled alternative, which
    // `scope` names by the generate label.
    std::string vhdl_alternative_label { };
    std::vector<GenerateChoice> choices;
    bool is_default { };
    GenerateBody body;
    SourceSpan span;
};

/// Elaboration-time hierarchy region. Conditional regions use `condition`
/// and both branches. Iterative regions use `variable`, `initial`,
/// `condition`, and `iteration`, with their body in `then_body`.
/// Selection regions use `condition` as the selector plus `alternatives`.
/// Static regions always elaborate `then_body`, optionally beneath
/// `then_scope`; a valid `condition` retains a VHDL block guard expression.
/// Regions recursively compose while the current executable subset admits
/// module/entity instances as leaf items.
struct GenerateRegion {
    GenerateKind kind { GenerateKind::Conditional };
    std::string then_scope;
    // VHDL: the written label of `then_scope` when it is not its decoded
    // name, else empty (15.4).
    std::string vhdl_label_spelling { };
    std::string else_scope;
    // The implicit block name ordinals of the two branches; see
    // GenerateAlternative::implicit_scope_ordinal.
    std::size_t then_implicit_scope_ordinal { };
    std::size_t else_implicit_scope_ordinal { };
    std::string variable;
    // VHDL: the written identifier of the generate parameter `variable` when
    // it is not its decoded name, else empty (15.4).
    std::string vhdl_variable_spelling { };
    Expression initial;
    Expression condition;
    Expression iteration;
    GenerateBody then_body;
    GenerateBody else_body;
    std::vector<GenerateAlternative> alternatives;
    // VHDL block-header interfaces and association aspects. Other generate
    // kinds and SystemVerilog static regions leave these collections empty.
    std::vector<ParameterDeclaration> block_generics;
    std::vector<ParameterOverride> block_generic_map;
    std::vector<SignalDeclaration> block_ports;
    std::vector<PortConnection> block_port_map;
    // The loop generate of a gate instance array whose bounds are known only
    // at elaboration (IEEE 1800-2023 28.3.6): one primitive per iteration,
    // published as an element of the array named `then_scope`, in the scope
    // that holds the array; the block is no scope of the design.
    bool gate_array { };
    // VHDL: an `elsif` branch of an if generate statement (IEEE 1076-2008
    // 11.8), kept as the conditional region of its predecessor's else
    // branch; it is an alternative of that statement, not a nested one.
    bool vhdl_elsif { };
    // VHDL: the alternative labels of this if generate region's own
    // condition (`l : cond generate`) and of its final else part (`else l :
    // generate`), decoded; empty when not written (IEEE 1076-2008 11.8). A
    // block configuration's generate specification names them (3.4.2).
    std::string vhdl_alternative_label { };
    std::string vhdl_else_alternative_label { };
    // The declared range of that array, left and right (28.3.6).
    Expression gate_array_left;
    Expression gate_array_right;
    SourceSpan span;
};

enum class VhdlContextItemKind {
    LibraryClause,
    UseClause,
    ContextReference,
};

struct VhdlContextItem {
    VhdlContextItemKind kind { VhdlContextItemKind::LibraryClause };
    std::vector<std::string> selected_names;
    SourceSpan span;
};

enum class SystemVerilogModportMemberKind {
    Signal,
    FunctionImport,
    FunctionExport,
    TaskImport,
    TaskExport,
    Clocking,
};

struct SystemVerilogModportMember {
    std::string name;
    PortDirection direction { PortDirection::Unknown };
    SourceSpan span;
    SystemVerilogModportMemberKind kind { SystemVerilogModportMemberKind::Signal };
    // The port-visible name of a modport expression `.alias(name)`
    // (IEEE 1800-2017 25.5.4); `name` is then the interface signal.
    std::string alias { };
    // A modport expression naming an object of a nested interface instance
    // (`.w(inner.val)`, 25.5.4, 23.6): the name with its components.
    std::optional<Expression> expression { };
};

struct SystemVerilogModport {
    std::string name;
    std::vector<SystemVerilogModportMember> members;
    SourceSpan span;
};

enum class SystemVerilogAssertionDeclarationKind {
    Sequence,
    Property,
    Checker,
};

enum class SystemVerilogAssertionFormalKind {
    Value,
    Sequence,
    Property,
    Untyped,
};

struct SystemVerilogAssertionFormal {
    SystemVerilogAssertionFormalKind kind {
        SystemVerilogAssertionFormalKind::Untyped
    };
    PortDirection direction { PortDirection::Unknown };
    bool local { };
    std::vector<Token> type_tokens;
    std::string name;
    SourceSpan name_span;
    std::vector<Token> default_tokens;
    SourceSpan span;
};

struct SystemVerilogAssertionLocalVariable {
    std::vector<Token> type_tokens;
    std::string name;
    SourceSpan name_span;
    std::vector<Token> declarator_tokens;
    std::vector<Token> initializer_tokens;
    SourceSpan span;
};

struct SystemVerilogAssertionClock {
    std::vector<Token> event_tokens;
    SourceSpan span;
    // The clocking event as an event control's sensitivities, for the VPI
    // clocking event (IEEE 1800-2023 37.50); empty when the tokens do not
    // parse as an event expression list.
    std::vector<Sensitivity> events;
};

struct SystemVerilogAssertionDisable {
    std::vector<Token> condition_tokens;
    SourceSpan span;
    // The disable condition as an expression (37.50 vpiDisableCondition);
    // empty when the tokens are not an ordinary expression.
    std::optional<Expression> condition;
};

enum class SystemVerilogAssertionReferenceKind {
    Formal,
    LocalVariable,
    DesignUnitObject,
    AssertionDeclaration,
    Hierarchical,
    Package,
};

struct SystemVerilogAssertionReference {
    SystemVerilogAssertionReferenceKind kind {
        SystemVerilogAssertionReferenceKind::DesignUnitObject
    };
    std::string canonical_name;
    std::vector<std::string> path;
    std::vector<Token> tokens;
    SourceSpan span;
};

enum class SystemVerilogSequenceRepetitionKind {
    None,
    Consecutive,
    Nonconsecutive,
    Goto,
};

struct SystemVerilogSequenceRange {
    std::vector<Token> minimum_tokens;
    std::vector<Token> maximum_tokens;
    SourceSpan span;
};

struct SystemVerilogSequenceElement {
    std::vector<Token> expression_tokens;
    SystemVerilogSequenceRepetitionKind repetition {
        SystemVerilogSequenceRepetitionKind::None
    };
    std::optional<SystemVerilogSequenceRange> repetition_range;
    SourceSpan span;
};

struct SystemVerilogSequenceDelay {
    SystemVerilogSequenceRange range;
    bool fusion { };
    SourceSpan span;
};

struct SystemVerilogSequenceIntersectionOperand {
    std::vector<Token> tokens;
    SourceSpan span;
};

enum class SystemVerilogSequenceBinaryKind {
    Throughout,
    Within,
};

struct SystemVerilogSequenceBinaryOperation {
    SystemVerilogSequenceBinaryKind kind {
        SystemVerilogSequenceBinaryKind::Throughout
    };
    std::vector<Token> left_tokens;
    std::vector<Token> right_tokens;
    SourceSpan span;
};

struct SystemVerilogSequenceFirstMatch {
    std::vector<Token> sequence_tokens;
    std::vector<Token> match_item_tokens;
    SourceSpan span;
};

enum class SystemVerilogSequenceEndpointKind {
    Matched,
    Triggered,
};

struct SystemVerilogSequenceEndpoint {
    SystemVerilogSequenceEndpointKind kind {
        SystemVerilogSequenceEndpointKind::Matched
    };
    std::string receiver_name;
    std::vector<Token> receiver_tokens;
    bool method_parentheses { };
    SourceSpan span;
};

struct SystemVerilogSequenceExpression {
    std::vector<SystemVerilogSequenceElement> elements;
    std::vector<SystemVerilogSequenceDelay> delays;
    std::vector<SystemVerilogSequenceIntersectionOperand> intersection_operands;
    std::vector<SystemVerilogSequenceBinaryOperation> binary_operations;
    std::vector<SystemVerilogSequenceFirstMatch> first_matches;
    SourceSpan span;
};

enum class SystemVerilogPropertyImplicationKind {
    Overlapped,
    Nonoverlapped,
};

struct SystemVerilogPropertyImplication {
    SystemVerilogPropertyImplicationKind kind {
        SystemVerilogPropertyImplicationKind::Overlapped
    };
    std::vector<Token> antecedent_tokens;
    std::vector<Token> consequent_tokens;
    SourceSpan span;
};

enum class SystemVerilogPropertyUntilKind {
    Until,
    StrongUntil,
    UntilWith,
    StrongUntilWith,
};

struct SystemVerilogPropertyUntilOperation {
    SystemVerilogPropertyUntilKind kind { SystemVerilogPropertyUntilKind::Until };
    std::vector<Token> left_tokens;
    std::vector<Token> right_tokens;
    SourceSpan span;
};

enum class SystemVerilogPropertyNexttimeKind {
    Nexttime,
    StrongNexttime,
};

struct SystemVerilogPropertyNexttime {
    SystemVerilogPropertyNexttimeKind kind {
        SystemVerilogPropertyNexttimeKind::Nexttime
    };
    std::vector<Token> count_tokens;
    std::vector<Token> operand_tokens;
    SourceSpan span;
};

enum class SystemVerilogPropertyRecurrenceKind {
    Always,
    StrongAlways,
    Eventually,
    StrongEventually,
};

struct SystemVerilogPropertyRecurrence {
    SystemVerilogPropertyRecurrenceKind kind {
        SystemVerilogPropertyRecurrenceKind::Always
    };
    std::optional<SystemVerilogSequenceRange> range;
    std::vector<Token> operand_tokens;
    SourceSpan span;
};

enum class SystemVerilogPropertySequenceStrengthKind {
    Strong,
    Weak,
};

struct SystemVerilogPropertySequenceStrength {
    SystemVerilogPropertySequenceStrengthKind kind {
        SystemVerilogPropertySequenceStrengthKind::Strong
    };
    std::vector<Token> sequence_tokens;
    SourceSpan span;
};

enum class SystemVerilogPropertyAbortOutcome {
    VacuousSuccess,
    Failure,
};

struct SystemVerilogPropertyAbort {
    SystemVerilogPropertyAbortOutcome outcome {
        SystemVerilogPropertyAbortOutcome::VacuousSuccess
    };
    bool synchronous { };
    std::vector<Token> condition_tokens;
    std::vector<Token> property_tokens;
    SourceSpan span;
};

struct SystemVerilogPropertyExpression {
    std::vector<SystemVerilogPropertyImplication> implications;
    std::vector<SystemVerilogSequenceDelay> delays;
    std::vector<SystemVerilogPropertyUntilOperation> until_operations;
    std::vector<SystemVerilogPropertyNexttime> nexttimes;
    std::vector<SystemVerilogPropertyRecurrence> recurrences;
    std::vector<SystemVerilogPropertySequenceStrength> sequence_strengths;
    std::vector<SystemVerilogPropertyAbort> aborts;
    SourceSpan span;
};

struct SystemVerilogConcurrentAssertion;

/// The operator of a published property or sequence node, with the meaning
/// of the operation types of IEEE 1800-2023 37.52 and 37.54 (vpiOpType).
enum class SystemVerilogAssertionOperator : std::uint8_t {
    Not,
    OverlapImply,
    NonOverlapImply,
    OverlapFollowedBy,
    NonOverlapFollowedBy,
    If,
    IfElse,
    Iff,
    Implies,
    Until,
    UntilWith,
    Nexttime,
    Always,
    Eventually,
    AcceptOn,
    RejectOn,
    SyncAcceptOn,
    SyncRejectOn,
    CompAnd,
    CompOr,
    CycleDelay,
    UnaryCycleDelay,
    Repeat,
    ConsecutiveRepeat,
    GotoRepeat,
    Intersect,
    FirstMatch,
    Throughout,
    Within,
};

/// An operand of a published node: another node of the tree, or an
/// expression (a boolean, a condition or a bound).
struct SystemVerilogAssertionTreeOperand {
    std::int32_t node { -1 };
    std::optional<Expression> expression;
    // The match items of a sequence operand written `(s, item, ...)`, in
    // order (IEEE 1800-2023 16.10, 16.11, 37.54 vpiMatchItem): each one an
    // assignment, an increment or decrement, or a subroutine call.
    std::vector<Statement> match_items;
    // The strength `strong(b)` or `weak(b)` gives a boolean leaf (IEEE
    // 1800-2023 16.12.2; 37.52 detail 3 vpiOpStrong of a sequence expr).
    std::optional<bool> strong;
};

/// One operation or instance of a property or sequence expression (IEEE
/// 1800-2023 37.52, 37.54): the operands are in the order the standard gives
/// them (a nexttime count, an always range and a repeat bound follow the
/// property or sequence). An instance names the declaration it instantiates
/// and holds one operand per formal of it, a default where the instance
/// gave no actual.
struct SystemVerilogAssertionTreeNode {
    // ClockedProperty: `@(event) property_expr` (operand: the property).
    // ClockedSequence: one `@(event) sequence_expr` component of a
    // multiclocked sequence (operand: the sequence). MulticlockSequence: the
    // clocked sequences a multiclocked sequence expression is made of.
    // CaseProperty: the case expression, then its items. CaseItem: the item's
    // expressions, then its property; a default item has the property only.
    enum class Kind : std::uint8_t {
        Operation,
        Instance,
        ClockedProperty,
        ClockedSequence,
        MulticlockSequence,
        CaseProperty,
        CaseItem,
    };
    Kind kind { Kind::Operation };
    SystemVerilogAssertionOperator op { SystemVerilogAssertionOperator::Not };
    bool strong { };
    // A sequence expression rather than a property expression.
    bool sequence { };
    std::vector<SystemVerilogAssertionTreeOperand> operands;
    std::string instance;
    // The clocking event of a clocked property or clocked sequence (IEEE
    // 1800-2023 37.52, 37.56 vpiClockingEvent).
    std::vector<Sensitivity> clock_events;
    // The default item of a case property (37.52 detail 5).
    bool default_item { };
    SourceSpan span;
};

/// The expression tree of a property or sequence declaration, or the single
/// instance of a concurrent assertion that names a declaration. `root` is a
/// node, or a lone expression for a property that is a boolean.
struct SystemVerilogAssertionTree {
    std::vector<SystemVerilogAssertionTreeNode> nodes;
    SystemVerilogAssertionTreeOperand root;
    // One per formal of the declaration, in order: the default value.
    std::vector<std::optional<Expression>> formal_defaults;
};

// Sequence, property, and checker declarations are source-owned independently
// of parser storage. Change 1 retains the exact header/body token stream so
// later Batch 154 changes can add formal, clock, disable, and expression HIR
// without reparsing source text or losing macro/source provenance.
struct SystemVerilogAssertionDeclaration {
    SystemVerilogAssertionDeclarationKind kind {
        SystemVerilogAssertionDeclarationKind::Sequence
    };
    std::string name;
    SourceSpan name_span;
    std::vector<Token> header_tokens;
    SourceSpan header_span;
    std::vector<SystemVerilogAssertionFormal> formals;
    std::vector<Token> body_tokens;
    SourceSpan body_span;
    std::vector<SystemVerilogAssertionLocalVariable> local_variables;
    std::optional<SystemVerilogAssertionClock> clock;
    std::optional<SystemVerilogAssertionDisable> disable;
    std::vector<Token> expression_tokens;
    SourceSpan expression_span;
    std::vector<SystemVerilogAssertionReference> references;
    std::optional<SystemVerilogSequenceExpression> sequence_expression;
    std::optional<SystemVerilogPropertyExpression> property_expression;
    std::vector<SystemVerilogSequenceEndpoint> sequence_endpoints;
    // The expression tree (IEEE 1800-2023 37.52, 37.54), built once the
    // unit's declarations are known; empty when the body is outside the
    // forms the tree covers.
    std::optional<SystemVerilogAssertionTree> tree;
    // Checker bodies retain their assertion declarations and directives as
    // owned semantic forms. Instantiation specializes these records into the
    // containing design-unit scope before ordinary assertion resolution.
    std::vector<SystemVerilogAssertionDeclaration> checker_declarations;
    std::vector<SystemVerilogConcurrentAssertion> checker_assertions;
    // The checker instance this declaration was specialized for (IEEE
    // 1800-2023 17.3) and its name as written in the checker; both empty
    // for a declaration written in its scope.
    std::string checker_instance;
    std::string checker_name;
    // A checker's variable declarations and procedures as source tokens,
    // and the variables they declare (IEEE 1800-2017 17.7, 17.5): each
    // instance re-parses them with its actuals and renamed variables.
    std::vector<std::vector<Token>> checker_items;
    std::vector<std::string> checker_variables;
    // The property spec of an expect statement (IEEE 1800-2023 16.17,
    // 37.73): the names the statement's procedure or task declares, which
    // its references read as objects of the design unit.
    std::vector<std::string> procedure_names;
    // A property the frontend made for an inline assertion (IEEE 1800-2023
    // 16.14): no declaration of the source, so no VPI object.
    bool synthesized { };
    SourceSpan span;
};

enum class SystemVerilogConcurrentAssertionKind {
    Assert,
    Assume,
    Cover,
    Restrict,
};

enum class SystemVerilogConcurrentAssertionForm {
    Property,
    Sequence,
};

enum class SystemVerilogAssertionRegion {
    Preponed,
    Observed,
    Reactive,
};

struct SystemVerilogConcurrentAssertion {
    SystemVerilogConcurrentAssertionKind kind {
        SystemVerilogConcurrentAssertionKind::Assert
    };
    SystemVerilogConcurrentAssertionForm form {
        SystemVerilogConcurrentAssertionForm::Property
    };
    std::string label;
    SourceSpan label_span;
    // A statement a checker instance expanded (IEEE 1800-2023 17.2): the
    // instance and the statement's name in the checker; `label` is then
    // `instance.name`.
    std::string checker_instance;
    std::string checker_name;
    std::vector<Token> property_tokens;
    // The property instance the directive names (37.50 vpiProperty): one
    // instance node with the actuals as written; empty for an inline
    // property.
    std::optional<SystemVerilogAssertionTree> property_instance;
    std::optional<SystemVerilogAssertionDeclaration> inline_sequence;
    bool has_pass_action { };
    std::vector<Token> pass_action_tokens;
    SourceSpan pass_action_span;
    bool has_failure_action { };
    std::vector<Token> failure_action_tokens;
    SourceSpan failure_action_span;
    // The action blocks parsed as procedural statements; empty when an
    // action is only a null statement or could not be parsed.
    std::vector<Statement> pass_action_statements;
    std::vector<Statement> failure_action_statements;
    SystemVerilogAssertionRegion sampling_region {
        SystemVerilogAssertionRegion::Preponed
    };
    SystemVerilogAssertionRegion evaluation_region {
        SystemVerilogAssertionRegion::Observed
    };
    SystemVerilogAssertionRegion action_region {
        SystemVerilogAssertionRegion::Reactive
    };
    SourceSpan span;
    // A procedural assertion (16.14.6): the unit variable its procedure sets
    // when it reaches the statement, and the clock inferred from the
    // procedure's event control (16.14.5); empty for a directive.
    std::string procedural_enable;
    std::vector<Token> procedural_clock;
    // The same clock as an event control's sensitivities, for the VPI
    // clocking event of an inferred clock (16.14.6, 37.50).
    std::vector<Sensitivity> procedural_clock_events;
    // Why the procedure gives no inferred clock (16.14.6), empty when it
    // does; the automatic variables its procedure declares, which may not
    // appear in a clocking event (16.14.6).
    std::string procedural_clock_failure;
    std::vector<std::string> procedural_automatic_names;
    // An `expect` statement (16.17): it blocks its procedure until its one
    // attempt completes.
    bool expect_statement { };
};

struct SystemVerilogCheckerConnection {
    // Empty for an ordered connection. A named open connection has no actual
    // tokens and is distinguished from an omitted formal during validation.
    std::string formal_name;
    std::vector<Token> actual_tokens;
    bool open { };
    SourceSpan span;
};

struct SystemVerilogCheckerInstance {
    std::string declaration_name;
    std::string name;
    std::vector<SystemVerilogCheckerConnection> connections;
    SourceSpan span;
};

struct SystemVerilogExport {
    std::string package;
    // Empty means every explicitly imported item from this package.
    std::string name;
    SourceSpan span;
};

enum class VerilogUdpLevelSymbol {
    Zero,
    One,
    Unknown,
    DontCare,
    Binary,
};

enum class VerilogUdpEdgeSymbol {
    None,
    Rising,
    Falling,
    Positive,
    Negative,
    Any,
    Explicit,
};

enum class VerilogUdpOutputSymbol {
    Zero,
    One,
    Unknown,
    NoChange,
};

struct VerilogUdpInputPattern {
    VerilogUdpLevelSymbol level { VerilogUdpLevelSymbol::DontCare };
    VerilogUdpEdgeSymbol edge { VerilogUdpEdgeSymbol::None };
    VerilogUdpLevelSymbol previous { VerilogUdpLevelSymbol::DontCare };
    VerilogUdpLevelSymbol current { VerilogUdpLevelSymbol::DontCare };
    SourceSpan span;
};

struct VerilogUdpTableRow {
    std::vector<VerilogUdpInputPattern> inputs;
    std::optional<VerilogUdpLevelSymbol> current_state;
    VerilogUdpOutputSymbol output { VerilogUdpOutputSymbol::Unknown };
    SourceSpan span;
};

struct VerilogUdpDeclaration {
    Language language { Language::Verilog2005 };
    StandardRevision standard_revision { StandardRevision::Verilog2005 };
    std::string verilog_compatibility_profile { "none" };
    std::string library;
    std::string name;
    std::string output;
    std::vector<std::string> inputs;
    bool sequential { };
    bool output_reg { };
    std::optional<VerilogUdpOutputSymbol> initial_output;
    std::vector<VerilogUdpTableRow> rows;
    std::string time_unit;
    std::string time_precision;
    SourceSpan span;
};

/// Owning metadata budget for one materialized UDP table. This is a host
/// resource guard rather than an IEEE 1364 terminal- or row-count limit.
inline constexpr std::size_t maximum_udp_table_storage_bytes = 256U * 1024U * 1024U;

/// The width `extent0 * extent1 * ... * element` of packed dimensions
/// (outermost first) whose bounds are not all literals, folded at
/// elaboration (IEEE 1800-2023 7.4.1, 20.6.2). `element` is the width of one
/// innermost element; without it an element is one bit.
[[nodiscard]] Expression packed_width_expression(
    const std::vector<PackedRangeExpression>& dimensions,
    const SourceSpan& span, std::optional<Expression> element = std::nullopt);

/// The flattened range `[extent0 * extent1 * ... * element - 1 : 0]` of
/// packed dimensions (outermost first) whose bounds are not all literals,
/// folded at elaboration (IEEE 1800-2023 7.4.1). `element` is the width of
/// one innermost element, when the dimensions select elements of a named
/// type.
[[nodiscard]] PackedRangeExpression flattened_packed_range_expression(
    const std::vector<PackedRangeExpression>& dimensions,
    const SourceSpan& span, std::optional<Expression> element = std::nullopt);

[[nodiscard]] bool
verilog_udp_table_within_resource_budget(std::size_t input_count,
    std::size_t row_count) noexcept;

/// Validate syntax-free UDP table metadata retained by semantic HIR and
/// DesignIR artifacts.
[[nodiscard]] bool verilog_udp_table_well_formed(
    bool sequential,
    std::size_t input_count,
    std::optional<VerilogUdpOutputSymbol> initial_output,
    std::span<const VerilogUdpTableRow> rows) noexcept;

/// Validate an owning UDP declaration restored from an untrusted artifact.
/// Source parsing emits more specific diagnostics before producing this HIR.
[[nodiscard]] bool verilog_udp_declaration_well_formed(
    const VerilogUdpDeclaration& declaration) noexcept;

[[nodiscard]] bool
verilog_udp_level_matches(VerilogUdpLevelSymbol pattern,
    VerilogUdpLevelSymbol actual) noexcept;

[[nodiscard]] bool
verilog_udp_input_matches(const VerilogUdpInputPattern& pattern,
    VerilogUdpLevelSymbol previous,
    VerilogUdpLevelSymbol current) noexcept;

[[nodiscard]] const VerilogUdpTableRow* find_verilog_udp_table_row(
    const VerilogUdpDeclaration& declaration,
    std::span<const VerilogUdpLevelSymbol> previous_inputs,
    std::span<const VerilogUdpLevelSymbol> current_inputs,
    VerilogUdpLevelSymbol current_output) noexcept;

enum class VerilogSpecifyEdge : std::uint8_t {
    None,
    Posedge,
    Negedge,
    Edge,
};

enum class VerilogModulePathKind : std::uint8_t {
    Parallel,
    Full,
};

enum class VerilogPathPolarity : std::uint8_t {
    None,
    Positive,
    Negative,
};

enum class VerilogPulseStyle : std::uint8_t {
    Onevent,
    Ondetect,
};

enum class VerilogTimingCheckKind : std::uint8_t {
    Setup,
    Hold,
    SetupHold,
    Recovery,
    Removal,
    RecRem,
    Skew,
    TimeSkew,
    FullSkew,
    Period,
    Width,
    NoChange,
};

struct VerilogSpecparamDeclaration {
    std::string name;
    Expression value;
    std::optional<Expression> minimum;
    std::optional<Expression> typical;
    std::optional<Expression> maximum;
    bool path_pulse { };
    std::string path_pulse_input;
    std::string path_pulse_output;
    std::optional<Expression> path_pulse_error_limit;
    std::optional<Delay> path_pulse_reject_delay;
    std::optional<Delay> path_pulse_error_delay;
    SourceSpan span;
};

struct VerilogModulePathDeclaration {
    VerilogModulePathKind kind { VerilogModulePathKind::Parallel };
    std::vector<Expression> sources;
    std::vector<Expression> destinations;
    VerilogSpecifyEdge source_edge { VerilogSpecifyEdge::None };
    VerilogPathPolarity polarity { VerilogPathPolarity::None };
    Expression destination_data_source;
    Expression condition;
    bool conditional { };
    bool ifnone { };
    std::vector<Delay> delays;
    SourceSpan span;
};

struct VerilogSpecifyPulseDeclaration {
    std::vector<Expression> terminals;
    VerilogPulseStyle style { VerilogPulseStyle::Onevent };
    bool controls_style { };
    bool show_cancelled { };
    SourceSpan span;
};

struct VerilogTimingCheckEvent {
    Expression expression;
    VerilogSpecifyEdge edge { VerilogSpecifyEdge::None };
    std::vector<std::string> edge_descriptors;
    Expression condition;
    SourceSpan span;
};

struct VerilogTimingCheckDeclaration {
    VerilogTimingCheckKind kind { VerilogTimingCheckKind::Setup };
    VerilogTimingCheckEvent reference_event;
    VerilogTimingCheckEvent data_event;
    std::vector<Expression> limits;
    std::vector<Delay> normalized_limits;
    Expression threshold;
    std::optional<Delay> normalized_threshold;
    Expression notifier;
    Expression timestamp_condition;
    Expression timecheck_condition;
    Expression delayed_reference;
    Expression delayed_data;
    Expression event_based_flag;
    Expression remain_active_flag;
    SourceSpan span;
};

struct VerilogSpecifyBlock {
    std::vector<VerilogSpecparamDeclaration> specparams;
    std::vector<VerilogModulePathDeclaration> module_paths;
    std::vector<VerilogSpecifyPulseDeclaration> pulse_declarations;
    std::vector<VerilogTimingCheckDeclaration> timing_checks;
    SourceSpan span;
};

enum class SystemVerilogDpiDirection {
    Import,
    Export,
};

enum class SystemVerilogDpiOwnerKind {
    CompilationUnit,
    DesignUnit,
};

enum class SystemVerilogDpiQualifier {
    None,
    Pure,
    Context,
};

enum class SystemVerilogDpiCallableKind {
    Function,
    Task,
};

struct SystemVerilogDpiFormal {
    PortDirection direction { PortDirection::Input };
    std::optional<Token> direction_token;
    bool const_reference { };
    std::vector<Token> type_tokens;
    std::string name;
    std::optional<Token> name_token;
    std::vector<Token> dimension_tokens;
    std::vector<Token> default_tokens;
    std::vector<Token> tokens;
    SourceSpan span;
};

struct SystemVerilogDpiResolvedFormal {
    PortDirection direction { PortDirection::Input };
    Type type;
    std::string name;
    bool reference { };
    SourceSpan span;
};

struct SystemVerilogDpiResolvedProfile {
    std::optional<Type> return_type;
    std::vector<SystemVerilogDpiResolvedFormal> formals;
    SourceSpan callable_span;
};

// Lossless source ownership for a SystemVerilog DPI import or export. Later
// DPI closure phases validate and lower the retained declaration without
// depending on the parser token stream remaining alive.
struct SystemVerilogDpiDeclaration {
    StandardRevision standard_revision {
        StandardRevision::SystemVerilog2017
    };
    std::string library;
    std::string compilation_unit_identity;
    std::string verilog_compatibility_profile { "none" };
    SystemVerilogDpiDirection direction { SystemVerilogDpiDirection::Import };
    SystemVerilogDpiOwnerKind owner_kind {
        SystemVerilogDpiOwnerKind::CompilationUnit
    };
    std::string owner_identity;
    // Package imports in effect where a compilation-unit ($unit)
    // declaration appears (IEEE 1800-2023 26.3); its formal and result
    // types name what they import. Empty for other owners.
    std::vector<SystemVerilogImport> compilation_unit_imports;
    std::string link_name;
    std::optional<Token> link_name_token;
    SystemVerilogDpiQualifier qualifier { SystemVerilogDpiQualifier::None };
    std::optional<Token> qualifier_token;
    SystemVerilogDpiCallableKind callable_kind {
        SystemVerilogDpiCallableKind::Function
    };
    std::optional<Token> callable_token;
    std::string systemverilog_name;
    std::optional<Token> systemverilog_name_token;
    std::optional<std::string> c_identifier;
    std::optional<Token> c_identifier_token;
    std::vector<Token> return_type_tokens;
    std::vector<Token> formal_tokens;
    std::vector<SystemVerilogDpiFormal> formals;
    std::vector<Token> profile_tokens;
    SourceSpan profile_span;
    std::string linkage_name;
    // The role of a hidden import the parser generates for a unit's export
    // service; for its argument and result imports, whether the export has
    // a result and how each formal of the export flows.
    support::DpiHiddenImportRole hidden_role {
        support::DpiHiddenImportRole::none };
    bool export_result { };
    std::vector<support::DpiExportFlow> export_flows;
    bool validated { };
    std::optional<SystemVerilogDpiResolvedProfile> resolved_profile;
    std::vector<Token> tokens;
    SourceSpan span;
};

enum class VhdlPslVerificationUnitKind {
    Unit,
    Property,
    Mode,
};

enum class VhdlPslDeclarationKind {
    DefaultClock,
    Boolean,
    Sequence,
    Property,
    Endpoint,
};

enum class VhdlPslDirectiveKind {
    Assert,
    Assume,
    Restrict,
    Cover,
};

enum class VhdlPslExpressionClass {
    Invalid,
    Boolean,
    Sequence,
    Property,
    Endpoint,
    StaticInteger,
};

enum class VhdlPslTemporalOperatorKind {
    SequenceConcatenation,
    SequenceFusion,
    ConsecutiveRepetition,
    NonconsecutiveRepetition,
    GotoRepetition,
    OverlappedSuffixImplication,
    NonoverlappedSuffixImplication,
    Next,
    Previous,
    Eventually,
    Always,
    Until,
    Before,
    Within,
};

enum class VhdlPslUnknownPolicy {
    False,
};

struct VhdlPslStaticRange {
    std::optional<std::uint64_t> minimum;
    std::optional<std::uint64_t> maximum;
    std::string minimum_formal;
    std::string maximum_formal;
    bool unbounded { };
    SourceSpan span;
};

struct VhdlPslClock {
    std::vector<Token> expression_tokens;
    std::string canonical_identity;
    bool explicit_override { };
    bool unknown_is_no_edge { true };
    SourceSpan span;
};

struct VhdlPslTemporalOperator {
    VhdlPslTemporalOperatorKind kind {
        VhdlPslTemporalOperatorKind::SequenceConcatenation
    };
    std::vector<Token> left_tokens;
    std::vector<Token> right_tokens;
    std::optional<VhdlPslStaticRange> range;
    SourceSpan span;
};

struct VhdlPslReference {
    std::string name;
    VhdlPslExpressionClass expression_class { VhdlPslExpressionClass::Invalid };
    SourceSpan span;
};

struct VhdlPslAnalyzedExpression {
    VhdlPslExpressionClass expression_class { VhdlPslExpressionClass::Invalid };
    std::vector<Token> expression_tokens;
    std::vector<VhdlPslTemporalOperator> temporal_operators;
    std::vector<VhdlPslReference> references;
    std::optional<VhdlPslClock> clock;
    VhdlPslUnknownPolicy unknown_policy { VhdlPslUnknownPolicy::False };
    SourceSpan span;
};

struct VhdlPslFormal {
    std::string name;
    Token name_token;
    std::vector<Token> profile_tokens;
    VhdlPslExpressionClass expression_class { VhdlPslExpressionClass::Invalid };
    SourceSpan span;
};

// Change 9 retains PSL declarations and directives as source-owned token HIR.
// Change 10 is responsible for typing the body token streams and assigning
// clocks; no parser storage or source-text reparsing is part of that contract.
struct VhdlPslDeclaration {
    VhdlPslDeclarationKind kind { VhdlPslDeclarationKind::Boolean };
    std::string name;
    std::optional<Token> name_token;
    std::vector<VhdlPslFormal> formals;
    std::vector<Token> body_tokens;
    std::optional<VhdlPslAnalyzedExpression> analyzed_expression;
    bool comment_embedded { };
    SourceSpan span;
};

/// One token of a directive's executable property (IEEE 1850-2010 4.2,
/// 6): a PSL operator or delimiter as written (`text`), or a leaf, one
/// maximal HDL Boolean of the property (5.1.2), which the unit's sampling
/// process evaluates as a typed VHDL condition (1076-2019 9.2.9): `leaf` is
/// its position among the leaves of the directive's sampling group.
struct VhdlPslStructureToken {
    std::string text;
    std::optional<std::uint32_t> leaf;
};

struct VhdlPslDirective {
    VhdlPslDirectiveKind kind { VhdlPslDirectiveKind::Assert };
    std::string label;
    std::optional<Token> label_token;
    std::vector<Token> property_tokens;
    /// The String of the directive's report clause (IEEE 1850-2010 7.1.1,
    /// 5.1.5), a VHDL expression of type STRING; empty without the clause.
    std::vector<Token> report_tokens;
    std::optional<VhdlPslAnalyzedExpression> analyzed_property;
    bool comment_embedded { };
    SourceSpan span;
    /// The executable form PSL analysis made (gate BD2 F-K-V123): the
    /// property, PSL declarations inlined, as operators and leaves; the
    /// sampling group (one per clock of the unit, 1850 5.3) whose process
    /// evaluates the leaves; and the position of the report String among
    /// the group's Strings. No group: the directive does not execute (its
    /// analysis reported an error, or a verification unit's directive,
    /// which executes as the copy in its bound unit, 1850 7.2).
    std::vector<VhdlPslStructureToken> structure;
    std::optional<std::uint32_t> group;
    std::optional<std::uint32_t> report;
};

struct VhdlPslVerificationUnit {
    VhdlPslVerificationUnitKind kind { VhdlPslVerificationUnitKind::Unit };
    std::vector<Token> target_tokens;
    bool comment_embedded { };
};

enum class SystemVerilogConfigurationRuleKind {
    Instance,
    Cell,
};

enum class SystemVerilogConfigurationSelectionKind {
    Use,
    Liblist,
};

struct SystemVerilogConfigurationRule {
    SystemVerilogConfigurationRuleKind kind {
        SystemVerilogConfigurationRuleKind::Instance
    };
    SystemVerilogConfigurationSelectionKind selection {
        SystemVerilogConfigurationSelectionKind::Use
    };
    // Instance rules retain a complete hierarchy path. Cell rules retain the
    // optionally library-qualified cell name.
    std::string selector;
    std::string use_library;
    std::string use_cell;
    bool use_configuration { };
    std::vector<std::string> liblist;
    SourceSpan span;
};

struct SystemVerilogConfigurationDeclaration {
    struct Design {
        std::string library;
        std::string cell;
        SourceSpan span;
    };
    std::vector<Design> designs;
    std::vector<std::string> default_liblist;
    std::vector<SystemVerilogConfigurationRule> rules;
    SourceSpan span;
};

struct SystemVerilogBindDirective {
    // A module/interface/checker type name applies to every matching
    // occurrence. A hierarchical name applies only to that occurrence.
    std::string target;
    std::vector<Instance> instances;
    SourceSpan span;
};

// A bounded, vendor-neutral FSM description carried by the standard
// SystemVerilog attribute-instance syntax on a module/interface/program
// declaration. Unknown attribute names remain ordinary tool attributes and are
// not retained here.
enum class SystemVerilogFsmPragmaKind : std::uint8_t {
    CurrentState,
    NextState,
    LegalStates,
};

struct SystemVerilogFsmPragmaSpecification {
    SystemVerilogFsmPragmaKind kind {
        SystemVerilogFsmPragmaKind::CurrentState
    };
    std::optional<Expression> value;
    SourceSpan span;
};

struct SystemVerilogFsmPragma {
    std::vector<SystemVerilogFsmPragmaSpecification> specifications;
    SourceSpan span;
};

enum class SystemVerilogProcessRegion : std::uint8_t {
    Active,
    Reactive,
};

// Scheduling identity established by a SystemVerilog design-unit declaration.
// Modules and interfaces own Active-region processes, while programs own
// Reactive-region processes. Extern declarations retain the same identity as
// their eventual body but remain non-elaboratable prototypes.
struct SystemVerilogDesignSchedulingDeclaration {
    SystemVerilogProcessRegion process_region {
        SystemVerilogProcessRegion::Active
    };
    bool prototype { };
    SourceSpan span;
};

// The implicit environment attached to every VHDL design unit. Keeping this
// data on the owning unit avoids sharing a VHDL-2008 namespace with an older
// source in a mixed-revision project and gives portable libraries an explicit
// environment identity to preserve.
struct VhdlPredefinedEnvironment {
    std::string identity;
    std::string working_library;
    std::vector<std::string> implicit_libraries;
    std::vector<std::string> implicit_packages;
    std::vector<std::string> declarations;
    std::vector<std::string> operator_profiles;
    std::vector<std::string> time_units;
    std::string default_time_unit;
    std::vector<std::string> attributes;
};

struct SystemVerilogStandardPackageProvenance {
    std::string revision;
    std::string declaration_identity;
};

struct DesignUnit {
    UnitKind kind { UnitKind::VerilogModule };
    Language language { Language::SystemVerilog2017 };
    // The owning source profile remains explicit even while all VHDL revisions
    // share the VHDL language family and common parsed representation.
    VhdlStandard vhdl_standard { VhdlStandard::Vhdl2008 };
    StandardRevision standard_revision {
        StandardRevision::SystemVerilog2017
    };
    std::string verilog_compatibility_profile { "none" };
    // The `unconnected_drive in effect where the module is defined (IEEE
    // 1800-2017 22.9).
    VerilogUnconnectedDrive unconnected_drive { VerilogUnconnectedDrive::None };
    std::string vhdl_compatibility_profile;
    VhdlPredefinedEnvironment vhdl_predefined_environment;
    // Exact compiler-owned `std` package selected by this unit's source
    // profile. VHDL and Verilog units retain no value.
    support::RareOptional<SystemVerilogStandardPackageProvenance>
        systemverilog_standard_package;
    std::string library;
    std::string compilation_unit_identity;
    // SystemVerilog: a digest of the unit's text after preprocessing and of
    // the context that gives that text its meaning (the directives in force
    // and, for a design element other than a package, the compilation-unit
    // items it can see; a package cannot refer to those, IEEE 1800-2023
    // 26.2), and the file that holds the text. Copies of one unit compiled
    // into different objects (a package in a shared header) have one
    // digest. Zero: no digest.
    std::uint64_t content_digest { };
    std::string name;
    bool vhdl_extended_name { };
    // For a VHDL architecture, `name` is the architecture and `primary_name`
    // is the entity it implements.
    std::string primary_name;
    bool vhdl_extended_primary_name { };
    // VHDL, verify mode only (FSIM_VERIFY_LOOKUP_INDEXES=1): every identifier
    // token of the unit as (source offset, written text), in source order.
    // The HIR builder recomputes a declaration's written identifier from the
    // tokens of its own span and checks the parser's vhdl_spelling against it
    // (gate BD2 m44, F-K-V152). Empty in production.
    std::vector<std::pair<std::size_t, std::string>> vhdl_verify_identifiers;
    // Nonempty only for a checksum-pinned compiler-supplied standard package.
    // Intrinsic exports remain explicit without masquerading as ordinary user
    // declarations whose bodies and nominal types would require general source
    // lowering. The exact upstream files remain source dependencies.
    std::string standard_package_revision;
    support::VhdlStandardPackageForm standard_package_form { };
    // A design-unit package instantiation `package X is new [lib.]G generic
    // map (...);` (IEEE 1076-2019 4.9, 13.1): the instance unit's template
    // name and generic map (the unit has no other declarations).
    std::optional<PackageInstantiation> vhdl_package_instance;
    std::vector<std::string> standard_package_declarations;
    std::vector<std::string> standard_package_operator_profiles;
    // Verilog/SystemVerilog compilation-unit timing context. Empty when no
    // `timescale directive precedes this unit.
    std::string time_unit;
    std::string time_precision;
    // Verilog/SystemVerilog compilation-directive state at unit declaration.
    std::string default_nettype;
    // The built-in net type `default_nettype` names (IEEE 1800-2023 22.8);
    // `none` for `default_nettype none.
    support::SystemVerilogNetKind default_net_kind {
        support::SystemVerilogNetKind::none
    };
    // The argument of `default_decay_time in effect at the unit (IEEE
    // 1800-2023 E.2): its spelling, `infinite`, or empty when none.
    std::string default_decay_time;
    bool is_cell { };
    // The generate blocks named by the implicit-name rule (IEEE 1800-2023
    // 27.6), as '.'-separated block paths from the unit.
    std::vector<std::string> implicit_generate_scopes;
    // The nets declared implicitly in the unit (IEEE 1800-2023 6.10).
    std::vector<std::string> implicit_nets;
    // Extern module/interface/program declarations are prototypes and never
    // participate in top or instance target selection until matched to a body.
    bool systemverilog_extern { };
    // The package that holds a design file's compilation-unit declarations
    // (IEEE 1800-2023 3.12.1).
    bool systemverilog_compilation_unit_package { };
    std::optional<SystemVerilogDesignSchedulingDeclaration>
        systemverilog_scheduling_declaration;
    std::optional<SystemVerilogConfigurationDeclaration>
        systemverilog_configuration;
    std::vector<SystemVerilogBindDirective> systemverilog_binds;
    std::vector<SystemVerilogFsmPragma> systemverilog_fsm_pragmas;
    // VHDL context items immediately preceding this library unit, or the
    // reusable items contained by a bounded VHDL context declaration.
    std::vector<VhdlContextItem> vhdl_context;
    // VHDL: every library unit of STD or IEEE that the unit's source file
    // names, "library.unit" in lower case: the pairs `std . x` and `ieee . x`
    // of basic identifiers, whether in a use clause (12.4, any declarative
    // region) or an expanded name (8.3). A library unit is identified by
    // its logical library and name (IEEE 1076-2019 13.1); these are the
    // precompiled units the design needs (a local declaration named STD or
    // IEEE only adds a unit loaded for nothing).
    std::vector<std::string> vhdl_library_unit_references;
    std::optional<VhdlPslVerificationUnit> vhdl_psl_verification_unit;
    std::vector<VhdlPslDeclaration> vhdl_psl_declarations;
    std::vector<VhdlPslDirective> vhdl_psl_directives;
    // The check-only PSL sampling statements PSL analysis makes for the
    // declarations no directive uses (VhdlPslSampleControl::check_only).
    std::vector<Statement> vhdl_psl_checks;
    // Compilation-unit or unit-local SystemVerilog package imports.
    std::vector<SystemVerilogImport> systemverilog_imports;
    // Package export/re-export declarations and interface modport views.
    std::vector<SystemVerilogExport> systemverilog_exports;
    // The names a package refers to through its wildcard imports, which its
    // wildcard exports carry on (IEEE 1800-2023 26.6).
    std::vector<std::string> systemverilog_wildcard_references;
    std::vector<SystemVerilogDpiDeclaration> systemverilog_dpi_declarations;
    std::vector<SystemVerilogModport> systemverilog_modports;
    // Clocking declarations are unit-owned for modules, interfaces, and
    // programs. Later semantic lowering preserves their event and signal view.
    std::vector<SystemVerilogClockingBlock> systemverilog_clocking_blocks;
    std::optional<std::string> systemverilog_default_clocking_block;
    SourceSpan systemverilog_default_clocking_span;
    // The condition of `default disable iff` (16.15), empty when absent.
    std::vector<Token> systemverilog_default_disable_tokens;
    // The same condition as an expression (37.5 vpiDefaultDisableIff); empty
    // when absent or not an ordinary expression.
    std::optional<Expression> systemverilog_default_disable_condition;
    std::vector<SystemVerilogAssertionDeclaration>
        systemverilog_assertion_declarations;
    std::vector<SystemVerilogConcurrentAssertion>
        systemverilog_concurrent_assertions;
    std::vector<SystemVerilogCheckerInstance>
        systemverilog_checker_instances;
    std::vector<SystemVerilogCovergroupDeclaration> systemverilog_covergroups;
    // Package, module, and interface class declarations in lexical order.
    // Compilation-unit declarations instead live on ParsedDesign.
    std::vector<SystemVerilogClassDeclaration> systemverilog_classes;
    // Qualified definitions linked to extern class prototypes.
    std::vector<SystemVerilogClassMethod> systemverilog_class_method_definitions;
    // Bounded SystemVerilog packed integral typedef declarations.
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<VhdlAttributeDeclaration> vhdl_attributes;
    std::vector<VhdlGroupDeclaration> vhdl_groups;
    std::vector<VhdlDisconnectionSpecification> vhdl_disconnections;
    std::vector<ParameterDeclaration> parameters;
    std::vector<SignalDeclaration> ports;
    std::vector<SignalDeclaration> signals;
    std::vector<SignalAliasDeclaration> signal_aliases;
    std::vector<SystemVerilogAliasDeclaration> systemverilog_aliases;
    std::vector<SystemVerilogLetDeclaration> systemverilog_lets;
    // SystemVerilog module-scope variable objects that do not have net/signal
    // semantics. Mutable strings live here so later DesignIR lowering can give
    // them stable object identities without pretending they are packed nets.
    std::vector<VariableDeclaration> variables;
    std::vector<FunctionDeclaration> functions;
    std::vector<TaskDeclaration> tasks;
    std::vector<ProcedureDeclaration> procedures;
    // Generic subprogram templates are never directly callable. Successful
    // instances are materialized into functions/procedures during elaboration.
    std::vector<GenericFunctionTemplate> generic_function_templates;
    std::vector<GenericProcedureTemplate> generic_procedure_templates;
    std::vector<GenericSubprogramInstantiation> generic_function_instances;
    std::vector<GenericSubprogramInstantiation> generic_procedure_instances;
    // Local VHDL generic-package instances declared in this unit's declarative
    // region. Interface package formals remain ParameterKind::Package entries.
    std::vector<PackageInstantiation> package_instances;
    // VHDL-2008 package declarations and package bodies declared in this
    // package or package body (IEEE 1076-2019 4.7, 4.8): declarations of the
    // unit's region, each with its own nested declarative region; never
    // library units (13.1).
    std::vector<DesignUnit> vhdl_local_packages;
    // Architecture-local component declarations retained in source declaration
    // order for component instantiation and configuration binding.
    std::vector<VhdlComponentDeclaration> vhdl_component_declarations;
    // Architecture declarative configuration specifications. A configuration
    // declaration instead uses vhdl_configuration on its own design unit.
    std::vector<VhdlComponentConfiguration> vhdl_configuration_specifications;
    std::optional<VhdlConfigurationDeclaration> vhdl_configuration;
    std::vector<Statement> concurrent_statements;
    std::vector<Process> processes;
    std::vector<Instance> instances;
    std::vector<VerilogPrimitiveInstance> verilog_primitives;
    std::vector<VerilogDefparamDeclaration> verilog_defparams;
    std::vector<GenerateRegion> generate_regions;
    // Verilog specify blocks retain timing-only declarations separately from
    // executable module items. Elaboration specializes and normalizes them into
    // scheduler arcs without introducing hierarchy objects or processes.
    std::vector<VerilogSpecifyBlock> verilog_specify_blocks;
    // Semantically imported design-unit sources that affect specialization and
    // native-cache identity (for example bounded VHDL package constants).
    std::vector<std::string> source_dependencies;
    SourceSpan span;
    // SystemVerilog and Verilog ordered module-port headers retain empty
    // positions without inventing a typed declaration for them. A missing
    // optional value is a port slot with no internal port expression.
    std::optional<std::vector<std::optional<std::string>>>
        systemverilog_port_slots;
    // `member` for the package `uvm_pkg` of the governed UVM library, whose
    // package-level declarations with a role of their own are listed by
    // declared name (record_uvm_library_roles); none otherwise.
    support::UvmRole uvm_role { };
    std::vector<support::UvmDeclarationRole> uvm_declaration_roles;
};

struct ParsedDesign {
    std::vector<DesignUnit> units;
    std::vector<VerilogUdpDeclaration> udp_declarations;
    // Compilation-unit DPI declarations remain outside selectable design units.
    std::vector<SystemVerilogDpiDeclaration> systemverilog_dpi_declarations;
    // Compilation-unit classes remain non-top-selectable declarations.
    std::vector<SystemVerilogClassDeclaration> systemverilog_classes;
    std::vector<SystemVerilogClassMethod> systemverilog_class_method_definitions;
    std::vector<SystemVerilogCovergroupInstance>
        systemverilog_covergroup_instances;
    std::vector<SystemVerilogCovergroupInstanceSyntax>
        systemverilog_covergroup_instance_syntax;
    // The identifiers a SystemVerilog source names a scope by, `identifier
    // ::` (IEEE 1800-2017 26.3 package_scope, 8.23 class_scope), sorted and
    // unique: every package the source can reference, imported or by
    // package-scoped name, is one of them. The compile loads a precompiled
    // library's package (UVM, IEEE 1800.2) only when a source names it.
    std::vector<std::string> systemverilog_scope_prefixes;

    // False when source recovery retained nodes after a construct exceeded
    // the selected VHDL revision. Normal application analysis already owns
    // the source diagnostic; direct semantic/elaboration callers use this
    // bit to prevent a recovered later-revision node from becoming executable.
    // Compilation copies the status into each owning VHDL HIR unit before
    // this transient parser state is destroyed.
    bool vhdl_profile_compatible { true };
    // The tokens of the VHDL sources parsed into this design: the HIR build
    // sizes its tables from it once, for the compile, its link and its
    // analysis (analysis plan C2), instead of regrowing them.
    std::size_t vhdl_token_count { };
    // Likewise the tokens of the SystemVerilog and Verilog sources.
    std::size_t systemverilog_token_count { };

    [[nodiscard]] const DesignUnit* find(UnitKind kind,
        std::string_view name) const noexcept;
};

} // namespace fsim::frontend
