// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "elaborator_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace fsim::elaboration {

/// The registers and operations of the process being lowered: what a
/// component needs to add code to it.
struct RegisterCode {
    runtime::simir::RegisterId& next;
    std::vector<std::size_t>& widths;
    std::vector<frontend::ValueDomain>& domains;
    runtime::simir::OperationList& operations;

    [[nodiscard]] runtime::simir::RegisterId allocate(
        const std::size_t width, const frontend::ValueDomain domain) const
    {
        const auto id = next++;
        widths.push_back(width);
        domains.push_back(domain);
        return id;
    }

    [[nodiscard]] runtime::simir::RegisterId constant(
        runtime::PackedLogic4 value, const frontend::ValueDomain domain) const
    {
        const auto target = allocate(value.width(), domain);
        operations.emplace_back(
            runtime::simir::LoadConstant { target, std::move(value) });
        return target;
    }
};

} // namespace fsim::elaboration
