// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/scheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fsim::runtime {

class RunStateArchive;

enum class VhdlPslTruth : std::uint8_t {
    false_value,
    true_value,
    unknown,
};

enum class VhdlPslAttemptOutcome : std::uint8_t {
    pending,
    pass,
    failure,
    vacuous,
    aborted,
};

enum class VhdlPslDirectiveKind : std::uint8_t {
    assertion,
    assumption,
    restriction,
    cover,
};

/// The leaf truths of one sampling group at one tick (gate BD2 F-K-V123):
/// position i is leaf i of the group (IEEE 1850-2010 5.1.2).
using VhdlPslSampleValues = std::vector<VhdlPslTruth>;

struct VhdlPslClockedSample {
    SimulationTick time { };
    std::uint64_t delta { };
    std::shared_ptr<const VhdlPslSampleValues> values;
};

struct VhdlPslEvaluationContext {
    std::span<const VhdlPslClockedSample> samples;
    std::size_t start_sample { };
    const VhdlPslSampleValues& current_values;
    bool clock_edge { };
    bool end_of_run { };
    std::size_t maximum_temporal_steps { 4'194'304U };
};

using VhdlPslEvaluator
    = std::function<VhdlPslAttemptOutcome(const VhdlPslEvaluationContext&)>;

struct VhdlPslAttemptSnapshot;
using VhdlPslCompletionHook
    = std::function<void(const VhdlPslAttemptSnapshot&)>;

/// The report String of a directive's failure (IEEE 1850-2010 7.1.1),
/// its value at the latest tick; none without a report clause.
using VhdlPslReportText = std::function<std::optional<std::string>()>;

struct VhdlPslMonitorPlan {
    std::string identity;
    std::string instance_identity;
    std::uint32_t source_span { };
    std::uint32_t slot { };
    VhdlPslDirectiveKind directive_kind { VhdlPslDirectiveKind::assertion };
    /// The sampling group whose ticks start the monitor's attempts.
    std::string clock_identity;
    VhdlPslEvaluator evaluate;
    VhdlPslCompletionHook complete;
    VhdlPslReportText report;
    bool strong { true };
    /// Whether an attempt starts at every tick of the sampling group, or only
    /// at the first (IEEE 1850-2010 4.4.5, 7.1): a directive's property is
    /// verified from the first cycle, so it has one attempt, except where the
    /// application checks an invariance cycle by cycle (`always p`, `never s`,
    /// 6.2.1.6) and for a cover directive (`cover {r}` is `cover {[*];r}`,
    /// 7.1.4).
    bool attempt_every_tick { true };
};

struct VhdlPslAttemptSnapshot {
    std::uint64_t attempt { };
    std::string monitor;
    std::string instance_identity;
    std::uint32_t source_span { };
    std::uint32_t slot { };
    VhdlPslDirectiveKind directive_kind { VhdlPslDirectiveKind::assertion };
    std::string clock_identity;
    std::size_t start_sample { };
    std::size_t end_sample { };
    SimulationTick start_time { };
    SimulationTick end_time { };
    std::uint64_t end_delta { };
    VhdlPslAttemptOutcome outcome { VhdlPslAttemptOutcome::pending };
    /// The directive's report String when the attempt completed.
    std::optional<std::string> report;

    friend bool operator==(const VhdlPslAttemptSnapshot&,
        const VhdlPslAttemptSnapshot&)
        = default;
};

struct VhdlPslExecutionLimits {
    std::size_t maximum_monitors { 4'096U };
    std::size_t maximum_history_samples { 1'048'576U };
    std::size_t maximum_active_attempts { 1'048'576U };
    std::size_t maximum_lifetime_attempts { 4'194'304U };
    std::size_t maximum_evaluations_per_observation { 4'194'304U };
    std::size_t maximum_temporal_steps_per_evaluation { 4'194'304U };
    std::size_t maximum_storage_bytes { 512U * 1024U * 1024U };
};

enum class VhdlPslResourceKind : std::uint8_t {
    monitors,
    history_samples,
    active_attempts,
    lifetime_attempts,
    evaluations,
    temporal_steps,
    storage_bytes,
};

class VhdlPslResourceError final : public std::runtime_error {
public:
    VhdlPslResourceError(VhdlPslResourceKind kind, std::size_t limit);

    [[nodiscard]] VhdlPslResourceKind kind() const noexcept { return kind_; }
    [[nodiscard]] std::size_t limit() const noexcept { return limit_; }

private:
    VhdlPslResourceKind kind_;
    std::size_t limit_;
};

class VhdlPslAttemptEngine {
public:
    explicit VhdlPslAttemptEngine(VhdlPslExecutionLimits limits = { });
    ~VhdlPslAttemptEngine();
    VhdlPslAttemptEngine(const VhdlPslAttemptEngine&) = delete;
    VhdlPslAttemptEngine& operator=(const VhdlPslAttemptEngine&) = delete;

    std::size_t add_monitor(VhdlPslMonitorPlan plan);
    void set_enabled(std::string_view identity, bool enabled);
    /// A tick of sampling group `clock_identity` (IEEE 1850-2010 5.3):
    /// every enabled monitor of the group starts an attempt, and its active
    /// attempts see the new sample.
    void tick(std::string_view clock_identity, VhdlPslSampleValues values,
        SimulationTick time, std::uint64_t delta);
    /// An async_abort condition of group `clock_identity` changed (1850
    /// 6.2.1.5.1): the active attempts are evaluated with `values` as the
    /// current values, no new sample.
    void sample_asynchronous(std::string_view clock_identity,
        const VhdlPslSampleValues& values, SimulationTick time,
        std::uint64_t delta);
    void finish(SimulationTick time, std::uint64_t delta);
    void reset() noexcept;
    // The run state of the attempts (IEEE 1076-2019 20.7-20.9 save and
    // restart): the samples of every group, the active and the completed
    // attempts and the enabled monitors. The plans are the design's.
    void run_state_io(RunStateArchive& archive);

    [[nodiscard]] const std::vector<VhdlPslAttemptSnapshot>& attempts() const
        noexcept;
    [[nodiscard]] std::size_t active_attempt_count() const noexcept;
    [[nodiscard]] std::size_t storage_bytes() const noexcept;

private:
    struct Monitor;
    struct ActiveAttempt;
    struct ClockBinding;

    void evaluate_active(std::size_t monitor, bool edge,
        const VhdlPslSampleValues& values, SimulationTick time,
        std::uint64_t delta, bool end_of_run,
        std::size_t& evaluation_count);
    void complete(ActiveAttempt& active, VhdlPslAttemptOutcome outcome,
        SimulationTick time, std::uint64_t delta);

    VhdlPslExecutionLimits limits_;
    std::vector<Monitor> monitors_;
    std::vector<ActiveAttempt> active_;
    std::vector<VhdlPslAttemptSnapshot> attempts_;
    std::vector<ClockBinding> clock_bindings_;
    std::unordered_map<std::string, std::size_t> clock_binding_index_;
    std::uint64_t next_attempt_ { 1U };
    std::size_t active_count_ { };
    std::size_t enabled_monitor_count_ { };
    std::size_t monitor_storage_bytes_ { };
    std::size_t storage_bytes_ { };
    SimulationTick last_time_ { };
    std::uint64_t last_delta_ { };
};

} // namespace fsim::runtime
