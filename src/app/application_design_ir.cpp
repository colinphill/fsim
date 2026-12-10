// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "../elaboration/elaborated_design_process_access.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/sva_marker.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/trace.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <cstdio>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace fsim::app::application_detail {
namespace {

namespace di = semantic::design;

[[nodiscard]] std::string_view plain_leaf_name(const std::string_view path) {
  const auto separator = path.find_last_of("./");
  return separator == std::string_view::npos
      ? path
      : path.substr(separator + 1U);
}

[[nodiscard]] std::string plain_parent_path(const std::string_view path) {
  const auto separator = path.find_last_of("./");
  return separator == std::string_view::npos
      ? std::string{}
      : std::string{path.substr(0, separator)};
}

// An escaped identifier may contain the hierarchy separator, so a path with
// one cannot be split at its last period (IEEE 1800-2023 5.6.1, 23.6). The
// split is the end of the longest enclosing instance path, then the last
// separator outside an escaped component.
[[nodiscard]] std::size_t escaped_leaf_start(
    const std::string_view path,
    const std::set<std::string, std::less<>>& instance_paths) {
  for (auto end = path.find_last_of('.'); end != std::string_view::npos;
       end = end == 0U ? std::string_view::npos
                       : path.find_last_of('.', end - 1U)) {
    if (instance_paths.contains(path.substr(0U, end))) {
      return end + 1U;
    }
  }
  // An escaped component runs to its terminating space (5.6.1), which the
  // elaborated names keep; a period outside one separates components.
  std::size_t start = 0U;
  for (std::size_t at = 0U; at < path.size(); ++at) {
    if (path[at] == '\\') {
      at = path.find(' ', at);
      if (at == std::string_view::npos) {
        break;
      }
    } else if (path[at] == '.' || path[at] == '/') {
      start = at + 1U;
    }
  }
  return start;
}

[[nodiscard]] bool owns_path(
    const std::string_view owner,
    const std::string_view path) noexcept {
  return path == owner
      || (path.size() > owner.size()
          && path.starts_with(owner)
          && (path[owner.size()] == '.' || path[owner.size()] == '/'));
}

[[nodiscard]] semantic::Language language(
    const frontend::Language input) noexcept {
  switch (input) {
    case frontend::Language::Vhdl2008:
      return semantic::Language::vhdl;
    case frontend::Language::Verilog2005:
      return semantic::Language::verilog;
    case frontend::Language::SystemVerilog2017:
      return semantic::Language::system_verilog;
  }
  return semantic::Language::system_verilog;
}

[[nodiscard]] di::Direction direction(
    const frontend::PortDirection input) noexcept {
  switch (input) {
    case frontend::PortDirection::Unknown:
      return di::Direction::unknown;
    case frontend::PortDirection::Input:
      return di::Direction::input;
    case frontend::PortDirection::Output:
      return di::Direction::output;
    case frontend::PortDirection::Inout:
      return di::Direction::inout;
    case frontend::PortDirection::Ref:
      return di::Direction::ref;
    case frontend::PortDirection::Buffer:
      return di::Direction::buffer;
  }
  return di::Direction::unknown;
}

[[nodiscard]] di::EdgeKind edge(
    const runtime::simir::EdgeKind input) noexcept {
  switch (input) {
    case runtime::simir::EdgeKind::any:
      return di::EdgeKind::any;
    case runtime::simir::EdgeKind::posedge:
    case runtime::simir::EdgeKind::rising:
      return di::EdgeKind::positive;
    case runtime::simir::EdgeKind::negedge:
    case runtime::simir::EdgeKind::falling:
      return di::EdgeKind::negative;
    case runtime::simir::EdgeKind::transaction:
      return di::EdgeKind::transaction;
  }
  return di::EdgeKind::any;
}

[[nodiscard]] di::ConversionKind conversion_kind(
    const elaboration::BoundaryConversionKind input) noexcept {
  switch (input) {
    case elaboration::BoundaryConversionKind::ordinal_alias:
      return di::ConversionKind::ordinal_alias;
    case elaboration::BoundaryConversionKind::width_adapter:
      return di::ConversionKind::width_adapter;
    case elaboration::BoundaryConversionKind::signedness_adapter:
      return di::ConversionKind::signedness_adapter;
    case elaboration::BoundaryConversionKind::width_signedness_adapter:
      return di::ConversionKind::width_signedness_adapter;
    case elaboration::BoundaryConversionKind::boolean_adapter:
      return di::ConversionKind::boolean_adapter;
    case elaboration::BoundaryConversionKind::integer_adapter:
      return di::ConversionKind::integer_adapter;
    case elaboration::BoundaryConversionKind::state_domain_alias:
      return di::ConversionKind::state_domain_alias;
  }
  return di::ConversionKind::ordinal_alias;
}

// What a faulty index builder would leave: one entry dropped, or an entry
// for no record when the index is empty.
template <typename Index>
void perturb_index(Index& index) {
  if (!index.empty()) {
    index.erase(index.begin());
  } else if constexpr (requires { typename Index::mapped_type; }) {
    index.try_emplace(typename Index::key_type{});
  } else {
    index.emplace(typename Index::key_type{});
  }
}

// Verify mode (one verify layer, gate BD2 K6): the index just built must
// equal the same builder run again. FSIM_VERIFY_LOOKUP_CORRUPT=<owner>
// perturbs `part` of the built indexes first (the guard test).
template <typename Built, typename Part, typename Rebuild>
void verify_built_index(const char* const owner, const char* const site,
    Built& built, Part Built::* const part, Rebuild&& rebuild) {
  semantic::verify_index(site, owner, built, std::forward<Rebuild>(rebuild),
      [part](Built& index) { perturb_index(index.*part); });
}

class DesignIrBuilder final {
 public:
  DesignIrBuilder(
      CheckedProject& checked,
      const elaboration::ElaboratedDesign& elaborated,
      const RuntimePathViews& runtime_paths)
      : checked_(checked),
        model_(checked.semantics),
        elaborated_(elaborated),
        runtime_paths_(runtime_paths),
        paths_(elaborated.hierarchy_paths()),
        unnamed_scopes_(checked.systemverilog_hir, checked.semantics) {}

  [[nodiscard]] di::DesignIr build() {
    result_.mutable_top() = paths_.intern(elaborated_.top());
    auto& roots = result_.mutable_roots();
    roots.reserve(elaborated_.roots().size());
    for (const auto& root : elaborated_.roots()) {
      roots.push_back(paths_.intern(root));
    }
    build_declaration_name_index();
    build_value_indexes();
    build_declaration_direction_index();
    add_hdl_specializations();
    add_systemc_specializations();
    add_scopes();
    link_instance_parents();
    add_hdl_objects();
    add_systemc_objects();
    assign_object_scopes();
    verify_object_scopes();
    add_processes();
    verify_process_scopes();
    add_assertion_controls();
    add_conversions();
    build_pending_lazy_index_for_testing();
    if (!result_.rebind_path_table(std::move(paths_).freeze())) {
      throw std::logic_error(
          "DesignIR path table does not own every hierarchy path");
    }
    return std::move(result_);
  }

 private:
  // Guard-test support: a lazily built index the design never reaches is
  // built here when FSIM_VERIFY_LOOKUP_CORRUPT names it, so its verify_index
  // runs on the corrupted build. No effect otherwise.
  void build_pending_lazy_index_for_testing() const {
    if (semantic::lookup_corrupt_requested("design-ir:unit_names")) {
      build_unit_name_indexes();
    }
    if (semantic::lookup_corrupt_requested("design-ir:hir_units")) {
      build_hir_units_by_id();
    }
    if (semantic::lookup_corrupt_requested("design-ir:process_owners")) {
      build_process_owner_index();
    }
  }

  struct InstancePathPositions {
    std::size_t first{};
    std::size_t last{};
  };
  // Per HDL specialization, built on first use: the semantic process of each
  // runtime process, the position of each runtime process in `processes`
  // and the statement source of each runtime process (the first entry of
  // each).
  struct SpecializationProcessIndex {
    std::unordered_map<runtime::simir::ProcessId, semantic::ProcessId>
        semantic_process;
    std::unordered_map<runtime::simir::ProcessId, std::size_t> position;
    std::unordered_map<runtime::simir::ProcessId, semantic::SourceSpanId>
        statement_source;

    friend bool operator==(const SpecializationProcessIndex&,
        const SpecializationProcessIndex&) = default;
  };

  [[nodiscard]] semantic::SourceSpanId source(
      const frontend::SourceSpan& span) {
    return intern_semantic_span(model_, span);
  }

  [[nodiscard]] std::optional<semantic::SourceSpanId> source(
      const runtime::simir::SourceLocation& location) {
    if (location.path.empty()) {
      return std::nullopt;
    }
    auto file = model_.find_source_file(location.path);
    if (!file) {
      file = model_.intern_source_file(location.path);
    }
    const semantic::SourcePosition position{
        0, location.line == 0 ? 1U : location.line,
        location.column == 0 ? 1U : location.column};
    return model_.intern_source_span(
        *file, location.path, position, position);
  }

  // The unit of a specialization; the first unit in table order by name
  // with the production predicate on top, so verify mode checks it against
  // the scan of every unit.
  [[nodiscard]] std::optional<semantic::UnitId> find_unit(
      const elaboration::SpecializationInfo& input) const noexcept {
    return semantic::checked_find(
        "application_design_ir.cpp:find_unit: unit of a specialization",
        [&] { return find_unit_indexed(input); },
        [&] {
          std::optional<semantic::UnitId> old_result;
          if (input.source_unit
              && input.source_unit->value() < model_.units().size()
              && model_.units()[input.source_unit->value()].id
                  == *input.source_unit) {
            old_result = input.source_unit;
          } else {
            const auto input_language = language(input.language);
            std::string_view primary = input.unit;
            std::string_view secondary;
            if (const auto open = primary.find('(');
                open != std::string_view::npos && primary.ends_with(')')) {
              secondary = primary.substr(open + 1U, primary.size() - open - 2U);
              primary = primary.substr(0, open);
            }
            if (const auto separator = primary.rfind('.');
                separator != std::string_view::npos) {
              primary = primary.substr(separator + 1U);
            }
            for (const auto& unit : model_.units()) {
              if (unit.language != input_language
                  || unit.library != input.library) {
                continue;
              }
              if (!secondary.empty()) {
                if (unit.name == secondary && unit.secondary_name == primary) {
                  old_result = unit.id;
                  break;
                }
                continue;
              }
              if (unit.name == primary || unit.secondary_name == primary) {
                old_result = unit.id;
                break;
              }
            }
            if (!old_result) {
              for (const auto& unit : model_.units()) {
                if (unit.language != input_language || input.source.empty()) {
                  continue;
                }
                if (unit.source.value() >= model_.source_spans().size()) {
                  continue;
                }
                const auto& span = model_.source_spans()[unit.source.value()];
                if (span.file.value() >= model_.source_files().size()) {
                  continue;
                }
                const auto& file = model_.source_files()[span.file.value()];
                if (file.physical_name == input.source) {
                  old_result = unit.id;
                  break;
                }
              }
            }
          }
          return old_result;
        });
  }

  [[nodiscard]] std::optional<semantic::UnitId> find_unit_indexed(
      const elaboration::SpecializationInfo& input) const noexcept {
    if (input.source_unit
        && input.source_unit->value() < model_.units().size()
        && model_.units()[input.source_unit->value()].id
            == *input.source_unit) {
      return input.source_unit;
    }
    const auto input_language = language(input.language);
    std::string_view primary = input.unit;
    std::string_view secondary;
    if (const auto open = primary.find('(');
        open != std::string_view::npos && primary.ends_with(')')) {
      secondary = primary.substr(open + 1U, primary.size() - open - 2U);
      primary = primary.substr(0, open);
    }
    if (const auto separator = primary.rfind('.');
        separator != std::string_view::npos) {
      primary = primary.substr(separator + 1U);
    }
    // BD2 E1 R2: the first unit in table order, from maps built once (the
    // unit table is fixed while the DesignIR is built).
    build_unit_name_indexes();
    const auto prefix = std::to_string(static_cast<int>(input_language))
        + '\0' + input.library + '\0';
    const auto first_in = [&](const auto& map, const std::string& key,
                              const auto& accept) -> std::size_t {
      const auto found = map.find(key);
      if (found == map.end()) {
        return std::numeric_limits<std::size_t>::max();
      }
      for (const auto position : found->second) {
        if (accept(model_.units()[position])) {
          return position;
        }
      }
      return std::numeric_limits<std::size_t>::max();
    };
    constexpr auto none = std::numeric_limits<std::size_t>::max();
    if (!secondary.empty()) {
      const auto position = first_in(unit_positions_by_name_,
          prefix + std::string { secondary },
          [&](const semantic::Unit& unit) {
            return unit.secondary_name == primary;
          });
      if (position != none) {
        return model_.units()[position].id;
      }
    } else {
      const auto by_name = first_in(unit_positions_by_name_,
          prefix + std::string { primary },
          [](const semantic::Unit&) { return true; });
      const auto by_secondary = first_in(unit_positions_by_secondary_name_,
          prefix + std::string { primary },
          [](const semantic::Unit&) { return true; });
      const auto position = std::min(by_name, by_secondary);
      if (position != none) {
        return model_.units()[position].id;
      }
    }
    if (!input.source.empty()) {
      const auto found = unit_position_by_source_file_.find(
          std::to_string(static_cast<int>(input_language)) + '\0'
          + input.source);
      if (found != unit_position_by_source_file_.end()) {
        return model_.units()[found->second].id;
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<semantic::InstanceId> find_source_instance(
      const elaboration::SpecializationInfo& input) const noexcept {
    if (input.source_instance
        && input.source_instance->value() < model_.instances().size()
        && model_.instances()[input.source_instance->value()].id
            == *input.source_instance) {
      return input.source_instance;
    }
    // An instance without an instantiation record (a top-level instance, a
    // SystemC parent's child) has no source instance; a record is never
    // found by the instance's name.
    return std::nullopt;
  }

  [[nodiscard]] std::optional<semantic::DeclarationId> declaration(
      const semantic::ScopeId scope,
      const std::string_view name) const noexcept {
    const auto scoped = declaration_by_scope_and_name_.find(scope);
    if (scoped == declaration_by_scope_and_name_.end()) {
      return std::nullopt;
    }
    const auto found = scoped->second.find(name);
    return found == scoped->second.end()
        ? std::nullopt
        : std::optional<semantic::DeclarationId>{found->second};
  }

  // The declarations by (scope, name) and the callable declarations of
  // each unit (BD2 E1 R2), in table order.
  struct DeclarationNameIndexes {
    std::map<semantic::ScopeId,
        std::map<std::string, semantic::DeclarationId, std::less<>>>
        by_scope_and_name;
    std::unordered_map<std::uint32_t, std::vector<semantic::DeclarationId>>
        callables_by_unit;

    friend bool operator==(const DeclarationNameIndexes&,
        const DeclarationNameIndexes&) = default;
  };

  [[nodiscard]] static DeclarationNameIndexes declaration_name_indexes(
      const semantic::Model& model) {
    DeclarationNameIndexes built;
    for (const auto& declaration : model.declarations()) {
      built.by_scope_and_name[declaration.scope].try_emplace(
          declaration.name, declaration.id);
      if (declaration.scope.value() < model.scopes().size()
          && (declaration.kind == semantic::DeclarationKind::function
              || declaration.kind == semantic::DeclarationKind::procedure
              || declaration.kind == semantic::DeclarationKind::task)) {
        built.callables_by_unit[model.scopes()[declaration.scope.value()]
                                    .unit.value()]
            .push_back(declaration.id);
      }
    }
    return built;
  }

  void build_declaration_name_index() {
    auto built = declaration_name_indexes(model_);
    verify_built_index("design-ir:declaration_names",
        "application_design_ir.cpp: design-IR declaration-name indexes", built,
        &DeclarationNameIndexes::callables_by_unit,
        [&] { return declaration_name_indexes(model_); });
    declaration_by_scope_and_name_ = std::move(built.by_scope_and_name);
    callables_by_unit_ = std::move(built.callables_by_unit);
  }

  // BD2 E1 R2: the unit lookup maps of find_unit's fallbacks.
  struct UnitNameIndexes {
    std::unordered_map<std::string, std::vector<std::size_t>> by_name;
    std::unordered_map<std::string, std::vector<std::size_t>>
        by_secondary_name;
    std::unordered_map<std::string, std::size_t> by_source_file;

    friend bool operator==(
        const UnitNameIndexes&, const UnitNameIndexes&) = default;
  };

  [[nodiscard]] static UnitNameIndexes unit_name_indexes(
      const semantic::Model& model) {
    UnitNameIndexes built;
    const auto& units = model.units();
    for (std::size_t position = 0; position < units.size(); ++position) {
      const auto& unit = units[position];
      const auto prefix = std::to_string(static_cast<int>(unit.language))
          + '\0' + unit.library + '\0';
      built.by_name[prefix + unit.name].push_back(position);
      built.by_secondary_name[prefix + unit.secondary_name].push_back(
          position);
      if (unit.source.value() >= model.source_spans().size()) {
        continue;
      }
      const auto& span = model.source_spans()[unit.source.value()];
      if (span.file.value() >= model.source_files().size()) {
        continue;
      }
      const auto& file = model.source_files()[span.file.value()];
      built.by_source_file.try_emplace(
          std::to_string(static_cast<int>(unit.language)) + '\0'
              + file.physical_name,
          position);
    }
    return built;
  }

  // Built on first use (the unit table is fixed while the DesignIR is built).
  void build_unit_name_indexes() const {
    if (unit_name_indexes_built_) {
      return;
    }
    unit_name_indexes_built_ = true;
    auto built = unit_name_indexes(model_);
    verify_built_index("design-ir:unit_names",
        "application_design_ir.cpp: design-IR unit-name indexes", built,
        &UnitNameIndexes::by_name,
        [&] { return unit_name_indexes(model_); });
    unit_positions_by_name_ = std::move(built.by_name);
    unit_positions_by_secondary_name_ = std::move(built.by_secondary_name);
    unit_position_by_source_file_ = std::move(built.by_source_file);
  }

  // BD2 E1 R2: the first value / declaration of each key, from the model
  // inventories, which this pass does not change.
  struct ValueIndexes {
    std::map<std::pair<std::string_view, std::uint32_t>, semantic::ValueId>
        by_name_source;
    std::map<std::pair<std::uint32_t, std::string_view>, semantic::ValueId>
        by_scope_name;
    std::set<std::tuple<std::uint32_t, std::string_view, std::uint32_t>>
        scope_name_source;
    std::map<std::pair<std::string_view, std::uint32_t>,
        std::vector<std::size_t>>
        declarations_by_name_source;

    friend bool operator==(const ValueIndexes&, const ValueIndexes&) = default;
  };

  [[nodiscard]] static ValueIndexes value_indexes(
      const semantic::Model& model) {
    ValueIndexes built;
    for (const auto& value : model.values()) {
      built.by_name_source.try_emplace(
          std::pair<std::string_view, std::uint32_t> { value.name,
              value.source.value() },
          value.id);
      built.by_scope_name.try_emplace(
          std::pair<std::uint32_t, std::string_view> { value.scope.value(),
              value.name },
          value.id);
      built.scope_name_source.insert(
          std::tuple<std::uint32_t, std::string_view, std::uint32_t> {
              value.scope.value(), value.name, value.source.value() });
    }
    const auto& declarations = model.declarations();
    for (std::size_t position = 0; position < declarations.size();
        ++position) {
      built.declarations_by_name_source[
          std::pair<std::string_view, std::uint32_t> {
              declarations[position].name,
              declarations[position].source.value() }]
          .push_back(position);
    }
    return built;
  }

  void build_value_indexes() {
    auto built = value_indexes(model_);
    verify_built_index("design-ir:value_indexes",
        "application_design_ir.cpp: design-IR value indexes", built,
        &ValueIndexes::by_scope_name,
        [&] { return value_indexes(model_); });
    value_by_name_source_ = std::move(built.by_name_source);
    value_by_scope_name_ = std::move(built.by_scope_name);
    value_scope_name_source_ = std::move(built.scope_name_source);
    declarations_by_name_source_
        = std::move(built.declarations_by_name_source);
  }

  [[nodiscard]] static std::optional<di::Direction> vhdl_direction(
      const semantic::vhdl::Declaration& declaration) noexcept {
    switch (declaration.direction) {
      case semantic::vhdl::Direction::unknown:
        return di::Direction::unknown;
      case semantic::vhdl::Direction::input:
        return di::Direction::input;
      case semantic::vhdl::Direction::output:
        return di::Direction::output;
      case semantic::vhdl::Direction::inout:
        return di::Direction::inout;
      case semantic::vhdl::Direction::buffer:
        return di::Direction::buffer;
    }
    return std::nullopt;
  }

  [[nodiscard]] static di::Direction systemverilog_direction(
      const semantic::sv::Declaration& declaration) noexcept {
    switch (declaration.direction) {
      case semantic::sv::Direction::unknown:
        if (declaration.form == semantic::sv::DeclarationForm::port
            && (!declaration.interface_type.empty()
                || (declaration.type
                    && declaration.type->target.spelling == "interface"))) {
          return di::Direction::inout;
        }
        return di::Direction::unknown;
      case semantic::sv::Direction::input:
        return di::Direction::input;
      case semantic::sv::Direction::output:
        return di::Direction::output;
      case semantic::sv::Direction::inout:
        return di::Direction::inout;
      case semantic::sv::Direction::ref:
        return di::Direction::ref;
    }
    return di::Direction::unknown;
  }

  void build_declaration_direction_index() {
    vhdl_declaration_directions_.clear();
    for (const auto& declaration : checked_.vhdl_hir.declarations()) {
      vhdl_declaration_directions_.try_emplace(
          declaration.id, vhdl_direction(declaration));
    }
    systemverilog_declaration_directions_.clear();
    for (const auto& declaration : checked_.systemverilog_hir.declarations()) {
      systemverilog_declaration_directions_.try_emplace(
          declaration.id, systemverilog_direction(declaration));
    }
  }

  [[nodiscard]] di::Direction declaration_direction(
      const semantic::DeclarationId id) const noexcept {
    const auto vhdl = vhdl_declaration_directions_.find(id);
    if (vhdl != vhdl_declaration_directions_.end() && vhdl->second) {
      return *vhdl->second;
    }
    const auto systemverilog = systemverilog_declaration_directions_.find(id);
    return systemverilog == systemverilog_declaration_directions_.end()
        ? di::Direction::unknown
        : systemverilog->second;
  }

  void add_parameter_values(
      const elaboration::SpecializationInfo& input,
      di::Specialization& output) const {
    for (const auto& [name, value] : input.parameter_values) {
      const auto identity = std::ranges::find_if(
          input.parameter_identity_values,
          [&](const auto& item) { return item.first == name; });
      output.parameters.push_back({
          name,
          value,
          identity == input.parameter_identity_values.end()
              ? value
              : identity->second,
          declaration(output.scope, name)});
    }
  }

  void add_callables(di::Specialization& output) const {
    if (!output.unit.valid()) {
      return;
    }
    // The callables of the unit, from the per-unit list.
    if (const auto found = callables_by_unit_.find(output.unit.value());
        found != callables_by_unit_.end()) {
      output.callables.insert(output.callables.end(), found->second.begin(),
          found->second.end());
    }
  }

  void add_hdl_specializations() {
    for (const auto& input : elaborated_.specializations()) {
      instance_path_texts_.insert(input.instance);
    }
    for (const auto& input : elaborated_.systemc_instances()) {
      instance_path_texts_.insert(input.instance);
    }
    auto& specializations = result_.mutable_specializations();
    auto& instances = result_.mutable_instances();
    const auto& inputs = elaborated_.specializations();
    hdl_specialization_count_ = inputs.size();
    specializations.reserve(inputs.size() + elaborated_.systemc_instances().size());
    instances.reserve(inputs.size() + elaborated_.systemc_instances().size());
    for (std::size_t index = 0; index < inputs.size(); ++index) {
      const auto& input = inputs[index];
      const auto specialization_id = di::SpecializationId::from_index(
          static_cast<std::uint32_t>(specializations.size()));
      const auto instance_id = di::InstanceOccurrenceId::from_index(
          static_cast<std::uint32_t>(instances.size()));
      const auto unit = find_unit(input);
      di::Specialization specialization;
      specialization.id = specialization_id;
      specialization.unit = unit.value_or(semantic::UnitId{});
      specialization.scope = unit
          ? model_.units()[unit->value()].scope
          : semantic::ScopeId{};
      specialization.instance = instance_id;
      specialization.language = language(input.language);
      specialization.library = input.library;
      specialization.name = input.unit;
      if (input.source_span) {
        specialization.source = *input.source_span;
      } else if (unit) {
        specialization.source = model_.units()[unit->value()].source;
      }
      specialization.source_dependencies = input.source_dependencies;
      add_parameter_values(input, specialization);
      add_callables(specialization);
      di::InstanceOccurrence instance;
      instance.id = instance_id;
      instance.source_instance = find_source_instance(input);
      instance.specialization = specialization_id;
      instance.name = std::string{leaf_name(input.instance)};
      instance.path = paths_.intern(input.instance);
      instance.target = input.unit;
      instance.source = specialization.source;
      if (input.origin) {
        instance.origin = *input.origin;
      } else if (unit) {
        instance.origin = model_.units()[unit->value()].origin;
      }
      specializations.push_back(std::move(specialization));
      instances.push_back(std::move(instance));
    }
  }

  void add_systemc_specializations() {
    for (const auto& input : elaborated_.systemc_instances()) {
      const auto specialization_id = di::SpecializationId::from_index(
          static_cast<std::uint32_t>(result_.specializations().size()));
      const auto instance_id = di::InstanceOccurrenceId::from_index(
          static_cast<std::uint32_t>(result_.instances().size()));
      di::Specialization specialization;
      specialization.id = specialization_id;
      specialization.instance = instance_id;
      specialization.language = semantic::Language::systemc;
      specialization.library = "systemc";
      specialization.name = input.target;
      for (const auto& [name, value] : input.construction_identity_values) {
        specialization.parameters.push_back({name, value, value, std::nullopt});
      }
      di::InstanceOccurrence instance;
      instance.id = instance_id;
      instance.specialization = specialization_id;
      instance.name = std::string{leaf_name(input.instance)};
      instance.path = paths_.intern(input.instance);
      instance.target = input.target;
      result_.mutable_specializations().push_back(std::move(specialization));
      result_.mutable_instances().push_back(std::move(instance));
      systemc_specialization_by_handle_[input.native_handle] =
          specialization_id;
      add_boundary(
          di::BoundaryKind::systemc_instance,
          input.target,
          input.instance,
          instance_id,
          std::nullopt,
          std::nullopt,
          std::nullopt,
          input.native_handle,
          std::nullopt);
    }
  }

  // The last component of a hierarchy path. A path holding an escaped
  // identifier is split against the instance paths, which are known before
  // any object is projected.
  [[nodiscard]] std::string_view leaf_name(const std::string_view path) const {
    if (path.find('\\') == std::string_view::npos
        || path.find('/') != std::string_view::npos) {
      return plain_leaf_name(path);
    }
    return path.substr(escaped_leaf_start(path, instance_path_texts_));
  }

  [[nodiscard]] std::string parent_path(const std::string_view path) const {
    if (path.find('\\') == std::string_view::npos
        || path.find('/') != std::string_view::npos) {
      return plain_parent_path(path);
    }
    const auto start = escaped_leaf_start(path, instance_path_texts_);
    return start == 0U ? std::string{} : std::string{path.substr(0, start - 1U)};
  }

  // The scopes of the elaborated hierarchy (gate BE H5), one per
  // occurrence that adds a name: an `else` generate arm sharing its `if`
  // arm's label adds none (IEEE 1800-2023 27.5) and is its parent's scope.
  // A scope's name is its path below its parent scope's path: each
  // occurrence's path extends its parent's by its own name component.
  void add_scopes() {
    using Access = elaboration::detail::ElaboratedDesignProcessAccess;
    using elaboration::OccurrenceKind;
    const auto& occurrences = Access::occurrences(elaborated_);
    const auto& specialization_occurrences
        = Access::specialization_occurrences(elaborated_);
    std::vector<std::optional<di::InstanceOccurrenceId>> instance_of(
        occurrences.size());
    for (std::size_t index = 0; index < hdl_specialization_count_
         && index < specialization_occurrences.size(); ++index) {
      const auto occurrence = specialization_occurrences[index];
      if (occurrence.valid() && occurrence.value() < instance_of.size()) {
        instance_of[occurrence.value()] = result_.instances()[index].id;
      }
    }
    // SystemC instances follow the HDL ones, in the same order.
    const auto& systemc_occurrences
        = Access::systemc_instance_occurrences(elaborated_);
    for (std::size_t index = 0; index < systemc_occurrences.size()
         && hdl_specialization_count_ + index < result_.instances().size();
         ++index) {
      const auto occurrence = systemc_occurrences[index];
      if (occurrence.valid() && occurrence.value() < instance_of.size()) {
        instance_of[occurrence.value()]
            = result_.instances()[hdl_specialization_count_ + index].id;
      }
    }
    const auto kind_of = [](const OccurrenceKind kind) {
      switch (kind) {
        case OccurrenceKind::root: return di::HierarchyScopeKind::root;
        case OccurrenceKind::instance: return di::HierarchyScopeKind::instance;
        case OccurrenceKind::generate_block:
          return di::HierarchyScopeKind::generate_block;
        case OccurrenceKind::package: return di::HierarchyScopeKind::package;
        case OccurrenceKind::block_scope: return di::HierarchyScopeKind::block;
        case OccurrenceKind::callable_scope:
          return di::HierarchyScopeKind::callable;
        case OccurrenceKind::package_instance_scope:
          return di::HierarchyScopeKind::package_instance;
        case OccurrenceKind::interface_port_scope:
          return di::HierarchyScopeKind::interface_port;
        case OccurrenceKind::primitive_instance:
          return di::HierarchyScopeKind::primitive_instance;
        case OccurrenceKind::clocking_block:
          return di::HierarchyScopeKind::clocking_block;
        case OccurrenceKind::systemc_instance:
          return di::HierarchyScopeKind::instance;
      }
      return di::HierarchyScopeKind::root;
    };
    auto& scopes = result_.mutable_scopes();
    scopes.reserve(occurrences.size());
    scope_paths_.reserve(occurrences.size());
    scope_of_occurrence_.assign(occurrences.size(), std::nullopt);
    for (std::size_t index = 0; index < occurrences.size(); ++index) {
      const auto& occurrence = occurrences.at(
          elaboration::OccurrenceId::from_index(
              static_cast<std::uint32_t>(index)));
      // A root nested in a SystemC module is a scope of that module.
      const auto parent = occurrence.parent
          ? scope_of_occurrence_[occurrence.parent->value()]
          : occurrence.enclosing
          ? scope_of_occurrence_[occurrence.enclosing->value()]
          : std::nullopt;
      if (occurrence.kind == OccurrenceKind::generate_block
          && !occurrence.adds_scope) {
        scope_of_occurrence_[index] = parent;
        continue;
      }
      std::string name = occurrence.path;
      if (parent) {
        const auto parent_path = scope_paths_[parent->value()];
        if (occurrence.path.size() > parent_path.size() + 1U
            && occurrence.path.starts_with(parent_path)
            && occurrence.path[parent_path.size()] == '.') {
          name = occurrence.path.substr(parent_path.size() + 1U);
        } else {
          throw std::logic_error("hierarchy scope '" + occurrence.path
              + "' does not extend its parent's path '"
              + std::string { parent_path } + "'");
        }
      }
      const auto id = di::HierarchyScopeId::from_index(
          static_cast<std::uint32_t>(scopes.size()));
      scopes.push_back({ id, parent, kind_of(occurrence.kind),
          std::move(name), instance_of[index], std::nullopt });
      scope_paths_.push_back(occurrence.path);
      scope_of_occurrence_[index] = id;
    }
    // The scopes of each specialization's VPI parameter assignments (gate
    // BE H5), parallel to its runtime records.
    const auto& param_assign_occurrences
        = Access::param_assign_occurrences(elaborated_);
    for (std::size_t index = 0; index < hdl_specialization_count_
         && index < param_assign_occurrences.size(); ++index) {
      auto& specialization = result_.mutable_specializations()[index];
      for (const auto& owner : param_assign_occurrences[index]) {
        di::ParamAssignScopes scopes_of_assign{
            scope_of(owner.parameter), scope_of(owner.holder), {}};
        for (const auto block : owner.parameter_blocks) {
          scopes_of_assign.parameter_blocks.emplace_back(
              support::SymbolTable::global().text(block));
        }
        specialization.param_assign_scopes.push_back(
            std::move(scopes_of_assign));
      }
    }
    // An instance's name is its scope's (gate BE H5).
    for (std::size_t index = 0; index < hdl_specialization_count_
         && index < specialization_occurrences.size(); ++index) {
      auto& instance = result_.mutable_instances()[index];
      instance.scope = scope_of(specialization_occurrences[index]);
      if (instance.scope) {
        instance.name = scopes[instance.scope->value()].name;
      }
    }
  }

  // An object's place (gate BE H5): the scope of the occurrence owning its
  // name, the specialization of the nearest instance at or above that
  // scope, and its name below the scope's path.
  struct Placement {
    std::optional<di::HierarchyScopeId> scope;
    di::SpecializationId specialization;
    std::string name;
  };
  [[nodiscard]] Placement place(
      const std::optional<elaboration::OccurrenceId> owner,
      const std::string_view path,
      const std::optional<semantic::SourceSpanId> declaration_source
      = std::nullopt) const {
    if (const auto scope = scope_of(owner)) {
      const auto scope_path = scope_paths_[scope->value()];
      if (path.size() > scope_path.size() + 1U && path.starts_with(scope_path)
          && path[scope_path.size()] == '.') {
        for (auto at = std::optional { *scope }; at;
             at = result_.scopes()[at->value()].parent) {
          if (const auto instance = result_.scopes()[at->value()].instance) {
            Placement placed { scope,
                result_.instances()[instance->value()].specialization,
                std::string { path.substr(scope_path.size() + 1U) } };
            return placed;
          }
        }
        // A scope under no instance (a VHDL package, which is no
        // specialization) belongs to the design's first specialization.
        return { scope,
            result_.specializations().empty()
                ? di::SpecializationId {}
                : result_.specializations().front().id,
            std::string { path.substr(scope_path.size() + 1U) } };
      }
    }
    return { std::nullopt, specialization_for_path(path, declaration_source),
        std::string { leaf_name(path) } };
  }

  [[nodiscard]] std::optional<elaboration::OccurrenceId> alias_owner(
      const std::string_view path) const {
    using Access = elaboration::detail::ElaboratedDesignProcessAccess;
    const auto& owners = Access::alias_owners(elaborated_);
    if (const auto found = owners.find(std::string { path });
        found != owners.end()) {
      return found->second;
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<di::HierarchyScopeId> scope_of(
      const std::optional<elaboration::OccurrenceId> occurrence) const {
    if (!occurrence || !occurrence->valid()
        || occurrence->value() >= scope_of_occurrence_.size()) {
      return std::nullopt;
    }
    return scope_of_occurrence_[occurrence->value()];
  }

  // Each object's scope (gate BE H5): the scope of the occurrence that owns
  // the storage, or of the one that owns another name of it.
  void assign_object_scopes() {
    using Access = elaboration::detail::ElaboratedDesignProcessAccess;
    const auto& alias_owners = Access::alias_owners(elaborated_);
    for (auto& object : result_.mutable_objects()) {
      const auto runtime = static_cast<std::size_t>(object.runtime_index);
      const bool alias = object.parent_object
          && (object.kind == di::ObjectKind::signal
              || object.kind == di::ObjectKind::string
              || object.kind == di::ObjectKind::container)
          && result_.objects()[object.parent_object->value()].runtime_index
              == object.runtime_index
          && result_.objects()[object.parent_object->value()].kind
              == object.kind;
      if (alias) {
        if (const auto owner = alias_owners.find(
                std::string { paths_.view(object.path) });
            owner != alias_owners.end()) {
          object.scope = scope_of(owner->second);
        }
        continue;
      }
      switch (object.kind) {
        case di::ObjectKind::signal:
          object.scope = scope_of(Access::owner_of(
              Access::signal_owners(elaborated_), runtime));
          break;
        case di::ObjectKind::string:
          object.scope = scope_of(Access::owner_of(
              Access::string_owners(elaborated_), runtime));
          break;
        case di::ObjectKind::container:
          object.scope = scope_of(Access::owner_of(
              Access::container_owners(elaborated_), runtime));
          break;
        case di::ObjectKind::protected_member:
          // A member is named within its protected object (IEEE 1076-2008
          // 5.6.2), in that object's scope.
          if (object.parent_object) {
            object.scope
                = result_.objects()[object.parent_object->value()].scope;
          }
          break;
        default:
          break;
      }
    }
  }

  // Verify mode (gate BE H5): every named object of the elaborated
  // hierarchy has a scope, and its path is a name within that scope's path.
  // Unnamed storage (no hierarchical name, root-relative lookup names,
  // generated objects) and class storage (no hierarchy scope) are exempt.
  void verify_object_scopes() const {
    if (!semantic::lookup_verify_enabled()) {
      return;
    }
    std::size_t failures = 0;
    for (const auto& object : result_.objects()) {
      if (object.no_hierarchical_name || object.root_relative_alias
          || object.origin != support::GeneratedObjectOrigin::none
          || (object.kind != di::ObjectKind::signal
              && object.kind != di::ObjectKind::string
              && object.kind != di::ObjectKind::container
              && object.kind != di::ObjectKind::protected_object
              && object.kind != di::ObjectKind::protected_member)) {
        continue;
      }
      const auto path = paths_.view(object.path);
      if (!object.scope) {
        std::fprintf(stderr, "FSIM_VERIFY_LOOKUP_INDEXES: named object '%.*s'"
            " has no hierarchy scope\n", static_cast<int>(path.size()),
            path.data());
        ++failures;
        continue;
      }
      const auto scope = scope_paths_[object.scope->value()];
      if (path.size() <= scope.size() + 1U || !path.starts_with(scope)
          || path[scope.size()] != '.') {
        std::fprintf(stderr, "FSIM_VERIFY_LOOKUP_INDEXES: object '%.*s' is"
            " not named within its scope '%.*s'\n",
            static_cast<int>(path.size()), path.data(),
            static_cast<int>(scope.size()), scope.data());
        ++failures;
      }
    }
    if (failures != 0) {
      semantic::lookup_mismatch("design-ir:object_scopes");
    }
  }

  // Every named process of the elaborated hierarchy has a scope, and its
  // name is that scope's path or a name within it (gate BE H5).
  void verify_process_scopes() const {
    if (!semantic::lookup_verify_enabled()) {
      return;
    }
    std::size_t failures = 0;
    for (const auto& process : result_.processes()) {
      const std::string_view name = process.name;
      if (name.find('.') == std::string_view::npos) {
        continue;
      }
      if (!process.scope) {
        std::fprintf(stderr, "FSIM_VERIFY_LOOKUP_INDEXES: named process '%.*s'"
            " has no hierarchy scope\n", static_cast<int>(name.size()),
            name.data());
        ++failures;
        continue;
      }
      const auto scope = scope_paths_[process.scope->value()];
      if (name != scope && (name.size() <= scope.size() + 1U
              || !name.starts_with(scope) || name[scope.size()] != '.')) {
        std::fprintf(stderr, "FSIM_VERIFY_LOOKUP_INDEXES: process '%.*s' is"
            " not named within its scope '%.*s'\n",
            static_cast<int>(name.size()), name.data(),
            static_cast<int>(scope.size()), scope.data());
        ++failures;
      }
    }
    if (failures != 0) {
      semantic::lookup_mismatch("design-ir:process_scopes");
    }
  }

  void link_instance_parents() {
    auto& instances = result_.mutable_instances();
    instance_path_positions_.clear();
    for (std::size_t index = 0; index < instances.size(); ++index) {
      const auto [position, inserted] = instance_path_positions_.try_emplace(
          instances[index].path, InstancePathPositions{index, index});
      if (!inserted) {
        position->second.last = index;
      }
    }
    // The parent is the nearest enclosing instance: a generate block between
    // them is a scope of that instance, no instance of its own (IEEE
    // 1800-2023 27.6, IEEE 1076-2019 11.8). An instance of the elaborated
    // hierarchy finds it up its scope chain (gate BE H5).
    for (auto& instance : instances) {
      if (instance.scope) {
        std::optional<di::InstanceOccurrenceId> found_parent;
        for (auto at = result_.scopes()[instance.scope->value()].parent; at;
             at = result_.scopes()[at->value()].parent) {
          if (const auto owner = result_.scopes()[at->value()].instance) {
            found_parent = owner;
            break;
          }
        }
        instance.parent = found_parent;
        continue;
      }
      auto parent = parent_path(paths_.view(instance.path));
      while (!parent.empty()) {
        const auto parent_id = paths_.find(parent);
        if (parent_id) {
          const auto found = instance_path_positions_.find(*parent_id);
          if (found != instance_path_positions_.end()) {
            instance.parent = instances[found->second.first].id;
            break;
          }
        }
        parent = parent_path(parent);
      }
    }
  }

  // `declaration_source` tells apart instances that share a path, such as
  // a package and a module of the same name (IEEE 1800-2017 3.13).
  [[nodiscard]] di::SpecializationId specialization_for_path(
      const std::string_view path,
      const std::optional<semantic::SourceSpanId> declaration_source
      = std::nullopt) const {
    const auto& instances = result_.instances();
    auto prefix_size = path.size();
    while (true) {
      const auto prefix = paths_.find(path.substr(0, prefix_size));
      const auto found = prefix == std::nullopt
          ? instance_path_positions_.end()
          : instance_path_positions_.find(*prefix);
      if (found != instance_path_positions_.end() && declaration_source
          && found->second.first != found->second.last) {
        const auto leaf = leaf_name(path);
        for (auto index = found->second.first; index <= found->second.last;
             ++index) {
          const auto& candidate = instances[index];
          if (!candidate.specialization.valid()
              || !owns_path(paths_.view(candidate.path), path)) {
            continue;
          }
          const auto scope = result_.specializations()
              [candidate.specialization.value()].scope;
          const bool declares = scope.valid()
              && value_scope_name_source_.contains(
                  std::tuple<std::uint32_t, std::string_view, std::uint32_t> {
                      scope.value(), leaf, declaration_source->value() });
          if (declares) {
            return candidate.specialization;
          }
        }
      }
      if (found != instance_path_positions_.end()) {
        const auto& owner = instances[found->second.last];
        if (owns_path(paths_.view(owner.path), path)) {
          return owner.specialization;
        }
      }
      if (prefix_size == 0U) {
        break;
      }
      const auto separator = path.find_last_of("./", prefix_size - 1U);
      if (separator == std::string_view::npos) {
        break;
      }
      prefix_size = separator;
    }
    return result_.specializations().empty()
        ? di::SpecializationId{}
        : result_.specializations().front().id;
  }

  [[nodiscard]] std::optional<semantic::ValueId> find_value(
      const std::string_view name,
      const semantic::SourceSpanId declaration_source,
      const di::SpecializationId specialization) const noexcept {
    return find_value_indexed(name, declaration_source, specialization);
  }

  [[nodiscard]] std::optional<semantic::ValueId> find_value_indexed(
      const std::string_view name,
      const semantic::SourceSpanId declaration_source,
      const di::SpecializationId specialization) const noexcept {
    if (const auto exact = value_by_name_source_.find(
            std::pair<std::string_view, std::uint32_t> {
                name, declaration_source.value() });
        exact != value_by_name_source_.end()) {
      return exact->second;
    }
    if (!specialization.valid()) {
      return std::nullopt;
    }
    const auto scope = result_.specializations()[specialization.value()].scope;
    if (!scope.valid()) {
      return std::nullopt;
    }
    const auto found = value_by_scope_name_.find(
        std::pair<std::uint32_t, std::string_view> { scope.value(), name });
    return found == value_by_scope_name_.end()
        ? std::nullopt
        : std::optional<semantic::ValueId>{found->second};
  }

  // The first declaration of (name, source) in the scope of the value; the
  // scope predicate sits on the bucket, so verify mode checks it against the
  // scan of every declaration.
  [[nodiscard]] std::optional<semantic::DeclarationId> find_declaration(
      const std::optional<semantic::ValueId> value,
      const semantic::SourceSpanId source,
      const std::string_view name) const noexcept {
    return semantic::checked_find(
        "application_design_ir.cpp:find_declaration: declaration by name "
        "and source",
        [&] { return find_declaration_indexed(value, source, name); },
        [&] {
          const auto scope = value
              ? model_.values()[value->value()].scope
              : semantic::ScopeId{};
          const auto found = std::ranges::find_if(
              model_.declarations(), [&](const semantic::Declaration& item) {
                return item.name == name && item.source == source
                    && (!scope.valid() || item.scope == scope);
              });
          return found == model_.declarations().end()
              ? std::optional<semantic::DeclarationId>{}
              : std::optional<semantic::DeclarationId>{found->id};
        });
  }

  [[nodiscard]] std::optional<semantic::DeclarationId> find_declaration_indexed(
      const std::optional<semantic::ValueId> value,
      const semantic::SourceSpanId source,
      const std::string_view name) const noexcept {
    const auto scope = value
        ? model_.values()[value->value()].scope
        : semantic::ScopeId{};
    if (const auto named = declarations_by_name_source_.find(
            std::pair<std::string_view, std::uint32_t> { name,
                source.value() });
        named != declarations_by_name_source_.end()) {
      for (const auto position : named->second) {
        const auto& item = model_.declarations()[position];
        if (!scope.valid() || item.scope == scope) {
          return item.id;
        }
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] di::ObjectId add_object(
      const di::ObjectKind kind,
      std::string name,
      std::string path,
      const di::SpecializationId specialization,
      const std::uint64_t runtime_index,
      const std::uint64_t native_handle,
      const std::uint64_t width,
      const bool signed_value,
      const std::optional<semantic::SourceSpanId> object_source,
      const std::optional<semantic::ValueId> value = std::nullopt,
      const std::optional<di::ObjectId> parent_object = std::nullopt) {
    const auto id = di::ObjectId::from_index(
        static_cast<std::uint32_t>(result_.objects().size()));
    semantic::TypeReference type;
    if (value) {
      type = model_.values()[value->value()].type;
    } else if (object_source) {
      type.source = *object_source;
    }
    result_.mutable_objects().push_back({
        id,
        specialization,
        kind,
        std::move(name),
        paths_.intern(path),
        value,
        std::move(type),
        object_source,
        parent_object,
        runtime_index,
        native_handle,
        width,
        signed_value,
        {},
        false,
        false,
        support::GeneratedObjectOrigin::none,
        std::nullopt});
    if (specialization.valid()) {
      result_.mutable_specializations()[specialization.value()]
          .objects.push_back(id);
    }
    return id;
  }

  [[nodiscard]] semantic::PortId add_port(
      const di::ObjectId object,
      const std::optional<semantic::DeclarationId> declaration_id,
      const di::Direction object_direction,
      const bool export_object,
      const bool writable,
      const std::optional<semantic::SourceSpanId> port_source) {
    const auto& stored = result_.objects()[object.value()];
    const auto& specialization =
        result_.specializations()[stored.specialization.value()];
    const auto id = semantic::PortId::from_index(
        static_cast<std::uint32_t>(result_.ports().size()));
    result_.mutable_ports().push_back({
        id,
        specialization.instance,
        object,
        declaration_id,
        object_direction,
        export_object,
        writable,
        port_source});
    return id;
  }

  void add_signal_object(const elaboration::SignalInfo& input) {
    using Access = elaboration::detail::ElaboratedDesignProcessAccess;
    const auto object_source = source(input.declaration_span);
    auto placed = place(Access::owner_of(Access::signal_owners(elaborated_),
                            input.id),
        input.name, object_source);
    const auto specialization = placed.specialization;
    const auto name = std::move(placed.name);
    const auto value = find_value(name, object_source, specialization);
    const auto object = add_object(
        di::ObjectKind::signal,
        name,
        input.name,
        specialization,
        input.id,
        0,
        input.width,
        input.is_signed,
        object_source,
        value);
    result_.mutable_objects()[object.value()].no_hierarchical_name
        = unnamed_scopes_.contains(input.hir_declaration);
    result_.mutable_objects()[object.value()].origin = input.origin;
    signal_object_by_runtime_.try_emplace(input.id, object);
    object_by_path_.try_emplace(paths_.intern(input.name), object);
    if (input.is_port) {
      const auto declaration_id = find_declaration(value, object_source, name);
      const auto port = add_port(
          object,
          declaration_id,
          direction(input.direction),
          false,
          input.direction != frontend::PortDirection::Input,
          object_source);
      port_by_path_[paths_.intern(input.name)] = port;
    }
  }

  void add_signal_aliases() {
    for (const auto& [path, runtime_signal] :
         runtime_paths_.signal_paths) {
      const auto path_id = paths_.find(path);
      if (path_id && object_by_path_.contains(*path_id)) {
        continue;
      }
      const auto base = signal_object_by_runtime_.find(runtime_signal);
      if (base == signal_object_by_runtime_.end()) {
        continue;
      }
      const auto& base_object = result_.objects()[base->second.value()];
      // A name with no owner is a lookup name of the object (a
      // root-relative or storage name), not a hierarchical one: it stands
      // for the object where it is (gate BE H5).
      const auto owner = alias_owner(path);
      auto placed = owner ? place(owner, path)
                          : Placement { std::nullopt,
                                base_object.specialization, base_object.name };
      const auto specialization = placed.specialization;
      const auto& specialization_record =
          result_.specializations()[specialization.value()];
      const auto alias_name = std::move(placed.name);
      const auto declaration_id = declaration(
          specialization_record.scope, alias_name);
      std::optional<semantic::ValueId> alias_value;
      if (specialization_record.scope.valid()) {
        const auto value = value_by_scope_name_.find(
            std::pair<std::uint32_t, std::string_view> {
                specialization_record.scope.value(), alias_name });
        if (value != value_by_scope_name_.end()) {
          alias_value = value->second;
        }
      }
      const auto alias_source = declaration_id
          ? std::optional<semantic::SourceSpanId>{
                model_.declarations()[declaration_id->value()].source}
          : base_object.source;
      const auto base_origin = base_object.origin;
      const auto object = add_object(
          di::ObjectKind::signal,
          alias_name,
          path,
          specialization,
          runtime_signal,
          0,
          base_object.width,
          base_object.signed_value,
          alias_source,
          alias_value ? alias_value : base_object.declaration_value,
          base->second);
      // The clocking event a port forwards keeps its origin under the
      // forwarded name; any other alias is a declared name of its own.
      if (base_origin == support::GeneratedObjectOrigin::clocking_event) {
        result_.mutable_objects()[object.value()].origin = base_origin;
      }
      // Another path to the storage of an unnamed-scope variable, and a
      // storage key, are no names (6.21).
      result_.mutable_objects()[object.value()].no_hierarchical_name
          = result_.objects()[base->second.value()].no_hierarchical_name
          || elaborated_.storage_alias_path(path);
      result_.mutable_objects()[object.value()].root_relative_alias
          = elaborated_.root_relative_alias_path(path);
      object_by_path_[paths_.intern(path)] = object;
      if (declaration_id
          && model_.declarations()[declaration_id->value()].kind
              == semantic::DeclarationKind::port) {
        port_by_path_[paths_.intern(path)] = add_port(
            object,
            declaration_id,
            declaration_direction(*declaration_id),
            false,
            declaration_direction(*declaration_id) != di::Direction::input,
            alias_source);
      }
    }
  }

  // Port aliases of bounded runtime objects: another name for the
  // connected object, owned by it.
  template <typename Paths, typename ByRuntime>
  void add_object_aliases(const di::ObjectKind kind, const Paths& paths,
      const ByRuntime& by_runtime) {
    for (const auto& [path, runtime_object] : paths) {
      const auto path_id = paths_.find(path);
      const auto existing = path_id
          ? object_by_path_.find(*path_id)
          : object_by_path_.end();
      if (existing != object_by_path_.end()
          && result_.objects()[existing->second.value()].kind == kind) {
        continue;
      }
      const auto base = by_runtime.find(runtime_object);
      if (base == by_runtime.end()) {
        continue;
      }
      const auto& base_object = result_.objects()[base->second.value()];
      // A name with no owner is a lookup name of the object (a
      // root-relative or storage name), not a hierarchical one: it stands
      // for the object where it is (gate BE H5).
      const auto owner = alias_owner(path);
      auto placed = owner ? place(owner, path)
                          : Placement { std::nullopt,
                                base_object.specialization, base_object.name };
      const auto specialization = placed.specialization;
      const auto& specialization_record =
          result_.specializations()[specialization.value()];
      const auto alias_name = std::move(placed.name);
      const auto declaration_id = declaration(
          specialization_record.scope, alias_name);
      std::optional<semantic::ValueId> alias_value;
      if (specialization_record.scope.valid()) {
        const auto value = value_by_scope_name_.find(
            std::pair<std::uint32_t, std::string_view> {
                specialization_record.scope.value(), alias_name });
        if (value != value_by_scope_name_.end()) {
          alias_value = value->second;
        }
      }
      const auto alias_source = declaration_id
          ? std::optional<semantic::SourceSpanId>{
                model_.declarations()[declaration_id->value()].source}
          : base_object.source;
      const auto external_type = base_object.external_type;
      const auto object = add_object(
          kind,
          alias_name,
          path,
          specialization,
          runtime_object,
          0,
          base_object.width,
          base_object.signed_value,
          alias_source,
          alias_value ? alias_value : base_object.declaration_value,
          base->second);
      result_.mutable_objects()[object.value()].external_type =
          external_type;
      result_.mutable_objects()[object.value()].no_hierarchical_name
          = result_.objects()[base->second.value()].no_hierarchical_name
          || elaborated_.storage_alias_path(path);
      result_.mutable_objects()[object.value()].root_relative_alias
          = elaborated_.root_relative_alias_path(path);
      object_by_path_[paths_.intern(path)] = object;
      if (declaration_id
          && model_.declarations()[declaration_id->value()].kind
              == semantic::DeclarationKind::port) {
        port_by_path_[paths_.intern(path)] = add_port(
            object,
            declaration_id,
            declaration_direction(*declaration_id),
            false,
            declaration_direction(*declaration_id) != di::Direction::input,
            alias_source);
      }
    }
  }

  void add_hdl_objects() {
    for (const auto& input : elaborated_.signals()) {
      add_signal_object(input);
    }
    add_signal_aliases();
    using Access = elaboration::detail::ElaboratedDesignProcessAccess;
    for (const auto& input : elaborated_.string_objects()) {
      auto placed = place(Access::owner_of(Access::string_owners(elaborated_),
                              input.id),
          input.name);
      const auto specialization = placed.specialization;
      const auto object_source = source(input.declaration_span);
      const auto name = std::move(placed.name);
      const auto value = find_value(name, object_source, specialization);
      const auto object = add_object(
          di::ObjectKind::string,
          name,
          input.name,
          specialization,
          input.id,
          0,
          0,
          false,
          object_source,
          value);
      result_.mutable_objects()[object.value()].no_hierarchical_name
          = unnamed_scopes_.contains(input.hir_declaration);
      result_.mutable_objects()[object.value()].origin = input.origin;
      object_by_path_[paths_.intern(input.name)] = object;
      string_object_by_runtime_[input.id] = object;
      if (input.is_port) {
        port_by_path_[paths_.intern(input.name)] = add_port(
            object,
            find_declaration(value, object_source, name),
            direction(input.direction),
            false,
            input.direction != frontend::PortDirection::Input,
            object_source);
      }
    }
    // The storage of a member of a protected object is named by the member
    // within the object (IEEE 1076-2019 5.6.2; gate BE H5).
    std::unordered_map<runtime::simir::ContainerObjectId,
        std::pair<runtime::simir::ContainerObjectId, std::string_view>>
        protected_member_of;
    for (const auto& object : elaborated_.vhdl_protected_objects()) {
      for (const auto& member : object.members) {
        if (!object.members.empty()) {
          protected_member_of.try_emplace(member.storage,
              object.members.front().storage, member.name);
        }
      }
    }
    for (const auto& input : elaborated_.container_objects()) {
      const auto member = protected_member_of.find(input.id);
      auto placed = member == protected_member_of.end()
          ? place(Access::owner_of(Access::container_owners(elaborated_),
                      input.id),
                input.name)
          : Placement { std::nullopt, {}, std::string { member->second.second } };
      if (member != protected_member_of.end()) {
        // The member's object's place.
        const auto anchor = Access::owner_of(
            Access::container_owners(elaborated_), member->second.first);
        const auto object_place = place(anchor,
            elaborated_.container_objects()[member->second.first].name);
        placed.specialization = object_place.specialization;
      }
      const auto specialization = placed.specialization;
      const auto object_source = source(input.declaration_span);
      const auto name = std::move(placed.name);
      const auto value = find_value(name, object_source, specialization);
      std::optional<di::ObjectId> parent;
      if (input.slice_alias) {
        const auto found = container_object_by_runtime_.find(
            input.slice_alias->object);
        if (found != container_object_by_runtime_.end()) {
          parent = found->second;
        }
      }
      const auto object = add_object(
          di::ObjectKind::container,
          name,
          input.name,
          specialization,
          input.id,
          0,
          input.type.element_width,
          input.type.signed_elements,
          object_source,
          value,
          parent);
      result_.mutable_objects()[object.value()].no_hierarchical_name
          = unnamed_scopes_.contains(input.hir_declaration);
      result_.mutable_objects()[object.value()].origin = input.origin;
      container_object_by_runtime_[input.id] = object;
      object_by_path_[paths_.intern(input.name)] = object;
      if (input.is_port) {
        port_by_path_[paths_.intern(input.name)] = add_port(
            object,
            find_declaration(value, object_source, name),
            direction(input.direction),
            false,
            input.direction != frontend::PortDirection::Input,
            object_source);
      }
    }
    add_object_aliases(di::ObjectKind::string, runtime_paths_.string_paths,
        string_object_by_runtime_);
    add_object_aliases(di::ObjectKind::container,
        runtime_paths_.container_paths, container_object_by_runtime_);
    for (const auto& input : elaborated_.vhdl_protected_objects()) {
      auto placed = place(input.members.empty() || input.storage_key_name
              ? std::nullopt
              : Access::owner_of(Access::container_owners(elaborated_),
                    input.members.front().storage),
          input.name);
      const auto specialization = placed.specialization;
      const auto object_source = source(input.declaration_span);
      const auto object = add_object(
          di::ObjectKind::protected_object,
          std::move(placed.name),
          input.name,
          specialization,
          input.id,
          0,
          0,
          false,
          object_source);
      object_by_path_[paths_.intern(input.name)] = object;
      result_.mutable_objects()[object.value()].no_hierarchical_name
          = input.storage_key_name;
      // The shared variable's scope is its storage anchor's owner's
      // (gate BE H5); its members are named within it.
      if (!input.members.empty()) {
        result_.mutable_objects()[object.value()].scope = scope_of(
            Access::owner_of(Access::container_owners(elaborated_),
                input.members.front().storage));
      }
      for (const auto& member : input.members) {
        // The storage of a member of a variable named by its storage key is
        // named by that key too (gate BE H5).
        if (input.storage_key_name) {
          if (const auto storage = container_object_by_runtime_.find(
                  member.storage);
              storage != container_object_by_runtime_.end()) {
            result_.mutable_objects()[storage->second.value()]
                .no_hierarchical_name = true;
          }
        }
        const auto member_path = input.name + "." + member.name;
        const auto member_source = source(member.declaration_span);
        const auto child = add_object(
            di::ObjectKind::protected_member,
            member.name,
            member_path,
            specialization,
            member.storage,
            0,
            member.width,
            member.is_signed,
            member_source,
            std::nullopt,
            object);
        result_.mutable_objects()[child.value()].no_hierarchical_name
            = input.storage_key_name;
        object_by_path_[paths_.intern(member_path)] = child;
      }
    }
  }

  [[nodiscard]] di::ObjectKind systemc_object_kind(
      const elaboration::SystemCNamedObjectKind kind) const noexcept {
    switch (kind) {
      case elaboration::SystemCNamedObjectKind::module:
      case elaboration::SystemCNamedObjectKind::foreign_child:
        return di::ObjectKind::systemc_module;
      case elaboration::SystemCNamedObjectKind::port:
        return di::ObjectKind::systemc_port;
      case elaboration::SystemCNamedObjectKind::event:
        return di::ObjectKind::systemc_event;
      case elaboration::SystemCNamedObjectKind::primitive_channel:
        return di::ObjectKind::systemc_channel;
      case elaboration::SystemCNamedObjectKind::signal:
        return di::ObjectKind::systemc_signal;
      case elaboration::SystemCNamedObjectKind::export_object:
        return di::ObjectKind::systemc_export;
      case elaboration::SystemCNamedObjectKind::process:
        return di::ObjectKind::systemc_module;
    }
    return di::ObjectKind::systemc_module;
  }

  [[nodiscard]] di::BoundaryKind systemc_boundary_kind(
      const di::ObjectKind kind) const noexcept {
    switch (kind) {
      case di::ObjectKind::systemc_module:
        return di::BoundaryKind::systemc_instance;
      case di::ObjectKind::systemc_port:
        return di::BoundaryKind::systemc_port;
      case di::ObjectKind::systemc_event:
        return di::BoundaryKind::systemc_event;
      case di::ObjectKind::systemc_channel:
        return di::BoundaryKind::systemc_channel;
      case di::ObjectKind::systemc_signal:
        return di::BoundaryKind::systemc_signal;
      case di::ObjectKind::systemc_export:
        return di::BoundaryKind::systemc_export;
      default:
        return di::BoundaryKind::systemc_instance;
    }
  }

  [[nodiscard]] di::ObjectId add_systemc_object(
      const di::ObjectKind kind,
      const std::string& name,
      const std::string& path,
      const di::SpecializationId specialization,
      const std::uint64_t native_handle,
      const std::optional<runtime::simir::SignalId> signal,
      const bool export_writable = false) {
    const auto named = systemc_named_object_by_handle_and_name_.find(
        {native_handle, path});
    const auto* named_object
        = named == systemc_named_object_by_handle_and_name_.end()
        ? nullptr
        : named->second;
    const auto object_source = named_object == nullptr
        ? std::nullopt
        : source(named_object->source);
    const auto object = add_object(
        kind,
        name,
        path,
        specialization,
        signal.value_or(0),
        native_handle,
        signal ? result_.objects()[
            signal_object_by_runtime_.at(*signal).value()].width : 0,
        false,
        object_source);
    if (named_object != nullptr) {
      result_.mutable_objects()[object.value()].external_type =
          named_object->type_name;
    }
    object_by_path_.try_emplace(paths_.intern(path), object);
    std::optional<semantic::PortId> port;
    if (kind == di::ObjectKind::systemc_port
        || kind == di::ObjectKind::systemc_export) {
      port = add_port(
          object,
          std::nullopt,
          kind == di::ObjectKind::systemc_export
              ? di::Direction::inout
              : di::Direction::unknown,
          kind == di::ObjectKind::systemc_export,
          kind == di::ObjectKind::systemc_export && export_writable,
          std::nullopt);
      port_by_path_[paths_.intern(path)] = *port;
    }
    add_boundary(
        systemc_boundary_kind(kind),
        name,
        path,
        result_.specializations()[specialization.value()].instance,
        object,
        port,
        std::nullopt,
        native_handle,
        object_source);
    return object;
  }

  void add_systemc_objects() {
    systemc_named_object_by_handle_and_name_.clear();
    for (const auto& named_object : elaborated_.systemc_objects()) {
      systemc_named_object_by_handle_and_name_.try_emplace(
          std::pair{named_object.native_handle, named_object.name},
          &named_object);
    }
    // A SystemC object's name is held by its module's scope; a module's by
    // the scope its own is a child of, and its own scope is the module
    // (gate BE H5).
    using Access = elaboration::detail::ElaboratedDesignProcessAccess;
    const auto place_systemc = [&](const di::ObjectId id,
                                   const std::optional<elaboration::OccurrenceId> owner,
                                   const bool module) {
      const auto own = scope_of(owner);
      if (!own) {
        return;
      }
      if (module) {
        result_.mutable_objects()[id.value()].scope
            = result_.scopes()[own->value()].parent;
        result_.mutable_scopes()[own->value()].object = id;
      } else {
        result_.mutable_objects()[id.value()].scope = own;
      }
    };
    const auto& instance_occurrences
        = Access::systemc_instance_occurrences(elaborated_);
    for (std::size_t instance_index = 0;
         instance_index < elaborated_.systemc_instances().size();
         ++instance_index) {
      const auto& instance = elaborated_.systemc_instances()[instance_index];
      const auto owner = instance_index < instance_occurrences.size()
          ? std::optional { instance_occurrences[instance_index] }
          : std::nullopt;
      const auto specialization =
          systemc_specialization_by_handle_.at(instance.native_handle);
      const auto instance_path = paths_.find(instance.instance);
      if (!instance_path || !object_by_path_.contains(*instance_path)) {
        place_systemc(add_systemc_object(
            di::ObjectKind::systemc_module,
            std::string{leaf_name(instance.instance)},
            instance.instance,
            specialization,
            instance.native_handle,
            std::nullopt), owner, true);
      } else if (const auto existing = object_by_path_.at(*instance_path);
                 result_.objects()[existing.value()].kind
                     == di::ObjectKind::systemc_module) {
        place_systemc(existing, owner, true);
      }
      for (const auto& port : instance.ports) {
        place_systemc(add_systemc_object(
            di::ObjectKind::systemc_port,
            port.name,
            instance.instance + "." + port.name,
            specialization,
            port.native_handle,
            port.signal), owner, false);
      }
      for (const auto& event : instance.events) {
        place_systemc(add_systemc_object(
            di::ObjectKind::systemc_event,
            event.name,
            instance.instance + "." + event.name,
            specialization,
            event.native_handle,
            event.signal), owner, false);
      }
      for (const auto& channel : instance.primitive_channels) {
        place_systemc(add_systemc_object(
            di::ObjectKind::systemc_channel,
            channel.name,
            instance.instance + "." + channel.name,
            specialization,
            channel.native_handle,
            std::nullopt), owner, false);
      }
      for (const auto& signal : instance.internal_signals) {
        place_systemc(add_systemc_object(
            di::ObjectKind::systemc_signal,
            signal.name,
            instance.instance + "." + signal.name,
            specialization,
            signal.native_handle,
            signal.signal), owner, false);
      }
      for (const auto& export_object : instance.exports) {
        place_systemc(add_systemc_object(
            di::ObjectKind::systemc_export,
            export_object.name,
            instance.instance + "." + export_object.name,
            specialization,
            export_object.native_handle,
            export_object.signal,
            export_object.writable), owner, false);
      }
    }
    for (const auto& input : elaborated_.systemc_objects()) {
      if (input.kind == elaboration::SystemCNamedObjectKind::process) {
        continue;
      }
      const auto expected_kind = systemc_object_kind(input.kind);
      const auto input_path = paths_.find(input.name);
      if (const auto existing = input_path
              ? object_by_path_.find(*input_path)
              : object_by_path_.end();
          existing != object_by_path_.end()
          && result_.objects()[existing->second.value()].kind
              == expected_kind) {
        continue;
      }
      const auto specialization = specialization_for_path(input.name);
      place_systemc(add_systemc_object(
          expected_kind,
          std::string{leaf_name(input.name)},
          input.name,
          specialization,
          input.native_handle,
          input.signal),
          Access::owner_of(Access::systemc_object_owners(elaborated_),
              static_cast<std::size_t>(
                  &input - elaborated_.systemc_objects().data())),
          expected_kind == di::ObjectKind::systemc_module);
    }
  }

  void flatten_generate_processes(
      const semantic::vhdl::GenerateRegion& input,
      std::vector<semantic::ProcessId>& output) const {
    output.insert(output.end(), input.processes.begin(), input.processes.end());
    for (const auto& nested : input.nested) {
      flatten_generate_processes(nested, output);
    }
  }

  void flatten_generate_processes(
      const semantic::sv::GenerateRegion& input,
      std::vector<semantic::ProcessId>& output) const {
    output.insert(output.end(), input.processes.begin(), input.processes.end());
    for (const auto& nested : input.nested) {
      flatten_generate_processes(nested, output);
    }
  }

  // The first HIR unit of each id (VHDL and SystemVerilog), built on first
  // use.
  struct HirUnitsById {
    std::unordered_map<std::uint32_t, const semantic::vhdl::Unit*> vhdl;
    std::unordered_map<std::uint32_t, const semantic::sv::Unit*>
        systemverilog;

    friend bool operator==(const HirUnitsById&, const HirUnitsById&) = default;
  };

  [[nodiscard]] static HirUnitsById hir_units_by_id(
      const CheckedProject& checked) {
    HirUnitsById built;
    for (const auto& item : checked.vhdl_hir.units()) {
      built.vhdl.try_emplace(item.id.value(), &item);
    }
    for (const auto& item : checked.systemverilog_hir.units()) {
      built.systemverilog.try_emplace(item.id.value(), &item);
    }
    return built;
  }

  void build_hir_units_by_id() const {
    if (hir_units_by_id_built_) {
      return;
    }
    hir_units_by_id_built_ = true;
    auto built = hir_units_by_id(checked_);
    verify_built_index("design-ir:hir_units",
        "application_design_ir.cpp: design-IR HIR unit maps", built,
        &HirUnitsById::vhdl,
        [&] { return hir_units_by_id(checked_); });
    vhdl_units_by_id_ = std::move(built.vhdl);
    systemverilog_units_by_id_ = std::move(built.systemverilog);
  }

  [[nodiscard]] std::vector<semantic::ProcessId> unit_processes(
      const semantic::UnitId unit) const {
    std::vector<semantic::ProcessId> output;
    // BD2 E1 R2: the first HIR unit of each id, from maps built once.
    build_hir_units_by_id();
    const auto vhdl_found = vhdl_units_by_id_.find(unit.value());
    const auto* vhdl = vhdl_found == vhdl_units_by_id_.end()
        ? nullptr
        : vhdl_found->second;
    if (vhdl != nullptr) {
      output = vhdl->processes;
      for (const auto& generate : vhdl->generates) {
        flatten_generate_processes(generate, output);
      }
      return output;
    }
    const auto systemverilog_found = systemverilog_units_by_id_.find(unit.value());
    const auto* systemverilog = systemverilog_found
            == systemverilog_units_by_id_.end()
        ? nullptr
        : systemverilog_found->second;
    if (systemverilog != nullptr) {
      output = systemverilog->processes;
      for (const auto& generate : systemverilog->generates) {
        flatten_generate_processes(generate, output);
      }
    }
    return output;
  }

  // BD2 E1 R2: the index of one specialization's process lists (the first
  // entry of each key, as the searches found), built on first use.
  [[nodiscard]] const SpecializationProcessIndex& specialization_process_index(
      const std::size_t specialization) const {
    const auto [slot, inserted]
        = specialization_process_indexes_.try_emplace(specialization);
    if (inserted) {
      const auto build = [&] {
        SpecializationProcessIndex built;
        const auto& legacy = elaborated_.specializations()[specialization];
        for (const auto& [runtime_id, semantic_id] :
            legacy.semantic_processes) {
          built.semantic_process.try_emplace(runtime_id, semantic_id);
        }
        for (std::size_t position = 0; position < legacy.processes.size();
            ++position) {
          built.position.try_emplace(legacy.processes[position], position);
        }
        for (const auto& [runtime_id, source_id] : legacy.statement_sources) {
          built.statement_source.try_emplace(runtime_id, source_id);
        }
        return built;
      };
      slot->second = build();
      verify_built_index("design-ir:specialization_processes",
          "application_design_ir.cpp: design-IR specialization process maps",
          slot->second,
          &SpecializationProcessIndex::position, build);
    }
    return slot->second;
  }

  // The first specialization of each runtime process, and the first SystemC
  // object of each runtime process.
  struct ProcessOwnerIndexes {
    std::unordered_map<runtime::simir::ProcessId, std::size_t>
        specialization_of_process;
    std::unordered_map<runtime::simir::ProcessId, std::size_t>
        systemc_object_of_process;

    friend bool operator==(
        const ProcessOwnerIndexes&, const ProcessOwnerIndexes&) = default;
  };

  void build_process_owner_index() const {
    if (process_owner_index_built_) {
      return;
    }
    process_owner_index_built_ = true;
    const auto build = [&] {
      ProcessOwnerIndexes built;
      for (std::size_t index = 0; index < hdl_specialization_count_;
          ++index) {
        for (const auto process :
            elaborated_.specializations()[index].processes) {
          built.specialization_of_process.try_emplace(process, index);
        }
      }
      const auto& objects = elaborated_.systemc_objects();
      for (std::size_t index = 0; index < objects.size(); ++index) {
        if (objects[index].process) {
          built.systemc_object_of_process.try_emplace(
              *objects[index].process, index);
        }
      }
      return built;
    };
    auto built = build();
    verify_built_index("design-ir:process_owners",
        "application_design_ir.cpp: design-IR process-owner maps", built,
        &ProcessOwnerIndexes::systemc_object_of_process, build);
    specialization_of_process_ = std::move(built.specialization_of_process);
    systemc_object_of_process_ = std::move(built.systemc_object_of_process);
  }

  [[nodiscard]] std::optional<semantic::ProcessId> source_process(
      const di::SpecializationId specialization,
      const runtime::simir::ProcessId runtime_process) const {
    if (specialization.value() >= hdl_specialization_count_) {
      return std::nullopt;
    }
    const auto& legacy = elaborated_.specializations()[specialization.value()];
    const auto& indexes = specialization_process_index(specialization.value());
    if (const auto direct = indexes.semantic_process.find(runtime_process);
        direct != indexes.semantic_process.end()) {
      return direct->second;
    }
    if (legacy.source_unit) {
      return std::nullopt;
    }
    const auto found = indexes.position.find(runtime_process);
    if (found == indexes.position.end()) {
      return std::nullopt;
    }
    const auto index = found->second;
    const auto processes = unit_processes(
        result_.specializations()[specialization.value()].unit);
    return index < processes.size()
        ? std::optional<semantic::ProcessId>{processes[index]}
        : std::nullopt;
  }

  [[nodiscard]] std::optional<semantic::SourceSpanId> statement_source(
      const di::SpecializationId specialization,
      const runtime::simir::ProcessId runtime_process) const {
    if (specialization.value() >= hdl_specialization_count_) {
      return std::nullopt;
    }
    const auto& indexes = specialization_process_index(specialization.value());
    const auto found = indexes.statement_source.find(runtime_process);
    return found != indexes.statement_source.end()
        ? std::optional<semantic::SourceSpanId>{found->second}
        : std::nullopt;
  }

  [[nodiscard]] di::SpecializationId process_specialization(
      const runtime::simir::ProcessId process,
      const std::string_view name) const {
    return process_specialization_indexed(process, name);
  }

  [[nodiscard]] di::SpecializationId process_specialization_indexed(
      const runtime::simir::ProcessId process,
      const std::string_view name) const {
    // BD2 E1 R2: the first specialization listing the process, and the
    // first SystemC object of the process, from maps built once.
    build_process_owner_index();
    if (const auto owner = specialization_of_process_.find(process);
        owner != specialization_of_process_.end()) {
      return di::SpecializationId::from_index(
          static_cast<std::uint32_t>(owner->second));
    }
    if (const auto object = systemc_object_of_process_.find(process);
        object != systemc_object_of_process_.end()) {
      return specialization_for_path(
          elaborated_.systemc_objects()[object->second].name);
    }
    return specialization_for_path(name);
  }

  [[nodiscard]] std::optional<di::ObjectId> signal_object(
      const runtime::simir::SignalId signal) const noexcept {
    const auto found = signal_object_by_runtime_.find(signal);
    return found == signal_object_by_runtime_.end()
        ? std::nullopt
        : std::optional<di::ObjectId>{found->second};
  }

  void add_processes() {
    std::set<runtime::simir::ProcessId> boundary_processes;
    for (const auto& conversion : elaborated_.boundary_conversions()) {
      if (conversion.process) {
        boundary_processes.insert(*conversion.process);
      }
    }
    std::set<runtime::simir::ProcessId> systemc_processes;
    for (const auto& process : elaborated_.systemc_processes()) {
      systemc_processes.insert(process.process);
    }
    const auto runtime_process_count = elaborated_.process_count();
    const auto runtime_process = [&](const std::size_t index) {
      return elaboration::detail::ElaboratedDesignProcessAccess::process_view(
          elaborated_, index);
    };
    std::vector<std::optional<di::SpecializationId>>
        specialization_by_process(runtime_process_count);
    for (std::size_t specialization_index = 0;
         specialization_index < hdl_specialization_count_;
         ++specialization_index) {
      const auto specialization = di::SpecializationId::from_index(
          static_cast<std::uint32_t>(specialization_index));
      const auto& runtime_processes =
          elaborated_.specializations()[specialization_index].processes;
      for (std::size_t process_index = 0;
           process_index < runtime_processes.size(); ++process_index) {
        const auto runtime_process_index = static_cast<std::size_t>(
            runtime_processes[process_index]);
        if (runtime_process_index >= specialization_by_process.size()) {
          continue;
        }
        specialization_by_process[runtime_process_index] = specialization;
      }
    }
    for (std::size_t index = 0; index < runtime_process_count; ++index) {
      const auto input = runtime_process(index);
      if (!input.valid()) {
        continue;
      }
      const auto runtime_id = input.id();
      const auto runtime_index = static_cast<std::size_t>(runtime_id);
      const auto specialization =
          runtime_index < specialization_by_process.size()
              && specialization_by_process[runtime_index]
          ? *specialization_by_process[runtime_index]
          : process_specialization(runtime_id, input.name());
      const auto source_id = source_process(specialization, runtime_id);
      const auto id = di::ProcessOccurrenceId::from_index(
          static_cast<std::uint32_t>(result_.processes().size()));
      di::ProcessOccurrence output;
      output.id = id;
      output.specialization = specialization;
      output.source_process = source_id;
      // An assertion process carries the identity of the concurrent
      // assertion statement it was built from (IEEE 1800-2023 37.49).
      if (source_id
          && result_.specializations()[specialization.value()].language
              == semantic::Language::system_verilog) {
        if (const auto* const hir_process = checked_.systemverilog_hir.find_process(*source_id)) {
          output.assertion = hir_process->assertion;
          output.synthesized = hir_process->synthesized;
        }
      }
      // A static variable's declaration initializer runs no procedure of
      // the source (IEEE 1800-2023 6.8): no VPI process either (37.63).
      if (input.startup_phase()
          == runtime::simir::ProcessStartupPhase::declaration_initializer) {
        output.synthesized = true;
      }
      // A process the elaborator made for its own lowering is no process of
      // the source either.
      if (input.origin()
          == support::GeneratedObjectOrigin::procedural_assign_driver) {
        output.generated_name = true;
      } else if (input.origin() != support::GeneratedObjectOrigin::none) {
        output.synthesized = true;
      }
      output.name = input.name();
      output.scope = scope_of(
          elaboration::detail::ElaboratedDesignProcessAccess::owner_of(
              elaboration::detail::ElaboratedDesignProcessAccess::
                  process_owners(elaborated_),
              runtime_index));
      output.runtime_index = runtime_id;
      output.initialize = input.initialize();
      output.observed = input.observed();
      output.reactive = input.reactive();
      output.final = input.final();
      if (const auto statement = statement_source(specialization, runtime_id)) {
        // A continuous assignment, net declaration assignment or gate is
        // lowered from a statement, not a semantic process; its statement's
        // extent identifies it (the positional process lookup above can name
        // a process for it too, which would give another extent).
        output.source = *statement;
      } else if (source_id) {
        output.source = model_.process_identities()[source_id->value()].source;
      } else {
        // BD2 E1 R2: the first SystemC object of the process, indexed.
        build_process_owner_index();
        if (const auto named = systemc_object_of_process_.find(runtime_id);
            named != systemc_object_of_process_.end()) {
          output.source = source(
              elaborated_.systemc_objects()[named->second].source);
        }
      }
      result_.mutable_processes().push_back(std::move(output));
      process_by_runtime_[runtime_id] = id;
      result_.mutable_specializations()[specialization.value()]
          .processes.push_back(id);
      auto& stored = result_.mutable_processes().back();
      for (const auto& sensitivity : input.static_sensitivity()) {
        const auto object = signal_object(sensitivity.signal);
        if (!object) {
          continue;
        }
        const auto sensitivity_id = di::SensitivityId::from_index(
            static_cast<std::uint32_t>(result_.sensitivities().size()));
        result_.mutable_sensitivities().push_back({
            sensitivity_id, id, *object, edge(sensitivity.edge)});
        stored.sensitivities.push_back(sensitivity_id);
      }
      if (input.switch_bidirectional()) {
        continue;
      }
      for (const auto& region : input.driver_regions()) {
        const auto object = signal_object(region.signal);
        if (!object) {
          continue;
        }
        const auto driver_id = semantic::DriverId::from_index(
            static_cast<std::uint32_t>(result_.drivers().size()));
        const auto transaction_id = di::TransactionId::from_index(
            static_cast<std::uint32_t>(result_.transactions().size()));
        auto transaction_kind = di::TransactionKind::procedural;
        if (boundary_processes.contains(runtime_id)) {
          transaction_kind = di::TransactionKind::boundary_adapter;
        } else if (systemc_processes.contains(runtime_id)) {
          transaction_kind = di::TransactionKind::systemc_update;
        } else if (!source_id) {
          transaction_kind = di::TransactionKind::continuous;
        }
        result_.mutable_transactions().push_back({
            transaction_id,
            id,
            driver_id,
            *object,
            transaction_kind,
            region.offset,
            region.width,
            region.whole});
        result_.mutable_drivers().push_back({
            driver_id,
            id,
            *object,
            region.offset,
            region.width,
            region.whole,
            {transaction_id}});
        stored.drivers.push_back(driver_id);
        stored.transactions.push_back(transaction_id);
      }
    }
    for (const auto& input : elaborated_.systemc_processes()) {
      const auto process = process_by_runtime_.find(input.process);
      if (process == process_by_runtime_.end()) {
        continue;
      }
      build_process_owner_index();
      const auto named_index = systemc_object_of_process_.find(input.process);
      const auto* named = named_index == systemc_object_of_process_.end()
          ? nullptr
          : &elaborated_.systemc_objects()[named_index->second];
      add_boundary(
          di::BoundaryKind::systemc_process,
          named == nullptr
              ? result_.processes()[process->second.value()].name
              : std::string{leaf_name(named->name)},
          named == nullptr
              ? result_.processes()[process->second.value()].name
              : named->name,
          result_.specializations()[
              result_.processes()[process->second.value()]
                  .specialization.value()].instance,
          std::nullopt,
          std::nullopt,
          process->second,
          input.native_handle,
          result_.processes()[process->second.value()].source);
    }
  }

  // The assertion controls of each process (IEEE 1800-2023 20.11; gate BE
  // R5): its sites' names and its control task lists, whose occurrences
  // become scopes. In process order.
  void add_assertion_controls() {
    using Access = elaboration::detail::ElaboratedDesignProcessAccess;
    const auto& recorded = Access::process_assertion_controls(elaborated_);
    std::vector<std::uint32_t> order;
    order.reserve(recorded.size());
    for (const auto& entry : recorded) {
      order.push_back(entry.first);
    }
    std::ranges::sort(order);
    for (const auto index : order) {
      const auto process = process_by_runtime_.find(index);
      if (process == process_by_runtime_.end()) {
        continue;
      }
      const auto& input = recorded.at(index);
      di::ProcessAssertionControls output;
      output.process = process->second;
      output.process_name = input.process_name;
      output.sites.reserve(input.sites.size());
      for (const auto& site : input.sites) {
        output.sites.push_back(
            {site.type, site.directive, site.blocks, site.label});
      }
      output.lists.reserve(input.lists.size());
      for (const auto& list : input.lists) {
        auto& items = output.lists.emplace_back();
        items.reserve(list.size());
        for (const auto& item : list) {
          di::ProcessAssertionControls::Item converted;
          for (const auto base : item.bases) {
            if (const auto scope = scope_of(base)) {
              converted.bases.push_back(*scope);
            }
          }
          converted.names = item.names;
          converted.text = item.text;
          items.push_back(std::move(converted));
        }
      }
      result_.mutable_assertion_controls().push_back(std::move(output));
    }
  }

  void add_conversions() {
    for (const auto& input : elaborated_.boundary_conversions()) {
      const auto formal = signal_object(input.formal_signal);
      const auto actual = signal_object(input.actual_signal);
      if (!formal || !actual) {
        continue;
      }
      const auto id = di::ConversionId::from_index(
          static_cast<std::uint32_t>(result_.conversions().size()));
      const auto process = input.process
          ? process_by_runtime_.find(*input.process)
          : process_by_runtime_.end();
      const auto conversion_source = source(input.connection_span);
      const auto path = paths_.intern(input.path);
      result_.mutable_conversions().push_back({
          id,
          conversion_kind(input.kind),
          path,
          *formal,
          *actual,
          process == process_by_runtime_.end()
              ? std::nullopt
              : std::optional<di::ProcessOccurrenceId>{process->second},
          direction(input.direction),
          input.formal_width,
          input.actual_width,
          input.formal_signed,
          input.actual_signed,
          input.state_domain_changed,
          conversion_source});
      add_boundary(
          di::BoundaryKind::language_conversion,
          std::string{leaf_name(input.path)},
          input.path,
          result_.specializations()[
              result_.objects()[formal->value()].specialization.value()]
              .instance,
          formal,
          port_by_path_.contains(path)
              ? std::optional<semantic::PortId>{port_by_path_.at(path)}
              : std::nullopt,
          process == process_by_runtime_.end()
              ? std::nullopt
              : std::optional<di::ProcessOccurrenceId>{process->second},
          0,
          conversion_source,
          id);
    }
  }

  void add_boundary(
      const di::BoundaryKind kind,
      std::string name,
      std::string path,
      const std::optional<di::InstanceOccurrenceId> instance,
      const std::optional<di::ObjectId> object,
      const std::optional<semantic::PortId> port,
      const std::optional<di::ProcessOccurrenceId> process,
      const std::uint64_t native_handle,
      const std::optional<semantic::SourceSpanId> boundary_source,
      const std::optional<di::ConversionId> conversion = std::nullopt) {
    const auto id = di::BoundaryId::from_index(
        static_cast<std::uint32_t>(result_.boundaries().size()));
    result_.mutable_boundaries().push_back({
        id,
        kind,
        std::move(name),
        paths_.intern(path),
        instance,
        object,
        port,
        process,
        conversion,
        native_handle,
        boundary_source});
  }

  CheckedProject& checked_;
  semantic::Model& model_;
  const elaboration::ElaboratedDesign& elaborated_;
  const RuntimePathViews& runtime_paths_;
  semantic::HierarchyPathTable::Builder paths_;
  UnnamedScopeDeclarations unnamed_scopes_;
  di::DesignIr result_;
  std::size_t hdl_specialization_count_{};
  std::set<std::string, std::less<>> instance_path_texts_;
  std::vector<std::optional<di::HierarchyScopeId>> scope_of_occurrence_;
  // Each scope's path while the design IR is built: its occurrence's path,
  // owned by the elaborated design. The design IR stores none
  // (DesignIr::scope_path).
  std::vector<std::string_view> scope_paths_;
  // Built after all instance occurrences are appended and kept read-only
  // while objects and aliases are projected.
  std::map<semantic::HierarchyPathId, InstancePathPositions>
      instance_path_positions_;
  std::map<std::uint64_t, di::SpecializationId>
      systemc_specialization_by_handle_;
  // The semantic declaration inventory is immutable during this build pass;
  // try_emplace preserves the first exact scope/name match.
  std::map<semantic::ScopeId,
      std::map<std::string, semantic::DeclarationId, std::less<>>>
      declaration_by_scope_and_name_;
  // Preserve the original VHDL-first search order and first duplicate while
  // indexing repeated declaration-direction lookups.
  std::map<semantic::DeclarationId, std::optional<di::Direction>>
      vhdl_declaration_directions_;
  std::map<semantic::DeclarationId, di::Direction>
      systemverilog_declaration_directions_;
  // Built once from the immutable elaborated-object inventory; try_emplace
  // preserves the first exact (native handle, name) match used by find_if.
  std::map<std::pair<std::uint64_t, std::string>,
      const elaboration::SystemCNamedObjectInfo*>
      systemc_named_object_by_handle_and_name_;
  std::map<runtime::simir::SignalId, di::ObjectId>
      signal_object_by_runtime_;
  std::map<runtime::simir::StringObjectId, di::ObjectId>
      string_object_by_runtime_;
  std::map<runtime::simir::ContainerObjectId, di::ObjectId>
      container_object_by_runtime_;
  std::map<semantic::HierarchyPathId, di::ObjectId> object_by_path_;
  std::map<semantic::HierarchyPathId, semantic::PortId> port_by_path_;
  std::map<runtime::simir::ProcessId, di::ProcessOccurrenceId>
      process_by_runtime_;
  // BD2 E1 R2 (W5): lookup maps over inventories this pass does not change.
  // The callable declarations of each unit, in table order.
  std::unordered_map<std::uint32_t, std::vector<semantic::DeclarationId>>
      callables_by_unit_;
  // find_unit's fallbacks: unit positions by (language, library, name),
  // by (language, library, secondary name) and the first by (language,
  // source file); built on first use.
  mutable bool unit_name_indexes_built_ { };
  mutable std::unordered_map<std::string, std::vector<std::size_t>>
      unit_positions_by_name_;
  mutable std::unordered_map<std::string, std::vector<std::size_t>>
      unit_positions_by_secondary_name_;
  mutable std::unordered_map<std::string, std::size_t>
      unit_position_by_source_file_;
  // The first value of (name, source) and of (scope, name), whether a value
  // of (scope, name, source) exists, and the declarations of (name, source)
  // in table order.
  std::map<std::pair<std::string_view, std::uint32_t>, semantic::ValueId>
      value_by_name_source_;
  std::map<std::pair<std::uint32_t, std::string_view>, semantic::ValueId>
      value_by_scope_name_;
  std::set<std::tuple<std::uint32_t, std::string_view, std::uint32_t>>
      value_scope_name_source_;
  std::map<std::pair<std::string_view, std::uint32_t>, std::vector<std::size_t>>
      declarations_by_name_source_;
  // The HIR units by id (the first of each id), built on first use.
  mutable bool hir_units_by_id_built_ { };
  mutable std::unordered_map<std::uint32_t, const semantic::vhdl::Unit*>
      vhdl_units_by_id_;
  mutable std::unordered_map<std::uint32_t, const semantic::sv::Unit*>
      systemverilog_units_by_id_;
  mutable std::unordered_map<std::size_t, SpecializationProcessIndex>
      specialization_process_indexes_;
  // The first specialization of each runtime process, and the first
  // SystemC object of each runtime process, built on first use.
  mutable bool process_owner_index_built_ { };
  mutable std::unordered_map<runtime::simir::ProcessId, std::size_t>
      specialization_of_process_;
  mutable std::unordered_map<runtime::simir::ProcessId, std::size_t>
      systemc_object_of_process_;
};

/// One `design-ir` record, built by streaming and written when it goes out of
/// scope. Only used where trace_projection is set.
class ProjectionTraceLine {
public:
  template <typename T>
  ProjectionTraceLine& operator<<(const T& value) {
    text_ << value;
    return *this;
  }
  ~ProjectionTraceLine() {
    auto text = text_.str();
    while (!text.empty() && text.back() == '\n') {
      text.pop_back();
    }
    support::trace(support::TraceChannel::design_ir, text);
  }

private:
  std::ostringstream text_;
};

} // namespace

RuntimePathViews make_runtime_path_views(
    const elaboration::ElaboratedDesign& elaborated)
{
    return {
        elaborated.signal_paths(),
        elaborated.string_paths(),
        elaborated.container_paths(),
    };
}

semantic::design::DesignIr build_design_ir(
    CheckedProject& checked,
    const elaboration::ElaboratedDesign& elaborated,
    const RuntimePathViews& runtime_paths) {
  auto design = DesignIrBuilder{checked, elaborated, runtime_paths}.build();
  // What a run asks of the VHDL HIR on every start, so a simulation from the
  // artifact decodes the HIR only on demand (REPLAN C2). The PSL test is the
  // one VhdlPslExecution applies to find its sampling processes.
  const auto& hir = checked.vhdl_hir;
  auto& facts = design.mutable_vhdl_run_facts();
  facts.recorded = 1U;
  facts.foreign_subprograms = std::ranges::any_of(hir.declarations(),
      [](const auto& declaration) {
        return declaration.callable && declaration.callable->foreign;
      }) ? 1U : 0U;
  facts.psl_sampling = std::ranges::any_of(hir.processes(),
      [&](const auto& process) {
        if (!process.synthesized || process.statements.size() != 1U) {
          return false;
        }
        const auto* statement = hir.find_statement(process.statements.front());
        return statement != nullptr && statement->psl_sample.has_value();
      }) ? 1U : 0U;
  return design;
}

UnnamedScopeDeclarations::UnnamedScopeDeclarations(
    const semantic::sv::Hir& hir, const semantic::Model& model)
    : hir_ { &hir }, model_ { &model }
{
    for (const auto& statement : hir.statements()) {
        if (!statement.label.empty() || !statement.nested_scope
            || statement.generated_role
                != support::GeneratedStatementRole::none) {
            continue;
        }
        // An unnamed block that declares items, and the implicit block of an
        // unlabeled foreach loop or for loop that declares its variables
        // (9.3.5, 12.7.1, 12.7.3), are unnamed scopes.
        const bool block
            = (statement.kind == semantic::sv::StatementKind::block
                  || statement.kind == semantic::sv::StatementKind::fork)
            && !statement.declarations.empty();
        const bool loop = statement.foreach_collection.has_value()
            || (statement.kind == semantic::sv::StatementKind::loop
                && statement.loop_variable_declared
                && !statement.loop_repeat && !statement.loop_post_test);
        if (block || loop) {
            scopes_.insert(statement.nested_scope->value());
        }
    }
    for (const auto& process : hir.processes()) {
        if (process.body_block && !process.declarations.empty()) {
            scopes_.insert(process.scope.value());
        }
    }
}

bool UnnamedScopeDeclarations::contains(
    const std::optional<semantic::DeclarationId> declared) const
{
    if (scopes_.empty() || !declared) {
        return false;
    }
    const auto* const declaration
        = hir_->find_declaration(*declared);
    if (declaration == nullptr) {
        return false;
    }
    const auto& scopes = model_->scopes();
    std::optional<semantic::ScopeId> scope { declaration->scope };
    for (std::size_t depth = 0U; scope && scope->valid()
         && scope->value() < scopes.size() && depth < scopes.size();
         ++depth) {
        if (scopes_.contains(scope->value())) {
            return true;
        }
        scope = scopes[scope->value()].parent;
    }
    return false;
}

bool design_object_is_signal_bearing(
    const semantic::design::Object& object) noexcept {
  using Kind = semantic::design::ObjectKind;
  if (object.kind == Kind::signal) {
    return true;
  }
  return object.width != 0
      && (object.kind == Kind::systemc_port
          || object.kind == Kind::systemc_event
          || object.kind == Kind::systemc_signal
          || object.kind == Kind::systemc_export);
}

bool valid_runtime_projection(
    const semantic::design::DesignIr& design,
    const elaboration::ElaboratedDesign& runtime,
    const RuntimePathViews& runtime_paths) {
  const auto runtime_process_count = runtime.process_count();
  const auto runtime_process = [&](const std::size_t index) {
    return elaboration::detail::ElaboratedDesignProcessAccess::process_view(
        runtime, index);
  };
  using ObjectKind = semantic::design::ObjectKind;
  using BoundaryKind = semantic::design::BoundaryKind;
  const bool trace_projection
      = support::trace_enabled(support::TraceChannel::design_ir);
  const auto reject = [&](const std::string_view reason) {
    if (trace_projection) {
      ProjectionTraceLine {} << "reject reason=" << reason << '\n';
    }
    return false;
  };
  const bool roots_equal = std::ranges::equal(
      design.roots(), runtime.roots(),
      [&design](const semantic::HierarchyPathId root,
          const std::string& runtime_root) {
        return design.path(root) == runtime_root;
      });
  const bool top_equal = design.top() == runtime.top();
  if (!design.valid() || !top_equal || !roots_equal) {
    if (trace_projection) {
      ProjectionTraceLine {} << "top_equal="
                << top_equal
                << " roots_equal="
                << roots_equal << '\n';
    }
    return reject("design-header");
  }
  const auto hdl_specialization_count = static_cast<std::size_t>(
      std::ranges::count_if(
          design.specializations(), [](const auto& specialization) {
            return specialization.language != semantic::Language::systemc;
          }));
  if (hdl_specialization_count != runtime.specializations().size()
      || design.processes().size() != runtime_process_count
      || design.conversions().size()
          != runtime.boundary_conversions().size()) {
    if (trace_projection) {
      ProjectionTraceLine {} << "hdl_specializations="
                << hdl_specialization_count
                << " runtime_specializations="
                << runtime.specializations().size()
                << " design_processes=" << design.processes().size()
                << " runtime_processes=" << runtime_process_count
                << " design_conversions=" << design.conversions().size()
                << " runtime_conversions="
                << runtime.boundary_conversions().size() << '\n';
    }
    return reject("top-level-counts");
  }
  for (const auto& specialization : runtime.specializations()) {
    if (specialization.id >= design.specializations().size()) {
      if (trace_projection) {
        ProjectionTraceLine {} << "specialization_id="
                  << specialization.id
                  << " design_count=" << design.specializations().size()
                  << '\n';
      }
      return reject("specialization-id");
    }
    const auto& projected = design.specializations()[specialization.id];
    const auto projected_instance_path
        = design.path(design.instances()[projected.instance.value()].path);
    if (projected.language == semantic::Language::systemc
        || projected_instance_path != specialization.instance) {
      if (trace_projection) {
        ProjectionTraceLine {} << "specialization_id="
                  << specialization.id
                  << " projected_language_systemc="
                  << (projected.language == semantic::Language::systemc)
                  << " projected_instance_path="
                  << projected_instance_path
                  << " runtime_instance_path=" << specialization.instance
                  << '\n';
      }
      return reject("specialization-path");
    }
  }
  std::vector<std::size_t> signal_matches(runtime.signals().size());
  using RuntimePath = std::pair<std::string_view, std::uint64_t>;
  std::vector<RuntimePath> projected_signal_paths;
  std::vector<RuntimePath> projected_container_paths;
  projected_signal_paths.reserve(design.objects().size());
  projected_container_paths.reserve(design.objects().size());
  for (const auto& object : design.objects()) {
    if (object.kind == ObjectKind::signal && !object.parent_object
        && object.runtime_index < runtime.signals().size()
        && object.width
            == runtime.signals()[object.runtime_index].width) {
      ++signal_matches[object.runtime_index];
    }
    if (design_object_is_signal_bearing(object)) {
      projected_signal_paths.emplace_back(
          design.path(object.path), object.runtime_index);
    }
    if (object.kind == ObjectKind::container) {
      projected_container_paths.emplace_back(
          design.path(object.path), object.runtime_index);
    }
  }
  if (std::ranges::any_of(
          signal_matches,
          [](const auto matches) { return matches != 1; })) {
    if (trace_projection) {
      for (std::size_t index = 0; index < signal_matches.size(); ++index) {
        if (signal_matches[index] != 1) {
          ProjectionTraceLine {} << "signal_index=" << index
                    << " top_level_matches=" << signal_matches[index]
                    << " runtime_width=" << runtime.signals()[index].width
                    << '\n';
        }
      }
    }
    return reject("signal-ownership");
  }
  std::ranges::sort(projected_signal_paths);
  std::ranges::sort(projected_container_paths);
  for (const auto& [path, signal] : runtime_paths.signal_paths) {
    if (!std::ranges::binary_search(
            projected_signal_paths,
            RuntimePath { path, signal })) {
      if (trace_projection) {
        ProjectionTraceLine {} << "signal_path_missing path=" << path
                  << " runtime_index=" << signal << '\n';
      }
      return reject("signal-path");
    }
  }
  for (const auto& [path, object] : runtime_paths.container_paths) {
    if (!std::ranges::binary_search(
            projected_container_paths,
            RuntimePath { path, object })) {
      if (trace_projection) {
        ProjectionTraceLine {} << "container_path_missing path=" << path
                  << " runtime_index=" << object << '\n';
      }
      return reject("container-path");
    }
  }
  std::vector<const semantic::design::ProcessOccurrence*>
      projected_processes(runtime_process_count, nullptr);
  std::vector<std::size_t> process_matches(runtime_process_count);
  for (const auto& process : design.processes()) {
    if (process.runtime_index >= runtime_process_count) {
      continue;
    }
    projected_processes[process.runtime_index] = &process;
    ++process_matches[process.runtime_index];
  }
  std::vector<bool> process_has_driver(design.processes().size());
  std::vector<bool> process_has_transaction(design.processes().size());
  for (const auto& driver : design.drivers()) {
    if (driver.process.value() < process_has_driver.size()) {
      process_has_driver[driver.process.value()] = true;
    }
  }
  for (const auto& transaction : design.transactions()) {
    if (transaction.process.value() < process_has_transaction.size()) {
      process_has_transaction[transaction.process.value()] = true;
    }
  }
  for (std::size_t index = 0; index < runtime_process_count; ++index) {
    const auto* projected = projected_processes[index];
    const auto runtime_program = runtime_process(index);
    if (projected == nullptr || process_matches[index] != 1
        || !runtime_program.valid()
        || projected->name != runtime_program.name()
        || projected->initialize != runtime_program.initialize()
        || projected->observed != runtime_program.observed()
        || projected->reactive != runtime_program.reactive()
        || projected->final != runtime_program.final()) {
      if (trace_projection) {
        ProjectionTraceLine line;
        line << "process_index=" << index
             << " projected=" << (projected != nullptr)
             << " matches=" << process_matches[index];
        if (projected != nullptr) {
          line << " projected_name=" << projected->name;
        }
        if (runtime_program.valid()) {
          line << " runtime_name=" << runtime_program.name();
        }
      }
      return reject("process-identity");
    }
    if (runtime_program.switch_bidirectional()
        && (!projected->drivers.empty()
            || !projected->transactions.empty()
            || (projected->id.value() < process_has_driver.size()
                && process_has_driver[projected->id.value()])
                || (projected->id.value() < process_has_transaction.size()
                    && process_has_transaction[projected->id.value()]))) {
      if (trace_projection) {
        ProjectionTraceLine {} << "switch_bidirectional_process="
                  << index << " drivers=" << projected->drivers.size()
                  << " transactions=" << projected->transactions.size()
                  << '\n';
      }
      return reject("bidirectional-driver");
    }
  }
  const auto systemc_specialization_count = static_cast<std::size_t>(
      std::ranges::count_if(
          design.specializations(), [](const auto& specialization) {
            return specialization.language == semantic::Language::systemc;
          }));
  if (systemc_specialization_count != runtime.systemc_instances().size()) {
    if (trace_projection) {
      ProjectionTraceLine {} << "systemc_specializations="
                << systemc_specialization_count
                << " runtime_systemc_instances="
                << runtime.systemc_instances().size() << '\n';
    }
    return reject("systemc-specialization-count");
  }
  // BD2 E1 R2: the boundary paths, (path, runtime process) pairs of process
  // boundaries and (kind, path) pairs of objects, once.
  std::set<std::string_view> instance_boundary_paths;
  std::set<std::pair<std::string_view, std::uint64_t>> process_boundaries;
  for (const auto& boundary : design.boundaries()) {
    if (boundary.kind == BoundaryKind::systemc_instance) {
      instance_boundary_paths.insert(design.path(boundary.path));
    }
    if (boundary.kind == BoundaryKind::systemc_process && boundary.process) {
      process_boundaries.emplace(design.path(boundary.path),
          design.processes()[boundary.process->value()].runtime_index);
    }
  }
  std::set<std::pair<ObjectKind, std::string_view>> object_paths;
  for (const auto& object : design.objects()) {
    object_paths.emplace(object.kind, design.path(object.path));
  }
  for (const auto& instance : runtime.systemc_instances()) {
    if (!instance_boundary_paths.contains(instance.instance)) {
      if (trace_projection) {
        ProjectionTraceLine {} << "systemc_instance_boundary_missing path="
                  << instance.instance << '\n';
      }
      return reject("systemc-instance-boundary");
    }
  }
  for (const auto& input : runtime.systemc_objects()) {
    if (input.kind == elaboration::SystemCNamedObjectKind::process) {
      if (!input.process
          || !process_boundaries.contains(
              std::pair<std::string_view, std::uint64_t> { input.name,
                  *input.process })) {
        if (trace_projection) {
          ProjectionTraceLine {} << "systemc_process_boundary_missing name="
                    << input.name << " runtime_process=" << *input.process
                    << '\n';
        }
        return reject("systemc-process-boundary");
      }
      continue;
    }
    const auto expected = [&] {
      switch (input.kind) {
        case elaboration::SystemCNamedObjectKind::module:
        case elaboration::SystemCNamedObjectKind::foreign_child:
          return ObjectKind::systemc_module;
        case elaboration::SystemCNamedObjectKind::port:
          return ObjectKind::systemc_port;
        case elaboration::SystemCNamedObjectKind::event:
          return ObjectKind::systemc_event;
        case elaboration::SystemCNamedObjectKind::primitive_channel:
          return ObjectKind::systemc_channel;
        case elaboration::SystemCNamedObjectKind::signal:
          return ObjectKind::systemc_signal;
        case elaboration::SystemCNamedObjectKind::export_object:
          return ObjectKind::systemc_export;
        case elaboration::SystemCNamedObjectKind::process:
          break;
      }
      return ObjectKind::systemc_module;
    }();
    if (!object_paths.contains(
            std::pair<ObjectKind, std::string_view> { expected, input.name })) {
      if (trace_projection) {
        ProjectionTraceLine {} << "systemc_object_missing name="
                  << input.name << " expected_kind="
                  << static_cast<int>(expected) << '\n';
      }
      return reject("systemc-object");
    }
  }
  return true;
}

bool valid_runtime_projection(
    const semantic::design::DesignIr& design,
    const elaboration::ElaboratedDesign& runtime) {
  const auto runtime_paths = make_runtime_path_views(runtime);
  return valid_runtime_projection(design, runtime, runtime_paths);
}

} // namespace fsim::app::application_detail
