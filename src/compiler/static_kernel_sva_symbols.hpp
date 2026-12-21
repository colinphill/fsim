// SPDX-License-Identifier: Apache-2.0
// The symbols of the concurrent assertions' attempt automata in generated
// kernel code (IEEE 1800-2023 16.14; static_kernel_sva_automaton.hpp): one
// function per distinct plan, named by a hash of the plan, and the automata a
// compiled object calls. A stored object may hold templates of
// another design of the same cache, which call that design's automata: the
// object itself says which, so it is linked after them.
#pragma once

#include "../runtime/simir_static_kernel_native.hpp"

#include <string>
#include <vector>

namespace llvm {
class MemoryBufferRef;
}

namespace fsim::compiler {

/// The symbol of a plan's automaton (emit_sva_automaton): one function per
/// distinct plan for the whole design, which every tick site of the plan, in
/// any template, calls with its own arguments. The name is a hash of the
/// plan without its source positions and of the check and verify modes the
/// code is generated for.
[[nodiscard]] std::string sva_automaton_symbol(
    const runtime::simir::static_kernel_detail::SvaNativePlan& plan);

/// The automata a compiled object calls: its undefined symbols that are
/// automaton names, each once, in symbol-table order. `global_prefix` is the
/// target's symbol prefix (DataLayout::getGlobalPrefix, '\0' for none). An
/// object that cannot be read calls none (its link then fails as before).
[[nodiscard]] std::vector<std::string> sva_automata_called(
    llvm::MemoryBufferRef object, char global_prefix);

} // namespace fsim::compiler
