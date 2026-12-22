// SPDX-License-Identifier: Apache-2.0
#include "systemverilog_generated_class_identity.hpp"

#include "fsim/semantic/systemverilog_class_specialization.hpp"

#include <charconv>
#include <system_error>

namespace fsim::semantic::sv {

std::string encoded(const std::string_view value)
{
    return std::to_string(value.size()) + ":" + std::string { value };
}

std::string generated_class_identity(const std::string_view base_identity,
    const std::span<const std::pair<std::string, std::string>> environment)
{
    std::string identity { base_identity };
    identity += "#gen{";
    // An instance path is written with its length: it may hold any
    // character of an escaped identifier.
    for (const auto& [name, value] : environment) {
        identity += encoded(name) + '='
            + (name == class_instance_environment ? encoded(value) : value)
            + ';';
    }
    identity += '}';
    return identity;
}

std::optional<GeneratedIdentity> split_generated_identity(
    const std::string_view specialization_identity)
{
    // "<length>:<name>=<value>;" entries as specialize_generated writes
    // them, an instance path with a length prefix of its own.
    const auto parse = [](std::string_view rest)
        -> std::optional<std::vector<std::pair<std::string, std::string>>> {
        const auto counted = [&rest](const char terminator)
            -> std::optional<std::string_view> {
            std::size_t length { };
            const auto colon = rest.find(':');
            const auto [end, error] = std::from_chars(rest.data(),
                rest.data() + (colon == std::string_view::npos ? 0U : colon),
                length);
            if (colon == std::string_view::npos || error != std::errc { }
                || end != rest.data() + colon
                || colon + 1U + length >= rest.size()
                || rest[colon + 1U + length] != terminator) {
                return std::nullopt;
            }
            const auto text = rest.substr(colon + 1U, length);
            rest.remove_prefix(colon + 2U + length);
            return text;
        };
        std::vector<std::pair<std::string, std::string>> environment;
        while (!rest.empty()) {
            const auto name = counted('=');
            if (!name) {
                return std::nullopt;
            }
            if (*name == class_instance_environment) {
                const auto path = counted(';');
                if (!path) {
                    return std::nullopt;
                }
                environment.emplace_back(
                    std::string { *name }, std::string { *path });
                continue;
            }
            const auto semicolon = rest.find(';');
            if (semicolon == std::string_view::npos) {
                return std::nullopt;
            }
            environment.emplace_back(std::string { *name },
                std::string { rest.substr(0U, semicolon) });
            rest.remove_prefix(semicolon + 1U);
        }
        return environment;
    };
    constexpr std::string_view marker { "#gen{" };
    const auto angle = specialization_identity.find('<');
    if (angle == std::string_view::npos
        || specialization_identity.back() != '}') {
        return std::nullopt;
    }
    // The base specialization's actuals may name a generated class of
    // their own: the suffix is the first marker whose entries parse.
    for (auto start = specialization_identity.find(marker, angle);
         start != std::string_view::npos;
         start = specialization_identity.find(marker, start + 1U)) {
        const auto environment = parse(specialization_identity.substr(
            start + marker.size(),
            specialization_identity.size() - start - marker.size() - 1U));
        if (environment) {
            return GeneratedIdentity { start, std::move(*environment) };
        }
    }
    return std::nullopt;
}

std::string_view generated_specialization_source(
    const std::string_view specialization_identity)
{
    const auto generated = split_generated_identity(specialization_identity);
    return generated
        ? specialization_identity.substr(0U, generated->marker)
        : specialization_identity;
}

} // namespace fsim::semantic::sv
