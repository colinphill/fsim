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
        LoweredBodyCacheState& state, const std::vector<SignalShapeIds>& shapes)
    {
        const auto persisted
            = persisted_shared_key(key, state.hir_spelling(), shapes);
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

    [[nodiscard]] DesignIdKind object_kind(const Reference::Kind kind) noexcept
    {
        return kind == Reference::Kind::signal_declaration ? DesignIdKind::signal
            : kind == Reference::Kind::container_declaration
            ? DesignIdKind::container
            : DesignIdKind::string_object;
    }

} // namespace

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
    auto text = lookup_text(key, *state, design_.signal_shape_ids_);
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
    const auto text = lookup_text(key, *state, design_.signal_shape_ids_);
    if (!text) {
        return std::nullopt;
    }
    const auto found = state->replayed_keys.find(*text);
    if (found == state->replayed_keys.end()) {
        return std::nullopt;
    }
    return found->second;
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
    // Every other design write the lowering made is one a replay makes
    // again: those of its package object requests, its keys and shapes.
    if (design_writes_noted() - mark.writes
        != (hir_cached_design_writes_ - mark.cached_writes)
            + recording.replayable_writes) {
        return refuse("design write");
    }
    const auto& spelling = state.hir_spelling();
    CachedBodyGroup group;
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
    for (const auto* entered : nesting.log) {
        auto text = lookup_text(*entered, state, design_.signal_shape_ids_);
        if (!text) {
            return refuse("key without a spelling");
        }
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

    // Its package object requests, and the objects they returned.
    std::map<std::pair<DesignIdKind, std::uint32_t>, std::uint32_t> requested;
    for (std::size_t index { }; index < recording.requests.size(); ++index) {
        const auto [object, declaration] = recording.requests[index];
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

    std::map<std::tuple<Reference::Kind, std::string, std::uint32_t, std::uint32_t>,
        std::uint32_t>
        reference_index;
    const auto reference = [&](Reference value) {
        const auto [found, inserted] = reference_index.try_emplace(
            std::tuple { value.kind, value.text, value.index, value.ordinal },
            static_cast<std::uint32_t>(group.references.size()));
        if (inserted) {
            group.references.push_back(std::move(value));
        }
        return found->second;
    };
    const char* refusal = nullptr;
    const auto spell_id = [&](const DesignIdKind kind, std::uint32_t& id) {
        switch (kind) {
        case DesignIdKind::signal:
        case DesignIdKind::container:
        case DesignIdKind::string_object: {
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
        const auto back = [&](const DesignIdKind kind, std::uint32_t& id) {
            const auto& value = group.references[
                kind == DesignIdKind::hir_declaration_plus_one ? id - 1U : id];
            switch (value.kind) {
            case Reference::Kind::requested:
                id = *recording.results[value.index];
                return true;
            case Reference::Kind::group_program:
                id = static_cast<std::uint32_t>(mark.first_program + value.index);
                return true;
            case Reference::Kind::external_program:
                id = state.program_by_key.at(value.text);
                return true;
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
    const auto text = lookup_text(key, state, design_.signal_shape_ids_);
    if (!text) {
        return std::nullopt;
    }
    const auto group = store.find(*text);
    if (!group) {
        return std::nullopt;
    }
    const auto miss = [&](const std::string_view why) {
        store.count(std::string { "missed " } + std::string { why });
        return std::nullopt;
    };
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
    // Everything it names, before it writes anything.
    std::vector<std::uint32_t> resolved(group->references.size());
    for (std::size_t index { }; index < group->references.size(); ++index) {
        const auto& value = group->references[index];
        switch (value.kind) {
        case Reference::Kind::requested:
        case Reference::Kind::group_program:
            continue;
        case Reference::Kind::external_program: {
            const auto found = state.program_by_key.find(value.text);
            if (found == state.program_by_key.end()
                || found->second >= design_.subprograms_.size()
                || state.program_keys[found->second] != value.text) {
                return miss("earlier program");
            }
            resolved[index] = found->second;
            continue;
        }
        default:
            break;
        }
        if (value.index >= units.size()) {
            return miss("unit index");
        }
        const auto declared_object = value.kind == Reference::Kind::signal_declaration
            || value.kind == Reference::Kind::container_declaration
            || value.kind == Reference::Kind::string_declaration;
        const auto found = spelling.find(
            declared_object ? HirTable::declaration : hir_table(value.kind),
            SpelledHirId { units[value.index], value.ordinal });
        if (!found) {
            return miss("HIR id");
        }
        if (declared_object) {
            const auto object
                = objects_of(object_kind(value.kind))
                      .object(*found);
            if (!object) {
                return miss("object of a declaration");
            }
            resolved[index] = *object;
            continue;
        }
        resolved[index] = *found;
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
    std::vector<semantic::DeclarationId> declarations;
    declarations.reserve(group->requests.size());
    for (const auto& request : group->requests) {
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

    // Its package object requests, in order.
    std::vector<std::optional<std::uint32_t>> results;
    results.reserve(group->requests.size());
    for (std::size_t index { }; index < group->requests.size(); ++index) {
        const auto declaration = declarations[index];
        std::optional<std::uint32_t> result;
        switch (group->requests[index].object) {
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
        }
    }

    // Its programs, in order.
    auto programs = group->programs;
    auto records = group->records;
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
