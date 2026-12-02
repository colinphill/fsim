// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_builder_internal.hpp"

#include <cctype>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>

namespace fsim::elaboration {

bool HierarchyBuilder::materialize_compiled_systemverilog_string_declaration(
    const semantic::sv::Declaration& declaration,
    const semantic::SpecializedHirUnit& working_specialization,
    const std::string& materialized_path,
    StringMap& string_objects,
    ReadOnlyStringSet& read_only_strings,
    const frontend::PortDirection direction,
    const frontend::SourceSpan& declaration_span,
    const bool procedural_initializer,
    const std::optional<DeclarationStorageKey> storage,
    const std::optional<OccurrenceId> owner)
{
    // The declaration's storage in its occurrence (Block H2).
    // The scope binds it by its declaration too (gate BE H6).
    const auto record = [&](const runtime::simir::StringObjectId object) {
        string_objects.assign_storage(
            systemverilog_object_key(declaration.id), object);
        if (storage) {
            design_.declaration_strings_.insert_or_assign(*storage, object);
        }
    };
    const auto full_name = materialized_path + "." + declaration.name;
    // A port is another name for the object its association bound
    // (23.3.3); any other declaration is an object of its own, which hides
    // one of an enclosing scope (27.3).
    // By the declaration the port association bound (gate BE H6).
    if (const auto alias
        = declaration.form == semantic::sv::DeclarationForm::port
            ? bound_systemverilog_object(string_objects, declaration.id,
                  declaration.name, "string port alias")
            : std::nullopt;
        alias) {
        if (static_cast<std::size_t>(*alias)
            >= design_.string_objects_.size()) {
            report(
                "FSIM-ELAB-HIR-001",
                "compiled string port association for '" + full_name
                    + "' has an invalid object",
                declaration_span);
            return false;
        }
        string_objects.insert_or_assign(full_name, *alias);
        design_.string_by_name_.insert_or_assign(full_name, *alias);
        ElaboratedDesign::record_alias_owner(
            design_.alias_owners_, full_name, owner); // gate BE H5
        record(*alias);
        if (design_.roots_.size() == 1U
            && materialized_path == active_root_) {
            note_root_relative_name(
                design_.string_by_name_, declaration.name, *alias);
        }
        // The connected object keeps its own record; the port is another
        // name for it.
        if (direction == frontend::PortDirection::Input) {
            read_only_strings.insert(*alias);
        }
        return true;
    }

    std::string initial_value;
    if (declaration.initializer) {
        std::unordered_set<std::uint32_t> visiting;
        const auto evaluate_string = [&](const auto& self,
                                         const semantic::ExpressionId expression_id)
            -> std::optional<std::string> {
            if (!visiting.insert(expression_id.value()).second) {
                return std::nullopt;
            }
            const auto erase = [&] {
                visiting.erase(expression_id.value());
            };
            const auto expression
                = working_specialization.find_expression(expression_id);
            if (!expression || expression->systemverilog == nullptr) {
                erase();
                return std::nullopt;
            }
            const auto& source = *expression->systemverilog;
            if (source.kind
                    == semantic::sv::ExpressionKind::string_literal
                && source.decoded_string) {
                auto result = *source.decoded_string;
                erase();
                return result;
            }
            if (source.kind
                == semantic::sv::ExpressionKind::concatenation) {
                std::string result;
                for (const auto operand : source.operands) {
                    const auto part = self(self, operand);
                    if (!part) {
                        erase();
                        return std::nullopt;
                    }
                    result += *part;
                }
                erase();
                return result;
            }
            // Constant string methods (IEEE 1800-2017 6.16): toupper,
            // tolower, and substr of a constant receiver.
            if (source.kind == semantic::sv::ExpressionKind::call
                && !source.operands.empty()
                && (source.builtin_method == support::BuiltinMethod::toupper
                    || source.builtin_method == support::BuiltinMethod::tolower
                    || source.builtin_method
                        == support::BuiltinMethod::substr)) {
                auto receiver = self(self, source.operands.front());
                if (!receiver) {
                    erase();
                    return std::nullopt;
                }
                if (source.builtin_method == support::BuiltinMethod::substr) {
                    const auto first = source.operands.size() == 3U
                        ? working_specialization.evaluate_integral_expression(
                              source.operands[1])
                        : std::nullopt;
                    const auto last = source.operands.size() == 3U
                        ? working_specialization.evaluate_integral_expression(
                              source.operands[2])
                        : std::nullopt;
                    erase();
                    if (!first || !last) {
                        return std::nullopt;
                    }
                    // An out-of-range selection is the empty string.
                    if (*first < 0 || *last < *first
                        || static_cast<std::size_t>(*last)
                            >= receiver->size()) {
                        return std::string { };
                    }
                    return receiver->substr(
                        static_cast<std::size_t>(*first),
                        static_cast<std::size_t>(*last - *first + 1));
                }
                for (auto& character : *receiver) {
                    const auto byte = static_cast<unsigned char>(character);
                    character = static_cast<char>(source.builtin_method
                            == support::BuiltinMethod::toupper
                            ? std::toupper(byte)
                            : std::tolower(byte));
                }
                erase();
                return receiver;
            }
            if (source.kind == semantic::sv::ExpressionKind::name
                && source.referenced_name
                && source.referenced_name->selected
                && source.referenced_name->selected->valid()) {
                const auto selected = working_specialization.find_declaration(
                    *source.referenced_name->selected);
                const auto result = selected
                        && selected->systemverilog != nullptr
                        && selected->systemverilog->initializer
                    ? self(self, *selected->systemverilog->initializer)
                    : std::nullopt;
                erase();
                return result;
            }
            // A function call the constant evaluator can run, such as a
            // string-returning function of constant arguments.
            auto result = working_specialization.evaluate_string_expression(
                expression_id);
            erase();
            return result;
        };
        const auto evaluated = package_object_initializer_forced_
            ? std::optional<std::string> { }
            : evaluate_string(evaluate_string, *declaration.initializer);
        // A runtime initializer (`$sformatf("%m")`) runs as the
        // declaration's time-zero initializer process (IEEE 1800-2023 6.8).
        if (!evaluated && !procedural_initializer) {
            report(
                "FSIM-ELAB-HIR-001",
                "compiled string declaration '" + declaration.name
                    + "' has a non-static initializer",
                declaration_span);
            return false;
        }
        if (!evaluated && procedural_initializer) {
            package_object_initializer_pending_ = true;
        }
        initial_value = evaluated.value_or(std::string { });
    }
    if (initial_value.size() > maximum_string_bytes) {
        report(
            "FSIM-ELAB-SVSTRING-007",
            "module string initializer exceeds the string length limit",
            declaration_span);
        return false;
    }

    const auto index = design_.string_objects_.size();
    const auto id = static_cast<StringObjectId>(index);
    if (static_cast<std::size_t>(id) != index) {
        throw std::length_error("too many elaborated string objects");
    }
    ElaboratedDesign::record_owner(design_.string_owners_,
        design_.string_object_info_.size(), owner); // gate BE H5
    design_.string_object_info_.push_back(StringObjectInfo {
        id,
        full_name,
        declaration_span,
        declaration.form == semantic::sv::DeclarationForm::port,
        direction,
    });
    design_.string_objects_.push_back(
        StringObject { full_name, std::move(initial_value) });
    // The name hides a declaration of an enclosing scope (27.3), as a
    // signal's does.
    string_objects.insert_or_assign(declaration.name, id);
    string_objects.insert_or_assign(full_name, id);
    design_.string_by_name_.emplace(full_name, id);
    record(id);
    if (design_.roots_.size() == 1U
        && materialized_path == active_root_) {
        note_root_relative_name(
            design_.string_by_name_, declaration.name, id, false);
    }
    if (direction == frontend::PortDirection::Input) {
        read_only_strings.insert(id);
    }
    return true;
}

} // namespace fsim::elaboration
