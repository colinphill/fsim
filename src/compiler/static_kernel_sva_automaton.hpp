// SPDX-License-Identifier: Apache-2.0
// Generated code for the attempt automata of concurrent assertion directives
// (IEEE 1800-2023 16.14): one function per distinct plan, which every tick
// site of the plan calls with its own arguments. The kernel code generator
// (static_kernel_codegen.cpp) names each automaton (sva_automaton_symbol),
// compiles it once per design or loads it from the cache, and emits the calls.
#pragma once

#include "../runtime/simir_static_kernel_native.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace llvm {
class Function;
class FunctionType;
class LLVMContext;
class Module;
}

namespace fsim::compiler {

/// The plan's automaton, an external function named `name` of
/// sva_automaton_type in `module`; `check` adds the FSIM_KERNEL_SVA_CHECK
/// differential check.
[[nodiscard]] llvm::Function* emit_sva_automaton(llvm::Module& module,
    const runtime::simir::static_kernel_detail::SvaNativePlan& plan, bool check, const std::string& name);

/// The type of every automaton: `void (ptr frame, ptr registers, i32 at,
/// i64 aux, i64 guards, i64 start, i64 disabled, i64 result, ptr positions)`.
[[nodiscard]] llvm::FunctionType* sva_automaton_type(llvm::LLVMContext& context);

/// The source positions of a plan, which its automaton reads from the
/// site's table.
[[nodiscard]] std::vector<std::uint64_t> sva_position_words(
    const runtime::simir::static_kernel_detail::SvaNativePlan& plan);

} // namespace fsim::compiler
