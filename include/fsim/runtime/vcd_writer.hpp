// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"
#include "fsim/runtime/trace_model.hpp"

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string_view>
#include <vector>

namespace fsim::runtime {

struct VcdSignal {
    std::uint32_t index { };
    friend bool operator==(VcdSignal, VcdSignal) = default;
};

/// Buffered Value Change Dump writer.
///
/// Declarations must be completed before begin() is called. A hierarchical
/// name is dot-separated; the last component is the signal reference and all
/// preceding components become nested VCD scopes.
class VcdWriter {
public:
    explicit VcdWriter(std::ostream& output, std::string_view timescale = "1ns",
        std::size_t buffer_capacity = 64 * 1024);
    ~VcdWriter();
    VcdWriter(VcdWriter&&) noexcept;
    VcdWriter& operator=(VcdWriter&&) noexcept;
    VcdWriter(const VcdWriter&) = delete;
    VcdWriter& operator=(const VcdWriter&) = delete;

    /// `var_kind` is the VCD var_type keyword (IEEE 1800-2023 21.7.2.1).
    [[nodiscard]] VcdSignal declare_signal(std::string_view hierarchical_name,
        std::size_t width, TraceVarKind var_kind = TraceVarKind::Wire);
    /// Real-family values use VCD `real`; exact `time` and opaque `chandle`
    /// values remain 64-bit vectors so their identities are never rounded.
    [[nodiscard]] VcdSignal declare_systemverilog_scalar(
        std::string_view hierarchical_name,
        SystemVerilogScalarKind kind, TraceVarKind var_kind);
    /// As above with the default var_type: `real` for a real-family kind,
    /// `wire` otherwise.
    [[nodiscard]] VcdSignal declare_systemverilog_scalar(
        std::string_view hierarchical_name,
        SystemVerilogScalarKind kind);
    /// Also declares the model's block scopes (declare_block_scope).
    [[nodiscard]] std::vector<VcdSignal> declare_model(
        const TraceDeclarationModel& model);
    /// The scope at this hierarchical path is a block in an instance (a
    /// generate or named block): it is written as a `begin` scope.
    void declare_block_scope(std::string_view hierarchical_path);

    /// Emit the header and position the dump at initial_time.
    void begin(SimulationTick initial_time = 0);

    /// A change outside a checkpoint is held until the time increment ends
    /// (set_time to a later time, a checkpoint, a comment, flush): each
    /// variable whose value then differs from the last one dumped is
    /// written once, in declaration order (IEEE 1800-2023 21.7.1.4,
    /// 21.7.2). A named event (TraceVarKind::Event) is written whenever it
    /// was triggered in the increment: its value means nothing (21.7.2.2).
    void change(VcdSignal signal, Logic4 value);
    void change(VcdSignal signal, Logic9 value);
    void change(VcdSignal signal, const PackedBit2& value);
    void change(VcdSignal signal, const PackedLogic4& value);
    void change(VcdSignal signal, const PackedLogic9& value);
    void change(
        VcdSignal signal,
        const SystemVerilogScalarValue& value);

    /// Emit one standard checkpoint command. Changes made before
    /// end_checkpoint() are unconditional, even when equal to the last value.
    void begin_checkpoint(std::string_view command);
    void end_checkpoint();
    void change_unknown(VcdSignal signal);
    void comment(std::string_view text);
    /// Once the dump holds this many bytes it ends with a comment that says
    /// so, and later changes, times and checkpoints are ignored (IEEE
    /// 1800-2023 21.7.1.5). A checkpoint is always completed.
    void set_byte_limit(std::uint64_t bytes);
    [[nodiscard]] bool limit_reached() const noexcept;

    /// Advance the output timestamp. Time may remain equal but never decrease.
    void set_time(SimulationTick time);
    void set_event(const TraceEvent& event, SimulationTick tick_multiplier = 1);
    /// Ends the open time increment: writes the values it holds.
    void end_increment();
    /// Ends the open time increment and writes everything to the stream.
    void flush();
    /// Writes the buffered text of the ended time increments; the open one
    /// stays held (a flush, 21.7.1.6, may run before it ends).
    void flush_ended_increments();

    [[nodiscard]] bool begun() const noexcept;
    [[nodiscard]] SimulationTick time() const noexcept;
    [[nodiscard]] std::uint64_t bytes_written() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fsim::runtime
