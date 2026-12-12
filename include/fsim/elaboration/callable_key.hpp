// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::elaboration {

// The identity of a lowered callable frame, of a recorded callable body and
// of a shared subprogram program (gate BF P1, Q-BF-08): the callable and the
// facts its lowered body is specialized by, as typed parts in the order the
// lowerer adds them. Each part is a header word (its kind and how many
// values follow) and its integer values, so two keys are equal exactly when
// the same parts were added with the same values; a part that carries an
// identifier (a record element's identifier in an element constraint path,
// IEEE 1076-2008 5.3.2.1, 15.4.3; a receiver's instance path when analysis
// found no occurrence for it) keeps it whole beside the words. No key is
// written as text or read back from text: debug_text() is for traces only.
class CallableKey {
public:
    enum class Part : std::uint8_t {
        // The callable: a declaration with the bits that select its kind
        // (VHDL function or procedure, SystemVerilog task, width).
        callable,
        // A SystemVerilog resolver function's frame (lower_hir_sv_resolution).
        systemverilog_resolver,
        // A VHDL resolution function applied to drivers: function, driver
        // count, element width (IEEE 1076-2008 4.6).
        vhdl_resolver,
        // A resolution function over a run-time driver count: function,
        // element width.
        vhdl_resolver_dynamic,
        // A formal conversion function (6.5.7.1): function, actual width,
        // target width.
        vhdl_formal_conversion,
        // The receiver of an interface or module callable: its kind and
        // occurrence; or its kind followed by an identifier part holding
        // the instance path.
        receiver_occurrence,
        receiver_path,
        // A generic package instance whose objects the callable reads
        // (4.9), and the enclosing callable a nested one reads (4.3).
        package_instance,
        lexical_parent,
        // Facts of a formal, each with the formal's index first.
        shaped_formal,
        signal_formal,
        signal_formal_parts,
        signal_part,
        signal_part_selection,
        signal_selection,
        protected_formal,
        static_integer,
        constant_formal,
        ref_signal,
        handle_formal,
        string_range,
        string_range_unknown,
        formal_ranges,
        range,
        range_unknown,
        element_constraints,
        element_constraints_width,
        // An element constraint: its path steps (identifier parts, an
        // empty identifier for an array element), its index constraints
        // (bound flags, bounds, direction) and its end.
        element_step,
        element_range,
        element_constraint_end,
        // The result: its element constraints, or a shaped result.
        result_constraints,
        shaped_result,
        // The objects of a protected method call.
        protected_member,
        // A class specialization (IEEE 1800-2023 8.25).
        class_specialization,
        // Body memo and shared-program scopes.
        package_body,
        module_body,
        occurrence,
        language,
        coverage,
        // A program reaching several protected objects through container
        // slots (REPLAN R4): per object, the first object of the frame with
        // its anchor and the first whose heaps it shares (one owner).
        protected_alias,
        // A nested frame's program (REPLAN R4 static link): each enclosing
        // frame's key, nearest first, then each window register (kind,
        // enclosing level, declaration, role, width, domain).
        enclosing_body,
        window,
        // An interface method's program run on any instance of one
        // specialization (IEEE 1800-2023 25.7): the specialization's
        // overlay class (HierarchyBuilder::overlay_class).
        interface_body,
        // A program of an entity or architecture subprogram whose body
        // names nothing of its unit (REPLAN R5 S5): instance independent.
        unit_independent_body,
        // A program of a function or task declared at the top of a
        // SystemVerilog module whose lowered body names no object of the
        // instance (owner 12-10, C2): one program per specialization, keyed
        // by its overlay class (HierarchyBuilder::overlay_class) instead of
        // the occurrence.
        module_specialization_body,
    };

    CallableKey& add(const Part part)
    {
        header(part, 0U);
        return *this;
    }

    template <std::integral... Values>
        requires(sizeof...(Values) > 0U)
    CallableKey& add(const Part part, const Values... values)
    {
        header(part, sizeof...(Values));
        (words_.push_back(static_cast<std::uint64_t>(values)), ...);
        return *this;
    }

    CallableKey& add_identifier(const Part part, const std::string_view text)
    {
        header(part, 0U);
        words_.push_back(identifier_marker);
        identifiers_.emplace_back(text);
        return *this;
    }

    CallableKey& append(const CallableKey& other)
    {
        words_.insert(words_.end(), other.words_.begin(), other.words_.end());
        identifiers_.insert(identifiers_.end(), other.identifiers_.begin(),
            other.identifiers_.end());
        return *this;
    }

    void clear() noexcept
    {
        words_.clear();
        identifiers_.clear();
    }

    [[nodiscard]] bool empty() const noexcept { return words_.empty(); }

    // Whether the first part added was `part`.
    [[nodiscard]] bool starts_with(const Part part) const noexcept
    {
        return !words_.empty()
            && (words_.front() & 0xffU) == static_cast<std::uint64_t>(part);
    }

    [[nodiscard]] std::size_t hash() const noexcept
    {
        std::uint64_t state { 0x9e3779b97f4a7c15ULL + words_.size() };
        const auto mix = [&state](std::uint64_t value) {
            value += 0x9e3779b97f4a7c15ULL;
            value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
            value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
            value ^= value >> 31U;
            state = (state ^ value) * 0x100000001b3ULL;
        };
        for (const auto word : words_) {
            mix(word);
        }
        for (const auto& identifier : identifiers_) {
            mix(std::hash<std::string_view> { }(identifier));
        }
        return static_cast<std::size_t>(state);
    }

    // The key with each part's values passed through map(part, position,
    // value): a part's value that names a signal by identity becomes its
    // shape (Lowerer::hir_shared_subprogram_key, REPLAN R3).
    template <typename Map>
    [[nodiscard]] CallableKey with_values_mapped(Map&& map) const
    {
        CallableKey result;
        result.identifiers_ = identifiers_;
        result.words_.reserve(words_.size());
        for (std::size_t index { }; index < words_.size();) {
            const auto word = words_[index++];
            result.words_.push_back(word);
            const auto part = static_cast<Part>(word & 0xffU);
            const auto count = static_cast<std::size_t>(word >> 8U);
            for (std::size_t value { }; value < count && index < words_.size();
                 ++value) {
                result.words_.push_back(map(part, value, words_[index++]));
            }
            if (count == 0U && index < words_.size()
                && words_[index] == identifier_marker) {
                result.words_.push_back(words_[index++]);
            }
        }
        return result;
    }

    // Calls visit(part, values, identifier) for each part in order: its
    // values, and for an identifier part its text (REPLAN R8c spells a key
    // part by part).
    template <typename Visit>
    void for_each_part(Visit&& visit) const
    {
        std::size_t identifier { };
        for (std::size_t index { }; index < words_.size();) {
            const auto word = words_[index++];
            const auto part = static_cast<Part>(word & 0xffU);
            const auto count = std::min(static_cast<std::size_t>(word >> 8U),
                words_.size() - index);
            const std::span<const std::uint64_t> values { words_.data() + index, count };
            index += count;
            std::optional<std::string_view> text;
            if (count == 0U && index < words_.size()
                && words_[index] == identifier_marker
                && identifier < identifiers_.size()) {
                ++index;
                text = identifiers_[identifier++];
            }
            visit(part, values, text);
        }
    }

    // The parts in readable form, for trace output only.
    [[nodiscard]] std::string debug_text() const
    {
        std::string text;
        std::size_t identifier { };
        for (std::size_t index { }; index < words_.size();) {
            const auto word = words_[index++];
            const auto count = static_cast<std::size_t>(word >> 8U);
            text += '|';
            text += std::to_string(word & 0xffU);
            for (std::size_t value { }; value < count
                 && index < words_.size();
                 ++value) {
                text += ':';
                text += std::to_string(
                    static_cast<std::int64_t>(words_[index++]));
            }
            if (count == 0U && index < words_.size()
                && words_[index] == identifier_marker
                && identifier < identifiers_.size()) {
                ++index;
                text += "='";
                text += identifiers_[identifier++];
                text += '\'';
            }
        }
        return text;
    }

    friend bool operator==(const CallableKey&, const CallableKey&) = default;
    friend auto operator<=>(const CallableKey&, const CallableKey&) = default;

private:
    // Follows the header of an identifier part; a header never equals it
    // (its high bits hold no count that large).
    static constexpr std::uint64_t identifier_marker {
        0xffffffffffffffffULL };

    void header(const Part part, const std::size_t count)
    {
        words_.push_back(static_cast<std::uint64_t>(part)
            | (static_cast<std::uint64_t>(count) << 8U));
    }

    std::vector<std::uint64_t> words_;
    std::vector<std::string> identifiers_;
};

struct CallableKeyHash {
    [[nodiscard]] std::size_t operator()(const CallableKey& key) const noexcept
    {
        return key.hash();
    }
};

} // namespace fsim::elaboration
