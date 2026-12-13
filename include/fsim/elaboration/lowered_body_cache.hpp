// SPDX-License-Identifier: Apache-2.0
#pragma once

// The persisted lowered-body cache's contract between the elaborator and the
// store that keeps entries between elaborations (REPLAN R8; owner 12-12:
// filled as elaborate lowers, every keyed body, a cached elaborate
// byte-identical to an uncached one).
//
// An entry is one outermost shared-program lowering (a GROUP: the program
// and every program first lowered inside it), with every design id replaced
// by a reference: a package object by the package object request that
// returned it or, made before, by its HIR declaration, a program of the group by its position,
// another program by its persisted key, a HIR id by unit and ordinal. The
// lowering's package object requests are replayed in their order and its
// programs published in theirs, so a hit gives every object and program the
// id the lowering gives.
//
// The elaborator spells and resolves everything; the store keeps entries by
// key bytes and refuses one whose units now come from other content.

#include "fsim/elaboration/elaborator.hpp"
#include "fsim/runtime/simir.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::elaboration {

struct CachedBodyReference {
    enum class Kind : std::uint8_t {
        // The object package object request `index` returned.
        requested,
        // The group's program `index`.
        group_program,
        // A program lowered before the group: its persisted key (`text`).
        external_program,
        // A HIR id: unit `index` of the group's units, `ordinal` there.
        declaration,
        type,
        expression,
        statement,
        // A design object made before the group: the one signal, container
        // or string object of the HIR declaration at (`index` unit,
        // `ordinal`) (its info's hir_declaration; two objects of one
        // declaration name neither).
        signal_declaration,
        container_declaration,
        string_declaration,
        // A container made before the group as storage of the HIR
        // declaration at (`index` unit, `ordinal`) in role `part`: the one
        // container of that declaration and role in the design's
        // declaration storage (DeclarationStorageKey, StorageRole `part`),
        // or in a package's VHDL support storage (role `part`: the
        // initialized flag, the value).
        container_storage,
        container_support,
        // A container of a protected object made before the group: member
        // `part` of the one protected object of the HIR declaration at
        // (`index` unit, `ordinal`).
        protected_member,
        // A container the group's member storage `index` made: its member
        // `part` (CachedProtectedStorage).
        made_member,
        // A container of a protected object made before the group: member
        // `part` of the object whose anchor (first member) is reference
        // `index` of the group, an earlier one named before the group (a
        // process or subprogram variable's object by its storage role, an
        // object nested in another's member).
        anchored_member,
        // A VHDL access type's heap storage made before the group
        // (vhdl_shared_heap_storage_): of the access type at (`index` unit,
        // `ordinal`), its issued handles when `part` is 1, held by the
        // occurrence `text` spells (an occurrence chain from its root or
        // package; empty: no occurrence).
        heap_storage,
        // A container the group's made container `index` is
        // (CachedMadeContainer).
        made_container,
    };
    Kind kind { Kind::requested };
    std::string text;
    std::uint32_t index { };
    std::uint32_t ordinal { };
    // The role (container_storage, container_support) or member
    // (protected_member, made_member).
    std::uint32_t part { };

    friend bool operator==(const CachedBodyReference&, const CachedBodyReference&) = default;
};

// A package object request (Lowerer::request_package_*): `object` 0
// constant signal, 1 container, 2 string, 3 protected object, of the
// declaration at (`unit`, `ordinal`); or 4: the group's member storage
// `ordinal` (CachedProtectedStorage), made in this order among them.
struct CachedBodyRequest {
    std::uint8_t object { };
    std::uint32_t unit { };
    std::uint32_t ordinal { };

    friend bool operator==(const CachedBodyRequest&, const CachedBodyRequest&) = default;
};

// A key the group's lowering entered and what it maps to: a group program
// (`program`), or none (a body lowered in each process).
struct CachedBodyKey {
    std::string key;
    std::optional<std::uint32_t> program;
    bool content_refused { };
    bool slots_refused { };
    bool instance_refused { };

    friend bool operator==(const CachedBodyKey&, const CachedBodyKey&) = default;
};

// A call in the group's programs recorded for VPI (IEEE 1800-2023 37.40
// vpiFunction/vpiTask of a call, Lowerer::record_vpi_callee): the call
// (`statement` or expression, reference `site`) and the callable's
// declaration (reference `declaration`), for the instance that lowers the
// group.
struct CachedVpiCallee {
    bool statement { };
    std::uint32_t site { };
    std::uint32_t declaration { };

    friend bool operator==(const CachedVpiCallee&, const CachedVpiCallee&) = default;
};

// The storage of a protected object's private variables, which a body
// makes at the object's first use (Lowerer::hir_vhdl_protected_object_storage):
// the object (anchor container, reference `anchor`) and per variable its
// declaration (reference), and its container's type and shape or, for a
// variable of protected type, that type's name (a nested object).
struct CachedProtectedMember {
    std::uint32_t declaration { };
    std::optional<std::string> nested_type;
    runtime::simir::ContainerType type;
    std::vector<runtime::simir::ContainerDimension> dimensions;
    bool signed_value { };
    std::uint32_t width { };

    friend bool operator==(const CachedProtectedMember&, const CachedProtectedMember&) = default;
};
struct CachedProtectedStorage {
    std::uint32_t anchor { };
    std::vector<CachedProtectedMember> members;

    friend bool operator==(const CachedProtectedStorage&, const CachedProtectedStorage&) = default;
};

// A container the lowering made once by itself (request object 5), by
// `kind`: 0 a package's VHDL support storage (the declaration at (`unit`,
// `ordinal`), role `part`); 1 a heap's storage (the access type at
// (`unit`, `ordinal`), its issued handles when `part` is 1, held by the
// occurrence `owner` spells, empty: none); 2 the anchor of the protected
// object the variable at (`unit`, `ordinal`) declares in the replaying
// lowerer's occurrence, of protected type `type_name`. With its type and
// the span of its declaration (no macro expansion).
struct CachedMadeContainer {
    std::uint8_t kind { };
    std::uint32_t unit { };
    std::uint32_t ordinal { };
    std::uint32_t part { };
    std::string owner;
    std::string type_name;
    runtime::simir::ContainerType type;
    std::string source_name;
    std::string physical_source_name;
    std::array<std::uint64_t, 6> locations { };

    friend bool operator==(const CachedMadeContainer&, const CachedMadeContainer&) = default;
};

struct CachedBodyGroup {
    // The units its HIR ids are spelled by (logical keys,
    // HirIdSpelling::unit_key).
    std::vector<std::string> units;
    // The units it depends on (REPLAN R8h): those its ids and keys spell and
    // every unit they reference, in turn, and each one's primary or
    // secondary units; sorted. The store keeps an entry valid while each
    // has the content it was filled with. Not part of the group's encoding.
    std::vector<std::string> validity_units;
    // The key the store keeps it under: its own key's text and the context
    // its lowering read (Lowerer::body_cache_context). Not part of the
    // group's encoding.
    std::string store_key;
    std::vector<CachedBodyRequest> requests;
    std::vector<CachedBodyReference> references;
    // Programs in publication order; each design id replaced by its
    // reference's index; names cleared (a program's name is its id).
    std::vector<runtime::simir::Process> programs;
    std::vector<ElaboratedDesign::CachedSubprogramRecord> records;
    // The entry's own key first.
    std::vector<CachedBodyKey> keys;
    // In the order the lowering recorded them.
    std::vector<CachedVpiCallee> vpi_callees;
    // Indexed by the member storage requests (object 4).
    std::vector<CachedProtectedStorage> protected_storage;
    // Indexed by the made container requests (object 5).
    std::vector<CachedMadeContainer> made_containers;
    // The SystemVerilog disable labels the lowering asked about (a named
    // block's markers, a disable, a fork's): replayed only while each still
    // has the answer it had (audit C3, F2; Lowerer::hir_disable_label).
    struct DisableLabel {
        bool declared { };
        std::string label;
        bool found { };
        friend bool operator==(const DisableLabel&, const DisableLabel&) = default;
    };
    std::vector<DisableLabel> disable_labels;
};

/// Keeps entries between elaborations (the application's store).
class LoweredBodyStore {
public:
    virtual ~LoweredBodyStore() = default;
    /// The entry recorded under `key`, if every unit it spells still comes
    /// from the content it was recorded with: decoded for the caller, who
    /// moves its programs into the design.
    [[nodiscard]] virtual std::unique_ptr<CachedBodyGroup> find(
        std::string_view key) = 0;
    /// Records a group this elaboration lowered.
    virtual void fill(CachedBodyGroup group) = 0;
    /// Whether two groups encode to the same bytes (verify mode).
    [[nodiscard]] virtual bool same(
        const CachedBodyGroup& left, const CachedBodyGroup& right) = 0;
    /// Counts an outcome (a group refused and why, a replay that missed),
    /// for the store's profile report.
    virtual void count(std::string_view outcome) = 0;
};

namespace detail {

    /// While alive, elaboration on this thread uses `store` (REPLAN R8).
    class LoweredBodyStoreScope {
    public:
        explicit LoweredBodyStoreScope(LoweredBodyStore* store) noexcept;
        ~LoweredBodyStoreScope();
        LoweredBodyStoreScope(const LoweredBodyStoreScope&) = delete;
        LoweredBodyStoreScope& operator=(const LoweredBodyStoreScope&) = delete;

        [[nodiscard]] static LoweredBodyStore* current() noexcept;

    private:
        LoweredBodyStore* previous_ { };
    };

} // namespace detail

} // namespace fsim::elaboration
