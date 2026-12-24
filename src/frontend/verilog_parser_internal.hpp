// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "fsim/frontend/parser.hpp"

#include "parser_support.hpp"
#include "systemverilog_declared_names.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/support/dpi_identity.hpp"
#include "fsim/support/payload_checksum.hpp"
#include "fsim/support/rare_vector.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <cstddef>
#include <initializer_list>
#include <span>

namespace fsim::frontend {

/// Whether `action` is a legal pass or fail statement of a deferred assertion
/// or cover (IEEE 1800-2023 16.4); `final` selects the Postponed-region rule.
[[nodiscard]] bool valid_deferred_action(const Statement& action, bool final);

/// The binary operator a compound assignment applies (`+=` applies "+"),
/// or empty for any other token (IEEE 1800-2017 11.4.1).
[[nodiscard]] constexpr std::string_view compound_assignment_operator(
    const TokenKind kind) noexcept
{
    switch (kind) {
    case TokenKind::PlusAssign: return "+";
    case TokenKind::MinusAssign: return "-";
    case TokenKind::StarAssign: return "*";
    case TokenKind::SlashAssign: return "/";
    case TokenKind::PercentAssign: return "%";
    case TokenKind::AmpersandAssign: return "&";
    case TokenKind::PipeAssign: return "|";
    case TokenKind::CaretAssign: return "^";
    case TokenKind::ShiftLeftAssign: return "<<";
    case TokenKind::ShiftRightAssign: return ">>";
    case TokenKind::ArithmeticShiftLeftAssign: return "<<<";
    case TokenKind::ArithmeticShiftRightAssign: return ">>>";
    default: return { };
    }
}

/// Whether a token is `=` or a compound assignment operator.
[[nodiscard]] constexpr bool is_blocking_assignment_operator(
    const TokenKind kind) noexcept
{
    return kind == TokenKind::Assign
        || !compound_assignment_operator(kind).empty();
}

// Static instance arrays are materialized as owning frontend records.  This
// host-resource guard is intentionally derived from their actual in-memory
// representation; it is not a Verilog language-size restriction.
inline constexpr std::size_t maximum_instance_array_storage_bytes =
    256U * 1024U * 1024U;
inline constexpr std::size_t maximum_instance_array_elements =
    maximum_instance_array_storage_bytes / sizeof(Instance);


using detail::decimal_i64;
using detail::decimal_u64;

struct VerilogTypeSpec {
    Type type;
    PortDirection direction { PortDirection::Unknown };
};

[[nodiscard]] std::optional<std::string> constant_output_number(
    std::string_view spelling);
// The constant as `$display` prints it, padded to its automatic decimal
// field width.
[[nodiscard]] std::optional<std::string> constant_display_number(
    std::string_view spelling);
[[nodiscard]] std::optional<std::int64_t> simple_verilog_integer_constant(
    const Expression& expression);
// A packed array of `element` with `dimensions` (outermost first) declared
// over it: the new dimensions come before the element's own and the array
// is unsigned (IEEE 1800-2023 7.4.1).
[[nodiscard]] Type packed_array_over_type(const Type& element,
    std::vector<PackedRangeExpression> dimensions, const SourceSpan& span);

enum class KeywordSet {
  Verilog1995,
  Verilog2001,
  Verilog2001NoConfig,
  Verilog2005,
  SystemVerilog2005,
  SystemVerilog2009,
  SystemVerilog2012,
  SystemVerilog2017,
  SystemVerilog2023,
};

enum class SystemVerilogAnnexConstruct {
  sampled_clock_argument,
  ended_sequence_method,
  checker_always,
  operator_overloading,
  defparam,
  procedural_assign_deassign,
};

[[nodiscard]] Language language_for_standard_revision(
    StandardRevision standard);
[[nodiscard]] KeywordSet keyword_set_for_standard_revision(
    StandardRevision standard);
[[nodiscard]] unsigned keyword_set_rank(KeywordSet set);
[[nodiscard]] std::optional<StandardRevision> declaration_word_standard(
    std::string_view word);
[[nodiscard]] std::optional<StandardRevision> structural_word_standard(
    std::string_view word);
[[nodiscard]] bool contains_word(
    std::initializer_list<std::string_view> words,
    std::string_view word);
[[nodiscard]] bool is_verilog_1995_keyword(std::string_view word);
[[nodiscard]] bool is_verilog_2001_keyword(
    std::string_view word, bool include_config);
[[nodiscard]] bool is_system_verilog_2005_keyword(std::string_view word);
[[nodiscard]] bool is_system_verilog_2009_keyword(std::string_view word);
[[nodiscard]] bool is_system_verilog_2012_keyword(std::string_view word);
[[nodiscard]] bool keyword_reserved(
    KeywordSet set, std::string_view word);
// Reads the data-type keywords of `token`, kept as source text, under the
// keyword set `set` (IEEE 1800-2023 5.6.2): the built-in type or other type
// keyword it names; any other token is left unmarked.
void mark_type_keyword_token(Token& token, KeywordSet set);
[[nodiscard]] std::optional<KeywordSet> parse_keyword_set(
    std::string_view spelling);

// The names one scope of a concurrent assertion declares (its signals,
// variables, parameters, instances and clocking blocks), and the end of its
// sequence and property declarations among those the assertion sees. An
// assertion in a generate block sees the module's scope and those of the
// enclosing blocks, the module first. A name in a clocking event resolves
// from the scope it is written in (the directive's or a declaration's, IEEE
// 1800-2023 16.8) to the innermost scope outwards that declares it (23.9);
// two clocking events are the same clock only when they resolve alike
// (16.13.1, 16.16.1).
struct SvaNameScope {
  std::unordered_set<std::string> names;
  std::size_t declarations_end {};
  // The clocking events of the scope's clocking blocks, by block name
  // (SystemVerilogClockingBlock::event_tokens).
  std::unordered_map<std::string, std::vector<Token>> clocking_events;
};

// One generated item of a unit's DPI export service: the source text the
// parser reads back, and the role the import or callable it declares gets
// (IEEE 1800-2023 35.5.3). The argument and result imports of an export also
// say whether it has a result and how its formals flow.
struct DpiGeneratedItem {
  std::string text;
  support::DpiHiddenImportRole import_role {
      support::DpiHiddenImportRole::none };
  bool export_result {};
  std::vector<support::DpiExportFlow> export_flows;
  support::DpiExportCallableRole callable_role {
      support::DpiExportCallableRole::none };
};

class VerilogParser final : private detail::ParserBase {
 public:
  VerilogParser(LexResult lexed, bool system_verilog);
  VerilogParser(LexResult lexed, StandardRevision standard_revision);
  VerilogParser(LexResult lexed, StandardRevision standard_revision,
      std::string compatibility_profile,
      SystemVerilogPackageMemberLookup package_member_lookup = {},
      SystemVerilogPackageAssertionLookup package_assertion_lookup = {});

  ParseResult run();

 private:
  // A statement label (`name: begin`) waiting for its block (IEEE
  // 1800-2017 9.3.5).
  std::string pending_block_label_;

  [[nodiscard]] bool keyword(
      const std::string_view text,
      const std::size_t lookahead = 0,
      const bool case_insensitive = false) const;

  [[nodiscard]] bool any_keyword(
      const std::initializer_list<std::string_view> words,
      const bool case_insensitive = false) const;

  bool match_keyword(
      const std::string_view text,
      const bool case_insensitive = false);

  [[nodiscard]] bool compatibility_enabled(
      std::string_view name) const noexcept;

  void diagnose_systemverilog_2023_annex(
      SystemVerilogAnnexConstruct construct,
      const Token& token);

  bool require_standard(
      std::string_view feature,
      StandardRevision required,
      const Token& token,
      std::string_view diagnostic_code = "FSIM-SV-PARSE-346");
  // A later standard's system service used in an earlier revision is an
  // implementation-defined extension there (IEEE 1364-2005 17), so it only
  // warns.
  void note_system_service_standard(
      const std::string& name, StandardRevision required, const Token& token);

  Token expect_keyword(
      const std::string_view word,
      const bool case_insensitive,
      std::string code = "FSIM-FE-PARSE-001");

  static SourceSpan span_from(const Token& first, const Token& last);
  [[nodiscard]] std::uint64_t systemverilog_source_order() const noexcept;

  [[nodiscard]] bool verilog_attribute_instance_start() const;

  void parse_verilog_attribute_instances();

  static std::string string_literal_text(const Token& token);

  std::string decoded_string_literal_text(const Token& token);

  Token expect_identifier(std::string_view description);

  [[nodiscard]] bool on_directive_line(const Token& tick) const;

  void reject_directive_arguments(
      const Token& tick,
      const Token& directive);

  void reset_compiler_directives();

  void parse_directive(bool design_element = false);
  void check_class_randomization_rules(
      const SystemVerilogClassDeclaration& declaration);
  void link_out_of_block_constraints(ParsedDesign& design);
  std::vector<std::pair<std::string, SystemVerilogClassConstraint>>
      out_of_block_constraints_;

  void parse_default_nettype(
      const Token& tick,
      const Token& directive);

  void parse_unconnected_drive(
      const Token& tick,
      const Token& directive);

  void parse_begin_keywords(
      const Token& tick,
      const Token& directive);

  static std::optional<std::uint64_t> time_unit_femtoseconds(
      const std::string_view unit);

  struct DeclaredTime {
    std::uint64_t magnitude{1};
    std::string unit;
    SourceSpan span;
    bool valid{};

    [[nodiscard]] std::string spelling() const {
      return std::to_string(magnitude) + unit;
    }
  };

  [[nodiscard]] bool time_declaration_start() const;

  DeclaredTime parse_declared_time_value(
      const std::string_view description);

  void validate_effective_time_declaration(
      const Token& declaration,
      const std::uint64_t unit_magnitude,
      const std::string_view unit,
      const std::string_view precision);

  static std::optional<std::pair<std::uint64_t, std::uint64_t>>
  parse_declared_time_spelling(const std::string_view spelling);

  void update_unit_time(DesignUnit& unit);

  void parse_time_declaration(
      DesignUnit* unit,
      const Token& declaration);

  void parse_timescale(const Token& directive);

  struct ImplicitNetReference {
    std::string name;
    std::string net_type;
    SourceSpan span;
    std::vector<std::string> expansion_stack;
    // Only a port or terminal connection or a continuous-assignment target
    // implicitly declares a net (IEEE 1364-2005 4.5, 1800-2017 6.10).
    bool declares { true };
  };
  struct WildcardImportUse {
    std::string name;
    SourceSpan use_span;
  };
  bool implicit_net_context_ { };
  // The `iff` guard of the single event of the last event control parsed
  // (IEEE 1800-2017 9.4.2.3).
  std::optional<Expression> event_guard_;
  // Why the last concurrent assertion directive could not be prepared.
  std::string sva_reject_reason_;
  // The property prepared last uses local variables or sequence match
  // items (IEEE 1800-2023 16.10), which only the monitor evaluates.
  bool sva_uses_locals_ {};
  // Whether sva_reject_reason_ is a form IEEE 1800-2023 makes illegal.
  bool sva_reject_illegal_ {};
  // Compilation-unit forward type declarations awaiting their definition.
  std::vector<Token> compilation_unit_forward_types_;
  // Reports undeclared names a compilation-unit subprogram noted since
  // `first` (it declares no implicit nets) and drops the references.
  void resolve_compilation_unit_references(std::size_t first, const std::string& callable);
  // The constants and types in scope: `[N]` with a constant N is an array
  // size, not an associative index type.
  SystemVerilogDeclaredNames declared_names_;
  // Whether `written` (`N`, `p::N`, `C::N`) names a constant: a declaration
  // in scope, else a package member an import or the package scope gives.
  [[nodiscard]] bool names_constant(const support::ScopedName& written) const;
  [[nodiscard]] bool names_constant(const Expression& written) const;
  void declare_imported_name(
      const std::string& package, const std::string& name);
  // The identity of the class `written` names; empty for any other name.
  [[nodiscard]] std::string named_class_identity(
      const support::ScopedName& written) const;
  // The names of class `C` and of the classes around it, in the scope of a
  // method written outside its class (`function C::f`, 8.24, 23.9).
  void declare_method_class_names(const support::ScopedName& method);
  // Discards the implicit-net references noted while it lives: names in a
  // class body or an out-of-block method (`C::m`) resolve to class members
  // (IEEE 1800-2017 6.10, 8.24).
  struct ImplicitNetDiscard {
    std::vector<ImplicitNetReference>& references;
    std::size_t count;
    bool active;
    ~ImplicitNetDiscard() {
      if (active && references.size() > count) {
        references.resize(count);
      }
    }
  };
  // Before SystemVerilog a primitive's output or bidirectional terminal is
  // a net (IEEE 1364-2005 7.1); report one that names a variable.
  void check_verilog_primitive_net_terminal(const Expression& terminal,
      const std::vector<SignalDeclaration>& signals, const Token& instance_start,
      bool bidirectional = false, bool continuous_assignment = false);
  // Names of every class declared so far; a class name is never a net.
  std::unordered_set<std::string> known_class_names_;

  void note_implicit_net_reference(const Token& name, bool call = false);
  void note_wildcard_import_type_reference(const Token& name);

  void resolve_implicit_nets(DesignUnit& unit);

  DesignUnit parse_module(
      const Token& start,
      UnitKind kind = UnitKind::VerilogModule,
      bool extern_declaration = false);
  // A top-level module, program or interface whose nested units name
  // declarations of their enclosing units (IEEE 1800-2017 23.4).
  DesignUnit parse_scoped_unit(Token start, UnitKind kind);
  // Moves the module, program and interface declarations nested in the
  // unit whose name follows the current token after that unit.
  void hoist_nested_units();

  void parse_anonymous_program(
      ParsedDesign& design, const Token& start);

  DesignUnit parse_systemverilog_configuration(const Token& start);

  SystemVerilogBindDirective parse_systemverilog_bind(
      const Token& start);

  DesignUnit make_systemverilog_bind_unit(
      SystemVerilogBindDirective directive);

  std::string parse_systemverilog_hierarchical_name(
      std::string_view description,
      bool allow_indices);

  void parse_modport(DesignUnit& unit, const Token& start);

  // A clocking block of a generate block is kept by `generated_body`.
  void parse_clocking_block(
      DesignUnit& unit, const Token& start, bool global = false,
      GenerateBody* generated_body = nullptr);

  void parse_default_clocking(
      DesignUnit& unit,
      const Token& start);
  // `default disable iff expression ;` (IEEE 1800-2017 16.15).
  void parse_default_disable(
      std::vector<Token>& condition,
      const Token& start);
  // Builds the process of a concurrent assertion directive whose property
  // the concurrent-property monitor evaluates; false when it refuses
  // the directive (sva_reject_reason_).
  // A concurrent property compiled for the concurrent-property monitor:
  // its plan, the boolean guards and bound expressions the plan's tick
  // samples, its clocking event and its disable condition.
  struct SvaPrepared {
      std::string plan;
      std::vector<std::vector<Token>> guards;
      std::vector<std::vector<Token>> bounds;
      std::vector<Token> clock;
      std::vector<Token> disable;
      // A multiclocked sequence's clocking events, the leading one first
      // (IEEE 1800-2017 16.13.1); empty when the property has one clock.
      // A singly clocked property whose monitor also evaluates at time
      // steps without a tick (`wakes`) has its one clock here too: its
      // monitor tells a tick from such a time step by a hidden tick bit
      // its clock process sets, as a multiclocked monitor does by its
      // clocks' tick events.
      std::vector<std::vector<Token>> clocks;
      // The conditions of the asynchronous aborts the plan checks
      // (accept_on, reject_on; IEEE 1800-2023 16.12.14), each once.
      std::vector<std::vector<Token>> async_aborts;
      // The monitor also evaluates at the time steps without a tick of its
      // clock: an asynchronous abort is checked at every time step
      // (16.12.14), and a disable condition with a sampled value function
      // or a sequence's triggered state changes value at the start of a
      // time step without a change of its operands (16.9.3, 16.13.6).
      bool wakes { };
      // The monitor evaluates at every time step while an attempt is in
      // progress (a disable or abort condition whose changes a hidden net
      // does not see), not only at the one after an abort condition
      // changed.
      bool every_step { };
      // The disable condition can be kept in a hidden net by a continuous
      // assignment: it reads no sampled value function, triggered state or
      // automatic variable.
      bool disable_watched { };
      // The local variables (IEEE 1800-2023 16.10), each under the unique
      // name the property's tokens were renamed to, with its type; the
      // tick's witness operands name them.
      struct Local {
          std::string name;
          std::vector<Token> type;
      };
      std::vector<Local> locals;
      // The expressions that read or assign locals, by number (the plan's
      // expressions): a boolean whose truth a check takes (target 0), or
      // the statement that assigns local target - 1.
      struct LocalExpression {
          std::vector<Token> tokens;
          std::uint32_t target {};
      };
      std::vector<LocalExpression> expressions;
      // The subroutine calls attached to sequences, by number (16.11).
      std::vector<std::vector<Token>> calls;
      // The tick bits of the end-point monitors whose triggered state the
      // plan reads (IEEE 1800-2023 16.13.6): the monitor waits for each to
      // clear, so the end points of its time step are known.
      std::vector<std::string> endpoint_waits;
  };
  // A sequence instance whose end points `.triggered` or `.matched` read
  // (IEEE 1800-2023 16.13.5, 16.13.6). A hidden monitor (`name`) evaluates
  // the sequence as `cover sequence` does, in the Observed region, and on a
  // match keeps the time of its last match (`name_t`) and of the last match
  // of an earlier time step (`name_p`); `name_ck` is its tick bit. Times
  // are kept as $realtime + 1.0, so a variable's initial 0.0 is no match.
  struct SvaEndpoint {
      // The resolved instance: its declaration (an index into the unit's
      // assertion declarations), the names of its actuals and its clock.
      std::string key;
      // The instance, its actuals' names read from the unit's innermost
      // scope, and the declaration it names.
      std::vector<Token> receiver;
      std::size_t declaration {};
      // The clock of a sequence declared without one: the clock of the
      // context of its first use (16.13.5).
      std::vector<Token> clock;
      SourceSpan span;
      std::string name;
      bool materialized {};
      // The tick bits of the end points the monitor's sequence reads.
      std::vector<std::string> waits;
  };
  // The time of the previous tick of a destination clock of `.matched`
  // (`name_prev`), kept by a process at the clock (`name_cur` is the
  // latest tick's), as $realtime + 1.0 (SvaEndpoint).
  struct SvaEndpointDestination {
      std::string key;
      std::vector<Token> clock;
      SourceSpan span;
      std::string name;
      bool materialized {};
  };
  std::vector<SvaEndpoint> sva_endpoints_;
  std::vector<SvaEndpointDestination> sva_endpoint_destinations_;
  std::size_t sva_endpoint_counter_ {};
  // The monitor being prepared reports its ticks through a tick bit also
  // with one clock (an end-point monitor, whose readers wait for it).
  bool sva_force_ticks_ {};
  // The declaration the root instance of the monitor being prepared names
  // (an end point's, resolved where it was read).
  const SystemVerilogAssertionDeclaration* sva_root_declaration_ {};
  // The expression that replaces `receiver.triggered` or
  // `receiver.matched` read on `clock`, the clocking event in effect;
  // `wait_bit` is the tick bit of the end point's monitor when the read
  // needs its time step's end points. Empty with `failure` set when the
  // use cannot be evaluated.
  // `receiver` is written in scope `origin` of `scopes` and names
  // `declaration`; `clock` reads from the innermost scope.
  std::optional<std::vector<Token>> sva_endpoint_use(const DesignUnit& unit,
      const std::vector<SvaNameScope>& scopes, std::size_t origin,
      const SystemVerilogAssertionDeclaration& declaration,
      std::span<const Token> receiver, bool matched,
      std::span<const Token> clock, const SourceSpan& span,
      std::string& wait_bit, std::string& failure);
  // Creates the monitors, hidden variables and destination processes of
  // the end points registered for the unit.
  void materialize_sva_endpoints(DesignUnit& unit);
  // Replaces the reads of sequence end points in the unit's procedural
  // code: `s.triggered` (16.13.6, 9.4.4) and `@s` (9.4.2.4).
  void resolve_procedural_sva_endpoints(DesignUnit& unit);
  // Reports each named sequence of the unit that depends on itself through
  // its instances (IEEE 1800-2023 16.8): an edge from a sequence to each
  // sequence its declaration instances, and from the sequence of an
  // instance to each sequence an actual of that instance instances.
  void check_sequence_dependencies(const DesignUnit& unit);
  // The tokens of each `name(...)` event term of an event control, keyed by
  // the name token's source order: a sequence instance whose end point the
  // control waits for (9.4.2.4), resolved once the sequences are known.
  // `sequence_only` is set when the term is no expression (its actuals are
  // event expressions or sequences): it is then kept only as `signal`.
  struct SvaEventInstance {
    std::vector<Token> tokens;
    bool sequence_only {};
  };
  std::map<std::uint64_t, SvaEventInstance> sva_event_instances_;
  // The generate block whose procedures resolve_procedural_sva_endpoints
  // also rewrites (resolve_generate_assertion_references): their names see
  // the block's scopes (23.9), and the monitors become the block's.
  GenerateBody* sva_procedural_body_ {};
  // The sequences already reported (name, line, offset of the name), as a
  // generate block's scope sees its module's declarations again.
  std::set<std::tuple<std::string, std::size_t, std::size_t>>
      sva_cyclic_sequences_reported_;
  // A sequence or property declaration, by name, line and offset of its
  // name: the same across the scopes that see it.
  using SvaDeclarationKey = std::tuple<std::string, std::size_t, std::size_t>;
  // A property instance in the declaration of a property (IEEE 1800-2023
  // 16.12.17, F.7): the property it names, its weight (the time steps
  // guaranteed from the beginning of the declaration until it; none when
  // a bound is not a literal), whether `not` or a strong operator applies
  // to it (Restriction 1), and whether each actual is a formal of the
  // declaration, free of its formals, or bound to a local formal
  // (Restriction 4).
  struct SvaPropertyInstanceFact {
      SvaDeclarationKey callee;
      std::string callee_name;
      std::optional<std::int64_t> weight;
      bool restricted {};
      bool formal_actuals {};
  };
  struct SvaPropertyFacts {
      std::string name;
      SourceSpan name_span;
      bool disable {};
      std::vector<SvaPropertyInstanceFact> instances;
  };
  std::map<SvaDeclarationKey, SvaPropertyFacts> sva_property_facts_;
  // The recursive property declarations that break a restriction of
  // 16.12.17; an error was reported for each.
  std::set<SvaDeclarationKey> sva_illegal_recursive_;
  // Reports the recursive property declarations of the unit that break a
  // restriction of IEEE 1800-2023 16.12.17 (F.7), from the facts the
  // published trees of its declarations gave.
  void check_recursive_properties(const DesignUnit& unit);
  // `tick_prefix` names the hidden bits that report each clock's ticks to
  // a monitor with several clocks or one that `wakes`; without it a
  // multiclocked property is rejected and a property that wakes keeps its
  // clocking event. `expect_names`, for an expect statement (16.17), are
  // the names its procedure declares, which no hidden net can follow: a
  // disable or abort condition that reads one makes the monitor evaluate
  // at every time step of the attempt; a multiclocked expect property is
  // rejected.
  std::optional<SvaPrepared> prepare_sva_property(const DesignUnit& unit,
      const SystemVerilogConcurrentAssertion& directive, std::string& reason,
      std::string_view tick_prefix = { },
      const std::set<std::string>* expect_names = nullptr);
  // The tick call (site, plan, ...) with the given start operand. With
  // `disable_signal` the disabled operand is that 1-bit signal, the disable
  // condition's truth the directive's hidden net holds (16.12), read as it
  // is; without it the disabled operand is the condition itself. `wake`,
  // when not empty, follows the bounds: the monitor's wake bit, its abort
  // net (or 1'b0), its monitor flags and its tick bit
  // (runtime::simir::SvaOperation).
  std::vector<Token> sva_tick_call(const SvaPrepared& prepared,
      std::uint32_t site, std::span<const Token> start, const SourceSpan& span,
      bool sampled = false, std::span<const Token> disable_signal = { },
      std::span<const Token> wake = { });
  // The statements after `count = <tick>` that answer the tick's local-
  // variable requests and run it again until it completes (16.10): empty
  // for a plan without locals. `prefix` names the process's variables.
  std::vector<Token> sva_request_loop(const SvaPrepared& prepared,
      std::uint32_t site, std::span<const Token> tick, const std::string& prefix,
      const SourceSpan& span);
  // The statements that run the subroutine calls the tick queued (16.11):
  // empty for a plan without any.
  std::vector<Token> sva_call_loop(const SvaPrepared& prepared,
      std::uint32_t site, const std::string& prefix, const SourceSpan& span);
  // The declarations of the locals and the request loop's variables.
  std::vector<Token> sva_local_declarations(const SvaPrepared& prepared,
      const std::string& prefix, const SourceSpan& span) const;
  // Replaces each `expect` statement of a scope's processes and tasks with
  // the statements that evaluate its property (16.17). The hidden nets of
  // their disable conditions and the continuous assignments that keep them
  // go to `signals` and `concurrent_statements` of the scope.
  // Whether an expect statement declared its property in
  // `assertion_declarations`.
  bool resolve_expect_statements(const DesignUnit& scope,
      std::vector<Process>& processes,
      std::vector<TaskDeclaration>& tasks,
      std::vector<SignalDeclaration>& signals,
      std::vector<Statement>& concurrent_statements,
      std::vector<SystemVerilogAssertionDeclaration>& assertion_declarations);
  bool resolve_sva_directive(DesignUnit& unit, std::size_t index);
  // The monitor process of a directive (index) or of an end point.
  bool resolve_sva_monitor(DesignUnit& unit,
      const SystemVerilogConcurrentAssertion& directive, std::size_t index,
      const SvaEndpoint* endpoint);
  // Moves the concurrent assertion statements of procedures to directives
  // enabled by those procedures (IEEE 1800-2017 16.14.6).
  // `names_event_or_clocking` tells whether an identifier is an event
  // variable or a clocking block of the scope (16.14.6 c) 1)).
  void extract_procedural_assertions(
      std::vector<Process>& processes,
      std::vector<VariableDeclaration>& variables,
      std::vector<SystemVerilogConcurrentAssertion>& directives,
      std::vector<SystemVerilogAssertionDeclaration>& declarations,
      const std::function<bool(std::string_view)>& names_event_or_clocking);

  // Records on a procedure that holds concurrent assertion statements what
  // its clock inference needs while its tokens are at hand: the event
  // expressions of its one event control and whether a term of one appears in
  // the body (IEEE 1800-2023 16.14.6). The token ranges are the event control
  // after its `@` (empty when the procedure has none outside its body) and
  // the body.
  void record_procedure_clock_inference(Process& process,
      std::size_t control_begin, std::size_t control_end,
      std::size_t body_begin, std::size_t body_end);

  SystemVerilogClockingSkew parse_clocking_skew();

  // `parameter_unit` is the unit whose value parameters a bin's constant
  // expressions may name (IEEE 1800-2017 19.5).
  SystemVerilogCovergroupDeclaration parse_covergroup_declaration(
      const Token& start,
      SystemVerilogCovergroupOwnerKind owner_kind,
      const DesignUnit* parameter_unit = nullptr);

  void structure_covergroup_header(
      SystemVerilogCovergroupDeclaration& declaration);

  void structure_covergroup_formals(
      std::span<const Token> tokens,
      std::vector<SystemVerilogCovergroupFormal>& formals,
      std::string_view description);

  void read_covergroup_expressions(
      SystemVerilogCovergroupDeclaration& declaration, const Token& start);
  bool take_bin_guard(
      std::span<const Token>& rhs, SystemVerilogCoverageBin& bin);
  void structure_covergroup_options(
      SystemVerilogCovergroupDeclaration& declaration);

  void structure_covergroup_declarations(
      SystemVerilogCovergroupDeclaration& declaration);

  void structure_coverpoint_bins(
      SystemVerilogCoverageDeclaration& declaration);
  void structure_coverage_options(
      SystemVerilogCoverageDeclaration& declaration);
  void structure_cross_bins(
      SystemVerilogCoverageDeclaration& declaration);

  void add_covergroup_declaration(
      std::vector<SystemVerilogCovergroupDeclaration>& declarations,
      SystemVerilogCovergroupDeclaration declaration,
      const Token& start);

  SystemVerilogAssertionDeclaration parse_assertion_declaration(
      const Token& start,
      SystemVerilogAssertionDeclarationKind kind);

  // A boolean assertion operand parsed as an ordinary expression; empty
  // when the tokens use sequence or property operators.
  std::optional<Expression> assertion_expression(std::span<const Token> tokens);
  // The expression tree of a property or sequence declaration (or of the
  // property instance of a directive) for the VPI (IEEE 1800-2023
  // 37.50-37.54); empty when the body is not covered.
  std::optional<SystemVerilogAssertionTree> build_assertion_tree(
      const DesignUnit& unit, std::vector<Token> tokens,
      const SystemVerilogAssertionDeclaration* declaration,
      std::string* failure = nullptr);
  // Groups the sequences a published tree joins on different clocks into
  // multiclock sequence expressions (IEEE 1800-2023 37.56).
  static void wrap_multiclock_sequences(SystemVerilogAssertionTree& tree,
      const std::vector<Sensitivity>& default_clock, const SourceSpan& span,
      bool property_root);
  void publish_assertion_trees(const DesignUnit& unit,
      std::vector<SystemVerilogAssertionDeclaration>& declarations,
      std::vector<SystemVerilogConcurrentAssertion>& assertions);
  // A clocking event's tokens as an event control's sensitivities; empty
  // when they do not parse completely.
  // `guard`, if given, receives the `iff` guard of a control of one event;
  // each of several events carries its own (parse_sensitivity).
  std::vector<Sensitivity> assertion_clock_events(
      std::span<const Token> tokens, std::optional<Expression>* guard = nullptr);
  // A clocked inline property `assert property (@(e) ...)` becomes a
  // synthesized property declaration that the directive names.
  bool parse_generate_concurrent_assertion(GenerateBody& body);
  void resolve_generate_assertion_references(DesignUnit& unit);
  // A sequence or property declaration of a compiled package from its
  // source tokens (SystemVerilogPackageAssertions::sources), parsed in the
  // package's own source positions.
  [[nodiscard]] std::optional<SystemVerilogAssertionDeclaration>
  parse_compiled_assertion_declaration(std::vector<Token> source);
  // Whether a procedure of `body` may read the end point of a sequence the
  // block sees (`s.triggered`, `s(...).triggered`, `@s`, `@(s(...))`): a
  // name some visible sequence declaration has. Resolution decides which.
  [[nodiscard]] bool reads_sequence_endpoint(const DesignUnit& unit,
      const std::vector<const GenerateBody*>& outer,
      const GenerateBody& body) const;
  // `any_form`: declare the property whatever its first token (an expect
  // statement's property spec, 37.73); otherwise only a clocked or
  // disabled one.
  void declare_inline_property(
      SystemVerilogConcurrentAssertion& assertion,
      std::vector<SystemVerilogAssertionDeclaration>& declarations,
      bool any_form = false);
  SystemVerilogConcurrentAssertion parse_concurrent_assertion(
      const Token& start,
      SystemVerilogConcurrentAssertionKind kind,
      std::optional<Token> label = std::nullopt,
      bool expect = false);

  // A sampled value function other than $sampled in a disable condition or
  // a clock expression of an assertion, sequence or property names its
  // clock (IEEE 1800-2023 16.9.3, 16.12): one without a clocking argument in
  // a `disable iff (...)` or an `@(...)` of the tokens is an error, and in
  // all of them when `whole` (the condition of a default disable iff, 16.15).
  void check_explicitly_clocked_samples(
      std::span<const Token> tokens, bool whole);

  Statement parse_immediate_assertion(const Token& start);

  void structure_assertion_formals(
      SystemVerilogAssertionDeclaration& declaration);

  std::size_t structure_assertion_locals(
      SystemVerilogAssertionDeclaration& declaration);

  void structure_assertion_clock_and_disable(
      SystemVerilogAssertionDeclaration& declaration,
      std::size_t position);

  void resolve_assertion_references(DesignUnit& unit);
  // Copies the sequence and property declarations of the packages a unit
  // imports or names (`pkg::s`) into its declarations.
  void import_package_assertion_declarations(DesignUnit& unit);

  void resolve_assertion_declaration_references(DesignUnit& unit);

  std::vector<SystemVerilogCheckerInstance> parse_checker_instances();

  // Instantiates the unit's checkers and resolves its assertions.
  void resolve_unit_checkers(DesignUnit& unit);
  void instantiate_checkers(DesignUnit& unit);

  void structure_sequence_expression(
      SystemVerilogAssertionDeclaration& declaration);

  void structure_property_expression(
      SystemVerilogAssertionDeclaration& declaration);

  void structure_assertion_endpoints(
      SystemVerilogAssertionDeclaration& declaration);

  void parse_import_clause(
      std::vector<SystemVerilogImport>& imports,
      const Token& start);

  void parse_export_clause(
      std::vector<SystemVerilogExport>& exports,
      const Token& start);

  [[nodiscard]] bool dpi_declaration_start(
      std::string_view direction) const;

  void parse_dpi_declaration(
      std::vector<SystemVerilogDpiDeclaration>& declarations,
      const Token& start,
      SystemVerilogDpiDirection direction,
      SystemVerilogDpiOwnerKind owner_kind,
      std::string owner_identity);

  void structure_dpi_declaration(
      SystemVerilogDpiDeclaration& declaration);

  void structure_dpi_profile(
      SystemVerilogDpiDeclaration& declaration,
      std::size_t callable_position,
      std::size_t name_position);

  [[nodiscard]] bool
  compilation_unit_class_method_definition_start() const;

  void resolve_dpi_declarations(
      std::vector<SystemVerilogDpiDeclaration>& declarations,
      const std::vector<FunctionDeclaration>& functions,
      const std::vector<TaskDeclaration>& tasks);

  DesignUnit parse_package(const Token& start);

  SystemVerilogClassDeclaration parse_class(
      const Token& start,
      support::ScopedName enclosing_scope,
      bool virtual_class = false,
      bool interface_class = false);

  SystemVerilogClassDeclaration parse_class_forward_declaration(
      const Token& start,
      support::ScopedName enclosing_scope);

  void add_class_declaration(
      std::vector<SystemVerilogClassDeclaration>& declarations,
      SystemVerilogClassDeclaration declaration,
      const Token& location);

  bool parse_class_property(
      SystemVerilogClassDeclaration& declaration,
      const Token& start);

  SystemVerilogClassMethod parse_class_method(
      const Token& start,
      SystemVerilogClassMethodKind kind,
      SystemVerilogClassVisibility visibility,
      bool is_static,
      bool is_virtual,
      bool is_pure,
      bool is_final,
      bool is_extern,
      const support::ScopedName& owner_identity);

  SystemVerilogClassMethod parse_class_out_of_block_method(
      const Token& start,
      SystemVerilogClassMethodKind kind);

  SystemVerilogClassConstraint parse_class_constraint(
      const Token& start,
      const support::ScopedName& owner_identity,
      SystemVerilogClassVisibility visibility,
      bool is_static,
      bool is_pure,
      bool is_extern);

  std::vector<Expression> parse_constraint_block_expressions(
      std::string_view close_message,
      std::string close_code);

  VerilogUdpDeclaration parse_udp_declaration(const Token& start);

  VerilogSpecifyBlock parse_specify_block(const Token& start);

  void parse_specparam_declaration(
      VerilogSpecifyBlock& block,
      const Token& start);

  VerilogModulePathDeclaration parse_specify_module_path(
      const Token& start,
      Expression condition = {},
      bool conditional = false,
      bool ifnone = false);

  VerilogSpecifyPulseDeclaration parse_specify_pulse_declaration(
      const Token& start,
      bool controls_style,
      VerilogPulseStyle style,
      bool show_cancelled);

  VerilogTimingCheckEvent parse_verilog_timing_check_event();

  VerilogTimingCheckDeclaration parse_verilog_timing_check(
      const Token& start,
      VerilogTimingCheckKind kind);

  VerilogUdpTableRow parse_udp_table_row(
      const VerilogUdpDeclaration& declaration);

  std::optional<VerilogUdpLevelSymbol> parse_udp_level_symbol();

  std::optional<VerilogUdpOutputSymbol> parse_udp_output_symbol(
      bool allow_no_change);

  struct AnsiCallableFormal {
    Token name;
    Type type;
    PortDirection direction{PortDirection::Input};
    bool reference{};
    bool const_reference{};
    bool static_reference{};
    std::optional<Expression> default_value;
    // The formal's data type and unpacked dimension tokens, which a DPI
    // export's generated service declarations repeat.
    std::vector<Token> type_tokens;
    std::vector<Token> dimension_tokens;
    // FunctionArgument::systemverilog_declared_order.
    std::uint64_t declared_order{};
  };

  std::vector<AnsiCallableFormal> parse_ansi_callable_formals(
      std::string_view kind,
      const std::function<void(const Token&)>& declare);

  FunctionDeclaration parse_function(
      const Token& start,
      bool prototype = false,
      bool default_automatic = false);

  void validate_function_body(
      const FunctionDeclaration& function,
      const Token& start);

  TaskDeclaration parse_task(
      const Token& start,
      bool prototype = false,
      bool default_automatic = false);

  void validate_task_body(
      const TaskDeclaration& task,
      const Token& start);

  void parse_genvar_declaration(DesignUnit& unit);

  void parse_generated_genvar_declaration(
      GenerateBody& body,
      std::vector<std::string>& local_genvars);

  void parse_generate_region(
      DesignUnit& unit, const Token& generate_token);

  GenerateRegion parse_static_generate_block();

  GenerateRegion parse_conditional_generate(
      const Token& start,
      std::optional<std::size_t> direct_ordinal = std::nullopt);

  GenerateRegion parse_iterative_generate(const Token& start);

  GenerateRegion parse_selection_generate(
      const Token& start,
      std::optional<std::size_t> direct_ordinal = std::nullopt);

  void parse_generate_branch(
      std::string& scope,
      std::size_t& implicit_scope_ordinal,
      GenerateBody& body,
      std::size_t implicit_ordinal,
      bool allow_direct_conditional_nesting);

  void normalize_systemverilog_generate_names(DesignUnit& unit);
  void check_systemverilog_name_spaces(const DesignUnit& unit);

  void parse_generate_declaration(
      GenerateBody& body,
      std::vector<std::string>& local_names);

  void parse_generate_typedef(
      GenerateBody& body,
      std::vector<std::string>& local_names,
      const Token& start);

  void parse_generated_parameter_group(
      GenerateBody& body,
      std::vector<std::string>& local_names,
      const bool local,
      const Token& start);

  Type parse_parameter_type();

  Expression signed_parameter_value(

      Expression value, bool signing_only, bool is_signed);
  // `type(data_type)` or `type(expression)` as a data type (6.23).
  [[nodiscard]] bool type_operator_data_type_start() const;
  std::optional<Type> parse_type_operator_type();
  // FSIM-SV-SEM-481: a type reference declaring a variable without `var`
  // (IEEE 1800-2023 6.23).
  void report_type_reference_without_var(const Token& at_token);
  Type parse_type_parameter_actual();

  void add_parameter(
      DesignUnit& unit,
      ParameterDeclaration parameter,
      const Token& name);

  void parse_parameter_group(
      DesignUnit& unit,
      const bool local,
      const bool port_list,
      const Token& start,
      bool class_list = false);

  void parse_parameter_port_list(
      DesignUnit& unit,
      const Token& hash,
      bool class_list = false);

  std::vector<Instance> parse_instances();

  void parse_defparam_declaration(
      std::vector<VerilogDefparamDeclaration>& declarations,
      const Token& start);

  void normalize_udp_instances(ParsedDesign& design);

  void parse_parameter_overrides(
      Instance& instance,
      const Token& hash);

  void parse_module_ports(DesignUnit& unit);
  void validate_non_ansi_port_selections(const DesignUnit& unit);
  void finalize_non_ansi_port_expressions(DesignUnit& unit);

  void skip_to_port_delimiter();

  [[nodiscard]] bool is_direction_keyword() const;

  PortDirection parse_direction();

  static Type default_verilog_type();

  Type default_port_net_type() const;

  void require_default_port_net_type(
      const Token& location,
      const bool explicit_type);

  [[nodiscard]] bool is_net_type_keyword() const;

  [[nodiscard]] bool is_named_type_reference_start(
      const std::size_t offset = 0) const;

  Type parse_named_type();
  // Whether packed dimensions (`[l:r]...`) followed by a declared name start
  // at `cursor`.
  [[nodiscard]] bool packed_declarator_at(std::size_t cursor) const;
  // Parses packed dimensions declared over a named type (`t [1:0]`, IEEE
  // 1800-2023 7.4.1), which compose with its shape where it is known.
  void parse_named_type_dimensions(Type& type);
  // What `member` of `package` names, from the packages parsed so far or
  // the compiled ones.
  [[nodiscard]] SystemVerilogPackageMember package_member(
      std::string_view package, std::string_view member) const;
  // What a type name (`p::t`, or `t` through an import in effect) names
  // in a package; none when it names no package member.
  // Whether `name` names a std package class that no value declared so
  // far in this unit hides (IEEE 1800-2023 26.7).
  [[nodiscard]] bool standard_class_name_visible(std::string_view name) const;
  // What `name` (`t`, or `p::t`) names among the package members
  // visible by import or package scope (gate BE R5: by identifiers).
  [[nodiscard]] SystemVerilogPackageMember imported_member(
      const support::ScopedName& name) const;
  // Whether the identifier at `cursor` (`t` or `p::t`) is followed by a
  // packed dimension and names a package data type.
  [[nodiscard]] bool imported_packed_type_at(std::size_t cursor) const;

  Type parse_virtual_interface_type(
      const Token& start);

  void parse_virtual_interface_declaration(
      DesignUnit& unit,
      const Token& start);
  // The declaration into the variables of a generate block (IEEE 1800-2023
  // 25.9): `signals` are the block's signals, checked for a duplicate name.
  void parse_virtual_interface_declaration(
      std::vector<VariableDeclaration>& variables,
      const std::vector<SignalDeclaration>& signals,
      const std::vector<SignalDeclaration>& ports,
      const Token& start);

  // A struct or union type; `complete` is cleared when its member list is
  // missing.
  Type parse_systemverilog_aggregate_type(bool* complete = nullptr);
  Type parse_systemverilog_enum_type(
      std::vector<EnumLiteralDeclaration>* literals = nullptr);

  void parse_typedef(
      DesignUnit& unit,
      const Token& start);
  bool parse_local_type_parameter(DesignUnit& local_declarations);

  void parse_nettype(
      DesignUnit& unit,
      const Token& start);

  void parse_alias_statement(
      DesignUnit& unit,
      const Token& start);

  void parse_let_declaration(
      DesignUnit& unit,
      const Token& start);

  void parse_optional_net_type(Type& type);

  void parse_optional_signedness(Type& type);

  void parse_optional_range(Type& type);

  bool parse_optional_container_dimension(Type& type);

  [[nodiscard]] bool is_declaration_start() const;

  [[nodiscard]] bool is_block_declaration_start() const;

  [[nodiscard]] bool instance_start() const;

  void parse_event_declaration(
      DesignUnit& unit, const Token& start);

  void parse_declaration(DesignUnit& unit);

  void parse_procedural_declaration(Statement& block);

  static void update_or_add_port(DesignUnit& unit,
                                 SignalDeclaration declaration);

  static bool update_existing_port_type(
      DesignUnit& unit, const SignalDeclaration& declaration);

  [[nodiscard]] bool verilog_drive_strength_start() const;

  std::optional<VerilogDriveStrength>
  parse_verilog_drive_strength(std::string_view context);

  std::optional<VerilogChargeStrength>
  parse_verilog_charge_strength(std::string_view context);

  std::vector<Statement> parse_continuous_assignments(const Token& start);

  [[nodiscard]] bool is_gate_primitive() const;

  // A gate-instance array whose bounds are not literals becomes a loop
  // generate in `regions` (IEEE 1800-2017 28.3.5, 27.4).
  void parse_gate_primitive(
      std::vector<Statement>& statements,
      std::vector<VerilogPrimitiveInstance>& primitives,
      const std::vector<SignalDeclaration>& signals,
      const std::vector<SignalDeclaration>& ports,
      std::vector<GenerateRegion>* regions = nullptr);
  GenerateRegion generate_gate_array(const Token& instance_start,
      const std::string& instance_name,
      std::pair<std::size_t, std::size_t> header,
      std::array<std::size_t, 4U> bounds,
      const std::vector<const Expression*>& terminals,
      const std::vector<std::pair<std::size_t, std::size_t>>& terminal_tokens,
      std::size_t outputs,
      const std::vector<SignalDeclaration>& signals,
      const std::vector<SignalDeclaration>& ports);

  void parse_switch_primitive(
      std::vector<Statement>& statements,
      std::vector<VerilogPrimitiveInstance>& primitives,
      const std::vector<SignalDeclaration>& signals,
      const std::vector<SignalDeclaration>& ports);

  Process parse_always();

  Process parse_initial();

  Process parse_final();

  std::vector<Sensitivity> parse_sensitivity();

  [[nodiscard]] bool cycle_paths_are_safe(
      const std::vector<Statement>& statements) const;

  void skip_case_statement();

  Statement parse_case_statement(
      const Token& start,
      const CaseMatchKind match_kind,
      const CaseQualifier qualifier = CaseQualifier::None);

  void parse_procedural_loop_body(
      const Token& start, Statement& statement);

  Statement parse_procedural_for_statement(const Token& start);
  Statement parse_procedural_for_statement_body(
      const Token& start,
      std::vector<VariableDeclaration>& extra_declarations,
      std::vector<Statement>& extra_initializations);

  Statement parse_procedural_foreach_statement(const Token& start);
  // A statement label (9.3.5) on a parsed statement other than a block.
  Statement label_statement(const Token& label, bool for_loop,
                            bool foreach_loop, Statement statement);

  Statement parse_repeat_statement(const Token& start);

  Statement parse_while_statement(const Token& start);

  Statement parse_do_while_statement(const Token& start);

  Statement parse_forever_statement(const Token& start);
  Statement parse_fork_statement(const Token& start);

  void parse_report_message(Statement& statement);
  void parse_fatal_arguments(Statement& statement);

  void parse_nonfatal_report_arguments(
      Statement& statement,
      const Token& task);

  std::optional<Statement> parse_statement();
  [[gnu::noinline]] std::optional<Statement> parse_if_statement(
      const Token& start);
  std::optional<Statement> parse_statement_unhoisted();
  std::optional<Type> import_interface_type(DesignUnit& unit);
  enum class InterfaceMemberKind { type, parameter, object };
  [[nodiscard]] const DesignUnit* interface_path_unit(
      const DesignUnit& unit, std::string_view first,
      const std::vector<std::string>& path, std::size_t count,
      std::size_t* failed) const;
  std::optional<std::string> import_interface_member(
      DesignUnit& unit, const std::string& first,
      const std::vector<std::string>& path, const SourceSpan& anchor,
      InterfaceMemberKind kind);
  void import_interface_member_references(DesignUnit& unit);
  // A type named through a generic interface port (`interface.mp p;
  // typedef p.t t;`) depends on the interface the port is connected to
  // (IEEE 1800-2017 25.5, 25.10), which only the instantiating unit
  // supplies. The reference is parsed as the hidden typedef that
  // import_interface_member will declare, and imported once the whole
  // design is parsed.
  struct PendingGenericInterfaceType {
    std::string unit;
    std::string port;
    std::vector<std::string> path;
    Token anchor;
    // Where the hidden typedef belongs in the unit's type aliases.
    std::size_t position{};
  };
  std::vector<PendingGenericInterfaceType> pending_generic_interface_types_;
  void resolve_generic_interface_types(ParsedDesign& design);
  // The design being parsed; earlier units are visible to later ones.
  ParsedDesign* parsed_design_{};
  [[gnu::noinline]] void prepend_hoisted_statements(
      std::optional<Statement>& statement, std::size_t mark);
  std::optional<Statement> parse_matches_conditional_assignment();
  std::optional<Statement> parse_randcase(const Token& start);
  std::optional<Statement> parse_randsequence(const Token& start);
  [[nodiscard]] std::vector<Token> synthetic_tokens(
      std::string_view text, const SourceSpan& span) const;
  // One generated name token that stands for the node kind `marker`: its
  // text is only a display name, and the expression or task call parsed from
  // it carries the marker.
  [[nodiscard]] static std::vector<Token> marked_name_tokens(
      support::ExpressionMarker marker, const SourceSpan& span);
  std::optional<Statement> parse_generated_statement(
      std::vector<Token> tokens, const SourceSpan& span);
  // Parses module items (variable declarations and procedures) from
  // generated tokens into a unit.
  void parse_generated_items(
      std::vector<Token> tokens, const SourceSpan& span, DesignUnit& unit);
  std::vector<Token> balanced_tokens(TokenKind open, TokenKind close);
  // Rewritten randcase/randsequence blocks get distinct generated names.
  std::size_t generated_statement_counter_ {};
  // The result and ANSI formal type tokens of the callables of the unit
  // being parsed, by name; a DPI export's service repeats them.
  struct CallableTypeTokens {
    bool function {};
    std::vector<Token> result;
    std::vector<std::pair<std::vector<Token>, std::vector<Token>>> formals;
  };
  std::unordered_map<std::string, CallableTypeTokens> callable_type_tokens_;
  // A callable of a generate block that has the name of one already
  // recorded replaces its tokens only while the block is parsed (the block's
  // export reads them at its end); the module's own are restored then.
  std::vector<std::pair<std::string, CallableTypeTokens>>
      shadowed_callable_tokens_;
  std::size_t generate_block_depth_ {};
  CallableTypeTokens& begin_callable_tokens(const std::string& name) {
    if (generate_block_depth_ != 0U) {
      if (const auto found = callable_type_tokens_.find(name);
          found != callable_type_tokens_.end()) {
        shadowed_callable_tokens_.emplace_back(name, found->second);
      }
    }
    return callable_type_tokens_[name];
  }
  // Declares hidden module items through which a context import's C code
  // calls the unit's DPI exports (IEEE 1800-2023 35.5.3, 35.9). The
  // compilation unit's exports are those of its package, declared at the
  // top level (35.5.2).
  void generate_dpi_export_service(
      DesignUnit& unit,
      const std::vector<SystemVerilogDpiDeclaration>& declarations,
      const std::unordered_map<std::string, CallableTypeTokens>& tokens,
      bool compilation_unit);
  // The hidden imports and call task of one export (IEEE 1800-2023 35.5.3).
  bool dpi_export_wrapper(
      const SystemVerilogDpiDeclaration& declaration,
      const std::vector<std::pair<PortDirection, bool>>& formals,
      const CallableTypeTokens& tokens,
      std::string_view tag,
      std::string_view callable,
      std::string_view end_callable,
      std::vector<DpiGeneratedItem>& items);
  // Parses the generated items of an export service into `unit`, and gives
  // the imports and callables each declares its typed role.
  void parse_generated_dpi_items(
      const std::vector<DpiGeneratedItem>& items,
      const SourceSpan& span,
      DesignUnit& unit);
  // The exports declared in a generate block, which export the callables of
  // that block (IEEE 1800-2023 35.7): the block gets its own export service.
  void finish_generate_block_dpi_exports(
      GenerateBody& body,
      std::vector<SystemVerilogDpiDeclaration> exports);
  // The compilation unit's callables, whose type tokens the module parses
  // that follow would otherwise discard.
  std::unordered_map<std::string, CallableTypeTokens>
      compilation_unit_callable_tokens_;
  void record_compilation_unit_callable(const std::string& name) {
    if (const auto found = callable_type_tokens_.find(name);
        found != callable_type_tokens_.end()) {
      compilation_unit_callable_tokens_[name] = found->second;
    }
  }
  // The DPI exports of the generate block being parsed, and a counter that
  // names the services of the blocks apart.
  std::vector<SystemVerilogDpiDeclaration> block_dpi_exports_;
  std::size_t dpi_export_block_tag_ {};
  // The monitor sites of `expect` statements (16.17).
  std::uint32_t expect_sites_ {};
  // The scopes of the generate block whose assertions are being resolved
  // (SvaNameScope), the module first; empty for the module's own.
  std::vector<SvaNameScope> sva_scopes_;
  // The scopes an assertion of `unit` resolves the names of its clocking
  // events in.
  [[nodiscard]] std::vector<SvaNameScope> sva_name_scopes(
      const DesignUnit& unit) const;
  // Assignments nested in expressions (IEEE 1800-2017 11.3.6) run as
  // statements ahead of the statement that contains them.
  std::size_t statement_hoist_depth_ {};
  // The if statement parsed next heads or continues the series of
  // conditions of a unique, unique0 or priority if (IEEE 1800-2023 12.4.2).
  bool qualified_if_chain_ {};
  std::vector<Statement> hoisted_statements_;

  struct DecimalRatio {
    std::uint64_t numerator{};
    std::uint64_t denominator{1};
  };

  static std::optional<DecimalRatio> decimal_ratio(
      const std::string_view spelling);

  DelayAlternative parse_verilog_delay_alternative(bool parenthesized = true);

  static void set_selected_delay(
      Delay& delay,
      const DelayAlternative& alternative);

  Delay parse_verilog_delay_value(const bool parenthesized);

  Delay parse_verilog_delay(
      const Token& start,
      const std::size_t maximum_values = 1);

  Expression parse_lvalue();

  struct BinaryOperation {
    int precedence;
    std::string name;
  };

  std::optional<BinaryOperation> binary_operation() const;

  Expression parse_expression(int minimum_precedence = 0);

  std::optional<SystemVerilogDecimalLiteral>
      parse_systemverilog_decimal_literal(
          const Token& number,
          const std::optional<Token>& unit);

  Expression parse_unary();

  Expression parse_primary();
  Expression parse_primary_impl();

  Expression parse_postfix(Expression expression);
  // `subject dist { ... }` after its subject (IEEE 1800-2017 18.5.4).
  Expression parse_dist_list(Expression subject);

  // LexResult::source_identities: the names of the files that name their
  // $unit packages (compilation_unit_package).
  std::map<std::string, std::string, std::less<>> source_identities_;
  // A token's text for a digest: a `__FILE__` expansion (or text derived
  // from one) names the file by its identity, not by where it lies.
  [[nodiscard]] std::string location_independent_text(
      const Token& token) const;
  Language language_;
  StandardRevision standard_revision_;
  // Synthetic randsequence token vectors do not share the preprocessed input
  // ordinal space. Their references intentionally carry ordinal zero.
  bool synthetic_token_stream_ { };

  /// Reads other tokens (saved or synthesized) from their first one while it
  /// lives, then continues where the parser was. The one way to do that:
  /// names read there have no place in the input's order.
  class SavedTokenReading {
   public:
    SavedTokenReading(VerilogParser& parser, std::vector<Token> tokens)
        : parser_(parser),
          tokens_(std::exchange(parser.tokens_, std::move(tokens))),
          index_(std::exchange(parser.index_, 0U)),
          synthetic_(std::exchange(parser.synthetic_token_stream_, true)) {}
    SavedTokenReading(const SavedTokenReading&) = delete;
    SavedTokenReading& operator=(const SavedTokenReading&) = delete;
    ~SavedTokenReading() {
      parser_.tokens_ = std::move(tokens_);
      parser_.index_ = index_;
      parser_.synthetic_token_stream_ = synthetic_;
    }

   private:
    VerilogParser& parser_;
    std::vector<Token> tokens_;
    std::size_t index_;
    bool synthetic_;
  };
  std::string compatibility_profile_ { "none" };
  KeywordSet keyword_set_;
  std::vector<KeywordSet> keyword_stack_;
  std::unordered_set<std::string> non_ansi_ports_;
  struct NonAnsiPortSelection {
    std::string port_name;
    Expression left;
    Expression right;
    SourceSpan span;
    // The whole `name[...]` port expression, for a selection that becomes
    // a port expression.
    Expression expression;
  };
  std::vector<NonAnsiPortSelection> non_ansi_port_selections_;
  // A non-ANSI port whose port expression is not a whole port name: an
  // explicit `.name(expression)`, a concatenation, a selection, or a name
  // listed more than once (IEEE 1800-2017 23.2.2.1). An unnamed port has a
  // generated external name.
  struct NonAnsiPortExpression {
    std::string external;
    std::optional<Expression> expression;
    SourceSpan span;
  };
  std::vector<NonAnsiPortExpression> non_ansi_port_expressions_;
  // The design unit's default lifetime for its tasks and functions
  // (`module automatic m;`, IEEE 1800-2017 6.21).
  bool unit_default_automatic_ = false;
  // Typedef data types by name, latest first, so `T [N:M]` can expand a
  // packed array of a named integral vector type (IEEE 1800-2017 7.4.1).
  // By name: a typedef of this unit, and a package typedef also by its
  // package-qualified name (gate BE R5: keyed by identifiers).
  std::map<support::ScopedName, Type> packed_typedef_types_;
  [[nodiscard]] std::optional<Type> parse_named_packed_array_type();
  // Declares, in `unit`, the literals of anonymous enumerations parsed as
  // aggregate members since the last call (IEEE 1800-2017 6.19, 7.2).
  void declare_member_enumerations(DesignUnit& unit);
  std::vector<std::pair<Type, std::vector<EnumLiteralDeclaration>>>
      member_enumerations_;
  // Reports packed dimensions about to be read over a data type that takes
  // none: an integer type of predefined width, a real, a string, a chandle,
  // an event or a type reference (IEEE 1800-2023 7.4.1, A.2.2.1). True when
  // it reported them. `type_reference` marks a type written `type(...)`.
  bool reject_packed_dimensions_over(
      const Type& type, bool type_reference = false);
  // Reports those packed dimensions and reads past them, so the declarator
  // that follows parses without further diagnostics.
  void skip_packed_dimensions_over(const Type& type);
  // Parses the packed dimensions after `element` and flattens them, with
  // the element's own range innermost.
  [[nodiscard]] Type packed_array_of_type(
      const Type& element, const SourceSpan& span);
  // Gives a packed structure with parameter-dependent member ranges a
  // range expression spanning its members; false when it cannot.
  [[nodiscard]] bool aggregate_width_expression(
      Type& type, const SourceSpan& span) const;
  std::unordered_set<std::string> body_port_declarations_;
  // Modport callables named before their declaration, resolved at the end
  // of the interface (IEEE 1800-2017 25.7).
  struct PendingModportCallable {
    std::size_t modport { };
    std::size_t member { };
    Token token;
    bool import { };
    std::optional<bool> explicit_function;
  };
  std::vector<PendingModportCallable> pending_modport_callables_;
  // Interface subroutines declared only by a modport prototype (`export
  // task send(input int v)`, IEEE 1800-2017 25.7.2); a definition in the
  // interface replaces the prototype.
  std::unordered_set<std::string> modport_prototype_callables_;
  void declare_interface_prototype(
      DesignUnit& unit, const Token& start, FunctionDeclaration function);
  void declare_interface_prototype(
      DesignUnit& unit, const Token& start, TaskDeclaration task);
  bool replace_modport_prototype(
      DesignUnit& unit, FunctionDeclaration& function);
  bool replace_modport_prototype(DesignUnit& unit, TaskDeclaration& task);
  std::unordered_set<std::string> port_type_refinements_;
  // Non-ANSI ports whose direction declaration names a net or data type;
  // such a port cannot be declared again (IEEE 1800-2017 23.2.2.1).
  std::unordered_set<std::string> explicit_port_types_;
  void check_port_redeclaration(const Type& port_type, bool port_explicit,
      const Type& data_type, const Token& name, std::string_view what);
  std::unordered_set<std::string> current_procedural_names_;
  std::unordered_map<std::string, Type> current_procedural_types_;
  // Typedefs declared in the enclosing procedural blocks (IEEE 1800-2017
  // 6.18): a use of the name denotes the aliased type.
  std::unordered_map<std::string, Type> block_typedef_types_;
  // Names of typedefs declared in procedural blocks of the current unit;
  // a use of one as an operand (a type actual) is not an implicit net.
  std::unordered_set<std::string> procedural_typedef_names_;
  // Nonzero while parsing a class declaration.
  std::size_t class_parse_depth_ { };
  // Design-unit-level dynamic arrays, queues and associative arrays, whose
  // built-in methods may omit empty parentheses (IEEE 1800-2017 13.4.5).
  std::unordered_set<std::string> unit_container_names_;
  // Module-level string variables, for `foreach (s[i])` (IEEE 1800-2023
  // 12.7.3).
  std::unordered_set<std::string> unit_string_names_;
  // Port names of the unit being parsed.
  std::unordered_set<std::string> unit_port_names_;
  // Types of unit-level variables: a name that names one is a value (not a
  // type or scope), and a method of a container element may omit its
  // parentheses (IEEE 1800-2017 13.4.5).
  std::unordered_map<std::string, Type> unit_foreach_types_;
  // Nonzero while parsing a constraint block or a delay value, where `->`
  // is not the logical implication operator.
  std::size_t constraint_parse_depth_ { };
  std::unordered_set<std::string> current_function_arguments_;
  std::string current_function_name_;
  bool in_function_{};
  // Whether the callable being parsed has automatic lifetime.
  bool automatic_callable_{};
  struct LifetimeScope {
    bool& flag;
    bool saved;
    LifetimeScope(bool& target, const bool automatic)
        : flag(target), saved(target) {
      flag = automatic;
    }
    LifetimeScope(const LifetimeScope&) = delete;
    LifetimeScope& operator=(const LifetimeScope&) = delete;
    ~LifetimeScope() { flag = saved; }
  };
  bool current_function_returns_void_{};
  bool in_task_{};
  std::unordered_map<std::string, std::size_t>
      current_generate_names_;
  std::unordered_map<std::string, std::size_t>
      current_loop_names_;
  std::size_t current_loop_depth_{};
  // A hoisted nested unit's enclosing unit, by the nested unit's name, and
  // the names each enclosing unit declares.
  std::unordered_map<std::string, std::string> nested_unit_parents_;
  std::unordered_map<std::string, std::unordered_set<std::string>>
      nested_parent_known_names_;
  // References in a nested unit to a declaration of an enclosing unit; the
  // unit is read again with each made an upward name (23.8).
  struct NestedUpwardReference {
    SourceSpan span;
    std::string name;
    std::string ancestor;
  };
  std::vector<NestedUpwardReference> nested_upward_references_;
  // DPI declarations of generate blocks, declared in their module.
  std::vector<SystemVerilogDpiDeclaration> generate_dpi_declarations_;
  // The exports a generate block defines itself (IEEE 1800-2023 35.7): the
  // block's own service runs them, and the module lists them for its C
  // header (35.5.4) once its own declarations are resolved.
  std::vector<SystemVerilogDpiDeclaration> generate_block_dpi_exports_;
  std::unordered_set<std::string> declared_genvars_;
  std::vector<Token> external_genvar_uses_;
  std::size_t next_implicit_generate_scope_{1};
  std::vector<ImplicitNetReference> implicit_net_references_;
  std::vector<WildcardImportUse> wildcard_import_uses_;
  std::size_t unit_package_import_count_ { };
  std::unordered_set<std::string> container_iterator_names_;
  std::vector<SystemVerilogImport>
      compilation_unit_imports_;
  // Compilation-unit ($unit) parameters, typedefs and data objects
  // (IEEE 1800-2017 3.12.1) collect in a synthetic package that later units
  // of the compilation unit import.
  std::optional<DesignUnit> compilation_unit_package_;
  DesignUnit& compilation_unit_package(const Token& start);
  // The $unit time unit and precision: the compilation-unit timeunit, else
  // the `timescale in effect (IEEE 1800-2023 3.14.2.3).
  [[nodiscard]] std::pair<std::string, std::string>
  compilation_unit_time_scale() const;
  void parse_compilation_unit_declaration();
  std::unordered_map<std::string, std::string>
      dpi_import_linkage_profiles_;
  std::vector<SystemVerilogAssertionDeclaration>
      compilation_unit_checkers_;
  std::vector<SystemVerilogImport> active_package_imports_;
  SystemVerilogPackageMembers package_members_;
  // The package being parsed, and the names it refers to through its
  // wildcard imports.
  std::string parsing_package_;
  std::unordered_set<std::string> package_wildcard_references_;
  SystemVerilogPackageMemberLookup package_member_lookup_;
  SystemVerilogPackageAssertionLookup package_assertion_lookup_;
  // The sequence and property declarations of each package a unit of this
  // parse imports from (import_package_assertion_declarations): a package
  // this parse holds, else the lookup's (sources parsed here); null when
  // neither knows the package.
  std::map<std::string, std::shared_ptr<const std::vector<SystemVerilogAssertionDeclaration>>,
      std::less<>>
      sva_package_declarations_;
  std::string current_default_nettype_{"wire"};
  std::string current_default_decay_time_;
  void parse_default_decay_time(const Token& tick, const Token& directive);
  bool current_cell_define_{};
  VerilogUnconnectedDrive current_unconnected_drive_{
      VerilogUnconnectedDrive::None};
  std::uint64_t current_time_unit_magnitude_{1};
  std::string current_time_unit_;
  std::string current_time_precision_;
  std::uint64_t compilation_time_unit_magnitude_{1};
  std::string compilation_time_unit_;
  std::string compilation_time_precision_;
  bool compilation_time_unit_declared_{};
  bool compilation_time_precision_declared_{};
  bool compilation_unit_has_design_item_{};
  // The tokens of compilation-unit items outside every design element.
  support::Xxh64 compilation_unit_items_digest_;
  // Digests the tokens of one compilation-unit item, [begin, position()):
  // the content of the design elements it added (from `first_unit` on), or
  // of the compilation-unit items when it added none.
  void record_unit_digests(
      ParsedDesign& design, std::size_t begin, std::size_t first_unit);
  // Folds each design element's context into its digest.
  void finish_unit_digests(ParsedDesign& design);
  std::uint64_t module_time_unit_magnitude_{1};
  std::string module_time_unit_;
  std::string module_time_precision_;
  bool module_time_unit_declared_{};
  bool module_time_precision_declared_{};
  std::size_t next_bind_unit_ { };
  // Checkers declared anywhere in the current module body.
  std::unordered_set<std::string> unit_checker_names_;
  // Units whose checker instances wait for a later checker declaration.
  std::vector<std::string> deferred_checker_units_;
  bool module_has_non_time_item_{};
  bool program_generate_context_{};
  // The last parameter type was a signing without a range (6.20.2).
  bool parameter_signing_only_{};
  bool in_verilog_attribute_ { };
  std::vector<SystemVerilogFsmPragma> pending_systemverilog_fsm_pragmas_;
  std::optional<std::size_t>
      pending_systemverilog_fsm_pragma_target_position_;
};

// The spelling of a type actual in a `C#(...)` selection
// (verilog_parser_expressions.cpp).
[[nodiscard]] std::string class_actual_type_spelling(const Type& type);

}  // namespace fsim::frontend
