// SPDX-License-Identifier: Apache-2.0
#include "vhdl_callable_legality.hpp"

#include "fsim/semantic/vhdl_native_identity.hpp"

#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace fsim::elaboration {
namespace {

    using Failure = VhdlCallableLegalityFailure;

    semantic::vhdl::ValueDomain expression_domain(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::ExpressionId expression_id)
    {
        const auto expression = specialization.find_expression(
            expression_id);
        if (!expression || expression->vhdl == nullptr) {
            return semantic::vhdl::ValueDomain::unknown;
        }
        using Kind = semantic::vhdl::ExpressionKind;
        switch (expression->vhdl->kind) {
        case Kind::integer_literal:
            return semantic::vhdl::ValueDomain::integer;
        case Kind::boolean_literal:
            return semantic::vhdl::ValueDomain::boolean;
        case Kind::logic_literal:
            // A character literal is a value of the enumeration type its
            // context gives it (9.3.2): STD_ULOGIC's '1' is a Logic9 value
            // (R62-5: an architecture function's `cin : std_ulogic := '1'`
            // was rejected).
            return semantic::vhdl_intrinsic_enumeration_of(
                       specialization, expression->vhdl->type)
                    == support::VhdlIntrinsicEnumeration::std_ulogic
                ? semantic::vhdl::ValueDomain::logic9
                : semantic::vhdl::ValueDomain::bit2;
        case Kind::string_literal:
            return semantic::vhdl::ValueDomain::string;
        default:
            break;
        }
        const auto selected = expression->vhdl->referenced_name
            ? expression->vhdl->referenced_name->selected
            : std::nullopt;
        const auto declaration = selected
            ? specialization.find_declaration(*selected)
            : std::nullopt;
        if (declaration && declaration->vhdl != nullptr
            && declaration->vhdl->subtype) {
            return declaration->vhdl->subtype->domain;
        }
        return semantic::vhdl::ValueDomain::unknown;
    }

    bool default_matches_formal(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::vhdl::Declaration& formal)
    {
        if (!formal.initializer || !formal.subtype) {
            return true;
        }
        const auto actual = expression_domain(
            specialization, *formal.initializer);
        const auto expected = formal.subtype->domain;
        // A string literal is a value of any one-dimensional array of
        // character-literal elements, such as BIT_VECTOR (IEEE 1076-2008
        // 9.3.2).
        const bool string_literal_array = actual
                == semantic::vhdl::ValueDomain::string
            && (expected == semantic::vhdl::ValueDomain::bit2
                || expected == semantic::vhdl::ValueDomain::logic9);
        return actual == semantic::vhdl::ValueDomain::unknown
            || expected == semantic::vhdl::ValueDomain::unknown
            || actual == expected || string_literal_array;
    }

    class Validator final {
    public:
        explicit Validator(
            const semantic::SpecializedHirUnit& specialization)
            : specialization_ { specialization }
        {
            const auto unit = specialization.design().find_unit(specialization.unit());
            purity_rules_ = !unit || unit->vhdl == nullptr || unit->vhdl->standard != "1987";
        }

        std::vector<Failure> validate(
            const std::span<const semantic::DeclarationId> declarations)
        {
            for (const auto declaration : declarations) {
                validate_declaration(declaration);
            }
            return std::move(failures_);
        }

    private:
        void validate_declaration(
            const semantic::DeclarationId declaration_id)
        {
            if (!visited_declarations_.insert(
                    declaration_id.value()).second) {
                return;
            }
            const auto declaration = specialization_.find_declaration(
                declaration_id);
            if (!declaration || declaration->vhdl == nullptr) {
                return;
            }
            const auto& source = *declaration->vhdl;
            if (source.callable && source.callable->defined) {
                validate_defaults(source);
                if (purity_rules_ && source.callable->function
                    && source.callable->pure) {
                    validate_purity(source);
                }
            }
            for (const auto child : source.children) {
                validate_declaration(child);
            }
        }

        void validate_defaults(
            const semantic::vhdl::Declaration& callable)
        {
            for (const auto formal_id : callable.callable->formals) {
                const auto formal = specialization_.find_declaration(
                    formal_id);
                if (!formal || formal->vhdl == nullptr
                    || !formal->vhdl->initializer
                    || default_matches_formal(
                        specialization_, *formal->vhdl)) {
                    continue;
                }
                const auto initializer = specialization_.find_expression(
                    *formal->vhdl->initializer);
                failures_.push_back({
                    callable.callable->function
                        ? "FSIM-ELAB-VHLEGAL-007"
                        : "FSIM-ELAB-VHLEGAL-008",
                    "default for VHDL "
                        + std::string {
                            callable.callable->function
                                ? "function"
                                : "procedure"
                        }
                        + " formal '" + formal->vhdl->name
                        + "' does not match its subtype",
                    initializer && initializer->vhdl != nullptr
                        ? initializer->vhdl->source
                        : formal->vhdl->source,
                });
            }
        }

        // Whether operand `index` is an object that `expression` names only
        // for its bounds (`s'length`): no reference to its value.
        [[nodiscard]] bool names_bounds(const semantic::vhdl::Expression& expression,
            const std::size_t index) const
        {
            using Attribute = semantic::vhdl::PredefinedAttribute;
            if (index != 0U || !expression.predefined_attribute
                || (*expression.predefined_attribute > Attribute::ascending
                    && *expression.predefined_attribute != Attribute::element
                    && *expression.predefined_attribute != Attribute::subtype)) {
                return false;
            }
            const auto prefix = specialization_.find_expression(expression.operands.front());
            return prefix && prefix->vhdl != nullptr
                && prefix->vhdl->kind == semantic::vhdl::ExpressionKind::name;
        }

        void validate_purity(
            const semantic::vhdl::Declaration& function)
        {
            std::unordered_set<std::uint32_t> formals;
            for (const auto formal : function.callable->formals) {
                formals.insert(formal.value());
            }
            bool reads_signal { };
            std::string signal_name;
            // A variable declared outside the function: one of a region that
            // contains it, or a shared one. No file at all (4.3).
            std::optional<std::string> outside;
            // An impure function the pure one calls (4.3).
            std::optional<std::string> impure_child;
            // Whether the function is declared in the region `scope` or in one
            // within it.
            const auto encloses_function = [&](const semantic::ScopeId scope) {
                const auto& scopes = specialization_.design().semantics.scopes();
                auto region = std::optional { function.scope };
                for (std::size_t depth { }; region && region->valid()
                    && region->value() < scopes.size() && depth < scopes.size(); ++depth) {
                    if (*region == scope) {
                        return true;
                    }
                    region = scopes[region->value()].parent;
                }
                return false;
            };
            const auto declared_outside = [&](const semantic::vhdl::Declaration& object) {
                return !formals.contains(object.id.value()) && !object.callable
                    && encloses_function(object.scope);
            };
            bool calls_procedure { };
            // A procedure declared in the function and called by it: the
            // function is its parent, its signals are VHLEGAL-006's.
            bool in_procedure { };
            std::unordered_set<std::uint32_t> statements;
            std::unordered_set<std::uint32_t> expressions;
            const auto inspect_expression = [&](
                                                const auto& self,
                                                const semantic::ExpressionId expression_id) -> void {
                if (!expressions.insert(expression_id.value()).second) {
                    return;
                }
                const auto expression = specialization_.find_expression(
                    expression_id);
                if (!expression || expression->vhdl == nullptr) {
                    return;
                }
                const auto selected = expression->vhdl->referenced_name
                    ? expression->vhdl->referenced_name->selected
                    : std::nullopt;
                auto declaration = selected
                    ? specialization_.find_declaration(*selected)
                    : std::nullopt;
                // An object alias is a reference to what it denotes (6.6.2):
                // a whole object by its declaration, a part of one by the
                // aliased name.
                std::unordered_set<std::uint32_t> aliases;
                while (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form == semantic::vhdl::DeclarationForm::alias
                    && !declaration->vhdl->initializer
                    && declaration->vhdl->alias_target
                    && declaration->vhdl->alias_target->selected
                    && aliases.insert(declaration->vhdl->id.value()).second) {
                    declaration = specialization_.find_declaration(
                        *declaration->vhdl->alias_target->selected);
                }
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form == semantic::vhdl::DeclarationForm::alias
                    && declaration->vhdl->initializer) {
                    self(self, *declaration->vhdl->initializer);
                }
                if (!in_procedure && declaration && declaration->vhdl != nullptr
                    && !formals.contains(declaration->vhdl->id.value())
                    && (declaration->vhdl->form
                            == semantic::vhdl::DeclarationForm::signal
                        || declaration->vhdl->object_class
                            == semantic::vhdl::ObjectClass::signal)) {
                    reads_signal = true;
                    signal_name = declaration->vhdl->name;
                }
                const auto is_object = [](const semantic::vhdl::Declaration& object,
                                           const semantic::vhdl::DeclarationForm form,
                                           const semantic::vhdl::ObjectClass object_class) {
                    return object.form == form || object.object_class == object_class;
                };
                const auto is_variable = [&](const semantic::vhdl::Declaration& object) {
                    return is_object(object, semantic::vhdl::DeclarationForm::variable,
                        semantic::vhdl::ObjectClass::variable);
                };
                const bool file = declaration && declaration->vhdl != nullptr
                    && is_object(*declaration->vhdl, semantic::vhdl::DeclarationForm::file,
                        semantic::vhdl::ObjectClass::file);
                // A call of an impure method has its own error
                // (FSIM-ELAB-VHPROTECTED-022).
                const auto method = expression->vhdl->resolved_declaration
                    ? specialization_.find_declaration(*expression->vhdl->resolved_declaration)
                    : std::nullopt;
                const bool impure_method = method && method->vhdl != nullptr
                    && method->vhdl->callable && !method->vhdl->callable->pure;
                const bool calls_impure = declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->callable && !declaration->vhdl->callable->pure
                    && declaration->vhdl->form == semantic::vhdl::DeclarationForm::function;
                if (!impure_child && calls_impure) {
                    impure_child = declaration->vhdl->name;
                }
                if (declaration && declaration->vhdl != nullptr && !outside && !impure_method
                    && (file || is_variable(*declaration->vhdl))) {
                    const bool outer = declared_outside(*declaration->vhdl);
                    if (file || outer) {
                        outside = (file ? "file '" : "variable '") + declaration->vhdl->name
                            + (outer ? "' declared outside it" : "'");
                    }
                }
                for (std::size_t index { }; index < expression->vhdl->operands.size(); ++index) {
                    if (!names_bounds(*expression->vhdl, index)) {
                        self(self, expression->vhdl->operands[index]);
                    }
                }
                for (const auto& association :
                    expression->vhdl->associations) {
                    self(self, association.value);
                    for (const auto choice : association.choices) {
                        self(self, choice);
                    }
                }
            };
            // The initial values of a subprogram's own declarations.
            const auto inspect_declarations = [&](const semantic::vhdl::Declaration& subprogram) {
                for (const auto child : subprogram.children) {
                    const auto local = specialization_.find_declaration(child);
                    if (local && local->vhdl != nullptr && !local->vhdl->callable
                        && local->vhdl->form != semantic::vhdl::DeclarationForm::alias
                        && local->vhdl->initializer) {
                        inspect_expression(inspect_expression, *local->vhdl->initializer);
                    }
                }
            };
            std::unordered_set<std::uint32_t> procedures;
            const auto inspect_statement = [&](
                                               const auto& self,
                                               const semantic::StatementId statement_id) -> void {
                if (!statements.insert(statement_id.value()).second) {
                    return;
                }
                const auto statement = specialization_.find_statement(
                    statement_id);
                if (!statement || statement->vhdl == nullptr) {
                    return;
                }
                const auto& record = *statement->vhdl;
                // A procedure called by a pure function may not reference a
                // signal declared outside it (IEEE 1076-2008 4.10).
                if (record.kind
                        == semantic::vhdl::StatementKind::procedure_call
                    && record.procedure.selected) {
                    const auto procedure = specialization_.find_declaration(
                        *record.procedure.selected);
                    if (procedure && procedure->vhdl != nullptr
                        && procedure->vhdl->callable
                        && procedure_reads_outside_signal(
                            *procedure->vhdl)) {
                        calls_procedure = true;
                    }
                    if (procedure && procedure->vhdl != nullptr
                        && procedure->vhdl->callable && function.nested_scope
                        && procedure->vhdl->scope == *function.nested_scope
                        && procedures.insert(procedure->vhdl->id.value()).second) {
                        const bool enclosing = std::exchange(in_procedure, true);
                        inspect_declarations(*procedure->vhdl);
                        for (const auto nested : procedure->vhdl->statements) {
                            self(self, nested);
                        }
                        in_procedure = enclosing;
                    }
                }
                const auto inspect_optional = [&](const auto expression) {
                    if (expression) {
                        inspect_expression(inspect_expression, *expression);
                    }
                };
                inspect_optional(record.target);
                inspect_optional(record.value);
                inspect_optional(record.condition);
                inspect_optional(record.loop_initial);
                inspect_optional(record.loop_limit);
                inspect_optional(record.guard);
                inspect_optional(record.report);
                inspect_optional(record.severity);
                for (const auto& actual : record.procedure_arguments) {
                    inspect_expression(inspect_expression, actual.actual);
                }
                for (const auto& element : record.waveform) {
                    inspect_expression(inspect_expression, element.value);
                }
                for (const auto nested : record.statements) {
                    self(self, nested);
                }
                for (const auto nested : record.else_statements) {
                    self(self, nested);
                }
                for (const auto& alternative : record.alternatives) {
                    for (const auto choice : alternative.choices) {
                        inspect_expression(inspect_expression, choice);
                    }
                    for (const auto nested : alternative.statements) {
                        self(self, nested);
                    }
                }
            };
            inspect_declarations(function);
            for (const auto statement : function.statements) {
                inspect_statement(inspect_statement, statement);
            }
            if (reads_signal) {
                failures_.push_back({
                    "FSIM-ELAB-VHLEGAL-005",
                    "pure VHDL function '" + function.name
                        + "' reads signal '" + signal_name + "'",
                    function.source,
                });
            }
            if (outside) {
                failures_.push_back({
                    "FSIM-ELAB-VHLEGAL-010",
                    "pure VHDL function '" + function.name + "' references "
                        + *outside,
                    function.source,
                });
            }
            if (impure_child) {
                failures_.push_back({
                    "FSIM-ELAB-VHLEGAL-011",
                    "pure VHDL function '" + function.name
                        + "' calls impure function '" + *impure_child + "'",
                    function.source,
                });
            }
            if (calls_procedure) {
                failures_.push_back({
                    "FSIM-ELAB-VHLEGAL-006",
                    "pure VHDL function '" + function.name
                        + "' calls a procedure that references a signal "
                          "declared outside it",
                    function.source,
                });
            }
        }

        // Whether a procedure body (or a procedure it calls) references a
        // signal that is not one of its formals.
        bool procedure_reads_outside_signal(
            const semantic::vhdl::Declaration& procedure)
        {
            if (const auto known = procedure_reads_.find(procedure.id.value());
                known != procedure_reads_.end()) {
                return known->second;
            }
            // A recursive call sees `false` until the body is inspected.
            procedure_reads_.emplace(procedure.id.value(), false);
            std::unordered_set<std::uint32_t> formals;
            for (const auto formal : procedure.callable->formals) {
                formals.insert(formal.value());
            }
            bool found { };
            std::unordered_set<std::uint32_t> expressions;
            const auto inspect_expression = [&](const auto& self,
                                                const semantic::ExpressionId id)
                -> void {
                if (found || !expressions.insert(id.value()).second) {
                    return;
                }
                const auto expression = specialization_.find_expression(id);
                if (!expression || expression->vhdl == nullptr) {
                    return;
                }
                const auto selected = expression->vhdl->referenced_name
                    ? expression->vhdl->referenced_name->selected
                    : std::nullopt;
                const auto declaration = selected
                    ? specialization_.find_declaration(*selected)
                    : std::nullopt;
                if (declaration && declaration->vhdl != nullptr
                    && !formals.contains(declaration->vhdl->id.value())
                    && (declaration->vhdl->form
                            == semantic::vhdl::DeclarationForm::signal
                        || declaration->vhdl->object_class
                            == semantic::vhdl::ObjectClass::signal)) {
                    found = true;
                    return;
                }
                for (std::size_t index { }; index < expression->vhdl->operands.size(); ++index) {
                    if (!names_bounds(*expression->vhdl, index)) {
                        self(self, expression->vhdl->operands[index]);
                    }
                }
            };
            std::unordered_set<std::uint32_t> statements;
            const auto inspect_statement = [&](const auto& self,
                                               const semantic::StatementId id)
                -> void {
                if (found || !statements.insert(id.value()).second) {
                    return;
                }
                const auto statement = specialization_.find_statement(id);
                if (!statement || statement->vhdl == nullptr) {
                    return;
                }
                const auto& record = *statement->vhdl;
                for (const auto expression : { record.target, record.value,
                         record.condition }) {
                    if (expression) {
                        inspect_expression(inspect_expression, *expression);
                    }
                }
                for (const auto& actual : record.procedure_arguments) {
                    inspect_expression(inspect_expression, actual.actual);
                }
                if (record.kind
                        == semantic::vhdl::StatementKind::procedure_call
                    && record.procedure.selected) {
                    const auto nested = specialization_.find_declaration(
                        *record.procedure.selected);
                    if (nested && nested->vhdl != nullptr
                        && nested->vhdl->callable
                        && procedure_reads_outside_signal(*nested->vhdl)) {
                        found = true;
                        return;
                    }
                }
                for (const auto child : record.statements) {
                    self(self, child);
                }
                for (const auto child : record.else_statements) {
                    self(self, child);
                }
                for (const auto& alternative : record.alternatives) {
                    for (const auto child : alternative.statements) {
                        self(self, child);
                    }
                }
            };
            for (const auto statement : procedure.statements) {
                inspect_statement(inspect_statement, statement);
            }
            procedure_reads_[procedure.id.value()] = found;
            return found;
        }

        const semantic::SpecializedHirUnit& specialization_;
        // VHDL-1987 has no pure functions; 1076-1993 introduced them.
        bool purity_rules_ { true };
        std::unordered_set<std::uint32_t> visited_declarations_;
        std::unordered_map<std::uint32_t, bool> procedure_reads_;
        std::vector<Failure> failures_;
    };

} // namespace

std::vector<VhdlCallableLegalityFailure>
validate_vhdl_callable_legality(
    const semantic::SpecializedHirUnit& specialization,
    const std::span<const semantic::DeclarationId> declarations)
{
    return Validator { specialization }.validate(declarations);
}

} // namespace fsim::elaboration
