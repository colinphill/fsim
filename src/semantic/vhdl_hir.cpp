// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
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
#include <stdexcept>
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

// The STD.STANDARD type or subtype (IEEE 1076-2019 16.3) a subtype
// indication's mark denotes: the row name analysis stored on the written
// mark (12.3, 12.4), else the provided type the resolution pass stamped;
// none for any other mark. Never the mark's spelling (gate BD2 K3).
support::StandardDeclaration mark_standard(const SubtypeIndication& subtype)
{
    if (subtype.written_type_mark
        && subtype.written_type_mark->standard
            != support::StandardDeclaration::none) {
        return subtype.written_type_mark->standard;
    }
    return standard_declaration_of(subtype.provided_type)
        .value_or(support::StandardDeclaration::none);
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
    using SD = support::StandardDeclaration;
    const auto mark = mark_standard(subtype);
    const auto low = mark == SD::integer
        ? std::optional<std::int64_t> {
              std::numeric_limits<std::int32_t>::min() }
        : mark == SD::natural
        ? std::optional<std::int64_t> { 0 }
        : mark == SD::positive
        ? std::optional<std::int64_t> { 1 }
        : std::nullopt;
    if (!low || *range.left != *low) {
        return;
    }
    if (mark == SD::integer) {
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
    // Every unit keeps its own edition's compiler packages (owner 11-23);
    // with a VHDL-2019 unit linked, INTEGER is stored in 64 bits for all
    // (IEEE 1076-2019 5.2.3.1): an older edition's INTEGER is its range
    // within the 2019 INTEGER.
    if (newest_standard != "2019") {
        return;
    }
    for (auto& declaration : hir.mutable_declarations()) {
        widen_integer_subtype(declaration.subtype);
        if (declaration.default_type) {
            widen_integer_subtype(*declaration.default_type);
        }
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
    const Unit& architecture)
{
    // The value of the FOREIGN attribute an attribute specification in the
    // architecture's own declarative part decorates it with (IEEE 1076-2019
    // 7.2, 20.2.4), as typing decided at analysis.
    if (architecture.kind != UnitKind::architecture || !architecture.foreign_value) {
        return std::nullopt;
    }
    const auto& text = *architecture.foreign_value;
    if (const auto direct = foreign_direct_binding(text, true)) {
        return ForeignArchitectureBinding { text, true, direct->library,
            architecture.name, direct->elaboration, direct->execution };
    }
    // Identifiers separated by one or more SPACE or NBSP characters, with
    // leading and trailing ones ignored (20.2.4.1).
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
        return ForeignArchitectureBinding { text, false, words[1], words[2], { }, { } };
    }
    return std::nullopt;
}

std::string_view record_element_identifier(const RecordElement& element)
{
    // Every producer stores the identity (application_vhdl_hir_types);
    // an element without one could not be told from an array step "".
    if (!element.symbol.valid()) {
        throw std::logic_error { "VHDL HIR: record element '" + element.name
            + "' has no lexical identity" };
    }
    return support::SymbolTable::global().text(element.symbol);
}

bool step_names_element(const std::string_view step, const RecordElement& element)
{
    return !step.empty() && support::vhdl_symbol(step) == element.symbol;
}

bool same_element_step(const std::string_view left, const std::string_view right)
{
    if (left.empty() || right.empty()) {
        return left.empty() && right.empty();
    }
    return support::vhdl_symbol(left) == support::vhdl_symbol(right);
}

const std::vector<std::uint32_t>& stored_element_positions(
    const Name& name, const std::size_t suffixes, const char* const site)
{
    if (lookup_verify_enabled() && name.element_positions.size() < suffixes) {
        std::fprintf(stderr,
            "FSIM_VERIFY_LOOKUP_INDEXES: '%s': %zu element suffixes read, %zu "
            "positions stored\n",
            name.spelling.c_str(), suffixes, name.element_positions.size());
        lookup_mismatch(site);
    }
    return name.element_positions;
}

std::optional<std::uint32_t> RecordElementIndex::position(
    const TypeDefinition& record, const support::SymbolId element) const
{
    if (record.form != TypeForm::record || !element.valid()) {
        return std::nullopt;
    }
    auto [entry, inserted] = positions_.try_emplace(record.id.value());
    if (inserted) {
        entry->second.reserve(record.record_elements.size());
        for (std::uint32_t index { }; index < record.record_elements.size(); ++index) {
            entry->second.try_emplace(record.record_elements[index].symbol.index(), index);
        }
    }
    const auto found = entry->second.find(element.index());
    if (found == entry->second.end() || found->second >= record.record_elements.size()) {
        return std::nullopt;
    }
    return found->second;
}

const RecordElement* RecordElementIndex::find(
    const TypeDefinition& record, const support::SymbolId element) const
{
    const auto found = position(record, element);
    return found ? &record.record_elements[*found] : nullptr;
}

const RecordElement* RecordElementIndex::find(
    const TypeDefinition& record, const std::string_view step) const
{
    return step.empty() ? nullptr : find(record, support::vhdl_symbol(step));
}

SubtypeIndication constrained_element_subtype(
    const SubtypeIndication& owner,
    const RecordElement& element)
{
    return constrained_element_subtype(owner, record_element_identifier(element), element.subtype);
}

SubtypeIndication constrained_element_subtype(
    const SubtypeIndication& owner,
    const std::string_view step,
    SubtypeIndication element)
{
    const auto same_step = [&](const std::string& candidate) {
        return same_element_step(candidate, step);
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
    // (Indexed by id: each instance names a distinct semantic instance.)
    std::vector<std::uint8_t> seen(semantics.instances().size());
    return std::ranges::all_of(instances, [&](const Instance& instance) {
        return instance.id.valid()
            && instance.id.value() < seen.size()
            && std::exchange(seen[instance.id.value()], std::uint8_t { 1 }) == 0U;
    });
}

// Whether canonical_vhdl_spelling(spelling) == canonical, without building
// the canonical form (it keeps the length: basic identifier text folded to
// lower case, extended identifiers and character literals kept exactly).
bool canonical_spelling_is(
    const std::string_view spelling, const std::string_view canonical)
{
    if (spelling.size() != canonical.size()) {
        return false;
    }
    if (!spelling.empty() && spelling.front() == '\'') {
        return spelling == canonical;
    }
    bool in_extended_identifier { };
    for (std::size_t index { }; index < spelling.size(); ++index) {
        const char character = spelling[index];
        if (character == '\\') {
            if (canonical[index] != '\\') {
                return false;
            }
            if (in_extended_identifier && index + 1U < spelling.size()
                && spelling[index + 1U] == '\\') {
                ++index;
                if (canonical[index] != '\\') {
                    return false;
                }
                continue;
            }
            in_extended_identifier = !in_extended_identifier;
        } else if (canonical[index] != (in_extended_identifier
                       ? character : support::ascii_lower(character))) {
            return false;
        }
    }
    return true;
}

} // namespace

bool top_level_hir_collections_well_formed(
    const Model& semantics, const TopLevelHirView view)
{
    if (!valid_instance_ids(semantics, view.instances)) {
        return false;
    }

    // Every declaration names a distinct semantic declaration (indexed by
    // id, C4: the ordered maps and sets cost 15% of a UVVM compile).
    std::vector<const Declaration*> declarations(semantics.declarations().size());
    for (const auto& declaration : view.declarations) {
        if (!declaration.id.valid()
            || declaration.id.value() >= declarations.size()
            || std::exchange(declarations[declaration.id.value()], &declaration)
                != nullptr) {
            return false;
        }
    }

    // Each overload set: a distinct (scope, canonical name), its name in
    // canonical form, members declared in its scope under that name, and
    // no declaration in two sets or twice in one.
    std::vector<std::pair<std::uint32_t, std::string_view>> identities;
    identities.reserve(view.overload_sets.size());
    std::vector<std::uint8_t> members(declarations.size());
    for (const auto& overload : view.overload_sets) {
        if (!overload.scope.valid()
            || overload.scope.value() >= semantics.scopes().size()
            || overload.canonical_name.empty()
            || !canonical_spelling_is(overload.canonical_name, overload.canonical_name)
            || overload.declarations.empty()) {
            return false;
        }
        identities.emplace_back(overload.scope.value(), overload.canonical_name);
        for (const auto member : overload.declarations) {
            const Declaration* const declaration
                = member.valid() && member.value() < declarations.size()
                ? declarations[member.value()] : nullptr;
            if (declaration == nullptr
                || declaration->scope != overload.scope
                || !canonical_spelling_is(declaration->name, overload.canonical_name)
                || std::exchange(members[member.value()], std::uint8_t { 1 }) != 0U) {
                return false;
            }
        }
    }
    std::ranges::sort(identities);
    return std::ranges::adjacent_find(identities) == identities.end();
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
