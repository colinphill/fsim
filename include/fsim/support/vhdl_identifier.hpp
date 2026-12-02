// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// VHDL identifier spelling rules (IEEE 1076-2019 15.4). A basic identifier is
// case-insensitive; an extended identifier is written \...\ with a doubled
// backslash for each literal one, and is compared exactly. A "spelling" is
// source text (possibly \extended\); a "name" is a decoded identifier with a
// separate extended flag.
namespace fsim::support {

[[nodiscard]] constexpr char ascii_lower(const char character) noexcept
{
    return character >= 'A' && character <= 'Z'
        ? static_cast<char>(character - 'A' + 'a')
        : character;
}

[[nodiscard]] inline std::string ascii_lower(const std::string_view value)
{
    std::string result { value };
    for (auto& character : result) {
        character = ascii_lower(character);
    }
    return result;
}

[[nodiscard]] constexpr bool equal_ignoring_ascii_case(
    const std::string_view left, const std::string_view right) noexcept
{
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index { }; index < left.size(); ++index) {
        if (ascii_lower(left[index]) != ascii_lower(right[index])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr bool is_extended_vhdl_identifier(
    const std::string_view spelling) noexcept
{
    return spelling.size() >= 2U && spelling.front() == '\\'
        && spelling.back() == '\\';
}

/// The identifier a spelling denotes: an extended identifier's body with
/// doubled backslashes collapsed, or a basic identifier folded to lower case.
[[nodiscard]] inline std::string decode_vhdl_identifier(
    std::string_view spelling)
{
    if (!is_extended_vhdl_identifier(spelling)) {
        return ascii_lower(spelling);
    }
    spelling.remove_prefix(1U);
    spelling.remove_suffix(1U);
    std::string result;
    result.reserve(spelling.size());
    for (std::size_t index { }; index < spelling.size(); ++index) {
        result.push_back(spelling[index]);
        if (spelling[index] == '\\' && index + 1U < spelling.size()
            && spelling[index + 1U] == '\\') {
            ++index;
        }
    }
    return result;
}

/// The spelling of a decoded name: extended names are quoted with each
/// backslash doubled; basic names are returned unchanged.
[[nodiscard]] inline std::string encode_vhdl_identifier(
    const std::string_view name, const bool extended)
{
    if (!extended) {
        return std::string { name };
    }
    std::string result { "\\" };
    result.reserve(name.size() + 2U);
    for (const auto character : name) {
        result.push_back(character);
        if (character == '\\') {
            result.push_back('\\');
        }
    }
    result.push_back('\\');
    return result;
}

/// Position of the first `wanted` at or after `from` that is not inside an
/// extended identifier, or npos.
[[nodiscard]] constexpr std::size_t find_outside_vhdl_extended_identifier(
    const std::string_view text, const char wanted,
    const std::size_t from = 0U) noexcept
{
    bool extended { };
    for (std::size_t index { }; index < text.size(); ++index) {
        if (text[index] == '\\') {
            if (extended && index + 1U < text.size()
                && text[index + 1U] == '\\') {
                ++index;
            } else {
                extended = !extended;
            }
        } else if (!extended && index >= from && text[index] == wanted) {
            return index;
        }
    }
    return std::string_view::npos;
}

/// Position of the last `wanted` that is not inside an extended identifier,
/// or npos.
[[nodiscard]] constexpr std::size_t rfind_outside_vhdl_extended_identifier(
    const std::string_view text, const char wanted) noexcept
{
    std::size_t found { std::string_view::npos };
    bool extended { };
    for (std::size_t index { }; index < text.size(); ++index) {
        if (text[index] == '\\') {
            if (extended && index + 1U < text.size()
                && text[index + 1U] == '\\') {
                ++index;
            } else {
                extended = !extended;
            }
        } else if (!extended && text[index] == wanted) {
            found = index;
        }
    }
    return found;
}

/// Calls `part(std::string_view)` for each dot-separated part of a selected
/// name, splitting only outside extended identifiers. Returns false for an
/// empty part or an unterminated extended identifier.
template <typename Part>
constexpr bool visit_vhdl_selected_name(
    const std::string_view spelling, Part&& part)
{
    std::size_t begin { };
    bool extended { };
    for (std::size_t index { }; index < spelling.size(); ++index) {
        if (spelling[index] == '\\') {
            if (extended && index + 1U < spelling.size()
                && spelling[index + 1U] == '\\') {
                ++index;
            } else {
                extended = !extended;
            }
        } else if (spelling[index] == '.' && !extended) {
            if (index == begin) {
                return false;
            }
            part(spelling.substr(begin, index - begin));
            begin = index + 1U;
        }
    }
    if (extended || begin == spelling.size()) {
        return false;
    }
    part(spelling.substr(begin));
    return true;
}

/// The parts of a selected name (see visit_vhdl_selected_name); empty when
/// the name is malformed.
[[nodiscard]] inline std::vector<std::string_view> split_vhdl_selected_name(
    const std::string_view spelling)
{
    std::vector<std::string_view> result;
    if (!visit_vhdl_selected_name(spelling,
            [&](const std::string_view part) { result.push_back(part); })) {
        result.clear();
    }
    return result;
}

/// The parts of a `[library.]unit[(architecture)]` target spelling, each
/// still spelled (not decoded).
struct VhdlTargetSpelling {
    std::string_view library;
    std::string_view unit;
    std::string_view architecture;
    bool has_library { };
    bool has_architecture { };
};

/// Splits a target at the separators outside extended identifiers. Fails
/// when an architecture is not closed by the final ')' or the name does not
/// have one or two parts.
[[nodiscard]] inline bool split_vhdl_target(
    std::string_view text, VhdlTargetSpelling& result)
{
    result = { };
    const auto open = rfind_outside_vhdl_extended_identifier(text, '(');
    if (open != std::string_view::npos) {
        if (text.back() != ')') {
            return false;
        }
        result.has_architecture = true;
        result.architecture
            = text.substr(open + 1U, text.size() - open - 2U);
        text = text.substr(0U, open);
    }
    const auto parts = split_vhdl_selected_name(text);
    if (parts.empty() || parts.size() > 2U) {
        return false;
    }
    if (parts.size() == 2U) {
        result.has_library = true;
        result.library = parts.front();
    }
    result.unit = parts.back();
    return true;
}

/// Whether `alias` is the root alias of an extended VHDL top: the decoded
/// name of the extended unit (`\a.b\`) a `vhdl:[lib.]unit[(arch)]` target
/// names. An extended identifier may hold any graphic character (IEEE
/// 1076-2008 15.4.3), so such a top is its own root as an extended instance
/// label is (gate BE H6 risk probe s03).
[[nodiscard]] inline bool vhdl_extended_target_alias(
    const std::string_view target, const std::string_view alias)
{
    constexpr std::string_view prefix { "vhdl:" };
    VhdlTargetSpelling spelling;
    return target.starts_with(prefix)
        && split_vhdl_target(target.substr(prefix.size()), spelling)
        && is_extended_vhdl_identifier(spelling.unit)
        && decode_vhdl_identifier(spelling.unit) == alias;
}

/// Whether two spellings denote the same identifier.
[[nodiscard]] constexpr bool same_vhdl_identifier(
    const std::string_view left, const std::string_view right) noexcept
{
    if (is_extended_vhdl_identifier(left)
        || is_extended_vhdl_identifier(right)) {
        return left == right;
    }
    return equal_ignoring_ascii_case(left, right);
}

/// Whether two decoded names, each with its extended flag, are the same.
[[nodiscard]] constexpr bool same_vhdl_identifier(
    const std::string_view left, const bool left_extended,
    const std::string_view right, const bool right_extended) noexcept
{
    return left_extended == right_extended
        && (left_extended ? left == right
                          : equal_ignoring_ascii_case(left, right));
}

/// Whether a decoded name (with its extended flag) is the one `spelling`
/// denotes.
[[nodiscard]] inline bool vhdl_name_matches_spelling(
    const std::string_view name, const bool extended,
    const std::string_view spelling)
{
    if (extended != is_extended_vhdl_identifier(spelling)) {
        return false;
    }
    return extended ? name == decode_vhdl_identifier(spelling)
                    : equal_ignoring_ascii_case(name, spelling);
}

/// The canonical form of a (possibly selected) spelling: basic identifier
/// text is folded to lower case, extended identifiers (\...\) are kept
/// exactly, and a character literal ('x') is returned unchanged.
[[nodiscard]] inline std::string canonical_vhdl_spelling(
    const std::string_view spelling)
{
    std::string value { spelling };
    if (!value.empty() && value.front() == '\'') {
        return value;
    }
    bool in_extended_identifier { };
    for (std::size_t index { }; index < value.size(); ++index) {
        if (value[index] == '\\') {
            if (in_extended_identifier && index + 1U < value.size()
                && value[index + 1U] == '\\') {
                ++index;
                continue;
            }
            in_extended_identifier = !in_extended_identifier;
        } else if (!in_extended_identifier) {
            value[index] = ascii_lower(value[index]);
        }
    }
    return value;
}

/// The simple name of a VHDL named entity in an elaborated path and in
/// 'SIMPLE_NAME / 'PATH_NAME / 'INSTANCE_NAME: its identifier as written, a
/// basic identifier folded to lower case and an extended identifier kept
/// exactly with its backslashes (IEEE 1076-2008 15.4.3, 16.2.5). `name` is
/// the decoded identifier and `spelling` the written one when it differs
/// (empty otherwise), so `\al\` and `al` give two names.
[[nodiscard]] inline std::string vhdl_path_simple_name(
    const std::string_view name, const std::string_view spelling)
{
    return spelling.empty() ? std::string { name }
                            : canonical_vhdl_spelling(spelling);
}

// The folded key of the instance path of a project binding
// (project::Binding, `fsim::bind add INSTANCE ...`), a hierarchical path
// whose parts are separated by '.', and of an elaborated instance path: a
// part written as a VHDL extended identifier (\...\) is kept exactly (IEEE
// 1076-2019 15.4.3), any other part is folded to lower case. Two paths that
// differ only in the case of such parts have one key.
//
// The key is no binding's identity (owner decision 11-24, "exact SV keys"):
// the configuration keys each binding by its path exactly as written, so
// `fsim::bind add` replaces only an exact match, and the bindings digest of
// a compiled object hashes the exact paths. Elaboration, which knows each
// part's language, collects the bindings of one key (the case variants of
// one path) as the candidates of an elaborated path of that key, and a
// binding names the elaborated path when each of its parts names the
// elaborated part (binding_path_part_names): a VHDL basic identifier
// ignoring case, a VHDL extended identifier and a SystemVerilog or SystemC
// name exactly. So `TOP.U` names the VHDL instance `top.u` but not a
// SystemVerilog instance `top.u`; the SystemVerilog siblings `U1` and `u1`
// are named by the bindings `top.U1` and `top.u1`; and two bindings that
// both name one elaborated instance (`top.u` and `TOP.U` of a VHDL
// instance) are a duplicate (FSIM-ELAB-BIND-010).
[[nodiscard]] inline std::string binding_path_key(const std::string_view path)
{
    std::string value { path };
    bool extended { };
    for (std::size_t index { }; index < value.size(); ++index) {
        if (value[index] == '\\') {
            if (extended && index + 1U < value.size()
                && value[index + 1U] == '\\') {
                ++index;
                continue;
            }
            extended = !extended;
        } else if (!extended) {
            value[index] = ascii_lower(value[index]);
        }
    }
    return value;
}

/// The parts of a binding or elaborated instance path, split at each '.'
/// outside a VHDL extended identifier; a '\' with no closing '\' (an escaped
/// SystemVerilog identifier, IEEE 1800-2023 5.6.1, `\a.b `) keeps the rest of
/// the path in one part. Two paths with one binding_path_key have the same
/// parts at the same offsets.
[[nodiscard]] inline std::vector<std::string_view> split_binding_path(
    const std::string_view path)
{
    std::vector<std::string_view> result;
    std::size_t begin { };
    bool extended { };
    for (std::size_t index { }; index < path.size(); ++index) {
        if (path[index] == '\\') {
            if (extended && index + 1U < path.size()
                && path[index + 1U] == '\\') {
                ++index;
            } else {
                extended = !extended;
            }
        } else if (!extended && path[index] == '.') {
            result.push_back(path.substr(begin, index - begin));
            begin = index + 1U;
        }
    }
    result.push_back(path.substr(begin));
    return result;
}

/// Whether the part `written` of a binding path names the part `elaborated`
/// of an elaborated instance path with the same binding_path_key, the part
/// being a name declared in a VHDL design unit (`vhdl`) or in a
/// SystemVerilog or SystemC one. Elaboration spells a VHDL basic identifier
/// in lower case (15.4.2) and an extended identifier by its characters
/// (15.4.3), so a VHDL part spelled with an upper-case letter is an extended
/// identifier and compares exactly, as a SystemVerilog or SystemC name does;
/// a VHDL basic identifier compares ignoring case.
[[nodiscard]] constexpr bool binding_path_part_names(
    const std::string_view written, const std::string_view elaborated,
    const bool vhdl) noexcept
{
    if (written == elaborated) {
        return true;
    }
    if (!vhdl || is_extended_vhdl_identifier(written)) {
        return false;
    }
    for (const auto character : elaborated) {
        if (character != ascii_lower(character)) {
            return false;
        }
    }
    return equal_ignoring_ascii_case(written, elaborated);
}

} // namespace fsim::support
