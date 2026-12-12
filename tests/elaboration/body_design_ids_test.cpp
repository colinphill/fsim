// SPDX-License-Identifier: Apache-2.0
// The design ids a lowered body holds (REPLAN R8a, src/elaboration/
// body_design_ids.hpp): typed operands at any depth and the listed
// plain-integer ids are visited and relocated; body slots are not; an
// operation whose ids cannot be relocated refuses. HIR ids spelled by unit
// (REPLAN R8b, src/elaboration/hir_id_spelling.hpp) find the same
// declaration in a link that orders the units otherwise, and a key two
// units share spells nothing. A shared-program key spelled for another link
// (REPLAN R8c, persisted_callable_key.hpp) is the same in both links, and a
// key naming an object of one design has no spelling.

#include "../../src/elaboration/body_design_ids.hpp"
#include "../../src/elaboration/hir_id_spelling.hpp"
#include "../../src/elaboration/persisted_callable_key.hpp"

#include <cassert>
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace s = fsim::runtime::simir;
using fsim::elaboration::body_ids::DesignIdKind;
using fsim::elaboration::body_ids::visit_operation_design_ids;

struct Seen {
    DesignIdKind kind;
    std::uint32_t id;
    friend bool operator==(const Seen&, const Seen&) = default;
};

// Relocates every id by +100 and records what it saw.
std::pair<bool, std::vector<Seen>> relocate(s::Operation& operation)
{
    std::vector<Seen> seen;
    const bool ok = visit_operation_design_ids(
        operation, [&](const DesignIdKind kind, std::uint32_t& id) {
            seen.push_back({ kind, id });
            id += 100U;
            return true;
        });
    return { ok, std::move(seen) };
}

void signal_operands()
{
    s::ReadSignal read;
    read.signal = s::SignalRef::direct(5U);
    read.clock = s::SignalRef::direct(6U);
    s::Operation operation { read };
    const auto [ok, seen] = relocate(operation);
    assert(ok);
    assert((seen == std::vector<Seen> { { DesignIdKind::signal, 5U },
        { DesignIdKind::signal, 6U } }));
    const auto& relocated = s::operation_get<s::ReadSignal>(operation);
    assert(relocated.signal == s::SignalRef::direct(105U));
    assert(relocated.clock && *relocated.clock == s::SignalRef::direct(106U));
    assert(!relocated.gate);
}

void slots_are_not_design_ids()
{
    s::WriteBlocking write;
    write.signal = s::SignalRef::slot(s::SignalSlot { 2U });
    s::Operation operation { write };
    const auto [ok, seen] = relocate(operation);
    assert(ok && seen.empty());
    assert(s::operation_get<s::WriteBlocking>(operation).signal
        == s::SignalRef::slot(s::SignalSlot { 2U }));

    s::Operation wait { s::WaitOn { std::vector<s::SignalRef> {
        s::SignalRef::direct(1U), s::SignalRef::slot(s::SignalSlot { 3U }) } } };
    const auto [wait_ok, wait_seen] = relocate(wait);
    assert(wait_ok);
    assert((wait_seen == std::vector<Seen> { { DesignIdKind::signal, 1U } }));
    const auto& signals = s::operation_get<s::WaitOn>(wait).signals;
    assert(signals.size() == 2U);
    assert(signals[0] == s::SignalRef::direct(101U));
    assert(signals[1] == s::SignalRef::slot(s::SignalSlot { 3U }));
}

void invocation()
{
    s::InvokeSubprogram invoke;
    invoke.callee = 7U;
    invoke.signals.push_back(s::SignalRef::direct(3U));
    invoke.signals.push_back(s::SignalRef::slot(s::SignalSlot { 0U }));
    invoke.containers.push_back(s::ContainerRef::direct(4U));
    s::Operation operation { invoke };
    const auto [ok, seen] = relocate(operation);
    assert(ok);
    assert((seen == std::vector<Seen> { { DesignIdKind::signal, 3U },
        { DesignIdKind::container, 4U }, { DesignIdKind::subprogram, 7U } }));
    const auto& relocated = s::operation_get<s::InvokeSubprogram>(operation);
    assert(relocated.callee == 107U);
    assert(relocated.signals[0] == s::SignalRef::direct(103U));
    assert(relocated.signals[1] == s::SignalRef::slot(s::SignalSlot { 0U }));
    assert(relocated.containers[0] == s::ContainerRef::direct(104U));
}

void plain_ids()
{
    s::ReadStringObject read;
    read.object = 9U;
    s::Operation operation { read };
    const auto [ok, seen] = relocate(operation);
    assert(ok);
    assert((seen == std::vector<Seen> { { DesignIdKind::string_object, 9U } }));
    assert(s::operation_get<s::ReadStringObject>(operation).object == 109U);

    s::DebugPoint none;
    s::Operation no_callee { none };
    const auto [none_ok, none_seen] = relocate(no_callee);
    assert(none_ok && none_seen.empty());

    s::DebugPoint call;
    call.callee_declaration = 12U;
    s::Operation with_callee { call };
    const auto [call_ok, call_seen] = relocate(with_callee);
    assert(call_ok);
    assert((call_seen
        == std::vector<Seen> { { DesignIdKind::hir_declaration_plus_one, 12U } }));
}

void data_only_and_refusals()
{
    s::Operation constant { s::LoadConstant { } };
    const auto [ok, seen] = relocate(constant);
    assert(ok && seen.empty());

    s::Operation coverage { s::CodeCoverageHit { } };
    assert(!relocate(coverage).first);

    s::ReadSignal read;
    read.signal = s::SignalRef::direct(5U);
    s::Operation refused { read };
    assert(!visit_operation_design_ids(
        refused, [](DesignIdKind, std::uint32_t&) { return false; }));
}

// Two packages, linked in either order: declarations interleaved.
fsim::semantic::Model linked(const bool b_first, const bool duplicate = false)
{
    using namespace fsim::semantic;
    Model model;
    const auto source = model.intern_source_file("/p/pkgs.vhd", "0123456789abcdef");
    const auto span = model.intern_source_span(source, "pkgs.vhd", { 1, 1, 1 }, { 2, 1, 2 });
    const auto origin = model.add_origin(OriginKind::parsed, span, std::nullopt, "pkgs");
    const auto add = [&](const char* name) {
        return model.add_unit(Language::vhdl, UnitKind::vhdl_package, "work", name, { },
            span, origin);
    };
    const auto first = add(b_first ? "b" : "a");
    const auto second = add(b_first ? "a" : "b");
    if (duplicate) {
        (void)add("a");
    }
    const auto scope = [&](const UnitId unit) { return model.units()[unit.value()].scope; };
    for (const char* row : { "0", "1" }) {
        for (const auto unit : { first, second }) {
            (void)model.add_declaration(scope(unit), DeclarationKind::constant,
                model.units()[unit.value()].name + row, span, origin);
        }
    }
    return model;
}

void unit_relative_spelling()
{
    using fsim::semantic::DeclarationId;
    const auto a_first = linked(false);
    const auto b_first = linked(true);
    const fsim::elaboration::HirIdSpelling from { a_first };
    const fsim::elaboration::HirIdSpelling to { b_first };
    // Every declaration of one link names the declaration of the same name
    // in the other, through its unit's key.
    for (std::uint32_t id { }; id < a_first.declarations().size(); ++id) {
        const auto spelled = from.spell(DeclarationId::from_index(id));
        assert(spelled);
        const auto unit = to.unit(from.unit_keys()[spelled->unit]);
        assert(unit);
        const auto found = to.declaration({ *unit, spelled->ordinal });
        assert(found);
        assert(b_first.declarations()[found->value()].name
            == a_first.declarations()[id].name);
        assert(found->value() != id || id == 0U || id == 3U);
    }
    assert(!to.declaration({ 0U, 2U }));
    assert(!to.unit("no such unit"));

    // A key two units share names neither.
    const auto duplicated = linked(false, true);
    const fsim::elaboration::HirIdSpelling ambiguous { duplicated };
    assert(!ambiguous.unit(ambiguous.unit_keys()[0]));
    assert(ambiguous.unit(ambiguous.unit_keys()[1]));
    assert(!ambiguous.spell(DeclarationId::from_index(0U)));
    assert(ambiguous.spell(DeclarationId::from_index(1U)));
}

// The id of the declaration named `name` in a link.
std::uint64_t declaration_named(const fsim::semantic::Model& model, const std::string& name)
{
    for (const auto& declaration : model.declarations()) {
        if (declaration.name == name) {
            return declaration.id.value();
        }
    }
    assert(false);
    return 0U;
}

void persisted_keys()
{
    using fsim::elaboration::CallableKey;
    using Part = CallableKey::Part;
    const auto a_first = linked(false);
    const auto b_first = linked(true);
    // One program's key in a link: a function body of width 8 reading
    // package instance b0, a signal formal of a shape whose resolution
    // function is b1.
    const auto key_in = [](const fsim::semantic::Model& model, const char* body) {
        CallableKey key;
        key.add(Part::package_body);
        key.add(Part::callable, (declaration_named(model, body) << 32U) | 8U);
        key.add(Part::package_instance, declaration_named(model, "b0"));
        key.add(Part::signal_formal, 0U, 0U);
        key.add(Part::language, 1);
        return key;
    };
    const auto shapes_in = [](const fsim::semantic::Model& model) {
        return std::vector<fsim::elaboration::SignalShapeIds> { { { 5,
            static_cast<std::int64_t>(declaration_named(model, "b1")), 7 },
            { }, { 1U }, false } };
    };
    const fsim::elaboration::HirIdSpelling from { a_first };
    const fsim::elaboration::HirIdSpelling to { b_first };
    const auto from_shapes = shapes_in(a_first);
    const auto to_shapes = shapes_in(b_first);
    const auto spelled = fsim::elaboration::persisted_shared_key(
        key_in(a_first, "a1"), from, from_shapes);
    const auto again = fsim::elaboration::persisted_shared_key(
        key_in(b_first, "a1"), to, to_shapes);
    assert(spelled && again && *spelled == *again);
    assert(spelled->units.size() == 2U);
    const auto other = fsim::elaboration::persisted_shared_key(
        key_in(b_first, "a0"), to, to_shapes);
    assert(other && other->bytes != spelled->bytes);

    // A shape naming a signal, an occurrence, a protected member by object.
    auto signal_shapes = to_shapes;
    signal_shapes[0].names_signal = true;
    assert(!fsim::elaboration::persisted_shared_key(key_in(b_first, "a1"), to, signal_shapes));
    auto occurrence = key_in(b_first, "a1");
    occurrence.add(Part::occurrence, 3U);
    assert(!fsim::elaboration::persisted_shared_key(occurrence, to, to_shapes));
    auto member = key_in(b_first, "a1");
    member.add(Part::protected_member, declaration_named(b_first, "a0"));
    assert(!fsim::elaboration::persisted_shared_key(member, to, to_shapes));
    // An object's member storage by what spells the container (REPLAN R8):
    // the same object in two links spells one key, another object another,
    // and a container without a spelling none.
    const auto member_key = [&](const fsim::semantic::Model& model, const std::uint64_t storage) {
        auto value = key_in(model, "a1");
        value.add(Part::protected_member, storage);
        return value;
    };
    const auto containers_of = [](const fsim::elaboration::HirIdSpelling& spelling,
                                   const fsim::semantic::Model& model) {
        return fsim::elaboration::KeyContainers {
            [&spelling, &model](const std::uint32_t container,
                fsim::elaboration::KeyContainerSink& sink) {
                // Container 40 + n is the storage of declaration "a<n>".
                if (container < 40U || container > 41U) {
                    return false;
                }
                const auto declaration = declaration_named(
                    model, "a" + std::to_string(container - 40U));
                const auto spelled = spelling.spell(
                    fsim::semantic::DeclarationId::from_index(static_cast<std::uint32_t>(declaration)));
                if (!spelled) {
                    return false;
                }
                sink.word(2U);
                sink.spelled(*spelled);
                return true;
            } };
    };
    const auto from_containers = containers_of(from, a_first);
    const auto to_containers = containers_of(to, b_first);
    const auto object_from = fsim::elaboration::persisted_shared_key(
        member_key(a_first, 40U), from, from_shapes, nullptr, nullptr, &from_containers);
    const auto object_to = fsim::elaboration::persisted_shared_key(
        member_key(b_first, 40U), to, to_shapes, nullptr, nullptr, &to_containers);
    assert(object_from && object_to && *object_from == *object_to);
    const auto object_other = fsim::elaboration::persisted_shared_key(
        member_key(b_first, 41U), to, to_shapes, nullptr, nullptr, &to_containers);
    assert(object_other && object_other->bytes != object_to->bytes);
    assert(!fsim::elaboration::persisted_shared_key(
        member_key(b_first, 7U), to, to_shapes, nullptr, nullptr, &to_containers));
    // With container slots (the marker part) a member is its declaration.
    member.add(Part::protected_member);
    assert(fsim::elaboration::persisted_shared_key(member, to, to_shapes));
}

// A SystemVerilog module body shared by an overlay class: the class is
// spelled by its overlay (unit, scope, actuals), not its design-local index.
void overlay_keys()
{
    using fsim::elaboration::CallableKey;
    using Part = CallableKey::Part;
    const auto a_first = linked(false);
    const auto b_first = linked(true);
    const auto unit_named = [](const fsim::semantic::Model& model, const char* name) {
        for (const auto& unit : model.units()) {
            if (unit.name == name) {
                return unit;
            }
        }
        assert(false);
        return model.units().front();
    };
    const auto overlay_in = [&](const fsim::semantic::Model& model, const char* value) {
        const auto& unit = unit_named(model, "a");
        fsim::semantic::SpecializedHirOverlay overlay;
        overlay.unit = unit.id;
        overlay.scope = unit.scope;
        fsim::semantic::SpecializedHirActualIdentity actual;
        actual.declaration = fsim::semantic::DeclarationId::from_index(
            static_cast<std::uint32_t>(declaration_named(model, "a0")));
        actual.identity = value;
        overlay.actual_identities.push_back(std::move(actual));
        return overlay;
    };
    const auto key_in = [](const fsim::semantic::Model& model, const std::uint64_t overlay_class) {
        CallableKey key;
        key.add(Part::module_specialization_body, overlay_class);
        key.add(Part::callable, (declaration_named(model, "a1") << 32U) | 8U);
        return key;
    };
    const fsim::elaboration::HirIdSpelling from { a_first };
    const fsim::elaboration::HirIdSpelling to { b_first };
    const fsim::elaboration::KeyOverlays from_overlays { { 7U, overlay_in(a_first, "32'd5") } };
    const fsim::elaboration::KeyOverlays to_overlays { { 2U, overlay_in(b_first, "32'd5") },
        { 3U, overlay_in(b_first, "32'd6") } };
    // The same overlay under another class index in another link.
    const auto spelled = fsim::elaboration::persisted_shared_key(
        key_in(a_first, 7U), from, { }, nullptr, &from_overlays);
    const auto again = fsim::elaboration::persisted_shared_key(
        key_in(b_first, 2U), to, { }, nullptr, &to_overlays);
    assert(spelled && again && *spelled == *again);
    // Another actual value, another key.
    const auto other = fsim::elaboration::persisted_shared_key(
        key_in(b_first, 3U), to, { }, nullptr, &to_overlays);
    assert(other && other->bytes != spelled->bytes);
    // A class the lowering did not note, or no overlays at all.
    std::string refusal;
    assert(!fsim::elaboration::persisted_shared_key(
        key_in(b_first, 4U), to, { }, &refusal, &to_overlays));
    assert(refusal == "overlay class not met");
    assert(!fsim::elaboration::persisted_shared_key(key_in(b_first, 2U), to, { }));
    // Hierarchy-local constants (a generate variable) are spelled: the same
    // value in both links spells the same key, another value another.
    auto local_from = from_overlays;
    local_from.at(7U).hierarchy_identities.push_back({ "i", "32'd1" });
    auto local = to_overlays;
    local.at(2U).hierarchy_identities.push_back({ "i", "32'd1" });
    const auto local_spelled = fsim::elaboration::persisted_shared_key(
        key_in(a_first, 7U), from, { }, nullptr, &local_from);
    const auto local_again = fsim::elaboration::persisted_shared_key(
        key_in(b_first, 2U), to, { }, nullptr, &local);
    assert(local_spelled && local_again && *local_spelled == *local_again);
    assert(local_spelled->bytes != spelled->bytes);
    local.at(2U).hierarchy_identities[0].identity = "32'd2";
    const auto local_other = fsim::elaboration::persisted_shared_key(
        key_in(b_first, 2U), to, { }, nullptr, &local);
    assert(local_other && local_other->bytes != local_again->bytes);
    // Type actuals are not spelled.
    auto typed = to_overlays;
    typed.at(2U).actual_identities[0].systemverilog_type.emplace();
    assert(!fsim::elaboration::persisted_shared_key(
        key_in(b_first, 2U), to, { }, &refusal, &typed));
    assert(refusal == "overlay with a type actual");
}

// A whole program's ids: its operations, debug frame tables, drivers and
// reads, and its record's (REPLAN R8d).
void whole_program()
{
    namespace s = fsim::runtime::simir;
    using fsim::elaboration::body_ids::DesignIdKind;
    s::Process program;
    s::InvokeSubprogram invoke;
    invoke.callee = 4U;
    program.operations.push_back(invoke);
    program.static_sensitivity.push_back(s::Sensitivity { 11U });
    program.driver_regions.push_back(s::Process::DriverRegion { 12U, 0U, 1U });
    program.call_frames.sites.push_back(s::CallSiteFrame { true, 21U, 0U, 1U });
    program.call_frames.sites.push_back(s::CallSiteFrame { false, 22U, 0U, 1U });
    program.call_frames.locals.push_back(s::FrameLocalBinding { 1U, 23U });
    s::DebugLocal local;
    local.frame.callable_declaration = 24U;
    program.debug_locals.push_back(local);
    s::DebugStaticLocal fixed;
    fixed.string = 13U;
    program.debug_static_locals.push_back(fixed);
    std::vector<std::pair<DesignIdKind, std::uint32_t>> seen;
    const auto collect = [&](const DesignIdKind kind, std::uint32_t& id) {
        seen.emplace_back(kind, id);
        id += 100U;
        return true;
    };
    assert(fsim::elaboration::body_ids::visit_process_design_ids(program, collect));
    const auto has = [&](const DesignIdKind kind, const std::uint32_t id) {
        return std::ranges::find(seen, std::pair { kind, id }) != seen.end();
    };
    assert(has(DesignIdKind::subprogram, 4U));
    assert(has(DesignIdKind::signal, 11U) && has(DesignIdKind::signal, 12U));
    assert(has(DesignIdKind::hir_expression, 21U));
    assert(has(DesignIdKind::hir_statement, 22U));
    assert(has(DesignIdKind::hir_declaration, 23U));
    assert(has(DesignIdKind::hir_declaration_plus_one, 24U));
    assert(has(DesignIdKind::string_object, 13U));
    assert(program.driver_regions[0].signal == 112U);
    assert(program.call_frames.sites[0].site == 121U);
    // A switch is no shared program.
    s::Process sw;
    sw.switch_source = 1U;
    assert(!fsim::elaboration::body_ids::visit_process_design_ids(sw, collect));

    fsim::elaboration::ElaboratedDesign::CachedSubprogramRecord record;
    record.reads.push_back(s::Sensitivity { 31U });
    record.slot_reads.emplace_back(0U, s::Sensitivity { 32U });
    record.container_slots.push_back({ });
    record.container_slots.back().representative = 33U;
    seen.clear();
    assert(fsim::elaboration::body_ids::visit_record_design_ids(record, collect));
    assert(has(DesignIdKind::signal, 31U) && has(DesignIdKind::signal, 32U));
    assert(has(DesignIdKind::container, 33U));
}

} // namespace

int main()
{
    signal_operands();
    slots_are_not_design_ids();
    invocation();
    plain_ids();
    data_only_and_refusals();
    unit_relative_spelling();
    persisted_keys();
    overlay_keys();
    whole_program();
    return 0;
}
