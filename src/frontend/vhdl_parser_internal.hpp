// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "fsim/frontend/parser.hpp"

#include "parser_support.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::frontend {

using detail::decimal_i64;
using detail::decimal_u64;
using detail::vhdl_name;

// The written identifier of a declaration's name token when it is not the
// decoded name (an extended identifier, or a basic identifier written in
// another case), else empty: a declaration's vhdl_spelling (IEEE 1076-2019
// 15.4; gate BD2 m44, F-K-V152).
// A part of a selected name in the text the front end keeps for it (IEEE
// 1076-2008 8.3, 15.4.3): an extended identifier as written, so a '.' inside
// it is never read as a separator (`\a.b\` is one part) and it stays
// distinct from every basic identifier; a basic identifier decoded (gate BE
// H6 risk probes q01-q06).
[[nodiscard]] inline std::string vhdl_selected_part(const std::string_view text)
{
    return support::is_extended_vhdl_identifier(text) ? std::string { text }
                                                      : vhdl_name(text);
}

[[nodiscard]] inline std::string vhdl_written_spelling(const Token& name)
{
    return name.text == vhdl_name(name.text) ? std::string { }
                                             : std::string { name.text };
}

// The identity of an identifier as a string (15.4): a basic identifier's
// decoded (folded) name, an extended identifier's written text. Two
// declarations name the same identifier exactly when their keys are equal.
[[nodiscard]] inline std::string vhdl_identity_key(const Token &name) {
  return support::is_extended_vhdl_identifier(name.text)
             ? std::string{name.text}
             : vhdl_name(name.text);
}
template <typename Declaration>
[[nodiscard]] std::string vhdl_declared_identity_key(
    const Declaration &declaration) {
  return support::is_extended_vhdl_identifier(declaration.vhdl_spelling)
             ? declaration.vhdl_spelling
             : declaration.name;
}

// Gives each declaration a construction function appends to `declarations`
// under one name token that token's written identifier (vhdl_spelling, 15.4)
// on every return path of the function. Only the appended entries are
// visited.
template <typename Declarations> class VhdlWrittenSpellingScope {
public:
  VhdlWrittenSpellingScope(Declarations &declarations, const Token &name)
      : declarations_(declarations), first_(declarations.size()),
        name_(vhdl_name(name.text)), spelling_(vhdl_written_spelling(name)) {}
  VhdlWrittenSpellingScope(const VhdlWrittenSpellingScope &) = delete;
  VhdlWrittenSpellingScope &operator=(const VhdlWrittenSpellingScope &) =
      delete;
  ~VhdlWrittenSpellingScope() {
    for (auto index = first_; index < declarations_.size(); ++index) {
      if (declarations_[index].name == name_) {
        declarations_[index].vhdl_spelling = spelling_;
      }
    }
  }

private:
  Declarations &declarations_;
  std::size_t first_;
  std::string name_;
  std::string spelling_;
};

[[nodiscard]] std::optional<std::int64_t>
simple_vhdl_integer_constant(const Expression& expression);

/// An operator node (IEEE 1076-2019 9.2) of `kind` Unary or Binary: its
/// operator identity is `op`, assigned here once (gate BD2 E7.0), and its
/// text the operator's symbol, kept for display. Every VHDL operator node
/// the parser makes, written or synthesized, is made by this function.
[[nodiscard]] inline Expression vhdl_operator_node(const ExpressionKind kind,
    const support::VhdlOperator op, std::vector<Expression> operands,
    SourceSpan span)
{
    Expression expression { kind, std::string { support::vhdl_operator_text(op) },
        std::move(operands), std::move(span) };
    expression.vhdl_operator = op;
    return expression;
}

/// The lexical elements of tokens [begin, end) as stored for the
/// conformance rules (IEEE 1076-2019 4.10), separated by '\x1f': a basic
/// identifier folded to lower case (15.4), an operator symbol designator at
/// `begin` folded likewise, every other element as written.
[[nodiscard]] std::string vhdl_lexical_elements(
    const std::vector<Token>& tokens, std::size_t begin, std::size_t end);

// The declarations of the lists of the declarative regions being parsed,
// by key (gate BD2 m45, F-K-V158: duplicate checks without scans). A
// frame is opened by the parse that owns the lists, right after the owner
// object (a design unit, a subprogram, a generate body, a component, a
// local list), and closed before it ends; a list belongs to the innermost
// frame whose owner object holds it (a member list lies within its owner).
// The frame holds an index of each list a check looks into: built on its
// first lookup, caught up with what was appended since, built again when
// the list's storage moved or it shrank (a list handed to another region
// and back), and dropped by erase(), the only way a declaration leaves a
// list. A lookup takes the index's candidates for the key and returns
// the first the site's predicate accepts, in list order; verify mode also
// runs the old scan of the whole list and aborts on a difference, and on a
// list no open frame holds (production then scans).
class VhdlDeclarationIndexes {
public:
  class Frame {
  public:
    template <typename Owner>
    Frame(VhdlDeclarationIndexes &indexes, const Owner &owner)
        : indexes_(indexes) {
      const auto begin = reinterpret_cast<std::uintptr_t>(&owner);
      indexes_.frames_.push_back(FrameState{begin, begin + sizeof(Owner), {}});
    }
    Frame(const Frame &) = delete;
    Frame &operator=(const Frame &) = delete;
    ~Frame() { indexes_.frames_.pop_back(); }

  private:
    VhdlDeclarationIndexes &indexes_;
  };

  // The key a list is indexed by: one index per (list, key kind).
  enum class Key : std::uint8_t { identity, name };

  // `list` is a std::vector of declarations, const or not: the result
  // points into it with the same constness.
  template <typename List, typename KeyOf, typename Accept>
  [[nodiscard]] auto find(const char *site, List &list, const Key key_kind,
                          const std::string &key, KeyOf &&key_of,
                          Accept &&accept) -> decltype(list.data()) {
    using Pointer = decltype(list.data());
    const auto old_scan = [&]() -> Pointer {
      for (std::size_t position = 0; position < list.size(); ++position) {
        if (key_of(list[position]) == key && accept(list[position])) {
          return list.data() + position;
        }
      }
      return nullptr;
    };
    auto *const keys = keys_of(&list, key_kind);
    if (keys == nullptr) {
      if (semantic::lookup_verify_enabled()) {
        semantic::lookup_mismatch(site);
      }
      return old_scan();
    }
    return semantic::checked_find(
        site,
        [&]() -> Pointer {
          if (keys->data != static_cast<const void *>(list.data()) ||
              list.size() < keys->indexed) {
            keys->positions.clear();
            keys->indexed = 0U;
            keys->data = list.data();
          }
          for (; keys->indexed < list.size(); ++keys->indexed) {
            keys->positions[key_of(list[keys->indexed])].push_back(
                keys->indexed);
          }
          const auto bucket = keys->positions.find(key);
          if (bucket == keys->positions.end()) {
            return nullptr;
          }
          for (const auto position : bucket->second) {
            if (key_of(list[position]) == key && accept(list[position])) {
              return list.data() + position;
            }
          }
          return nullptr;
        },
        old_scan);
  }

  // Removes `position` from `list` (a list of a region being parsed): its
  // indexes are dropped, since every later declaration moves, and built
  // again on the next lookup. An index sees only appends, and a removal
  // followed by an append keeps the list's size and storage
  // (F-K-V182: an incomplete type completed, then a second one).
  template <typename List>
  auto erase(List &list, const typename List::iterator position) {
    const auto begin =
        reinterpret_cast<std::uintptr_t>(static_cast<const void *>(&list));
    for (auto &frame : frames_) {
      frame.lists.erase({begin, Key::identity});
      frame.lists.erase({begin, Key::name});
    }
    return list.erase(position);
  }

private:
  struct Keys {
    const void *data{};
    std::size_t indexed{};
    std::unordered_map<std::string, std::vector<std::size_t>> positions;
  };
  struct FrameState {
    std::uintptr_t begin{};
    std::uintptr_t end{};
    std::map<std::pair<std::uintptr_t, Key>, Keys> lists;
  };

  template <typename List> Keys *keys_of(List *list, const Key key_kind) {
    const auto begin =
        reinterpret_cast<std::uintptr_t>(static_cast<const void *>(list));
    const auto end = begin + sizeof(List);
    for (auto frame = frames_.rbegin(); frame != frames_.rend(); ++frame) {
      if (frame->begin <= begin && end <= frame->end) {
        return &frame->lists[{begin, key_kind}];
      }
    }
    return nullptr;
  }

  std::vector<FrameState> frames_;
};

class VhdlParser final : private detail::ParserBase {
public:
    explicit VhdlParser(
        LexResult lexed,
        VhdlStandard standard = VhdlStandard::Vhdl2008);

    ParseResult run();

private:
  static SourceSpan span_from(const Token &first, const Token &last);

  static std::string string_literal_text(const Token &token);

  std::optional<VhdlContextItem> parse_context_item();
  [[nodiscard]] std::optional<Statement> split_vhdl_aggregate_assignment(
      const Statement& statement,
      const std::vector<Expression>& targets) const;
  // Use clauses of process declarative parts, joined to the enclosing
  // unit's context clause when the unit ends.
  std::vector<VhdlContextItem> deferred_context_items_;
  // Implicit instances of generic subprograms named by the generic maps of
  // calls (IEEE 1076-2019 9.3.4), joined to the enclosing process or unit
  // when it ends. `vhdl_call_instance_anchor_` is where the declarative item
  // or statement part being parsed begins, so an instance precedes the use.
  std::vector<GenericSubprogramInstantiation> pending_call_function_instances_;
  std::vector<GenericSubprogramInstantiation> pending_call_procedure_instances_;
  std::optional<SourceSpan> vhdl_call_instance_anchor_;
  std::size_t vhdl_call_instance_count_ { };
  /// After the name of a call, `generic map (...)` makes an implicit instance
  /// of the template and returns the instance's name; otherwise the name.
  std::string parse_vhdl_call_generic_map(
      const Token& name, std::string canonical, bool procedure);
  void flush_pending_call_instances(DesignUnit& unit);
  Token expect_identifier(std::string_view description);

  bool require_vhdl_standard(const Token& token, VhdlStandard minimum,
      std::string_view feature,
      std::string_view migration);

  DesignUnit parse_context_declaration(const Token &start);

  DesignUnit parse_vhdl_psl_verification_unit(const Token &start,
                                               bool comment_embedded);

  bool parse_vhdl_psl_declaration(DesignUnit &unit);

  [[nodiscard]] bool psl_property_follows() const;
  bool parse_vhdl_psl_directive(
      DesignUnit &unit, std::optional<Token> label = std::nullopt,
      bool marker_consumed = false);

  void skip_vhdl_psl_markers();

  void analyze_vhdl_psl(ParsedDesign &design);

  DesignUnit parse_package(const Token &start, bool body = false);
  // A package declaration or body that is a declarative item (IEEE
  // 1076-2008 4.7, 4.8, 11.2, 11.8) of the unit being parsed.
  DesignUnit parse_local_vhdl_package(const Token &start, bool body);

  void parse_package_constant(DesignUnit &unit, const Token &start, bool body);

  std::string parse_vhdl_selected_name(
      std::string_view description, std::string* source_spelling = nullptr);

  // The resolution indication before a subtype's type mark, if any:
  // `f T`, `(f) T` or `((f)) T` (IEEE 1076-2008 6.3).
  std::string parse_vhdl_resolution_indication(bool signal_kind_follows);
  // A subtype indication of a constant or variable declaration, whose
  // optional resolution indication (IEEE 1076-2019 6.3) has no effect on the
  // object but stays on the subtype.
  Type parse_vhdl_resolved_subtype();

  void
  parse_vhdl_package_generic_map(std::vector<ParameterOverride> &associations,
                                 bool &box, const Token &start);

  ParameterDeclaration parse_vhdl_interface_package(const Token &start);

  // The lookahead just past the parenthesis matching the one at
  // `lookahead`, or nothing when the file ends first.
  [[nodiscard]] std::optional<std::size_t>
  skip_vhdl_parentheses(std::size_t lookahead) const;
  Expression parse_vhdl_aggregate_target(std::vector<Expression>& leaves);
  PackageInstantiation parse_vhdl_package_instantiation(const Token &start);
  // Parses a package instantiation in a declarative region from its
  // `package` token and appends it, rejecting a duplicate name.
  template <typename Instances>
  void parse_local_vhdl_package_instantiation(Instances &instances,
                                              const Token &start) {
    auto instance = parse_vhdl_package_instantiation(start);
    if (std::ranges::any_of(instances, [&](const auto &existing) {
          return existing.name == instance.name;
        })) {
      error(start, "FSIM-VHDL-SEM-059",
            "duplicate local package instance '" + instance.name + "'");
    } else {
      instances.push_back(std::move(instance));
    }
  }
  // Parses a design-unit package instantiation `package p is new [lib.]g
  // generic map (...);` after its `package` token (IEEE 1076-2019 4.9, 13.1):
  // an instance unit carrying the template name and generic map.
  DesignUnit parse_vhdl_library_package_instance(const Token &start);

  DesignUnit parse_entity(const Token &start);

  DesignUnit parse_vhdl_configuration(const Token &start);

  VhdlComponentDeclaration
  parse_vhdl_component_declaration(const Token &start,
                                   std::size_t declaration_order);

  void add_vhdl_component_declaration(
      std::vector<VhdlComponentDeclaration> &declarations,
      VhdlComponentDeclaration declaration, const Token &start);

  void parse_vhdl_component_ports(VhdlComponentDeclaration &declaration,
                                  const Token &start);

  VhdlBlockConfiguration parse_vhdl_block_configuration(const Token &start);

  VhdlComponentConfiguration
  parse_vhdl_component_configuration(const Token &start, bool require_end_for);

  VhdlBindingIndication parse_vhdl_binding_indication(const Token &start);

  void parse_vhdl_binding_port_map(std::vector<PortConnection> &associations,
                                   const Token &start);


  void add_vhdl_generic(DesignUnit &unit, ParameterDeclaration generic,
                        const Token &name);

  void parse_vhdl_generics(DesignUnit &unit, const Token &start,
                           bool expect_terminating_semicolon = true);

  [[nodiscard]] bool vhdl_generic_clause_precedes_subprogram() const;

  void parse_vhdl_generic_subprogram(DesignUnit &unit, const Token &start,
                                     bool allow_declaration);

  void parse_vhdl_severity_clause(Statement& statement);
  // The diagnostics of one generic association list.
  struct VhdlGenericAssociationText {
    std::string_view duplicate_code;
    std::string_view duplicate;
    std::string_view positional_code;
    std::string_view positional;
    std::string_view box;
    std::string_view box_code;
    bool allow_open{};
  };
  // Parses the associations of a generic map up to its ')'.
  void parse_vhdl_generic_associations(
      std::vector<ParameterOverride>& associations,
      const VhdlGenericAssociationText& text);
  void parse_vhdl_subprogram_generic_map(
      std::vector<ParameterOverride> &associations, bool &box,
      const Token &start);

  GenericSubprogramInstantiation
  parse_vhdl_subprogram_instantiation(const Token &start,
                                      std::string_view kind);

  void parse_vhdl_function_item(DesignUnit &unit, const Token &start, bool pure,
                                bool allow_declaration);

  void parse_vhdl_procedure_item(DesignUnit &unit, const Token &start,
                                 bool allow_declaration);

  ParameterDeclaration parse_vhdl_interface_function(const Token &start,
                                                     bool pure);

  ParameterDeclaration parse_vhdl_interface_procedure(const Token &start);

  FunctionDeclaration parse_vhdl_function(const Token &start, bool pure,
                                          bool allow_declaration);

  ProcedureDeclaration parse_vhdl_procedure(const Token &start,
                                            bool allow_declaration);

  std::vector<FunctionArgument> parse_vhdl_function_parameters(bool pure = true);

  std::vector<ProcedureArgument> parse_vhdl_procedure_parameters();

  void parse_vhdl_ports(DesignUnit &unit);

  struct ParsedVhdlModeViewIndication {
    Type type;
    VhdlModeViewIndication indication;
  };

  ParsedVhdlModeViewIndication
  parse_vhdl_mode_view_indication(const Token &start);

  Type parse_vhdl_type(const bool allow_integer = false,
                       const bool /*runtime_base_integer_only*/ = false);
  Type parse_vhdl_type_mark_and_constraint(bool allow_integer);

  // A range in a range constraint (`L to R`, `L downto R`, or a range
  // attribute such as `x'range`) or, with allow_subtype_name, a discrete
  // range in an index constraint, which may also be a discrete subtype name
  // or `T range ...` (IEEE 1076-2008 5.2.1, 5.3.2.1).
  std::optional<DiscreteRangeExpression>
  parse_vhdl_discrete_range(bool allow_subtype_name);
  bool vhdl_record_constraint_ahead();
  void parse_vhdl_record_constraint(Type &type,
                                    const std::vector<std::string> &path);
  void parse_vhdl_element_constraints(Type &type,
                                      std::vector<std::string> path);

  Type parse_vhdl_unspecified_type(const Token &start);

  void parse_vhdl_end(std::string_view expected_kind,
      std::string_view expected_name = {});

  DesignUnit parse_architecture(const Token &start);

  void parse_type_declaration(DesignUnit &unit, const Token &start,
                              bool nested_scope = false);

  void parse_vhdl_mode_view_declaration(
      std::vector<TypeAliasDeclaration> &declarations,
      const Token &start,
      bool nested_scope = false);

  std::shared_ptr<VhdlProtectedInfo>
  parse_vhdl_protected_type(const Token &start,
                            std::string_view canonical_name, bool body);

  void parse_vhdl_attribute_declaration(DesignUnit &unit, const Token &start);

  void parse_vhdl_group_declaration(DesignUnit &unit, const Token &start);

  void parse_vhdl_disconnection_specification(
      std::vector<VhdlDisconnectionSpecification> &specifications,
      const Token &start);
  void apply_vhdl_disconnection_specifications(
      const std::vector<SignalDeclaration> &signals,
      const std::vector<VhdlDisconnectionSpecification> &specifications,
      std::vector<Statement> &statements);

  void parse_subtype_declaration(DesignUnit &unit, const Token &start,
                                 bool nested_scope = false);

  void parse_signal_declaration(
      std::vector<SignalDeclaration> &signals,
      const std::vector<ParameterDeclaration> *constants = nullptr);
  // A subprogram alias signature after its '[' (IEEE 1076-2008 4.5.3).
  std::optional<VhdlAliasSignature> parse_vhdl_alias_signature();
  void parse_vhdl_object_alias(
      std::vector<TypeAliasDeclaration> &type_aliases,
      std::vector<SignalAliasDeclaration> &aliases,
      const Token &start);
  // `shared variable ...;` of a package (4.7, 6.4.2.4); with `shared`
  // false, `variable ...;` of a package declared in a process statement,
  // subprogram body or protected type body (4.7: its variables are
  // ordinary variables), after the `variable` token.
  void parse_vhdl_shared_variable(DesignUnit &unit, const Token &start,
                                  bool shared = true);
  // The depth of package declarations and bodies being parsed inside a
  // process statement, subprogram body or protected type body (4.7).
  unsigned vhdl_sequential_local_package_depth_ { };
  void parse_vhdl_file_declaration(std::vector<VariableDeclaration> &files,
                                   const Token &start);
  bool parse_vhdl_local_nonobject_declaration(
      std::vector<ParameterDeclaration> &constants,
      std::vector<TypeAliasDeclaration> &type_aliases,
      std::vector<SignalAliasDeclaration> &signal_aliases,
      const std::vector<VariableDeclaration> &variables,
      std::vector<PackageInstantiation> &package_instances,
      std::vector<FunctionDeclaration> &functions,
      std::vector<ProcedureDeclaration> &procedures,
      std::vector<VhdlAttributeDeclaration> &attributes,
      std::vector<VhdlGroupDeclaration> &groups,
      std::vector<DesignUnit> *local_packages = nullptr);
  // IEEE 1076-2008 4.7: a package declaration in a subprogram body, process
  // statement or protected type body (at any depth) declares no shared
  // variable, signal, disconnection specification or PSL declaration
  // (FSIM-VHDL-SEM-131).
  void check_vhdl_sequential_local_package(const DesignUnit &package);
  void validate_vhdl_local_declaration_names(
      const std::vector<ParameterDeclaration> &constants,
      const std::vector<TypeAliasDeclaration> &type_aliases,
      const std::vector<SignalAliasDeclaration> &signal_aliases,
      const std::vector<VariableDeclaration> &variables,
      const std::vector<PackageInstantiation> &package_instances,
      const std::vector<FunctionDeclaration> &functions,
      const std::vector<ProcedureDeclaration> &procedures);

  void parse_concurrent_statement(DesignUnit &unit);

  GenerateRegion parse_vhdl_conditional_generate(const Token &label,
                                                 const Token &start);

  GenerateRegion parse_vhdl_iterative_generate(const Token &label,
                                               const Token &start);

  GenerateRegion parse_vhdl_selection_generate(const Token &label,
                                               const Token &start);

  GenerateRegion parse_vhdl_static_block(const Token &label,
                                         const Token &start);

  bool parse_vhdl_generate_declarations(GenerateBody &body,
                                        VhdlComponentDeclarationRegion region);

  void parse_vhdl_generate_constant(GenerateBody &body, const Token &start);

  void parse_vhdl_generate_branch(GenerateBody &body,
                                  const bool stop_at_case_alternative = false);

  Instance parse_vhdl_instance(const Token &label);

  void parse_vhdl_generic_map(Instance &instance, const Token &start);

  void parse_vhdl_port_associations(std::vector<PortConnection> &connections);
  void parse_vhdl_port_map(std::vector<PortConnection> &connections,
                           const Token &start);

  PortConnection parse_vhdl_port_connection();

  void skip_vhdl_connection_actual();

  Process parse_process(
      std::optional<Token> label, bool postponed = false);

  std::vector<Statement>
  parse_statement_list(std::initializer_list<std::string_view> terminators);

  std::optional<Statement>
  parse_sequential_statement(const std::optional<Token> &opening_label);

  void parse_sequential_block_declarations(Statement &statement);

  std::optional<Statement> parse_vhdl_procedure_call();

  // A formal designator naming a subelement of a formal (`p(1)`, `p.f`,
  // `p(1)(2)`, `p(1, 2)`, `p(3 downto 0)`) followed by `=>` associates that
  // subelement individually (IEEE 1076-2008 6.5.7.1).
  struct VhdlIndividualPart {
    std::vector<Expression> path;
    Expression value;
  };
  [[nodiscard]] bool vhdl_individual_formal_ahead() const;
  // Parses `formal selectors => actual`; returns the formal's simple name.
  std::string parse_vhdl_individual_part(VhdlIndividualPart &part);
  // The named aggregate actual that the individual associations of one
  // formal make together.
  [[nodiscard]] Expression build_vhdl_individual_aggregate(
      const std::vector<VhdlIndividualPart> &parts,
      const SourceSpan &span) const;

  Statement parse_vhdl_assertion(const Token &start);

  void validate_opening_loop_label(const std::string_view label,
                                   const Token &token);

  void parse_loop_end_label(const std::string_view opening_label);

  void parse_statement_end_label(std::string_view opening_label,
                                 std::string_view statement_kind);

  Statement parse_if_branch(const Token &start);

  std::optional<Statement> parse_assignment(bool concurrent);

  Statement parse_vhdl_selected_assignment(const Token &start, bool concurrent);

  // The concurrent signal assignment after `postponed` (IEEE 1076-2008
  // 11.6); nothing when another statement follows.
  std::optional<Statement> parse_vhdl_postponed_assignment(
      const Token &postponed, const std::optional<Token> &label);

  Expression parse_vhdl_case_choice();

  Statement parse_conditional_signal_assignment(Statement assignment);

  void parse_vhdl_waveform(Statement &statement);

  void parse_vhdl_delay_mechanism(Statement &statement);

  void diagnose_misplaced_vhdl_delay_mechanism();

  Expression parse_conditional_assignment_value();

  Delay parse_vhdl_delay(const Token &start);

  Expression parse_lvalue();
  [[nodiscard]] bool vhdl_assignment_target_ahead();

  // After '(': a slice `left to|downto right)` or an index group
  // `i[, j...])` of `prefix` (IEEE 1076-2008 8.4, 8.5). A chained suffix
  // takes one index only.
  Expression parse_vhdl_name_suffixes(Expression prefix,
      const SourceSpan& start);
  Expression parse_index_or_slice_suffix(Expression prefix,
      const SourceSpan& start, std::string_view slice_close,
      std::string_view index_close, std::string_view code,
      bool index_list = true);
  Expression parse_expression(int minimum_precedence = 0,
                              bool allow_conditional = true);

  struct BinaryOperation {
    int precedence;
    support::VhdlOperator op;
    std::size_t token_count{1};
  };

  std::optional<BinaryOperation> binary_operation() const;

  Expression parse_unary();

  Expression parse_primary();

  std::optional<Expression> parse_vhdl_bit_string_literal();

  static void infer_process_edge(Process &process);

  std::size_t sequential_loop_depth_{};
  // The declaration indexes of the regions being parsed (F-K-V158).
  VhdlDeclarationIndexes declaration_indexes_;
  // The first declaration of `list` (a list of a region being parsed) of
  // the identifier `identity` (15.4) that `accept` takes.
  template <typename Declaration, typename Accept>
  [[nodiscard]] const Declaration *
  vhdl_declared(const char *site, const std::vector<Declaration> &list,
                const std::string &identity, Accept &&accept) {
    return declaration_indexes_.find(
        site, list, VhdlDeclarationIndexes::Key::identity, identity,
        [](const Declaration &declaration) {
          return vhdl_declared_identity_key(declaration);
        },
        std::forward<Accept>(accept));
  }
  // The first declaration of `list` whose decoded `name` is `name` that
  // `accept` takes (the checks that compare decoded names).
  template <typename Declaration, typename Accept>
  [[nodiscard]] const Declaration *
  vhdl_named(const char *site, const std::vector<Declaration> &list,
             const std::string &name, Accept &&accept) {
    return declaration_indexes_.find(
        site, list, VhdlDeclarationIndexes::Key::name, name,
        [](const Declaration &declaration) -> const std::string & {
          return declaration.name;
        },
        std::forward<Accept>(accept));
  }
  template <typename Declaration>
  [[nodiscard]] bool vhdl_declares(const char *site,
                                   const std::vector<Declaration> &list,
                                   const std::string &identity) {
    return vhdl_declared(site, list, identity,
                         [](const Declaration &) { return true; }) !=
           nullptr;
  }
  std::unordered_set<std::string> vhdl_named_types_;
  // Type and subtype names declared anywhere in this design file, collected
  // on first use.
  std::optional<std::unordered_set<std::string>> vhdl_source_type_names_;
  bool vhdl_source_declares_type(const std::string &name);
  std::optional<bool> vhdl_source_uses_reflection_;
  // The source names STD.REFLECTION (`use std.reflection.all` on a unit or
  // its package declaration).
  bool vhdl_source_uses_reflection();
  std::unordered_map<std::string, TypeDeclarationKind> vhdl_named_type_kinds_;
  // Package declarations and bodies declared in a package declarative region
  // (IEEE 1076-2008 4.7, 4.8), emitted as units after their enclosing unit.
  // The identity of a declaration begun at `start`: its source position and
  // name.
  std::string vhdl_declaration_identity(const Token &start,
                                        std::string_view name) const;
  // The type of the interface object `object` of an interface declaration
  // whose subtype indication is `type` (IEEE 1076-2019 6.4.2.1, 6.5.2): an
  // identifier list is a sequence of single declarations, so each object
  // written with an unspecified type indication has an anonymous type of
  // its own (and so has each anonymous part of it): `type` with every
  // unspecified type identity made the object's.
  Type vhdl_interface_object_type(const Type &type, const Token &object) const;
  std::vector<std::string> sequential_loop_labels_;
  std::vector<std::string> sequential_loop_labels_seen_;
  bool numeric_bit_context_{};
  // Group templates declared by the units parsed so far.
  std::unordered_set<std::string> vhdl_group_templates_;
  // Units of physical types declared so far in this design file; a unit
  // name alone denotes one unit (IEEE 1076-2008 5.2.4.1).
  std::unordered_set<std::string> vhdl_physical_unit_names_;
  // Objects whose names hide a physical unit name in a nested region.
  std::unordered_set<std::string> vhdl_unit_hiding_object_names_;
  // Component names declared so far: `label : name;` in a block or generate
  // body instantiates such a component (IEEE 1076-2008 11.7.1).
  std::unordered_set<std::string> vhdl_component_names_;
  // Functions declared so far that can be called without parameters.
  std::unordered_set<std::string> vhdl_parameterless_function_names_;
  // Functions whose declarative part or body is being parsed.
  std::vector<std::string> vhdl_enclosing_function_names_;
  // Configuration specifications in block declarative parts, moved to the
  // enclosing architecture once it is parsed.
  std::vector<VhdlComponentConfiguration> block_configuration_specifications_;
  bool in_vhdl_function_{};
  bool in_vhdl_procedure_{};
  // True while parsing a concurrent signal assignment.
  bool parsing_concurrent_assignment_{};
  // Access types declared so far, and objects declared with one: a name of
  // such an object followed by an index or a record element selects from
  // the designated object (IEEE 1076-2008 8.3, implicit dereference).
  std::unordered_set<std::string> vhdl_access_type_names_;
  // Access types designating a protected type, and objects of them: a
  // name selected from such an object (`p.m`, `p.all.m`) is a method of
  // the designated object (IEEE 1076-2019 5.4.1), not a record element.
  std::unordered_set<std::string> vhdl_protected_access_type_names_;
  std::unordered_set<std::string> vhdl_protected_access_object_names_;
  // Objects of a mirror type of STD.REFLECTION (IEEE 1076-2019 16.12): every
  // suffix of a name such an object begins is a method returning a value or
  // another mirror, or `all`.
  std::unordered_set<std::string> vhdl_mirror_object_names_;
  // Names of signals declared guarded (bus or register, IEEE 1076-2008
  // 6.4.2.3), for the guarded-target rule of 11.6.
  std::unordered_set<std::string> vhdl_guarded_signal_names_;
  // Deferred constants of each package (IEEE 1076-2008 4.8) whose full
  // declaration a package body has not yet given.
  std::unordered_map<std::string, std::unordered_set<std::string>>
      vhdl_pending_deferred_constants_;
  // Aliases of external names (IEEE 1076-2008 6.6.2, 8.7): each use of the
  // alias denotes the external name. Only the aliases of the regions that
  // enclose the text being parsed (12.1): see ExternalAliasRegion.
  std::unordered_map<std::string, Expression> vhdl_external_aliases_;
  // The external-name aliases each entity or package of this file declares,
  // which its architectures or body see (12.1).
  std::unordered_map<std::string, std::unordered_map<std::string, Expression>>
      vhdl_primary_external_aliases_;
  // Design units open around the text being parsed (a local package is
  // parsed as a unit inside its enclosing unit).
  std::size_t vhdl_external_alias_units_{};
  // The external-name aliases the context clause being parsed makes visible
  // to the design unit that follows it (12.4).
  std::unordered_map<std::string, Expression> vhdl_context_external_aliases_;
  // A use clause's selected names make the external-name aliases of a
  // package of this file visible (IEEE 1076-2008 12.4): in the region being
  // parsed, or after a context clause, in the next design unit.
  void use_vhdl_external_aliases(const VhdlContextItem &item);
  // An alias is visible from its declaration to the end of the declarative
  // region that declares it (IEEE 1076-2008 12.1): a region restores the
  // enclosing region's external-name aliases when it ends.
  class ExternalAliasRegion {
  public:
    explicit ExternalAliasRegion(VhdlParser &parser)
        : parser_(parser), saved_(parser.vhdl_external_aliases_) {}
    ExternalAliasRegion(const ExternalAliasRegion &) = delete;
    ExternalAliasRegion &operator=(const ExternalAliasRegion &) = delete;
    ~ExternalAliasRegion() {
      parser_.vhdl_external_aliases_ = std::move(saved_);
    }

  private:
    VhdlParser &parser_;
    std::unordered_map<std::string, Expression> saved_;
  };
  // A design unit sees no alias of the units parsed before it, except that
  // an architecture or package body sees those of its entity or package,
  // whose declarative region extends into it (12.1). A local package is a
  // region inside its enclosing unit and sees that unit's aliases.
  class ExternalAliasUnit {
  public:
    explicit ExternalAliasUnit(VhdlParser &parser)
        : region_(parser), parser_(parser) {
      if (parser.vhdl_external_alias_units_++ == 0U) {
        parser.vhdl_external_aliases_
            = std::move(parser.vhdl_context_external_aliases_);
        parser.vhdl_context_external_aliases_.clear();
      }
    }
    ExternalAliasUnit(const ExternalAliasUnit &) = delete;
    ExternalAliasUnit &operator=(const ExternalAliasUnit &) = delete;
    ~ExternalAliasUnit() {
      --parser_.vhdl_external_alias_units_;
      if (!primary_.empty()) {
        parser_.vhdl_primary_external_aliases_.insert_or_assign(
            primary_, parser_.vhdl_external_aliases_);
      }
    }
    // A secondary unit of `primary`.
    void secondary_of(const std::string &primary) {
      const auto found = parser_.vhdl_primary_external_aliases_.find(primary);
      if (found != parser_.vhdl_primary_external_aliases_.end()) {
        for (const auto &[name, expression] : found->second) {
          parser_.vhdl_external_aliases_.insert_or_assign(name, expression);
        }
      }
    }
    // The primary unit `name`: its aliases at its end are its secondary
    // units' starting set.
    void primary(std::string name) { primary_ = std::move(name); }

  private:
    ExternalAliasRegion region_;
    VhdlParser &parser_;
    std::string primary_;
  };
  // Object alias name -> simple name of the whole object it denotes, so a
  // user-defined attribute of the object applies through the alias (IEEE
  // 1076-2008 6.6.2).
  std::unordered_map<std::string, std::string> vhdl_object_alias_targets_;
  // Entity class (signal, constant, variable) of each object name declared
  // so far, for `attribute a of all : signal` (IEEE 1076-2008 7.2).
  std::unordered_map<std::string, std::string> vhdl_object_classes_;
  // Type mark of each subtype declared in this design file; a type
  // declaration maps to itself. Resolves `T'BASE` (IEEE 1076-2008 16.2.2).
  std::unordered_map<std::string, std::string> vhdl_subtype_type_marks_;
  [[nodiscard]] std::optional<std::string> vhdl_base_type_mark(
      std::string name) const;
  std::unordered_set<std::string> vhdl_access_object_names_;
  void note_vhdl_access_object(const std::string& name,
                                const std::string& identity, const Type& type);
  bool vhdl_profile_compatible_{true};
  VhdlStandard vhdl_standard_ { VhdlStandard::Vhdl2008 };
};

} // namespace fsim::frontend
