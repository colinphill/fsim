// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_hir.hpp"

namespace fsim::semantic {

/// The type `use` denotes when the type name it writes stands for
/// `replacement`: that type under the packed and unpacked dimensions, the
/// container form and the class specialization the use adds (IEEE 1800-2023
/// 6.18, 7.4).
[[nodiscard]] sv::TypeReference retain_systemverilog_declarator(
    sv::TypeReference replacement, const sv::TypeReference& use,
    bool packed_element = false);

} // namespace fsim::semantic
