// SPDX-License-Identifier: Apache-2.0
//
// Shared subprogram programs (gate BF P1). A subprogram body that every
// process calling it with the same frame key would lower alike is lowered
// once, as a program of the design with registers of its own, which each
// calling process invokes (InvokeSubprogram) instead of holding a copy of
// the body. The caller remains the process: its drivers, its reports and
// its identity (IEEE 1076-2008 4.2.2.2, 14.6; IEEE 1800-2023 13.5).
#include "lowerer_driver_regions.hpp"
#include "lowerer_internal.hpp"
#include "specialization_cache.hpp"
#include "systemverilog_template_bindings.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/support/rare_vector.hpp"
#include "fsim/support/stack_growth.hpp"

#include <boost/pfr.hpp>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <string_view>
#include <typeinfo>
#include <unordered_set>

namespace fsim::elaboration {

namespace {

// FSIM_VHDL_ARCHITECTURE_PROGRAMS: entity and architecture callables that
// name their unit's objects become programs per instance (owner D1).
[[nodiscard]] bool vhdl_architecture_programs()
{
    static const bool enabled = [] {
        const char* text = std::getenv("FSIM_VHDL_ARCHITECTURE_PROGRAMS");
        return text != nullptr && std::string_view { text } != "0";
    }();
    return enabled;
}

} // namespace


namespace {

using runtime::simir::InvokeSubprogram;
using runtime::simir::ReturnSubprogram;
using runtime::simir::SubprogramCopy;
using runtime::simir::SubprogramId;
using runtime::simir::SubprogramRegisterKind;

} // namespace

// Shareable bodies lower as subprogram programs (REPLAN C1: the one mode
// since FSIM_SHARED_SUBPROGRAMS was deleted).
bool shared_subprograms_enabled() noexcept
{
    return true;
}

namespace {

void trace_shared(const std::string& message)
{
    if (support::trace_enabled(support::TraceChannel::hir_frames)) {
        support::trace(support::TraceChannel::hir_frames,
            "shared-subprogram " + message);
    }
}

template <typename T>
struct UnitScanVector : std::false_type { };
template <typename T, typename Allocator>
struct UnitScanVector<std::vector<T, Allocator>> : std::true_type { };
template <typename T>
struct UnitScanOptional : std::false_type { };
template <typename T>
struct UnitScanOptional<std::optional<T>> : std::true_type { };
template <typename T>
struct UnitScanOptional<support::RareOptional<T>> : std::true_type { };
template <typename T>
struct UnitScanPair : std::false_type { };
template <typename A, typename B>
struct UnitScanPair<std::pair<A, B>> : std::true_type { };
template <typename T>
struct UnitScanShared : std::false_type { };
template <typename T>
struct UnitScanShared<std::shared_ptr<T>> : std::true_type { };

// Whether a VHDL subprogram declared in an entity or architecture names a
// declaration of an entity or architecture (a generic, port, signal,
// constant, type, another of its subprograms...) outside its own
// declarative region (REPLAN R5 S5). Every field of every record its
// declaration and body reach is followed (boost::pfr); only its own
// declarations (formals, locals, nested subprograms) are entered.
class VhdlUnitObjectScan {
public:
    VhdlUnitObjectScan(const semantic::SpecializedHirUnit& unit,
        const semantic::ScopeId own)
        : unit_ { unit }
        , semantics_ { unit.design().semantics }
        , own_ { own }
    {
    }

    // The callable's declaration (and its body when the declaration is a
    // specification it completes).
    [[nodiscard]] bool names_unit_object(const semantic::DeclarationId callable)
    {
        enter(callable);
        if (const auto record = unit_.find_declaration(callable);
            record && record->vhdl != nullptr && record->vhdl->completion) {
            enter(*record->vhdl->completion);
        }
        return found_;
    }

private:
    [[nodiscard]] bool own(const semantic::ScopeId scope) const
    {
        return scope.valid() && semantic::scope_within(semantics_, scope, own_);
    }

    [[nodiscard]] bool unit_scope(const semantic::ScopeId scope) const
    {
        const auto& scopes = semantics_.scopes();
        if (!scope.valid() || scope.value() >= scopes.size()) {
            return true;
        }
        const auto unit = scopes[scope.value()].unit;
        if (!unit.valid() || unit.value() >= semantics_.units().size()) {
            return true;
        }
        const auto kind = semantics_.units()[unit.value()].kind;
        return kind == semantic::UnitKind::vhdl_entity
            || kind == semantic::UnitKind::vhdl_architecture;
    }

    void enter(const semantic::DeclarationId id)
    {
        if (found_ || !id.valid() || !declarations_.insert(id.value()).second) {
            return;
        }
        const auto record = unit_.find_declaration(id);
        if (!record || record->vhdl == nullptr) {
            found_ = true;
            return;
        }
        support::with_stack([&] {
            boost::pfr::for_each_field(*record->vhdl,
                [&](const auto& field) { visit(field); });
        });
    }

    void declaration(const semantic::DeclarationId id)
    {
        if (found_ || !id.valid() || declarations_.contains(id.value())) {
            return;
        }
        const auto record = unit_.find_declaration(id);
        if (!record || record->vhdl == nullptr) {
            return;
        }
        if (own(record->vhdl->scope)) {
            enter(id);
        } else if (unit_scope(record->vhdl->scope)) {
            found_ = true;
        }
    }

    void type(const semantic::TypeId id)
    {
        if (found_ || !id.valid() || !types_.insert(id.value()).second) {
            return;
        }
        const auto record = unit_.find_type(id);
        if (!record || record->vhdl == nullptr) {
            return;
        }
        if (record->vhdl->declaration.valid()) {
            declaration(record->vhdl->declaration);
        }
        if (const auto declared
            = unit_.find_declaration(record->vhdl->declaration);
            declared && declared->vhdl != nullptr
            && own(declared->vhdl->scope)) {
            support::with_stack([&] {
                boost::pfr::for_each_field(*record->vhdl,
                    [&](const auto& field) { visit(field); });
            });
        }
    }

    void expression(const semantic::ExpressionId id)
    {
        if (found_ || !id.valid() || !expressions_.insert(id.value()).second) {
            return;
        }
        const auto record = unit_.find_expression(id);
        if (!record || record->vhdl == nullptr) {
            return;
        }
        support::with_stack([&] {
            boost::pfr::for_each_field(*record->vhdl,
                [&](const auto& field) { visit(field); });
        });
    }

    void statement(const semantic::StatementId id)
    {
        if (found_ || !id.valid() || !statements_.insert(id.value()).second) {
            return;
        }
        const auto record = unit_.find_statement(id);
        if (!record || record->vhdl == nullptr) {
            return;
        }
        support::with_stack([&] {
            boost::pfr::for_each_field(*record->vhdl,
                [&](const auto& field) { visit(field); });
        });
    }

    template <typename Value>
    void visit(const Value& value)
    {
        using Type = std::remove_cvref_t<Value>;
        if (found_) {
            return;
        }
        if constexpr (std::is_same_v<Type, semantic::ExpressionId>) {
            expression(value);
        } else if constexpr (std::is_same_v<Type, semantic::StatementId>) {
            statement(value);
        } else if constexpr (std::is_same_v<Type, semantic::DeclarationId>) {
            declaration(value);
        } else if constexpr (std::is_same_v<Type, semantic::TypeId>) {
            type(value);
        } else if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
            || std::is_same_v<Type, std::string>) {
        } else if constexpr (UnitScanVector<Type>::value) {
            for (const auto& item : value) {
                visit(item);
            }
        } else if constexpr (UnitScanOptional<Type>::value
            || UnitScanShared<Type>::value) {
            if (value) {
                visit(*value);
            }
        } else if constexpr (UnitScanPair<Type>::value) {
            visit(value.first);
            visit(value.second);
        } else if constexpr (std::is_aggregate_v<Type>
            && !std::is_array_v<Type>) {
            boost::pfr::for_each_field(value,
                [&](const auto& field) { visit(field); });
        }
    }

    const semantic::SpecializedHirUnit& unit_;
    const semantic::Model& semantics_;
    semantic::ScopeId own_;
    std::unordered_set<std::uint32_t> declarations_;
    std::unordered_set<std::uint32_t> types_;
    std::unordered_set<std::uint32_t> expressions_;
    std::unordered_set<std::uint32_t> statements_;
    bool found_ { };
};

} // namespace

namespace {

// Whether `value` (an operation or one of its fields) holds a slot operand
// (REPLAN R3). A class this cannot look into counts as holding one.
template <typename T>
bool holds_signal_slot(const T& value)
{
    using Type = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<Type, runtime::simir::SignalRef>) {
        return value.is_slot();
    } else if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::is_same_v<Type, std::string>) {
        return false;
    } else if constexpr (requires { value.has_value(); *value; }) {
        return value.has_value() && holds_signal_slot(*value);
    } else if constexpr (requires { value.begin(); value.end(); }) {
        return std::ranges::any_of(value,
            [](const auto& element) { return holds_signal_slot(element); });
    } else if constexpr (std::is_aggregate_v<Type> && !std::is_array_v<Type>) {
        bool found { };
        boost::pfr::for_each_field(value, [&](const auto& field) {
            found = found || holds_signal_slot(field);
        });
        return found;
    } else {
        // Ids and other non-aggregate classes hold no operand; an operation
        // kind itself is checked by contextual_operation_slot.
        return false;
    }
}

// A signal assignment whose target may be a signal slot (REPLAN R3 slice B):
// the interpreter writes the signal each activation binds (signal_of), and
// collect_driver_regions describes its region for every binding.
template <typename T>
inline constexpr bool slot_signal_write_v
    = std::is_same_v<T, runtime::simir::WriteUpdate>
    || std::is_same_v<T, runtime::simir::WriteAfter>
    || std::is_same_v<T, runtime::simir::WriteInertial>
    || std::is_same_v<T, runtime::simir::WriteProjected>
    || std::is_same_v<T, runtime::simir::WriteProjectedWaveform>
    || std::is_same_v<T, runtime::simir::WriteUpdateSlice>
    || std::is_same_v<T, runtime::simir::WriteAfterSlice>
    || std::is_same_v<T, runtime::simir::WriteInertialSlice>
    || std::is_same_v<T, runtime::simir::WriteProjectedSlice>
    || std::is_same_v<T, runtime::simir::WriteProjectedWaveformSlice>
    || std::is_same_v<T, runtime::simir::WriteUpdateDynamicSlice>
    || std::is_same_v<T, runtime::simir::WriteAfterDynamicSlice>
    || std::is_same_v<T, runtime::simir::WriteUpdateDynamicPartSlice>
    || std::is_same_v<T, runtime::simir::WriteAfterDynamicPartSlice>
    || std::is_same_v<T, runtime::simir::WriteInertialDynamicSlice>
    || std::is_same_v<T, runtime::simir::WriteInertialDynamicPartSlice>
    || std::is_same_v<T, runtime::simir::WriteProjectedDynamicSlice>
    || std::is_same_v<T, runtime::simir::WriteProjectedWaveformDynamicSlice>;

// The first operation of a contextual program that holds a slot where the
// engines do not resolve one: a signal read, the 'EVENT / 'ACTIVE /
// 'LAST_VALUE / 'LAST_EVENT / 'LAST_ACTIVE queries (selected ranges
// registered per binding at load), a wait, a signal assignment and an
// invocation's operands are bound per activation (signal_of, the region
// graph's resolve). 'DRIVING and 'DRIVING_VALUE name the process's driver
// of a design signal: not resolved. Nullopt when there is none.
std::optional<std::string> contextual_operation_slot(
    const runtime::simir::OperationList& operations)
{
    for (const auto& operation : operations) {
        std::optional<std::string> found;
        runtime::simir::visit_operation([&](const auto& value) {
            using Type = std::remove_cvref_t<decltype(value)>;
            if constexpr (std::is_same_v<Type, runtime::simir::ReadSignal>
                || std::is_same_v<Type, runtime::simir::InvokeSubprogram>
                || std::is_same_v<Type, runtime::simir::WaitOn>
                || std::is_same_v<Type, runtime::simir::SignalEvent>
                || std::is_same_v<Type, runtime::simir::SignalActive>
                || std::is_same_v<Type, runtime::simir::SignalLastValue>
                || std::is_same_v<Type, runtime::simir::SignalLastEvent>
                || std::is_same_v<Type, runtime::simir::SignalLastActive>
                || slot_signal_write_v<Type>) {
                return;
            } else if constexpr (
                // The kinds with constructors that name no signal.
                std::is_same_v<Type, runtime::simir::DebugPoint>
                || std::is_same_v<Type, runtime::simir::Assert>
                || std::is_same_v<Type, runtime::simir::WaitFor>
                || std::is_same_v<Type, runtime::simir::WaitForever>
                || std::is_same_v<Type, runtime::simir::Yield>) {
                return;
            } else if constexpr (!std::is_aggregate_v<Type>) {
                // A kind whose fields this cannot reflect: unchecked.
                found = typeid(Type).name();
            } else if (holds_signal_slot(value)) {
                found = typeid(Type).name();
            }
        }, operation);
        if (found) {
            return found;
        }
    }
    return std::nullopt;
}

// The typed declaration facts of a signal a contextual body's lowering may
// read (Lowerer::hir_signal_shape), as exact numbers: type ids (a VHDL
// type's HIR TypeId, which names its declaration's spellings, literals,
// element and index types and record members), STD.STANDARD rows, enum
// kinds, widths and ranges; never a spelling (owner 12-06). A fact that has
// only a spelling (a user resolution function, a user nettype, the members
// or literals of a type without a type id, a mode view) makes the signal no
// contextual actual: `untyped` names it. Every field of these records but
// the signal's identity (id, name, declaration, spans, VPI descriptors,
// which no lowering reads) is decided here: a field added to one of them is
// added here.
struct SignalShapeEncoder {
    std::vector<std::int64_t> numbers;
    std::string_view untyped;
    // Which numbers are HIR ids or a signal (REPLAN R8c).
    std::vector<std::uint32_t> type_positions;
    std::vector<std::uint32_t> declaration_positions;
    bool names_signal { };

    void type_id(const std::optional<std::uint32_t>& value)
    {
        number(value.has_value());
        if (value) {
            type_positions.push_back(static_cast<std::uint32_t>(numbers.size()));
            number(*value);
        }
    }
    void declaration_id(const std::uint32_t value)
    {
        declaration_positions.push_back(static_cast<std::uint32_t>(numbers.size()));
        number(value);
    }

    void number(const auto value)
    {
        numbers.push_back(static_cast<std::int64_t>(value));
    }
    void spelling_only(const bool present, const std::string_view fact)
    {
        if (present && untyped.empty()) {
            untyped = fact;
        }
    }
    template <typename Range>
    void range(const std::optional<Range>& value)
    {
        number(value.has_value());
        if (value) {
            number(value->left);
            number(value->right);
            number(value->descending);
        }
    }
    template <typename T>
    void optional(const std::optional<T>& value)
    {
        number(value.has_value());
        if (value) {
            number(*value);
        }
    }
    // `named`: an enclosing type id names this type's declaration facts.
    void type(const PackedTypeMetadata& value, const bool enclosing_named)
    {
        const bool named = enclosing_named || value.hir_type.has_value()
            || value.vhdl_standard_row != support::StandardDeclaration::none;
        number(value.domain);
        number(value.systemverilog_scalar);
        number(value.systemverilog_net_type_kind);
        // A built-in net type is its kind; only a user nettype is a
        // spelling without its declaration's type id.
        spelling_only(!named && !value.systemverilog_net_type.empty()
                && value.systemverilog_net_type_kind
                    == support::SystemVerilogNetKind::none,
            "systemverilog user nettype");
        spelling_only(!named && !value.systemverilog_resolution_function.empty(),
            "systemverilog resolution function");
        range(value.packed_range);
        number(value.is_signed);
        range(value.integer_range);
        range(value.integer_base_range);
        number(value.vhdl_integer_storage_width);
        number(value.builtin_nominal);
        type_id(value.hir_type);
        number(value.builtin_declaration);
        spelling_only(!value.vhdl_resolution_function.empty(),
            "vhdl resolution function");
        number(value.vhdl_std_logic_resolved);
        number(value.enumeration_literals.size());
        spelling_only(!named && !value.enumeration_literals.empty(),
            "enumeration literals without a type id");
        spelling_only(!named && !value.nominal_type.empty()
                && value.vhdl_array == nullptr && value.packed_members.empty()
                && value.enumeration_literals.empty()
                && value.domain != frontend::ValueDomain::Bit2
                && value.domain != frontend::ValueDomain::Logic4
                && value.domain != frontend::ValueDomain::Logic9
                && value.domain != frontend::ValueDomain::Integer
                && value.domain != frontend::ValueDomain::Boolean,
            "nominal type without a type id");
        range(value.enumeration_range);
        range(value.enumeration_base_range);
        array(value.vhdl_array.get(), named);
        access(value.vhdl_access.get(), named);
        physical(value.vhdl_physical.get(), named);
        members(value.packed_members, named);
        number(value.packed_aggregate);
        number(value.systemverilog_packed_aggregate);
        number(value.vhdl_standard_row);
    }
    void types(const std::vector<PackedTypeMetadata>& values, const bool named)
    {
        number(values.size());
        for (const auto& value : values) {
            type(value, named);
        }
    }
    void array(const VhdlArrayMetadata* const value, const bool named)
    {
        number(value != nullptr);
        if (value == nullptr) {
            return;
        }
        // The index and element subtype spellings are facts of the array
        // type's declaration.
        spelling_only(!named, "vhdl array without a type id");
        range(value->index_base_range);
        number(value->element_domain);
        number(value->unconstrained);
        optional(value->flat_width);
        number(value->dimensions.size());
        for (const auto& dimension : value->dimensions) {
            range(dimension.index_base_range);
            range(dimension.range);
            number(dimension.null);
            number(dimension.stride);
            number(dimension.unconstrained);
        }
        types(value->element_types, false);
    }
    void access(const VhdlAccessMetadata* const value, const bool named)
    {
        number(value != nullptr);
        if (value == nullptr) {
            return;
        }
        spelling_only(!named, "vhdl access type without a type id");
        types(value->designated_types, false);
        number(value->handle_width);
        number(value->maximum_objects);
        number(value->nullable);
        number(value->owns_designated_object);
        number(value->deallocate_releases_storage);
        number(value->reclaim_when_unreachable);
        number(value->simulation_lifetime);
    }
    void physical(const VhdlPhysicalMetadata* const value, const bool named)
    {
        number(value != nullptr);
        if (value == nullptr) {
            return;
        }
        // The unit names and scale factors are the type declaration's.
        spelling_only(!named, "vhdl physical type without a type id");
        number(value->units.size());
        for (const auto& unit : value->units) {
            optional(unit.scale_factor);
        }
        range(value->resolved_range);
    }
    void members(const std::vector<PackedMemberMetadata>& values,
        const bool named)
    {
        number(values.size());
        // Member names are the record or structure declaration's.
        spelling_only(!named && !values.empty(),
            "members without a type id");
        for (const auto& member : values) {
            number(member.domain);
            range(member.packed_range);
            number(member.is_signed);
            number(member.lsb_offset);
            types(member.nested_types, named);
            number(member.vhdl_std_logic_resolved);
        }
    }
    void signal(const SignalInfo& info, const bool read_only)
    {
        const bool named = info.hir_type.has_value()
            || info.declared_type_id.has_value()
            || info.vhdl_standard_mark != support::StandardDeclaration::none;
        number(info.width);
        number(info.systemverilog_builtin);
        number(info.source_domain);
        number(info.systemverilog_scalar);
        spelling_only(!named && !info.systemverilog_net_type.empty()
                && info.systemverilog_net_kind
                    == support::SystemVerilogNetKind::none,
            "systemverilog user nettype");
        number(info.systemverilog_net_kind);
        number(info.declared_type_id.has_value());
        if (info.declared_type_id) {
            type_positions.push_back(static_cast<std::uint32_t>(numbers.size()));
            number(info.declared_type_id->value());
        } else {
            number(0U);
        }
        number(info.vhdl_resolution_functions.size());
        for (const auto function : info.vhdl_resolution_functions) {
            declaration_id(function.value());
        }
        number(info.is_signed);
        range(info.packed_range);
        array(info.vhdl_array.get(), named);
        access(info.vhdl_access.get(), named);
        physical(info.vhdl_physical.get(), named);
        members(info.packed_members, named);
        range(info.integer_range);
        number(info.builtin_nominal);
        type_id(info.hir_type);
        number(info.enumeration_literals.size());
        spelling_only(!named && !info.enumeration_literals.empty(),
            "enumeration literals without a type id");
        range(info.enumeration_range);
        number(info.is_port);
        number(info.direction);
        // A mode view binds each subelement to a signal (VHDL-2019 6.5.2):
        // the element signals identify the binding (typed), so a signal
        // bound through a view is a shape of its own.
        number(info.vhdl_mode_view_bindings.size());
        for (const auto& binding : info.vhdl_mode_view_bindings) {
            number(binding.kind);
            spelling_only(!binding.view_declaration, "mode view without a declaration");
            number(binding.view_declaration.has_value());
            if (binding.view_declaration) {
                declaration_id(binding.view_declaration->value());
            }
            number(binding.converse);
            number(binding.elements.size());
            for (const auto& element : binding.elements) {
                number(element.direction);
                names_signal = true;
                number(element.signal);
                number(element.lsb_offset);
                number(element.width);
            }
        }
        number(info.resolution);
        number(info.origin);
        number(info.vhdl_std_logic_resolved);
        number(info.vhdl_standard_mark);
        number(read_only);
    }
};

} // namespace

std::variant<std::uint32_t, std::string_view> Lowerer::hir_signal_shape(
    const SignalId signal)
{
    if (signal >= design_.signal_info_.size()) {
        throw std::logic_error("signal shape of a signal outside the design");
    }
    SignalShapeEncoder encoder;
    encoder.signal(design_.signal_info_[signal],
        read_only_signals_.contains(signal));
    if (!encoder.untyped.empty()) {
        return encoder.untyped;
    }
    auto key = std::move(encoder.numbers);
    // (A shape this lowering has not met is a design write.)
    if (const auto found = design_.signal_shapes_.find(key);
        found != design_.signal_shapes_.end()) {
        return found->second;
    }
    guard_design_write();
    body_cache_note_replayable_write();
    const auto shape = static_cast<std::uint32_t>(design_.signal_shapes_.size());
    design_.signal_shape_ids_.push_back({ key, std::move(encoder.type_positions),
        std::move(encoder.declaration_positions), encoder.names_signal });
    design_.signal_shapes_.emplace(std::move(key), shape);
    return shape;
}

std::optional<std::vector<runtime::simir::SignalRef>>
Lowerer::hir_frame_signal_operands(const HirCallableFrame& frame) const
{
    std::vector<runtime::simir::SignalRef> operands;
    std::size_t named { };
    for (std::size_t index { }; index < frame.formals.size(); ++index) {
        const auto found = frame.signal_formals.find(frame.formals[index].value());
        if (found == frame.signal_formals.end()) {
            continue;
        }
        const auto& binding = found->second;
        if (!binding.signal) {
            hir_signal_operand_refusal_ = "no signal";
            return std::nullopt;
        }
        // A selected actual (a record element or array element or slice,
        // IEEE 1076-2008 6.5.7.1) binds its root signal: the selection is
        // part of the frame key (CallableKey::Part::signal_selection, with
        // the root's shape), so the program reads and drives that part of
        // whichever root each call binds, at a constant offset.
        if (!binding.signal_parts.empty()) {
            hir_signal_operand_refusal_ = "parts";
            return std::nullopt;
        }
        // A VHDL signal formal of any mode (IEEE 1076-2008 4.2.2.3): one of
        // mode out, inout or buffer is driven by the invoking process on
        // the actual each call binds (REPLAN R3 slice B, slot_drivers). A
        // SystemVerilog `ref` formal the body may write (no const, IEEE
        // 1800-2023 13.5.2) is not taken: a blocking variable write is the
        // program's design write. The formal's declared mode decides
        // (frame.directions holds a signal formal's placeholder register
        // copy, always in).
        const auto record = specialized_hir_unit_ != nullptr
            ? specialized_hir_unit_->find_declaration(frame.formals[index])
            : std::nullopt;
        const bool eligible = record
            && ((record->vhdl != nullptr
                    && record->vhdl->object_class
                        == semantic::vhdl::ObjectClass::signal
                    && record->vhdl->direction
                        != semantic::vhdl::Direction::unknown)
                || (record->systemverilog != nullptr
                    && record->systemverilog->const_reference));
        if (!eligible) {
            hir_signal_operand_refusal_ = !record ? "no declaration" : "mode";
            return std::nullopt;
        }
        operands.push_back(*binding.signal);
        ++named;
        if (frame.profile_formals.size() == frame.formals.size()
            && frame.profile_formals[index] != frame.formals[index]
            && frame.signal_formals.contains(frame.profile_formals[index].value())) {
            ++named;
        }
    }
    // Every signal formal is a formal of the frame (a nested frame's
    // enclosing formals are refused before this).
    if (named != frame.signal_formals.size()) {
        hir_signal_operand_refusal_ = "enclosing formal";
        return std::nullopt;
    }
    return operands;
}

bool Lowerer::hir_protected_slot_frame(const HirCallableFrame& frame) noexcept
{
    return frame.vhdl_protected_members.empty()
        ? !frame.vhdl_protected_formals.empty()
        : !frame.vhdl_protected_receiver;
}

bool Lowerer::hir_vhdl_body_names_unit_object(const HirCallableFrame& frame)
{
    if (specialized_hir_unit_ == nullptr || !frame.declaration.valid()
        || !frame.scope.valid()) {
        return true;
    }
    const auto [found, inserted] = hir_vhdl_unit_object_bodies_.try_emplace(
        frame.declaration.value(), true);
    if (inserted) {
        found->second = VhdlUnitObjectScan { *specialized_hir_unit_, frame.scope }
                            .names_unit_object(frame.declaration);
    }
    return found->second;
}

std::optional<Lowerer::HirWindowPlan> Lowerer::hir_shared_window_plan(
    const HirCallableFrame& frame) const
{
    const auto refuse = [&](const std::string_view reason)
        -> std::optional<HirWindowPlan> {
        hir_shared_window_refusal_ = std::string { reason };
        return std::nullopt;
    };
    if (specialized_hir_unit_ == nullptr) {
        return refuse("unit");
    }
    const auto& semantics = specialized_hir_unit_->design().semantics;
    HirWindowPlan plan;
    for (auto ancestor = hir_enclosing_callable_frame(frame); ancestor;
         ancestor = hir_enclosing_callable_frame(
             hir_callable_frames_[*ancestor])) {
        if (plan.ancestors.size() >= hir_callable_frames_.size()) {
            return refuse("cycle");
        }
        plan.ancestors.push_back(*ancestor);
    }
    if (plan.ancestors.empty()) {
        return refuse("no enclosing frame");
    }
    if (*frame.enclosing_callable_invocation_identity
        != hir_callable_frames_[plan.ancestors.front()].invocation_identity) {
        return refuse("enclosing frame");
    }
    const auto add_window = [&](const SubprogramRegisterKind kind,
                                const std::uint32_t reg) {
        const auto [entry, inserted] = plan.window_of.try_emplace(
            HirWindowPlan::slot(kind, reg),
            static_cast<std::uint32_t>(plan.windows.size()));
        if (inserted) {
            plan.windows.push_back({ kind, reg });
        }
    };
    // Where a declaration starts in its source (IEEE 1076-2008 12.2: a
    // declaration's scope begins at its point of declaration).
    const auto& spans = semantics.source_spans();
    const auto start = [&](const semantic::DeclarationId id)
        -> std::optional<std::pair<semantic::SourceFileId, std::uint64_t>> {
        const auto declaration = specialized_hir_unit_->find_declaration(id);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->source.valid()
            || declaration->vhdl->source.value() >= spans.size()) {
            return std::nullopt;
        }
        const auto& span = spans[declaration->vhdl->source.value()];
        return std::pair { span.file, span.begin.offset };
    };
    // The subprogram body nested in the current ancestor: the frame's own,
    // then each ancestor's for the one enclosing it.
    // The nested frame's object members, by declaration and by storage.
    std::unordered_map<std::uint32_t, ContainerObjectId> nested_members;
    std::unordered_set<ContainerObjectId> nested_storages;
    nested_members.reserve(frame.vhdl_protected_members.size());
    nested_storages.reserve(frame.vhdl_protected_members.size());
    for (const auto& member : frame.vhdl_protected_members) {
        nested_members.try_emplace(member.declaration.value(), member.storage);
        nested_storages.insert(member.storage);
    }
    auto inner = frame.declaration;
    for (const auto index : plan.ancestors) {
        const auto& ancestor = hir_callable_frames_[index];
        const auto inner_start = start(inner);
        if (!inner_start) {
            return refuse("source");
        }
        inner = ancestor.declaration;
        // What the nested body could reach of the ancestor's activation
        // other than its registers stays in the process.
        if (!ancestor.signal_formals.empty()) {
            return refuse("signal formal");
        }
        // A subprogram nested in a protected method names the private
        // variables of the object the method runs on (IEEE 1076-2008 5.6.2)
        // through its own frame's members: the program's container slots,
        // bound per invocation to the enclosing method program's own
        // (InvokeSubprogram operands, lower_hir_shared_subprogram). Every
        // storage the ancestor names must be one the nested frame names.
        for (const auto& member : ancestor.vhdl_protected_members) {
            if (!nested_storages.contains(member.storage)) {
                return refuse("receiver members");
            }
        }
        // A protected object the ancestor names by a declaration is one the
        // nested frame names too, with the same anchor: a protected-type
        // formal both frames bind, or a private variable of a protected type
        // in the object's body (a member of the nested frame's object, which
        // its body names through its own frame when it loads the object's
        // members, 5.6.2); the nested program reaches it through its own
        // frame.
        for (const auto& [declaration, anchor] : ancestor.vhdl_protected_formals) {
            const auto own = frame.vhdl_protected_formals.find(declaration);
            const bool bound = own != frame.vhdl_protected_formals.end()
                && own->second == anchor;
            const auto found = nested_members.find(declaration);
            const bool member = found != nested_members.end()
                && found->second == anchor;
            if (!bound && !member) {
                return refuse("receiver protected object");
            }
        }
        if (ancestor.vhdl_protected_receiver || ancestor.class_receiver
            || ancestor.callee_unit != nullptr
            || !ancestor.interface_receiver.empty()) {
            return refuse("receiver");
        }
        if (!ancestor.static_variables.empty()
            || !ancestor.static_string_variables.empty()
            || !ancestor.static_container_variables.empty()) {
            return refuse("static variables");
        }
        if (!ancestor.body_vhdl_scalar_ranges.empty()) {
            return refuse("scalar ranges");
        }
        if (ancestor.vhdl_line_result_bounds || !ancestor.scope.valid()) {
            return refuse("formals");
        }
        // Its body's registers: the snapshot once lowered, the live maps
        // while its statements are being lowered (a call from its body).
        const bool active = active_hir_callable_ == index;
        if (!ancestor.snapshot_complete && !active) {
            return refuse("incomplete");
        }
        const auto& packed = ancestor.snapshot_complete
            ? ancestor.body_registers
            : hir_local_registers_;
        const auto& strings = ancestor.snapshot_complete
            ? ancestor.body_string_registers
            : hir_local_string_registers_;
        // Only the declarations of the ancestor's declarative regions (not
        // a loop parameter of its statements) that precede the nested body:
        // the only ones its body can name (IEEE 1076-2008 12.2, 12.3). Each
        // of them is elaborated before any call of the nested subprogram
        // (14.4.1), so every invocation, from the ancestor's declarations or
        // its statements, binds the same windows.
        const auto visible = [&](const std::uint32_t key) {
            const auto id = semantic::DeclarationId::from_index(key);
            const auto declaration = specialized_hir_unit_->find_declaration(id);
            if (!declaration || declaration->vhdl == nullptr
                || !semantic::scope_within(
                    semantics, ancestor.scope, declaration->vhdl->scope)) {
                return false;
            }
            const auto at = start(id);
            return at && at->first == inner_start->first
                && at->second < inner_start->second;
        };
        HirWindowPlan::Level level;
        for (const auto& [key, reg] : packed) {
            if (visible(key)) {
                level.packed.emplace_back(key, reg);
            }
        }
        for (const auto& [key, reg] : strings) {
            if (!visible(key)) {
                continue;
            }
            // A LINE variable (IEEE 1076-2008 16.4): the STRING it
            // designates, that object's bounds and the access value are
            // window registers too (DEALLOCATE and WRITE in the nested
            // body change the enclosing activation's LINE, 5.4.3).
            if (const auto line = hir_vhdl_line_bounds_.find(reg);
                line != hir_vhdl_line_bounds_.end()) {
                level.line_bounds.emplace_back(reg, line->second);
            }
            level.strings.emplace_back(key, reg);
        }
        for (const auto& [key, local] : ancestor.vhdl_shaped_formals) {
            if (local.heap_handle || local.heap_handle_declaration
                || local.access_type != nullptr || !local.heap_members.empty()
                || local.record_container || local.view_of) {
                return refuse("shaped formal");
            }
            level.shaped.emplace_back(key, local.container);
        }
        // A LINE formal's access value is a window as its bounds are.
        for (const auto& [key, bounds] : ancestor.vhdl_string_formal_bounds) {
            level.string_bounds.emplace_back(key, bounds);
        }
        std::ranges::sort(level.packed);
        std::ranges::sort(level.strings);
        std::ranges::sort(level.shaped);
        std::ranges::sort(level.string_bounds, { },
            [](const auto& entry) { return entry.first; });
        for (const auto& [key, reg] : level.packed) {
            add_window(SubprogramRegisterKind::packed, reg);
        }
        for (const auto& [key, reg] : level.strings) {
            add_window(SubprogramRegisterKind::string, reg);
        }
        for (const auto& [key, reg] : level.shaped) {
            add_window(SubprogramRegisterKind::container, reg);
        }
        for (const auto& [key, bounds] : level.string_bounds) {
            add_window(SubprogramRegisterKind::packed, bounds.left);
            add_window(SubprogramRegisterKind::packed, bounds.descending);
            if (bounds.handle) {
                add_window(SubprogramRegisterKind::packed, *bounds.handle);
            }
        }
        std::ranges::sort(level.line_bounds, { },
            [](const auto& entry) { return entry.first; });
        for (const auto& [reg, bounds] : level.line_bounds) {
            add_window(SubprogramRegisterKind::packed, bounds.left);
            add_window(SubprogramRegisterKind::packed, bounds.descending);
            if (bounds.handle) {
                add_window(SubprogramRegisterKind::packed, *bounds.handle);
            }
        }
        plan.levels.push_back(std::move(level));
    }
    return plan;
}

std::optional<CallableKey> Lowerer::hir_shared_subprogram_key(
    const HirCallableFrame& frame, const bool protected_slots,
    const bool specialization_body)
{
    const auto refuse = [&](const std::string_view reason)
        -> std::optional<CallableKey> {
        if (support::trace_enabled(support::TraceChannel::hir_frames)) {
            decltype(specialized_hir_unit_->find_declaration(
                frame.declaration)) declaration { };
            if (specialized_hir_unit_ != nullptr) {
                declaration
                    = specialized_hir_unit_->find_declaration(frame.declaration);
            }
            trace_shared("no key " + std::string { reason } + " name="
                + (declaration && declaration->vhdl != nullptr
                        ? declaration->vhdl->name
                        : declaration && declaration->systemverilog != nullptr
                        ? declaration->systemverilog->name
                        : frame.debug_name)
                + " frame=" + frame.memo_key.debug_text());
        }
        return std::nullopt;
    };
    // Coverage points belong to the process that runs the statements; a
    // callable body holds none (emit_coverage_hit), but a body lowered
    // under coverage stays in its process. A process is covered only with
    // a coverage context (SystemVerilog marks every parsed process active).
    if (coverage_hir_context_ != nullptr && coverage_hir_process_active_) {
        return refuse("coverage");
    }
    if (frame.memo_key.empty()
        || (frame.function && !frame.type.automatic)) {
        return refuse("callable kind");
    }
    // (A class method's object is its receiver register, an argument of
    // the program: hir_shared_frame_interface.) An interface method run on
    // an instance (`ifc.f()`, IEEE 1800-2023 25.7) runs in that instance's
    // specialization: its program is keyed by the specialization's overlay
    // class, shared by every instance of the class when the overlay alone
    // determines the specialization (the owner's interned overlays, 12-07).
    std::optional<std::uint32_t> interface_overlay;
    if (!frame.interface_receiver.empty()) {
        if (!frame.interface_receiver.occurrence
            || frame.interface_receiver.virtual_handle
            || frame.callee_unit == nullptr || frame.class_specialization) {
            return refuse("receiver");
        }
        const auto& cache = specialization_cache(*frame.callee_unit);
        if (cache.overlay_class == SpecializationCache::unassigned
            || !cache.overlay_determined) {
            return refuse("receiver interface specialization");
        }
        interface_overlay = cache.overlay_class;
    } else if (frame.class_specialization) {
        // A method of a class specialization runs in its specialization's
        // class unit, which binds the class parameters (IEEE 1800-2023
        // 8.25); the frame's key names the specialization
        // (CallableKey::Part::class_specialization, checked below). A class
        // outside any design element instance or generate block has one
        // unit per specialization, whichever process calls it.
        if (!class_specializations()
                 .at(*frame.class_specialization)
                 .generate_environment.empty()) {
            return refuse("receiver class environment");
        }
    } else if (frame.callee_unit != nullptr) {
        return refuse("receiver");
    }
    // A method frame's key names every private variable storage of its
    // object (CallableKey::Part::protected_member): its program runs on
    // that object, from any process. With `protected_slots` it names their
    // declarations instead: the program reaches the object a call runs on
    // through container slots each invocation binds (REPLAN R4), so every
    // object of the type shares it. A pool object's access value is an
    // interface copy (hir_shared_frame_interface). A protected-type formal
    // likewise names its actual object (CallableKey::Part::protected_formal),
    // with `protected_slots` its protected type: the program reaches the
    // actual through slots (IEEE 1076-2008 4.2.2.1).
    if (!frame.vhdl_protected_formals.empty() && !protected_slots) {
        return refuse("receiver protected formal");
    }
    // A shaped formal (its actual's index ranges given at run time,
    // 4.2.2.2) is a container interface copy, its profile part of the key;
    // one designating a heap object names the process's heap.
    for (const auto& [formal, local] : frame.vhdl_shaped_formals) {
        if (local.heap_handle || local.heap_handle_declaration
            || local.access_type != nullptr || !local.heap_members.empty()) {
            return refuse("formals shaped heap");
        }
    }
    if (frame.vhdl_shaped_result
        && (!frame.type.container || !frame.container_result)) {
        return refuse("formals shaped result");
    }
    if (frame.vhdl_line_result_bounds) {
        return refuse("formals");
    }
    // The element constraints a formal takes from its actual (IEEE
    // 1076-2008 4.2.2.2) enter the frame's key by their bounds
    // (append_vhdl_element_constraint_key): the program takes them as
    // values (lower_hir_shared_subprogram), so each bound is static.
    for (const auto& [formal, constraints] :
        frame.vhdl_formal_element_constraints) {
        for (const auto& constraint : constraints) {
            for (const auto& range : constraint.constraints) {
                if (!(range.left
                        || (range.left_expression
                            && hir_constant_integer(*range.left_expression)))
                    || !(range.right
                        || (range.right_expression
                            && hir_constant_integer(
                                *range.right_expression)))) {
                    return refuse("formals element constraint");
                }
            }
        }
    }
    // A signal formal is a slot of the program (REPLAN R3), bound to a whole
    // signal or a constant selection of one.
    if (!frame.signal_formals.empty() && !hir_frame_signal_operands(frame)) {
        return refuse(std::string { "formals signal actual " }
            + std::string { hir_signal_operand_refusal_ });
    }
    // A nested frame reaches its enclosing activations through window
    // registers (REPLAN R4 static link).
    std::optional<HirWindowPlan> windows;
    if (frame.enclosing_callable_invocation_identity) {
        windows = hir_shared_window_plan(frame);
        if (!windows) {
            return refuse("environment enclosing "
                + hir_shared_window_refusal_);
        }
    }
    if (!frame.static_variables.empty()
        || !frame.static_string_variables.empty()
        || !frame.static_container_variables.empty()) {
        return refuse("environment static variables");
    }
    if (!frame.body_vhdl_scalar_ranges.empty()) {
        return refuse("environment scalar ranges");
    }
    if (frame.vhdl_parameter_parent != nullptr
        || specialized_hir_unit_ == nullptr) {
        return refuse("environment parameter unit");
    }
    const auto& semantics = specialized_hir_unit_->design().semantics;
    const auto& scopes = semantics.scopes();
    if (!frame.scope.valid() || frame.scope.value() >= scopes.size()) {
        return refuse("scope");
    }
    const auto unit = scopes[frame.scope.value()].unit;
    if (!unit.valid() || unit.value() >= semantics.units().size()) {
        return refuse("unit id");
    }
    const auto& declaring_unit = semantics.units()[unit.value()];
    // The frame's key with each signal actual named by its shape: calls
    // binding signals of one shape share the program.
    std::string_view untyped_shape;
    std::size_t protected_member { };
    std::uint64_t protected_formal { };
    bool untyped_formal { };
    bool class_specialization_part { };
    const auto memo = frame.memo_key.with_values_mapped(
        [&](const CallableKey::Part part, const std::size_t position,
            const std::uint64_t value) -> std::uint64_t {
            class_specialization_part = class_specialization_part
                || part == CallableKey::Part::class_specialization;
            if (part == CallableKey::Part::protected_formal && protected_slots) {
                if (position == 0U) {
                    protected_formal = value;
                    return value;
                }
                // The actual object by its protected type body.
                const auto* body = hir_vhdl_protected_formal_body(
                    frame, static_cast<std::size_t>(protected_formal));
                if (body == nullptr) {
                    untyped_formal = true;
                    return value;
                }
                return body->id.value();
            }
            if (part == CallableKey::Part::protected_member && protected_slots
                && position == 0U) {
                const auto index = protected_member++;
                if (index >= frame.vhdl_protected_members.size()) {
                    throw std::logic_error {
                        "a method frame key names more members than its object"
                    };
                }
                return frame.vhdl_protected_members[index].declaration.value();
            }
            // Which activation encloses it is the invocation's binding;
            // what encloses it, the enclosing frames' keys below.
            if (part == CallableKey::Part::lexical_parent) {
                return 0U;
            }
            const bool identity
                = ((part == CallableKey::Part::signal_formal
                       || part == CallableKey::Part::ref_signal)
                      && position == 1U)
                || (part == CallableKey::Part::signal_part && position == 0U);
            if (!identity) {
                return value;
            }
            const auto shape = hir_signal_shape(hir_signal_info_id(
                runtime::simir::SignalRef::from_word(
                    static_cast<std::uint32_t>(value))));
            if (const auto* const fact = std::get_if<std::string_view>(&shape)) {
                if (untyped_shape.empty()) {
                    untyped_shape = *fact;
                }
                return value;
            }
            return std::get<std::uint32_t>(shape);
        });
    if (!untyped_shape.empty()) {
        return refuse("formals signal shape " + std::string { untyped_shape });
    }
    if (untyped_formal) {
        return refuse("receiver protected formal type");
    }
    if (frame.class_specialization && !class_specialization_part) {
        return refuse("receiver class specialization key");
    }
    CallableKey key;
    if (interface_overlay) {
        // Declared at the top of the interface whose specialization runs it
        // (not in a generate block of it, 27.3): its body names only that
        // specialization's parameters, and objects of the instance, which
        // the program's content refuses (lower_hir_shared_subprogram).
        if (frame.callee_unit->unit() != unit
            || scopes[frame.scope.value()].parent
                != std::optional { declaring_unit.scope }) {
            return refuse("receiver interface scope");
        }
        key.add(CallableKey::Part::interface_body, *interface_overlay);
        key.append(memo);
    } else if ((declaring_unit.kind == semantic::UnitKind::vhdl_package
            || declaring_unit.kind
                == semantic::UnitKind::systemverilog_package
            || declaring_unit.kind
                == semantic::UnitKind::systemverilog_compilation_unit)
        && (frame.class_specialization
            || specialized_hir_unit_->unit() != unit)) {
        // Declared in a package or in a compilation unit's scope (a class
        // method too), where its body names only that scope's
        // declarations and those it uses, not a process's or an
        // instance's (IEEE 1076-2008 4.7, 12.1; IEEE 1800-2023 3.12.1,
        // 26.3).
        key.add(CallableKey::Part::package_body);
        key.append(memo);
    } else if ((declaring_unit.language == semantic::Language::verilog
                   || declaring_unit.language
                       == semantic::Language::system_verilog)
        && specialized_hir_unit_->unit() == unit && occurrence_
        && scopes[frame.scope.value()].parent
            == std::optional { declaring_unit.scope }) {
        // Declared at the top of the module instance being lowered: its
        // body names that instance's parameters and objects, the same for
        // every process of the occurrence (IEEE 1800-2023 13.4, 23.8). A
        // body that names only parameters (constants every instance of the
        // specialization shares) and its own declarations is one program
        // per specialization, when the overlay alone determines the
        // specialization (owner 12-10, C2); lower_hir_shared_subprogram
        // refuses the key for a body that names more of the instance.
        const auto& cache = specialization_cache(*specialized_hir_unit_);
        if (specialization_body
            && cache.overlay_class != SpecializationCache::unassigned
            && cache.overlay_determined) {
            key.add(CallableKey::Part::module_specialization_body,
                cache.overlay_class);
            key.append(memo);
            body_cache_note_overlay(cache.overlay_class,
                specialized_hir_unit_->specialization());
        } else {
            key.add(CallableKey::Part::module_body);
            key.append(memo);
            key.add(CallableKey::Part::occurrence, occurrence_->value());
        }
    } else if ((declaring_unit.kind == semantic::UnitKind::vhdl_architecture
                   || declaring_unit.kind == semantic::UnitKind::vhdl_entity)
        && !frame.class_specialization && frame.callee_unit == nullptr
        && !hir_vhdl_body_names_unit_object(frame)) {
        // Declared in an entity or architecture, its body names nothing of
        // them, only its own declarations and those of packages (IEEE
        // 1076-2008 12.1): the same program in every instance, as a
        // package subprogram's (REPLAN R5 S5).
        key.add(CallableKey::Part::unit_independent_body);
        key.append(memo);
    } else if ((declaring_unit.kind == semantic::UnitKind::vhdl_architecture
                   || declaring_unit.kind == semantic::UnitKind::vhdl_entity)
        && vhdl_architecture_programs() && specialized_hir_unit_->unit() == unit
        && occurrence_ && !frame.class_specialization && frame.callee_unit == nullptr) {
        // FSIM_VHDL_ARCHITECTURE_PROGRAMS (owner D1 12-16, the programs
        // route, until it reaches parity): declared in the entity or
        // architecture being lowered and naming its objects (a protected
        // type's methods in a package instance there, UVVM's scoreboard),
        // one program per instance, as a SystemVerilog module body's,
        // instead of its body inlined at every call.
        key.add(CallableKey::Part::module_body);
        key.append(memo);
        key.add(CallableKey::Part::occurrence, occurrence_->value());
    } else {
        return refuse("unit kind "
            + std::to_string(static_cast<int>(declaring_unit.kind))
            + (specialized_hir_unit_->unit() == unit ? " own" : " other"));
    }
    key.add(CallableKey::Part::language, static_cast<int>(language_));
    if (windows) {
        for (std::size_t level { }; level < windows->ancestors.size(); ++level) {
            const auto& ancestor
                = hir_callable_frames_[windows->ancestors[level]];
            if (ancestor.memo_key.empty()) {
                return refuse("environment enclosing key");
            }
            key.add(CallableKey::Part::enclosing_body, level);
            key.append(ancestor.memo_key.with_values_mapped(
                [](const CallableKey::Part part, std::size_t,
                    const std::uint64_t value) -> std::uint64_t {
                    return part == CallableKey::Part::lexical_parent
                        ? 0U : value;
                }));
        }
        // Each entry with the window it is (an ancestor's register that a
        // nearer one inherited is one window).
        const auto window_index = [&](const SubprogramRegisterKind kind,
                                      const std::uint32_t reg) {
            return windows->window_of.at(HirWindowPlan::slot(kind, reg));
        };
        const auto packed_window = [&](const std::size_t level,
                                       const std::uint32_t declaration,
                                       const std::uint32_t role,
                                       const RegisterId reg) {
            key.add(CallableKey::Part::window,
                static_cast<int>(SubprogramRegisterKind::packed), level,
                declaration, role,
                window_index(SubprogramRegisterKind::packed, reg),
                register_width(reg), static_cast<int>(register_domain(reg)));
        };
        for (std::size_t level { }; level < windows->levels.size(); ++level) {
            const auto& entries = windows->levels[level];
            for (const auto& [declaration, reg] : entries.packed) {
                packed_window(level, declaration, 0U, reg);
            }
            for (const auto& [declaration, reg] : entries.strings) {
                key.add(CallableKey::Part::window,
                    static_cast<int>(SubprogramRegisterKind::string), level,
                    declaration,
                    window_index(SubprogramRegisterKind::string, reg));
            }
            for (const auto& [declaration, reg] : entries.shaped) {
                key.add(CallableKey::Part::window,
                    static_cast<int>(SubprogramRegisterKind::container), level,
                    declaration,
                    window_index(SubprogramRegisterKind::container, reg));
            }
            for (const auto& [declaration, bounds] : entries.string_bounds) {
                packed_window(level, declaration, 1U, bounds.left);
                packed_window(level, declaration, 2U, bounds.descending);
                if (bounds.handle) {
                    packed_window(level, declaration, 6U, *bounds.handle);
                }
            }
            // A LINE's bounds and access value, by its string's window.
            for (const auto& [reg, bounds] : entries.line_bounds) {
                const auto line
                    = window_index(SubprogramRegisterKind::string, reg);
                packed_window(level, line, 3U, bounds.left);
                packed_window(level, line, 4U, bounds.descending);
                if (bounds.handle) {
                    packed_window(level, line, 5U, *bounds.handle);
                }
            }
        }
    }
    if (protected_slots) {
        // (Its members by declaration: no storage key compares equal.)
        key.add(CallableKey::Part::protected_member);
        // Objects reached through several roots may be one object, or share
        // their heaps (one per owner): which do is a fact of the program.
        const auto roots = hir_vhdl_protected_roots(frame);
        if (!roots) {
            return refuse("receiver protected storage");
        }
        if (roots->size() > 1U) {
            std::vector<ContainerObjectId> anchors;
            std::vector<decltype(ElaboratedDesign::owner_of(
                design_.container_owners_, ContainerObjectId { }))>
                owners;
            for (const auto& root : *roots) {
                const auto anchor = root.members.front().storage;
                const auto owner = ElaboratedDesign::owner_of(
                    design_.container_owners_, anchor);
                const auto same_anchor = static_cast<std::uint32_t>(
                    std::ranges::find(anchors, anchor) - anchors.begin());
                const auto same_owner = static_cast<std::uint32_t>(
                    std::ranges::find(owners, owner) - owners.begin());
                anchors.push_back(anchor);
                owners.push_back(owner);
                key.add(CallableKey::Part::protected_alias, same_anchor,
                    same_owner);
            }
        }
    }
    return key;
}

void Lowerer::stage_hir_frame_actuals(const std::size_t frame_index,
    std::vector<std::optional<RegisterId>>& actuals)
{
    if (frame_index >= hir_callable_frames_.size()) {
        return;
    }
    const auto arguments = hir_callable_frames_[frame_index].arguments;
    const auto& directions = hir_callable_frames_[frame_index].directions;
    for (std::size_t index { }; index < actuals.size(); ++index) {
        if (!actuals[index] || index >= directions.size()
            || directions[index] != frontend::PortDirection::Input) {
            continue;
        }
        const auto found = std::ranges::find(arguments, *actuals[index]);
        if (found == arguments.end()
            || static_cast<std::size_t>(found - arguments.begin()) == index) {
            continue;
        }
        const auto staged = allocate_register(
            register_width(*actuals[index]), register_domain(*actuals[index]));
        process_.operations.emplace_back(CopyRegister { staged, *actuals[index] });
        actuals[index] = staged;
    }
}

bool Lowerer::hir_shared_argument_source(
    const RegisterId argument, const RegisterId actual) const
{
    return argument != actual && register_width(argument) > 64U
        && register_width(argument) == register_width(actual)
        && register_domain(argument) == register_domain(actual);
}

std::optional<std::vector<SubprogramCopy>>
Lowerer::hir_shared_frame_interface(const HirCallableFrame& frame) const
{
    std::vector<SubprogramCopy> interface;
    if (!frame.function) {
        // A procedure has no result.
    } else if (frame.type.container) {
        if (!frame.container_result) {
            return std::nullopt;
        }
        interface.push_back({ SubprogramRegisterKind::container, true, 0U,
            *frame.container_result });
    } else if (frame.type.string) {
        interface.push_back({ SubprogramRegisterKind::string, true, 0U,
            frame.string_result });
        // An unconstrained STRING result's left bound and direction
        // (KF-1217-3), copied out with it.
        if (frame.vhdl_string_result_bounds) {
            interface.push_back({ SubprogramRegisterKind::packed, true, 0U,
                frame.vhdl_string_result_bounds->left });
            interface.push_back({ SubprogramRegisterKind::packed, true, 0U,
                frame.vhdl_string_result_bounds->descending });
        }
    } else {
        interface.push_back(
            { SubprogramRegisterKind::packed, true, 0U, frame.result });
    }
    // A procedure's frame lists no container formals.
    if (frame.arguments.size() != frame.directions.size()
        || frame.argument_is_string.size() != frame.arguments.size()
        || (!frame.argument_is_container.empty()
            && frame.argument_is_container.size()
                != frame.arguments.size())) {
        return std::nullopt;
    }
    for (std::size_t index { }; index < frame.arguments.size(); ++index) {
        bool out = frame.directions[index] != frontend::PortDirection::Input;
        if (!out && frame.argument_is_string[index]
            && index < frame.formals.size()) {
            // A procedure frame lists its STRING formals as mode in: one of
            // mode out or inout copies back to its actual's string variable
            // by its declared mode (IEEE 1076-2008 4.2.2.1), as the call
            // site's copy-out does.
            const auto declared
                = specialized_hir_unit_->find_declaration(frame.formals[index]);
            out = declared && declared->vhdl != nullptr
                && declared->vhdl->direction != semantic::vhdl::Direction::input;
        }
        if (index < frame.formals.size()
            && frame.vhdl_shaped_formals.contains(frame.formals[index].value())) {
            // A shaped formal's register only keeps argument positions
            // aligned (nothing writes or reads it); its value is the
            // container below.
            continue;
        }
        if (index < frame.formals.size()
            && frame.signal_formals.contains(frame.formals[index].value())) {
            // A signal formal's placeholder register (always mode in) is
            // never loaded: the formal denotes the signal its slot binds
            // (REPLAN R3), so no copy reads an undefined register.
            continue;
        }
        if (index < frame.formals.size()
            && frame.vhdl_protected_formals.contains(frame.formals[index].value())) {
            // Nor is a protected-type formal's: the formal denotes the
            // actual object, which the container slots bind (REPLAN R4). Its
            // copy's actual had no value, which kept the invoking process
            // off the compiled tier and ran the program's activation on the
            // reference evaluator.
            continue;
        }
        if (!frame.argument_is_container.empty()
            && frame.argument_is_container[index]) {
            interface.push_back({ SubprogramRegisterKind::container, out, 0U,
                frame.container_arguments[index] });
        } else if (frame.argument_is_string[index]) {
            interface.push_back({ SubprogramRegisterKind::string, out, 0U,
                frame.string_arguments[index] });
        } else {
            interface.push_back({ SubprogramRegisterKind::packed, out, 0U,
                frame.arguments[index] });
        }
    }
    // The access value of the pool object a method runs on.
    if (frame.vhdl_protected_receiver) {
        interface.push_back({ SubprogramRegisterKind::packed, false, 0U,
            *frame.vhdl_protected_receiver });
    }
    // The handle of the class object a method runs on (`this`, IEEE
    // 1800-2023 8.11).
    if (frame.class_receiver) {
        interface.push_back({ SubprogramRegisterKind::packed, false, 0U,
            *frame.class_receiver });
    }
    // The run-time index range of each STRING formal (4.2.2.2), in formal
    // order; a LINE formal's handle names the process's own LINE heap.
    std::vector<std::uint32_t> bounded;
    bounded.reserve(frame.vhdl_string_formal_bounds.size());
    for (const auto& [formal, bounds] : frame.vhdl_string_formal_bounds) {
        if (bounds.handle) {
            return std::nullopt;
        }
        bounded.push_back(formal);
    }
    std::ranges::sort(bounded);
    for (const auto formal : bounded) {
        const auto& bounds = frame.vhdl_string_formal_bounds.at(formal);
        interface.push_back(
            { SubprogramRegisterKind::packed, false, 0U, bounds.left });
        interface.push_back(
            { SubprogramRegisterKind::packed, false, 0U, bounds.descending });
    }
    // Each LINE formal's access value and its designated object's bounds
    // (IEEE 1076-2008 4.2.2.1, 5.4.1), in formal order; one of mode out or
    // inout copies back. The designated objects are the invoking process's
    // (its LINE heap, appended to the program's interface when the program
    // names it: lower_hir_shared_subprogram).
    for (std::size_t index { }; index < frame.arguments.size()
         && index < frame.formals.size(); ++index) {
        if (!frame.argument_is_string[index]) {
            continue;
        }
        const auto line = hir_vhdl_line_bounds_.find(frame.string_arguments[index]);
        if (line == hir_vhdl_line_bounds_.end()) {
            continue;
        }
        if (!line->second.handle) {
            return std::nullopt;
        }
        const auto declared
            = specialized_hir_unit_->find_declaration(frame.formals[index]);
        const bool out = declared && declared->vhdl != nullptr
            && declared->vhdl->direction != semantic::vhdl::Direction::input;
        interface.push_back(
            { SubprogramRegisterKind::packed, out, 0U, line->second.left });
        interface.push_back(
            { SubprogramRegisterKind::packed, out, 0U, line->second.descending });
        interface.push_back(
            { SubprogramRegisterKind::packed, out, 0U, *line->second.handle });
    }
    // Each shaped formal's value (its actual's index ranges with it), in
    // container order (a formal of the subprogram declaration and of its
    // body share one); one of mode out or inout copies back (4.2.2.2).
    std::vector<std::pair<ContainerRegisterId, bool>> shaped;
    shaped.reserve(frame.vhdl_shaped_formals.size());
    for (const auto& [formal, local] : frame.vhdl_shaped_formals) {
        const auto declared = specialized_hir_unit_->find_declaration(
            semantic::DeclarationId::from_index(formal));
        const bool out = declared && declared->vhdl != nullptr
            && declared->vhdl->direction != semantic::vhdl::Direction::input;
        shaped.emplace_back(local.container, out);
    }
    std::ranges::sort(shaped);
    for (std::size_t index { }; index < shaped.size(); ++index) {
        if (index != 0U && shaped[index - 1U].first == shaped[index].first) {
            if (shaped[index - 1U].second != shaped[index].second) {
                return std::nullopt;
            }
            continue;
        }
        interface.push_back({ SubprogramRegisterKind::container,
            shaped[index].second, 0U, shaped[index].first });
    }
    return interface;
}

std::optional<runtime::simir::SubprogramId> Lowerer::hir_shared_subprogram(
    const std::size_t callable)
{
    auto& frame = hir_callable_frames_[callable];
    if (frame.shared_decided) {
        return frame.shared_subprogram;
    }
    frame.shared_decided = true;
    // A frame some other call already queued or lowered here keeps its
    // body.
    if (!shared_subprograms_enabled() || !hir_shared_subprograms_allowed_) {
        return std::nullopt;
    }
    if (hir_shared_child_poisoned_) {
        return std::nullopt;
    }
    if (frame.queued || frame.lowered || frame.target) {
        trace_shared("in process frame=" + frame.memo_key.debug_text());
        return std::nullopt;
    }
    // A method frame on a declared protected object first tries the key
    // naming its object by type (container slots, REPLAN R4); a body that
    // uses the object's identity is keyed by the object.
    std::optional<SubprogramId> program;
    bool protected_slots = hir_protected_slot_frame(frame);
    bool specialization_body = true;
    for (;;) {
        const auto key = hir_shared_subprogram_key(
            hir_callable_frames_[callable], protected_slots,
            specialization_body);
        if (!key) {
            return std::nullopt;
        }
        const auto found = design_.subprogram_keys_.find(*key);
        if (found != design_.subprogram_keys_.end()) {
            if (protected_slots && found->second.slots_refused) {
                protected_slots = false;
                continue;
            }
            if (specialization_body && found->second.instance_refused) {
                specialization_body = false;
                continue;
            }
            program = found->second.program;
            // A call inside the lowering of its own program (a recursive
            // call): lowered in place this time; the program is lowered
            // again with its id reserved (lower_hir_shared_keyed), and every
            // program lowered inside it meanwhile is discarded with it.
            if (!program && hir_shared_nesting_ != nullptr) {
                auto& nesting = *hir_shared_nesting_;
                if (const auto at = nesting.depth.find(&found->first);
                    at != nesting.depth.end()) {
                    nesting.recursive.insert(&found->first);
                    for (auto above = at->second + 1U;
                        above < nesting.doomed.size(); ++above) {
                        nesting.doomed[above] = 1U;
                    }
                    trace_shared("recursive key=" + key->debug_text());
                }
            }
            // A body this program would run in line does more than compute.
            hir_shared_child_poisoned_ = hir_shared_child_
                && found->second.content_refused;
            break;
        }
        guard_design_write();
        body_cache_note_replayable_write();
        // A key a group the cache published entered (REPLAN R8): what the
        // lowering that recorded the group mapped it to.
        if (auto replayed = body_cache_replayed_key(*key)) {
            design_.subprogram_keys_.emplace(*key, *replayed);
            continue;
        }
        design_.subprogram_keys_.emplace(*key, ElaboratedDesign::SubprogramKey { });
        program = lower_hir_shared_keyed(callable, *key, protected_slots);
        if (!program) {
            const auto& refused = design_.subprogram_keys_.at(*key);
            if (protected_slots && refused.slots_refused) {
                protected_slots = false;
                continue;
            }
            if (specialization_body && refused.instance_refused) {
                specialization_body = false;
                continue;
            }
            hir_shared_child_poisoned_ = hir_shared_child_
                && refused.content_refused;
            return std::nullopt;
        }
        break;
    }
    if (!program) {
        return std::nullopt;
    }
    // The objects this call binds to its container slots (the receiver's
    // storages; through a program's own slots when lowered in one, mapped
    // after its lowering, lower_hir_shared_subprogram).
    std::vector<runtime::simir::ContainerRef> container_operands;
    if (const auto& sources
        = design_.subprogram_records_[*program].container_slots;
        !sources.empty()) {
        const auto objects = hir_vhdl_protected_slot_objects(
            hir_callable_frames_[callable], sources);
        if (!objects) {
            trace_shared("protected slots differ frame="
                + hir_callable_frames_[callable].memo_key.debug_text());
            return std::nullopt;
        }
        container_operands.reserve(objects->size());
        for (const auto object : *objects) {
            container_operands.push_back(
                runtime::simir::ContainerRef::direct(object));
        }
    }
    auto& shared = hir_callable_frames_[callable];
    shared.shared_subprogram = program;
    shared.shared_container_operands = std::move(container_operands);
    const auto& record = design_.subprogram_records_[*program];
    record_hir_shared_reads(shared);
    if (record.signal_slots != 0U) {
        const auto operands = hir_frame_signal_operands(shared);
        // What it drives through a slot, this call drives of the signal it
        // binds the slot to (as the invoking process, IEEE 1076-2008
        // 10.5.2.1); through a slot of the body being lowered, that body
        // does.
        for (const auto& driven : record.slot_drivers) {
            const auto operand = (*operands)[driven.slot];
            if (operand.is_slot()) {
                auto passed = driven;
                passed.slot = operand.slot_index().index;
                hir_slot_driver_regions_.push_back(std::move(passed));
            } else {
                hir_invoked_driver_regions_.push_back(
                    elaboration_detail::bind_slot_driver_region(
                        driven, operand.id(), design_.signals_));
            }
        }
    }
    return program;
}

namespace {

// The facts of a program its invocations rely on, in a form two lowerings
// of one program compare by (the order of what a lowering collects is not
// one of them).
template <typename Item, typename Key>
[[nodiscard]] auto sorted_facts(const std::vector<Item>& items, const Key key)
{
    std::vector<decltype(key(items.front()))> facts;
    facts.reserve(items.size());
    for (const auto& item : items) {
        facts.push_back(key(item));
    }
    std::ranges::sort(facts);
    facts.erase(std::unique(facts.begin(), facts.end()), facts.end());
    return facts;
}

[[nodiscard]] auto sensitivity_fact(const runtime::simir::Sensitivity& read)
{
    return std::tuple { read.signal, static_cast<std::uint32_t>(read.edge),
        read.offset, read.width };
}

// A program's reads are a set (sorted_facts above; every caller uses its
// dependencies as one, in the order each first appears): each is kept once,
// where it first appears. The body's dependency list repeats what every
// call inside it read, and every call of the program copies the list into
// its caller's (C4: one cr_fc process lowering held 4 M copies, 64 MB).
template <typename Item, typename Key>
void keep_first_occurrences(std::vector<Item>& items, const Key key)
{
    if (items.size() < 2U) {
        return;
    }
    std::vector<std::uint32_t> order(items.size());
    for (std::uint32_t at = 0U; at < order.size(); ++at) {
        order[at] = at;
    }
    std::ranges::stable_sort(order, { }, [&](const std::uint32_t at) {
        return key(items[at]);
    });
    std::vector<bool> repeated(items.size());
    for (std::size_t at = 1U; at < order.size(); ++at) {
        if (key(items[order[at]]) == key(items[order[at - 1U]])) {
            repeated[order[at]] = true;
        }
    }
    std::size_t kept = 0U;
    for (std::size_t at = 0U; at < items.size(); ++at) {
        if (!repeated[at]) {
            if (kept != at) {
                items[kept] = std::move(items[at]);
            }
            ++kept;
        }
    }
    items.resize(kept);
    items.shrink_to_fit();
}

} // namespace

std::optional<SubprogramId> Lowerer::lower_hir_shared_keyed(
    const std::size_t callable, const CallableKey& key,
    const bool protected_slots)
{
    // An outermost program lowering holds the state of its nesting; with a
    // persisted lowered-body cache (REPLAN R8) it publishes the group the
    // store recorded under its key, or records what it does.
    BodyCacheRecording recording;
    std::optional<HirSharedNesting> own;
    if (hir_shared_nesting_ == nullptr) {
        if (body_cache_state() != nullptr) {
            if (const auto replayed = body_cache_replay(key)) {
                return replayed;
            }
        }
        own.emplace();
        hir_shared_nesting_ = &*own;
        if (body_cache_state() != nullptr) {
            own->recording = &recording;
        }
    }
    struct Release {
        Lowerer& lowerer;
        bool own;
        Release(Lowerer& owner, const bool owned) : lowerer { owner }, own { owned } { }
        Release(const Release&) = delete;
        Release& operator=(const Release&) = delete;
        ~Release()
        {
            if (own) {
                lowerer.hir_shared_nesting_ = nullptr;
            }
        }
    } release { *this, own.has_value() };
    auto& nesting = *hir_shared_nesting_;
    const CallableKey* const self = &design_.subprogram_keys_.find(key)->first;
    const auto log_mark = nesting.log.size();
    nesting.log.push_back(self);
    const auto first_program = design_.subprograms_.size();
    const auto signals_before = design_.signals_.size();
    const auto containers_before = design_.container_objects_.size();
    const auto strings_before = design_.string_objects_.size();
    const auto cached_before = hir_cached_design_objects_;
    const auto bodies_before = hir_bodies_lowered_;
    const auto published_before = nesting.published;
    const BodyCacheMark mark { first_program, signals_before, containers_before,
        strings_before, cached_before, published_before, diagnostics_.size(),
        design_writes_noted(), hir_cached_design_writes_,
        hir_request_design_objects_, hir_request_design_writes_ };
    struct Lowered {
        std::optional<HirSharedSubprogram> program;
        bool recursive { };
        bool doomed { };
    };
    // One lowering of the program, on the nesting's stack while it runs.
    const auto declaration = hir_callable_frames_[callable].declaration.value();
    const auto lower = [&]() {
        nesting.depth.insert_or_assign(self, nesting.stack.size());
        nesting.stack.push_back(self);
        nesting.doomed.push_back(0U);
        ++nesting.declarations[declaration];
        Lowered lowered;
        lowered.program = lower_hir_shared_subprogram(
            hir_callable_frames_[callable], key, protected_slots);
        lowered.doomed = nesting.doomed.back() != 0U;
        nesting.stack.pop_back();
        nesting.doomed.pop_back();
        nesting.depth.erase(self);
        if (const auto counted = nesting.declarations.find(declaration);
            --counted->second == 0U) {
            nesting.declarations.erase(counted);
        }
        lowered.recursive = nesting.recursive.erase(self) != 0U;
        return lowered;
    };
    const auto record = [&](HirSharedSubprogram& lowered) {
        keep_first_occurrences(lowered.reads, sensitivity_fact);
        keep_first_occurrences(lowered.slot_reads, [](const auto& read) {
            return std::pair { read.first, sensitivity_fact(read.second) };
        });
        return ElaboratedDesign::SubprogramRecord { std::move(lowered.interface),
            std::move(lowered.reads),
            key.starts_with(CallableKey::Part::package_body)
                || key.starts_with(CallableKey::Part::unit_independent_body)
                || key.starts_with(
                    CallableKey::Part::module_specialization_body),
            lowered.signal_slots, std::move(lowered.slot_reads),
            std::move(lowered.slot_drivers),
            std::move(lowered.container_slots),
            std::move(lowered.caller_heaps) };
    };
    const auto publish = [&](HirSharedSubprogram lowered, const bool announce)
        -> std::optional<SubprogramId> {
        if (design_.subprograms_.size()
            >= std::numeric_limits<SubprogramId>::max()) {
            return std::nullopt;
        }
        const auto program
            = static_cast<SubprogramId>(design_.subprograms_.size());
        lowered.program.name = "$subprogram_" + std::to_string(program);
        if (announce) {
            trace_shared("new id=" + std::to_string(program) + " ops="
                + std::to_string(lowered.program.operations.size())
                + " regs=" + std::to_string(lowered.program.register_count)
                + " drivers="
                + std::to_string(lowered.program.driver_regions.size())
                + " slot_drivers=" + std::to_string(lowered.slot_drivers.size())
                + " key=" + key.debug_text());
        }
        design_.subprograms_.push_back(std::move(lowered.program));
        design_.subprogram_records_.push_back(record(lowered));
        design_.subprogram_keys_.at(key).program = program;
        ++nesting.published;
        body_cache_note_program(program, key);
        return program;
    };
    // What the nesting entered after this key, and the programs recorded
    // since `from`.
    const auto discard = [&](const std::size_t from) {
        while (nesting.log.size() > log_mark + 1U) {
            design_.subprogram_keys_.erase(
                design_.subprogram_keys_.find(*nesting.log.back()));
            nesting.log.pop_back();
        }
        nesting.published -= design_.subprograms_.size() - from;
        const auto first = static_cast<std::ptrdiff_t>(from);
        design_.subprograms_.erase(
            design_.subprograms_.begin() + first, design_.subprograms_.end());
        design_.subprogram_records_.erase(
            design_.subprogram_records_.begin() + first,
            design_.subprogram_records_.end());
    };
    auto first = lower();
    if (!first.program) {
        return std::nullopt;
    }
    // A program no call inside its lowering reached, or one discarded with
    // the program below it that was reached so, is recorded as lowered.
    if (!first.recursive || first.doomed) {
        const auto program = publish(std::move(*first.program), true);
        if (program && own && own->recording != nullptr) {
            body_cache_fill(mark, *own->recording, nesting);
        }
        return program;
    }
    // The lowering made design objects other than a package object's
    // (materialized once per declaration, which a second lowering finds):
    // a second one could make them again. Or another lowering recorded
    // programs meanwhile (which invocations outside this nesting name).
    const auto made = (design_.signals_.size() - signals_before)
        + (design_.container_objects_.size() - containers_before)
        + (design_.string_objects_.size() - strings_before);
    if (design_.subprograms_.size() - first_program
            != nesting.published - published_before
        || made != hir_cached_design_objects_ - cached_before) {
        if (support::trace_enabled(support::TraceChannel::hir_frames)) {
            std::string text = "recursive kept objects signals="
                + std::to_string(design_.signals_.size() - signals_before)
                + " containers="
                + std::to_string(
                    design_.container_objects_.size() - containers_before)
                + " strings="
                + std::to_string(design_.string_objects_.size() - strings_before)
                + " cached="
                + std::to_string(hir_cached_design_objects_ - cached_before);
            // The containers no counted scope made, and the signals.
            std::vector<std::uint8_t> counted(
                design_.container_objects_.size() - containers_before, 0U);
            for (const auto& [from, end] : hir_cached_container_ranges_) {
                for (auto object = std::max(from, containers_before);
                    object < end; ++object) {
                    counted[object - containers_before] = 1U;
                }
            }
            for (auto object = containers_before;
                object < design_.container_objects_.size(); ++object) {
                if (counted[object - containers_before] == 0U) {
                    text += " c:" + design_.container_objects_[object].name;
                }
            }
            for (auto signal = signals_before; signal < design_.signals_.size();
                ++signal) {
                text += " s:" + design_.signals_[signal].name;
            }
            trace_shared(text + " key=" + key.debug_text());
        }
        return publish(std::move(*first.program), true);
    }
    // A recursive program (IEEE 1076-2008 4.2.1; IEEE 1800-2023 13.4.2):
    // its id is reserved with this lowering's record, which describes the
    // program completely (the recursive calls in it run in line), and it is
    // lowered again: a recursive call then invokes it.
    discard(first_program);
    trace_shared("recursive discard from=" + std::to_string(first_program)
        + " bodies=" + std::to_string(hir_bodies_lowered_ - bodies_before)
        + " key=" + key.debug_text());
    const auto reserved = publish(*first.program, false);
    if (!reserved) {
        return std::nullopt;
    }
    auto second = lower();
    // The invocations made in the second lowering copy the interface
    // registers of the first: each must be the second's register of the
    // same position (only a LINE heap's are allocated where first used).
    std::unordered_map<std::uint64_t, std::uint32_t> callee_of;
    const auto register_key = [](const runtime::simir::SubprogramCopy& copy) {
        return (static_cast<std::uint64_t>(copy.kind) << 32U) | copy.callee;
    };
    const auto matches = [&]() {
        if (!second.program) {
            return false;
        }
        const auto& one = *first.program;
        const auto& two = *second.program;
        if (one.interface.size() != two.interface.size()
            || one.signal_slots != two.signal_slots
            || one.container_slots.size() != two.container_slots.size()
            || one.caller_heaps != two.caller_heaps
            || one.program.windows != two.program.windows) {
            return false;
        }
        for (std::size_t index { }; index < one.interface.size(); ++index) {
            const auto& a = one.interface[index];
            const auto& b = two.interface[index];
            if (a.kind != b.kind || a.out != b.out || a.width != b.width) {
                return false;
            }
            const auto [entry, inserted]
                = callee_of.try_emplace(register_key(a), b.callee);
            if (!inserted && entry->second != b.callee) {
                return false;
            }
        }
        for (std::size_t index { }; index < one.container_slots.size();
            ++index) {
            const auto& a = one.container_slots[index];
            const auto& b = two.container_slots[index];
            if (a.owner != b.owner || a.formal != b.formal
                || a.member != b.member || a.heap_type != b.heap_type
                || a.heap_handles != b.heap_handles
                || a.representative != b.representative
                || a.alias != b.alias) {
                return false;
            }
        }
        const auto slot_read = [](const auto& entry) {
            return std::tuple_cat(
                std::tuple { entry.first }, sensitivity_fact(entry.second));
        };
        const auto slot_driver = [](const SlotDriverRegion& region) {
            return std::tuple { region.slot, region.offset, region.width,
                region.whole, region.dynamic.has_value(), region.dynamic_width };
        };
        const auto driver = [](const runtime::simir::Process::DriverRegion& region) {
            return std::tuple { region.signal, region.offset, region.width,
                region.whole, region.dormant };
        };
        const auto same_dynamic = [&]() {
            // A dynamic slot region compares whole: none differ in order.
            if (one.slot_drivers.size() != two.slot_drivers.size()) {
                return false;
            }
            for (std::size_t index { }; index < one.slot_drivers.size();
                ++index) {
                if (one.slot_drivers[index].dynamic
                    != two.slot_drivers[index].dynamic) {
                    return false;
                }
            }
            return true;
        };
        return sorted_facts(one.reads, sensitivity_fact)
                == sorted_facts(two.reads, sensitivity_fact)
            && sorted_facts(one.slot_reads, slot_read)
                == sorted_facts(two.slot_reads, slot_read)
            && sorted_facts(one.slot_drivers, slot_driver)
                == sorted_facts(two.slot_drivers, slot_driver)
            && same_dynamic()
            && sorted_facts(one.program.driver_regions, driver)
                == sorted_facts(two.program.driver_regions, driver);
    };
    if (matches()) {
        const auto renumber = [&](runtime::simir::Process& program) {
            for (auto& operation : program.operations) {
                auto* invoke = runtime::simir::operation_get_if<
                    runtime::simir::InvokeSubprogram>(&operation);
                if (invoke == nullptr || invoke->callee != *reserved) {
                    continue;
                }
                for (auto& copy : invoke->copies) {
                    copy.callee = callee_of.at(register_key(copy));
                }
            }
        };
        bool identity = true;
        for (const auto& [from, to] : callee_of) {
            identity = identity && (from & 0xffffffffULL) == to;
        }
        if (!identity) {
            for (auto program = static_cast<std::size_t>(*reserved) + 1U;
                program < design_.subprograms_.size(); ++program) {
                renumber(design_.subprograms_[program]);
            }
            renumber(second.program->program);
        }
        second.program->program.name
            = "$subprogram_" + std::to_string(*reserved);
        trace_shared("new id=" + std::to_string(*reserved) + " ops="
            + std::to_string(second.program->program.operations.size())
            + " drivers="
            + std::to_string(second.program->program.driver_regions.size())
            + " slot_drivers="
            + std::to_string(second.program->slot_drivers.size())
            + " recursive key=" + key.debug_text());
        design_.subprograms_[*reserved] = std::move(second.program->program);
        design_.subprogram_records_[*reserved] = record(*second.program);
        return reserved;
    }
    // The second lowering describes another program: it is lowered once
    // more as the first time, its recursive calls in line.
    trace_shared("recursive differs key=" + key.debug_text());
    discard(first_program);
    design_.subprogram_keys_.at(key) = ElaboratedDesign::SubprogramKey { };
    auto third = lower();
    if (!third.program) {
        return std::nullopt;
    }
    return publish(std::move(*third.program), true);
}

std::optional<Lowerer::HirSharedSubprogram>
Lowerer::lower_hir_shared_subprogram(
    const HirCallableFrame& frame, const CallableKey& key,
    const bool protected_slots)
{
    const auto refuse = [&](const std::string_view reason)
        -> std::optional<HirSharedSubprogram> {
        if (support::trace_enabled(support::TraceChannel::hir_frames)) {
            const auto declaration
                = specialized_hir_unit_->find_declaration(frame.declaration);
            trace_shared("refused " + std::string { reason } + " name="
                + (declaration && declaration->vhdl != nullptr
                        ? declaration->vhdl->name
                        : declaration && declaration->systemverilog != nullptr
                        ? declaration->systemverilog->name
                        : frame.debug_name)
                + " key=" + key.debug_text());
        }
        return std::nullopt;
    };
    // A refusal for what the body (with its callees) does: every body
    // that would run it in line is refused for it too.
    const auto refuse_content = [&](const std::string_view reason)
        -> std::optional<HirSharedSubprogram> {
        design_.subprogram_keys_.at(key).content_refused
            = true;
        return refuse(reason);
    };
    // A refusal of the per-specialization key of a module function: calls
    // key the program by the occurrence (hir_shared_subprogram).
    const auto refuse_instance = [&](const std::string_view reason)
        -> std::optional<HirSharedSubprogram> {
        design_.subprogram_keys_.at(key).instance_refused = true;
        return refuse(reason);
    };
    // A refusal of container slots: calls key the program by the object
    // (hir_shared_subprogram).
    const auto refuse_slots = [&](const std::string_view reason)
        -> std::optional<HirSharedSubprogram> {
        design_.subprogram_keys_.at(key).slots_refused = true;
        return refuse(reason);
    };
    const auto caller_interface = hir_shared_frame_interface(frame);
    if (!caller_interface) {
        return refuse("interface");
    }
    // A diagnostic while the body lowers is reported again where the body
    // lowers in the process.
    std::vector<Diagnostic> diagnostics;
    Lowerer child(design_, signals_, read_only_signals_, string_objects_,
        read_only_string_objects_, container_objects_,
        read_only_container_objects_, diagnostics);
    child.set_specialized_hir_unit(specialized_hir_unit_);
    child.vhdl_standard_ = vhdl_standard_;
    child.vhdl_wide_integer_ = vhdl_wide_integer_;
    child.systemverilog_standard_ = systemverilog_standard_;
    child.unit_callable_body_scope_ = unit_callable_body_scope_;
    child.ancestor_systemverilog_specializations_
        = ancestor_systemverilog_specializations_;
    child.container_declaration_bindings_ = container_declaration_bindings_;
    child.occurrence_ = occurrence_;
    child.hir_vhdl_declaration_signals_ = hir_vhdl_declaration_signals_;
    child.set_systemverilog_interface_tables(
        systemverilog_interface_handles_.get(),
        systemverilog_interface_types_.get(),
        systemverilog_instance_units_.get(),
        systemverilog_interface_exports_,
        systemverilog_design_element_instances_);
    child.systemverilog_interface_handle_index_
        = systemverilog_interface_handle_index_;
    child.occurrence_interface_tables_ = occurrence_interface_tables_;
    child.shared_vhdl_lowering_index_ = shared_vhdl_lowering_index_;
    child.disable_target_labels_ = disable_target_labels_;
    child.disable_declared_labels_ = disable_declared_labels_;
    child.hierarchical_reference_retry_ = hierarchical_reference_retry_;
    child.systemverilog_program_owner_ = systemverilog_program_owner_;
    child.share_package_storage(*this);
    child.language_ = language_;
    child.hierarchy_ = hierarchy_;
    child.hir_process_scope_ = hir_process_scope_;
    child.hir_debug_root_scope_ = hir_debug_root_scope_;
    child.process_kind_ = process_kind_;
    child.process_.name = process_.name;
    child.process_.scheduling_domain = process_.scheduling_domain;
    child.hir_shared_child_ = true;
    child.hir_shared_nesting_ = hir_shared_nesting_;

    // The frame again, its interface in registers of the program, allocated
    // first and in frame order.
    HirCallableFrame adopted = frame;
    // Its signal formals are the program's slots, in slot order (REPLAN R3:
    // each invocation binds them, emit_hir_shared_invocation); a slot's
    // declaration facts are those of this call's actual (every call sharing
    // the key binds a signal of that shape).
    const auto operands = hir_frame_signal_operands(frame);
    if (!operands) {
        return refuse("formals signal actual");
    }
    {
        std::uint32_t slot { };
        for (std::size_t index { }; index < frame.formals.size(); ++index) {
            const auto found = adopted.signal_formals.find(
                frame.formals[index].value());
            if (found == adopted.signal_formals.end()) {
                continue;
            }
            const auto bound = runtime::simir::SignalRef::slot(
                runtime::simir::SignalSlot { slot });
            found->second.signal = bound;
            if (frame.profile_formals.size() == frame.formals.size()
                && frame.profile_formals[index] != frame.formals[index]) {
                if (const auto alias = adopted.signal_formals.find(
                        frame.profile_formals[index].value());
                    alias != adopted.signal_formals.end()) {
                    alias->second.signal = bound;
                }
            }
            child.hir_signal_slot_representatives_.push_back(
                hir_signal_info_id((*operands)[slot]));
            ++slot;
        }
    }
    std::unordered_map<std::uint32_t, std::uint32_t> packed;
    std::unordered_map<std::uint32_t, std::uint32_t> strings;
    std::unordered_map<std::uint32_t, std::uint32_t> containers;
    const auto adopt = [&](const SubprogramRegisterKind kind,
                           const std::uint32_t id) -> std::uint32_t {
        switch (kind) {
        case SubprogramRegisterKind::packed: {
            const auto [entry, inserted] = packed.try_emplace(id, 0U);
            if (inserted) {
                entry->second = child.allocate_register(
                    register_width(id), register_domain(id));
            }
            return entry->second;
        }
        case SubprogramRegisterKind::string: {
            const auto [entry, inserted] = strings.try_emplace(id, 0U);
            if (inserted) {
                entry->second = child.allocate_string_register();
            }
            return entry->second;
        }
        case SubprogramRegisterKind::container: {
            const auto [entry, inserted] = containers.try_emplace(id, 0U);
            if (inserted) {
                entry->second = child.allocate_container_register(
                    process_.container_register_types[id]);
            }
            return entry->second;
        }
        }
        return id;
    };
    std::vector<SubprogramCopy> interface;
    for (const auto& entry : *caller_interface) {
        interface.push_back({ entry.kind, entry.out, 0U,
            adopt(entry.kind, entry.callee) });
    }
    if (frame.type.container) {
        adopted.container_result = adopt(SubprogramRegisterKind::container,
            *frame.container_result);
        if (frame.container_result_default) {
            adopted.container_result_default = adopt(
                SubprogramRegisterKind::container,
                *frame.container_result_default);
        }
    } else if (frame.type.string) {
        adopted.string_result
            = adopt(SubprogramRegisterKind::string, frame.string_result);
        if (frame.vhdl_string_result_bounds) {
            adopted.vhdl_string_result_bounds = HirVhdlStringFormalBounds {
                adopt(SubprogramRegisterKind::packed,
                    frame.vhdl_string_result_bounds->left),
                adopt(SubprogramRegisterKind::packed,
                    frame.vhdl_string_result_bounds->descending),
                std::nullopt };
        }
    } else if (frame.function) {
        adopted.result = adopt(SubprogramRegisterKind::packed, frame.result);
    }
    const std::unordered_set<RegisterId> invocation_registers(
        frame.invocation_registers.begin(), frame.invocation_registers.end());
    for (std::size_t index { }; index < frame.arguments.size(); ++index) {
        if (!frame.argument_is_container.empty()
            && frame.argument_is_container[index]) {
            adopted.container_arguments[index] = adopt(
                SubprogramRegisterKind::container,
                frame.container_arguments[index]);
            if (frame.container_output_defaults[index]) {
                adopted.container_output_defaults[index] = adopt(
                    SubprogramRegisterKind::container,
                    *frame.container_output_defaults[index]);
            }
        } else if (frame.argument_is_string[index]) {
            adopted.string_arguments[index] = adopt(
                SubprogramRegisterKind::string,
                frame.string_arguments[index]);
            // A procedure's STRING formal also holds a packed register of
            // its frame, which no copy fills.
            if (invocation_registers.contains(frame.arguments[index])) {
                adopted.arguments[index] = adopt(
                    SubprogramRegisterKind::packed, frame.arguments[index]);
            }
        } else {
            adopted.arguments[index] = adopt(
                SubprogramRegisterKind::packed, frame.arguments[index]);
        }
    }
    if (frame.vhdl_protected_receiver) {
        adopted.vhdl_protected_receiver = adopt(
            SubprogramRegisterKind::packed, *frame.vhdl_protected_receiver);
    }
    if (frame.class_receiver) {
        adopted.class_receiver
            = adopt(SubprogramRegisterKind::packed, *frame.class_receiver);
    }
    // The body's copy of the access value is the program's own.
    adopted.vhdl_protected_index.reset();
    // An element constraint's bounds are values in the program: its
    // expressions are the caller's (hir_shared_subprogram_key keys them).
    for (auto& [formal, constraints] : adopted.vhdl_formal_element_constraints) {
        for (auto& constraint : constraints) {
            for (auto& range : constraint.constraints) {
                if (!range.left && range.left_expression) {
                    range.left = hir_constant_integer(*range.left_expression);
                }
                if (!range.right && range.right_expression) {
                    range.right = hir_constant_integer(*range.right_expression);
                }
            }
        }
    }
    // A LINE formal's view and bounds are the program's interface
    // registers, owned by its frame (allocate_hir_vhdl_line_frame_bounds).
    for (std::size_t index { }; index < frame.arguments.size(); ++index) {
        if (!frame.argument_is_string[index]) {
            continue;
        }
        const auto line = hir_vhdl_line_bounds_.find(frame.string_arguments[index]);
        if (line == hir_vhdl_line_bounds_.end() || !line->second.handle) {
            continue;
        }
        const auto view = adopted.string_arguments[index];
        child.hir_vhdl_line_bounds_.insert_or_assign(view,
            HirVhdlStringFormalBounds {
                adopt(SubprogramRegisterKind::packed, line->second.left),
                adopt(SubprogramRegisterKind::packed, line->second.descending),
                adopt(SubprogramRegisterKind::packed, *line->second.handle),
            });
        child.hir_vhdl_line_view_owners_.insert_or_assign(view, std::size_t { 0U });
    }
    // A shaped formal's value is the program's interface container.
    for (auto& [formal, local] : adopted.vhdl_shaped_formals) {
        local.container
            = adopt(SubprogramRegisterKind::container, local.container);
    }
    for (auto& [formal, bounds] : adopted.vhdl_string_formal_bounds) {
        bounds.left = adopt(SubprogramRegisterKind::packed, bounds.left);
        bounds.descending
            = adopt(SubprogramRegisterKind::packed, bounds.descending);
    }
    // Every invocation register is part of the interface: a frame with
    // others (statics, shaped formals) is no frame to share.
    adopted.invocation_registers.clear();
    adopted.invocation_strings.clear();
    adopted.invocation_containers.clear();
    for (const auto id : frame.invocation_registers) {
        const auto found = packed.find(id);
        if (found == packed.end()) {
            return refuse("invocation register");
        }
        adopted.invocation_registers.push_back(found->second);
    }
    for (const auto id : frame.invocation_strings) {
        const auto found = strings.find(id);
        if (found == strings.end()) {
            return refuse("invocation string");
        }
        adopted.invocation_strings.push_back(found->second);
    }
    for (const auto id : frame.invocation_containers) {
        const auto found = containers.find(id);
        if (found == containers.end()) {
            return refuse("invocation container");
        }
        adopted.invocation_containers.push_back(found->second);
    }
    if (!frame.body_registers.empty()
        || !frame.body_string_registers.empty()) {
        return refuse("body registers");
    }
    adopted.invocation_identity = child.next_callable_invocation_identity_++;
    adopted.invocation_push_sites.clear();
    adopted.call_sites.clear();
    adopted.return_jumps.clear();
    adopted.target.reset();
    adopted.queued = false;
    adopted.lowered = false;
    adopted.snapshot_complete = false;
    adopted.shared_decided = true;
    adopted.shared_subprogram.reset();

    // A nested frame's enclosing activations (REPLAN R4 static link): each
    // register they make visible is a window register of the program, and
    // each enclosing frame is there again with those registers, lowered (it
    // is never called from the program): the body names the enclosing
    // objects through them as a body lowered in place names the enclosing
    // frame's registers (IEEE 1076-2008 12.1).
    std::vector<HirCallableFrame> enclosing;
    if (frame.enclosing_callable_invocation_identity) {
        const auto plan = hir_shared_window_plan(frame);
        if (!plan) {
            return refuse("environment enclosing " + hir_shared_window_refusal_);
        }
        if (support::trace_enabled(support::TraceChannel::hir_frames)) {
            std::string text = "windows " + std::to_string(plan->windows.size());
            const auto name = [&](const std::uint32_t key) {
                const auto declaration = specialized_hir_unit_->find_declaration(
                    semantic::DeclarationId::from_index(key));
                return declaration && declaration->vhdl != nullptr
                    ? std::string { declaration->vhdl->name }
                    : std::to_string(key);
            };
            for (const auto& level : plan->levels) {
                text += " |";
                for (const auto& entry : level.packed) {
                    text += " " + name(entry.first);
                }
                for (const auto& entry : level.strings) {
                    text += " $" + name(entry.first);
                }
                for (const auto& entry : level.shaped) {
                    text += " @" + name(entry.first);
                }
                for (const auto& entry : level.string_bounds) {
                    text += " ^" + name(entry.first);
                }
            }
            trace_shared(text + " key=" + key.debug_text());
        }
        std::vector<std::uint32_t> window_registers;
        window_registers.reserve(plan->windows.size());
        for (const auto& window : plan->windows) {
            std::uint32_t own { };
            std::uint32_t width { };
            switch (window.kind) {
            case SubprogramRegisterKind::packed:
                own = child.allocate_register(
                    register_width(window.reg), register_domain(window.reg));
                width = register_width(window.reg)
                        <= std::numeric_limits<std::uint32_t>::max()
                    ? static_cast<std::uint32_t>(register_width(window.reg))
                    : 0U;
                break;
            case SubprogramRegisterKind::string:
                own = child.allocate_string_register();
                break;
            case SubprogramRegisterKind::container:
                own = child.allocate_container_register(
                    process_.container_register_types[window.reg]);
                break;
            }
            window_registers.push_back(own);
            child.process_.windows.push_back({ window.kind, own, width });
        }
        const auto mapped = [&](const SubprogramRegisterKind kind,
                                const std::uint32_t reg) {
            return window_registers[plan->window_of.at(
                HirWindowPlan::slot(kind, reg))];
        };
        for (std::size_t level { }; level < plan->ancestors.size(); ++level) {
            const auto& entries = plan->levels[level];
            HirCallableFrame copy = hir_callable_frames_[plan->ancestors[level]];
            copy.body_registers.clear();
            for (const auto& [declaration, reg] : entries.packed) {
                copy.body_registers.emplace(declaration,
                    mapped(SubprogramRegisterKind::packed, reg));
            }
            copy.body_string_registers.clear();
            for (const auto& [declaration, reg] : entries.strings) {
                copy.body_string_registers.emplace(declaration,
                    mapped(SubprogramRegisterKind::string, reg));
            }
            for (const auto& [declaration, reg] : entries.shaped) {
                copy.vhdl_shaped_formals.at(declaration).container
                    = mapped(SubprogramRegisterKind::container, reg);
            }
            for (const auto& [declaration, bounds] : entries.string_bounds) {
                auto& own = copy.vhdl_string_formal_bounds.at(declaration);
                own.left = mapped(SubprogramRegisterKind::packed, bounds.left);
                own.descending
                    = mapped(SubprogramRegisterKind::packed, bounds.descending);
                if (bounds.handle) {
                    own.handle
                        = mapped(SubprogramRegisterKind::packed, *bounds.handle);
                }
            }
            // The program's LINE windows designate through its own window
            // registers.
            for (const auto& [reg, bounds] : entries.line_bounds) {
                HirVhdlStringFormalBounds own;
                own.left = mapped(SubprogramRegisterKind::packed, bounds.left);
                own.descending
                    = mapped(SubprogramRegisterKind::packed, bounds.descending);
                if (bounds.handle) {
                    own.handle
                        = mapped(SubprogramRegisterKind::packed, *bounds.handle);
                }
                child.hir_vhdl_line_bounds_.insert_or_assign(
                    mapped(SubprogramRegisterKind::string, reg), own);
            }
            // Its interface registers are the enclosing lowering's: none of
            // this program's.
            copy.arguments.clear();
            copy.string_arguments.clear();
            copy.container_arguments.clear();
            copy.container_output_defaults.clear();
            copy.argument_is_string.clear();
            copy.argument_is_container.clear();
            copy.invocation_registers.clear();
            copy.invocation_strings.clear();
            copy.invocation_containers.clear();
            copy.invocation_push_sites.clear();
            copy.call_sites.clear();
            copy.return_jumps.clear();
            copy.target.reset();
            copy.container_result.reset();
            copy.container_result_default.reset();
            copy.queued = false;
            copy.lowered = true;
            copy.snapshot_complete = true;
            copy.shared_decided = true;
            copy.shared_subprogram.reset();
            enclosing.push_back(std::move(copy));
        }
    }

    // The program: call the body, then return to the invoking process.
    child.push_hir_callable_frame(std::move(adopted));
    child.hir_callable_indices_.emplace(frame.memo_key, 0U);
    if (!enclosing.empty()) {
        // Each enclosing frame names the next as its own enclosing one.
        for (auto& copy : enclosing) {
            copy.invocation_identity = child.next_callable_invocation_identity_++;
        }
        child.hir_callable_frames_.front().enclosing_callable_invocation_identity
            = enclosing.front().invocation_identity;
        for (std::size_t level { }; level < enclosing.size(); ++level) {
            enclosing[level].enclosing_callable_invocation_identity
                = level + 1U < enclosing.size()
                ? std::optional { enclosing[level + 1U].invocation_identity }
                : std::nullopt;
            child.push_hir_callable_frame(std::move(enclosing[level]));
        }
    }
    child.process_.operations.emplace_back(runtime::simir::Call {
        0U, 1U, { } });
    child.process_.operations.emplace_back(ReturnSubprogram { });
    child.hir_callable_frames_.front().call_sites.push_back(0U);
    // The body is the program's frame 1 in its call-frame map, which a
    // debugger reads the frames of the program's invocations by
    // (runtime::simir::shared_program_body_frame).
    if (child.hir_call_frame_number(0U)
        != runtime::simir::shared_program_body_frame) {
        return refuse("body frame number");
    }
    child.hir_callable_frames_.front().queued = true;
    child.pending_hir_callables_.push_back(0U);
    bool child_lowered { };
    {
        // The lowering caches hold for the child's lowering, as for a
        // process's (an expression's subtype is otherwise recomputed at
        // every use).
        [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
            child
        };
        child_lowered = child.lower_pending_hir_callables();
    }
    if (!child_lowered) {
        return refuse_content("lowering");
    }
    if (child.hir_shared_child_poisoned_) {
        return refuse_content("callee");
    }
    if (!diagnostics.empty()) {
        return refuse_content("diagnostics");
    }
    // A lowering that needed a slot's identity (hir_identity_signal): the
    // body lowers in each process, bound to its actuals there.
    if (child.hir_contextual_refusal_) {
        return refuse("contextual " + *child.hir_contextual_refusal_);
    }
    // A slot that reached an operation without a refusal (an operand copied
    // from a binding into a field the engines read as a design signal).
    if (!operands->empty()) {
        if (const auto kind = contextual_operation_slot(
                child.process_.operations)) {
            return refuse("contextual operation " + *kind);
        }
    }
    // An interface method's program runs on every instance of its
    // specialization (hir_shared_subprogram_key): it names no object of the
    // instance a call runs on (its variables and nets, IEEE 1800-2023 25.7),
    // nor any other design storage, until those are slots the invocation
    // binds (REPLAN R4 SV 2b). So does a module function's
    // per-specialization program (owner 12-10, C2): one naming more of its
    // instance (its variables, nets, ports, static storage, a hierarchical
    // name, the instance's path in %m, or a program of the instance) is
    // keyed by the occurrence instead.
    const bool specialization_program
        = key.starts_with(CallableKey::Part::module_specialization_body);
    // The lowered-body cache does not keep a program that resolved a name
    // by hierarchy path (REPLAN R8, audit C2).
    if (hir_shared_nesting_ != nullptr && hir_shared_nesting_->recording != nullptr
        && (!child.hierarchical_marks_.empty() || child.hierarchical_reference_used_
            || child.hierarchical_signal_reference_used_
            || child.hierarchical_reference_missed_ || child.hir_external_name_uses_ != 0U)) {
        hir_shared_nesting_->recording->resolved_by_path = true;
    }
    if (specialization_program) {
        if (!child.hierarchical_marks_.empty()
            || child.hierarchical_reference_used_
            || child.hierarchical_signal_reference_used_
            || child.hierarchical_reference_missed_) {
            return refuse_instance("instance hierarchical name");
        }
        if (child.hir_instance_path_uses_ != 0U) {
            return refuse_instance("instance path");
        }
        for (const auto& operation : child.process_.operations) {
            const auto* const invoke
                = runtime::simir::operation_get_if<runtime::simir::InvokeSubprogram>(
                    &operation);
            if (invoke != nullptr
                && (invoke->callee >= design_.subprogram_records_.size()
                    || !design_.subprogram_records_[invoke->callee]
                            .instance_independent
                    || !invoke->containers.empty())) {
                return refuse_instance("instance program");
            }
        }
    }
    if (!frame.interface_receiver.empty() || specialization_program) {
        const auto refuse_object = [&](const std::string_view reason) {
            return specialization_program ? refuse_instance(reason)
                                          : refuse_content(reason);
        };
        if (!child.hierarchical_marks_.empty()) {
            return refuse_object("interface object read");
        }
        const auto names_storage = [](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            using namespace runtime::simir;
            bool named { };
            if constexpr (requires { op.object; }) {
                using Field = std::decay_t<decltype(op.object)>;
                if constexpr (std::is_same_v<Field, ContainerRef>) {
                    named = !op.object.is_slot();
                } else if constexpr (std::is_same_v<Field, ContainerObjectId>
                    || std::is_same_v<Field, StringObjectId>) {
                    named = true;
                }
            }
            if constexpr (requires { op.memory; }) {
                named = named
                    || std::is_same_v<std::decay_t<decltype(op.memory)>,
                        ContainerObjectId>;
            }
            if constexpr (std::is_same_v<T, FileBinaryRead>) {
                named = named
                    || op.target_kind == FileBinaryTargetKind::container_object;
            }
            if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                for (const auto& operand : op.containers) {
                    named = named || !operand.is_slot();
                }
            }
            return named;
        };
        for (auto& operation : child.process_.operations) {
            bool signal { };
            if (!remap_operation_signals(
                    operation,
                    [&signal](runtime::simir::SignalId&) {
                        signal = true;
                        return true;
                    },
                    std::nullopt)
                || signal) {
                return refuse_object("interface object signal");
            }
            if (visit_operation(names_storage, operation)) {
                return refuse_object("interface object storage");
            }
        }
    }
    // A program that does more than compute stays in the process.
    // The design storage of every protected object's heap (and of every
    // shared variable's heap).
    std::unordered_set<ContainerObjectId> heap_storage;
    for (const auto& [heap_key, object] : design_.vhdl_shared_heap_storage_) {
        heap_storage.insert(object);
    }
    // The heaps the program loads from that storage itself: a protected
    // method's (load_hir_vhdl_protected_heaps), written back before it
    // returns. Only those are the program's own; another heap is the
    // invoking process's state.
    std::unordered_map<ContainerRegisterId, ContainerObjectId> loaded_heaps;
    for (const auto& operation : child.process_.operations) {
        if (const auto* read
            = runtime::simir::operation_get_if<runtime::simir::ReadContainerObject>(
                &operation);
            read != nullptr && !read->object.is_slot()
            && heap_storage.contains(read->object.id())) {
            loaded_heaps.emplace(read->destination, read->object.id());
        }
    }
    std::unordered_set<ContainerObjectId> program_heap_storage;
    // A heap the program allocates in that is no design storage: the
    // invoking process's heap of an access type. One declared in the
    // protected type body of the object a method runs on, or in the
    // subprogram itself, is named nowhere else (IEEE 1076-2008 12.1, 12.3):
    // only the formals, the result, the enclosing activations and the
    // object's private variables could hold a value of it past the
    // activation. When none can, no value of the type outlives the
    // activation, and each activation allocates in a heap of its own (its
    // registers start empty, InvokeSubprogram).
    std::unordered_set<std::uint32_t> activation_heaps;
    for (const auto& [type, heap] : child.hir_vhdl_access_heaps_) {
        const auto objects = loaded_heaps.find(heap.objects);
        const auto handles = loaded_heaps.find(heap.issued_handles);
        if (!heap.shared_objects && objects == loaded_heaps.end()
            && handles == loaded_heaps.end()) {
            activation_heaps.insert(type);
            continue;
        }
        // A shared variable's heap is also the process's (loaded when it
        // resumes, stored before it suspends): a program would leave the
        // process's copy stale.
        if (heap.shared_objects || objects == loaded_heaps.end()
            || handles == loaded_heaps.end()) {
            return refuse_content("side state access heap");
        }
        program_heap_storage.insert(objects->second);
        program_heap_storage.insert(handles->second);
    }
    // A heap of an access type declared outside the subprogram (in a
    // package, an architecture, a process) is that type's one collection
    // (IEEE 1076-2008 5.4.1): the invoker's, whose objects the formals and
    // the invoker's variables designate. The program takes it from the
    // invocation, in and out (emit_hir_shared_invocation), as a LINE heap.
    // Not when the program also runs a protected method that loads a heap
    // of the type from an object's storage (directly or through the programs
    // it invokes): the invoker may be a method on that object, whose heap
    // the program would then hold twice (a copy taken from the invoker and
    // one the method loads), each missing the other's allocations. Such a
    // program stays in line, as before.
    std::unordered_map<ContainerObjectId, std::uint32_t> storage_types;
    for (const auto& [heap_key, object] : design_.vhdl_shared_heap_storage_) {
        storage_types.emplace(object, std::get<1>(heap_key));
    }
    std::unordered_map<SubprogramId, std::unordered_set<std::uint32_t>> program_heap_types;
    const auto loaded_types = [&](const auto& self,
                                  const auto& operations,
                                  const std::vector<ElaboratedDesign::ProtectedSlotSource>* slots,
                                  std::unordered_set<std::uint32_t>& types) -> void {
        if (slots != nullptr) {
            for (const auto& slot : *slots) {
                if (slot.heap_type) {
                    types.insert(*slot.heap_type);
                }
            }
        }
        for (const auto& operation : operations) {
            if (const auto* read
                = runtime::simir::operation_get_if<runtime::simir::ReadContainerObject>(
                    &operation);
                read != nullptr && !read->object.is_slot()) {
                if (const auto found = storage_types.find(read->object.id());
                    found != storage_types.end()) {
                    types.insert(found->second);
                }
                continue;
            }
            const auto* invoke
                = runtime::simir::operation_get_if<runtime::simir::InvokeSubprogram>(&operation);
            if (invoke == nullptr || invoke->callee >= design_.subprograms_.size()
                || invoke->callee >= design_.subprogram_records_.size()) {
                continue;
            }
            auto [entry, inserted] = program_heap_types.try_emplace(invoke->callee);
            if (inserted) {
                std::unordered_set<std::uint32_t> callee_types;
                self(self, design_.subprograms_[invoke->callee].operations,
                    &design_.subprogram_records_[invoke->callee].container_slots,
                    callee_types);
                program_heap_types[invoke->callee] = std::move(callee_types);
            }
            const auto& callee_types = program_heap_types.at(invoke->callee);
            types.insert(callee_types.begin(), callee_types.end());
        }
    };
    std::unordered_set<std::uint32_t> method_heap_types;
    loaded_types(loaded_types, child.process_.operations, nullptr, method_heap_types);
    std::vector<std::uint32_t> caller_heaps;
    for (const auto type : activation_heaps) {
        if (!hir_activation_heap_local(frame, type)) {
            if (method_heap_types.contains(type)) {
                return refuse_content("side state access heap method reentry");
            }
            caller_heaps.push_back(type);
        }
    }
    std::ranges::sort(caller_heaps);
    for (const auto type : caller_heaps) {
        activation_heaps.erase(type);
    }
    if (!activation_heaps.empty()) {
        if (const auto reason = hir_activation_heap_refusal(
                frame, child, activation_heaps)) {
            return refuse_content(
                "side state access heap " + std::string { *reason });
        }
    }
    if (child.hir_vhdl_access_reclaimed_) {
        return refuse_content("side state access reclamation");
    }
    // The LINE heap a program names is the invoking process's (its LINE
    // objects designate objects there, IEEE 1076-2008 5.4.1, 16.4): its
    // containers are the interface's last copies, in and out
    // (emit_hir_shared_invocation appends the caller's).
    if (child.hir_vhdl_line_heap_) {
        const auto& heap = *child.hir_vhdl_line_heap_;
        for (const auto container : { heap.texts, heap.lefts, heap.descendings }) {
            interface.push_back(
                { SubprogramRegisterKind::container, true, 0U, container });
        }
    }
    for (const auto type : caller_heaps) {
        const auto& heap = child.hir_vhdl_access_heaps_.at(type);
        for (const auto container : { heap.objects, heap.issued_handles }) {
            interface.push_back(
                { SubprogramRegisterKind::container, true, 0U, container });
        }
    }
    if (!child.hir_static_storage_signals_.empty()) {
        return refuse_content("side state static storage");
    }
    if (!child.generated_processes_.empty()
        || !child.readonly_signal_write_operations_.empty()
        || child.virtual_interface_reads_ != 0U
        || !child.hir_virtual_interface_writes_.empty()
        || !child.procedural_continuous_assignments_.empty()
        || !child.pending_monitor_drivers_.empty()
        || !child.process_.static_sensitivity.empty()
        || !child.process_.static_trigger_regions.empty()) {
        return refuse_content("side state");
    }
    // The private variables of the protected objects the program's method
    // frames run on, and those objects' heaps, are the only design objects
    // it writes (a method's effect, IEEE 1076-2008 5.6.2).
    std::unordered_set<ContainerObjectId> protected_storage
        = std::move(program_heap_storage);
    for (const auto& lowered : child.hir_callable_frames_) {
        for (const auto& member : lowered.vhdl_protected_members) {
            protected_storage.insert(member.storage);
        }
    }
    // A VHDL variable held in design storage that a program can name is a
    // shared variable (a package's, 6.4.2.4; a process's variables are its
    // registers, and static storage refused above): a blocking write of it
    // is the same update whichever process runs the program.
    const bool vhdl = language_ == frontend::Language::Vhdl2008;
    // So is the support storage of a package file object or constant (its
    // open flag and handle, its initialized flag and value), design-wide.
    const auto package_object = [&](const ContainerObjectId object) {
        return vhdl && child.hir_vhdl_package_support_objects_.contains(object);
    };
    for (const auto& operation : child.process_.operations) {
        const bool computes = visit_operation(
            [&protected_storage, &package_object, vhdl](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                using namespace runtime::simir;
                if constexpr (std::is_same_v<T, WriteContainerObject>
                    || std::is_same_v<T, WriteContainerObjectElement>) {
                    // A slot (REPLAN R4) is the private variable of the
                    // object the method runs on, bound per activation: the
                    // program's own.
                    const auto object = direct_object(op.object);
                    return !object || protected_storage.contains(*object)
                        || (package_object(*object) && !op.nonblocking
                            && !op.transaction_signal);
                }
                if constexpr (std::is_same_v<T, WriteContainerObjectString>) {
                    return protected_storage.contains(op.object)
                        || (package_object(op.object) && !op.nonblocking);
                }
                if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteBlockingDynamicSlice>
                    || std::is_same_v<T, WriteBlockingDynamicPartSlice>) {
                    return vhdl;
                }
                // A VHDL procedure drives only its signal parameters (IEEE
                // 1076-2008 10.5.2.1 c, 4.2.2.3): through a slot, the
                // invoking process's driver of the signal each call binds
                // (slot_drivers).
                if constexpr (slot_signal_write_v<T>) {
                    return vhdl && op.signal.is_slot();
                }
                // A VHDL procedure's wait statement, and STD.ENV's STOP and
                // FINISH, suspend or end the process calling it (IEEE
                // 1076-2008 10.2, 16.5): the invoking process suspends inside
                // the program and resumes there (the activations live with
                // the process). A wait names only signals the program may
                // read.
                if constexpr (std::is_same_v<T, WaitFor>
                    || std::is_same_v<T, WaitForever>
                    || std::is_same_v<T, WaitOn>
                    || std::is_same_v<T, Pause>
                    || std::is_same_v<T, Stop>) {
                    return vhdl;
                }
                // A signal operation only reads (the writes, forces and
                // driver queries are the caller's process's own); no
                // design object is written.
                if constexpr (operation_group_contains_v<T,
                                  SignalOperationGroup>) {
                    return std::is_same_v<T, ReadSignal>
                        || std::is_same_v<T, SignalEvent>
                        || std::is_same_v<T, SignalLastValue>
                        || std::is_same_v<T, SignalLastEvent>
                        || std::is_same_v<T, SignalActive>
                        || std::is_same_v<T, SignalLastActive>
                        || std::is_same_v<T, ReadSimulationTime>;
                } else if constexpr (operation_group_contains_v<T,
                                         ClassOperationGroup>) {
                    // A class object's properties (and a class's static
                    // ones) are the design's, reached through a handle
                    // (IEEE 1800-2023 8.4, 8.9): the same update whichever
                    // process runs the program. An allocation draws the
                    // object's seed from the calling thread (18.14.1) and a
                    // method call may block or name the calling process.
                    return std::is_same_v<T, ClassPropertyRead>
                        || std::is_same_v<T, ClassPropertyWrite>
                        || std::is_same_v<T, ClassPropertyContainerRead>
                        || std::is_same_v<T, ClassPropertyContainerWrite>
                        || std::is_same_v<T, ClassStaticPropertyRead>
                        || std::is_same_v<T, ClassStaticPropertyWrite>;
                } else if constexpr (std::is_same_v<T, SvaOperation>) {
                    // Its site (an assertion control site, a monitor) is a
                    // number in the lowering process's tables
                    // (lower_assertion_control_read): the program's own
                    // numbering names nothing of the invoking process
                    // (IEEE 1800-2023 20.11 controls, 16.14 monitors).
                    return false;
                } else {
                    return !operation_group_contains_v<T,
                               SchedulingOperationGroup>
                        && !std::is_same_v<T, Pause>
                        && !std::is_same_v<T, Stop>
                        && !std::is_same_v<T, WriteStringObject>
                        && !std::is_same_v<T, WriteContainerObject>
                        && !std::is_same_v<T, WriteContainerObjectElement>
                        && !std::is_same_v<T, WriteContainerObjectString>;
                }
            },
            operation);
        if (!computes) {
            // (hir-frames: the design object a write names.)
            const auto object = visit_operation(
                [](const auto& op) -> std::optional<ContainerObjectId> {
                    if constexpr (requires { op.object; }) {
                        using Field = std::decay_t<decltype(op.object)>;
                        if constexpr (std::is_same_v<Field, ContainerObjectId>
                            || std::is_same_v<Field,
                                runtime::simir::ContainerRef>) {
                            return direct_object(op.object);
                        }
                    }
                    return std::nullopt;
                },
                operation);
            return refuse_content(std::string { "operation " }
                + visit_operation(
                    [](const auto& op) { return typeid(op).name(); },
                    operation)
                + (object && *object < design_.container_objects_.size()
                        ? " object=" + design_.container_objects_[*object].name
                        : std::string { }));
        }
    }
    // Its writes (a VHDL program's shared variables) are each invoking
    // process's (emit_hir_shared_invocation), with those of the programs it
    // invokes.
    std::vector<SlotDriverRegion> slot_drivers;
    auto driver_regions = elaboration_detail::collect_driver_regions(
        child.process_, child.register_widths_, design_.signals_,
        &slot_drivers);
    driver_regions.insert(driver_regions.end(),
        child.hir_invoked_driver_regions_.begin(),
        child.hir_invoked_driver_regions_.end());
    // (Each region once: a program's list joins its callees' lists, so
    // repeats would grow with the call paths, not the signals.)
    elaboration_detail::unique_driver_regions(driver_regions);
    // (What the programs it invokes drive through its own slots.)
    slot_drivers.insert(slot_drivers.end(),
        child.hir_slot_driver_regions_.begin(),
        child.hir_slot_driver_regions_.end());
    if ((!driver_regions.empty() || !slot_drivers.empty())
        && language_ != frontend::Language::Vhdl2008) {
        return refuse_content("drivers");
    }
    // The object the method runs on, its private protected objects and
    // their heaps, reached through container slots (REPLAN R4): the body
    // lowered for this call's object names those storages; every
    // invocation binds its own object's (emit_hir_shared_invocation).
    std::vector<ElaboratedDesign::ProtectedSlotSource> container_slots;
    if (protected_slots) {
        auto slots = hir_vhdl_protected_slots(frame);
        if (!slots) {
            return refuse_slots("protected slots");
        }
        std::unordered_map<ContainerObjectId, std::uint32_t> slot_of;
        for (std::size_t index { }; index < slots->size(); ++index) {
            slot_of.try_emplace((*slots)[index].storage,
                static_cast<std::uint32_t>(index));
        }
        // A body naming the object otherwise than as the object its frame
        // runs on (by a name, or by its path) would name this object in
        // every invocation.
        for (const auto anchor : child.hir_protected_object_identities_) {
            if (slot_of.contains(anchor)) {
                return refuse_slots("protected object identity");
            }
        }
        const auto slot = [&](runtime::simir::ContainerRef& ref) {
            if (ref.is_slot()) {
                return;
            }
            if (const auto found = slot_of.find(ref.id());
                found != slot_of.end()) {
                ref = runtime::simir::ContainerRef::slot(
                    runtime::simir::ContainerSlot { found->second });
            }
        };
        std::optional<ContainerObjectId> unslotted;
        for (std::size_t at { }; at < child.process_.operations.size(); ++at) {
            auto& operation = child.process_.operations[at];
            visit_operation(
                [&](auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    using namespace runtime::simir;
                    if constexpr (std::is_same_v<T, ReadContainerObject>
                        || std::is_same_v<T, WriteContainerObject>) {
                        slot(op.object);
                    } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                        for (auto& operand : op.containers) {
                            slot(operand);
                        }
                    } else if constexpr (std::is_same_v<T,
                                             WriteContainerObjectElement>
                        || std::is_same_v<T, WriteContainerObjectString>) {
                        if (slot_of.contains(op.object)) {
                            unslotted = op.object;
                        }
                    } else if constexpr (std::is_same_v<T, PlaEvaluate>
                        || std::is_same_v<T, WaitPla>) {
                        if (slot_of.contains(op.memory)) {
                            unslotted = op.memory;
                        }
                    } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
                        if (op.target_kind
                                == FileBinaryTargetKind::container_object
                            && slot_of.contains(op.target)) {
                            unslotted = op.target;
                        }
                    }
                },
                operation);
            if (unslotted) {
                return refuse_slots("protected slot operation object="
                    + design_.container_objects_.at(*unslotted).name);
            }
        }
        container_slots.reserve(slots->size());
        for (const auto& entry : *slots) {
            container_slots.push_back(entry.source);
            container_slots.back().alias = slot_of.at(entry.storage);
        }
        trace_shared("protected slots " + std::to_string(slots->size())
            + " key=" + key.debug_text());
    }
    child.verify_two_state_writes();
    auto& program = child.process_;
    // The body is complete: its growth slack is not kept for the run (C4).
    program.operations.shrink_to_fit();
    program.driver_regions = std::move(driver_regions);
    program.register_count = child.next_register_;
    program.string_register_count = child.next_string_register_;
    program.container_register_count = child.next_container_register_;
    program.register_value_kinds.reserve(child.register_domains_.size());
    for (const auto domain : child.register_domains_) {
        program.register_value_kinds.push_back(child.program_register_kind(domain));
    }
    return HirSharedSubprogram {
        std::move(program),
        std::move(interface),
        std::move(child.implicit_signal_dependencies_),
        static_cast<std::uint32_t>(operands->size()),
        std::move(child.hir_slot_reads_),
        std::move(slot_drivers),
        std::move(container_slots),
        std::move(caller_heaps),
    };
}

bool Lowerer::hir_recursive_call(const semantic::DeclarationId body) const
{
    return (active_hir_callable_
               && *active_hir_callable_ < hir_callable_frames_.size()
               && hir_callable_frames_[*active_hir_callable_].declaration
                   == body)
        || (hir_shared_nesting_ != nullptr
            && hir_shared_nesting_->declarations.contains(body.value()));
}

bool Lowerer::hir_activation_heap_local(
    const HirCallableFrame& frame, const std::uint32_t type) const
{
    const auto& unit = *specialized_hir_unit_;
    const auto callee = unit.find_declaration(frame.declaration);
    const auto definition = unit.find_type(semantic::TypeId::from_index(type));
    if (!callee || callee->vhdl == nullptr || !definition
        || definition->vhdl == nullptr) {
        // Left to hir_activation_heap_refusal, which refuses it.
        return true;
    }
    const auto declared = unit.find_declaration(definition->vhdl->declaration);
    if (!declared || declared->vhdl == nullptr) {
        return true;
    }
    // Declared in the subprogram, or in the protected type body a method
    // belongs to (12.1): no other subprogram names the type.
    const bool method = frame.vhdl_protected_receiver.has_value()
        || !frame.vhdl_protected_members.empty();
    const auto scope = declared->vhdl->scope;
    return callee->vhdl->nested_scope == scope
        || (method && callee->vhdl->scope == scope);
}

std::optional<std::string_view> Lowerer::hir_activation_heap_refusal(
    const HirCallableFrame& frame, const Lowerer& child,
    const std::unordered_set<std::uint32_t>& heaps) const
{
    const auto& unit = *specialized_hir_unit_;
    const auto callee = unit.find_declaration(frame.declaration);
    if (!callee || callee->vhdl == nullptr) {
        return "callee";
    }
    if (frame.enclosing_callable_invocation_identity) {
        return "enclosing";
    }
    if (!frame.vhdl_protected_formals.empty()) {
        return "protected formal";
    }
    const bool method = frame.vhdl_protected_receiver.has_value()
        || !frame.vhdl_protected_members.empty();
    for (const auto type : heaps) {
        const auto definition
            = unit.find_type(semantic::TypeId::from_index(type));
        if (!definition || definition->vhdl == nullptr) {
            return "type";
        }
        const auto declared
            = unit.find_declaration(definition->vhdl->declaration);
        if (!declared || declared->vhdl == nullptr) {
            return "type declaration";
        }
        const auto scope = declared->vhdl->scope;
        if (callee->vhdl->nested_scope != scope
            && !(method && callee->vhdl->scope == scope)) {
            return "type scope";
        }
    }
    // Whether an object of `subtype` can hold a value of one of the heaps'
    // types: of the type, in a subelement, or in an object one designates
    // (5.3, 5.4).
    std::unordered_set<std::uint32_t> visited;
    bool unknown { };
    std::string_view unknown_reason;
    const auto holds = [&](const auto& self,
                           const semantic::vhdl::SubtypeIndication& subtype)
        -> bool {
        const auto effective
            = hir_effective_vhdl_subtype(subtype).value_or(subtype);
        // A type STD or IEEE provides (STD.STANDARD, STD_LOGIC_1164,
        // NUMERIC_STD, FIXED_PKG) holds no access value, but for TEXTIO's
        // LINE and LINE_VECTOR (IEEE 1076-2008 16.4).
        for (const auto* provided : { &subtype, &effective }) {
            using semantic::vhdl::ProvidedType;
            if (provided->provided_type == ProvidedType::textio_line
                || provided->provided_type == ProvidedType::textio_line_vector) {
                break;
            }
            if (provided->builtin_type
                    != semantic::vhdl::BuiltinTypeIdentity::none
                || provided->provided_type != ProvidedType::none) {
                return false;
            }
        }
        auto target = effective.type_mark.target;
        if (!target.valid()) {
            target = subtype.type_mark.target;
        }
        if (!target.valid()) {
            // A predefined type the tool supplies (STD.STANDARD) holds no
            // access value.
            if (effective.type_mark.builtin_declaration
                || subtype.type_mark.builtin_declaration) {
                return false;
            }
            unknown = true;
            unknown_reason = "unresolved";
            if (support::trace_enabled(support::TraceChannel::hir_frames)) {
                trace_shared("activation heap type mark raw='"
                    + subtype.type_mark.spelling + "' effective='"
                    + effective.type_mark.spelling + "' domain="
                    + std::to_string(static_cast<int>(effective.domain))
                    + " unconstrained="
                    + std::to_string(effective.unconstrained));
            }
            return true;
        }
        if (!visited.insert(target.value()).second) {
            return false;
        }
        const auto type = unit.find_type(target);
        if (!type || type->vhdl == nullptr) {
            unknown = true;
            unknown_reason = "missing";
            return true;
        }
        const auto& definition = *type->vhdl;
        switch (definition.form) {
        case semantic::vhdl::TypeForm::access:
            return heaps.contains(definition.id.value())
                || (definition.designated_subtype
                    && support::with_stack([&] {
                           return self(self, *definition.designated_subtype);
                       }));
        case semantic::vhdl::TypeForm::array:
            return definition.element_subtype
                && support::with_stack([&] {
                       return self(self, *definition.element_subtype);
                   });
        case semantic::vhdl::TypeForm::record:
            return std::ranges::any_of(definition.record_elements,
                [&](const semantic::vhdl::RecordElement& element) {
                    return support::with_stack(
                        [&] { return self(self, element.subtype); });
                });
        default:
            return false;
        }
    };
    const auto declaration_holds = [&](const semantic::DeclarationId id) {
        const auto declaration = unit.find_declaration(id);
        if (!declaration || declaration->vhdl == nullptr) {
            unknown = true;
            unknown_reason = "declaration";
            return true;
        }
        visited.clear();
        return declaration->vhdl->subtype
            && holds(holds, *declaration->vhdl->subtype);
    };
    for (const auto formal : frame.formals) {
        if (declaration_holds(formal)) {
            if (unknown && support::trace_enabled(support::TraceChannel::hir_frames)) {
                trace_shared("activation heap formal " + std::to_string(formal.value())
                    + " " + std::string { unknown_reason });
            }
            return unknown ? "formal type" : "formal";
        }
    }
    visited.clear();
    if (callee->vhdl->callable && callee->vhdl->callable->return_type
        && holds(holds, *callee->vhdl->callable->return_type)) {
        return unknown ? "result type" : "result";
    }
    for (const auto& lowered : child.hir_callable_frames_) {
        for (const auto& member : lowered.vhdl_protected_members) {
            // The object's anchor (no declaration) holds no value.
            if (!member.declaration.valid()) {
                continue;
            }
            if (declaration_holds(member.declaration)) {
                return unknown ? "private variable type" : "private variable";
            }
        }
    }
    return std::nullopt;
}

void Lowerer::record_hir_shared_reads(const HirCallableFrame& frame)
{
    // What the body reads is read by every call (IEEE 1076-2008 11.3,
    // IEEE 1800-2023 9.2.2.2.1).
    const auto& record = design_.subprogram_records_[*frame.shared_subprogram];
    for (const auto& read : record.reads) {
        append_implicit_signal_dependency(read, true);
    }
    // What it reads of a slot, of the signal this call binds the slot to.
    if (record.signal_slots == 0U) {
        return;
    }
    const auto operands = hir_frame_signal_operands(frame);
    if (!operands || operands->size() != record.signal_slots) {
        throw std::logic_error {
            "a contextual subprogram frame does not match its program"
        };
    }
    for (const auto& [slot, read] : record.slot_reads) {
        if (const auto operand = (*operands)[slot]; operand.is_slot()) {
            record_implicit_signal_dependency(operand, read.offset, read.width);
        } else if (!hir_static_storage_signals_.contains(operand.id())) {
            append_implicit_signal_dependency(
                { operand.id(), runtime::simir::EdgeKind::any,
                    read.offset, read.width }, true);
        }
    }
}

void Lowerer::emit_hir_shared_invocation(const HirCallableFrame& frame)
{
    const auto program = *frame.shared_subprogram;
    if (hir_wait_condition_) {
        record_hir_shared_reads(frame);
    }
    auto caller = hir_shared_frame_interface(frame);
    const auto& callee = design_.subprogram_records_.at(program).interface;
    // A program naming a LINE heap takes this process's (its interface's
    // three copies after the formals', lower_hir_shared_subprogram), then
    // this frame's heap of each access type it takes from its invoker.
    const auto& heap_types = design_.subprogram_records_.at(program).caller_heaps;
    if (caller
        && callee.size() == caller->size() + 3U + 2U * heap_types.size()) {
        const auto& heap = hir_vhdl_line_heap();
        for (const auto container : { heap.texts, heap.lefts, heap.descendings }) {
            caller->push_back(
                { SubprogramRegisterKind::container, true, 0U, container });
        }
    }
    if (caller && !heap_types.empty()) {
        const auto declaration = specialized_hir_unit_->find_declaration(frame.declaration);
        const auto span = declaration && declaration->vhdl != nullptr
            ? hir_source_span(declaration->vhdl->source)
            : frontend::SourceSpan { };
        for (const auto type : heap_types) {
            const auto definition = specialized_hir_unit_->find_type(
                semantic::TypeId::from_index(type));
            auto* heap = definition && definition->vhdl != nullptr
                ? hir_vhdl_access_heap(*definition->vhdl, span)
                : nullptr;
            if (heap == nullptr) {
                throw std::logic_error {
                    "a shared subprogram's invoker heap has no access type"
                };
            }
            for (const auto container : { heap->objects, heap->issued_handles }) {
                caller->push_back(
                    { SubprogramRegisterKind::container, true, 0U, container });
            }
        }
    }
    if (!caller || caller->size() != callee.size()) {
        throw std::logic_error {
            "a shared subprogram frame does not match its program"
        };
    }
    std::vector<SubprogramCopy> copies;
    copies.reserve(callee.size() * 2U);
    for (std::size_t index { }; index < callee.size(); ++index) {
        const auto& mine = (*caller)[index];
        const auto& theirs = callee[index];
        if (mine.kind != theirs.kind || mine.out != theirs.out) {
            throw std::logic_error {
                "a shared subprogram frame does not match its program"
            };
        }
        // Every interface register goes in: an out formal starts from the
        // value the caller loaded (IEEE 1076-2008 4.2.2.1). A container's
        // in and out copies are adjacent: the invocation moves its value
        // (InvokeSubprogram).
        const auto width = mine.kind == SubprogramRegisterKind::packed
            ? static_cast<std::uint32_t>(register_width(mine.callee))
            : 0U;
        // An in formal's actual is copied in directly (hir_shared_argument_
        // sources_); its frame register holds nothing.
        // An inout formal's whole-variable actual is copied in from and out
        // to directly (the same map; the caller skips its copy-out).
        const auto source = mine.kind == SubprogramRegisterKind::packed
            ? hir_shared_argument_sources_.find(mine.callee)
            : hir_shared_argument_sources_.end();
        const auto caller_register = source != hir_shared_argument_sources_.end()
            ? source->second : mine.callee;
        copies.push_back({ mine.kind, false, caller_register, theirs.callee, width });
        if (mine.out) {
            copies.push_back(
                { mine.kind, true, caller_register, theirs.callee, width });
        }
    }
    hir_shared_argument_sources_.clear();
    // The signals its slots denote in this call (REPLAN R3).
    const auto operands = hir_frame_signal_operands(frame);
    if (!operands
        || operands->size() != design_.subprogram_records_.at(program).signal_slots) {
        throw std::logic_error {
            "a contextual subprogram frame does not match its program"
        };
    }
    // The objects its container slots denote (REPLAN R4).
    if (frame.shared_container_operands.size()
        != design_.subprogram_records_.at(program).container_slots.size()) {
        throw std::logic_error {
            "a protected method frame does not match its program"
        };
    }
    // The registers of the enclosing activations its windows denote: this
    // lowering's (its own, or windows of its own program passed on).
    std::vector<std::uint32_t> windows;
    if (frame.enclosing_callable_invocation_identity) {
        const auto plan = hir_shared_window_plan(frame);
        if (!plan) {
            throw std::logic_error {
                "a nested subprogram frame has no static link"
            };
        }
        windows.reserve(plan->windows.size());
        for (const auto& window : plan->windows) {
            windows.push_back(window.reg);
        }
    }
    if (windows.size() != design_.subprograms_.at(program).windows.size()) {
        throw std::logic_error {
            "a nested subprogram frame does not match its program's windows"
        };
    }
    process_.operations.emplace_back(InvokeSubprogram { program,
        std::move(copies),
        runtime::simir::RareVector<runtime::simir::SignalRef> { *operands },
        runtime::simir::RareVector<runtime::simir::ContainerRef> {
            frame.shared_container_operands },
        runtime::simir::RareVector<std::uint32_t> { windows } });
    if (hir_invoked_programs_.insert(program).second) {
        const auto& written = design_.subprograms_.at(program).driver_regions;
        hir_invoked_driver_regions_.insert(
            hir_invoked_driver_regions_.end(), written.begin(), written.end());
    }
}

} // namespace fsim::elaboration
