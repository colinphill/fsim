// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_sv_constant_expression.hpp"

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/support/stack_growth.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <unordered_set>

namespace fsim::elaboration {

using ExpressionKind = semantic::sv::ExpressionKind;

bool hir_systemverilog_constant_expression(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression)
{
    std::unordered_set<std::uint32_t> active;
    const auto is_constant = [&](const auto& self,
                                 const semantic::ExpressionId id,
                                 const std::size_t depth) -> bool {
        if (depth
                > specialization.design().systemverilog_hir.expressions().size()
            || !active.insert(id.value()).second) {
            return false;
        }
        const auto view = specialization.find_expression(id);
        bool result { };
        if (view && view->systemverilog != nullptr) {
            const auto& source = *view->systemverilog;
            const auto operands_are_constant = [&] {
                return std::ranges::all_of(source.operands,
                    [&](const semantic::ExpressionId operand) {
                        return support::with_stack([&] { return self(self, operand, depth + 1U); });
                    });
            };
            const auto call_arguments_are_constant = [&] {
                return std::ranges::all_of(source.call_arguments,
                    [&](const semantic::sv::CallAssociation& argument) {
                        return argument.actual
                            && support::with_stack([&] { return self(self, *argument.actual, depth + 1U); });
                    });
            };
            switch (source.kind) {
            case ExpressionKind::integer_literal:
                result = !source.decimal_literal
                    || source.decimal_literal->kind
                        != semantic::sv::DecimalLiteralKind::real;
                break;
            case ExpressionKind::boolean_literal:
            case ExpressionKind::logic_literal:
                result = true;
                break;
            case ExpressionKind::name:
                // A genvar of an enclosing loop generate is a constant of
                // the occurrence being elaborated (IEEE 1800-2017 27.4).
                result = (source.referenced_name
                             && source.referenced_name->selected
                             && specialization.design()
                                 .systemverilog_constant_declaration(
                                     *source.referenced_name->selected))
                    || std::ranges::any_of(
                        specialization.specialization().hierarchy_identities,
                        [&](const semantic::SpecializedHirNamedIdentity&
                                identity) {
                            return identity.name == source.text;
                        });
                break;
            case ExpressionKind::unary:
            case ExpressionKind::binary:
            case ExpressionKind::index:
            case ExpressionKind::slice:
            case ExpressionKind::concatenation:
            case ExpressionKind::replication:
                result = !source.operands.empty()
                    && operands_are_constant();
                break;
            // A class's parameter or local parameter (8.25.1).
            case ExpressionKind::class_static_property: {
                const auto identity = !source.class_member_identity.empty()
                    ? std::string_view { source.class_member_identity }
                    : source.marker
                        == support::ExpressionMarker::sv_static_property
                    ? std::string_view { source.marker_argument }
                    : std::string_view { };
                // The member's identifier and its class (gate BE R5).
                const std::string_view member { source.marker_member };
                const auto constant = specialization.design()
                    .systemverilog_class_constant(identity, member);
                const bool owner_holds = constant.formal != nullptr
                    || (constant.property != nullptr
                        && constant.property->parameter);
                result = result || owner_holds;
                break;
            }
            case ExpressionKind::call: {
                const auto call_arguments_are_valid
                    = operands_are_constant()
                    && call_arguments_are_constant();
                const bool sized_type_cast
                    = source.marker == support::ExpressionMarker::sv_cast
                    && source.operands.size() == 1U;
                const bool expression_size_cast
                    = semantic::sv::is_expression_size_cast(source);
                const bool conditional = semantic::sv::is_conditional(source);
                const bool constant_query
                    = source.system_tf == support::SystemTf::bits
                    || source.system_tf == support::SystemTf::left
                    || source.system_tf == support::SystemTf::right
                    || source.system_tf == support::SystemTf::low
                    || source.system_tf == support::SystemTf::high
                    || source.system_tf == support::SystemTf::size
                    || source.system_tf == support::SystemTf::increment
                    || source.system_tf == support::SystemTf::dimensions
                    || source.system_tf == support::SystemTf::unpacked_dimensions;
                const bool constant_function
                    = source.referenced_name
                    && source.referenced_name->selected
                    && [&] {
                           const auto declaration
                               = specialization.find_declaration(
                                   *source.referenced_name->selected);
                           return declaration
                               && declaration->systemverilog != nullptr
                               && declaration->systemverilog->callable
                               && declaration->systemverilog->callable
                                      ->function;
                       }();
                result = constant_query
                    || ((sized_type_cast || expression_size_cast
                            || conditional || source.system_tf == support::SystemTf::clog2
                            || source.system_tf == support::SystemTf::isunknown
                            || source.system_tf == support::SystemTf::isunbounded
                            || is_membership(source)
                            || constant_function)
                        && call_arguments_are_valid);
                break;
            }
            default:
                break;
            }
        }
        active.erase(id.value());
        return result;
    };
    return is_constant(is_constant, expression, 0U);
}

} // namespace fsim::elaboration
