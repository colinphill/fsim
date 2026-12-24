// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "coverage_instance_code.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace fsim::frontend {

// A covergroup of a class (IEEE 1800-2023 19.4) as members of the class: a
// property of its name that holds the handle of the covergroup object `new`
// constructs, one property per value formal of its constructor, and one method
// per method of the covergroup and its items. The methods read what the
// covergroup's expressions name as any method of the class does.

// Declares the members. Before the class's types are resolved.
void declare_class_covergroups(SystemVerilogClassDeclaration& declaration);

// Makes each `cg = new(...)` of the class's methods the assignments that
// construct the object. After methods defined outside the class are linked.
void construct_class_covergroups(SystemVerilogClassDeclaration& declaration,
    std::vector<Diagnostic>& diagnostics);

// What fsim does not construct of a covergroup that extends another's.
inline constexpr std::string_view class_covergroup_extends {
    "'extends' (IEEE 1800-2023 19.4.1)"
};

// Reports a covergroup of a class that fsim does not construct because of
// `what`, where it would be constructed.
void report_class_covergroup_not_constructed(std::string_view what,
    const SourceSpan& span, std::vector<Diagnostic>& diagnostics);

// The class method that is `method` of the class covergroup `covergroup`, or
// of its coverpoint or cross `item`.
[[nodiscard]] std::string class_covergroup_method(std::string_view covergroup,
    std::string_view item, CovergroupMethod method);

} // namespace fsim::frontend
