// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>

namespace fsim::support {

/// The host processor as generated machine code depends on it, without the
/// code generator: on x86-64 the raw CPUID leaves that name the vendor,
/// family, model and instruction-set features (not the per-core APIC ids)
/// and the register state the system enables (XCR0), as text. Two hosts
/// with the same fingerprint run the same generated code. Empty on other
/// architectures: callers then rely on the code generator's own check.
[[nodiscard]] std::string host_cpu_fingerprint();

} // namespace fsim::support
