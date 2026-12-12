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
    };
    Kind kind { Kind::requested };
    std::string text;
    std::uint32_t index { };
    std::uint32_t ordinal { };

    friend bool operator==(const CachedBodyReference&, const CachedBodyReference&) = default;
};

// A package object request (Lowerer::request_package_*): `object` 0
// constant signal, 1 container, 2 string, 3 protected object, of the
// declaration at (`unit`, `ordinal`).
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

struct CachedBodyGroup {
    // The units its HIR ids are spelled by (logical keys,
    // HirIdSpelling::unit_key).
    std::vector<std::string> units;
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
};

/// Keeps entries between elaborations (the application's store).
class LoweredBodyStore {
public:
    virtual ~LoweredBodyStore() = default;
    /// The entry recorded under `key`, if every unit it spells still comes
    /// from the content it was recorded with.
    [[nodiscard]] virtual std::shared_ptr<const CachedBodyGroup> find(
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
