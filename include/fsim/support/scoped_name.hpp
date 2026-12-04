// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <compare>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::support {

/// A SystemVerilog name written with `::` (`p::q::x`, IEEE 1800-2023 8.23,
/// 26.3), or a tool identity made of such names (a class's library, unit,
/// enclosing classes and own name; a member below it), as its identifiers in
/// order. An escaped identifier keeps the form the lexer gave it (5.6.1), so
/// a component may itself contain `::`: a reader takes the parts of a name
/// from here and never splits its spelling (gate BE R5).
struct ScopedName {
    std::vector<std::string> components;

    [[nodiscard]] bool empty() const noexcept { return components.empty(); }
    [[nodiscard]] std::size_t size() const noexcept
    {
        return components.size();
    }
    [[nodiscard]] bool scoped() const noexcept { return components.size() > 1U; }
    /// The name's own identifier (the last component).
    [[nodiscard]] const std::string& last() const { return components.back(); }
    /// The first identifier (the outermost qualifier).
    [[nodiscard]] const std::string& first() const
    {
        return components.front();
    }
    /// The name without its last component (`p::q` of `p::q::x`).
    [[nodiscard]] ScopedName qualifier() const
    {
        if (components.empty()) {
            return { };
        }
        return { { components.begin(), components.end() - 1 } };
    }
    /// The name without its first `count` components.
    [[nodiscard]] ScopedName after(const std::size_t count) const
    {
        if (count >= components.size()) {
            return { };
        }
        return { { components.begin()
                       + static_cast<std::ptrdiff_t>(count),
            components.end() } };
    }
    /// This name with `component` appended (`p::q` + `x`).
    [[nodiscard]] ScopedName child(std::string component) const
    {
        auto result = *this;
        result.components.push_back(std::move(component));
        return result;
    }
    /// This name followed by every component of `tail`.
    [[nodiscard]] ScopedName joined(const ScopedName& tail) const
    {
        auto result = *this;
        result.components.insert(result.components.end(),
            tail.components.begin(), tail.components.end());
        return result;
    }
    /// Whether `prefix`'s components begin this name's.
    [[nodiscard]] bool starts_with(const ScopedName& prefix) const noexcept
    {
        if (prefix.components.size() > components.size()) {
            return false;
        }
        for (std::size_t index = 0U; index < prefix.components.size();
             ++index) {
            if (components[index] != prefix.components[index]) {
                return false;
            }
        }
        return true;
    }

    /// Whether `suffix`'s components end this name's (`q::x` ends
    /// `p::q::x`).
    [[nodiscard]] bool ends_with(const ScopedName& suffix) const noexcept
    {
        if (suffix.components.size() > components.size()) {
            return false;
        }
        const auto offset = components.size() - suffix.components.size();
        for (std::size_t index = 0U; index < suffix.components.size();
             ++index) {
            if (components[offset + index] != suffix.components[index]) {
                return false;
            }
        }
        return true;
    }

    friend bool operator==(const ScopedName&, const ScopedName&) = default;
    friend auto operator<=>(const ScopedName&, const ScopedName&) = default;
};

/// One component as a ScopedName.
[[nodiscard]] inline ScopedName scoped_name(std::string component)
{
    ScopedName result;
    result.components.push_back(std::move(component));
    return result;
}

/// The text of the class scope operator (IEEE 1800-2023 8.23).
inline constexpr std::string_view scope_operator = "::";

/// Appends one selected identifier to the text of a written name: `::`
/// before one the class scope operator selects (`p::c`), `.` before a
/// member (`a.b`). With spelled(), the one printer of selected names: no
/// other code writes the separators (gate BE R5).
inline void append_selected(
    std::string& text, const std::string_view name, const bool scoped)
{
    if (scoped) {
        text += scope_operator;
    } else {
        text += '.';
    }
    text += name;
}

/// The spelling of a name: its components joined by `::`. It is for messages
/// and for the identity strings other records carry; no reader splits it.
[[nodiscard]] inline std::string spelled(const ScopedName& name)
{
    std::string result;
    for (const auto& component : name.components) {
        if (result.empty()) {
            result += component;
        } else {
            append_selected(result, component, true);
        }
    }
    return result;
}

/// The identity of `member` below the identity `owner` (a class's, a
/// package's, a covergroup's): `owner` is one component, extended and never
/// split.
[[nodiscard]] inline std::string member_identity(
    const std::string_view owner, const std::string_view member)
{
    return spelled(scoped_name(std::string { owner })
                       .child(std::string { member }));
}

} // namespace fsim::support
