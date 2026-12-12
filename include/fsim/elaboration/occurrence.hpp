// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <boost/unordered/unordered_flat_set.hpp>
#include <boost/unordered/unordered_node_map.hpp>
#include <boost/version.hpp>

// Boost 1.83's unordered_node_map corrupts a non-empty map that an empty one
// is copy-assigned to; a target that reaches these headers without the
// configured Boost (fsim_boost_pfr_headers) would also mix two Boost versions.
static_assert(BOOST_VERSION >= 109100,
    "fsim elaboration headers need the configured Boost 1.91+");

#include "fsim/semantic/model.hpp"
#include "fsim/support/symbol.hpp"

// Elaborated occurrences (gate BE, Block H1): one record per elaborated scope
// (a design element instance, a generate block or one iteration of a loop
// generate, a package), with its parent, the HIR identity it elaborates and
// its display path. Elaboration and lowering find the storage of a
// declaration by (occurrence, DeclarationId) and the child scopes of an
// occurrence by HIR identity; the path is a display name only (IEEE
// 1800-2023 23.6, IEEE 1076-2019 19.4.2: messages, VPI/VHPI full names,
// waveforms).
namespace fsim::elaboration {

struct OccurrenceTag;
using OccurrenceId = semantic::Id<OccurrenceTag>;

enum class OccurrenceKind : std::uint8_t {
    /// A top-level design element instance (IEEE 1800-2023 23.3.1, IEEE
    /// 1076-2019 14.2) or a root SystemC module.
    root,
    /// A design element instance, an element of an array of instances
    /// (`indices`), or a VHDL component/entity instance.
    instance,
    /// A generate block (`region` is its HIR scope; `indices` holds the
    /// iteration's genvar or generate parameter value of a loop generate).
    generate_block,
    /// A package, its body, or an instance of a generic package.
    package,
    /// A block inside an occurrence that holds static storage: a named
    /// block, a block that declares items, or a process body (IEEE
    /// 1800-2023 9.3.5, 6.21); `region` is its HIR scope (gate BE H5).
    block_scope,
    /// The static variables of a task or function (IEEE 1800-2023 13.3.1,
    /// 6.21), keyed by the callable's declaration (gate BE H5).
    callable_scope,
    /// A VHDL package instance declared in a region (IEEE 1076-2008 4.9),
    /// keyed by its declaration: its objects are its copies (gate BE H5).
    package_instance_scope,
    /// An interface port of an instance (an element of an interface port
    /// array by `indices`), keyed by the formal's declaration, and below it
    /// the scopes of the bound interface instance seen through the port,
    /// keyed by the occurrence they mirror (IEEE 1800-2023 25.5; gate BE
    /// H5): the members named through the port belong to them.
    interface_port_scope,
    /// An instance of a user-defined primitive (IEEE 1800-2023 29), keyed by
    /// its instance statement (and array element): its terminals belong to
    /// it (gate BE H5).
    primitive_instance,
    /// A clocking block (IEEE 1800-2023 14.3), keyed by its source span:
    /// its clockvars belong to it (gate BE H5).
    clocking_block,
    /// A SystemC module instantiated by an HDL instance or by its SystemC
    /// parent, keyed by the instance statement or the child's position: its
    /// signals belong to it (gate BE H5). No HDL hierarchical name enters it.
    systemc_instance,
};

struct Occurrence {
    /// None for a root or a package.
    std::optional<OccurrenceId> parent;
    OccurrenceKind kind { OccurrenceKind::root };
    /// The HIR identity of the statement that creates the occurrence within
    /// its parent (OccurrenceChildKey::identity); 0 for a root or package.
    std::uint32_t child_identity { };
    /// The design element instance statement the occurrence elaborates
    /// (kind instance), in the parent's unit.
    semantic::InstanceId instance;
    /// The HIR scope of a generate block (kind generate_block).
    semantic::ScopeId region;
    /// The package unit a package occurrence elaborates (kind package): the
    /// persisted lowered-body cache names the occurrence by it (REPLAN R8).
    semantic::UnitId package_unit;
    /// The HIR scope whose declarations the occurrence elaborates: the
    /// unit's scope of an instance or root, the region of a generate block
    /// (gate BE H3); invalid when not known.
    semantic::ScopeId scope;
    /// The name a hierarchical name gives the occurrence (IEEE 1800-2023
    /// 23.6, 27.6): the instance name, the generate block's label; invalid
    /// for a scope a hierarchical name cannot name (an unnamed `else` that
    /// adds no scope, 27.5; a package).
    support::SymbolId name;
    /// The name of the design element an instance or root elaborates: the
    /// first component of an upward name may name it (IEEE 1800-2023 23.8).
    support::SymbolId unit_name;
    /// False for an unnamed `else` or case item that adds no scope (27.5):
    /// its children are named as children of its own naming parent.
    bool adds_scope { true };
    /// The occurrence whose named child this one is: the parent, or the
    /// parent's own naming parent when the parent adds no scope.
    std::optional<OccurrenceId> naming_parent;
    /// Array-of-instances element indices (outermost first) or the loop
    /// generate iteration value.
    std::vector<std::int64_t> indices;
    /// The SystemC module a root nests in: the HDL instance a SystemC
    /// module stands for is a root to hierarchical names, yet a scope of
    /// that module's parent in the design hierarchy (gate BE H5).
    std::optional<OccurrenceId> enclosing;
    /// Display only (messages, VPI/VHPI full names, waveforms, foreign
    /// by-name input); never a lookup key in elaboration or lowering.
    std::string path;
};

/// The key of a child occurrence: the HIR identity of the statement that
/// creates it within its parent plus its indices.
struct OccurrenceChildKey {
    OccurrenceId parent;
    OccurrenceKind kind { OccurrenceKind::instance };
    std::uint32_t identity { };
    std::vector<std::int64_t> indices;

    bool operator==(const OccurrenceChildKey&) const = default;
};

/// The occurrence name of a SystemVerilog instance or generate block name
/// segment (IEEE 1800-2023 5.6): none for an empty or synthetic one (a
/// label analysis derives for an `else`, holding a separator). An escaped
/// identifier may hold a '.' (`\a.b `, 5.6.1).
[[nodiscard]] inline support::SymbolId systemverilog_occurrence_name(
    const std::string_view segment)
{
    return segment.empty()
            || (segment.front() != '\\'
                && segment.find('.') != std::string_view::npos)
        ? support::SymbolId { }
        : support::systemverilog_symbol(segment);
}

/// A child occurrence by the name a hierarchical name gives it (gate BE
/// H3): the naming parent, the interned name and the indices (`u[2]`,
/// `g[1]`).
struct OccurrenceNameKey {
    OccurrenceId parent;
    support::SymbolId name;
    std::vector<std::int64_t> indices;

    bool operator==(const OccurrenceNameKey&) const = default;
};

[[nodiscard]] inline std::size_t occurrence_name_hash(
    const OccurrenceId parent, const support::SymbolId name,
    const std::span<const std::int64_t> indices) noexcept
{
    std::size_t seed = std::hash<std::uint32_t> { }(parent.value());
    const auto mix = [&seed](const std::size_t value) {
        seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
    };
    mix(name.index());
    for (const auto index : indices) {
        mix(std::hash<std::int64_t> { }(index));
    }
    return seed;
}

[[nodiscard]] inline std::size_t occurrence_child_hash(
    const OccurrenceId parent, const OccurrenceKind kind,
    const std::uint32_t identity,
    const std::span<const std::int64_t> indices) noexcept
{
    std::size_t seed = std::hash<std::uint32_t> { }(parent.value());
    const auto mix = [&seed](const std::size_t value) {
        seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
    };
    mix(static_cast<std::size_t>(kind));
    mix(identity);
    for (const auto index : indices) {
        mix(std::hash<std::int64_t> { }(index));
    }
    return seed;
}

struct OccurrenceNameKeyHash {
    [[nodiscard]] std::size_t operator()(
        const OccurrenceNameKey& key) const noexcept
    {
        return occurrence_name_hash(key.parent, key.name, key.indices);
    }
};

struct OccurrenceChildKeyHash {
    [[nodiscard]] std::size_t operator()(
        const OccurrenceChildKey& key) const noexcept
    {
        return occurrence_child_hash(
            key.parent, key.kind, key.identity, key.indices);
    }
};

/// An interface port of one child occurrence (gate BE H3, IEEE 1800-2023
/// 25.5): the child's key and the formal port's declaration.
struct InterfacePortKey {
    OccurrenceChildKey child;
    semantic::DeclarationId formal;

    bool operator==(const InterfacePortKey&) const = default;
};

struct InterfacePortKeyHash {
    [[nodiscard]] std::size_t operator()(
        const InterfacePortKey& key) const noexcept
    {
        auto seed = OccurrenceChildKeyHash { }(key.child);
        seed ^= std::hash<std::uint32_t> { }(key.formal.value())
            + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
        return seed;
    }
};

/// A modport expression's port-visible name (IEEE 1800-2023 25.5.4) through
/// one interface port of a child occurrence.
struct InterfacePortAliasKey {
    InterfacePortKey port;
    support::SymbolId alias;

    bool operator==(const InterfacePortAliasKey&) const = default;
};

struct InterfacePortAliasKeyHash {
    [[nodiscard]] std::size_t operator()(
        const InterfacePortAliasKey& key) const noexcept
    {
        auto seed = InterfacePortKeyHash { }(key.port);
        seed ^= std::hash<std::uint32_t> { }(key.alias.index())
            + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
        return seed;
    }
};

/// A clockvar of a clocking block of one occurrence (IEEE 1800-2023 14.3).
struct ClockvarKey {
    OccurrenceId occurrence;
    support::SymbolId block;
    support::SymbolId member;

    bool operator==(const ClockvarKey&) const = default;
};

struct ClockvarKeyHash {
    [[nodiscard]] std::size_t operator()(const ClockvarKey& key) const noexcept
    {
        std::size_t seed = std::hash<std::uint32_t> { }(key.occurrence.value());
        seed ^= std::hash<std::uint32_t> { }(key.block.index())
            + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
        seed ^= std::hash<std::uint32_t> { }(key.member.index())
            + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
        return seed;
    }
};

/// The occurrences of one elaboration, dense by id. Adding a child whose
/// key already exists returns the existing occurrence.
class OccurrenceTable final {
public:
    OccurrenceTable() = default;
    // A copy rebuilds its id sets: their hash and equality read the copy's
    // own records.
    OccurrenceTable(const OccurrenceTable& other)
        : occurrences_(std::make_unique<Occurrences>(
              other.occurrences_ ? *other.occurrences_ : Occurrences { }))
        , roots_by_name_(other.roots_by_name_)
    {
        children_.reserve(other.children_.size());
        children_.insert(other.children_.begin(), other.children_.end());
        named_children_.reserve(other.named_children_.size());
        named_children_.insert(
            other.named_children_.begin(), other.named_children_.end());
    }
    OccurrenceTable(OccurrenceTable&&) = default;
    OccurrenceTable& operator=(const OccurrenceTable& other)
    {
        if (this != &other) {
            OccurrenceTable copy { other };
            *this = std::move(copy);
        }
        return *this;
    }
    OccurrenceTable& operator=(OccurrenceTable&&) = default;
    ~OccurrenceTable() = default;

    /// A root or package occurrence; a named root is what the first
    /// component of a hierarchical name searched from the top names
    /// (IEEE 1800-2023 23.3.1, 23.8).
    OccurrenceId add_root(OccurrenceKind kind, std::string path,
        const support::SymbolId name = { },
        const semantic::ScopeId scope = { },
        const support::SymbolId unit_name = { },
        const std::optional<OccurrenceId> enclosing = std::nullopt,
        const semantic::UnitId package_unit = { })
    {
        const auto id = OccurrenceId::from_index(
            static_cast<std::uint32_t>(occurrences_->size()));
        Occurrence occurrence;
        occurrence.kind = kind;
        occurrence.package_unit = package_unit;
        occurrence.enclosing = enclosing;
        occurrence.path = std::move(path);
        occurrence.scope = scope;
        occurrence.unit_name = unit_name;
        occurrence.name = kind == OccurrenceKind::root ? name
                                                       : support::SymbolId { };
        occurrences_->push_back(std::move(occurrence));
        if (occurrences_->back().name.valid()) {
            roots_by_name_.try_emplace(occurrences_->back().name.index(), id);
        }
        return id;
    }

    /// The child of `parent` that the instance statement `instance` (with
    /// array element `indices`) creates.
    OccurrenceId add_instance(const OccurrenceId parent,
        const semantic::InstanceId instance,
        std::vector<std::int64_t> indices, std::string path,
        const support::SymbolId name = { },
        const semantic::ScopeId scope = { },
        const support::SymbolId unit_name = { })
    {
        Occurrence occurrence;
        occurrence.parent = parent;
        occurrence.unit_name = unit_name;
        occurrence.kind = OccurrenceKind::instance;
        occurrence.instance = instance;
        occurrence.indices = std::move(indices);
        occurrence.path = std::move(path);
        occurrence.name = name;
        occurrence.scope = scope;
        return add_child(instance.value(), std::move(occurrence));
    }

    /// The generate block of `parent` whose HIR scope is `region` (with the
    /// iteration value of a loop generate in `indices`).
    OccurrenceId add_generate_block(const OccurrenceId parent,
        const semantic::ScopeId region, std::vector<std::int64_t> indices,
        std::string path, const support::SymbolId name = { },
        const bool adds_scope = true)
    {
        Occurrence occurrence;
        occurrence.parent = parent;
        occurrence.adds_scope = adds_scope;
        occurrence.kind = OccurrenceKind::generate_block;
        occurrence.region = region;
        occurrence.scope = region;
        occurrence.indices = std::move(indices);
        occurrence.path = std::move(path);
        occurrence.name = name;
        return add_child(region.value(), std::move(occurrence));
    }

    /// A scope inside `parent` that holds objects without being an instance
    /// or a generate block (gate BE H5): keyed by `kind` and `identity` (a
    /// HIR scope or a callable's declaration), displayed as `path`. It adds
    /// no name a hierarchical name component finds.
    OccurrenceId add_local_scope(const OccurrenceId parent,
        const OccurrenceKind kind, const std::uint32_t identity,
        std::string path, std::vector<std::int64_t> indices = { })
    {
        Occurrence occurrence;
        occurrence.parent = parent;
        occurrence.kind = kind;
        occurrence.path = std::move(path);
        occurrence.indices = std::move(indices);
        return add_child(identity, std::move(occurrence));
    }

    [[nodiscard]] const Occurrence& at(const OccurrenceId id) const
    {
        return occurrences_->at(id.value());
    }

    [[nodiscard]] std::optional<OccurrenceId> child(
        const OccurrenceChildKey& key) const
    {
        return find_child(
            ChildView { key.parent, key.kind, key.identity, key.indices });
    }

    /// The child of `parent` a hierarchical name component names (gate BE
    /// H3): by its name and indices, through children that add no name.
    [[nodiscard]] std::optional<OccurrenceId> named_child(
        const OccurrenceId parent, const support::SymbolId name,
        const std::vector<std::int64_t>& indices) const
    {
        const auto found
            = named_children_.find(NameView { parent, name, indices });
        return found == named_children_.end()
            ? std::nullopt
            : std::optional { OccurrenceId::from_index(*found) };
    }

    /// The root occurrence named `name` (23.3.1).
    [[nodiscard]] std::optional<OccurrenceId> root_named(
        const support::SymbolId name) const
    {
        const auto found = roots_by_name_.find(name.index());
        return found == roots_by_name_.end() ? std::nullopt
                                             : std::optional { found->second };
    }

    [[nodiscard]] std::size_t size() const noexcept
    {
        return occurrences_ ? occurrences_->size() : 0U;
    }

    /// Releases the growth capacity once the hierarchy is complete.
    void shrink_to_fit()
    {
        if (occurrences_) {
            occurrences_->shrink_to_fit();
        }
    }

private:
    using Occurrences = std::vector<Occurrence>;

    // The children and named children are sets of occurrence ids whose
    // hash and equality read the keys from the occurrence records (gate BE
    // F-BE-G-PERFGEN: no key copy and no node per occurrence). The records
    // live on the heap, so a moved table's sets still reach them.
    struct ChildView {
        OccurrenceId parent;
        OccurrenceKind kind;
        std::uint32_t identity;
        std::span<const std::int64_t> indices;
    };
    struct NameView {
        OccurrenceId parent;
        support::SymbolId name;
        std::span<const std::int64_t> indices;
    };

    [[nodiscard]] static ChildView child_view(const Occurrence& occurrence)
    {
        return ChildView { *occurrence.parent, occurrence.kind,
            occurrence.child_identity, occurrence.indices };
    }
    [[nodiscard]] static NameView name_view(const Occurrence& occurrence)
    {
        return NameView { *occurrence.naming_parent, occurrence.name,
            occurrence.indices };
    }

    struct ChildHash {
        using is_transparent = void;
        const Occurrences* records { };
        [[nodiscard]] std::size_t operator()(const ChildView& key) const noexcept
        {
            return occurrence_child_hash(
                key.parent, key.kind, key.identity, key.indices);
        }
        [[nodiscard]] std::size_t operator()(const std::uint32_t id) const noexcept
        {
            return (*this)(child_view((*records)[id]));
        }
    };
    struct ChildEqual {
        using is_transparent = void;
        const Occurrences* records { };
        [[nodiscard]] static bool same(
            const ChildView& left, const ChildView& right) noexcept
        {
            return left.parent == right.parent && left.kind == right.kind
                && left.identity == right.identity
                && std::ranges::equal(left.indices, right.indices);
        }
        [[nodiscard]] bool operator()(
            const std::uint32_t left, const std::uint32_t right) const noexcept
        {
            return same(child_view((*records)[left]),
                child_view((*records)[right]));
        }
        [[nodiscard]] bool operator()(
            const ChildView& key, const std::uint32_t id) const noexcept
        {
            return same(key, child_view((*records)[id]));
        }
        [[nodiscard]] bool operator()(
            const std::uint32_t id, const ChildView& key) const noexcept
        {
            return same(key, child_view((*records)[id]));
        }
    };
    struct NameHash {
        using is_transparent = void;
        const Occurrences* records { };
        [[nodiscard]] std::size_t operator()(const NameView& key) const noexcept
        {
            return occurrence_name_hash(key.parent, key.name, key.indices);
        }
        [[nodiscard]] std::size_t operator()(const std::uint32_t id) const noexcept
        {
            return (*this)(name_view((*records)[id]));
        }
    };
    struct NameEqual {
        using is_transparent = void;
        const Occurrences* records { };
        [[nodiscard]] static bool same(
            const NameView& left, const NameView& right) noexcept
        {
            return left.parent == right.parent && left.name == right.name
                && std::ranges::equal(left.indices, right.indices);
        }
        [[nodiscard]] bool operator()(
            const std::uint32_t left, const std::uint32_t right) const noexcept
        {
            return same(name_view((*records)[left]),
                name_view((*records)[right]));
        }
        [[nodiscard]] bool operator()(
            const NameView& key, const std::uint32_t id) const noexcept
        {
            return same(key, name_view((*records)[id]));
        }
        [[nodiscard]] bool operator()(
            const std::uint32_t id, const NameView& key) const noexcept
        {
            return same(key, name_view((*records)[id]));
        }
    };

    [[nodiscard]] std::optional<OccurrenceId> find_child(
        const ChildView& key) const
    {
        const auto found = children_.find(key);
        return found == children_.end()
            ? std::nullopt
            : std::optional { OccurrenceId::from_index(*found) };
    }

    OccurrenceId add_child(const std::uint32_t identity, Occurrence occurrence)
    {
        if (const auto found = find_child(ChildView { *occurrence.parent,
                occurrence.kind, identity, occurrence.indices })) {
            // A child made before its name and region were known (a VHDL
            // binding's child, made for its formals) takes them from the
            // call that knows them (gate BE H6).
            auto& existing = occurrences_->at(found->value());
            if (!existing.name.valid() && occurrence.name.valid()) {
                existing.name = occurrence.name;
                // The first occurrence with a name keeps it.
                named_children_.insert(found->value());
            }
            if (!existing.scope.valid() && occurrence.scope.valid()) {
                existing.scope = occurrence.scope;
            }
            if (!existing.unit_name.valid() && occurrence.unit_name.valid()) {
                existing.unit_name = occurrence.unit_name;
            }
            return *found;
        }
        const auto id = OccurrenceId::from_index(
            static_cast<std::uint32_t>(occurrences_->size()));
        // A parent that adds no name (an unnamed `else`, 27.5) passes its
        // named children to its own naming parent.
        const auto& parent = occurrences_->at(occurrence.parent->value());
        occurrence.naming_parent
            = !parent.adds_scope && parent.naming_parent
            ? parent.naming_parent
            : occurrence.parent;
        occurrence.child_identity = identity;
        const bool named = occurrence.name.valid();
        occurrences_->push_back(std::move(occurrence));
        children_.insert(id.value());
        if (named) {
            // The first occurrence with a name keeps it.
            named_children_.insert(id.value());
        }
        return id;
    }

    std::unique_ptr<Occurrences> occurrences_
        = std::make_unique<Occurrences>();
    boost::unordered_flat_set<std::uint32_t, ChildHash, ChildEqual> children_ {
        0U, ChildHash { occurrences_.get() }, ChildEqual { occurrences_.get() }
    };
    boost::unordered_flat_set<std::uint32_t, NameHash, NameEqual>
        named_children_ { 0U, NameHash { occurrences_.get() },
            NameEqual { occurrences_.get() } };
    std::unordered_map<std::uint32_t, OccurrenceId> roots_by_name_;
};

/// The storage of one declaration in one occurrence (Block H2). `role`
/// distinguishes the hidden storage objects elaboration keeps beside a
/// declaration's own (a VHDL file's handle, a protected object's pool):
/// they were path suffixes before.
enum class StorageRole : std::uint8_t {
    value,
    file_handle,
    file_opened,
    protected_pool,
    protected_object,
    initialized,
    /// The flag a clocking block toggles at its clocking event (IEEE
    /// 1800-2023 14.10, 14.13); `declaration` is the clocking block's.
    clocking_event,
    /// The change notifier of a declaration's local event or string (15.5,
    /// gate BE H6).
    local_event,
    /// The read-only signal a VHDL constant is materialized as for foreign
    /// interfaces and external names (IEEE 1076-2008 8.7, 19.4.3; gate BE
    /// H6); never the constant's value to the lowering.
    constant_signal,
};

struct DeclarationStorageKey {
    OccurrenceId occurrence;
    semantic::DeclarationId declaration;
    StorageRole role { StorageRole::value };

    bool operator==(const DeclarationStorageKey&) const = default;
};

struct DeclarationStorageKeyHash {
    [[nodiscard]] std::size_t operator()(
        const DeclarationStorageKey& key) const noexcept
    {
        return (static_cast<std::size_t>(key.occurrence.value()) << 32U)
            ^ (static_cast<std::size_t>(key.declaration.value()) << 3U)
            ^ static_cast<std::size_t>(key.role);
    }
};

/// A storage object elaboration makes for another one (Block H2): it was
/// found by the other object's name plus a suffix before.
enum class CompanionRole : std::uint8_t {
    /// The drive request of a clockvar (IEEE 1800-2023 14.16); `object` is
    /// the clockvar's sampled signal (an inout clockvar) or the request.
    clocking_drive,
    /// The pending flag of a clockvar drive request.
    clocking_pending,
    /// The last access value a VHDL protected-type pool issued.
    protected_issued,
    /// The implicit signals of VHDL signal attributes (IEEE 1076-2019
    /// 16.2.4); `parameter` is T, `element` the selected element of
    /// S(i)'TRANSACTION (offset << 32 | width, plus one; 0 = whole).
    vhdl_delayed,
    vhdl_stable,
    vhdl_quiet,
    vhdl_transaction,
    vhdl_stable_timer,
    vhdl_quiet_timer,
    vhdl_stable_settle,
    vhdl_quiet_settle,
};

struct CompanionKey {
    std::uint32_t object { };
    CompanionRole role { };
    std::uint64_t parameter { };
    std::uint64_t element { };

    bool operator==(const CompanionKey&) const = default;
};

struct CompanionKeyHash {
    [[nodiscard]] std::size_t operator()(const CompanionKey& key) const noexcept
    {
        std::size_t seed = std::hash<std::uint32_t> { }(key.object);
        const auto mix = [&seed](const std::size_t value) {
            seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
        };
        mix(static_cast<std::size_t>(key.role));
        mix(std::hash<std::uint64_t> { }(key.parameter));
        mix(std::hash<std::uint64_t> { }(key.element));
        return seed;
    }
};

} // namespace fsim::elaboration
