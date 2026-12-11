// SPDX-License-Identifier: Apache-2.0

#include "verilog_parser_internal.hpp"
#include "verilog_parser_assertion_support.hpp"
#include "fsim/semantic/sva_plan.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace fsim::frontend {

bool VerilogParser::reads_sequence_endpoint(const DesignUnit& unit,
    const std::vector<const GenerateBody*>& outer, const GenerateBody& body) const
{
    std::unordered_set<std::string> sequences;
    const auto add = [&](const std::vector<SystemVerilogAssertionDeclaration>& declarations) {
        for (const auto& declaration : declarations) {
            if (declaration.kind == SystemVerilogAssertionDeclarationKind::Sequence) {
                sequences.insert(declaration.name);
            }
        }
    };
    add(unit.systemverilog_assertion_declarations);
    for (const auto* enclosing : outer) {
        add(enclosing->systemverilog_assertion_declarations);
    }
    add(body.systemverilog_assertion_declarations);
    if (sequences.empty()) {
        return false;
    }
    const auto expression_reads = [&](const auto& self, const Expression& expression) -> bool {
        if (expression.kind == ExpressionKind::Identifier
            && expression.builtin_method == support::BuiltinMethod::triggered
            && sequences.contains(
                expression.text.substr(0U, expression.text.rfind('.')))) {
            return true;
        }
        if (expression.kind == ExpressionKind::Call
            && expression.marker == support::ExpressionMarker::sv_select
            && expression.builtin_method == support::BuiltinMethod::triggered
            && expression.operands.size() == 1U
            && expression.operands.front().kind == ExpressionKind::Call
            && sequences.contains(expression.operands.front().text)) {
            return true;
        }
        return std::ranges::any_of(expression.operands,
            [&](const Expression& operand) { return self(self, operand); });
    };
    const auto statement_reads = [&](const auto& self, const Statement& statement) -> bool {
        for (const auto* expression : { &statement.target, &statement.value,
                 &statement.condition, &statement.loop_initial.get(),
                 &statement.loop_limit.get() }) {
            if (expression_reads(expression_reads, *expression)) {
                return true;
            }
        }
        for (const auto& list : { &statement.task_arguments, &statement.output_arguments }) {
            if (std::ranges::any_of(*list, [&](const Expression& argument) {
                    return expression_reads(expression_reads, argument);
                })) {
                return true;
            }
        }
        for (const auto& sensitivity : statement.sensitivities) {
            if (sequences.contains(sensitivity.signal)
                || (sensitivity.expression.kind == ExpressionKind::Call
                    && sequences.contains(sensitivity.expression.text))
                || expression_reads(expression_reads, sensitivity.expression)) {
                return true;
            }
        }
        for (const auto& list : { &statement.statements, &statement.else_statements,
                 &statement.loop_updates, &statement.loop_initializations }) {
            if (std::ranges::any_of(*list, [&](const Statement& child) {
                    return self(self, child);
                })) {
                return true;
            }
        }
        return false;
    };
    const auto statements_read = [&](const std::vector<Statement>& statements) {
        return std::ranges::any_of(statements, [&](const Statement& statement) {
            return statement_reads(statement_reads, statement);
        });
    };
    return std::ranges::any_of(body.processes,
               [&](const Process& process) { return statements_read(process.statements); })
        || std::ranges::any_of(body.tasks,
            [&](const TaskDeclaration& task) { return statements_read(task.statements); })
        || std::ranges::any_of(body.functions,
            [&](const FunctionDeclaration& function) {
                return statements_read(function.statements);
            })
        || statements_read(body.concurrent_statements);
}

void VerilogParser::resolve_generate_assertion_references(DesignUnit& unit)
{
    // Each generate block's assertions resolve with the module's assertion
    // context plus the declarations of the block and its enclosing blocks;
    // the resulting processes belong to the block (IEEE 1800-2017 27.3).
    std::vector<const GenerateBody*> outer;
    std::vector<std::string> genvars;
    const auto resolve_body = [&](GenerateBody& body) {
        extract_procedural_assertions(body.processes, body.variables,
            body.systemverilog_concurrent_assertions,
            body.systemverilog_assertion_declarations,
            [&](const std::string_view name) {
                const auto event_variable
                    = [&](const std::vector<SignalDeclaration>& signals) {
                          return std::ranges::any_of(signals,
                              [&](const SignalDeclaration& signal) {
                                  return signal.name == name
                                      && signal.type.systemverilog_builtin
                                          == support::SystemVerilogBuiltinType::event;
                              });
                      };
                return event_variable(body.signals)
                    || event_variable(unit.signals)
                    || std::ranges::any_of(unit.systemverilog_clocking_blocks,
                        [&](const SystemVerilogClockingBlock& block) {
                            return block.name == name;
                        });
            });
        const bool expect_properties = resolve_expect_statements(unit,
            body.processes, body.tasks, body.signals,
            body.concurrent_statements,
            body.systemverilog_assertion_declarations);
        // A block without directives still resolves when its procedures
        // read the end point of a sequence it sees (9.4.2.4, 16.13.6), or
        // when an expect statement declared its property spec (37.73).
        if (body.systemverilog_concurrent_assertions.empty() && !expect_properties
            && !reads_sequence_endpoint(unit, outer, body)) {
            return;
        }
        DesignUnit scratch = unit;
        scratch.processes.clear();
        scratch.generate_regions.clear();
        // The enclosing loop generate variables are constants here.
        for (const auto& genvar : genvars) {
            ParameterDeclaration parameter;
            parameter.name = genvar;
            scratch.parameters.push_back(std::move(parameter));
        }
        const auto add_body = [&](const GenerateBody& source) {
            scratch.signals.insert(scratch.signals.end(),
                source.signals.begin(), source.signals.end());
            scratch.variables.insert(scratch.variables.end(),
                source.variables.begin(), source.variables.end());
            scratch.systemverilog_assertion_declarations.insert(
                scratch.systemverilog_assertion_declarations.end(),
                source.systemverilog_assertion_declarations.begin(),
                source.systemverilog_assertion_declarations.end());
            // The innermost default disable iff applies (16.15).
            if (!source.systemverilog_default_disable_tokens.empty()) {
                scratch.systemverilog_default_disable_tokens
                    = source.systemverilog_default_disable_tokens;
            }
        };
        for (const auto* enclosing : outer) {
            add_body(*enclosing);
        }
        add_body(body);
        // An inherited module default resolves its names in the module
        // scope (16.15), so a name a block redeclares is qualified upward
        // by the module name (23.8).
        if (!unit.systemverilog_default_disable_tokens.empty()
            && std::ranges::none_of(outer, [](const GenerateBody* enclosing) {
                   return !enclosing->systemverilog_default_disable_tokens.empty();
               })
            && body.systemverilog_default_disable_tokens.empty()) {
            const auto redeclared = [&](const std::string& name) {
                const auto declares = [&](const GenerateBody& source) {
                    return std::ranges::any_of(source.signals,
                               [&](const auto& item) { return item.name == name; })
                        || std::ranges::any_of(source.variables,
                            [&](const auto& item) { return item.name == name; });
                };
                return declares(body)
                    || std::ranges::any_of(outer, [&](const GenerateBody* enclosing) {
                           return declares(*enclosing);
                       });
            };
            auto& condition = scratch.systemverilog_default_disable_tokens;
            for (std::size_t position = 0; position < condition.size(); ++position) {
                if (condition[position].kind != TokenKind::Identifier
                    || (position > 0U
                        && condition[position - 1U].kind == TokenKind::Dot)
                    || !redeclared(condition[position].text)) {
                    continue;
                }
                auto module_name = condition[position];
                module_name.text = unit.name;
                auto dot = condition[position];
                dot.kind = TokenKind::Dot;
                dot.text = ".";
                condition.insert(condition.begin()
                        + static_cast<std::ptrdiff_t>(position),
                    { module_name, dot });
                position += 2U;
            }
        }
        // The scopes the clocking events resolve their names in: the
        // module's, then each enclosing block's and this block's (23.9).
        // The scratch unit holds their sequence and property declarations
        // in the same order.
        sva_scopes_ = sva_name_scopes(unit);
        const auto add_scope = [&](const GenerateBody& source) {
            SvaNameScope scope;
            const auto add = [&](const auto& items) {
                for (const auto& item : items) {
                    scope.names.insert(item.name);
                }
            };
            add(source.constants);
            add(source.signals);
            add(source.variables);
            add(source.instances);
            add(source.systemverilog_clocking_blocks);
            for (const auto& block : source.systemverilog_clocking_blocks) {
                scope.clocking_events.emplace(block.name, block.event_tokens);
            }
            scope.declarations_end = sva_scopes_.back().declarations_end
                + source.systemverilog_assertion_declarations.size();
            sva_scopes_.push_back(std::move(scope));
        };
        for (const auto* enclosing : outer) {
            add_scope(*enclosing);
        }
        add_scope(body);
        // The loop generate variables are declared in the blocks of their
        // loops; as constants they are part of the innermost.
        sva_scopes_.back().names.insert(genvars.begin(), genvars.end());
        publish_assertion_trees(scratch, body.systemverilog_assertion_declarations,
            body.systemverilog_concurrent_assertions);
        body.published_concurrent_assertions
            = body.systemverilog_concurrent_assertions;
        scratch.systemverilog_concurrent_assertions
            = std::move(body.systemverilog_concurrent_assertions);
        body.systemverilog_concurrent_assertions.clear();
        const auto signal_count = scratch.signals.size();
        const auto variable_count = scratch.variables.size();
        const auto statement_count = scratch.concurrent_statements.size();
        sva_procedural_body_ = &body;
        resolve_assertion_references(scratch);
        sva_procedural_body_ = nullptr;
        sva_scopes_.clear();
        for (auto& process : scratch.processes) {
            body.processes.push_back(std::move(process));
        }
        // The continuous assignments of the directives' disable conditions
        // (resolve_sva_directive).
        body.concurrent_statements.insert(body.concurrent_statements.end(),
            std::make_move_iterator(scratch.concurrent_statements.begin()
                + static_cast<std::ptrdiff_t>(statement_count)),
            std::make_move_iterator(scratch.concurrent_statements.end()));
        body.signals.insert(body.signals.end(),
            std::make_move_iterator(scratch.signals.begin()
                + static_cast<std::ptrdiff_t>(signal_count)),
            std::make_move_iterator(scratch.signals.end()));
        body.variables.insert(body.variables.end(),
            std::make_move_iterator(scratch.variables.begin()
                + static_cast<std::ptrdiff_t>(variable_count)),
            std::make_move_iterator(scratch.variables.end()));
    };
    const auto resolve_region = [&](const auto& self,
                                    GenerateRegion& region) -> void {
        const bool loop = !region.variable.empty();
        if (loop) {
            genvars.push_back(region.variable);
        }
        const auto visit = [&](GenerateBody& body) {
            resolve_body(body);
            outer.push_back(&body);
            for (auto& nested : body.generate_regions) {
                self(self, nested);
            }
            outer.pop_back();
        };
        visit(region.then_body);
        visit(region.else_body);
        for (auto& alternative : region.alternatives) {
            visit(alternative.body);
        }
        if (loop) {
            genvars.pop_back();
        }
    };
    for (auto& region : unit.generate_regions) {
        resolve_region(resolve_region, region);
    }
}

std::optional<SystemVerilogAssertionDeclaration>
VerilogParser::parse_compiled_assertion_declaration(std::vector<Token> source)
{
    if (source.size() < 2U || source.front().kind != TokenKind::Identifier
        || (source.front().text != "sequence" && source.front().text != "property")) {
        return std::nullopt;
    }
    const auto kind = source.front().text == "sequence"
        ? SystemVerilogAssertionDeclarationKind::Sequence
        : SystemVerilogAssertionDeclarationKind::Property;
    Token end;
    end.kind = TokenKind::EndOfFile;
    end.span = source.back().span;
    source.push_back(std::move(end));
    auto saved_tokens = std::move(tokens_);
    const auto saved_index = index_;
    const auto saved_synthetic = synthetic_token_stream_;
    tokens_ = std::move(source);
    index_ = 0;
    synthetic_token_stream_ = true;
    const auto start = advance();
    auto declaration = parse_assertion_declaration(start, kind);
    tokens_ = std::move(saved_tokens);
    index_ = saved_index;
    synthetic_token_stream_ = saved_synthetic;
    return declaration;
}

void VerilogParser::import_package_assertion_declarations(DesignUnit& unit)
{
    if (parsed_design_ == nullptr) {
        return;
    }
    // The sequence and property declarations of package `name`: those of a
    // package this parse holds, else those the lookup gives for a package
    // parsed or compiled apart (its sources parsed here, in the package's
    // own positions); null for a name that is no such package.
    const auto package_declarations = [&](const std::string_view name)
        -> const std::vector<SystemVerilogAssertionDeclaration>* {
        const auto cached = sva_package_declarations_.find(name);
        if (cached != sva_package_declarations_.end()) {
            return cached->second.get();
        }
        std::shared_ptr<const std::vector<SystemVerilogAssertionDeclaration>> found;
        for (const auto& candidate : parsed_design_->units) {
            if (candidate.kind == UnitKind::SystemVerilogPackage
                && candidate.name == name) {
                auto own = std::make_shared<std::vector<SystemVerilogAssertionDeclaration>>();
                for (const auto& declaration : candidate.systemverilog_assertion_declarations) {
                    if (declaration.kind != SystemVerilogAssertionDeclarationKind::Checker) {
                        own->push_back(declaration);
                    }
                }
                found = std::move(own);
                break;
            }
        }
        if (!found) {
            if (auto apart = package_members_.assertions(name, package_assertion_lookup_)) {
                auto own = std::make_shared<std::vector<SystemVerilogAssertionDeclaration>>(
                    std::move(apart->declarations));
                for (auto& source : apart->sources) {
                    if (auto parsed = parse_compiled_assertion_declaration(std::move(source))) {
                        own->push_back(std::move(*parsed));
                    }
                }
                found = std::move(own);
            }
        }
        const auto* const result = found.get();
        sva_package_declarations_.emplace(std::string { name }, std::move(found));
        return result;
    };
    const auto assertion_declaration
        = [](const std::vector<SystemVerilogAssertionDeclaration>& package,
              const std::string_view name)
        -> const SystemVerilogAssertionDeclaration* {
        const auto found = std::ranges::find_if(package,
            [&](const SystemVerilogAssertionDeclaration& entry) {
                return entry.name == name;
            });
        return found == package.end() ? nullptr : &*found;
    };
    auto& declarations = unit.systemverilog_assertion_declarations;
    const auto declared = [&](const std::string_view name) {
        return std::ranges::any_of(declarations,
            [&](const SystemVerilogAssertionDeclaration& entry) {
                return entry.name == name;
            });
    };
    const auto qualified_name = [](const std::string_view package,
                                    const std::string_view name) {
        return support::spelled(support::scoped_name(std::string { package })
                                    .child(std::string { name }));
    };
    std::vector<std::string> imported_packages;
    // `pkg :: s` naming a package's sequence or property becomes the one
    // name `pkg::s` of its copy; `imported_packages` collects the packages.
    const auto collapse = [&](std::vector<Token>& tokens) {
        for (std::size_t index = 0; index + 2U < tokens.size(); ++index) {
            if (tokens[index].kind != TokenKind::Identifier
                || tokens[index + 1U].kind != TokenKind::Scope
                || tokens[index + 2U].kind != TokenKind::Identifier
                || (index > 0U
                    && (tokens[index - 1U].kind == TokenKind::Scope
                        || tokens[index - 1U].kind == TokenKind::Dot))) {
                continue;
            }
            const auto package_name = tokens[index].text;
            const auto* const package = package_declarations(package_name);
            if (package == nullptr
                || assertion_declaration(*package, tokens[index + 2U].text)
                    == nullptr) {
                continue;
            }
            if (std::ranges::find(imported_packages, package_name)
                == imported_packages.end()) {
                imported_packages.push_back(package_name);
            }
            tokens[index].text
                = qualified_name(package_name, tokens[index + 2U].text);
            tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(index + 1U),
                tokens.begin() + static_cast<std::ptrdiff_t>(index + 3U));
        }
    };
    const auto collapse_declaration
        = [&](SystemVerilogAssertionDeclaration& declaration) {
              collapse(declaration.expression_tokens);
              for (auto& formal : declaration.formals) {
                  collapse(formal.default_tokens);
              }
          };
    for (auto& declaration : declarations) {
        collapse_declaration(declaration);
    }
    for (auto& directive : unit.systemverilog_concurrent_assertions) {
        collapse(directive.property_tokens);
    }
    for (const auto& import : unit.systemverilog_imports) {
        const auto* const package = package_declarations(import.package);
        if (package != nullptr
            && (import.name.empty()
                || assertion_declaration(*package, import.name) != nullptr)
            && std::ranges::find(imported_packages, import.package)
                == imported_packages.end()) {
            imported_packages.push_back(import.package);
        }
    }
    // A package's declarations resolve their names in the package (16.8):
    // in each copy, a name of another declaration of the package becomes
    // its qualified copy, and a name of another package member is
    // qualified with the package.
    for (const auto& package_name : imported_packages) {
        const auto* const package = package_declarations(package_name);
        for (const auto& source : *package) {
            auto copy = source;
            std::set<std::string, std::less<>> hidden;
            for (const auto& formal : copy.formals) {
                hidden.insert(formal.name);
            }
            for (const auto& local : copy.local_variables) {
                hidden.insert(local.name);
            }
            const auto qualify = [&](std::vector<Token>& tokens) {
                for (std::size_t index = 0; index < tokens.size(); ++index) {
                    auto& token = tokens[index];
                    if (token.kind != TokenKind::Identifier
                        || hidden.contains(token.text)
                        || (index > 0U
                            && (tokens[index - 1U].kind == TokenKind::Scope
                                || tokens[index - 1U].kind == TokenKind::Dot))
                        || (index + 1U < tokens.size()
                            && tokens[index + 1U].kind == TokenKind::Scope)) {
                        continue;
                    }
                    if (assertion_declaration(*package, token.text) != nullptr) {
                        token.text = qualified_name(package_name, token.text);
                        continue;
                    }
                    if (package_members_.find(package_name, token.text,
                            package_member_lookup_)
                        == SystemVerilogPackageMember::none) {
                        continue;
                    }
                    auto prefix = token;
                    prefix.text = package_name;
                    auto scope = token;
                    scope.kind = TokenKind::Scope;
                    scope.text = support::scope_operator;
                    tokens.insert(tokens.begin()
                            + static_cast<std::ptrdiff_t>(index),
                        { std::move(prefix), std::move(scope) });
                    index += 2U;
                }
            };
            qualify(copy.expression_tokens);
            for (auto& formal : copy.formals) {
                qualify(formal.default_tokens);
            }
            if (copy.clock) {
                qualify(copy.clock->event_tokens);
            }
            if (copy.disable) {
                qualify(copy.disable->condition_tokens);
            }
            copy.name = qualified_name(package_name, source.name);
            if (!declared(copy.name)) {
                declarations.push_back(copy);
            }
            // An import makes the simple name visible unless the unit
            // declares it (26.3).
            const bool imported = std::ranges::any_of(unit.systemverilog_imports,
                [&](const SystemVerilogImport& import) {
                    return import.package == package_name
                        && (import.name.empty() || import.name == source.name);
                });
            if (imported && !declared(source.name)) {
                copy.name = source.name;
                declarations.push_back(std::move(copy));
            }
        }
    }
}

void VerilogParser::resolve_assertion_references(DesignUnit& unit)
{
    import_package_assertion_declarations(unit);
    // The sequence end points this scope's assertions and procedures read
    // (IEEE 1800-2023 16.13.6).
    auto saved_endpoints = std::exchange(sva_endpoints_, { });
    auto saved_destinations = std::exchange(sva_endpoint_destinations_, { });
    extract_procedural_assertions(unit.processes, unit.variables,
        unit.systemverilog_concurrent_assertions,
        unit.systemverilog_assertion_declarations,
        [&](const std::string_view name) {
            return std::ranges::any_of(unit.signals,
                       [&](const SignalDeclaration& signal) {
                           return signal.name == name
                               && signal.type.systemverilog_builtin
                                          == support::SystemVerilogBuiltinType::event;
                       })
                || std::ranges::any_of(unit.systemverilog_clocking_blocks,
                    [&](const SystemVerilogClockingBlock& block) {
                        return block.name == name;
                    });
        });
    (void)resolve_expect_statements(unit, unit.processes, unit.tasks,
        unit.signals, unit.concurrent_statements,
        unit.systemverilog_assertion_declarations);
    check_sequence_dependencies(unit);
    const auto design_names = assertion_design_unit_names(unit);
    resolve_assertion_declaration_references(unit);
    publish_assertion_trees(unit, unit.systemverilog_assertion_declarations,
        unit.systemverilog_concurrent_assertions);
    check_recursive_properties(unit);
    using namespace assertion_resolution_detail;

    for (std::size_t index = 0;
        index < unit.systemverilog_concurrent_assertions.size();
        ++index) {
        if (resolve_sva_directive(unit, index)) {
            continue;
        }
        const auto& directive = unit.systemverilog_concurrent_assertions[index];
        // A form the standard makes illegal is an error whichever evaluator
        // would see it (IEEE 1800-2023 16.10, 16.12, 16.12.14).
        if (sva_reject_illegal_) {
            Token location;
            location.kind = TokenKind::Identifier;
            location.text = "assert";
            location.span = directive.span;
            error(directive.property_tokens.empty()
                    ? location
                    : directive.property_tokens.front(),
                "FSIM-SV-SEM-474",
                "the concurrent property is illegal: " + sva_reject_reason_);
            continue;
        }
        // A property with local variables is evaluated only by the
        // concurrent-property monitor (IEEE 1800-2023 16.10): a form it does
        // not cover is an error, not the earlier evaluator's sampled reading.
        // One that no clock reaches is illegal (16.16: no clock can be
        // inferred without a default clocking).
        if (sva_uses_locals_ && sva_reject_reason_ == "no clocking event"
            && directive.procedural_enable.empty()) {
            Token location;
            location.kind = TokenKind::Identifier;
            location.text = "assert";
            location.span = directive.span;
            error(directive.property_tokens.empty()
                    ? location
                    : directive.property_tokens.front(),
                "FSIM-SV-SEM-472",
                "the concurrent assertion has no clocking event: its "
                "property infers no clock and there is no default clocking");
            continue;
        }
        // A procedural one keeps the two 16.14.6 errors below.
        if (sva_uses_locals_
            && (directive.procedural_enable.empty()
                || (sva_reject_reason_ != "no clocking event"
                    && !sva_reject_reason_.starts_with(
                        "automatic variable ")))) {
            Token location;
            location.kind = TokenKind::Identifier;
            location.text = "assert";
            location.span = directive.span;
            error(directive.property_tokens.empty()
                    ? location
                    : directive.property_tokens.front(),
                "FSIM-SV-SEM-200",
                "the concurrent property with local variables cannot be "
                "evaluated: " + sva_reject_reason_);
            continue;
        }
        if (!directive.procedural_enable.empty()) {
            Token location;
            location.kind = TokenKind::Identifier;
            location.text = "assert";
            location.span = directive.span;
            const auto& anchor = directive.property_tokens.empty()
                ? location
                : directive.property_tokens.front();
            // The two errors IEEE 1800-2023 16.14.6 names: no clock can be
            // inferred from the procedure and the scope has no default
            // clocking, and an automatic variable in a clocking event.
            if (sva_reject_reason_ == "no clocking event"
                && !directive.procedural_clock_failure.empty()) {
                error(anchor, "FSIM-SV-SEM-470",
                    "the procedural concurrent assertion has no clocking "
                    "event: no clock is inferred from its procedure ("
                        + directive.procedural_clock_failure
                        + ") and there is no default clocking");
                continue;
            }
            if (sva_reject_reason_.starts_with("automatic variable ")) {
                error(anchor, "FSIM-SV-SEM-471",
                    "the clocking event of a procedural concurrent assertion "
                    "uses " + sva_reject_reason_.substr(
                        std::string_view { "automatic variable " }.size()));
                continue;
            }
            error(anchor, "FSIM-SV-SEM-200",
                "the procedural concurrent assertion cannot be evaluated");
            continue;
        }
        if (directive.property_tokens.empty()) {
            continue;
        }
        if (!unit.systemverilog_default_disable_tokens.empty()
            && std::ranges::none_of(directive.property_tokens,
                [](const Token& token) { return token.text == "disable"; })) {
            error(directive.property_tokens.front(), "FSIM-SV-SEM-200",
                "the concurrent property under a default disable iff "
                "cannot be evaluated");
            continue;
        }
        std::span<const Token> predicate_tokens {
            directive.property_tokens
        };
        const SystemVerilogAssertionDeclaration* property { };
        // A property instance with actuals is restructured from its
        // substituted tokens so the specialized slices see the actuals.
        std::optional<SystemVerilogAssertionDeclaration> substituted_property;
        std::vector<Token> substituted_predicate_tokens;
        std::vector<Token> substituted_clock_tokens;
        std::vector<Token> substituted_disable_tokens;
        std::vector<Token> substituted_abort_condition_tokens;
        std::vector<Token> substituted_abort_property_tokens;
        struct ExecutableAssertionLocal {
            const SystemVerilogAssertionLocalVariable* declaration { };
            std::vector<Token> initializer_tokens;
        };
        std::vector<ExecutableAssertionLocal> executable_locals;
        if (directive.form
                == SystemVerilogConcurrentAssertionForm::Property
            && !predicate_tokens.empty()
            && predicate_tokens.front().kind == TokenKind::Identifier) {
            const auto found = std::ranges::find_if(
                unit.systemverilog_assertion_declarations,
                [&](const SystemVerilogAssertionDeclaration& candidate) {
                    return candidate.kind
                        == SystemVerilogAssertionDeclarationKind::Property
                        && candidate.name == predicate_tokens.front().text;
                });
            if (found != unit.systemverilog_assertion_declarations.end()) {
                property = &*found;
                std::vector<std::vector<Token>> actuals;
                const bool empty_call = predicate_tokens.size() == 3U
                    && predicate_tokens[1].kind == TokenKind::LeftParen
                    && predicate_tokens[2].kind == TokenKind::RightParen;
                if (predicate_tokens.size() != 1U && !empty_call) {
                    if (predicate_tokens.size() < 4U
                        || predicate_tokens[1].kind != TokenKind::LeftParen
                        || predicate_tokens.back().kind != TokenKind::RightParen) {
                        error(
                            predicate_tokens.front(), "FSIM-SV-SEM-199",
                            "an executable property invocation must use one balanced "
                            "actual-argument list");
                        continue;
                    }
                    const auto arguments = predicate_tokens.subspan(
                        2U, predicate_tokens.size() - 3U);
                    std::size_t begin { };
                    int parentheses { };
                    int brackets { };
                    int braces { };
                    for (std::size_t position = 0U;
                        position <= arguments.size(); ++position) {
                        const bool separator = position == arguments.size()
                            || (arguments[position].kind == TokenKind::Comma
                                && parentheses == 0 && brackets == 0 && braces == 0);
                        if (separator) {
                            actuals.emplace_back(
                                arguments.begin() + static_cast<std::ptrdiff_t>(begin),
                                arguments.begin() + static_cast<std::ptrdiff_t>(position));
                            begin = position + 1U;
                            continue;
                        }
                        if (arguments[position].kind == TokenKind::LeftParen)
                            ++parentheses;
                        else if (arguments[position].kind == TokenKind::RightParen)
                            --parentheses;
                        else if (arguments[position].kind == TokenKind::LeftBracket)
                            ++brackets;
                        else if (arguments[position].kind == TokenKind::RightBracket)
                            --brackets;
                        else if (arguments[position].kind == TokenKind::LeftBrace)
                            ++braces;
                        else if (arguments[position].kind == TokenKind::RightBrace)
                            --braces;
                    }
                    if (parentheses != 0 || brackets != 0 || braces != 0) {
                        error(
                            predicate_tokens.front(), "FSIM-SV-SEM-199",
                            "an executable property actual-argument list is unbalanced");
                        continue;
                    }
                }
                std::map<std::string, std::vector<Token>, std::less<>> bindings;
                std::size_t positional { };
                bool malformed_actuals { };
                for (auto& actual : actuals) {
                    std::string name;
                    std::vector<Token> value;
                    if (actual.size() >= 5U
                        && actual[0].kind == TokenKind::Dot
                        && actual[1].kind == TokenKind::Identifier
                        && actual[2].kind == TokenKind::LeftParen
                        && actual.back().kind == TokenKind::RightParen) {
                        name = actual[1].text;
                        value.assign(actual.begin() + 3, actual.end() - 1);
                    } else if (positional < property->formals.size()) {
                        name = property->formals[positional++].name;
                        value = std::move(actual);
                    } else {
                        malformed_actuals = true;
                        break;
                    }
                    if (value.empty() || !bindings.emplace(name, std::move(value)).second)
                        malformed_actuals = true;
                }
                for (const auto& formal : property->formals) {
                    if (!bindings.contains(formal.name)) {
                        if (formal.default_tokens.empty()) {
                            malformed_actuals = true;
                        } else {
                            bindings.emplace(formal.name, formal.default_tokens);
                        }
                    }
                }
                if (bindings.size() != property->formals.size())
                    malformed_actuals = true;
                if (malformed_actuals) {
                    error(
                        predicate_tokens.front(), "FSIM-SV-SEM-199",
                        "property actuals do not match the executable formal profile");
                    continue;
                }
                const auto substitute = [&](const std::span<const Token> tokens) {
                    std::vector<Token> result;
                    for (const auto& token : tokens) {
                        const auto binding = token.kind == TokenKind::Identifier
                            ? bindings.find(token.text)
                            : bindings.end();
                        if (binding == bindings.end()) {
                            result.push_back(token);
                        } else {
                            result.insert(
                                result.end(), binding->second.begin(), binding->second.end());
                        }
                    }
                    return result;
                };
                substituted_predicate_tokens = substitute(property->expression_tokens);
                predicate_tokens = substituted_predicate_tokens;
                if (!bindings.empty() && property->property_expression) {
                    substituted_property = *property;
                    substituted_property->expression_tokens
                        = substituted_predicate_tokens;
                    substituted_property->property_expression.reset();
                    const auto saved_diagnostics = diagnostics_.size();
                    structure_property_expression(*substituted_property);
                    diagnostics_.resize(saved_diagnostics);
                }
                if (property->clock)
                    substituted_clock_tokens = substitute(property->clock->event_tokens);
                if (property->disable)
                    substituted_disable_tokens = substitute(
                        property->disable->condition_tokens);
                if (property->property_expression
                    && property->property_expression->aborts.size() == 1U) {
                    const auto& abort
                        = property->property_expression->aborts.front();
                    substituted_abort_condition_tokens = substitute(
                        abort.condition_tokens);
                    substituted_abort_property_tokens = substitute(
                        abort.property_tokens);
                }
                for (const auto& local : property->local_variables) {
                    executable_locals.push_back(
                        { &local, substitute(local.initializer_tokens) });
                }
                if (substituted_property) {
                    property = &*substituted_property;
                }
            }
        }
        while (!predicate_tokens.empty()
            && predicate_tokens.back().kind == TokenKind::Semicolon) {
            predicate_tokens = predicate_tokens.first(
                predicate_tokens.size() - 1U);
        }
        if (directive.form == SystemVerilogConcurrentAssertionForm::Sequence
            && directive.inline_sequence) {
            predicate_tokens = directive.inline_sequence->expression_tokens;
            while (!predicate_tokens.empty()
                && predicate_tokens.back().kind == TokenKind::Semicolon) {
                predicate_tokens = predicate_tokens.first(
                    predicate_tokens.size() - 1U);
            }
        }
        if (predicate_tokens.size() == 1U
            && predicate_tokens.front().kind == TokenKind::Identifier) {
            const auto variable = std::ranges::find_if(
                unit.variables, [&](const VariableDeclaration& candidate) {
                    return candidate.name == predicate_tokens.front().text;
                });
            if (variable != unit.variables.end()
                && (variable->type.domain == ValueDomain::String
                    || variable->type.systemverilog_container
                    || !variable->type.systemverilog_class_name.empty()
                    || variable->type.systemverilog_virtual_interface)) {
                error(
                    predicate_tokens.front(),
                    "FSIM-SV-SEM-200",
                    "an executable concurrent-property predicate must have a "
                    "packed scalar or vector type");
                continue;
            }
        }
        const SystemVerilogAssertionDeclaration* sequence
            = directive.form == SystemVerilogConcurrentAssertionForm::Sequence
                && directive.inline_sequence
            ? &*directive.inline_sequence
            : nullptr;
        std::vector<Token> substituted_sequence_tokens;
        std::vector<Token> substituted_sequence_clock_tokens;
        std::vector<Token> substituted_sequence_disable_tokens;
        // A property, a sequence directive, or a property that is one
        // named sequence instance (IEEE 1800-2017 16.12.2).
        if (!predicate_tokens.empty()
            && predicate_tokens.front().kind == TokenKind::Identifier) {
            const auto found = std::ranges::find_if(
                unit.systemverilog_assertion_declarations,
                [&](const SystemVerilogAssertionDeclaration& candidate) {
                    return candidate.kind
                        == SystemVerilogAssertionDeclarationKind::Sequence
                        && candidate.name == predicate_tokens.front().text;
                });
            // Only classify a leading name as the whole invocation when the
            // remainder is an argument list; composite sequence expressions
            // are expanded by PropertyParser.
            const auto argument_list_spans_predicate = [&] {
                if (predicate_tokens.size() < 3U
                    || predicate_tokens[1U].kind != TokenKind::LeftParen) {
                    return false;
                }
                int depth { };
                for (std::size_t position = 1U;
                    position < predicate_tokens.size(); ++position) {
                    if (predicate_tokens[position].kind
                        == TokenKind::LeftParen) {
                        ++depth;
                    } else if (predicate_tokens[position].kind
                            == TokenKind::RightParen
                        && --depth == 0) {
                        return position + 1U == predicate_tokens.size();
                    }
                }
                return true;
            };
            const bool starts_instance = predicate_tokens.size() == 1U
                || argument_list_spans_predicate();
            if (found != unit.systemverilog_assertion_declarations.end()
                && starts_instance) {
                sequence = &*found;
                std::vector<std::vector<Token>> actuals;
                const bool empty_call = predicate_tokens.size() == 3U
                    && predicate_tokens[1].kind == TokenKind::LeftParen
                    && predicate_tokens[2].kind == TokenKind::RightParen;
                bool malformed = predicate_tokens.size() != 1U && !empty_call
                    && (predicate_tokens.size() < 4U
                        || predicate_tokens[1].kind != TokenKind::LeftParen
                        || predicate_tokens.back().kind != TokenKind::RightParen);
                if (predicate_tokens.size() != 1U && !empty_call && !malformed) {
                    const auto arguments = predicate_tokens.subspan(
                        2U, predicate_tokens.size() - 3U);
                    std::size_t begin { };
                    int parentheses { };
                    int brackets { };
                    int braces { };
                    for (std::size_t position = 0U;
                        position <= arguments.size(); ++position) {
                        const bool separator = position == arguments.size()
                            || (arguments[position].kind == TokenKind::Comma
                                && parentheses == 0 && brackets == 0 && braces == 0);
                        if (separator) {
                            actuals.emplace_back(
                                arguments.begin()
                                    + static_cast<std::ptrdiff_t>(begin),
                                arguments.begin()
                                    + static_cast<std::ptrdiff_t>(position));
                            begin = position + 1U;
                            continue;
                        }
                        if (arguments[position].kind == TokenKind::LeftParen)
                            ++parentheses;
                        else if (arguments[position].kind == TokenKind::RightParen)
                            --parentheses;
                        else if (arguments[position].kind == TokenKind::LeftBracket)
                            ++brackets;
                        else if (arguments[position].kind == TokenKind::RightBracket)
                            --brackets;
                        else if (arguments[position].kind == TokenKind::LeftBrace)
                            ++braces;
                        else if (arguments[position].kind == TokenKind::RightBrace)
                            --braces;
                    }
                    malformed = parentheses != 0 || brackets != 0 || braces != 0;
                }
                std::map<std::string, std::vector<Token>, std::less<>> bindings;
                std::size_t positional { };
                for (auto& actual : actuals) {
                    std::string name;
                    std::vector<Token> value;
                    if (actual.size() >= 5U
                        && actual[0].kind == TokenKind::Dot
                        && actual[1].kind == TokenKind::Identifier
                        && actual[2].kind == TokenKind::LeftParen
                        && actual.back().kind == TokenKind::RightParen) {
                        name = actual[1].text;
                        value.assign(actual.begin() + 3, actual.end() - 1);
                    } else if (positional < sequence->formals.size()) {
                        name = sequence->formals[positional++].name;
                        value = std::move(actual);
                    } else {
                        malformed = true;
                    }
                    if (value.empty()
                        || !bindings.emplace(name, std::move(value)).second)
                        malformed = true;
                }
                for (const auto& formal : sequence->formals) {
                    if (formal.kind != SystemVerilogAssertionFormalKind::Value
                        && formal.kind
                            != SystemVerilogAssertionFormalKind::Untyped) {
                        malformed = true;
                    }
                    if (!bindings.contains(formal.name)) {
                        if (formal.default_tokens.empty()) {
                            malformed = true;
                        } else {
                            bindings.emplace(formal.name, formal.default_tokens);
                        }
                    }
                }
                if (bindings.size() != sequence->formals.size())
                    malformed = true;
                if (malformed) {
                    error(
                        predicate_tokens.front(),
                        "FSIM-SV-SEM-199",
                        "sequence actuals do not match the executable formal "
                        "profile");
                    continue;
                }
                const auto substitute_sequence
                    = [&](const std::span<const Token> tokens) {
                          std::vector<Token> result;
                          for (const auto& token : tokens) {
                              const auto binding
                                  = token.kind == TokenKind::Identifier
                                  ? bindings.find(token.text)
                                  : bindings.end();
                              if (binding == bindings.end()) {
                                  result.push_back(token);
                              } else {
                                  result.insert(
                                      result.end(),
                                      binding->second.begin(),
                                      binding->second.end());
                              }
                          }
                          return result;
                      };
                if (!bindings.empty()) {
                    substituted_sequence_tokens
                        = substitute_sequence(sequence->expression_tokens);
                    while (!substituted_sequence_tokens.empty()
                        && substituted_sequence_tokens.back().kind
                            == TokenKind::Semicolon) {
                        substituted_sequence_tokens.pop_back();
                    }
                }
                if (sequence->clock) {
                    substituted_sequence_clock_tokens = substitute_sequence(
                        sequence->clock->event_tokens);
                }
                if (sequence->disable) {
                    substituted_sequence_disable_tokens = substitute_sequence(
                        sequence->disable->condition_tokens);
                }
                for (const auto& local : sequence->local_variables) {
                    executable_locals.push_back(
                        { &local, substitute_sequence(local.initializer_tokens) });
                }
            }
        }
        const auto* directive_sequence = directive.form
                == SystemVerilogConcurrentAssertionForm::Sequence
            && directive.inline_sequence
            ? &*directive.inline_sequence
            : nullptr;
        const auto* assertion_clock = property && property->clock
            ? &*property->clock
            : directive_sequence && directive_sequence->clock
            ? &*directive_sequence->clock
            : sequence && sequence->clock
            ? &*sequence->clock
            : nullptr;
        std::span<const Token> assertion_clock_tokens;
        if (property && property->clock) {
            assertion_clock_tokens = substituted_clock_tokens.empty()
                ? std::span<const Token> { property->clock->event_tokens }
                : std::span<const Token> { substituted_clock_tokens };
        } else if (directive_sequence && directive_sequence->clock) {
            assertion_clock_tokens = directive_sequence->clock->event_tokens;
        } else if (sequence && sequence->clock) {
            assertion_clock_tokens = substituted_sequence_clock_tokens.empty()
                ? std::span<const Token> { sequence->clock->event_tokens }
                : std::span<const Token> {
                      substituted_sequence_clock_tokens };
        }
        if (assertion_clock) {
            // A clock object may be a member of an interface instance
            // (`dif.clk`); its first segment names the design object.
            std::vector<std::string_view> clock_objects;
            bool after_dot { };
            for (const auto& token : assertion_clock_tokens) {
                // `@(posedge clk iff en)`: the guard is an expression, not
                // a clock object (IEEE 1800-2017 9.4.2.3, 16.5).
                if (token.kind == TokenKind::Identifier
                    && token.text == "iff") {
                    break;
                }
                if (token.kind == TokenKind::Dot) {
                    after_dot = true;
                    continue;
                }
                if (token.kind == TokenKind::Identifier
                    && token.text != "posedge"
                    && token.text != "negedge"
                    && token.text != "edge"
                    && token.text != "or"
                    && token.text != "iff"
                    && !after_dot) {
                    clock_objects.push_back(token.text);
                }
                after_dot = false;
            }
            if (clock_objects.size() != 1U
                || !design_names.contains(
                    std::string { clock_objects.front() })) {
                error(
                    assertion_clock_tokens.front(),
                    "FSIM-SV-SEM-201",
                    "the executable concurrent-assertion slice requires one "
                    "direct design-unit clock object with an optional edge");
                continue;
            }
        }
        std::optional<Expression> sequence_antecedent;
        std::optional<Expression> sequence_cycle_count;
        std::optional<Expression> sequence_maximum_cycle_count;
        std::optional<bool> sequence_strong;
        std::optional<Expression> disable_condition;
        std::optional<Expression> implication_antecedent;
        std::optional<Expression> implication_cycle_count;
        std::optional<SystemVerilogPropertyImplicationKind> implication_kind;
        std::optional<Expression> until_left;
        std::optional<Expression> until_right;
        std::optional<SystemVerilogPropertyUntilKind> until_kind;
        std::optional<Expression> always_minimum;
        std::optional<Expression> always_maximum;
        std::optional<Expression> eventually_minimum;
        std::optional<Expression> eventually_maximum;
        std::vector<Statement> sequence_match_actions;
        bool ranged_always { };
        bool strong_always { };
        bool eventually { };
        bool strong_eventually { };
        bool implication_nexttime { };
        bool implication_strong_nexttime { };
        const SystemVerilogPropertyAbort* property_abort
            = property && property->property_expression
                && property->property_expression->aborts.size() == 1U
            ? &property->property_expression->aborts.front()
            : nullptr;
        const std::span<const Token> abort_property_tokens
            = property_abort && !substituted_abort_property_tokens.empty()
            ? std::span<const Token> { substituted_abort_property_tokens }
            : property_abort
            ? std::span<const Token> { property_abort->property_tokens }
            : std::span<const Token> { };
        const std::span<const Token> abort_condition_tokens
            = property_abort && !substituted_abort_condition_tokens.empty()
            ? std::span<const Token> { substituted_abort_condition_tokens }
            : property_abort
            ? std::span<const Token> { property_abort->condition_tokens }
            : std::span<const Token> { };
        auto abort_condition = property_abort
            ? assertion_expression(abort_condition_tokens)
            : std::optional<Expression> { };
        auto condition = sequence
            ? std::optional<Expression> { }
            : property_abort
            ? assertion_expression(abort_property_tokens)
            : assertion_expression(predicate_tokens);
        if (property_abort && (!abort_condition || !condition)) {
            error(
                property_abort->span.empty()
                    ? directive.property_tokens.front()
                    : property_abort->condition_tokens.front(),
                "FSIM-SV-SEM-200",
                "executable property abort operators currently require scalar "
                "condition and property operands");
            continue;
        }
        if (sequence) {
            const auto& expression = sequence->sequence_expression;
            if (expression && !expression->intersection_operands.empty()) {
                std::optional<Expression> intersection;
                for (const auto& operand : expression->intersection_operands) {
                    auto value = assertion_expression(operand.tokens);
                    if (!value) {
                        intersection.reset();
                        break;
                    }
                    if (!intersection) {
                        intersection = std::move(*value);
                    } else {
                        intersection = Expression {
                            ExpressionKind::Binary,
                            "&&",
                            { std::move(*intersection), std::move(*value) },
                            expression->span
                        };
                    }
                }
                if (intersection) {
                    condition = std::move(*intersection);
                }
            }
            if (expression && !condition
                && expression->binary_operations.size() == 1U) {
                const auto& operation = expression->binary_operations.front();
                auto left = assertion_expression(operation.left_tokens);
                auto right = assertion_expression(operation.right_tokens);
                if (left && right) {
                    condition = Expression {
                        ExpressionKind::Binary,
                        "&&",
                        { std::move(*left), std::move(*right) },
                        operation.span
                    };
                }
            }
            if (expression && !condition
                && expression->first_matches.size() == 1U) {
                const auto& first_match = expression->first_matches.front();
                condition = assertion_expression(first_match.sequence_tokens);
                if (!condition) {
                    const std::span<const Token> match_sequence {
                        first_match.sequence_tokens
                    };
                    const auto delay = std::ranges::find_if(
                        match_sequence,
                        [&](const Token& token) {
                            const auto offset = static_cast<std::size_t>(
                                &token - match_sequence.data());
                            return token.kind == TokenKind::Hash
                                && offset + 2U < match_sequence.size()
                                && match_sequence[offset + 1U].kind
                                == TokenKind::Hash;
                        });
                    if (delay != match_sequence.end()) {
                        const auto position = static_cast<std::size_t>(
                            delay - match_sequence.begin());
                        std::size_t right = position + 2U;
                        const Token* minimum { nullptr };
                        const Token* maximum { nullptr };
                        if (right < match_sequence.size()
                            && match_sequence[right].kind == TokenKind::Number) {
                            minimum = &match_sequence[right++];
                        } else if (right + 4U < match_sequence.size()
                            && match_sequence[right].kind
                                == TokenKind::LeftBracket
                            && match_sequence[right + 1U].kind
                                == TokenKind::Number
                            && match_sequence[right + 2U].kind
                                == TokenKind::Colon
                            && match_sequence[right + 3U].kind
                                == TokenKind::Number
                            && match_sequence[right + 4U].kind
                                == TokenKind::RightBracket) {
                            minimum = &match_sequence[right + 1U];
                            maximum = &match_sequence[right + 3U];
                            right += 5U;
                        }
                        auto first = position == 0U
                            ? std::optional<Expression> { }
                            : assertion_expression(match_sequence.first(position));
                        auto second = right >= match_sequence.size()
                            ? std::optional<Expression> { }
                            : assertion_expression(match_sequence.subspan(right));
                        if (first && second && minimum) {
                            sequence_antecedent = std::move(*first);
                            condition = std::move(*second);
                            sequence_cycle_count = Expression {
                                ExpressionKind::IntegerLiteral,
                                minimum->text,
                                { },
                                minimum->span
                            };
                            if (maximum) {
                                sequence_maximum_cycle_count = Expression {
                                    ExpressionKind::IntegerLiteral,
                                    maximum->text,
                                    { },
                                    maximum->span
                                };
                            }
                        }
                    }
                }
                const std::span<const Token> items { first_match.match_item_tokens };
                std::size_t begin { };
                int parentheses { };
                for (std::size_t position = 0U;
                    position <= items.size(); ++position) {
                    const bool separator = position == items.size()
                        || (items[position].kind == TokenKind::Comma
                            && parentheses == 0);
                    if (!separator) {
                        if (items[position].kind == TokenKind::LeftParen)
                            ++parentheses;
                        else if (items[position].kind == TokenKind::RightParen)
                            --parentheses;
                        continue;
                    }
                    const auto item = items.subspan(begin, position - begin);
                    begin = position + 1U;
                    if (item.empty())
                        continue;
                    const auto assignment = std::ranges::find_if(
                        item, [](const Token& token) {
                            return is_blocking_assignment_operator(token.kind);
                        });
                    const auto increment = item.size() == 2U
                        && ((item.front().kind == TokenKind::Identifier
                                && (item.back().kind == TokenKind::PlusPlus
                                    || item.back().kind
                                        == TokenKind::MinusMinus))
                            || (item.back().kind == TokenKind::Identifier
                                && (item.front().kind == TokenKind::PlusPlus
                                    || item.front().kind
                                        == TokenKind::MinusMinus)));
                    if (assignment != item.end() || increment) {
                        const auto& target = increment
                                && item.front().kind != TokenKind::Identifier
                            ? item.back()
                            : item.front();
                        if (target.kind != TokenKind::Identifier
                            || (assignment != item.end()
                                && (assignment == item.begin()
                                    || std::next(assignment) == item.end()))) {
                            condition.reset();
                            sequence_match_actions.clear();
                            break;
                        }
                        Statement statement;
                        statement.kind = StatementKind::Assignment;
                        statement.assignment_kind = AssignmentKind::Blocking;
                        statement.target = Expression {
                            ExpressionKind::Identifier,
                            target.text,
                            { },
                            target.span
                        };
                        if (increment) {
                            const auto increase = item.front().kind
                                    == TokenKind::PlusPlus
                                || item.back().kind == TokenKind::PlusPlus;
                            statement.value = Expression {
                                ExpressionKind::Binary,
                                increase ? "+" : "-",
                                { statement.target,
                                    Expression {
                                        ExpressionKind::IntegerLiteral,
                                        "1", { }, target.span } },
                                cover(item.front().span, item.back().span)
                            };
                        } else {
                            const auto assignment_index
                                = static_cast<std::size_t>(
                                    assignment - item.begin());
                            auto value = assertion_expression(
                                item.subspan(assignment_index + 1U));
                            if (!value) {
                                condition.reset();
                                sequence_match_actions.clear();
                                break;
                            }
                            const auto operation
                                = compound_assignment_operator(
                                    assignment->kind);
                            statement.value = operation.empty()
                                ? std::move(*value)
                                : Expression {
                                      ExpressionKind::Binary,
                                      std::string { operation },
                                      { statement.target, std::move(*value) },
                                      cover(item.front().span, item.back().span)
                                  };
                        }
                        statement.span = cover(
                            item.front().span, item.back().span);
                        sequence_match_actions.push_back(std::move(statement));
                        continue;
                    }
                    auto calls = action_statements(item);
                    if (!calls.empty()) {
                        sequence_match_actions.insert(
                            sequence_match_actions.end(),
                            std::make_move_iterator(calls.begin()),
                            std::make_move_iterator(calls.end()));
                        continue;
                    }
                    if (item.size() >= 3U
                        && item.front().kind == TokenKind::Identifier
                        && item[1].kind == TokenKind::LeftParen
                        && item.back().kind == TokenKind::RightParen) {
                        Statement call;
                        call.kind = StatementKind::TaskCall;
                        call.task_name = item.front().text;
                        call.span = cover(item.front().span, item.back().span);
                        const auto arguments = item.subspan(
                            2U, item.size() - 3U);
                        std::size_t argument_begin { };
                        int argument_depth { };
                        bool valid_call { true };
                        for (std::size_t argument = 0U;
                            argument <= arguments.size(); ++argument) {
                            const bool argument_end
                                = argument == arguments.size()
                                || (arguments[argument].kind == TokenKind::Comma
                                    && argument_depth == 0);
                            if (argument_end) {
                                const auto value_tokens = arguments.subspan(
                                    argument_begin, argument - argument_begin);
                                if (!value_tokens.empty()) {
                                    auto value = assertion_expression(value_tokens);
                                    if (!value) {
                                        valid_call = false;
                                        break;
                                    }
                                    call.task_arguments.push_back(
                                        std::move(*value));
                                    call.task_argument_names.emplace_back();
                                }
                                argument_begin = argument + 1U;
                            } else if (arguments[argument].kind
                                == TokenKind::LeftParen) {
                                ++argument_depth;
                            } else if (arguments[argument].kind
                                == TokenKind::RightParen) {
                                --argument_depth;
                            }
                        }
                        if (valid_call && argument_depth == 0) {
                            sequence_match_actions.push_back(std::move(call));
                            continue;
                        }
                    }
                    condition.reset();
                    sequence_match_actions.clear();
                    break;
                }
            }
            if (expression && !condition
                && expression->elements.size() == 1U
                && expression->delays.empty()
                && expression->intersection_operands.empty()
                && expression->binary_operations.empty()
                && expression->first_matches.empty()) {
                const auto& element_tokens = substituted_sequence_tokens.empty()
                    ? expression->elements.front().expression_tokens
                    : substituted_sequence_tokens;
                condition = assertion_expression(element_tokens);
            }
            const bool two_element_sequence = expression
                && expression->elements.size() == 2U
                && expression->delays.size() == 1U
                && expression->intersection_operands.empty()
                && expression->binary_operations.empty()
                && expression->first_matches.empty()
                && std::ranges::all_of(
                    expression->elements, [](const auto& element) {
                        return element.repetition
                            == SystemVerilogSequenceRepetitionKind::None;
                    })
                && expression->delays.front().range.minimum_tokens.size() == 1U && (expression->delays.front().range.maximum_tokens.empty() || expression->delays.front().range.maximum_tokens.size() == 1U);
            if (two_element_sequence) {
                const auto& first_tokens = substituted_sequence_tokens.empty()
                    ? expression->elements.front().expression_tokens
                    : substituted_sequence_tokens;
                std::span<const Token> first_span { first_tokens };
                std::span<const Token> second_span
                    = expression->elements.back().expression_tokens;
                const Token* count = expression->delays.front()
                                         .range.minimum_tokens.front()
                                         .kind
                        == TokenKind::Number
                    ? &expression->delays.front().range.minimum_tokens.front()
                    : nullptr;
                if (!substituted_sequence_tokens.empty()) {
                    const auto separator = std::ranges::find_if(
                        substituted_sequence_tokens,
                        [](const Token& token) {
                            return token.kind == TokenKind::Hash;
                        });
                    if (separator != substituted_sequence_tokens.end()) {
                        const auto position = static_cast<std::size_t>(
                            separator - substituted_sequence_tokens.begin());
                        if (position != 0U
                            && position + 3U < substituted_sequence_tokens.size()
                            && substituted_sequence_tokens[position + 2U].kind
                                == TokenKind::Number) {
                            first_span = std::span<const Token> {
                                substituted_sequence_tokens.data(), position
                            };
                            second_span = std::span<const Token> {
                                substituted_sequence_tokens.data() + position + 3U,
                                substituted_sequence_tokens.size() - position - 3U
                            };
                            count = &substituted_sequence_tokens[position + 2U];
                        }
                    }
                }
                auto first = assertion_expression(
                    first_span);
                auto second = assertion_expression(second_span);
                if (first && second && count) {
                    sequence_antecedent = std::move(*first);
                    condition = std::move(*second);
                    sequence_cycle_count = Expression {
                        ExpressionKind::IntegerLiteral,
                        count->text,
                        { },
                        count->span
                    };
                    if (expression->delays.front().range.maximum_tokens.size()
                            == 1U
                        && expression->delays.front().range.maximum_tokens.front().kind
                            == TokenKind::Number) {
                        const auto& maximum
                            = expression->delays.front().range.maximum_tokens.front();
                        sequence_maximum_cycle_count = Expression {
                            ExpressionKind::IntegerLiteral,
                            maximum.text,
                            { },
                            maximum.span
                        };
                    }
                }
            }
        }
        if (!condition && property && property->property_expression
            && property->property_expression->delays.size() == 1U
            && property->property_expression->implications.empty()
            && property->property_expression->until_operations.empty()
            && property->property_expression->nexttimes.empty()
            && property->property_expression->recurrences.empty()
            && property->property_expression->sequence_strengths.empty()
            && property->property_expression->aborts.empty()) {
            const auto& delay = property->property_expression->delays.front();
            const auto exact_delay = delay.range.minimum_tokens.size() == 1U
                && delay.range.minimum_tokens.front().kind == TokenKind::Number
                && delay.range.maximum_tokens.empty();
            const auto separator = std::ranges::find_if(
                predicate_tokens,
                [&](const Token& token) {
                    const auto offset = static_cast<std::size_t>(
                        &token - predicate_tokens.data());
                    return token.kind == TokenKind::Hash
                        && offset + 1U < predicate_tokens.size()
                        && predicate_tokens[offset + 1U].kind == TokenKind::Hash;
                });
            if (exact_delay && separator != predicate_tokens.end()) {
                const auto position = static_cast<std::size_t>(
                    separator - predicate_tokens.begin());
                const auto right = position + 3U;
                if (position != 0U && right < predicate_tokens.size()
                    && predicate_tokens[position + 2U].kind == TokenKind::Number
                    && predicate_tokens[position + 2U].text
                        == delay.range.minimum_tokens.front().text) {
                    auto first = assertion_expression(predicate_tokens.first(position));
                    auto second = assertion_expression(predicate_tokens.subspan(right));
                    if (first && second) {
                        sequence_antecedent = std::move(*first);
                        condition = std::move(*second);
                        const auto& count = delay.range.minimum_tokens.front();
                        sequence_cycle_count = Expression {
                            ExpressionKind::IntegerLiteral,
                            count.text,
                            { },
                            count.span
                        };
                    }
                }
            }
        }
        if (!condition && property && property->property_expression
            && property->property_expression->sequence_strengths.size() == 1U) {
            const auto& strength
                = property->property_expression->sequence_strengths.front();
            const std::span<const Token> tokens { strength.sequence_tokens };
            const auto separator = std::ranges::find_if(
                tokens, [&](const Token& token) {
                    const auto offset
                        = static_cast<std::size_t>(&token - tokens.data());
                    return token.kind == TokenKind::Hash
                        && offset + 2U < tokens.size()
                        && tokens[offset + 1U].kind == TokenKind::Hash
                        && tokens[offset + 2U].kind == TokenKind::Number;
                });
            if (separator != tokens.end()) {
                const auto position = static_cast<std::size_t>(
                    separator - tokens.begin());
                const auto right = position + 3U;
                if (position != 0U && right < tokens.size()) {
                    auto first = assertion_expression(tokens.first(position));
                    auto second = assertion_expression(tokens.subspan(right));
                    if (first && second) {
                        sequence_antecedent = std::move(*first);
                        condition = std::move(*second);
                        const auto& count = tokens[position + 2U];
                        sequence_cycle_count = Expression {
                            ExpressionKind::IntegerLiteral,
                            count.text,
                            { },
                            count.span
                        };
                        sequence_strong = strength.kind
                            == SystemVerilogPropertySequenceStrengthKind::Strong;
                    }
                }
            }
        }
        if (!condition && property && property->property_expression
            && property->property_expression->recurrences.size() == 1U) {
            const auto& recurrence = property->property_expression->recurrences.front();
            if ((recurrence.kind
                        == SystemVerilogPropertyRecurrenceKind::Always
                    || recurrence.kind
                        == SystemVerilogPropertyRecurrenceKind::StrongAlways)
                && !recurrence.range) {
                condition = assertion_expression(recurrence.operand_tokens);
            } else if ((recurrence.kind
                               == SystemVerilogPropertyRecurrenceKind::Always
                           || recurrence.kind
                               == SystemVerilogPropertyRecurrenceKind::StrongAlways)
                && recurrence.range) {
                auto minimum = assertion_expression(
                    recurrence.range->minimum_tokens);
                auto maximum = recurrence.range->maximum_tokens.empty()
                    ? minimum
                    : assertion_expression(recurrence.range->maximum_tokens);
                auto operand = assertion_expression(recurrence.operand_tokens);
                if (minimum && maximum && operand) {
                    always_minimum = std::move(*minimum);
                    always_maximum = std::move(*maximum);
                    condition = std::move(*operand);
                    ranged_always = true;
                    strong_always = recurrence.kind
                        == SystemVerilogPropertyRecurrenceKind::StrongAlways;
                }
            } else if ((recurrence.kind
                               == SystemVerilogPropertyRecurrenceKind::Eventually
                           || recurrence.kind
                               == SystemVerilogPropertyRecurrenceKind::StrongEventually)
                && !recurrence.range) {
                condition = assertion_expression(recurrence.operand_tokens);
                eventually = condition.has_value();
                strong_eventually = recurrence.kind
                    == SystemVerilogPropertyRecurrenceKind::StrongEventually;
            } else if ((recurrence.kind
                               == SystemVerilogPropertyRecurrenceKind::Eventually
                           || recurrence.kind
                               == SystemVerilogPropertyRecurrenceKind::StrongEventually)
                && recurrence.range) {
                auto minimum = assertion_expression(
                    recurrence.range->minimum_tokens);
                auto maximum = recurrence.range->maximum_tokens.empty()
                    ? minimum
                    : assertion_expression(recurrence.range->maximum_tokens);
                auto operand = assertion_expression(recurrence.operand_tokens);
                if (minimum && maximum && operand) {
                    eventually_minimum = std::move(*minimum);
                    eventually_maximum = std::move(*maximum);
                    condition = std::move(*operand);
                    eventually = true;
                    strong_eventually = recurrence.kind
                        == SystemVerilogPropertyRecurrenceKind::StrongEventually;
                }
            }
        }
        if (!condition && property && property->property_expression
            && property->property_expression->until_operations.size() == 1U) {
            const auto& until
                = property->property_expression->until_operations.front();
            auto left = assertion_expression(until.left_tokens);
            auto right = assertion_expression(until.right_tokens);
            if (left && right) {
                until_left = std::move(*left);
                until_right = std::move(*right);
                until_kind = until.kind;
                condition = *until_right;
            }
        }
        if (!condition && property && property->property_expression
            && property->property_expression->implications.size() == 1U) {
            const auto& implication = property->property_expression->implications.front();
            auto antecedent = assertion_expression(implication.antecedent_tokens);
            auto consequent = assertion_expression(implication.consequent_tokens);
            if (!consequent
                && implication.kind
                    == SystemVerilogPropertyImplicationKind::Overlapped
                && property->property_expression->nexttimes.size() == 1U) {
                const auto& nexttime = property->property_expression->nexttimes.front();
                const auto exact_nexttime = !implication.consequent_tokens.empty()
                    && (implication.consequent_tokens.front().text == "nexttime"
                        || implication.consequent_tokens.front().text
                            == "s_nexttime")
                    && (nexttime.kind
                            == SystemVerilogPropertyNexttimeKind::Nexttime
                        || nexttime.kind
                            == SystemVerilogPropertyNexttimeKind::StrongNexttime)
                    && (nexttime.count_tokens.empty()
                        || (nexttime.count_tokens.size() == 1U
                            && nexttime.count_tokens.front().kind
                                == TokenKind::Number));
                if (exact_nexttime) {
                    consequent = assertion_expression(nexttime.operand_tokens);
                    const auto& count = nexttime.count_tokens.empty()
                        ? implication.consequent_tokens.front()
                        : nexttime.count_tokens.front();
                    implication_cycle_count = Expression {
                        ExpressionKind::IntegerLiteral,
                        nexttime.count_tokens.empty() ? "1" : count.text,
                        { },
                        count.span
                    };
                    implication_strong_nexttime = nexttime.kind
                        == SystemVerilogPropertyNexttimeKind::StrongNexttime;
                    implication_nexttime = true;
                }
            }
            if (antecedent && consequent) {
                implication_antecedent = std::move(*antecedent);
                implication_kind = implication.kind;
                condition = std::move(*consequent);
            }
        }
        if ((implication_cycle_count
                || (implication_kind
                    && *implication_kind
                        == SystemVerilogPropertyImplicationKind::Nonoverlapped))
            && !assertion_clock) {
            error(
                directive.property_tokens.front(),
                "FSIM-SV-SEM-200",
                "an executable delayed implication requires a direct property "
                "clock");
            continue;
        }
        if (sequence_antecedent && !assertion_clock) {
            error(
                directive.property_tokens.front(),
                "FSIM-SV-SEM-200",
                "an executable sequence concatenation requires a direct clock");
            continue;
        }
        if (until_kind && !assertion_clock) {
            error(
                directive.property_tokens.front(),
                "FSIM-SV-SEM-200",
                "an executable until property requires a direct property clock");
            continue;
        }
        if (eventually && !assertion_clock) {
            error(
                directive.property_tokens.front(),
                "FSIM-SV-SEM-200",
                "an executable eventually property requires a direct property "
                "clock");
            continue;
        }
        // Forms outside the specialized slices run on the general sequence
        // automaton.
        bool general_property { };
        // A named sequence or property used as an operand is not the
        // boolean or call a specialized slice may have taken it for.
        // A predicate that is one whole instance stays with the slices.
        const bool whole_instance = !predicate_tokens.empty()
            && predicate_tokens.front().kind == TokenKind::Identifier
            && (predicate_tokens.size() == 1U
                || (predicate_tokens[1].kind == TokenKind::LeftParen
                    && predicate_tokens.back().kind == TokenKind::RightParen
                    && [&] {
                           std::size_t depth { };
                           for (std::size_t at = 1U;
                                at < predicate_tokens.size(); ++at) {
                               if (predicate_tokens[at].kind
                                   == TokenKind::LeftParen) {
                                   ++depth;
                               } else if (predicate_tokens[at].kind
                                       == TokenKind::RightParen
                                   && --depth == 0U) {
                                   return at + 1U == predicate_tokens.size();
                               }
                           }
                           return false;
                       }()));
        const auto names_declaration = [&](
                                           const SystemVerilogAssertionDeclarationKind
                                               kind) {
            return std::ranges::any_of(
                predicate_tokens, [&](const Token& token) {
                    return token.kind == TokenKind::Identifier
                        && std::ranges::any_of(
                            unit.systemverilog_assertion_declarations,
                            [&](const SystemVerilogAssertionDeclaration&
                                    entry) {
                                return entry.kind == kind
                                    && entry.name == token.text;
                            });
                });
        };
        const bool names_sequence
            = names_declaration(SystemVerilogAssertionDeclarationKind::Property)
            || (!whole_instance
                && names_declaration(
                    SystemVerilogAssertionDeclarationKind::Sequence));
        // A property that is one named sequence runs on that sequence's
        // expression.
        std::vector<Token> named_sequence_tokens;
        if (whole_instance && sequence != nullptr
            && sequence != (directive.inline_sequence ? &*directive.inline_sequence : nullptr)) {
            named_sequence_tokens = substituted_sequence_tokens.empty()
                ? sequence->expression_tokens
                : substituted_sequence_tokens;
            while (!named_sequence_tokens.empty()
                && named_sequence_tokens.back().kind == TokenKind::Semicolon) {
                named_sequence_tokens.pop_back();
            }
        }
        const std::span<const Token> general_tokens
            = named_sequence_tokens.empty()
            ? predicate_tokens
            : std::span<const Token> { named_sequence_tokens };
        if (!executable_locals.empty()) {
            Token location;
            location.kind = TokenKind::Identifier;
            location.text = "assert";
            location.span = directive.span;
            error(directive.property_tokens.empty()
                    ? location
                    : directive.property_tokens.front(),
                "FSIM-SV-SEM-200",
                "the concurrent property with local variables cannot be "
                "evaluated: " + sva_reject_reason_);
            continue;
        }
        std::vector<GeneralPropertyActions::LocalState>
            general_property_locals;
        bool invalid_general_property_initializer { };
        for (const auto& local : executable_locals) {
            if (!local.declaration) {
                continue;
            }
            GeneralPropertyActions::LocalState state;
            state.name = local.declaration->name;
            for (const auto& token : local.declaration->type_tokens) {
                if (!state.type_spelling.empty()) {
                    state.type_spelling += ' ';
                }
                state.type_spelling += token.text;
            }
            if (!local.initializer_tokens.empty()) {
                state.initializer
                    = assertion_expression(local.initializer_tokens);
                if (!state.initializer) {
                    error(
                        local.initializer_tokens.front(),
                        "FSIM-SV-SEM-199",
                        "an executable assertion local initializer requires a scalar "
                        "integral expression");
                    invalid_general_property_initializer = true;
                    break;
                }
            }
            general_property_locals.push_back(std::move(state));
        }
        if (invalid_general_property_initializer)
            continue;
        // A whole named sequence that a specialized slice evaluates stays
        // there; the general automaton takes the others.
        GeneralPropertyActions general_property_probe;
        general_property_probe.locals = general_property_locals;
        if ((!condition || names_sequence)
            && assertion_clock
            && !property_abort
            && general_property_evaluation(general_tokens, unit,
                general_property_probe)) {
            general_property = true;
            condition = Expression {
                ExpressionKind::IntegerLiteral, "1", { }, directive.span };
        }
        const auto* assertion_disable = property && property->disable
            ? &*property->disable
            : directive_sequence && directive_sequence->disable
            ? &*directive_sequence->disable
            : sequence && sequence->disable
            ? &*sequence->disable
            : nullptr;
        if (condition && assertion_disable) {
            const std::span<const Token> disable_tokens
                = property && property->disable
                ? substituted_disable_tokens.empty()
                    ? std::span<const Token> {
                          property->disable->condition_tokens }
                    : std::span<const Token> { substituted_disable_tokens }
                : directive_sequence && directive_sequence->disable
                ? std::span<const Token> {
                      directive_sequence->disable->condition_tokens }
                : substituted_sequence_disable_tokens.empty()
                ? std::span<const Token> {
                      sequence->disable->condition_tokens }
                : std::span<const Token> {
                      substituted_sequence_disable_tokens };
            disable_condition = assertion_expression(disable_tokens);
            if (!disable_condition) {
                error(
                    disable_tokens.empty()
                        ? directive.property_tokens.front()
                        : disable_tokens.front(),
                    "FSIM-SV-SEM-200",
                    "executable disable iff requires a scalar condition");
                continue;
            }
        }
        if (!general_property_locals.empty()) {
            if (disable_condition)
                general_property_probe.disable = *disable_condition;
            // A property abort wraps its property operand in a scalar route;
            // validate that operand's local reads without rejecting aborts
            // that do not use locals or whose locals are initialized.
            const std::span<const Token> local_flow_tokens = property_abort
                ? abort_property_tokens
                : general_tokens;
            if (!general_property_local_flow_valid(
                    local_flow_tokens, unit, general_property_probe)) {
                error(
                    directive.property_tokens.front(),
                    "FSIM-SV-SEM-200",
                    "the concurrent property has invalid local-variable initialization "
                    "or read flow");
                continue;
            }
        }
        if (!condition) {
            error(
                directive.property_tokens.front(),
                "FSIM-SV-SEM-200",
                "the executable concurrent-property slice requires a scalar "
                "predicate, unbounded scalar always property, scalar implication, "
                "scalar nexttime consequent, or two-element scalar sequence with "
                "one exact cycle delay");
            continue;
        }

        std::vector<VariableDeclaration> assertion_local_variables;
        std::vector<Statement> assertion_local_initializers;
        std::unordered_set<std::string> assertion_local_names;
        bool invalid_assertion_local { };
        for (const auto& local : executable_locals) {
            if (!local.declaration
                || !assertion_local_names.insert(local.declaration->name).second) {
                error(
                    directive.property_tokens.front(),
                    "FSIM-SV-SEM-199",
                    "executable property and sequence local-variable names must "
                    "be unique within one assertion attempt");
                invalid_assertion_local = true;
                break;
            }
            const auto& declarator_tokens
                = local.declaration->declarator_tokens;
            const bool has_unsupported_declarator
                = declarator_tokens.empty()
                || declarator_tokens.front().kind != TokenKind::Identifier
                || declarator_tokens.front().text
                    != local.declaration->name
                || (local.initializer_tokens.empty()
                        ? declarator_tokens.size() != 1U
                        : declarator_tokens.size() < 3U
                            || declarator_tokens[1U].kind != TokenKind::Assign);
            if (has_unsupported_declarator) {
                error(
                    local.declaration->name_span.empty()
                        ? directive.property_tokens.front()
                        : Token {
                              TokenKind::Identifier,
                              local.declaration->name,
                              local.declaration->name_span,
                              { } },
                    "FSIM-SV-SEM-199", "an executable assertion local variable cannot use "
                                       "unpacked dimensions or unsupported declarator syntax");
                invalid_assertion_local = true;
                break;
            }
            const auto type = assertion_local_type(local.declaration->type_tokens);
            if (!type) {
                error(
                    local.declaration->name_span.empty()
                        ? directive.property_tokens.front()
                        : Token {
                              TokenKind::Identifier,
                              local.declaration->name,
                              local.declaration->name_span,
                              { } },
                    "FSIM-SV-SEM-199", "an executable assertion local variable requires a concrete "
                                       "integral or named packed type");
                invalid_assertion_local = true;
                break;
            }
            assertion_local_variables.emplace_back(
                local.declaration->name,
                *type,
                std::nullopt,
                local.declaration->span);
            if (local.initializer_tokens.empty())
                continue;
            const auto initializer = assertion_expression(local.initializer_tokens);
            if (!initializer) {
                error(
                    local.initializer_tokens.front(),
                    "FSIM-SV-SEM-199",
                    "an executable assertion local initializer requires a scalar "
                    "integral expression");
                invalid_assertion_local = true;
                break;
            }
            Statement assignment;
            assignment.kind = StatementKind::Assignment;
            assignment.assignment_kind = AssignmentKind::Blocking;
            assignment.target = Expression {
                ExpressionKind::Identifier,
                local.declaration->name,
                { },
                local.declaration->name_span
            };
            assignment.value = std::move(*initializer);
            assignment.span = local.declaration->span;
            assertion_local_initializers.push_back(std::move(assignment));
        }
        for (const auto& action : sequence_match_actions) {
            if (action.kind == StatementKind::Assignment
                && !assertion_local_names.contains(action.target.text)) {
                error(
                    directive.property_tokens.front(),
                    "FSIM-SV-SEM-199",
                    "an executable sequence match assignment must target a "
                    "property or sequence local variable");
                invalid_assertion_local = true;
                break;
            }
        }
        if (invalid_assertion_local)
            continue;

        Process process;
        process.kind = assertion_clock
            ? ProcessKind::VerilogAlways
            : ProcessKind::Initial;
        process.systemverilog_concurrent_assertion = true;
        process.systemverilog_assertion_directive = index;
        process.name = directive.label.empty()
            ? "$assertion$" + std::to_string(index + 1U)
            : directive.label;
        process.span = directive.span;
        if (!general_property) {
            process.variables = std::move(assertion_local_variables);
        }
        // `@(posedge clk iff en)`: the clock ticks only while the guard is
        // true when the edge occurs (IEEE 1800-2017 9.4.2.3, 16.5).
        std::optional<Expression> clock_guard;
        std::span<const Token> clock_event_tokens = assertion_clock_tokens;
        if (assertion_clock) {
            const auto guard = std::ranges::find_if(
                assertion_clock_tokens, [](const Token& token) {
                    return token.kind == TokenKind::Identifier
                        && token.text == "iff";
                });
            if (guard != assertion_clock_tokens.end()) {
                const auto offset = static_cast<std::size_t>(
                    guard - assertion_clock_tokens.begin());
                clock_event_tokens = assertion_clock_tokens.first(offset);
                clock_guard = assertion_expression(
                    assertion_clock_tokens.subspan(offset + 1U));
                if (!clock_guard) {
                    error(*guard, "FSIM-SV-SEM-201",
                        "the assertion clock guard after 'iff' is not an "
                        "expression");
                    continue;
                }
            }
        }
        if (assertion_clock) {
            const auto event = clock_event_tokens;
            const auto signal = std::ranges::find_if(
                event.rbegin(), event.rend(), [](const Token& token) {
                    return token.kind == TokenKind::Identifier
                        && token.text != "posedge"
                        && token.text != "negedge"
                        && token.text != "edge";
                });
            if (signal != event.rend()) {
                Sensitivity sensitivity;
                // A dotted clock (`dif.clk`) names an interface member.
                auto position = static_cast<std::size_t>(
                    std::distance(signal, event.rend()) - 1);
                sensitivity.signal = signal->text;
                while (position >= 2U
                    && event[position - 1U].kind == TokenKind::Dot
                    && event[position - 2U].kind == TokenKind::Identifier) {
                    sensitivity.signal = event[position - 2U].text + "."
                        + sensitivity.signal;
                    position -= 2U;
                }
                sensitivity.span = assertion_clock->span;
                sensitivity.edge = std::ranges::any_of(event, [](const Token& token) {
                    return token.text == "posedge";
                })
                    ? EdgeKind::Positive
                    : std::ranges::any_of(event, [](const Token& token) {
                          return token.text == "negedge";
                      })
                    ? EdgeKind::Negative
                    : EdgeKind::Any;
                process.sensitivities.push_back(std::move(sensitivity));
            }
        }

        Statement assertion;
        assertion.kind = StatementKind::Assert;
        assertion.condition = std::move(*condition);
        assertion.span = directive.span;
        assertion.assertion_message = "concurrent assertion '" + process.name + "' failed";
        const auto sva_kind = sva_directive(directive.kind);
        const auto marker_slot = static_cast<std::uint32_t>(index);
        const auto coverage_marker =
            [&](const support::SvaOutcome outcome) {
                return sva_marker_statement(support::SvaMarkerKind::outcome,
                    outcome, sva_kind, marker_slot, process.name,
                    directive.span);
            };
        const auto action_region_marker = [&] {
            return sva_marker_statement(support::SvaMarkerKind::action_region,
                support::SvaOutcome::pass, sva_kind, marker_slot,
                process.name, directive.span);
        };
        // The pass and fail statements run only while the assertion
        // controls enable them (IEEE 1800-2023 20.11): `bit` of the
        // assertion's control word (semantic::sva::control_pass and the
        // others), read when the action would run.
        const auto control_directive
            = directive.kind == SystemVerilogConcurrentAssertionKind::Assert
            ? semantic::sva::control_assert
            : directive.kind == SystemVerilogConcurrentAssertionKind::Cover
            ? semantic::sva::control_cover
            : directive.kind == SystemVerilogConcurrentAssertionKind::Assume
            ? semantic::sva::control_assume
            : 0U;
        const auto gated_actions = [&](const std::span<const Statement> actions,
                                       const std::uint32_t bit) {
            auto gate_tokens = synthetic_tokens("if ((", directive.span);
            const auto gate_control = marked_name_tokens(
                support::ExpressionMarker::sva_assertion_control,
                directive.span);
            gate_tokens.insert(
                gate_tokens.end(), gate_control.begin(), gate_control.end());
            const auto gate_tail = synthetic_tokens("("
                    + std::to_string(semantic::sva::control_concurrent) + ", "
                    + std::to_string(control_directive) + ", \"\") & "
                    + std::to_string(bit) + ") != 0) begin end",
                directive.span);
            gate_tokens.insert(
                gate_tokens.end(), gate_tail.begin(), gate_tail.end());
            auto gate = parse_generated_statement(
                std::move(gate_tokens), directive.span);
            if (!gate) {
                Statement block;
                block.kind = StatementKind::Block;
                block.span = directive.span;
                block.statements.assign(actions.begin(), actions.end());
                return block;
            }
            auto& target = gate->statements.size() == 1U
                    && gate->statements.front().kind == StatementKind::Block
                ? gate->statements.front().statements
                : gate->statements;
            target.insert(target.end(), actions.begin(), actions.end());
            return std::move(*gate);
        };
        // The process is a concurrent assertion of its directive type to
        // the assertion controls, which also stop its new attempts (the
        // attempt filter) whether or not it has actions.
        auto registration_tokens = synthetic_tokens(
            "begin int __fsim_ac; __fsim_ac = ", directive.span);
        const auto registration_control = marked_name_tokens(
            support::ExpressionMarker::sva_assertion_control, directive.span);
        registration_tokens.insert(registration_tokens.end(),
            registration_control.begin(), registration_control.end());
        const auto registration_tail = synthetic_tokens("("
                + std::to_string(semantic::sva::control_concurrent) + ", "
                + std::to_string(control_directive) + ", \"\"); end",
            directive.span);
        registration_tokens.insert(registration_tokens.end(),
            registration_tail.begin(), registration_tail.end());
        if (auto registration = parse_generated_statement(
                std::move(registration_tokens), directive.span)) {
            process.statements.push_back(std::move(*registration));
        }
        const auto append_actions = [&](std::vector<Statement>& destination,
                                        const std::span<const Statement> actions,
                                        const std::uint32_t bit) {
            if (actions.empty()) {
                return;
            }
            destination.push_back(action_region_marker());
            destination.push_back(gated_actions(actions, bit));
        };
        const auto serialized_actions = [](const std::vector<Statement>& statements) {
            auto begin = std::size_t { 0 };
            while (begin < statements.size()
                && statements[begin].kind == StatementKind::SvaMarker) {
                ++begin;
            }
            return std::span<const Statement> { statements }.subspan(begin);
        };
        const auto pending_marker = [&](const support::SvaOutcome outcome,
                                        const std::span<const Statement> actions) {
            auto marker = sva_marker_statement(support::SvaMarkerKind::pending,
                outcome, sva_kind, marker_slot, process.name, directive.span);
            // Only display and report actions can be replayed when a
            // pending attempt resolves at the end of simulation; those in
            // unnamed blocks and assertion control gates (gated_actions;
            // the host applies the controls to the replay) are replayed in
            // order.
            std::vector<const Statement*> replayed;
            const auto control_gate = [](const auto& self,
                                          const Expression& expression)
                -> bool {
                return (expression.kind == ExpressionKind::Call
                           && expression.marker
                               == support::ExpressionMarker::sva_assertion_control)
                    || std::ranges::any_of(expression.operands,
                        [&](const Expression& operand) {
                            return self(self, operand);
                        });
            };
            const auto collect = [&](const auto& self,
                                     const std::span<const Statement> items)
                -> void {
                for (const auto& item : items) {
                    if ((item.kind == StatementKind::Block
                            && item.label.empty())
                        || (item.kind == StatementKind::If
                            && item.else_statements.empty()
                            && control_gate(control_gate, item.condition))) {
                        self(self, std::span<const Statement> {
                                       item.statements.begin(),
                                       item.statements.end() });
                    } else if (item.kind == StatementKind::Display
                        || item.kind == StatementKind::Report) {
                        replayed.push_back(&item);
                    }
                }
            };
            collect(collect, actions);
            for (const auto* replayed_action : replayed) {
                marker.sva_marker->actions.push_back(
                    sva_replayed_action(*replayed_action));
            }
            marker.span = directive.span;
            return marker;
        };
        assertion.assertion_has_pass_action = true;
        assertion.statements.push_back(coverage_marker(support::SvaOutcome::pass));
        const auto pass_actions = directive.pass_action_statements.empty()
            ? action_statements(directive.pass_action_tokens)
            : directive.pass_action_statements;
        if (!sequence_match_actions.empty() || !pass_actions.empty()) {
            assertion.statements.push_back(action_region_marker());
            assertion.statements.insert(
                assertion.statements.end(),
                sequence_match_actions.begin(), sequence_match_actions.end());
            if (!pass_actions.empty()) {
                assertion.statements.push_back(
                    gated_actions(
                        pass_actions, semantic::sva::control_pass));
            }
        }
        assertion.assertion_has_failure_action = true;
        assertion.else_statements.push_back(coverage_marker(support::SvaOutcome::failure));
        const auto failure_actions = directive.failure_action_statements.empty()
            ? action_statements(directive.failure_action_tokens)
            : directive.failure_action_statements;
        append_actions(assertion.else_statements, failure_actions,
            semantic::sva::control_fail);
        if (failure_actions.empty() && !directive.has_failure_action && (directive.kind == SystemVerilogConcurrentAssertionKind::Assert || directive.kind == SystemVerilogConcurrentAssertionKind::Assume)) {
            Statement report;
            report.kind = StatementKind::Report;
            report.output_text = assertion.assertion_message;
            report.assertion_severity = AssertionSeverity::Error;
            report.span = directive.span;
            assertion.else_statements.push_back(action_region_marker());
            assertion.else_statements.push_back(gated_actions(
                std::span<const Statement> { &report, 1U },
                semantic::sva::control_fail));
        }
        const auto append_evaluation =
            [&](Statement evaluation) {
                // Every clock tick starts an attempt (cbAssertionStart,
                // IEEE 1800-2023 39.4.2); the runtime drops the report
                // while the assertion is disabled.
                process.statements.push_back(coverage_marker(support::SvaOutcome::start));
                Statement attempt;
                attempt.kind = StatementKind::Fork;
                attempt.span = directive.span;
                attempt.fork_join_kind = ForkJoinKind::None;
                attempt.fork_isolate_register_frame = true;
                Statement branch_body;
                branch_body.kind = StatementKind::Block;
                branch_body.span = directive.span;
                branch_body.statements.insert(
                    branch_body.statements.end(),
                    assertion_local_initializers.begin(),
                    assertion_local_initializers.end());
                branch_body.statements.push_back(std::move(evaluation));
                attempt.statements.push_back(std::move(branch_body));
                if (!disable_condition) {
                    process.statements.push_back(std::move(attempt));
                    return;
                }
                Statement disable;
                disable.kind = StatementKind::If;
                disable.condition = std::move(*disable_condition);
                disable.span = directive.span;
                disable.statements.push_back(coverage_marker(support::SvaOutcome::abort));
                disable.else_statements.push_back(std::move(attempt));
                process.statements.push_back(std::move(disable));
            };
        if (general_property) {
            GeneralPropertyActions actions;
            auto success = assertion;
            success.condition = Expression {
                ExpressionKind::IntegerLiteral, "1", { }, directive.span };
            auto failure = assertion;
            failure.condition = Expression {
                ExpressionKind::IntegerLiteral, "0", { }, directive.span };
            actions.success.push_back(std::move(success));
            actions.failure.push_back(std::move(failure));
            actions.vacuous.push_back(coverage_marker(support::SvaOutcome::vacuous));
            append_actions(actions.vacuous, pass_actions,
                semantic::sva::control_vacuous);
            actions.clock = process.sensitivities;
            actions.span = directive.span;
            actions.name_prefix = "__fsim_a" + std::to_string(index);
            actions.locals = general_property_locals;
            if (disable_condition) {
                actions.disable = std::move(*disable_condition);
                actions.abort.push_back(coverage_marker(support::SvaOutcome::abort));
            }
            auto evaluation = general_property_evaluation(
                general_tokens, unit, actions);
            if (!evaluation) {
                error(
                    directive.property_tokens.front(),
                    "FSIM-SV-SEM-200",
                    "the concurrent property cannot be evaluated");
                continue;
            }
            // The evaluation advances every attempt in this process; its
            // state persists in process variables between clock ticks.
            process.variables.insert(process.variables.end(),
                evaluation->declarations.begin(),
                evaluation->declarations.end());
            evaluation->declarations.clear();
            if (general_property_locals.empty()) {
                process.statements.insert(process.statements.end(),
                    assertion_local_initializers.begin(),
                    assertion_local_initializers.end());
            }
            process.statements.push_back(coverage_marker(support::SvaOutcome::start));
            process.statements.push_back(std::move(*evaluation));
        } else if (property_abort) {
            Statement aborted;
            aborted.kind = StatementKind::If;
            aborted.condition = std::move(*abort_condition);
            aborted.span = property_abort->span;
            if (property_abort->outcome
                == SystemVerilogPropertyAbortOutcome::VacuousSuccess) {
                aborted.statements.push_back(coverage_marker(support::SvaOutcome::vacuous));
                append_actions(aborted.statements, pass_actions,
                    semantic::sva::control_vacuous);
            } else {
                auto failure = assertion;
                failure.condition = Expression {
                    ExpressionKind::IntegerLiteral,
                    "0",
                    { },
                    property_abort->span
                };
                aborted.statements.push_back(std::move(failure));
            }
            aborted.else_statements.push_back(std::move(assertion));
            append_evaluation(std::move(aborted));
        } else if (eventually) {
            const auto ranged = eventually_minimum && eventually_maximum;
            Statement success = assertion;
            Statement stop;
            stop.kind = StatementKind::Break;
            stop.span = directive.span;

            Statement wait;
            wait.kind = StatementKind::WaitOn;
            wait.span = directive.span;
            wait.sensitivities = process.sensitivities;

            Statement match;
            match.kind = StatementKind::If;
            match.condition = assertion.condition;
            match.span = directive.span;
            match.statements.push_back(std::move(success));
            match.statements.push_back(std::move(stop));
            if (ranged) {
                const auto counter_name
                    // A name no user identifier can spell; the loop variable is marked
                    // synthesized so the design hides it.
                    = "@assertion_eventually_counter_" + std::to_string(index);
                const Expression counter {
                    ExpressionKind::Identifier,
                    counter_name,
                    { },
                    directive.span
                };
                const Expression one {
                    ExpressionKind::IntegerLiteral,
                    "1",
                    { },
                    directive.span
                };
                const Expression count {
                    ExpressionKind::Binary,
                    "+",
                    { Expression {
                          ExpressionKind::Binary,
                          "-",
                          { *eventually_maximum, *eventually_minimum },
                          directive.span },
                        one },
                    directive.span
                };
                const Expression next {
                    ExpressionKind::Binary,
                    "+",
                    { counter, one },
                    directive.span
                };

                Statement exhausted;
                exhausted.kind = StatementKind::If;
                exhausted.condition = Expression {
                    ExpressionKind::Binary,
                    ">=",
                    { next, count },
                    directive.span
                };
                exhausted.span = directive.span;
                exhausted.statements.push_back(assertion);
                exhausted.statements.push_back(stop);
                exhausted.else_statements.push_back(std::move(wait));
                match.else_statements.push_back(std::move(exhausted));

                Statement loop;
                loop.kind = StatementKind::Loop;
                loop.loop_runtime = true;
                loop.loop_variable_declared = true;
                loop.loop_variable_synthesized = true;
                loop.loop_variable = counter_name;
                loop.target = counter;
                loop.loop_initial = Expression {
                    ExpressionKind::IntegerLiteral,
                    "0",
                    { },
                    directive.span
                };
                loop.condition = Expression {
                    ExpressionKind::Binary,
                    "<",
                    { counter, count },
                    directive.span
                };
                loop.loop_update_target = counter;
                loop.value = next;
                loop.span = directive.span;
                loop.statements.push_back(std::move(match));

                Statement initial_wait;
                initial_wait.kind = StatementKind::WaitOn;
                initial_wait.span = directive.span;
                initial_wait.sensitivities = process.sensitivities;
                initial_wait.procedural_assignment_repeat = true;
                initial_wait.loop_limit = *eventually_minimum;

                const auto pending_failure_actions
                    = serialized_actions(assertion.else_statements);
                Statement evaluation;
                evaluation.kind = StatementKind::Block;
                evaluation.span = directive.span;
                evaluation.statements.push_back(pending_marker(
                    strong_eventually ? support::SvaOutcome::failure : support::SvaOutcome::vacuous,
                    strong_eventually
                        ? pending_failure_actions
                        : std::span<const Statement> { pass_actions }));
                evaluation.statements.push_back(std::move(initial_wait));
                evaluation.statements.push_back(std::move(loop));
                append_evaluation(std::move(evaluation));
            } else {
                match.else_statements.push_back(std::move(wait));

                Statement loop;
                loop.kind = StatementKind::Loop;
                loop.loop_runtime = true;
                loop.condition = Expression {
                    ExpressionKind::IntegerLiteral,
                    "1",
                    { },
                    directive.span
                };
                loop.span = directive.span;
                loop.statements.push_back(std::move(match));

                const auto pending_failure_actions
                    = serialized_actions(assertion.else_statements);
                Statement evaluation;
                evaluation.kind = StatementKind::Block;
                evaluation.span = directive.span;
                evaluation.statements.push_back(pending_marker(
                    strong_eventually ? support::SvaOutcome::failure : support::SvaOutcome::vacuous,
                    strong_eventually
                        ? pending_failure_actions
                        : std::span<const Statement> { pass_actions }));
                evaluation.statements.push_back(std::move(loop));
                append_evaluation(std::move(evaluation));
            }
        } else if (ranged_always) {
            const auto counter_name
                // A name no user identifier can spell; the loop variable is marked
                // synthesized so the design hides it.
                = "@assertion_always_counter_" + std::to_string(index);
            const Expression counter {
                ExpressionKind::Identifier,
                counter_name,
                { },
                directive.span
            };
            const Expression one {
                ExpressionKind::IntegerLiteral,
                "1",
                { },
                directive.span
            };
            const Expression count {
                ExpressionKind::Binary,
                "+",
                { Expression {
                      ExpressionKind::Binary,
                      "-",
                      { *always_maximum, *always_minimum },
                      directive.span },
                    one },
                directive.span
            };
            const Expression next {
                ExpressionKind::Binary,
                "+",
                { counter, one },
                directive.span
            };

            Statement stop;
            stop.kind = StatementKind::Break;
            stop.span = directive.span;

            Statement wait;
            wait.kind = StatementKind::WaitOn;
            wait.span = directive.span;
            wait.sensitivities = process.sensitivities;

            Statement exhausted;
            exhausted.kind = StatementKind::If;
            exhausted.condition = Expression {
                ExpressionKind::Binary,
                ">=",
                { next, count },
                directive.span
            };
            exhausted.span = directive.span;
            exhausted.statements.push_back(assertion);
            exhausted.statements.push_back(stop);
            exhausted.else_statements.push_back(std::move(wait));

            Statement match;
            match.kind = StatementKind::If;
            match.condition = assertion.condition;
            match.span = directive.span;
            match.statements.push_back(std::move(exhausted));
            match.else_statements.push_back(assertion);
            match.else_statements.push_back(stop);

            Statement loop;
            loop.kind = StatementKind::Loop;
            loop.loop_runtime = true;
            loop.loop_variable_declared = true;
            loop.loop_variable_synthesized = true;
            loop.loop_variable = counter_name;
            loop.target = counter;
            loop.loop_initial = Expression {
                ExpressionKind::IntegerLiteral,
                "0",
                { },
                directive.span
            };
            loop.condition = Expression {
                ExpressionKind::Binary,
                "<",
                { counter, count },
                directive.span
            };
            loop.loop_update_target = counter;
            loop.value = next;
            loop.span = directive.span;
            loop.statements.push_back(std::move(match));

            Statement initial_wait;
            initial_wait.kind = StatementKind::WaitOn;
            initial_wait.span = directive.span;
            initial_wait.sensitivities = process.sensitivities;
            initial_wait.procedural_assignment_repeat = true;
            initial_wait.loop_limit = *always_minimum;

            const auto pending_failure_actions
                = serialized_actions(assertion.else_statements);
            Statement evaluation;
            evaluation.kind = StatementKind::Block;
            evaluation.span = directive.span;
            evaluation.statements.push_back(pending_marker(
                strong_always ? support::SvaOutcome::failure : support::SvaOutcome::vacuous,
                strong_always
                    ? pending_failure_actions
                    : std::span<const Statement> { pass_actions }));
            evaluation.statements.push_back(std::move(initial_wait));
            evaluation.statements.push_back(std::move(loop));
            append_evaluation(std::move(evaluation));
        } else if (until_kind) {
            const bool inclusive
                = *until_kind == SystemVerilogPropertyUntilKind::UntilWith
                || *until_kind
                    == SystemVerilogPropertyUntilKind::StrongUntilWith;
            const bool strong
                = *until_kind == SystemVerilogPropertyUntilKind::StrongUntil
                || *until_kind
                    == SystemVerilogPropertyUntilKind::StrongUntilWith;

            Statement success = assertion;
            success.condition = inclusive
                ? *until_left
                : Expression {
                      ExpressionKind::IntegerLiteral,
                      "1",
                      { },
                      directive.span
                  };
            Statement stop_success;
            stop_success.kind = StatementKind::Break;
            stop_success.span = directive.span;

            Statement failure = assertion;
            failure.condition = *until_left;
            Statement stop_failure = stop_success;

            Statement wait;
            wait.kind = StatementKind::WaitOn;
            wait.span = directive.span;
            wait.sensitivities = process.sensitivities;

            Statement left;
            left.kind = StatementKind::If;
            left.condition = *until_left;
            left.span = directive.span;
            left.statements.push_back(std::move(wait));
            left.else_statements.push_back(std::move(failure));
            left.else_statements.push_back(std::move(stop_failure));

            Statement right;
            right.kind = StatementKind::If;
            right.condition = *until_right;
            right.span = directive.span;
            right.statements.push_back(std::move(success));
            right.statements.push_back(std::move(stop_success));
            right.else_statements.push_back(std::move(left));

            Statement loop;
            loop.kind = StatementKind::Loop;
            loop.loop_runtime = true;
            loop.condition = Expression {
                ExpressionKind::IntegerLiteral,
                "1",
                { },
                directive.span
            };
            loop.span = directive.span;
            loop.statements.push_back(std::move(right));

            const auto pending_failure_actions
                = serialized_actions(assertion.else_statements);
            Statement evaluation;
            evaluation.kind = StatementKind::Block;
            evaluation.span = directive.span;
            evaluation.statements.push_back(pending_marker(
                strong ? support::SvaOutcome::failure : support::SvaOutcome::vacuous,
                strong
                    ? pending_failure_actions
                    : std::span<const Statement> { pass_actions }));
            evaluation.statements.push_back(std::move(loop));
            append_evaluation(std::move(evaluation));
        } else if (sequence_antecedent) {
            auto failure_statements = assertion.else_statements;
            if (sequence_maximum_cycle_count) {
                const auto counter_name
                    // A name no user identifier can spell; the loop variable is marked
                    // synthesized so the design hides it.
                    = "@assertion_sequence_counter_" + std::to_string(index);
                const Expression counter {
                    ExpressionKind::Identifier,
                    counter_name,
                    { },
                    directive.span
                };
                const Expression one {
                    ExpressionKind::IntegerLiteral,
                    "1",
                    { },
                    directive.span
                };
                const Expression next {
                    ExpressionKind::Binary,
                    "+",
                    { counter, one },
                    directive.span
                };

                Statement stop;
                stop.kind = StatementKind::Break;
                stop.span = directive.span;

                Statement wait;
                wait.kind = StatementKind::WaitOn;
                wait.span = directive.span;
                wait.sensitivities = process.sensitivities;

                Statement exhausted;
                exhausted.kind = StatementKind::If;
                exhausted.condition = Expression {
                    ExpressionKind::Binary,
                    ">=",
                    { counter, *sequence_maximum_cycle_count },
                    directive.span
                };
                exhausted.span = directive.span;
                exhausted.statements.push_back(assertion);
                exhausted.statements.push_back(stop);
                exhausted.else_statements.push_back(std::move(wait));

                Statement match;
                match.kind = StatementKind::If;
                match.condition = assertion.condition;
                match.span = directive.span;
                match.statements.push_back(assertion);
                match.statements.push_back(stop);
                match.else_statements.push_back(std::move(exhausted));

                Statement loop;
                loop.kind = StatementKind::Loop;
                loop.loop_runtime = true;
                loop.loop_variable_declared = true;
                loop.loop_variable_synthesized = true;
                loop.loop_variable = counter_name;
                loop.target = counter;
                loop.loop_initial = *sequence_cycle_count;
                loop.condition = Expression {
                    ExpressionKind::Binary,
                    "<=",
                    { counter, *sequence_maximum_cycle_count },
                    directive.span
                };
                loop.loop_update_target = counter;
                loop.value = next;
                loop.span = directive.span;
                loop.statements.push_back(std::move(match));

                Statement initial_wait;
                initial_wait.kind = StatementKind::WaitOn;
                initial_wait.span = directive.span;
                initial_wait.sensitivities = process.sensitivities;
                initial_wait.procedural_assignment_repeat = true;
                initial_wait.loop_limit = *sequence_cycle_count;

                Statement evaluation;
                evaluation.kind = StatementKind::Block;
                evaluation.span = directive.span;
                evaluation.statements.push_back(std::move(initial_wait));
                evaluation.statements.push_back(std::move(loop));

                const auto pending_failure_actions
                    = serialized_actions(failure_statements);
                Statement attempt;
                attempt.kind = StatementKind::Fork;
                attempt.span = directive.span;
                attempt.fork_join_kind = ForkJoinKind::None;
                attempt.statements.push_back(pending_marker(
                    sequence_strong && !*sequence_strong
                        ? support::SvaOutcome::vacuous
                        : support::SvaOutcome::failure,
                    sequence_strong && !*sequence_strong
                        ? std::span<const Statement> { pass_actions }
                        : pending_failure_actions));
                attempt.statements.push_back(std::move(evaluation));

                Statement first;
                first.kind = StatementKind::Assert;
                first.condition = std::move(*sequence_antecedent);
                first.span = directive.span;
                first.assertion_has_pass_action = true;
                first.statements.push_back(std::move(attempt));
                first.assertion_has_failure_action = true;
                first.else_statements = std::move(failure_statements);
                append_evaluation(std::move(first));
            } else {
                Statement wait;
                wait.kind = StatementKind::WaitOn;
                wait.span = directive.span;
                wait.sensitivities = process.sensitivities;
                wait.procedural_assignment_repeat = true;
                wait.loop_limit = std::move(*sequence_cycle_count);
                wait.statements.push_back(std::move(assertion));

                Statement attempt;
                attempt.kind = StatementKind::Fork;
                attempt.span = directive.span;
                attempt.fork_join_kind = ForkJoinKind::None;
                if (sequence_strong) {
                    const auto pending_failure_actions
                        = serialized_actions(failure_statements);
                    attempt.statements.push_back(pending_marker(
                        *sequence_strong ? support::SvaOutcome::failure : support::SvaOutcome::vacuous,
                        *sequence_strong
                            ? pending_failure_actions
                            : std::span<const Statement> { pass_actions }));
                }
                attempt.statements.push_back(std::move(wait));

                Statement first;
                first.kind = StatementKind::Assert;
                first.condition = std::move(*sequence_antecedent);
                first.span = directive.span;
                first.assertion_has_pass_action = true;
                first.statements.push_back(std::move(attempt));
                first.assertion_has_failure_action = true;
                first.else_statements = std::move(failure_statements);
                append_evaluation(std::move(first));
            }
        } else if (implication_antecedent) {
            Statement implication;
            implication.kind = StatementKind::If;
            implication.condition = std::move(*implication_antecedent);
            implication.span = directive.span;
            if (implication_cycle_count
                || (implication_kind
                    && *implication_kind
                        == SystemVerilogPropertyImplicationKind::Nonoverlapped)) {
                Statement wait;
                wait.kind = StatementKind::WaitOn;
                wait.span = directive.span;
                wait.sensitivities = process.sensitivities;
                if (implication_cycle_count) {
                    wait.procedural_assignment_repeat = true;
                    wait.loop_limit = std::move(*implication_cycle_count);
                }
                const auto pending_failure_actions
                    = serialized_actions(assertion.else_statements);
                auto pending = implication_nexttime
                    ? std::optional<Statement> { pending_marker(
                          implication_strong_nexttime ? support::SvaOutcome::failure : support::SvaOutcome::vacuous,
                          implication_strong_nexttime
                              ? pending_failure_actions
                              : std::span<const Statement> { pass_actions }) }
                    : std::nullopt;
                wait.statements.push_back(std::move(assertion));

                Statement attempt;
                attempt.kind = StatementKind::Fork;
                attempt.span = directive.span;
                attempt.fork_join_kind = ForkJoinKind::None;
                if (pending) {
                    attempt.statements.push_back(std::move(*pending));
                }
                attempt.statements.push_back(std::move(wait));
                implication.statements.push_back(std::move(attempt));
            } else {
                implication.statements.push_back(std::move(assertion));
            }
            implication.else_statements.push_back(coverage_marker(support::SvaOutcome::vacuous));
            append_actions(implication.else_statements, pass_actions,
                semantic::sva::control_vacuous);
            append_evaluation(std::move(implication));
        } else {
            append_evaluation(std::move(assertion));
        }
        if (clock_guard) {
            Statement guarded;
            guarded.kind = StatementKind::If;
            guarded.condition = std::move(*clock_guard);
            guarded.span = directive.span;
            guarded.statements = std::move(process.statements);
            process.statements.clear();
            process.statements.push_back(std::move(guarded));
        }
        process.statements.insert(
            process.statements.begin(), coverage_marker(support::SvaOutcome::registration));
        unit.processes.push_back(std::move(process));
    }
    resolve_procedural_sva_endpoints(unit);
    materialize_sva_endpoints(unit);
    sva_endpoints_ = std::move(saved_endpoints);
    sva_endpoint_destinations_ = std::move(saved_destinations);
}

} // namespace fsim::frontend
