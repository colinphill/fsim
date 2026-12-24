// SPDX-License-Identifier: Apache-2.0
#include "application_functional_coverage.hpp"

#include "application_internal.hpp"
#include "fsim/frontend/coverage_options.hpp"
#include "fsim/frontend/coverage_percentage.hpp"
#include "fsim/frontend/coverage_sampling.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/semantic/lookup_verify.hpp"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <utility>

namespace fsim::app::application_detail {

class FunctionalCoverage::Loan {
public:
    Loan(FunctionalCoverage& coverage, const std::size_t first,
        const std::size_t last)
        : coverage_ { coverage }
        , first_ { first }
        , last_ { last }
    {
        exchange();
        for (auto index = first_; index < last_; ++index) {
            coverage_.instances_[index].options
                = std::move(coverage_.state_.options[index].options);
        }
    }
    ~Loan()
    {
        exchange();
        for (auto index = first_; index < last_; ++index) {
            auto& options = coverage_.instances_[index].options;
            coverage_.state_.options[index].options = std::move(*options);
            options.reset();
        }
    }
    Loan(const Loan&) = delete;
    Loan& operator=(const Loan&) = delete;

private:
    void exchange() const noexcept
    {
        for (auto index = first_; index < last_; ++index) {
            support::for_each_covergroup_run_state(coverage_.instances_[index],
                coverage_.state_.instances[index],
                [](auto& left, auto& right) { std::swap(left, right); });
        }
    }

    FunctionalCoverage& coverage_;
    std::size_t first_ { };
    std::size_t last_ { };
};

void FunctionalCoverage::prepare()
{
    if (prepared_) {
        return;
    }
    declarations_.clear();
    declaration_indices_.clear();
    instances_.clear();
    instance_types_.clear();
    instance_indices_.clear();
    names_.clear();
    inventory_ = systemverilog_coverage_hir_inventory(hir_);
    for (const auto& reference : state_.declarations) {
        keep_declaration(reference);
    }
    for (const auto& instance : state_.instances) {
        keep_instance(instance);
    }
    if (state_.options.size() != instances_.size()
        || state_.type_options.size() != declarations_.size()) {
        throw std::logic_error {
            "SystemVerilog coverage options do not match the covergroups"
        };
    }
    std::vector<std::pair<std::string_view, std::size_t>> named;
    for (std::size_t index { }; index < instances_.size(); ++index) {
        if (!instances_[index].class_member_template) {
            named.emplace_back(
                names_.emplace_back(instances_[index].runtime_identity), index);
        }
    }
    const auto build = [&] {
        return decltype(instance_indices_) { named.begin(), named.end() };
    };
    instance_indices_ = build();
    semantic::verify_index("application_simulation_impl_core.cpp: coverage maps",
        "sim-coverage-maps", instance_indices_, build,
        [](auto& indices) { indices.try_emplace("\x01corrupt", 0U); });
    templates_ = systemverilog_covergroup_object_templates(
        inventory_, semantics_);
    prepared_ = true;
}

void FunctionalCoverage::keep_instance(
    const semantic::sv::CovergroupInstance& instance)
{
    auto kept = project_systemverilog_covergroup_instance(instance, semantics_);
    support::copy_covergroup_run_state(
        kept, frontend::SystemVerilogCovergroupInstance { });
    const auto type = declaration_indices_.find(instance.declaration_identity);
    if (type == declaration_indices_.end()) {
        throw std::logic_error {
            "SystemVerilog covergroup instance '" + instance.runtime_identity
            + "' names no covergroup"
        };
    }
    instance_types_.push_back(type->second);
    instances_.push_back(std::move(kept));
}

void FunctionalCoverage::keep_declaration(
    const runtime::SystemVerilogCoverageDeclarationReference& reference)
{
    const auto* const definition = find_systemverilog_covergroup_declaration(
        inventory_, reference.definition);
    if (definition == nullptr) {
        throw std::logic_error {
            "SystemVerilog coverage state names no covergroup '"
            + reference.definition + "'"
        };
    }
    auto kept = project_systemverilog_covergroup_declaration(
        *definition, semantics_);
    kept.canonical_identity = reference.canonical_identity;
    declaration_indices_.try_emplace(
        names_.emplace_back(kept.canonical_identity), declarations_.size());
    declarations_.push_back(std::move(kept));
}

std::size_t FunctionalCoverage::type_of(const std::string& covergroup,
    const std::string& class_specialization)
{
    prepare();
    const auto found = declaration_indices_.find(
        systemverilog_covergroup_type_identity(
            covergroup, class_specialization));
    if (found != declaration_indices_.end()) {
        return found->second;
    }
    if (!add_systemverilog_covergroup_type(state_, covergroup,
            class_specialization, inventory_, semantics_)) {
        throw std::runtime_error {
            "SystemVerilog coverage query names no covergroup '" + covergroup
            + "'"
        };
    }
    keep_declaration(state_.declarations.back());
    reports_stale_ = true;
    return declarations_.size() - 1U;
}

std::uint64_t FunctionalCoverage::create(
    const runtime::simir::CoverageQuery& query)
{
    const auto type = type_of(query.identity, query.class_specialization);
    const auto made_from = templates_.find(
        find_systemverilog_covergroup_declaration(inventory_, query.identity));
    if (made_from == templates_.end()) {
        throw std::runtime_error {
            "SystemVerilog covergroup '" + query.identity + "' is unavailable"
        };
    }
    add_systemverilog_covergroup_object(state_, made_from->second,
        state_.declarations[type].canonical_identity);
    keep_instance(state_.instances.back());
    reports_stale_ = true;
    return state_.instances.size();
}

std::size_t FunctionalCoverage::object_index(const std::uint64_t handle)
{
    prepare();
    if (handle == 0U || handle > instances_.size()) {
        throw std::runtime_error {
            "a method is called on a covergroup that 'new' has not "
            "constructed (IEEE 1800-2023 19.4)"
        };
    }
    return static_cast<std::size_t>(handle - 1U);
}

// The position of the instance with this runtime identity; the number of
// instances when there is none.
std::size_t FunctionalCoverage::instance_index(const std::string_view identity)
{
    prepare();
    const auto found = instance_indices_.find(identity);
    return found == instance_indices_.end() ? instances_.size() : found->second;
}

const frontend::SystemVerilogCovergroupDeclaration&
FunctionalCoverage::declaration_with_item(
    const std::size_t index, const std::uint32_t item) const
{
    const auto& declaration = declarations_[index];
    if (item > declaration.coverage_declarations.size()) {
        throw std::runtime_error {
            "SystemVerilog coverage query names no coverage item "
            + std::to_string(item) + " of covergroup '"
            + declaration.canonical_identity + "'"
        };
    }
    return declaration;
}

void FunctionalCoverage::sample(const std::string_view identity,
    std::span<const runtime::PackedLogic4> actuals,
    std::span<const std::uint8_t> signed_actuals,
    std::span<const frontend::SystemVerilogScalarKind> scalar_kinds,
    std::span<const std::vector<std::uint64_t>> enum_values,
    const runtime::simir::CoverageSampleTrigger trigger,
    runtime::SimulationTick, std::uint64_t)
{
    // One instance per occurrence of a module's covergroup variable (19.4),
    // which the compiled design lists once. A class's covergroup object has
    // no identity: its handle is the first actual.
    std::size_t index { };
    if (identity.empty() && !actuals.empty()) {
        index = object_index(actuals.front().low_word().aval);
        actuals = actuals.subspan(1U);
        signed_actuals = signed_actuals.subspan(1U);
        scalar_kinds = scalar_kinds.subspan(1U);
        enum_values = enum_values.subspan(enum_values.empty() ? 0U : 1U);
    } else {
        index = instance_index(identity);
    }
    if (index == instances_.size()) {
        throw std::out_of_range {
            "SystemVerilog covergroup instance '"
            + std::string { identity } + "' is unavailable"
        };
    }
    if (stopped.contains(index)) {
        return;
    }
    const auto& declaration = declarations_[instance_types_[index]];
    const auto procedural = trigger
        == runtime::simir::CoverageSampleTrigger::procedural;
    if (procedural
        && (!declaration.sampling
            || declaration.sampling->kind
                != frontend::SystemVerilogCovergroupSamplingKind::
                    WithFunctionSample)) {
        throw std::invalid_argument {
            "procedural covergroup sampling requires a resolved sample profile"
        };
    }
    // The values of the coverpoints in declaration order, then those
    // of the guards of every item (the frontend's
    // coverage_sample_statement).
    const auto& items = declaration.coverage_declarations;
    const auto is_coverpoint = [](const auto& item) {
        return item.kind
            == frontend::SystemVerilogCoverageDeclarationKind::Coverpoint;
    };
    auto guard_index = static_cast<std::size_t>(
        std::ranges::count_if(items, is_coverpoint));
    std::vector<std::size_t> guard_counts;
    guard_counts.reserve(items.size());
    for (const auto& item : items) {
        guard_counts.push_back(
            frontend::systemverilog_coverage_guards(item).size());
    }
    if (actuals.size() != std::accumulate(guard_counts.begin(),
            guard_counts.end(), guard_index)
        || signed_actuals.size() != actuals.size()
        || scalar_kinds.size() != actuals.size()) {
        throw std::invalid_argument {
            "covergroup sample actuals do not match the resolved "
            "sample profile"
        };
    }
    std::vector<frontend::SystemVerilogCovergroupSampleInput> inputs;
    inputs.reserve(items.size());
    std::size_t coverpoint_index { };
    for (std::size_t item_index = 0U; item_index < items.size();
         ++item_index) {
        std::vector<bool> guards;
        guards.reserve(guard_counts[item_index]);
        for (std::size_t guard = 0U; guard < guard_counts[item_index];
             ++guard) {
            guards.push_back(
                runtime::to_logic4(actuals[guard_index++].get_logic9(0U))
                == runtime::Logic4::one);
        }
        if (!is_coverpoint(items[item_index])) {
            if (!guards.empty())
                inputs.push_back({ item_index, { }, std::move(guards) });
            continue;
        }
        const auto actual_index = coverpoint_index++;
        const auto& value = actuals[actual_index];
        frontend::SystemVerilogCoverageSampleValue sample;
        sample.width = static_cast<std::uint32_t>(value.width());
        sample.signed_value = signed_actuals[actual_index] != 0U;
        sample.scalar_kind = scalar_kinds[actual_index];
        if (actual_index < enum_values.size()) {
            sample.enum_values = enum_values[actual_index];
        }
        if (sample.is_real()) {
            if (value.is_logic9()
                || (sample.scalar_kind
                            == frontend::SystemVerilogScalarKind::ShortReal
                        ? value.width() != 32U
                        : value.width() != 64U)) {
                throw std::invalid_argument {
                    "real covergroup sample actual has an invalid payload"
                };
            }
            sample.scalar_bits = value.low_word().aval;
        }
        if (value.width() <= 64U && !value.is_logic9()) {
            const auto scalar = value.low_word();
            sample.value = static_cast<std::int64_t>(scalar.aval);
            sample.unknown_mask = scalar.bval;
        }
        sample.value_bits.reserve(value.width());
        sample.unknown_bits.reserve(value.width());
        for (std::size_t bit = value.width(); bit > 0U; --bit) {
            const auto state = runtime::to_logic4(
                value.get_logic9(bit - 1U));
            sample.value_bits.push_back(
                state == runtime::Logic4::one
                        || state == runtime::Logic4::x
                    ? '1'
                    : '0');
            sample.unknown_bits.push_back(
                state == runtime::Logic4::x
                        || state == runtime::Logic4::z
                    ? '1'
                    : '0');
        }
        inputs.push_back(
            { item_index, std::move(sample), std::move(guards) });
    }
    const Loan loan { *this, index, index + 1U };
    auto& instance = instances_[index];
    const auto diagnostics_before = diagnostics_.size();
    const auto result
        = frontend::execute_systemverilog_covergroup_sample(
            instance, declaration,
            trigger == runtime::simir::CoverageSampleTrigger::procedural
                ? frontend::SystemVerilogCoverageSampleTrigger::Procedural
                : trigger == runtime::simir::CoverageSampleTrigger::event
                ? frontend::SystemVerilogCoverageSampleTrigger::Event
                : frontend::SystemVerilogCoverageSampleTrigger::Explicit,
            mode, inputs,
            std::span<const frontend::SystemVerilogCoverageCallback> { },
            execution, diagnostics_);
    // A bin is covered at the instance's at_least (19.7).
    frontend::apply_systemverilog_coverage_at_least(
        instance, declaration);
    reports_stale_ = true;
    if (!result.accepted) {
        throw std::runtime_error {
            diagnostics_.empty()
                ? "SystemVerilog covergroup sample was rejected"
                : diagnostics_.back().message
        };
    }
    // A resource limit an accepted sample reached (the coverage
    // state budget, a hit count at its maximum) stops the run: the
    // coverage it would report is incomplete. (Illegal bins report
    // through illegal_bin_reports.)
    for (auto added = diagnostics_before; added < diagnostics_.size();
         ++added) {
        const auto& diagnostic = diagnostics_[added];
        if (diagnostic.code == "FSIM-SV-COV-005"
            || diagnostic.code == "FSIM-SV-COV-002") {
            throw std::runtime_error { diagnostic.code + ": " + diagnostic.message };
        }
    }
}

void FunctionalCoverage::access_option(
    const runtime::simir::CoverageOption& operation, const std::uint64_t object,
    runtime::PackedLogic4& value, std::string& text)
{
    prepare();
    const bool string
        = support::coverage_option_string(operation.option);
    const auto known_value = [&]() {
        const auto known = value.width() == 32U
            ? value.known_unsigned_value()
            : std::nullopt;
        if (!known) {
            throw std::runtime_error {
                "covergroup option '"
                + std::string { frontend::systemverilog_coverage_option_name(
                    operation.option) }
                + "' is assigned an unknown value"
            };
        }
        return static_cast<std::int32_t>(
            static_cast<std::uint32_t>(*known));
    };
    const auto read_value = [&](const std::int64_t option_value) {
        value = runtime::PackedLogic4::from_aval_bval(32U,
            static_cast<std::uint32_t>(option_value), 0U);
    };
    if (operation.type_scope) {
        auto& options = state_.type_options.at(
            type_of(operation.identity, operation.class_specialization)).options;
        if (operation.item > options.items.size()) {
            throw std::runtime_error {
                "covergroup type option references unavailable "
                "covergroup '" + operation.identity + "'"
            };
        }
        if (!operation.write) {
            if (string) {
                text = frontend::systemverilog_coverage_type_option_text(
                    options, operation.item, operation.option);
            } else {
                read_value(frontend::systemverilog_coverage_type_option_value(
                    options, operation.item, operation.option));
            }
            return;
        }
        if (string) {
            frontend::assign_systemverilog_coverage_type_option_text(
                options, operation.item, operation.option,
                std::move(text));
        } else if (const auto error
            = frontend::assign_systemverilog_coverage_type_option(
                options, operation.item, operation.option,
                known_value())) {
            throw std::runtime_error { *error };
        }
        reports_stale_ = true;
        return;
    }
    const auto index = operation.of_object() ? object_index(object)
                                             : instance_index(operation.identity);
    if (index == instances_.size()
        || operation.item > state_.options.at(index).options.items.size()) {
        throw std::runtime_error {
            "covergroup option references unavailable instance '"
            + operation.identity + "'"
        };
    }
    auto& options = state_.options[index].options;
    if (!operation.write) {
        if (string) {
            text = frontend::systemverilog_coverage_option_text(
                options, operation.item, operation.option);
        } else {
            read_value(frontend::systemverilog_coverage_option_value(
                options, operation.item, operation.option));
        }
        return;
    }
    if (string) {
        frontend::assign_systemverilog_coverage_option_text(
            options, operation.item, operation.option, std::move(text));
    } else if (const auto error
        = frontend::assign_systemverilog_coverage_option(options,
            operation.item, operation.option, known_value())) {
        throw std::runtime_error { *error };
    }
    if (operation.option == support::CoverageOption::at_least) {
        const Loan loan { *this, index, index + 1U };
        frontend::apply_systemverilog_coverage_at_least(instances_[index],
            declarations_[instance_types_[index]]);
    }
    reports_stale_ = true;
}

runtime::PackedLogic4 FunctionalCoverage::query(
    const runtime::simir::CoverageQuery& query, const std::uint64_t object)
{
    using runtime::simir::CoverageQueryKind;
    if (query.kind == CoverageQueryKind::covergroup_new) {
        return runtime::PackedLogic4::from_aval_bval(
            64U, create(query), 0U);
    }
    prepare();
    // IEEE 1800-2023 19.8, 19.9: get_inst_coverage() is the coverage of
    // one instance, or of one of its coverpoints or crosses, and
    // get_coverage() that of the covergroup type or of the type's
    // coverpoint or cross; both, like the overall queries, are
    // unrounded reals (19.11).
    frontend::SystemVerilogCoveragePercentage percentage;
    if (query.kind == CoverageQueryKind::covergroup_instance
        || query.kind == CoverageQueryKind::covergroup_object) {
        const auto index = query.kind == CoverageQueryKind::covergroup_object
            ? object_index(object)
            : instance_index(query.identity);
        if (index == instances_.size()) {
            throw std::runtime_error {
                "SystemVerilog coverage query names no covergroup "
                "instance '" + query.identity + "'"
            };
        }
        const Loan loan { *this, index, index + 1U };
        const auto result = frontend::
            calculate_systemverilog_covergroup_instance_percentage(
                declaration_with_item(instance_types_[index], query.item),
                instances_[index]);
        percentage = query.item == 0U
            ? result.coverage
            : result.declarations.at(query.item - 1U).coverage;
    } else if (query.kind == CoverageQueryKind::covergroup_type) {
        const auto index = type_of(query.identity, query.class_specialization);
        const auto& declaration = declaration_with_item(index, query.item);
        const auto* const type_options = &state_.type_options.at(index).options;
        const Loan loan { *this, 0U, instances_.size() };
        percentage = query.item == 0U
            ? frontend::calculate_systemverilog_covergroup_type_percentage(
                  declaration, instances_, type_options)
                  .coverage
            : frontend::calculate_systemverilog_coverage_item_type_percentage(
                  declaration, instances_, query.item - 1U,
                  type_options);
    } else {
        std::vector<frontend::SystemVerilogCovergroupTypeOptions> type_options;
        for (const auto& type : state_.type_options) {
            type_options.push_back(type.options);
        }
        const Loan loan { *this, 0U, instances_.size() };
        percentage = frontend::
            calculate_systemverilog_overall_coverage_percentage(
                declarations_, instances_, type_options);
    }
    const auto encoded = runtime::encode_systemverilog_scalar_payload(
        runtime::SystemVerilogScalarValue::real(percentage.percent()));
    if (!encoded) {
        throw std::logic_error {
            "SystemVerilog overall coverage cannot be encoded as real"
        };
    }
    return encoded.value;
}

bool FunctionalCoverage::control(const std::string& identity,
    const std::uint64_t object, const bool start)
{
    const auto index = identity.empty() ? object_index(object)
                                        : instance_index(identity);
    if (index == instances_.size()) {
        return false;
    }
    if (start) {
        stopped.erase(index);
    } else {
        stopped.insert(index);
    }
    return true;
}

void FunctionalCoverage::refresh_reports()
{
    if (std::exchange(reports_stale_, false)) {
        refresh_systemverilog_coverage_reports(state_, hir_, semantics_);
    }
}

} // namespace fsim::app::application_detail
