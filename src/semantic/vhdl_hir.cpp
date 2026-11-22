// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <boost/pfr/core.hpp>

#include <algorithm>
#include <cctype>
#include <concepts>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <string>
#include <type_traits>

namespace fsim::semantic::vhdl {

bool operator_designator(std::string_view name)
{
    if (name.size() >= 2U && name.front() == '"' && name.back() == '"') {
        name = name.substr(1U, name.size() - 2U);
    }
    if (name.empty()) {
        return false;
    }
    static constexpr std::string_view word_operators[] {
        "and", "or", "nand", "nor", "xor", "xnor", "not", "abs", "mod",
        "rem", "sll", "srl", "sla", "sra", "rol", "ror",
    };
    return std::ranges::none_of(name, [](const char c) {
               return std::isalnum(static_cast<unsigned char>(c)) != 0
                   || c == '_';
           })
        || std::ranges::any_of(word_operators,
            [&](const std::string_view word) {
                return support::equal_ignoring_ascii_case(name, word);
            });
}

namespace {

// The last component of a (possibly selected) type mark, as written.
std::string_view last_name_component(const std::string_view spelling)
{
    const auto dot = spelling.rfind('.');
    return dot == std::string_view::npos ? spelling
                                         : spelling.substr(dot + 1U);
}

void widen_integer_subtype(SubtypeIndication& subtype)
{
    // Only INTEGER-family subtypes carry a 32-bit integer storage width.
    if (subtype.integer_storage_width != 32U) {
        return;
    }
    subtype.integer_storage_width = 64U;
    if (subtype.executable_width && *subtype.executable_width == 32U) {
        subtype.executable_width = 64U;
    }
    // INTEGER, NATURAL and POSITIVE carry their predefined range as a
    // literal constraint; it follows the width. Any other bound is the
    // user's and stays.
    if (subtype.constraints.size() != 1U) {
        return;
    }
    auto& range = subtype.constraints.front();
    if (range.kind != RangeKind::integer || !range.left || !range.right
        || range.left_expression || range.right_expression
        || range.descending || range.null
        || *range.right != std::numeric_limits<std::int32_t>::max()) {
        return;
    }
    const auto mark = last_name_component(subtype.type_mark.spelling);
    const auto low = support::equal_ignoring_ascii_case(mark, "integer")
        ? std::optional<std::int64_t> {
              std::numeric_limits<std::int32_t>::min() }
        : support::equal_ignoring_ascii_case(mark, "natural")
        ? std::optional<std::int64_t> { 0 }
        : support::equal_ignoring_ascii_case(mark, "positive")
        ? std::optional<std::int64_t> { 1 }
        : std::nullopt;
    if (!low || *range.left != *low) {
        return;
    }
    if (support::equal_ignoring_ascii_case(mark, "integer")) {
        range.left = std::numeric_limits<std::int64_t>::min();
    }
    range.right = std::numeric_limits<std::int64_t>::max();
}

void widen_integer_subtype(std::optional<SubtypeIndication>& subtype)
{
    if (subtype) {
        widen_integer_subtype(*subtype);
    }
}

void widen_mode_view_elements(std::vector<ModeViewElement>& elements)
{
    for (auto& element : elements) {
        widen_integer_subtype(element.subtype);
        widen_mode_view_elements(element.elements);
    }
}

void widen_associations(std::vector<Association>& associations)
{
    for (auto& association : associations) {
        widen_integer_subtype(association.type);
    }
}

} // namespace

void unify_mixed_standards(Hir& hir, const std::string_view newest_standard)
{
    // The predefined environment of the newest standard, from any unit
    // analyzed under it.
    const PredefinedEnvironment* newest_environment { };
    for (const auto& unit : hir.units()) {
        if (unit.standard == newest_standard
            && unit.standard_package_revision.empty()
            && !unit.predefined_environment.identity.empty()) {
            newest_environment = &unit.predefined_environment;
            break;
        }
    }
    if (newest_environment == nullptr) {
        for (const auto& unit : hir.units()) {
            if (unit.standard == newest_standard
                && !unit.predefined_environment.identity.empty()) {
                newest_environment = &unit.predefined_environment;
                break;
            }
        }
    }
    if (newest_environment != nullptr) {
        const auto environment = *newest_environment;
        for (auto& unit : hir.mutable_units()) {
            if (unit.standard_package_revision.empty()
                || unit.standard == newest_standard) {
                continue;
            }
            const auto working_library
                = unit.predefined_environment.working_library;
            unit.standard = std::string { newest_standard };
            unit.predefined_environment = environment;
            unit.predefined_environment.working_library = working_library;
        }
    }
    if (newest_standard != "2019") {
        return;
    }
    for (auto& declaration : hir.mutable_declarations()) {
        widen_integer_subtype(declaration.subtype);
        widen_integer_subtype(declaration.default_type);
        if (declaration.callable) {
            widen_integer_subtype(declaration.callable->return_type);
        }
        if (declaration.attribute) {
            widen_integer_subtype(declaration.attribute->subtype);
        }
        if (declaration.alias_signature) {
            for (auto& parameter : declaration.alias_signature->parameters) {
                widen_integer_subtype(parameter);
            }
            widen_integer_subtype(declaration.alias_signature->result);
        }
        if (declaration.package) {
            widen_associations(declaration.package->generic_map);
        }
        if (declaration.mode_view) {
            widen_integer_subtype(declaration.mode_view->record_subtype);
            widen_mode_view_elements(declaration.mode_view->elements);
        }
        if (declaration.interface_view) {
            widen_mode_view_elements(declaration.interface_view->elements);
        }
    }
    for (auto& type : hir.mutable_types()) {
        widen_integer_subtype(type.base);
        widen_integer_subtype(type.element_subtype);
        widen_integer_subtype(type.designated_subtype);
        for (auto& element : type.record_elements) {
            widen_integer_subtype(element.subtype);
        }
    }
    for (auto& instance : hir.mutable_instances()) {
        widen_associations(instance.generic_map);
        widen_associations(instance.port_map);
    }
}

std::optional<ForeignDirectBinding> foreign_direct_binding(
    const std::string_view value, const bool architecture)
{
    // The fields are separated by SPACE or NBSP characters; in the object
    // library path a backslash escapes the next SPACE or backslash
    // (IEEE 1076-2019 20.2.4.3).
    std::vector<std::string> words;
    std::string word;
    bool open { };
    for (std::size_t index { }; index < value.size(); ++index) {
        const auto character = value[index];
        if (character == '\\' && index + 1U < value.size()
            && (value[index + 1U] == ' ' || value[index + 1U] == '\\')) {
            word.push_back(value[++index]);
            open = true;
        } else if (character == ' ' || character == '\xa0') {
            if (open) {
                words.push_back(std::move(word));
                word.clear();
                open = false;
            }
        } else {
            word.push_back(character);
            open = true;
        }
    }
    if (open) {
        words.push_back(std::move(word));
    }
    // VHPIDIRECT and null are case sensitive.
    if (words.empty() || words.front() != "VHPIDIRECT"
        || words.size() != (architecture ? 4U : 3U)) {
        return std::nullopt;
    }
    ForeignDirectBinding binding;
    binding.library = std::move(words[1]);
    if (architecture) {
        if (words[2] != "null") {
            binding.elaboration = std::move(words[2]);
        }
        binding.execution = std::move(words[3]);
    } else {
        binding.execution = std::move(words[2]);
    }
    return binding;
}

std::optional<ForeignArchitectureBinding> foreign_architecture_binding(
    const Hir& hir, const Unit& architecture)
{
    if (architecture.kind != UnitKind::architecture) {
        return std::nullopt;
    }
    // The attribute is specified in the architecture's own declarative part
    // (IEEE 1076-2019 7.2), naming the architecture or `all`.
    for (const auto id : architecture.declarations) {
        const auto* const candidate = hir.find_declaration(id);
        if (candidate == nullptr
            || candidate->form != DeclarationForm::attribute_specification
            || !candidate->attribute || !candidate->attribute->value
            || !support::equal_ignoring_ascii_case(candidate->name, "foreign")
            || candidate->attribute->entity_class_kind
                != support::VhdlEntityClass::architecture
            || (candidate->attribute->name_list
                    != support::VhdlEntityNameList::all
                && std::ranges::none_of(candidate->attribute->entity_names,
                    [&](const Name& name) {
                        return support::equal_ignoring_ascii_case(
                            name.spelling, architecture.name);
                    }))) {
            continue;
        }
        const auto* const value
            = hir.find_expression(*candidate->attribute->value);
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop.
            const auto& old_expressions = hir.expressions();
            const auto old_value = std::ranges::find(
                old_expressions, *candidate->attribute->value, &Expression::id);
            const auto* const old_found
                = old_value == old_expressions.end() ? nullptr : &*old_value;
            if (old_found != value) {
                semantic::detail::lookup_shadow_mismatch(
                    "vhdl_hir.cpp:foreign_architecture_binding: "
                    "expression by id");
            }
        }
        if (value == nullptr || !value->decoded_string) {
            return std::nullopt;
        }
        const auto& text = *value->decoded_string;
        if (const auto direct = foreign_direct_binding(text, true)) {
            return ForeignArchitectureBinding { text, true, direct->library,
                architecture.name, direct->elaboration, direct->execution };
        }
        // Identifiers separated by one or more SPACE or NBSP characters,
        // with leading and trailing ones ignored (20.2.4.1).
        std::vector<std::string> words;
        std::string word;
        for (const auto character : text) {
            if (character == ' ' || character == '\xa0') {
                if (!word.empty()) {
                    words.push_back(std::move(word));
                    word.clear();
                }
            } else {
                word.push_back(character);
            }
        }
        if (!word.empty()) {
            words.push_back(std::move(word));
        }
        // The reserved words are case sensitive (20.2.4.2).
        if (words.size() == 3U && words.front() == "VHPI") {
            return ForeignArchitectureBinding { text, false, words[1],
                words[2], { }, { } };
        }
        return std::nullopt;
    }
    return std::nullopt;
}

SubtypeIndication constrained_element_subtype(
    const SubtypeIndication& owner,
    const std::string_view step,
    SubtypeIndication element)
{
    const auto same_step = [&](const std::string& candidate) {
        return support::equal_ignoring_ascii_case(candidate, step);
    };
    for (const auto& constraint : owner.element_constraints) {
        if (constraint.path.empty() || !same_step(constraint.path.front())) {
            continue;
        }
        if (constraint.path.size() == 1U) {
            std::erase_if(element.constraints,
                [](const RangeConstraint& range) {
                    return range.kind == RangeKind::array_index;
                });
            element.constraints.insert(element.constraints.begin(),
                constraint.constraints.begin(),
                constraint.constraints.end());
            element.unconstrained = false;
            element.executable_width.reset();
            continue;
        }
        ElementConstraint nested;
        nested.path.assign(
            std::next(constraint.path.begin()), constraint.path.end());
        nested.constraints = constraint.constraints;
        element.element_constraints.push_back(std::move(nested));
        element.executable_width.reset();
    }
    return element;
}

void Hir::note_mutation(const HirTable table) noexcept
{
    table_revisions_[static_cast<std::size_t>(table)] = ++revision_;
}

const std::vector<Unit>& Hir::units() const noexcept { return units_; }
const std::vector<Declaration>& Hir::declarations() const noexcept {
    return declarations_;
}
const std::vector<TypeDefinition>& Hir::types() const noexcept { return types_; }

const Declaration* Hir::find_declaration(const DeclarationId id) const noexcept
{
    return declaration_ids_.find(declarations_, id, structure_generation_);
}

const TypeDefinition* Hir::find_type(const TypeId id) const noexcept
{
    return type_ids_.find(types_, id, structure_generation_);
}

const Expression* Hir::find_expression(const ExpressionId id) const noexcept
{
    return expression_ids_.find(expressions_, id, structure_generation_);
}

const Statement* Hir::find_statement(const StatementId id) const noexcept
{
    return statement_ids_.find(statements_, id, structure_generation_);
}

const Process* Hir::find_process(const ProcessId id) const noexcept
{
    return process_ids_.find(processes_, id, structure_generation_);
}

const Instance* Hir::find_instance(const InstanceId id) const noexcept
{
    return instance_ids_.find(instances_, id, structure_generation_);
}
const std::vector<OverloadSet>& Hir::overload_sets() const noexcept {
    return overload_sets_;
}
const std::vector<Expression>& Hir::expressions() const noexcept {
    return expressions_;
}
const std::vector<Statement>& Hir::statements() const noexcept {
    return statements_;
}
const std::vector<Process>& Hir::processes() const noexcept {
    return processes_;
}
const std::vector<Instance>& Hir::instances() const noexcept {
    return instances_;
}

std::vector<Unit>& Hir::mutable_units() noexcept {
    note_mutation(HirTable::units);
    return units_;
}
std::vector<Declaration>& Hir::mutable_declarations() noexcept {
    note_mutation(HirTable::declarations);
    return declarations_;
}
std::vector<TypeDefinition>& Hir::mutable_types() noexcept {
    note_mutation(HirTable::types);
    return types_;
}
std::vector<OverloadSet>& Hir::mutable_overload_sets() noexcept {
    note_mutation(HirTable::overload_sets);
    return overload_sets_;
}
std::vector<Expression>& Hir::mutable_expressions() noexcept {
    note_mutation(HirTable::expressions);
    return expressions_;
}
std::vector<Statement>& Hir::mutable_statements() noexcept {
    note_mutation(HirTable::statements);
    return statements_;
}
std::vector<Process>& Hir::mutable_processes() noexcept {
    note_mutation(HirTable::processes);
    return processes_;
}
std::vector<Instance>& Hir::mutable_instances() noexcept {
    note_mutation(HirTable::instances);
    return instances_;
}

namespace {

bool valid_instance_ids(
    const Model& semantics, const std::span<const Instance> instances)
{
    std::set<std::uint32_t> identities;
    return std::ranges::all_of(instances, [&](const Instance& instance) {
        return instance.id.valid()
            && instance.id.value() < semantics.instances().size()
            && identities.insert(instance.id.value()).second;
    });
}

} // namespace

bool top_level_hir_collections_well_formed(
    const Model& semantics, const TopLevelHirView view)
{
    if (!valid_instance_ids(semantics, view.instances)) {
        return false;
    }

    std::map<std::uint32_t, const Declaration*> declarations;
    for (const auto& declaration : view.declarations) {
        if (!declaration.id.valid()
            || declaration.id.value() >= semantics.declarations().size()
            || !declarations.emplace(
                    declaration.id.value(), &declaration).second) {
            return false;
        }
    }

    std::set<std::pair<std::uint32_t, std::string>> identities;
    std::set<std::uint32_t> members;
    for (const auto& overload : view.overload_sets) {
        if (!overload.scope.valid()
            || overload.scope.value() >= semantics.scopes().size()
            || overload.canonical_name.empty()
            || support::canonical_vhdl_spelling(overload.canonical_name)
                != overload.canonical_name
            || overload.declarations.empty()
            || !identities.emplace(
                    overload.scope.value(), overload.canonical_name).second) {
            return false;
        }
        std::set<std::uint32_t> local_members;
        for (const auto member : overload.declarations) {
            const auto declaration = member.valid()
                ? declarations.find(member.value())
                : declarations.end();
            if (declaration == declarations.end()
                || declaration->second->scope != overload.scope
                || support::canonical_vhdl_spelling(declaration->second->name)
                    != overload.canonical_name
                || !local_members.insert(member.value()).second
                || !members.insert(member.value()).second) {
                return false;
            }
        }
    }
    return true;
}


namespace {

// Sets the symbol of every Name reachable from `value`.
template <typename Value>
void intern_names_in(Value& value)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<Type, Name>) {
        if (!value.symbol.valid() && !value.text().empty()) {
            value.symbol = support::vhdl_symbol(value.text());
        }
    } else if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>
        || std::same_as<Type, support::SymbolId>) {
        return;
    } else if constexpr (requires {
        typename Type::element_type;
        value.get();
    }) {
        // A shared pointee may be const and shared with other holders:
        // intern a private copy.
        if (value) {
            auto copy = std::make_shared<
                std::remove_const_t<typename Type::element_type>>(*value);
            intern_names_in(*copy);
            value = std::move(copy);
        }
    } else if constexpr (std::ranges::range<Type>) {
        for (auto& item : value) {
            intern_names_in(item);
        }
    } else if constexpr (requires {
        value.has_value();
        *value;
    }) {
        if (value.has_value()) {
            intern_names_in(*value);
        }
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(
            value, [](auto& field) { intern_names_in(field); });
        if constexpr (std::same_as<Type, Expression>) {
            if (value.argument_symbols.size() != value.argument_names.size()) {
                value.argument_symbols.clear();
                value.argument_symbols.reserve(value.argument_names.size());
                for (const auto& name : value.argument_names) {
                    value.argument_symbols.push_back(name.empty()
                            ? support::SymbolId { }
                            : support::vhdl_symbol(name));
                }
            }
        }
    }
}

} // namespace

void intern_names(Hir& hir)
{
    intern_names_in(hir.mutable_units());
    intern_names_in(hir.mutable_declarations());
    intern_names_in(hir.mutable_types());
    intern_names_in(hir.mutable_overload_sets());
    intern_names_in(hir.mutable_expressions());
    intern_names_in(hir.mutable_statements());
    intern_names_in(hir.mutable_processes());
    intern_names_in(hir.mutable_instances());
}

} // namespace fsim::semantic::vhdl
