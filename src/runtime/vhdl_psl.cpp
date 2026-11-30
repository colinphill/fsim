// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/vhdl_psl.hpp"

#include "run_state_archive.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace fsim::runtime {
namespace {

    template<typename Value>
    void reserve_append(std::vector<Value>& values)
    {
        if (values.size() != values.capacity()) {
            return;
        }
        const auto required = values.size() + 1U;
        const auto grown = values.capacity() > values.max_size() / 2U
            ? values.max_size()
            : 2U * values.capacity();
        values.reserve(std::max(required, grown));
    }

    [[nodiscard]] std::string resource_message(
        const VhdlPslResourceKind kind, const std::size_t limit)
    {
        const auto resource = kind == VhdlPslResourceKind::monitors
            ? "monitor"
            : kind == VhdlPslResourceKind::history_samples
            ? "history-sample"
            : kind == VhdlPslResourceKind::active_attempts
            ? "active-attempt"
            : kind == VhdlPslResourceKind::lifetime_attempts
            ? "lifetime-attempt"
            : kind == VhdlPslResourceKind::temporal_steps
            ? "per-evaluation temporal-step"
            : kind == VhdlPslResourceKind::storage_bytes
            ? "owned-storage byte"
            : "per-observation evaluation";
        return "VHDL PSL " + std::string { resource } + " work limit of "
            + std::to_string(limit) + " exceeded";
    }

} // namespace

struct VhdlPslAttemptEngine::Monitor {
    VhdlPslMonitorPlan plan;
    std::size_t clock_binding { };
    std::size_t active_attempts { };
    bool enabled { true };
};

namespace {

// Whether a tick starts an attempt of `monitor` (VhdlPslMonitorPlan::
// attempt_every_tick): a monitor of one attempt starts it at the first tick
// of its sampling group, the first sample of the history (cleared only by
// reset, so a restored run state keeps it).
template<typename Monitor>
[[nodiscard]] bool spawns(const Monitor& monitor, const bool first_tick) noexcept
{
    return monitor.enabled && (monitor.plan.attempt_every_tick || first_tick);
}

} // namespace

struct VhdlPslAttemptEngine::ActiveAttempt {
    std::size_t monitor { };
    std::size_t snapshot { };
    bool active { true };
};

// A sampling group (gate BD2 F-K-V123): its monitors and the samples of
// its ticks.
struct VhdlPslAttemptEngine::ClockBinding {
    std::string identity;
    std::vector<VhdlPslClockedSample> samples;
    std::vector<std::size_t> monitors;
};

VhdlPslAttemptEngine::~VhdlPslAttemptEngine() = default;

VhdlPslResourceError::VhdlPslResourceError(
    const VhdlPslResourceKind kind, const std::size_t limit)
    : std::runtime_error(resource_message(kind, limit))
    , kind_(kind)
    , limit_(limit)
{
}

VhdlPslAttemptEngine::VhdlPslAttemptEngine(VhdlPslExecutionLimits limits)
    : limits_(limits)
{
    if (limits_.maximum_monitors == 0U
        || limits_.maximum_history_samples == 0U
        || limits_.maximum_active_attempts == 0U
        || limits_.maximum_lifetime_attempts == 0U
        || limits_.maximum_evaluations_per_observation == 0U
        || limits_.maximum_temporal_steps_per_evaluation == 0U
        || limits_.maximum_storage_bytes == 0U) {
        throw std::invalid_argument("VHDL PSL execution limits must be positive");
    }
}

std::size_t VhdlPslAttemptEngine::add_monitor(VhdlPslMonitorPlan plan)
{
    if (monitors_.size() == limits_.maximum_monitors) {
        throw VhdlPslResourceError {
            VhdlPslResourceKind::monitors, limits_.maximum_monitors
        };
    }
    if (plan.identity.empty() || plan.clock_identity.empty()
        || !plan.evaluate) {
        throw std::invalid_argument(
            "a VHDL PSL monitor requires identity, clock, and evaluator");
    }
    if (std::ranges::any_of(monitors_, [&](const Monitor& monitor) {
            return monitor.plan.identity == plan.identity;
        })) {
        throw std::invalid_argument("duplicate VHDL PSL monitor identity");
    }
    const auto clock = clock_binding_index_.find(plan.clock_identity);
    const auto new_clock = clock == clock_binding_index_.end();
    const auto clock_binding = new_clock ? clock_bindings_.size() : clock->second;
    const auto clock_storage = new_clock
        ? 2U * (sizeof(ClockBinding) + plan.clock_identity.size())
        : 0U;
    // The factor of two covers geometric vector-capacity growth. The fixed
    // allowance covers the type-erased evaluator and allocator bookkeeping,
    // whose exact allocation size is not observable through std::function.
    const auto additional = 2U * sizeof(Monitor) + 512U
        + 2U * (plan.identity.size() + plan.instance_identity.size() + plan.clock_identity.size())
        + clock_storage;
    if (additional > limits_.maximum_storage_bytes - storage_bytes_) {
        throw VhdlPslResourceError { VhdlPslResourceKind::storage_bytes,
            limits_.maximum_storage_bytes };
    }
    reserve_append(monitors_);
    if (new_clock) {
        reserve_append(clock_bindings_);
        ClockBinding binding;
        binding.identity = plan.clock_identity;
        clock_binding_index_.emplace(binding.identity, clock_bindings_.size());
        clock_bindings_.push_back(std::move(binding));
    }
    clock_bindings_[clock_binding].monitors.push_back(monitors_.size());
    monitors_.push_back(Monitor { std::move(plan), clock_binding, 0U, true });
    ++enabled_monitor_count_;
    monitor_storage_bytes_ += additional;
    storage_bytes_ += additional;
    return monitors_.size() - 1U;
}

void VhdlPslAttemptEngine::set_enabled(
    const std::string_view identity, const bool enabled)
{
    const auto found = std::ranges::find_if(monitors_, [&](const Monitor& monitor) {
        return monitor.plan.identity == identity;
    });
    if (found == monitors_.end()) {
        throw std::out_of_range("unknown VHDL PSL monitor identity");
    }
    if (found->enabled == enabled) {
        return;
    }
    found->enabled = enabled;
    if (enabled) {
        ++enabled_monitor_count_;
    } else {
        --enabled_monitor_count_;
    }
    if (!enabled) {
        const auto index = static_cast<std::size_t>(found - monitors_.begin());
        for (auto& active : active_) {
            if (active.active && active.monitor == index) {
                complete(active, VhdlPslAttemptOutcome::aborted, last_time_,
                    last_delta_);
            }
        }
    }
}

void VhdlPslAttemptEngine::complete(ActiveAttempt& active,
    const VhdlPslAttemptOutcome outcome, const SimulationTick time,
    const std::uint64_t delta)
{
    auto& snapshot = attempts_.at(active.snapshot);
    snapshot.outcome = outcome;
    snapshot.end_time = time;
    snapshot.end_delta = delta;
    auto& monitor = monitors_[active.monitor];
    const auto& history = clock_bindings_[monitor.clock_binding].samples;
    snapshot.end_sample = history.empty() ? snapshot.start_sample
                                          : history.size() - 1U;
    if (monitor.plan.report) {
        snapshot.report = monitor.plan.report();
    }
    active.active = false;
    --active_count_;
    --monitor.active_attempts;
    if (monitor.plan.complete) {
        try {
            monitor.plan.complete(snapshot);
        } catch (...) {
            // Assertion observers cannot corrupt or roll back committed
            // simulation state. The owning application may retain its own
            // contained observer-failure record.
        }
    }
}

void VhdlPslAttemptEngine::evaluate_active(const std::size_t monitor_index,
    const bool edge, const VhdlPslSampleValues& values,
    const SimulationTick time, const std::uint64_t delta,
    const bool end_of_run, std::size_t& evaluation_count)
{
    auto& monitor = monitors_.at(monitor_index);
    auto& history = clock_bindings_[monitor.clock_binding].samples;
    for (auto& active : active_) {
        if (!active.active || active.monitor != monitor_index) {
            continue;
        }
        if (++evaluation_count
            > limits_.maximum_evaluations_per_observation) {
            throw VhdlPslResourceError { VhdlPslResourceKind::evaluations,
                limits_.maximum_evaluations_per_observation };
        }
        auto outcome = monitor.plan.evaluate(VhdlPslEvaluationContext {
            history, attempts_[active.snapshot].start_sample, values, edge,
            end_of_run, limits_.maximum_temporal_steps_per_evaluation });
        if (end_of_run && outcome == VhdlPslAttemptOutcome::pending) {
            outcome = monitor.plan.strong ? VhdlPslAttemptOutcome::failure
                                          : VhdlPslAttemptOutcome::vacuous;
        }
        if (outcome != VhdlPslAttemptOutcome::pending) {
            complete(active, outcome, time, delta);
        }
    }
}

void VhdlPslAttemptEngine::tick(const std::string_view clock_identity,
    VhdlPslSampleValues values, const SimulationTick time,
    const std::uint64_t delta)
{
    const auto found = clock_binding_index_.find(std::string { clock_identity });
    if (found == clock_binding_index_.end()) {
        return;
    }
    auto& binding = clock_bindings_[found->second];
    std::size_t spawning { };
    std::size_t additional_storage { };
    for (const auto index : binding.monitors) {
        if (!spawns(monitors_[index], binding.samples.empty())) {
            continue;
        }
        ++spawning;
        const auto& plan = monitors_[index].plan;
        const auto attempt_bytes = 2U * sizeof(ActiveAttempt)
            + 2U * sizeof(VhdlPslAttemptSnapshot)
            + 2U * (plan.identity.size() + plan.instance_identity.size() + plan.clock_identity.size());
        if (attempt_bytes
            > std::numeric_limits<std::size_t>::max() - additional_storage) {
            throw VhdlPslResourceError { VhdlPslResourceKind::storage_bytes,
                limits_.maximum_storage_bytes };
        }
        additional_storage += attempt_bytes;
    }
    // A group none of whose monitors is enabled keeps no sample (the
    // attempts of a disabled monitor were aborted).
    if (spawning == 0U) {
        return;
    }
    if (binding.samples.size() == limits_.maximum_history_samples) {
        throw VhdlPslResourceError { VhdlPslResourceKind::history_samples,
            limits_.maximum_history_samples };
    }
    if (spawning > limits_.maximum_active_attempts - active_count_) {
        throw VhdlPslResourceError { VhdlPslResourceKind::active_attempts,
            limits_.maximum_active_attempts };
    }
    if (spawning > limits_.maximum_lifetime_attempts - attempts_.size()) {
        throw VhdlPslResourceError { VhdlPslResourceKind::lifetime_attempts,
            limits_.maximum_lifetime_attempts };
    }
    if (active_count_ + spawning
        > limits_.maximum_evaluations_per_observation) {
        throw VhdlPslResourceError { VhdlPslResourceKind::evaluations,
            limits_.maximum_evaluations_per_observation };
    }
    const auto value_bytes = 2U * sizeof(VhdlPslClockedSample)
        + sizeof(VhdlPslSampleValues) + 2U * sizeof(void*)
        + values.size() * sizeof(VhdlPslTruth);
    if (value_bytes
        > std::numeric_limits<std::size_t>::max() - additional_storage) {
        throw VhdlPslResourceError { VhdlPslResourceKind::storage_bytes,
            limits_.maximum_storage_bytes };
    }
    additional_storage += value_bytes;
    if (additional_storage > limits_.maximum_storage_bytes - storage_bytes_) {
        throw VhdlPslResourceError { VhdlPslResourceKind::storage_bytes,
            limits_.maximum_storage_bytes };
    }
    storage_bytes_ += additional_storage;
    last_time_ = time;
    last_delta_ = delta;
    binding.samples.push_back(VhdlPslClockedSample { time, delta,
        std::make_shared<const VhdlPslSampleValues>(std::move(values)) });

    std::size_t evaluation_count { };
    const auto group = found->second;
    for (const auto index : clock_bindings_[group].monitors) {
        auto& monitor = monitors_[index];
        if (!spawns(monitor, clock_bindings_[group].samples.size() == 1U)) {
            continue;
        }
        auto& history = clock_bindings_[group].samples;
        VhdlPslAttemptSnapshot snapshot;
        snapshot.attempt = next_attempt_++;
        snapshot.monitor = monitor.plan.identity;
        snapshot.instance_identity = monitor.plan.instance_identity;
        snapshot.source_span = monitor.plan.source_span;
        snapshot.slot = monitor.plan.slot;
        snapshot.directive_kind = monitor.plan.directive_kind;
        snapshot.clock_identity = monitor.plan.clock_identity;
        snapshot.start_sample = history.size() - 1U;
        snapshot.end_sample = snapshot.start_sample;
        snapshot.start_time = time;
        snapshot.end_time = time;
        snapshot.end_delta = delta;
        attempts_.push_back(std::move(snapshot));
        active_.push_back(
            ActiveAttempt { index, attempts_.size() - 1U, true });
        ++active_count_;
        ++monitor.active_attempts;
        const auto current = history.back().values;
        evaluate_active(index, true, *current, time, delta, false,
            evaluation_count);
    }
}

void VhdlPslAttemptEngine::sample_asynchronous(
    const std::string_view clock_identity, const VhdlPslSampleValues& values,
    const SimulationTick time, const std::uint64_t delta)
{
    const auto found = clock_binding_index_.find(std::string { clock_identity });
    if (found == clock_binding_index_.end() || active_count_ == 0U) {
        return;
    }
    last_time_ = time;
    last_delta_ = delta;
    std::size_t evaluation_count { };
    for (const auto index : clock_bindings_[found->second].monitors) {
        if (!monitors_[index].enabled || monitors_[index].active_attempts == 0U) {
            continue;
        }
        evaluate_active(index, false, values, time, delta, false,
            evaluation_count);
    }
}

void VhdlPslAttemptEngine::finish(
    const SimulationTick time, const std::uint64_t delta)
{
    if (active_count_ == 0U) {
        return;
    }
    const VhdlPslSampleValues empty;
    std::size_t evaluation_count { };
    for (std::size_t index = 0U; index < monitors_.size(); ++index) {
        evaluate_active(index, false, empty, time, delta, true,
            evaluation_count);
    }
}

void VhdlPslAttemptEngine::reset() noexcept
{
    active_.clear();
    attempts_.clear();
    for (auto& binding : clock_bindings_) {
        binding.samples.clear();
    }
    for (auto& monitor : monitors_) {
        monitor.active_attempts = 0U;
    }
    next_attempt_ = 1U;
    active_count_ = 0U;
    storage_bytes_ = monitor_storage_bytes_;
    last_time_ = 0U;
    last_delta_ = 0U;
}

void VhdlPslAttemptEngine::run_state_io(RunStateArchive& archive)
{
    archive.sized(monitors_, [&](Monitor& monitor) {
        archive.io(monitor.active_attempts);
        archive.io(monitor.enabled);
    });
    archive.sized(clock_bindings_, [&](ClockBinding& binding) {
        auto size = static_cast<std::uint64_t>(binding.samples.size());
        size = archive.count(size);
        if (archive.loading()) {
            if (!archive.ok() || size > limits_.maximum_history_samples) {
                archive.fail("VHDL PSL sample history exceeds its limit");
                return;
            }
            binding.samples.clear();
            binding.samples.resize(static_cast<std::size_t>(size));
        }
        for (auto& sample : binding.samples) {
            if (!archive.ok()) {
                return;
            }
            archive.io(sample.time);
            archive.io(sample.delta);
            VhdlPslSampleValues values;
            if (archive.saving() && sample.values) {
                values = *sample.values;
            }
            archive.io(values);
            if (archive.loading()) {
                sample.values = std::make_shared<const VhdlPslSampleValues>(
                    std::move(values));
            }
        }
    });
    archive.io(active_);
    archive.io(attempts_);
    archive.io(next_attempt_);
    archive.io(active_count_);
    archive.io(enabled_monitor_count_);
    archive.io(storage_bytes_);
    archive.io(last_time_);
    archive.io(last_delta_);
    if (archive.loading() && archive.ok()) {
        for (const auto& active : active_) {
            if (active.monitor >= monitors_.size()
                || active.snapshot >= attempts_.size()) {
                archive.fail("a VHDL PSL attempt names no monitor of the design");
                return;
            }
        }
    }
}

const std::vector<VhdlPslAttemptSnapshot>& VhdlPslAttemptEngine::attempts() const
    noexcept
{
    return attempts_;
}

std::size_t VhdlPslAttemptEngine::active_attempt_count() const noexcept
{
    return active_count_;
}

std::size_t VhdlPslAttemptEngine::storage_bytes() const noexcept
{
    return storage_bytes_;
}

} // namespace fsim::runtime
