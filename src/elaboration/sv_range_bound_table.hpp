// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "hierarchy_sv_constant_evaluator.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

namespace fsim::elaboration {

/// The values of declared range bounds (IEEE 1800-2023 7.4) one constant
/// evaluation has read. A bound reads no variable or argument, so it has one
/// value in each specialization of a class, and one outside every class.
class SvRangeBoundTable {
public:
    struct Bound {
        /// None while the bound is being computed.
        std::optional<std::int64_t> value;
        /// Its value depends on more than the unit and its actuals.
        bool hierarchy { };
        /// It read an enclosing class's frame.
        bool enclosing { };
    };

    /// The bounds of one specialization, by their expressions.
    class Specialization {
    public:
        /// The bound, or null when this call starts it: the caller ends it
        /// with finish or abandon. A bound found without a value is being
        /// computed by an outer caller, so it depends on itself.
        [[nodiscard]] const Bound* find_or_start(const std::uint32_t bound)
        {
            const auto [entry, started] = bounds_.try_emplace(bound);
            return started ? nullptr : &entry->second;
        }
        const Bound& finish(const std::uint32_t bound, const Bound& result)
        {
            return bounds_.insert_or_assign(bound, result).first->second;
        }
        void abandon(const std::uint32_t bound) { bounds_.erase(bound); }

    private:
        std::unordered_map<std::uint32_t, Bound> bounds_;
    };

    /// A class with the values of its parameters, an array's elements in
    /// order, an empty one where a parameter has no value (a type, or not
    /// yet). Array lengths follow from the values before them, so the values
    /// of one class line up.
    struct ClassValues {
        const semantic::sv::ClassDeclaration* owner { };
        std::vector<HirSystemVerilogConstant> values;

        /// Those of a class whose value and array parameters have the given
        /// ones, by their declarations.
        template <typename Values, typename Arrays>
        [[nodiscard]] static ClassValues of(
            const semantic::sv::ClassDeclaration& owner,
            const Values& scalars, const Arrays& arrays)
        {
            ClassValues result { &owner, { } };
            for (const auto& parameter : owner.parameters) {
                if (const auto value = scalars.find(parameter.declaration);
                    value != scalars.end()) {
                    result.values.push_back(value->second);
                } else if (const auto array = arrays.find(parameter.declaration);
                    array != arrays.end()) {
                    result.values.insert(result.values.end(),
                        array->second.elements.begin(),
                        array->second.elements.end());
                } else {
                    result.values.emplace_back();
                }
            }
            return result;
        }

        friend bool operator==(const ClassValues& left, const ClassValues& right)
        {
            return left.owner == right.owner
                && std::ranges::equal(left.values, right.values, same_value);
        }
    };
    /// The class read now and those that enclose it; none is the code
    /// outside every class.
    using Key = std::vector<ClassValues>;

    /// The reference stays valid.
    [[nodiscard]] Specialization& specialization(const Key& key)
    {
        return specializations_[key];
    }

private:
    [[nodiscard]] static bool same_value(const HirSystemVerilogConstant& left,
        const HirSystemVerilogConstant& right)
    {
        // Two scalars or strings are the same by their own identity.
        return left.packed == right.packed && left.width == right.width
            && left.signed_value == right.signed_value
            && left.unsized == right.unsized
            && left.unbounded == right.unbounded && left.domain == right.domain
            && left.nominal_type == right.nominal_type
            && left.packed_range == right.packed_range
            && (!left.packed_range
                || left.packed_range->element_signed
                    == right.packed_range->element_signed)
            && left.scalar.has_value() == right.scalar.has_value()
            && (!left.scalar || left.scalar->canonical() == right.scalar->canonical())
            && left.text == right.text;
    }

    struct KeyHash {
        [[nodiscard]] std::size_t operator()(const Key& key) const
        {
            std::size_t hash = key.size();
            const auto mix = [&](const std::size_t part) {
                hash ^= part + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
            };
            for (const auto& part : key) {
                mix(std::hash<const void*> { }(part.owner));
                for (const auto& value : part.values) {
                    mix(value.width);
                    for (const auto word : value.packed.aval_words()) {
                        mix(static_cast<std::size_t>(word));
                    }
                }
            }
            return hash;
        }
    };

    std::unordered_map<Key, Specialization, KeyHash> specializations_;
};

} // namespace fsim::elaboration
