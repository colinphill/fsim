// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>

// The payload schemas of a design artifact. They live apart from
// design_artifact.hpp so that a schema bump recompiles only the codecs and the
// tests that name a schema.

namespace fsim::app {

inline constexpr std::uint32_t kRuntimeStateSchema = 156;
/// The specializations' VPI tables payload (Q-C4-7 s2a).
inline constexpr std::uint32_t kVpiTablesStateSchema = 2;
inline constexpr std::uint32_t kSemanticStateSchema = 10;
inline constexpr std::uint32_t kDesignIrStateSchema = 32;
inline constexpr std::uint32_t kCompiledHirBundleSchema = 16;
inline constexpr std::uint32_t kSystemVerilogConstraintHirStateSchema = 71;
inline constexpr std::uint32_t kSystemVerilogCoverageStateSchema = 13;
inline constexpr std::uint32_t kSystemVerilogUvmStateSchema = 4;
inline constexpr std::uint32_t kSystemVerilogClassSpecializationStateSchema = 13;
inline constexpr std::uint32_t kVhdlHirStateSchema = 43;

} // namespace fsim::app
