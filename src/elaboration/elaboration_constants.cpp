// SPDX-License-Identifier: Apache-2.0
#include "elaborator_internal.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <limits>

namespace fsim::elaboration::elaboration_detail {

bool is_two_state_domain(const frontend::ValueDomain domain) noexcept
{
    return domain == frontend::ValueDomain::Bit2
        || domain == frontend::ValueDomain::Boolean
        || domain == frontend::ValueDomain::Integer;
}

ValueKind value_kind(const frontend::ValueDomain domain) noexcept
{
    return domain == frontend::ValueDomain::Logic9
        ? ValueKind::logic9
        : ValueKind::logic4;
}

std::string simple_top_name(std::string_view top)
{
    // A Verilog escaped identifier (`lib.\t.has.dots`) keeps its dots and
    // colons (IEEE 1800-2023 5.6.1).
    // The name keeps one terminating space, as the parser's does.
    if (const auto escape = top.find('\\');
        escape != std::string_view::npos) {
        auto name = top.substr(escape);
        while (!name.empty() && name.back() == ' ') {
            name.remove_suffix(1U);
        }
        return std::string { name } + ' ';
    }
    if (const auto colon = top.rfind(':');
        colon != std::string_view::npos) {
        top.remove_prefix(colon + 1U);
    }
    if (const auto dot = top.rfind('.'); dot != std::string_view::npos) {
        top.remove_prefix(dot + 1U);
    }
    if (const auto architecture = top.find('(');
        architecture != std::string_view::npos) {
        top = top.substr(0U, architecture);
    }
    return std::string { top };
}

std::optional<std::uint64_t> unsigned_decimal(std::string_view text)
{
    std::string cleaned { text };
    cleaned.erase(
        std::remove(cleaned.begin(), cleaned.end(), '_'), cleaned.end());
    std::uint64_t value { };
    const auto result = std::from_chars(
        cleaned.data(), cleaned.data() + cleaned.size(), value);
    if (result.ec != std::errc { }
        || result.ptr != cleaned.data() + cleaned.size()) {
        return std::nullopt;
    }
    return value;
}

PackedLogic4 unsigned_value(
    const std::uint64_t value,
    const std::size_t width)
{
    PackedLogic4 result(width, Logic4::zero);
    for (std::size_t bit { }; bit < width && bit < 64U; ++bit) {
        result.set(bit,
            ((value >> bit) & 1U) != 0U ? Logic4::one : Logic4::zero);
    }
    return result;
}

PackedLogic4 integer_value(
    const std::int64_t value,
    const std::size_t width)
{
    PackedLogic4 result(
        width, value < 0 ? Logic4::one : Logic4::zero);
    const auto encoded = static_cast<std::uint64_t>(value);
    for (std::size_t bit { }; bit < width && bit < 64U; ++bit) {
        result.set(bit,
            ((encoded >> bit) & 1U) != 0U
                ? Logic4::one
                : Logic4::zero);
    }
    return result;
}

bool checked_add(
    const std::int64_t left,
    const std::int64_t right,
    std::int64_t& result)
{
    if ((right > 0
            && left > std::numeric_limits<std::int64_t>::max() - right)
        || (right < 0
            && left < std::numeric_limits<std::int64_t>::min() - right)) {
        return false;
    }
    result = left + right;
    return true;
}

bool checked_subtract(
    const std::int64_t left,
    const std::int64_t right,
    std::int64_t& result)
{
    if ((right < 0
            && left > std::numeric_limits<std::int64_t>::max() + right)
        || (right > 0
            && left < std::numeric_limits<std::int64_t>::min() + right)) {
        return false;
    }
    result = left - right;
    return true;
}

bool checked_multiply(
    const std::int64_t left,
    const std::int64_t right,
    std::int64_t& result)
{
    if (left == 0 || right == 0) {
        result = 0;
        return true;
    }
    if ((left == -1 && right == std::numeric_limits<std::int64_t>::min())
        || (right == -1
            && left == std::numeric_limits<std::int64_t>::min())) {
        return false;
    }
    if (left > 0) {
        if ((right > 0
                && left > std::numeric_limits<std::int64_t>::max() / right)
            || (right < 0
                && right
                    < std::numeric_limits<std::int64_t>::min() / left)) {
            return false;
        }
    } else if ((right > 0
                   && left
                       < std::numeric_limits<std::int64_t>::min() / right)
        || (right < 0
            && left < std::numeric_limits<std::int64_t>::max() / right)) {
        return false;
    }
    result = left * right;
    return true;
}

frontend::SourceSpan compiled_source_span(
    const semantic::CompiledDesign& compiled,
    const semantic::SourceSpanId source)
{
    frontend::SourceSpan result;
    const auto& spans = compiled.semantics.source_spans();
    if (!source.valid() || source.value() >= spans.size()) {
        return result;
    }
    const auto& span = spans[source.value()];
    result.source_name = span.logical_name.str();
    result.begin = { static_cast<std::size_t>(span.begin.offset),
        span.begin.line, span.begin.column };
    result.end = { static_cast<std::size_t>(span.end.offset),
        span.end.line, span.end.column };
    const auto& files = compiled.semantics.source_files();
    if (span.file.valid() && span.file.value() < files.size()) {
        result.physical_source_name
            = files[span.file.value()].physical_name;
    }
    const auto& expansions = compiled.semantics.expansions();
    auto expansion = span.expansion;
    while (expansion && expansion->valid()
        && expansion->value() < expansions.size()) {
        const auto& record = expansions[expansion->value()];
        result.expansion_stack.push_back(record.description);
        expansion = record.parent;
    }
    std::ranges::reverse(result.expansion_stack);
    return result;
}

namespace {

// Verify mode: whether SystemVerilog text writes a '.' outside escaped
// identifiers (an escaped identifier runs from '\\' to white space, 5.6.1).
bool systemverilog_text_dotted(const std::string_view text)
{
    for (std::size_t index { }; index < text.size(); ++index) {
        if (text[index] == '\\') {
            while (index < text.size() && text[index] != ' '
                && text[index] != '\t' && text[index] != '\n') {
                ++index;
            }
        } else if (text[index] == '.') {
            return true;
        }
    }
    return false;
}

} // namespace

bool systemverilog_selected_name(const semantic::sv::Expression& expression)
{
    // A member select names the item and at least one member (7.2, 8.11);
    // `this`, or an item analysis marked alone (`UVM_PORT`), selects none.
    const bool keyed = (expression.hierarchical
                           && expression.hierarchical->components.size() >= 2U)
        || (expression.member_select
            && (!expression.item_member
                || expression.item_member->components.size() >= 2U));
    // A literal or operator is no name (keyed: none); a name the compiler
    // made has no text to check.
    if (semantic::lookup_verify_enabled()
        && expression.kind == semantic::sv::ExpressionKind::name
        && !expression.text.empty()) {
        const bool spelled = systemverilog_text_dotted(expression.text);
        if (spelled != keyed) {
            std::fprintf(stderr,
                "systemverilog_selected_name: '%s' keyed %d, text %d\n",
                expression.text.c_str(), keyed ? 1 : 0, spelled ? 1 : 0);
            semantic::lookup_mismatch("systemverilog_selected_name");
        }
    }
    return keyed;
}

bool vhdl_selected_object_name(const semantic::vhdl::Expression& expression)
{
    // A dotted name typing read otherwise (a method call `obj.m`, a type
    // mark `std.standard.time`) is no object name: callers verify their own
    // result against the spelling.
    return expression.referenced_name
        && expression.referenced_name->part_count >= 2U;
}

bool vhdl_selects_subelement(const semantic::vhdl::Expression& expression)
{
    const auto* const name = expression.referenced_name
        ? &*expression.referenced_name
        : nullptr;
    const bool keyed = name != nullptr
        && (!name->element_positions.empty() || name->all_suffixes != 0U);
    if (semantic::lookup_verify_enabled()) {
        const bool spelled = !expression.text.starts_with('\\')
            && expression.text.find('.') != std::string::npos;
        const bool whole_object = name != nullptr && name->part_count >= 2U
            && name->object_parts == name->part_count;
        if (spelled != keyed && !(spelled && whole_object)) {
            std::fprintf(stderr,
                "vhdl_selects_subelement: '%s' keyed %d, text %d\n",
                expression.text.c_str(), keyed ? 1 : 0, spelled ? 1 : 0);
            semantic::lookup_mismatch("vhdl_selects_subelement");
        }
    }
    return keyed;
}

} // namespace fsim::elaboration::elaboration_detail
