// SPDX-License-Identifier: Apache-2.0
//
// Functional coverage and the coverage system functions in executable code
// (IEEE 1800-2023 clause 19, 20.14): the calls that read coverage, and the
// statements that sample, control and set options.
#include "lowerer_internal.hpp"

#include "fsim/frontend/coverage_resolution.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/support/coverage_option.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fsim::elaboration {

namespace {

    // The access to the option (19.7, 19.7.1) two literals of the frontend
    // number, of the item and instance or type `identity` names; an object of
    // a class's covergroup has a handle and no identity.
    [[nodiscard]] std::optional<CoverageOption> coverage_option(
        const std::optional<std::int64_t> item,
        const std::optional<std::int64_t> option, std::string identity,
        const bool type_scope, const bool of_object)
    {
        if (!item || !option || identity.empty() != of_object || *item < 0
            || *item > std::numeric_limits<std::uint32_t>::max() || *option < 0
            || *option > static_cast<std::int64_t>(support::last_coverage_option)) {
            return std::nullopt;
        }
        CoverageOption result;
        result.option = static_cast<support::CoverageOption>(*option);
        result.item = static_cast<std::uint32_t>(*item);
        result.identity = std::move(identity);
        result.type_scope = type_scope;
        return result;
    }

} // namespace

std::optional<CoverageOption> Lowerer::hir_coverage_option_read(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->systemverilog == nullptr
        || expression->systemverilog->kind != semantic::sv::ExpressionKind::call) {
        return std::nullopt;
    }
    const auto& source = *expression->systemverilog;
    const bool type_scope
        = source.marker == support::ExpressionMarker::sv_coverage_type_option;
    const auto& operands = source.operands;
    if ((!type_scope
            && source.marker != support::ExpressionMarker::sv_coverage_option)
        || (operands.size() != 2U && operands.size() != 3U)) {
        return std::nullopt;
    }
    auto result = coverage_option(hir_constant_integer(operands[0]),
        hir_constant_integer(operands[1]),
        hir_covergroup_instance_identity(
            source.marker_argument, source.marker_covergroup_variable),
        type_scope, operands.size() == 3U);
    if (result) {
        result->class_specialization = class_specializations()
            .parameterized_identity(hir_running_class_specialization());
    }
    return result;
}

bool Lowerer::is_hir_systemverilog_coverage_call(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->systemverilog == nullptr
        || expression->systemverilog->kind
            != semantic::sv::ExpressionKind::call) {
        return false;
    }
    using Routine = support::SystemTf;
    const auto routine = expression->systemverilog->system_tf;
    if (expression->systemverilog->marker
            == support::ExpressionMarker::sv_coverage_option
        || expression->systemverilog->marker
            == support::ExpressionMarker::sv_coverage_type_option) {
        const auto read = hir_coverage_option_read(expression_id);
        return read && !support::coverage_option_string(read->option);
    }
    return routine == Routine::get_coverage
        || frontend::is_coverage_call(expression->systemverilog->marker)
        || routine == Routine::coverage_control
        || routine == Routine::coverage_get
        || routine == Routine::coverage_get_max
        || routine == Routine::coverage_merge
        || routine == Routine::coverage_save;
}

std::optional<RegisterId> Lowerer::lower_hir_systemverilog_coverage_call(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->systemverilog == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->systemverilog;
    const auto span = hir_source_span(source.source);
    const auto result = [&](const RegisterId destination) {
        return expected_width != 0U && expected_width != 32U
            ? resize_register(destination, expected_width, true)
            : destination;
    };
    const auto invalid = [&](const std::string_view code,
                             const std::string& message) {
        report(std::string { code }, message, span);
        const auto destination = load_constant(
            unsigned_value(0U, 32U), frontend::ValueDomain::Integer);
        return result(destination);
    };
    const auto class_specialization = class_specializations()
        .parameterized_identity(hir_running_class_specialization());
    // An integral covergroup instance or type option (IEEE 1800-2023 19.7,
    // 19.7.1, 19.10): an `int`, or a `bit` as the low bit of the int the
    // host returns.
    if (source.marker == support::ExpressionMarker::sv_coverage_option
        || source.marker == support::ExpressionMarker::sv_coverage_type_option) {
        const auto read = hir_coverage_option_read(expression_id);
        if (!read || support::coverage_option_string(read->option)) {
            return std::nullopt;
        }
        const auto object = source.operands.size() == 3U
            ? lower_hir_expression(source.operands[2], 64U)
            : std::optional { RegisterId { } };
        if (!object) {
            return std::nullopt;
        }
        const auto value = allocate_register(32U, frontend::ValueDomain::Integer);
        auto operation = *read;
        operation.value = value;
        operation.object = *object;
        process_.operations.emplace_back(std::move(operation));
        const bool bit = support::coverage_option_bit(read->option);
        const auto typed = bit ? resize_register(value, 1U, false) : value;
        return expected_width != 0U && expected_width != register_width(typed)
            ? resize_register(typed, expected_width, !bit)
            : typed;
    }
    const auto named = std::ranges::any_of(
        source.argument_names,
        [](const std::string& name) { return !name.empty(); });
    // `v.get_inst_coverage()` and `v.get_coverage()` of a covergroup
    // variable or of one of its coverpoints or crosses (IEEE 1800-2023
    // 19.8, 19.9), bound to their instance or type, and item, by the
    // frontend: the first operand is the item, a second the handle of a class
    // covergroup's object. `new` of one (19.4) has no operand.
    if (source.marker == support::ExpressionMarker::sv_coverage_new) {
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CoverageQuery { destination,
            CoverageQueryKind::covergroup_new, source.marker_argument, 0U,
            RegisterId { }, class_specialization });
        return destination;
    }
    if (frontend::is_coverage_query(source.marker)) {
        const bool object = source.operands.size() == 2U
            && source.marker_argument.empty();
        const auto item = source.operands.size() == 1U || object
            ? hir_constant_integer(source.operands.front())
            : std::nullopt;
        if (language_ != frontend::Language::SystemVerilog2017
            || named || !item || *item < 0
            || *item > std::numeric_limits<std::uint32_t>::max()) {
            return invalid(
                "FSIM-ELAB-SVCOV-001",
                "a covergroup coverage method requires SystemVerilog and "
                "no arguments");
        }
        const bool instance = source.marker
            == support::ExpressionMarker::sv_coverage_query_instance;
        std::optional<RegisterId> handle;
        if (object) {
            handle = lower_hir_expression(source.operands[1], 64U);
            if (!handle) {
                return std::nullopt;
            }
        }
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CoverageQuery {
            destination,
            object         ? CoverageQueryKind::covergroup_object
                : instance ? CoverageQueryKind::covergroup_instance
                     : CoverageQueryKind::covergroup_type,
            instance ? hir_covergroup_instance_identity(source.marker_argument,
                           source.marker_covergroup_variable)
                     : source.marker_argument,
            static_cast<std::uint32_t>(*item),
            handle.value_or(RegisterId { }),
            instance ? std::string { } : class_specialization,
        });
        return expected_width != 0U && expected_width != 64U
            ? resize_register(destination, expected_width, false)
            : destination;
    }
    if (source.system_tf == support::SystemTf::get_coverage) {
        if (language_ != frontend::Language::SystemVerilog2017
            || named || !source.operands.empty()) {
            return invalid(
                "FSIM-ELAB-SVCOV-001",
                source.text + " requires SystemVerilog and no arguments");
        }
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CoverageQuery {
            destination, CoverageQueryKind::overall_type });
        return expected_width != 0U && expected_width != 64U
            ? resize_register(destination, expected_width, false)
            : destination;
    }
    const auto lower_integer = [&](const semantic::ExpressionId operand)
        -> std::optional<RegisterId> {
        auto lowered = lower_hir_expression(operand, 32U);
        if (lowered && register_width(*lowered) != 32U) {
            lowered = resize_register(
                *lowered, 32U, hir_expression_signed(operand));
        }
        return lowered;
    };
    const auto lower_selector = [&](const semantic::ExpressionId operand)
        -> std::pair<std::optional<StringRegisterId>, bool> {
        if (hir_expression_is_string(operand, hir_process_scope_)) {
            return { lower_hir_string_expression(operand), false };
        }
        const auto selector = specialized_hir_unit_->find_expression(
            operand);
        if (!selector || selector->systemverilog == nullptr
            || selector->systemverilog->kind
                != semantic::sv::ExpressionKind::name
            || selector->systemverilog->text.empty()) {
            return { std::nullopt, true };
        }
        const auto destination = allocate_string_register();
        process_.operations.emplace_back(LoadStringConstant {
            destination, selector->systemverilog->text });
        return { destination, true };
    };
    if (source.system_tf == support::SystemTf::coverage_control) {
        if (language_ != frontend::Language::SystemVerilog2017
            || named || source.operands.size() != 4U) {
            return invalid(
                "FSIM-COV-038",
                "$coverage_control requires SystemVerilog and positional "
                "control, coverage type, scope, and module or instance "
                "selector arguments");
        }
        const auto command = lower_integer(source.operands[0]);
        const auto coverage_type = lower_integer(source.operands[1]);
        const auto scope = lower_integer(source.operands[2]);
        const auto [selector, selector_is_instance]
            = lower_selector(source.operands[3]);
        if (!command || !coverage_type || !scope || !selector) {
            return invalid(
                "FSIM-COV-038",
                "$coverage_control selector must be a string-valued module "
                "name or hierarchical instance name");
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(CoverageControl {
            destination,
            *command,
            *coverage_type,
            *scope,
            *selector,
            hierarchy_,
            selector_is_instance,
        });
        return result(destination);
    }

    const auto file_call = source.system_tf == support::SystemTf::coverage_merge
        || source.system_tf == support::SystemTf::coverage_save;
    if (language_ != frontend::Language::SystemVerilog2017
        || named
        || source.operands.size() != (file_call ? 2U : 3U)
        || (file_call
            && !hir_expression_is_string(
                source.operands[1], hir_process_scope_))) {
        return invalid(
            "FSIM-COV-039",
            source.text
                + (file_call
                        ? " requires SystemVerilog, a positional integer "
                          "coverage type, and a positional string filename"
                        : " requires SystemVerilog and positional coverage "
                          "type, scope, and module or instance selector "
                          "arguments"));
    }
    const auto coverage_type = lower_integer(source.operands[0]);
    if (!coverage_type) {
        return std::nullopt;
    }
    std::optional<RegisterId> scope;
    std::optional<StringRegisterId> selector;
    std::optional<StringRegisterId> filename;
    bool selector_is_instance { };
    if (file_call) {
        filename = lower_hir_string_expression(source.operands[1]);
        if (!filename) {
            return std::nullopt;
        }
    } else {
        scope = lower_integer(source.operands[1]);
        auto selected = lower_selector(source.operands[2]);
        selector = selected.first;
        selector_is_instance = selected.second;
        if (!scope || !selector) {
            return invalid(
                "FSIM-COV-039",
                source.text
                    + " selector must be a string-valued module name or "
                      "hierarchical instance name");
        }
    }
    const auto kind = source.system_tf == support::SystemTf::coverage_get
        ? SystemVerilogCoverageAccessKind::get
        : source.system_tf == support::SystemTf::coverage_get_max
        ? SystemVerilogCoverageAccessKind::get_max
        : source.system_tf == support::SystemTf::coverage_merge
        ? SystemVerilogCoverageAccessKind::merge
        : SystemVerilogCoverageAccessKind::save;
    const auto destination = allocate_register(
        32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(CoverageAccess {
        destination,
        kind,
        *coverage_type,
        scope,
        selector,
        file_call ? std::string { } : hierarchy_,
        selector_is_instance,
        filename,
    });
    return result(destination);
}

bool Lowerer::lower_hir_coverage_task(const semantic::sv::Statement& input)
{
    // A covergroup instance option assignment (IEEE 1800-2023
    // 19.7) or type option assignment (19.7.1): an `int` or `bit`
    // option takes the value as an int, name and comment a string.
    // A nonblocking one sets the option in the NBA region (10.4.2).
    if (input.task_marker
            == support::ExpressionMarker::sv_coverage_option_assign
        || input.task_marker
            == support::ExpressionMarker::
                sv_coverage_type_option_assign) {
        const bool type_scope = input.task_marker
            == support::ExpressionMarker::sv_coverage_type_option_assign;
        const bool nonblocking = input.assignment_kind
            == semantic::sv::AssignmentKind::nonblocking;
        const auto& arguments = input.task_arguments;
        // A fourth argument is the handle of an object of a class's
        // covergroup.
        const bool of_object = arguments.size() == 4U;
        if ((arguments.size() != 3U && !of_object)
            || !std::ranges::all_of(arguments,
                [](const semantic::sv::TaskAssociation& argument) {
                    return argument.actual.has_value();
                })) {
            return false;
        }
        const auto item = hir_constant_integer(*arguments[0].actual);
        const auto option = hir_constant_integer(*arguments[1].actual);
        auto operation = coverage_option(item, option,
            hir_covergroup_instance_identity(input.task_marker_argument,
                input.task_covergroup_variable),
            type_scope, of_object);
        if (!operation) {
            return false;
        }
        const auto object = of_object
            ? lower_hir_expression(*arguments[3].actual, 64U)
            : std::optional { RegisterId { } };
        if (!object) {
            return false;
        }
        operation->write = true;
        operation->nonblocking = nonblocking;
        operation->object = *object;
        operation->class_specialization = class_specializations()
            .parameterized_identity(hir_running_class_specialization());
        const auto value_id = *arguments[2].actual;
        if (support::coverage_option_string(operation->option)) {
            const auto text = lower_hir_text_value(value_id);
            if (!text) {
                return false;
            }
            operation->text = *text;
        } else {
            auto assigned = lower_hir_expression(value_id, 32U);
            if (!assigned) {
                return false;
            }
            if (register_width(*assigned) != 32U) {
                assigned = resize_register(
                    *assigned, 32U, hir_expression_signed(value_id));
            }
            operation->value = *assigned;
        }
        process_.operations.emplace_back(std::move(*operation));
        return true;
    }
    if (input.task_marker
            == support::ExpressionMarker::sv_coverage_control_start
        || input.task_marker
            == support::ExpressionMarker::sv_coverage_control_stop) {
        // The argument, of a class covergroup only, is the object's
        // handle.
        const auto& arguments = input.task_arguments;
        if (arguments.size() > 1U
            || arguments.empty() == input.task_marker_argument.empty()) {
            return false;
        }
        std::vector<HostRequestArgument> object;
        if (!arguments.empty()) {
            const auto handle = arguments.front().actual
                ? lower_hir_expression(*arguments.front().actual, 64U)
                : std::nullopt;
            if (!handle) {
                return false;
            }
            object.push_back({ 0U, resize_register(*handle, 32U, false) });
        }
        const auto start = input.task_marker
            == support::ExpressionMarker::sv_coverage_control_start;
        process_.operations.emplace_back(HostRequest {
            CoverageControlRequest { start,
                hir_covergroup_instance_identity(
                    input.task_marker_argument,
                    input.task_covergroup_variable) },
            std::move(object),
            false,
        });
        return true;
    }
    if (input.task_marker
            == support::ExpressionMarker::sv_coverage_sample_procedural
        || input.task_marker
            == support::ExpressionMarker::sv_coverage_sample_explicit
        || input.task_marker
            == support::ExpressionMarker::sv_coverage_sample_event) {
        const auto trigger = input.task_marker
                == support::ExpressionMarker::sv_coverage_sample_procedural
            ? CoverageSampleTrigger::procedural
            : input.task_marker
                == support::ExpressionMarker::sv_coverage_sample_event
            ? CoverageSampleTrigger::event
            : CoverageSampleTrigger::explicit_sample;
        std::vector<RegisterId> actuals;
        std::vector<std::uint32_t> widths;
        std::vector<std::uint8_t> signed_actuals;
        std::vector<frontend::SystemVerilogScalarKind>
            scalar_kinds;
        // An enumeration actual's named values: its coverpoint's
        // automatic bins (IEEE 1800-2023 19.5.3).
        std::vector<std::vector<std::uint64_t>> enum_values;
        bool any_enumeration { };
        actuals.reserve(input.task_arguments.size());
        widths.reserve(input.task_arguments.size());
        signed_actuals.reserve(input.task_arguments.size());
        scalar_kinds.reserve(input.task_arguments.size());
        for (const auto& argument : input.task_arguments) {
            if (!argument.actual) {
                return false;
            }
            const auto width = hir_expression_width(
                *argument.actual, hir_process_scope_);
            if (!width || *width == 0U
                || *width
                    > std::numeric_limits<std::uint32_t>::max()) {
                report(
                    "FSIM-ELAB-SVTASK-014",
                    "covergroup sample actual requires a positive "
                    "packed width",
                    hir_source_span(argument.source));
                return true;
            }
            const auto actual = lower_hir_expression(
                *argument.actual, *width);
            if (!actual) {
                return false;
            }
            actuals.push_back(*actual);
            widths.push_back(static_cast<std::uint32_t>(*width));
            signed_actuals.push_back(
                hir_expression_signed(*argument.actual) ? 1U : 0U);
            scalar_kinds.push_back(
                hir_systemverilog_scalar_kind(*argument.actual));
            auto& named = enum_values.emplace_back();
            if (const auto type
                = hir_systemverilog_value_type(*argument.actual)) {
                const auto profile
                    = hir_systemverilog_enumeration_type_profile(
                        { }, *type, hir_process_scope_);
                if (profile && profile->width == *width
                    && profile->width <= 64U) {
                    named = profile->values;
                    any_enumeration = true;
                }
            }
        }
        if (!any_enumeration) {
            enum_values.clear();
        }
        process_.operations.emplace_back(CoverageSample {
            hir_covergroup_instance_identity(input.task_marker_argument,
                input.task_covergroup_variable),
            std::move(actuals),
            std::move(widths),
            std::move(signed_actuals),
            std::move(scalar_kinds),
            trigger,
            std::move(enum_values),
        });
        return true;
    }
    return false;
}

} // namespace fsim::elaboration
