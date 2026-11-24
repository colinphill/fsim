// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace fsim::diagnostic {
class Engine;
}

namespace fsim::semantic {
class CompiledDesign;
}

namespace fsim::app::application_detail {

// Match separately compiled VHDL package bodies against their declarations
// and install deferred-constant completion identities in the linked HIR.
// Source compilation may retain a declaration before its body is available;
// elaboration requires every selected package to be complete.
[[nodiscard]] bool validate_and_link_vhdl_compiled_environment(
    semantic::CompiledDesign&, diagnostic::Engine&,
    bool allow_missing_package_bodies);

// The two halves of validate_and_link_vhdl_compiled_environment for a
// compile that analyzes its units (gate BD2 K3). Before analysis: pair each
// deferred constant with its full declaration (IEEE 1076-2019 4.8; the
// body's analysis reads Declaration::completion) and report a body without
// its declaration, one of another standard, a missing or nondeferred full
// declaration (FSIM-FE-VHORDER-002/011, FSIM-FE-VHDECL-001/003). After
// analysis and typing: the conformance of each pair and of each subprogram
// body (FSIM-FE-VHDECL-002/004), decided on the stored results.
[[nodiscard]] bool link_vhdl_package_completions(
    semantic::CompiledDesign&, diagnostic::Engine&,
    bool allow_missing_package_bodies);
[[nodiscard]] bool validate_vhdl_package_conformance(
    semantic::CompiledDesign&, diagnostic::Engine&,
    bool allow_missing_package_bodies);

} // namespace fsim::app::application_detail
