// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/support/scoped_name.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace fsim::frontend {

// The identities of covergroups and their members (IEEE 1800-2023 19.3-19.6,
// 19.8): a covergroup is a scope named below its owner's identity; a
// coverpoint, cross, or formal is a member of that scope; a bin follows its
// item after `.`; an automatic bin's value follows in brackets; a cross's
// automatic bin lists its operands' bin identities in `<...>`; an instance's
// report names each member under the instance's identity. An identity
// already printed (an owner's, a covergroup's) is one opaque component here:
// it is extended, never split. These functions are the one printer of the
// identities (gate BE R5): no other code writes their separators.

// `member` of the scope `scope` names (a covergroup of its owner, an item of
// its covergroup).
[[nodiscard]] inline std::string coverage_member_identity(
    const std::string_view scope, const std::string_view member)
{
    return support::member_identity(scope, member);
}

// The scope of the members of a class's covergroups, and the covergroup
// `covergroup` of the class `class_identity` of the library `library`.
[[nodiscard]] inline std::string class_coverage_scope(
    const std::string_view library, const std::string_view class_identity)
{
    return (library.empty() ? std::string { "work" } : std::string { library })
        + "." + std::string { class_identity };
}
[[nodiscard]] inline std::string class_covergroup_identity(
    const std::string_view library, const std::string_view class_identity,
    const std::string_view covergroup)
{
    return coverage_member_identity(
        class_coverage_scope(library, class_identity), covergroup);
}

// `member` of the nested scope `inner` of `scope` (a sample() formal of a
// covergroup: `cg::sample::x`, 19.8.1).
[[nodiscard]] inline std::string coverage_member_identity(
    const std::string_view scope, const std::string_view inner,
    const std::string_view member)
{
    return support::spelled(support::scoped_name(std::string { scope })
                                .child(std::string { inner })
                                .child(std::string { member }));
}

// The bin `bin` of the item `item` of the covergroup `covergroup`.
[[nodiscard]] inline std::string coverage_bin_identity(
    const std::string_view covergroup, const std::string_view item,
    const std::string_view bin)
{
    auto result = coverage_member_identity(covergroup, item);
    support::append_selected(result, bin, false);
    return result;
}

// The automatic bin of a cross with the given operand bin identities
// (`cg::x<a,b>`, 19.6): `operand(index)` gives the index-th.
template <typename Operand>
[[nodiscard]] std::string coverage_cross_tuple_identity(
    const std::string_view covergroup, const std::string_view cross,
    const std::size_t operands, const Operand& operand)
{
    auto result = coverage_member_identity(covergroup, cross);
    result += '<';
    for (std::size_t index = 0U; index < operands; ++index) {
        if (index != 0U) {
            result += ',';
        }
        result += operand(index);
    }
    result += '>';
    return result;
}

// The identity `logical` (an item's or bin's) as one instance reports it.
[[nodiscard]] inline std::string coverage_instance_identity(
    const std::string_view instance, const std::string_view logical)
{
    return coverage_member_identity(instance, logical);
}

} // namespace fsim::frontend
