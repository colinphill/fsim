// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/systemverilog_structure_image.hpp"
#include "fsim/semantic/systemverilog_type_descriptor.hpp"
#include "fsim/semantic/systemverilog_type_state.hpp"
#include "fsim/semantic/trace_location.hpp"
#include "fsim/support/index_distance.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/systemverilog_real_text.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <charconv>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <sstream>
#include <tuple>
#include <utility>

namespace fsim::semantic::sv {
namespace {

template <typename Id, typename Record>
const Record* record_for(const std::map<Id, const Record*>& records, Id id)
{
    const auto found = records.find(id);
    return found == records.end() ? nullptr : found->second;
}

// The HIR records of one kind by id: an id indexes its slot (O(1)); the
// first record emplaced for an id is kept; iteration is in id order.
template <typename Id, typename Record>
class IdTable {
public:
    void emplace(const Id id, const Record* const record)
    {
        const auto index = static_cast<std::size_t>(id.value());
        if (index >= records_.size()) {
            records_.resize(index + 1U, nullptr);
        }
        if (records_[index] == nullptr) {
            records_[index] = record;
        }
    }

    [[nodiscard]] const Record* find(const Id id) const noexcept
    {
        const auto index = static_cast<std::size_t>(id.value());
        return index < records_.size() ? records_[index] : nullptr;
    }

    [[nodiscard]] const std::vector<const Record*>& records() const noexcept
    {
        return records_;
    }

private:
    std::vector<const Record*> records_;
};

template <typename Id, typename Record>
const Record* record_for(const IdTable<Id, Record>& records, Id id)
{
    return records.find(id);
}

// Marks `index` as on the current walk's path (cycle detection); false
// when it already is.
bool enter_path(std::vector<std::uint8_t>& path, const std::uint32_t index)
{
    if (index >= path.size()) {
        path.resize(static_cast<std::size_t>(index) + 1U, 0U);
    }
    if (path[index] != 0U) {
        return false;
    }
    path[index] = 1U;
    return true;
}

std::string encoded(const std::string_view value)
{
    return std::to_string(value.size()) + ":" + std::string { value };
}

std::optional<std::int64_t> integer_literal(const std::string_view text)
{
    if (text.empty()) {
        return std::nullopt;
    }
    std::int64_t value { };
    const auto [end, error] = std::from_chars(
        text.data(), text.data() + text.size(), value, 10);
    if (error != std::errc { } || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

// The identity of a real value: its IEEE 754 binary64 bit pattern, so equal
// values are one specialization however they are spelled (IEEE 1800-2023
// 6.22.1, 8.25).
std::string real_canonical(const double value)
{
    char text[24];
    std::snprintf(text, sizeof text, "%016llx",
        static_cast<unsigned long long>(std::bit_cast<std::uint64_t>(value)));
    return std::string { "real:" } + text;
}

struct ValueBinding {
    std::string display;
    std::string canonical;
    std::optional<std::int64_t> integer;
    std::optional<bool> boolean;
    // A real value (IEEE 1800-2023 6.12, 6.20.2).
    std::optional<double> real;
    std::optional<ExpressionId> expression;
    // The bindings `expression` reads that only the evaluating
    // specialization provides: its parameters and localparams.
    std::vector<std::pair<DeclarationId, ExpressionId>> context;
};

struct TypeBinding {
    TypeReference type;
    std::string canonical;
};

struct Environment {
    std::map<DeclarationId, ValueBinding> values;
    // Actuals folded in the design element instance being lowered, by the
    // expression of the actual.
    std::map<ExpressionId, ValueBinding> instance_actuals;
    // Type actuals named through a type parameter of that instance
    // (ClassInstanceActual::type), by the expression of the actual.
    std::map<ExpressionId, TypeBinding> instance_types;
    std::map<TypeId, TypeBinding> types;
};

// The canonical identity of a type a class declares (a structure or union)
// selected through class specialization `specialization` (`X::t`, IEEE
// 1800-2023 8.25.1): each specialization declares a type of its own (8.25),
// so its identity names the specialization.
std::string class_scope_canonical(
    const std::string_view specialization, const std::string_view canonical)
{
    return "class-scope{" + encoded(specialization) + "}" + std::string {
        canonical };
}

struct ResolvedActual {
    std::optional<std::string> formal;
    ActualKind kind { ActualKind::expression };
    std::optional<ExpressionId> expression;
    std::optional<TypeReference> type;
    std::optional<ValueBinding> resolved_value;
    std::optional<TypeBinding> resolved_type;
    SourceSpanId source;
};

struct BoundParameters {
    Environment environment;
    std::vector<SpecializedClassParameter> parameters;
    std::string specialization_identity;
};

enum class RelationKind : std::uint8_t {
    base,
    extended_interface,
    implemented_interface,
};

class ClassSpecializer final {
public:
    ClassSpecializer(const Model& semantics, const Hir& hir)
        : semantics_(semantics)
        , hir_(hir)
    {
        for (const auto& declaration : hir_.classes()) {
            const auto identity = class_declaration_identity(declaration);
            for (const auto& parameter : declaration.parameters) {
                class_parameters_.insert(parameter.declaration);
                // `C#(5)::P` selects a formal as a member (8.25.1).
                class_member_identities_.insert(support::spelled(
                    class_identity_path(declaration).child(parameter.name)));
                if (parameter.type_parameter) {
                    type_parameter_names_.insert(parameter.name);
                }
            }
            for (const auto& property : declaration.properties) {
                class_member_identities_.insert(property.canonical_identity);
                property_identities_.insert(property.canonical_identity);
            }
            for (const auto& method : declaration.methods) {
                class_member_identities_.insert(method.canonical_identity);
                method_identities_.insert(method.canonical_identity);
            }
            for (const auto& property : declaration.properties) {
                if (property.parameter && property.initializer) {
                    parameter_properties_.emplace(
                        property.declaration, *property.initializer);
                }
            }
            classes_by_path_.emplace(
                class_declaration_path(declaration), &declaration);
            if (!classes_.emplace(identity, &declaration).second) {
                report(ClassSpecializationErrorKind::duplicate_declaration,
                    identity, declaration.source,
                    "duplicate compiled class declaration '" + identity + "'");
            }
        }
        // The first class (in identity order) declaring each constraint.
        for (const auto& [class_identity, declaration] : classes_) {
            (void)class_identity;
            for (const auto& constraint : declaration->constraints) {
                constraints_by_identity_.emplace(
                    std::string_view { constraint.canonical_identity },
                    &constraint);
            }
        }
        // Classes by name and by every suffix of the identity's
        // identifiers, the whole identity included, in identity order (BD2
        // E1 R1b; gate BE R5: never a split identity; classes_ is fixed
        // after this loop).
        for (const auto& [class_identity, declaration] : classes_) {
            (void)class_identity;
            classes_by_name_[std::string_view { declaration->name }]
                .push_back(declaration);
            const auto path = class_declaration_path(*declaration);
            for (std::size_t at { }; at < path.size(); ++at) {
                class_suffixes_[path.after(at)].push_back(declaration);
            }
        }
        for (const auto& declaration : hir_.declarations()) {
            declarations_.emplace(declaration.id, &declaration);
        }
        for (const auto& type : hir_.types()) {
            types_.emplace(type.id, &type);
            // Interned once (IEEE 1800-2023 5.6).
            types_by_name_[support::systemverilog_symbol(type.name).index()]
                .push_back(&type);
        }
        for (const auto& expression : hir_.expressions()) {
            expressions_.emplace(expression.id, &expression);
            if (!expression.class_owner.empty()
                && !owner_class_type(hir_, expression.class_owner.front())
                        .interface_parameter_actuals.empty()) {
                // Listed under every enclosing scope, so a method finds
                // the selections in its body without a scope walk each.
                const auto& scopes = semantics_.scopes();
                auto scope = expression.scope;
                for (std::size_t depth { };
                    scope.valid() && depth <= scopes.size(); ++depth) {
                    owner_selections_[scope.value()].push_back(&expression);
                    if (scope.value() >= scopes.size()
                        || !scopes[scope.value()].parent) {
                        break;
                    }
                    scope = *scopes[scope.value()].parent;
                }
            }
        }
        for (const auto& statement : hir_.statements()) {
            statements_.emplace(statement.id, &statement);
        }
        for (const auto& unit : hir_.units()) {
            units_.emplace(unit.id, &unit);
        }
        // A class type parameter's type is bound per specialization.
        for (const auto& declaration : hir_.classes()) {
            for (const auto& parameter : declaration.parameters) {
                const auto* member = record_for(
                    declarations_, parameter.declaration);
                if (parameter.type_parameter && member != nullptr
                    && member->declared_type) {
                    type_parameter_types_.insert(*member->declared_type);
                }
            }
        }
    }

    ClassSpecializationResult& result() noexcept { return result_; }

    // ---- Constraint name binding (Q-m45-25) ----------------------------
    // After run(): the names of every class constraint bound in each
    // specialization deriving the declaring class (IEEE 1800-2023 18.5): a
    // property visible in the class (8.13, 8.15), a member reached through
    // a structure or class-handle property (7.2, 18.5.9), a class
    // parameter's value in the specialization (8.25), a foreach iterator
    // (18.5.8.1), a method (18.5.12), and else the declaration the name
    // denotes by scope lookup from the class (23.9, 26.3): a parameter, an
    // enumeration literal (6.19) or a state variable of the enclosing
    // design element (18.5).
    void bind_constraints(const CompiledDesign& design)
    {
        constraint_design_ = &design;
        build_constraint_chains();
        for (const auto& unit : hir_.units()) {
            units_by_scope_.emplace(unit.scope.value(), &unit);
        }
        const auto& classes = hir_.classes();
        for (std::size_t position = 0; position < classes.size();
            ++position) {
            const auto& declaration = classes[position];
            if (declaration.forward_declaration
                || declaration.constraints.empty()) {
                continue;
            }
            ClassConstraintBindings bound;
            bound.class_position = position;
            bound.constraints = declaration.constraints;
            for (auto& constraint : bound.constraints) {
                for (auto& expression : constraint.expressions) {
                    bind_constraint_expression(
                        expression, declaration, std::nullopt);
                }
            }
            result_.constraint_bindings.push_back(std::move(bound));
        }
        constraint_design_ = nullptr;
    }

private:
    // Each specialization's base chain, itself first (positions in
    // result_.specializations), and the specializations whose chain holds
    // each class declaration (by class_declaration_identity).
    void build_constraint_chains()
    {
        const auto& specializations = result_.specializations;
        constraint_chains_.assign(specializations.size(), { });
        constraint_property_index_.assign(specializations.size(), { });
        constraint_method_index_.assign(specializations.size(), { });
        for (std::size_t position = 0; position < specializations.size();
            ++position) {
            auto& chain = constraint_chains_[position];
            std::optional<std::size_t> current { position };
            while (current && chain.size() <= specializations.size()) {
                chain.push_back(*current);
                const auto& base = specializations[*current].base;
                if (!base) {
                    break;
                }
                const auto found
                    = materialized_.find(base->specialization_identity);
                current = found == materialized_.end()
                    ? std::nullopt
                    : std::optional { found->second };
            }
            std::unordered_set<std::string_view> joined;
            for (const auto level : chain) {
                const auto& identity
                    = specializations[level].declaration_identity;
                if (joined.insert(identity).second) {
                    constraint_deriving_[identity].push_back(position);
                }
            }
            constraint_by_declaration_[specializations[position]
                    .declaration_identity]
                .push_back(position);
        }
    }

    // The declaration a specialization specializes.
    const ClassDeclaration* specialization_class(
        const std::size_t position) const
    {
        return class_for(result_.specializations[position].declaration_identity);
    }

    // The properties a specialization's own class declares, by name.
    const SpecializedClassProperty* own_property(
        const std::size_t position, const std::string_view name)
    {
        auto& index = constraint_property_index_[position];
        if (!index) {
            auto& built = index.emplace();
            const auto* declaration = specialization_class(position);
            const auto& properties
                = result_.specializations[position].properties;
            for (std::size_t at = 0; declaration != nullptr
                 && at < properties.size(); ++at) {
                if (properties[at].owner_identity
                    == declaration->canonical_identity) {
                    built.insert_or_assign(
                        std::string_view { properties[at].name }, at);
                }
            }
        }
        const auto found = index->find(name);
        return found == index->end()
            ? nullptr
            : &result_.specializations[position].properties[found->second];
    }

    // The first method of a specialization with the name.
    const SpecializedClassMethod* specialization_method(
        const std::size_t position, const std::string_view name)
    {
        auto& index = constraint_method_index_[position];
        if (!index) {
            auto& built = index.emplace();
            const auto& methods = result_.specializations[position].methods;
            for (std::size_t at = 0; at < methods.size(); ++at) {
                built.try_emplace(std::string_view { methods[at].name }, at);
            }
        }
        const auto found = index->find(name);
        return found == index->end()
            ? nullptr
            : &result_.specializations[position].methods[found->second];
    }

    const Environment& specialization_environment(const std::size_t position)
        const
    {
        static const Environment empty;
        const auto found = environments_.find(
            result_.specializations[position].specialization_identity);
        return found == environments_.end() ? empty : found->second;
    }

    // The level of `chain` whose class is `declaration`.
    std::optional<std::size_t> chain_level(
        const std::vector<std::size_t>& chain,
        const ClassDeclaration& declaration) const
    {
        const auto identity = class_declaration_identity(declaration);
        for (std::size_t level = 0; level < chain.size(); ++level) {
            if (result_.specializations[chain[level]].declaration_identity
                == identity) {
                return level;
            }
        }
        return std::nullopt;
    }

    // The type a binding gives the solver: the declared type with its
    // typedefs followed (6.18), its width, signedness and state count,
    // and the nominal type of an enumeration (6.19).
    TypeReference constraint_binding_type(const TypeReference& declared,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        TypeReference output;
        output.target.source = source;
        sv::set_type_target_path(output, sv::type_target_path(declared));
        output.class_scope = declared.class_scope;
        const TypeReference* scalar = &declared;
        const TypeDefinition* nominal = nullptr;
        std::optional<TypeForm> container = declared.container_form;
        if (!container && !declared.unpacked_dimensions.empty()) {
            container = TypeForm::static_array;
        }
        const TypeReference* associative = container ? &declared : nullptr;
        std::set<TypeId> seen;
        while (scalar->target.target.valid()
            && seen.insert(scalar->target.target).second) {
            const auto* definition = record_for(types_, scalar->target.target);
            if (definition == nullptr) {
                break;
            }
            if (!definition->enumeration_literals.empty()
                || !definition->members.empty()) {
                nominal = definition;
                break;
            }
            if (definition->container && !container) {
                container = definition->container->form;
            }
            if (!container && !definition->base.unpacked_dimensions.empty()) {
                container = TypeForm::static_array;
            }
            if (container && associative == nullptr) {
                associative = &definition->base;
            }
            scalar = &definition->base;
        }
        const TypeReference& base = nominal != nullptr
            && nominal->enumeration_literals.empty() ? *scalar
            : nominal != nullptr ? nominal->base : *scalar;
        if (!declared.target.target.valid()) {
            output.builtin = base.builtin;
            output.net_kind = base.net_kind;
        }
        output.signed_value = base.signed_value;
        output.four_state = base.four_state
            || support::systemverilog_four_state(base.builtin);
        if (base.packed_range) {
            auto range = *base.packed_range;
            const auto errors = result_.errors.size();
            if (resolve_range(range, environment, owner, source)) {
                output.packed_range = range;
            }
            discard_errors(errors);
        }
        // A container's solver variables are its elements (18.4): the
        // element's width.
        TypeReference element = container
                && !base.container_element_types.empty()
            ? base.container_element_types.front()
            : container ? base : declared;
        if (container) {
            element.container_form.reset();
            element.unpacked_dimensions.clear();
            element.container_element_types.clear();
            element.queue_maximum.reset();
        }
        if (const auto width = storage_width(element)) {
            output.executable_width = *width;
        }
        // A packed structure or union is a vector of its width (7.2.1).
        if (!output.packed_range && output.executable_width
            && *output.executable_width != 0U && nominal != nullptr
            && (nominal->form == TypeForm::packed_structure
                || nominal->form == TypeForm::packed_union
                || nominal->form == TypeForm::tagged_union)) {
            PackedRange range;
            range.left = static_cast<std::int64_t>(
                *output.executable_width - 1U);
            range.right = 0;
            range.descending = true;
            output.packed_range = range;
        }
        if (!declared.class_identity.empty()
            || declared.value_form == TypeForm::class_handle) {
            output.value_form = TypeForm::class_handle;
            output.class_identity = declared.class_identity;
            output.class_specialization = declared.class_specialization;
        } else if (base.value_form == TypeForm::string
            || base.builtin == support::SystemVerilogBuiltinType::string) {
            output.value_form = TypeForm::string;
        } else if (container) {
            output.container_form = container;
            if (*container == TypeForm::associative_array
                && associative != nullptr) {
                output.associative_index = associative->associative_index;
                output.associative_index_metadata
                    = associative->associative_index_metadata;
            }
            // The elements of an array of an enumeration are enumerated
            // values.
            if (nominal != nullptr && !nominal->enumeration_literals.empty()) {
                output.value_form = TypeForm::enumeration;
            }
        } else if (nominal != nullptr
            && !nominal->enumeration_literals.empty()) {
            output.value_form = TypeForm::enumeration;
            sv::set_type_target_identifier(output, nominal->name);
        } else {
            output.value_form = TypeForm::packed_integral;
        }
        // An unpacked structure is held as its packed image.
        if (!output.executable_width && !container && nominal != nullptr
            && nominal->form == TypeForm::unpacked_structure) {
            if (const auto image
                = systemverilog_structure_image_width(hir_, declared)) {
                output.executable_width = *image;
            }
        }
        return output;
    }

    // The value of a class constant's or parameter's initializer.
    std::optional<std::int64_t> constraint_constant(const ExpressionId id,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        const auto errors = result_.errors.size();
        const auto folded = value(id, environment, owner, source);
        discard_errors(errors);
        if (!folded || !folded->integer) {
            return std::nullopt;
        }
        return *folded->integer;
    }

    // Whether a class's identifiers are, or end in, those a constraint
    // wrote (`C::p`; gate BE R5).
    static bool owner_matches(const support::ScopedName& owner,
        const support::ScopedName& selected) noexcept
    {
        return owner == selected
            || (owner.size() > selected.size() && owner.ends_with(selected));
    }

    // A property named in a constraint of `declaration` (8.13, 8.15):
    // `this.p`, `super.p`, `C::p` or `p`, from the class that declares the
    // constraint up its base chain, never from a class derived from it.
    std::optional<ConstraintBinding> constraint_property_binding(
        const ClassDeclaration& declaration, const std::size_t position,
        const ConstraintExpression& expression)
    {
        const auto source = expression.source;
        std::string_view spelling { expression.text };
        const auto& chain = constraint_chains_[position];
        bool super_object = false;
        // `C::p`: the written identifiers (gate BE R5); C's, and p.
        support::ScopedName written;
        support::ScopedName owner;
        if (!expression.name_components.empty()) {
            if (expression.selects_member) {
                return std::nullopt;
            }
            written = constraint_name_path(expression);
            owner = written.qualifier();
            spelling = written.last();
        } else if (spelling.starts_with("this.")) {
            spelling.remove_prefix(5U);
        } else if (spelling.starts_with("super.")) {
            spelling.remove_prefix(6U);
            super_object = true;
        }
        if (spelling.find('.') != std::string_view::npos) {
            return std::nullopt;
        }
        const SpecializedClassProperty* found = nullptr;
        std::size_t found_level { };
        if (!owner.empty()) {
            for (std::size_t level = 0; level < chain.size(); ++level) {
                const auto* level_class = specialization_class(chain[level]);
                if (level_class != nullptr
                    && owner_matches(class_identity_path(*level_class), owner)) {
                    found = own_property(chain[level], spelling);
                    if (found != nullptr) {
                        found_level = level;
                        break;
                    }
                }
            }
        } else if (const auto start = chain_level(chain, declaration)) {
            for (auto level = *start + (super_object ? 1U : 0U);
                level < chain.size(); ++level) {
                found = own_property(chain[level], spelling);
                if (found != nullptr) {
                    found_level = level;
                    break;
                }
            }
        }
        if (found == nullptr) {
            return std::nullopt;
        }
        const auto& level_environment
            = specialization_environment(chain[found_level]);
        const auto& level_identity
            = result_.specializations[chain[found_level]].declaration_identity;
        ConstraintBinding binding;
        binding.kind = ConstraintReferenceKind::property;
        binding.specialization_identity = std::string {
            generated_specialization_source(
                result_.specializations[position].specialization_identity) };
        binding.canonical_identity
            = support::member_identity(found->owner_identity, found->name);
        binding.property_path = { binding.canonical_identity };
        binding.type = constraint_binding_type(
            found->type, level_environment, level_identity, source);
        // A class constant, such as a class enum literal, is a constant of
        // the constraint (IEEE 1800-2023 18.5).
        if (found->static_storage && found->constant && found->initializer) {
            if (const auto value = constraint_constant(*found->initializer,
                    level_environment, level_identity, source)) {
                binding.constant_value = std::to_string(*value);
            }
        }
        return binding;
    }

    // `h.m` through a class-handle property names property m of the object
    // h refers to (IEEE 1800-2023 18.5.9); `s.m.n` through a structure
    // property names its member variable (7.2, 18.4).
    std::optional<ConstraintBinding> constraint_dotted_binding(
        const std::size_t position, const ConstraintExpression& expression)
    {
        const auto source = expression.source;
        std::string_view spelling { expression.text };
        if (spelling.starts_with("this.")) {
            spelling.remove_prefix(5U);
        }
        // A name written with `::` is no member select of a property
        // (gate BE R5: its components).
        if (spelling.find('.') == std::string_view::npos
            || !expression.name_components.empty()) {
            return std::nullopt;
        }
        std::size_t current = position;
        std::string identity;
        std::vector<std::string> property_path;
        const auto finish = [&](const TypeReference& type,
                                const Environment& environment,
                                const std::string_view owner) {
            ConstraintBinding binding;
            binding.kind = ConstraintReferenceKind::property;
            binding.specialization_identity = std::string {
                generated_specialization_source(
                    result_.specializations[position].specialization_identity) };
            binding.canonical_identity = std::move(identity);
            binding.property_path = std::move(property_path);
            binding.type
                = constraint_binding_type(type, environment, owner, source);
            return binding;
        };
        while (true) {
            const auto dot = spelling.find('.');
            const auto segment = spelling.substr(0U, dot);
            const SpecializedClassProperty* found = nullptr;
            std::size_t found_level { };
            const auto& chain = constraint_chains_[current];
            for (std::size_t level = 0; level < chain.size(); ++level) {
                found = own_property(chain[level], segment);
                if (found != nullptr) {
                    found_level = level;
                    break;
                }
            }
            if (found == nullptr || found->static_storage) {
                return std::nullopt;
            }
            if (!identity.empty()) {
                identity += '.';
            }
            identity += support::member_identity(
                found->owner_identity, found->name);
            property_path.push_back(support::member_identity(
                found->owner_identity, found->name));
            const auto& environment
                = specialization_environment(chain[found_level]);
            const auto& owner
                = result_.specializations[chain[found_level]].declaration_identity;
            if (dot == std::string_view::npos) {
                return finish(found->type, environment, owner);
            }
            const auto& type = found->type;
            if (const auto* structure
                = systemverilog_structure_definition(hir_, type);
                structure != nullptr && !type.container_form
                && type.unpacked_dimensions.empty()) {
                const auto* aggregate = structure;
                auto rest = spelling.substr(dot + 1U);
                while (true) {
                    const auto next = rest.find('.');
                    const auto member_name = rest.substr(0U, next);
                    const auto member = std::ranges::find(
                        aggregate->members, member_name, &PackedMember::name);
                    if (member == aggregate->members.end()) {
                        return std::nullopt;
                    }
                    identity += '.';
                    identity += member_name;
                    if (next == std::string_view::npos) {
                        return finish(member->type, environment, owner);
                    }
                    aggregate = member->type.container_form
                            || !member->type.unpacked_dimensions.empty()
                        ? nullptr
                        : systemverilog_structure_definition(
                              hir_, member->type);
                    if (aggregate == nullptr) {
                        return std::nullopt;
                    }
                    rest.remove_prefix(next + 1U);
                }
            }
            if (type.class_identity.empty() || type.container_form
                || !type.unpacked_dimensions.empty()) {
                return std::nullopt;
            }
            std::optional<std::size_t> next;
            if (!type.class_specialization.empty()) {
                if (const auto found_specialization
                    = materialized_.find(type.class_specialization);
                    found_specialization != materialized_.end()) {
                    next = found_specialization->second;
                }
            } else if (const auto declared
                = constraint_by_declaration_.find(type.class_identity);
                declared != constraint_by_declaration_.end()
                && declared->second.size() == 1U) {
                next = declared->second.front();
            }
            if (!next) {
                return std::nullopt;
            }
            current = *next;
            spelling.remove_prefix(dot + 1U);
        }
    }

    // A parameter of the class declaring the constraint, its value in the
    // specialization (IEEE 1800-2023 8.25).
    std::optional<ConstraintBinding> constraint_parameter_binding(
        const ClassDeclaration& declaration, const std::size_t position,
        const std::string_view spelling, const SourceSpanId source)
    {
        const auto formal = std::ranges::find(
            declaration.parameters, spelling, &ClassParameter::name);
        if (formal == declaration.parameters.end() || formal->type_parameter) {
            return std::nullopt;
        }
        const auto& chain = constraint_chains_[position];
        const auto level = chain_level(chain, declaration);
        if (!level) {
            return std::nullopt;
        }
        const auto& specialization = result_.specializations[chain[*level]];
        const auto parameter = std::ranges::find(specialization.parameters,
            spelling, &SpecializedClassParameter::name);
        if (parameter == specialization.parameters.end()) {
            return std::nullopt;
        }
        // The specialization's canonical value (`value{integer:N}`).
        constexpr std::string_view prefix { "value{integer:" };
        const std::string_view canonical { parameter->canonical_identity };
        if (!canonical.starts_with(prefix) || !canonical.ends_with('}')) {
            return std::nullopt;
        }
        const auto digits = canonical.substr(
            prefix.size(), canonical.size() - prefix.size() - 1U);
        std::int64_t number { };
        const auto parsed = std::from_chars(
            digits.data(), digits.data() + digits.size(), number, 10);
        if (parsed.ec != std::errc { }
            || parsed.ptr != digits.data() + digits.size()) {
            return std::nullopt;
        }
        ConstraintBinding binding;
        binding.kind = ConstraintReferenceKind::parameter;
        binding.specialization_identity = std::string {
            generated_specialization_source(
                result_.specializations[position].specialization_identity) };
        binding.canonical_identity
            = support::member_identity(declaration.canonical_identity, spelling);
        const auto& declared = parameter->type ? *parameter->type
            : formal->type ? *formal->type : TypeReference { };
        binding.type = constraint_binding_type(declared,
            specialization_environment(chain[*level]),
            specialization.declaration_identity, source);
        if (!binding.type.executable_width) {
            binding.type.executable_width = 32U;
            binding.type.signed_value = true;
        }
        binding.constant_value = std::to_string(number);
        return binding;
    }

    // The unit whose scope encloses `scope`.
    const Unit* enclosing_unit(ScopeId scope) const
    {
        const auto& scopes = semantics_.scopes();
        for (std::size_t depth { };
            scope.valid() && depth <= scopes.size(); ++depth) {
            if (const auto found = units_by_scope_.find(scope.value());
                found != units_by_scope_.end()) {
                return found->second;
            }
            if (scope.value() >= scopes.size()
                || !scopes[scope.value()].parent) {
                break;
            }
            scope = *scopes[scope.value()].parent;
        }
        return nullptr;
    }

    // A simple name the class does not declare: the declaration scope
    // lookup from the class finds (IEEE 1800-2023 23.9, 26.3) - a
    // parameter, an enumeration literal (6.19) or a variable of the
    // enclosing design element, a state variable of the solve (18.5).
    std::optional<ConstraintBinding> constraint_scope_binding(
        const ClassDeclaration& declaration, const std::size_t position,
        const ConstraintExpression& expression)
    {
        const std::string_view spelling { expression.text };
        const auto source = expression.source;
        // A simple name: none written with `::` (gate BE R5: its
        // components), no member select or system name.
        if (constraint_design_ == nullptr || spelling.empty()
            || !expression.name_components.empty()
            || spelling.find_first_of(".$") != std::string_view::npos) {
            return std::nullopt;
        }
        const auto* unit = enclosing_unit(declaration.scope);
        if (unit == nullptr) {
            return std::nullopt;
        }
        const CompiledDesignResolver resolver { *constraint_design_, unit->id };
        const auto selected
            = resolver.resolve_systemverilog(spelling, declaration.scope)
                  .unique();
        if (!selected) {
            return std::nullopt;
        }
        const auto* found = record_for(declarations_, *selected);
        if (found == nullptr) {
            return std::nullopt;
        }
        const auto& environment = specialization_environment(position);
        const auto& owner
            = result_.specializations[position].declaration_identity;
        ConstraintBinding binding;
        binding.specialization_identity = std::string {
            generated_specialization_source(
                result_.specializations[position].specialization_identity) };
        if (found->form == DeclarationForm::enumeration_literal) {
            const auto* enumeration = found->type
                ? record_for(types_, found->type->target.target)
                : nullptr;
            if (enumeration == nullptr) {
                return std::nullopt;
            }
            const auto literal = std::ranges::find(
                enumeration->enumeration_literals, *selected,
                &EnumerationLiteral::declaration);
            const auto values
                = systemverilog_enumeration_values(hir_, *enumeration);
            const auto index = static_cast<std::size_t>(
                literal - enumeration->enumeration_literals.begin());
            if (index >= values.size()) {
                return std::nullopt;
            }
            binding.kind = ConstraintReferenceKind::parameter;
            binding.specialization_identity
                = result_.specializations[position].specialization_identity;
            binding.canonical_identity = support::member_identity(
                declaration.canonical_identity, spelling);
            binding.type = constraint_binding_type(
                *found->type, environment, owner, source);
            binding.constant_value = std::to_string(values[index]);
            return binding;
        }
        const auto* declaring_unit = units_by_scope_.find(found->scope.value())
                != units_by_scope_.end()
            ? units_by_scope_.at(found->scope.value())
            : nullptr;
        if (declaring_unit == nullptr || !found->type) {
            return std::nullopt;
        }
        if (found->form == DeclarationForm::parameter
            || found->form == DeclarationForm::local_parameter) {
            binding.kind = ConstraintReferenceKind::parameter;
            binding.canonical_identity
                = support::member_identity(declaring_unit->name, spelling);
            binding.type = constraint_binding_type(
                *found->type, environment, owner, source);
            if (!binding.type.executable_width) {
                binding.type.executable_width = 32U;
                binding.type.signed_value = true;
            }
            // A parameter of a package or compilation unit has one value; a
            // design element's parameter has its instance's (IEEE 1800-2023
            // 23.10), which the solve reads at the call.
            if (found->initializer
                && (declaring_unit->kind == UnitKind::package
                    || declaring_unit->kind == UnitKind::compilation_unit)) {
                if (const auto value = constraint_constant(
                        *found->initializer, environment, owner, source)) {
                    binding.constant_value = std::to_string(*value);
                }
            }
            return binding;
        }
        if ((found->form == DeclarationForm::variable
                || found->form == DeclarationForm::net)
            && found->declared_value) {
            binding.kind = ConstraintReferenceKind::state;
            binding.canonical_identity = support::spelled(
                support::ScopedName { { "$state", declaring_unit->name,
                    std::string { spelling } } });
            binding.type = *found->type;
            binding.declaration = found->id;
            return binding;
        }
        return std::nullopt;
    }

    // A member selected of a class object (`o[i].m`, `h.m` written as a
    // select; IEEE 1800-2023 18.5.9, 8.18): the property of the class the
    // selected object's declared type names, found in that class and its
    // bases, bound with its canonical identity (gate BE R5: the constraint
    // lowerer names the solver variable from it, never by matching names).
    std::optional<ConstraintBinding> constraint_select_binding(
        const std::size_t position, const ConstraintExpression& expression)
    {
        if (expression.marker != support::ExpressionMarker::sv_select
            || expression.operands.size() != 1U) {
            return std::nullopt;
        }
        const auto* base = &expression.operands.front();
        while (base->kind == ConstraintExpressionKind::index
            && !base->operands.empty()) {
            base = &base->operands.front();
        }
        const auto source_identity = generated_specialization_source(
            result_.specializations[position].specialization_identity);
        const auto bound = std::ranges::find(base->bindings, source_identity,
            &ConstraintBinding::specialization_identity);
        if (bound == base->bindings.end()
            || bound->kind != ConstraintReferenceKind::property) {
            return std::nullopt;
        }
        // A binding's type is its solver variables' type: a container's
        // element (constraint_binding_type), so an indexed base and a plain
        // handle both name the class here.
        const auto& type = bound->type;
        if (type.class_identity.empty()) {
            return std::nullopt;
        }
        std::optional<std::size_t> next;
        if (!type.class_specialization.empty()) {
            if (const auto found = materialized_.find(type.class_specialization);
                found != materialized_.end()) {
                next = found->second;
            }
        } else if (const auto declared
            = constraint_by_declaration_.find(type.class_identity);
            declared != constraint_by_declaration_.end()
            && declared->second.size() == 1U) {
            next = declared->second.front();
        }
        if (!next) {
            return std::nullopt;
        }
        const auto& chain = constraint_chains_[*next];
        for (std::size_t level = 0; level < chain.size(); ++level) {
            const auto* found = own_property(chain[level], expression.marker_argument);
            if (found == nullptr) {
                continue;
            }
            if (found->static_storage) {
                return std::nullopt;
            }
            ConstraintBinding binding;
            binding.kind = ConstraintReferenceKind::property;
            binding.specialization_identity = std::string { source_identity };
            binding.canonical_identity = support::member_identity(
                found->owner_identity, found->name);
            binding.property_path = { binding.canonical_identity };
            binding.type = constraint_binding_type(found->type,
                specialization_environment(chain[level]),
                result_.specializations[chain[level]].declaration_identity,
                expression.source);
            return binding;
        }
        return std::nullopt;
    }

    std::optional<ConstraintBinding> constraint_method_binding(
        const std::size_t position, const ConstraintExpression& expression)
    {
        const auto source = expression.source;
        std::string_view spelling { expression.text };
        if (spelling.starts_with('.')) {
            spelling.remove_prefix(1U);
        }
        // `C::m()`: the method's own identifier (gate BE R5).
        const auto written = constraint_name_path(expression);
        if (!expression.name_components.empty() && !written.empty()) {
            spelling = written.last();
        }
        const auto* found = specialization_method(position, spelling);
        if (found == nullptr) {
            return std::nullopt;
        }
        ConstraintBinding binding;
        binding.kind = ConstraintReferenceKind::method;
        binding.specialization_identity = std::string {
            generated_specialization_source(
                result_.specializations[position].specialization_identity) };
        binding.canonical_identity = found->canonical_identity;
        if (found->return_type) {
            binding.type = constraint_binding_type(*found->return_type,
                specialization_environment(position),
                result_.specializations[position].declaration_identity,
                source);
        }
        return binding;
    }

    // The resolved definition a property type names, through typedefs.
    const TypeDefinition* constraint_nominal_definition(
        const TypeReference& type) const
    {
        const TypeReference* current = &type;
        std::set<TypeId> seen;
        while (current->target.target.valid()
            && seen.insert(current->target.target).second) {
            const auto* definition = record_for(types_, current->target.target);
            if (definition == nullptr) {
                return nullptr;
            }
            if (!definition->members.empty()
                || !definition->enumeration_literals.empty()) {
                return definition;
            }
            current = &definition->base;
        }
        return nullptr;
    }

    // The bits a member of a union or unpacked structure takes in its
    // aggregate's image.
    std::optional<std::uint64_t> constraint_member_width(
        const TypeReference& type)
    {
        if (const auto* nested = constraint_nominal_definition(type);
            nested != nullptr && nested->form == TypeForm::unpacked_structure) {
            const auto image = systemverilog_structure_image_width(hir_, type);
            return image ? std::optional<std::uint64_t> { *image }
                         : std::nullopt;
        }
        const auto width = storage_width(type);
        return width ? std::optional<std::uint64_t> { *width } : std::nullopt;
    }

    void bind_constraint_expression(ConstraintExpression& expression,
        const ClassDeclaration& declaration,
        const std::optional<std::string_view> enclosing_foreach)
    {
        static const std::vector<std::size_t> no_specializations;
        const auto deriving_found = constraint_deriving_.find(
            class_declaration_identity(declaration));
        const auto& deriving = deriving_found == constraint_deriving_.end()
            ? no_specializations
            : deriving_found->second;
        // The visible property a simple name of the class denotes, in the
        // first deriving specialization that has it.
        const auto visible_property = [&](const std::string_view name)
            -> const SpecializedClassProperty* {
            for (const auto position : deriving) {
                const auto& chain = constraint_chains_[position];
                const auto start = chain_level(chain, declaration);
                for (auto level = start.value_or(chain.size());
                    level < chain.size(); ++level) {
                    if (const auto* found = own_property(chain[level], name)) {
                        return found;
                    }
                }
            }
            return nullptr;
        };
        // `a.size` without parentheses calls the size method of array `a`
        // (IEEE 1800-2023 7.5.1, 7.10.2.1); the parser resolved the member
        // against the built-in method lists.
        if (expression.kind == ConstraintExpressionKind::name
            && expression.builtin_method == support::BuiltinMethod::size
            && expression.text.size() > 5U) {
            const auto array = std::string_view { expression.text }.substr(
                0, expression.text.size() - 5U);
            const auto* property = visible_property(array);
            if (property != nullptr) {
                const auto type = constraint_binding_type(property->type,
                    Environment { }, declaration.canonical_identity,
                    expression.source);
                if (type.container_form) {
                    ConstraintExpression receiver;
                    receiver.kind = ConstraintExpressionKind::name;
                    receiver.text = std::string { array };
                    receiver.source = expression.source;
                    expression.kind = ConstraintExpressionKind::call;
                    expression.text = ".size";
                    expression.builtin_method = support::BuiltinMethod::size;
                    expression.operands = { std::move(receiver) };
                }
            }
        }
        // A member of a packed or tagged union property (`u.a`) is a
        // constant part-select of the property's bits (IEEE 1800-2023
        // 7.3.1, 7.3.2, 18.3). A structure's members are variables of
        // their own (constraint_dotted_binding).
        if (expression.kind == ConstraintExpressionKind::name
            && expression.text.find('.') != std::string::npos) {
            std::string_view path { expression.text };
            if (path.starts_with("this.")) {
                path.remove_prefix(5U);
            }
            const auto dot = path.find('.');
            const auto root = path.substr(0U, dot);
            const auto* property = dot == std::string_view::npos
                ? nullptr
                : visible_property(root);
            const auto* root_definition = property == nullptr
                    || property->type.container_form
                    || !property->type.unpacked_dimensions.empty()
                ? nullptr
                : constraint_nominal_definition(property->type);
            if (root_definition != nullptr
                && !root_definition->members.empty()
                && (root_definition->form == TypeForm::packed_union
                    || root_definition->form == TypeForm::tagged_union)) {
                const TypeDefinition* current = root_definition;
                std::uint64_t offset { };
                std::optional<std::uint64_t> width;
                auto remaining = path.substr(dot + 1U);
                while (current != nullptr && !remaining.empty()) {
                    const auto next = remaining.find('.');
                    const auto segment = remaining.substr(0U, next);
                    const auto member = std::ranges::find(
                        current->members, segment, &PackedMember::name);
                    if (member == current->members.end()) {
                        width.reset();
                        break;
                    }
                    if (current->form == TypeForm::unpacked_structure) {
                        // The members after this one fill the lower bits.
                        std::optional<std::uint64_t> below { 0U };
                        for (auto later = std::next(member);
                            below && later != current->members.end();
                            ++later) {
                            const auto later_width
                                = constraint_member_width(later->type);
                            below = later_width
                                ? std::optional { *below + *later_width }
                                : std::nullopt;
                        }
                        width = constraint_member_width(member->type);
                        if (!below || !width) {
                            width.reset();
                            break;
                        }
                        offset += *below;
                    } else {
                        width = constraint_member_width(member->type);
                        if (!width) {
                            break;
                        }
                        offset += member->lsb_offset;
                    }
                    remaining = next == std::string_view::npos
                        ? std::string_view { }
                        : remaining.substr(next + 1U);
                    current = remaining.empty()
                        ? nullptr
                        : constraint_nominal_definition(member->type);
                    if (!remaining.empty() && current == nullptr) {
                        width.reset();
                        break;
                    }
                }
                if (width && *width != 0U && remaining.empty()) {
                    const auto literal = [&](const std::uint64_t value) {
                        ConstraintExpression result;
                        result.kind = ConstraintExpressionKind::integer_literal;
                        result.text = std::to_string(value);
                        result.source = expression.source;
                        return result;
                    };
                    ConstraintExpression receiver;
                    receiver.kind = ConstraintExpressionKind::name;
                    receiver.text = std::string { root };
                    receiver.source = expression.source;
                    expression.kind = ConstraintExpressionKind::slice;
                    expression.text = ":";
                    expression.operands = { std::move(receiver),
                        literal(offset + *width - 1U), literal(offset) };
                }
            }
        }
        auto foreach_iterator = enclosing_foreach;
        if (expression.kind == ConstraintExpressionKind::foreach_constraint
            && expression.operands.size() == 2U
            && expression.operands[0].kind == ConstraintExpressionKind::index
            && expression.operands[0].operands.size() == 2U
            && expression.operands[0].operands[1].kind
                == ConstraintExpressionKind::name) {
            foreach_iterator = expression.operands[0].operands[1].text;
        }
        for (auto& operand : expression.operands) {
            bind_constraint_expression(operand, declaration, foreach_iterator);
        }
        expression.bindings.clear();
        // A generated specialization shares its source's bindings.
        std::unordered_set<std::string> bound_specializations;
        for (const auto position : deriving) {
            const auto& specialization = result_.specializations[position];
            std::optional<ConstraintBinding> binding;
            if (expression.kind == ConstraintExpressionKind::name) {
                if (foreach_iterator && expression.text == *foreach_iterator) {
                    ConstraintBinding local;
                    local.kind = ConstraintReferenceKind::local_variable;
                    local.specialization_identity
                        = specialization.specialization_identity;
                    local.canonical_identity = support::spelled(
                        support::scoped_name(declaration.canonical_identity)
                            .child("$foreach")
                            .child(expression.text));
                    local.type.target = { { }, expression.source, { } };
                    set_builtin_type(
                        local.type, support::SystemVerilogBuiltinType::int_type);
                    local.type.value_form = TypeForm::packed_integral;
                    local.type.signed_value = true;
                    local.type.executable_width = 32;
                    local.type.four_state = true;
                    binding = std::move(local);
                } else {
                    binding = constraint_property_binding(declaration,
                        position, expression);
                    if (!binding) {
                        binding = constraint_dotted_binding(
                            position, expression);
                    }
                    if (!binding) {
                        binding = constraint_parameter_binding(declaration,
                            position, expression.text, expression.source);
                    }
                    if (!binding) {
                        binding = constraint_scope_binding(declaration,
                            position, expression);
                    }
                }
            } else if (expression.kind == ConstraintExpressionKind::call) {
                binding = expression.marker
                        == support::ExpressionMarker::sv_select
                    ? constraint_select_binding(position, expression)
                    : constraint_method_binding(position, expression);
            }
            if (!binding) {
                continue;
            }
            if (!bound_specializations.insert(binding->specialization_identity)
                     .second) {
                continue;
            }
            expression.bindings.push_back(std::move(*binding));
        }
    }

public:

    // The specialization a class-handle type names when its actuals are
    // evaluated in specialization `context`'s parameter environment (none:
    // constant actuals only), materialized when new.
    std::optional<std::string> demand(const TypeReference& type,
        const std::string_view context, const SourceSpanId source,
        const std::span<const ClassInstanceActual> instance_actuals)
    {
        if (!type.class_specialization.empty()) {
            return type.class_specialization;
        }
        const auto* target = class_for(type.class_identity);
        if (target == nullptr) {
            return std::nullopt;
        }
        static const Environment empty;
        const auto environment = environments_.find(context);
        const auto owner = materialized_.find(context);
        const std::string owner_identity = owner == materialized_.end()
            ? type.class_identity
            : result_.specializations[owner->second].declaration_identity;
        const auto errors = result_.errors.size();
        // Actuals that read the instantiating design element's parameters
        // have the values folded in that instance (IEEE 1800-2023 8.25,
        // 23.2.2), each bound to a literal of the design's pool.
        Environment instance;
        if (!instance_actuals.empty()) {
            if (environment != environments_.end()) {
                instance = environment->second;
            }
            for (const auto& actual : instance_actuals) {
                // A type named through a type parameter of the instance is
                // the typedef of the specialization that parameter's class
                // denotes there (8.25.1).
                if (actual.type) {
                    auto bound = instance_type(
                        actual, instance, owner_identity, source);
                    if (support::trace_enabled(
                            support::TraceChannel::specialization)) {
                        support::trace(support::TraceChannel::specialization,
                            trace_location(semantics_, source),
                            "class type actual of '" + type.class_identity
                                + "' named through a type parameter of the "
                                  "instance: "
                                + (bound ? bound->canonical
                                         : std::string { "(unresolved)" }));
                    }
                    if (!bound) {
                        discard_errors(errors);
                        return std::nullopt;
                    }
                    instance.instance_types.insert_or_assign(
                        actual.expression, std::move(*bound));
                    continue;
                }
                ValueBinding bound;
                bound.display = actual.text;
                if (actual.real) {
                    bound.real = std::strtod(actual.text.c_str(), nullptr);
                    bound.canonical = real_canonical(*bound.real);
                    bound.expression = hir_.intern_constant(
                        ExpressionKind::integer_literal, actual.text);
                } else if (actual.string) {
                    bound.canonical = "string:" + encoded(actual.text);
                    bound.expression = hir_.intern_constant(
                        ExpressionKind::string_literal, actual.text);
                } else if (actual.logic) {
                    bound.canonical = "logic:" + encoded(actual.text);
                    bound.expression = hir_.intern_constant(
                        ExpressionKind::logic_literal, actual.text);
                } else {
                    bound.canonical = "integer:" + actual.text;
                    bound.integer = integer_literal(actual.text);
                    bound.expression = hir_.intern_constant(
                        ExpressionKind::integer_literal, actual.text);
                }
                instance.instance_actuals.insert_or_assign(
                    actual.expression, std::move(bound));
            }
        }
        auto identity = nested_specialization(*target, type,
            !instance_actuals.empty() ? instance
            : environment == environments_.end() ? empty : environment->second,
            owner_identity, source);
        discard_errors(errors);
        return identity;
    }

    // The names distinguishing the classes of a declaration: the design
    // element instance declaring it (IEEE 1800-2023 6.22), then the genvars
    // of the loop generates around it, outermost first (27.4).
    const std::vector<std::string>& generate_iterators(
        const ClassDeclaration& declaration)
    {
        const auto& genvars = generate_genvars(declaration);
        if (!design_element_class(declaration)) {
            return genvars;
        }
        auto [found, inserted] = instance_iterators_.try_emplace(
            class_declaration_identity(declaration));
        if (inserted) {
            found->second.emplace_back(class_instance_environment);
            found->second.insert(
                found->second.end(), genvars.begin(), genvars.end());
        }
        return found->second;
    }

    // Whether a class is declared in a module, interface or program, whose
    // every instance has a class of its own (IEEE 1800-2023 6.22).
    bool design_element_class(const ClassDeclaration& declaration) const
    {
        if (!declaration.scope.valid()
            || declaration.scope.value() >= semantics_.scopes().size()) {
            return false;
        }
        const auto unit = semantics_.scopes()[declaration.scope.value()].unit;
        if (!unit.valid() || unit.value() >= semantics_.units().size()) {
            return false;
        }
        const auto kind = semantics_.units()[unit.value()].kind;
        return kind == semantic::UnitKind::verilog_module
            || kind == semantic::UnitKind::systemverilog_interface
            || kind == semantic::UnitKind::systemverilog_program;
    }

    // The genvars of the loop generates around a class declaration,
    // outermost first (IEEE 1800-2017 27.4).
    const std::vector<std::string>& generate_genvars(
        const ClassDeclaration& declaration)
    {
        static const std::vector<std::string> none;
        if (!declaration.generate_owner) {
            return none;
        }
        if (generate_iterators_.empty()) {
            const auto walk = [&](const auto& self, const GenerateRegion& region,
                                  std::vector<std::string> iterators) -> void {
                if (region.kind == GenerateKind::iterative
                    && !region.iterator.empty()) {
                    iterators.push_back(region.iterator);
                }
                generate_iterators_.emplace(region.declaration, iterators);
                for (const auto& nested : region.nested) {
                    self(self, nested, iterators);
                }
            };
            for (const auto& unit : hir_.units()) {
                for (const auto& region : unit.generates) {
                    walk(walk, region, { });
                }
            }
            // Keeps the table non-empty once built.
            generate_iterators_.emplace(DeclarationId { }, none);
        }
        const auto found = generate_iterators_.find(*declaration.generate_owner);
        return found == generate_iterators_.end() ? none : found->second;
    }

    // The class of one generated scope or design element instance: the
    // specialization `base_identity` names (the default one when empty)
    // with the scope's genvar values and instance path, whose base and
    // interfaces are the same scope's when they are such classes too
    // (IEEE 1800-2023 6.22, 8.2, 8.25, 27.4).
    std::optional<std::string> specialize_generated(
        const ClassDeclaration& declaration,
        const std::span<const std::pair<std::string, std::string>> environment,
        const std::string_view base_identity = { })
    {
        const auto& iterators = generate_iterators(declaration);
        if (iterators.empty()) {
            return std::nullopt;
        }
        std::vector<std::pair<std::string, std::string>> restricted;
        for (const auto& iterator : iterators) {
            const auto value = std::ranges::find(
                environment, iterator,
                &std::pair<std::string, std::string>::first);
            if (value == environment.end()) {
                return std::nullopt;
            }
            restricted.push_back(*value);
        }
        std::optional<std::string> default_identity;
        if (base_identity.empty()
            || !materialized_.contains(std::string { base_identity })) {
            const auto errors = result_.errors.size();
            default_identity
                = specialize(declaration, { }, declaration.source);
            if (!default_identity
                || (!base_identity.empty()
                    && *default_identity != base_identity)) {
                discard_errors(errors);
                return std::nullopt;
            }
        } else {
            const auto found = materialized_.find(std::string { base_identity });
            const auto& selected = result_.specializations[found->second];
            if (selected.declaration_identity
                    != class_declaration_identity(declaration)
                || !selected.generate_environment.empty()) {
                return std::nullopt;
            }
            default_identity = std::string { base_identity };
        }
        std::string identity = *default_identity + "#gen{";
        // An instance path is written with its length: it may hold any
        // character of an escaped identifier.
        for (const auto& [name, value] : restricted) {
            identity += encoded(name) + '='
                + (name == class_instance_environment ? encoded(value) : value)
                + ';';
        }
        identity += '}';
        if (materialized_.contains(identity)) {
            return identity;
        }
        auto output = result_.specializations[
            materialized_.at(*default_identity)];
        output.specialization_identity = identity;
        output.default_specialization = false;
        output.generate_environment = restricted;
        const auto retarget = [&](SpecializedClassRelation& relation) {
            const auto* related = class_for(relation.declaration_identity);
            if (related == nullptr) {
                return;
            }
            auto selected = specialize_generated(
                *related, environment, relation.specialization_identity);
            if (!selected) {
                selected = specialize_generated(*related, environment);
            }
            if (selected) {
                relation.specialization_identity = *selected;
            }
        };
        if (output.base) {
            retarget(*output.base);
        }
        for (auto& relation : output.interfaces) {
            retarget(relation);
        }
        if (const auto found = environments_.find(*default_identity);
            found != environments_.end()) {
            environments_.try_emplace(identity, found->second);
        }
        materialized_.emplace(identity, result_.specializations.size());
        result_.specializations.push_back(std::move(output));
        return identity;
    }

    std::optional<std::string> specialize_generated(
        const std::string_view declaration_identity,
        const std::span<const std::pair<std::string, std::string>> environment,
        const std::string_view base_identity)
    {
        const auto* declaration = class_for(declaration_identity);
        return declaration == nullptr
            ? std::nullopt
            : specialize_generated(*declaration, environment, base_identity);
    }

    const std::vector<std::string>& generate_iterators(
        const std::string_view declaration_identity)
    {
        static const std::vector<std::string> none;
        const auto* declaration = class_for(declaration_identity);
        return declaration == nullptr ? none : generate_iterators(*declaration);
    }

    void run(const std::span<const ClassSpecializationRequest> requests)
    {
        std::vector<const ClassDeclaration*> defaults;
        defaults.reserve(classes_.size());
        for (const auto& [identity, declaration] : classes_) {
            (void)identity;
            if (!declaration->forward_declaration) {
                defaults.push_back(declaration);
            }
        }
        // A parameterized class's default specialization exists where the
        // design names the class without actuals (IEEE 1800-2023 8.25): a
        // type (`C`, `C#()`, a typedef of one, an element or actual type),
        // or a static member selection `C::m` outside the class. Within the
        // class's own declaration its bare name denotes the specialization
        // being declared (8.25.1), and `extends C` specializes the base
        // when the derived class is specialized. A class with no parameters
        // has its one specialization always.
        std::unordered_set<std::string> referenced_defaults;
        const auto note_bare
            = [&](const auto& self, const TypeReference& type,
                  const ScopeId scope) -> void {
            for (const auto& actual : type.interface_parameter_actuals) {
                if (actual.type) {
                    self(self, *actual.type, scope);
                }
            }
            for (const auto& element : type.container_element_types) {
                self(self, element, scope);
            }
            for (const auto& class_owner : type.class_owner) {
                self(self, class_owner, scope);
            }
            if (type.class_identity.empty()
                || !type.interface_parameter_actuals.empty()
                || !type.class_specialization.empty()) {
                return;
            }
            const auto found = classes_.find(type.class_identity);
            if (found == classes_.end() || !parameterized(*found->second)
                || (scope.valid() && found->second->scope.valid()
                    && scope_within(
                        semantics_, scope, found->second->scope))) {
                return;
            }
            if (referenced_defaults.insert(type.class_identity).second
                && support::trace_enabled(
                    support::TraceChannel::sv_class_spec)) {
                support::trace(support::TraceChannel::sv_class_spec,
                    "default referenced " + type.class_identity);
            }
        };
        for (const auto& declaration : hir_.declarations()) {
            if (declaration.type) {
                note_bare(note_bare, *declaration.type, declaration.scope);
            }
            if (declaration.default_type) {
                note_bare(
                    note_bare, *declaration.default_type, declaration.scope);
            }
        }
        for (const auto& expression : hir_.expressions()) {
            for (const auto& type : expression.type_operand) {
                note_bare(note_bare, type, expression.scope);
            }
            for (const auto& type : expression.class_owner) {
                note_bare(note_bare, owner_class_type(hir_, type), expression.scope);
            }
        }
        std::unordered_set<std::string> default_identities;
        for (const auto* declaration : defaults) {
            if (parameterized(*declaration)
                && !referenced_defaults.contains(
                    class_declaration_identity(*declaration))) {
                continue;
            }
            if (auto identity
                = specialize(*declaration, { }, declaration->source)) {
                default_identities.insert(std::move(*identity));
            }
        }

        // An object or handle declared with a parameterized class type
        // (`Box#(7) a;`) uses that specialization (IEEE 1800-2017 8.25), as
        // does a static member selection through one (`Box#(7)::f()`,
        // 8.25.1). A type whose actuals are not constant here (a parameter
        // of an enclosing specialization) is left to its owner's
        // specialization.
        const auto specialize_type = [&](const TypeReference& written,
                                         const std::string& context,
                                         const SourceSpanId source)
            -> std::optional<std::string> {
            // A class named through a typedef of a class specialization
            // (`C#(A)::t`, IEEE 1800-2023 6.18, 8.25.1) is the class that
            // typedef denotes in C#(A).
            std::optional<TypeBinding> denoted;
            if (written.class_identity.empty()
                && !written.qualifier.class_identity.empty()
                && written.target.target.valid()) {
                const auto errors = result_.errors.size();
                denoted = type(written, Environment { }, context, source);
                if (!denoted
                    || denoted->type.value_form != TypeForm::class_handle) {
                    discard_errors(errors);
                    return std::nullopt;
                }
                // type() specialized the class the typedef denotes, in
                // C#(A)'s environment.
                if (support::trace_enabled(support::TraceChannel::sv_class_spec)) {
                    support::trace(support::TraceChannel::sv_class_spec,
                        "class-scope owner '" + written.target.spelling
                            + "' denotes "
                            + (denoted->type.class_specialization.empty()
                                    ? std::string { "-" }
                                    : denoted->type.class_specialization));
                }
                if (!denoted->type.class_specialization.empty()) {
                    return denoted->type.class_specialization;
                }
            }
            const auto& selected = denoted ? denoted->type : written;
            if (selected.class_identity.empty()
                || selected.interface_parameter_actuals.empty()) {
                return std::nullopt;
            }
            const auto found = classes_.find(selected.class_identity);
            if (found == classes_.end()
                || !parameterized(*found->second)) {
                return std::nullopt;
            }
            std::vector<ResolvedActual> actuals;
            for (const auto& actual : selected.interface_parameter_actuals) {
                actuals.push_back({ actual.formal, actual.kind,
                    actual.expression, actual.type, std::nullopt,
                    std::nullopt, actual.source });
                normalize_type_actual(actuals.back(), *found->second,
                    actuals.size() - 1U, context);
            }
            // Nested specializations that succeeded stay materialized.
            const auto errors = result_.errors.size();
            auto identity = specialize(*found->second, actuals, source);
            if (!identity) {
                discard_errors(errors);
            }
            return identity;
        };
        for (const auto& declaration : hir_.declarations()) {
            if (!declaration.type) {
                continue;
            }
            if (auto identity = specialize_type(*declaration.type,
                    declaration_identity(declaration.id),
                    declaration.source)) {
                result_.declaration_specializations.emplace_back(
                    declaration.id, std::move(*identity));
            }
        }
        for (const auto& expression : hir_.expressions()) {
            if (expression.class_owner.empty()) {
                continue;
            }
            const auto& owner = owner_class_type(hir_, expression.class_owner.front());
            auto identity = specialize_type(
                owner, owner.class_identity, expression.source);
            // A class named without actuals denotes its default
            // specialization, where one exists (above).
            if (const auto found = classes_.find(owner.class_identity);
                !identity && owner.interface_parameter_actuals.empty()
                && found != classes_.end()
                && (!parameterized(*found->second)
                    || referenced_defaults.contains(owner.class_identity))) {
                const auto errors = result_.errors.size();
                identity = specialize(*found->second, { }, expression.source);
                if (!identity) {
                    discard_errors(errors);
                }
            }
            if (identity) {
                result_.expression_specializations.emplace_back(
                    expression.id, std::move(*identity));
            }
        }

        std::vector<ClassSpecializationRequest> ordered {
            requests.begin(), requests.end()
        };
        std::ranges::stable_sort(ordered, [](const auto& left,
                                            const auto& right) {
            return std::tuple { left.declaration_identity, left.source }
                < std::tuple { right.declaration_identity, right.source };
        });
        for (const auto& request : ordered) {
            const auto found = classes_.find(request.declaration_identity);
            if (found == classes_.end()) {
                report(ClassSpecializationErrorKind::unknown_declaration,
                    request.declaration_identity, request.source,
                    "unknown compiled class declaration '"
                        + request.declaration_identity + "'");
                continue;
            }
            std::vector<ResolvedActual> actuals;
            actuals.reserve(request.actuals.size());
            for (const auto& actual : request.actuals) {
                actuals.push_back({ actual.formal, actual.kind,
                    actual.expression, actual.type, std::nullopt,
                    std::nullopt, actual.source });
                normalize_type_actual(actuals.back(), *found->second,
                    actuals.size() - 1U, request.declaration_identity);
            }
            (void)specialize(*found->second, actuals, request.source);
        }

        for (auto& specialization : result_.specializations) {
            specialization.default_specialization
                = default_identities.contains(
                    specialization.specialization_identity);
        }
        std::ranges::sort(result_.specializations,
            {}, &ClassSpecialization::specialization_identity);
        std::ranges::sort(result_.errors, [](const auto& left,
                                            const auto& right) {
            return std::tuple { left.declaration_identity, left.source,
                       left.kind, left.message }
                < std::tuple { right.declaration_identity, right.source,
                      right.kind, right.message };
        });
        result_.errors.erase(std::unique(
            result_.errors.begin(), result_.errors.end()),
            result_.errors.end());
        materialized_.clear();
        for (std::size_t index { };
            index < result_.specializations.size(); ++index) {
            materialized_.emplace(
                result_.specializations[index].specialization_identity,
                index);
        }
    }

private:
    // Drops the errors of a speculative specialization.
    // An error of an actual that holds whatever context specializes the
    // class (an unknown, duplicate, mixed, missing or wrong-kind actual, or
    // one that reads a data object) is reported even where a speculative
    // specialization is dropped; an actual that only does not fold here (a
    // parameter of an enclosing specialization or module instance) is left
    // to that specialization (IEEE 1800-2023 8.25, 6.20.2, 23.3.2).
    [[nodiscard]] static bool context_independent(
        const ClassSpecializationErrorKind kind) noexcept
    {
        switch (kind) {
        case ClassSpecializationErrorKind::unknown_parameter:
        case ClassSpecializationErrorKind::duplicate_parameter:
        case ClassSpecializationErrorKind::mixed_parameter_style:
        case ClassSpecializationErrorKind::missing_parameter:
        case ClassSpecializationErrorKind::incompatible_actual:
        case ClassSpecializationErrorKind::nonconstant_actual:
        case ClassSpecializationErrorKind::nonconstant_default:
            return true;
        default:
            return false;
        }
    }

    void discard_errors(const std::size_t size)
    {
        const auto first = result_.errors.begin()
            + static_cast<std::ptrdiff_t>(size);
        result_.errors.erase(std::remove_if(first, result_.errors.end(),
                                 [](const ClassSpecializationError& error) {
                                     return !context_independent(error.kind);
                                 }),
            result_.errors.end());
    }

    // Whether an expression reads a data object (a variable, net or port),
    // so it is no constant expression in any context (IEEE 1800-2023
    // 11.2.1, 6.20.2).
    [[nodiscard]] bool reads_data_object(const ExpressionId root) const
    {
        std::vector<ExpressionId> pending { root };
        std::unordered_set<std::uint32_t> seen;
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            if (!seen.insert(id.value()).second) {
                continue;
            }
            const auto* node = record_for(expressions_, id);
            if (node == nullptr) {
                continue;
            }
            if (node->referenced_name && node->referenced_name->selected) {
                const auto* named = record_for(
                    declarations_, *node->referenced_name->selected);
                if (named != nullptr
                    && (named->form == DeclarationForm::variable
                        || named->form == DeclarationForm::net
                        || named->form == DeclarationForm::port)) {
                    return true;
                }
            }
            pending.insert(
                pending.end(), node->operands.begin(), node->operands.end());
        }
        return false;
    }

    void report(const ClassSpecializationErrorKind kind,
        std::string identity, const SourceSpanId source,
        std::string message)
    {
        result_.errors.push_back(
            { kind, std::move(identity), source, std::move(message) });
    }

    const ClassDeclaration* class_for(const std::string_view identity) const
    {
        const auto found = classes_.find(std::string { identity });
        return found == classes_.end() ? nullptr : found->second;
    }

    // The formals a specialization of `declaration` binds: a nested class
    // uses the parameters of its enclosing classes (IEEE 1800-2017 8.23),
    // so it has one specialization per enclosing specialization. The
    // enclosing classes' formals come first, outermost first.
    std::vector<const ClassParameter*> class_formals(
        const ClassDeclaration& declaration) const
    {
        std::vector<const ClassDeclaration*> enclosing;
        for (const auto* current = class_for(declaration.enclosing_identity);
            current != nullptr && enclosing.size() < 32U;
            current = class_for(current->enclosing_identity)) {
            enclosing.push_back(current);
        }
        std::vector<const ClassParameter*> result;
        for (const auto* owner : enclosing | std::views::reverse) {
            for (const auto& parameter : owner->parameters) {
                result.push_back(&parameter);
            }
        }
        for (const auto& parameter : declaration.parameters) {
            result.push_back(&parameter);
        }
        return result;
    }

    bool parameterized(const ClassDeclaration& declaration) const
    {
        return !class_formals(declaration).empty();
    }

    // The class a relation naming a type parameter of `owner` binds
    // (`class C #(type B = Base) extends B`, IEEE 1800-2017 8.25), in
    // `environment` or, without one, the parameter's default.
    std::optional<TypeReference> relation_parameter(
        const ClassRelation& relation, const ClassDeclaration& owner,
        const Environment* environment) const
    {
        if (!relation.declaration_identity.empty()
            || !relation.actuals.empty()) {
            return std::nullopt;
        }
        const auto parameter = std::ranges::find(
            owner.parameters, relation.name, &ClassParameter::name);
        if (parameter == owner.parameters.end()
            || !parameter->type_parameter) {
            return std::nullopt;
        }
        if (environment != nullptr) {
            const auto* member = record_for(
                declarations_, parameter->declaration);
            if (member == nullptr || !member->declared_type) {
                return std::nullopt;
            }
            const auto bound = environment->types.find(*member->declared_type);
            if (bound == environment->types.end()
                || bound->second.type.class_identity.empty()) {
                return std::nullopt;
            }
            return bound->second.type;
        }
        if (parameter->default_type
            && !parameter->default_type->class_identity.empty()) {
            return parameter->default_type;
        }
        return std::nullopt;
    }

    const ClassDeclaration* relation_target(const ClassRelation& relation,
        const ClassDeclaration& owner,
        const Environment* environment = nullptr)
    {
        if (const auto bound = relation_parameter(
                relation, owner, environment)) {
            if (const auto* declaration = class_for(bound->class_identity)) {
                return declaration;
            }
        }
        if (!relation.declaration_identity.empty()) {
            if (const auto* declaration = class_for(
                    relation.declaration_identity)) {
                return declaration;
            }
            report(ClassSpecializationErrorKind::incompatible_relation,
                class_declaration_identity(owner), relation.source,
                "class relation '" + relation.name
                    + "' does not resolve to a compiled class");
            return nullptr;
        }
        // The classes the old identity-order walk matched (name, identity
        // or `::` suffix), each once; two of them are an ambiguity.
        const auto matched = matching_classes(relation_name_path(relation), true);
        if (matched.size() > 1U) {
            report(ClassSpecializationErrorKind::incompatible_relation,
                class_declaration_identity(owner), relation.source,
                "class relation '" + relation.name + "' is ambiguous");
            return nullptr;
        }
        const ClassDeclaration* selected
            = matched.empty() ? nullptr : matched.front();
        if (selected == nullptr) {
            report(ClassSpecializationErrorKind::incompatible_relation,
                class_declaration_identity(owner), relation.source,
                "class relation '" + relation.name
                    + "' does not resolve to a compiled class");
        }
        return selected;
    }

    // The distinct classes whose identity's identifiers equal or end with
    // `spelling`'s (and, with `by_name`, whose name an unscoped `spelling`
    // is).
    std::vector<const ClassDeclaration*> matching_classes(
        const support::ScopedName& spelling, const bool by_name) const
    {
        std::vector<const ClassDeclaration*> matched;
        const auto add = [&](const ClassDeclaration* declaration) {
            if (std::ranges::find(matched, declaration) == matched.end()) {
                matched.push_back(declaration);
            }
        };
        if (by_name && !spelling.empty() && !spelling.scoped()) {
            if (const auto found = classes_by_name_.find(
                    std::string_view { spelling.last() });
                found != classes_by_name_.end()) {
                for (const auto* declaration : found->second) {
                    add(declaration);
                }
            }
        }
        if (const auto found = class_suffixes_.find(spelling);
            found != class_suffixes_.end()) {
            for (const auto* declaration : found->second) {
                add(declaration);
            }
        }
        return matched;
    }

    // An expression of the design or an interned constant.
    const Expression* expression_record(const ExpressionId id) const
    {
        if (const auto* record = record_for(expressions_, id)) {
            return record;
        }
        return hir_.find_interned_constant(id);
    }

    // The real type (`real`, `shortreal` or `realtime`) a parameter type is
    // after typedef resolution, also through a type parameter the class's
    // environment binds (IEEE 1800-2023 6.12, 6.18, 6.20.2, 8.25); `none` for
    // any other type.
    support::SystemVerilogBuiltinType real_family(
        const TypeReference& type, const Environment& environment) const
    {
        std::set<TypeId> active;
        const TypeReference* current = &type;
        for (;;) {
            if (!current->target.target.valid()) {
                if (support::systemverilog_real_family(current->builtin)) {
                    return current->builtin;
                }
                return support::SystemVerilogBuiltinType::none;
            }
            const auto id = current->target.target;
            if (!active.insert(id).second) {
                return support::SystemVerilogBuiltinType::none;
            }
            if (const auto bound = environment.types.find(id);
                bound != environment.types.end()) {
                current = &bound->second.type;
                continue;
            }
            const auto* definition = record_for(types_, id);
            if (definition == nullptr) {
                return support::SystemVerilogBuiltinType::none;
            }
            current = &definition->base;
        }
    }

    void fold_real_to_pool(ValueBinding& folded) const
    {
        folded.display = support::systemverilog_real_text(*folded.real);
        folded.canonical = real_canonical(*folded.real);
        folded.expression = hir_.intern_constant(
            ExpressionKind::integer_literal, folded.display);
        folded.context.clear();
    }

    // A value folded from operators over other values has no literal of its
    // own: it is bound to the pool's literal for the value, so the binding
    // reads the same in every unit (IEEE 1800-2023 8.25).
    void fold_to_pool(ValueBinding& folded) const
    {
        folded.display = std::to_string(*folded.integer);
        folded.canonical = "integer:" + folded.display;
        folded.expression = hir_.intern_constant(
            ExpressionKind::integer_literal, folded.display);
        folded.context.clear();
    }

    std::optional<ValueBinding> value(
        const ExpressionId id, const Environment& environment,
        const std::string_view owner, const SourceSpanId source,
        std::set<ExpressionId>& active)
    {
        if (const auto found = environment.instance_actuals.find(id);
            found != environment.instance_actuals.end()) {
            return found->second;
        }
        const auto* expression = expression_record(id);
        if (expression == nullptr || !active.insert(id).second) {
            report(ClassSpecializationErrorKind::unresolved_constant,
                std::string { owner }, source,
                "class parameter expression does not resolve to acyclic HIR");
            return std::nullopt;
        }
        const auto release = [&] { active.erase(id); };
        // `C#(7)::b`: a parameter of another specialization has its value
        // there (IEEE 1800-2017 8.25.1).
        if (expression->kind == ExpressionKind::class_static_property
            && (!expression->class_owner.empty() || expression->class_receiver)) {
            if (auto selected = owner_parameter_value(
                    *expression, environment, owner, active)) {
                release();
                return selected;
            }
        }
        if (expression->referenced_name
            && expression->referenced_name->selected) {
            const auto replacement = environment.values.find(
                *expression->referenced_name->selected);
            if (replacement != environment.values.end()) {
                release();
                auto bound = replacement->second;
                if (bound.expression) {
                    bound.context.emplace_back(
                        *expression->referenced_name->selected,
                        *bound.expression);
                }
                return bound;
            }
            // A class parameter has a value only in a specialization.
            if (class_parameters_.contains(
                    *expression->referenced_name->selected)) {
                release();
                report(ClassSpecializationErrorKind::unresolved_constant,
                    std::string { owner }, expression->source,
                    "class parameter '" + expression->text
                        + "' is not bound here");
                return std::nullopt;
            }
            const auto* declaration = record_for(
                declarations_, *expression->referenced_name->selected);
            if (declaration != nullptr && declaration->initializer
                && (declaration->form == DeclarationForm::parameter
                    || declaration->form
                        == DeclarationForm::local_parameter)) {
                auto resolved = value(*declaration->initializer,
                    environment, owner, declaration->source, active);
                release();
                return resolved;
            }
            // A class localparam names its initializer's value in the
            // specialization (IEEE 1800-2017 8.25).
            if (const auto property = parameter_properties_.find(
                    *expression->referenced_name->selected);
                property != parameter_properties_.end()) {
                auto resolved = value(property->second, environment, owner,
                    expression->source, active);
                if (resolved) {
                    resolved->context.emplace_back(
                        property->first, property->second);
                }
                release();
                return resolved;
            }
        }

        ValueBinding resolved;
        resolved.display = expression->decoded_string.value_or(
            expression->text);
        resolved.expression = id;
        if (expression->kind == ExpressionKind::integer_literal
            && expression->decimal_literal
            && expression->decimal_literal->kind == DecimalLiteralKind::real) {
            // A real literal: the double nearest its decimal digits.
            const auto& decimal = *expression->decimal_literal;
            resolved.real = std::strtod((decimal.digits + "e"
                + std::to_string(decimal.decimal_exponent)).c_str(), nullptr);
            resolved.display = support::systemverilog_real_text(*resolved.real);
            resolved.canonical = real_canonical(*resolved.real);
            release();
            return resolved;
        }
        if (expression->kind == ExpressionKind::integer_literal) {
            resolved.integer = integer_literal(expression->text);
            if (!resolved.integer) {
                release();
                report(ClassSpecializationErrorKind::unresolved_constant,
                    std::string { owner }, expression->source,
                    "class integer actual '" + expression->text
                        + "' is not a normalized plain literal");
                return std::nullopt;
            }
            resolved.canonical = "integer:" + std::to_string(
                *resolved.integer);
            release();
            return resolved;
        }
        if (expression->kind == ExpressionKind::boolean_literal) {
            if (expression->text == "true" || expression->text == "1") {
                resolved.boolean = true;
            } else if (expression->text == "false"
                || expression->text == "0") {
                resolved.boolean = false;
            } else {
                release();
                report(ClassSpecializationErrorKind::unresolved_constant,
                    std::string { owner }, expression->source,
                    "class boolean actual is not normalized");
                return std::nullopt;
            }
            resolved.canonical = *resolved.boolean
                ? "boolean:true" : "boolean:false";
            release();
            return resolved;
        }
        if (expression->kind == ExpressionKind::string_literal) {
            resolved.canonical = "string:" + encoded(resolved.display);
            release();
            return resolved;
        }
        if (expression->kind == ExpressionKind::logic_literal) {
            resolved.canonical = "logic:" + encoded(expression->text);
            release();
            return resolved;
        }
        // The real math functions of IEEE 1800-2023 20.8.2 and the real
        // conversions of 20.5 are constant functions (11.2.1) when their
        // arguments are constant.
        if (expression->kind == ExpressionKind::call
            && expression->call_kind == semantic::sv::CallKind::system
            && !expression->operands.empty()
            && expression->operands.size() <= 2U) {
            static const std::map<std::string_view, double (*)(double)>
                unary_functions {
                    { "$ln", [](double x) { return std::log(x); } },
                    { "$log10", [](double x) { return std::log10(x); } },
                    { "$exp", [](double x) { return std::exp(x); } },
                    { "$sqrt", [](double x) { return std::sqrt(x); } },
                    { "$floor", [](double x) { return std::floor(x); } },
                    { "$ceil", [](double x) { return std::ceil(x); } },
                    { "$sin", [](double x) { return std::sin(x); } },
                    { "$cos", [](double x) { return std::cos(x); } },
                    { "$tan", [](double x) { return std::tan(x); } },
                    { "$asin", [](double x) { return std::asin(x); } },
                    { "$acos", [](double x) { return std::acos(x); } },
                    { "$atan", [](double x) { return std::atan(x); } },
                    { "$sinh", [](double x) { return std::sinh(x); } },
                    { "$cosh", [](double x) { return std::cosh(x); } },
                    { "$tanh", [](double x) { return std::tanh(x); } },
                    { "$asinh", [](double x) { return std::asinh(x); } },
                    { "$acosh", [](double x) { return std::acosh(x); } },
                    { "$atanh", [](double x) { return std::atanh(x); } },
                    { "$itor", [](double x) { return x; } },
                };
            static const std::map<std::string_view, double (*)(double, double)>
                binary_functions {
                    { "$pow", [](double x, double y) { return std::pow(x, y); } },
                    { "$atan2",
                        [](double x, double y) { return std::atan2(x, y); } },
                    { "$hypot",
                        [](double x, double y) { return std::hypot(x, y); } },
                };
            const auto real_operand = [&](const ExpressionId operand)
                -> std::optional<double> {
                const auto folded = value(operand, environment, owner,
                    expression->source, active);
                if (!folded) {
                    return std::nullopt;
                }
                resolved.context.insert(resolved.context.end(),
                    folded->context.begin(), folded->context.end());
                if (folded->real) {
                    return folded->real;
                }
                if (folded->integer) {
                    return static_cast<double>(*folded->integer);
                }
                return std::nullopt;
            };
            const auto unary_function = unary_functions.find(expression->text);
            const auto binary_function = binary_functions.find(expression->text);
            if (unary_function != unary_functions.end()
                && expression->operands.size() == 1U) {
                if (const auto x = real_operand(expression->operands.front())) {
                    resolved.real = unary_function->second(*x);
                }
            } else if (binary_function != binary_functions.end()
                && expression->operands.size() == 2U) {
                const auto x = real_operand(expression->operands[0]);
                const auto y = real_operand(expression->operands[1]);
                if (x && y) {
                    resolved.real = binary_function->second(*x, *y);
                }
            } else if (expression->system_tf == support::SystemTf::rtoi
                && expression->operands.size() == 1U) {
                if (const auto x = real_operand(expression->operands.front())) {
                    resolved.integer = static_cast<std::int64_t>(std::trunc(*x));
                    fold_to_pool(resolved);
                    release();
                    return resolved;
                }
            }
            if (resolved.real) {
                fold_real_to_pool(resolved);
                release();
                return resolved;
            }
        }
        if (expression->kind == ExpressionKind::unary
            && expression->operands.size() == 1U) {
            const auto operand = value(
                expression->operands.front(), environment, owner,
                expression->source, active);
            if (operand && operand->real
                && (expression->text == "+" || expression->text == "-")) {
                resolved.real = expression->text == "-" ? -*operand->real
                                                        : *operand->real;
                fold_real_to_pool(resolved);
                release();
                return resolved;
            }
            if (operand && operand->integer) {
                resolved.context = operand->context;
                if (expression->text == "+") {
                    resolved.integer = *operand->integer;
                } else if (expression->text == "-") {
                    resolved.integer = -*operand->integer;
                } else if (expression->text == "~") {
                    resolved.integer = ~*operand->integer;
                }
                if (resolved.integer) {
                    fold_to_pool(resolved);
                    release();
                    return resolved;
                }
            }
        }
        if (expression->kind == ExpressionKind::binary
            && expression->operands.size() == 2U) {
            const auto left = value(expression->operands[0], environment,
                owner, expression->source, active);
            const auto right = value(expression->operands[1], environment,
                owner, expression->source, active);
            if (left && right && (left->real || right->real)
                && (left->real || left->integer)
                && (right->real || right->integer)) {
                const auto lhs = left->real
                    ? *left->real : static_cast<double>(*left->integer);
                const auto rhs = right->real
                    ? *right->real : static_cast<double>(*right->integer);
                if (expression->text == "+")
                    resolved.real = lhs + rhs;
                else if (expression->text == "-")
                    resolved.real = lhs - rhs;
                else if (expression->text == "*")
                    resolved.real = lhs * rhs;
                else if (expression->text == "/")
                    resolved.real = lhs / rhs;
                if (resolved.real) {
                    fold_real_to_pool(resolved);
                    release();
                    return resolved;
                }
            }
            if (left && right && left->integer && right->integer) {
                resolved.context = left->context;
                resolved.context.insert(resolved.context.end(),
                    right->context.begin(), right->context.end());
                const auto lhs = *left->integer;
                const auto rhs = *right->integer;
                if (expression->text == "+")
                    resolved.integer = lhs + rhs;
                else if (expression->text == "-")
                    resolved.integer = lhs - rhs;
                else if (expression->text == "*")
                    resolved.integer = lhs * rhs;
                else if (expression->text == "/" && rhs != 0)
                    resolved.integer = lhs / rhs;
                else if (expression->text == "%" && rhs != 0)
                    resolved.integer = lhs % rhs;
                else if (expression->text == "<<" && rhs >= 0 && rhs < 64)
                    resolved.integer = static_cast<std::int64_t>(
                        static_cast<std::uint64_t>(lhs)
                        << static_cast<unsigned>(rhs));
                else if (expression->text == ">>" && rhs >= 0 && rhs < 64)
                    resolved.integer = lhs >> static_cast<unsigned>(rhs);
                if (resolved.integer) {
                    fold_to_pool(resolved);
                    release();
                    return resolved;
                }
            }
        }
        // An unpacked array or structure pattern (`'{8'd3, 8'd200}`) is
        // the sequence of its folded items; the items' keys stay part of
        // its identity (IEEE 1800-2017 8.25, 10.9).
        if (expression->kind == ExpressionKind::assignment_pattern
            && !expression->associations.empty()) {
            std::string items;
            for (const auto& association : expression->associations) {
                const auto item = value(association.value, environment,
                    owner, expression->source, active);
                if (!item) {
                    release();
                    return std::nullopt;
                }
                resolved.context.insert(resolved.context.end(),
                    item->context.begin(), item->context.end());
                std::string key { association.choice_spelling };
                if (association.choice_marker
                        == support::ExpressionMarker::key
                    && association.choices.size() == 1U) {
                    const auto* choice = record_for(
                        expressions_, association.choices.front());
                    key = choice != nullptr ? choice->text : std::string { };
                    if (key.empty()) {
                        release();
                        return std::nullopt;
                    }
                }
                // The choice's kind keeps a keyed choice apart from a named
                // one of the same text.
                items += std::to_string(static_cast<unsigned>(
                             association.choice_marker))
                    + ':' + encoded(key) + '=' + encoded(item->canonical)
                    + ';';
            }
            resolved.canonical = "pattern:{" + items + "}";
            release();
            return resolved;
        }
        // A cast to an integer atom type or to a width (`int'(42)`,
        // `byte'(8)`, `4'(9)`) is a constant expression of its operand's
        // value converted to that type (IEEE 1800-2023 6.24.1, 8.25).
        if (expression->kind == ExpressionKind::call
            && expression->marker == support::ExpressionMarker::sv_cast
            && expression->operands.size() == 1U) {
            const std::string_view name { expression->marker_argument };
            using Builtin = support::SystemVerilogBuiltinType;
            const auto builtin = expression->cast_target
                    == support::SystemVerilogCastTarget::builtin
                ? expression->cast_builtin
                : Builtin::none;
            std::optional<std::pair<unsigned, bool>> target;
            if (builtin == Builtin::byte) {
                target = std::pair { 8U, true };
            } else if (builtin == Builtin::shortint) {
                target = std::pair { 16U, true };
            } else if (builtin == Builtin::int_type
                || builtin == Builtin::integer) {
                target = std::pair { 32U, true };
            } else if (builtin == Builtin::longint) {
                target = std::pair { 64U, true };
            } else if (expression->cast_target
                    == support::SystemVerilogCastTarget::size
                && !name.empty()
                && std::ranges::all_of(name, [](const char character) {
                       return character >= '0' && character <= '9';
                   })
                && name.size() <= 2U) {
                const auto width = static_cast<unsigned>(
                    std::stoul(std::string { name }));
                if (width > 0U && width <= 64U) {
                    target = std::pair { width, false };
                }
            }
            const auto operand = target
                ? value(expression->operands.front(), environment, owner,
                      expression->source, active)
                : std::nullopt;
            // A real operand converts by rounding to the nearest integer,
            // ties away from zero (6.12.2).
            std::optional<std::int64_t> integral;
            if (operand && operand->real) {
                if (std::isfinite(*operand->real)
                    && std::fabs(*operand->real) < 9.2e18) {
                    integral = std::llround(*operand->real);
                }
            } else if (operand) {
                integral = operand->integer;
            }
            if (integral && (target->second || *integral >= 0)) {
                auto bits = static_cast<std::uint64_t>(*integral);
                if (target->first < 64U) {
                    const auto mask
                        = (std::uint64_t { 1 } << target->first) - 1U;
                    bits &= mask;
                    if (target->second
                        && (bits >> (target->first - 1U)) != 0U) {
                        bits |= ~mask;
                    }
                }
                resolved.context = operand->context;
                resolved.integer = static_cast<std::int64_t>(bits);
                fold_to_pool(resolved);
                release();
                return resolved;
            }
        }
        release();
        report(ClassSpecializationErrorKind::unresolved_constant,
            std::string { owner }, expression->source,
            "class parameter actual was not folded to a literal");
        return std::nullopt;
    }

    std::optional<ValueBinding> owner_parameter_value(
        const Expression& expression, const Environment& environment,
        const std::string_view owner, std::set<ExpressionId>& active)
    {
        // The class the scope names, or the handle's declared type does.
        auto selected_type = expression.class_receiver
            ? systemverilog_expression_type(
                  expression_type_context(environment, owner, expression.source),
                  *expression.class_receiver)
            : std::optional { owner_class_type(hir_, expression.class_owner.front()) };
        if (!selected_type) {
            return std::nullopt;
        }
        const auto& owner_type = *selected_type;
        const auto* target = class_for(owner_type.class_identity);
        if (target == nullptr) {
            return std::nullopt;
        }
        const auto member = !expression.class_member_identity.empty()
            ? std::string_view { expression.class_member_identity }
            : expression.marker
                == support::ExpressionMarker::sv_static_property
            ? std::string_view { expression.marker_argument }
            : std::string_view { };
        const auto property = std::ranges::find(target->properties, member,
            &ClassProperty::canonical_identity);
        // A value parameter of the class is one of its formals (`D#(x)::v`,
        // IEEE 1800-2017 8.25.1): the member's identifier the marker
        // carries (gate BE R5: never a split identity).
        const auto name = support::systemverilog_symbol(
            !expression.marker_member.empty() ? expression.marker_member
            : property != target->properties.end() ? property->name
                                                   : std::string { });
        const auto formal = std::ranges::find_if(target->parameters,
            [&](const ClassParameter& parameter) {
                return !parameter.type_parameter && parameter.symbol == name;
            });
        const bool constant_property = property != target->properties.end()
            && property->parameter && property->initializer;
        if (!constant_property && formal == target->parameters.end()) {
            return std::nullopt;
        }
        const auto errors = result_.errors.size();
        const auto identity = nested_specialization(
            *target, owner_type, environment, owner, expression.source);
        const auto selected = identity
            ? environments_.find(*identity)
            : environments_.end();
        if (selected == environments_.end()) {
            discard_errors(errors);
            return std::nullopt;
        }
        // A class value parameter is bound in that environment; a
        // localparam folds from its initializer there.
        const auto declaration = constant_property
            ? property->declaration : formal->declaration;
        if (const auto bound = selected->second.values.find(declaration);
            bound != selected->second.values.end()) {
            return bound->second;
        }
        if (!constant_property) {
            if (!formal->default_value) {
                discard_errors(errors);
                return std::nullopt;
            }
            auto resolved = value(*formal->default_value, selected->second,
                *identity, expression.source, active);
            if (!resolved) {
                discard_errors(errors);
            }
            return resolved;
        }
        auto resolved = value(*property->initializer, selected->second,
            *identity, expression.source, active);
        if (!resolved) {
            discard_errors(errors);
        }
        return resolved;
    }

    std::optional<ValueBinding> value(const ExpressionId id,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        std::set<ExpressionId> active;
        return value(id, environment, owner, source, active);
    }

    // A declaration's identity as identifiers: library, unit, the named
    // scopes enclosing it, its name (gate BE R5).
    support::ScopedName declaration_path(const DeclarationId id) const
    {
        const auto* declaration = record_for(declarations_, id);
        if (declaration == nullptr || !declaration->scope.valid()
            || declaration->scope.value()
                >= semantics_.scopes().size()) {
            return { };
        }
        std::vector<std::string_view> scopes;
        auto scope = std::optional<ScopeId> { declaration->scope };
        const auto unit_id = semantics_.scopes()[
            declaration->scope.value()].unit;
        if (!unit_id.valid()
            || unit_id.value() >= semantics_.units().size()) {
            return { };
        }
        const auto& unit = semantics_.units()[unit_id.value()];
        while (scope && *scope != unit.scope) {
            if (!scope->valid()
                || scope->value() >= semantics_.scopes().size()) {
                return { };
            }
            const auto& current = semantics_.scopes()[scope->value()];
            if (!current.name.empty()) {
                scopes.push_back(current.name);
            }
            scope = current.parent;
        }
        support::ScopedName path { {
            unit.library.empty() ? std::string { "work" } : unit.library,
            unit.name } };
        for (auto item = scopes.rbegin(); item != scopes.rend(); ++item) {
            path.components.emplace_back(*item);
        }
        path.components.push_back(declaration->name);
        return path;
    }

    // declaration_path spelled: an owner identity, its identifiers kept
    // for owner_path.
    std::string declaration_identity(const DeclarationId id) const
    {
        auto path = declaration_path(id);
        if (path.empty()) {
            return { };
        }
        auto identity = support::spelled(path);
        identity_paths_.try_emplace(identity, std::move(path));
        return identity;
    }

    // An owner identity's identifiers: a class's, a declaration's, else
    // the identity as one opaque identifier (gate BE R5).
    support::ScopedName owner_path(const std::string_view owner) const
    {
        if (const auto* declaration = class_for(owner)) {
            return class_declaration_path(*declaration);
        }
        if (const auto found = identity_paths_.find(owner);
            found != identity_paths_.end()) {
            return found->second;
        }
        return owner.empty() ? support::ScopedName { }
                             : support::scoped_name(std::string { owner });
    }

    // The class whose class_declaration_path is `path`.
    const ClassDeclaration* class_by_path(const support::ScopedName& path) const
    {
        const auto found = classes_by_path_.find(path);
        return found == classes_by_path_.end() ? nullptr : found->second;
    }

    std::string type_identity(const TypeReference& type) const
    {
        std::ostringstream identity;
        // A class type is its class, or the specialization its actuals
        // select, however a unit spelled it and whatever handle width that
        // unit recorded: an explicit class actual and the same class as a
        // type parameter's default make one specialization (IEEE 1800-2023
        // 6.22.1, 8.25), within a unit and across separately compiled ones.
        if (type.value_form == TypeForm::class_handle
            && !type.class_identity.empty() && !type.container_form
            && type.unpacked_dimensions.empty()
            && type.container_element_types.empty()
            && !type.associative_index && !type.packed_range
            && !type.virtual_interface && type.interface_type.empty()) {
            const auto* target = class_for(type.class_identity);
            identity << "class-type:"
                     << encoded(target != nullptr
                             ? class_declaration_identity(*target)
                             : type.class_identity);
            if (!type.class_specialization.empty()) {
                identity << ":specialization="
                         << encoded(type.class_specialization);
            }
            for (const auto& actual : type.interface_parameter_actuals) {
                identity << ":interface-actual="
                         << encoded(actual.formal.value_or(std::string { }));
                if (actual.expression) {
                    identity << ":expression="
                             << actual.expression->value();
                } else if (actual.type) {
                    identity << ":type="
                             << encoded(type_identity(*actual.type));
                } else {
                    identity << ":default";
                }
            }
            return identity.str();
        }
        std::string target_identity = type.target.spelling;
        // The HIR type record that identifies an anonymous type.
        std::optional<std::uint32_t> anonymous_type;
        if (type.target.target.valid()) {
            const auto* definition = record_for(types_, type.target.target);
            if (definition != nullptr) {
                target_identity = declaration_identity(
                    definition->declaration);
                // An anonymous structure or union type (`struct {int a;}
                // s;`) is identified by its HIR type record.
                if (target_identity.empty()) {
                    anonymous_type = type.target.target.value();
                }
            }
        }
        // Built-in packed integral types are identified by their semantic
        // profile below, not by the source keyword which introduced them.
        // In particular, `reg [N:0]` and `logic [N:0]` are the same
        // four-state variable data type.  Net kind remains independently
        // represented by systemverilog_net_type.
        if (!type.target.target.valid()
            && type.value_form == TypeForm::packed_integral
            && type.class_identity.empty()
            && type.interface_type.empty()
            && !type.container_form) {
            // The state of the type is part of the key below.
            target_identity.clear();
        }
        identity << "type:" << encoded(target_identity) << ':';
        // An anonymous type is keyed by its HIR record, as a field of its own
        // beside the (empty) name.
        if (anonymous_type) {
            identity << "anonymous-record=" << *anonymous_type << ':';
        }
        if (type.value_form) {
            identity << static_cast<unsigned>(*type.value_form);
        } else {
            identity << "none";
        }
        identity << ":class=" << encoded(type.class_identity)
                 << ":virtual-interface=" << type.virtual_interface
                 << ":interface=" << encoded(type.interface_type)
                 << ":modport=" << encoded(type.interface_modport)
                 << ":net=" << encoded(type.systemverilog_net_type)
                 << ":resolution="
                 << encoded(type.systemverilog_resolution_function)
                 << ":signed=" << type.signed_value
                 << ":four-state=" << type.four_state << ":width=";
        if (type.executable_width) {
            identity << *type.executable_width;
        } else {
            identity << "none";
        }
        for (const auto& actual : type.interface_parameter_actuals) {
            identity << ":interface-actual="
                     << encoded(actual.formal.value_or(std::string { }));
            if (actual.expression) {
                identity << ":expression="
                         << actual.expression->value();
            } else if (actual.type) {
                identity << ":type="
                         << encoded(type_identity(*actual.type));
            } else {
                identity << ":default";
            }
        }
        for (const auto& class_owner : type.class_owner) {
            identity << ":class-owner=" << encoded(type_identity(class_owner));
        }
        const auto append_range = [&](const PackedRange& range) {
            identity << ":range=";
            if (range.left && range.right) {
                identity << *range.left << ':' << *range.right << ':'
                         << range.descending;
            } else {
                identity << "unresolved";
            }
        };
        if (type.packed_range) {
            append_range(*type.packed_range);
        }
        identity << ":container=";
        if (type.container_form) {
            identity << static_cast<unsigned>(*type.container_form);
        } else {
            identity << "none";
        }
        if (type.associative_index) {
            identity << ":index="
                     << encoded(type.associative_index->spelling);
        }
        for (const auto& dimension : type.unpacked_dimensions) {
            append_range(dimension);
        }
        for (const auto& element : type.container_element_types) {
            identity << ":element=" << encoded(type_identity(element));
        }
        return identity.str();
    }

    bool resolve_range(PackedRange& range, const Environment& environment,
        const std::string_view owner, const SourceSpanId source)
    {
        if (!range.left && range.left_expression) {
            const auto resolved = value(
                *range.left_expression, environment, owner, source);
            if (!resolved || !resolved->integer) {
                return false;
            }
            range.left = *resolved->integer;
        }
        if (!range.right && range.right_expression) {
            const auto resolved = value(
                *range.right_expression, environment, owner, source);
            if (!resolved || !resolved->integer) {
                return false;
            }
            range.right = *resolved->integer;
        }
        return range.left && range.right;
    }

    // `owner` and the classes it derives from, nearest first.
    std::vector<const ClassDeclaration*> class_chain(
        const std::string_view owner)
    {
        std::vector<const ClassDeclaration*> chain;
        const auto errors = result_.errors.size();
        for (const auto* current = class_for(owner);
            current != nullptr
            && std::ranges::find(chain, current) == chain.end();
            current = current->base
                ? relation_target(*current->base, *current)
                : nullptr) {
            chain.push_back(current);
        }
        discard_errors(errors);
        return chain;
    }

    // A typedef that a class inherits (`derived::item_t` declared in a
    // base class, IEEE 1800-2017 8.23, 8.26).
    std::optional<TypeId> inherited_typedef(
        const support::ScopedName& spelling, const std::string_view owner)
    {
        if (spelling.empty()) {
            return std::nullopt;
        }
        const std::string_view name { spelling.last() };
        std::string named_class { owner };
        if (spelling.scoped()) {
            const auto prefix = spelling.qualifier();
            const auto owner_name = owner_path(owner);
            if (owner_name != prefix
                && !(owner_name.size() > prefix.size()
                    && owner_name.ends_with(prefix))) {
                const auto matched = matching_classes(prefix, false);
                if (matched.size() != 1U) {
                    return std::nullopt;
                }
                const auto* unique = matched.front();
                named_class = class_declaration_identity(*unique);
            }
        }
        const auto symbol = support::systemverilog_symbol(name);
        for (const auto* ancestor : class_chain(named_class)) {
            for (const auto alias : ancestor->type_aliases) {
                const auto* declaration = record_for(declarations_, alias);
                if (declaration != nullptr && declaration->symbol == symbol
                    && declaration->declared_type) {
                    return declaration->declared_type;
                }
            }
        }
        return std::nullopt;
    }

    // The binding of the class type parameter `name` of `owner` or a class
    // it derives from.
    const TypeBinding* bound_type_parameter(const std::string_view name,
        const Environment& environment, const std::string_view owner)
    {
        const auto symbol = support::systemverilog_symbol(name);
        for (const auto* current : class_chain(owner)) {
            for (const auto& parameter : current->parameters) {
                if (!parameter.type_parameter || parameter.symbol != symbol) {
                    continue;
                }
                const auto* member = record_for(
                    declarations_, parameter.declaration);
                if (member == nullptr || !member->declared_type) {
                    continue;
                }
                if (const auto found
                    = environment.types.find(*member->declared_type);
                    found != environment.types.end()) {
                    return &found->second;
                }
            }
        }
        return nullptr;
    }

    // `X::name`, `X::nested::name`: the typedef that the class bound to type
    // parameter X declares (IEEE 1800-2017 8.25.1).
    std::optional<TypeId> type_parameter_scoped_typedef(
        const support::ScopedName& spelling, const Environment& environment,
        const std::string_view owner)
    {
        if (!spelling.scoped()) {
            return std::nullopt;
        }
        const auto* bound = bound_type_parameter(
            spelling.first(), environment, owner);
        if (bound == nullptr || bound->type.class_identity.empty()) {
            return std::nullopt;
        }
        // The class X is bound to, then the nested classes the middle
        // identifiers name in it.
        const auto nested = owner_path(bound->type.class_identity)
                                .joined(spelling.after(1U).qualifier());
        const auto* named_class = class_by_path(nested);
        if (named_class == nullptr) {
            return std::nullopt;
        }
        return inherited_typedef(support::scoped_name(spelling.last()),
            class_declaration_identity(*named_class));
    }

    // The innermost typedef named `name` whose scope encloses `scope`.
    const Declaration* enclosing_typedef(
        const std::string_view name, const ScopeId scope) const
    {
        const Declaration* selected { };
        for (const auto* const declaration : declarations_.records()) {
            if (declaration == nullptr) {
                continue;
            }
            if (declaration->form != DeclarationForm::typedef_declaration
                || declaration->name != name || !declaration->type
                || !scope_within(semantics_, scope, declaration->scope)) {
                continue;
            }
            if (selected == nullptr
                || scope_within(
                    semantics_, declaration->scope, selected->scope)) {
                selected = declaration;
            }
        }
        return selected;
    }

    const std::map<std::pair<support::ScopedName, std::string>,
        const TypeDefinition*>&
    type_by_path() const
    {
        if (!type_by_path_) {
            type_by_path_.emplace();
            for (const auto& type : hir_.types()) {
                type_by_path_->emplace(
                    std::pair { declaration_path(type.declaration), type.name },
                    &type);
            }
        }
        return *type_by_path_;
    }

    std::optional<TypeId> typedef_by_spelling(
        const support::ScopedName& spelling, const std::string_view owner) const
    {
        if (spelling.empty()) {
            return std::nullopt;
        }
        const std::string_view name { spelling.last() };
        // A declaration path ending in the written identifiers, one
        // identifier longer at least (gate BE R5).
        const auto ends_in_spelling = [&](const support::ScopedName& path) {
            return path.size() > spelling.size() && path.ends_with(spelling);
        };
        std::vector<const TypeDefinition*> candidates;
        const auto named = types_by_name_.find(
            support::systemverilog_symbol(name).index());
        if (named == types_by_name_.end()) {
            return std::nullopt;
        }
        for (const auto* definition : named->second) {
            if (spelling.scoped()
                && !ends_in_spelling(declaration_path(definition->declaration))) {
                continue;
            }
            candidates.push_back(definition);
        }
        if (candidates.size() == 1U) {
            return candidates.front()->id;
        }
        // The nearest enclosing scope of the owning class declares it.
        auto prefix = owner_path(owner);
        while (!candidates.empty() && prefix.scoped()) {
            prefix = prefix.qualifier();
            const auto wanted = prefix.child(std::string { name });
            // The first candidate (table order) of that identity: the
            // lazily built map keeps the first type per (path, name).
            const auto found = type_by_path().find(
                std::pair { wanted, std::string { name } });
            const bool hit = found != type_by_path().end()
                && (!spelling.scoped() || ends_in_spelling(wanted));
            if (hit) {
                return found->second->id;
            }
        }
        return std::nullopt;
    }

    // Whether typedef `definition`, selected as written by `input` through
    // the class type `bound` (`X::t`, 8.25.1), renames a type the
    // specialization `bound` names resolves (`typedef U [1:0] t`).
    bool class_scope_renames(const TypeReference& bound,
        const TypeDefinition& definition, const TypeReference& input) const
    {
        return definition.members.empty()
            && environments_.contains(bound.class_specialization)
            && !input.packed_range && input.packed_dimensions.empty();
    }

    // The type such a typedef renames, resolved in the environment of the
    // specialization `bound` names.
    std::optional<TypeBinding> class_scope_alias(const TypeReference& bound,
        const TypeDefinition& definition, const TypeReference& input,
        const SourceSpanId source)
    {
        const auto bound_environment
            = environments_.find(bound.class_specialization)->second;
        auto aliased = definition.base;
        aliased.target.source = input.target.source;
        return type(std::move(aliased), bound_environment,
            bound.class_identity, source);
    }

    // A type actual named through a type parameter of the instance being
    // lowered (ClassInstanceActual::type, `E #(V::t)`, 8.25.1): the typedef
    // of the specialization the parameter's class names there. A typedef
    // that renames a type has the canonical identity type() gives it
    // selected through a class type parameter (`C #(type X) ... E #(X::t)`);
    // a structure or union the class declares names the specialization
    // (class_scope_canonical).
    std::optional<TypeBinding> instance_type(const ClassInstanceActual& actual,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        // A type parameter of the instance named as the actual (`C #(U)`):
        // the type the instance binds it to.
        if (actual.type && !actual.scope_class) {
            return type(*actual.type, Environment { }, owner, source);
        }
        const auto* definition = record_for(types_, actual.scoped_typedef);
        if (!actual.type || !actual.scope_class || definition == nullptr) {
            return std::nullopt;
        }
        const auto scope = type(*actual.scope_class, environment, owner,
            source);
        if (!scope) {
            return std::nullopt;
        }
        TypeReference input;
        input.target.target = actual.scoped_typedef;
        input.target.source = actual.type->target.source;
        input.named = true;
        if (class_scope_renames(scope->type, *definition, input)) {
            return class_scope_alias(scope->type, *definition, input, source);
        }
        if (definition->members.empty()) {
            // A class with no specialization environment (no parameters):
            // the type it renames, as the instance resolved it.
            return type(*actual.type, Environment { }, owner, source);
        }
        auto binding = type(std::move(input), Environment { }, owner, source);
        if (!binding) {
            return std::nullopt;
        }
        if (!scope->type.class_specialization.empty()) {
            binding->canonical = class_scope_canonical(
                scope->type.class_specialization, binding->canonical);
        }
        // Resolved in the unit the class's actuals derive, so its members
        // are typed and sized there (sv::ClassScopeUnit).
        binding->type = *actual.type;
        return binding;
    }

    // The element types of a container `type()` specialized, each in the
    // same environment (`T q[$]` holds the type T is bound to).
    bool specialize_container_elements(TypeReference& container,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        for (auto& element : container.container_element_types) {
            auto bound = type(std::move(element), environment, owner, source);
            if (!bound) {
                return false;
            }
            element = std::move(bound->type);
        }
        return true;
    }

    std::optional<TypeBinding> type(TypeReference input,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        // `type(name)` denotes the declared type of the named object
        // (IEEE 1800-2017 6.23).
        if (input.type_of && !input.target.target.valid()
            && !input.packed_range && !input.executable_width
            && input.class_identity.empty() && !input.container_form
            && input.unpacked_dimensions.empty()) {
            // The one exact typer (systemverilog_expression_type), each
            // declared type specialized in this environment; a chain of
            // type operators (`var type(a) b; var type(b) c;`) is followed,
            // a cycle is not.
            if (!active_type_operators_.insert(input.type_of->value()).second) {
                return std::nullopt;
            }
            const auto context
                = expression_type_context(environment, owner, source);
            auto typed = systemverilog_expression_type(context, *input.type_of);
            active_type_operators_.erase(input.type_of->value());
            if (typed) {
                return type(std::move(*typed), environment, owner, source);
            }
        }
        // `X::T` with X a type parameter names the typedef of the class X
        // is bound to here, whatever class the analysis took X's default
        // for (IEEE 1800-2023 8.25.1).
        if (const auto written_target = type_target_path(input);
            input.class_identity.empty()
            && !input.container_form && input.unpacked_dimensions.empty()
            && written_target.scoped()) {
            if (const auto scoped = type_parameter_scoped_typedef(
                    written_target, environment, owner)) {
                // The typedef reads the parameters of the specialization
                // the type parameter is bound to, so it is resolved in that
                // specialization's environment (IEEE 1800-2023 8.25.1).
                const auto* bound = bound_type_parameter(
                    written_target.first(), environment, owner);
                const auto* definition = record_for(types_, *scoped);
                if (bound != nullptr && definition != nullptr
                    && class_scope_renames(bound->type, *definition, input)) {
                    return class_scope_alias(
                        bound->type, *definition, input, source);
                }
                if (!input.target.target.valid()) {
                    input.target.target = *scoped;
                    input.executable_width.reset();
                }
            }
        }
        // `C#(A)::t`, `c_t::t`, `q_t::c_t::t`: a typedef selected through a
        // specialization of class C (IEEE 1800-2023 6.18, 8.23, 8.25.1)
        // names the type it renames in the specialization the qualifier
        // denotes: the type of the qualifier as analysis stored it
        // (TypeReference::class_owner), typed by this same rule.
        if (input.target.target.valid() && input.class_identity.empty()
            && input.qualifier.analyzed && !input.qualifier.type_parameter
            && !input.class_owner.empty()
            && !input.container_form && input.unpacked_dimensions.empty()) {
            const auto bound = type(input.class_owner.front(), environment,
                owner, source);
            const auto* definition = record_for(types_, input.target.target);
            if (bound && definition != nullptr
                && class_scope_renames(bound->type, *definition, input)) {
                return class_scope_alias(
                    bound->type, *definition, input, source);
            }
        }
        if (input.target.target.valid()) {
            const auto replacement = environment.types.find(
                input.target.target);
            if (replacement != environment.types.end()
                && !input.packed_over_named_type && !input.container_form) {
                return replacement->second;
            }
            if (replacement != environment.types.end()
                && !input.packed_over_named_type) {
                // `T items[N]`, `T q[$]`: an unpacked array of a type
                // parameter holds elements of the type the parameter is
                // bound to here, in the shape the declaration writes (IEEE
                // 1800-2023 7.4, 8.25), as if that type were written there.
                auto bound = replacement->second.type;
                bound.container_form = input.container_form;
                bound.queue_maximum = input.queue_maximum;
                bound.associative_index = std::move(input.associative_index);
                bound.associative_index_metadata
                    = std::move(input.associative_index_metadata);
                bound.unpacked_dimensions
                    = std::move(input.unpacked_dimensions);
                bound.container_element_types
                    = std::move(input.container_element_types);
                bound.source_order = input.source_order;
                input = std::move(bound);
                if (!specialize_container_elements(
                        input, environment, owner, source)) {
                    return std::nullopt;
                }
            } else if (replacement != environment.types.end()) {
                // `U [1:0]` with U bound here: the declared dimensions come
                // before the bound type's own, which must be a packed type
                // (IEEE 1800-2023 7.4.1).
                for (auto& dimension : input.packed_dimensions) {
                    if (!resolve_range(dimension, environment, owner,
                            source)) {
                        return std::nullopt;
                    }
                }
                if (compose_packed_dimensions_over(input,
                        replacement->second.type,
                        [this](const TypeId id) {
                            return record_for(types_, id);
                        })
                    != NamedPackedDimensions::composed) {
                    report(ClassSpecializationErrorKind::unresolved_member,
                        std::string { owner }, source,
                        "packed dimensions over '" + input.target.spelling
                            + "', whose actual type is not a packed type "
                              "(IEEE 1800-2023 7.4.1)");
                    return std::nullopt;
                }
                if (input.container_form
                    && !specialize_container_elements(
                        input, environment, owner, source)) {
                    return std::nullopt;
                }
            }
            // A typedef of a class type (`typedef C#(T) this_type`) denotes
            // that class type, its actuals bound where the typedef is
            // declared (IEEE 1800-2017 6.18, 8.25). Outside its class's
            // environment its actuals must be constant.
            const auto* definition = record_for(types_, input.target.target);
            if (definition != nullptr && definition->members.empty()
                && definition->base.value_form == TypeForm::class_handle
                && !definition->base.class_identity.empty()
                && input.class_identity.empty() && !input.container_form
                && input.unpacked_dimensions.empty()) {
                const auto declared = declaration_path(
                    definition->declaration);
                const auto local = std::ranges::any_of(class_chain(owner),
                    [&](const ClassDeclaration* ancestor) {
                        const auto enclosing = class_declaration_path(*ancestor);
                        return declared.size() > enclosing.size()
                            && declared.starts_with(enclosing);
                    });
                const Environment unbound;
                auto aliased = definition->base;
                aliased.target.source = input.target.source;
                auto resolved = type(std::move(aliased),
                    local ? environment : unbound, owner, source);
                if (resolved && !local
                    && resolved->type.class_specialization.empty()
                    && !definition->base.interface_parameter_actuals
                            .empty()) {
                    report(ClassSpecializationErrorKind::unresolved_member,
                        std::string { owner }, source,
                        "class typedef '" + definition->name
                            + "' has actuals bound only in its class");
                    return std::nullopt;
                }
                return resolved;
            }
            // A typedef of a type reference (`typedef type(x) t;`, 6.18,
            // 6.23) denotes the type of x in this environment.
            if (definition != nullptr && definition->members.empty()
                && definition->base.type_of && input.class_identity.empty()
                && !input.container_form && input.unpacked_dimensions.empty()
                && !input.packed_range) {
                auto aliased = definition->base;
                aliased.target.source = input.target.source;
                return type(std::move(aliased), environment, owner, source);
            }
            // A typedef of a class type parameter, or of a type selected
            // through one (`typedef X L_t`, `localparam type L_t = X::T`),
            // denotes what the parameter is bound to in this environment
            // (IEEE 1800-2017 6.18, 8.25).
            if (definition != nullptr && definition->members.empty()
                && input.class_identity.empty() && !input.container_form
                && input.unpacked_dimensions.empty() && !input.packed_range
                && (type_parameter_types_.contains(
                        definition->base.target.target)
                    || (type_target_path(definition->base).scoped()
                        && type_parameter_scoped_typedef(
                            type_target_path(definition->base), environment,
                            owner)
                               .has_value()))) {
                auto aliased = definition->base;
                aliased.target.source = input.target.source;
                return type(std::move(aliased), environment, owner, source);
            }
        }
        if (!input.target.target.valid() && input.names_type()
            && !input.executable_width && !input.packed_range
            && input.class_identity.empty() && !input.container_form
            && input.value_form != TypeForm::class_handle
            && input.value_form != TypeForm::string) {
            // A typedef from another unit (`$unit`, a package, or the
            // enclosing module) keeps only its spelling.
            if (const auto linked = typedef_by_spelling(
                    type_target_path(input), owner)) {
                input.target.target = *linked;
            } else if (const auto inherited = inherited_typedef(
                           type_target_path(input), owner)) {
                input.target.target = *inherited;
            }
        }
        if (input.value_form == TypeForm::class_handle
            && !input.class_identity.empty()) {
            const auto* target = class_for(input.class_identity);
            if (target == nullptr) {
                report(ClassSpecializationErrorKind::unresolved_member,
                    std::string { owner }, source,
                    "class-handle type '" + input.class_identity
                        + "' does not resolve to compiled HIR");
                return std::nullopt;
            }
            // A parameterized class type names the specialization its
            // actuals select in this environment (IEEE 1800-2017 8.25).
            if (parameterized(*target)
                && input.class_specialization.empty()) {
                const auto errors = result_.errors.size();
                if (auto nested = nested_specialization(
                        *target, input, environment, owner, source)) {
                    input.class_specialization = std::move(*nested);
                }
                discard_errors(errors);
            }
            // A parameterized class named without actuals is its default
            // specialization (IEEE 1800-2017 8.25) when every parameter
            // has a default; one whose actuals select no specialization
            // is an error.
            const bool defaults
                = input.interface_parameter_actuals.empty()
                && std::ranges::all_of(class_formals(*target),
                [](const ClassParameter* parameter) {
                    return class_parameter_has_default(*parameter);
                });
            if (parameterized(*target) && !defaults
                && input.class_specialization.empty()) {
                report(ClassSpecializationErrorKind::
                        unsupported_parameterized_class_handle,
                    std::string { owner }, source,
                    "parameterized class-handle type '"
                        + input.class_identity
                        + "' has no actual-association record in compiled HIR");
                return std::nullopt;
            }
        }
        if (input.target.target.valid()
            && record_for(types_, input.target.target) == nullptr) {
            report(ClassSpecializationErrorKind::unresolved_member,
                std::string { owner }, source,
                "class member type refers to a missing HIR type record "
                    + std::to_string(input.target.target.value()) + " "
                    + input.target.spelling);
            return std::nullopt;
        }
        if (input.packed_range
            && !resolve_range(*input.packed_range,
                environment, owner, source)) {
            return std::nullopt;
        }
        for (auto& dimension : input.unpacked_dimensions) {
            if (!resolve_range(dimension, environment, owner, source)) {
                return std::nullopt;
            }
        }
        // A built-in packed integral type is its range and state, so its
        // element width is the resolved range's (or the keyword's), not
        // whatever width a use site cached: `logic [3:0]` as an explicit
        // actual and as a parameter default are one type and so one
        // specialization (IEEE 1800-2023 6.22.1, 8.25).
        if (input.value_form == TypeForm::packed_integral
            && !input.target.target.valid() && input.class_identity.empty()
            && !input.container_form && !input.packed_over_named_type) {
            if (input.packed_range && input.packed_range->left
                && input.packed_range->right) {
                const auto distance = support::index_distance(
                    *input.packed_range->left, *input.packed_range->right);
                if (distance < std::numeric_limits<std::uint64_t>::max()) {
                    input.executable_width = distance + 1U;
                }
            } else if (!input.packed_range
                && support::systemverilog_integral(input.builtin)) {
                input.executable_width
                    = support::systemverilog_builtin_width(input.builtin);
            }
        }
        // A named type is 4-state when the type it names is (IEEE 1800-2023
        // 6.18, 6.19), also a typedef of another unit linked above.
        if (!input.four_state) {
            input.four_state = named_type_four_state(input,
                [this](const TypeId id) {
                    return type_parameter_types_.contains(id)
                        ? nullptr : record_for(types_, id);
                });
        }
        TypeBinding resolved { std::move(input), { } };
        resolved.canonical = resolved.type.class_specialization.empty()
            ? type_identity(resolved.type)
            : "class{" + encoded(resolved.type.class_specialization) + "}";
        if (resolved.type.target.target.valid()) {
            const auto* definition = record_for(
                types_, resolved.type.target.target);
            if (definition == nullptr) {
                report(ClassSpecializationErrorKind::unresolved_member,
                    std::string { owner }, source,
                    "class member type has no canonical HIR identity");
                return std::nullopt;
            }
        }
        return resolved;
    }

    std::optional<std::size_t> storage_width(const TypeReference& type,
        std::set<TypeId>& active) const
    {
        // A virtual interface holds an instance handle (IEEE 1800-2017
        // 25.9).
        if (type.virtual_interface && !type.container_form) {
            return 64U;
        }
        if (type.value_form == TypeForm::class_handle
            || type.value_form == TypeForm::string || type.container_form
            || type.value_form == TypeForm::unpacked_structure
            || type.value_form == TypeForm::unpacked_union) {
            return 32U;
        }
        if (type.packed_range && type.packed_range->left
            && type.packed_range->right) {
            const auto left = *type.packed_range->left;
            const auto right = *type.packed_range->right;
            const auto distance = support::index_distance(left, right);
            if (distance >= std::numeric_limits<std::size_t>::max()) {
                return std::nullopt;
            }
            return static_cast<std::size_t>(distance + 1U);
        }
        if (type.executable_width) {
            if (*type.executable_width
                > std::numeric_limits<std::size_t>::max()) {
                return std::nullopt;
            }
            return static_cast<std::size_t>(*type.executable_width);
        }
        // A predefined integral or real type (`integer` through a typedef,
        // IEEE 1800-2017 6.11, 6.12).
        if (!type.target.target.valid()) {
            if (support::systemverilog_integral(type.builtin)) {
                return support::systemverilog_builtin_width(type.builtin);
            }
            switch (type.builtin) {
            case support::SystemVerilogBuiltinType::real:
            case support::SystemVerilogBuiltinType::realtime:
                return 64U;
            case support::SystemVerilogBuiltinType::shortreal:
                return 32U;
            default:
                break;
            }
        }
        if (!type.target.target.valid()
            || !active.insert(type.target.target).second) {
            return std::nullopt;
        }
        const auto* definition = record_for(types_, type.target.target);
        if (definition == nullptr) {
            return std::nullopt;
        }
        std::optional<std::size_t> result;
        if (!definition->members.empty()) {
            std::size_t total { };
            bool valid = true;
            for (const auto& member : definition->members) {
                const auto width = storage_width(member.type, active);
                if (!width
                    || *width > std::numeric_limits<std::size_t>::max()
                            - total) {
                    valid = false;
                    break;
                }
                total += *width;
            }
            if (valid) {
                result = total;
            }
        } else {
            result = storage_width(definition->base, active);
        }
        active.erase(type.target.target);
        return result;
    }

    std::optional<std::size_t> storage_width(
        const TypeReference& type) const
    {
        std::set<TypeId> active;
        return storage_width(type, active);
    }

    std::optional<BoundParameters> bind(
        const ClassDeclaration& declaration,
        const std::span<const ResolvedActual> actuals)
    {
        const auto identity = class_declaration_identity(declaration);
        const auto formals = class_formals(declaration);
        // Positional actuals bind the class's own formals; an enclosing
        // class's formal is bound by name.
        const auto inherited = formals.size() - declaration.parameters.size();
        std::vector<std::optional<ResolvedActual>> assigned(formals.size());
        bool named { };
        bool positional { };
        std::size_t next_positional = inherited;
        for (std::size_t index = 0; index < actuals.size(); ++index) {
            const auto& actual = actuals[index];
            std::size_t formal_index = next_positional;
            if (actual.formal) {
                const auto own = std::ranges::find(
                    declaration.parameters, *actual.formal,
                    &ClassParameter::name);
                const auto enclosing_end = formals.begin()
                    + static_cast<std::ptrdiff_t>(inherited);
                const auto enclosing = std::find_if(
                    formals.begin(), enclosing_end,
                    [&](const ClassParameter* formal) {
                        return formal->name == *actual.formal;
                    });
                if (own != declaration.parameters.end()) {
                    named = true;
                    formal_index = inherited
                        + static_cast<std::size_t>(std::distance(
                            declaration.parameters.begin(), own));
                } else if (enclosing != enclosing_end) {
                    formal_index = static_cast<std::size_t>(
                        std::distance(formals.begin(), enclosing));
                } else {
                    report(ClassSpecializationErrorKind::unknown_parameter,
                        identity, actual.source,
                        "class '" + identity + "' has no parameter named '"
                            + *actual.formal + "'");
                    return std::nullopt;
                }
            } else {
                positional = true;
                ++next_positional;
            }
            if (formal_index >= formals.size()) {
                report(ClassSpecializationErrorKind::unknown_parameter,
                    identity, actual.source,
                    "too many parameter actuals for class '" + identity + "'");
                return std::nullopt;
            }
            if (assigned[formal_index]) {
                report(ClassSpecializationErrorKind::duplicate_parameter,
                    identity, actual.source,
                    "duplicate actual for class parameter '"
                        + formals[formal_index]->name + "'");
                return std::nullopt;
            }
            assigned[formal_index] = actual;
        }
        if (named && positional) {
            report(ClassSpecializationErrorKind::mixed_parameter_style,
                identity, declaration.source,
                "named and positional class parameter actuals cannot be mixed");
            return std::nullopt;
        }

        BoundParameters result;
        std::ostringstream specialization;
        specialization << identity << '<';
        for (std::size_t index = 0; index < formals.size(); ++index) {
            const auto& parameter = *formals[index];
            const auto actual = assigned[index];
            SpecializedClassParameter retained;
            retained.declaration = parameter.declaration;
            retained.name = parameter.name;
            retained.type_parameter = parameter.type_parameter;
            retained.source = parameter.source;
            retained.origin = parameter.origin;
            if (parameter.type_parameter) {
                std::optional<TypeBinding> resolved;
                if (actual && actual->kind != ActualKind::default_value) {
                    if (actual->kind != ActualKind::type) {
                        report(ClassSpecializationErrorKind::incompatible_actual,
                            identity, actual->source,
                            "type parameter '" + parameter.name
                                + "' requires a type actual");
                        return std::nullopt;
                    }
                    resolved = actual->resolved_type;
                    if (!resolved && actual->type) {
                        resolved = type(*actual->type, result.environment,
                            identity, actual->source);
                    }
                } else if (parameter.default_type) {
                    resolved = type(*parameter.default_type,
                        result.environment, identity, parameter.source);
                }
                if (!resolved) {
                    // A type actual or default that does not resolve here
                    // may name a type of the enclosing specialization; one
                    // that is absent is missing (IEEE 1800-2023 8.25).
                    const bool given = (actual
                            && actual->kind != ActualKind::default_value)
                        || parameter.default_type;
                    report(given ? ClassSpecializationErrorKind::
                                       unresolved_constant
                                 : ClassSpecializationErrorKind::
                                       missing_parameter,
                        identity, parameter.source,
                        given ? "type actual for class parameter '"
                                + parameter.name + "' does not resolve here"
                              : "type parameter '" + parameter.name
                                + "' has no actual or default");
                    return std::nullopt;
                }
                retained.type = resolved->type;
                retained.display_identity = resolved->canonical;
                retained.canonical_identity = "type{" + resolved->canonical
                    + "}";
                const auto* member = record_for(
                    declarations_, parameter.declaration);
                if (member != nullptr && member->declared_type) {
                    result.environment.types.insert_or_assign(
                        *member->declared_type, *resolved);
                }
            } else {
                std::optional<ValueBinding> resolved;
                if (actual && actual->kind != ActualKind::default_value) {
                    if (actual->kind != ActualKind::expression) {
                        report(ClassSpecializationErrorKind::incompatible_actual,
                            identity, actual->source,
                            "value parameter '" + parameter.name
                                + "' requires an expression actual");
                        return std::nullopt;
                    }
                    resolved = actual->resolved_value;
                    if (!resolved && actual->expression) {
                        resolved = value(*actual->expression,
                            result.environment, identity, actual->source);
                    }
                } else if (parameter.default_value) {
                    resolved = value(*parameter.default_value,
                        result.environment, identity, parameter.source);
                }
                if (!resolved) {
                    // An actual or default that does not fold, or neither
                    // (IEEE 1800-2023 8.25, 6.20.2).
                    const bool given
                        = actual && actual->kind != ActualKind::default_value;
                    // One that reads a data object is no constant anywhere;
                    // one that only does not fold here is left to the
                    // context that specializes it.
                    if (given) {
                        const bool data = actual->expression
                            && reads_data_object(*actual->expression);
                        report(data ? ClassSpecializationErrorKind::
                                          nonconstant_actual
                                    : ClassSpecializationErrorKind::
                                          unresolved_constant,
                            identity, actual->source,
                            "value actual for class parameter '"
                                + parameter.name
                                + (data ? "' is not a constant expression"
                                        : "' does not fold here"));
                    } else if (parameter.default_value) {
                        const bool data
                            = reads_data_object(*parameter.default_value);
                        report(data ? ClassSpecializationErrorKind::
                                          nonconstant_default
                                    : ClassSpecializationErrorKind::
                                          unresolved_constant,
                            identity, parameter.source,
                            "default for class parameter '" + parameter.name
                                + (data ? "' is not a constant expression"
                                        : "' does not fold here"));
                    } else {
                        report(ClassSpecializationErrorKind::missing_parameter,
                            identity, parameter.source,
                            "value parameter '" + parameter.name
                                + "' has no actual or default");
                    }
                    return std::nullopt;
                }
                // A real value parameter holds its actual converted to real
                // (IEEE 1800-2023 6.20.2, 6.12.2): an integer becomes the
                // nearest double, a shortreal the nearest float.
                const auto real_kind = parameter.type
                    ? real_family(*parameter.type, result.environment)
                    : support::SystemVerilogBuiltinType::none;
                if (real_kind != support::SystemVerilogBuiltinType::none) {
                    if (!resolved->real && resolved->integer) {
                        resolved->real
                            = static_cast<double>(*resolved->integer);
                        resolved->integer.reset();
                    }
                    if (resolved->real) {
                        if (real_kind
                            == support::SystemVerilogBuiltinType::shortreal) {
                            resolved->real = static_cast<double>(
                                static_cast<float>(*resolved->real));
                        }
                        fold_real_to_pool(*resolved);
                    }
                }
                // A value parameter of an explicit integral type holds its
                // actual converted to that type, so actuals equal after
                // conversion name one specialization (IEEE 1800-2017
                // 6.20.2, 8.25).
                if (parameter.type
                    && (parameter.type->names_type()
                        || parameter.type->packed_range)) {
                    const auto* literal = resolved->expression
                        ? expression_record(*resolved->expression)
                        : nullptr;
                    std::optional<std::uint64_t> bits;
                    if (resolved->integer) {
                        bits = static_cast<std::uint64_t>(*resolved->integer);
                    } else if (literal != nullptr
                        && literal->kind == ExpressionKind::logic_literal) {
                        bits = systemverilog_based_literal_bits(literal->text);
                    }
                    const auto declared = bits
                        ? type(*parameter.type, result.environment, identity,
                              parameter.source)
                        : std::nullopt;
                    const bool integral = declared
                        && !declared->type.container_form
                        && declared->type.unpacked_dimensions.empty()
                        && declared->type.value_form != TypeForm::class_handle
                        && declared->type.value_form != TypeForm::string
                        && !support::systemverilog_real_family(
                            declared->type.builtin)
                        && declared->type.builtin
                            != support::SystemVerilogBuiltinType::string;
                    const auto width = integral
                        ? storage_width(declared->type)
                        : std::nullopt;
                    // The predefined integer types are signed (6.11).
                    const bool signed_type = declared
                        && (declared->type.signed_value
                            || support::systemverilog_builtin_default_signed(
                                declared->type.builtin));
                    if (width && *width != 0U && *width <= 64U) {
                        auto value = *bits;
                        if (*width < 64U) {
                            value &= (std::uint64_t { 1 } << *width) - 1U;
                            if (signed_type
                                && ((value >> (*width - 1U)) & 1U) != 0U) {
                                value |= ~((std::uint64_t { 1 } << *width)
                                    - 1U);
                            }
                        }
                        const auto converted = signed_type
                            ? static_cast<std::int64_t>(value)
                            : value > static_cast<std::uint64_t>(
                                  std::numeric_limits<std::int64_t>::max())
                            ? std::optional<std::int64_t> { }
                            : std::optional { static_cast<std::int64_t>(
                                  value) };
                        if (converted) {
                            resolved->canonical
                                = "integer:" + std::to_string(*converted);
                        }
                    }
                }
                retained.expression = resolved->expression;
                retained.context_bindings = resolved->context;
                if (retained.expression) {
                    if (const auto* pooled = hir_.find_interned_constant(
                            *retained.expression)) {
                        retained.constant_kind = pooled->kind;
                        retained.constant_text = pooled->text;
                    }
                }
                retained.display_identity = resolved->display;
                retained.canonical_identity = "value{" + resolved->canonical
                    + "}";
                result.environment.values.insert_or_assign(
                    parameter.declaration, *resolved);
            }
            specialization << encoded(parameter.name) << '='
                           << encoded(retained.canonical_identity) << ';';
            result.parameters.push_back(std::move(retained));
        }
        specialization << '>';
        result.specialization_identity = specialization.str();
        return result;
    }

    // A type parameter's actual written as a name (`B#(tx)`, parsed as an
    // expression) denotes the named type (IEEE 1800-2017 8.25).
    void normalize_type_actual(ResolvedActual& retained,
        const ClassDeclaration& target_declaration, const std::size_t index,
        const std::string_view owner_identity) const
    {
        const auto* target = &target_declaration;
            const ClassParameter* formal { };
            if (retained.formal) {
                const auto found = std::ranges::find(
                    target->parameters, *retained.formal,
                    &ClassParameter::name);
                if (found != target->parameters.end())
                    formal = &*found;
            } else if (index < target->parameters.size()) {
                formal = &target->parameters[index];
            }
            if (formal != nullptr && formal->type_parameter
                && retained.kind == ActualKind::expression
                && retained.expression) {
                const auto* expression = record_for(
                    expressions_, *retained.expression);
                const auto* declaration = expression != nullptr
                        && expression->referenced_name
                        && expression->referenced_name->selected
                    ? record_for(declarations_,
                          *expression->referenced_name->selected)
                    : nullptr;
                if (expression != nullptr && expression->referenced_name
                    && !expression->referenced_name->selected
                    && expression->referenced_name->class_scoped) {
                    // A dependent name `X::t` (X a type parameter, marked
                    // by analysis) names a type in the environment X is
                    // bound in (IEEE 1800-2023 8.25.1, 6.20.3).
                    const auto& name = *expression->referenced_name;
                    TypeReference type_actual;
                    sv::set_type_target_path(type_actual, sv::name_path(name));
                    type_actual.target.source = expression->source;
                    type_actual.named = true;
                    type_actual.source_order = name.source_order;
                    // The type parameter analysis stored with the dependent
                    // name (gate BD2 K3): the type is selected through it,
                    // never through its spelling.
                    type_actual.qualifier = name.qualifier;
                    retained.kind = ActualKind::type;
                    retained.type = std::move(type_actual);
                    retained.expression.reset();
                } else if (declaration != nullptr && declaration->declared_type) {
                    TypeReference type_actual;
                    type_actual.target.target = *declaration->declared_type;
                    type_actual.target.source = expression->source;
                    sv::set_type_target_path(type_actual, sv::expression_path(*expression));
                    retained.kind = ActualKind::type;
                    retained.type = std::move(type_actual);
                    retained.expression.reset();
                } else if (expression != nullptr
                    && expression->kind == ExpressionKind::name) {
                    // A class named as a type actual (`extends B#(tx)`) is
                    // a class-handle type (IEEE 1800-2017 8.25).
                    // A class of the owner's enclosing scope, by the
                    // identifiers written (gate BE R5).
                    const auto written = expression_path(*expression);
                    const auto owner_name = owner_path(owner_identity);
                    // The class analysis recorded for the name (8.25), else
                    // `p::C` in the owner's library (26.3).
                    const ClassDeclaration* named_class
                        = expression->referenced_name
                            && !expression->referenced_name->selected_class
                                    .empty()
                        ? class_for(expression->referenced_name->selected_class)
                        : nullptr;
                    if (named_class == nullptr && owner_name.scoped()) {
                        named_class = class_by_path(
                            owner_name.qualifier().joined(written));
                        if (named_class == nullptr && written.scoped()) {
                            named_class = class_by_path(
                                support::ScopedName { { owner_name.first() } }
                                    .joined(written));
                        }
                    }
                    if (named_class == nullptr && written.size() == 1U) {
                        if (const auto named = classes_by_name_.find(
                                std::string_view { written.last() });
                            named != classes_by_name_.end()
                            && named->second.size() == 1U) {
                            named_class = named->second.front();
                        }
                    }
                    if (named_class != nullptr) {
                        TypeReference type_actual;
                        type_actual.value_form = TypeForm::class_handle;
                        type_actual.class_identity
                            = class_declaration_identity(*named_class);
                        type_actual.target.source = expression->source;
                        sv::set_type_target_path(type_actual, sv::expression_path(*expression));
                        retained.kind = ActualKind::type;
                        retained.type = std::move(type_actual);
                        retained.expression.reset();
                    } else if (const auto named_type = typedef_by_spelling(
                                   written, owner_identity)) {
                        // A typedef named as a type actual (`C#(enum_t)`).
                        TypeReference type_actual;
                        type_actual.target.target = *named_type;
                        type_actual.target.source = expression->source;
                        sv::set_type_target_path(type_actual, sv::expression_path(*expression));
                        retained.kind = ActualKind::type;
                        retained.type = std::move(type_actual);
                        retained.expression.reset();
                    } else if (const auto* local = enclosing_typedef(
                                   expression->text, expression->scope)) {
                        // A typedef of an enclosing block or callable.
                        TypeReference type_actual = *local->type;
                        if (local->declared_type) {
                            type_actual.target.target = *local->declared_type;
                        }
                        type_actual.target.source = expression->source;
                        sv::set_type_target_path(type_actual, sv::expression_path(*expression));
                        retained.kind = ActualKind::type;
                        retained.type = std::move(type_actual);
                        retained.expression.reset();
                    }
                }
            }
    }

    // The specialization of `target` that a class-handle type's actuals
    // select in `environment`. A specialization still being materialized
    // (a class naming itself, `typedef C#(T) this_type`) is returned as is.
    std::optional<std::string> nested_specialization(
        const ClassDeclaration& target, const TypeReference& input,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        std::vector<ResolvedActual> actuals;
        actuals.reserve(input.interface_parameter_actuals.size());
        for (std::size_t index = 0;
            index < input.interface_parameter_actuals.size(); ++index) {
            const auto& actual = input.interface_parameter_actuals[index];
            ResolvedActual retained { actual.formal, actual.kind,
                actual.expression, actual.type, std::nullopt,
                std::nullopt, actual.source };
            // A type the instance being lowered resolved (`E #(V::t)`).
            if (const auto found = actual.expression
                    ? environment.instance_types.find(*actual.expression)
                    : environment.instance_types.end();
                found != environment.instance_types.end()) {
                retained.kind = ActualKind::type;
                retained.expression.reset();
                retained.type.reset();
                retained.resolved_type = found->second;
                actuals.push_back(std::move(retained));
                continue;
            }
            normalize_type_actual(retained, target, index, owner);
            if (retained.kind == ActualKind::expression
                && retained.expression) {
                retained.resolved_value = value(*retained.expression,
                    environment, owner, actual.source);
                if (!retained.resolved_value) {
                    return std::nullopt;
                }
            } else if (retained.kind == ActualKind::type && retained.type) {
                retained.resolved_type = type(*retained.type, environment,
                    owner, actual.source);
                if (!retained.resolved_type) {
                    return std::nullopt;
                }
            }
            actuals.push_back(std::move(retained));
        }
        // A class nested in the specialization being built (`SubCls sc;`
        // in `Cls#(int)`) takes that specialization's bindings of the
        // enclosing parameters (IEEE 1800-2017 8.23).
        const auto formals = class_formals(target);
        const auto inherited = formals.size() - target.parameters.size();
        for (std::size_t index = 0; index < inherited; ++index) {
            const auto& formal = *formals[index];
            if (std::ranges::any_of(actuals, [&](const ResolvedActual& actual) {
                    return actual.formal == formal.name;
                })) {
                continue;
            }
            ResolvedActual retained;
            retained.formal = formal.name;
            retained.source = source;
            if (formal.type_parameter) {
                const auto* member = record_for(
                    declarations_, formal.declaration);
                const auto bound = member != nullptr && member->declared_type
                    ? environment.types.find(*member->declared_type)
                    : environment.types.end();
                if (bound == environment.types.end()) {
                    continue;
                }
                retained.kind = ActualKind::type;
                retained.resolved_type = bound->second;
            } else {
                const auto bound = environment.values.find(formal.declaration);
                if (bound == environment.values.end()) {
                    continue;
                }
                retained.kind = ActualKind::expression;
                retained.resolved_value = bound->second;
            }
            actuals.push_back(std::move(retained));
        }
        const auto bound = bind(target, actuals);
        if (!bound) {
            return std::nullopt;
        }
        if (materialized_.contains(bound->specialization_identity)
            || active_.contains(bound->specialization_identity)) {
            return bound->specialization_identity;
        }
        // Each specialization created is charged to a work budget, which
        // stops specializations that grow without end (`C#(N)` naming
        // `C#(N + 1)`); nesting itself has no depth limit.
        constexpr std::size_t maximum_specializations = 1U << 20U;
        if (++specializations_created_ > maximum_specializations) {
            return std::nullopt;
        }
        return support::with_stack(
            [&] { return specialize(target, actuals, source); });
    }

    // Materialize the specializations a member type names, without
    // failing the specialization that declares it.
    void materialize_member_type(const DeclarationId member,
        const Environment& environment, const std::string_view owner)
    {
        const auto* declaration = record_for(declarations_, member);
        if (declaration == nullptr || !declaration->type
            || declaration->type->class_identity.empty()) {
            return;
        }
        const auto errors = result_.errors.size();
        (void)type(*declaration->type, environment, owner,
            declaration->source);
        discard_errors(errors);
    }

    std::optional<std::string> specialize_relation(
        const ClassDeclaration& owner, const ClassRelation& relation,
        const RelationKind kind, const Environment& environment)
    {
        const auto* target = relation_target(relation, owner, &environment);
        if (target == nullptr) {
            return std::nullopt;
        }
        const bool interface_relation = kind != RelationKind::base;
        if (interface_relation != target->interface_class
            || (kind == RelationKind::extended_interface
                && !owner.interface_class)
            || (kind == RelationKind::implemented_interface
                && owner.interface_class)) {
            report(ClassSpecializationErrorKind::incompatible_relation,
                class_declaration_identity(owner), relation.source,
                "class relation '" + relation.name
                    + "' has an incompatible class/interface kind");
            return std::nullopt;
        }
        if (const auto bound = relation_parameter(
                relation, owner, &environment)) {
            if (!bound->class_specialization.empty()) {
                return bound->class_specialization;
            }
            return specialize(*target, { }, relation.source);
        }
        std::vector<ResolvedActual> actuals;
        actuals.reserve(relation.actuals.size());
        for (std::size_t index = 0; index < relation.actuals.size(); ++index) {
            const auto& actual = relation.actuals[index];
            ResolvedActual retained { actual.formal, actual.kind,
                actual.expression, actual.type, std::nullopt,
                std::nullopt, actual.source };
            normalize_type_actual(retained, *target, index,
                class_declaration_identity(owner));
            if (actual.kind == ActualKind::expression
                && retained.kind == ActualKind::expression
                && retained.expression) {
                retained.resolved_value = value(*retained.expression,
                    environment, class_declaration_identity(owner),
                    actual.source);
                if (!retained.resolved_value) {
                    return std::nullopt;
                }
            } else if (retained.kind == ActualKind::type && retained.type) {
                retained.resolved_type = type(*retained.type, environment,
                    class_declaration_identity(owner), actual.source);
                if (!retained.resolved_type) {
                    return std::nullopt;
                }
            }
            actuals.push_back(std::move(retained));
        }
        return specialize(*target, actuals, relation.source);
    }

    bool expression_references_resolve(const ExpressionId id) const
    {
        const auto* expression = expression_record(id);
        if (expression == nullptr) {
            return false;
        }
        if (!enter_path(expression_path_, id.value())) {
            return true;
        }
        const auto valid_id = [&](const ExpressionId nested) {
            return expression_references_resolve(nested);
        };
        bool valid = std::ranges::all_of(expression->operands, valid_id);
        for (const auto& argument : expression->call_arguments) {
            valid = valid && (!argument.actual || valid_id(*argument.actual));
        }
        for (const auto& association : expression->associations) {
            valid = valid && valid_id(association.value)
                && std::ranges::all_of(association.choices, valid_id);
        }
        if (expression->referenced_name) {
            if (expression->referenced_name->selected) {
                valid = valid && record_for(declarations_,
                    *expression->referenced_name->selected) != nullptr;
            }
            valid = valid && std::ranges::all_of(
                expression->referenced_name->overloads,
                [&](const DeclarationId declaration) {
                    return record_for(declarations_, declaration) != nullptr;
                });
        }
        if (!expression->class_member_identity.empty()
            && !expression->class_member_identity.starts_with('@')) {
            // A construction (`new`) and a class `$cast` name their class;
            // `new` of an object whose type is a type parameter constructs
            // the class the specialization binds; anything else names a
            // property or method.
            const auto& member = expression->class_member_identity;
            const bool construction = expression->marker
                == support::ExpressionMarker::sv_new_constructor;
            valid = valid
                && (((construction
                         || expression->marker
                             == support::ExpressionMarker::sv_dollar_cast_class)
                        && classes_.contains(member))
                    || (construction
                        && type_parameter_names_.contains(member))
                    || class_member_identities_.contains(member));
        }
        expression_path_[id.value()] = 0U;
        return valid;
    }

    bool declaration_references_resolve(const DeclarationId id) const
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return declaration_references_resolve(id); });
        }
        const auto* declaration = record_for(declarations_, id);
        if (declaration == nullptr) {
            return false;
        }
        if (!enter_path(declaration_path_, id.value())) {
            return true;
        }
        const auto expression = [&](const std::optional<ExpressionId> value) {
            return !value || expression_references_resolve(*value);
        };
        const auto type_resolves = [&](const TypeReference& type) {
            const auto range_resolves = [&](const PackedRange& range) {
                return expression(range.left_expression)
                    && expression(range.right_expression);
            };
            return (!type.target.target.valid()
                    || record_for(types_, type.target.target) != nullptr
                    || type_parameter_types_.contains(type.target.target))
                && (!type.packed_range
                    || range_resolves(*type.packed_range))
                && std::ranges::all_of(
                    type.unpacked_dimensions, range_resolves)
                && expression(type.queue_maximum)
                && expression(type.type_of);
        };
        bool valid = expression(declaration->initializer)
            && (!declaration->type || type_resolves(*declaration->type))
            && (!declaration->default_type
                || type_resolves(*declaration->default_type));
        if (declaration->callable) {
            valid = valid
                && type_resolves(declaration->callable->return_type)
                && std::ranges::all_of(
                    declaration->callable->formals,
                    [&](const DeclarationId formal) {
                        return declaration_references_resolve(formal);
                    });
        }
        valid = valid && std::ranges::all_of(
            declaration->children, [&](const DeclarationId child) {
                return declaration_references_resolve(child);
            });
        valid = valid && std::ranges::all_of(
            declaration->statements, [&](const StatementId statement) {
                return statement_references_resolve(statement);
            });
        declaration_path_[id.value()] = 0U;
        return valid;
    }

    bool statement_references_resolve(const StatementId id) const
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return statement_references_resolve(id); });
        }
        const auto* statement = record_for(statements_, id);
        if (statement == nullptr) {
            return false;
        }
        if (!enter_path(statement_path_, id.value())) {
            return true;
        }
        const auto expression = [&](const std::optional<ExpressionId> value) {
            return !value || expression_references_resolve(*value);
        };
        bool valid = expression(statement->target)
            && expression(statement->value)
            && expression(statement->condition)
            && expression(statement->loop_initial)
            && expression(statement->loop_limit)
            && expression(statement->loop_update_target)
            && expression(statement->clocking_cycle_count)
            && expression(statement->file_handle);
        std::function<bool(const Delay&)> delay_resolves;
        delay_resolves = [&](const Delay& delay) {
            const auto delay_value = [&](const DelayValue& value) {
                return expression(value.expression);
            };
            return delay_value(delay.primary)
                && (!delay.minimum || delay_value(*delay.minimum))
                && (!delay.typical || delay_value(*delay.typical))
                && (!delay.maximum || delay_value(*delay.maximum))
                && std::ranges::all_of(delay.additional, delay_resolves);
        };
        valid = valid && (!statement->delay
            || delay_resolves(*statement->delay));
        for (const auto& sensitivity : statement->sensitivities) {
            valid = valid && expression(sensitivity.expression);
        }
        for (const auto& argument : statement->task_arguments) {
            valid = valid && expression(argument.actual);
        }
        for (const auto& output : statement->output_values) {
            valid = valid && expression(output.value);
        }
        for (const auto declaration : statement->declarations) {
            valid = valid && record_for(declarations_, declaration) != nullptr;
        }
        const auto nested = [&](const StatementId child) {
            return statement_references_resolve(child);
        };
        valid = valid && std::ranges::all_of(statement->loop_updates, nested)
            && std::ranges::all_of(statement->loop_initializations, nested)
            && std::ranges::all_of(statement->statements, nested)
            && std::ranges::all_of(statement->else_statements, nested);
        for (const auto& alternative : statement->case_alternatives) {
            valid = valid
                && std::ranges::all_of(alternative.choices,
                    [&](const ExpressionId choice) {
                        return expression(choice);
                    })
                && std::ranges::all_of(alternative.statements, nested);
        }
        statement_path_[id.value()] = 0U;
        return valid;
    }

    // A reference closure is a fixed property of the HIR, so each
    // top-level check runs once rather than once per specialization.
    bool declaration_closure_resolves(const DeclarationId id)
    {
        const auto [found, inserted]
            = declaration_closures_.try_emplace(id, false);
        if (inserted) {
            found->second = declaration_references_resolve(id);
        }
        return found->second;
    }

    bool statement_closure_resolves(const StatementId id)
    {
        const auto [found, inserted]
            = statement_closures_.try_emplace(id, false);
        if (inserted) {
            found->second = statement_references_resolve(id);
        }
        return found->second;
    }

    bool expression_closure_resolves(const ExpressionId id)
    {
        const auto [found, inserted]
            = expression_closures_.try_emplace(id, false);
        if (inserted) {
            found->second = expression_references_resolve(id);
        }
        return found->second;
    }

    // How the one exact typer (systemverilog_expression_type) reads an
    // expression here: each declared type specialized in `environment`.
    SystemVerilogExpressionTypeContext expression_type_context(
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        SystemVerilogExpressionTypeContext context;
        context.expression = [this](const ExpressionId id) {
            return record_for(expressions_, id);
        };
        context.declared_type = [&, owner, source](const DeclarationId id)
            -> std::optional<TypeReference> {
            const auto* named = record_for(declarations_, id);
            if (named == nullptr || !named->type) {
                return std::nullopt;
            }
            auto declared = type(*named->type, environment, owner, source);
            return declared ? std::optional<TypeReference> {
                std::move(declared->type) } : std::nullopt;
        };
        context.effective = [&, owner, source](const TypeReference& written, ScopeId) {
            auto bound = type(written, environment, owner, source);
            return bound ? std::move(bound->type) : written;
        };
        return context;
    }

    // The foreach plan (12.7.3) of each kept foreach statement of a body,
    // its collection typed in this environment by the one typer.
    std::vector<SpecializedForeachPlan> foreach_plans(
        const std::span<const StatementId> body,
        const Environment& environment, const std::string_view owner,
        const SourceSpanId source)
    {
        const auto context
            = expression_type_context(environment, owner, source);
        const auto synthesized = [&](const DeclarationId id) {
            const auto* named = record_for(declarations_, id);
            return named != nullptr && named->synthesized;
        };
        std::vector<SpecializedForeachPlan> plans;
        std::vector<StatementId> pending(body.rbegin(), body.rend());
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            const auto* statement = record_for(statements_, id);
            if (statement == nullptr) {
                continue;
            }
            const auto* condition = statement->kind == StatementKind::loop
                    && statement->condition
                ? record_for(expressions_, *statement->condition)
                : nullptr;
            if (condition != nullptr
                && condition->marker == support::ExpressionMarker::sv_foreach) {
                if (auto plan = systemverilog_foreach_plan(
                        context, *condition, synthesized)) {
                    plans.push_back({ id, std::move(plan->positions) });
                }
            }
            const auto push = [&](const std::vector<StatementId>& children) {
                pending.insert(pending.end(), children.rbegin(), children.rend());
            };
            for (auto alternative = statement->case_alternatives.rbegin();
                 alternative != statement->case_alternatives.rend();
                 ++alternative) {
                push(alternative->statements);
            }
            push(statement->else_statements);
            push(statement->statements);
            push(statement->loop_updates);
            push(statement->loop_initializations);
        }
        // By statement, for the executor's lookup.
        std::ranges::sort(plans, { }, [](const SpecializedForeachPlan& row) {
            return row.statement.value();
        });
        return plans;
    }

    std::optional<SpecializedClassMethod> method(
        const ClassDeclaration& owner, const ClassMethod& input,
        const Environment& environment,
        const std::optional<std::uint32_t> slot)
    {
        const auto identity = class_declaration_identity(owner);
        const auto* declaration = record_for(
            declarations_, input.declaration);
        if (declaration == nullptr || !declaration->callable) {
            report(ClassSpecializationErrorKind::unresolved_member,
                identity, input.source,
                "class method '" + input.canonical_identity
                    + "' has no callable HIR declaration");
            return std::nullopt;
        }
        SpecializedClassMethod output;
        output.declaration = input.declaration;
        output.name = input.name;
        output.canonical_identity = input.canonical_identity;
        output.owner_identity = input.owner_identity;
        output.declared_profile_identity = input.profile_identity;
        output.kind = input.kind;
        output.visibility = input.visibility;
        output.virtual_slot = slot;
        output.static_method = input.static_method;
        output.virtual_method = input.virtual_method || slot.has_value();
        output.pure = input.pure;
        output.final_method = input.final_method;
        output.external = input.external;
        output.defined = input.defined;
        output.uvm_role = input.uvm_role;
        output.source = input.source;
        output.origin = input.origin;
        if (declaration->callable->function) {
            const auto resolved = type(declaration->callable->return_type,
                environment, identity, input.source);
            if (!resolved) {
                return std::nullopt;
            }
            output.return_type = resolved->type;
        }
        output.formals = declaration->callable->formals;
        for (const auto formal : output.formals) {
            const auto* formal_declaration = record_for(declarations_, formal);
            if (formal_declaration == nullptr || !formal_declaration->type) {
                report(ClassSpecializationErrorKind::unresolved_member,
                    identity, input.source,
                    "class method formal has no typed HIR declaration");
                return std::nullopt;
            }
            const auto resolved = type(*formal_declaration->type,
                environment, identity, formal_declaration->source);
            if (!resolved) {
                return std::nullopt;
            }
            output.formal_types.push_back(resolved->type);
        }
        output.local_declarations = declaration->children;
        for (const auto child : output.local_declarations) {
            materialize_member_type(child, environment, identity);
        }
        for (const auto child : output.local_declarations) {
            if (!declaration_closure_resolves(child)) {
                report(ClassSpecializationErrorKind::unresolved_member,
                    identity, input.source,
                    "class method has an unresolved local declaration closure");
                return std::nullopt;
            }
        }
        output.statements = declaration->statements;
        if (!std::ranges::all_of(output.statements,
                [&](const StatementId statement) {
                    return statement_closure_resolves(statement);
                })) {
            report(ClassSpecializationErrorKind::unresolved_member,
                identity, input.source,
                "class method body contains an unresolved HIR reference");
            return std::nullopt;
        }
        output.foreach_plans = foreach_plans(
            output.statements, environment, identity, input.source);
        std::ostringstream callable;
        callable << input.profile_identity << "(";
        for (std::size_t index = 0;
            index < output.formal_types.size(); ++index) {
            callable << static_cast<unsigned>(
                record_for(declarations_, output.formals[index])->direction)
                     << ':' << encoded(type_identity(
                            output.formal_types[index])) << ';';
        }
        callable << ")->";
        if (output.return_type) {
            callable << encoded(type_identity(*output.return_type));
        } else {
            callable << "task";
        }
        output.callable_identity = callable.str();
        return output;
    }

    // The virtual-method slots of a specialization: those of the
    // specialization it extends, which its methods inherit, and one more for
    // each virtual method its declaration adds. The slots follow the base
    // the specialization extends (IEEE 1800-2023 8.20, 8.25): a class that
    // extends a type parameter (`class P #(type IF) extends IF`) inherits
    // the actual's methods, so its own take the slots after them.
    std::map<std::string, std::uint32_t> virtual_slots(
        const ClassDeclaration& declaration,
        const std::span<const SpecializedClassMethod> inherited)
    {
        std::map<std::string, std::uint32_t> slots;
        std::uint32_t next { };
        for (const auto& method : inherited) {
            if (!method.virtual_slot) {
                continue;
            }
            slots.emplace(method.declared_profile_identity, *method.virtual_slot);
            if (*method.virtual_slot == std::numeric_limits<std::uint32_t>::max()) {
                next = *method.virtual_slot;
            } else if (next != std::numeric_limits<std::uint32_t>::max()) {
                next = std::max(next,
                    static_cast<std::uint32_t>(*method.virtual_slot + 1U));
            }
        }
        for (const auto& method : declaration.methods) {
            if (method.kind == ClassMethodKind::constructor) {
                continue;
            }
            if (slots.contains(method.profile_identity)) {
                continue;
            }
            if (!method.virtual_method && !method.pure) {
                continue;
            }
            if (next == std::numeric_limits<std::uint32_t>::max()) {
                report(ClassSpecializationErrorKind::slot_overflow,
                    class_declaration_identity(declaration), method.source,
                    "class virtual-method slot domain is exhausted");
                continue;
            }
            slots.emplace(method.profile_identity, next++);
        }
        return slots;
    }

    void add_source_dependencies(ClassSpecialization& output,
        const ClassDeclaration& declaration) const
    {
        if (declaration.source.valid()
            && declaration.source.value()
                < semantics_.source_spans().size()) {
            const auto& span = semantics_.source_spans()[
                declaration.source.value()];
            if (!span.logical_name.empty()) {
                output.source_dependencies.push_back(span.logical_name);
            }
        }
        if (!declaration.scope.valid()
            || declaration.scope.value() >= semantics_.scopes().size()) {
            return;
        }
        const auto unit_id = semantics_.scopes()[
            declaration.scope.value()].unit;
        const auto found = units_.find(unit_id);
        if (found == units_.end()) {
            return;
        }
        output.source_dependencies.insert(output.source_dependencies.end(),
            found->second->source_dependencies.begin(),
            found->second->source_dependencies.end());
    }

    const ClassConstraint* constraint_for(
        const std::string_view identity) const
    {
        const auto found = constraints_by_identity_.find(identity);
        const auto* const result = found == constraints_by_identity_.end()
            ? nullptr
            : found->second;
        return result;
    }

    bool constraint_expression_resolves(
        const ConstraintExpression& expression) const
    {
        for (const auto& binding : expression.bindings) {
            if (binding.canonical_identity.empty()) {
                return false;
            }
            if (binding.kind == ConstraintReferenceKind::property) {
                // A path through class-handle properties (`h.m`, IEEE
                // 1800-2017 18.5.9) names one property per class handle,
                // each recorded in property_path (gate BE R5); structure
                // members after one (`s.m`, 7.2) are not listed.
                if (binding.property_path.empty()
                    || !std::ranges::all_of(binding.property_path,
                        [&](const std::string& identity) {
                            return property_identities_.contains(identity);
                        })) {
                    return false;
                }
            }
            if (binding.kind == ConstraintReferenceKind::method) {
                const auto found = method_identities_.contains(
                    binding.canonical_identity);
                if (!found) {
                    return false;
                }
            }
        }
        return std::ranges::all_of(expression.operands,
            [&](const ConstraintExpression& operand) {
                return constraint_expression_resolves(operand);
            });
    }

    bool add_interface_closure(ClassSpecialization& output,
        const SpecializedClassRelation& relation,
        std::map<std::string, SpecializedClassRelation>& closure)
    {
        const auto found = closure.find(relation.declaration_identity);
        if (found != closure.end()) {
            if (found->second.specialization_identity
                != relation.specialization_identity) {
                report(ClassSpecializationErrorKind::ambiguous_interface,
                    output.declaration_identity, relation.source,
                    "class inherits distinct specializations of interface '"
                        + relation.declaration_identity + "'");
                return false;
            }
            return true;
        }
        closure.emplace(relation.declaration_identity, relation);
        const auto materialized = materialized_.find(
            relation.specialization_identity);
        if (materialized == materialized_.end()) {
            return false;
        }
        const auto& related = result_.specializations[materialized->second];
        output.source_dependencies.insert(output.source_dependencies.end(),
            related.source_dependencies.begin(),
            related.source_dependencies.end());
        for (const auto& inherited : related.interfaces) {
            if (!add_interface_closure(output, inherited, closure)) {
                return false;
            }
        }
        return true;
    }

    std::optional<std::string> specialize(
        const ClassDeclaration& declaration,
        const std::span<const ResolvedActual> actuals,
        const SourceSpanId reference_source)
    {
        const auto identity = class_declaration_identity(declaration);
        if (declaration.forward_declaration) {
            report(ClassSpecializationErrorKind::forward_declaration,
                identity, reference_source,
                "forward class declaration '" + identity
                    + "' has no compiled definition");
            return std::nullopt;
        }
        auto bound = bind(declaration, actuals);
        if (!bound) {
            return std::nullopt;
        }
        if (materialized_.contains(bound->specialization_identity)) {
            return bound->specialization_identity;
        }
        environments_.try_emplace(
            bound->specialization_identity, bound->environment);
        if (!active_.insert(bound->specialization_identity).second) {
            report(ClassSpecializationErrorKind::inheritance_cycle,
                identity, reference_source,
                "recursive class specialization '"
                    + bound->specialization_identity + "'");
            return std::nullopt;
        }

        ClassSpecialization output;
        output.declaration_scope = declaration.scope;
        output.declaration_identity = identity;
        output.name = declaration.name;
        output.specialization_identity = bound->specialization_identity;
        output.parameters = bound->parameters;
        output.uvm_role = declaration.uvm_role;
        output.source = declaration.source;
        output.origin = declaration.origin;
        add_source_dependencies(output, declaration);

        if (declaration.base) {
            const auto related = specialize_relation(declaration,
                *declaration.base, RelationKind::base,
                bound->environment);
            if (!related) {
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            const auto* base_declaration = relation_target(
                *declaration.base, declaration, &bound->environment);
            output.base = SpecializedClassRelation {
                class_declaration_identity(*base_declaration), *related,
                declaration.base->source, declaration.base->origin
            };
            const auto base = materialized_.find(*related);
            if (base == materialized_.end()) {
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            const auto& specialization = result_.specializations[base->second];
            // Typedefs the base declares see the base's parameters
            // (IEEE 1800-2017 8.25, 8.26).
            if (const auto inherited = environments_.find(*related);
                inherited != environments_.end()) {
                const auto base_environment = inherited->second;
                bound->environment.values.insert(
                    base_environment.values.begin(),
                    base_environment.values.end());
                bound->environment.types.insert(
                    base_environment.types.begin(),
                    base_environment.types.end());
                environments_[bound->specialization_identity]
                    = bound->environment;
            }
            output.instance_bit_width = specialization.instance_bit_width;
            for (const auto& property : specialization.properties) {
                if (!property.static_storage) {
                    output.properties.push_back(property);
                }
            }
            output.methods = specialization.methods;
            output.constraints = specialization.constraints;
            output.covergroups = specialization.covergroups;
            output.source_dependencies.insert(output.source_dependencies.end(),
                specialization.source_dependencies.begin(),
                specialization.source_dependencies.end());
        }

        std::vector<SpecializedClassRelation> direct_interfaces;
        const auto retain_relation = [&](const ClassRelation& relation,
                                         const RelationKind kind) {
            const auto specialized = specialize_relation(
                declaration, relation, kind, bound->environment);
            if (!specialized) {
                return false;
            }
            const auto* related = relation_target(relation, declaration);
            direct_interfaces.push_back({ class_declaration_identity(*related),
                *specialized, relation.source, relation.origin });
            return true;
        };
        for (const auto& relation : declaration.extended_interfaces) {
            if (!retain_relation(
                    relation, RelationKind::extended_interface)) {
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
        }
        for (const auto& relation : declaration.implemented_interfaces) {
            if (!retain_relation(
                    relation, RelationKind::implemented_interface)) {
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
        }
        std::map<std::string, SpecializedClassRelation> interface_closure;
        if (output.base) {
            const auto& base = result_.specializations[
                materialized_.at(output.base->specialization_identity)];
            for (const auto& inherited : base.interfaces) {
                if (!add_interface_closure(
                        output, inherited, interface_closure)) {
                    active_.erase(bound->specialization_identity);
                    return std::nullopt;
                }
            }
        }
        for (const auto& relation : direct_interfaces) {
            if (!add_interface_closure(output, relation, interface_closure)) {
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
        }
        for (const auto& [interface_identity, relation] : interface_closure) {
            (void)interface_identity;
            output.interfaces.push_back(relation);
        }

        for (const auto alias : declaration.type_aliases) {
            materialize_member_type(alias, bound->environment, identity);
        }
        for (const auto& property : declaration.properties) {
            const auto* member = record_for(
                declarations_, property.declaration);
            if (member == nullptr || !member->type
                || (property.initializer
                    && !expression_closure_resolves(
                        *property.initializer))) {
                report(ClassSpecializationErrorKind::unresolved_member,
                    identity, property.source,
                    "class property '" + property.canonical_identity
                        + "' has an unresolved HIR member");
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            const auto specialized_type = type(property.type,
                bound->environment, identity, property.source);
            if (!specialized_type) {
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            // A class typedef sized by the class's parameters
            // (`typedef logic [W-1:0] t; t m;`) is laid out with this
            // specialization's values (IEEE 1800-2017 8.25).
            auto layout_type = specialized_type->type;
            if (!layout_type.packed_range
                && layout_type.target.target.valid()) {
                const auto* definition
                    = record_for(types_, layout_type.target.target);
                if (definition != nullptr && definition->members.empty()
                    && definition->base.packed_range
                    && !definition->base.container_form
                    && (!definition->base.packed_range->left
                        || !definition->base.packed_range->right)) {
                    auto range = *definition->base.packed_range;
                    const auto errors = result_.errors.size();
                    if (resolve_range(range, bound->environment, identity,
                            property.source)) {
                        layout_type = definition->base;
                        layout_type.packed_range = range;
                    }
                    discard_errors(errors);
                }
            }
            const auto width = storage_width(layout_type);
            if (!width) {
                report(ClassSpecializationErrorKind::infinite_layout,
                    identity, property.source,
                    "class property '" + property.canonical_identity
                        + "' has no finite specialized layout");
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            SpecializedClassProperty retained;
            retained.declaration = property.declaration;
            retained.name = property.name;
            retained.canonical_identity = property.canonical_identity;
            retained.owner_identity = property.owner_identity;
            retained.owner_specialization = bound->specialization_identity;
            retained.type = specialized_type->type;
            retained.initializer = property.initializer;
            retained.bit_width = *width;
            retained.visibility = property.visibility;
            retained.random_kind = property.random_kind;
            retained.static_storage = property.static_storage;
            retained.constant = property.constant;
            retained.parameter = property.parameter;
            retained.enumeration_domain = property.enumeration_domain;
            // A property of an enumeration type its specialization gives, or
            // an array of one, takes only the enumeration's values (IEEE
            // 1800-2023 18.4, 6.19).
            if (retained.enumeration_domain.empty()) {
                const auto& element = retained.type.container_element_types
                                          .empty()
                    ? retained.type
                    : retained.type.container_element_types.front();
                if (const auto* enumeration
                    = constraint_nominal_definition(element);
                    enumeration != nullptr
                    && !enumeration->enumeration_literals.empty()) {
                    retained.enumeration_domain
                        = systemverilog_enumeration_values(hir_, *enumeration);
                }
            }
            retained.uvm_role = property.uvm_role;
            retained.source = property.source;
            retained.origin = property.origin;
            if (property.static_storage) {
                ++output.static_property_count;
            } else {
                if (*width > std::numeric_limits<std::size_t>::max()
                        - output.instance_bit_width) {
                    report(ClassSpecializationErrorKind::layout_overflow,
                        identity, property.source,
                        "class instance layout exceeds host storage");
                    active_.erase(bound->specialization_identity);
                    return std::nullopt;
                }
                retained.bit_offset = output.instance_bit_width;
                output.instance_bit_width += *width;
            }
            output.properties.push_back(std::move(retained));
        }

        const auto slots = virtual_slots(declaration, output.methods);
        for (const auto& input : declaration.methods) {
            std::optional<std::uint32_t> slot;
            if (const auto found = slots.find(input.profile_identity);
                found != slots.end()) {
                slot = found->second;
            }
            auto retained = method(
                declaration, input, bound->environment, slot);
            if (!retained) {
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            const auto inherited = std::ranges::find(
                output.methods, retained->declared_profile_identity,
                &SpecializedClassMethod::declared_profile_identity);
            if (inherited == output.methods.end()) {
                output.methods.push_back(std::move(*retained));
            } else {
                *inherited = std::move(*retained);
            }
            // A static selection in the method body whose actuals name this
            // class's parameters (`R#(W)::get()`) selects a specialization
            // per specialization of this class (IEEE 1800-2017 8.25).
            const auto* callable = record_for(
                declarations_, input.declaration);
            if (callable == nullptr || !callable->nested_scope) {
                continue;
            }
            const auto selections = owner_selections_.find(
                callable->nested_scope->value());
            if (selections == owner_selections_.end()) {
                continue;
            }
            for (const auto* selection : selections->second) {
                const auto& owner = owner_class_type(hir_, selection->class_owner.front());
                const auto* target = class_for(owner.class_identity);
                if (target == nullptr || !parameterized(*target)) {
                    continue;
                }
                const auto errors = result_.errors.size();
                (void)nested_specialization(*target, owner,
                    bound->environment, identity, selection->source);
                discard_errors(errors);
            }
        }

        for (const auto& composed : declaration.composed_constraints) {
            const auto* selected = constraint_for(
                composed.selected_identity);
            if (selected == nullptr) {
                report(ClassSpecializationErrorKind::unresolved_member,
                    identity, declaration.source,
                    "composed class constraint '" + composed.name
                        + "' has no selected HIR declaration");
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            if (!std::ranges::all_of(selected->expressions,
                    [&](const ConstraintExpression& expression) {
                        return constraint_expression_resolves(expression);
                    })) {
                report(ClassSpecializationErrorKind::unresolved_member,
                    identity, selected->source,
                    "class constraint '" + selected->canonical_identity
                        + "' has an unresolved member binding");
                active_.erase(bound->specialization_identity);
                return std::nullopt;
            }
            const auto inherited = std::ranges::find(
                output.constraints, composed.name,
                &SpecializedClassConstraint::name);
            SpecializedClassConstraint retained { composed.name,
                composed.selected_identity, composed.mode_enabled,
                selected->source, selected->origin };
            if (inherited == output.constraints.end()) {
                output.constraints.push_back(std::move(retained));
            } else {
                *inherited = std::move(retained);
            }
        }
        if (declaration.composed_constraints.empty()) {
            for (const auto& constraint : declaration.constraints) {
                const auto inherited = std::ranges::find(
                    output.constraints, constraint.name,
                    &SpecializedClassConstraint::name);
                SpecializedClassConstraint retained { constraint.name,
                    constraint.canonical_identity, true,
                    constraint.source, constraint.origin };
                if (inherited == output.constraints.end()) {
                    output.constraints.push_back(std::move(retained));
                } else {
                    *inherited = std::move(retained);
                }
            }
        }
        for (const auto& covergroup : declaration.covergroups) {
            output.covergroups.push_back({ covergroup.canonical_identity,
                covergroup.runtime_identity_prefix,
                covergroup.source, covergroup.origin });
        }

        std::ranges::sort(output.source_dependencies);
        output.source_dependencies.erase(std::unique(
            output.source_dependencies.begin(),
            output.source_dependencies.end()),
            output.source_dependencies.end());
        active_.erase(bound->specialization_identity);
        const auto specialization_identity = output.specialization_identity;
        materialized_.emplace(
            specialization_identity, result_.specializations.size());
        result_.specializations.push_back(std::move(output));
        return specialization_identity;
    }

    const Model& semantics_;
    const Hir& hir_;
    std::map<std::string, const ClassDeclaration*, std::less<>> classes_;
    // Classes by name / by every `::` suffix of the identity (identity
    // order); built once in the constructor.
    std::unordered_map<std::string_view, std::vector<const ClassDeclaration*>>
        classes_by_name_;
    std::map<support::ScopedName, std::vector<const ClassDeclaration*>>
        class_suffixes_;
    // Classes by class_declaration_path (the first of each).
    std::map<support::ScopedName, const ClassDeclaration*> classes_by_path_;
    // The first type per (declaration path, name), built on use.
    mutable std::optional<std::map<
        std::pair<support::ScopedName, std::string>, const TypeDefinition*>>
        type_by_path_;
    // The identifiers of each declaration identity declaration_identity
    // made (gate BE R5: owners are never split).
    mutable std::map<std::string, support::ScopedName, std::less<>>
        identity_paths_;
    IdTable<DeclarationId, Declaration> declarations_;
    std::map<TypeId, const TypeDefinition*> types_;
    std::set<TypeId> type_parameter_types_;
    std::unordered_map<std::uint32_t, std::vector<const TypeDefinition*>>
        types_by_name_;
    IdTable<ExpressionId, Expression> expressions_;
    // Static selections through a parameterized class (`C#(N)::f()`).
    std::unordered_map<std::uint32_t, std::vector<const Expression*>>
        owner_selections_;
    IdTable<StatementId, Statement> statements_;
    std::map<UnitId, const Unit*> units_;
    std::map<std::string, std::size_t, std::less<>> materialized_;
    std::set<std::string, std::less<>> active_;
    // The type operators being typed (a cycle types nothing).
    std::unordered_set<std::uint32_t> active_type_operators_;
    // Each specialization's parameter environment, for later demands.
    std::map<std::string, Environment, std::less<>> environments_;
    std::size_t specializations_created_ { };
    std::map<DeclarationId, ExpressionId> parameter_properties_;
    std::set<DeclarationId> class_parameters_;
    // Names of type parameters, and canonical identities of class
    // properties and methods, over every class.
    std::unordered_set<std::string> type_parameter_names_;
    std::unordered_set<std::string> class_member_identities_;
    // Canonical identities of the properties / methods of every class, and
    // the first class (in identity order) declaring each constraint.
    std::unordered_set<std::string> property_identities_;
    std::unordered_set<std::string> method_identities_;
    std::unordered_map<std::string_view, const ClassConstraint*>
        constraints_by_identity_;
    std::map<DeclarationId, std::vector<std::string>> generate_iterators_;
    std::map<std::string, std::vector<std::string>, std::less<>>
        instance_iterators_;
    std::map<DeclarationId, bool> declaration_closures_;
    std::map<StatementId, bool> statement_closures_;
    std::map<ExpressionId, bool> expression_closures_;
    // The records on the current reference-closure walk's path, by id
    // (cycle detection: a record met again on its own path resolves).
    mutable std::vector<std::uint8_t> expression_path_;
    mutable std::vector<std::uint8_t> statement_path_;
    mutable std::vector<std::uint8_t> declaration_path_;
    ClassSpecializationResult result_;
    // Constraint name binding (bind_constraints).
    const CompiledDesign* constraint_design_ { };
    std::unordered_map<std::uint32_t, const Unit*> units_by_scope_;
    std::vector<std::vector<std::size_t>> constraint_chains_;
    std::vector<std::optional<std::unordered_map<std::string_view, std::size_t>>>
        constraint_property_index_;
    std::vector<std::optional<std::unordered_map<std::string_view, std::size_t>>>
        constraint_method_index_;
    std::unordered_map<std::string_view, std::vector<std::size_t>>
        constraint_deriving_;
    std::unordered_map<std::string_view, std::vector<std::size_t>>
        constraint_by_declaration_;
};

} // namespace

struct ClassSpecializationIndex::Live {
    ClassSpecializer specializer;
};

ClassSpecializationIndex::ClassSpecializationIndex(
    const Model& semantics, const Hir& hir)
    : live_(std::make_unique<Live>(Live { { semantics, hir } }))
{
    live_->specializer.run({ });
    index_from(0U);
    verify_built();
}

ClassSpecializationIndex::ClassSpecializationIndex(
    ClassSpecializationResult result)
    : frozen_(std::move(result))
{
    index_from(0U);
    verify_built();
}

void ClassSpecializationIndex::verify_built()
{
    if (!lookup_verify_enabled()) {
        return;
    }
    // The lookup maps index_from builds.
    struct Lookups {
        std::map<std::string, ClassSpecializationId, std::less<>> by_identity;
        std::map<std::string, ClassSpecializationId, std::less<>> defaults;
        std::map<DeclarationId, ClassSpecializationId> declarations;
        std::map<ExpressionId, ClassSpecializationId> expressions;
        std::vector<std::optional<ClassSpecializationId>> bases;
        std::vector<std::vector<ClassSpecializationId>> derived;
        std::map<std::pair<ClassSpecializationId, DeclarationId>,
            std::size_t>
            properties;

        bool operator==(const Lookups&) const = default;
    };
    const auto lookups = [this] {
        return Lookups { by_identity_, defaults_, declarations_, expressions_,
            bases_, derived_, properties_ };
    };
    auto built = lookups();
    verify_index("ClassSpecializationIndex: class specialization index",
        "sv-specializations", built,
        [&] {
            by_identity_.clear();
            defaults_.clear();
            declarations_.clear();
            expressions_.clear();
            bases_.clear();
            derived_.clear();
            properties_.clear();
            index_from(0U);
            return lookups();
        },
        [](Lookups& index) { index.by_identity.clear(); });
}

ClassSpecializationIndex::~ClassSpecializationIndex() = default;

const ClassSpecializationResult&
ClassSpecializationIndex::result() const noexcept
{
    return live_ ? live_->specializer.result() : frozen_;
}

void ClassSpecializationIndex::index_from(const std::size_t first)
{
    const auto& specializations = result().specializations;
    const auto count = specializations.size();
    for (std::size_t index { first }; index < count; ++index) {
        const auto& specialization = specializations[index];
        const auto id = static_cast<ClassSpecializationId>(index);
        by_identity_.emplace(specialization.specialization_identity, id);
        if (specialization.default_specialization) {
            defaults_.emplace(specialization.declaration_identity, id);
        }
        for (std::size_t position { };
            position < specialization.properties.size(); ++position) {
            properties_.emplace(std::pair { id,
                specialization.properties[position].declaration }, position);
        }
    }
    if (first == 0U) {
        for (const auto& [declaration, identity] :
            result().declaration_specializations) {
            if (const auto id = find(identity)) {
                declarations_.emplace(declaration, *id);
            }
        }
        for (const auto& [expression, identity] :
            result().expression_specializations) {
            if (const auto id = find(identity)) {
                expressions_.emplace(expression, *id);
            }
        }
    }
    bases_.resize(count);
    derived_.resize(count);
    for (std::size_t index { first }; index < count; ++index) {
        const auto& relation = specializations[index].base;
        if (relation) {
            bases_[index] = find(relation->specialization_identity);
        }
        auto base = bases_[index];
        for (std::size_t depth { }; base && depth < count; ++depth) {
            derived_[*base].push_back(
                static_cast<ClassSpecializationId>(index));
            base = bases_[*base];
        }
    }
}

std::optional<ClassSpecializationId> ClassSpecializationIndex::specialize(
    const TypeReference& type,
    const std::optional<ClassSpecializationId> context,
    const SourceSpanId source,
    const std::span<const ClassInstanceActual> instance_actuals)
{
    if (!type.class_specialization.empty()) {
        return find(type.class_specialization);
    }
    if (type.class_identity.empty()) {
        return std::nullopt;
    }
    if (type.interface_parameter_actuals.empty()) {
        if (const auto found = default_for(type.class_identity)) {
            return found;
        }
    }
    if (!live_) {
        return std::nullopt;
    }
    const auto first = size();
    const auto identity = live_->specializer.demand(type,
        context && *context < first
            ? std::string_view { at(*context).specialization_identity }
            : std::string_view { },
        source, instance_actuals);
    index_from(first);
    if (support::trace_enabled(support::TraceChannel::sv_class_spec)) {
        support::trace(support::TraceChannel::sv_class_spec,
            "demand " + type.class_identity + " actuals="
                + std::to_string(type.interface_parameter_actuals.size())
                + " instance=" + std::to_string(instance_actuals.size())
                + " context="
                + (context && *context < first
                        ? at(*context).specialization_identity
                        : std::string { "-" })
                + " -> " + (identity ? *identity : std::string { "(failed)" }));
    }
    return identity ? find(*identity) : std::nullopt;
}

std::optional<ClassSpecializationId> ClassSpecializationIndex::find(
    const std::string_view specialization_identity) const
{
    const auto found = by_identity_.find(specialization_identity);
    return found == by_identity_.end()
        ? std::nullopt
        : std::optional { found->second };
}

std::optional<ClassSpecializationId> ClassSpecializationIndex::default_for(
    const std::string_view declaration_identity) const
{
    const auto found = defaults_.find(declaration_identity);
    return found == defaults_.end()
        ? std::nullopt
        : std::optional { found->second };
}

std::optional<ClassSpecializationId>
ClassSpecializationIndex::for_declaration(
    const DeclarationId declaration) const
{
    const auto found = declarations_.find(declaration);
    return found == declarations_.end()
        ? std::nullopt
        : std::optional { found->second };
}

std::optional<ClassSpecializationId>
ClassSpecializationIndex::for_expression(const ExpressionId expression) const
{
    const auto found = expressions_.find(expression);
    return found == expressions_.end()
        ? std::nullopt
        : std::optional { found->second };
}

std::span<const std::string> ClassSpecializationIndex::generate_iterators(
    const std::string_view declaration_identity) const
{
    if (!live_) {
        return { };
    }
    return live_->specializer.generate_iterators(declaration_identity);
}

std::optional<ClassSpecializationId>
ClassSpecializationIndex::specialize_generated(
    const std::string_view declaration_identity,
    const std::span<const std::pair<std::string, std::string>> environment,
    const std::string_view base_specialization)
{
    if (!live_) {
        return std::nullopt;
    }
    const auto first = size();
    const auto identity = live_->specializer.specialize_generated(
        declaration_identity, environment, base_specialization);
    index_from(first);
    return identity ? find(*identity) : std::nullopt;
}

namespace {

struct GeneratedIdentity {
    std::size_t marker { };
    std::vector<std::pair<std::string, std::string>> environment;
};

// The "#gen{...}" suffix of a generated specialization's identity: where it
// starts and the environment it names.
std::optional<GeneratedIdentity> split_generated_identity(
    const std::string_view specialization_identity)
{
    // "<length>:<name>=<value>;" entries as specialize_generated writes
    // them, an instance path with a length prefix of its own.
    const auto parse = [](std::string_view rest)
        -> std::optional<std::vector<std::pair<std::string, std::string>>> {
        const auto counted = [&rest](const char terminator)
            -> std::optional<std::string_view> {
            std::size_t length { };
            const auto colon = rest.find(':');
            const auto [end, error] = std::from_chars(rest.data(),
                rest.data() + (colon == std::string_view::npos ? 0U : colon),
                length);
            if (colon == std::string_view::npos || error != std::errc { }
                || end != rest.data() + colon
                || colon + 1U + length >= rest.size()
                || rest[colon + 1U + length] != terminator) {
                return std::nullopt;
            }
            const auto text = rest.substr(colon + 1U, length);
            rest.remove_prefix(colon + 2U + length);
            return text;
        };
        std::vector<std::pair<std::string, std::string>> environment;
        while (!rest.empty()) {
            const auto name = counted('=');
            if (!name) {
                return std::nullopt;
            }
            if (*name == class_instance_environment) {
                const auto path = counted(';');
                if (!path) {
                    return std::nullopt;
                }
                environment.emplace_back(
                    std::string { *name }, std::string { *path });
                continue;
            }
            const auto semicolon = rest.find(';');
            if (semicolon == std::string_view::npos) {
                return std::nullopt;
            }
            environment.emplace_back(std::string { *name },
                std::string { rest.substr(0U, semicolon) });
            rest.remove_prefix(semicolon + 1U);
        }
        return environment;
    };
    constexpr std::string_view marker { "#gen{" };
    const auto angle = specialization_identity.find('<');
    if (angle == std::string_view::npos
        || specialization_identity.back() != '}') {
        return std::nullopt;
    }
    // The base specialization's actuals may name a generated class of
    // their own: the suffix is the first marker whose entries parse.
    for (auto start = specialization_identity.find(marker, angle);
         start != std::string_view::npos;
         start = specialization_identity.find(marker, start + 1U)) {
        const auto environment = parse(specialization_identity.substr(
            start + marker.size(),
            specialization_identity.size() - start - marker.size() - 1U));
        if (environment) {
            return GeneratedIdentity { start, std::move(*environment) };
        }
    }
    return std::nullopt;
}

} // namespace

std::string_view generated_specialization_source(
    const std::string_view specialization_identity)
{
    const auto generated = split_generated_identity(specialization_identity);
    return generated
        ? specialization_identity.substr(0U, generated->marker)
        : specialization_identity;
}

std::optional<ClassSpecializationId>
ClassSpecializationIndex::specialize_generated_identity(
    const std::string_view specialization_identity)
{
    const auto generated = split_generated_identity(specialization_identity);
    if (!generated) {
        return std::nullopt;
    }
    return specialize_generated(
        specialization_identity.substr(0U, specialization_identity.find('<')),
        generated->environment,
        specialization_identity.substr(0U, generated->marker));
}

std::vector<ClassSpecializationId>
ClassSpecializationIndex::generated_specializations(
    const std::string_view declaration_identity) const
{
    std::vector<ClassSpecializationId> result;
    const auto& specializations = this->result().specializations;
    for (std::size_t index { }; index < specializations.size(); ++index) {
        const auto& candidate = specializations[index];
        if (!candidate.generate_environment.empty()
            && candidate.declaration_identity == declaration_identity) {
            result.push_back(static_cast<ClassSpecializationId>(index));
        }
    }
    return result;
}

bool ClassSpecializationIndex::bound(const ClassSpecializationId id) const
{
    return id < size()
        && (!at(id).generate_environment.empty() || parameterized(id));
}

bool ClassSpecializationIndex::parameterized(
    const ClassSpecializationId id) const
{
    std::optional current { id };
    for (std::size_t depth { };
         current && *current < size() && depth <= size(); ++depth) {
        if (!at(*current).parameters.empty()) {
            return true;
        }
        current = base(*current);
    }
    return false;
}

std::vector<SpecializedHirActualIdentity>
ClassSpecializationIndex::unit_actual_identities(
    const ClassSpecializationId id, const ParameterIdentity& value) const
{
    std::vector<SpecializedHirActualIdentity> actuals;
    if (!parameterized(id)) {
        return actuals;
    }
    // A localparam of the chain is the unit's to evaluate, also when a
    // parameter's actual reads it: no context binding binds it.
    std::unordered_set<std::uint32_t> localparams;
    std::optional chain { id };
    for (std::size_t depth { };
         chain && *chain < size() && depth <= size(); ++depth) {
        for (const auto& property : at(*chain).properties) {
            if (property.parameter) {
                localparams.insert(property.declaration.value());
            }
        }
        chain = base(*chain);
    }
    std::unordered_set<std::uint32_t> seen;
    const auto add = [&](SpecializedHirActualIdentity actual) {
        if (seen.insert(actual.declaration.value()).second) {
            actuals.push_back(std::move(actual));
        }
    };
    std::optional current { id };
    for (std::size_t depth { };
         current && *current < size() && depth <= size(); ++depth) {
        const auto& specialization = at(*current);
        for (const auto& parameter : specialization.parameters) {
            SpecializedHirActualIdentity actual;
            actual.declaration = parameter.declaration;
            actual.identity = parameter.canonical_identity;
            actual.source = parameter.source;
            if (parameter.type_parameter) {
                actual.systemverilog_type = parameter.type;
            } else {
                actual.actual_expression = parameter.expression;
                if (value) {
                    if (auto encoded = value(parameter)) {
                        actual.identity = std::move(*encoded);
                    }
                }
            }
            add(std::move(actual));
        }
        // An actual folded from the instantiating specialization's
        // parameters reads them in the class unit too.
        for (const auto& parameter : specialization.parameters) {
            for (const auto& [formal, expression] :
                parameter.context_bindings) {
                if (localparams.contains(formal.value())) {
                    continue;
                }
                SpecializedHirActualIdentity actual;
                actual.declaration = formal;
                actual.identity = "class-context-expression";
                actual.actual_expression = expression;
                add(std::move(actual));
            }
        }
        current = base(*current);
    }
    return actuals;
}

std::optional<ClassSpecializationId> ClassSpecializationIndex::base(
    const ClassSpecializationId id) const
{
    return id < bases_.size() ? bases_[id] : std::nullopt;
}

std::optional<ClassSpecializationId> ClassSpecializationIndex::ancestor(
    const ClassSpecializationId id,
    const std::string_view declaration_identity) const
{
    std::optional current { id };
    for (std::size_t depth { }; current && depth <= size(); ++depth) {
        if (at(*current).declaration_identity == declaration_identity) {
            return current;
        }
        current = base(*current);
    }
    return std::nullopt;
}

std::span<const ClassSpecializationId> ClassSpecializationIndex::derived(
    const ClassSpecializationId id) const
{
    if (id >= derived_.size()) {
        return { };
    }
    return derived_[id];
}

const SpecializedClassMethod* ClassSpecializationIndex::method(
    const ClassSpecializationId id, const DeclarationId declaration) const
{
    if (id >= size()) {
        return nullptr;
    }
    const auto& methods = at(id).methods;
    const auto found = std::ranges::find(
        methods, declaration, &SpecializedClassMethod::declaration);
    return found == methods.end() ? nullptr : &*found;
}

const SpecializedClassProperty* ClassSpecializationIndex::property(
    const ClassSpecializationId id, const DeclarationId declaration) const
{
    const auto found = properties_.find(std::pair { id, declaration });
    return found == properties_.end()
        ? nullptr
        : &at(id).properties[found->second];
}

std::optional<AnalysisImpDelivery>
ClassSpecializationIndex::analysis_imp_delivery(const ClassSpecializationId id)
{
    if (id >= size() || at(id).uvm_role != support::UvmRole::analysis_imp) {
        return std::nullopt;
    }
    if (const auto found = analysis_imp_deliveries_.find(id);
        found != analysis_imp_deliveries_.end()) {
        return found->second;
    }
    const auto resolve = [&]() -> std::optional<AnalysisImpDelivery> {
        // The library's write and its m_imp, by their recorded roles.
        const auto& imp = at(id);
        const auto write = std::ranges::find(imp.methods,
            support::UvmRole::analysis_imp_write,
            &SpecializedClassMethod::uvm_role);
        const auto target = std::ranges::find(imp.properties,
            support::UvmRole::analysis_imp_target,
            &SpecializedClassProperty::uvm_role);
        if (write == imp.methods.end() || target == imp.properties.end()) {
            return std::nullopt;
        }
        AnalysisImpDelivery delivery;
        delivery.target_property = target->canonical_identity;
        const auto member = write->name;
        const auto type = target->type;
        const auto source = target->source;
        // `m_imp.write`: the member the identifier selects in the class
        // IMP is bound to, inherited members included, the most derived
        // declaration first: a specialization lists its own methods after
        // those it inherits (IEEE 1800-2023 8.25, 8.13).
        const auto implementing = specialize(type, id, source);
        if (!implementing) {
            return std::nullopt;
        }
        const auto& methods = at(*implementing).methods;
        const auto selected = std::ranges::find_if(
            methods.rbegin(), methods.rend(),
            [&](const SpecializedClassMethod& method) {
                return !method.static_method && method.name == member;
            });
        if (selected == methods.rend()) {
            return std::nullopt;
        }
        delivery.declaration = selected->declaration;
        delivery.method_identity = selected->canonical_identity;
        delivery.owner_identity = selected->owner_identity;
        delivery.implementing = *implementing;
        delivery.virtual_method = selected->virtual_method;
        return delivery;
    };
    auto delivery = resolve();
    analysis_imp_deliveries_.emplace(id, delivery);
    return delivery;
}

std::vector<ClassInstanceActual> class_instance_actuals(
    const SpecializedHirUnit& unit, const TypeReference& type,
    const std::function<std::optional<double>(ExpressionId)>& real_value)
{
    std::vector<ClassInstanceActual> values;
    if (type.class_identity.empty()
        || type.interface_parameter_actuals.empty()) {
        return values;
    }
    const auto& design = unit.design();
    // Any class of the design declaring the parameter (BD2 E1 R1b: the
    // hub's class-parameter index, exactly the old any-class walk).
    const auto class_parameter = [&](const DeclarationId id) {
        const bool result
            = design.systemverilog_class_parameter(id).has_value();
        return result;
    };
    // Whether the expression reads a parameter of the instance. Each
    // expression is visited once, so the walk ends on any finite graph.
    std::set<ExpressionId> visited;
    std::function<bool(ExpressionId)> reads_instance_parameter;
    reads_instance_parameter = [&](const ExpressionId id) {
        if (!visited.insert(id).second) {
            return false;
        }
        const auto record = unit.find_expression(id);
        if (!record || record->systemverilog == nullptr) {
            return false;
        }
        const auto& expression = *record->systemverilog;
        // An actual written outside the instance's unit (a typedef of the
        // compilation unit or of a package, `typedef C #(A) u_t`) binds its
        // names where it is written (IEEE 1800-2023 3.12.1, 26.3): it reads
        // no parameter of the instance, wherever the typedef is used.
        if (const auto* const scope = design.find_scope(expression.scope);
            scope != nullptr && scope->unit != unit.unit()) {
            return false;
        }
        // A name linking left unbound (a constant of the compilation unit,
        // declared by another object) is looked up where it is used.
        std::optional<DeclarationId> selected = expression.referenced_name
            ? expression.referenced_name->selected
            : std::nullopt;
        if (!selected && expression.kind == ExpressionKind::name
            && expression.referenced_name) {
            selected = CompiledDesignResolver { unit }
                           .resolve_systemverilog_expression(id)
                           .unique();
        }
        if (selected) {
            const auto declaration = *selected;
            const auto view = unit.find_declaration(declaration);
            if (view && view->systemverilog != nullptr
                && (view->systemverilog->form == DeclarationForm::parameter
                    || view->systemverilog->form
                        == DeclarationForm::local_parameter)
                && !class_parameter(declaration)) {
                return true;
            }
        }
        // A call of a user constant function (IEEE 1800-2023 13.4.3) folds
        // in the instance, where the function's body is available.
        if (expression.kind == ExpressionKind::call
            && !expression.text.empty() && expression.call_kind != semantic::sv::CallKind::system
            && expression.marker == support::ExpressionMarker::none
            && expression.text.front() != '.') {
            return true;
        }
        return std::ranges::any_of(expression.operands,
            [&](const ExpressionId operand) {
                return reads_instance_parameter(operand);
            });
    };
    // A type actual written as a dependent name `V::t` (analysis marks it
    // class-scoped), V a type parameter of the instance rather than of a
    // class (whose specialization binds it): the type it denotes in the
    // instance, resolved in the unit V's class actuals derive (IEEE
    // 1800-2023 8.25.1, 6.20.3).
    const auto dependent_type = [&](const ExpressionId id)
        -> std::optional<ClassInstanceActual> {
        const auto record = unit.find_expression(id);
        if (!record || record->systemverilog == nullptr
            || !record->systemverilog->referenced_name) {
            return std::nullopt;
        }
        const auto& expression = *record->systemverilog;
        const auto& name = *expression.referenced_name;
        if (name.selected || !name.class_scoped) {
            return std::nullopt;
        }
        const CompiledDesignResolver resolver { unit };
        TypeReference reference;
        sv::set_type_target_path(reference, sv::name_path(name));
        reference.target.source = name.source;
        reference.named = true;
        reference.source_order = name.source_order;
        // What analysis stored for the dependent name's qualifier (gate BD2
        // K3): the type parameter V the typedef is selected through.
        reference.qualifier = name.qualifier;
        const auto scoped = resolver.systemverilog_class_scoped_typedef(
            reference, expression.scope);
        if (!scoped || !scoped->declared_type
            || class_parameter(scoped->formal)) {
            return std::nullopt;
        }
        auto type = resolver.systemverilog_dependent_type(
            name, expression.scope);
        if (!type) {
            return std::nullopt;
        }
        ClassInstanceActual actual;
        actual.expression = id;
        actual.type = std::move(*type);
        actual.scope_class = scoped->owner;
        actual.scoped_typedef = *scoped->declared_type;
        return actual;
    };
    // A type actual that names a type parameter of the instance rather
    // than of a class (`C #(U)` in `module m #(type U)`): the type U is
    // bound to in this instance (IEEE 1800-2023 8.25, 23.2.2, 6.20.3),
    // from the declaration analysis stored for the name.
    const auto instance_type_parameter = [&](const ExpressionId id)
        -> std::optional<ClassInstanceActual> {
        const auto record = unit.find_expression(id);
        if (!record || record->systemverilog == nullptr
            || record->systemverilog->kind != ExpressionKind::name
            || !record->systemverilog->referenced_name) {
            return std::nullopt;
        }
        const auto& expression = *record->systemverilog;
        const CompiledDesignResolver resolver { unit };
        const auto selected = expression.referenced_name->selected
            ? expression.referenced_name->selected
            : resolver.resolve_systemverilog_expression(id).unique();
        if (!selected || class_parameter(*selected)) {
            return std::nullopt;
        }
        const auto view = unit.find_declaration(*selected);
        if (!view || view->systemverilog == nullptr
            || view->systemverilog->form != DeclarationForm::type_parameter) {
            return std::nullopt;
        }
        auto reference = named_type_reference(*view->systemverilog);
        reference.target.source = expression.source;
        auto type = resolver.effective_systemverilog_type(
            reference, expression.scope);
        if (!type) {
            return std::nullopt;
        }
        ClassInstanceActual actual;
        actual.expression = id;
        actual.type = std::move(*type);
        return actual;
    };
    std::function<void(const TypeReference&)> walk_type;
    walk_type = [&](const TypeReference& reference) {
        for (const auto& actual : reference.interface_parameter_actuals) {
            if (actual.type) {
                walk_type(*actual.type);
            }
            if (!actual.expression) {
                continue;
            }
            if (auto type = instance_type_parameter(*actual.expression)) {
                values.push_back(std::move(*type));
                continue;
            }
            if (auto type = dependent_type(*actual.expression)) {
                values.push_back(std::move(*type));
                continue;
            }
            visited.clear();
            if (!reads_instance_parameter(*actual.expression)) {
                continue;
            }
            // The whole actual folds in this instance: a real value, an
            // integral value, a string, else a four-state one.
            if (const auto real = real_value
                    ? real_value(*actual.expression)
                    : std::nullopt) {
                values.push_back({ *actual.expression, false, false, true,
                    support::systemverilog_real_text(*real) });
            } else if (const auto value
                = unit.evaluate_integral_expression(*actual.expression)) {
                values.push_back({ *actual.expression, false, false, false,
                    std::to_string(*value) });
            } else if (const auto text
                = unit.evaluate_string_expression(*actual.expression)) {
                values.push_back({ *actual.expression, false, true, false, *text });
            } else if (const auto bits
                = unit.evaluate_systemverilog_bits_expression(
                    *actual.expression)) {
                values.push_back({ *actual.expression, true, false, false,
                    std::to_string(bits->size()) + "'b" + *bits });
            }
        }
    };
    walk_type(type);
    return values;
}

std::vector<ClassSpecialization> portable_class_specializations(
    const std::span<const ClassSpecialization> specializations)
{
    std::vector<ClassSpecialization> result(
        specializations.begin(), specializations.end());
    const auto pooled = [](const ExpressionId id) {
        return id.valid() && id.value() >= interned_constant_base;
    };
    for (auto& specialization : result) {
        for (auto& parameter : specialization.parameters) {
            if (parameter.expression && pooled(*parameter.expression)) {
                parameter.expression.reset();
            }
            std::erase_if(parameter.context_bindings,
                [&](const auto& binding) { return pooled(binding.second); });
        }
    }
    return result;
}

void reintern_class_constants(
    const std::span<ClassSpecialization> specializations, const Hir& hir)
{
    for (auto& specialization : specializations) {
        for (auto& parameter : specialization.parameters) {
            if (parameter.constant_kind != ExpressionKind::invalid) {
                parameter.expression = hir.intern_constant(
                    parameter.constant_kind, parameter.constant_text);
            }
        }
    }
}

ClassSpecializationResult specialize_classes(
    const CompiledDesign& design,
    const std::span<const ClassSpecializationRequest> requests)
{
    return specialize_classes(
        design.semantics, design.systemverilog_hir, requests);
}

ClassSpecializationResult specialize_classes(
    const Model& semantics,
    const Hir& hir,
    const std::span<const ClassSpecializationRequest> requests)
{
    ClassSpecializer specializer { semantics, hir };
    specializer.run(requests);
    return std::move(specializer.result());
}

ClassSpecializationResult specialize_classes_binding_constraints(
    const CompiledDesign& design)
{
    ClassSpecializer specializer { design.semantics, design.systemverilog_hir };
    specializer.run({ });
    specializer.bind_constraints(design);
    return std::move(specializer.result());
}

} // namespace fsim::semantic::sv
