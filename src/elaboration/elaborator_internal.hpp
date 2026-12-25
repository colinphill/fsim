// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/elaboration/elaborator.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/support/index_distance.hpp"
#include "fsim/support/trace.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_time.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::elaboration::elaboration_detail {

using runtime::Logic4;
using runtime::PackedLogic4;
using namespace runtime::simir;

using support::vhdl_time_units;

// Under code coverage, the state machines that each lowered process's case
// statements infer, by process.
using CoverageFsmDrafts
    = std::map<ProcessId, std::vector<CoverageFsmMachine>>;
// Adds a machine to those inferred so far: case statements over one state
// object describe one machine, whose transitions are their union.
void merge_coverage_fsm_machine(
    std::vector<CoverageFsmMachine>& machines, CoverageFsmMachine machine);

// Whether the hir-lower-failures trace channel (FSIM_TRACE=hir-lower-failures)
// asks for rejected-lowering traces. Rejection paths are taken routinely
// during elaboration; the test is one relaxed load.
[[nodiscard]] inline bool trace_lowering_failures() noexcept
{
    return support::trace_enabled(support::TraceChannel::hir_lower_failures);
}

// A resolved subelement of a composite VHDL signal whose own subtype is
// unresolved: `width` bits at `offset` from the least significant bit,
// resolved by `function` (IEEE 1076-2008 4.6, 14.7.3.2).
struct VhdlResolverSegment {
    std::size_t offset { };
    std::size_t width { };
    semantic::DeclarationId function;
};
// The bits (offset, width) one driver of a composite signal drives; empty
// when it drives the whole signal.
using VhdlDriverRegions = std::vector<std::pair<std::size_t, std::size_t>>;

// ASCII case folding of identifiers (VHDL basic identifiers are
// case-insensitive, IEEE 1076-2008 15.4.2).
inline void lowercase_ascii(std::string& text) noexcept
{
    for (auto& character : text) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
}

[[nodiscard]] inline std::string lowercase_ascii_copy(
    const std::string_view text)
{
    std::string result { text };
    lowercase_ascii(result);
    return result;
}

// The position of a named CHARACTER literal such as NUL, DEL or C128
// (IEEE 1076-2008 16.3).
[[nodiscard]] inline std::optional<std::uint64_t>
vhdl_character_control_literal_code(const std::string_view name)
{
    static constexpr std::array<std::string_view, 32U> low {
        "nul", "soh", "stx", "etx", "eot", "enq", "ack", "bel",
        "bs", "ht", "lf", "vt", "ff", "cr", "so", "si",
        "dle", "dc1", "dc2", "dc3", "dc4", "nak", "syn", "etb",
        "can", "em", "sub", "esc", "fsp", "gsp", "rsp", "usp",
    };
    const auto lower = lowercase_ascii_copy(name);
    if (const auto found = std::ranges::find(low, lower); found != low.end()) {
        return static_cast<std::uint64_t>(found - low.begin());
    }
    if (lower == "del") {
        return 127U;
    }
    if (lower.size() == 4U && lower.front() == 'c'
        && std::ranges::all_of(lower.substr(1U), [](const char digit) {
               return digit >= '0' && digit <= '9';
           })) {
        const auto code = std::stoul(lower.substr(1U));
        if (code >= 128U && code <= 159U) {
            return code;
        }
    }
    return std::nullopt;
}

// The lower-case last '.'-separated part of a VHDL selected name.
[[nodiscard]] inline std::string lowercase_vhdl_simple_name(
    const std::string_view name)
{
    const auto separator = name.find_last_of('.');
    return lowercase_ascii_copy(name.substr(
        separator == std::string_view::npos ? 0U : separator + 1U));
}

// The binding key of an object of a package instance declared in a design
// unit or block: the instance has its own objects (IEEE 1076-2008 4.9), so
// they are bound by instance declaration and lower-case simple name.
[[nodiscard]] inline StorageKey vhdl_package_object_key(
    const semantic::DeclarationId instance, const std::string_view name)
{
    return StorageKey { StorageKey::Kind::package_object, { instance.value() },
        lowercase_ascii_copy(name) };
}

// The same for an instance declared in a generic package template, which
// each instance of the template has its own of (`g1.nb.s`): bound by the
// instances from the outermost.
[[nodiscard]] inline StorageKey vhdl_package_object_key(
    const std::span<const semantic::DeclarationId> path,
    const std::string_view name)
{
    StorageKey key { StorageKey::Kind::package_object, { },
        lowercase_ascii_copy(name) };
    for (const auto instance : path) {
        key.declarations.push_back(instance.value());
    }
    return key;
}

// The storage of a static variable of a callable: in the maps of one
// instance by declaration alone, in the design's maps with the instance
// path.
[[nodiscard]] inline StorageKey callable_static_storage_key(
    const semantic::DeclarationId declaration, std::string path = { })
{
    return StorageKey { StorageKey::Kind::callable_static,
        { declaration.value() }, std::move(path) };
}

// The binding key of a VHDL object of a region: its declaration (see
// StorageKey::Kind::vhdl_object).
[[nodiscard]] inline StorageKey vhdl_object_key(
    const semantic::DeclarationId declaration)
{
    return StorageKey { StorageKey::Kind::vhdl_object,
        { declaration.value() }, { } };
}

// The object a VHDL external name's pathname denotes (IEEE 1076-2008 8.7;
// gate BE H6): the occurrence of the design entity, block or generate
// statement that declares it and its declaration. A relative pathname
// starts at the innermost enclosing design entity or block of `from`, each
// `^.` goes up one level; an absolute one starts at the root design entity
// its first element names. `operand_value` evaluates the k-th index
// operand of the path node. O(path length).
struct VhdlExternalObject {
    OccurrenceId occurrence;
    semantic::DeclarationId declaration;
};
template <typename OperandValue>
[[nodiscard]] std::optional<VhdlExternalObject> vhdl_external_object(
    const OccurrenceTable& occurrences, const semantic::CompiledDesign& compiled,
    std::optional<OccurrenceId> from,
    const semantic::vhdl::ExternalPathname& pathname,
    const OperandValue& operand_value)
{
    const auto& elements = pathname.elements;
    if (elements.empty()) {
        return std::nullopt;
    }
    const auto index_of = [&](const semantic::vhdl::ExternalPathElement& element)
        -> std::optional<std::vector<std::int64_t>> {
        if (element.literal_index) {
            return std::vector<std::int64_t> { *element.literal_index };
        }
        if (element.operand_index) {
            const std::optional<std::int64_t> value
                = operand_value(*element.operand_index);
            return value ? std::optional { std::vector<std::int64_t> { *value } }
                         : std::nullopt;
        }
        return std::vector<std::int64_t> { };
    };
    std::optional<OccurrenceId> region;
    std::size_t first = 0U;
    if (pathname.absolute) {
        // The root design entity its first element names (14.2).
        region = occurrences.root_named(support::vhdl_symbol(elements.front().name));
        first = 1U;
    } else {
        region = from;
        // The innermost enclosing design entity or block.
        while (region) {
            const auto kind = occurrences.at(*region).kind;
            if (kind == OccurrenceKind::root || kind == OccurrenceKind::instance
                || kind == OccurrenceKind::generate_block) {
                break;
            }
            region = occurrences.at(*region).parent;
        }
        for (std::uint32_t level = 0U; region && level < pathname.up_levels;
             ++level) {
            region = occurrences.at(*region).parent;
        }
    }
    if (!region || elements.size() < first + 1U) {
        return std::nullopt;
    }
    for (std::size_t position = first; position + 1U < elements.size();
         ++position) {
        const auto indices = index_of(elements[position]);
        if (!indices) {
            return std::nullopt;
        }
        region = occurrences.named_child(*region,
            support::vhdl_symbol(elements[position].name), *indices);
        if (!region) {
            return std::nullopt;
        }
    }
    // The object in the region's declarative part: a block's or generate
    // statement's, or an architecture's and then its entity's (3.3.1).
    const auto& holder = occurrences.at(*region);
    if (!holder.scope.valid() || elements.back().literal_index
        || elements.back().operand_index) {
        return std::nullopt;
    }
    // An architecture's region, then its entity's (ports, generics and
    // entity declarations, 3.2, 3.3.1).
    const auto& scopes = compiled.semantics.scopes();
    std::array<semantic::ScopeId, 2U> regions { holder.scope, { } };
    if (holder.kind != OccurrenceKind::generate_block
        && holder.scope.value() < scopes.size()) {
        if (const auto unit
            = compiled.find_unit(scopes[holder.scope.value()].unit);
            unit && unit->vhdl != nullptr) {
            if (const auto primary = compiled.vhdl_primary_unit(*unit->vhdl);
                primary && *primary != nullptr) {
                regions[1] = (*primary)->scope;
            }
        }
    }
    for (const auto scope : regions) {
        if (!scope.valid()) {
            continue;
        }
        const auto declarations = compiled.vhdl_declarations_named_in_scope(
            scope, elements.back().name);
        if (declarations && declarations->size() == 1U) {
            return VhdlExternalObject { *region, declarations->front() };
        }
        if (declarations && declarations->size() > 1U) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

// The occurrence the first `count` components of the hierarchical name
// `reference` reach from `base` and its enclosing scopes (IEEE 1800-2023
// 23.6, 23.8, 25.5), `indices` holding each component's evaluated selects
// (gate BE H3/H6). `port_actual(holder, formal, element)` gives the interface
// instance an interface port (or port array element) of the instance
// occurrence `holder` is bound to; `scope_interface_port(occurrence,
// spelling)` the interface port declaration of that name the occurrence's
// scope declares. Shared by the lowering and the builder.
template <typename PortActual, typename ScopeInterfacePort>
[[nodiscard]] std::optional<OccurrenceId> hierarchical_prefix_occurrence(
    const OccurrenceTable& occurrences, const OccurrenceId base,
    const semantic::sv::HierarchicalName& reference, const std::size_t count,
    const std::vector<std::vector<std::int64_t>>& indices,
    const PortActual& port_actual,
    const ScopeInterfacePort& scope_interface_port)
{
    using Start = semantic::sv::HierarchicalStart;
    const auto& components = reference.components;
    if (count == 0U || count > components.size()
        || indices.size() != components.size()) {
        return std::nullopt;
    }
    std::optional<OccurrenceId> current;
    switch (reference.start) {
    case Start::root:
        if (indices.front().empty()) {
            current = occurrences.root_named(components.front().name.symbol);
        }
        break;
    case Start::instance:
    case Start::generate_block: {
        const auto kind = reference.start == Start::instance
            ? OccurrenceKind::instance
            : OccurrenceKind::generate_block;
        const auto identity = reference.start == Start::instance
            ? reference.instance.value()
            : reference.scope.value();
        if (reference.start == Start::generate_block
            && !reference.scope.valid()) {
            return std::nullopt;
        }
        for (std::optional<OccurrenceId> outer = base; outer && !current;
             outer = occurrences.at(*outer).parent) {
            current = occurrences.child(OccurrenceChildKey {
                *outer, kind, identity, indices.front() });
        }
        break;
    }
    case Start::upward:
        for (std::optional<OccurrenceId> outer = base; outer && !current;
             outer = occurrences.at(*outer).parent) {
            current = occurrences.named_child(*outer,
                components.front().name.symbol, indices.front());
        }
        if (!current && indices.front().empty()) {
            current = occurrences.root_named(components.front().name.symbol);
        }
        break;
    case Start::interface_port:
        for (std::optional<OccurrenceId> outer = base; outer && !current;
             outer = occurrences.at(*outer).parent) {
            if (occurrences.at(*outer).kind == OccurrenceKind::generate_block) {
                continue;
            }
            current = port_actual(
                *outer, reference.declaration, indices.front());
            if (!current) {
                return std::nullopt;
            }
        }
        break;
    default:
        return std::nullopt;
    }
    if (!current) {
        return std::nullopt;
    }
    for (std::size_t position = 1U; position < count; ++position) {
        if (const auto child = occurrences.named_child(*current,
                components[position].name.symbol, indices[position])) {
            current = *child;
            continue;
        }
        // An interface port of the instance, or an element of an interface
        // port array (25.5).
        const auto formal = scope_interface_port(
            *current, components[position].name.spelling);
        const auto actual = formal
            ? port_actual(*current, *formal, indices[position])
            : std::nullopt;
        if (!actual) {
            return std::nullopt;
        }
        current = actual;
    }
    return current;
}

// The binding key of a SystemVerilog object of a scope: its declaration (see
// StorageKey::Kind::systemverilog_object).
[[nodiscard]] inline StorageKey systemverilog_object_key(
    const semantic::DeclarationId declaration)
{
    return StorageKey { StorageKey::Kind::systemverilog_object,
        { declaration.value() }, { } };
}

// The storage `declaration` has in `from` or the generate block or design
// entity instance that encloses it, nearest first (gate BE, Block H2): a
// name in a generate block denotes the object of that block's own
// iteration (IEEE 1076-2019 14.5.3, IEEE 1800-2023 27.4) or of an
// enclosing scope of the same instance, never one of another instance.
// O(generate nesting depth).
template <typename Map>
[[nodiscard]] const typename Map::mapped_type* find_occurrence_storage(
    const OccurrenceTable& occurrences, const Map& storage,
    std::optional<OccurrenceId> from,
    const semantic::DeclarationId declaration, const StorageRole role)
{
    while (from) {
        if (const auto found = storage.find(
                DeclarationStorageKey { *from, declaration, role });
            found != storage.end()) {
            return &found->second;
        }
        // A generate block, a block, a callable's statics, a primitive
        // instance or a clocking block lies inside its design element:
        // the element's declarations are visible there (IEEE 1800-2023
        // 23.9; gate BE H6).
        const auto& occurrence = occurrences.at(*from);
        if (occurrence.kind != OccurrenceKind::generate_block
            && occurrence.kind != OccurrenceKind::block_scope
            && occurrence.kind != OccurrenceKind::callable_scope
            && occurrence.kind != OccurrenceKind::primitive_instance
            && occurrence.kind != OccurrenceKind::clocking_block) {
            return nullptr;
        }
        from = occurrence.parent;
    }
    return nullptr;
}

// An element of a named-event array declaration, by the element's index
// text.
[[nodiscard]] inline StorageKey event_array_element_key(
    const semantic::DeclarationId declaration, std::string index)
{
    return StorageKey { StorageKey::Kind::event_array_element,
        { declaration.value() }, std::move(index) };
}

[[nodiscard]] inline bool equal_ignoring_ascii_case(
    const std::string_view left, const std::string_view right) noexcept
{
    return support::equal_ignoring_ascii_case(left, right);
}

// Identifier equality: exact for SystemVerilog, VHDL rules otherwise
// (basic identifiers ignore case, extended ones compare exactly).
[[nodiscard]] inline bool same_hir_identifier(const std::string_view left,
    const std::string_view right, const bool vhdl)
{
    return vhdl ? support::same_vhdl_identifier(left, right) : left == right;
}

// The runtime value domain of a VHDL value domain.
/// The value of a null array (IEEE 1076-2008 5.3.2.2) of elements of `domain`.
[[nodiscard]] inline PackedLogic4 vhdl_null_array_value(const frontend::ValueDomain domain)
{
    return domain == frontend::ValueDomain::Logic9
        ? PackedLogic4::from_logic9_msb_string("")
        : PackedLogic4(0U, Logic4::zero);
}

[[nodiscard]] constexpr frontend::ValueDomain vhdl_value_domain(
    const semantic::vhdl::ValueDomain domain) noexcept
{
    switch (domain) {
    case semantic::vhdl::ValueDomain::bit2:
        return frontend::ValueDomain::Bit2;
    case semantic::vhdl::ValueDomain::logic4:
        return frontend::ValueDomain::Logic4;
    case semantic::vhdl::ValueDomain::logic9:
        return frontend::ValueDomain::Logic9;
    case semantic::vhdl::ValueDomain::boolean:
        return frontend::ValueDomain::Boolean;
    case semantic::vhdl::ValueDomain::integer:
        return frontend::ValueDomain::Integer;
    case semantic::vhdl::ValueDomain::string:
        return frontend::ValueDomain::String;
    case semantic::vhdl::ValueDomain::unknown:
        break;
    }
    return frontend::ValueDomain::Unknown;
}

// The executable width of a VHDL subtype: its packed width, or the
// INTEGER storage width of an integer subtype.
[[nodiscard]] inline std::optional<std::size_t> vhdl_subtype_width(
    const semantic::vhdl::SubtypeIndication& subtype)
{
    if (subtype.executable_width && *subtype.executable_width != 0U
        && *subtype.executable_width
            <= std::numeric_limits<std::size_t>::max()) {
        return static_cast<std::size_t>(*subtype.executable_width);
    }
    if (subtype.domain == semantic::vhdl::ValueDomain::integer
        && subtype.integer_storage_width != 0U) {
        return subtype.integer_storage_width;
    }
    return std::nullopt;
}

// The storage width of a VHDL subtype as a record or array element: its
// executable width, or zero for a null array that occupies no bits (IEEE
// 1076-2008 5.3.2.2).
[[nodiscard]] inline std::optional<std::size_t> vhdl_subtype_storage_width(
    const semantic::vhdl::SubtypeIndication& subtype)
{
    if (const auto width = vhdl_subtype_width(subtype)) {
        return width;
    }
    for (const auto& range : subtype.constraints) {
        if (range.kind == semantic::vhdl::RangeKind::array_index
            && (range.null
                || (!range.direction_from_bounds && range.left
                    && range.right
                    && (range.descending ? *range.left < *range.right
                                         : *range.left > *range.right)))) {
            return 0U;
        }
    }
    return std::nullopt;
}

// The last segment of an expanded or scoped name: `lib.pkg.item` and
// `pkg::item` give `item`.
[[nodiscard]] constexpr std::string_view simple_name_of(
    const std::string_view spelling) noexcept
{
    const auto separator = spelling.find_last_of(".:");
    return separator == std::string_view::npos
        ? spelling
        : spelling.substr(separator + 1U);
}

// The frontend direction of a compiled port or interface object.
[[nodiscard]] constexpr frontend::PortDirection compiled_port_direction(
    const semantic::sv::Direction direction) noexcept
{
    switch (direction) {
    case semantic::sv::Direction::input:
        return frontend::PortDirection::Input;
    case semantic::sv::Direction::output:
        return frontend::PortDirection::Output;
    case semantic::sv::Direction::inout:
        return frontend::PortDirection::Inout;
    case semantic::sv::Direction::ref:
        return frontend::PortDirection::Ref;
    case semantic::sv::Direction::unknown:
        break;
    }
    return frontend::PortDirection::Unknown;
}

[[nodiscard]] constexpr frontend::PortDirection compiled_port_direction(
    const semantic::vhdl::Direction direction) noexcept
{
    switch (direction) {
    case semantic::vhdl::Direction::input:
        return frontend::PortDirection::Input;
    case semantic::vhdl::Direction::output:
        return frontend::PortDirection::Output;
    case semantic::vhdl::Direction::inout:
        return frontend::PortDirection::Inout;
    case semantic::vhdl::Direction::buffer:
        return frontend::PortDirection::Buffer;
    case semantic::vhdl::Direction::unknown:
        break;
    }
    return frontend::PortDirection::Unknown;
}

// A SystemVerilog port declared without a direction is inout when it is an
// interface port.
// Whether analysis recorded a SystemVerilog name expression as a selected
// name: a hierarchical name of two or more components (IEEE 1800-2023 23.6),
// or a member selection of an item (`P.m`, `this.x`, `pkg::s.m`, 7.2, 8.11),
// never by a '.' in its spelling (an escaped identifier may hold one, 5.6.1;
// gate BE H6). In verify mode the spelling cross-checks it.
[[nodiscard]] bool systemverilog_selected_name(
    const semantic::sv::Expression& expression);

// Whether typing read a VHDL name as a selected name of an object (IEEE
// 1076-2008 8.3: `r.f`, `pkg.c`, `p.all.e`): Name::part_count of two or
// more, never by a '.' in its spelling (gate BE H6). A dotted name typing
// read otherwise (`obj.m`, a type mark) is none; callers verify their result.
[[nodiscard]] bool vhdl_selected_object_name(
    const semantic::vhdl::Expression& expression);

// Whether a VHDL selected name selects an element of the object its leading
// parts denote, or dereferences it (8.3: `r.f`, `p.all`), as typing stored
// the suffixes (Name::element_positions, all_suffixes): an expanded name of
// a whole object (`pkg.s`, `work.pkg.s`, 8.3) selects none (gate BE H6).
// In verify mode a dotted spelling with no stored suffix that typing did
// not read as an expanded name of the whole object is reported.
[[nodiscard]] bool vhdl_selects_subelement(
    const semantic::vhdl::Expression& expression);

[[nodiscard]] inline frontend::PortDirection compiled_port_direction(
    const semantic::sv::Declaration& declaration) noexcept
{
    const auto direction = compiled_port_direction(declaration.direction);
    if (direction != frontend::PortDirection::Unknown
        || declaration.form != semantic::sv::DeclarationForm::port) {
        return direction;
    }
    const auto interface_port = !declaration.interface_type.empty()
        || (declaration.type
            && declaration.type->target.spelling == "interface");
    return interface_port
        ? frontend::PortDirection::Inout
        : frontend::PortDirection::Unknown;
}

[[nodiscard]] inline std::string_view compiled_systemverilog_library(
    const semantic::sv::Unit& unit) noexcept
{
    return unit.library.empty() ? std::string_view { "work" }
                                : std::string_view { unit.library };
}

// The bounds of STD.STANDARD.INTEGER when it is `width` bits: 64 under
// VHDL-2019 (IEEE 1076-2019 5.2.3.1), otherwise 32.
[[nodiscard]] constexpr std::int64_t vhdl_integer_minimum(
    const std::size_t width) noexcept
{
    return width == 64U ? std::numeric_limits<std::int64_t>::min()
                        : std::numeric_limits<std::int32_t>::min();
}
[[nodiscard]] constexpr std::int64_t vhdl_integer_maximum(
    const std::size_t width) noexcept
{
    return width == 64U ? std::numeric_limits<std::int64_t>::max()
                        : std::numeric_limits<std::int32_t>::max();
}

[[nodiscard]] bool is_two_state_domain(
    frontend::ValueDomain domain) noexcept;
[[nodiscard]] ValueKind value_kind(
    frontend::ValueDomain domain) noexcept;

[[nodiscard]] std::string simple_top_name(std::string_view top);
[[nodiscard]] std::optional<std::uint64_t> unsigned_decimal(
    std::string_view text);
using support::index_distance;
[[nodiscard]] PackedLogic4 unsigned_value(
    std::uint64_t value,
    std::size_t width);
[[nodiscard]] PackedLogic4 integer_value(
    std::int64_t value,
    std::size_t width = 32U);

// The frontend span of a compiled source span, with its physical file and
// macro expansion stack.
[[nodiscard]] frontend::SourceSpan compiled_source_span(
    const semantic::CompiledDesign& compiled,
    semantic::SourceSpanId source);

[[nodiscard]] bool checked_add(
    std::int64_t left,
    std::int64_t right,
    std::int64_t& result);
[[nodiscard]] bool checked_subtract(
    std::int64_t left,
    std::int64_t right,
    std::int64_t& result);
[[nodiscard]] bool checked_multiply(
    std::int64_t left,
    std::int64_t right,
    std::int64_t& result);

} // namespace fsim::elaboration::elaboration_detail
