// SPDX-License-Identifier: Apache-2.0
// The warm manifest (Q-C2-7): which cached object holds each canonical
// template's code, so a run links that code without loading the generator
// (and LLVM). The generator writes it (static_kernel_codegen.cpp); the
// generator's loader reads it (static_kernel_codegen_loader.cpp).
#pragma once

#include "../runtime/simir_static_kernel_native.hpp"

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::compiler::warm_manifest {

inline constexpr std::string_view magic = "fsim-warm-manifest-v1\n";

/// What a template's code depends on beyond the kernel's canonical
/// templates (which the manifest's key names): a manifest entry is used only
/// for a template with the same check.
[[nodiscard]] inline std::string check(
    const runtime::simir::StaticKernelTemplate& code)
{
    const unsigned flags = (code.vhdl ? 1U : 0U) | (code.two_state ? 2U : 0U)
        | (code.observer_hooks ? 4U : 0U) | (code.resume_points != nullptr ? 8U : 0U);
    return std::to_string(static_cast<unsigned>(code.tier)) + "."
        + std::to_string(flags) + "."
        + std::to_string(code.body != nullptr ? code.body->code.size() : 0U);
}

struct Entry {
    std::string check;
    /// Index into Manifest::objects; none when the template has no code.
    std::optional<std::uint32_t> object;
    std::string symbol;
    std::vector<std::uint32_t> resume_points;
};

struct Manifest {
    /// Cache keys of the templates' objects.
    std::vector<std::string> objects;
    /// The attempt automata the templates call: cache key and symbol.
    std::vector<std::pair<std::string, std::string>> automata;
    std::vector<Entry> entries;
};

/// "magic" "<templates> <objects> <automata>\n", an object key per line,
/// "<key> <symbol>" per automaton, then per template
/// "<check> <object index|-> <symbol|-> <resume count> <resume point>...".
[[nodiscard]] inline std::string write(const Manifest& manifest)
{
    std::string text { magic };
    text += std::to_string(manifest.entries.size()) + " "
        + std::to_string(manifest.objects.size()) + " "
        + std::to_string(manifest.automata.size()) + "\n";
    for (const auto& object : manifest.objects) {
        text += object + "\n";
    }
    for (const auto& [object, symbol] : manifest.automata) {
        text += object + " " + symbol + "\n";
    }
    for (const auto& entry : manifest.entries) {
        text += entry.check;
        if (entry.object) {
            text += " " + std::to_string(*entry.object) + " " + entry.symbol;
        } else {
            text += " - -";
        }
        text += " " + std::to_string(entry.resume_points.size());
        for (const auto point : entry.resume_points) {
            text += " " + std::to_string(point);
        }
        text += "\n";
    }
    return text;
}

[[nodiscard]] inline std::optional<Manifest> read(std::string_view text)
{
    if (!text.starts_with(magic)) {
        return std::nullopt;
    }
    text.remove_prefix(magic.size());
    const auto token = [&]() -> std::optional<std::string_view> {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\n')) {
            text.remove_prefix(1U);
        }
        if (text.empty()) {
            return std::nullopt;
        }
        const auto end = text.find_first_of(" \n");
        const auto word = text.substr(0U, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end);
        return word;
    };
    const auto number = [&](auto& value) {
        const auto word = token();
        if (!word) {
            return false;
        }
        const auto [end, error] = std::from_chars(word->data(),
            word->data() + word->size(), value);
        return error == std::errc { } && end == word->data() + word->size();
    };
    constexpr std::size_t limit = std::size_t { 1 } << 24U;
    std::size_t templates { };
    std::size_t objects { };
    std::size_t automata { };
    if (!number(templates) || !number(objects) || !number(automata)
        || templates > limit || objects > limit || automata > limit) {
        return std::nullopt;
    }
    Manifest manifest;
    manifest.objects.reserve(objects);
    for (std::size_t index = 0U; index < objects; ++index) {
        const auto key = token();
        if (!key) {
            return std::nullopt;
        }
        manifest.objects.emplace_back(*key);
    }
    for (std::size_t index = 0U; index < automata; ++index) {
        const auto key = token();
        const auto symbol = token();
        if (!key || !symbol) {
            return std::nullopt;
        }
        manifest.automata.emplace_back(std::string { *key }, std::string { *symbol });
    }
    manifest.entries.resize(templates);
    for (auto& entry : manifest.entries) {
        const auto checked = token();
        const auto object = token();
        const auto symbol = token();
        std::size_t count { };
        if (!checked || !object || !symbol || !number(count) || count > limit) {
            return std::nullopt;
        }
        entry.check = *checked;
        if (*object != "-") {
            std::uint32_t index { };
            const auto [end, error] = std::from_chars(object->data(),
                object->data() + object->size(), index);
            if (error != std::errc { } || end != object->data() + object->size()
                || index >= manifest.objects.size() || *symbol == "-") {
                return std::nullopt;
            }
            entry.object = index;
            entry.symbol = *symbol;
        }
        entry.resume_points.resize(count);
        for (auto& point : entry.resume_points) {
            if (!number(point)) {
                return std::nullopt;
            }
        }
    }
    if (token()) {
        return std::nullopt;
    }
    return manifest;
}

} // namespace fsim::compiler::warm_manifest
