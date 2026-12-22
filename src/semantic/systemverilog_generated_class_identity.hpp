// SPDX-License-Identifier: Apache-2.0
// The identities of class specializations made for one generated scope or
// design element instance (IEEE 1800-2023 6.22, 27.4): written from the
// specialization they are made from and the scope's names, and read back.
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::semantic::sv {

/// `value` with its length before it, so an identity holding any text reads
/// back unambiguously.
[[nodiscard]] std::string encoded(std::string_view value);

struct GeneratedIdentity {
    std::size_t marker { };
    std::vector<std::pair<std::string, std::string>> environment;
};

/// The identity of the specialization `base_identity` names in the scope
/// `environment` gives the genvar values and instance path of.
[[nodiscard]] std::string generated_class_identity(
    std::string_view base_identity,
    std::span<const std::pair<std::string, std::string>> environment);

/// The "#gen{...}" suffix of a generated specialization's identity: where it
/// starts and the environment it names; none for any other identity.
[[nodiscard]] std::optional<GeneratedIdentity> split_generated_identity(
    std::string_view specialization_identity);

} // namespace fsim::semantic::sv
