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
    resolve_assertion_declaration_references(unit);
    publish_assertion_trees(unit, unit.systemverilog_assertion_declarations,
        unit.systemverilog_concurrent_assertions);
    check_recursive_properties(unit);

    for (std::size_t index = 0;
        index < unit.systemverilog_concurrent_assertions.size();
        ++index) {
        if (resolve_sva_directive(unit, index)) {
            continue;
        }
        const auto& directive = unit.systemverilog_concurrent_assertions[index];
        // The monitor gave the reason it refused the directive.
        Token anchor;
        anchor.kind = TokenKind::Identifier;
        anchor.text = "assert";
        anchor.span = directive.span;
        if (!directive.property_tokens.empty()) {
            anchor = directive.property_tokens.front();
        }
        // A form the standard makes illegal (IEEE 1800-2023 16.10, 16.12,
        // 16.12.14).
        if (sva_reject_illegal_) {
            error(anchor, "FSIM-SV-SEM-474",
                "the concurrent property is illegal: " + sva_reject_reason_);
            continue;
        }
        const bool procedural = !directive.procedural_enable.empty();
        // The two errors IEEE 1800-2023 16.14.6 names: no clock can be
        // inferred from the procedure and the scope has no default
        // clocking, and an automatic variable in a clocking event.
        if (procedural && sva_reject_reason_ == "no clocking event"
            && !directive.procedural_clock_failure.empty()) {
            error(anchor, "FSIM-SV-SEM-470",
                "the procedural concurrent assertion has no clocking "
                "event: no clock is inferred from its procedure ("
                    + directive.procedural_clock_failure
                    + ") and there is no default clocking");
            continue;
        }
        if (procedural && sva_reject_reason_.starts_with("automatic variable ")) {
            error(anchor, "FSIM-SV-SEM-471",
                "the clocking event of a procedural concurrent assertion "
                "uses " + sva_reject_reason_.substr(
                    std::string_view { "automatic variable " }.size()));
            continue;
        }
        // One that no clock reaches is illegal (16.16: no clock can be
        // inferred without a default clocking).
        if (sva_reject_reason_ == "no clocking event") {
            error(anchor, "FSIM-SV-SEM-472",
                "the concurrent assertion has no clocking event: its "
                "property infers no clock and there is no default clocking");
            continue;
        }
        error(anchor, "FSIM-SV-SEM-200",
            "the concurrent assertion cannot be evaluated: "
                + sva_reject_reason_);
    }
    resolve_procedural_sva_endpoints(unit);
    materialize_sva_endpoints(unit);
    sva_endpoints_ = std::move(saved_endpoints);
    sva_endpoint_destinations_ = std::move(saved_destinations);
}

} // namespace fsim::frontend
