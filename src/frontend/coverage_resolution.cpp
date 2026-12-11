// SPDX-License-Identifier: Apache-2.0
#include "fsim/frontend/coverage_resolution.hpp"
#include "parser_library.hpp"
#include "fsim/frontend/coverage_cross_inventory.hpp"
#include "fsim/frontend/coverage_limits.hpp"
#include "fsim/frontend/coverage_options.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/frontend/coverage_identity.hpp"
#include "fsim/support/trace.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace fsim::frontend {

namespace {

    struct CovergroupEntry {
        SystemVerilogCovergroupDeclaration* declaration { };
        std::string owner_identity;
        // The identifiers of the scope declaring the covergroup: its class's
        // identity path, or the unit's name (gate BE R5).
        support::ScopedName lexical_path;
        std::string class_identity;
        std::string base_class_identity;
        std::set<std::string> owner_objects;
    };

    struct ClassCoverageEntry {
        std::string identity;
        std::string base_identity;
        std::set<std::string> objects;
    };

    void diagnose(
        std::vector<Diagnostic>& diagnostics,
        std::string code,
        std::string message,
        const SourceSpan& span)
    {
        diagnostics.push_back({ DiagnosticSeverity::Error,
            std::move(code),
            std::move(message),
            span,
            span.expansion_stack });
    }

    [[nodiscard]] std::string unit_identity(const DesignUnit& unit)
    {
        return (unit.library.empty() ? std::string { "work" } : unit.library)
            + "." + unit.name;
    }

    [[nodiscard]] std::string token_spelling(
        const std::span<const Token> tokens)
    {
        std::string result;
        for (const auto& token : tokens)
            result += token.text;
        return result;
    }

    [[nodiscard]] std::string expression_identity(
        const Expression& expression)
    {
        std::ostringstream result;
        result << static_cast<unsigned>(expression.kind) << ':' << expression.text;
        if (!expression.call_argument_names.empty()) {
            result << '[';
            for (const auto& name : expression.call_argument_names) {
                result << name << ';';
            }
            result << ']';
        }
        result << '(';
        for (const auto& operand : expression.operands) {
            result << expression_identity(operand) << ';';
        }
        result << ')';
        return result.str();
    }

    [[nodiscard]] bool coverage_keyword(const std::string_view text)
    {
        static const std::set<std::string_view> keywords {
            "iff", "with", "function", "sample", "posedge", "negedge",
            "edge", "or", "and", "not", "inside", "intersect", "binsof",
            "bins", "illegal_bins", "ignore_bins", "option", "type_option",
            "this", "super"
        };
        return keywords.contains(text)
            || (!text.empty() && text.front() == '$');
    }

    [[nodiscard]] std::set<std::string> unit_objects(
        const DesignUnit& unit)
    {
        std::set<std::string> result;
        for (const auto& port : unit.ports)
            result.insert(port.name);
        for (const auto& signal : unit.signals)
            result.insert(signal.name);
        for (const auto& variable : unit.variables)
            result.insert(variable.name);
        for (const auto& parameter : unit.parameters)
            result.insert(parameter.name);
        for (const auto& function : unit.functions)
            result.insert(function.name);
        for (const auto& task : unit.tasks)
            result.insert(task.name);
        return result;
    }

    void refresh_specialization_identity(
        SystemVerilogCovergroupDeclaration& declaration)
    {
        std::string profile;
        for (const auto& formal : declaration.formals) {
            profile += formal.name + ":"
                + token_spelling(formal.type_tokens) + "="
                + token_spelling(formal.default_tokens) + ";";
        }
        if (declaration.sampling) {
            profile += declaration.sampling->kind
                    == SystemVerilogCovergroupSamplingKind::WithFunctionSample
                ? "sample:"
                : "event:";
            for (const auto& formal : declaration.sampling->formals) {
                profile += formal.name + ":"
                    + token_spelling(formal.type_tokens) + ";";
            }
            if (declaration.sampling->kind
                == SystemVerilogCovergroupSamplingKind::Event) {
                profile += token_spelling(declaration.sampling->tokens);
            }
        }
        declaration.specialization_identity
            = declaration.canonical_identity + "<" + profile + ">";
    }

    void add_entry(
        std::vector<CovergroupEntry>& entries,
        SystemVerilogCovergroupDeclaration& declaration,
        std::string owner,
        support::ScopedName lexical,
        std::set<std::string> objects,
        std::string class_identity = { },
        std::string base_class_identity = { })
    {
        declaration.owner_identity = owner;
        declaration.canonical_identity
            = coverage_member_identity(owner, declaration.name);
        declaration.runtime_identity_prefix = declaration.canonical_identity + "@";
        refresh_specialization_identity(declaration);
        entries.push_back({ &declaration,
            std::move(owner),
            std::move(lexical),
            std::move(class_identity),
            std::move(base_class_identity),
            std::move(objects) });
    }

    void collect_class_entries(
        SystemVerilogClassDeclaration& class_declaration,
        const std::string& library,
        const std::set<std::string>& enclosing_objects,
        std::vector<CovergroupEntry>& entries,
        std::vector<ClassCoverageEntry>& classes)
    {
        auto objects = enclosing_objects;
        for (const auto& property : class_declaration.properties) {
            objects.insert(property.declaration.name);
        }
        for (const auto& method : class_declaration.methods) {
            objects.insert(method.name);
        }
        const auto owner = library + "." + class_declaration.canonical_identity;
        const auto class_identity = class_declaration.canonical_identity;
        const auto base_class_identity = class_declaration.base
            ? class_declaration.base->declaration_identity
            : std::string { };
        classes.push_back(
            { class_identity, base_class_identity, objects });
        for (auto& covergroup : class_declaration.covergroups) {
            add_entry(
                entries,
                covergroup,
                owner,
                class_declaration.identity_path,
                objects,
                class_identity,
                base_class_identity);
        }
        for (auto& nested : class_declaration.nested_classes) {
            collect_class_entries(
                nested, library, objects, entries, classes);
        }
    }

    // The covergroups the type `type` names (`cg`, `C::cg`, `p::C::cg`)
    // from `owner_identity`, by identifiers.
    [[nodiscard]] std::vector<CovergroupEntry*> find_covergroups(
        std::vector<CovergroupEntry>& entries,
        const Type& type,
        const std::string_view owner_identity)
    {
        std::vector<CovergroupEntry*> result;
        const auto written = named_type_name(type);
        if (written.empty()) {
            return result;
        }
        for (auto& entry : entries) {
            const auto& declaration = *entry.declaration;
            const auto declared = entry.lexical_path.child(declaration.name);
            // Named by its identity (a name the resolver already
            // canonicalized) or as declared.
            const bool exact = declared == written
                || declaration.canonical_identity == support::spelled(written);
            const bool local = entry.owner_identity == owner_identity
                && !written.scoped() && declaration.name == written.last();
            const bool qualified_suffix
                = written.scoped() && declared.ends_with(written);
            if (exact || local || qualified_suffix)
                result.push_back(&entry);
        }
        return result;
    }

    void collect_references(
        SystemVerilogCovergroupDeclaration& declaration,
        SystemVerilogCoverageDeclaration& item,
        const std::span<const Token> tokens,
        const std::set<std::string>& constructor_formals,
        const std::set<std::string>& sample_formals,
        const std::map<std::string, std::size_t>& coverpoints,
        const std::set<std::string>& owner_objects,
        std::vector<Diagnostic>& diagnostics)
    {
        std::size_t position { };
        while (position < tokens.size()) {
            if (tokens[position].kind != TokenKind::Identifier
                || coverage_keyword(tokens[position].text)) {
                ++position;
                continue;
            }
            const auto begin = position;
            std::string name = tokens[position].text;
            bool qualified { };
            while (position + 2U < tokens.size()
                && (tokens[position + 1U].kind == TokenKind::Dot
                    || tokens[position + 1U].kind == TokenKind::Scope)
                && tokens[position + 2U].kind == TokenKind::Identifier) {
                support::append_selected(name, tokens[position + 2U].text,
                    tokens[position + 1U].kind == TokenKind::Scope);
                position += 2U;
                qualified = true;
            }
            SystemVerilogCoverageReference reference;
            if (qualified) {
                reference.kind = SystemVerilogCoverageReferenceKind::Qualified;
                reference.canonical_name = name;
            } else if (constructor_formals.contains(name)) {
                reference.kind = SystemVerilogCoverageReferenceKind::ConstructorFormal;
                reference.canonical_name = coverage_member_identity(
                    declaration.canonical_identity, name);
            } else if (sample_formals.contains(name)) {
                reference.kind = SystemVerilogCoverageReferenceKind::SampleFormal;
                reference.canonical_name = coverage_member_identity(
                    declaration.canonical_identity, "sample", name);
            } else if (const auto found = coverpoints.find(name);
                found != coverpoints.end()) {
                reference.kind = SystemVerilogCoverageReferenceKind::Coverpoint;
                reference.canonical_name = coverage_member_identity(
                    declaration.canonical_identity, name);
            } else if (owner_objects.contains(name)) {
                reference.kind = SystemVerilogCoverageReferenceKind::OwnerObject;
                reference.canonical_name = coverage_member_identity(
                    declaration.owner_identity, name);
            } else {
                diagnose(
                    diagnostics,
                    "FSIM-SV-SEM-208",
                    "coverage expression name '" + name
                        + "' is not visible from covergroup '"
                        + declaration.canonical_identity + "'",
                    tokens[begin].span);
                ++position;
                continue;
            }
            reference.tokens.assign(
                tokens.begin() + static_cast<std::ptrdiff_t>(begin),
                tokens.begin() + static_cast<std::ptrdiff_t>(position + 1U));
            reference.span = cover(
                reference.tokens.front().span,
                reference.tokens.back().span);
            item.references.push_back(std::move(reference));
            ++position;
        }
    }

    void resolve_declaration(
        CovergroupEntry& entry,
        std::vector<Diagnostic>& diagnostics)
    {
        auto& declaration = *entry.declaration;
        std::set<std::string> constructor_formals;
        for (const auto& formal : declaration.formals) {
            constructor_formals.insert(formal.name);
        }
        std::set<std::string> sample_formals;
        if (declaration.sampling) {
            for (const auto& formal : declaration.sampling->formals) {
                sample_formals.insert(formal.name);
            }
        }
        std::map<std::string, std::size_t> coverpoints;
        for (const auto& item : declaration.coverage_declarations) {
            if (item.kind == SystemVerilogCoverageDeclarationKind::Coverpoint) {
                coverpoints.emplace(item.name, item.declaration_index);
            }
        }
        for (auto& item : declaration.coverage_declarations) {
            item.references.clear();
            if (item.kind == SystemVerilogCoverageDeclarationKind::Coverpoint) {
                collect_references(
                    declaration,
                    item,
                    item.expression_tokens,
                    constructor_formals,
                    sample_formals,
                    coverpoints,
                    entry.owner_objects,
                    diagnostics);
            } else {
                for (auto& operand : item.cross_operands) {
                    if (item.inherited
                        && operand.resolved_declaration_index) {
                        continue;
                    }
                    if (const auto found = coverpoints.find(operand.name);
                        found != coverpoints.end()) {
                        operand.resolved_declaration_index = found->second;
                    } else if (
                        constructor_formals.contains(operand.name)
                        || sample_formals.contains(operand.name)
                        || entry.owner_objects.contains(operand.name)) {
                        operand.implicit_coverpoint = true;
                    } else {
                        diagnose(
                            diagnostics,
                            "FSIM-SV-SEM-209",
                            "cross operand '" + operand.name
                                + "' does not name a coverpoint or visible expression",
                            operand.span);
                    }
                }
                for (const auto& bin : item.bins) {
                    const auto& tokens = bin.cross_selection_tokens;
                    bool saw_selection = std::ranges::any_of(
                        tokens,
                        [&](const Token& token) {
                            return token.kind == TokenKind::Identifier
                                && token.text == item.name;
                        });
                    for (std::size_t index = 0; index < tokens.size(); ++index) {
                        if (tokens[index].text != "binsof")
                            continue;
                        saw_selection = true;
                        if (index + 3U >= tokens.size()
                            || tokens[index + 1U].kind != TokenKind::LeftParen) {
                            diagnose(
                                diagnostics,
                                "FSIM-SV-SEM-216",
                                "cross bin '" + bin.name
                                    + "' has an empty or malformed binsof selection",
                                bin.span);
                            break;
                        }
                        std::size_t right = index + 2U;
                        int depth { 1 };
                        for (; right < tokens.size(); ++right) {
                            if (tokens[right].kind == TokenKind::LeftParen)
                                ++depth;
                            if (tokens[right].kind == TokenKind::RightParen)
                                --depth;
                            if (depth == 0)
                                break;
                        }
                        if (right >= tokens.size() || right == index + 2U
                            || tokens[index + 2U].kind != TokenKind::Identifier) {
                            diagnose(
                                diagnostics,
                                "FSIM-SV-SEM-216",
                                "cross bin '" + bin.name
                                    + "' has an empty or malformed binsof selection",
                                bin.span);
                            break;
                        }
                        const auto operand_name = tokens[index + 2U].text;
                        const auto operand_count = std::ranges::count(
                            item.cross_operands,
                            operand_name,
                            &SystemVerilogCoverageCrossOperand::name);
                        if (operand_count != 1) {
                            diagnose(
                                diagnostics,
                                "FSIM-SV-SEM-216",
                                "binsof selection '" + operand_name
                                    + "' is empty or ambiguous in cross '" + item.name + "'",
                                tokens[index + 2U].span);
                            break;
                        }
                        std::optional<std::string> bin_name;
                        if (index + 4U < right
                            && tokens[index + 3U].kind == TokenKind::Dot
                            && tokens[index + 4U].kind == TokenKind::Identifier) {
                            bin_name = tokens[index + 4U].text;
                        } else if (right + 2U < tokens.size()
                            && tokens[right + 1U].kind == TokenKind::Dot
                            && tokens[right + 2U].kind == TokenKind::Identifier) {
                            bin_name = tokens[right + 2U].text;
                        }
                        if (bin_name) {
                            const auto operand = std::ranges::find(
                                item.cross_operands,
                                operand_name,
                                &SystemVerilogCoverageCrossOperand::name);
                            if (operand == item.cross_operands.end()
                                || !operand->resolved_declaration_index) {
                                diagnose(
                                    diagnostics,
                                    "FSIM-SV-SEM-216",
                                    "named bin selection '" + operand_name + "." + *bin_name
                                        + "' has no resolved coverpoint",
                                    bin.span);
                                break;
                            }
                            const auto& coverpoint = declaration.coverage_declarations[*operand->resolved_declaration_index];
                            const auto found_bin = std::ranges::find_if(
                                coverpoint.bins,
                                [&](const SystemVerilogCoverageBin& candidate) {
                                    return candidate.name == *bin_name
                                        || candidate.source_name == *bin_name;
                                });
                            if (found_bin == coverpoint.bins.end()) {
                                diagnose(
                                    diagnostics,
                                    "FSIM-SV-SEM-216",
                                    "named bin selection '" + operand_name + "." + *bin_name
                                        + "' is empty",
                                    bin.span);
                                break;
                            }
                        }
                        index = right;
                    }
                    if (!saw_selection) {
                        diagnose(
                            diagnostics,
                            "FSIM-SV-SEM-216",
                            "cross bin '" + bin.name
                                + "' has no binsof selection",
                            bin.span);
                    }
                }
            }
            collect_references(
                declaration,
                item,
                item.iff_tokens,
                constructor_formals,
                sample_formals,
                coverpoints,
                entry.owner_objects,
                diagnostics);
        }
    }

    void apply_inherited_covergroup_option(
        SystemVerilogCovergroupDeclaration& declaration,
        const SystemVerilogCovergroupOptionAssignment& option)
    {
        if (option.name == "real_interval"
            && option.evaluated_real_bits) {
            declaration.effective_real_interval_bits
                = option.evaluated_real_bits;
            return;
        }
        if (!option.evaluated_value) {
            return;
        }
        const auto value = *option.evaluated_value;
        if (option.name == "weight") {
            auto& target
                = option.scope == SystemVerilogCovergroupOptionScope::Type
                ? declaration.effective_type_weight
                : declaration.effective_instance_weight;
            target = static_cast<std::uint32_t>(value);
        } else if (option.name == "goal") {
            auto& target
                = option.scope == SystemVerilogCovergroupOptionScope::Type
                ? declaration.effective_type_goal
                : declaration.effective_instance_goal;
            target = static_cast<std::uint32_t>(value);
        } else if (option.name == "per_instance") {
            declaration.effective_per_instance = value != 0U;
        } else if (option.name == "merge_instances") {
            declaration.effective_merge_instances = value != 0U;
        } else if (option.name == "cross_retain_auto_bins") {
            declaration.effective_cross_retain_auto_bins = value != 0U;
        }
    }

    [[nodiscard]] std::optional<std::size_t> find_inherited_covergroup(
        std::vector<CovergroupEntry>& entries,
        const std::vector<ClassCoverageEntry>& classes,
        CovergroupEntry& entry)
    {
        auto class_identity = entry.base_class_identity;
        std::set<std::string> visited;
        while (!class_identity.empty() && visited.insert(class_identity).second) {
            const auto class_entry = std::ranges::find(
                classes, class_identity, &ClassCoverageEntry::identity);
            if (class_entry == classes.end()) {
                break;
            }
            entry.owner_objects.insert(
                class_entry->objects.begin(), class_entry->objects.end());
            if (const auto found = std::ranges::find_if(
                    entries,
                    [&](const CovergroupEntry& candidate) {
                        return candidate.class_identity == class_identity
                            && candidate.declaration->name
                                == entry.declaration->name;
                    });
                found != entries.end()) {
                return static_cast<std::size_t>(
                    std::distance(entries.begin(), found));
            }
            class_identity = class_entry->base_identity;
        }
        return std::nullopt;
    }

    bool resolve_entry(
        const std::size_t index,
        std::vector<CovergroupEntry>& entries,
        const std::vector<ClassCoverageEntry>& classes,
        std::vector<unsigned char>& states,
        std::vector<Diagnostic>& diagnostics)
    {
        if (states[index] == 2U) {
            return true;
        }
        auto& entry = entries[index];
        auto& declaration = *entry.declaration;
        if (states[index] == 1U) {
            diagnose(
                diagnostics,
                "FSIM-SV-SEM-263",
                "covergroup inheritance forms a cycle at '"
                    + declaration.canonical_identity + "'",
                declaration.span);
            return false;
        }
        states[index] = 1U;

        std::erase_if(
            declaration.coverage_declarations,
            [](const SystemVerilogCoverageDeclaration& item) {
                return item.inherited;
            });
        std::erase_if(
            declaration.option_assignments,
            [](const SystemVerilogCovergroupOptionAssignment& option) {
                return option.inherited;
            });
        for (std::size_t item_index = 0U;
             item_index < declaration.coverage_declarations.size();
             ++item_index) {
            auto& item = declaration.coverage_declarations[item_index];
            item.declaration_index = item_index;
            if (item.origin_covergroup_identity.empty()) {
                item.origin_covergroup_identity
                    = declaration.canonical_identity;
            }
        }

        if (declaration.extends_parent) {
            const auto base_index
                = find_inherited_covergroup(entries, classes, entry);
            if (!base_index) {
                diagnose(
                    diagnostics,
                    "FSIM-SV-SEM-262",
                    "covergroup '" + declaration.name
                        + "' has no declaration in a parent class",
                    declaration.name_span);
                states[index] = 2U;
                return false;
            }
            if (!resolve_entry(
                    *base_index, entries, classes, states, diagnostics)) {
                states[index] = 2U;
                return false;
            }
            const auto& base = *entries[*base_index].declaration;
            declaration.resolved_base_identity = base.canonical_identity;
            declaration.formals = base.formals;
            declaration.sampling = base.sampling;
            declaration.effective_instance_weight
                = base.effective_instance_weight;
            declaration.effective_instance_goal
                = base.effective_instance_goal;
            declaration.effective_type_weight = base.effective_type_weight;
            declaration.effective_type_goal = base.effective_type_goal;
            declaration.effective_per_instance = base.effective_per_instance;
            declaration.effective_merge_instances
                = base.effective_merge_instances;
            declaration.effective_cross_retain_auto_bins
                = base.effective_cross_retain_auto_bins;
            declaration.effective_real_interval_bits
                = base.effective_real_interval_bits;

            auto local_options = std::move(declaration.option_assignments);
            declaration.option_assignments = base.option_assignments;
            for (auto& option : declaration.option_assignments) {
                option.inherited = true;
            }
            for (auto& option : local_options) {
                option.inherited = false;
                apply_inherited_covergroup_option(declaration, option);
                declaration.option_assignments.push_back(std::move(option));
            }

            const auto offset = declaration.coverage_declarations.size();
            std::map<std::size_t, std::size_t> inherited_indices;
            for (std::size_t base_item_index = 0U;
                 base_item_index < base.coverage_declarations.size();
                 ++base_item_index) {
                inherited_indices.emplace(
                    base.coverage_declarations[base_item_index].declaration_index,
                    offset + base_item_index);
            }
            for (const auto& base_item : base.coverage_declarations) {
                auto inherited = base_item;
                inherited.inherited = true;
                inherited.declaration_index
                    = declaration.coverage_declarations.size();
                for (auto& operand : inherited.cross_operands) {
                    if (!operand.resolved_declaration_index) {
                        continue;
                    }
                    const auto remapped = inherited_indices.find(
                        *operand.resolved_declaration_index);
                    operand.resolved_declaration_index
                        = remapped == inherited_indices.end()
                        ? std::optional<std::size_t> { }
                        : std::optional<std::size_t> { remapped->second };
                }
                declaration.coverage_declarations.push_back(
                    std::move(inherited));
            }
        } else {
            declaration.resolved_base_identity.clear();
        }

        refresh_specialization_identity(declaration);
        resolve_declaration(entry, diagnostics);
        states[index] = 2U;
        return true;
    }

    void validate_actuals(
        const SystemVerilogCovergroupDeclaration& declaration,
        const Expression& construction,
        std::vector<Diagnostic>& diagnostics)
    {
        const auto& formals = declaration.formals;
        const auto& actuals = construction.operands;
        std::vector<bool> assigned(formals.size(), false);
        bool malformed { };
        for (std::size_t index = 0; index < actuals.size(); ++index) {
            std::size_t formal_index = index;
            if (index < construction.call_argument_names.size()
                && !construction.call_argument_names[index].empty()) {
                const auto found = std::ranges::find(
                    formals,
                    construction.call_argument_names[index],
                    &SystemVerilogCovergroupFormal::name);
                if (found == formals.end()) {
                    malformed = true;
                    continue;
                }
                formal_index = static_cast<std::size_t>(
                    std::distance(formals.begin(), found));
            }
            if (formal_index >= formals.size() || assigned[formal_index]) {
                malformed = true;
                continue;
            }
            assigned[formal_index] = true;
        }
        for (std::size_t index = 0; index < formals.size(); ++index) {
            if (!assigned[index] && formals[index].default_tokens.empty()) {
                malformed = true;
            }
        }
        if (malformed) {
            diagnose(
                diagnostics,
                "FSIM-SV-SEM-210",
                "covergroup constructor actuals do not match profile '"
                    + declaration.canonical_identity + "'",
                construction.span);
        }
    }

    [[nodiscard]] SystemVerilogScalarKind coverage_formal_scalar_kind(
        const std::span<const Token> tokens)
    {
        // The parser marks the built-in type each formal type token names.
        const auto names = [&](const support::SystemVerilogBuiltinType kind) {
            return std::ranges::any_of(tokens, [kind](const Token& token) {
                return token.systemverilog_builtin == kind;
            });
        };
        if (names(support::SystemVerilogBuiltinType::shortreal)) {
            return SystemVerilogScalarKind::ShortReal;
        }
        if (names(support::SystemVerilogBuiltinType::realtime)) {
            return SystemVerilogScalarKind::Realtime;
        }
        return names(support::SystemVerilogBuiltinType::real)
            ? SystemVerilogScalarKind::Real
            : SystemVerilogScalarKind::None;
    }

    [[nodiscard]] bool is_new_expression(const Expression& expression)
    {
        return expression.kind == ExpressionKind::Call
            && (expression.marker == support::ExpressionMarker::sv_new
                || expression.marker
                    == support::ExpressionMarker::sv_new_constructor);
    }

    // The variable a covergroup handle expression names: the last component
    // of a simple or hierarchical identifier, as for `x.sample()`.
    [[nodiscard]] std::string_view covergroup_handle_name(
        const Expression& expression)
    {
        if (expression.kind != ExpressionKind::Identifier)
            return { };
        const std::string_view text = expression.text;
        const auto dot = text.rfind('.');
        return dot == std::string_view::npos ? text : text.substr(dot + 1U);
    }

    // The constructor call of the first procedural `name = new(...)` in
    // `statements` (IEEE 1800-2023 19.4). A covergroup variable names one
    // instance for the whole design, so that call supplies the instance's
    // constructor actuals when the declaration has no initializer.
    [[nodiscard]] const Expression* find_procedural_construction(
        const std::vector<Statement>& statements,
        const std::string_view name)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return find_procedural_construction(statements, name); });
        }
        for (const auto& statement : statements) {
            if (statement.kind == StatementKind::Assignment
                && is_new_expression(statement.value)
                && covergroup_handle_name(statement.target) == name) {
                return &statement.value;
            }
            if (const auto* found = find_procedural_construction(
                    statement.statements, name)) {
                return found;
            }
            if (const auto* found = find_procedural_construction(
                    statement.else_statements, name)) {
                return found;
            }
            if (const auto* found = find_procedural_construction(
                    statement.loop_initializations, name)) {
                return found;
            }
            for (const auto& alternative : statement.case_alternatives) {
                if (const auto* found = find_procedural_construction(
                        alternative.statements, name)) {
                    return found;
                }
            }
        }
        return nullptr;
    }

    [[nodiscard]] const Expression* find_procedural_construction(
        const DesignUnit& unit, const std::string_view name)
    {
        for (const auto& process : unit.processes) {
            if (const auto* found
                = find_procedural_construction(process.statements, name)) {
                return found;
            }
        }
        for (const auto& function : unit.functions) {
            if (const auto* found
                = find_procedural_construction(function.statements, name)) {
                return found;
            }
        }
        for (const auto& task : unit.tasks) {
            if (const auto* found
                = find_procedural_construction(task.statements, name)) {
                return found;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const Expression* find_procedural_construction(
        const SystemVerilogClassDeclaration& declaration,
        const std::string_view name)
    {
        for (const auto& method : declaration.methods) {
            if (const auto* found
                = find_procedural_construction(method.statements, name)) {
                return found;
            }
        }
        return nullptr;
    }

    void add_instance(
        ParsedDesign& design,
        const std::string& owner,
        const VariableDeclaration& variable,
        CovergroupEntry& entry,
        std::vector<Diagnostic>& diagnostics,
        const Expression* procedural_construction = nullptr)
    {
        SystemVerilogCovergroupInstance instance;
        SystemVerilogCovergroupInstanceSyntax syntax;
        instance.name = variable.name;
        instance.owner_identity = owner;
        instance.declaration_identity = entry.declaration->canonical_identity;
        instance.initial_option_state = entry.declaration->option_assignments;
        instance.span = variable.span;
        std::string actual_identity;
        const Expression* construction = procedural_construction;
        if (variable.initializer && is_new_expression(*variable.initializer))
            construction = &*variable.initializer;
        if (construction != nullptr) {
            validate_actuals(*entry.declaration, *construction, diagnostics);
            syntax.constructor_actuals = construction->operands;
            actual_identity = expression_identity(*construction);
        } else if (!entry.declaration->formals.empty()) {
            const auto missing_required = std::ranges::any_of(
                entry.declaration->formals,
                [](const SystemVerilogCovergroupFormal& formal) {
                    return formal.default_tokens.empty();
                });
            if (missing_required) {
                diagnose(
                    diagnostics,
                    "FSIM-SV-SEM-210",
                    "covergroup instance '" + variable.name
                        + "' has no constructor actuals",
                    variable.span);
            }
        }
        instance.specialization_identity = entry.declaration->specialization_identity + "("
            + actual_identity + ")";
        instance.runtime_identity = owner + "." + variable.name + "@"
            + instance.specialization_identity;
        syntax.runtime_identity = instance.runtime_identity;
        if (!initialize_systemverilog_cross_inventory(
                instance, *entry.declaration, diagnostics)) {
            if (fsim::support::trace_enabled(fsim::support::TraceChannel::sv_coverage)) {
                fsim::support::trace(fsim::support::TraceChannel::sv_coverage,
                    "instance " + instance.name
                        + " rejected by its cross inventory");
            }
            return;
        }
        design.systemverilog_covergroup_instances.push_back(
            std::move(instance));
        design.systemverilog_covergroup_instance_syntax.push_back(
            std::move(syntax));
    }

    void collect_sample_calls(
        ParsedDesign& design,
        const std::string& owner,
        std::vector<Statement>& statements,
        const std::vector<CovergroupEntry>& entries,
        std::vector<Diagnostic>& diagnostics);

    [[nodiscard]] std::optional<Expression> coverage_scalar_expression(
        std::span<const Token> tokens)
    {
        const auto span = [](const std::span<const Token> value) {
            return SourceSpan {
                value.front().span.source_name,
                value.front().span.begin,
                value.back().span.end,
                value.front().span.physical_source_name,
                value.front().span.expansion_stack
            };
        };
        while (tokens.size() >= 2U
            && tokens.front().kind == TokenKind::LeftParen
            && tokens.back().kind == TokenKind::RightParen) {
            int depth { };
            bool encloses { true };
            for (std::size_t index = 0U; index < tokens.size(); ++index) {
                if (tokens[index].kind == TokenKind::LeftParen) {
                    ++depth;
                } else if (tokens[index].kind == TokenKind::RightParen) {
                    --depth;
                    if (depth == 0 && index + 1U != tokens.size()) {
                        encloses = false;
                        break;
                    }
                }
            }
            if (!encloses || depth != 0) {
                break;
            }
            tokens = tokens.subspan(1U, tokens.size() - 2U);
        }
        if (tokens.empty()) {
            return std::nullopt;
        }
        if (tokens.size() == 1U
            && (tokens.front().kind == TokenKind::Identifier
                || tokens.front().kind == TokenKind::Number)) {
            return Expression {
                tokens.front().kind == TokenKind::Identifier
                    ? ExpressionKind::Identifier
                    : tokens.front().text.find('\'') == std::string::npos
                    ? ExpressionKind::IntegerLiteral
                    : ExpressionKind::LogicLiteral,
                tokens.front().text,
                { },
                tokens.front().span
            };
        }
        const auto precedence = [](const std::string_view operation)
            -> std::optional<unsigned> {
            if (operation == "||" || operation == "or")
                return 1U;
            if (operation == "&&" || operation == "and")
                return 2U;
            if (operation == "|")
                return 3U;
            if (operation == "^" || operation == "^~" || operation == "~^")
                return 4U;
            if (operation == "&")
                return 5U;
            if (operation == "==" || operation == "!="
                || operation == "===" || operation == "!==")
                return 6U;
            if (operation == "<" || operation == "<="
                || operation == ">" || operation == ">=")
                return 7U;
            if (operation == "<<" || operation == ">>"
                || operation == "<<<" || operation == ">>>")
                return 8U;
            if (operation == "+" || operation == "-")
                return 9U;
            if (operation == "*" || operation == "/" || operation == "%")
                return 10U;
            return std::nullopt;
        };
        std::optional<std::size_t> split;
        unsigned split_precedence { };
        int parentheses { };
        int brackets { };
        int braces { };
        for (std::size_t index = 0U; index < tokens.size(); ++index) {
            const auto& token = tokens[index];
            if (token.kind == TokenKind::LeftParen)
                ++parentheses;
            else if (token.kind == TokenKind::RightParen)
                --parentheses;
            else if (token.kind == TokenKind::LeftBracket)
                ++brackets;
            else if (token.kind == TokenKind::RightBracket)
                --brackets;
            else if (token.kind == TokenKind::LeftBrace)
                ++braces;
            else if (token.kind == TokenKind::RightBrace)
                --braces;
            if (index == 0U || parentheses != 0 || brackets != 0 || braces != 0)
                continue;
            const auto candidate = precedence(token.text);
            if (candidate
                && (!split || *candidate <= split_precedence)) {
                split = index;
                split_precedence = *candidate;
            }
        }
        if (split && *split + 1U < tokens.size()) {
            auto left = coverage_scalar_expression(tokens.first(*split));
            auto right = coverage_scalar_expression(tokens.subspan(*split + 1U));
            if (left && right) {
                const auto operation = tokens[*split].text == "and"
                    ? "&&"
                    : tokens[*split].text == "or"
                    ? "||"
                    : tokens[*split].text;
                return Expression {
                    ExpressionKind::Binary,
                    operation,
                    { std::move(*left), std::move(*right) },
                    span(tokens)
                };
            }
        }
        if (tokens.size() >= 2U
            && (tokens.front().kind == TokenKind::Bang
                || tokens.front().kind == TokenKind::Tilde
                || tokens.front().kind == TokenKind::Plus
                || tokens.front().kind == TokenKind::Minus
                || tokens.front().text == "not")) {
            auto operand = coverage_scalar_expression(tokens.subspan(1U));
            if (operand) {
                return Expression {
                    ExpressionKind::Unary,
                    tokens.front().text == "not"
                        ? "!"
                        : tokens.front().text,
                    { std::move(*operand) },
                    span(tokens)
                };
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::vector<Expression>>
    direct_coverpoint_actuals(
        const SystemVerilogCovergroupDeclaration& declaration,
        std::vector<Diagnostic>& diagnostics,
        const SourceSpan& span)
    {
        std::vector<Expression> actuals;
        for (const auto& item : declaration.coverage_declarations) {
            if (item.kind
                != SystemVerilogCoverageDeclarationKind::Coverpoint) {
                continue;
            }
            auto expression = coverage_scalar_expression(item.expression_tokens);
            if (!expression) {
                diagnose(
                    diagnostics,
                    "FSIM-SV-SEM-244",
                    "executable explicit/event covergroup sampling currently "
                    "requires each coverpoint to be a scalar expression composed "
                    "of supported unary and binary operators",
                    item.expression_span.source_name.empty()
                        ? span
                        : item.expression_span);
                return std::nullopt;
            }
            expression->span = item.expression_span;
            actuals.push_back(std::move(*expression));
        }
        return actuals;
    }

    void add_event_sample_process(
        DesignUnit& unit,
        const SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCovergroupDeclaration& declaration,
        std::vector<Diagnostic>& diagnostics)
    {
        if (!declaration.sampling
            || declaration.sampling->kind
                != SystemVerilogCovergroupSamplingKind::Event) {
            return;
        }
        const auto contains_task
            = [&](const auto& self, const std::vector<Statement>& statements) -> bool {
            return std::ranges::any_of(
                statements, [&](const Statement& statement) {
                    if (statement.task_marker
                            == support::ExpressionMarker::
                                sv_coverage_sample_event
                        && statement.task_marker_argument
                            == instance.runtime_identity) {
                        return true;
                    }
                    if (self(self, statement.statements)
                        || self(self, statement.else_statements)
                        || self(self, statement.loop_initializations)) {
                        return true;
                    }
                    return std::ranges::any_of(
                        statement.case_alternatives,
                        [&](const CaseAlternative& alternative) {
                            return self(self, alternative.statements);
                        });
                });
        };
        const auto already_synthesized = std::ranges::any_of(
            unit.processes, [&](const Process& process) {
                return contains_task(contains_task, process.statements);
            });
        if (already_synthesized) {
            return;
        }
        const auto& sampling = *declaration.sampling;
        const auto guard_position = std::ranges::find_if(
            sampling.tokens, [](const Token& token) {
                return token.text == "iff";
            });
        const auto event_end = guard_position == sampling.tokens.end()
            ? sampling.tokens.size()
            : static_cast<std::size_t>(
                  guard_position - sampling.tokens.begin());
        std::vector<const Token*> event_objects;
        for (std::size_t position = 0U; position < event_end; ++position) {
            const auto& token = sampling.tokens[position];
            if (token.kind == TokenKind::Identifier
                && !coverage_keyword(token.text)) {
                event_objects.push_back(&token);
            }
        }
        std::optional<Expression> guard;
        if (guard_position != sampling.tokens.end()) {
            auto guard_tokens = std::span<const Token> { sampling.tokens }.subspan(
                event_end + 1U);
            if (!guard_tokens.empty()
                && guard_tokens.back().kind == TokenKind::RightParen) {
                guard_tokens = guard_tokens.first(guard_tokens.size() - 1U);
            }
            if (guard_tokens.size() >= 2U
                && guard_tokens.front().kind == TokenKind::LeftParen
                && guard_tokens.back().kind == TokenKind::RightParen) {
                guard_tokens = guard_tokens.subspan(
                    1U, guard_tokens.size() - 2U);
            }
            guard = coverage_scalar_expression(guard_tokens);
        }
        if (event_objects.empty()
            || (guard_position != sampling.tokens.end() && !guard)) {
            diagnose(
                diagnostics,
                "FSIM-SV-SEM-244",
                "executable event covergroup sampling currently requires direct "
                "owner event objects with optional edges and a scalar iff guard",
                sampling.span);
            return;
        }
        auto actuals = direct_coverpoint_actuals(
            declaration, diagnostics, sampling.span);
        if (!actuals) {
            return;
        }
        Process process;
        process.kind = ProcessKind::VerilogAlways;
        process.name = "$coverage$" + instance.name;
        process.synthesized = true;
        process.span = sampling.span;
        for (const auto* event_object : event_objects) {
            const auto position = static_cast<std::size_t>(
                event_object - sampling.tokens.data());
            Sensitivity sensitivity;
            sensitivity.signal = event_object->text;
            sensitivity.span = sampling.span;
            sensitivity.edge = position != 0U
                    && sampling.tokens[position - 1U].text == "posedge"
                ? EdgeKind::Positive
                : position != 0U
                    && sampling.tokens[position - 1U].text == "negedge"
                ? EdgeKind::Negative
                : EdgeKind::Any;
            process.sensitivities.push_back(std::move(sensitivity));
        }
        Statement sample;
        sample.kind = StatementKind::TaskCall;
        sample.task_marker
            = support::ExpressionMarker::sv_coverage_sample_event;
        sample.task_marker_argument = instance.runtime_identity;
        sample.task_arguments = std::move(*actuals);
        sample.span = sampling.span;
        if (guard) {
            Statement gated;
            gated.kind = StatementKind::If;
            gated.condition = std::move(*guard);
            gated.span = sampling.span;
            gated.statements.push_back(std::move(sample));
            process.statements.push_back(std::move(gated));
        } else {
            process.statements.push_back(std::move(sample));
        }
        unit.processes.push_back(std::move(process));
    }

    void collect_class_instances(
        ParsedDesign& design,
        SystemVerilogClassDeclaration& declaration,
        const std::string& library,
        std::vector<CovergroupEntry>& entries,
        std::vector<Diagnostic>& diagnostics)
    {
        const auto owner = library + "." + declaration.canonical_identity;
        for (auto& covergroup : declaration.covergroups) {
            SystemVerilogCovergroupInstance instance;
            SystemVerilogCovergroupInstanceSyntax syntax;
            instance.name = covergroup.name;
            instance.owner_identity = owner;
            instance.declaration_identity = covergroup.canonical_identity;
            instance.specialization_identity = covergroup.specialization_identity;
            instance.initial_option_state = covergroup.option_assignments;
            instance.runtime_identity = covergroup.runtime_identity_prefix + "<object>";
            syntax.runtime_identity = instance.runtime_identity;
            instance.class_member_template = true;
            instance.span = covergroup.span;
            if (!initialize_systemverilog_cross_inventory(
                    instance, covergroup, diagnostics)) {
                continue;
            }
            design.systemverilog_covergroup_instances.push_back(
                std::move(instance));
            design.systemverilog_covergroup_instance_syntax.push_back(
                std::move(syntax));
        }
        for (const auto& property : declaration.properties) {
            auto candidates = find_covergroups(
                entries, property.declaration.type, owner);
            if (candidates.size() == 1U) {
                add_instance(
                    design,
                    owner,
                    property.declaration,
                    *candidates.front(),
                    diagnostics,
                    find_procedural_construction(
                        declaration, property.declaration.name));
            } else if (candidates.size() > 1U) {
                diagnose(
                    diagnostics,
                    "FSIM-SV-SEM-211",
                    "covergroup type '" + property.declaration.type.named_type
                        + "' is ambiguous",
                    property.span);
            }
        }
        for (auto& method : declaration.methods) {
            collect_sample_calls(
                design, owner, method.statements, entries, diagnostics);
        }
        for (auto& nested : declaration.nested_classes) {
            collect_class_instances(
                design, nested, library, entries, diagnostics);
        }
    }

    [[nodiscard]] const SystemVerilogCovergroupInstance*
    find_covergroup_instance(
        const ParsedDesign& design,
        const std::string& owner,
        const std::string_view name)
    {
        const auto found = std::ranges::find_if(
            design.systemverilog_covergroup_instances,
            [&](const SystemVerilogCovergroupInstance& candidate) {
                return candidate.owner_identity == owner
                    && candidate.name == name;
            });
        return found == design.systemverilog_covergroup_instances.end()
            ? nullptr
            : &*found;
    }

    [[nodiscard]] const SystemVerilogCovergroupDeclaration* entry_declaration(
        const std::vector<CovergroupEntry>& entries,
        const std::string_view identity)
    {
        const auto found = std::ranges::find_if(
            entries, [&](const CovergroupEntry& candidate) {
                return candidate.declaration->canonical_identity == identity;
            });
        return found == entries.end() ? nullptr : found->declaration;
    }

    // The coverage declaration of `declaration` named `name` as an item
    // number: 0 is the covergroup, n its coverage declaration n - 1.
    [[nodiscard]] std::optional<std::uint32_t> coverage_item_number(
        const SystemVerilogCovergroupDeclaration& declaration,
        const std::string_view name)
    {
        const auto& items = declaration.coverage_declarations;
        const auto item = std::ranges::find(
            items, name, &SystemVerilogCoverageDeclaration::name);
        if (item == items.end())
            return std::nullopt;
        return static_cast<std::uint32_t>(
            std::distance(items.begin(), item) + 1);
    }

    // A covergroup variable `v` of `owner`, or one of its coverpoints or
    // crosses `v.c`, as the selected names `parts` (IEEE 1800-2023 19.7,
    // 19.9): the instance and the item (0 is the covergroup, n its coverage
    // declaration n - 1).
    struct CoverageItemReference {
        const SystemVerilogCovergroupInstance* instance { };
        const SystemVerilogCovergroupDeclaration* declaration { };
        std::uint32_t item { };
    };

    [[nodiscard]] std::optional<CoverageItemReference> coverage_item_reference(
        const ParsedDesign& design,
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        const std::span<const std::string_view> parts)
    {
        const auto count = parts.size();
        if (count == 0U)
            return std::nullopt;
        if (count >= 2U) {
            if (const auto* instance
                = find_covergroup_instance(design, owner, parts[count - 2U])) {
                if (const auto* declaration = entry_declaration(
                        entries, instance->declaration_identity)) {
                    if (const auto item
                        = coverage_item_number(*declaration, parts[count - 1U])) {
                        return CoverageItemReference {
                            instance, declaration, *item
                        };
                    }
                }
            }
        }
        const auto* instance
            = find_covergroup_instance(design, owner, parts[count - 1U]);
        if (instance == nullptr)
            return std::nullopt;
        const auto* declaration
            = entry_declaration(entries, instance->declaration_identity);
        if (declaration == nullptr)
            return std::nullopt;
        return CoverageItemReference { instance, declaration, 0U };
    }

    // The selected names of `expression`, an unscoped simple or selected
    // name; none for any other expression.
    [[nodiscard]] std::optional<std::vector<std::string_view>> selected_names(
        const Expression& expression)
    {
        if (expression.kind != ExpressionKind::Identifier
            || expression.marker != support::ExpressionMarker::none) {
            return std::nullopt;
        }
        std::vector<std::string_view> parts;
        if (expression.name_components.empty()) {
            parts.push_back(expression.text);
            return parts;
        }
        for (const auto& component : expression.name_components) {
            if (component.scoped)
                return std::nullopt;
            parts.push_back(component.name);
        }
        return parts;
    }

    // A covergroup type `cg` declared in `owner`, or one of its coverpoints
    // or crosses `cg::c`, as the leading `components` of a scoped name
    // (19.7.1, 19.8): the declaration and the item.
    struct CoverageTypeItemReference {
        const SystemVerilogCovergroupDeclaration* declaration { };
        std::uint32_t item { };
    };

    [[nodiscard]] std::optional<CoverageTypeItemReference>
    coverage_type_item_reference(
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        const std::span<const NameComponent> components)
    {
        if (components.empty() || components.size() > 2U
            || components[0].scoped
            || (components.size() == 2U && !components[1].scoped)) {
            return std::nullopt;
        }
        const SystemVerilogCovergroupDeclaration* found { };
        std::size_t matches { };
        for (const auto& entry : entries) {
            if (entry.owner_identity == owner
                && entry.declaration->name == components[0].name) {
                found = entry.declaration;
                ++matches;
            }
        }
        if (matches != 1U)
            return std::nullopt;
        if (components.size() == 1U)
            return CoverageTypeItemReference { found, 0U };
        const auto item = coverage_item_number(*found, components[1].name);
        if (!item)
            return std::nullopt;
        return CoverageTypeItemReference { found, *item };
    }

    [[nodiscard]] Expression coverage_option_literal(
        const std::uint64_t value, const SourceSpan& span)
    {
        return Expression {
            ExpressionKind::IntegerLiteral, std::to_string(value), { }, span
        };
    }

    // A coverage query (19.8, 19.9) of `identity` (a runtime identity for
    // get_inst_coverage, a declaration identity for get_coverage) and item
    // `item`, a real percentage like `$get_coverage`.
    [[nodiscard]] Expression coverage_query(
        const bool instance_query,
        const std::string& identity,
        const std::uint32_t item,
        const Expression& call)
    {
        auto query = marked_expression(
            instance_query
                ? support::ExpressionMarker::sv_coverage_query_instance
                : support::ExpressionMarker::sv_coverage_query_type,
            identity, { coverage_option_literal(item, call.span) },
            call.span);
        query.systemverilog_source_order = call.systemverilog_source_order;
        query.call_result_width = 64;
        query.call_result_domain = ValueDomain::Bit2;
        query.call_result_signed = false;
        query.systemverilog_scalar_kind = SystemVerilogScalarKind::Real;
        return query;
    }

    // `v.get_inst_coverage()` and `v.get_coverage()` of a covergroup
    // variable, and `v.c.get_inst_coverage()` and `v.c.get_coverage()` of
    // its coverpoint or cross `c`, are the coverage of the instance (or of
    // its item) and of the covergroup type (or of the type's item) (IEEE
    // 1800-2023 19.8, 19.9, Table 19-5).
    void bind_coverage_methods(
        const ParsedDesign& design,
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        Expression& expression)
    {
        for (auto& operand : expression.operands)
            bind_coverage_methods(design, owner, entries, operand);
        const auto instance_query = expression.text == ".get_inst_coverage";
        if (expression.kind != ExpressionKind::Call
            || (!instance_query && expression.text != ".get_coverage")
            || expression.operands.size() != 1U) {
            return;
        }
        const auto parts = selected_names(expression.operands.front());
        if (!parts)
            return;
        const auto reference
            = coverage_item_reference(design, owner, entries, *parts);
        if (!reference)
            return;
        expression = coverage_query(instance_query,
            instance_query ? reference->instance->runtime_identity
                           : reference->instance->declaration_identity,
            reference->item, expression);
    }

    void bind_coverage_methods(
        const ParsedDesign& design,
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        Statement& statement)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack([&] {
                return bind_coverage_methods(design, owner, entries, statement);
            });
        }
        const auto bind = [&](Expression& expression) {
            bind_coverage_methods(design, owner, entries, expression);
        };
        bind(statement.target);
        bind(statement.value);
        bind(statement.condition);
        if (statement.loop_initial.set()) {
            bind(statement.loop_initial.mut());
        }
        if (statement.loop_limit.set()) {
            bind(statement.loop_limit.mut());
        }
        // (An unset rare expression is invalid: nothing to bind.)
        if (statement.loop_update_target.set())
            bind(statement.loop_update_target.mut());
        for (auto& argument : statement.task_arguments)
            bind(argument);
        for (auto& output : statement.output_values)
            bind(output.value);
        for (auto& argument : statement.output_arguments)
            bind(argument);
        for (auto& alternative : statement.case_alternatives) {
            for (auto& choice : alternative.choices)
                bind(choice);
        }
    }

    // An instance option `v.option.m` or `v.c.option.m` of covergroup
    // variable `v`, or of its coverpoint or cross `c` (IEEE 1800-2023 19.7),
    // or a type option `cg::type_option.m` or `cg::c::type_option.m` of
    // covergroup type `cg` or of its coverpoint or cross `c` (19.7.1): the
    // instance (none for a type option), the declaration, the item (0 is
    // the covergroup, n its coverage declaration n - 1) and the option.
    struct CoverageOptionReference {
        const SystemVerilogCovergroupInstance* instance { };
        const SystemVerilogCovergroupDeclaration* declaration { };
        std::uint32_t item { };
        SystemVerilogCoverageOption option { };
        // A type option and its Table 19-3 kind.
        std::optional<SystemVerilogCoverageTypeOption> type_option;
    };

    // The type option reference `expression` is; none for an expression
    // that is not the `type_option` member of a covergroup type of `owner`
    // or of one of its coverage items. A member Table 19-3 does not list,
    // one the item's level does not have (Table 19-4) and real_interval,
    // which fsim does not read procedurally, are diagnosed.
    [[nodiscard]] std::optional<CoverageOptionReference>
    coverage_type_option_reference(
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        const Expression& expression,
        std::vector<Diagnostic>& diagnostics)
    {
        // `cg::type_option.m` or `cg::c::type_option.m` (19.7.1).
        const std::span<const NameComponent> components {
            expression.name_components.data(),
            expression.name_components.size()
        };
        const auto count = components.size();
        if (expression.kind != ExpressionKind::Identifier
            || expression.marker != support::ExpressionMarker::none
            || count < 3U || count > 4U || components[count - 1U].scoped
            || !components[count - 2U].scoped
            || components[count - 2U].name != "type_option") {
            return std::nullopt;
        }
        const auto type = coverage_type_item_reference(
            owner, entries, components.first(count - 2U));
        if (!type)
            return std::nullopt;
        const auto& member = components[count - 1U].name;
        const auto kind = systemverilog_coverage_type_option(member);
        const auto level
            = systemverilog_coverage_option_level(*type->declaration, type->item);
        if (!kind || !level
            || !systemverilog_coverage_type_option_allowed(*kind, *level)) {
            diagnose(
                diagnostics,
                "FSIM-SV-SEM-269",
                "'" + member + "' is not a type option of "
                    + (type->item == 0U ? std::string { "covergroup" }
                                        : std::string { "coverage item" })
                    + " '" + components[count - 3U].name + "'",
                expression.span);
            return std::nullopt;
        }
        const auto option = systemverilog_coverage_type_option_member(*kind);
        if (!option) {
            diagnose(
                diagnostics,
                "FSIM-SV-SEM-269",
                "fsim does not access type_option.real_interval procedurally",
                expression.span);
            return std::nullopt;
        }
        CoverageOptionReference result;
        result.declaration = type->declaration;
        result.item = type->item;
        result.option = *option;
        result.type_option = kind;
        return result;
    }

    // The option reference `expression` is; none for an expression that is
    // not the `option` member of a covergroup variable of `owner` or of one
    // of its coverage items, or a type option. A member Table 19-1 does not
    // list, or one the item's level does not have (Table 19-2), is
    // diagnosed.
    [[nodiscard]] std::optional<CoverageOptionReference>
    coverage_option_reference(
        const ParsedDesign& design,
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        const Expression& expression,
        std::vector<Diagnostic>& diagnostics)
    {
        if (expression.kind != ExpressionKind::Identifier
            || expression.marker != support::ExpressionMarker::none) {
            return std::nullopt;
        }
        if (std::ranges::any_of(expression.name_components,
                &NameComponent::scoped)) {
            return coverage_type_option_reference(
                owner, entries, expression, diagnostics);
        }
        // `v.option.m` or `v.c.option.m`: the selected names the parser
        // read, the option member of a covergroup or coverage item (19.7).
        std::vector<std::string_view> parts;
        for (const auto& component : expression.name_components)
            parts.push_back(component.name);
        const auto count = parts.size();
        if (count < 3U || count > 4U || parts[count - 2U] != "option")
            return std::nullopt;
        const auto member = parts[count - 1U];
        const auto item = coverage_item_reference(design, owner, entries,
            std::span<const std::string_view> { parts }.first(count - 2U));
        if (!item)
            return std::nullopt;
        CoverageOptionReference result;
        result.instance = item->instance;
        result.declaration = item->declaration;
        result.item = item->item;
        const auto option = systemverilog_coverage_option(member);
        const auto level
            = systemverilog_coverage_option_level(*result.declaration, result.item);
        if (!option || !level
            || !systemverilog_coverage_option_allowed(*option, *level)) {
            diagnose(
                diagnostics,
                "FSIM-SV-SEM-269",
                "'" + std::string { member } + "' is not an instance option of "
                    + (result.item == 0U ? std::string { "covergroup" }
                                         : std::string { "coverage item" })
                    + " '" + std::string { parts[count - 3U] } + "'",
                expression.span);
            return std::nullopt;
        }
        result.option = *option;
        return result;
    }

    // The identity an option reference's marker carries: the instance's
    // runtime identity, or the declaration identity of a type option.
    [[nodiscard]] const std::string& coverage_option_identity(
        const CoverageOptionReference& reference)
    {
        return reference.type_option ? reference.declaration->canonical_identity
                                     : reference.instance->runtime_identity;
    }

    // The read of an option: a call marked sv_coverage_option (an instance
    // option) or sv_coverage_type_option (a type option) whose operands are
    // the item and the option, of the option's type (19.10: `int`, `bit` or
    // `string`).
    [[nodiscard]] Expression coverage_option_read(
        const CoverageOptionReference& reference, const SourceSpan& span)
    {
        auto read = marked_expression(
            reference.type_option
                ? support::ExpressionMarker::sv_coverage_type_option
                : support::ExpressionMarker::sv_coverage_option,
            coverage_option_identity(reference),
            { coverage_option_literal(reference.item, span),
                coverage_option_literal(
                    static_cast<std::uint64_t>(reference.option), span) },
            span);
        if (systemverilog_coverage_option_string(reference.option)) {
            read.call_result_domain = ValueDomain::String;
            return read;
        }
        const bool bit = support::coverage_option_bit(reference.option);
        read.call_result_width = bit ? 1U : 32U;
        read.call_result_domain = bit ? ValueDomain::Bit2 : ValueDomain::Integer;
        read.call_result_signed = !bit;
        return read;
    }

    // The assignment of `value` to an option: a task call marked
    // sv_coverage_option_assign (sv_coverage_type_option_assign for a type
    // option) whose payload is `identity` and whose arguments are the item,
    // the option and the value; a nonblocking assignment (10.4.2) when
    // `nonblocking`.
    [[nodiscard]] Statement coverage_option_assignment(
        const std::string& identity,
        const bool type_scope,
        const std::uint32_t item,
        const SystemVerilogCoverageOption option,
        Expression value,
        const bool nonblocking,
        const SourceSpan& span)
    {
        Statement assignment;
        assignment.kind = StatementKind::TaskCall;
        assignment.assignment_kind = nonblocking ? AssignmentKind::NonBlocking
                                                 : AssignmentKind::Blocking;
        assignment.task_marker = type_scope
            ? support::ExpressionMarker::sv_coverage_type_option_assign
            : support::ExpressionMarker::sv_coverage_option_assign;
        assignment.task_marker_argument = identity;
        assignment.task_arguments.push_back(coverage_option_literal(item, span));
        assignment.task_arguments.push_back(coverage_option_literal(
            static_cast<std::uint64_t>(option), span));
        assignment.task_arguments.push_back(std::move(value));
        assignment.span = span;
        return assignment;
    }

    // Replaces each identifier of `expression` that names a constructor
    // formal by the formal's actual.
    void bind_constructor_formals(
        Expression& expression,
        const std::map<std::string, const Expression*, std::less<>>& formals)
    {
        if (expression.kind == ExpressionKind::Identifier) {
            if (const auto found = formals.find(expression.text);
                found != formals.end()) {
                expression = *found->second;
            }
            return;
        }
        for (auto& operand : expression.operands)
            bind_constructor_formals(operand, formals);
    }

    // The assignments that make, at the construction of `instance` by
    // `construction` (the `new` call, none for a construction without
    // actuals), the instance options its definition assigns from
    // non-constant expressions: these are evaluated when the covergroup is
    // instantiated (19.7), the constructor formals bound to the actuals.
    [[nodiscard]] std::vector<Statement> construction_option_assignments(
        const SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCovergroupDeclaration& declaration,
        const Expression* construction,
        const SourceSpan& span,
        std::vector<Diagnostic>& diagnostics)
    {
        std::vector<std::optional<Expression>> defaults(
            declaration.formals.size());
        std::map<std::string, const Expression*, std::less<>> formals;
        for (std::size_t index = 0U; index < declaration.formals.size();
            ++index) {
            const auto& formal = declaration.formals[index];
            if (!formal.default_tokens.empty()) {
                defaults[index]
                    = coverage_scalar_expression(formal.default_tokens);
                if (defaults[index])
                    formals[formal.name] = &*defaults[index];
            }
        }
        if (construction != nullptr) {
            const auto& actuals = construction->operands;
            for (std::size_t index = 0U; index < actuals.size(); ++index) {
                std::size_t formal_index = index;
                if (index < construction->call_argument_names.size()
                    && !construction->call_argument_names[index].empty()) {
                    const auto found = std::ranges::find(
                        declaration.formals,
                        construction->call_argument_names[index],
                        &SystemVerilogCovergroupFormal::name);
                    if (found == declaration.formals.end())
                        continue;
                    formal_index = static_cast<std::size_t>(
                        std::distance(declaration.formals.begin(), found));
                }
                if (formal_index < declaration.formals.size()
                    && actuals[index].valid()) {
                    formals[declaration.formals[formal_index].name]
                        = &actuals[index];
                }
            }
        }
        std::vector<Statement> result;
        const auto assign = [&](
                                const std::uint32_t item,
                                const SystemVerilogCovergroupOptionAssignment&
                                    assignment) {
            if (assignment.scope != SystemVerilogCovergroupOptionScope::Instance
                || assignment.evaluated_value || assignment.evaluated_text
                || assignment.evaluated_real_bits) {
                return;
            }
            const auto option = systemverilog_coverage_option(assignment.name);
            if (!option)
                return;
            // The value is the expression the definition wrote (19.7), as
            // the parser read it.
            if (!assignment.value_expression.valid()) {
                diagnose(
                    diagnostics,
                    "FSIM-SV-SEM-269",
                    "covergroup option '" + assignment.name
                        + "' has no value expression",
                    assignment.span);
                return;
            }
            auto value = assignment.value_expression;
            bind_constructor_formals(value, formals);
            result.push_back(coverage_option_assignment(
                instance.runtime_identity, false, item, *option,
                std::move(value), false, span));
        };
        for (const auto& assignment : declaration.option_assignments)
            assign(0U, assignment);
        for (std::size_t index = 0U;
            index < declaration.coverage_declarations.size(); ++index) {
            for (const auto& assignment :
                declaration.coverage_declarations[index].option_assignments) {
                assign(static_cast<std::uint32_t>(index + 1U), assignment);
            }
        }
        return result;
    }

    // Binds the option reads of `expression`, and the static `cg::
    // get_coverage()` of a covergroup type or `cg::c::get_coverage()` of
    // one of its coverpoints or crosses (19.8, 19.9, 19.11).
    void bind_coverage_option_reads(
        const ParsedDesign& design,
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        Expression& expression,
        std::vector<Diagnostic>& diagnostics)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack([&] {
                return bind_coverage_option_reads(
                    design, owner, entries, expression, diagnostics);
            });
        }
        if (const auto reference = coverage_option_reference(
                design, owner, entries, expression, diagnostics)) {
            expression = coverage_option_read(*reference, expression.span);
            return;
        }
        // `cg::get_coverage()` is the coverage of covergroup type `cg`
        // declared in this scope, `cg::c::get_coverage()` that of its item
        // `c`: the method is static (19.8, 19.11).
        if (const auto& components = expression.name_components;
            expression.kind == ExpressionKind::Call
            && expression.marker == support::ExpressionMarker::none
            && expression.operands.empty() && components.size() >= 2U
            && components[components.size() - 1U].scoped
            && components[components.size() - 1U].name == "get_coverage") {
            const std::span<const NameComponent> scope {
                components.data(), components.size() - 1U
            };
            if (const auto type
                = coverage_type_item_reference(owner, entries, scope)) {
                expression = coverage_query(false,
                    type->declaration->canonical_identity, type->item,
                    expression);
                return;
            }
        }
        for (auto& operand : expression.operands) {
            bind_coverage_option_reads(
                design, owner, entries, operand, diagnostics);
        }
    }

    // Binds the option reads and writes of `statement` (19.7: instance
    // options other than per_instance, get_inst_coverage, auto_bin_max,
    // detect_overlap and cross_retain_auto_bins can be assigned
    // procedurally after the covergroup is instantiated; 19.7.1: type
    // options other than strobe and real_interval at any time). A
    // nonblocking assignment sets the option in the NBA region (10.4.2).
    void bind_coverage_options(
        const ParsedDesign& design,
        const std::string& owner,
        const std::vector<CovergroupEntry>& entries,
        Statement& statement,
        std::vector<Diagnostic>& diagnostics)
    {
        const auto bind = [&](Expression& expression) {
            bind_coverage_option_reads(
                design, owner, entries, expression, diagnostics);
        };
        if (statement.kind == StatementKind::Assignment) {
            if (const auto reference = coverage_option_reference(
                    design, owner, entries, statement.target, diagnostics)) {
                const bool procedural = reference->type_option
                    ? systemverilog_coverage_type_option_procedural(
                          *reference->type_option)
                    : systemverilog_coverage_option_procedural(
                          reference->option);
                if (!procedural) {
                    diagnose(
                        diagnostics,
                        "FSIM-SV-SEM-269",
                        std::string { reference->type_option
                                ? "covergroup type option '"
                                : "covergroup option '" }
                            + std::string { systemverilog_coverage_option_name(
                                reference->option) }
                            + "' can only be set in the covergroup "
                              "definition",
                        statement.span);
                    return;
                }
                if (statement.assignment_kind != AssignmentKind::Blocking
                    && statement.assignment_kind
                        != AssignmentKind::NonBlocking) {
                    diagnose(
                        diagnostics,
                        "FSIM-SV-SEM-269",
                        "a covergroup option is set by a blocking or "
                        "nonblocking procedural assignment",
                        statement.span);
                    return;
                }
                if (statement.procedural_assignment_control
                    != ProceduralAssignmentControl::None) {
                    diagnose(
                        diagnostics,
                        "FSIM-SV-SEM-269",
                        "fsim does not apply an intra-assignment timing "
                        "control to a covergroup option assignment",
                        statement.span);
                    return;
                }
                auto value = std::move(statement.value);
                bind(value);
                statement = coverage_option_assignment(
                    coverage_option_identity(*reference),
                    reference->type_option.has_value(), reference->item,
                    reference->option, std::move(value),
                    statement.assignment_kind == AssignmentKind::NonBlocking,
                    statement.span);
                return;
            }
        }
        bind(statement.target);
        bind(statement.value);
        bind(statement.condition);
        if (statement.loop_initial.set()) {
            bind(statement.loop_initial.mut());
        }
        if (statement.loop_limit.set()) {
            bind(statement.loop_limit.mut());
        }
        // (An unset rare expression is invalid: nothing to bind.)
        if (statement.loop_update_target.set())
            bind(statement.loop_update_target.mut());
        for (auto& argument : statement.task_arguments)
            bind(argument);
        for (auto& output : statement.output_values)
            bind(output.value);
        for (auto& argument : statement.output_arguments)
            bind(argument);
        for (auto& alternative : statement.case_alternatives) {
            for (auto& choice : alternative.choices)
                bind(choice);
        }
    }

    void collect_sample_calls(
        ParsedDesign& design,
        const std::string& owner,
        std::vector<Statement>& statements,
        const std::vector<CovergroupEntry>& entries,
        std::vector<Diagnostic>& diagnostics)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return collect_sample_calls(design, owner, statements, entries, diagnostics); });
        }
        for (auto& statement : statements) {
            if (statement.kind == StatementKind::Assignment
                && is_new_expression(statement.value)
                && fsim::support::trace_enabled(fsim::support::TraceChannel::sv_coverage)) {
                const auto name = covergroup_handle_name(statement.target);
                fsim::support::trace(fsim::support::TraceChannel::sv_coverage,
                    "new owner=" + owner + " target=" + std::string(name)
                        + " found="
                        + (find_covergroup_instance(design, owner, name)
                                    != nullptr
                                ? "1"
                                : "0"));
            }
            // `v = new(...)` of a covergroup variable constructs the
            // instance its declaration already names (IEEE 1800-2023 19.4);
            // its actuals were taken when the instance was resolved. The
            // construction makes the definition's non-constant option
            // assignments (19.7).
            if (statement.kind == StatementKind::Assignment
                && is_new_expression(statement.value)) {
                if (const auto* instance = find_covergroup_instance(design,
                        owner, covergroup_handle_name(statement.target))) {
                    Statement construction;
                    construction.span = statement.span;
                    if (const auto* declaration = entry_declaration(
                            entries, instance->declaration_identity)) {
                        construction.statements
                            = construction_option_assignments(*instance,
                                *declaration, &statement.value,
                                statement.span, diagnostics);
                    }
                    construction.kind = construction.statements.empty()
                        ? StatementKind::Null
                        : StatementKind::Block;
                    statement = std::move(construction);
                    continue;
                }
            }
            bind_coverage_options(design, owner, entries, statement, diagnostics);
            bind_coverage_methods(design, owner, entries, statement);
            const auto sample_call = statement.task_name.ends_with(".sample");
            const auto start_call = statement.task_name.ends_with(".start");
            const auto stop_call = statement.task_name.ends_with(".stop");
            if (sample_call || start_call || stop_call) {
                const auto suffix_size = sample_call ? 7U : start_call ? 6U
                                                                       : 5U;
                auto receiver = statement.task_name.substr(
                    0U, statement.task_name.size() - suffix_size);
                const auto dot = receiver.rfind('.');
                if (dot != std::string::npos)
                    receiver = receiver.substr(dot + 1U);
                const auto instance = std::ranges::find_if(
                    design.systemverilog_covergroup_instances,
                    [&](const SystemVerilogCovergroupInstance& candidate) {
                        return candidate.owner_identity == owner
                            && candidate.name == receiver;
                    });
                if (instance
                    != design.systemverilog_covergroup_instances.end()) {
                    if (!sample_call) {
                        if (!statement.task_arguments.empty()) {
                            diagnose(
                                diagnostics,
                                "FSIM-SV-SEM-210",
                                "covergroup start/stop methods do not accept actuals",
                                statement.span);
                        }
                        statement.task_name.clear();
                        statement.task_marker = start_call
                            ? support::ExpressionMarker::
                                sv_coverage_control_start
                            : support::ExpressionMarker::
                                sv_coverage_control_stop;
                        statement.task_marker_argument
                            = instance->runtime_identity;
                        statement.task_arguments.clear();
                        statement.task_argument_names.clear();
                        continue;
                    }
                    bool procedural_sample { };
                    const auto entry = std::ranges::find_if(
                        entries,
                        [&](const CovergroupEntry& candidate) {
                            return candidate.declaration->canonical_identity
                                == instance->declaration_identity;
                        });
                    if (entry != entries.end()) {
                        procedural_sample = entry->declaration->sampling
                            && entry->declaration->sampling->kind
                                == SystemVerilogCovergroupSamplingKind::WithFunctionSample;
                        const auto expected = procedural_sample
                            ? entry->declaration->sampling->formals.size()
                            : 0U;
                        if (statement.task_arguments.size() != expected) {
                            diagnose(
                                diagnostics,
                                "FSIM-SV-SEM-210",
                                "covergroup sample actuals do not match profile '"
                                    + entry->declaration->canonical_identity + "'",
                                statement.span);
                        } else if (procedural_sample) {
                            for (std::size_t index = 0U;
                                 index < statement.task_arguments.size();
                                 ++index) {
                                const auto scalar_kind
                                    = coverage_formal_scalar_kind(
                                        entry->declaration->sampling
                                            ->formals[index].type_tokens);
                                if (scalar_kind
                                    != SystemVerilogScalarKind::None) {
                                    statement.task_arguments[index]
                                        .systemverilog_scalar_kind
                                        = scalar_kind;
                                }
                            }
                        }
                    }
                    auto& syntax_inventory
                        = design.systemverilog_covergroup_instance_syntax;
                    const auto syntax = std::ranges::find(
                        syntax_inventory,
                        instance->runtime_identity,
                        &SystemVerilogCovergroupInstanceSyntax::runtime_identity);
                    if (syntax == syntax_inventory.end()) {
                        throw std::logic_error {
                            "covergroup instance has no compile-local syntax sidecar"
                        };
                    }
                    SystemVerilogCovergroupSampleSyntax call;
                    call.declaration_identity = instance->declaration_identity;
                    call.instance_identity = instance->runtime_identity;
                    call.actuals = statement.task_arguments;
                    call.span = statement.span;
                    syntax->sample_calls.push_back(std::move(call));
                    if (!procedural_sample && entry != entries.end()) {
                        if (auto actuals = direct_coverpoint_actuals(
                                *entry->declaration, diagnostics, statement.span)) {
                            statement.task_arguments = std::move(*actuals);
                        }
                    }
                    statement.task_name.clear();
                    statement.task_marker = procedural_sample
                        ? support::ExpressionMarker::
                            sv_coverage_sample_procedural
                        : support::ExpressionMarker::
                            sv_coverage_sample_explicit;
                    statement.task_marker_argument
                        = instance->runtime_identity;
                }
            }
            collect_sample_calls(
                design, owner, statement.statements, entries, diagnostics);
            collect_sample_calls(
                design, owner, statement.else_statements, entries, diagnostics);
            collect_sample_calls(design, owner, statement.loop_initializations,
                entries, diagnostics);
            for (auto& alternative : statement.case_alternatives) {
                collect_sample_calls(
                    design, owner, alternative.statements, entries, diagnostics);
            }
        }
    }

} // namespace

bool parser_library::resolve_systemverilog_covergroups(
    ParsedDesign& design,
    std::vector<Diagnostic>& diagnostics)
{
    const auto initial_diagnostic_count = diagnostics.size();
    design.systemverilog_covergroup_instances.clear();
    design.systemverilog_covergroup_instance_syntax.clear();
    std::vector<CovergroupEntry> entries;
    std::vector<ClassCoverageEntry> classes;
    for (auto& unit : design.units) {
        if (unit.language != Language::SystemVerilog2017)
            continue;
        const auto owner = unit_identity(unit);
        const auto objects = unit_objects(unit);
        for (auto& covergroup : unit.systemverilog_covergroups) {
            add_entry(entries, covergroup, owner,
                support::scoped_name(unit.name), objects);
        }
        const auto library = unit.library.empty() ? std::string { "work" } : unit.library;
        for (auto& declaration : unit.systemverilog_classes) {
            collect_class_entries(
                declaration, library, objects, entries, classes);
        }
    }
    for (auto& declaration : design.systemverilog_classes) {
        collect_class_entries(
            declaration, "work", { }, entries, classes);
    }
    std::vector<unsigned char> resolution_states(entries.size(), 0U);
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        (void)resolve_entry(
            index, entries, classes, resolution_states, diagnostics);
        (void)validate_systemverilog_coverage_resources(
            *entries[index].declaration, diagnostics);
    }
    for (auto& unit : design.units) {
        if (unit.language != Language::SystemVerilog2017)
            continue;
        const auto owner = unit_identity(unit);
        for (const auto& variable : unit.variables) {
            auto candidates = find_covergroups(
                entries, variable.type, owner);
            if (fsim::support::trace_enabled(fsim::support::TraceChannel::sv_coverage)) {
                fsim::support::trace(fsim::support::TraceChannel::sv_coverage,
                    "variable owner=" + owner + " name=" + variable.name
                        + " type=" + variable.type.named_type
                        + " candidates=" + std::to_string(candidates.size()));
            }
            if (candidates.size() == 1U) {
                add_instance(
                    design,
                    owner,
                    variable,
                    *candidates.front(),
                    diagnostics,
                    find_procedural_construction(unit, variable.name));
            } else if (candidates.size() > 1U) {
                diagnose(
                    diagnostics,
                    "FSIM-SV-SEM-211",
                    "covergroup type '" + variable.type.named_type
                        + "' is ambiguous",
                    variable.span);
            }
        }
        const auto library = unit.library.empty() ? std::string { "work" } : unit.library;
        for (auto& declaration : unit.systemverilog_classes) {
            collect_class_instances(
                design, declaration, library, entries, diagnostics);
        }
        for (const auto& instance : design.systemverilog_covergroup_instances) {
            if (instance.owner_identity != owner)
                continue;
            const auto entry = std::ranges::find_if(
                entries, [&](const CovergroupEntry& candidate) {
                    return candidate.declaration->canonical_identity
                        == instance.declaration_identity;
                });
            if (entry != entries.end()) {
                add_event_sample_process(
                    unit, instance, *entry->declaration, diagnostics);
            }
        }
        // A covergroup variable constructed by its declaration makes the
        // definition's non-constant option assignments before any procedure
        // runs (19.7, 6.21).
        for (const auto& variable : unit.variables) {
            if (!variable.initializer
                || !is_new_expression(*variable.initializer)) {
                continue;
            }
            const auto* instance
                = find_covergroup_instance(design, owner, variable.name);
            const auto* declaration = instance == nullptr
                ? nullptr
                : entry_declaration(entries, instance->declaration_identity);
            if (declaration == nullptr)
                continue;
            auto assignments = construction_option_assignments(*instance,
                *declaration, &*variable.initializer, variable.span,
                diagnostics);
            if (assignments.empty())
                continue;
            Process process;
            process.kind = ProcessKind::Initial;
            process.name = "$covergroup_options_" + variable.name;
            process.declaration_initializer = true;
            process.synthesized = true;
            process.span = variable.span;
            process.statements = std::move(assignments);
            unit.processes.push_back(std::move(process));
        }
        for (auto& process : unit.processes) {
            collect_sample_calls(
                design, owner, process.statements, entries, diagnostics);
        }
        // A covergroup instance may be sampled from a task or function of
        // the unit too (IEEE 1800-2017 19.8.1).
        for (auto& function : unit.functions) {
            collect_sample_calls(
                design, owner, function.statements, entries, diagnostics);
        }
        for (auto& task : unit.tasks) {
            collect_sample_calls(
                design, owner, task.statements, entries, diagnostics);
        }
    }
    for (auto& declaration : design.systemverilog_classes) {
        collect_class_instances(
            design, declaration, "work", entries, diagnostics);
    }
    return diagnostics.size() == initial_diagnostic_count;
}

} // namespace fsim::frontend
