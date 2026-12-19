// SPDX-License-Identifier: Apache-2.0
// The warm manifest (Q-C2-7): which cached object holds each canonical
// template's code, so a run links that code without loading the generator
// (and LLVM). The generator writes it (static_kernel_codegen.cpp); the
// generator's loader reads it (static_kernel_codegen_loader.cpp).
#pragma once

#include "../runtime/simir_static_kernel_native.hpp"
#include "fsim/support/payload_checksum.hpp"

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fsim::compiler::warm_manifest {

inline constexpr std::string_view magic = "fsim-warm-manifest-v4\n";

/// FSIM_KERNEL_SVA_CHECK: every generated tick is followed by the host
/// monitor's on a copy of the block, and the blocks must agree
/// (StaticKernel::sva_check_run).
[[nodiscard]] inline bool sva_verify_enabled()
{
    // FSIM_KERNEL_VERIFY: the generated tick records itself for the replay.
    static const bool enabled = std::getenv("FSIM_KERNEL_VERIFY") != nullptr;
    return enabled;
}

[[nodiscard]] inline bool sva_check_enabled()
{
    static const bool enabled = std::getenv("FSIM_KERNEL_SVA_CHECK") != nullptr;
    return enabled;
}

/// Appends the bytes of a directive's plan that its automaton depends on;
/// the source positions only with `positions` (a template's key: its
/// position tables), not for the automaton's own symbol (sva_automaton_
/// symbol), which every site of the plan shares.
inline void append_sva_plan(std::string& text,
    const runtime::simir::static_kernel_detail::SvaNativePlan& plan, const bool positions)
{
    const auto append = [&](const auto& value) {
        text.append(reinterpret_cast<const char*>(&value), sizeof(value));
    };
    const auto append_all = [&](const auto& values) {
        append(values.size());
        for (const auto& value : values) {
            append(value);
        }
    };
    append(plan.root);
    append(plan.every_match);
    append_all(plan.clock_guards);
    append(plan.sequences.size());
    for (const auto& sequence : plan.sequences) {
        append(sequence.counters);
        append(sequence.locals_base);
        append(sequence.state_base);
        append(sequence.code.size());
        for (const auto& step : sequence.code) {
            append(step.op);
            append(step.a);
            append(step.b);
            append(step.c);
            append(step.lo);
            append(step.hi);
            if (positions) {
                append(step.line);
                append(step.column);
            }
            append(step.lo_slot);
            append(step.hi_slot);
        }
    }
    append(plan.properties.size());
    for (const auto& property : plan.properties) {
        append(property.kind);
        append(property.overlapped);
        append(property.synchronous);
        append(property.strong);
        append(property.clock);
        append(property.sequence);
        append(property.child);
        append_all(property.children);
        append(property.guard);
        append(property.lo);
        append(property.lo_slot);
        append(property.hi);
        append(property.hi_slot);
        if (positions) {
            append(property.line);
            append(property.column);
        }
        append(property.guard_expression);
        append_all(property.initializers);
        append_all(property.instances);
    }
    if (positions) {
        append_all(plan.guard_positions);
    } else {
        append(plan.guard_positions.size());
    }
    append_all(plan.local_offset);
    append_all(plan.local_size);
    append_all(plan.local_width);
    append(plan.locals_words);
    append_all(plan.expression_target);
    append(plan.local_sets.size());
    for (const auto& set : plan.local_sets) {
        append_all(set);
    }
    append(plan.memo_stride);
}

/// The settings the generator's code depends on (its identity's, and the
/// manifest key's: a manifest written under other settings is not linked).
[[nodiscard]] inline std::string knob_identity()
{
    std::string identity;
    for (const char* name : { "FSIM_STATIC_KERNEL_LOCAL_REGISTERS",
             "FSIM_STATIC_KERNEL_VHDL_LOCALS", "FSIM_STATIC_KERNEL_RUN_LOCALS",
             "FSIM_STATIC_KERNEL_OPT_MAX_SIZE",
             "FSIM_STATIC_KERNEL_OPT_MIN_SIZE", "FSIM_STATIC_KERNEL_OPT_FULL",
             "FSIM_STATIC_KERNEL_OPT_LEVEL", "FSIM_STATIC_KERNEL_OPT_LOOPS",
             "FSIM_STATIC_KERNEL_CODEGEN_LEVEL", "FSIM_STATIC_KERNEL_NO_FAST_ISEL",
             "FSIM_STATIC_KERNEL_HOT_LEVEL", "FSIM_STATIC_KERNEL_HOT_FAST_ISEL",
             "FSIM_STATIC_KERNEL_WARM_LEVEL", "FSIM_STATIC_KERNEL_WARM_FAST_ISEL",
             "FSIM_STATIC_KERNEL_HOT_THRESHOLD", "FSIM_STATIC_KERNEL_HOT_PROGRAM_MAX",
             "FSIM_STATIC_KERNEL_HOT_LAZY_MAX", "FSIM_STATIC_KERNEL_TIER_UP_MAX",
             "FSIM_STATIC_KERNEL_PIPELINE", "FSIM_STATIC_KERNEL_HOT_PIPELINE",
             "FSIM_STATIC_KERNEL_LLVM_ARGS", "FSIM_STATIC_KERNEL_OUTLINE_STORES",
             "FSIM_STATIC_KERNEL_TEST_NATIVE_DEOPT" }) {
        const char* value = std::getenv(name);
        identity += ";";
        identity += name;
        identity += "=";
        identity += value != nullptr ? value : "-";
    }
    return identity;
}

/// What a template's code depends on beyond the kernel's canonical
/// templates (which the manifest's key names): a manifest entry is used only
/// for a template with the same check. It digests the body fields the
/// generator's content key (template_key) reads, so a restored body that
/// differs from the one the code was compiled for never reuses that code
/// (the generator's own lookup would miss and recompile); the directives'
/// plans with their checking modes too (the code embeds their layouts),
/// their automata by their own cache keys.
/// A late entry (Manifest::late) is found by its check alone, so the
/// digest has 128 bits: two XXH64 streams of the same fields after
/// different first bytes.
[[nodiscard]] inline std::string check(
    const runtime::simir::StaticKernelTemplate& code, bool with_code = true);

/// The check of an entry without code: the template's form only (nothing
/// is linked for it, so nothing stale can run).
[[nodiscard]] inline std::string shape_check(
    const runtime::simir::StaticKernelTemplate& code)
{
    return check(code, false);
}

/// An entry with code checks the digest (`with_code`), the others the form.
[[nodiscard]] inline std::string check(
    const runtime::simir::StaticKernelTemplate& code, const bool with_code)
{
    const unsigned flags = (code.vhdl ? 1U : 0U) | (code.two_state ? 2U : 0U)
        | (code.observer_hooks ? 4U : 0U) | (code.resume_points != nullptr ? 8U : 0U);
    // Fields gather in a buffer hashed per 64 KiB: a cr_fc template holds
    // ~450k instructions, and an update per field cost ~90 ms a run.
    support::Xxh64 digest;
    support::Xxh64 second;
    {
        static constexpr char first_salt[] = "fsim-warm-check-a";
        static constexpr char second_salt[] = "fsim-warm-check-b";
        digest.update(std::string_view { first_salt });
        second.update(std::string_view { second_salt });
    }
    std::string buffer;
    constexpr std::size_t chunk = std::size_t { 1 } << 16U;
    buffer.reserve(chunk + 64U);
    const auto flush = [&] {
        digest.update(std::string_view { buffer });
        second.update(std::string_view { buffer });
        buffer.clear();
    };
    const auto append = [&](const auto& value) {
        static_assert(std::is_trivially_copyable_v<std::decay_t<decltype(value)>>);
        buffer.append(reinterpret_cast<const char*>(&value), sizeof(value));
        if (buffer.size() >= chunk) {
            flush();
        }
    };
    const auto append_all = [&](const auto& values) {
        append(values.size());
        for (const auto& value : values) {
            append(value);
        }
    };
    std::size_t instructions = code.body != nullptr ? code.body->code.size() : 0U;
    if (!with_code) {
        return std::to_string(static_cast<unsigned>(code.tier)) + "."
            + std::to_string(flags) + "." + std::to_string(instructions);
    }
    if (code.body != nullptr) {
        const auto& body = *code.body;
        append(body.code.size());
        for (const auto& inst : body.code) {
            append(inst.op);
            append(inst.sub);
            append(inst.flags);
            append(inst.width);
            append(inst.d);
            append(inst.x);
            append(inst.y);
            append(inst.z);
            append(inst.offset);
            append(inst.aux);
            append(inst.imm_a);
            append(inst.imm_b);
        }
        append(body.register_count());
        append_all(body.register_widths);
        append(body.indices.size());
        for (const auto& index : body.indices) {
            append(index.index);
            append(index.left);
            append(index.right);
            append(index.base_offset);
            append(index.strict);
        }
        append(body.parts.size());
        for (const auto& part : body.parts) {
            append(part.left);
            append(part.right);
            append(part.base);
            append(part.base_offset);
            append(part.width);
            append(part.increasing);
            append(part.source_descending);
        }
        append(body.concat.size());
        for (const auto& operand : body.concat) {
            append(operand.reg);
            append(operand.width);
            append(operand.unknown);
        }
        append_all(body.wide_base);
        // Aliased formals change the code (closure audit 1(a)).
        append(body.alias_slots.size());
        for (const auto& alias : body.alias_slots) {
            append(alias.first);
            append(alias.pairs);
            append(alias.slot);
            append(alias.inout);
        }
        append_all(body.string_operands);
        append_all(body.coverage_counters);
        append_all(body.string_formats);
        append(body.string_bytes.size());
        flush();
        digest.update(std::string_view { body.string_bytes });
        second.update(std::string_view { body.string_bytes });
        append(body.wide_constants.size());
        for (const auto& word : body.wide_constants) {
            append(word.a);
            append(word.b);
        }
        // The directives' plans (their layouts are in the code) and whether
        // they are checked, as template_key digests them.
        append(body.sva_plans.size());
        if (!body.sva_plans.empty()) {
            std::string plans;
            for (const auto& plan : body.sva_plans) {
                append_sva_plan(plans, plan, true);
            }
            append(plans.size());
            flush();
            digest.update(std::string_view { plans });
            second.update(std::string_view { plans });
        }
        append(sva_check_enabled());
        append(sva_verify_enabled());
        append(body.entry);
        append_all(body.return_targets);
        append(body.shadow_base);
        append_all(body.tracked);
        append_all(body.u_mode);
        append_all(body.u_operand_begin);
        append_all(body.u_operands);
        append(body.call_stack_base);
        append_all(body.resume_entries);
        if (code.observer_hooks) {
            append_all(body.statement_starts);
            append_all(body.variable_stores);
            append_all(body.container_publishes);
        }
    }
    if (!code.two_state && code.resume_points != nullptr) {
        append_all(*code.resume_points);
    }
    // (Two-state code keeps run-local registers by them.)
    if (code.two_state && code.post_run_reads != nullptr) {
        append(std::uint8_t { 1 });
        append_all(*code.post_run_reads);
    }
    flush();
    static constexpr char digits[] = "0123456789abcdef";
    std::string hex(32U, '0');
    for (const auto [value, at] : { std::pair { digest.finish(), std::size_t { 0 } },
             std::pair { second.finish(), std::size_t { 16 } } }) {
        for (std::size_t nibble = 0U; nibble < 16U; ++nibble) {
            hex[at + nibble] = digits[(value >> (60U - 4U * nibble)) & 15U];
        }
    }
    return std::to_string(static_cast<unsigned>(code.tier)) + "."
        + std::to_string(flags) + "." + std::to_string(instructions) + "." + hex;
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
    /// Templates a run compiled or restored after the kernel's canonical
    /// ones (an operation tier, a full template that continues two-state
    /// code, a tier-up copy), each with code, found by its check: a later
    /// run links them without the generator too (closure audit item 3(a)).
    std::vector<Entry> late;
};

/// "magic" "<templates> <objects> <automata> <late>\n", an object key per
/// line, "<key> <symbol>" per automaton, then per template and per late
/// entry "<check> <object index|-> <symbol|-> <resume count> <resume
/// point>..." (a late entry always has an object).
[[nodiscard]] inline std::string write(const Manifest& manifest)
{
    std::string text { magic };
    text += std::to_string(manifest.entries.size()) + " "
        + std::to_string(manifest.objects.size()) + " "
        + std::to_string(manifest.automata.size()) + " "
        + std::to_string(manifest.late.size()) + "\n";
    for (const auto& object : manifest.objects) {
        text += object + "\n";
    }
    for (const auto& [object, symbol] : manifest.automata) {
        text += object + " " + symbol + "\n";
    }
    for (const auto* list : { &manifest.entries, &manifest.late }) {
        for (const auto& entry : *list) {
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
    std::size_t late { };
    if (!number(templates) || !number(objects) || !number(automata) || !number(late)
        || templates > limit || objects > limit || automata > limit || late > limit) {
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
    manifest.late.resize(late);
    for (auto* list : { &manifest.entries, &manifest.late }) {
        for (auto& entry : *list) {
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
            if (list == &manifest.late && !entry.object) {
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
