// SPDX-License-Identifier: Apache-2.0
//
// Design-wide facts about the VHDL HIR (and a few about the SystemVerilog
// HIR) that a hierarchy builder shares with the lowerers it creates.
#pragma once

#include "fsim/elaboration/callable_key.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fsim::elaboration {

struct HirCallableBodyRecording;

/// Lowered callable bodies by frame key, which a later process replays
/// instead of lowering the body again (Lowerer::record_hir_callable_body).
/// The first recording under a key is kept. Lowerers on several threads may
/// share one store.
class HirCallableBodyStore final {
public:
    [[nodiscard]] std::shared_ptr<const HirCallableBodyRecording> find(
        const CallableKey& key) const
    {
        const std::lock_guard lock { mutex_ };
        const auto found = bodies_.find(key);
        return found == bodies_.end() ? nullptr : found->second;
    }

    /// Keeps `body` unless `key` already has one. A module function's body
    /// is recorded under its module instance (`instance`, none for a package
    /// function's): no other instance's lowering can look it up, so
    /// release_instance_bodies drops it once the instance is lowered.
    void record(const CallableKey& key,
        std::shared_ptr<const HirCallableBodyRecording> body,
        const std::optional<std::string>& instance)
    {
        const std::lock_guard lock { mutex_ };
        if (bodies_.emplace(key, std::move(body)).second && instance) {
            instance_bodies_[*instance].push_back(key);
        }
    }

    void release_instance_bodies(const std::string& instance)
    {
        const std::lock_guard lock { mutex_ };
        const auto found = instance_bodies_.find(instance);
        if (found == instance_bodies_.end()) {
            return;
        }
        for (const auto& key : found->second) {
            bodies_.erase(key);
        }
        instance_bodies_.erase(found);
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<CallableKey,
        std::shared_ptr<const HirCallableBodyRecording>, CallableKeyHash>
        bodies_;
    std::unordered_map<std::string, std::vector<CallableKey>> instance_bodies_;
};

/// Facts about one revision of the design's VHDL HIR, each derived on first
/// use and shared by the design's lowerers.
struct VhdlLoweringIndex {
    /// A design HIR item whose context can type a VHDL logic character
    /// literal (IEEE 1076-2008 9.3.2, 12.5): an expression, statement,
    /// declaration or type naming it directly or through an aggregate.
    struct CharacterLiteralItem {
        enum class Kind : std::uint8_t {
            expression,
            statement,
            declaration,
            type,
        };
        std::uint32_t literal { };
        Kind kind { };
        std::uint32_t position { };
    };
    const semantic::vhdl::Hir* hir { };
    std::uint64_t revision { };
    bool character_literals_built { };
    /// Sorted by literal.
    std::vector<CharacterLiteralItem> character_literals;
    /// Whether the design declares a protected type, without which no name
    /// denotes a protected method (IEEE 1076-2008 5.6.2).
    std::optional<bool> protected_types;
    /// Whether the design declares a record type, without which no function
    /// result is a partially constrained record (IEEE 1076-2008 5.3.3).
    std::optional<bool> record_types;
    /// The callables whose formals a nested scope declares, by the
    /// callable's nested scope (IEEE 1076-2008 4.2.2).
    std::optional<std::unordered_map<std::uint32_t,
        std::vector<semantic::DeclarationId>>>
        callables_by_nested_scope;
    /// The regions enclosing a generic subprogram's own region: a
    /// template's generic clause region and a subprogram instance's region
    /// (IEEE 1076-2008 4.2.1, 4.4); the subprogram is one path element.
    std::optional<std::unordered_set<std::uint32_t>> generic_subprogram_regions;
    /// Positions in the HIR declarations of the shared variables with a
    /// declared subtype (IEEE 1076-2008 6.4.2.4).
    std::optional<std::vector<std::size_t>> shared_variables;
    /// Positions in the HIR statements of the loops with a parameter, by
    /// the loop's nested scope (IEEE 1076-2008 10.10).
    std::optional<std::unordered_map<std::uint32_t, std::vector<std::size_t>>>
        parameter_loops_by_scope;
    /// The sources of the external names each unit writes, by unit (IEEE
    /// 1076-2008 8.7).
    std::optional<std::unordered_map<std::uint32_t,
        std::vector<semantic::SourceSpanId>>>
        external_name_sources;

    /// The whole-HIR sets the type validator reads for every distinct
    /// (architecture, entity, actuals); none depends on the actuals.
    struct ValidationFacts {
        /// Expressions that are a port association actual or the first
        /// operand of an attribute name (IEEE 1076-1993 4.3.2).
        std::unordered_set<std::uint32_t> linkage_uses;
        /// Index expressions that are the prefix of another index.
        std::unordered_set<std::uint32_t> inner_indices;
        /// Declarations that are methods of a protected type.
        std::unordered_set<std::uint32_t> protected_methods;
        /// Whether the design has a unit of the IEEE VITAL packages.
        bool vital_unit { };
    };
    std::optional<ValidationFacts> validation_facts;

    /// Facts about one revision of the design's SystemVerilog HIR.
    struct SystemVerilogEvents {
        const semantic::sv::Hir* hir { };
        std::uint64_t revision { };
        /// Positions of the statements that wait on a condition or an event
        /// list, and of the processes with an event list (IEEE 1800-2017
        /// 9.4.2, 9.4.3).
        std::vector<std::size_t> statements;
        std::vector<std::size_t> processes;
    };
    std::optional<SystemVerilogEvents> systemverilog_events_;
    /// Lowered bodies of package-level VHDL functions and module functions,
    /// shared by every lowerer of the design (HirCallableBodyStore).
    std::shared_ptr<HirCallableBodyStore> callable_bodies {
        std::make_shared<HirCallableBodyStore>()
    };

    /// The event-waiting statements and processes of `source`'s current
    /// revision.
    const SystemVerilogEvents& systemverilog_events(
        const semantic::sv::Hir& source)
    {
        if (systemverilog_events_ && systemverilog_events_->hir == &source
            && systemverilog_events_->revision == source.revision()) {
            return *systemverilog_events_;
        }
        auto& events = systemverilog_events_.emplace();
        events.hir = &source;
        events.revision = source.revision();
        const auto& statements = source.statements();
        for (std::size_t position = 0; position < statements.size();
             ++position) {
            const auto& statement = statements[position];
            if ((statement.kind == semantic::sv::StatementKind::wait_statement
                    && statement.condition)
                || !statement.sensitivities.empty()) {
                events.statements.push_back(position);
            }
        }
        const auto& processes = source.processes();
        for (std::size_t position = 0; position < processes.size();
             ++position) {
            if (!processes[position].sensitivities.empty()) {
                events.processes.push_back(position);
            }
        }
        return events;
    }

    /// This index for `source`'s current revision, cleared when stale.
    VhdlLoweringIndex& current(const semantic::vhdl::Hir& source)
    {
        if (hir != &source || revision != source.revision()) {
            *this = { };
            hir = &source;
            revision = source.revision();
        }
        return *this;
    }
};

} // namespace fsim::elaboration
