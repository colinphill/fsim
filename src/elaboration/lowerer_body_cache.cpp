// SPDX-License-Identifier: Apache-2.0
// The persisted lowered-body cache in the lowerer (REPLAN R8d/R8e): an
// outermost shared-program lowering's group recorded into the store, and a
// group the store holds published in its place (lowered_body_cache.hpp).
#include "body_design_ids.hpp"
#include "hir_id_spelling.hpp"
#include "lowerer_internal.hpp"
#include "persisted_callable_key.hpp"
#include "fsim/elaboration/lowered_body_cache.hpp"
#include "fsim/semantic/lookup_verify.hpp"

#include <algorithm>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::elaboration {

namespace detail {

    struct LoweredBodyCacheState {
        LoweredBodyStore* store { };
        const semantic::CompiledDesign* compiled { };
        std::unique_ptr<HirIdSpelling> spelling;
        // The overlay of each overlay class a key named (persisted_shared_key).
        KeyOverlays overlays;
        // Each unit's dependencies (REPLAN R8h): the units it references,
        // and its primary or secondary units; built on first use.
        std::vector<std::vector<std::uint32_t>> unit_edges;
        const std::vector<std::vector<std::uint32_t>>& dependencies()
        {
            if (!unit_edges.empty() || compiled->units().empty()) {
                return unit_edges;
            }
            const auto units = compiled->units();
            unit_edges.resize(units.size());
            const auto edge = [&](const std::uint32_t from, const std::uint32_t to) {
                if (from < units.size() && to < units.size() && from != to) {
                    unit_edges[from].push_back(to);
                }
            };
            for (const auto& reference : compiled->references()) {
                if (reference.target) {
                    edge(reference.owner.value(), reference.target->value());
                }
            }
            // A secondary unit and its primary unit, both ways (an
            // architecture and its entity, a package body and its package).
            for (const auto& unit : compiled->vhdl_units()) {
                const auto primary = compiled->vhdl_primary_unit(unit);
                if (primary && *primary != nullptr && *primary != &unit) {
                    edge(unit.id.value(), (*primary)->id.value());
                    edge((*primary)->id.value(), unit.id.value());
                }
            }
            return unit_edges;
        }
        // Each published program's persisted key (lookup text; empty for a
        // key with none), and the program of each.
        std::vector<std::string> program_keys;
        std::unordered_map<std::string, runtime::simir::SubprogramId> program_by_key;
        // The design objects of each HIR declaration (one, or ambiguous),
        // by object kind, as far as the info tables were read.
        static constexpr std::uint32_t kAmbiguous = 0xffff'ffffU;
        struct DeclarationObjects {
            std::size_t read { };
            std::unordered_map<std::uint32_t, std::uint32_t> by_declaration;
            std::unordered_map<std::uint32_t, std::uint32_t> declaration_of;
            template <typename Infos>
            void catch_up(const Infos& infos)
            {
                for (; read < infos.size(); ++read) {
                    const auto& info = infos[read];
                    if (!info.hir_declaration) {
                        continue;
                    }
                    const auto declaration = info.hir_declaration->value();
                    const auto object = static_cast<std::uint32_t>(info.id);
                    const auto [found, inserted]
                        = by_declaration.try_emplace(declaration, object);
                    if (!inserted && found->second != object) {
                        found->second = kAmbiguous;
                    }
                    declaration_of.insert_or_assign(object, declaration);
                }
            }
            // The one object of `declaration`.
            [[nodiscard]] std::optional<std::uint32_t> object(
                const std::uint32_t declaration) const
            {
                const auto found = by_declaration.find(declaration);
                if (found == by_declaration.end() || found->second == kAmbiguous) {
                    return std::nullopt;
                }
                return found->second;
            }
        };
        DeclarationObjects signal_objects;
        DeclarationObjects container_objects;
        DeclarationObjects string_objects;

        // The containers the design keeps by declaration and role: its
        // declaration storage (source 0) and a package's VHDL support
        // storage (source 1), each (source, declaration, role) with its one
        // container or ambiguous. Read again when either table grew; an
        // answer is checked against the table by its full key.
        struct RoleObjects {
            static constexpr std::size_t kUnread = static_cast<std::size_t>(-1);
            std::size_t storage_read { kUnread };
            std::size_t support_read { kUnread };
            struct Entry {
                std::uint32_t container { kAmbiguous };
                DeclarationStorageKey key;
            };
            std::unordered_map<std::uint64_t, Entry> by_role;
            std::unordered_map<std::uint32_t, std::uint64_t> role_of;
            static constexpr std::uint64_t kAmbiguousRole = ~std::uint64_t { };

            [[nodiscard]] static std::uint64_t pack(const std::uint8_t source,
                const std::uint32_t declaration, const std::uint8_t role) noexcept
            {
                return (std::uint64_t { source } << 40U)
                    | (std::uint64_t { role } << 32U) | declaration;
            }
        };
        RoleObjects role_objects;

        // The VHDL protected objects of each HIR declaration (one, or
        // ambiguous) and the member each container is of, as far as the
        // table was read; read again when it grew or an answer missed.
        struct ProtectedMembers {
            std::size_t read { RoleObjects::kUnread };
            std::unordered_map<std::uint32_t, std::uint32_t> by_declaration;
            std::unordered_map<std::uint32_t, std::uint64_t> member_of;
        };
        ProtectedMembers protected_members;
        // Every protected object's members but its anchor: container ->
        // (object << 32 | member), all ones for a container of two objects.
        struct AnchoredMembers {
            std::size_t read { RoleObjects::kUnread };
            std::unordered_map<std::uint32_t, std::uint64_t> member_of;
        };
        AnchoredMembers anchored_members;
        // The occurrences without a parent by (kind << 32 | identity): a
        // root by its scope, a package by its unit; all ones for two.
        struct TopOccurrences {
            std::size_t read { RoleObjects::kUnread };
            std::unordered_map<std::uint64_t, std::uint32_t> by_key;
        };
        TopOccurrences top_occurrences;
        // Each heap storage container's (owner, access type, handles) in
        // vhdl_shared_heap_storage_.
        struct HeapKeys {
            std::size_t read { RoleObjects::kUnread };
            std::unordered_map<std::uint32_t, std::tuple<std::uint32_t, std::uint32_t, bool>>
                key_of;
        };
        HeapKeys heap_keys;

        // The keys replayed groups entered (not the groups' own).
        std::unordered_map<std::string, ElaboratedDesign::CachedSubprogramKey> replayed_keys;

        const HirIdSpelling& hir_spelling()
        {
            if (!spelling) {
                spelling = std::make_unique<HirIdSpelling>(compiled->semantics);
            }
            return *spelling;
        }
    };

} // namespace detail

namespace {

    using detail::LoweredBodyCacheState;
    using Reference = CachedBodyReference;
    using body_ids::DesignIdKind;

    // A persisted key as the store's lookup text: its bytes and its units.
    [[nodiscard]] std::string lookup_text(const PersistedCallableKey& key)
    {
        std::string text = key.bytes;
        for (const auto& unit : key.units) {
            text += '\x1e';
            text += unit;
        }
        return text;
    }

    [[nodiscard]] std::optional<std::string> lookup_text(const CallableKey& key,
        LoweredBodyCacheState& state, const std::vector<SignalShapeIds>& shapes,
        const KeyContainers& containers, std::string* const refusal = nullptr)
    {
        const auto persisted
            = persisted_shared_key(key, state.hir_spelling(), shapes, refusal,
                &state.overlays, &containers);
        if (!persisted) {
            return std::nullopt;
        }
        return lookup_text(*persisted);
    }

    [[nodiscard]] Reference::Kind hir_reference(const DesignIdKind kind) noexcept
    {
        switch (kind) {
        case DesignIdKind::hir_nominal_type:
            return Reference::Kind::type;
        case DesignIdKind::hir_expression:
            return Reference::Kind::expression;
        case DesignIdKind::hir_statement:
            return Reference::Kind::statement;
        default:
            break;
        }
        return Reference::Kind::declaration;
    }

    [[nodiscard]] HirTable hir_table(const Reference::Kind kind) noexcept
    {
        switch (kind) {
        case Reference::Kind::type:
            return HirTable::type;
        case Reference::Kind::expression:
            return HirTable::expression;
        case Reference::Kind::statement:
            return HirTable::statement;
        default:
            break;
        }
        return HirTable::declaration;
    }

    // The design-object kind of package object request `object`.
    [[nodiscard]] DesignIdKind request_kind(const std::uint8_t object) noexcept
    {
        switch (object) {
        case 0U:
            return DesignIdKind::signal;
        case 2U:
            return DesignIdKind::string_object;
        default:
            break;
        }
        return DesignIdKind::container;
    }

    // Rewrites every design id of a group's programs and records by
    // `resolve(kind, id&)`; false when one is refused.
    template <typename Resolve>
    [[nodiscard]] bool rewrite(std::vector<runtime::simir::Process>& programs,
        std::vector<ElaboratedDesign::CachedSubprogramRecord>& records,
        Resolve&& resolve)
    {
        for (auto& program : programs) {
            if (!body_ids::visit_process_design_ids(program, resolve)) {
                return false;
            }
        }
        for (auto& record : records) {
            if (!body_ids::visit_record_design_ids(record, resolve)) {
                return false;
            }
        }
        return true;
    }

} // namespace

namespace {

    // The declaration index of `kind`'s objects, read up to now.
    template <typename Signals, typename Containers, typename Strings>
    detail::LoweredBodyCacheState::DeclarationObjects& declaration_objects(
        detail::LoweredBodyCacheState& state, const Signals& signals,
        const Containers& containers, const Strings& strings,
        const DesignIdKind kind)
    {
        if (kind == DesignIdKind::signal) {
            state.signal_objects.catch_up(signals);
            return state.signal_objects;
        }
        if (kind == DesignIdKind::container) {
            state.container_objects.catch_up(containers);
            return state.container_objects;
        }
        state.string_objects.catch_up(strings);
        return state.string_objects;
    }

    // The role index read up to now (LoweredBodyCacheState::RoleObjects).
    template <typename Storage, typename Support>
    detail::LoweredBodyCacheState::RoleObjects& role_objects(
        detail::LoweredBodyCacheState& state, const Storage& storage,
        const Support& support, const bool again = false)
    {
        auto& roles = state.role_objects;
        if (!again && roles.storage_read == storage.size()
            && roles.support_read == support.size()) {
            return roles;
        }
        using Roles = detail::LoweredBodyCacheState::RoleObjects;
        roles.by_role.clear();
        roles.role_of.clear();
        const auto add = [&](const std::uint64_t packed, const std::uint32_t container,
                             const DeclarationStorageKey& key) {
            const auto [found, inserted]
                = roles.by_role.try_emplace(packed, Roles::Entry { container, key });
            if (!inserted && found->second.container != container) {
                found->second.container = LoweredBodyCacheState::kAmbiguous;
            }
            const auto [at, fresh] = roles.role_of.try_emplace(container, packed);
            if (!fresh && at->second != packed) {
                at->second = Roles::kAmbiguousRole;
            }
        };
        for (const auto& [key, container] : storage) {
            add(Roles::pack(0U, key.declaration.value(),
                    static_cast<std::uint8_t>(key.role)),
                static_cast<std::uint32_t>(container), key);
        }
        // A package's support storage alone (no occurrence, no instance
        // path): an instance's is the instance's.
        for (const auto& [key, container] : support) {
            const auto& [occurrence, instances, declaration, role] = key;
            if (occurrence != ~std::uint64_t { } || !instances.empty()
                || declaration > 0xffff'fffeU) {
                continue;
            }
            add(Roles::pack(1U, static_cast<std::uint32_t>(declaration), role),
                static_cast<std::uint32_t>(container), DeclarationStorageKey { });
        }
        roles.storage_read = storage.size();
        roles.support_read = support.size();
        return roles;
    }

    // The one container of (`source`, `declaration`, `role`), checked
    // against its table.
    template <typename Storage, typename Support>
    [[nodiscard]] std::optional<std::uint32_t> role_container(
        detail::LoweredBodyCacheState& state, const Storage& storage,
        const Support& support, const std::uint8_t source,
        const std::uint32_t declaration, const std::uint8_t role)
    {
        using Roles = detail::LoweredBodyCacheState::RoleObjects;
        for (const auto again : { false, true }) {
            const auto& roles = role_objects(state, storage, support, again);
            const auto found = roles.by_role.find(Roles::pack(source, declaration, role));
            if (found == roles.by_role.end()
                || found->second.container == LoweredBodyCacheState::kAmbiguous) {
                return std::nullopt;
            }
            const auto container = found->second.container;
            if (source == 0U) {
                const auto at = storage.find(found->second.key);
                if (at != storage.end() && at->second == container) {
                    return container;
                }
            } else {
                const auto at = support.find(std::tuple { ~std::uint64_t { },
                    std::vector<std::uint64_t> { }, std::uint64_t { declaration }, role });
                if (at != support.end() && at->second == container) {
                    return container;
                }
            }
        }
        return std::nullopt;
    }

    // The (source, declaration, role) `container` is the one container of.
    struct ContainerRole {
        std::uint8_t source { };
        std::uint32_t declaration { };
        std::uint8_t role { };
    };
    template <typename Storage, typename Support>
    [[nodiscard]] std::optional<ContainerRole> container_role(
        detail::LoweredBodyCacheState& state, const Storage& storage,
        const Support& support, const std::uint32_t container)
    {
        using Roles = detail::LoweredBodyCacheState::RoleObjects;
        const auto& roles = role_objects(state, storage, support);
        const auto found = roles.role_of.find(container);
        if (found == roles.role_of.end() || found->second == Roles::kAmbiguousRole) {
            return std::nullopt;
        }
        const ContainerRole value { static_cast<std::uint8_t>(found->second >> 40U),
            static_cast<std::uint32_t>(found->second & 0xffff'ffffU),
            static_cast<std::uint8_t>((found->second >> 32U) & 0xffU) };
        if (role_container(state, storage, support, value.source, value.declaration,
                value.role)
            != container) {
            return std::nullopt;
        }
        return value;
    }

    template <typename Infos>
    detail::LoweredBodyCacheState::ProtectedMembers& protected_members(
        detail::LoweredBodyCacheState& state, const Infos& infos, const bool again)
    {
        auto& members = state.protected_members;
        if (!again && members.read == infos.size()) {
            return members;
        }
        using Roles = detail::LoweredBodyCacheState::RoleObjects;
        members.by_declaration.clear();
        members.member_of.clear();
        for (std::size_t object { }; object < infos.size(); ++object) {
            const auto& info = infos[object];
            if (!info.hir_declaration) {
                continue;
            }
            const auto declaration = info.hir_declaration->value();
            const auto [found, inserted] = members.by_declaration.try_emplace(
                declaration, static_cast<std::uint32_t>(object));
            if (!inserted) {
                found->second = LoweredBodyCacheState::kAmbiguous;
            }
            for (std::size_t member { }; member < info.members.size(); ++member) {
                const auto packed = (std::uint64_t { declaration } << 32U) | member;
                const auto [at, fresh] = members.member_of.try_emplace(
                    static_cast<std::uint32_t>(info.members[member].storage), packed);
                if (!fresh && at->second != packed) {
                    at->second = Roles::kAmbiguousRole;
                }
            }
        }
        members.read = infos.size();
        return members;
    }

    // The container of member `member` of the one protected object of
    // `declaration`.
    template <typename Infos>
    [[nodiscard]] std::optional<std::uint32_t> protected_member_container(
        detail::LoweredBodyCacheState& state, const Infos& infos,
        const std::uint32_t declaration, const std::uint32_t member)
    {
        for (const auto again : { false, true }) {
            const auto& members = protected_members(state, infos, again);
            const auto found = members.by_declaration.find(declaration);
            if (found == members.by_declaration.end()
                || found->second == LoweredBodyCacheState::kAmbiguous
                || found->second >= infos.size()) {
                continue;
            }
            const auto& info = infos[found->second];
            if (info.hir_declaration && info.hir_declaration->value() == declaration
                && member < info.members.size()) {
                return static_cast<std::uint32_t>(info.members[member].storage);
            }
        }
        return std::nullopt;
    }

    // The occurrence without a parent of `kind` with `identity` (a root's
    // scope, a package's unit), when one alone has it.
    [[nodiscard]] std::optional<OccurrenceId> top_occurrence(
        detail::LoweredBodyCacheState& state, const OccurrenceTable& occurrences,
        const OccurrenceKind kind, const std::uint32_t identity)
    {
        auto& tops = state.top_occurrences;
        if (tops.read != occurrences.size()) {
            tops.by_key.clear();
            for (std::uint32_t id { }; id < occurrences.size(); ++id) {
                const auto& occurrence = occurrences.at(OccurrenceId::from_index(id));
                if (occurrence.parent) {
                    continue;
                }
                const auto top = occurrence.kind == OccurrenceKind::package
                    ? occurrence.package_unit.valid()
                        ? std::optional { occurrence.package_unit.value() }
                        : std::nullopt
                    : occurrence.kind == OccurrenceKind::root && occurrence.scope.valid()
                    ? std::optional { occurrence.scope.value() }
                    : std::nullopt;
                if (!top) {
                    continue;
                }
                const auto key = (std::uint64_t { static_cast<std::uint8_t>(occurrence.kind) }
                                     << 32U)
                    | *top;
                const auto [found, inserted] = tops.by_key.try_emplace(key, id);
                if (!inserted) {
                    found->second = ~std::uint32_t { };
                }
            }
            tops.read = occurrences.size();
        }
        const auto found = tops.by_key.find(
            (std::uint64_t { static_cast<std::uint8_t>(kind) } << 32U) | identity);
        if (found == tops.by_key.end() || found->second == ~std::uint32_t { }) {
            return std::nullopt;
        }
        return OccurrenceId::from_index(found->second);
    }

    // The HIR table a child occurrence's identity indexes.
    [[nodiscard]] std::optional<HirTable> occurrence_table(const OccurrenceKind kind) noexcept
    {
        switch (kind) {
        case OccurrenceKind::instance:
            return HirTable::instance;
        case OccurrenceKind::generate_block:
        case OccurrenceKind::block_scope:
            return HirTable::scope;
        case OccurrenceKind::callable_scope:
        case OccurrenceKind::package_instance_scope:
            return HirTable::declaration;
        default:
            return std::nullopt;
        }
    }

    void put_word32(std::string& text, const std::uint32_t value)
    {
        text.append(reinterpret_cast<const char*>(&value), sizeof value);
    }

    [[nodiscard]] bool take_word32(std::string_view& text, std::uint32_t& value)
    {
        if (text.size() < sizeof value) {
            return false;
        }
        std::memcpy(&value, text.data(), sizeof value);
        text.remove_prefix(sizeof value);
        return true;
    }

    // An occurrence as a chain of steps from its root or package (REPLAN
    // R8): a root by its scope, a package by its unit (ordinal 0), then each
    // child by its kind, spelled identity and indices; checked against the
    // tables a replay finds it by.
    struct OccurrenceStep {
        OccurrenceKind kind { };
        SpelledHirId id { };
        std::vector<std::int64_t> indices;
    };
    [[nodiscard]] std::optional<std::vector<OccurrenceStep>> occurrence_steps(
        detail::LoweredBodyCacheState& state, const OccurrenceTable& occurrences,
        const HirIdSpelling& spelling, const OccurrenceId occurrence)
    {
        std::vector<OccurrenceStep> steps;
        for (auto current = occurrence;;) {
            const auto& value = occurrences.at(current);
            if (!value.parent) {
                if (value.kind == OccurrenceKind::package) {
                    const auto unit = value.package_unit.valid()
                        ? spelling.spell(value.package_unit)
                        : std::nullopt;
                    if (!unit
                        || top_occurrence(state, occurrences, value.kind,
                               value.package_unit.value())
                            != current) {
                        return std::nullopt;
                    }
                    steps.push_back({ value.kind, SpelledHirId { *unit, 0U }, { } });
                } else if (value.kind == OccurrenceKind::root && value.scope.valid()) {
                    const auto scope = spelling.spell(value.scope);
                    if (!scope
                        || top_occurrence(state, occurrences, value.kind, value.scope.value())
                            != current) {
                        return std::nullopt;
                    }
                    steps.push_back({ value.kind, *scope, { } });
                } else {
                    return std::nullopt;
                }
                break;
            }
            const auto table = occurrence_table(value.kind);
            const auto spelled = table ? spelling.spell(*table, value.child_identity)
                                       : std::nullopt;
            if (!spelled
                || occurrences.child(OccurrenceChildKey { *value.parent, value.kind,
                       value.child_identity, value.indices })
                    != current) {
                return std::nullopt;
            }
            steps.push_back({ value.kind, *spelled, value.indices });
            current = *value.parent;
        }
        std::ranges::reverse(steps);
        return steps;
    }

    // An occurrence spelled for a group reference (kind, unit index,
    // ordinal, indices per step): `unit_index` adds a unit to the group.
    template <typename UnitIndex>
    [[nodiscard]] std::optional<std::string> spell_occurrence(
        detail::LoweredBodyCacheState& state, const OccurrenceTable& occurrences,
        const HirIdSpelling& spelling, const OccurrenceId occurrence,
        const UnitIndex& unit_index)
    {
        const auto steps = occurrence_steps(state, occurrences, spelling, occurrence);
        if (!steps) {
            return std::nullopt;
        }
        std::string text;
        for (const auto& step : *steps) {
            text.push_back(static_cast<char>(step.kind));
            put_word32(text, unit_index(step.id.unit));
            put_word32(text, step.id.ordinal);
            put_word32(text, static_cast<std::uint32_t>(step.indices.size()));
            for (const auto index : step.indices) {
                text.append(reinterpret_cast<const char*>(&index), sizeof index);
            }
        }
        return text;
    }

    // The occurrence a spelled chain names here; `unit_of` maps a group
    // unit index to this link's unit.
    template <typename UnitOf>
    [[nodiscard]] std::optional<OccurrenceId> resolve_occurrence(
        detail::LoweredBodyCacheState& state, const OccurrenceTable& occurrences,
        const HirIdSpelling& spelling, std::string_view text, const UnitOf& unit_of)
    {
        std::optional<OccurrenceId> current;
        while (!text.empty()) {
            const auto kind = static_cast<OccurrenceKind>(text.front());
            text.remove_prefix(1U);
            std::uint32_t unit_index { };
            std::uint32_t ordinal { };
            std::uint32_t count { };
            if (!take_word32(text, unit_index) || !take_word32(text, ordinal)
                || !take_word32(text, count)
                || text.size() < std::size_t { count } * sizeof(std::int64_t)) {
                return std::nullopt;
            }
            std::vector<std::int64_t> indices(count);
            if (count != 0U) {
                std::memcpy(indices.data(), text.data(), count * sizeof(std::int64_t));
                text.remove_prefix(count * sizeof(std::int64_t));
            }
            const auto unit = unit_of(unit_index);
            if (!unit) {
                return std::nullopt;
            }
            if (!current) {
                if (kind == OccurrenceKind::package) {
                    current = top_occurrence(state, occurrences, kind, *unit);
                } else if (kind == OccurrenceKind::root) {
                    const auto scope
                        = spelling.find(HirTable::scope, SpelledHirId { *unit, ordinal });
                    current = scope ? top_occurrence(state, occurrences, kind, *scope)
                                    : std::nullopt;
                }
            } else {
                const auto table = occurrence_table(kind);
                const auto identity = table
                    ? spelling.find(*table, SpelledHirId { *unit, ordinal })
                    : std::nullopt;
                current = identity ? occurrences.child(OccurrenceChildKey {
                                         *current, kind, *identity, std::move(indices) })
                                   : std::nullopt;
            }
            if (!current) {
                return std::nullopt;
            }
        }
        return current;
    }

    // The (owner, access type, handles) `container` is the heap storage of.
    template <typename Heaps>
    [[nodiscard]] std::optional<std::tuple<std::uint32_t, std::uint32_t, bool>> heap_key_of(
        detail::LoweredBodyCacheState& state, const Heaps& heaps, const std::uint32_t container)
    {
        auto& keys = state.heap_keys;
        if (keys.read != heaps.size()) {
            keys.key_of.clear();
            for (const auto& [key, object] : heaps) {
                keys.key_of.insert_or_assign(static_cast<std::uint32_t>(object), key);
            }
            keys.read = heaps.size();
        }
        const auto found = keys.key_of.find(container);
        if (found == keys.key_of.end()) {
            return std::nullopt;
        }
        return found->second;
    }

    // The protected object `container` is a member (not the anchor) of, and
    // its member index, when `container` is the member of one object; the
    // object's anchor names it (protected_object_first_anchored).
    template <typename Infos>
    [[nodiscard]] std::optional<std::pair<std::uint32_t, std::uint32_t>>
    anchored_member_of(detail::LoweredBodyCacheState& state, const Infos& infos,
        const std::uint32_t container)
    {
        auto& members = state.anchored_members;
        for (const auto again : { false, true }) {
            if (again || members.read != infos.size()) {
                members.member_of.clear();
                for (std::size_t object { }; object < infos.size(); ++object) {
                    const auto& info = infos[object];
                    for (std::size_t member { 1U }; member < info.members.size(); ++member) {
                        const auto packed = (std::uint64_t { object } << 32U) | member;
                        const auto [at, fresh] = members.member_of.try_emplace(
                            static_cast<std::uint32_t>(info.members[member].storage),
                            packed);
                        if (!fresh && at->second != packed) {
                            at->second = ~std::uint64_t { };
                        }
                    }
                }
                members.read = infos.size();
            }
            const auto found = members.member_of.find(container);
            if (found == members.member_of.end()) {
                continue;
            }
            if (found->second == ~std::uint64_t { }) {
                return std::nullopt;
            }
            const auto object = static_cast<std::uint32_t>(found->second >> 32U);
            const auto member = static_cast<std::uint32_t>(found->second & 0xffff'ffffU);
            if (object < infos.size() && member < infos[object].members.size()
                && static_cast<std::uint32_t>(infos[object].members[member].storage)
                    == container) {
                return std::pair { object, member };
            }
        }
        return std::nullopt;
    }

    // The (declaration, member) `container` is the protected member of.
    template <typename Infos>
    [[nodiscard]] std::optional<std::pair<std::uint32_t, std::uint32_t>>
    container_member(detail::LoweredBodyCacheState& state, const Infos& infos,
        const std::uint32_t container)
    {
        using Roles = detail::LoweredBodyCacheState::RoleObjects;
        for (const auto again : { false, true }) {
            const auto& members = protected_members(state, infos, again);
            const auto found = members.member_of.find(container);
            if (found == members.member_of.end() || found->second == Roles::kAmbiguousRole) {
                continue;
            }
            const auto declaration = static_cast<std::uint32_t>(found->second >> 32U);
            const auto member = static_cast<std::uint32_t>(found->second & 0xffff'ffffU);
            if (protected_member_container(state, infos, declaration, member) == container) {
                return std::pair { declaration, member };
            }
            return std::nullopt;
        }
        return std::nullopt;
    }

    [[nodiscard]] DesignIdKind object_kind(const Reference::Kind kind) noexcept
    {
        return kind == Reference::Kind::signal_declaration ? DesignIdKind::signal
            : kind == Reference::Kind::container_declaration
            ? DesignIdKind::container
            : DesignIdKind::string_object;
    }

} // namespace

bool Lowerer::hir_disable_label(const bool declared, const std::string_view label) const
{
    const auto* const labels = declared ? disable_declared_labels_ : disable_target_labels_;
    const bool found = labels != nullptr && labels->contains(std::string { label });
    if (hir_shared_nesting_ != nullptr && hir_shared_nesting_->recording != nullptr) {
        hir_shared_nesting_->recording->disable_labels.push_back(
            { declared, std::string { label }, found });
    }
    return found;
}

bool Lowerer::body_cache_spell_container(LoweredBodyCacheState& state,
    const std::uint32_t container, KeyContainerSink& sink, const unsigned depth) const
{
    if (depth > 16U) {
        return false;
    }
    const auto& spelling = state.hir_spelling();
    // The one container of a HIR declaration.
    auto& objects = declaration_objects(state, design_.signal_info_,
        design_.container_object_info_, design_.string_object_info_,
        DesignIdKind::container);
    if (const auto declared = objects.declaration_of.find(container);
        declared != objects.declaration_of.end()
        && objects.object(declared->second) == container) {
        if (const auto spelled = spelling.spell(HirTable::declaration, declared->second)) {
            sink.word(1U);
            sink.spelled(*spelled);
            return true;
        }
    }
    // A declaration's storage in a role.
    if (const auto role = container_role(state, design_.declaration_containers_,
            design_.vhdl_support_storage_, container)) {
        if (const auto spelled = spelling.spell(HirTable::declaration, role->declaration)) {
            sink.word(2U);
            sink.word((std::uint64_t { role->source } << 8U) | role->role);
            sink.spelled(*spelled);
            return true;
        }
    }
    // A member of the one protected object of a declaration.
    if (const auto member = container_member(
            state, design_.vhdl_protected_object_info_, container)) {
        if (const auto spelled = spelling.spell(HirTable::declaration, member->first)) {
            sink.word(3U);
            sink.word(member->second);
            sink.spelled(*spelled);
            return true;
        }
    }
    // A heap's storage.
    if (const auto heap = heap_key_of(state, design_.vhdl_shared_heap_storage_, container)) {
        const auto [owner, type, handles] = *heap;
        const auto spelled_type = spelling.spell(HirTable::type, type);
        if (!spelled_type) {
            return false;
        }
        sink.word(4U);
        sink.word(handles ? 1U : 0U);
        sink.spelled(*spelled_type);
        if (owner == std::numeric_limits<std::uint32_t>::max()) {
            sink.word(0U);
            return true;
        }
        const auto steps = occurrence_steps(
            state, design_.occurrences_, spelling, OccurrenceId::from_index(owner));
        if (!steps) {
            return false;
        }
        sink.word(steps->size());
        for (const auto& step : *steps) {
            sink.word(static_cast<std::uint8_t>(step.kind));
            // A package step's unit is its unit (ordinal 0).
            sink.spelled(step.id);
            sink.word(step.indices.size());
            for (const auto index : step.indices) {
                sink.word(static_cast<std::uint64_t>(index));
            }
        }
        return true;
    }
    // A member of an object its anchor names.
    if (const auto member = anchored_member_of(
            state, design_.vhdl_protected_object_info_, container)) {
        const auto anchor = static_cast<std::uint32_t>(
            design_.vhdl_protected_object_info_[member->first].members.front().storage);
        if (design_.protected_object_first_anchored(static_cast<ContainerObjectId>(anchor))
            != std::optional<std::uint32_t> { member->first }) {
            return false;
        }
        sink.word(5U);
        sink.word(member->second);
        return body_cache_spell_container(state, anchor, sink, depth + 1U);
    }
    return false;
}

void Lowerer::body_cache_note_overlay(const std::uint32_t overlay_class,
    const semantic::SpecializedHirOverlay& overlay) const
{
    if (auto* const state = body_cache_state()) {
        state->overlays.try_emplace(overlay_class, overlay);
    }
}

detail::LoweredBodyCacheState* Lowerer::body_cache_state() const
{
    if (design_.lowered_body_cache_) {
        return design_.lowered_body_cache_.get();
    }
    auto* const store = detail::LoweredBodyStoreScope::current();
    if (store == nullptr || specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    auto state = std::make_shared<LoweredBodyCacheState>();
    state->store = store;
    state->compiled = &specialized_hir_unit_->design();
    design_.lowered_body_cache_ = std::move(state);
    return design_.lowered_body_cache_.get();
}

void Lowerer::body_cache_note_program(
    const runtime::simir::SubprogramId program, const CallableKey& key) const
{
    auto* const state = body_cache_state();
    if (state == nullptr) {
        return;
    }
    if (state->program_keys.size() <= program) {
        state->program_keys.resize(program + 1U);
    }
    const KeyContainers containers = [&](const std::uint32_t container, KeyContainerSink& sink) {
        return body_cache_spell_container(*state, container, sink);
    };
    auto text = lookup_text(key, *state, design_.signal_shape_ids_, containers);
    state->program_keys[program] = text.value_or(std::string { });
    if (text) {
        state->program_by_key.insert_or_assign(std::move(*text), program);
    }
}

std::optional<ElaboratedDesign::CachedSubprogramKey> Lowerer::body_cache_replayed_key(
    const CallableKey& key) const
{
    auto* const state = body_cache_state();
    if (state == nullptr || state->replayed_keys.empty()) {
        return std::nullopt;
    }
    const KeyContainers containers = [&](const std::uint32_t container, KeyContainerSink& sink) {
        return body_cache_spell_container(*state, container, sink);
    };
    const auto text = lookup_text(key, *state, design_.signal_shape_ids_, containers);
    if (!text) {
        return std::nullopt;
    }
    const auto found = state->replayed_keys.find(*text);
    if (found == state->replayed_keys.end()) {
        return std::nullopt;
    }
    return found->second;
}

void Lowerer::body_cache_note_made_container(const HirMadeContainer& made,
    const ContainerObjectId container, const std::size_t objects,
    const std::size_t writes) const
{
    if (!made.replayable || hir_request_depth_ != 0U || hir_shared_nesting_ == nullptr
        || hir_shared_nesting_->recording == nullptr) {
        return;
    }
    auto& recording = *hir_shared_nesting_->recording;
    recording.requests.emplace_back(std::uint8_t { 5U },
        static_cast<std::uint32_t>(recording.made_containers.size()));
    recording.results.push_back(std::nullopt);
    recording.made_containers.push_back({ made, container });
    hir_request_design_objects_ += design_object_count() - objects;
    hir_request_design_writes_ += design_writes_noted() - writes;
}

std::optional<std::string> Lowerer::body_cache_made_name(
    const HirMadeContainer& made, const std::optional<OccurrenceId> owner) const
{
    if (made.kind == HirMadeContainer::heap) {
        return hir_vhdl_heap_storage_name(owner ? std::string_view {
                                                     design_.occurrences_.at(*owner).path }
                                                : std::string_view { "@vhdl-protected-pool" },
            made.id, made.part != 0U);
    }
    const auto declaration = semantic::DeclarationId::from_index(made.id);
    const auto* found = specialized_hir_unit_ != nullptr && made.part < 4U
        ? specialized_hir_unit_->design().vhdl_hir.find_declaration(declaration)
        : nullptr;
    if (found == nullptr) {
        return std::nullopt;
    }
    if (made.kind == HirMadeContainer::protected_anchor) {
        return hir_vhdl_local_protected_key(declaration) + "." + found->name + ".@protected";
    }
    return hir_vhdl_support_storage_name("package", { }, declaration, found->name, made.part);
}

std::optional<std::string> Lowerer::body_cache_context(
    detail::LoweredBodyCacheState& state, std::vector<std::string>& units) const
{
    const auto& spelling = state.hir_spelling();
    // The context's own unit list (its text names units by their place in
    // it, and ends with their keys).
    std::vector<std::uint32_t> local;
    const auto unit_index = [&](const std::uint32_t unit) {
        const auto found = std::ranges::find(local, unit);
        if (found != local.end()) {
            return static_cast<std::uint32_t>(found - local.begin());
        }
        local.push_back(unit);
        return static_cast<std::uint32_t>(local.size() - 1U);
    };
    std::string text;
    const auto put_text = [&](const std::string_view value) {
        put_word32(text, static_cast<std::uint32_t>(value.size()));
        text.append(value);
    };
    put_word32(text, static_cast<std::uint32_t>(language_));
    put_word32(text, static_cast<std::uint32_t>(vhdl_standard_));
    put_word32(text, vhdl_wide_integer_ ? 1U : 0U);
    put_word32(text, static_cast<std::uint32_t>(systemverilog_standard_));
    put_word32(text, static_cast<std::uint32_t>(process_kind_));
    put_word32(text, static_cast<std::uint32_t>(process_.scheduling_domain));
    put_text(process_.name);
    put_text(hierarchy_);
    put_text(unit_callable_body_scope_);
    // The unit the lowering runs in (the first caller's) and its time unit
    // and precision: SystemVerilog time formats and $unit code take them
    // (audit C1).
    if (specialized_hir_unit_ != nullptr) {
        const auto& design = specialized_hir_unit_->design();
        const auto unit = design.find_unit(specialized_hir_unit_->unit());
        put_text(unit && unit->identity != nullptr ? HirIdSpelling::unit_key(*unit->identity)
                                                   : std::string { });
        const auto* const compilation = unit && unit->systemverilog != nullptr
            ? &unit->systemverilog->compilation
            : nullptr;
        put_text(compilation != nullptr ? compilation->time_unit : std::string { });
        put_text(compilation != nullptr ? compilation->time_precision : std::string { });
    } else {
        put_text({ });
    }
    for (const auto scope : { hir_process_scope_, hir_debug_root_scope_ }) {
        if (!scope.valid()) {
            text.push_back('\0');
            continue;
        }
        const auto spelled = spelling.spell(scope);
        if (!spelled) {
            return std::nullopt;
        }
        text.push_back('\1');
        put_word32(text, unit_index(spelled->unit));
        put_word32(text, spelled->ordinal);
    }
    if (occurrence_) {
        const auto chain = spell_occurrence(
            state, design_.occurrences_, spelling, *occurrence_, unit_index);
        if (!chain) {
            return std::nullopt;
        }
        text.push_back('\1');
        put_text(*chain);
    } else {
        text.push_back('\0');
    }
    for (const auto unit : local) {
        units.push_back(spelling.unit_keys()[unit]);
        put_text(spelling.unit_keys()[unit]);
    }
    return text;
}

void Lowerer::body_cache_fill(const BodyCacheMark& mark,
    const BodyCacheRecording& recording, const HirSharedNesting& nesting)
{
    auto& state = *body_cache_state();
    auto& store = *state.store;
    const auto objects_of = [&](const DesignIdKind kind) -> auto& {
        return declaration_objects(state, design_.signal_info_,
            design_.container_object_info_, design_.string_object_info_, kind);
    };
    const auto refuse = [&](const std::string_view why) {
        store.count(std::string { "refused " } + std::string { why });
    };
    // Only what a replay makes again: its programs, and the objects its
    // package object requests make (counted in hir_cached_design_objects_).
    if (diagnostics_.size() != mark.diagnostics) {
        return refuse("diagnostics");
    }
    const auto count = design_.subprograms_.size() - mark.first_program;
    if (count != nesting.published - mark.published) {
        return refuse("programs published by another lowering");
    }
    const auto made = (design_.signals_.size() - mark.signals)
        + (design_.container_objects_.size() - mark.containers)
        + (design_.string_objects_.size() - mark.strings);
    if (made != hir_cached_design_objects_ - mark.cached) {
        return refuse("design objects");
    }
    if (recording.resolved_by_path) {
        return refuse("name resolved by hierarchy path");
    }
    // What the body made once by itself (a protected object's member
    // storage, a constant's or file's support storage, heap storage) a
    // replay, which only makes the requests again, would not make.
    if (hir_cached_design_objects_ - mark.cached
            != hir_request_design_objects_ - mark.request_objects
        || hir_cached_design_writes_ - mark.cached_writes
            != hir_request_design_writes_ - mark.request_writes) {
        return refuse("objects the body made once");
    }
    // Every other design write the lowering made is one a replay makes
    // again: those of its package object requests, its keys and shapes.
    if (design_writes_noted() - mark.writes
        != (hir_cached_design_writes_ - mark.cached_writes)
            + recording.replayable_writes) {
        return refuse("design write");
    }
    const auto& spelling = state.hir_spelling();
    CachedBodyGroup group;
    // The disable labels it asked about, each once.
    for (const auto& label : recording.disable_labels) {
        const CachedBodyGroup::DisableLabel cached { label.declared, label.label, label.found };
        if (std::ranges::find(group.disable_labels, cached) == group.disable_labels.end()) {
            group.disable_labels.push_back(cached);
        }
    }
    std::unordered_map<std::uint32_t, std::uint32_t> group_units;
    const auto unit_index = [&](const std::uint32_t unit) {
        const auto [found, inserted] = group_units.try_emplace(
            unit, static_cast<std::uint32_t>(group.units.size()));
        if (inserted) {
            group.units.push_back(spelling.unit_keys()[unit]);
        }
        return found->second;
    };

    // The keys it entered, its own first.
    const KeyContainers key_containers
        = [&](const std::uint32_t container, KeyContainerSink& sink) {
              return body_cache_spell_container(state, container, sink);
          };
    std::vector<std::string> key_units;
    for (const auto* entered : nesting.log) {
        std::string part;
        const auto persisted = persisted_shared_key(*entered, spelling,
            design_.signal_shape_ids_, &part, &state.overlays, &key_containers);
        if (!persisted) {
            return refuse("key without a spelling: " + part);
        }
        key_units.insert(key_units.end(), persisted->units.begin(), persisted->units.end());
        auto text = std::optional { lookup_text(*persisted) };
        const auto& value = design_.subprogram_keys_.at(*entered);
        CachedBodyKey entry { std::move(*text), std::nullopt,
            value.content_refused, value.slots_refused, value.instance_refused };
        if (value.program) {
            if (*value.program < mark.first_program) {
                return refuse("key of an earlier program");
            }
            entry.program
                = static_cast<std::uint32_t>(*value.program - mark.first_program);
        }
        group.keys.push_back(std::move(entry));
    }
    if (group.keys.empty() || !group.keys.front().program) {
        return refuse("no program");
    }
    // Kept under its key and the context its lowering read. The context's
    // units (the caller's place) are spelled in it but are not units the
    // entry depends on: what a lowering reads from the caller is the
    // context itself (its names, standards, time unit, the design's
    // disable labels), objects it names by relocated references, and no
    // name resolved by hierarchy path (refused above); a testbench edit
    // keeps the entries its callers' context still spells
    // (F-BF-R8-CALLER-DEPS, review-1210/r8-caller-deps.md).
    std::vector<std::string> context_units;
    const auto context = body_cache_context(state, context_units);
    if (!context) {
        return refuse("context without a spelling");
    }
    group.store_key = group.keys.front().key + '\x1d' + *context;

    // Its package object requests, and the objects they returned.
    std::map<std::pair<DesignIdKind, std::uint32_t>, std::uint32_t> requested;
    for (std::size_t index { }; index < recording.requests.size(); ++index) {
        const auto [object, declaration] = recording.requests[index];
        if (object == 4U || object == 5U) {
            // Member storage or a made container (`declaration`: its
            // index), spelled below.
            group.requests.push_back(CachedBodyRequest { object, 0U, declaration });
            continue;
        }
        const auto spelled = spelling.spell(HirTable::declaration, declaration);
        if (!spelled) {
            return refuse("request declaration without a spelling");
        }
        group.requests.push_back(
            CachedBodyRequest { object, unit_index(spelled->unit), spelled->ordinal });
        if (const auto result = recording.results[index]) {
            requested.try_emplace(std::pair { request_kind(object), *result },
                static_cast<std::uint32_t>(index));
        }
    }

    std::map<std::tuple<Reference::Kind, std::string, std::uint32_t, std::uint32_t,
                 std::uint32_t>,
        std::uint32_t>
        reference_index;
    const auto reference = [&](Reference value) {
        const auto [found, inserted] = reference_index.try_emplace(
            std::tuple { value.kind, value.text, value.index, value.ordinal, value.part },
            static_cast<std::uint32_t>(group.references.size()));
        if (inserted) {
            group.references.push_back(std::move(value));
        }
        return found->second;
    };
    // The containers its member storage made.
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> made_members;
    for (std::uint32_t storage { }; storage < recording.protected_storage.size(); ++storage) {
        const auto& containers = recording.protected_storage[storage].made;
        for (std::uint32_t member { }; member < containers.size(); ++member) {
            made_members.try_emplace(static_cast<std::uint32_t>(containers[member]),
                std::pair { storage, member });
        }
    }
    // The containers it made once by itself: each made again by a replay,
    // by its declaration or access type, owner, type and span.
    std::unordered_map<std::uint32_t, std::uint32_t> made_containers;
    for (std::uint32_t index { }; index < recording.made_containers.size(); ++index) {
        const auto& [record, container] = recording.made_containers[index];
        made_containers.try_emplace(static_cast<std::uint32_t>(container), index);
        const auto& info = design_.container_object_info_.at(container);
        const auto& span = info.declaration_span;
        const auto owner = record.owner == std::numeric_limits<std::uint32_t>::max()
            ? std::nullopt
            : std::optional { OccurrenceId::from_index(record.owner) };
        if (body_cache_made_name(record, owner) != info.name) {
            return refuse("made container name");
        }
        if (!span.expansion_stack.empty() || span.macro_origin != nullptr) {
            return refuse("made container span");
        }
        const auto spelled = spelling.spell(
            record.kind == HirMadeContainer::heap ? HirTable::type : HirTable::declaration,
            record.id);
        // An anchor is made in the replaying lowerer's occurrence, as the
        // lowering made it in this one's; its object's protected type.
        const bool anchor = record.kind == HirMadeContainer::protected_anchor;
        std::string type_name;
        if (anchor) {
            const auto object = design_.protected_object_first_anchored(container);
            if (owner != occurrence_ || !object) {
                return refuse("made container owner");
            }
            type_name = design_.vhdl_protected_object_info_[*object].type_name;
        }
        auto owner_text = owner && !anchor
            ? spell_occurrence(state, design_.occurrences_, spelling, *owner, unit_index)
            : std::optional { std::string { } };
        if (!spelled || !owner_text) {
            return refuse("made container without a spelling");
        }
        group.made_containers.push_back(CachedMadeContainer { record.kind,
            unit_index(spelled->unit), spelled->ordinal, record.part, std::move(*owner_text),
            std::move(type_name), info.type, span.source_name.str(),
            span.physical_source_name.str(),
            { span.begin.offset, span.begin.line, span.begin.column, span.end.offset,
                span.end.line, span.end.column } });
    }
    const char* refusal = nullptr;
    // An anchor's reference (spell_id for a container; set below).
    std::function<bool(std::uint32_t&)> spell_anchor;
    const auto spell_id = [&](const DesignIdKind kind, std::uint32_t& id) {
        switch (kind) {
        case DesignIdKind::signal:
        case DesignIdKind::container:
        case DesignIdKind::string_object: {
            if (kind == DesignIdKind::container) {
                if (const auto found = made_containers.find(id);
                    found != made_containers.end()) {
                    id = reference({ Reference::Kind::made_container, { }, found->second, 0U });
                    return true;
                }
                if (const auto found = made_members.find(id); found != made_members.end()) {
                    id = reference({ Reference::Kind::made_member, { },
                        found->second.first, 0U, found->second.second });
                    return true;
                }
            }
            if (const auto found = requested.find(std::pair { kind, id });
                found != requested.end()) {
                id = reference({ Reference::Kind::requested, { }, found->second, 0U });
                return true;
            }
            // An object another lowering made: the one object of its HIR
            // declaration.
            auto& objects = objects_of(kind);
            const auto declared = objects.declaration_of.find(id);
            const auto spelled = declared == objects.declaration_of.end()
                    || !objects.object(declared->second)
                ? std::nullopt
                : spelling.spell(HirTable::declaration, declared->second);
            // A container of a declaration in a role (a protected object,
            // a constant's initialized flag).
            if (!spelled && kind == DesignIdKind::container) {
                if (const auto role = container_role(state,
                        design_.declaration_containers_, design_.vhdl_support_storage_, id)) {
                    if (const auto declaration
                        = spelling.spell(HirTable::declaration, role->declaration)) {
                        id = reference({ role->source == 0U
                                    ? Reference::Kind::container_storage
                                    : Reference::Kind::container_support,
                            { }, unit_index(declaration->unit), declaration->ordinal,
                            role->role });
                        return true;
                    }
                }
                if (const auto member = container_member(
                        state, design_.vhdl_protected_object_info_, id)) {
                    if (const auto declaration
                        = spelling.spell(HirTable::declaration, member->first)) {
                        id = reference({ Reference::Kind::protected_member, { },
                            unit_index(declaration->unit), declaration->ordinal,
                            member->second });
                        return true;
                    }
                }
                // A heap's storage, by its owner, access type and part.
                if (const auto heap = heap_key_of(state, design_.vhdl_shared_heap_storage_, id)) {
                    const auto [owner, type, handles] = *heap;
                    const auto spelled_type = spelling.spell(HirTable::type, type);
                    const auto owner_text = owner == std::numeric_limits<std::uint32_t>::max()
                        ? std::optional { std::string { } }
                        : spell_occurrence(state, design_.occurrences_, spelling,
                              OccurrenceId::from_index(owner), unit_index);
                    if (spelled_type && owner_text) {
                        id = reference({ Reference::Kind::heap_storage, std::move(*owner_text),
                            unit_index(spelled_type->unit), spelled_type->ordinal,
                            handles ? 1U : 0U });
                        return true;
                    }
                }
                // A member of an object its anchor names (a process
                // variable's object, one nested in another's member).
                if (const auto member = anchored_member_of(
                        state, design_.vhdl_protected_object_info_, id)) {
                    const auto& object = design_.vhdl_protected_object_info_[member->first];
                    auto anchor = static_cast<std::uint32_t>(object.members.front().storage);
                    if (design_.protected_object_first_anchored(
                            static_cast<ContainerObjectId>(anchor))
                            == std::optional<std::uint32_t> { member->first }
                        && spell_anchor(anchor)) {
                        switch (group.references[anchor].kind) {
                        case Reference::Kind::container_declaration:
                        case Reference::Kind::container_storage:
                        case Reference::Kind::container_support:
                        case Reference::Kind::protected_member:
                        case Reference::Kind::anchored_member:
                            id = reference({ Reference::Kind::anchored_member, { },
                                anchor, 0U, member->second });
                            return true;
                        default:
                            // Named in the group: a request or its member
                            // storage, resolved only as the replay runs.
                            break;
                        }
                    }
                }
            }
            if (!spelled) {
                refusal = kind == DesignIdKind::signal
                    ? "signal without a declaration of its own"
                    : kind == DesignIdKind::container
                    ? "container without a declaration of its own"
                    : "string without a declaration of its own";
                return false;
            }
            id = reference({ kind == DesignIdKind::signal
                        ? Reference::Kind::signal_declaration
                        : kind == DesignIdKind::container
                        ? Reference::Kind::container_declaration
                        : Reference::Kind::string_declaration,
                { }, unit_index(spelled->unit), spelled->ordinal });
            return true;
        }
        case DesignIdKind::subprogram:
            if (id >= mark.first_program) {
                id = reference({ Reference::Kind::group_program, { },
                    static_cast<std::uint32_t>(id - mark.first_program), 0U });
                return true;
            }
            if (id >= state.program_keys.size() || state.program_keys[id].empty()) {
                refusal = "earlier program without a spelling";
                return false;
            }
            id = reference({ Reference::Kind::external_program,
                state.program_keys[id], 0U, 0U });
            return true;
        default:
            break;
        }
        const auto kind_of = hir_reference(kind);
        const auto raw = kind == DesignIdKind::hir_declaration_plus_one ? id - 1U : id;
        const auto spelled = spelling.spell(hir_table(kind_of), raw);
        if (!spelled) {
            refusal = "HIR id without a spelling";
            return false;
        }
        id = reference({ kind_of, { }, unit_index(spelled->unit), spelled->ordinal });
        // 0 stays "none" for an id stored plus one.
        if (kind == DesignIdKind::hir_declaration_plus_one) {
            ++id;
        }
        return true;
    };

    spell_anchor = [&](std::uint32_t& anchor) {
        return spell_id(DesignIdKind::container, anchor);
    };
    // Its member storage: the object and what each variable's storage is.
    for (const auto& storage : recording.protected_storage) {
        auto anchor = static_cast<std::uint32_t>(storage.anchor);
        if (!spell_id(DesignIdKind::container, anchor)) {
            return refuse(refusal != nullptr ? refusal : "member storage object");
        }
        CachedProtectedStorage cached { anchor, { } };
        cached.members.reserve(storage.members.size());
        for (const auto& member : storage.members) {
            const auto declaration
                = spelling.spell(HirTable::declaration, member.declaration.value());
            if (!declaration) {
                return refuse("member without a spelling");
            }
            cached.members.push_back(CachedProtectedMember {
                reference({ Reference::Kind::declaration, { },
                    unit_index(declaration->unit), declaration->ordinal }),
                member.nested_type, member.type, member.dimensions, member.signed_value,
                member.width });
        }
        group.protected_storage.push_back(std::move(cached));
    }

    group.programs.reserve(count);
    group.records.reserve(count);
    for (auto program = mark.first_program; program < design_.subprograms_.size();
        ++program) {
        group.programs.push_back(design_.subprograms_[program]);
        group.programs.back().name.clear();
        group.records.push_back(design_.subprogram_records_[program]);
    }
    if (!rewrite(group.programs, group.records, spell_id)) {
        return refuse(refusal != nullptr ? refusal : "operation");
    }
    // Its calls recorded for VPI.
    for (const auto& callee : recording.vpi_callees) {
        if (!callee.instance.empty()) {
            return refuse("call through an interface");
        }
        if (callee.dpi.valid() || !callee.declaration.valid()) {
            return refuse("DPI call");
        }
        const auto site_kind
            = callee.statement ? Reference::Kind::statement : Reference::Kind::expression;
        const auto site = spelling.spell(hir_table(site_kind), callee.id);
        const auto declaration
            = spelling.spell(HirTable::declaration, callee.declaration.value());
        if (!site || !declaration) {
            return refuse("call without a spelling");
        }
        group.vpi_callees.push_back(CachedVpiCallee { callee.statement,
            reference({ site_kind, { }, unit_index(site->unit), site->ordinal }),
            reference({ Reference::Kind::declaration, { },
                unit_index(declaration->unit), declaration->ordinal }) });
    }

    // Verify mode: the group resolved back here is what was lowered.
    if (semantic::lookup_verify_enabled()) {
        CachedBodyGroup lowered;
        CachedBodyGroup resolved;
        for (auto program = mark.first_program;
            program < design_.subprograms_.size(); ++program) {
            lowered.programs.push_back(design_.subprograms_[program]);
            lowered.programs.back().name.clear();
            lowered.records.push_back(design_.subprogram_records_[program]);
        }
        resolved.programs = group.programs;
        resolved.records = group.records;
        bool ok = true;
        std::function<bool(DesignIdKind, std::uint32_t&)> back_anchor;
        const auto back = [&](const DesignIdKind kind, std::uint32_t& id) {
            const auto& value = group.references[
                kind == DesignIdKind::hir_declaration_plus_one ? id - 1U : id];
            switch (value.kind) {
            case Reference::Kind::requested:
                id = *recording.results[value.index];
                return true;
            case Reference::Kind::heap_storage: {
                const auto unit_of = [&](const std::uint32_t at) {
                    return at < group.units.size() ? spelling.unit(group.units[at])
                                                   : std::nullopt;
                };
                std::uint32_t owner = std::numeric_limits<std::uint32_t>::max();
                if (!value.text.empty()) {
                    const auto occurrence = resolve_occurrence(
                        state, design_.occurrences_, spelling, value.text, unit_of);
                    if (!occurrence) {
                        ok = false;
                        return false;
                    }
                    owner = occurrence->value();
                }
                const auto unit = unit_of(value.index);
                const auto type = unit
                    ? spelling.find(HirTable::type, SpelledHirId { *unit, value.ordinal })
                    : std::nullopt;
                const auto found = type
                    ? design_.vhdl_shared_heap_storage_.find(
                          std::tuple { owner, *type, value.part != 0U })
                    : design_.vhdl_shared_heap_storage_.end();
                if (found == design_.vhdl_shared_heap_storage_.end()) {
                    ok = false;
                    return false;
                }
                id = static_cast<std::uint32_t>(found->second);
                return true;
            }
            case Reference::Kind::anchored_member: {
                auto anchor = value.index;
                if (!back_anchor(DesignIdKind::container, anchor)) {
                    return false;
                }
                const auto object = design_.protected_object_first_anchored(
                    static_cast<ContainerObjectId>(anchor));
                if (!object
                    || value.part >= design_.vhdl_protected_object_info_[*object].members.size()) {
                    ok = false;
                    return false;
                }
                id = static_cast<std::uint32_t>(
                    design_.vhdl_protected_object_info_[*object].members[value.part].storage);
                return true;
            }
            case Reference::Kind::group_program:
                id = static_cast<std::uint32_t>(mark.first_program + value.index);
                return true;
            case Reference::Kind::external_program:
                id = state.program_by_key.at(value.text);
                return true;
            case Reference::Kind::made_member:
                id = static_cast<std::uint32_t>(
                    recording.protected_storage.at(value.index).made.at(value.part));
                return true;
            case Reference::Kind::made_container:
                id = static_cast<std::uint32_t>(
                    recording.made_containers.at(value.index).container);
                return true;
            case Reference::Kind::container_storage:
            case Reference::Kind::container_support:
            case Reference::Kind::protected_member: {
                const auto unit = spelling.unit(group.units[value.index]);
                const auto declaration = unit
                    ? spelling.find(HirTable::declaration,
                          SpelledHirId { *unit, value.ordinal })
                    : std::nullopt;
                const auto object = !declaration ? std::nullopt
                    : value.kind == Reference::Kind::protected_member
                    ? protected_member_container(state,
                          design_.vhdl_protected_object_info_, *declaration, value.part)
                    : role_container(state, design_.declaration_containers_,
                          design_.vhdl_support_storage_,
                          value.kind == Reference::Kind::container_storage ? 0U : 1U,
                          *declaration, static_cast<std::uint8_t>(value.part));
                if (!object) {
                    ok = false;
                    return false;
                }
                id = *object;
                return true;
            }
            case Reference::Kind::signal_declaration:
            case Reference::Kind::container_declaration:
            case Reference::Kind::string_declaration: {
                const auto unit = spelling.unit(group.units[value.index]);
                const auto declaration = unit
                    ? spelling.find(HirTable::declaration,
                          SpelledHirId { *unit, value.ordinal })
                    : std::nullopt;
                const auto object = declaration
                    ? objects_of(object_kind(value.kind))
                          .object(*declaration)
                    : std::nullopt;
                if (!object) {
                    ok = false;
                    return false;
                }
                id = *object;
                return true;
            }
            default:
                break;
            }
            const auto unit = spelling.unit(group.units[value.index]);
            const auto found = unit ? spelling.find(hir_table(value.kind),
                                          SpelledHirId { *unit, value.ordinal })
                                    : std::nullopt;
            if (!found) {
                ok = false;
                return false;
            }
            id = kind == DesignIdKind::hir_declaration_plus_one ? *found + 1U : *found;
            return true;
        };
        back_anchor = [&](const DesignIdKind kind, std::uint32_t& id) {
            return back(kind, id);
        };
        auto callees_back = recording.vpi_callees.size() == group.vpi_callees.size();
        for (std::size_t index { }; callees_back && index < group.vpi_callees.size();
            ++index) {
            const auto& cached = group.vpi_callees[index];
            const auto& callee = recording.vpi_callees[index];
            auto site = cached.site;
            auto declaration = cached.declaration;
            callees_back = back(DesignIdKind::hir_expression, site)
                && back(DesignIdKind::hir_declaration, declaration)
                && cached.statement == callee.statement && site == callee.id
                && declaration == callee.declaration.value();
        }
        if (!rewrite(resolved.programs, resolved.records, back) || !ok
            || !callees_back || !store.same(lowered, resolved)) {
            semantic::lookup_mismatch("lowered-body cache group relocation");
        }
    }
    // The units it depends on: what its ids and keys spell, and their
    // dependencies in turn (REPLAN R8h).
    {
        const auto& edges = state.dependencies();
        std::vector<bool> reached(edges.size());
        std::vector<std::uint32_t> pending;
        const auto reach = [&](const std::uint32_t unit) {
            if (unit < reached.size() && !reached[unit]) {
                reached[unit] = true;
                pending.push_back(unit);
            }
        };
        for (const auto* const units : { &group.units, &key_units }) {
            for (const auto& key : *units) {
                if (const auto unit = spelling.unit(key)) {
                    reach(*unit);
                } else {
                    return refuse("unit without a spelling");
                }
            }
        }
        while (!pending.empty()) {
            const auto unit = pending.back();
            pending.pop_back();
            for (const auto to : edges[unit]) {
                reach(to);
            }
        }
        for (std::size_t unit { }; unit < reached.size(); ++unit) {
            if (reached[unit]) {
                group.validity_units.push_back(spelling.unit_keys()[unit]);
            }
        }
        std::ranges::sort(group.validity_units);
        group.validity_units.erase(
            std::ranges::unique(group.validity_units).begin(), group.validity_units.end());
    }
    store.count("filled");
    store.fill(std::move(group));
}

std::optional<runtime::simir::SubprogramId> Lowerer::body_cache_replay(
    const CallableKey& key)
{
    auto& state = *body_cache_state();
    auto& store = *state.store;
    const auto objects_of = [&](const DesignIdKind kind) -> auto& {
        return declaration_objects(state, design_.signal_info_,
            design_.container_object_info_, design_.string_object_info_, kind);
    };
    const KeyContainers containers = [&](const std::uint32_t container, KeyContainerSink& sink) {
        return body_cache_spell_container(state, container, sink);
    };
    const auto text = lookup_text(key, state, design_.signal_shape_ids_, containers);
    if (!text) {
        return std::nullopt;
    }
    std::vector<std::string> context_units;
    const auto context = body_cache_context(state, context_units);
    if (!context) {
        return std::nullopt;
    }
    auto group = store.find(*text + '\x1d' + *context);
    if (!group) {
        return std::nullopt;
    }
    const auto miss = [&](const std::string_view why) {
        store.count(std::string { "missed " } + std::string { why });
        return std::nullopt;
    };
    if (group->keys.empty() || group->keys.front().key != *text) {
        return miss("entry of another key");
    }
    // Each disable label its lowering asked about has the answer it had.
    for (const auto& label : group->disable_labels) {
        const auto* const labels
            = label.declared ? disable_declared_labels_ : disable_target_labels_;
        if ((labels != nullptr && labels->contains(label.label)) != label.found) {
            return miss("disable label changed");
        }
    }
    // The programs it holds besides its own are lowered here for the first
    // time, as when it was filled: a key this elaboration lowered before
    // makes a lowering find that program instead (audit F5).
    for (std::size_t index = 1U; index < group->keys.size(); ++index) {
        if (group->keys[index].program
            && state.program_by_key.contains(group->keys[index].key)) {
            return miss("program lowered before");
        }
    }
    // An entry that decodes but names what it does not hold is refused
    // before anything is made (audit F9).
    const auto in_range = [&](const DesignIdKind kind, std::uint32_t& id) {
        return kind == DesignIdKind::hir_declaration_plus_one
            ? id >= 1U && id - 1U < group->references.size()
            : id < group->references.size();
    };
    if (group->keys.empty() || !group->keys.front().program
        || !rewrite(group->programs, group->records, in_range)) {
        return miss("entry out of range");
    }
    for (const auto& entry : group->keys) {
        if (entry.program && *entry.program >= group->programs.size()) {
            return miss("entry out of range");
        }
    }
    for (const auto& value : group->references) {
        if ((value.kind == Reference::Kind::requested && value.index >= group->requests.size())
            || (value.kind == Reference::Kind::group_program
                && value.index >= group->programs.size())) {
            return miss("entry out of range");
        }
    }
    const auto& spelling = state.hir_spelling();
    std::vector<std::uint32_t> units;
    units.reserve(group->units.size());
    for (const auto& unit : group->units) {
        const auto local = spelling.unit(unit);
        if (!local) {
            return miss("unit");
        }
        units.push_back(*local);
    }
    // Everything it names, before it writes anything; what an earlier
    // request of its own makes (a package's occurrence, a constant's
    // support storage) is named again once its requests are made, as the
    // lowering made them in that order.
    std::vector<std::uint32_t> resolved(group->references.size());
    std::vector<bool> known(group->references.size());
    const auto resolve = [&](const std::size_t index) -> const char* {
        const auto& value = group->references[index];
        switch (value.kind) {
        case Reference::Kind::requested:
        case Reference::Kind::group_program:
        case Reference::Kind::made_member:
        case Reference::Kind::made_container:
            return nullptr;
        case Reference::Kind::heap_storage: {
            std::uint32_t owner = std::numeric_limits<std::uint32_t>::max();
            if (!value.text.empty()) {
                const auto occurrence = resolve_occurrence(state, design_.occurrences_,
                    spelling, value.text, [&](const std::uint32_t at) {
                        return at < units.size() ? std::optional { units[at] } : std::nullopt;
                    });
                if (!occurrence) {
                    return "heap owner";
                }
                owner = occurrence->value();
            }
            const auto type = value.index < units.size()
                ? spelling.find(HirTable::type, SpelledHirId { units[value.index], value.ordinal })
                : std::nullopt;
            const auto found = type
                ? design_.vhdl_shared_heap_storage_.find(
                      std::tuple { owner, *type, value.part != 0U })
                : design_.vhdl_shared_heap_storage_.end();
            if (found == design_.vhdl_shared_heap_storage_.end()) {
                return "heap storage";
            }
            resolved[index] = static_cast<std::uint32_t>(found->second);
            return nullptr;
        }
        case Reference::Kind::anchored_member: {
            // Its anchor is an earlier reference, resolved here.
            const auto object = value.index < index
                ? design_.protected_object_first_anchored(
                      static_cast<ContainerObjectId>(resolved[value.index]))
                : std::nullopt;
            if (!object || value.part == 0U
                || value.part >= design_.vhdl_protected_object_info_[*object].members.size()) {
                return "member of an anchored object";
            }
            resolved[index] = static_cast<std::uint32_t>(
                design_.vhdl_protected_object_info_[*object].members[value.part].storage);
            return nullptr;
        }
        case Reference::Kind::external_program: {
            const auto found = state.program_by_key.find(value.text);
            if (found == state.program_by_key.end()
                || found->second >= design_.subprograms_.size()
                || state.program_keys[found->second] != value.text) {
                return "earlier program";
            }
            resolved[index] = found->second;
            return nullptr;
        }
        default:
            break;
        }
        if (value.index >= units.size()) {
            return "unit index";
        }
        const auto declared_object = value.kind == Reference::Kind::container_storage
            || value.kind == Reference::Kind::container_support
            || value.kind == Reference::Kind::protected_member
            || value.kind == Reference::Kind::signal_declaration
            || value.kind == Reference::Kind::container_declaration
            || value.kind == Reference::Kind::string_declaration;
        const auto found = spelling.find(
            declared_object ? HirTable::declaration : hir_table(value.kind),
            SpelledHirId { units[value.index], value.ordinal });
        if (!found) {
            return "HIR id";
        }
        if (declared_object) {
            std::optional<std::uint32_t> object;
            switch (value.kind) {
            case Reference::Kind::protected_member:
                object = protected_member_container(
                    state, design_.vhdl_protected_object_info_, *found, value.part);
                break;
            case Reference::Kind::container_storage:
            case Reference::Kind::container_support:
                object = role_container(state, design_.declaration_containers_,
                    design_.vhdl_support_storage_,
                    value.kind == Reference::Kind::container_storage ? 0U : 1U, *found,
                    static_cast<std::uint8_t>(value.part));
                break;
            default:
                object = objects_of(object_kind(value.kind)).object(*found);
                break;
            }
            if (!object) {
                return (value.kind == Reference::Kind::protected_member
                        ? "protected member of a declaration"
                        : value.kind == Reference::Kind::container_storage
                        ? "storage of a declaration"
                        : value.kind == Reference::Kind::container_support
                        ? "support storage of a declaration"
                        : "object of a declaration");
            }
            resolved[index] = *object;
            return nullptr;
        }
        resolved[index] = *found;
        return nullptr;
    };
    const auto deferred_kind = [](const Reference::Kind kind) {
        switch (kind) {
        case Reference::Kind::requested:
        case Reference::Kind::group_program:
        case Reference::Kind::made_member:
        case Reference::Kind::made_container:
            return true;
        default:
            return false;
        }
    };
    const bool requests = !group->requests.empty();
    for (std::size_t index { }; index < group->references.size(); ++index) {
        if (deferred_kind(group->references[index].kind)) {
            continue;
        }
        // An anchored member after its anchor.
        const auto& value = group->references[index];
        if (value.kind == Reference::Kind::anchored_member
            && (value.index >= index || !known[value.index])) {
            if (!requests) {
                return miss("member of an anchored object");
            }
            continue;
        }
        if (const auto* why = resolve(index)) {
            if (!requests) {
                return miss(why);
            }
            continue;
        }
        known[index] = true;
    }
    for (const auto& callee : group->vpi_callees) {
        if (callee.site >= group->references.size()
            || callee.declaration >= group->references.size()
            || group->references[callee.declaration].kind != Reference::Kind::declaration
            || group->references[callee.site].kind
                != (callee.statement ? Reference::Kind::statement
                                     : Reference::Kind::expression)) {
            return miss("call reference");
        }
    }
    // Its member storage, as the lowering decided it: each object (named
    // before, by an earlier request or by earlier member storage) without
    // member storage yet, and each variable's declaration.
    if (!group->protected_storage.empty() && specialized_hir_unit_ == nullptr) {
        return miss("member storage outside a unit");
    }
    std::vector<std::vector<HirVhdlProtectedMemberSpec>> member_specs;
    member_specs.reserve(group->protected_storage.size());
    for (const auto& storage : group->protected_storage) {
        if (storage.anchor >= group->references.size()) {
            return miss("member storage object");
        }
        const auto& anchor = group->references[storage.anchor];
        switch (anchor.kind) {
        case Reference::Kind::requested:
        case Reference::Kind::made_member:
        case Reference::Kind::made_container:
            break;
        case Reference::Kind::container_declaration:
        case Reference::Kind::container_storage:
        case Reference::Kind::container_support:
        case Reference::Kind::protected_member:
        case Reference::Kind::anchored_member: {
            if (!known[storage.anchor]) {
                // Named once the requests before it are made.
                break;
            }
            const auto object = design_.protected_object_first_anchored(
                static_cast<ContainerObjectId>(resolved[storage.anchor]));
            if (!object
                || design_.vhdl_protected_object_info_[*object].members.size() != 1U) {
                return miss("member storage of an object");
            }
            break;
        }
        default:
            return miss("member storage object");
        }
        std::vector<HirVhdlProtectedMemberSpec> specs;
        specs.reserve(storage.members.size());
        for (const auto& member : storage.members) {
            if (member.declaration >= group->references.size()
                || group->references[member.declaration].kind
                    != Reference::Kind::declaration) {
                return miss("member declaration");
            }
            const auto id = semantic::DeclarationId::from_index(resolved[member.declaration]);
            const auto* declaration
                = specialized_hir_unit_->design().vhdl_hir.find_declaration(id);
            if (declaration == nullptr) {
                return miss("member declaration");
            }
            specs.push_back(HirVhdlProtectedMemberSpec { id, declaration->name,
                member.nested_type, member.type, member.dimensions, member.signed_value,
                member.width, hir_source_span(declaration->source) });
        }
        member_specs.push_back(std::move(specs));
    }
    // The containers it made once, as the lowering made them.
    struct MadeInput {
        HirMadeContainer made;
        std::optional<OccurrenceId> owner;
        std::string name;
        frontend::SourceSpan span;
    };
    std::vector<MadeInput> made_inputs;
    made_inputs.reserve(group->made_containers.size());
    for (const auto& made : group->made_containers) {
        const auto id = made.unit < units.size()
            ? spelling.find(made.kind == HirMadeContainer::heap ? HirTable::type
                                                                : HirTable::declaration,
                  SpelledHirId { units[made.unit], made.ordinal })
            : std::nullopt;
        if (!id) {
            return miss("made container id");
        }
        MadeInput input;
        input.made = HirMadeContainer { static_cast<HirMadeContainer::Kind>(made.kind), true,
            *id, made.part };
        if (made.kind == HirMadeContainer::protected_anchor && !occurrence_) {
            return miss("made container occurrence");
        }
        if (made.kind != HirMadeContainer::heap
            && !body_cache_made_name(input.made, std::nullopt)) {
            return miss("made container declaration");
        }
        input.span.source_name = made.source_name;
        input.span.physical_source_name = made.physical_source_name;
        input.span.begin = frontend::SourceLocation { made.locations[0], made.locations[1],
            made.locations[2] };
        input.span.end = frontend::SourceLocation { made.locations[3], made.locations[4],
            made.locations[5] };
        made_inputs.push_back(std::move(input));
    }
    std::vector<semantic::DeclarationId> declarations;
    declarations.reserve(group->requests.size());
    for (std::size_t index { }; index < group->requests.size(); ++index) {
        const auto& request = group->requests[index];
        if (request.object == 4U) {
            // Member storage after what names its object.
            if (request.ordinal >= group->protected_storage.size()) {
                return miss("member storage index");
            }
            const auto& anchor
                = group->references[group->protected_storage[request.ordinal].anchor];
            if ((anchor.kind == Reference::Kind::requested && anchor.index >= index)
                || (anchor.kind == Reference::Kind::made_member
                    && anchor.index >= request.ordinal)) {
                return miss("member storage order");
            }
            declarations.emplace_back();
            continue;
        }
        if (request.object == 5U) {
            if (request.ordinal >= made_inputs.size()) {
                return miss("made container index");
            }
            declarations.emplace_back();
            continue;
        }
        if (request.unit >= units.size()) {
            return miss("unit index");
        }
        const auto found = spelling.declaration(
            SpelledHirId { units[request.unit], request.ordinal });
        if (!found) {
            return miss("request declaration");
        }
        declarations.push_back(*found);
    }

    // Its package object requests and member storage, in order.
    std::vector<std::optional<std::uint32_t>> results;
    results.reserve(group->requests.size());
    std::vector<std::vector<ContainerObjectId>> made(group->protected_storage.size());
    std::vector<ContainerObjectId> made_objects(made_inputs.size());
    std::vector<bool> made_done(made_inputs.size());
    for (std::size_t index { }; index < group->requests.size(); ++index) {
        const auto declaration = declarations[index];
        std::optional<std::uint32_t> result;
        switch (group->requests[index].object) {
        case 5U: {
            // Found if another lowering made it first, as the lowering
            // would.
            const auto ordinal = group->requests[index].ordinal;
            auto& input = made_inputs[ordinal];
            const auto& type = group->made_containers[ordinal].type;
            // Its owner (a package's occurrence an earlier request made;
            // an anchor's, this lowerer's).
            if (input.made.kind == HirMadeContainer::protected_anchor) {
                input.owner = occurrence_;
                input.made.owner = occurrence_->value();
            } else if (!group->made_containers[ordinal].owner.empty()) {
                input.owner = resolve_occurrence(state, design_.occurrences_, spelling,
                    group->made_containers[ordinal].owner, [&](const std::uint32_t at) {
                        return at < units.size() ? std::optional { units[at] } : std::nullopt;
                    });
                if (!input.owner) {
                    return miss("made container owner");
                }
                input.made.owner = input.owner->value();
            }
            input.name = *body_cache_made_name(input.made, input.owner);
            const auto make = [&](auto& table, const auto& key) {
                if (const auto found = table.find(key); found != table.end()) {
                    return found->second;
                }
                const auto object = make_hir_design_container(
                    input.made, input.name, type, input.span, input.owner);
                table.emplace(key, object);
                return object;
            };
            if (input.made.kind == HirMadeContainer::protected_anchor) {
                const DeclarationStorageKey storage_key { *occurrence_,
                    semantic::DeclarationId::from_index(input.made.id),
                    StorageRole::protected_object };
                auto found = design_.declaration_containers_.find(storage_key);
                if (found == design_.declaration_containers_.end()) {
                    constexpr std::string_view suffix { ".@protected" };
                    found = design_.declaration_containers_
                                .emplace(storage_key,
                                    create_hir_vhdl_protected_anchor(
                                        input.name.substr(0U, input.name.size() - suffix.size()),
                                        group->made_containers[ordinal].type_name, input.span,
                                        occurrence_))
                                .first;
                    design_.vhdl_protected_object_info_.back().storage_key_name = true;
                }
                made_objects[ordinal] = found->second;
                made_done[ordinal] = true;
                results.emplace_back();
                continue;
            }
            made_done[ordinal] = true;
            made_objects[ordinal] = input.made.kind == HirMadeContainer::heap
                ? make(design_.vhdl_shared_heap_storage_,
                      std::tuple { input.made.owner, input.made.id, input.made.part != 0U })
                : make(design_.vhdl_support_storage_,
                      std::tuple { ~std::uint64_t { }, std::vector<std::uint64_t> { },
                          std::uint64_t { input.made.id },
                          static_cast<std::uint8_t>(input.made.part) });
            results.emplace_back();
            continue;
        }
        case 4U: {
            const auto storage = group->requests[index].ordinal;
            const auto& value = group->references[group->protected_storage[storage].anchor];
            std::optional<ContainerObjectId> anchor;
            const auto at = group->protected_storage[storage].anchor;
            if (!deferred_kind(value.kind) && !known[at]) {
                if (resolve(at) != nullptr) {
                    return miss("member storage object");
                }
                known[at] = true;
            }
            if (value.kind == Reference::Kind::requested) {
                if (const auto earlier = results[value.index]) {
                    anchor = static_cast<ContainerObjectId>(*earlier);
                }
            } else if (value.kind == Reference::Kind::made_member) {
                if (value.part < made[value.index].size()) {
                    anchor = made[value.index][value.part];
                }
            } else if (value.kind == Reference::Kind::made_container) {
                if (value.index < made_done.size() && made_done[value.index]) {
                    anchor = made_objects[value.index];
                }
            } else {
                anchor = static_cast<ContainerObjectId>(
                    resolved[group->protected_storage[storage].anchor]);
            }
            const auto object = anchor
                ? design_.protected_object_first_anchored(*anchor)
                : std::nullopt;
            if (!object
                || design_.vhdl_protected_object_info_[*object].members.size() != 1U) {
                // The requests before it are made: the lowering made this
                // object, with no member storage.
                return miss("member storage of a requested object");
            }
            made[storage] = make_hir_vhdl_protected_member_storage(
                *anchor, member_specs[storage]);
            results.emplace_back();
            continue;
        }
        case 0U:
            result = request_package_constant_signal(declaration);
            break;
        case 1U:
            result = request_package_container_object(declaration);
            break;
        case 2U:
            result = request_package_string_object(declaration);
            break;
        default:
            result = request_package_protected_object(declaration);
            break;
        }
        results.push_back(result);
    }
    // What its requests made, named now.
    for (std::size_t index { }; index < group->references.size(); ++index) {
        if (known[index] || deferred_kind(group->references[index].kind)) {
            continue;
        }
        if (const auto* why = resolve(index)) {
            return miss(why);
        }
        known[index] = true;
    }
    const auto first = design_.subprograms_.size();
    for (std::size_t index { }; index < group->references.size(); ++index) {
        const auto& value = group->references[index];
        if (value.kind == Reference::Kind::requested) {
            if (!results[value.index]) {
                // The requests are made and the body is lowered: a request
                // the recording lowering made returned an object.
                return miss("request without an object");
            }
            resolved[index] = *results[value.index];
        } else if (value.kind == Reference::Kind::group_program) {
            resolved[index] = static_cast<std::uint32_t>(first + value.index);
        } else if (value.kind == Reference::Kind::made_container) {
            if (value.index >= made_objects.size()) {
                return miss("made container");
            }
            resolved[index] = static_cast<std::uint32_t>(made_objects[value.index]);
        } else if (value.kind == Reference::Kind::made_member) {
            if (value.index >= made.size() || value.part >= made[value.index].size()) {
                return miss("made member");
            }
            resolved[index] = static_cast<std::uint32_t>(made[value.index][value.part]);
        }
    }

    // Its programs, in order: moved out of the decoded group, so the design
    // keeps the decoded allocations and no copy is made.
    auto programs = std::move(group->programs);
    auto records = std::move(group->records);
    const auto relocate = [&](const DesignIdKind kind, std::uint32_t& id) {
        if (kind == DesignIdKind::hir_declaration_plus_one) {
            id = resolved[id - 1U] + 1U;
            return true;
        }
        id = resolved[id];
        return true;
    };
    if (!rewrite(programs, records, relocate)) {
        return miss("operation");
    }
    for (std::size_t index { }; index < programs.size(); ++index) {
        const auto program = static_cast<runtime::simir::SubprogramId>(first + index);
        programs[index].name = "$subprogram_" + std::to_string(program);
        design_.subprograms_.push_back(std::move(programs[index]));
        design_.subprogram_records_.push_back(std::move(records[index]));
    }
    // The keys it entered.
    for (std::size_t index { }; index < group->keys.size(); ++index) {
        const auto& entry = group->keys[index];
        ElaboratedDesign::CachedSubprogramKey value;
        if (entry.program) {
            value.program
                = static_cast<runtime::simir::SubprogramId>(first + *entry.program);
            if (state.program_keys.size() <= *value.program) {
                state.program_keys.resize(*value.program + 1U);
            }
            state.program_keys[*value.program] = entry.key;
            state.program_by_key.insert_or_assign(entry.key, *value.program);
        }
        value.content_refused = entry.content_refused;
        value.slots_refused = entry.slots_refused;
        value.instance_refused = entry.instance_refused;
        if (index == 0U) {
            design_.subprogram_keys_.at(key) = value;
        } else {
            state.replayed_keys.insert_or_assign(entry.key, value);
        }
    }
    // Its calls recorded for VPI, for this instance.
    if (!hierarchy_.empty()) {
        for (const auto& callee : group->vpi_callees) {
            design_.record_vpi_callee(hierarchy_,
                VpiCalleeInfo { callee.statement, resolved[callee.site],
                    semantic::DeclarationId::from_index(resolved[callee.declaration]),
                    { }, { } });
        }
    }
    store.count("replayed");
    return design_.subprogram_keys_.at(key).program;
}

} // namespace fsim::elaboration
