// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_interpreter.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::tests::runtime {

namespace {

    void require(bool condition, const char* message)
    {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

    void verify_simir_transaction_sensitive_fanout()
    {
        using namespace fsim::runtime;
        using namespace fsim::runtime::simir;

        Interpreter interpreter;
        const auto watched = interpreter.add_signal(
            { "fanout.watched", PackedLogic4::from_msb_string("0") });
        const auto transaction_count = interpreter.add_signal(
            { "fanout.transaction_count",
                PackedLogic4::from_msb_string("00") });
        const auto value_edge_count = interpreter.add_signal(
            { "fanout.value_edge_count", PackedLogic4::from_msb_string("00") });
        const auto last_active = interpreter.add_signal(
            { "fanout.last_active",
                PackedLogic4::from_aval_bval(64, 1, 0) });
        const auto transaction_time = interpreter.add_signal(
            { "fanout.transaction_time",
                PackedLogic4::from_aval_bval(64, 0, 0) });

        Process transaction_observer;
        transaction_observer.id = 0;
        transaction_observer.name = "transaction_sensitive_observer";
        transaction_observer.register_count = 6;
        transaction_observer.static_sensitivity = {
            { watched, EdgeKind::transaction }
        };
        transaction_observer.operations = {
            WaitSensitivity { },
            SignalActive { 0, SignalRef::direct(watched) },
            Branch { 0, 3, 7 },
            ReadSignal { 1, SignalRef::direct(transaction_count) },
            LoadConstant { 2, PackedLogic4::from_msb_string("01") },
            Binary { BinaryOperator::add_unsigned, 3, 1, 2 },
            WriteBlocking { SignalRef::direct(transaction_count), 3 },
            SignalLastActive { 4, SignalRef::direct(watched) },
            WriteBlocking { SignalRef::direct(last_active), 4 },
            ReadSimulationTime { 5 },
            WriteBlocking { SignalRef::direct(transaction_time), 5 },
            Jump { 0 },
        };
        (void)interpreter.add_process(std::move(transaction_observer));

        Process value_edge_observer;
        value_edge_observer.id = 1;
        value_edge_observer.name = "value_edge_observer";
        value_edge_observer.register_count = 3;
        value_edge_observer.static_sensitivity = {
            { watched, EdgeKind::any }
        };
        value_edge_observer.operations = {
            WaitSensitivity { },
            ReadSignal { 0, SignalRef::direct(value_edge_count) },
            LoadConstant { 1, PackedLogic4::from_msb_string("01") },
            Binary { BinaryOperator::add_unsigned, 2, 0, 1 },
            WriteBlocking { SignalRef::direct(value_edge_count), 2 },
            Jump { 0 },
        };
        (void)interpreter.add_process(std::move(value_edge_observer));

        Process driver;
        driver.id = 2;
        driver.name = "transaction_sensitive_driver";
        driver.register_count = 2;
        driver.operations = {
            LoadConstant { 0, PackedLogic4::from_msb_string("0") },
            LoadConstant { 1, PackedLogic4::from_msb_string("1") },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(watched), 0 },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(watched), 0 },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(watched), 1 },
            Halt { },
        };
        (void)interpreter.add_process(std::move(driver));

        struct ObservedChange {
            SignalId signal { };
            SimulationTick time { };
            std::string value;
        };
        std::vector<ObservedChange> fanout_order;
        std::vector<std::pair<std::uint64_t, SimulationTick>> timestamps;
        interpreter.set_signal_change_hook(
            [&](const SignalId signal,
                const PackedLogic4& value,
                const SimulationTick time) {
                if (signal == transaction_count
                    || signal == value_edge_count) {
                    fanout_order.push_back(
                        { signal, time, value.to_msb_string() });
                }
                if (signal == transaction_time) {
                    timestamps.emplace_back(value.low_word().aval, time);
                }
            });

        const auto result = interpreter.run();
        require(
            result.status == RunStatus::completed && result.time == 3,
            "transaction and value-edge observers complete at the final write");
        require(
            interpreter.signal_value(transaction_count).to_msb_string()
                    == "11"
                && interpreter.signal_value(value_edge_count).to_msb_string()
                    == "01",
            "same-value writes wake transaction observers without value-edge fanout");
        require(
            interpreter.signal_value(last_active).low_word().aval == 0U,
            "SignalLastActive reports the latest same-value transaction time");
        require(
            timestamps
                == std::vector<std::pair<std::uint64_t, SimulationTick>> {
                    { 1, 1 }, { 2, 2 }, { 3, 3 }
                },
            "transaction observers read each transaction timestamp");
        require(
            fanout_order.size() == 4U
                && fanout_order[0].signal == transaction_count
                && fanout_order[0].time == 1
                && fanout_order[0].value == "01"
                && fanout_order[1].signal == transaction_count
                && fanout_order[1].time == 2
                && fanout_order[1].value == "10"
                && fanout_order[2].signal == transaction_count
                && fanout_order[2].time == 3
                && fanout_order[2].value == "11"
                && fanout_order[3].signal == value_edge_count
                && fanout_order[3].time == 3
                && fanout_order[3].value == "01",
            "transaction and value-edge fanout retain stable process order");
    }

} // namespace

void test_checked_vhdl_integer_operations()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    const auto integer = [](const std::int32_t value) {
        return PackedLogic4::from_aval_bval(
            32,
            static_cast<std::uint32_t>(value),
            0);
    };
    const auto wide_integer = [](const std::int64_t value) {
        return PackedLogic4::from_aval_bval(
            64, static_cast<std::uint64_t>(value), 0);
    };

    Interpreter interpreter;
    std::array<SignalId, 4> outputs { };
    for (std::size_t index = 0; index < outputs.size(); ++index) {
        outputs[index] = interpreter.add_signal(
            { "top.integer_" + std::to_string(index), integer(0) });
    }

    Interpreter wide_interpreter;
    const auto wide_output = wide_interpreter.add_signal(
        { "top.wide_integer", wide_integer(0) });
    Process wide_process;
    wide_process.id = 0;
    wide_process.name = "checked_wide_integer_success";
    wide_process.register_count = 4;
    wide_process.operations = {
        LoadConstant { 0, wide_integer(INT64_C(4294967296)) },
        LoadConstant { 1, wide_integer(3) },
        IntegerBinary { IntegerBinaryOperator::multiply, 2, 0, 1 },
        IntegerUnary { IntegerUnaryOperator::negate, 3, 2 },
        IntegerCheck {
            3, -INT64_C(12884901888), -INT64_C(12884901888) },
        WriteBlocking { SignalRef::direct(wide_output), 3 },
        Halt { }
    };
    (void)wide_interpreter.add_process(std::move(wide_process));
    require(
        wide_interpreter.run().status == RunStatus::completed
            && wide_interpreter.signal_value(wide_output)
                == wide_integer(-INT64_C(12884901888)),
        "checked 64-bit integer arithmetic preserves values beyond 32 bits");
    Process process;
    process.id = 0;
    process.name = "checked_integer_success";
    process.register_count = 7;
    process.operations = {
        LoadConstant { 0, integer(-5) },
        LoadConstant { 1, integer(3) },
        IntegerBinary { IntegerBinaryOperator::add, 2, 0, 1 },
        IntegerBinary { IntegerBinaryOperator::modulo, 3, 0, 1 },
        IntegerBinary { IntegerBinaryOperator::remainder, 4, 0, 1 },
        IntegerUnary { IntegerUnaryOperator::absolute, 5, 0 },
        IntegerBinary { IntegerBinaryOperator::power, 6, 1, 1 },
        IntegerCheck { 2, -2, 2 },
        WriteBlocking { SignalRef::direct(outputs[0]), 2 },
        WriteBlocking { SignalRef::direct(outputs[1]), 3 },
        WriteBlocking { SignalRef::direct(outputs[2]), 4 },
        WriteBlocking { SignalRef::direct(outputs[3]), 5 },
        Halt { }
    };
    (void)interpreter.add_process(std::move(process));
    require(
        interpreter.run().status == RunStatus::completed,
        "checked integer success process completes");
    const std::array expected { -2, 1, -2, 5 };
    for (std::size_t index = 0; index < outputs.size(); ++index) {
        require(
            interpreter.signal_value(outputs[index])
                == integer(expected[index]),
            "checked integer arithmetic follows VHDL signed semantics");
    }

    const auto expect_failure =
        [&](std::vector<Operation> operations,
            const std::string_view expected_message) {
            Interpreter failing;
            Process candidate;
            candidate.id = 0;
            candidate.name = "checked_integer_failure";
            candidate.register_count = 4;
            candidate.operations = std::move(operations);
            (void)failing.add_process(std::move(candidate));
            try {
                (void)failing.run();
                throw std::runtime_error(
                    "checked VHDL integer failure was not reported");
            } catch (const InterpreterError& error) {
                require(
                    std::string_view { error.what() }.find(expected_message)
                        != std::string_view::npos,
                    "checked VHDL integer failure message");
            }
        };
    expect_failure(
        { LoadConstant {
              0, integer(std::numeric_limits<std::int32_t>::max()) },
            LoadConstant { 1, integer(1) },
            IntegerBinary { IntegerBinaryOperator::add, 2, 0, 1 },
            Halt { } },
        "VHDL integer arithmetic overflow");
    expect_failure(
        { LoadConstant {
              0, wide_integer(std::numeric_limits<std::int64_t>::max()) },
            LoadConstant { 1, wide_integer(1) },
            IntegerBinary { IntegerBinaryOperator::add, 2, 0, 1 },
            Halt { } },
        "VHDL integer arithmetic overflow");
    expect_failure(
        { LoadConstant {
              0, wide_integer(std::numeric_limits<std::int64_t>::min()) },
            IntegerUnary { IntegerUnaryOperator::absolute, 1, 0 },
            Halt { } },
        "VHDL integer arithmetic overflow");
    expect_failure(
        { LoadConstant { 0, integer(7) },
            LoadConstant { 1, integer(0) },
            IntegerBinary { IntegerBinaryOperator::divide, 2, 0, 1 },
            Halt { } },
        "VHDL integer division by zero");
    expect_failure(
        { LoadConstant {
              0, integer(std::numeric_limits<std::int32_t>::min()) },
            IntegerUnary { IntegerUnaryOperator::negate, 1, 0 },
            Halt { } },
        "VHDL integer arithmetic overflow");
    expect_failure(
        { LoadConstant { 0, integer(2) },
            LoadConstant { 1, integer(-1) },
            IntegerBinary { IntegerBinaryOperator::power, 2, 0, 1 },
            Halt { } },
        "VHDL integer exponent must be nonnegative");
    expect_failure(
        { LoadConstant { 0, integer(8) },
            IntegerCheck { 0, -5, 7 },
            Halt { } },
        "VHDL value outside of the INTEGER subtype range -5 to 7 (value 8)");
    auto unknown = integer(0);
    unknown.set(4, Logic4::x);
    expect_failure(
        { LoadConstant { 0, std::move(unknown) },
            IntegerUnary { IntegerUnaryOperator::absolute, 1, 0 },
            Halt { } },
        "VHDL integer operand contains an unknown or high-impedance value");
}

void test_simir_wide_extract_and_concatenate()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter interpreter;
    const auto low = interpreter.add_signal(
        { "top.low", PackedLogic4(2, Logic4::zero) });
    const auto high = interpreter.add_signal(
        { "top.high", PackedLogic4(2, Logic4::zero) });
    const auto joined = interpreter.add_signal(
        { "top.joined", PackedLogic4(69, Logic4::zero) });
    const auto source = "1" + std::string(62, '0') + "XZ";

    Process process;
    process.id = 0;
    process.name = "wide_extract_and_concatenate";
    process.register_count = 4;
    process.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string(source) },
        Extract { 1, 0, 0, 2 },
        WriteBlocking { SignalRef::direct(low), 1 },
        Extract { 2, 0, 63, 2 },
        WriteBlocking { SignalRef::direct(high), 2 },
        Concatenate { 3, { 0, 2, 1 }, 69 },
        WriteBlocking { SignalRef::direct(joined), 3 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(process));

    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed,
        "wide extract and concatenate process completes");
    require(
        interpreter.signal_value(low).to_msb_string() == "XZ"
            && interpreter.signal_value(high).to_msb_string() == "10",
        "wide extraction crosses normalized packed positions");
    require(
        interpreter.signal_value(joined).to_msb_string()
            == source + "10XZ",
        "wide concatenation preserves source operand order");
}

void test_simir_insert_and_partial_writes()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter interpreter;
    const auto inserted = interpreter.add_signal(
        { "top.inserted", PackedLogic4(8, Logic4::zero) });
    const auto blocking = interpreter.add_signal(
        { "top.blocking", PackedLogic4(8, Logic4::zero) });
    const auto updated = interpreter.add_signal(
        { "top.updated", PackedLogic4::from_msb_string("11110000") });
    const auto ordered = interpreter.add_signal(
        { "top.ordered", PackedLogic4(8, Logic4::zero) });
    const auto intervening = interpreter.add_signal(
        { "top.intervening", PackedLogic4(8, Logic4::zero) });
    const auto delayed = interpreter.add_signal(
        { "top.delayed", PackedLogic4::from_msb_string("10101010") });
    const auto wide = interpreter.add_signal(
        { "top.wide", PackedLogic4(70, Logic4::zero) });
    const auto wide_partial = interpreter.add_signal(
        { "top.wide_partial", PackedLogic4(70, Logic4::zero) });

    Process process;
    process.id = 0;
    process.name = "insert_and_partial_writes";
    process.register_count = 8;
    process.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string("00000000") },
        LoadConstant { 1, PackedLogic4::from_msb_string("XZ") },
        Insert { 0, 0, 1, 3 },
        WriteBlocking { SignalRef::direct(inserted), 0 },
        LoadConstant { 2, PackedLogic4::from_msb_string("11") },
        WriteBlockingSlice { SignalRef::direct(blocking), 2, 0 },
        LoadConstant { 3, PackedLogic4::from_msb_string("10") },
        WriteBlockingSlice { SignalRef::direct(blocking), 3, 2 },
        WriteUpdateSlice { SignalRef::direct(updated), 2, 0 },
        LoadConstant { 4, PackedLogic4::from_msb_string("00") },
        WriteUpdateSlice { SignalRef::direct(updated), 4, 4 },
        WriteUpdateSlice { SignalRef::direct(ordered), 2, 0 },
        LoadConstant { 5, PackedLogic4::from_msb_string("10101010") },
        WriteUpdate { SignalRef::direct(ordered), 5 },
        WriteUpdateSlice { SignalRef::direct(ordered), 1, 4 },
        WriteUpdateSlice { SignalRef::direct(intervening), 2, 0 },
        WriteBlocking { SignalRef::direct(intervening), 5 },
        WriteUpdateSlice { SignalRef::direct(intervening), 1, 4 },
        WriteAfterSlice { SignalRef::direct(delayed), 1, 2, 5 },
        WriteAfterSlice { SignalRef::direct(delayed), 3, 4, 5 },
        LoadConstant { 6, PackedLogic4(70, Logic4::zero) },
        LoadConstant { 7, PackedLogic4::from_msb_string("XZ10") },
        Insert { 6, 6, 7, 64 },
        WriteBlocking { SignalRef::direct(wide), 6 },
        WriteUpdateSlice { SignalRef::direct(wide_partial), 7, 64 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(process));

    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed && result.time == 5,
        "partial-write process completes after its delayed updates");
    require(
        interpreter.signal_value(inserted).to_msb_string()
            == "000XZ000",
        "Insert replaces only its normalized destination range");
    require(
        interpreter.signal_value(blocking).to_msb_string()
            == "00001011",
        "blocking partial writes observe prior active-phase writes");
    require(
        interpreter.signal_value(updated).to_msb_string()
            == "11000011",
        "disjoint update writes merge in stable source order");
    require(
        interpreter.signal_value(ordered).to_msb_string()
            == "10XZ1010",
        "whole and partial updates obey last-assignment ordering");
    require(
        interpreter.signal_value(intervening).to_msb_string()
            == "10XZ1011",
        "partial updates merge at commit after intervening blocking writes");
    require(
        interpreter.signal_value(delayed).to_msb_string()
            == "1010XZ10",
        "same-time delayed partial writes merge during the update phase");
    require(
        interpreter.signal_value(wide).to_msb_string()
            == "00XZ10" + std::string(64, '0'),
        "wide Insert retains packed bits outside the selected range");
    require(
        interpreter.signal_value(wide_partial).to_msb_string()
            == "00XZ10" + std::string(64, '0'),
        "wide partial update uses the arbitrary-width kernel");
}

void test_simir_dynamic_packed_indices()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    const auto integer = [](const std::int32_t value) {
        return PackedLogic4::from_aval_bval(
            32, static_cast<std::uint32_t>(value), 0);
    };

    Interpreter interpreter;
    const auto descending = interpreter.add_signal(
        { "top.dynamic.descending", PackedLogic4(1, Logic4::zero) });
    const auto ascending = interpreter.add_signal(
        { "top.dynamic.ascending",
            PackedLogic4::from_logic9_msb_string("X"),
            ResolutionKind::none,
            ValueKind::logic9 });
    const auto inserted = interpreter.add_signal(
        { "top.dynamic.inserted",
            PackedLogic4::from_logic9_msb_string("00000000"),
            ResolutionKind::none,
            ValueKind::logic9 });
    const auto blocking = interpreter.add_signal(
        { "top.dynamic.blocking", PackedLogic4(8, Logic4::zero) });
    const auto updated = interpreter.add_signal(
        { "top.dynamic.updated", PackedLogic4(8, Logic4::zero) });
    const auto delayed = interpreter.add_signal(
        { "top.dynamic.delayed", PackedLogic4(8, Logic4::zero) });
    const auto inertial = interpreter.add_signal(
        { "top.dynamic.inertial", PackedLogic4(8, Logic4::zero) });
    const auto projected = interpreter.add_signal(
        { "top.dynamic.projected",
            PackedLogic4::from_logic9_msb_string("00000000"),
            ResolutionKind::none,
            ValueKind::logic9 });
    const auto waveform = interpreter.add_signal(
        { "top.dynamic.waveform",
            PackedLogic4::from_logic9_msb_string("00000000"),
            ResolutionKind::none,
            ValueKind::logic9 });
    const auto wide_inertial = interpreter.add_signal(
        { "top.dynamic.wide_inertial", PackedLogic4(257, Logic4::zero) });
    const auto wide_source = "1" + std::string(127, '0') + "X";

    Process process;
    process.id = 0;
    process.name = "dynamic_packed_indices";
    process.register_count = 17;
    process.register_value_kinds.assign(
        process.register_count, ValueKind::logic4);
    process.register_value_kinds[0] = ValueKind::logic9;
    process.register_value_kinds[4] = ValueKind::logic9;
    process.register_value_kinds[5] = ValueKind::logic9;
    process.register_value_kinds[13] = ValueKind::logic9;
    process.register_value_kinds[14] = ValueKind::logic9;
    process.operations = {
        LoadConstant {
            0,
            PackedLogic4::from_logic9_msb_string("UX01ZWLH") },
        LoadConstant { 1, integer(5) },
        DynamicExtract { 2, 0, DynamicIndex { 1, 7, 0, 0 } },
        WriteBlocking { SignalRef::direct(descending), 2 },
        LoadConstant { 3, integer(3) },
        DynamicExtract { 4, 0, DynamicIndex { 3, 3, 10, 0 } },
        WriteBlocking { SignalRef::direct(ascending), 4 },
        LoadConstant {
            5, PackedLogic4::from_logic9_msb_string("H") },
        DynamicInsert { 0, 0, 5, DynamicIndex { 3, -2, 5, 0 } },
        WriteBlocking { SignalRef::direct(inserted), 0 },
        LoadConstant { 6, PackedLogic4::from_msb_string("1") },
        LoadConstant { 7, integer(6) },
        WriteBlockingDynamicSlice {
            SignalRef::direct(blocking), 6, DynamicIndex { 7, 7, 0, 0 } },
        LoadConstant { 8, integer(5) },
        WriteUpdateDynamicSlice {
            SignalRef::direct(updated), 6, DynamicIndex { 8, 7, 0, 0 } },
        LoadConstant { 9, integer(4) },
        WriteAfterDynamicSlice {
            SignalRef::direct(delayed), 6, DynamicIndex { 9, 7, 0, 0 }, 3 },
        LoadConstant { 10, integer(3) },
        WriteInertialDynamicSlice {
            SignalRef::direct(inertial),
            6,
            DynamicIndex { 10, 7, 0, 0 },
            TransitionDelays { 2, 2, 2 } },
        LoadConstant { 11, integer(2) },
        WriteProjectedDynamicSlice {
            SignalRef::direct(projected),
            5,
            DynamicIndex { 11, 7, 0, 0 },
            1,
            0,
            ProjectedDelayMode::transport },
        LoadConstant { 12, integer(1) },
        LoadConstant {
            13, PackedLogic4::from_logic9_msb_string("L") },
        LoadConstant {
            14, PackedLogic4::from_logic9_msb_string("H") },
        WriteProjectedWaveformDynamicSlice {
            SignalRef::direct(waveform),
            {
                ProjectedWaveformElement { 13, 1 },
                ProjectedWaveformElement { 14, 4 },
            },
            DynamicIndex { 12, 7, 0, 0 },
            0,
            ProjectedDelayMode::transport },
        LoadConstant {
            15, PackedLogic4::from_msb_string(wide_source) },
        LoadConstant { 16, integer(64) },
        WriteInertialDynamicPartSlice {
            SignalRef::direct(wide_inertial),
            15,
            DynamicPartIndex { 16, 256, 0, 0, 129, true, true },
            TransitionDelays { 3, 3, 3 } },
        Halt { },
    };
    (void)interpreter.add_process(std::move(process));

    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed && result.time == 4,
        "dynamic packed-index process completes after timed writes");
    require(
        interpreter.signal_value(descending).to_msb_string() == "0",
        "dynamic extraction follows a descending source range");
    require(
        interpreter.signal_value(ascending).to_msb_string() == "U",
        "dynamic extraction follows an ascending source range");
    require(
        interpreter.signal_value(inserted).to_msb_string()
            == "UX01ZHLH",
        "dynamic Logic9 insertion changes only the normalized element");
    require(
        interpreter.signal_value(blocking).to_msb_string()
                == "01000000"
            && interpreter.signal_value(updated).to_msb_string()
                == "00100000"
            && interpreter.signal_value(delayed).to_msb_string()
                == "00010000"
            && interpreter.signal_value(inertial).to_msb_string()
                == "00001000",
        "dynamic immediate, update, delayed, and inertial writes use "
        "captured offsets");
    require(
        interpreter.signal_value(projected).to_msb_string()
            == "00000H00",
        "dynamic projected Logic9 write preserves the exact element state");
    require(
        interpreter.signal_value(waveform).to_msb_string()
            == "000000H0",
        "dynamic projected Logic9 waveform preserves exact element states");
    require(
        interpreter.signal_value(wide_inertial).to_msb_string()
            == std::string(64, '0') + wide_source
                + std::string(64, '0'),
        "wide indexed part-select inertial write preserves all source bits");

    const auto expect_invalid_read =
        [&](PackedLogic4 index) {
            Interpreter candidate_interpreter;
            const auto observed = candidate_interpreter.add_signal(
                { "top.dynamic.invalid", PackedLogic4(1, Logic4::zero) });
            Process candidate;
            candidate.name = "dynamic_index_invalid_read";
            candidate.register_count = 3;
            candidate.operations = {
                LoadConstant {
                    0, PackedLogic4::from_msb_string("1010") },
                LoadConstant { 1, std::move(index) },
                DynamicExtract {
                    2, 0, DynamicIndex { 1, 3, 0, 0 } },
                WriteBlocking { SignalRef::direct(observed), 2 },
                Halt { }
            };
            (void)candidate_interpreter.add_process(std::move(candidate));
            const auto candidate_result = candidate_interpreter.run();
            require(
                candidate_result.status == RunStatus::completed
                    && candidate_interpreter.signal_value(observed)
                        .to_msb_string() == "X",
                "invalid dynamic packed read produces X");
        };
    expect_invalid_read(integer(4));
    auto unknown = integer(0);
    unknown.set(0, Logic4::x);
    expect_invalid_read(std::move(unknown));
}

void test_simir_force_release()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter interpreter;
    const auto signal = interpreter.add_signal(
        { "top.forced", PackedLogic4::from_msb_string("0") });
    interpreter.force_signal(signal, PackedLogic4::from_msb_string("1"));
    require(interpreter.signal_is_forced(signal), "force state");
    interpreter.deposit_signal(signal, PackedLogic4::from_msb_string("0"));
    require(interpreter.signal_value(signal).to_msb_string() == "1",
        "force must mask underlying deposits");
    interpreter.release_signal(signal);
    require(!interpreter.signal_is_forced(signal), "release state");
    require(interpreter.signal_value(signal).to_msb_string() == "0",
        "release must publish the last underlying value");

    const auto selected = interpreter.add_signal(
        { "top.selected_force", PackedLogic4::from_msb_string("1010") });
    interpreter.force_signal_slice(
        selected, PackedLogic4::from_msb_string("11"), 1);
    require(
        interpreter.signal_value(selected).to_msb_string() == "1110",
        "selected force must preserve surrounding driven bits");
    interpreter.deposit_signal(
        selected, PackedLogic4::from_msb_string("0001"));
    require(
        interpreter.signal_value(selected).to_msb_string() == "0111",
        "selected force must mask only its region over new driver values");
    interpreter.release_signal_slice(selected, 2, 1);
    require(
        interpreter.signal_is_forced(selected)
            && interpreter.signal_value(selected).to_msb_string() == "0011",
        "partial release must reveal only the released driven bit");
    interpreter.release_signal_slice(selected, 1, 1);
    require(
        !interpreter.signal_is_forced(selected)
            && interpreter.signal_value(selected).to_msb_string() == "0001",
        "final selected release must reveal the complete underlying value");
}

void test_simir_assign_is_not_force()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    // A procedural continuous assign (IEEE 1364-2005 9.3.1) is not a force
    // (9.3.2): it sets the assigned state, never the forced one, until a
    // force lies over it.
    Interpreter interpreter;
    const auto signal = interpreter.add_signal(
        { "top.assigned", PackedLogic4::from_msb_string("0000") });
    require(!interpreter.signal_is_assigned(signal)
            && !interpreter.signal_is_forced(signal),
        "a plain register is neither assigned nor forced");
    interpreter.assign_signal(signal, PackedLogic4::from_msb_string("0101"));
    require(interpreter.signal_is_assigned(signal)
            && !interpreter.signal_is_forced(signal)
            && interpreter.signal_has_override(signal)
            && interpreter.signal_value(signal).to_msb_string() == "0101",
        "an assigned register is assigned, not forced");
    interpreter.force_signal_slice(
        signal, PackedLogic4::from_msb_string("1"), 3);
    require(interpreter.signal_is_assigned(signal)
            && interpreter.signal_is_forced(signal)
            && interpreter.signal_value(signal).to_msb_string() == "1101",
        "a force over an assign is forced and assigned");
    interpreter.release_signal(signal);
    require(interpreter.signal_is_assigned(signal)
            && !interpreter.signal_is_forced(signal)
            && interpreter.signal_value(signal).to_msb_string() == "0101",
        "releasing the force leaves the assign");
    interpreter.deassign_signal(signal);
    require(!interpreter.signal_is_assigned(signal)
            && !interpreter.signal_is_forced(signal)
            && !interpreter.signal_has_override(signal),
        "a deassigned register is neither assigned nor forced");
}

void test_simir_event_alias_lifecycle()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter interpreter;
    Signal first_signal {
        "event_alias.first", PackedLogic4::from_msb_string("0")
    };
    first_signal.event_variable = true;
    const auto first = interpreter.add_signal(std::move(first_signal));
    Signal replacement_signal {
        "event_alias.replacement", PackedLogic4::from_msb_string("0")
    };
    replacement_signal.event_variable = true;
    const auto replacement = interpreter.add_signal(
        std::move(replacement_signal));
    Signal alias_signal {
        "event_alias.alias", PackedLogic4::from_msb_string("0")
    };
    alias_signal.event_variable = true;
    const auto alias = interpreter.add_signal(std::move(alias_signal));
    const auto after_rebind = interpreter.add_signal(
        { "event_alias.after_rebind", PackedLogic4::from_msb_string("0") });
    const auto after_stale_identity = interpreter.add_signal(
        { "event_alias.after_stale_identity",
            PackedLogic4::from_msb_string("1") });
    const auto after_clear = interpreter.add_signal(
        { "event_alias.after_clear", PackedLogic4::from_msb_string("0") });
    const auto cleared_triggered = interpreter.add_signal(
        { "event_alias.cleared_triggered",
            PackedLogic4::from_msb_string("1") });

    Process waiter;
    waiter.id = 0;
    waiter.name = "event_alias_rebinding_waiter";
    waiter.register_count = 1;
    waiter.operations = {
        EventAlias { SignalRef::direct(alias), SignalRef::direct(first), true },
        WaitOn { { SignalRef::direct(alias) } },
        EventAlias { SignalRef::direct(alias), SignalRef::direct(replacement), true },
        WaitOn { { SignalRef::direct(alias) } },
        ReadSignal { 0, SignalRef::direct(alias) },
        WriteBlocking { SignalRef::direct(after_rebind), 0 },
        EventAlias { SignalRef::direct(alias), SignalRef::direct(0U), false },
        WaitOn { { SignalRef::direct(replacement) } },
        EventTriggered { 0, SignalRef::direct(alias) },
        WriteBlocking { SignalRef::direct(cleared_triggered), 0 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(waiter));

    Process observer;
    observer.id = 1;
    observer.name = "event_alias_stale_identity_observer";
    observer.register_count = 1;
    observer.operations = {
        WaitFor { 3 },
        ReadSignal { 0, SignalRef::direct(alias) },
        WriteBlocking { SignalRef::direct(after_stale_identity), 0 },
        WaitFor { 3 },
        ReadSignal { 0, SignalRef::direct(alias) },
        WriteBlocking { SignalRef::direct(after_clear), 0 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(observer));

    Process driver;
    driver.id = 2;
    driver.name = "event_alias_lifecycle_driver";
    driver.register_count = 2;
    driver.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string("0") },
        LoadConstant { 1, PackedLogic4::from_msb_string("1") },
        WaitFor { 1 },
        WriteBlocking { SignalRef::direct(first), 0 },
        WaitFor { 1 },
        WriteBlocking { SignalRef::direct(first), 1 },
        WaitFor { 2 },
        WriteBlocking { SignalRef::direct(replacement), 1 },
        WaitFor { 1 },
        WriteBlocking { SignalRef::direct(replacement), 0 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(driver));

    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed && result.time == 6
            && interpreter.signal_value(after_rebind).to_msb_string() == "1"
            && interpreter.signal_value(after_stale_identity)
                   .to_msb_string() == "0"
            && interpreter.signal_value(after_clear).to_msb_string() == "1"
            && interpreter.signal_value(cleared_triggered)
                   .to_msb_string() == "0",
        "event alias membership must follow rebinding, reject stale identities, and clear null aliases");
}

void test_simir_event_alias_static_fanout_order_and_rearm()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter interpreter;
    Signal source_signal {
        "event_alias_static.source", PackedLogic4::from_msb_string("0")
    };
    source_signal.event_variable = true;
    const auto source = interpreter.add_signal(std::move(source_signal));
    Signal alias_signal {
        "event_alias_static.alias", PackedLogic4::from_msb_string("0")
    };
    alias_signal.event_variable = true;
    const auto alias = interpreter.add_signal(std::move(alias_signal));

    struct OutputEvent {
        ProcessId process { };
        SimulationTick time { };
        std::string text;
    };
    std::vector<OutputEvent> events;
    interpreter.set_output_hook(
        [&events](
            const ProcessId process,
            const std::string_view text,
            const bool,
            const SimulationTick time,
            const std::uint64_t) {
            events.push_back({ process, time, std::string { text } });
        });

    Process driver;
    driver.id = 0;
    driver.name = "event_alias_static_driver";
    driver.register_count = 2;
    driver.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string("1") },
        LoadConstant { 1, PackedLogic4::from_msb_string("0") },
        EventAlias { SignalRef::direct(alias), SignalRef::direct(source), true },
        WaitFor { 1 },
        WriteBlocking { SignalRef::direct(source), 0 },
        WaitFor { 1 },
        WriteBlocking { SignalRef::direct(source), 1 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(driver));

    Process first_waiter;
    first_waiter.id = 1;
    first_waiter.name = "event_alias_static_first_waiter";
    first_waiter.static_sensitivity.push_back({ alias, EdgeKind::any });
    first_waiter.operations = {
        WaitSensitivity { },
        Display { "alias.first.first_wake", true },
        WaitSensitivity { },
        Display { "alias.first.second_wake", true },
        Halt { },
    };
    (void)interpreter.add_process(std::move(first_waiter));

    Process second_waiter;
    second_waiter.id = 2;
    second_waiter.name = "event_alias_static_second_waiter";
    second_waiter.static_sensitivity.push_back({ alias, EdgeKind::any });
    second_waiter.operations = {
        WaitSensitivity { },
        Display { "alias.second.first_wake", true },
        WaitSensitivity { },
        Display { "alias.second.second_wake", true },
        Halt { },
    };
    (void)interpreter.add_process(std::move(second_waiter));

    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed && result.time == 2
            && events.size() == 4U
            && events[0].process == 1U && events[0].time == 1U
            && events[0].text == "alias.first.first_wake"
            && events[1].process == 2U && events[1].time == 1U
            && events[1].text == "alias.second.first_wake"
            && events[2].process == 1U && events[2].time == 2U
            && events[2].text == "alias.first.second_wake"
            && events[3].process == 2U && events[3].time == 2U
            && events[3].text == "alias.second.second_wake",
        "event alias commits must wake and rearm static waiters in process order");
}

void test_simir_wait_order()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    test_simir_event_alias_lifecycle();
    test_simir_event_alias_static_fanout_order_and_rearm();

    {
        Interpreter interpreter;
        Signal first_signal {
            "order.first", PackedLogic4::from_msb_string("0")
        };
        first_signal.event_variable = true;
        const auto first = interpreter.add_signal(std::move(first_signal));
        Signal second_signal {
            "order.second", PackedLogic4::from_msb_string("0")
        };
        second_signal.event_variable = true;
        const auto second = interpreter.add_signal(std::move(second_signal));
        const auto observed = interpreter.add_signal(
            { "order.success", PackedLogic4::from_msb_string("0") });

        Process waiter;
        waiter.id = 0;
        waiter.name = "wait_order_success";
        waiter.register_count = 1;
        waiter.operations = {
            WaitOrder { { SignalRef::direct(first), SignalRef::direct(second), SignalRef::direct(first) }, 0 },
            WriteBlocking { SignalRef::direct(observed), 0 },
            Halt { },
        };
        (void)interpreter.add_process(std::move(waiter));

        Process driver;
        driver.id = 1;
        driver.name = "wait_order_success_driver";
        driver.register_count = 2;
        driver.operations = {
            LoadConstant { 0, PackedLogic4::from_msb_string("1") },
            LoadConstant { 1, PackedLogic4::from_msb_string("0") },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(first), 0 },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(second), 0 },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(first), 1 },
            Halt { },
        };
        (void)interpreter.add_process(std::move(driver));

        const auto result = interpreter.run();
        require(
            result.status == RunStatus::completed
                && result.time == 3
                && interpreter.signal_value(observed).to_msb_string()
                    == "1",
            "wait_order accepts source-order triggers including repeated events");
    }

    {
        Interpreter interpreter;
        Signal first_signal {
            "order.first", PackedLogic4::from_msb_string("0")
        };
        first_signal.event_variable = true;
        const auto first = interpreter.add_signal(std::move(first_signal));
        Signal second_signal {
            "order.second", PackedLogic4::from_msb_string("0")
        };
        second_signal.event_variable = true;
        const auto second = interpreter.add_signal(std::move(second_signal));
        Signal third_signal {
            "order.third", PackedLogic4::from_msb_string("0")
        };
        third_signal.event_variable = true;
        const auto third = interpreter.add_signal(std::move(third_signal));
        const auto observed = interpreter.add_signal(
            { "order.failure", PackedLogic4::from_msb_string("1") });

        Process waiter;
        waiter.id = 0;
        waiter.name = "wait_order_failure";
        waiter.register_count = 1;
        waiter.operations = {
            WaitOrder { { SignalRef::direct(first), SignalRef::direct(second), SignalRef::direct(third) }, 0 },
            WriteBlocking { SignalRef::direct(observed), 0 },
            Halt { },
        };
        (void)interpreter.add_process(std::move(waiter));

        Process driver;
        driver.id = 1;
        driver.name = "wait_order_failure_driver";
        driver.register_count = 1;
        driver.operations = {
            LoadConstant { 0, PackedLogic4::from_msb_string("1") },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(first), 0 },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(third), 0 },
            Halt { },
        };
        (void)interpreter.add_process(std::move(driver));

        const auto result = interpreter.run();
        require(
            result.status == RunStatus::completed
                && result.time == 2
                && interpreter.signal_value(observed).to_msb_string()
                    == "0",
            "wait_order reports an out-of-order listed event");
    }

    {
        Interpreter interpreter;
        Signal event_signal {
            "order.rearmed_event", PackedLogic4::from_msb_string("0")
        };
        event_signal.event_variable = true;
        const auto event = interpreter.add_signal(std::move(event_signal));
        const auto observed = interpreter.add_signal(
            { "order.rearmed_success", PackedLogic4::from_msb_string("0") });

        Process waiter;
        waiter.id = 0;
        waiter.name = "wait_order_rearmed_registration";
        waiter.register_count = 1;
        waiter.operations = {
            WaitOn { { SignalRef::direct(event) } },
            WaitOrder { { SignalRef::direct(event), SignalRef::direct(event) }, 0 },
            WriteBlocking { SignalRef::direct(observed), 0 },
            Halt { },
        };
        (void)interpreter.add_process(std::move(waiter));

        Process keeper;
        keeper.id = 1;
        keeper.name = "wait_order_registration_keeper";
        keeper.operations = {
            WaitOn { { SignalRef::direct(event) } },
            Halt { },
        };
        (void)interpreter.add_process(std::move(keeper));

        Process driver;
        driver.id = 2;
        driver.name = "wait_order_rearmed_registration_driver";
        driver.register_count = 1;
        driver.operations = {
            LoadConstant { 0, PackedLogic4::from_msb_string("1") },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(event), 0 },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(event), 0 },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(event), 0 },
            Halt { },
        };
        (void)interpreter.add_process(std::move(driver));

        const auto result = interpreter.run();
        require(
            result.status == RunStatus::completed
                && result.time == 3
                && interpreter.signal_value(observed).to_msb_string() == "1",
            "a removed WaitOn registration must not count twice after a WaitOrder rearm");
    }

    verify_simir_transaction_sensitive_fanout();
}

void test_simir_postponed_process_ordering()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    // SystemVerilog regions (IEEE 1800-2023 4.4); a generic-domain postponed
    // process runs during initialization like a VHDL one (IEEE 1076-2019
    // 14.7.5.2).
    Interpreter interpreter;
    Process active;
    active.id = 0;
    active.name = "active";
    active.scheduling_domain = ProcessSchedulingDomain::systemverilog;
    active.operations = { Display { "active", true }, Halt { } };
    (void)interpreter.add_process(std::move(active));

    Process observed;
    observed.id = 1;
    observed.name = "observed";
    observed.scheduling_domain = ProcessSchedulingDomain::systemverilog;
    observed.observed = true;
    observed.operations = { Display { "observed", true }, Halt { } };
    (void)interpreter.add_process(std::move(observed));

    Process reactive;
    reactive.id = 2;
    reactive.name = "reactive";
    reactive.scheduling_domain = ProcessSchedulingDomain::systemverilog;
    reactive.reactive = true;
    reactive.operations = { Display { "reactive", true }, Halt { } };
    (void)interpreter.add_process(std::move(reactive));

    Process postponed;
    postponed.id = 3;
    postponed.name = "postponed";
    postponed.scheduling_domain = ProcessSchedulingDomain::systemverilog;
    postponed.postponed = true;
    postponed.operations = { Display { "postponed", true }, Halt { } };
    (void)interpreter.add_process(std::move(postponed));

    struct Event {
        std::string text;
        SchedulerPhase phase { SchedulerPhase::active };
    };
    std::vector<Event> events;
    interpreter.set_output_hook(
        [&events, &interpreter](
            const ProcessId,
            const std::string_view text,
            const bool,
            const SimulationTick,
            const std::uint64_t) {
            events.push_back(
                { std::string { text },
                    interpreter.scheduler()
                        .current_phase()
                        .value_or(SchedulerPhase::active) });
        });
    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed
            && events.size() == 4
            && events[0].text == "active"
            && events[0].phase == SchedulerPhase::active
            && events[1].text == "observed"
            && events[1].phase == SchedulerPhase::observed
            && events[2].text == "reactive"
            && events[2].phase == SchedulerPhase::reactive
            && events[3].text == "postponed"
            && events[3].phase == SchedulerPhase::postponed,
        "processes must execute in active, observed, reactive, postponed order");

    Interpreter malformed;
    Process incompatible;
    incompatible.id = 0;
    incompatible.name = "observed_and_reactive";
    incompatible.observed = true;
    incompatible.reactive = true;
    incompatible.operations = { Halt { } };
    bool rejected = false;
    try {
        (void)malformed.add_process(std::move(incompatible));
    } catch (const std::invalid_argument& error) {
        rejected = std::string_view { error.what() }.find(
                       "multiple scheduling regions")
            != std::string_view::npos;
    }
    require(rejected, "incompatible process scheduling phases must be rejected");

    Interpreter split_region;
    Process assertion;
    assertion.id = 0;
    assertion.name = "observed_then_reactive";
    assertion.observed = true;
    assertion.operations = {
        WaitRegion { SchedulerPhase::reactive },
        Display { "reactive-action", true },
        Halt { }
    };
    (void)split_region.add_process(std::move(assertion));
    std::optional<SchedulerPhase> action_phase;
    split_region.set_output_hook(
        [&](const ProcessId, const std::string_view text, const bool,
            const SimulationTick, const std::uint64_t) {
            if (text == "reactive-action") {
                action_phase = split_region.scheduler().current_phase();
            }
        });
    require(
        split_region.run().status == RunStatus::completed
            && action_phase == SchedulerPhase::reactive,
        "an observed process must resume its action in the reactive region");

    Interpreter coverage_runtime;
    const auto wide_sample = PackedLogic4::from_msb_string(
        "1" + std::string(63, '0') + "X"
        + std::string(63, '0') + "Z10101010");
    Process sampler;
    sampler.id = 0;
    sampler.name = "coverage_sampler";
    sampler.register_count = 2;
    sampler.operations = {
        LoadConstant { 0, wide_sample },
        CoverageSample { "work.sample@wide", { 0 }, { 137 }, { 1 },
            { frontend::SystemVerilogScalarKind::None },
            CoverageSampleTrigger::procedural, { } },
        CoverageQuery { 0, CoverageQueryKind::overall_type },
        CoverageQuery { 1, CoverageQueryKind::covergroup_instance,
            "work.sample@wide#0" },
        Halt { }
    };
    (void)coverage_runtime.add_process(std::move(sampler));
    std::size_t coverage_samples { };
    std::size_t coverage_queries { };
    const auto coverage_query_payload = encode_systemverilog_scalar_payload(
        SystemVerilogScalarValue::real(43.75));
    const auto instance_coverage_query_payload
        = encode_systemverilog_scalar_payload(
            SystemVerilogScalarValue::real(37.5));
    require(
        static_cast<bool>(coverage_query_payload)
            && static_cast<bool>(instance_coverage_query_payload),
        "coverage query fixture must have a canonical real payload");
    coverage_runtime.set_coverage_sample_hook(
        [&](const std::string_view identity,
            const std::span<const PackedLogic4> actuals,
            const std::span<const std::uint8_t> signed_actuals,
            const std::span<const frontend::SystemVerilogScalarKind> scalar_kinds,
            const std::span<const std::vector<std::uint64_t>> enum_values,
            const CoverageSampleTrigger trigger, SimulationTick, std::uint64_t) {
            require(enum_values.empty(), "a non-enumeration sample carries no named values");
            require(
                identity == "work.sample@wide"
                    && actuals.size() == 1
                    && actuals.front() == wide_sample
                    && signed_actuals.size() == 1
                    && signed_actuals.front() == 1U
                    && scalar_kinds.size() == 1
                    && scalar_kinds.front()
                        == frontend::SystemVerilogScalarKind::None
                    && trigger == CoverageSampleTrigger::procedural,
                "coverage sample boundary must preserve exact wide metadata");
            ++coverage_samples;
        });
    coverage_runtime.set_coverage_query_hook([&](
        const fsim::runtime::simir::CoverageQuery& query, std::uint64_t) {
        ++coverage_queries;
        require(query.item == 0U
                && (query.kind == CoverageQueryKind::covergroup_instance
                        ? query.identity == "work.sample@wide#0"
                        : query.identity.empty()),
            "coverage query boundary must preserve the queried identity");
        return query.kind == CoverageQueryKind::covergroup_instance
            ? instance_coverage_query_payload.value
            : coverage_query_payload.value;
    });
    require(
        coverage_runtime.run().status == RunStatus::completed
            && coverage_samples == 1
            && coverage_queries == 2,
        "coverage sample and both query boundaries must execute exactly once");

    {
        Interpreter re_nba_runtime;
        const auto signal = re_nba_runtime.add_signal(
            { "program.re_nba", PackedLogic4::from_msb_string("0") });
        Process program;
        program.id = 0U;
        program.name = "program_re_nba_origin";
        program.scheduling_domain
            = ProcessSchedulingDomain::systemverilog;
        program.reactive = true;
        program.register_count = 1U;
        program.operations = {
            LoadConstant { 0U, PackedLogic4::from_msb_string("1") },
            WriteAfter {
                SignalRef::direct(signal), 0U, 1U,
                SignalUpdateDomain::systemverilog_nba },
            WaitFor { 1U },
            Display { "reactive", true },
            WaitFor { 0U },
            Display { "re-inactive", true },
            Halt { },
        };
        (void)re_nba_runtime.add_process(std::move(program));

        struct Observation {
            std::string text;
            std::string value;
            SchedulerPhase phase { SchedulerPhase::active };
            bool operator==(const Observation&) const = default;
        };
        struct Change {
            SimulationTick time { };
            std::string value;
            SchedulerPhase phase { SchedulerPhase::active };
            bool operator==(const Change&) const = default;
        };
        std::vector<Observation> observations;
        std::vector<Change> changes;
        re_nba_runtime.set_output_hook(
            [&](const ProcessId,
                const std::string_view text,
                const bool,
                const SimulationTick,
                const std::uint64_t) {
                observations.push_back({
                    std::string { text },
                    re_nba_runtime.signal_value(signal).to_msb_string(),
                    re_nba_runtime.scheduler().current_phase().value_or(
                        SchedulerPhase::active),
                });
            });
        re_nba_runtime.set_signal_change_hook(
            [&](const SignalId changed,
                const PackedLogic4& value,
                const SimulationTick time) {
                if (changed != signal) {
                    return;
                }
                changes.push_back({
                    time,
                    value.to_msb_string(),
                    re_nba_runtime.scheduler().current_phase().value_or(
                        SchedulerPhase::active),
                });
            });

        require(
            re_nba_runtime.run().status == RunStatus::completed
                && observations
                    == std::vector<Observation> {
                        { "reactive", "0", SchedulerPhase::reactive },
                        { "re-inactive", "0", SchedulerPhase::re_inactive },
                    }
                && changes
                    == std::vector<Change> {
                        { 1U, "1", SchedulerPhase::re_update },
                    },
            "a program's delayed NBA remains pending through Reactive and "
            "Re-Inactive before publishing in Re-NBA");
    }
}

void test_simir_design_stop_identity()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter design_stop;
    Process process;
    process.id = 0;
    process.name = "finisher";
    process.operations.emplace_back(Stop { });
    (void)design_stop.add_process(std::move(process));
    require(
        !design_stop.stopped_by_design(),
        "design-stop identity must start clear");
    const auto result = design_stop.run();
    require(
        result.status == RunStatus::stopped
            && design_stop.stopped_by_design(),
        "Stop must be distinguishable from an external scheduler stop");

    Interpreter external_stop;
    external_stop.scheduler().request_stop();
    require(
        external_stop.run().status == RunStatus::stopped
            && !external_stop.stopped_by_design(),
        "external stop must not masquerade as language-level completion");
}

void test_simir_pause_resume_lifecycle()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter interpreter;
    const auto before = interpreter.add_signal(
        { "top.before", PackedLogic4::from_msb_string("0") });
    const auto after = interpreter.add_signal(
        { "top.after", PackedLogic4::from_msb_string("0") });
    const auto final_hit = interpreter.add_signal(
        { "top.final_hit", PackedLogic4::from_msb_string("0") });

    Process initial;
    initial.id = 0;
    initial.name = "initial";
    initial.register_count = 1;
    initial.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string("1") },
        WriteBlocking { SignalRef::direct(before), 0 },
        Pause { },
        WriteBlocking { SignalRef::direct(after), 0 },
        Halt { }
    };
    (void)interpreter.add_process(std::move(initial));

    Process final;
    final.id = 1;
    final.name = "final";
    final.register_count = 1;
    final.initialize = false;
    final.final = true;
    final.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string("1") },
        WriteBlocking { SignalRef::direct(final_hit), 0 },
        Halt { }
    };
    (void)interpreter.add_process(std::move(final));

    const auto paused = interpreter.run();
    require(
        paused.status == RunStatus::stopped
            && !interpreter.stopped_by_design()
            && interpreter.signal_value(before).to_msb_string() == "1"
            && interpreter.signal_value(after).to_msb_string() == "0"
            && interpreter.signal_value(final_hit).to_msb_string() == "0",
        "Pause must stop externally before its continuation or finals run");

    interpreter.scheduler().clear_stop();
    const auto resumed = interpreter.run();
    require(
        resumed.status == RunStatus::completed
            && !interpreter.stopped_by_design()
            && interpreter.signal_value(after).to_msb_string() == "1"
            && interpreter.signal_value(final_hit).to_msb_string() == "1",
        "clearing the pause must resume at the next operation and run finals");
    require(
        interpreter.run().status == RunStatus::completed
            && interpreter.signal_value(final_hit).to_msb_string() == "1",
        "resume completion must not rerun final processes");
}

void test_simir_final_process_lifecycle()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter natural;
    const auto value = natural.add_signal(
        { "top.value", PackedLogic4::from_msb_string("00000000") });
    Process initial;
    initial.id = 0;
    initial.name = "initial";
    initial.register_count = 1;
    initial.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string("00000001") },
        WriteUpdate { SignalRef::direct(value), 0 },
        Halt { }
    };
    (void)natural.add_process(std::move(initial));

    Process final;
    final.id = 1;
    final.name = "final";
    final.register_count = 3;
    final.initialize = false;
    final.final = true;
    final.operations = {
        ReadSignal { 0, SignalRef::direct(value) },
        LoadConstant { 1, PackedLogic4::from_msb_string("00000001") },
        Binary { BinaryOperator::add_unsigned, 2, 0, 1 },
        WriteBlocking { SignalRef::direct(value), 2 },
        Halt { }
    };
    (void)natural.add_process(std::move(final));

    const auto natural_result = natural.run();
    require(
        natural_result.status == RunStatus::completed
            && natural.signal_value(value).to_msb_string() == "00000010",
        "final process must run once after ordinary updates quiesce");
    require(
        natural.run().status == RunStatus::completed
            && natural.signal_value(value).to_msb_string() == "00000010",
        "a final process must not run again on a later run call");

    Interpreter design_stop;
    const auto stopped_value = design_stop.add_signal(
        { "top.stopped_value", PackedLogic4::from_msb_string("0") });
    Process pending;
    pending.id = 0;
    pending.name = "pending";
    pending.operations = {
        WaitFor { 1 },
        Halt { }
    };
    (void)design_stop.add_process(std::move(pending));
    Process stopper;
    stopper.id = 1;
    stopper.name = "stopper";
    stopper.operations = { Stop { } };
    (void)design_stop.add_process(std::move(stopper));
    Process stop_final;
    stop_final.id = 2;
    stop_final.name = "stop_final";
    stop_final.register_count = 1;
    stop_final.initialize = false;
    stop_final.final = true;
    stop_final.operations = {
        LoadConstant { 0, PackedLogic4::from_msb_string("1") },
        WriteBlocking { SignalRef::direct(stopped_value), 0 },
        Halt { }
    };
    (void)design_stop.add_process(std::move(stop_final));
    const auto stopped_result = design_stop.run();
    require(
        stopped_result.status == RunStatus::stopped
            && design_stop.stopped_by_design()
            && stopped_result.time == 0
            && design_stop.signal_value(stopped_value).to_msb_string() == "1",
        "design Stop must discard ordinary future work, execute finals, and "
        "preserve stopped identity");

    Interpreter invalid;
    Process invalid_final;
    invalid_final.id = 0;
    invalid_final.name = "invalid_final";
    invalid_final.final = true;
    bool rejected = false;
    try {
        (void)invalid.add_process(std::move(invalid_final));
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(
        rejected,
        "a final SimIR process must be excluded from time-zero initialization");
}

void test_simir_alternate_executor_context_and_boundaries()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    const auto make_process =
        [](const SignalId input, const SignalId output) {
            Process process;
            process.id = 0;
            process.name = "alternate_executor";
            process.register_count = 3;
            process.operations = {
                ReadSignal { 0, SignalRef::direct(input) },
                WriteBlocking { SignalRef::direct(output), 0 },
                LoadConstant { 1, PackedLogic4::from_msb_string("0") },
                WriteUpdate { SignalRef::direct(output), 1 },
                WaitFor { 5 },
                LoadConstant { 2, PackedLogic4::from_msb_string("1") },
                WriteAfter { SignalRef::direct(output), 2, 2 },
                Halt { },
            };
            return process;
        };

    Interpreter reference;
    const auto reference_input = reference.add_signal(
        { "top.input", PackedLogic4::from_msb_string("1") });
    const auto reference_output = reference.add_signal(
        { "top.output", PackedLogic4::from_msb_string("X") });
    (void)reference.add_process(
        make_process(reference_input, reference_output));
    std::vector<std::pair<SimulationTick, std::string>> reference_changes;
    reference.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick time) {
            if (signal == reference_output) {
                reference_changes.emplace_back(time, value.to_msb_string());
            }
        });
    const auto reference_result = reference.run();

    class SignalExecutor final : public ProcessExecutor {
    public:
        SignalExecutor(const SignalId input, const SignalId output)
            : input_(input)
            , output_(output)
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            starts.push_back(start);
            if (calls == 0) {
                require(start == 0, "alternate executor initial PC");
                const auto input = context.read_signal_word(input_);
                context.write_blocking_word(output_, input);
                context.write_update_word(
                    output_, Logic4Word { 1, 0, 0 });
                ++calls;
                return { 4, 5 };
            }
            require(calls == 1 && start == 5, "alternate executor resumed PC");
            context.write_after_word(
                output_, Logic4Word { 1, 1, 0 }, 2);
            ++calls;
            return { 7, 8 };
        }

        std::size_t calls { };
        std::vector<InstructionIndex> starts;

    private:
        SignalId input_ { };
        SignalId output_ { };
    };

    Interpreter alternate;
    const auto alternate_input = alternate.add_signal(
        { "top.input", PackedLogic4::from_msb_string("1") });
    const auto alternate_output = alternate.add_signal(
        { "top.output", PackedLogic4::from_msb_string("X") });
    const auto alternate_process = alternate.add_process(
        make_process(alternate_input, alternate_output));
    auto executor = std::make_unique<SignalExecutor>(
        alternate_input, alternate_output);
    auto* const executor_probe = executor.get();
    alternate.set_process_executor(
        alternate_process, std::move(executor));
    std::vector<std::pair<SimulationTick, std::string>> alternate_changes;
    alternate.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick time) {
            if (signal == alternate_output) {
                alternate_changes.emplace_back(time, value.to_msb_string());
            }
        });
    const auto alternate_result = alternate.run();

    require(
        reference_result.status == RunStatus::completed
            && alternate_result.status == reference_result.status
            && alternate_result.time == reference_result.time
            && alternate_result.delta == reference_result.delta,
        "alternate executor must preserve run completion state");
    require(
        alternate.signal_value(alternate_output)
                == reference.signal_value(reference_output)
            && alternate_changes == reference_changes,
        "alternate executor context writes must match the interpreter");
    require(
        executor_probe->calls == 2
            && executor_probe->starts
                == std::vector<InstructionIndex> { 0, 5 },
        "alternate executor frame must resume at the canonical PC");

    class BoundaryExecutor final : public ProcessExecutor {
    public:
        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext&,
            const InstructionIndex start) override
        {
            starts.push_back(start);
            if (start == 0) {
                return { 0, 1 };
            }
            if (start == 1) {
                return { 1, 2 };
            }
            require(start == 2, "stop executor resume PC");
            return { 2, 3 };
        }

        std::vector<InstructionIndex> starts;
    };

    const auto add_wait_yield_stop = [](Interpreter& interpreter) {
        Process process;
        process.id = 0;
        process.name = "wait_yield_stop";
        process.operations = { WaitFor { 1 }, Yield { }, Stop { } };
        return interpreter.add_process(std::move(process));
    };

    Interpreter reference_stop;
    (void)add_wait_yield_stop(reference_stop);
    const auto reference_stop_result = reference_stop.run();

    Interpreter alternate_stop;
    const auto alternate_stop_process = add_wait_yield_stop(alternate_stop);
    auto boundary_executor = std::make_unique<BoundaryExecutor>();
    auto* const boundary_probe = boundary_executor.get();
    alternate_stop.set_process_executor(
        alternate_stop_process, std::move(boundary_executor));
    const auto alternate_stop_result = alternate_stop.run();
    require(
        alternate_stop_result.status == reference_stop_result.status
            && alternate_stop_result.time == reference_stop_result.time
            && alternate_stop_result.delta == reference_stop_result.delta
            && alternate_stop.stopped_by_design()
            && reference_stop.stopped_by_design(),
        "alternate WaitFor/Yield/Stop boundaries must match the interpreter");
    require(
        boundary_probe->starts
            == std::vector<InstructionIndex> { 0, 1, 2 },
        "alternate boundary executor resume sequence");
}

void test_simir_alternate_executor_dynamic_wait()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    struct Change {
        SimulationTick time { };
        std::uint64_t delta { };
        std::string value;

        bool operator==(const Change&) const = default;
    };

    const auto make_driver = [](const SignalId trigger) {
        Process process;
        process.id = 0;
        process.name = "dynamic_wait_driver";
        process.register_count = 1;
        process.operations = {
            LoadConstant { 0, PackedLogic4::from_msb_string("0") },
            WaitFor { 1 },
            WriteBlocking { SignalRef::direct(trigger), 0 },
            WaitFor { 1 },
            LoadConstant { 0, PackedLogic4::from_msb_string("1") },
            WriteBlocking { SignalRef::direct(trigger), 0 },
            WaitFor { 1 },
            LoadConstant { 0, PackedLogic4::from_msb_string("0") },
            WriteBlocking { SignalRef::direct(trigger), 0 },
            Halt { },
        };
        return process;
    };
    const auto make_waiter =
        [](const SignalId trigger, const SignalId output) {
            Process process;
            process.id = 1;
            process.name = "dynamic_waiter";
            process.register_count = 1;
            process.operations = {
                WaitOn {
                    { SignalRef::direct(trigger), SignalRef::direct(trigger) },
                    { EdgeKind::posedge, EdgeKind::posedge } },
                ReadSignal { 0, SignalRef::direct(trigger) },
                WriteUpdate { SignalRef::direct(output), 0 },
                WaitOn { { SignalRef::direct(trigger) },
                    { EdgeKind::negedge } },
                ReadSignal { 0, SignalRef::direct(trigger) },
                WriteUpdate { SignalRef::direct(output), 0 },
                Halt { },
            };
            return process;
        };

    Interpreter reference;
    const auto reference_trigger = reference.add_signal(
        { "top.trigger", PackedLogic4::from_msb_string("1") });
    const auto reference_output = reference.add_signal(
        { "top.output", PackedLogic4::from_msb_string("X") });
    (void)reference.add_process(make_driver(reference_trigger));
    (void)reference.add_process(
        make_waiter(reference_trigger, reference_output));
    std::vector<Change> reference_changes;
    reference.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick time) {
            if (signal == reference_output) {
                reference_changes.push_back(
                    { time, reference.scheduler().delta(),
                        value.to_msb_string() });
            }
        });
    const auto reference_result = reference.run();

    class DynamicWaitExecutor final : public ProcessExecutor {
    public:
        DynamicWaitExecutor(
            const SignalId trigger, const SignalId output)
            : trigger_(trigger)
            , output_(output)
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            starts.push_back(start);
            if (start == 0) {
                return { 0, 1 };
            }
            if (start == 1) {
                context.write_update_word(
                    output_, context.read_signal_word(trigger_));
                return { 3, 4 };
            }
            require(start == 4, "dynamic-wait executor resume PC");
            context.write_update_word(
                output_, context.read_signal_word(trigger_));
            return { 6, 7 };
        }

        std::vector<InstructionIndex> starts;

    private:
        SignalId trigger_ { };
        SignalId output_ { };
    };

    Interpreter alternate;
    const auto alternate_trigger = alternate.add_signal(
        { "top.trigger", PackedLogic4::from_msb_string("1") });
    const auto alternate_output = alternate.add_signal(
        { "top.output", PackedLogic4::from_msb_string("X") });
    (void)alternate.add_process(make_driver(alternate_trigger));
    const auto alternate_waiter = alternate.add_process(
        make_waiter(alternate_trigger, alternate_output));
    auto executor = std::make_unique<DynamicWaitExecutor>(
        alternate_trigger, alternate_output);
    auto* const executor_probe = executor.get();
    alternate.set_process_executor(
        alternate_waiter, std::move(executor));
    std::vector<Change> alternate_changes;
    alternate.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick time) {
            if (signal == alternate_output) {
                alternate_changes.push_back(
                    { time, alternate.scheduler().delta(),
                        value.to_msb_string() });
            }
        });
    const auto alternate_result = alternate.run();

    require(
        reference_result.status == RunStatus::completed
            && alternate_result.status == reference_result.status
            && alternate_result.time == reference_result.time
            && alternate_result.delta == reference_result.delta
            && alternate_result.callbacks_executed
                == reference_result.callbacks_executed,
        "alternate dynamic wait must preserve run completion state");
    const std::vector<Change> expected {
        { 2, 2, "1" },
        { 3, 2, "0" },
    };
    require(
        reference_changes == expected
            && alternate_changes == reference_changes
            && alternate.signal_value(alternate_output)
                == reference.signal_value(reference_output),
        "alternate dynamic wait wakeups must match the interpreter");
    require(
        executor_probe->starts
            == std::vector<InstructionIndex> { 0, 1, 4 },
        "alternate dynamic-wait frame resume sequence");

    Interpreter zero_width_dynamic_edge;
    const auto empty_trigger = zero_width_dynamic_edge.add_signal(
        { "top.empty_trigger",
            PackedLogic4 { } });
    Process invalid_waiter;
    invalid_waiter.id = 0;
    invalid_waiter.name = "zero_width_dynamic_edge";
    invalid_waiter.operations = {
        WaitOn { { SignalRef::direct(empty_trigger) }, { EdgeKind::posedge } }, Halt { }
    };
    (void)zero_width_dynamic_edge.add_process(
        std::move(invalid_waiter));
    try {
        (void)zero_width_dynamic_edge.run();
        throw std::runtime_error(
            "a zero-width dynamic edge wait was accepted");
    } catch (const InterpreterError& error) {
        require(
            std::string_view { error.what() }.find(
                "WaitOn edge requires a non-empty signal")
                != std::string_view::npos,
            "dynamic edge width diagnostic");
    }

    Interpreter zero_width_static_edge;
    const auto empty_static_trigger = zero_width_static_edge.add_signal(
        { "top.empty_static_trigger",
            PackedLogic4 { } });
    Process invalid_static_edge;
    invalid_static_edge.id = 0;
    invalid_static_edge.name = "zero_width_static_edge";
    invalid_static_edge.static_sensitivity = {
        { empty_static_trigger, EdgeKind::posedge }
    };
    invalid_static_edge.operations = { WaitSensitivity { }, Halt { } };
    bool rejected_static_edge = false;
    try {
        (void)zero_width_static_edge.add_process(
            std::move(invalid_static_edge));
    } catch (const std::invalid_argument& error) {
        rejected_static_edge = std::string_view { error.what() }.find(
                                   "edge sensitivity requires a non-empty signal")
            != std::string_view::npos;
    }
    require(
        rejected_static_edge,
        "a zero-width static edge sensitivity must be rejected");

    Interpreter wait_pla_rearm;
    ContainerType memory_type;
    memory_type.fixed = true;
    memory_type.dimensions.emplace_back(0, 0);
    const auto memory = wait_pla_rearm.add_container_object({
        "top.memory",
        ContainerValue {
            memory_type,
            { PackedLogic4::from_msb_string("0") },
            { }
        },
        std::nullopt
    });
    const auto zero_value = wait_pla_rearm.add_container_object({
        "top.zero_value",
        ContainerValue {
            memory_type,
            { PackedLogic4::from_msb_string("0") },
            { }
        },
        std::nullopt
    });
    const auto one_value = wait_pla_rearm.add_container_object({
        "top.one_value",
        ContainerValue {
            memory_type,
            { PackedLogic4::from_msb_string("1") },
            { }
        },
        std::nullopt
    });
    const auto wait_pla_observed = wait_pla_rearm.add_signal(
        { "top.wait_pla_observed", PackedLogic4::from_msb_string("0") });

    Process wait_pla_waiter;
    wait_pla_waiter.id = 0;
    wait_pla_waiter.name = "wait_pla_rearm_waiter";
    wait_pla_waiter.register_count = 1;
    wait_pla_waiter.operations = {
        WaitPla { memory, { } },
        LoadConstant { 0, PackedLogic4::from_msb_string("1") },
        WriteBlocking { SignalRef::direct(wait_pla_observed), 0 },
        WaitPla { memory, { } },
        LoadConstant { 0, PackedLogic4::from_msb_string("0") },
        WriteBlocking { SignalRef::direct(wait_pla_observed), 0 },
        Halt { },
    };
    (void)wait_pla_rearm.add_process(std::move(wait_pla_waiter));

    Process wait_pla_driver;
    wait_pla_driver.id = 1;
    wait_pla_driver.name = "wait_pla_rearm_driver";
    wait_pla_driver.container_register_count = 1;
    wait_pla_driver.container_register_types = { memory_type };
    wait_pla_driver.operations = {
        WaitFor { 1 },
        ReadContainerObject { 0, ContainerRef::direct(one_value) },
        WriteContainerObject { ContainerRef::direct(memory), 0, std::nullopt },
        WaitFor { 1 },
        ReadContainerObject { 0, ContainerRef::direct(zero_value) },
        WriteContainerObject { ContainerRef::direct(memory), 0, std::nullopt },
        Halt { },
    };
    (void)wait_pla_rearm.add_process(std::move(wait_pla_driver));

    std::vector<Change> wait_pla_changes;
    wait_pla_rearm.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick time) {
            if (signal == wait_pla_observed) {
                wait_pla_changes.push_back(
                    { time, wait_pla_rearm.scheduler().delta(),
                        value.to_msb_string() });
            }
        });
    const auto wait_pla_result = wait_pla_rearm.run();
    require(
        wait_pla_result.status == RunStatus::completed
            && wait_pla_result.time == 2
            && wait_pla_changes.size() == 2U
            && wait_pla_changes[0].time == 1
            && wait_pla_changes[0].value == "1"
            && wait_pla_changes[1].time == 2
            && wait_pla_changes[1].value == "0",
        "WaitPla must remove and re-register one container waiter per rearm");
}

void test_simir_timed_dynamic_wait_rearm()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Interpreter interpreter;
    const auto trigger = interpreter.add_signal(
        { "top.trigger", PackedLogic4::from_msb_string("0") });
    const auto observed = interpreter.add_signal(
        { "top.observed", PackedLogic4::from_msb_string("0") });

    Process driver;
    driver.id = 0;
    driver.name = "timed_wait_driver";
    driver.register_count = 1;
    driver.operations = {
        WaitFor { 1 },
        LoadConstant {
            0, PackedLogic4::from_msb_string("1") },
        WriteBlocking { SignalRef::direct(trigger), 0 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(driver));

    WaitOn initial_wait { { SignalRef::direct(trigger) } };
    initial_wait.timeout = 2;
    initial_wait.timeout_result = 0;
    WaitOn rearmed_wait { { SignalRef::direct(trigger) } };
    rearmed_wait.timeout = 2;
    rearmed_wait.timeout_result = 0;
    rearmed_wait.timeout_origin = 0;
    Process waiter;
    waiter.id = 1;
    waiter.name = "timed_wait_observer";
    waiter.register_count = 2;
    waiter.operations = {
        std::move(initial_wait),
        Branch {
            0, 4, 2, UnknownBranchPolicy::error },
        std::move(rearmed_wait),
        Jump { 1 },
        LoadConstant {
            1, PackedLogic4::from_msb_string("1") },
        WriteBlocking { SignalRef::direct(observed), 1 },
        Halt { },
    };
    (void)interpreter.add_process(std::move(waiter));

    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed
            && result.time == 2,
        "a false event wake must preserve the original WaitOn timeout");
    require(
        interpreter.signal_value(observed).to_msb_string() == "1",
        "the WaitOn timeout result register must select timeout resumption");

    Interpreter invalid_rearm;
    const auto invalid_trigger = invalid_rearm.add_signal(
        { "top.trigger", PackedLogic4::from_msb_string("0") });
    WaitOn invalid_origin { { SignalRef::direct(invalid_trigger) } };
    invalid_origin.timeout = 1;
    invalid_origin.timeout_result = 0;
    WaitOn invalid_continuation { { SignalRef::direct(invalid_trigger) } };
    invalid_continuation.timeout = 2;
    invalid_continuation.timeout_result = 0;
    invalid_continuation.timeout_origin = 0;
    Process invalid_process;
    invalid_process.id = 0;
    invalid_process.name = "invalid_timed_wait_rearm";
    invalid_process.register_count = 1;
    invalid_process.operations = {
        std::move(invalid_origin),
        std::move(invalid_continuation),
        Halt { },
    };
    (void)invalid_rearm.add_process(
        std::move(invalid_process));
    try {
        (void)invalid_rearm.run();
        throw std::runtime_error {
            "a mismatched WaitOn timeout rearm was accepted"
        };
    } catch (const InterpreterError& error) {
        require(
            std::string_view { error.what() }.find(
                "WaitOn timeout rearm does not match its origin")
                != std::string_view::npos,
            "mismatched WaitOn timeout rearm diagnostic");
    }
}

void test_simir_alternate_executor_scheduled_word_writes()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    const auto make_process =
        [](const SignalId update_output,
            const SignalId zero_delay_output,
            const SignalId delayed_output) {
            Process process;
            process.id = 0;
            process.name = "scheduled_word_writes";
            process.register_count = 1;
            process.operations = {
                LoadConstant { 0, PackedLogic4::from_msb_string("1") },
                WriteUpdate { SignalRef::direct(update_output), 0 },
                WriteAfter { SignalRef::direct(zero_delay_output), 0, 0 },
                WriteAfter { SignalRef::direct(delayed_output), 0, 3 },
                Halt { },
            };
            return process;
        };

    struct Change {
        SignalId signal { };
        SimulationTick time { };
        std::uint64_t delta { };
        SchedulerPhase phase = SchedulerPhase::active;
        std::string value;

        bool operator==(const Change&) const = default;
    };

    Interpreter reference;
    const auto reference_update = reference.add_signal(
        { "top.update", PackedLogic4::from_msb_string("0") });
    const auto reference_zero = reference.add_signal(
        { "top.zero_delay", PackedLogic4::from_msb_string("0") });
    const auto reference_delayed = reference.add_signal(
        { "top.delayed", PackedLogic4::from_msb_string("0") });
    (void)reference.add_process(make_process(
        reference_update, reference_zero, reference_delayed));
    std::vector<Change> reference_changes;
    reference.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick time) {
            const auto phase = reference.scheduler().current_phase();
            require(
                phase.has_value(),
                "reference scheduled write must occur in a phase");
            reference_changes.push_back(
                { signal,
                    time,
                    reference.scheduler().delta(),
                    *phase,
                    value.to_msb_string() });
        });
    const auto reference_result = reference.run();

    class ScheduledExecutor final : public ProcessExecutor {
    public:
        ScheduledExecutor(
            const SignalId update_output,
            const SignalId zero_delay_output,
            const SignalId delayed_output)
            : update_output_(update_output)
            , zero_delay_output_(zero_delay_output)
            , delayed_output_(delayed_output)
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            require(start == 0, "scheduled executor initial PC");
            const Logic4Word one { 1, 1, 0 };
            context.write_update_word(update_output_, one);
            context.write_after_word(zero_delay_output_, one, 0);
            context.write_after_word(delayed_output_, one, 3);
            require(
                context.read_signal_word(update_output_).aval == 0
                    && context.read_signal_word(zero_delay_output_).aval == 0
                    && context.read_signal_word(delayed_output_).aval == 0,
                "scheduled writes must not be visible during the active process");
            return { 4, 5 };
        }

    private:
        SignalId update_output_ { };
        SignalId zero_delay_output_ { };
        SignalId delayed_output_ { };
    };

    Interpreter alternate;
    const auto alternate_update = alternate.add_signal(
        { "top.update", PackedLogic4::from_msb_string("0") });
    const auto alternate_zero = alternate.add_signal(
        { "top.zero_delay", PackedLogic4::from_msb_string("0") });
    const auto alternate_delayed = alternate.add_signal(
        { "top.delayed", PackedLogic4::from_msb_string("0") });
    const auto alternate_process = alternate.add_process(make_process(
        alternate_update, alternate_zero, alternate_delayed));
    alternate.set_process_executor(
        alternate_process,
        std::make_unique<ScheduledExecutor>(
            alternate_update, alternate_zero, alternate_delayed));
    std::vector<Change> alternate_changes;
    alternate.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick time) {
            const auto phase = alternate.scheduler().current_phase();
            require(
                phase.has_value(),
                "alternate scheduled write must occur in a phase");
            alternate_changes.push_back(
                { signal,
                    time,
                    alternate.scheduler().delta(),
                    *phase,
                    value.to_msb_string() });
        });
    const auto alternate_result = alternate.run();

    // Time zero's first simulation cycle is delta 1 (Scheduler::delta).
    const std::vector<Change> expected_changes = {
        { reference_update, 0, 1, SchedulerPhase::update, "1" },
        { reference_zero, 0, 1, SchedulerPhase::update, "1" },
        { reference_delayed, 3, 0, SchedulerPhase::update, "1" },
    };
    require(
        reference_changes == expected_changes,
        "interpreted update and delayed writes must commit in update phases");
    require(
        alternate_result.status == reference_result.status
            && alternate_result.time == reference_result.time
            && alternate_result.delta == reference_result.delta
            && alternate_result.callbacks_executed
                == reference_result.callbacks_executed
            && alternate_changes == reference_changes,
        "external scheduled word writes must match interpreter scheduling");
    require(
        alternate.signal_value(alternate_update).to_msb_string() == "1"
            && alternate.signal_value(alternate_zero).to_msb_string() == "1"
            && alternate.signal_value(alternate_delayed).to_msb_string() == "1",
        "external scheduled word writes must publish their final values");
}

void test_simir_alternate_executor_validated_update_word_batch()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    const auto make_process = [](const SignalId output) {
        Process process;
        process.id = 0;
        process.name = "validated_update_word_batch";
        process.register_count = 3;
        process.operations = {
            LoadConstant { 0, PackedLogic4::from_msb_string("10100101") },
            WriteUpdate { SignalRef::direct(output), 0 },
            LoadConstant { 1, PackedLogic4::from_msb_string("010") },
            WriteUpdateSlice { SignalRef::direct(output), 1, 2 },
            LoadConstant { 2, PackedLogic4::from_msb_string("11") },
            WriteUpdateSlice { SignalRef::direct(output), 2, 3 },
            Halt { },
        };
        return process;
    };

    Interpreter reference;
    const auto reference_output = reference.add_signal(
        { "top.output",
            PackedLogic4::from_msb_string("ZZZZZZZZ"),
            ResolutionKind::sv_wire });
    (void)reference.add_process(make_process(reference_output));
    std::vector<std::pair<std::uint64_t, std::string>> reference_changes;
    reference.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick) {
            if (signal == reference_output) {
                reference_changes.emplace_back(
                    reference.scheduler().delta(), value.to_msb_string());
            }
        });
    const auto reference_result = reference.run();

    class BatchedExecutor final : public ProcessExecutor {
    public:
        explicit BatchedExecutor(const SignalId output)
            : output_(output)
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            require(start == 0, "validated word batch initial PC");
            const std::array updates {
                ProcessUpdateWord {
                    output_, Logic4Word { 8, 0xa5, 0 }, 0, false },
                ProcessUpdateWord {
                    output_, Logic4Word { 3, 0x2, 0 }, 2, true },
                ProcessUpdateWord {
                    output_, Logic4Word { 2, 0x3, 0 }, 3, true },
            };
            context.write_validated_update_words(updates);
            require(
                context.read_signal_word(output_).aval == 0,
                "validated updates remain invisible during the active process");
            return { 6, 7 };
        }

    private:
        SignalId output_ { };
    };

    Interpreter alternate;
    const auto alternate_output = alternate.add_signal(
        { "top.output",
            PackedLogic4::from_msb_string("ZZZZZZZZ"),
            ResolutionKind::sv_wire });
    const auto alternate_process = alternate.add_process(
        make_process(alternate_output));
    alternate.set_process_executor(
        alternate_process,
        std::make_unique<BatchedExecutor>(alternate_output));
    std::vector<std::pair<std::uint64_t, std::string>> alternate_changes;
    alternate.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick) {
            if (signal == alternate_output) {
                alternate_changes.emplace_back(
                    alternate.scheduler().delta(), value.to_msb_string());
            }
        });
    const auto alternate_result = alternate.run();

    require(
        reference_result.status == RunStatus::completed
            && alternate_result.status == reference_result.status
            && alternate_result.time == reference_result.time
            && alternate_result.delta == reference_result.delta
            && alternate_result.callbacks_executed
                == reference_result.callbacks_executed,
        "validated update word batch preserves run completion state");
    require(
        reference_changes
                // Time zero's first simulation cycle is delta 1.
                == std::vector<std::pair<std::uint64_t, std::string>> {
                    { 1, "10111001" } }
            && alternate_changes == reference_changes
            && alternate.signal_value(alternate_output)
                == reference.signal_value(reference_output),
        "validated whole and overlapping slice updates preserve source order");
}

void test_simir_alternate_executor_validated_logic9_std_logic_batch()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    enum class Mode {
        disjoint_masks,
        generic_before_native,
        native_before_generic,
        blocking_after_native,
        same_value_before_blocking,
        same_value_after_staged,
        malformed_raw_batch,
        forced_fallback,
        force_after_native,
        second_driver_fallback,
        dynamic_observer,
        transaction_observer,
    };
    struct Probe {
        bool consumed { };
        bool rejected_with_mask { };
    };
    class Executor final : public ProcessExecutor {
    public:
        Executor(const SignalId output, const ProcessId process,
            const Mode mode, std::shared_ptr<Probe> probe)
            : output_ { output }
            , process_ { process }
            , mode_ { mode }
            , probe_ { std::move(probe) }
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            require(start == 0U, "Logic9 batch initial PC");
            const auto zero
                = PackedLogic4::from_logic9_msb_string("000000000");
            const auto target
                = PackedLogic4::from_logic9_msb_string("UX01ZWLH-");
            context.write_blocking(output_, zero);
            const auto stage = [&](std::uint64_t mask,
                                   const PackedLogic4& candidate) {
                const auto requested_mask = mask;
                auto planes = candidate.logic9_low_word().planes;
                const ProcessLogic9UpdateSlotView slot {
                    output_, 9U, planes.data(), &mask
                };
                const ProcessLogic9UpdateBatch batch {
                    process_, std::span { &slot, 1U }
                };
                const bool consumed
                    = context.write_validated_logic9_update_batch(batch);
                if (consumed) {
                    require(mask == 0U,
                        "consumed Logic9 batch must clear its mask");
                } else {
                    require(mask == requested_mask,
                        "rejected Logic9 batch must retain its mask");
                }
                return consumed;
            };
            switch (mode_) {
            case Mode::disjoint_masks:
                probe_->consumed = stage(0x0fU, target)
                    && stage(0x1f0U, target);
                break;
            case Mode::generic_before_native:
                context.write_update(output_, zero);
                probe_->rejected_with_mask = !stage(0x1ffU, target);
                context.write_update(output_, target);
                break;
            case Mode::native_before_generic:
                probe_->consumed = stage(0x1ffU, target);
                context.write_update(output_, zero);
                break;
            case Mode::blocking_after_native:
                probe_->consumed = stage(0x0fU, target);
                context.write_blocking(output_,
                    PackedLogic4::from_logic9_msb_string("HHHHH0000"));
                break;
            case Mode::same_value_before_blocking:
                probe_->consumed = stage(0x01U, zero);
                context.write_blocking(output_,
                    PackedLogic4::from_logic9_msb_string("000000001"));
                break;
            case Mode::same_value_after_staged:
                probe_->consumed = stage(0x01U,
                    PackedLogic4::from_logic9_msb_string("000000001"));
                probe_->consumed = stage(0x02U, zero)
                    && probe_->consumed;
                context.write_blocking(output_,
                    PackedLogic4::from_logic9_msb_string("000000010"));
                break;
            case Mode::malformed_raw_batch: {
                constexpr std::array<std::uint8_t, 9U> codes {
                    9U, 10U, 11U, 12U, 13U, 14U, 15U, 2U, 8U
                };
                std::array<std::uint64_t, 4U> planes { };
                for (std::size_t bit = 0; bit < codes.size(); ++bit) {
                    for (std::size_t plane = 0; plane < planes.size(); ++plane) {
                        if (((codes[bit] >> plane) & 1U) != 0U) {
                            planes[plane] |= std::uint64_t { 1 } << bit;
                        }
                    }
                }
                std::uint64_t mask = UINT64_C(0x1ff);
                const ProcessLogic9UpdateSlotView slot {
                    output_, 9U, planes.data(), &mask
                };
                const ProcessLogic9UpdateBatch batch {
                    process_, std::span { &slot, 1U }
                };
                probe_->consumed
                    = context.write_validated_logic9_update_batch(batch);
                require(probe_->consumed && mask == 0U,
                    "malformed Logic9 batch should be consumed after normalization");
                break;
            }
            case Mode::forced_fallback:
            case Mode::second_driver_fallback:
                probe_->rejected_with_mask = !stage(0x1ffU, target);
                context.write_update(output_, target);
                break;
            case Mode::force_after_native:
                probe_->consumed = stage(0x1ffU, target);
                context.force_signal_slice(output_,
                    PackedLogic4::from_logic9_msb_string("111111111"),
                    0U);
                break;
            case Mode::dynamic_observer:
            case Mode::transaction_observer:
                probe_->consumed = stage(0x1ffU, target);
                break;
            }
            return { 0U, 1U };
        }

    private:
        SignalId output_ { };
        ProcessId process_ { };
        Mode mode_;
        std::shared_ptr<Probe> probe_;
    };

    for (const auto mode : { Mode::disjoint_masks,
             Mode::generic_before_native, Mode::native_before_generic,
             Mode::blocking_after_native,
             Mode::same_value_before_blocking,
             Mode::same_value_after_staged,
             Mode::malformed_raw_batch,
             Mode::forced_fallback, Mode::force_after_native,
             Mode::second_driver_fallback,
             Mode::dynamic_observer,
             Mode::transaction_observer }) {
        Interpreter interpreter;
        const auto output = interpreter.add_signal(
            { "top.logic9_output",
                PackedLogic4::from_logic9_msb_string(
                    mode == Mode::dynamic_observer
                        || mode == Mode::transaction_observer
                        ? "000000000" : "UUUUUUUUU"),
                ResolutionKind::std_logic, ValueKind::logic9 });
        const auto observed = interpreter.add_signal(
            { "top.observed", PackedLogic4::from_msb_string("0") });
        if (mode == Mode::dynamic_observer
            || mode == Mode::transaction_observer) {
            Process observer;
            observer.id = 0U;
            observer.name = "logic9_update_observer";
            observer.register_count = 1U;
            if (mode == Mode::dynamic_observer) {
                observer.operations = {
                    WaitOn { { SignalRef::direct(output) } },
                    LoadConstant { 0U,
                        PackedLogic4::from_msb_string("1") },
                    WriteBlocking { SignalRef::direct(observed), 0U },
                    Halt { },
                };
            } else {
                observer.static_sensitivity = {
                    { output, EdgeKind::transaction }
                };
                observer.operations = {
                    WaitSensitivity { },
                    LoadConstant { 0U,
                        PackedLogic4::from_msb_string("1") },
                    WriteBlocking { SignalRef::direct(observed), 0U },
                    Halt { },
                };
            }
            (void)interpreter.add_process(std::move(observer));
        }
        if (mode == Mode::second_driver_fallback) {
            Process other;
            other.name = "second_logic9_driver";
            other.register_count = 1U;
            other.register_value_kinds = { ValueKind::logic9 };
            other.operations = {
                LoadConstant { 0U,
                    PackedLogic4::from_logic9_msb_string("000000000") },
                WriteBlocking { SignalRef::direct(output), 0U },
                Halt { },
            };
            (void)interpreter.add_process(std::move(other));
        }
        Process process;
        process.id = mode == Mode::second_driver_fallback
                || mode == Mode::dynamic_observer
                || mode == Mode::transaction_observer
            ? 1U : 0U;
        process.name = "validated_logic9_std_logic_batch";
        process.operations = { Halt { } };
        const auto process_id = interpreter.add_process(std::move(process));
        auto probe = std::make_shared<Probe>();
        interpreter.set_process_executor(process_id,
            std::make_unique<Executor>(
                output, process_id, mode, probe));
        if (mode == Mode::forced_fallback) {
            interpreter.force_signal(output,
                PackedLogic4::from_logic9_msb_string("111111111"));
        }
        const auto result = interpreter.run();
        require(result.status == RunStatus::completed,
            "validated Logic9 batch did not complete");
        if (mode == Mode::forced_fallback
            || mode == Mode::force_after_native) {
            interpreter.release_signal(output);
        }
        if (mode == Mode::generic_before_native
            || mode == Mode::forced_fallback
            || mode == Mode::second_driver_fallback) {
            require(probe->rejected_with_mask,
                "ordered or invalidated Logic9 batch must fall back");
        } else {
            require(probe->consumed,
                "sole-driver std_logic Logic9 batch was not consumed");
        }
        const auto value = interpreter.signal_value(output).to_msb_string();
        if (mode == Mode::dynamic_observer
            || mode == Mode::transaction_observer) {
            require(interpreter.signal_value(observed).to_msb_string()
                    == "1",
                "Logic9 update must notify its signal observer");
        }
        if (mode == Mode::native_before_generic) {
            require(value == "000000000",
                "later generic Logic9 update must win");
        } else if (mode == Mode::blocking_after_native) {
            require(value == "HHHHHWLH-",
                "later blocking write must preserve untouched bits");
        } else if (mode == Mode::same_value_before_blocking) {
            require(value == "000000000",
                "same-value native write must override later blocking bit");
        } else if (mode == Mode::same_value_after_staged) {
            require(value == "000000001",
                "staged same-value mask must survive later blocking write");
        } else if (mode == Mode::malformed_raw_batch) {
            if (value != "-0XXXXXXX") {
                throw std::runtime_error(
                    "checked Logic9 batch ingress produced '" + value
                    + "' instead of '-0XXXXXXX'");
            }
        } else if (mode != Mode::second_driver_fallback) {
            require(value == "UX01ZWLH-",
                "Logic9 batch must preserve all nine states and ordering");
        }
    }
}

void test_simir_alternate_executor_native_blocking_then_update_slice()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    Process process;
    process.id = 0;
    process.name = "native_blocking_then_update_slice";
    process.operations = { Halt { } };

    class NativeThenUpdateExecutor final : public ProcessExecutor {
    public:
        explicit NativeThenUpdateExecutor(const SignalId output)
            : output_(output)
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            require(start == 0, "native blocking/update initial PC");
            context.write_blocking_word(
                output_, Logic4Word { 8, 0xa5, 0 });
            const std::array updates {
                ProcessUpdateWord {
                    output_, Logic4Word { 3, 0x2, 0 }, 2, true }
            };
            context.write_validated_update_words(updates);
            return { 0, 1 };
        }

    private:
        SignalId output_ { };
    };

    Interpreter interpreter;
    const auto output = interpreter.add_signal(
        { "top.output",
            PackedLogic4::from_msb_string("00000000"),
            ResolutionKind::none });
    const auto process_id = interpreter.add_process(std::move(process));
    interpreter.set_process_executor(
        process_id,
        std::make_unique<NativeThenUpdateExecutor>(output));

    const auto result = interpreter.run();
    require(
        result.status == RunStatus::completed
            && interpreter.signal_value(output).to_msb_string()
                == "10101001",
        "validated slice updates merge with a pending native blocking value");
}

void test_simir_alternate_executor_zero_delay_and_frame()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    const auto make_process =
        [](const SignalId active_output,
            const SignalId inactive_output,
            const ProcessSchedulingDomain domain
                = ProcessSchedulingDomain::generic,
            const bool external_wait = false) {
            Process process;
            process.id = 0;
            process.name = "zero_delay_frame";
            process.register_count = 1;
            process.scheduling_domain = domain;
            if (external_wait) {
                process.operations = { WaitFor { 0 }, Halt { } };
            } else {
                process.operations = {
                    LoadConstant {
                        0, PackedLogic4::from_msb_string("1") },
                    WriteBlocking { SignalRef::direct(active_output), 0 },
                    WaitFor { 0 },
                    WriteBlocking { SignalRef::direct(inactive_output), 0 },
                    Halt { },
                };
            }
            return process;
        };

    using Change = std::pair<SignalId, std::pair<SchedulerPhase, std::string>>;

    Interpreter reference;
    const auto reference_active = reference.add_signal(
        { "top.active_output", PackedLogic4::from_msb_string("0") });
    const auto reference_inactive = reference.add_signal(
        { "top.inactive_output", PackedLogic4::from_msb_string("0") });
    (void)reference.add_process(
        make_process(reference_active, reference_inactive));
    std::vector<Change> reference_changes;
    std::vector<std::uint64_t> reference_deltas;
    reference.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick) {
            const auto phase = reference.scheduler().current_phase();
            require(phase.has_value(), "reference change must occur in a phase");
            reference_changes.emplace_back(
                signal, std::pair { *phase, value.to_msb_string() });
            reference_deltas.push_back(reference.scheduler().delta());
        });
    const auto reference_result = reference.run();

    class ZeroDelayExecutor final : public ProcessExecutor {
    public:
        ZeroDelayExecutor(
            Scheduler& scheduler,
            const SignalId active_output,
            const SignalId inactive_output)
            : scheduler_(scheduler)
            , active_output_(active_output)
            , inactive_output_(inactive_output)
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            starts.push_back(start);
            const auto phase = scheduler_.current_phase();
            require(phase.has_value(), "alternate resume must occur in a phase");
            phases.push_back(*phase);
            deltas.push_back(scheduler_.delta());
            if (start == 0) {
                frame_register_ = PackedLogic4::from_msb_string("1");
                context.write_blocking(active_output_, frame_register_);
                ProcessResumeResult result { 0, 1 };
                result.external.kind = ExternalSuspendKind::wait_for;
                result.external.delay = 0;
                return result;
            }
            require(start == 1, "zero-delay executor resumed at the wrong PC");
            context.write_blocking(inactive_output_, frame_register_);
            ProcessResumeResult result { 1, 2 };
            result.external.kind = ExternalSuspendKind::halt;
            return result;
        }

        std::vector<InstructionIndex> starts;
        std::vector<SchedulerPhase> phases;
        std::vector<std::uint64_t> deltas;

    private:
        Scheduler& scheduler_;
        SignalId active_output_ { };
        SignalId inactive_output_ { };
        PackedLogic4 frame_register_ = PackedLogic4::from_msb_string("X");
    };

    Interpreter alternate;
    const auto alternate_active = alternate.add_signal(
        { "top.active_output", PackedLogic4::from_msb_string("0") });
    const auto alternate_inactive = alternate.add_signal(
        { "top.inactive_output", PackedLogic4::from_msb_string("0") });
    const auto alternate_process = alternate.add_process(
        make_process(
            alternate_active, alternate_inactive,
            ProcessSchedulingDomain::generic, true));
    auto executor = std::make_unique<ZeroDelayExecutor>(
        alternate.scheduler(), alternate_active, alternate_inactive);
    auto* const executor_probe = executor.get();
    alternate.set_process_executor(
        alternate_process, std::move(executor));
    std::vector<Change> alternate_changes;
    std::vector<std::uint64_t> alternate_deltas;
    alternate.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick) {
            const auto phase = alternate.scheduler().current_phase();
            require(phase.has_value(), "alternate change must occur in a phase");
            alternate_changes.emplace_back(
                signal, std::pair { *phase, value.to_msb_string() });
            alternate_deltas.push_back(alternate.scheduler().delta());
        });
    const auto alternate_result = alternate.run();

    const std::vector<Change> expected_changes = {
        { reference_active, { SchedulerPhase::active, "1" } },
        { reference_inactive, { SchedulerPhase::active, "1" } },
    };
    require(
        reference_changes == expected_changes
            // Time zero's first simulation cycle is delta 1.
            && reference_deltas == std::vector<std::uint64_t> { 1U, 2U },
        "generic WaitFor{0} must resume in the next generic delta");
    require(
        reference_result.status == RunStatus::completed
            && reference_result.time == 0
            && reference_result.delta == 1
            && alternate_result.status == reference_result.status
            && alternate_result.time == reference_result.time
            && alternate_result.delta == reference_result.delta
            && alternate_result.callbacks_executed
                == reference_result.callbacks_executed
            && alternate_changes == reference_changes
            && alternate_deltas == reference_deltas,
        "alternate WaitFor{0} behavior must match the interpreter");
    require(
        executor_probe->starts
                == std::vector<InstructionIndex> { 0, 1 }
            && executor_probe->phases
                == std::vector<SchedulerPhase> {
                    SchedulerPhase::active, SchedulerPhase::active }
            // Time zero's first simulation cycle is delta 1.
            && executor_probe->deltas
                == std::vector<std::uint64_t> { 1U, 2U }
            && alternate.signal_value(alternate_inactive) == reference.signal_value(reference_inactive),
        "alternate frame state and resume PC must persist across WaitFor{0}");

    Interpreter sv_reference;
    const auto sv_reference_active = sv_reference.add_signal(
        { "top.sv_active_output", PackedLogic4::from_msb_string("0") });
    const auto sv_reference_inactive = sv_reference.add_signal(
        { "top.sv_inactive_output", PackedLogic4::from_msb_string("0") });
    (void)sv_reference.add_process(make_process(
        sv_reference_active, sv_reference_inactive,
        ProcessSchedulingDomain::systemverilog));
    std::vector<Change> sv_reference_changes;
    sv_reference.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick) {
            const auto phase = sv_reference.scheduler().current_phase();
            require(phase.has_value(), "SV reference change must occur in a phase");
            sv_reference_changes.emplace_back(
                signal, std::pair { *phase, value.to_msb_string() });
        });
    const auto sv_reference_result = sv_reference.run();

    Interpreter sv_alternate;
    const auto sv_alternate_active = sv_alternate.add_signal(
        { "top.sv_active_output", PackedLogic4::from_msb_string("0") });
    const auto sv_alternate_inactive = sv_alternate.add_signal(
        { "top.sv_inactive_output", PackedLogic4::from_msb_string("0") });
    const auto sv_alternate_process = sv_alternate.add_process(make_process(
        sv_alternate_active, sv_alternate_inactive,
        ProcessSchedulingDomain::systemverilog, true));
    auto sv_executor = std::make_unique<ZeroDelayExecutor>(
        sv_alternate.scheduler(), sv_alternate_active,
        sv_alternate_inactive);
    auto* const sv_executor_probe = sv_executor.get();
    sv_alternate.set_process_executor(
        sv_alternate_process, std::move(sv_executor));
    std::vector<Change> sv_alternate_changes;
    sv_alternate.set_signal_change_hook(
        [&](const SignalId signal,
            const PackedLogic4& value,
            const SimulationTick) {
            const auto phase = sv_alternate.scheduler().current_phase();
            require(phase.has_value(), "SV alternate change must occur in a phase");
            sv_alternate_changes.emplace_back(
                signal, std::pair { *phase, value.to_msb_string() });
        });
    const auto sv_alternate_result = sv_alternate.run();
    const std::vector<Change> expected_sv_changes = {
        { sv_reference_active, { SchedulerPhase::active, "1" } },
        { sv_reference_inactive, { SchedulerPhase::inactive, "1" } },
    };
    require(
        sv_reference_changes == expected_sv_changes
            && sv_alternate_changes == sv_reference_changes
            && sv_reference_result.status == RunStatus::completed
            && sv_alternate_result.status == sv_reference_result.status
            && sv_alternate_result.time == sv_reference_result.time
            && sv_executor_probe->starts
                == std::vector<InstructionIndex> { 0U, 1U }
            && sv_executor_probe->phases
                == std::vector<SchedulerPhase> {
                    SchedulerPhase::active, SchedulerPhase::inactive }
            // Time zero's first simulation cycle is delta 1.
            && sv_executor_probe->deltas
                == std::vector<std::uint64_t> { 1U, 1U },
        "SV WaitFor{0} must resume in Inactive for interpreter and external executors");
}

void test_simir_static_sensitivity_domain_cohorts()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    struct Dispatch {
        ProcessId process { };
        SchedulerPhase phase { SchedulerPhase::active };
        std::uint64_t delta { };
        std::uint64_t systemverilog_round { };
    };

    Interpreter interpreter;
    const auto trigger = interpreter.add_signal(
        { "top.domain_trigger", PackedLogic4::from_msb_string("0") });

    Process generic;
    generic.id = 0;
    generic.name = "generic_static_observer";
    generic.static_sensitivity = { { trigger, EdgeKind::any } };
    generic.operations = {
        WaitSensitivity { },
        Display { "generic observer", true },
        WaitSensitivity { },
        Jump { 0U },
    };
    const auto generic_id = interpreter.add_process(std::move(generic));

    Process systemverilog;
    systemverilog.id = 1;
    systemverilog.name = "systemverilog_static_observer";
    systemverilog.scheduling_domain
        = ProcessSchedulingDomain::systemverilog;
    systemverilog.static_sensitivity = { { trigger, EdgeKind::any } };
    systemverilog.operations = {
        WaitSensitivity { },
        Display { "systemverilog observer", true },
        WaitSensitivity { },
        Jump { 0U },
    };
    const auto systemverilog_id
        = interpreter.add_process(std::move(systemverilog));

    Process driver;
    driver.id = 2;
    driver.name = "domain_trigger_driver";
    driver.register_count = 1U;
    driver.operations = {
        LoadConstant { 0U, PackedLogic4::from_msb_string("1") },
        WaitFor { 1U },
        WriteBlocking { SignalRef::direct(trigger), 0U },
        Halt { },
    };
    (void)interpreter.add_process(std::move(driver));

    std::vector<Dispatch> dispatches;
    interpreter.set_output_hook(
        [&](const ProcessId process,
            const std::string_view,
            const bool,
            const SimulationTick,
            const std::uint64_t) {
            const auto phase = interpreter.scheduler().current_phase();
            require(phase.has_value(),
                "static domain observer must run in a scheduler phase");
            dispatches.push_back({
                process,
                *phase,
                interpreter.scheduler().delta(),
                interpreter.scheduler().systemverilog_round(),
            });
        });

    const auto result = interpreter.run();
    const auto generic_dispatch = std::ranges::find(
        dispatches, generic_id, &Dispatch::process);
    const auto systemverilog_dispatch = std::ranges::find(
        dispatches, systemverilog_id, &Dispatch::process);
    require(
        result.status == RunStatus::completed
            && dispatches.size() == 2U
            && generic_dispatch != dispatches.end()
            && systemverilog_dispatch != dispatches.end(),
        "same-sensitivity processes in different domains both wake");
    require(
        generic_dispatch->phase == SchedulerPhase::active
            && generic_dispatch->delta > 0U
            && generic_dispatch->systemverilog_round == 0U,
        "generic static observer retains the generic next-delta route");
    require(
        systemverilog_dispatch->phase == SchedulerPhase::active
            && systemverilog_dispatch->systemverilog_round > 0U,
        "SystemVerilog static observer enters an SV scheduler round");
}

void test_simir_alternate_executor_cpp_exception_containment()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    class ContainingExecutor final : public ProcessExecutor {
    public:
        explicit ContainingExecutor(const SignalId signal)
            : signal_(signal)
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            InstructionIndex) override
        {
            std::exception_ptr callback_failure;
            const auto callback = [&]() noexcept {
                try {
                    context.write_blocking_word(
                        signal_, Logic4Word { 2, UINT64_C(0b10), 0 });
                } catch (...) {
                    callback_failure = std::current_exception();
                }
            };
            callback();
            require(
                callback_failure != nullptr,
                "failing context callback was not contained");
            std::rethrow_exception(callback_failure);
        }

    private:
        SignalId signal_ { };
    };

    Interpreter interpreter;
    const auto signal = interpreter.add_signal(
        { "top.callback_failure", PackedLogic4::from_msb_string("0") });
    Process process;
    process.id = 0;
    process.name = "callback_failure";
    process.operations = { Halt { } };
    const auto process_id = interpreter.add_process(std::move(process));
    interpreter.set_process_executor(
        process_id, std::make_unique<ContainingExecutor>(signal));

    try {
        (void)interpreter.run();
        throw std::runtime_error(
            "contained executor callback failure was not rethrown");
    } catch (const std::invalid_argument& error) {
        require(
            std::string_view { error.what() }.find("width mismatch")
                != std::string_view::npos,
            "contained executor callback diagnostic");
    }
    require(
        !interpreter.scheduler().running()
            && interpreter.signal_value(signal).to_msb_string() == "0",
        "executor exception must leave the scheduler and signal state valid");
}

void test_simir_native_signal_dependency_masks()
{
    using namespace fsim::runtime;
    using namespace fsim::runtime::simir;

    class ScopedEnvironment final {
    public:
        ScopedEnvironment(const char* name, const char* value)
            : name_ { name }
        {
            if (const auto* previous = std::getenv(name_.c_str())) {
                had_previous_ = true;
                previous_ = previous;
            }
#if defined(_WIN32)
            if (::_putenv_s(name_.c_str(), value) != 0) {
                throw std::runtime_error("failed to set profile environment");
            }
#else
            if (::setenv(name_.c_str(), value, 1) != 0) {
                throw std::runtime_error("failed to set profile environment");
            }
#endif
        }

        explicit ScopedEnvironment(const char* name)
            : name_ { name }
        {
            if (const auto* previous = std::getenv(name_.c_str())) {
                had_previous_ = true;
                previous_ = previous;
            }
#if defined(_WIN32)
            if (::_putenv_s(name_.c_str(), "") != 0) {
                throw std::runtime_error("failed to unset test environment");
            }
#else
            if (::unsetenv(name_.c_str()) != 0) {
                throw std::runtime_error("failed to unset test environment");
            }
#endif
        }

        ScopedEnvironment(const ScopedEnvironment&) = delete;
        ScopedEnvironment& operator=(const ScopedEnvironment&) = delete;

        ~ScopedEnvironment()
        {
#if defined(_WIN32)
            (void)::_putenv_s(
                name_.c_str(), had_previous_ ? previous_.c_str() : "");
#else
            if (had_previous_) {
                (void)::setenv(name_.c_str(), previous_.c_str(), 1);
            } else {
                (void)::unsetenv(name_.c_str());
            }
#endif
        }

    private:
        std::string name_;
        std::string previous_;
        bool had_previous_ { };
    } profile_environment { "FSIM_PROFILE_NATIVE_PHASE", "1" };

    std::ostringstream profile_output;
    auto* const previous_cerr = std::cerr.rdbuf(profile_output.rdbuf());
    struct RestoreCerr {
        std::streambuf* previous;
        ~RestoreCerr() { std::cerr.rdbuf(previous); }
    } restore_cerr { previous_cerr };

    {
        Interpreter interpreter;
        const auto add_output = [&](const char* name) {
            return interpreter.add_signal(
                { name,
                    PackedLogic4::from_msb_string("0"),
                    ResolutionKind::sv_wire });
        };
        const auto native_signal = add_output("top.native");
        const auto sampled_signal = add_output("top.sampled");
        const auto path_source = add_output("top.path_source");
        const auto path_destination = interpreter.add_signal(
            { "top.path_destination", PackedLogic4::from_msb_string("0") });
        const auto timing_signal = add_output("top.timing");
        const auto monitor_signal = add_output("top.monitored");
        const auto switch_source = add_output("top.switch_source");
        const auto switch_target = interpreter.add_signal(
            { "top.switch_target",
                PackedLogic4::from_msb_string("Z"),
                ResolutionKind::sv_wire });

        Process monitor;
        monitor.id = 0U;
        monitor.name = "dependency_monitor";
        monitor.operations = {
            MonitorInstall {
                { MonitorValue {
                    MonitorValueKind::signal,
                    SignalRef::direct(monitor_signal),
                    OutputFormat::binary,
                    "monitored=" } },
                "",
                true,
                false,
                std::nullopt },
            Halt { }
        };
        (void)interpreter.add_process(std::move(monitor));

        Process sampled_reader;
        sampled_reader.id = 1U;
        sampled_reader.name = "sampled_dependency_reader";
        sampled_reader.register_count = 1U;
        sampled_reader.operations = {
            ReadSignal { 0U, SignalRef::direct(sampled_signal), SignalReadKind::past },
            Halt { }
        };
        (void)interpreter.add_process(std::move(sampled_reader));

        Process switch_connection;
        switch_connection.id = 2U;
        switch_connection.name = "dependency_switch";
        switch_connection.switch_source = switch_source;
        switch_connection.switch_target = switch_target;
        switch_connection.switch_bidirectional = true;
        switch_connection.initialize = false;
        switch_connection.operations = { Halt { } };
        (void)interpreter.add_process(std::move(switch_connection));

        const std::array outputs {
            native_signal,
            sampled_signal,
            path_source,
            timing_signal,
            monitor_signal,
            switch_source,
        };
        class DependencyWriter final : public ProcessExecutor {
        public:
            explicit DependencyWriter(const std::array<SignalId, 6>& signals)
            {
                for (const auto signal : signals) {
                    updates_.push_back(
                        { signal, Logic4Word { 1U, 1U, 0U }, 0U, false });
                }
            }

            [[nodiscard]] ProcessResumeResult resume(
                ProcessExecutionContext& context,
                const InstructionIndex start) override
            {
                require(start == 0U, "dependency writer initial PC");
                for (const auto& update : updates_) {
                    context.write_validated_update_words(
                        std::span { &update, 1U });
                }
                ProcessResumeResult result { 0U, 1U };
                result.external.kind = ExternalSuspendKind::halt;
                return result;
            }

        private:
            std::vector<ProcessUpdateWord> updates_;
        };

        Process writer;
        writer.id = 3U;
        writer.name = "dependency_writer";
        writer.operations = { Halt { } };
        for (const auto signal : outputs) {
            writer.driver_regions.push_back(
                { signal, 0U, 0U, true });
        }
        const auto writer_id = interpreter.add_process(std::move(writer));
        interpreter.set_process_executor(
            writer_id, std::make_unique<DependencyWriter>(outputs));

        ModulePath path;
        path.id = 0U;
        path.identity = "dependency.path";
        path.sources = { { path_source, 0U, 1U } };
        path.destinations = { { path_destination, 0U, 1U } };
        path.drivers = { writer_id };
        path.delays = { 0U };
        (void)interpreter.add_module_path(std::move(path));

        ModuleTimingCheck timing_check;
        timing_check.id = 0U;
        timing_check.identity = "dependency.timing";
        timing_check.kind = ModuleTimingCheckKind::period;
        timing_check.reference.terminal = { timing_signal, 0U, 1U };
        timing_check.reference.edge = ModulePathEdge::posedge;
        timing_check.limits = { 1 };
        (void)interpreter.add_module_timing_check(std::move(timing_check));
        interpreter.set_output_hook(
            [](const ProcessId,
                const std::string_view,
                const bool,
                const SimulationTick,
                const std::uint64_t) { });

        const auto result = interpreter.run();
        require(
            result.status == RunStatus::completed,
            "native dependency fixture completes");
        require(
            interpreter.signal_value(native_signal).to_msb_string() == "1",
            "an unrelated signal keeps the native word publication path");
        require(
            interpreter.signal_value(sampled_signal).to_msb_string() == "1"
                && interpreter.signal_value(path_source).to_msb_string() == "1"
                && interpreter.signal_value(timing_signal).to_msb_string()
                    == "1"
                && interpreter.signal_value(monitor_signal).to_msb_string()
                    == "1",
            "sampled, path, timing, and monitor dependencies retain checked updates");
    }
    const auto profile_counter = [](const std::string_view profile,
                                     const std::string_view name) {
        const auto key = std::string { name } + '=';
        const auto position = profile.find(key);
        require(position != std::string_view::npos,
            "native publication profile counter is present");
        const auto value_start = position + key.size();
        const auto value_end = profile.find_first_of(" \n", value_start);
        return static_cast<std::uint64_t>(std::stoull(std::string {
            profile.substr(value_start, value_end - value_start) }));
    };

    const auto summary = profile_output.str();
    const auto native_line_start
        = summary.find("fsim-profile: native-phase ");
    require(native_line_start != std::string::npos,
        "native publication profile line is present");
    const auto native_line_end = summary.find('\n', native_line_start);
    const auto initial_native_line = std::string_view { summary }.substr(
        native_line_start, native_line_end - native_line_start);
    require(
        summary.find("published=1") != std::string::npos
            && summary.find("rejected_structure=4") != std::string::npos
            && profile_counter(initial_native_line,
                   "shape_certificate_hits") > 0U
            && profile_counter(initial_native_line,
                   "shape_certificate_misses") > 0U,
        "one certified signal publishes while dependent signals fall back");

    enum class MutationCase : std::uint8_t {
        late_observer,
        deposit,
        force,
        multiple_writers,
    };
    struct MutationResult {
        RunStatus status { RunStatus::completed };
        SimulationTick time { };
        std::uint64_t delta { };
        std::string visible;
        std::string after_release;
        std::uint64_t publications { };
    };
    class SingleWordWriter final : public ProcessExecutor {
    public:
        SingleWordWriter(const SignalId signal, const Logic4Word value)
            : signal_ { signal }
            , value_ { value }
        {
        }

        [[nodiscard]] ProcessResumeResult resume(
            ProcessExecutionContext& context,
            const InstructionIndex start) override
        {
            require(start == 0U, "publication witness starts at zero");
            const ProcessUpdateWord update {
                signal_, value_, 0U, false
            };
            context.write_validated_update_words(
                std::span { &update, 1U });
            ProcessResumeResult result { 0U, 1U };
            result.external.kind = ExternalSuspendKind::halt;
            return result;
        }

    private:
        SignalId signal_ { };
        Logic4Word value_ { };
    };

    const auto run_mutation_case = [&](const MutationCase mutation,
                                       const bool disable_direct_commit) {
        const auto profile_begin = profile_output.str().size();
        std::unique_ptr<Interpreter> owned_interpreter;
        if (disable_direct_commit) {
            ScopedEnvironment direct_commit_environment {
                "FSIM_DISABLE_DIRECT_WORD_COMMIT", "1"
            };
            owned_interpreter = std::make_unique<Interpreter>();
        } else {
            ScopedEnvironment direct_commit_environment {
                "FSIM_DISABLE_DIRECT_WORD_COMMIT"
            };
            owned_interpreter = std::make_unique<Interpreter>();
        }
        auto& simulation = *owned_interpreter;
        const auto output = simulation.add_signal({
            "publication.runtime_mutation",
            PackedLogic4::from_msb_string("0"),
            ResolutionKind::sv_wire
        });
        const auto add_writer = [&](const ProcessId id,
                                    const char* name,
                                    const Logic4Word value) {
            Process process;
            process.id = id;
            process.name = name;
            process.operations = { Halt { } };
            process.driver_regions.push_back({ output, 0U, 0U, true });
            const auto process_id = simulation.add_process(
                std::move(process));
            simulation.set_process_executor(process_id,
                std::make_unique<SingleWordWriter>(output, value));
        };
        add_writer(0U, "publication.writer", Logic4Word { 1U, 0U, 0U });
        if (mutation == MutationCase::multiple_writers) {
            add_writer(1U, "publication.second_writer",
                Logic4Word { 1U, 1U, 0U });
        }

        simulation.start();
        if (mutation == MutationCase::late_observer) {
            const auto& retained = simulation.signal_value(output);
            (void)retained;
        } else if (mutation == MutationCase::deposit) {
            simulation.deposit_signal(
                output, PackedLogic4::from_msb_string("1"));
        } else if (mutation == MutationCase::force) {
            simulation.force_signal(
                output, PackedLogic4::from_msb_string("1"));
        }

        const auto run = simulation.run();
        MutationResult result;
        result.status = run.status;
        result.time = run.time;
        result.delta = run.delta;
        result.visible = simulation.signal_value_snapshot(output)
                             .to_msb_string();
        if (mutation == MutationCase::force) {
            simulation.release_signal(output);
            result.after_release = simulation.signal_value_snapshot(output)
                                       .to_msb_string();
        }
        owned_interpreter.reset();

        const auto profile_all = profile_output.str();
        const auto profile = std::string_view { profile_all }.substr(
            profile_begin);
        const auto line_start = profile.find("fsim-profile: native-phase ");
        require(line_start != std::string_view::npos,
            "mutation witness emits its native publication profile");
        const auto line_end = profile.find('\n', line_start);
        const auto native_line = profile.substr(
            line_start, line_end - line_start);
        result.publications = profile_counter(native_line, "published");
        return result;
    };

    for (const auto mutation : {
             MutationCase::late_observer,
             MutationCase::deposit,
             MutationCase::force,
             MutationCase::multiple_writers }) {
        const auto direct = run_mutation_case(mutation, false);
        const auto checked = run_mutation_case(mutation, true);
        require(direct.status == checked.status
                && direct.time == checked.time
                && direct.delta == checked.delta
                && direct.visible == checked.visible
                && direct.after_release == checked.after_release,
            "cached publication shape preserves runtime mutation semantics");
        if (mutation == MutationCase::late_observer) {
            require(direct.publications == 0U,
                "late observation uses checked publication");
        }
        if (mutation == MutationCase::force
            || mutation == MutationCase::multiple_writers) {
            require(direct.publications == 0U,
                "force and ambiguous writer ownership use checked publication");
        }
    }
}



} // namespace fsim::tests::runtime
