// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/support/stack_growth.hpp"
#include <array>
#include <cstdio>

namespace fsim::elaboration {
namespace {

// The generated nominal name (`library.package.designator`) of the native
// type declaration `name` of `package`, composed from the native identity
// of the declaration the design holds (gate BD2 E8); empty when the design
// holds none.
std::string native_type_nominal_name(const semantic::SpecializedHirUnit& unit,
    const semantic::VhdlNativePackage package,
    const semantic::VhdlNativeName name)
{
    for (const auto id :
        semantic::vhdl_native_declarations(unit.design(), package, name)) {
        const auto declaration = unit.find_declaration(id);
        if (!declaration || declaration->vhdl == nullptr) {
            continue;
        }
        if (const auto* const entry
            = semantic::vhdl_native_of(*declaration->vhdl);
            entry != nullptr && entry->kind == semantic::VhdlNativeKind::type) {
            return std::string { entry->library } + "."
                + std::string { entry->package } + "."
                + std::string { semantic::vhdl_native_designator(*entry) };
        }
    }
    return { };
}

// The generated nominal name of STD.ENV's CALL_PATH_ELEMENT, an ordinary
// declaration of the package (16.5.7): the type of the one formal of the
// native one-argument TO_STRING, named `library.package.name` from that
// callee's native identity and the type's declaration; empty when the design
// holds none.
std::string environment_call_path_element_nominal_name(
    const semantic::SpecializedHirUnit& unit)
{
    for (const auto id : semantic::vhdl_native_declarations(unit.design(),
             semantic::VhdlNativePackage::std_env,
             semantic::VhdlNativeName::to_string)) {
        const auto callee = unit.find_declaration(id);
        if (!callee || callee->vhdl == nullptr || !callee->vhdl->callable
            || callee->vhdl->callable->formals.size() != 1U) {
            continue;
        }
        const auto* const entry = semantic::vhdl_native_of(*callee->vhdl);
        const auto formal = unit.find_declaration(
            callee->vhdl->callable->formals.front());
        const auto type = formal && formal->vhdl != nullptr
                && formal->vhdl->subtype
            ? unit.find_type(formal->vhdl->subtype->type_mark.target)
            : std::nullopt;
        const auto declared = type && type->vhdl != nullptr
            ? unit.find_declaration(type->vhdl->declaration)
            : std::nullopt;
        if (entry != nullptr && declared && declared->vhdl != nullptr) {
            return std::string { entry->library } + "."
                + std::string { entry->package } + "." + declared->vhdl->name;
        }
    }
    return { };
}

struct SelectedVhdlName {
    std::string_view object;
    std::string_view member;
};

std::optional<SelectedVhdlName> selected_vhdl_name(
    const std::string_view spelling)
{
    const auto separator = spelling.find_last_of('.');
    if (separator == std::string_view::npos || separator == 0U
        || separator + 1U == spelling.size()) {
        return std::nullopt;
    }
    // `p.all.m` selects from the object `p` designates (IEEE 1076-2008
    // 8.3, 8.4).
    auto object = spelling.substr(0U, separator);
    constexpr std::string_view all_suffix { ".all" };
    if (object.size() > all_suffix.size()
        && equal_ignoring_ascii_case(
            object.substr(object.size() - all_suffix.size()), all_suffix)) {
        object.remove_suffix(all_suffix.size());
    }
    return SelectedVhdlName { object, spelling.substr(separator + 1U) };
}

// The STD.ENV type the type declaration `target` is. STD.ENV's types are
// ordinary VHDL declarations (no native entry), so each is known as the
// type a native STD.ENV item of its package takes or returns (IEEE
// 1076-2019 16.5.5, 16.5.6, 16.5.7), by declaration identity.
frontend::VhdlSimulatorApi vhdl_environment_declared_type_api(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::TypeId target)
{
    using Api = frontend::VhdlSimulatorApi;
    using Name = semantic::VhdlNativeName;
    const auto definition = specialization.find_type(target);
    const auto declared = definition && definition->vhdl != nullptr
        ? specialization.find_declaration(definition->vhdl->declaration)
        : std::nullopt;
    const auto* unit = declared && declared->vhdl != nullptr
        ? specialization.design().vhdl_scope_unit(declared->vhdl->scope)
        : nullptr;
    if (unit == nullptr) {
        return Api::none;
    }
    const auto formal_type = [&](const semantic::vhdl::Declaration& callee,
                                 const std::size_t index) {
        if (!callee.callable || index >= callee.callable->formals.size()) {
            return semantic::TypeId { };
        }
        const auto formal = specialization.find_declaration(
            callee.callable->formals[index]);
        return formal && formal->vhdl != nullptr && formal->vhdl->subtype
            ? formal->vhdl->subtype->type_mark.target
            : semantic::TypeId { };
    };
    const auto return_type = [](const semantic::vhdl::Declaration& callee) {
        return callee.callable && callee.callable->return_type
            ? callee.callable->return_type->type_mark.target
            : semantic::TypeId { };
    };
    // The package's native STD.ENV declarations of `name`, from the design's
    // native index (table order, so in declaration order), not a walk of
    // every declaration of the package: the types are only STD.ENV's.
    const auto& design = specialization.design();
    const auto natives = [&](const Name name, const auto& visit) {
        for (const auto id : semantic::vhdl_native_declarations(
                 design, semantic::VhdlNativePackage::std_env, name)) {
            const auto item = specialization.find_declaration(id);
            if (item && item->vhdl != nullptr
                && design.vhdl_scope_unit(item->vhdl->scope) == unit) {
                visit(*item->vhdl);
            }
        }
    };
    semantic::TypeId pointer;
    natives(Name::get_call_path, [&](const semantic::vhdl::Declaration& item) {
        pointer = return_type(item);
    });
    if (pointer.valid() && pointer == target) {
        return Api::call_path_vector_ptr;
    }
    if (pointer.valid()) {
        const auto access = specialization.find_type(pointer);
        if (access && access->vhdl != nullptr
            && access->vhdl->designated_subtype
            && access->vhdl->designated_subtype->type_mark.target == target) {
            return Api::call_path_vector;
        }
    }
    // The natives that take or return a STD.ENV type, merged back into
    // declaration order (the first that names `target` decides).
    std::vector<std::pair<std::uint32_t, const semantic::vhdl::Declaration*>>
        callees;
    for (const auto name : { Name::dir_close, Name::dir_open,
             Name::dir_createdir, Name::dir_deletedir, Name::dir_deletefile,
             Name::to_string }) {
        natives(name, [&](const semantic::vhdl::Declaration& item) {
            if (item.callable) {
                callees.emplace_back(item.id.value(), &item);
            }
        });
    }
    std::ranges::sort(callees, { },
        &std::pair<std::uint32_t, const semantic::vhdl::Declaration*>::first);
    for (const auto& [position, declaration] : callees) {
        static_cast<void>(position);
        const auto& callee = *declaration;
        const auto* entry = semantic::vhdl_native_of(callee);
        switch (entry->name) {
        case Name::dir_close:
            if (formal_type(callee, 0U) == target) {
                return Api::directory;
            }
            break;
        case Name::dir_open:
            if (return_type(callee) == target) {
                return Api::dir_open_status;
            }
            break;
        case Name::dir_createdir:
            if (return_type(callee) == target) {
                return Api::dir_create_status;
            }
            break;
        case Name::dir_deletedir:
            if (return_type(callee) == target) {
                return Api::dir_delete_status;
            }
            break;
        case Name::dir_deletefile:
            if (return_type(callee) == target) {
                return Api::file_delete_status;
            }
            break;
        case Name::to_string:
            // The one-argument TO_STRING takes a CALL_PATH_ELEMENT.
            if (callee.callable->formals.size() == 1U
                && formal_type(callee, 0U) == target) {
                return Api::call_path_element;
            }
            break;
        default:
            break;
        }
    }
    return Api::none;
}

// The STD.ENV type `type` is or is a subtype of (5.3.2, 6.3).
frontend::VhdlSimulatorApi vhdl_environment_native_type_api(
    const semantic::SpecializedHirUnit& specialization,
    semantic::TypeId type)
{
    std::unordered_set<std::uint32_t> visiting;
    while (type.valid() && visiting.insert(type.value()).second) {
        if (const auto api
            = vhdl_environment_declared_type_api(specialization, type);
            api != frontend::VhdlSimulatorApi::none) {
            return api;
        }
        const auto definition = specialization.find_type(type);
        if (!definition || definition->vhdl == nullptr
            || (definition->vhdl->form != semantic::vhdl::TypeForm::subtype
                && definition->vhdl->form != semantic::vhdl::TypeForm::alias)) {
            break;
        }
        type = definition->vhdl->base.type_mark.target;
    }
    return frontend::VhdlSimulatorApi::none;
}

bool vhdl_environment_status_api(const frontend::VhdlSimulatorApi api)
{
    using Api = frontend::VhdlSimulatorApi;
    return api == Api::dir_open_status
        || api == Api::dir_create_status
        || api == Api::dir_delete_status
        || api == Api::file_delete_status;
}

bool vhdl_assert_function_api(const frontend::VhdlSimulatorApi api)
{
    using Api = frontend::VhdlSimulatorApi;
    return api == Api::is_vhdl_assert_failed
        || api == Api::get_vhdl_assert_count
        || api == Api::get_vhdl_assert_enable
        || api == Api::get_vhdl_assert_format
        || api == Api::get_vhdl_read_severity;
}

bool vhdl_assert_procedure_api(const frontend::VhdlSimulatorApi api)
{
    using Api = frontend::VhdlSimulatorApi;
    return api == Api::clear_vhdl_assert
        || api == Api::set_vhdl_assert_enable
        || api == Api::set_vhdl_assert_format
        || api == Api::set_vhdl_read_severity;
}

struct VhdlEnvironmentStatusLiteral {
    frontend::VhdlSimulatorApi api;
    std::uint64_t ordinal;
};

// A name expression that is a literal of one of the STD.ENV status types
// (IEEE 1076-2019 16.5.6): its type is a status type and its value is the
// literal's position in that type's declaration, by the stored typing.
std::optional<VhdlEnvironmentStatusLiteral> vhdl_environment_status_literal(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::Expression& expression)
{
    if (expression.kind != semantic::vhdl::ExpressionKind::name
        || expression.type.kind
            != semantic::vhdl::TypeIdentity::Kind::declared
        || !expression.resolved_declaration) {
        return std::nullopt;
    }
    const auto api = vhdl_environment_native_type_api(
        specialization, expression.type.declared);
    if (!vhdl_environment_status_api(api)) {
        return std::nullopt;
    }
    const auto definition = specialization.find_type(
        expression.type.declared);
    if (!definition || definition->vhdl == nullptr) {
        return std::nullopt;
    }
    for (const auto& literal : definition->vhdl->enumeration_literals) {
        if (literal.declaration == *expression.resolved_declaration) {
            return VhdlEnvironmentStatusLiteral { api, literal.ordinal };
        }
    }
    return std::nullopt;
}

// The STD.REFLECTION method (IEEE 1076-2019 16.12, 5.6.2) typing selected
// for a function call or name, stored as its method row
// (vhdl::Expression::served_method); null for any other node.
const support::VhdlReflectionMethod* stored_reflection_method(
    const semantic::vhdl::Expression& source)
{
    if ((source.kind != semantic::vhdl::ExpressionKind::call
            && source.kind != semantic::vhdl::ExpressionKind::name)
        || !source.served_method) {
        return nullptr;
    }
    return support::vhdl_reflection_method(*source.served_method);
}

// The mirror object a typed STD.REFLECTION method call selects its method
// from: the object the analyzed prefix of the selected name denotes (8.3:
// name analysis stops at the object, and typing found the method in the
// protected type its access type designates).
std::optional<semantic::DeclarationId> reflection_receiver(
    const semantic::vhdl::Expression& source)
{
    if (!source.referenced_name || !source.referenced_name->analyzed
        || !source.referenced_name->selected
        || source.referenced_name->selected_parts == 0U) {
        return std::nullopt;
    }
    return *source.referenced_name->selected;
}

// An actual of a typed STD.REFLECTION method call: the operand and whether
// its formal is of type STRING (the method row's parameter type mark).
struct ReflectionActual {
    semantic::ExpressionId operand;
    bool string_formal { };
};

// The actuals of a typed STD.REFLECTION method call (16.12) in the order of
// the method's formals (6.5.7.1): typing stored the formal of each operand
// (resolved_formals; positional and named association alike). A formal
// with a default (`idx : DIMENSION := 1`) left without an actual is
// omitted, and the run-time query applies the default; every such formal
// of the package is the last one. None when the stored formals do not
// fit the method row.
std::optional<std::vector<ReflectionActual>> reflection_actuals(
    const semantic::vhdl::Expression& source,
    const support::VhdlReflectionMethod& method)
{
    // `m(i)` that typing read as `m()(i)` (8.4, 4.2.2.1): the operands
    // index the result; the call has no actuals.
    if (source.interpretation == semantic::vhdl::Interpretation::index) {
        return std::vector<ReflectionActual> { };
    }
    const auto count = static_cast<std::size_t>(method.parameter_count);
    std::array<std::optional<semantic::ExpressionId>, 3> by_formal { };
    for (std::size_t index { }; index < source.operands.size(); ++index) {
        const auto formal = index < source.resolved_formals.size()
            ? static_cast<std::size_t>(source.resolved_formals[index])
            : index;
        if (formal >= count || by_formal[formal]) {
            return std::nullopt;
        }
        by_formal[formal] = source.operands[index];
    }
    std::vector<ReflectionActual> result;
    for (std::size_t formal { }; formal < count; ++formal) {
        const auto& parameter = method.parameters[formal];
        if (!by_formal[formal]) {
            if (!parameter.has_default) {
                return std::nullopt;
            }
            continue;
        }
        if (result.size() != formal) {
            return std::nullopt; // an actual after an omitted default
        }
        result.push_back(ReflectionActual { *by_formal[formal],
            parameter.type.standard == support::StandardDeclaration::string });
    }
    return result;
}

// The query of a STD.REFLECTION method whose result is a value or a mirror
// (16.12), by the method's operation and, where protected types share a
// designator, its protected type; `conversion` receives the class a TO_x
// conversion yields. None for a method returning STRING.
std::optional<VhdlReflectionApiKind> reflection_scalar_operation(
    const support::VhdlReflectionMethod& method,
    VhdlReflectionClass& conversion)
{
    using Operation = support::VhdlReflectionOperation;
    using Member = support::VhdlReflectionMember;
    switch (method.operation) {
    case Operation::get_type_class:
    case Operation::get_value_class:
        return VhdlReflectionApiKind::get_type_class;
    case Operation::get_subtype_mirror:
        return VhdlReflectionApiKind::get_subtype_mirror;
    case Operation::to_subtype_mirror:
    case Operation::to_value_mirror:
        return VhdlReflectionApiKind::convert_generic;
    case Operation::enumeration_literal:
        return VhdlReflectionApiKind::enumeration_literal;
    case Operation::pos:
        return VhdlReflectionApiKind::pos;
    case Operation::left:
        return VhdlReflectionApiKind::left;
    case Operation::right:
        return VhdlReflectionApiKind::right;
    case Operation::low:
        return VhdlReflectionApiKind::low;
    case Operation::high:
        return VhdlReflectionApiKind::high;
    case Operation::length:
        return VhdlReflectionApiKind::length;
    case Operation::ascending:
        return VhdlReflectionApiKind::ascending;
    case Operation::value:
        return VhdlReflectionApiKind::value;
    case Operation::units_length:
        return VhdlReflectionApiKind::units_length;
    case Operation::unit_index:
        return VhdlReflectionApiKind::unit_index;
    case Operation::scale:
        return VhdlReflectionApiKind::scale;
    case Operation::element_index:
        return VhdlReflectionApiKind::record_element_index;
    case Operation::dimensions:
        return VhdlReflectionApiKind::dimensions;
    case Operation::index_subtype:
        return VhdlReflectionApiKind::array_index_subtype;
    case Operation::designated_subtype:
        return VhdlReflectionApiKind::designated_subtype;
    case Operation::is_null:
        return VhdlReflectionApiKind::is_null;
    case Operation::get_file_open_kind:
        return VhdlReflectionApiKind::file_open_kind;
    case Operation::element_subtype:
        return method.owner == Member::array_subtype_mirror_pt
            ? VhdlReflectionApiKind::array_element_subtype
            : VhdlReflectionApiKind::record_element_subtype;
    case Operation::get:
        return method.owner == Member::access_value_mirror_pt
            ? VhdlReflectionApiKind::access_get
            : VhdlReflectionApiKind::aggregate_get;
    case Operation::to_enumeration:
        conversion = VhdlReflectionClass::enumeration;
        return VhdlReflectionApiKind::convert;
    case Operation::to_integer:
        conversion = VhdlReflectionClass::integer;
        return VhdlReflectionApiKind::convert;
    case Operation::to_floating:
        conversion = VhdlReflectionClass::floating;
        return VhdlReflectionApiKind::convert;
    case Operation::to_physical:
        conversion = VhdlReflectionClass::physical;
        return VhdlReflectionApiKind::convert;
    case Operation::to_record:
        conversion = VhdlReflectionClass::record;
        return VhdlReflectionApiKind::convert;
    case Operation::to_array:
        conversion = VhdlReflectionClass::array;
        return VhdlReflectionApiKind::convert;
    case Operation::to_access:
        conversion = VhdlReflectionClass::access;
        return VhdlReflectionApiKind::convert;
    case Operation::to_file:
        conversion = VhdlReflectionClass::file;
        return VhdlReflectionApiKind::convert;
    case Operation::to_protected:
        conversion = VhdlReflectionClass::protected_type;
        return VhdlReflectionApiKind::convert;
    case Operation::image:
    case Operation::simple_name:
    case Operation::unit_name:
    case Operation::element_name:
    case Operation::get_file_logical_name:
    case Operation::none:
        break;
    }
    return std::nullopt;
}

// A type or subtype of STD.STANDARD (IEEE 1076-2019 16.3) as a mirror
// describes it (16.12), by its row: its class, the literals of an
// enumeration type (as T'IMAGE writes them, 16.2.2), the units of a
// physical type with their scales in primary units, and for an array type
// its element type. `known` is false for a row that is no type or subtype.
struct StandardMirrorRow {
    bool known { };
    VhdlReflectionClass type_class { VhdlReflectionClass::integer };
    std::vector<std::string> names;
    std::vector<std::uint64_t> scales;
    support::StandardDeclaration element { support::StandardDeclaration::none };
};

StandardMirrorRow standard_mirror_row(const support::StandardDeclaration row)
{
    using SD = support::StandardDeclaration;
    using support::VhdlIntrinsicEnumeration;
    StandardMirrorRow result;
    result.known = true;
    const auto intrinsic = [&](const VhdlIntrinsicEnumeration type) {
        result.type_class = VhdlReflectionClass::enumeration;
        const auto last = support::vhdl_intrinsic_enumeration_last(type);
        for (std::int64_t position { }; position <= last; ++position) {
            result.names.push_back(
                support::vhdl_intrinsic_enumeration_literal(type, position));
        }
    };
    const auto literals = [&](const std::span<const std::string_view> list) {
        result.type_class = VhdlReflectionClass::enumeration;
        for (const auto literal : list) {
            result.names.emplace_back(literal);
        }
    };
    switch (row) {
    case SD::boolean:
        intrinsic(VhdlIntrinsicEnumeration::boolean);
        break;
    case SD::bit:
        intrinsic(VhdlIntrinsicEnumeration::bit);
        break;
    case SD::character:
        intrinsic(VhdlIntrinsicEnumeration::character);
        break;
    case SD::severity_level:
    case SD::file_open_status:
    case SD::range_direction:
        literals(support::vhdl_standard_enumeration_of(row)->literals);
        break;
    case SD::file_open_kind: {
        // 2019 16.3: READ_WRITE_MODE is FILE_OPEN_KIND's fourth literal;
        // STD.REFLECTION exists only in 2019.
        literals(support::vhdl_standard_enumeration_of(row)->literals);
        result.names.emplace_back("read_write_mode");
        break;
    }
    case SD::file_open_state: {
        static constexpr std::array<std::string_view, 2U> state {
            "state_open", "state_closed" };
        literals(state);
        break;
    }
    case SD::file_origin_kind: {
        static constexpr std::array<std::string_view, 3U> origin {
            "file_origin_begin", "file_origin_current", "file_origin_end" };
        literals(origin);
        break;
    }
    case SD::integer:
    case SD::natural:
    case SD::positive:
        result.type_class = VhdlReflectionClass::integer;
        break;
    case SD::real:
        result.type_class = VhdlReflectionClass::floating;
        break;
    case SD::time:
    case SD::delay_length: {
        // 16.3: TIME's primary unit FS and its secondary units.
        result.type_class = VhdlReflectionClass::physical;
        static constexpr std::array<std::pair<std::string_view, std::uint64_t>, 8U>
            units { {
                { "fs", 1U },
                { "ps", 1'000U },
                { "ns", 1'000'000U },
                { "us", 1'000'000'000U },
                { "ms", 1'000'000'000'000U },
                { "sec", 1'000'000'000'000'000U },
                { "min", 60'000'000'000'000'000U },
                { "hr", 3'600'000'000'000'000'000U },
            } };
        for (const auto& [unit, scale] : units) {
            result.names.emplace_back(unit);
            result.scales.push_back(scale);
        }
        break;
    }
    case SD::string:
    case SD::bit_vector:
    case SD::boolean_vector:
    case SD::integer_vector:
    case SD::real_vector:
    case SD::time_vector:
        result.type_class = VhdlReflectionClass::array;
        result.element = semantic::vhdl::standard_array_element(row);
        break;
    default:
        result.known = false;
        break;
    }
    return result;
}

// The STD.STANDARD row a predefined array identity of the front end is
// (16.3); none for any other.
support::StandardDeclaration standard_row_of_builtin(
    const semantic::vhdl::BuiltinTypeIdentity identity) noexcept
{
    using Builtin = semantic::vhdl::BuiltinTypeIdentity;
    using SD = support::StandardDeclaration;
    switch (identity) {
    case Builtin::std_standard_string: return SD::string;
    case Builtin::std_standard_bit_vector: return SD::bit_vector;
    case Builtin::std_standard_boolean_vector: return SD::boolean_vector;
    case Builtin::std_standard_integer_vector: return SD::integer_vector;
    case Builtin::std_standard_real_vector: return SD::real_vector;
    case Builtin::std_standard_time_vector: return SD::time_vector;
    default: return SD::none;
    }
}

// The STD.STANDARD row a subtype indication's written type mark denotes,
// as analysis stored it (12.3, 16.3); none for another mark or none.
support::StandardDeclaration written_standard_row(
    const semantic::vhdl::SubtypeIndication& subtype) noexcept
{
    if (subtype.written_type_mark
        && subtype.written_type_mark->standard
            != support::StandardDeclaration::none) {
        return subtype.written_type_mark->standard;
    }
    return standard_row_of_builtin(subtype.builtin_type);
}

// The element subtype of a STD.STANDARD array type `element` names (16.3),
// with the storage the front end gives it (a BIT, CHARACTER, BOOLEAN,
// INTEGER, TIME or REAL element).
semantic::vhdl::SubtypeIndication standard_element_subtype(
    const support::StandardDeclaration element, const bool wide_integer)
{
    using SD = support::StandardDeclaration;
    using Domain = semantic::vhdl::ValueDomain;
    auto subtype = semantic::vhdl::standard_subtype(element);
    switch (element) {
    case SD::bit:
        subtype.domain = Domain::bit2;
        subtype.executable_width = 1U;
        break;
    case SD::character:
        subtype.domain = Domain::bit2;
        subtype.executable_width = 8U;
        break;
    case SD::boolean:
        subtype.domain = Domain::boolean;
        subtype.executable_width = 1U;
        break;
    case SD::integer: {
        const auto width = wide_integer ? 64U : 32U;
        subtype.domain = Domain::integer;
        subtype.executable_width = width;
        subtype.integer_storage_width = static_cast<std::uint8_t>(width);
        break;
    }
    case SD::time:
        subtype.domain = Domain::integer;
        subtype.executable_width = 64U;
        subtype.integer_storage_width = 64U;
        break;
    case SD::real:
        subtype.domain = Domain::bit2;
        subtype.executable_width = 64U;
        break;
    default:
        break;
    }
    return subtype;
}

// The query of a STD.REFLECTION method returning STRING (16.12).
std::optional<VhdlReflectionApiKind> reflection_string_operation(
    const support::VhdlReflectionMethod& method)
{
    using Operation = support::VhdlReflectionOperation;
    switch (method.operation) {
    case Operation::simple_name:
        return VhdlReflectionApiKind::simple_name;
    case Operation::image:
        return VhdlReflectionApiKind::image;
    case Operation::unit_name:
        return VhdlReflectionApiKind::unit_name;
    case Operation::element_name:
        return VhdlReflectionApiKind::record_element_name;
    case Operation::get_file_logical_name:
        return VhdlReflectionApiKind::file_logical_name;
    default:
        break;
    }
    return std::nullopt;
}

const semantic::vhdl::TypeDefinition* find_protected_type(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::SubtypeIndication& subtype);

// The object `name` denotes in `scope`. `stored` is the analyzed name that
// denotes that object itself (IEEE 1076-2019 12.3, 12.4): the prefix
// expression's referenced name, or a whole name that is the object. A
// prefix of a selected name is never read from the whole name's selection,
// which denotes the member. An analyzed unit with no such name keeps the
// spelling lookup and reports it.
std::optional<semantic::DeclarationId> find_vhdl_object(
    const semantic::SpecializedHirUnit& unit,
    const semantic::ScopeId scope,
    const std::string_view name,
    const semantic::vhdl::Name* stored = nullptr)
{
    semantic::vhdl::Name reference;
    reference.spelling = std::string { name };
    reference.canonical = reference.spelling;
    using Form = semantic::vhdl::DeclarationForm;
    // An object alias without a subtype indication denotes the aliased
    // object with that object's subtype (IEEE 1076-2008 6.6.2); one of a
    // protected object reaches that object's methods.
    const auto plain_object_alias
        = [](const semantic::vhdl::Declaration& declaration) {
              return declaration.form == Form::alias
                  && !declaration.subtype && !declaration.alias_signature
                  && declaration.alias_target;
          };
    const auto is_object = [&](const semantic::vhdl::Declaration& declaration) {
        if (plain_object_alias(declaration)) {
            return true;
        }
        if (!declaration.subtype) {
            return false;
        }
        const auto form = declaration.form;
        return semantic::vhdl::is_value_object_form(form)
            || form == Form::file || form == Form::alias;
    };
    const semantic::CompiledDeclarationPredicate object
        = [&](const semantic::CompiledDeclarationView& candidate) {
              return candidate.vhdl != nullptr && is_object(*candidate.vhdl);
          };
    const semantic::CompiledDesignResolver resolver { unit };
    std::optional<semantic::DeclarationId> found;
    if (stored != nullptr && stored->analyzed && stored->selected) {
        const auto specialized = unit.find_declaration(*stored->selected);
        const auto* declaration = specialized && specialized->vhdl != nullptr
            ? specialized->vhdl
            : unit.design().vhdl_hir.find_declaration(*stored->selected);
        // Name analysis stops at the first object of a selected name
        // (8.3): the stored selection is the object `name` denotes when it
        // is an object whose designator is the last part of `name`.
        const auto last = name.substr(name.find_last_of('.') == std::string_view::npos
                ? 0U : name.find_last_of('.') + 1U);
        if (declaration == nullptr || !is_object(*declaration)
            || support::vhdl_symbol(last)
                != support::vhdl_symbol(declaration->name)) {
            // No part of the name is an object (a unit, package or type
            // selection), or the text selects within the object (a record
            // element, 8.3): it names no declared object.
            return std::nullopt;
        }
        found = *stored->selected;
    } else if (stored != nullptr && stored->analyzed) {
        // Name analysis found no object for the name (subprograms, STANDARD
        // entities, 12.3): it names no declared object.
        return std::nullopt;
    }
    if (!found) {
        if (stored != nullptr) {
            semantic::note_vhdl_unstored_name(
                "find_vhdl_object", *stored, scope);
        } else {
            semantic::note_vhdl_unstored_reference(
                "find_vhdl_object", name, scope);
        }
        found = resolver.resolve_vhdl(reference, scope, object).unique();
    }
    const auto declaration_of = [&](const semantic::DeclarationId id)
        -> const semantic::vhdl::Declaration* {
        const auto specialized = unit.find_declaration(id);
        if (specialized && specialized->vhdl != nullptr) {
            return specialized->vhdl;
        }
        return unit.design().vhdl_hir.find_declaration(id);
    };
    while (found) {
        const auto* alias = declaration_of(*found);
        if (alias == nullptr || !plain_object_alias(*alias)) {
            break;
        }
        auto target_name = *alias->alias_target;
        const auto target_id = target_name.selected
            ? std::optional { *target_name.selected }
            : [&] {
                  target_name.overloads.clear();
                  return resolver
                      .resolve_vhdl(target_name, alias->scope, object)
                      .unique();
              }();
        if (!target_id || *target_id == *found) {
            return std::nullopt;
        }
        const auto* target = declaration_of(*target_id);
        if (target == nullptr
            || (!plain_object_alias(*target)
                && (!target->subtype
                    || !semantic::vhdl::is_value_object_form(target->form)
                    || find_protected_type(unit, *target->subtype)
                        == nullptr))) {
            return std::nullopt;
        }
        found = *target_id;
    }
    return found;
}

const semantic::vhdl::Declaration* find_vhdl_declaration(
    const semantic::SpecializedHirUnit& unit,
    const semantic::DeclarationId declaration_id)
{
    const auto specialized = unit.find_declaration(declaration_id);
    if (specialized && specialized->vhdl != nullptr) {
        return specialized->vhdl;
    }
    return unit.design().vhdl_hir.find_declaration(declaration_id);
}

// A subprogram alias of a protected method (`alias inc is pt.increment
// []`, IEEE 1076-2008 6.6.3) names that method of that object.
struct ProtectedMethodAlias {
    const semantic::vhdl::Declaration* alias { };
    SelectedVhdlName target;
};

std::optional<ProtectedMethodAlias> find_protected_method_alias(
    const semantic::SpecializedHirUnit& unit,
    const semantic::ScopeId scope,
    const std::string_view name,
    const semantic::vhdl::Name* stored = nullptr)
{
    if (name.find_first_of(".:") != std::string_view::npos) {
        return std::nullopt;
    }
    const auto method_alias = [](const semantic::vhdl::Declaration* declaration) {
        return declaration != nullptr
            && declaration->form == semantic::vhdl::DeclarationForm::alias
            && declaration->alias_signature && declaration->alias_target;
    };
    if (stored != nullptr && stored->analyzed) {
        // The declarations name analysis found for the call's name (12.3):
        // a subprogram alias of a protected method among them (6.6.3).
        const semantic::vhdl::Declaration* found = nullptr;
        const auto consider = [&](const semantic::DeclarationId id) {
            const auto* declaration = find_vhdl_declaration(unit, id);
            if (method_alias(declaration)) {
                found = found == nullptr || found == declaration ? declaration : nullptr;
            }
        };
        if (stored->selected) {
            consider(*stored->selected);
        }
        for (const auto id : stored->overloads) {
            consider(id);
        }
        const auto target = found != nullptr
            ? selected_vhdl_name(found->alias_target->text())
            : std::nullopt;
        if (!target) {
            return std::nullopt;
        }
        return ProtectedMethodAlias { found, *target };
    }
    // Protected-type method calls are unmodeled by compile-time typing
    // (IEEE 1076-2019 5.6.2, 9.3.4), so no name is stored for them.
    if (stored != nullptr) {
        semantic::note_vhdl_unstored_name(
            "find_protected_method_alias", *stored, scope);
    } else {
        semantic::note_vhdl_unstored_reference(
            "find_protected_method_alias", name, scope);
    }
    semantic::vhdl::Name reference;
    reference.spelling = std::string { name };
    reference.canonical = reference.spelling;
    const semantic::CompiledDeclarationPredicate alias
        = [](const semantic::CompiledDeclarationView& candidate) {
              return candidate.vhdl != nullptr
                  && candidate.vhdl->form
                      == semantic::vhdl::DeclarationForm::alias
                  && candidate.vhdl->alias_signature
                  && candidate.vhdl->alias_target;
          };
    const auto resolved = semantic::CompiledDesignResolver { unit }
        .resolve_vhdl(reference, scope, alias)
        .unique();
    const auto* declaration = resolved
        ? find_vhdl_declaration(unit, *resolved)
        : nullptr;
    const auto target = declaration != nullptr
        ? selected_vhdl_name(declaration->alias_target->text())
        : std::nullopt;
    if (!target) {
        return std::nullopt;
    }
    return ProtectedMethodAlias { declaration, *target };
}

const semantic::vhdl::TypeDefinition* find_protected_type(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::SubtypeIndication& subtype)
{
    if (subtype.type_mark.target.valid()) {
        const auto type = unit.find_type(subtype.type_mark.target);
        if (type && type->vhdl != nullptr
            && (type->vhdl->form
                    == semantic::vhdl::TypeForm::protected_type
                || type->vhdl->form
                    == semantic::vhdl::TypeForm::protected_body)) {
            return type->vhdl;
        }
        // A resolved mark of another type is not protected, even when a
        // protected type shares its simple name.
        if (type && type->vhdl != nullptr) {
            return nullptr;
        }
    }
    // An unresolved mark denotes the type the declaration its written mark
    // selected at analysis declares (6.3, 12.3, 12.4); a STANDARD mark or
    // an unanalyzed one denotes no protected type.
    const auto& written = subtype.written_type_mark;
    if (!written || !written->analyzed || !written->selected) {
        return nullptr;
    }
    const auto declaration = unit.find_declaration(*written->selected);
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->declared_type) {
        return nullptr;
    }
    const auto type = unit.find_type(*declaration->vhdl->declared_type);
    return type && type->vhdl != nullptr
            && type->vhdl->form == semantic::vhdl::TypeForm::protected_type
        ? type->vhdl
        : nullptr;
}

// The protected body of a protected type (the type itself when it is one).
const semantic::vhdl::TypeDefinition* protected_body_of(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::TypeDefinition* type)
{
    return type == nullptr ? nullptr
                           : unit.vhdl_protected_counterpart(*type,
                                 semantic::vhdl::TypeForm::protected_body);
}

// The protected type declaration a protected body completes (the type
// itself when it is one).
const semantic::vhdl::TypeDefinition* protected_declaration_of(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::TypeDefinition* type)
{
    return type == nullptr ? nullptr
                           : unit.vhdl_protected_counterpart(*type,
                                 semantic::vhdl::TypeForm::protected_type);
}

// A method alias declared in a protected type (`alias inc1 is
// c1.increment []`, IEEE 1076-2019 5.6.2) names that method of the
// object's private variable when selected from the object (`sv.inc1`).
std::optional<ProtectedMethodAlias> find_protected_member_alias(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::TypeDefinition* type, const std::string_view name)
{
    const auto* declared = protected_declaration_of(unit, type);
    if (declared == nullptr) {
        return std::nullopt;
    }
    for (const auto member_id : declared->protected_members) {
        const auto* member = find_vhdl_declaration(unit, member_id);
        if (member == nullptr
            || member->form != semantic::vhdl::DeclarationForm::alias
            || !member->alias_signature || !member->alias_target
            || !equal_ignoring_ascii_case(member->name, name)) {
            continue;
        }
        if (const auto target
            = selected_vhdl_name(member->alias_target->text())) {
            return ProtectedMethodAlias { member, *target };
        }
    }
    return std::nullopt;
}

std::optional<ContainerObjectId> find_protected_storage(
    const ContainerObjectBindings& objects,
    const std::string_view object,
    const std::string_view member)
{
    const auto requested = std::string { object } + "."
        + std::string { member };
    const auto direct = objects.find(requested);
    if (direct != objects.end()) {
        return direct->second;
    }
    const auto found = std::ranges::find_if(
        objects, [&](const auto& candidate) {
            return equal_ignoring_ascii_case(candidate.first, requested);
        });
    return found != objects.end()
        ? std::optional { found->second }
        : std::nullopt;
}

bool contains_hir_protected_call(
    const semantic::SpecializedHirUnit& unit,
    const std::span<const semantic::StatementId> statements,
    const bool wait)
{
    if (!fsim::support::stack_growth_detail::has_room()) {
        return fsim::support::with_stack(
            [&] { return contains_hir_protected_call(unit, statements, wait); });
    }
    for (const auto statement_id : statements) {
        const auto statement = unit.find_statement(statement_id);
        if (!statement || statement->vhdl == nullptr) {
            continue;
        }
        const auto& source = *statement->vhdl;
        if ((wait
                && source.kind
                    == semantic::vhdl::StatementKind::wait_statement)
            || (!wait
                && source.kind
                    == semantic::vhdl::StatementKind::procedure_call)
            || contains_hir_protected_call(unit, source.statements, wait)
            || contains_hir_protected_call(
                unit, source.else_statements, wait)) {
            return true;
        }
        for (const auto& alternative : source.alternatives) {
            if (contains_hir_protected_call(
                    unit, alternative.statements, wait)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

const semantic::vhdl::TypeDefinition* Lowerer::hir_vhdl_protected_type(
    const semantic::ScopeId scope, const std::string_view object,
    const semantic::vhdl::Name* stored) const
{
    const auto object_id = find_vhdl_object(
        *specialized_hir_unit_, scope, object, stored);
    const auto declaration = object_id
        ? specialized_hir_unit_->find_declaration(*object_id)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype) {
        return nullptr;
    }
    // The type mark is visible where the object is declared, not
    // necessarily where it is used (`ip.var` of type `p.counter`, p a
    // package instance in the template of ip, IEEE 1076-2008 4.9, 12.3).
    auto declared = *declaration->vhdl->subtype;
    // The mark as analysis stored it (12.3; an expanded name through a
    // package instance selects the instance copy's type, 4.9).
    if (!declared.type_mark.target.valid() && declared.written_type_mark
        && declared.written_type_mark->analyzed
        && declared.written_type_mark->selected) {
        if (const auto type = specialized_hir_unit_->find_declaration(
                *declared.written_type_mark->selected);
            type && type->vhdl != nullptr && type->vhdl->declared_type) {
            declared.type_mark.target = *type->vhdl->declared_type;
        }
    }
    const auto subtype = hir_effective_vhdl_subtype(declared);
    if (!subtype) {
        return nullptr;
    }
    if (const auto* type = find_protected_type(
            *specialized_hir_unit_, *subtype)) {
        return type;
    }
    // A method called through an access value runs on the object it
    // designates (IEEE 1076-2019 5.4.1).
    const auto* access = hir_vhdl_access_type_definition(*subtype);
    return access != nullptr ? hir_vhdl_designated_protected_type(*access)
                             : nullptr;
}

const semantic::vhdl::TypeDefinition*
Lowerer::hir_vhdl_designated_protected_type(
    const semantic::vhdl::TypeDefinition& access_type) const
{
    if (access_type.form != semantic::vhdl::TypeForm::access
        || !access_type.designated_subtype) {
        return nullptr;
    }
    const auto designated = hir_effective_vhdl_subtype(
        *access_type.designated_subtype);
    return designated
        ? find_protected_type(*specialized_hir_unit_, *designated)
        : nullptr;
}

const semantic::vhdl::TypeDefinition*
Lowerer::hir_vhdl_access_protected_type(
    const semantic::ScopeId scope, const std::string_view object,
    const semantic::vhdl::Name* stored) const
{
    const auto object_id = find_vhdl_object(
        *specialized_hir_unit_, scope, object, stored);
    const auto declaration = object_id
        ? specialized_hir_unit_->find_declaration(*object_id)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype) {
        return nullptr;
    }
    const auto subtype = hir_effective_vhdl_subtype(
        *declaration->vhdl->subtype);
    const auto* access = subtype
        ? hir_vhdl_access_type_definition(*subtype)
        : nullptr;
    return access != nullptr ? hir_vhdl_designated_protected_type(*access)
                             : nullptr;
}

namespace {

// The design finds a protected type's object pool by this name in its
// container_by_name_ map.
std::string protected_pool_name(const semantic::vhdl::TypeDefinition& type)
{
    return "@vhdl-protected-pool:" + std::to_string(type.id.value());
}

} // namespace

std::optional<ContainerObjectId> Lowerer::find_hir_vhdl_protected_pool(
    const semantic::vhdl::TypeDefinition& protected_type) const
{
    const auto* body = protected_body_of(*specialized_hir_unit_,
        &protected_type);
    const auto& pool_type = body != nullptr ? *body : protected_type;
    // By the type's identity (gate BE H-PO).
    const auto found = design_.vhdl_protected_pools_.find(
        pool_type.id.value());
    const auto result = found != design_.vhdl_protected_pools_.end()
        ? std::optional { found->second }
        : std::nullopt;
    if (semantic::lookup_verify_enabled()) {
        const auto named = design_.container_by_name_.find(
            protected_pool_name(pool_type) + ".@protected");
        const auto old = named != design_.container_by_name_.end()
            ? std::optional { named->second }
            : std::nullopt;
        if (old != result) {
            std::fprintf(stderr,
                "FSIM_VERIFY_LOOKUP_INDEXES: protected pool of type %u: "
                "key and name differ\n",
                static_cast<unsigned>(pool_type.id.value()));
            semantic::lookup_mismatch("find_hir_vhdl_protected_pool");
        }
    }
    return result;
}

ContainerObjectId Lowerer::hir_vhdl_protected_pool(
    const semantic::vhdl::TypeDefinition& protected_type,
    const frontend::SourceSpan& source)
{
    if (const auto existing = find_hir_vhdl_protected_pool(protected_type)) {
        return *existing;
    }
    const auto* body = protected_body_of(*specialized_hir_unit_,
        &protected_type);
    const auto name = protected_pool_name(
        body != nullptr ? *body : protected_type);
    const auto anchor = create_hir_vhdl_protected_anchor(
        name, protected_type.name, source,
        // A protected type's pool: no hierarchy scope (gate BE H5).
        std::nullopt);
    // The pool and its objects' members are named by the pool's key, not
    // by a hierarchical name (gate BE H5).
    design_.vhdl_protected_object_info_.back().storage_key_name = true;
    // Every object of the pool is keyed by its access value.
    auto& anchor_type = design_.container_object_info_[anchor].type;
    anchor_type.fixed = false;
    anchor_type.associative = true;
    anchor_type.index_width = 32U;
    anchor_type.two_state_indices = true;
    anchor_type.dimensions.clear();
    design_.container_objects_[anchor].initial_value
        = default_container_value(anchor_type);
    // The last access value issued; zero is null.
    ContainerType issued;
    issued.element_width = 32U;
    issued.two_state = true;
    issued.fixed = true;
    issued.dimensions.push_back({ 0, 0 });
    guard_design_write();
    const auto counter = static_cast<ContainerObjectId>(
        design_.container_objects_.size());
    ElaboratedDesign::record_owner(design_.container_owners_,
        design_.container_object_info_.size(), std::optional<OccurrenceId> { } /* VHDL support storage: no hierarchy scope */); // gate BE H5
    design_.container_object_info_.push_back(ContainerObjectInfo {
        counter, name + ".@issued", issued, source, false,
        frontend::PortDirection::Unknown, std::nullopt });
    design_.container_object_info_.back().origin = support::GeneratedObjectOrigin::vhdl_support_storage;
    design_.container_objects_.push_back(ContainerObject {
        name + ".@issued", default_container_value(issued), std::nullopt });
    design_.container_by_name_.emplace(name + ".@issued", counter);
    design_.vhdl_protected_pools_.insert_or_assign(
        (body != nullptr ? *body : protected_type).id.value(), anchor);
    design_.container_companions_.insert_or_assign(
        CompanionKey { anchor, CompanionRole::protected_issued }, counter);
    return anchor;
}

bool Lowerer::hir_vhdl_protected_pool_anchor(
    const ContainerObjectId anchor) const
{
    return anchor < design_.container_object_info_.size()
        && design_.container_object_info_[anchor].type.associative;
}

RegisterId Lowerer::lower_hir_vhdl_protected_allocator(
    const semantic::vhdl::TypeDefinition& protected_type,
    const frontend::SourceSpan& source)
{
    const auto anchor = hir_vhdl_protected_pool(protected_type, source);
    // The pool's counter, its companion (gate BE H-PO).
    const auto counter = design_.container_companions_.at(
        CompanionKey { anchor, CompanionRole::protected_issued });
    if (semantic::lookup_verify_enabled()
        && design_.container_by_name_.at(
               design_.container_object_info_[anchor].name.substr(
                   0U, design_.container_object_info_[anchor].name.size()
                       - std::string_view { ".@protected" }.size())
               + ".@issued")
            != counter) {
        semantic::lookup_mismatch("protected pool counter");
    }
    const auto& type = design_.container_object_info_[counter].type;
    const auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);
    const auto container = allocate_container_register(type);
    const auto last = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        ReadContainerObject { container, ContainerRef::direct(counter) });
    process_.operations.emplace_back(
        ContainerRead { last, container, zero, true, false });
    const auto one
        = load_constant(unsigned_value(1U, 32U), frontend::ValueDomain::Bit2);
    const auto handle = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary {
        BinaryOperator::add_unsigned, handle, last, one });
    process_.operations.emplace_back(
        ContainerWrite { container, zero, handle, true, false });
    process_.operations.emplace_back(
        WriteContainerObject { ContainerRef::direct(counter), container, std::nullopt });
    // A new object's private variables take their initial values when its
    // first method runs, as a declared object's do (IEEE 1076-2008 5.6.2).
    return handle;
}

std::optional<RegisterId> Lowerer::hir_vhdl_protected_call_receiver(
    const std::string_view call_name, const semantic::ScopeId scope,
    const semantic::vhdl::Name* stored) const
{
    const auto selected = selected_vhdl_name(call_name);
    if (!selected) {
        // An unprefixed call of a sibling method runs on the calling
        // method's object (IEEE 1076-2008 5.6.2), also from a subprogram
        // declared in that method (12.1): the nearest enclosing frame that
        // runs on an object.
        auto method_frame = active_hir_callable_;
        for (std::size_t depth { }; method_frame
             && hir_callable_frames_[*method_frame].vhdl_protected_members.empty()
             && depth < hir_callable_frames_.size();
             ++depth) {
            method_frame = hir_enclosing_callable_frame(
                hir_callable_frames_[*method_frame]);
        }
        return method_frame
            ? hir_callable_frames_[*method_frame].vhdl_protected_index
            : std::nullopt;
    }
    if (hir_vhdl_access_protected_type(scope, selected->object, stored)
        == nullptr) {
        return std::nullopt;
    }
    const auto object_id = find_vhdl_object(
        *specialized_hir_unit_, scope, selected->object, stored);
    const auto binding = object_id
        ? hir_runtime_binding(*object_id, hir_process_scope_, true)
        : std::nullopt;
    return binding ? binding->local : std::nullopt;
}

std::optional<semantic::CompiledVhdlPackageMember>
Lowerer::hir_vhdl_protected_instance(
    const semantic::ScopeId scope, const std::string_view object,
    const semantic::vhdl::Name* stored) const
{
    const auto object_id = find_vhdl_object(
        *specialized_hir_unit_, scope, object, stored);
    const auto declaration = object_id
        ? specialized_hir_unit_->find_declaration(*object_id)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype) {
        return std::nullopt;
    }
    // An object named through a package instance (`inst.obj`) is that
    // instance's copy, so its generic actuals type the protected type's
    // items whichever other instances of the template exist (IEEE
    // 1076-2008 4.9, 6.5.7.2).
    std::optional<semantic::CompiledVhdlPackageMember> named;
    if (object.find('.') != std::string_view::npos) {
        semantic::vhdl::Name object_name;
        object_name.spelling = std::string { object };
        object_name.canonical = object_name.spelling;
        const auto owners = hir_resolver().resolve_vhdl_package_members(
            object_name, scope);
        if (owners.candidates.size() == 1U
            && owners.candidates.front().package_instance) {
            named = owners.candidates.front();
        }
    }
    // The protected type of a package instance's object is the instance's
    // 4.9 copy analysis selected (gate BD2 K3): no generic environment.
    return named;
}

std::vector<semantic::CompiledVhdlCallableResolution>
Lowerer::hir_vhdl_protected_method_resolutions(
    const semantic::vhdl::Name& name, const semantic::ScopeId scope,
    const bool function) const
{
    std::vector<semantic::CompiledVhdlCallableResolution> result;
    // Only a protected type declares methods (IEEE 1076-2008 5.6.2).
    if (specialized_hir_unit_ == nullptr
        || !hir_vhdl_design_has_protected_types()) {
        return result;
    }
    // A method is denoted by a name name analysis resolved (12.3), or by a
    // method alias the typing selected (6.6.3, 12.5); an operator symbol,
    // attribute designator or other text that is no analyzed name denotes
    // no method (5.6.2).
    if (!name.analyzed) {
        return result;
    }
    auto selected = selected_vhdl_name(name.text());
    auto object_scope = scope;
    // The object's stored name: the call's own name, or the alias target
    // of a method alias (6.6.3).
    const semantic::vhdl::Name* object_name = &name;
    const auto method_alias = selected
        ? find_protected_member_alias(*specialized_hir_unit_,
              hir_vhdl_protected_type(scope, selected->object, &name),
              selected->member)
        : find_protected_method_alias(
              *specialized_hir_unit_, scope, name.text(), &name);
    if (method_alias) {
        selected = method_alias->target;
        object_scope = method_alias->alias->scope;
        object_name = method_alias->alias->alias_target
            ? &*method_alias->alias->alias_target : nullptr;
    }
    if (!selected) {
        return result;
    }
    const auto* body = protected_body_of(*specialized_hir_unit_,
        hir_vhdl_protected_type(object_scope, selected->object, object_name));
    if (body == nullptr) {
        return result;
    }
    // A protected type declared in an instance of a generic package has
    // that instance's generic actuals (IEEE 1076-2008 4.9, 5.6.2).
    std::optional<semantic::DeclarationId> package_instance;
    std::vector<semantic::DeclarationId> enclosing_package_instances;
    if (const auto instance
        = hir_vhdl_protected_instance(object_scope, selected->object, object_name)) {
        package_instance = instance->package_instance;
        enclosing_package_instances = instance->enclosing_package_instances;
    }
    // Every method body of the object's protected type body (5.6.3) is a
    // candidate: the caller selects the one completing the method the
    // typing stored (hir_vhdl_stored_candidate, 12.5, 4.10), never one
    // whose designator matches the call's spelling.
    for (const auto member_id : body->protected_members) {
        const auto* member = find_vhdl_declaration(
            *specialized_hir_unit_, member_id);
        if (member == nullptr || !member->callable
            || member->callable->function != function
            || !member->callable->defined) {
            continue;
        }
        // An alias's signature selects among the method's overloads by
        // profile (4.5.3).
        if (method_alias
            && (method_alias->alias->alias_signature->result.has_value()
                    != function
                || method_alias->alias->alias_signature->parameters.size()
                    != member->callable->formals.size())) {
            continue;
        }
        result.push_back({ member_id, member_id, package_instance,
            enclosing_package_instances });
        // A method of an object the instance's own subprogram names runs
        // with that instance's generics (IEEE 1076-2008 4.9).
        if (!package_instance && active_hir_callable_
            && !hir_vhdl_callable_package_instance(result.back()).empty()) {
            const auto& path = hir_callable_frames_[*active_hir_callable_]
                                   .vhdl_package_instance_path;
            result.back().package_instance = path.back();
            result.back().enclosing_package_instances.assign(
                path.begin(), path.end() - 1);
        }
    }
    return result;
}

bool Lowerer::is_hir_vhdl_protected_expression(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || !expression->vhdl->referenced_name
        || (expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
            && expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::name
            && expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::index)) {
        return false;
    }
    // A call of the method of a protected object whose declaration the
    // typing stored (12.5).
    return expression->vhdl->resolved_declaration
        && hir_vhdl_stored_candidate(
               hir_vhdl_protected_method_resolutions(
                   *expression->vhdl->referenced_name,
                   expression->vhdl->scope, true),
               *expression->vhdl->resolved_declaration, true)
               .has_value();
}

std::optional<ContainerObjectId> Lowerer::hir_vhdl_protected_anchor(
    const std::string_view object, const semantic::ScopeId scope,
    const semantic::vhdl::Name* stored) const
{
    if (const auto* designated = hir_vhdl_access_protected_type(
            scope, object, stored)) {
        return find_hir_vhdl_protected_pool(*designated);
    }
    std::optional<ContainerObjectId> anchor;
    if (const auto object_id = find_vhdl_object(
            *specialized_hir_unit_, scope, object, stored)) {
        // A protected-type formal denotes its actual object, also where a
        // subprogram nested in its own names it (12.3).
        for (auto frame = active_hir_callable_; frame;) {
            const auto& active = hir_callable_frames_[*frame];
            const auto formal = active.vhdl_protected_formals.find(
                object_id->value());
            if (formal != active.vhdl_protected_formals.end()) {
                return formal->second;
            }
            frame = hir_enclosing_callable_frame(active);
        }
        const auto storage_key
            = hir_vhdl_local_protected_storage_key(*object_id);
        const auto keyed_local = storage_key
            ? design_.declaration_containers_.find(*storage_key)
            : design_.declaration_containers_.end();
        const auto local = hir_vhdl_local_protected_anchors_.find(
            hir_vhdl_local_protected_key(*object_id));
        // A shared variable of a generic-mapped package copy (4.9) is
        // bound by its declaration (each copy declares the same name).
        const auto* const copied = find_vhdl_declaration(
            *specialized_hir_unit_, *object_id);
        const auto* const copy_anchor = copied == nullptr ? nullptr
            : container_objects_.find_storage(vhdl_package_object_key(
                  *object_id, copied->name + ".@protected"));
        // A package's shared variable not bound in this region yet: its
        // package is elaborated after the region that names it (14.2).
        const auto package_object = copy_anchor == nullptr
                && copied != nullptr && package_protected_object_
                && copied->form == semantic::vhdl::DeclarationForm::variable
                && copied->shared
            ? request_package_protected_object(*object_id)
            : std::nullopt;
        if (copy_anchor != nullptr) {
            anchor = *copy_anchor;
        } else if (package_object) {
            anchor = *package_object;
        } else if (keyed_local != design_.declaration_containers_.end()) {
            anchor = keyed_local->second;
        } else if (storage_key) {
            // Keyed by occurrence (gate BE H-PO): no such object exists
            // yet in this occurrence.
        } else if (local != hir_vhdl_local_protected_anchors_.end()) {
            anchor = local->second;
        } else if (semantic::lookup_verify_enabled()) {
            // Gate BE R5 H-PO: an object is found by its declaration (and
            // occurrence), never by the text of a name prefix. Verify mode
            // checks that the retired prefix scan finds no object either.
            const auto prefix = hir_vhdl_local_protected_key(*object_id)
                + ".";
            if (design_.protected_object_first_with_prefix(prefix)) {
                semantic::lookup_mismatch(
                    "hir_vhdl_protected_anchor retired prefix scan");
            }
        }
    }
    if (!anchor) {
        // The object analysis resolved the name to (IEEE 1076-2019 12.3),
        // by its declaration (gate BE H-PO).
        const auto object_id = find_vhdl_object(
            *specialized_hir_unit_, scope, object, stored);
        // The object of this occurrence or of an enclosing scope of the
        // same instance: the name lookup it replaces found one iteration's
        // object for every iteration of a loop generate (IEEE 1076-2019
        // 14.5.3), so it is no verify reference here.
        const auto* const keyed = object_id && occurrence_
            ? find_occurrence_storage(design_.occurrences_,
                  design_.declaration_containers_, occurrence_, *object_id,
                  StorageRole::protected_object)
            : nullptr;
        if (keyed != nullptr) {
            anchor = *keyed;
        } else if (semantic::lookup_verify_enabled()
            && find_protected_storage(container_objects_, object, "@protected")) {
            // Gate BE R5 H-PO: the retired search by the object's text
            // (case-insensitive scan of the bindings) finds nothing either.
            semantic::lookup_mismatch(
                "hir_vhdl_protected_anchor retired text binding scan");
        }
    }
    if (!anchor && object.find('.') != std::string_view::npos) {
        // An object named through a package instance (`inst.obj`) is that
        // instance's own object (IEEE 1076-2008 4.9, 6.5.7.2), bound by the
        // instance declaration: every instance of a template shares the
        // template's declaration source.
        semantic::vhdl::Name object_name;
        object_name.spelling = std::string { object };
        object_name.canonical = object_name.spelling;
        const auto owners = hir_resolver().resolve_vhdl_package_members(
            object_name, scope);
        const auto* member = owners.candidates.size() == 1U
                && owners.candidates.front().package_instance
            ? find_vhdl_declaration(
                  *specialized_hir_unit_, owners.candidates.front().member)
            : nullptr;
        if (member != nullptr) {
            const auto* const found = container_objects_.find_storage(
                vhdl_package_object_key(
                    hir_vhdl_package_member_path(owners.candidates.front()),
                    member->name + ".@protected"));
            if (found != nullptr) {
                anchor = *found;
            }
        }
    }
    if (!anchor) {
        // A shared variable of a package body is visible only to that
        // body's subprograms, which run in their callers' units: find the
        // elaborated object its declaration made, when only one did.
        const auto object_id = find_vhdl_object(
            *specialized_hir_unit_, scope, object, stored);
        const auto* declaration = object_id
            ? find_vhdl_declaration(*specialized_hir_unit_, *object_id)
            : nullptr;
        // Within a subprogram of a generic package instance, the body's
        // object is that instance's (IEEE 1076-2008 4.9).
        const auto* instance = active_hir_callable_
                && !hir_callable_frames_[*active_hir_callable_]
                        .vhdl_package_instance_path.empty()
            ? &hir_callable_frames_[*active_hir_callable_]
                   .vhdl_package_instance_path
            : nullptr;
        if (declaration != nullptr && instance != nullptr
            && declaration->form == semantic::vhdl::DeclarationForm::variable) {
            const auto span = hir_source_span(declaration->source);
            const auto* const found = container_objects_.find_storage(
                vhdl_package_object_key(
                    *instance, declaration->name + ".@protected"));
            // BD2 E1 R2c: the objects of that span (ElaboratedDesign index,
            // table order); the old predicate runs unchanged.
            const auto span_objects = design_.protected_objects_at_span(span);
            if (found != nullptr
                && std::ranges::any_of(span_objects,
                    [&](const std::uint32_t position) {
                        const auto& candidate
                            = design_.vhdl_protected_object_info_[position];
                        return candidate.declaration_span == span
                            && !candidate.members.empty()
                            && candidate.members.front().storage
                                == *found;
                    })) {
                anchor = *found;
            }
        }
        if (!anchor && declaration != nullptr
            && declaration->form == semantic::vhdl::DeclarationForm::variable) {
            const auto span = hir_source_span(declaration->source);
            const auto declared = [&](const VhdlProtectedObjectInfo& candidate) {
                // Objects of processes and subprograms, pools and their
                // private protected variables are named by a storage key
                // (storage_key_name, gate BE H5), never told by their name's
                // text (an extended identifier may hold '@', 15.4.3; NGF 36).
                if (semantic::lookup_verify_enabled()
                    && candidate.storage_key_name
                        != (candidate.name.find('@') != std::string::npos)) {
                    semantic::lookup_mismatch("hir_vhdl_protected_object declared");
                }
                return !candidate.members.empty()
                    && !candidate.storage_key_name
                    && candidate.declaration_span == span;
            };
            // BD2 E1 R2c: the objects of that span (ElaboratedDesign index,
            // table order): the first satisfying `declared`, provided it is
            // the only one.
            std::size_t declared_count { };
            const VhdlProtectedObjectInfo* declared_first = nullptr;
            for (const auto position :
                design_.protected_objects_at_span(span)) {
                const auto& candidate
                    = design_.vhdl_protected_object_info_[position];
                if (declared(candidate)) {
                    if (declared_first == nullptr) {
                        declared_first = &candidate;
                    }
                    ++declared_count;
                }
            }
            if (declared_first != nullptr && declared_count == 1U) {
                anchor = declared_first->members.front().storage;
            }
        }
    }
    if (!anchor) {
        // An object alias reaches the aliased object's anchor.
        const auto object_id = find_vhdl_object(
            *specialized_hir_unit_, scope, object, stored);
        const auto* declaration = object_id
            ? find_vhdl_declaration(*specialized_hir_unit_, *object_id)
            : nullptr;
        // Gate BE R5 H-PO: an alias's object is found through the alias's
        // declaration above; verify mode checks that the retired search by
        // the aliased name's text finds nothing either.
        if (semantic::lookup_verify_enabled() && declaration != nullptr
            && !equal_ignoring_ascii_case(declaration->name, object)
            && find_protected_storage(
                container_objects_, declaration->name, "@protected")) {
            semantic::lookup_mismatch(
                "hir_vhdl_protected_anchor retired alias text scan");
        }
    }
    // (An object found by its name, not through the active frame: its
    // identity, which a program reaching objects through slots refuses.)
    if (anchor) {
        hir_protected_object_identities_.insert(*anchor);
    }
    return anchor;
}

const semantic::vhdl::TypeDefinition*
Lowerer::hir_vhdl_subtype_protected_type(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    return specialized_hir_unit_ != nullptr
        ? find_protected_type(*specialized_hir_unit_, subtype)
        : nullptr;
}

std::optional<semantic::vhdl::Name>
Lowerer::hir_vhdl_operator_call_name(
    const semantic::vhdl::Expression& call) const
{
    using Kind = semantic::vhdl::ExpressionKind;
    if (call.kind == Kind::name || call.kind == Kind::call
        || !call.referenced_name) {
        return std::nullopt;
    }
    auto name = *call.referenced_name;
    name.selected = call.resolved_declaration;
    name.overloads.clear();
    name.analyzed = true;
    name.selected_parts = 0;
    return name;
}

std::optional<std::vector<Lowerer::HirVhdlProtectedMember>>
Lowerer::hir_vhdl_protected_call_members(const std::string_view call_name,
    const semantic::ScopeId scope,
    const semantic::DeclarationId method,
    const semantic::vhdl::Name* stored) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    auto selected = selected_vhdl_name(call_name);
    auto object_scope = scope;
    // The object's stored name: the call's own name, or the alias target
    // of a method alias (6.6.3).
    const semantic::vhdl::Name* object_name = stored;
    if (!selected) {
        if (const auto method_alias = find_protected_method_alias(
                *specialized_hir_unit_, scope, call_name, stored)) {
            selected = method_alias->target;
            object_scope = method_alias->alias->scope;
            object_name = method_alias->alias->alias_target
                ? &*method_alias->alias->alias_target : nullptr;
        }
    }
    const auto member_alias = selected
        ? find_protected_member_alias(*specialized_hir_unit_,
              hir_vhdl_protected_type(object_scope, selected->object, object_name),
              selected->member)
        : std::nullopt;
    const auto* body = selected
        ? protected_body_of(*specialized_hir_unit_,
              hir_vhdl_protected_type(object_scope, selected->object, object_name))
        : nullptr;
    if (body == nullptr) {
        // An unprefixed call of a sibling method runs on the active
        // method's object (IEEE 1076-2008 5.6.2). So does a call of a
        // subprogram declared in that method (12.1), whose body reads and
        // writes the object's private variables (`check_received_instance`
        // of UVVM generic_sb_pkg's check_received), and a sibling call
        // from such a subprogram: the nearest enclosing frame that runs on
        // an object and either is a sibling of the callee or lexically
        // encloses it.
        const auto* callee = find_vhdl_declaration(
            *specialized_hir_unit_, method);
        if (callee == nullptr || !callee->scope.valid()) {
            return std::nullopt;
        }
        const auto& semantics = specialized_hir_unit_->design().semantics;
        auto frame_index = active_hir_callable_;
        for (std::size_t depth { }; frame_index
             && depth < hir_callable_frames_.size();
             ++depth) {
            const auto& frame = hir_callable_frames_[*frame_index];
            if (!frame.vhdl_protected_members.empty()) {
                const auto* caller = find_vhdl_declaration(
                    *specialized_hir_unit_, frame.declaration);
                if (caller != nullptr
                    && (callee->scope == caller->scope
                        || (frame.scope.valid()
                            && semantic::scope_within(
                                semantics, callee->scope, frame.scope)))) {
                    return frame.vhdl_protected_members;
                }
            }
            frame_index = hir_enclosing_callable_frame(frame);
        }
        return std::nullopt;
    }
    auto* const lowerer = const_cast<Lowerer*>(this);
    if (const auto* designated = hir_vhdl_access_protected_type(
            object_scope, selected->object, object_name)) {
        (void)lowerer->hir_vhdl_protected_pool(
            *designated, frontend::SourceSpan { });
    }
    const auto anchor = hir_vhdl_protected_anchor(
        selected->object, object_scope, object_name);
    if (!anchor) {
        return std::nullopt;
    }
    // The object's own path names the items of its body. A protected-type
    // formal denotes its actual, whose path is recorded where it is named.
    if (!hir_vhdl_protected_paths_.contains(*anchor)) {
        const auto object_id = find_vhdl_object(
            *specialized_hir_unit_, object_scope, selected->object, object_name);
        const auto* declaration = object_id
            ? find_vhdl_declaration(*specialized_hir_unit_, *object_id)
            : nullptr;
        const bool formal = object_id && [&] {
            for (auto frame = active_hir_callable_; frame;) {
                const auto& active = hir_callable_frames_[*frame];
                if (active.vhdl_protected_formals.contains(
                        object_id->value())) {
                    return true;
                }
                frame = hir_enclosing_callable_frame(active);
            }
            return false;
        }();
        if (declaration != nullptr && !formal) {
            auto name = declaration->name;
            lowercase_ascii(name);
            const auto path = hir_vhdl_path_text(
                name, false, object_id, std::nullopt, { });
            const auto instance_path = hir_vhdl_path_text(
                name, true, object_id, std::nullopt, { });
            if (path && instance_path) {
                lowerer->hir_vhdl_protected_paths_.emplace(
                    *anchor, std::pair { *path, *instance_path });
            }
        }
    }
    auto storage = lowerer->hir_vhdl_protected_object_storage(
        *anchor, *body);
    if (!member_alias || !storage) {
        return storage;
    }
    // The alias's method runs on the private variable it names.
    const auto& target = member_alias->target;
    const auto nested_scope = member_alias->alias->scope;
    const auto* nested_name = member_alias->alias->alias_target
        ? &*member_alias->alias->alias_target : nullptr;
    const auto nested_id = find_vhdl_object(
        *specialized_hir_unit_, nested_scope, target.object, nested_name);
    const auto* nested_body = protected_body_of(*specialized_hir_unit_,
        hir_vhdl_protected_type(nested_scope, target.object, nested_name));
    const auto nested = nested_id
        ? std::ranges::find(*storage, *nested_id,
              &HirVhdlProtectedMember::declaration)
        : storage->end();
    if (nested_body == nullptr || nested == storage->end()) {
        return std::nullopt;
    }
    return lowerer->hir_vhdl_protected_object_storage(
        nested->storage, *nested_body);
}

std::string Lowerer::hir_vhdl_local_protected_key(
    const semantic::DeclarationId declaration) const
{
    return hierarchy_ + "@" + std::to_string(declaration.value());
}

std::optional<DeclarationStorageKey>
Lowerer::hir_vhdl_local_protected_storage_key(
    const semantic::DeclarationId declaration) const
{
    if (!occurrence_) {
        return std::nullopt;
    }
    if (semantic::lookup_verify_enabled()
        && design_.occurrences_.at(*occurrence_).path != hierarchy_) {
        std::fprintf(stderr,
            "FSIM_VERIFY_LOOKUP_INDEXES: lowering '%s' with occurrence "
            "'%s'\n",
            hierarchy_.c_str(),
            design_.occurrences_.at(*occurrence_).path.c_str());
        semantic::lookup_mismatch("hir_vhdl_local_protected_storage_key");
    }
    return DeclarationStorageKey { *occurrence_, declaration,
        StorageRole::protected_object };
}

ContainerObjectId Lowerer::create_hir_vhdl_protected_anchor(
    const std::string& name, const std::string& type_name,
    const frontend::SourceSpan& source,
    const std::optional<OccurrenceId> owner)
{
    ContainerType type;
    type.element_width = 1U;
    type.two_state = true;
    type.fixed = true;
    type.index_left = 0;
    type.index_right = 0;
    type.dimensions.push_back({ 0, 0 });
    guard_design_write();
    const auto storage = static_cast<ContainerObjectId>(
        design_.container_objects_.size());
    ElaboratedDesign::record_owner(design_.container_owners_,
        design_.container_object_info_.size(), owner); // gate BE H5
    design_.container_object_info_.push_back(ContainerObjectInfo {
        storage, name + ".@protected", type, source, false,
        frontend::PortDirection::Unknown, std::nullopt });
    design_.container_object_info_.back().origin = support::GeneratedObjectOrigin::vhdl_support_storage;
    design_.container_objects_.push_back(ContainerObject {
        name + ".@protected", default_container_value(type), std::nullopt });
    design_.container_by_name_.emplace(name + ".@protected", storage);
    VhdlProtectedObjectInfo object;
    object.id = static_cast<VhdlProtectedObjectId>(
        design_.vhdl_protected_object_info_.size());
    object.name = name;
    object.type_name = type_name;
    object.declaration_span = source;
    object.members.push_back(VhdlProtectedMemberInfo {
        "@protected", false, 0U, 1U, storage, source });
    design_.vhdl_protected_object_info_.push_back(std::move(object));
    return storage;
}

std::optional<Lowerer::HirLazyGlobalConstant>
Lowerer::hir_vhdl_lazy_global_constant(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr
        || materializing_hir_vhdl_global_constant_) {
        return std::nullopt;
    }
    auto root_id = expression_id;
    for (;;) {
        const auto expression = specialized_hir_unit_->find_expression(root_id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto kind = expression->vhdl->kind;
        if (kind == semantic::vhdl::ExpressionKind::name) {
            break;
        }
        if ((kind != semantic::vhdl::ExpressionKind::index
                && kind != semantic::vhdl::ExpressionKind::slice)
            || expression->vhdl->operands.empty()) {
            return std::nullopt;
        }
        root_id = expression->vhdl->operands.front();
    }
    const auto root = specialized_hir_unit_->find_expression(root_id);
    if (!root || root->vhdl == nullptr
        || root->vhdl->kind != semantic::vhdl::ExpressionKind::name
        || !root->vhdl->referenced_name
        || !root->vhdl->referenced_name->selected) {
        return std::nullopt;
    }
    const auto declaration_id = *root->vhdl->referenced_name->selected;
    if (hir_local_registers_.contains(declaration_id.value())) {
        return std::nullopt;
    }
    const auto* declaration = find_vhdl_declaration(
        *specialized_hir_unit_, declaration_id);
    if (declaration == nullptr
        || declaration->form != semantic::vhdl::DeclarationForm::constant
        || !declaration->initializer
        || !hir_vhdl_local_vector_constant(*declaration)) {
        return std::nullopt;
    }
    // Container storage holds two- and four-state values only.
    if (declaration->subtype) {
        const auto effective = hir_effective_vhdl_subtype(
            *declaration->subtype);
        if (!effective
            || effective->domain == semantic::vhdl::ValueDomain::logic9) {
            return std::nullopt;
        }
    }
    // A constant of a package instance is the instance's 4.9 copy analysis
    // selected (gate BD2 K3), whose initializer names the instance's
    // actuals: no generic environment to bind.
    std::optional<semantic::CompiledVhdlPackageMember> instance;
    // A value the elaborator folds needs no run-time storage. The name is
    // folded as its readers fold it (an initializer that calls a function,
    // `b2i(USE_EUCLID /= 0)`, is folded through the elaboration-time
    // evaluation of the constant, not as an expression of its own).
    if (specialized_hir_unit_->evaluate_integral_expression(root_id)
        || specialized_hir_unit_->evaluate_vhdl_constant_expression(root_id)
        || (!instance
            && specialized_hir_unit_->evaluate_vhdl_constant_expression(
                *declaration->initializer))) {
        return std::nullopt;
    }
    // Neither does a constant elaborated into a read-only signal (IEEE
    // 1076-2008 14.4.2.1).
    if (const auto binding = hir_runtime_binding(
            declaration_id, hir_process_scope_, false);
        binding && binding->signal && !binding->signal_selection
        && hir_read_only_signal(*binding->signal)) {
        return std::nullopt;
    }
    // Only declarations outside processes and subprograms; their locals
    // are initialized where they are declared.
    if (!hir_vhdl_design_level_declaration(*declaration)) {
        return std::nullopt;
    }
    return HirLazyGlobalConstant { declaration_id, std::move(instance) };
}

bool Lowerer::hir_vhdl_design_level_declaration(
    const semantic::vhdl::Declaration& declaration) const
{
    const auto& scopes = specialized_hir_unit_->design().semantics.scopes();
    for (auto scope = declaration.scope;
         scope.valid() && scope.value() < scopes.size();) {
        // BD2 E1 R2: any process in the scope (hub processes_in_scope), or
        // any VHDL callable whose nested scope it is (hub callables_by_scope
        // keeps the first VHDL one; the record is re-checked).
        const auto& scope_design = specialized_hir_unit_->design();
        const auto scope_callable = scope_design.callable_of_scope(scope);
        const auto* scope_callable_record = scope_callable
            ? scope_design.vhdl_hir.find_declaration(*scope_callable)
            : nullptr;
        const bool scope_hosts_code
            = !scope_design.vhdl_processes_in_scope(scope).empty()
            || (scope_callable_record != nullptr
                && scope_callable_record->callable
                && scope_callable_record->nested_scope
                && *scope_callable_record->nested_scope == scope);
        if (scope_hosts_code) {
            return false;
        }
        const auto& parent = scopes[scope.value()].parent;
        if (!parent) {
            break;
        }
        scope = *parent;
    }
    return true;
}

std::string Lowerer::hir_vhdl_support_storage_name(const std::string_view scope,
    const std::string_view instances, const semantic::DeclarationId declaration,
    const std::string_view name, const std::uint32_t role)
{
    static constexpr std::array<std::string_view, 4> roles {
        ".@opened", ".@handle", ".@initialized", ".@value"
    };
    std::string text { role < 2U ? "@vhdl-file:" : "@vhdl-constant:" };
    text.append(scope).append("@").append(instances);
    text.append(std::to_string(declaration.value())).append(".").append(name);
    text.append(roles.at(role));
    return text;
}

std::string Lowerer::hir_vhdl_heap_storage_name(
    const std::string_view owner, const std::uint32_t type, const bool handles)
{
    std::string text { owner };
    text.append(".@vhdl-heap.").append(std::to_string(type));
    text.append(handles ? ".handles" : ".objects");
    return text;
}

ContainerObjectId Lowerer::make_hir_design_container(const HirMadeContainer& made,
    const std::string& name, const ContainerType& type,
    const frontend::SourceSpan& span, const std::optional<OccurrenceId> owner)
{
    const auto objects = design_object_count();
    const auto writes = design_writes_noted();
    guard_design_write();
    const auto storage = static_cast<ContainerObjectId>(
        design_.container_objects_.size());
    ElaboratedDesign::record_owner(design_.container_owners_,
        design_.container_object_info_.size(), owner); // gate BE H5
    design_.container_object_info_.push_back(ContainerObjectInfo {
        storage, name, type, span, false, frontend::PortDirection::Unknown,
        std::nullopt });
    if (made.kind == HirMadeContainer::support) {
        design_.container_object_info_.back().origin
            = support::GeneratedObjectOrigin::vhdl_support_storage;
    }
    design_.container_objects_.push_back(ContainerObject {
        name, default_container_value(type), std::nullopt });
    design_.container_by_name_.emplace(name, storage);
    body_cache_note_made_container(made, storage, objects, writes);
    return storage;
}

std::vector<Lowerer::HirVhdlGlobalFile> Lowerer::bind_hir_vhdl_global_files(
    const std::span<const semantic::ExpressionId> actuals)
{
    // A file object's support storage is made once (vhdl_support_storage_).
    const CachedDesignObjectScope made_once { *this };
    std::vector<HirVhdlGlobalFile> bound;
    if (specialized_hir_unit_ == nullptr) {
        return bound;
    }
    for (const auto actual : actuals) {
        // The file a name or an object alias of it denotes (IEEE 1076-2008
        // 6.6.2).
        const auto declaration_id = hir_vhdl_file_object(actual);
        if (!declaration_id
            || hir_local_registers_.contains(declaration_id->value())) {
            continue;
        }
        const auto* declaration = find_vhdl_declaration(
            *specialized_hir_unit_, *declaration_id);
        if (declaration == nullptr
            || declaration->form != semantic::vhdl::DeclarationForm::file
            || !hir_vhdl_design_level_declaration(*declaration)) {
            continue;
        }
        // A file object of an architecture, block or package is shared by
        // its processes (IEEE 1076-2008 6.4.2.5); the first user opens it.
        const auto& scopes = specialized_hir_unit_->design().semantics.scopes();
        const auto unit = declaration->scope.valid()
                && declaration->scope.value() < scopes.size()
            ? specialized_hir_unit_->design().find_unit(
                  scopes[declaration->scope.value()].unit)
            : std::nullopt;
        const bool package = unit && unit->vhdl != nullptr
            && unit->vhdl->kind == semantic::vhdl::UnitKind::package;
        const auto scope = package ? std::string_view { "package" }
                                   : std::string_view { hierarchy_ };
        // By the occurrence and the declaration (gate BE H6); the name only
        // names the storage.
        if (!package && !occurrence_ && semantic::lookup_verify_enabled()) {
            semantic::lookup_mismatch("VHDL file storage without occurrence");
        }
        const auto storage_for = [&](const std::string& name,
                                     const std::uint32_t width,
                                     const std::uint8_t role) {
            const auto storage_key = std::tuple { package
                    ? ~std::uint64_t { }
                    : static_cast<std::uint64_t>(
                          occurrence_.value_or(OccurrenceId { }).value()),
                std::vector<std::uint64_t> { },
                static_cast<std::uint64_t>(declaration_id->value()), role };
            auto found = design_.vhdl_support_storage_.find(storage_key);
            if (found == design_.vhdl_support_storage_.end()) {
                ContainerType type;
                type.element_width = width;
                type.two_state = true;
                type.fixed = true;
                type.index_left = 0;
                type.index_right = 0;
                type.dimensions.push_back({ 0, 0 });
                // VHDL support storage: no hierarchy scope (gate BE H5).
                const auto storage = make_hir_design_container(
                    HirMadeContainer { HirMadeContainer::support, package, declaration_id->value(), role },
                    name, type, hir_source_span(declaration->source), std::nullopt);
                found = design_.vhdl_support_storage_
                            .emplace(storage_key, storage)
                            .first;
            }
            return found->second;
        };
        const auto flag_storage = storage_for(hir_vhdl_support_storage_name(
            scope, { }, *declaration_id, declaration->name, 0U), 1U, 0U);
        const auto handle_storage = storage_for(hir_vhdl_support_storage_name(
            scope, { }, *declaration_id, declaration->name, 1U), 32U, 1U);
        if (package) {
            hir_vhdl_package_support_objects_.insert(flag_storage);
            hir_vhdl_package_support_objects_.insert(handle_storage);
        }
        const auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);
        const auto flag_container = allocate_container_register(
            design_.container_object_info_[flag_storage].type);
        const auto opened = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(
            ReadContainerObject { flag_container, ContainerRef::direct(flag_storage) });
        process_.operations.emplace_back(ContainerRead {
            opened, flag_container, zero, true, false });
        const auto branch = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Branch {
            opened, 0U, 0U, UnknownBranchPolicy::when_false });
        const auto initialize = static_cast<InstructionIndex>(
            process_.operations.size());
        materializing_hir_vhdl_global_constant_ = true;
        const std::array declarations { *declaration_id };
        const bool initialized = initialize_hir_declarations(declarations);
        materializing_hir_vhdl_global_constant_ = false;
        const auto local = hir_local_registers_.find(declaration_id->value());
        if (!initialized || local == hir_local_registers_.end()
            || register_width(local->second) != 32U) {
            hir_local_registers_.erase(declaration_id->value());
            continue;
        }
        const auto handle = local->second;
        const auto handle_container = allocate_container_register(
            design_.container_object_info_[handle_storage].type);
        process_.operations.emplace_back(
            ReadContainerObject { handle_container, ContainerRef::direct(handle_storage) });
        process_.operations.emplace_back(
            ContainerWrite { handle_container, zero, handle, true, false });
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(handle_storage), handle_container, std::nullopt });
        process_.operations.emplace_back(ContainerWrite {
            flag_container, zero,
            load_integer(1, 1U, frontend::ValueDomain::Bit2), true, false });
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(flag_storage), flag_container, std::nullopt });
        const auto load = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations[branch] = Branch {
            opened, load, initialize, UnknownBranchPolicy::when_false };
        process_.operations.emplace_back(
            ReadContainerObject { handle_container, ContainerRef::direct(handle_storage) });
        process_.operations.emplace_back(ContainerRead {
            handle, handle_container, zero, true, false });
        bound.push_back({ *declaration_id, handle_storage, handle });
    }
    return bound;
}

void Lowerer::release_hir_vhdl_global_files(
    const std::span<const HirVhdlGlobalFile> files)
{
    const auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);
    for (const auto& file : files) {
        // FILE_OPEN and FILE_CLOSE may have changed the handle.
        const auto current = hir_local_registers_.find(
            file.declaration.value());
        const auto handle = current != hir_local_registers_.end()
            ? current->second
            : file.handle;
        const auto container = allocate_container_register(
            design_.container_object_info_[file.storage].type);
        process_.operations.emplace_back(
            ReadContainerObject { container, ContainerRef::direct(file.storage) });
        process_.operations.emplace_back(
            ContainerWrite { container, zero, handle, true, false });
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(file.storage), container, std::nullopt });
        hir_local_registers_.erase(file.declaration.value());
    }
}

bool Lowerer::materialize_hir_vhdl_global_constant(
    const HirLazyGlobalConstant& constant)
{
    // Its support storage is made once (vhdl_support_storage_).
    const CachedDesignObjectScope made_once { *this };
    const auto declaration_id = constant.declaration;
    const auto* declaration = find_vhdl_declaration(
        *specialized_hir_unit_, declaration_id);
    if (declaration == nullptr) {
        return false;
    }
    const auto& scopes = specialized_hir_unit_->design().semantics.scopes();
    const auto unit = declaration->scope.valid()
            && declaration->scope.value() < scopes.size()
        ? specialized_hir_unit_->design().find_unit(
              scopes[declaration->scope.value()].unit)
        : std::nullopt;
    const auto package_scope = [&](const semantic::ScopeId scope) {
        const auto owner = scope.valid() && scope.value() < scopes.size()
            ? specialized_hir_unit_->design().find_unit(
                  scopes[scope.value()].unit)
            : std::nullopt;
        return owner && owner->vhdl != nullptr
            && owner->vhdl->kind == semantic::vhdl::UnitKind::package;
    };
    // Each package instance has its own constants; an instance declared in
    // an architecture is elaborated per design instance (IEEE 1076-2008
    // 4.9, 14.4.2.1).
    // An instance nested in a template's instance (`g1.nb`) is bound by
    // the outermost one's place.
    const auto instance_path = constant.instance
        ? hir_vhdl_package_member_path(*constant.instance)
        : std::vector<semantic::DeclarationId> { };
    const auto* instance_declaration = !instance_path.empty()
        ? find_vhdl_declaration(*specialized_hir_unit_, instance_path.front())
        : nullptr;
    const bool package = instance_declaration != nullptr
        ? package_scope(instance_declaration->scope)
        : unit && unit->vhdl != nullptr
            && unit->vhdl->kind == semantic::vhdl::UnitKind::package;
    std::string instance_key;
    for (const auto instance : instance_path) {
        instance_key += std::to_string(instance.value()) + "/";
    }
    const auto scope = package ? std::string_view { "package" }
                               : std::string_view { hierarchy_ };
    const auto flag_name = hir_vhdl_support_storage_name(
        scope, instance_key, declaration_id, declaration->name, 2U);
    const auto value_name = hir_vhdl_support_storage_name(
        scope, instance_key, declaration_id, declaration->name, 3U);
    const auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);

    // By the occurrence, instance path and declaration (gate BE H6); the
    // names only name the storage.
    if (!package && !occurrence_ && semantic::lookup_verify_enabled()) {
        semantic::lookup_mismatch("VHDL constant storage without occurrence");
    }
    std::vector<std::uint64_t> instance_ids;
    for (const auto instance : instance_path) {
        instance_ids.push_back(static_cast<std::uint64_t>(instance.value()));
    }
    const auto storage_key = [&](const std::uint8_t role) {
        return std::tuple { package
                ? ~std::uint64_t { }
                : static_cast<std::uint64_t>(
                      occurrence_.value_or(OccurrenceId { }).value()),
            instance_ids, static_cast<std::uint64_t>(declaration_id.value()),
            role };
    };
    auto flag = design_.vhdl_support_storage_.find(storage_key(2U));
    if (flag == design_.vhdl_support_storage_.end()) {
        ContainerType type;
        type.element_width = 1U;
        type.two_state = true;
        type.fixed = true;
        type.index_left = 0;
        type.index_right = 0;
        type.dimensions.push_back({ 0, 0 });
        // VHDL support storage: no hierarchy scope (gate BE H5).
        const auto storage = make_hir_design_container(
            HirMadeContainer { HirMadeContainer::support, package && instance_ids.empty(),
                declaration_id.value(), 2U },
            flag_name, type, hir_source_span(declaration->source), std::nullopt);
        flag = design_.vhdl_support_storage_.emplace(storage_key(2U), storage)
                   .first;
    }
    const auto flag_storage = flag->second;
    const auto flag_container = allocate_container_register(
        design_.container_object_info_[flag_storage].type);
    const auto initialized = allocate_register(
        1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        ReadContainerObject { flag_container, ContainerRef::direct(flag_storage) });
    process_.operations.emplace_back(ContainerRead {
        initialized, flag_container, zero, true, false });
    const auto branch = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(Branch {
        initialized, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto initialize = static_cast<InstructionIndex>(
        process_.operations.size());
    // The first reader elaborates the declaration.
    materializing_hir_vhdl_global_constant_ = true;
    const std::array declarations { declaration_id };
    const bool initialized_here = initialize_hir_declarations(declarations);
    materializing_hir_vhdl_global_constant_ = false;
    const auto local = hir_local_registers_.find(declaration_id.value());
    if (!initialized_here || local == hir_local_registers_.end()) {
        hir_local_registers_.erase(declaration_id.value());
        return false;
    }
    const auto value = local->second;
    auto stored = design_.vhdl_support_storage_.find(storage_key(3U));
    if (stored == design_.vhdl_support_storage_.end()) {
        ContainerType type;
        type.element_width
            = static_cast<std::uint32_t>(register_width(value));
        type.two_state = is_two_state_domain(register_domain(value));
        type.fixed = true;
        type.index_left = 0;
        type.index_right = 0;
        type.dimensions.push_back({ 0, 0 });
        // VHDL support storage: no hierarchy scope (gate BE H5).
        const auto storage = make_hir_design_container(
            HirMadeContainer { HirMadeContainer::support, package && instance_ids.empty(),
                declaration_id.value(), 3U },
            value_name, type, hir_source_span(declaration->source), std::nullopt);
        stored = design_.vhdl_support_storage_.emplace(storage_key(3U), storage)
                     .first;
    }
    const auto value_storage = stored->second;
    if (package) {
        hir_vhdl_package_support_objects_.insert(flag->second);
        hir_vhdl_package_support_objects_.insert(value_storage);
    }
    if (design_.container_object_info_[value_storage].type.element_width
        != register_width(value)) {
        hir_local_registers_.erase(declaration_id.value());
        return false;
    }
    const auto value_container = allocate_container_register(
        design_.container_object_info_[value_storage].type);
    process_.operations.emplace_back(
        ReadContainerObject { value_container, ContainerRef::direct(value_storage) });
    process_.operations.emplace_back(
        ContainerWrite { value_container, zero, value, true, false });
    process_.operations.emplace_back(WriteContainerObject {
        ContainerRef::direct(value_storage), value_container, std::nullopt });
    const auto set = load_integer(1, 1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        ContainerWrite { flag_container, zero, set, true, false });
    process_.operations.emplace_back(
        WriteContainerObject { ContainerRef::direct(flag_storage), flag_container, std::nullopt });
    // Every reader loads the stored value.
    const auto load = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations[branch] = Branch {
        initialized, load, initialize, UnknownBranchPolicy::when_false };
    process_.operations.emplace_back(
        ReadContainerObject { value_container, ContainerRef::direct(value_storage) });
    process_.operations.emplace_back(
        ContainerRead { value, value_container, zero, true, false });
    return true;
}

std::vector<ContainerObjectId> Lowerer::make_hir_vhdl_protected_member_storage(
    const ContainerObjectId anchor,
    const std::span<const HirVhdlProtectedMemberSpec> members)
{
    const auto& first = design_.vhdl_protected_object_info_[
        *design_.protected_object_first_anchored(anchor)];
    const auto object_name = first.name;
    // A private protected variable of a keyed object is keyed too.
    const bool keyed_name = first.storage_key_name;
    const auto owner = ElaboratedDesign::owner_of(design_.container_owners_, anchor);
    std::vector<VhdlProtectedMemberInfo> created;
    std::vector<ContainerObjectId> made;
    created.reserve(members.size());
    made.reserve(members.size());
    for (const auto& member : members) {
        const auto name = object_name + "." + member.name;
        if (member.nested_type) {
            const auto nested = create_hir_vhdl_protected_anchor(
                name, *member.nested_type, member.source, owner);
            design_.vhdl_protected_object_info_.back().storage_key_name
                = keyed_name;
            created.push_back(VhdlProtectedMemberInfo {
                member.name, false, 0U, 0U, nested, member.source });
            made.push_back(nested);
            continue;
        }
        guard_design_write();
        const auto storage = static_cast<ContainerObjectId>(
            design_.container_objects_.size());
        ElaboratedDesign::record_owner(design_.container_owners_,
            design_.container_object_info_.size(), owner); // gate BE H5
        design_.container_object_info_.push_back(ContainerObjectInfo {
            storage, name, member.type, member.source,
            false, frontend::PortDirection::Unknown, std::nullopt });
        design_.container_object_info_.back().vhdl_value_dimensions
            = member.dimensions;
        design_.container_objects_.push_back(ContainerObject {
            name, default_container_value(member.type), std::nullopt });
        design_.container_by_name_.emplace(name, storage);
        created.push_back(VhdlProtectedMemberInfo {
            member.name, member.signed_value, 0U, member.width,
            storage, member.source });
        made.push_back(storage);
    }
    // Creating nested objects may have moved the registry.
    auto& object = design_.vhdl_protected_object_info_[
        *design_.protected_object_first_anchored(anchor)];
    object.members.insert(object.members.end(), created.begin(), created.end());
    return made;
}

std::optional<std::vector<Lowerer::HirVhdlProtectedMember>>
Lowerer::hir_vhdl_protected_object_storage(const ContainerObjectId anchor,
    const semantic::vhdl::TypeDefinition& body)
{
    // Its member storage is made once, at the object's first use.
    const CachedDesignObjectScope made_once { *this };
    // BD2 E1 R2c: the first object whose first member is the anchor
    // (ElaboratedDesign index).
    const auto anchored_object = design_.protected_object_first_anchored(anchor);
    if (!anchored_object) {
        return std::nullopt;
    }
    auto* object = &design_.vhdl_protected_object_info_[*anchored_object];
    std::vector<semantic::DeclarationId> member_ids;
    // Private variables and files are the object's state, including the
    // private variables of the protected type declaration (IEEE 1076-2019
    // 5.6.2).
    const auto collect = [&](const semantic::vhdl::TypeDefinition& type) {
        for (const auto member_id : type.protected_members) {
            const auto* member = find_vhdl_declaration(
                *specialized_hir_unit_, member_id);
            if (member != nullptr
                && (member->form == semantic::vhdl::DeclarationForm::variable
                    || member->form
                        == semantic::vhdl::DeclarationForm::file)) {
                member_ids.push_back(member_id);
            }
        }
    };
    if (const auto* declared
        = protected_declaration_of(*specialized_hir_unit_, &body);
        declared != nullptr && declared != &body) {
        collect(*declared);
    }
    collect(body);
    // Member storage is created the first time the object is used. A
    // private variable of protected type is an object of its own. What each
    // variable's storage is is decided first (reporting what has none), then
    // made (make_hir_vhdl_protected_member_storage, which a lowered-body
    // cache replay runs again from what this decided).
    if (object->members.size() == 1U) {
        const auto object_name = object->name;
        // A pool's private variables hold one value per object.
        const bool pooled = hir_vhdl_protected_pool_anchor(anchor);
        std::vector<HirVhdlProtectedMemberSpec> specs;
        specs.reserve(member_ids.size());
        for (const auto member_id : member_ids) {
            const auto* member = find_vhdl_declaration(
                *specialized_hir_unit_, member_id);
            // The member's subtype names are those visible in the protected
            // body, which may be a generic package's (IEEE 1076-2008 5.6.3).
            const auto saved_scope = hir_process_scope_;
            hir_process_scope_ = member->scope;
            const auto subtype = member->subtype
                ? hir_effective_vhdl_subtype(*member->subtype)
                : std::nullopt;
            hir_process_scope_ = saved_scope;
            const auto name = object_name + "." + member->name;
            HirVhdlProtectedMemberSpec spec;
            spec.declaration = member_id;
            spec.name = member->name;
            spec.source = hir_source_span(member->source);
            if (subtype && hir_vhdl_subtype_protected_type(*subtype)) {
                if (pooled) {
                    report("FSIM-ELAB-VHPROTECTED-025",
                        "protected private variable '" + name
                            + "' of an allocated protected object is not "
                              "supported",
                        spec.source);
                    return std::nullopt;
                }
                spec.nested_type = subtype->type_mark.spelling;
                specs.push_back(std::move(spec));
                continue;
            }
            const bool file
                = member->form == semantic::vhdl::DeclarationForm::file;
            // A file object holds its runtime file handle.
            const auto width = file ? std::optional<std::size_t> { 32U }
                : subtype ? vhdl_subtype_width(*subtype)
                          : std::nullopt;
            if (!width || *width == 0U
                || *width > std::numeric_limits<std::uint32_t>::max()) {
                report("FSIM-ELAB-VHPROTECTED-017",
                    "protected private variable '" + name
                        + "' has no packed representation",
                    spec.source);
                return std::nullopt;
            }
            ContainerType type;
            type.element_width = static_cast<std::uint32_t>(*width);
            type.two_state = file
                || is_two_state_domain(vhdl_value_domain(subtype->domain));
            // A STRING private variable holds a string, as a STRING
            // variable does (its length is its subtype's, 5.3.2.2).
            if (!file && subtype->domain == semantic::vhdl::ValueDomain::string) {
                type.element_kind = ContainerElementKind::String;
            }
            // A variable with std_ulogic subelements keeps their nine values
            // (IEEE 1076-2019 16.7), as an access value's object does.
            type.logic9_elements = !file
                && type.element_kind != ContainerElementKind::String
                && subtype->domain == semantic::vhdl::ValueDomain::logic9;
            if (pooled) {
                type.associative = true;
                type.index_width = 32U;
                type.two_state_indices = true;
            } else {
                type.fixed = true;
                type.index_left = 0;
                type.index_right = 0;
                type.dimensions.push_back({ 0, 0 });
            }
            if (!file && !pooled
                && type.element_kind != ContainerElementKind::String) {
                // An array variable's index ranges, read where its subtype
                // was (the protected body).
                const auto shape
                    = hir_vhdl_subtype_shape(*subtype, member->scope);
                const auto fits = [](const std::int64_t bound) {
                    return bound >= std::numeric_limits<std::int32_t>::min()
                        && bound <= std::numeric_limits<std::int32_t>::max();
                };
                if (shape && shape->complete() && !shape->null()) {
                    for (const auto& range : shape->ranges) {
                        if (!fits(range->left) || !fits(range->right)) {
                            spec.dimensions.clear();
                            break;
                        }
                        spec.dimensions.emplace_back(
                            static_cast<std::int32_t>(range->left),
                            static_cast<std::int32_t>(range->right));
                    }
                }
            }
            spec.type = std::move(type);
            spec.signed_value = !file && subtype->signed_value;
            spec.width = static_cast<std::uint32_t>(*width);
            specs.push_back(std::move(spec));
        }
        const auto objects = design_object_count();
        const auto writes = design_writes_noted();
        auto made = make_hir_vhdl_protected_member_storage(anchor, specs);
        body_cache_note_protected_storage(
            anchor, std::move(specs), std::move(made), objects, writes);
        // Creating nested objects may have moved the registry.
        // BD2 E1 R2c: the same lookup after the registry grew.
        object = &design_.vhdl_protected_object_info_[
            *design_.protected_object_first_anchored(anchor)];
    }
    if (object->members.size() != member_ids.size() + 1U) {
        return std::nullopt;
    }
    std::vector<HirVhdlProtectedMember> members;
    members.push_back({ semantic::DeclarationId { }, anchor });
    for (std::size_t index { }; index < member_ids.size(); ++index) {
        members.push_back(
            { member_ids[index], object->members[index + 1U].storage });
    }
    return members;
}

std::optional<bool> Lowerer::initialize_hir_vhdl_protected_object(
    const semantic::DeclarationId declaration_id,
    const semantic::vhdl::Declaration& variable)
{
    const auto subtype = variable.subtype
        ? hir_effective_vhdl_subtype(*variable.subtype)
        : std::nullopt;
    const auto* body = subtype
        ? protected_body_of(*specialized_hir_unit_,
              find_protected_type(*specialized_hir_unit_, *subtype))
        : nullptr;
    if (body == nullptr) {
        return std::nullopt;
    }
    // A protected variable of a process or subprogram is a new object each
    // time its declaration is elaborated: create its anchor once and clear
    // it, so the first method call initializes the private variables.
    const auto key = hir_vhdl_local_protected_key(declaration_id);
    // By occurrence and declaration (gate BE H-PO): the object another
    // lowering of this occurrence made, else a new one.
    if (const auto storage_key
        = hir_vhdl_local_protected_storage_key(declaration_id)) {
        auto keyed = design_.declaration_containers_.find(*storage_key);
        if (semantic::lookup_verify_enabled()) {
            const auto existing = design_.protected_object_first_named(
                key + "." + variable.name);
            const auto old = existing
                ? std::optional { design_.vhdl_protected_object_info_
                                      [*existing].members.front().storage }
                : std::nullopt;
            const auto now = keyed != design_.declaration_containers_.end()
                ? std::optional { keyed->second }
                : std::nullopt;
            if (old != now) {
                semantic::lookup_mismatch(
                    "initialize_hir_vhdl_protected_object");
            }
        }
        if (keyed == design_.declaration_containers_.end()) {
            // Made once per occurrence and declaration, which a second
            // lowering finds; a lowered-body cache replay makes it again.
            const auto objects = design_object_count();
            const auto writes = design_writes_noted();
            const CachedDesignObjectScope made_once { *this };
            keyed = design_.declaration_containers_
                        .emplace(*storage_key,
                            create_hir_vhdl_protected_anchor(
                                key + "." + variable.name,
                                subtype->type_mark.spelling,
                                hir_source_span(variable.source),
                                std::optional { storage_key->occurrence }))
                        .first;
            design_.vhdl_protected_object_info_.back().storage_key_name
                = true; // gate BE H5
            body_cache_note_made_container(
                HirMadeContainer { HirMadeContainer::protected_anchor, true,
                    declaration_id.value(), 0U, storage_key->occurrence.value() },
                keyed->second, objects, writes);
        }
        hir_vhdl_local_protected_anchors_.insert_or_assign(key, keyed->second);
        const auto storage = keyed->second;
        const auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);
        const auto cleared = load_integer(0, 1U, frontend::ValueDomain::Bit2);
        const auto container = allocate_container_register(
            design_.container_object_info_[storage].type);
        process_.operations.emplace_back(
            ReadContainerObject { container, ContainerRef::direct(storage) });
        process_.operations.emplace_back(
            ContainerWrite { container, zero, cleared, true, false });
        process_.operations.emplace_back(
            WriteContainerObject { ContainerRef::direct(storage), container, std::nullopt });
        return true;
    }
    auto anchor = hir_vhdl_local_protected_anchors_.find(key);
    if (anchor == hir_vhdl_local_protected_anchors_.end()) {
        // Another lowering of this unit may have created the object.
        // BD2 E1 R2c: the first object (table order) with members and this
        // exact name (ElaboratedDesign index).
        if (const auto existing = design_.protected_object_first_named(
                key + "." + variable.name)) {
            anchor = hir_vhdl_local_protected_anchors_.emplace(key,
                design_.vhdl_protected_object_info_[*existing]
                    .members.front().storage).first;
        }
    }
    if (anchor == hir_vhdl_local_protected_anchors_.end()) {
        const auto storage = create_hir_vhdl_protected_anchor(
            key + "." + variable.name, subtype->type_mark.spelling,
            hir_source_span(variable.source), occurrence_);
        design_.vhdl_protected_object_info_.back().storage_key_name
            = true; // gate BE H5
        anchor = hir_vhdl_local_protected_anchors_.emplace(key, storage).first;
    }
    const auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);
    const auto cleared = load_integer(0, 1U, frontend::ValueDomain::Bit2);
    const auto container = allocate_container_register(
        design_.container_object_info_[anchor->second].type);
    process_.operations.emplace_back(
        ReadContainerObject { container, ContainerRef::direct(anchor->second) });
    process_.operations.emplace_back(
        ContainerWrite { container, zero, cleared, true, false });
    process_.operations.emplace_back(
        WriteContainerObject { ContainerRef::direct(anchor->second), container, std::nullopt });
    return true;
}

bool Lowerer::check_hir_vhdl_protected_call(
    const semantic::DeclarationId method_id,
    const std::string_view call_name,
    const semantic::SourceSpanId source)
{
    const auto* method = find_vhdl_declaration(
        *specialized_hir_unit_, method_id);
    if (method == nullptr || !method->callable) {
        return false;
    }
    if (contains_hir_protected_call(
            *specialized_hir_unit_, method->statements, true)) {
        report(
            "FSIM-ELAB-VHPROTECTED-020",
            "a protected method cannot suspend",
            hir_source_span(method->source));
        return false;
    }
    if (active_hir_callable_ && method->callable->function) {
        const auto& frame = hir_callable_frames_[*active_hir_callable_];
        const auto caller = specialized_hir_unit_->find_declaration(
            frame.declaration);
        if (caller && caller->vhdl != nullptr
            && caller->vhdl->callable
            && caller->vhdl->callable->function
            && caller->vhdl->callable->pure
            && !method->callable->pure) {
            report(
                "FSIM-ELAB-VHPROTECTED-022",
                "pure VHDL function '" + caller->vhdl->name
                    + "' cannot call impure protected function '"
                    + std::string { call_name } + "'",
                hir_source_span(source));
            return false;
        }
    }
    return true;
}

const semantic::vhdl::TypeDefinition*
Lowerer::hir_vhdl_protected_member_body(const semantic::DeclarationId member)
{
    if (specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    const auto* declaration
        = find_vhdl_declaration(*specialized_hir_unit_, member);
    if (declaration == nullptr || !declaration->subtype) {
        return nullptr;
    }
    // Its subtype names what is visible in the protected body (5.6.3).
    const auto saved_scope = hir_process_scope_;
    hir_process_scope_ = declaration->scope;
    const auto subtype = hir_effective_vhdl_subtype(*declaration->subtype);
    hir_process_scope_ = saved_scope;
    const auto* type = subtype ? hir_vhdl_subtype_protected_type(*subtype)
                               : nullptr;
    return protected_body_of(*specialized_hir_unit_, type);
}

const semantic::vhdl::TypeDefinition*
Lowerer::hir_vhdl_protected_formal_body(
    const HirCallableFrame& frame, const std::size_t index)
{
    if (index >= frame.formals.size()
        || !frame.vhdl_protected_formals.contains(frame.formals[index].value())) {
        return nullptr;
    }
    return hir_vhdl_protected_member_body(frame.formals[index]);
}

std::optional<std::vector<Lowerer::HirProtectedRoot>>
Lowerer::hir_vhdl_protected_roots(const HirCallableFrame& frame)
{
    std::vector<HirProtectedRoot> roots;
    if (!frame.vhdl_protected_members.empty()) {
        roots.push_back({ std::nullopt, frame.vhdl_protected_members });
    }
    // A protected-type formal denotes its actual object (IEEE 1076-2008
    // 4.2.2.1): the object's members, as a method's on it.
    for (std::uint32_t index { }; index < frame.formals.size(); ++index) {
        const auto found
            = frame.vhdl_protected_formals.find(frame.formals[index].value());
        if (found == frame.vhdl_protected_formals.end()) {
            continue;
        }
        const auto* body = hir_vhdl_protected_formal_body(frame, index);
        auto members = body == nullptr ? std::nullopt
            : hir_vhdl_protected_object_storage(found->second, *body);
        if (!members || members->empty()) {
            return std::nullopt;
        }
        roots.push_back({ index, std::move(*members) });
    }
    return roots;
}

std::optional<std::vector<Lowerer::HirProtectedSlot>>
Lowerer::hir_vhdl_protected_slots(const HirCallableFrame& frame)
{
    std::vector<HirProtectedSlot> slots;
    auto roots = hir_vhdl_protected_roots(frame);
    if (!roots) {
        return std::nullopt;
    }
    // The roots, then their private protected objects (5.6.2), each with
    // the slots of its members (the anchor first).
    struct Object {
        std::optional<std::uint32_t> owner;
        std::optional<std::uint32_t> formal;
        std::vector<HirVhdlProtectedMember> members;
        std::vector<std::uint32_t> member_slots;
    };
    std::vector<Object> objects;
    for (auto& root : *roots) {
        Object object { std::nullopt, root.formal, std::move(root.members), { } };
        for (std::uint32_t index { }; index < object.members.size(); ++index) {
            object.member_slots.push_back(
                static_cast<std::uint32_t>(slots.size()));
            slots.push_back({ { std::nullopt, root.formal, index, std::nullopt,
                                  false, object.members[index].storage },
                object.members[index].storage });
        }
        objects.push_back(std::move(object));
    }
    for (std::size_t at { }; at < objects.size(); ++at) {
        const auto list = objects[at].members;
        const auto list_slots = objects[at].member_slots;
        for (std::size_t member = 1U; member < list.size(); ++member) {
            const auto* body
                = hir_vhdl_protected_member_body(list[member].declaration);
            if (body == nullptr) {
                continue;
            }
            auto nested = hir_vhdl_protected_object_storage(
                list[member].storage, *body);
            if (!nested || nested->empty()) {
                return std::nullopt;
            }
            const auto anchor_slot = list_slots[member];
            Object object { anchor_slot, std::nullopt, std::move(*nested),
                { anchor_slot } };
            for (std::uint32_t index = 1U; index < object.members.size();
                 ++index) {
                object.member_slots.push_back(
                    static_cast<std::uint32_t>(slots.size()));
                slots.push_back({ { anchor_slot, std::nullopt, index,
                                      std::nullopt, false,
                                      object.members[index].storage },
                    object.members[index].storage });
            }
            objects.push_back(std::move(object));
        }
    }
    // The heaps of each that exist: one no lowering created is used by no
    // program.
    for (const auto& object : objects) {
        const auto anchor = object.members.front().storage;
        for (const auto& [type, span] :
            hir_vhdl_protected_heap_types(object.members)) {
            for (const bool handles : { false, true }) {
                const auto storage = find_hir_vhdl_protected_heap_storage(
                    anchor, type->id.value(), handles);
                if (!storage) {
                    continue;
                }
                slots.push_back({ { object.owner, object.formal, 0U,
                                      type->id.value(), handles, *storage },
                    *storage });
            }
        }
    }
    return slots;
}

std::optional<std::vector<ContainerObjectId>>
Lowerer::hir_vhdl_protected_slot_objects(const HirCallableFrame& frame,
    const std::span<const ElaboratedDesign::ProtectedSlotSource> sources)
{
    const auto roots = hir_vhdl_protected_roots(frame);
    if (!roots) {
        return std::nullopt;
    }
    // The members of the root a source with no owner belongs to (no
    // formal: the object the call runs on).
    const auto root_members = [&](const std::optional<std::uint32_t> formal)
        -> const std::vector<HirVhdlProtectedMember>* {
        for (const auto& root : *roots) {
            if (root.formal == formal) {
                return &root.members;
            }
        }
        return nullptr;
    };
    std::vector<ContainerObjectId> objects;
    objects.reserve(sources.size());
    // The declaration of each member slot, and the member lists of the
    // private protected objects, by their anchor's slot.
    std::vector<std::optional<semantic::DeclarationId>> declarations;
    declarations.reserve(sources.size());
    std::unordered_map<std::uint32_t, std::vector<HirVhdlProtectedMember>>
        nested;
    for (const auto& source : sources) {
        std::span<const HirVhdlProtectedMember> list;
        if (source.owner) {
            const auto owner = *source.owner;
            if (owner >= objects.size() || !declarations[owner]) {
                return std::nullopt;
            }
            auto found = nested.find(owner);
            if (found == nested.end()) {
                const auto* body
                    = hir_vhdl_protected_member_body(*declarations[owner]);
                auto storage = body == nullptr ? std::nullopt
                    : hir_vhdl_protected_object_storage(objects[owner], *body);
                if (!storage || storage->empty()) {
                    return std::nullopt;
                }
                found = nested.emplace(owner, std::move(*storage)).first;
            }
            list = found->second;
        } else if (const auto* members = root_members(source.formal)) {
            list = *members;
        }
        if (list.empty()) {
            return std::nullopt;
        }
        const auto& representative
            = design_.container_object_info_.at(source.representative);
        ContainerObjectId object { };
        if (source.heap_type) {
            object = hir_vhdl_protected_heap_storage(list.front().storage,
                *source.heap_type, source.heap_handles, representative.type,
                representative.declaration_span);
            declarations.emplace_back();
        } else {
            if (source.member >= list.size()) {
                return std::nullopt;
            }
            object = list[source.member].storage;
            declarations.emplace_back(list[source.member].declaration);
        }
        if (!(design_.container_object_info_.at(object).type
                == representative.type)) {
            return std::nullopt;
        }
        objects.push_back(object);
    }
    // The slots this binding equates are those the lowering did (an access
    // names the first of equal slots).
    std::unordered_map<ContainerObjectId, std::uint32_t> first;
    for (std::uint32_t slot { }; slot < objects.size(); ++slot) {
        const auto [found, inserted] = first.try_emplace(objects[slot], slot);
        if (found->second != sources[slot].alias) {
            return std::nullopt;
        }
    }
    return objects;
}

void Lowerer::load_hir_vhdl_protected_caches(
    const std::span<const HirVhdlProtectedMember> members,
    const std::optional<RegisterId> receiver)
{
    if (members.empty()) {
        return;
    }
    // A declared object is the one element of its storage; a pool object
    // is the element its access value keys.
    auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);
    if (receiver) {
        zero = allocate_register(32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CopyRegister { zero, *receiver });
        if (active_hir_callable_) {
            hir_callable_frames_[*active_hir_callable_].vhdl_protected_index
                = zero;
        }
    }
    // The first method call on the object initializes its private
    // variables from their declarations (IEEE 1076-2008 5.6.2).
    const auto anchor = members.front().storage;
    const auto anchor_container = allocate_container_register(
        design_.container_object_info_[anchor].type);
    process_.operations.emplace_back(
        ReadContainerObject { anchor_container, ContainerRef::direct(anchor) });
    // A pool object has an entry once initialized: asking whether it
    // exists is no read of a missing element.
    RegisterId initialized { };
    if (receiver) {
        const auto exists = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(
            ContainerExists { exists, anchor_container, zero, false });
        initialized = resize_register(exists, 1U, false);
    } else {
        initialized = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ContainerRead {
            initialized, anchor_container, zero, true, false });
    }
    const auto branch = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(Branch {
        initialized, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto initialize = static_cast<InstructionIndex>(
        process_.operations.size());
    const auto nested_object = [&](const HirVhdlProtectedMember& member) {
        const auto* declaration = find_vhdl_declaration(
            *specialized_hir_unit_, member.declaration);
        const auto subtype = declaration != nullptr && declaration->subtype
            ? hir_effective_vhdl_subtype(*declaration->subtype)
            : std::nullopt;
        return subtype && hir_vhdl_subtype_protected_type(*subtype);
    };
    for (const auto& member : members.subspan(1U)) {
        if (nested_object(member)) {
            // A nested object starts uninitialized with its parent.
            continue;
        }
        const auto& info = design_.container_object_info_[member.storage];
        const auto* declaration = find_vhdl_declaration(
            *specialized_hir_unit_, member.declaration);
        // The member's subtype and initial value name what is visible in
        // the protected body, which may be a generic package's (IEEE
        // 1076-2008 5.6.3).
        struct ScopeRestore {
            semantic::ScopeId& scope;
            semantic::ScopeId saved;
            ~ScopeRestore() { scope = saved; }
        } restore_scope { hir_process_scope_, hir_process_scope_ };
        if (declaration != nullptr) {
            hir_process_scope_ = declaration->scope;
        }
        const auto subtype = declaration != nullptr && declaration->subtype
            ? hir_effective_vhdl_subtype(*declaration->subtype)
            : std::nullopt;
        const auto width = info.type.element_width;
        if (info.type.element_kind == ContainerElementKind::String) {
            // Its initial value, else CHARACTER'LEFT (NUL) in each element
            // (6.4.2.4).
            std::optional<StringRegisterId> text;
            if (declaration != nullptr && declaration->initializer) {
                // The declared subtype is the context of an aggregate or
                // concatenation initial value (9.3.3.3), as for a variable.
                text = lower_hir_string_expression(*declaration->initializer,
                    declaration->subtype ? &*declaration->subtype : nullptr);
            } else {
                // A TEXTIO LINE held as its text starts null: no text
                // (16.4; its storage width is the access value's, not a
                // character count).
                const bool line = declaration != nullptr && declaration->subtype
                    && hir_vhdl_textio_line_subtype(*declaration->subtype, declaration->scope);
                text = allocate_string_register();
                process_.operations.emplace_back(LoadStringConstant {
                    *text, line ? std::string { } : std::string(width / 8U, '\0') });
            }
            if (!text) {
                report("FSIM-ELAB-VHPROTECTED-011",
                    "protected private variable '"
                        + (declaration != nullptr ? declaration->name
                                                  : std::string { })
                        + "' has no executable initial value",
                    declaration != nullptr ? hir_source_span(declaration->source)
                                           : frontend::SourceSpan { });
                return;
            }
            const auto container = allocate_container_register(info.type);
            process_.operations.emplace_back(
                ReadContainerObject { container, ContainerRef::direct(member.storage) });
            process_.operations.emplace_back(ContainerStringWrite {
                container, zero, *text, true, false, false, { }, false });
            process_.operations.emplace_back(
                WriteContainerObject { ContainerRef::direct(member.storage), container, std::nullopt });
            // Elaborated in order, its value is visible to the initial
            // values of the variables declared after it (6.4.2.4, 14.4.2);
            // the frame binds the members below.
            hir_local_string_registers_.insert_or_assign(
                member.declaration.value(), *text);
            continue;
        }
        std::optional<RegisterId> value;
        if (declaration != nullptr
            && declaration->form == semantic::vhdl::DeclarationForm::file) {
            value = allocate_register(32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(LoadConstant {
                *value, unsigned_value(0U, 32U) });
            if (declaration->initializer) {
                const auto path = lower_hir_string_expression(
                    *declaration->initializer);
                // The open kind is a static value of FILE_OPEN_KIND (IEEE
                // 1076-2019 6.4.2.5): its position, whatever expression
                // yields it (READ_MODE, WRITE_MODE, APPEND_MODE and
                // READ_WRITE_MODE are positions 0 to 3).
                const auto kind_position = declaration->file_open_kind
                    ? hir_constant_integer(*declaration->file_open_kind)
                    : std::optional<std::int64_t> { 0 };
                if (!kind_position) {
                    report("FSIM-ELAB-VHFILE-004",
                        "a VHDL file open kind must be a static value of "
                        "FILE_OPEN_KIND",
                        hir_source_span(declaration->source));
                    return;
                }
                const auto mode_text = *kind_position == 1 ? "w"
                    : *kind_position == 2                  ? "a"
                    : *kind_position == 3                  ? "r+"
                                                           : "r";
                if (path) {
                    const auto mode = allocate_string_register();
                    process_.operations.emplace_back(
                        LoadStringConstant { mode, mode_text });
                    process_.operations.emplace_back(FileOpen {
                        *value, *path, mode, std::nullopt, true });
                }
            }
        } else if (declaration != nullptr && declaration->initializer) {
            value = lower_hir_expression(*declaration->initializer, width,
                frontend::SystemVerilogScalarKind::None,
                subtype ? &*subtype : nullptr);
        } else if (subtype) {
            // (As for a composite's element, nothing else here gives a
            // STD_ULOGIC value its 'U', STD_ULOGIC'LEFT: depth 1.
            // IEEE 1076-2008 6.4.2.4; KF-1215-4, KF-1217-31.)
            if (const auto initial = hir_vhdl_default_value(
                    *subtype, width, 1U, true)) {
                value = load_constant(*initial,
                    vhdl_value_domain(subtype->domain));
            }
        }
        if (!value) {
            report("FSIM-ELAB-VHPROTECTED-011",
                "protected private variable '"
                    + (declaration != nullptr ? declaration->name
                                              : std::string { })
                    + "' has no executable initial value",
                declaration != nullptr ? hir_source_span(declaration->source)
                                       : frontend::SourceSpan { });
            return;
        }
        if (register_width(*value) != width) {
            value = resize_register(*value, width, false);
        }
        // A BIT-like literal may lower as a logic value; a two-state member
        // stores its known bits.
        if (info.type.two_state
            && !is_two_state_domain(register_domain(*value))) {
            value = convert_to_two_state(*value);
        }
        value = hir_vhdl_protected_storage_value(*value, info.type);
        const auto container = allocate_container_register(info.type);
        process_.operations.emplace_back(
            ReadContainerObject { container, ContainerRef::direct(member.storage) });
        process_.operations.emplace_back(
            ContainerWrite { container, zero, *value, true, false });
        process_.operations.emplace_back(
            WriteContainerObject { ContainerRef::direct(member.storage), container, std::nullopt });
        // Visible to the later initial values (6.4.2.4), as for a string.
        if (declaration == nullptr
            || declaration->form != semantic::vhdl::DeclarationForm::file) {
            hir_local_registers_.insert_or_assign(
                member.declaration.value(), *value);
        }
    }
    const auto set = load_integer(1, 1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        ContainerWrite { anchor_container, zero, set, true, false });
    process_.operations.emplace_back(
        WriteContainerObject { ContainerRef::direct(anchor), anchor_container, std::nullopt });
    const auto loaded = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations[branch] = Branch {
        initialized, loaded, initialize, UnknownBranchPolicy::when_false };
    for (const auto& member : members.subspan(1U)) {
        if (nested_object(member)) {
            // Methods name the nested object through this frame.
            if (active_hir_callable_) {
                hir_callable_frames_[*active_hir_callable_]
                    .vhdl_protected_formals.insert_or_assign(
                        member.declaration.value(), member.storage);
            }
            continue;
        }
        const auto& info = design_.container_object_info_[member.storage];
        const auto* declaration = find_vhdl_declaration(
            *specialized_hir_unit_, member.declaration);
        const auto subtype = declaration != nullptr && declaration->subtype
            ? hir_effective_vhdl_subtype(*declaration->subtype)
            : std::nullopt;
        const auto container = allocate_container_register(info.type);
        if (info.type.element_kind == ContainerElementKind::String) {
            const auto text = allocate_string_register();
            process_.operations.emplace_back(
                ReadContainerObject { container, ContainerRef::direct(member.storage) });
            process_.operations.emplace_back(ContainerStringRead {
                text, container, zero, true, false, false, { } });
            hir_local_string_registers_.insert_or_assign(
                member.declaration.value(), text);
            hir_vhdl_protected_caches_.push_back({ member.declaration,
                member.storage, container, RegisterId { }, zero, text });
            continue;
        }
        const bool file = declaration != nullptr
            && declaration->form == semantic::vhdl::DeclarationForm::file;
        const auto value = allocate_register(info.type.element_width,
            file ? frontend::ValueDomain::Bit2
            : subtype ? vhdl_value_domain(subtype->domain)
                      : (info.type.two_state ? frontend::ValueDomain::Bit2
                                             : frontend::ValueDomain::Logic4));
        process_.operations.emplace_back(
            ReadContainerObject { container, ContainerRef::direct(member.storage) });
        process_.operations.emplace_back(
            ContainerRead { value, container, zero, true, false });
        hir_local_registers_.insert_or_assign(
            member.declaration.value(), value);
        hir_vhdl_protected_caches_.push_back({ member.declaration,
            member.storage, container, value, zero, std::nullopt });
    }
}

void Lowerer::flush_hir_vhdl_protected_caches()
{
    flush_hir_vhdl_protected_heaps();
    if (hir_vhdl_protected_caches_.empty()) {
        return;
    }
    for (const auto& cache : hir_vhdl_protected_caches_) {
        if (cache.text) {
            const auto current = hir_local_string_registers_.find(
                cache.declaration.value());
            const auto text = current != hir_local_string_registers_.end()
                ? current->second
                : *cache.text;
            process_.operations.emplace_back(ContainerStringWrite {
                cache.container, cache.index, text, true, false, false, { },
                false });
            process_.operations.emplace_back(WriteContainerObject {
                ContainerRef::direct(cache.storage), cache.container, std::nullopt });
            continue;
        }
        // The method may have rebound the member's local register.
        const auto current = hir_local_registers_.find(
            cache.declaration.value());
        const auto value = current != hir_local_registers_.end()
            ? current->second
            : cache.value;
        process_.operations.emplace_back(ContainerWrite {
            cache.container, cache.index,
            hir_vhdl_protected_storage_value(value,
                design_.container_object_info_[cache.storage].type),
            true, false });
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(cache.storage), cache.container, std::nullopt });
    }
}

RegisterId Lowerer::hir_vhdl_protected_storage_value(const RegisterId value,
    const ContainerType& storage)
{
    // A member with std_ulogic subelements keeps their nine values (its
    // storage's elements are nine-valued, IEEE 1076-2019 16.7); another
    // stores a nine-valued value as its Logic4 projection.
    if (register_domain(value) != frontend::ValueDomain::Logic9
        || storage.logic9_elements) {
        return value;
    }
    const auto stored = allocate_register(
        register_width(value), frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(CopyRegister { stored, value });
    return stored;
}

void Lowerer::reload_hir_vhdl_protected_caches(const HirCallableFrame* const invoked)
{
    std::span<const std::uint32_t> returned;
    if (invoked != nullptr && invoked->shared_subprogram) {
        returned = design_.subprogram_records_.at(*invoked->shared_subprogram).caller_heaps;
    }
    reload_hir_vhdl_protected_heaps(returned);
    if (hir_vhdl_protected_caches_.empty()) {
        return;
    }
    for (const auto& cache : hir_vhdl_protected_caches_) {
        if (cache.text) {
            const auto current = hir_local_string_registers_.find(
                cache.declaration.value());
            const auto text = current != hir_local_string_registers_.end()
                ? current->second
                : *cache.text;
            process_.operations.emplace_back(
                ReadContainerObject { cache.container, ContainerRef::direct(cache.storage) });
            process_.operations.emplace_back(ContainerStringRead {
                text, cache.container, cache.index, true, false, false, { } });
            continue;
        }
        const auto current = hir_local_registers_.find(
            cache.declaration.value());
        const auto value = current != hir_local_registers_.end()
            ? current->second
            : cache.value;
        process_.operations.emplace_back(
            ReadContainerObject { cache.container, ContainerRef::direct(cache.storage) });
        process_.operations.emplace_back(ContainerRead {
            value, cache.container, cache.index, true, false });
    }
}

bool Lowerer::hir_vhdl_time_record_expression(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto subtype = hir_vhdl_expression_subtype(expression_id);
    if (!expression || expression->vhdl == nullptr || !subtype) {
        return false;
    }
    return vhdl_environment_time_record_subtype(
        *specialized_hir_unit_, *subtype, expression->vhdl->scope);
}

bool Lowerer::is_hir_vhdl_environment_status_literal(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    return expression && expression->vhdl != nullptr
        && vhdl_environment_status_literal(
               *specialized_hir_unit_, *expression->vhdl)
               .has_value();
}

std::optional<std::uint64_t>
Lowerer::hir_vhdl_environment_status_literal(
    const semantic::ExpressionId expression_id,
    const semantic::vhdl::SubtypeIndication&) const
{
    // The literal's own type is the status type (16.5.6).
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto literal = vhdl_environment_status_literal(
        *specialized_hir_unit_, *expression->vhdl);
    return literal ? std::optional { literal->ordinal } : std::nullopt;
}

std::optional<std::uint64_t>
Lowerer::hir_vhdl_environment_call_status_literal(
    const semantic::ExpressionId literal,
    const semantic::ExpressionId) const
{
    // The status function's result type (16.5.6) is the literal's type.
    return hir_vhdl_environment_status_literal(
        literal, semantic::vhdl::SubtypeIndication { });
}

bool Lowerer::is_hir_vhdl_environment_directory(
    const semantic::DeclarationId declaration_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto declaration = specialized_hir_unit_->find_declaration(
        declaration_id);
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype
        || declaration->vhdl->object_class
            != semantic::vhdl::ObjectClass::variable) {
        return false;
    }
    const auto matches = [&](const semantic::vhdl::SubtypeIndication& subtype) {
        return vhdl_environment_native_type_api(
                   *specialized_hir_unit_, subtype.type_mark.target)
            == frontend::VhdlSimulatorApi::directory;
    };
    if (matches(*declaration->vhdl->subtype)) {
        return true;
    }
    const auto effective = hir_effective_vhdl_subtype(
        *declaration->vhdl->subtype);
    return effective && matches(*effective);
}

ContainerType Lowerer::hir_vhdl_environment_directory_container_type() const
{
    ContainerType type;
    type.element_kind = ContainerElementKind::String;
    type.element_width = 0U;
    type.element_nominal_type = native_type_nominal_name(*specialized_hir_unit_,
        semantic::VhdlNativePackage::std_textio, semantic::VhdlNativeName::line);
    type.element_builtin_nominal = true;
    return type;
}

bool Lowerer::is_hir_vhdl_environment_call_path(
    const semantic::DeclarationId declaration_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto declaration = specialized_hir_unit_->find_declaration(
        declaration_id);
    if (!declaration || declaration->vhdl == nullptr
        || !declaration->vhdl->subtype
        || declaration->vhdl->object_class
            != semantic::vhdl::ObjectClass::variable) {
        return false;
    }
    const auto matches = [&](const semantic::vhdl::SubtypeIndication& subtype) {
        using Api = frontend::VhdlSimulatorApi;
        const auto api = vhdl_environment_native_type_api(
            *specialized_hir_unit_, subtype.type_mark.target);
        return api == Api::call_path_element
            || api == Api::call_path_vector
            || api == Api::call_path_vector_ptr;
    };
    if (matches(*declaration->vhdl->subtype)) {
        return true;
    }
    const auto effective = hir_effective_vhdl_subtype(
        *declaration->vhdl->subtype);
    return effective && matches(*effective);
}

ContainerType
Lowerer::hir_vhdl_environment_call_path_container_type() const
{
    ContainerType string_member;
    string_member.element_kind = ContainerElementKind::String;
    string_member.element_width = 0U;
    string_member.fixed = true;
    string_member.dimensions = { { 0, 0 } };
    string_member.element_nominal_type = native_type_nominal_name(
        *specialized_hir_unit_, semantic::VhdlNativePackage::std_textio,
        semantic::VhdlNativeName::line);
    string_member.element_builtin_nominal = true;

    ContainerType line_member;
    line_member.element_kind = ContainerElementKind::Packed;
    line_member.element_width = 64U;
    line_member.two_state = true;
    line_member.signed_elements = true;
    line_member.fixed = true;
    line_member.dimensions = { { 0, 0 } };
    line_member.element_nominal_type = "std.standard.positive";
    line_member.element_builtin_nominal = true;

    ContainerType type;
    type.element_kind = ContainerElementKind::Aggregate;
    type.element_width = 0U;
    type.element_nominal_type
        = environment_call_path_element_nominal_name(*specialized_hir_unit_);
    type.element_builtin_nominal = true;
    type.element_types = {
        string_member,
        string_member,
        string_member,
        line_member,
    };
    type.member_names = {
        "name",
        "file_name",
        "file_path",
        "file_line",
    };
    return type;
}

std::optional<ContainerRegisterId>
Lowerer::lower_hir_vhdl_environment_call_path_container_expression(
    const semantic::ExpressionId expression_id)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.marker == support::ExpressionMarker::vhdl_dereference
        && source.operands.size() == 1U) {
        return lower_hir_vhdl_environment_call_path_container_expression(
            source.operands.front());
    }
    const auto api = hir_vhdl_simulator_api(source);
    if (api == frontend::VhdlSimulatorApi::get_call_path) {
        if (vhdl_standard_ < frontend::VhdlStandard::Vhdl2019
            || (source.kind != semantic::vhdl::ExpressionKind::name
                && source.kind != semantic::vhdl::ExpressionKind::call)
            || !source.operands.empty()) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV GET_CALL_PATH requires VHDL-2019 and accepts no arguments",
                hir_source_span(source.source));
            return std::nullopt;
        }
        const auto type = hir_vhdl_environment_call_path_container_type();
        const auto destination = allocate_container_register(type);
        const auto span = hir_source_span(source.source);
        process_.operations.emplace_back(VhdlEnvironmentGetCallPath {
            destination,
            runtime_source_location(span),
            debug_scope_name(),
        });
        return destination;
    }
    const auto binding = hir_container_object_binding(expression_id);
    if (!binding || !binding->local
        || !is_hir_vhdl_environment_call_path(binding->declaration)) {
        return std::nullopt;
    }
    return *binding->local;
}

std::optional<Lowerer::HirVhdlCallPathMemberSelection>
Lowerer::hir_vhdl_environment_call_path_member_selection(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    auto selected = specialized_hir_unit_->find_expression(expression_id);
    if (!selected || selected->vhdl == nullptr) {
        return std::nullopt;
    }
    if (selected->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && selected->vhdl->marker == support::ExpressionMarker::vhdl_dereference
        && selected->vhdl->operands.size() == 1U) {
        selected = specialized_hir_unit_->find_expression(
            selected->vhdl->operands.front());
    }
    if (!selected || selected->vhdl == nullptr
        || selected->vhdl->kind != semantic::vhdl::ExpressionKind::call
        || selected->vhdl->marker != support::ExpressionMarker::vhdl_member
        || selected->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    const auto member_name
        = std::string_view { selected->vhdl->marker_argument };
    const auto member = equal_ignoring_ascii_case(member_name, "name") ? 0U
        : equal_ignoring_ascii_case(member_name, "file_name") ? 1U
        : equal_ignoring_ascii_case(member_name, "file_path") ? 2U
        : equal_ignoring_ascii_case(member_name, "file_line") ? 3U
                                                    : 4U;
    if (member >= 4U) {
        return std::nullopt;
    }
    const auto indexed = specialized_hir_unit_->find_expression(
        selected->vhdl->operands.front());
    if (!indexed || indexed->vhdl == nullptr
        || indexed->vhdl->kind != semantic::vhdl::ExpressionKind::index
        || indexed->vhdl->operands.size() != 2U) {
        return std::nullopt;
    }
    auto base = indexed->vhdl->operands.front();
    const auto base_expression = specialized_hir_unit_->find_expression(base);
    if (base_expression && base_expression->vhdl != nullptr
        && base_expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::call
        && base_expression->vhdl->marker
            == support::ExpressionMarker::vhdl_dereference
        && base_expression->vhdl->operands.size() == 1U) {
        base = base_expression->vhdl->operands.front();
    }
    const auto declaration = hir_referenced_declaration(base);
    return declaration && is_hir_vhdl_environment_call_path(*declaration)
        ? std::optional { HirVhdlCallPathMemberSelection {
              *declaration,
              indexed->vhdl->operands.back(),
              member,
          } }
        : std::nullopt;
}

std::optional<StringRegisterId>
Lowerer::lower_hir_vhdl_environment_call_path_string_selection(
    const semantic::ExpressionId expression_id)
{
    const auto selection
        = hir_vhdl_environment_call_path_member_selection(expression_id);
    if (!selection || selection->member >= 3U) {
        return std::nullopt;
    }
    const auto local = hir_local_container_registers_.find(
        selection->call_path.value());
    if (local == hir_local_container_registers_.end()) {
        return std::nullopt;
    }
    auto index = lower_hir_expression(selection->index, 32U);
    if (!index) {
        return std::nullopt;
    }
    if (register_width(*index) != 32U) {
        *index = resize_register(*index, 32U, true);
    }
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(ContainerStringRead {
        destination,
        local->second,
        *index,
        true,
        false,
        false,
        { selection->member },
    });
    return destination;
}

std::optional<RegisterId>
Lowerer::lower_hir_vhdl_environment_call_path_scalar_selection(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    const auto selection
        = hir_vhdl_environment_call_path_member_selection(expression_id);
    if (!selection || selection->member != 3U) {
        return std::nullopt;
    }
    const auto local = hir_local_container_registers_.find(
        selection->call_path.value());
    if (local == hir_local_container_registers_.end()) {
        return std::nullopt;
    }
    auto index = lower_hir_expression(selection->index, 32U);
    if (!index) {
        return std::nullopt;
    }
    if (register_width(*index) != 32U) {
        *index = resize_register(*index, 32U, true);
    }
    const auto destination = allocate_register(
        64U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(ContainerAggregateRead {
        destination,
        local->second,
        *index,
        { selection->member },
        true,
        false,
    });
    return expected_width != 0U && expected_width != 64U
        ? std::optional { resize_register(
              destination, expected_width, true) }
        : std::optional { destination };
}

bool Lowerer::is_hir_vhdl_environment_call_path_assignment(
    const semantic::StatementId statement_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::variable_assignment
        || !statement->vhdl->target || !statement->vhdl->value) {
        return false;
    }
    const auto declaration = hir_referenced_declaration(
        *statement->vhdl->target);
    return declaration
        && is_hir_vhdl_environment_call_path(*declaration);
}

bool Lowerer::lower_hir_vhdl_environment_call_path_assignment(
    const semantic::StatementId statement_id)
{
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || !statement->vhdl->target || !statement->vhdl->value) {
        return false;
    }
    const auto destination = hir_container_object_binding(
        *statement->vhdl->target);
    const auto source
        = lower_hir_vhdl_environment_call_path_container_expression(
            *statement->vhdl->value);
    if (!destination || !destination->local || !source) {
        report(
            "FSIM-ELAB-VHENV-006",
            "STD.ENV call-path assignment requires compatible CALL_PATH_VECTOR_PTR values",
            hir_source_span(statement->vhdl->source));
        return true;
    }
    process_.operations.emplace_back(CopyContainerRegister {
        *destination->local, *source });
    return true;
}

// The DIRECTORY variable whose member `name` selects: `dir.name` or
// `dir.items` (IEEE 1076-2019 16.5.5).
std::optional<semantic::DeclarationId>
Lowerer::hir_vhdl_environment_directory_member(
    const semantic::ExpressionId name_id, const std::string_view suffix) const
{
    // `dir.items(i)` may be held as a call of the selected name.
    const auto name = specialized_hir_unit_->find_expression(name_id);
    if (!name || name->vhdl == nullptr
        || (name->vhdl->kind != semantic::vhdl::ExpressionKind::name
            && (name->vhdl->kind != semantic::vhdl::ExpressionKind::call
                || name->vhdl->marker != support::ExpressionMarker::none
                || !hir_vhdl_call_text_unmarked(name->vhdl->text)))
        || name->vhdl->text.size() <= suffix.size()
        || !equal_ignoring_ascii_case(
            std::string_view { name->vhdl->text }.substr(
                name->vhdl->text.size() - suffix.size()),
            suffix)) {
        return std::nullopt;
    }
    // Analysis stored what the name refers to; another record's element of
    // the same name (`r.name.all`) is no DIRECTORY member, and its prefix is
    // never looked up by its spelling (gate BD2 K3).
    const auto declaration = hir_referenced_declaration(name_id);
    return declaration
            && is_hir_vhdl_environment_directory(*declaration)
        ? declaration : std::nullopt;
}

std::optional<Lowerer::HirVhdlEnvironmentVector>
Lowerer::lower_hir_vhdl_environment_vector(
    const semantic::ExpressionId expression_id)
{
    if (const auto container
        = lower_hir_vhdl_environment_call_path_container_expression(
            expression_id)) {
        return HirVhdlEnvironmentVector { *container, 0U };
    }
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    // DIR.ITEMS, or its implicit dereference; the container holds the
    // directory name before the items.
    auto name_id = expression_id;
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (expression && expression->vhdl != nullptr
        && expression->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && expression->vhdl->marker
            == support::ExpressionMarker::vhdl_dereference
        && expression->vhdl->operands.size() == 1U) {
        name_id = expression->vhdl->operands.front();
    }
    const auto directory = hir_vhdl_environment_directory_member(
        name_id, ".items");
    if (!directory) {
        return std::nullopt;
    }
    const auto local = hir_local_container_registers_.find(
        directory->value());
    if (local == hir_local_container_registers_.end()) {
        return std::nullopt;
    }
    return HirVhdlEnvironmentVector { local->second, 1U };
}

// 'LENGTH, 'LEFT, 'LOW, 'RIGHT or 'HIGH of a STD.ENV array value indexed
// upwards from 0, as an INTEGER of `width` bits.
RegisterId Lowerer::lower_hir_vhdl_environment_vector_attribute(
    const HirVhdlEnvironmentVector& vector, const std::string_view attribute,
    const std::size_t width)
{
    const auto size = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ContainerSize { size, vector.container });
    auto value = size;
    const auto subtract = [&](const RegisterId from, const std::int64_t amount) {
        if (amount == 0) {
            return from;
        }
        const auto constant
            = load_integer(amount, 32U, frontend::ValueDomain::Bit2);
        const auto result = allocate_register(32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::subtract_signed, result, from, constant });
        return result;
    };
    if (attribute == "'left" || attribute == "'low") {
        value = load_integer(0, 32U, frontend::ValueDomain::Bit2);
    } else if (attribute == "'length") {
        value = subtract(size, vector.skipped);
    } else {
        value = subtract(size, vector.skipped + 1);
    }
    const auto destination = allocate_register(
        width, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister {
        destination,
        width == 32U ? value : resize_register(value, width, true) });
    return destination;
}

std::optional<Lowerer::HirVhdlDirectoryStringSelection>
Lowerer::hir_vhdl_environment_directory_string_selection(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto directory_name = [&](const semantic::ExpressionId name_id,
                                    const std::string_view suffix) {
        return hir_vhdl_environment_directory_member(name_id, suffix);
    };

    const auto& source = *expression->vhdl;
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.marker == support::ExpressionMarker::vhdl_dereference
        && source.operands.size() == 1U) {
        const auto directory = directory_name(
            source.operands.front(), ".name");
        if (directory) {
            return HirVhdlDirectoryStringSelection {
                *directory, std::nullopt };
        }
    }
    if (source.kind != semantic::vhdl::ExpressionKind::call
        || source.marker != support::ExpressionMarker::vhdl_dereference
        || source.operands.size() != 1U) {
        return std::nullopt;
    }
    const auto indexed = specialized_hir_unit_->find_expression(
        source.operands.front());
    if (indexed && indexed->vhdl != nullptr
        && indexed->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && indexed->vhdl->operands.size() == 1U) {
        const auto directory = directory_name(
            source.operands.front(), ".items");
        return directory
            ? std::optional { HirVhdlDirectoryStringSelection {
                  *directory, indexed->vhdl->operands.front() } }
            : std::nullopt;
    }
    if (!indexed || indexed->vhdl == nullptr
        || indexed->vhdl->kind != semantic::vhdl::ExpressionKind::index
        || indexed->vhdl->operands.size() != 2U) {
        return std::nullopt;
    }
    // DIR.ITEMS(I) indexes the designated array, with the dereference
    // explicit or implicit (IEEE 1076-2008 8.3).
    auto items = indexed->vhdl->operands.front();
    const auto dereference = specialized_hir_unit_->find_expression(items);
    if (dereference && dereference->vhdl != nullptr
        && dereference->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && dereference->vhdl->marker
            == support::ExpressionMarker::vhdl_dereference
        && dereference->vhdl->operands.size() == 1U) {
        items = dereference->vhdl->operands.front();
    }
    const auto directory = directory_name(items, ".items");
    return directory
        ? std::optional { HirVhdlDirectoryStringSelection {
              *directory, indexed->vhdl->operands.back() } }
        : std::nullopt;
}

bool Lowerer::is_hir_vhdl_environment_directory_statement(
    const semantic::StatementId statement_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return false;
    }
    using Api = frontend::VhdlSimulatorApi;
    // The native STD.ENV procedure the call resolved to (16.5.6): the
    // stored resolution, else the overloads the name denotes.
    const auto& call = *statement->vhdl;
    const auto api = std_env_candidates_api(*specialized_hir_unit_,
        call.resolved_procedure
            ? std::vector<semantic::DeclarationId> { *call.resolved_procedure }
            : hir_vhdl_callable_candidates(call.procedure, call.scope));
    return api == Api::dir_open || api == Api::dir_close
        || api == Api::dir_workingdir || api == Api::dir_createdir
        || api == Api::dir_deletedir || api == Api::dir_deletefile;
}

bool Lowerer::lower_hir_vhdl_environment_directory_statement(
    const semantic::StatementId statement_id)
{
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return false;
    }
    const auto& source = *statement->vhdl;
    const auto span = hir_source_span(source.source);
    using Api = frontend::VhdlSimulatorApi;
    const auto api = std_env_candidates_api(*specialized_hir_unit_,
        source.resolved_procedure
            ? std::vector<semantic::DeclarationId> { *source.resolved_procedure }
            : hir_vhdl_callable_candidates(source.procedure, source.scope));
    if (vhdl_standard_ < frontend::VhdlStandard::Vhdl2019) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV directory procedures require VHDL-2019",
            span);
        return true;
    }

    std::vector<std::string_view> formals;
    if (api == Api::dir_open) {
        formals = { "dir", "path", "status" };
    } else if (api == Api::dir_close) {
        formals = { "dir" };
    } else if (api == Api::dir_createdir) {
        formals = source.procedure_arguments.size() == 3U
            ? std::vector<std::string_view> {
                  "path", "parents", "status" }
            : std::vector<std::string_view> { "path", "status" };
    } else if (api == Api::dir_deletedir) {
        formals = source.procedure_arguments.size() == 3U
            ? std::vector<std::string_view> {
                  "path", "recursive", "status" }
            : std::vector<std::string_view> { "path", "status" };
    } else {
        formals = { "path", "status" };
    }
    std::vector<std::optional<semantic::ExpressionId>> actuals(
        formals.size());
    std::size_t positional { };
    bool valid = source.procedure_arguments.size() == formals.size();
    for (const auto& association : source.procedure_arguments) {
        auto formal = positional;
        if (!association.formal) {
            ++positional;
        } else {
            const auto spelling = association.formal->text();
            const auto found = std::ranges::find_if(
                formals, [&](const std::string_view candidate) {
                    return equal_ignoring_ascii_case(candidate, spelling);
                });
            if (found == formals.end()) {
                valid = false;
                continue;
            }
            formal = static_cast<std::size_t>(
                std::distance(formals.begin(), found));
        }
        if (formal >= actuals.size() || actuals[formal]) {
            valid = false;
        } else {
            actuals[formal] = association.actual;
        }
    }
    valid = valid && std::ranges::all_of(
        actuals, [](const auto& actual) { return actual.has_value(); });
    if (!valid) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV directory procedure has no matching standardized association profile",
            span);
        return true;
    }

    std::optional<ContainerRegisterId> directory;
    std::optional<StringRegisterId> path;
    std::optional<RegisterId> option;
    std::optional<RegisterId> status;
    std::size_t next { };
    if (api == Api::dir_open || api == Api::dir_close) {
        const auto actual = *actuals[next++];
        const auto binding = hir_container_object_binding(actual);
        if (!binding || !binding->local
            || !is_hir_vhdl_environment_directory(
                binding->declaration)) {
            report(
                "FSIM-ELAB-VHENV-006",
                "STD.ENV directory DIR must be a writable DIRECTORY variable",
                hir_source_span(
                    specialized_hir_unit_->find_expression(actual)
                        ->vhdl->source));
            return true;
        }
        directory = *binding->local;
    }
    if (api != Api::dir_close) {
        const auto actual = *actuals[next++];
        path = lower_hir_string_expression(actual);
        if (!path) {
            report(
                "FSIM-ELAB-VHENV-006",
                "STD.ENV directory PATH must be STRING-compatible",
                hir_source_span(
                    specialized_hir_unit_->find_expression(actual)
                        ->vhdl->source));
            return true;
        }
    }
    if ((api == Api::dir_createdir || api == Api::dir_deletedir)
        && actuals.size() == 3U) {
        const auto actual = *actuals[next++];
        const auto domain = hir_expression_domain(
            actual, hir_process_scope_);
        if (domain != frontend::ValueDomain::Boolean) {
            report(
                "FSIM-ELAB-VHENV-006",
                "STD.ENV directory option must be BOOLEAN",
                hir_source_span(
                    specialized_hir_unit_->find_expression(actual)
                        ->vhdl->source));
            return true;
        }
        option = lower_hir_expression(actual, 1U);
        if (!option) {
            return true;
        }
    }
    if (api != Api::dir_close) {
        const auto actual = *actuals[next];
        const auto declaration_id = hir_referenced_declaration(actual);
        const auto declaration = declaration_id
            ? specialized_hir_unit_->find_declaration(*declaration_id)
            : std::nullopt;
        const auto binding = declaration_id
            ? hir_runtime_binding(
                  *declaration_id, hir_process_scope_, true)
            : std::nullopt;
        // The STATUS formal of the native procedure the call resolved to
        // (IEEE 1076-2019 16.5.6) gives the status type, by identity.
        const auto status_formal = [&]()
            -> std::optional<semantic::vhdl::SubtypeIndication> {
            const auto callee = source.resolved_procedure
                ? specialized_hir_unit_->find_declaration(
                      *source.resolved_procedure)
                : std::nullopt;
            if (!callee || callee->vhdl == nullptr
                || !callee->vhdl->callable
                || callee->vhdl->callable->formals.empty()
                || semantic::vhdl_native_of(*callee->vhdl) == nullptr) {
                return std::nullopt;
            }
            const auto formal = specialized_hir_unit_->find_declaration(
                callee->vhdl->callable->formals.back());
            return formal && formal->vhdl != nullptr
                ? formal->vhdl->subtype
                : std::nullopt;
        }();
        const auto status_type = [&](const auto& self,
                                     const semantic::vhdl::SubtypeIndication&
                                         subtype,
                                     std::unordered_set<std::uint32_t>&
                                         visiting) -> bool {
            if (status_formal && subtype.type_mark.target.valid()
                && subtype.type_mark.target
                    == status_formal->type_mark.target) {
                return true;
            }
            if (!subtype.type_mark.target.valid()
                || !visiting.insert(
                    subtype.type_mark.target.value()).second) {
                return false;
            }
            const auto type = specialized_hir_unit_->find_type(
                subtype.type_mark.target);
            return type && type->vhdl != nullptr
                && self(self, type->vhdl->base, visiting);
        };
        std::unordered_set<std::uint32_t> visiting;
        // A type mark written as an expanded name is linked through the
        // effective subtype.
        const auto variable_subtype = declaration
                && declaration->vhdl != nullptr
                && declaration->vhdl->subtype
            ? (declaration->vhdl->subtype->type_mark.target.valid()
                    ? declaration->vhdl->subtype
                    : hir_effective_vhdl_subtype(*declaration->vhdl->subtype))
            : std::nullopt;
        const bool matching_type = declaration
            && declaration->vhdl != nullptr
            && declaration->vhdl->object_class
                == semantic::vhdl::ObjectClass::variable
            && variable_subtype
            && status_type(status_type, *variable_subtype, visiting);
        if (!matching_type || !binding || !binding->local
            || binding->width == 0U || binding->width > 3U) {
            report(
                "FSIM-ELAB-VHENV-006",
                "STD.ENV directory STATUS must be a writable matching status variable",
                hir_source_span(
                    specialized_hir_unit_->find_expression(actual)
                        ->vhdl->source));
            return true;
        }
        status = *binding->local;
    }
    // The operation writes the status position in three bits; a STATUS
    // variable of a four-literal status type takes it through a
    // temporary.
    const auto status_variable = status;
    if (status && register_width(*status) != 3U) {
        status = allocate_register(3U, frontend::ValueDomain::Bit2);
    }
    using Kind = VhdlEnvironmentDirectoryKind;
    const auto kind = api == Api::dir_open ? Kind::open
        : api == Api::dir_close ? Kind::close
        : api == Api::dir_workingdir ? Kind::set_working_directory
        : api == Api::dir_createdir ? Kind::create_directory
        : api == Api::dir_deletedir ? Kind::delete_directory
                                     : Kind::delete_file;
    process_.operations.emplace_back(VhdlEnvironmentDirectory {
        kind, status, std::nullopt, directory, path, option });
    if (status != status_variable) {
        process_.operations.emplace_back(CopyRegister {
            *status_variable,
            resize_register(*status, register_width(*status_variable), false) });
    }
    return true;
}

std::optional<frontend::VhdlSimulatorApi>
Lowerer::hir_vhdl_assert_expression_api(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    if (source.kind != semantic::vhdl::ExpressionKind::name
        && source.kind != semantic::vhdl::ExpressionKind::call) {
        return std::nullopt;
    }
    // The native STD.ENV function the call denotes (16.5.8): the stored
    // resolution, else the overloads its name denotes.
    auto callees = std::vector<semantic::DeclarationId> { };
    if (source.resolved_declaration) {
        callees.push_back(*source.resolved_declaration);
    } else {
        // An expression written without a name (a conditional expression,
        // 9.3.2 of 1076-2019, a null literal, an allocator, ...) denotes no
        // function (8.1); a name is read as analysis stored it, never
        // rebuilt from the expression's text (gate BD2 K3).
        if (!source.referenced_name
            || source.marker != support::ExpressionMarker::none
            || semantic::vhdl::attribute_name_node(source)
            || source.referenced_name->text().empty()) {
            return std::nullopt;
        }
        callees = hir_vhdl_callable_candidates(
            *source.referenced_name, source.scope);
    }
    const auto api = std_env_candidates_api(
        *specialized_hir_unit_, callees);
    return vhdl_assert_function_api(api) ? std::optional { api }
                                         : std::nullopt;
}

bool Lowerer::is_hir_vhdl_assert_statement(
    const semantic::StatementId statement_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::procedure_call) {
        return false;
    }
    const auto& source = *statement->vhdl;
    // The native STD.ENV procedure the call resolved to (16.5.8): the
    // stored resolution, else the overloads its name denotes.
    const auto api = std_env_candidates_api(*specialized_hir_unit_,
        source.resolved_procedure
            ? std::vector<semantic::DeclarationId> { *source.resolved_procedure }
            : hir_vhdl_callable_candidates(source.procedure, source.scope));
    return vhdl_assert_procedure_api(api);
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_assert_level(
    const semantic::ExpressionId expression_id)
{
    // Keep the STD.ENV state index identical to the severity used by report
    // statements.  General enumeration lowering may encounter relocated or
    // duplicated standard-package type records before it finds the canonical
    // SEVERITY_LEVEL declaration.
    if (const auto level
        = hir_vhdl_standard_enumeration_literal(expression_id)) {
        const auto destination = allocate_register(
            2U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(LoadConstant {
            destination, PackedLogic4::from_aval_bval(
                             2U, *level, 0U) });
        return destination;
    }
    return lower_hir_expression(expression_id, 2U);
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_assert_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    const auto api = hir_vhdl_assert_expression_api(expression_id);
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!api || !expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto span = hir_source_span(source.source);
    if (vhdl_standard_ < frontend::VhdlStandard::Vhdl2019) {
        report(
            "FSIM-ELAB-VHENV-001",
            "the STD.ENV VHDL assert API requires VHDL-2019",
            span);
        return std::nullopt;
    }
    if (*api == frontend::VhdlSimulatorApi::get_vhdl_assert_format) {
        return std::nullopt;
    }

    const bool accepts_level
        = *api != frontend::VhdlSimulatorApi::get_vhdl_read_severity;
    std::optional<semantic::ExpressionId> level_actual;
    bool valid = source.operands.size() <= (accepts_level ? 1U : 0U)
        && (source.argument_names.empty()
            || source.argument_names.size() == source.operands.size());
    if (!source.operands.empty()) {
        const auto name = source.argument_names.empty()
            ? std::string_view { }
            : std::string_view { source.argument_names.front() };
        valid = valid && (name.empty() || equal_ignoring_ascii_case(name, "level"));
        level_actual = source.operands.front();
    }
    if (!valid) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV VHDL assert query has no matching standardized "
            "association profile",
            span);
        return std::nullopt;
    }

    std::optional<RegisterId> level;
    if (level_actual) {
        level = lower_hir_vhdl_assert_level(*level_actual);
        if (!level) {
            return std::nullopt;
        }
    } else if (*api == frontend::VhdlSimulatorApi::get_vhdl_assert_enable) {
        level = allocate_register(2U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(LoadConstant {
            *level, PackedLogic4::from_aval_bval(2U, 0U, 0U) });
    }

    using Api = frontend::VhdlSimulatorApi;
    using Kind = VhdlAssertApiKind;
    const auto width = *api == Api::get_vhdl_assert_count ? 64U
        : *api == Api::get_vhdl_read_severity ? 2U : 1U;
    if (expected_width != 0U && expected_width != width) {
        report(
            "FSIM-ELAB-VHENV-004",
            "STD.ENV VHDL assert query result is incompatible with its "
            "context",
            span);
        return std::nullopt;
    }
    const auto kind = *api == Api::is_vhdl_assert_failed
        ? Kind::is_failed
        : *api == Api::get_vhdl_assert_count ? Kind::get_count
        : *api == Api::get_vhdl_assert_enable ? Kind::get_enable
                                             : Kind::get_read_severity;
    const auto domain = *api == Api::is_vhdl_assert_failed
            || *api == Api::get_vhdl_assert_enable
        ? frontend::ValueDomain::Boolean
        : *api == Api::get_vhdl_assert_count
        ? frontend::ValueDomain::Integer
        : frontend::ValueDomain::Bit2;
    const auto destination = allocate_register(width, domain);
    process_.operations.emplace_back(VhdlAssertApi {
        kind,
        destination,
        std::nullopt,
        level,
        std::nullopt,
        std::nullopt,
        std::nullopt,
        runtime_source_location(span),
    });
    return destination;
}

std::optional<StringRegisterId>
Lowerer::lower_hir_vhdl_assert_string_expression(
    const semantic::ExpressionId expression_id)
{
    const auto api = hir_vhdl_assert_expression_api(expression_id);
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!api
        || *api != frontend::VhdlSimulatorApi::get_vhdl_assert_format
        || !expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto span = hir_source_span(source.source);
    const auto named = source.argument_names.empty()
        || (source.argument_names.size() == 1U
            && (source.argument_names.front().empty()
                || equal_ignoring_ascii_case(
                    source.argument_names.front(), "level")));
    if (vhdl_standard_ < frontend::VhdlStandard::Vhdl2019
        || source.operands.size() != 1U || !named) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV GETVHDLASSERTFORMAT requires VHDL-2019 and one "
            "SEVERITY_LEVEL actual",
            span);
        return std::nullopt;
    }
    const auto level = lower_hir_vhdl_assert_level(
        source.operands.front());
    if (!level) {
        return std::nullopt;
    }
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(VhdlAssertApi {
        VhdlAssertApiKind::get_format,
        std::nullopt,
        destination,
        *level,
        std::nullopt,
        std::nullopt,
        std::nullopt,
        runtime_source_location(span),
    });
    return destination;
}

bool Lowerer::lower_hir_vhdl_assert_statement(
    const semantic::StatementId statement_id)
{
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || !is_hir_vhdl_assert_statement(statement_id)) {
        return false;
    }
    const auto& source = *statement->vhdl;
    const auto span = hir_source_span(source.source);
    if (vhdl_standard_ < frontend::VhdlStandard::Vhdl2019) {
        report(
            "FSIM-ELAB-VHENV-001",
            "the STD.ENV VHDL assert API requires VHDL-2019",
            span);
        return true;
    }
    using Api = frontend::VhdlSimulatorApi;
    // The native STD.ENV procedure the call resolved to (16.5.8): the
    // stored resolution, else the overloads its name denotes.
    const auto api = std_env_candidates_api(*specialized_hir_unit_,
        source.resolved_procedure
            ? std::vector<semantic::DeclarationId> { *source.resolved_procedure }
            : hir_vhdl_callable_candidates(source.procedure, source.scope));
    const auto location = runtime_source_location(span);
    const auto& associations = source.procedure_arguments;
    if (api == Api::clear_vhdl_assert) {
        if (!associations.empty()) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV CLEARVHDLASSERT does not accept arguments",
                span);
            return true;
        }
        process_.operations.emplace_back(VhdlAssertApi {
            VhdlAssertApiKind::clear,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            location,
        });
        return true;
    }

    const auto formal_name = [](const semantic::vhdl::ProcedureAssociation&
                                    association) {
        if (!association.formal) {
            return std::string_view { };
        }
        return association.formal->text();
    };
    const auto constant = [&](const std::size_t width,
                              const std::uint64_t value) {
        const auto result = allocate_register(
            width, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(LoadConstant {
            result, PackedLogic4::from_aval_bval(width, value, 0U) });
        return result;
    };
    if (api == Api::set_vhdl_assert_enable) {
        std::optional<semantic::ExpressionId> level_actual;
        std::optional<semantic::ExpressionId> enable_actual;
        bool valid = associations.size() <= 2U;
        for (std::size_t index { }; index < associations.size(); ++index) {
            const auto name = formal_name(associations[index]);
            if (equal_ignoring_ascii_case(name, "level")) {
                valid = valid && !level_actual;
                level_actual = associations[index].actual;
            } else if (equal_ignoring_ascii_case(name, "enable")) {
                valid = valid && !enable_actual;
                enable_actual = associations[index].actual;
            } else if (!name.empty()) {
                valid = false;
            } else if (index == 0U && associations.size() == 1U) {
                const auto domain = hir_expression_domain(
                    associations[index].actual, hir_process_scope_);
                if (domain == frontend::ValueDomain::Boolean) {
                    enable_actual = associations[index].actual;
                } else {
                    level_actual = associations[index].actual;
                }
            } else if (index == 0U) {
                level_actual = associations[index].actual;
            } else {
                enable_actual = associations[index].actual;
            }
        }
        if (!valid) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV SETVHDLASSERTENABLE has no matching standardized "
                "association profile",
                span);
            return true;
        }
        const auto level = level_actual
            ? lower_hir_vhdl_assert_level(*level_actual)
            : std::optional<RegisterId> { };
        const auto enable = enable_actual
            ? lower_hir_expression(*enable_actual, 1U)
            : std::optional<RegisterId> { constant(1U, 1U) };
        if ((level_actual && !level) || !enable) {
            return true;
        }
        process_.operations.emplace_back(VhdlAssertApi {
            VhdlAssertApiKind::set_enable,
            std::nullopt,
            std::nullopt,
            level,
            enable,
            std::nullopt,
            std::nullopt,
            location,
        });
        return true;
    }
    if (api == Api::set_vhdl_read_severity) {
        const auto valid = associations.size() <= 1U
            && (associations.empty()
                || formal_name(associations.front()).empty()
                || equal_ignoring_ascii_case(
                    formal_name(associations.front()), "level"));
        if (!valid) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV SETVHDLREADSEVERITY accepts at most one "
                "SEVERITY_LEVEL actual",
                span);
            return true;
        }
        const auto level = associations.empty()
            ? std::optional<RegisterId> { constant(2U, 3U) }
            : lower_hir_vhdl_assert_level(
                  associations.front().actual);
        if (!level) {
            return true;
        }
        process_.operations.emplace_back(VhdlAssertApi {
            VhdlAssertApiKind::set_read_severity,
            std::nullopt,
            std::nullopt,
            level,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            location,
        });
        return true;
    }

    std::array<std::optional<semantic::ExpressionId>, 3> actuals;
    std::size_t positional { };
    bool valid = associations.size() == 2U || associations.size() == 3U;
    for (const auto& association : associations) {
        const auto name = formal_name(association);
        const auto formal = name.empty() ? positional++
            : equal_ignoring_ascii_case(name, "level") ? 0U
            : equal_ignoring_ascii_case(name, "format") ? 1U
            : equal_ignoring_ascii_case(name, "valid") ? 2U : actuals.size();
        if (formal >= actuals.size() || actuals[formal]) {
            valid = false;
        } else {
            actuals[formal] = association.actual;
        }
    }
    valid = valid && actuals[0] && actuals[1]
        && (associations.size() == 2U || actuals[2]);
    if (!valid) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV SETVHDLASSERTFORMAT has no matching standardized "
            "association profile",
            span);
        return true;
    }
    const auto level = lower_hir_vhdl_assert_level(*actuals[0]);
    const auto format = lower_hir_string_expression(*actuals[1]);
    std::optional<RegisterId> valid_result;
    if (actuals[2]) {
        const auto declaration = hir_target_declaration(*actuals[2]);
        const auto binding = declaration
            ? hir_runtime_binding(*declaration, hir_process_scope_, true)
            : std::nullopt;
        if (!binding || binding->kind != HirRuntimeBindingKind::local
            || !binding->local || binding->width != 1U) {
            report(
                "FSIM-ELAB-VHENV-004",
                "STD.ENV SETVHDLASSERTFORMAT VALID must be a writable "
                "BOOLEAN variable",
                span);
            return true;
        }
        valid_result = *binding->local;
    }
    if (!level || !format) {
        return true;
    }
    process_.operations.emplace_back(VhdlAssertApi {
        VhdlAssertApiKind::set_format,
        std::nullopt,
        std::nullopt,
        *level,
        std::nullopt,
        *format,
        valid_result,
        location,
    });
    return true;
}

bool Lowerer::is_hir_vhdl_environment_expression(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    using Api = frontend::VhdlSimulatorApi;
    const auto api = hir_vhdl_simulator_api(source);
    const bool directory_function = api == Api::dir_open
        || api == Api::dir_itemexists || api == Api::dir_itemisdir
        || api == Api::dir_itemisfile || api == Api::dir_createdir
        || api == Api::dir_deletedir || api == Api::dir_deletefile
        || (api == Api::dir_workingdir && !source.operands.empty());
    if (directory_function) {
        return source.kind == semantic::vhdl::ExpressionKind::call;
    }
    if (api == Api::resolution_limit || api == Api::localtime
        || api == Api::gmtime || api == Api::epoch
        || api == Api::time_to_seconds || api == Api::seconds_to_time
        || api == Api::file_line) {
        return source.kind == semantic::vhdl::ExpressionKind::call
            || source.kind == semantic::vhdl::ExpressionKind::name;
    }
    // TIME_RECORD arithmetic is the STD.ENV "+" and "-" (IEEE 1076-2019
    // 16.5.5): the precompiled package declares them as native functions,
    // known by their intrinsic identity.
    if (source.kind == semantic::vhdl::ExpressionKind::binary
        && source.resolved_declaration) {
        const auto declared = specialized_hir_unit_->find_declaration(
            *source.resolved_declaration);
        const auto* native = declared && declared->vhdl != nullptr
            ? semantic::vhdl_native_of(*declared->vhdl)
            : nullptr;
        return native != nullptr
            && native->package_id == semantic::VhdlNativePackage::std_env
            && (native->name == semantic::VhdlNativeName::op_plus
                || native->name == semantic::VhdlNativeName::op_minus);
    }
    // An operator node typing left without the STD.ENV declaration is not
    // one: it takes no STD.ENV path by its operator symbol (gate BD2
    // E7.1; applied_operator).
    return false;
}

std::optional<RegisterId>
Lowerer::lower_hir_vhdl_environment_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto span = hir_source_span(source.source);
    using Api = frontend::VhdlSimulatorApi;
    const auto api = hir_vhdl_simulator_api(source);
    if (vhdl_standard_ < frontend::vhdl_simulator_api_standard(api)) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV data/time functions require VHDL-2019",
            span);
        return std::nullopt;
    }
    if (api == Api::file_line) {
        if ((source.kind != semantic::vhdl::ExpressionKind::name
                && source.kind != semantic::vhdl::ExpressionKind::call)
            || !source.operands.empty()) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV FILE_LINE accepts no arguments",
                span);
            return std::nullopt;
        }
        if (expected_width != 0U && expected_width != 64U) {
            report(
                "FSIM-ELAB-VHENV-004",
                "STD.ENV FILE_LINE result requires a 64-bit integer context",
                span);
            return std::nullopt;
        }
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(LoadConstant {
            destination,
            PackedLogic4::from_aval_bval(
                64U, static_cast<std::uint64_t>(span.begin.line), 0U),
        });
        return destination;
    }
    const bool directory_function = api == Api::dir_open
        || api == Api::dir_itemexists || api == Api::dir_itemisdir
        || api == Api::dir_itemisfile || api == Api::dir_workingdir
        || api == Api::dir_createdir || api == Api::dir_deletedir
        || api == Api::dir_deletefile;
    if (directory_function) {
        std::vector<std::string_view> formals;
        if (api == Api::dir_open) {
            formals = { "dir", "path" };
        } else if (api == Api::dir_createdir) {
            formals = { "path", "parents" };
        } else if (api == Api::dir_deletedir) {
            formals = { "path", "recursive" };
        } else {
            formals = { "path" };
        }
        std::vector<std::optional<semantic::ExpressionId>> actuals(
            formals.size());
        std::size_t positional { };
        bool valid = source.kind == semantic::vhdl::ExpressionKind::call
            && source.operands.size() <= formals.size()
            && (source.argument_names.empty()
                || source.argument_names.size() == source.operands.size());
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const auto name = source.argument_names.empty()
                    || index >= source.argument_names.size()
                ? std::string_view { }
                : std::string_view { source.argument_names[index] };
            auto formal = positional;
            if (name.empty()) {
                ++positional;
            } else {
                const auto found = std::ranges::find_if(
                    formals, [&](const std::string_view candidate) {
                        return equal_ignoring_ascii_case(candidate, name);
                    });
                if (found == formals.end()) {
                    valid = false;
                    continue;
                }
                formal = static_cast<std::size_t>(
                    std::distance(formals.begin(), found));
            }
            if (formal >= actuals.size() || actuals[formal]) {
                valid = false;
            } else {
                actuals[formal] = source.operands[index];
            }
        }
        if (!valid || actuals.empty() || !actuals.front()
            || (api == Api::dir_open
                && (actuals.size() < 2U || !actuals[1]))) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV directory function has no matching standardized association profile",
                span);
            return std::nullopt;
        }

        std::optional<ContainerRegisterId> directory;
        std::size_t path_index { };
        if (api == Api::dir_open) {
            const auto binding = hir_container_object_binding(
                *actuals.front());
            if (!binding || !binding->local
                || !is_hir_vhdl_environment_directory(
                    binding->declaration)) {
                report(
                    "FSIM-ELAB-VHENV-006",
                    "STD.ENV DIR_OPEN DIR must be a writable DIRECTORY variable",
                    hir_source_span(
                        specialized_hir_unit_->find_expression(
                            *actuals.front())->vhdl->source));
                return std::nullopt;
            }
            directory = *binding->local;
            path_index = 1U;
        }
        const auto path = lower_hir_string_expression(
            *actuals[path_index]);
        if (!path) {
            report(
                "FSIM-ELAB-VHENV-006",
                "STD.ENV directory PATH must be STRING-compatible",
                hir_source_span(
                    specialized_hir_unit_->find_expression(
                        *actuals[path_index])->vhdl->source));
            return std::nullopt;
        }
        std::optional<RegisterId> option;
        if (actuals.size() > path_index + 1U
            && actuals[path_index + 1U]) {
            const auto domain = hir_expression_domain(
                *actuals[path_index + 1U], hir_process_scope_);
            if (domain != frontend::ValueDomain::Boolean) {
                report(
                    "FSIM-ELAB-VHENV-006",
                    "STD.ENV directory option must be BOOLEAN",
                    hir_source_span(
                        specialized_hir_unit_->find_expression(
                            *actuals[path_index + 1U])->vhdl->source));
                return std::nullopt;
            }
            option = lower_hir_expression(
                *actuals[path_index + 1U], 1U);
            if (!option) {
                return std::nullopt;
            }
        }
        const bool boolean_result = api == Api::dir_itemexists
            || api == Api::dir_itemisdir || api == Api::dir_itemisfile;
        // The status types are the ordinary enumerations STD.ENV declares
        // (IEEE 1076-2019 16.5.6): four or five literals, whose position the
        // operation writes in three bits; the context's enumeration width
        // takes it.
        const auto result_width = boolean_result ? 1U : 3U;
        // The call resolved to the native function by identity, so its
        // context is the status type the function returns.
        const bool native_callee = [&] {
            const auto callee = source.resolved_declaration
                ? specialized_hir_unit_->find_declaration(
                      *source.resolved_declaration)
                : std::nullopt;
            return callee && callee->vhdl != nullptr
                && semantic::vhdl_native_of(*callee->vhdl) != nullptr;
        }();
        const bool status_width = !boolean_result && native_callee
            && expected_width != 0U && expected_width <= result_width;
        if (expected_width != 0U && expected_width != result_width
            && !status_width) {
            report(
                "FSIM-ELAB-VHENV-004",
                "STD.ENV directory result is incompatible with its context",
                span);
            return std::nullopt;
        }
        using Kind = VhdlEnvironmentDirectoryKind;
        const auto kind = api == Api::dir_open ? Kind::open
            : api == Api::dir_itemexists ? Kind::item_exists
            : api == Api::dir_itemisdir ? Kind::item_is_directory
            : api == Api::dir_itemisfile ? Kind::item_is_file
            : api == Api::dir_workingdir ? Kind::set_working_directory
            : api == Api::dir_createdir ? Kind::create_directory
            : api == Api::dir_deletedir ? Kind::delete_directory
                                         : Kind::delete_file;
        const auto destination = allocate_register(
            result_width,
            boolean_result ? frontend::ValueDomain::Boolean
                           : frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(VhdlEnvironmentDirectory {
            kind, destination, std::nullopt, directory, path, option });
        return status_width && expected_width != result_width
            ? resize_register(destination, expected_width, false)
            : destination;
    }
    const auto require_width = [&](const std::size_t width) {
        if (expected_width == 0U || expected_width == width) {
            return true;
        }
        report(
            "FSIM-ELAB-VHENV-004",
            "STD.ENV data/time result width "
                + std::to_string(width)
                + " is incompatible with context width "
                + std::to_string(expected_width),
            span);
        return false;
    };
    const auto emit = [&](const VhdlEnvironmentTimeKind kind,
                          const std::size_t width,
                          const frontend::ValueDomain domain,
                          const std::optional<RegisterId> first,
                          const std::optional<RegisterId> second)
        -> std::optional<RegisterId> {
        if (!require_width(width)) {
            return std::nullopt;
        }
        const auto destination = allocate_register(width, domain);
        process_.operations.emplace_back(VhdlEnvironmentTime {
            kind, destination, first, second });
        return destination;
    };

    using Kind = VhdlEnvironmentTimeKind;
    if (api == Api::resolution_limit) {
        if (!source.operands.empty()) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV RESOLUTION_LIMIT does not accept arguments",
                span);
            return std::nullopt;
        }
        if (!require_width(64U)) {
            return std::nullopt;
        }
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(LoadConstant {
            destination, PackedLogic4::from_aval_bval(64U, 1U, 0U) });
        return destination;
    }
    if (api == Api::localtime || api == Api::gmtime) {
        if (source.operands.empty()) {
            return emit(
                api == Api::localtime ? Kind::current_local
                                      : Kind::current_utc,
                515U, frontend::ValueDomain::Bit2,
                std::nullopt, std::nullopt);
        }
        if (source.operands.size() != 1U) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV calendar conversion has no matching overload",
                span);
            return std::nullopt;
        }
        const auto operand = source.operands.front();
        const auto operand_expression
            = specialized_hir_unit_->find_expression(operand);
        // `GMTIME(LOCALTIME)`: a parameterless calendar call is a
        // TIME_RECORD (IEEE 1076-2019 16.5.5); the callee is the STD.ENV
        // function by its native identity, never its spelling.
        const auto* const nested_native = operand_expression
                && operand_expression->vhdl != nullptr
                && operand_expression->vhdl->operands.empty()
            ? hir_vhdl_native_callee(operand)
            : nullptr;
        const bool nested_calendar = nested_native != nullptr
            && nested_native->kind == semantic::VhdlNativeKind::function
            && (nested_native->name == semantic::VhdlNativeName::localtime
                || nested_native->name == semantic::VhdlNativeName::gmtime);
        const bool record = nested_calendar
            || hir_vhdl_time_record_expression(operand);
        // A REAL operand (16.3), as typing stored its type (12.5): REAL, or
        // a universal real literal, else a subtype whose chain ends in REAL.
        const auto operand_subtype = hir_vhdl_expression_subtype(operand);
        const auto operand_type = operand_expression
                && operand_expression->vhdl != nullptr
            ? operand_expression->vhdl->type
            : semantic::vhdl::TypeIdentity { };
        const bool real_time
            = operand_type.kind == semantic::vhdl::TypeIdentity::Kind::universal_real
            || (operand_type.kind == semantic::vhdl::TypeIdentity::Kind::standard
                && operand_type.standard == support::StandardDeclaration::real)
            || (operand_subtype && hir_vhdl_subtype_is_real(*operand_subtype));
        const auto argument_name = source.argument_names.empty()
            ? std::string_view { }
            : std::string_view { source.argument_names.front() };
        const auto matching_name = argument_name.empty()
            || equal_ignoring_ascii_case(
                argument_name, record ? "trec" : "timer");
        if ((!record && !real_time) || !matching_name) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV calendar conversion has no matching overload",
                span);
            return std::nullopt;
        }
        const auto value = lower_hir_expression(
            operand, record ? 515U : 64U);
        if (!value) {
            return std::nullopt;
        }
        const auto kind = api == Api::localtime
            ? record ? Kind::local_from_utc_record
                     : Kind::local_from_epoch
            : record ? Kind::utc_from_local_record
                     : Kind::utc_from_epoch;
        return emit(kind, 515U, frontend::ValueDomain::Bit2,
            *value, std::nullopt);
    }
    if (api == Api::epoch) {
        if (source.operands.empty()) {
            return emit(Kind::current_epoch, 64U,
                frontend::ValueDomain::Bit2,
                std::nullopt, std::nullopt);
        }
        if (source.operands.size() != 1U
            || !hir_vhdl_time_record_expression(
                source.operands.front())) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV EPOCH requires one TIME_RECORD argument",
                span);
            return std::nullopt;
        }
        const auto value = lower_hir_expression(
            source.operands.front(), 515U);
        return value
            ? emit(Kind::epoch_from_local, 64U,
                  frontend::ValueDomain::Bit2, *value, std::nullopt)
            : std::nullopt;
    }
    if (api == Api::time_to_seconds || api == Api::seconds_to_time) {
        if (source.operands.size() != 1U) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV time conversion requires exactly one argument",
                span);
            return std::nullopt;
        }
        const auto value = lower_hir_expression(
            source.operands.front(), 64U);
        return value
            ? emit(
                  api == Api::time_to_seconds
                      ? Kind::time_to_seconds : Kind::seconds_to_time,
                  64U,
                  api == Api::time_to_seconds
                      ? frontend::ValueDomain::Bit2
                      : frontend::ValueDomain::Integer,
                  *value, std::nullopt)
            : std::nullopt;
    }

    if (source.kind != semantic::vhdl::ExpressionKind::binary
        || source.operands.size() != 2U) {
        return std::nullopt;
    }
    const bool left_record = hir_vhdl_time_record_expression(
        source.operands.front());
    const bool right_record = hir_vhdl_time_record_expression(
        source.operands.back());
    const bool difference
        = source.operator_symbol == support::VhdlOperator::minus
        && left_record && right_record;
    if ((!left_record && !right_record)
        || (!difference && left_record == right_record)) {
        report(
            "FSIM-ELAB-VHENV-005",
            "STD.ENV TIME_RECORD arithmetic requires TIME_RECORD/REAL or TIME_RECORD/TIME_RECORD subtraction",
            span);
        return std::nullopt;
    }
    const auto first_id = difference || left_record
        ? source.operands.front() : source.operands.back();
    const auto second_id = difference || left_record
        ? source.operands.back() : source.operands.front();
    const auto first = lower_hir_expression(first_id, 515U);
    const auto second = lower_hir_expression(
        second_id, difference ? 515U : 64U);
    if (!first || !second) {
        return std::nullopt;
    }
    const auto kind = difference
        ? Kind::difference_seconds
        : source.operator_symbol == support::VhdlOperator::plus
        ? Kind::add_seconds
        : left_record ? Kind::subtract_seconds
                      : Kind::reverse_subtract_seconds;
    return emit(kind, difference ? 64U : 515U,
        frontend::ValueDomain::Bit2, *first, *second);
}

std::optional<StringRegisterId>
Lowerer::lower_hir_vhdl_environment_string_expression(
    const semantic::ExpressionId expression_id)
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto span = hir_source_span(source.source);
    if (vhdl_standard_ < frontend::VhdlStandard::Vhdl2019
        || source.operands.empty() || source.operands.size() > 2U) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV TO_STRING requires VHDL-2019, one TIME_RECORD, and an optional FRAC_DIGITS",
            span);
        return std::nullopt;
    }

    struct CallPathActual {
        enum class Kind : std::uint8_t {
            current,
            vector,
            element,
        };
        Kind kind { Kind::current };
        semantic::ExpressionId container;
        std::optional<semantic::ExpressionId> index;
    };
    const auto unwrap_call_path_access
        = [&](const auto& self, const semantic::ExpressionId candidate)
        -> semantic::ExpressionId {
        const auto value = specialized_hir_unit_->find_expression(candidate);
        if (!value || value->vhdl == nullptr
            || value->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || value->vhdl->marker
                != support::ExpressionMarker::vhdl_dereference
            || value->vhdl->operands.size() != 1U) {
            return candidate;
        }
        return self(self, value->vhdl->operands.front());
    };
    const auto call_path_actual
        = [&](const semantic::ExpressionId candidate)
        -> std::optional<CallPathActual> {
        const auto unwrapped = unwrap_call_path_access(
            unwrap_call_path_access, candidate);
        const auto value = specialized_hir_unit_->find_expression(unwrapped);
        if (!value || value->vhdl == nullptr) {
            return std::nullopt;
        }
        if (hir_vhdl_simulator_api(*value->vhdl)
            == frontend::VhdlSimulatorApi::get_call_path) {
            return CallPathActual {
                CallPathActual::Kind::current, unwrapped, std::nullopt };
        }
        if (value->vhdl->kind == semantic::vhdl::ExpressionKind::index
            && value->vhdl->operands.size() == 2U) {
            const auto container = value->vhdl->operands.front();
            const auto base = unwrap_call_path_access(
                unwrap_call_path_access, container);
            const auto declaration = hir_referenced_declaration(base);
            if (declaration
                && is_hir_vhdl_environment_call_path(*declaration)) {
                return CallPathActual {
                    CallPathActual::Kind::element,
                    container,
                    value->vhdl->operands.back(),
                };
            }
            return std::nullopt;
        }
        const auto declaration = hir_referenced_declaration(unwrapped);
        return declaration
                && is_hir_vhdl_environment_call_path(*declaration)
            ? std::optional { CallPathActual {
                  CallPathActual::Kind::vector,
                  candidate,
                  std::nullopt,
              } }
            : std::nullopt;
    };
    // The associations of the call, by the formals of the overload the call
    // resolved to (IEEE 1076-2019 6.5.7.1, 16.5.6): a formal designator
    // names a formal of that declaration, never a spelled profile.
    std::vector<std::string_view> callee_formal_names;
    if (const auto callee = hir_referenced_declaration(expression_id)) {
        const auto callee_declaration
            = specialized_hir_unit_->find_declaration(*callee);
        if (callee_declaration && callee_declaration->vhdl != nullptr
            && callee_declaration->vhdl->callable) {
            for (const auto formal_id :
                callee_declaration->vhdl->callable->formals) {
                const auto formal_declaration
                    = specialized_hir_unit_->find_declaration(formal_id);
                if (formal_declaration
                    && formal_declaration->vhdl != nullptr) {
                    callee_formal_names.emplace_back(
                        formal_declaration->vhdl->name);
                }
            }
        }
    }
    std::array<std::optional<semantic::ExpressionId>, 2> actuals;
    bool valid { true };
    {
        std::size_t positional { };
        for (std::size_t index { }; index < source.operands.size(); ++index) {
            const auto name = index < source.argument_names.size()
                ? std::string_view { source.argument_names[index] }
                : std::string_view { };
            std::size_t formal = positional;
            if (name.empty()) {
                ++positional;
            } else {
                const auto named = std::ranges::find_if(callee_formal_names,
                    [&](const std::string_view candidate) {
                        return equal_ignoring_ascii_case(candidate, name);
                    });
                formal = named == callee_formal_names.end()
                    ? actuals.size()
                    : static_cast<std::size_t>(
                          named - callee_formal_names.begin());
            }
            if (formal >= actuals.size() || actuals[formal]) {
                valid = false;
                continue;
            }
            actuals[formal] = source.operands[index];
        }
    }
    const auto call_path_profile = valid && actuals[0]
        && call_path_actual(*actuals[0]).has_value();
    if (call_path_profile) {
        const auto actual = valid && actuals[0]
            ? call_path_actual(*actuals[0])
            : std::nullopt;
        if (!actual
            || (actual->kind == CallPathActual::Kind::element
                && actuals[1])) {
            report(
                "FSIM-ELAB-VHENV-003",
                "STD.ENV TO_STRING call-path overload has no matching standardized association profile",
                span);
            return std::nullopt;
        }
        if (actual->kind == CallPathActual::Kind::current) {
            const auto current = specialized_hir_unit_->find_expression(
                actual->container);
            if (!current || current->vhdl == nullptr
                || (current->vhdl->kind
                        != semantic::vhdl::ExpressionKind::name
                    && current->vhdl->kind
                        != semantic::vhdl::ExpressionKind::call)
                || !current->vhdl->operands.empty()) {
                report(
                    "FSIM-ELAB-VHENV-003",
                    "STD.ENV GET_CALL_PATH accepts no arguments",
                    span);
                return std::nullopt;
            }
        }
        std::optional<ContainerRegisterId> source_value;
        if (actual->kind != CallPathActual::Kind::current) {
            source_value
                = lower_hir_vhdl_environment_call_path_container_expression(
                    actual->container);
            if (!source_value) {
                return std::nullopt;
            }
        }
        std::optional<RegisterId> source_index;
        if (actual->index) {
            source_index = lower_hir_expression(*actual->index, 32U);
            if (!source_index) {
                return std::nullopt;
            }
            if (register_width(*source_index) != 32U) {
                *source_index = resize_register(*source_index, 32U, true);
            }
        }
        std::optional<StringRegisterId> separator;
        if (actuals[1]) {
            separator = lower_hir_string_expression(*actuals[1]);
        } else {
            separator = allocate_string_register();
            process_.operations.emplace_back(LoadStringConstant {
                *separator, "\n" });
        }
        if (!separator) {
            report(
                "FSIM-ELAB-VHENV-004",
                "STD.ENV TO_STRING SEPARATOR must be STRING-compatible",
                span);
            return std::nullopt;
        }
        const auto destination = allocate_string_register();
        process_.operations.emplace_back(VhdlEnvironmentCallPath {
            destination,
            *separator,
            source_value,
            source_index,
            runtime_source_location(span),
            debug_scope_name(),
        });
        return destination;
    }

    if (!valid || !actuals[0]) {
        report(
            "FSIM-ELAB-VHENV-003",
            "STD.ENV TO_STRING has no matching standardized association profile",
            span);
        return std::nullopt;
    }
    const auto record = lower_hir_expression(*actuals[0], 515U);
    std::optional<RegisterId> digits;
    if (actuals[1]) {
        digits = lower_hir_expression(*actuals[1], 64U);
    } else {
        digits = allocate_register(64U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(LoadConstant {
            *digits, PackedLogic4::from_aval_bval(64U, 0U, 0U) });
    }
    if (!record || !digits) {
        return std::nullopt;
    }
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(VhdlEnvironmentTimeToString {
        destination, *record, *digits });
    return destination;
}

std::optional<Lowerer::HirVhdlStandardArray> Lowerer::hir_vhdl_standard_array(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    auto row = hir_vhdl_standard_type(subtype);
    if (row == support::StandardDeclaration::none && !subtype.type_mark.target.valid()) {
        row = written_standard_row(subtype);
    }
    const auto described = standard_mirror_row(row);
    if (!described.known || described.type_class != VhdlReflectionClass::array) {
        return std::nullopt;
    }
    return HirVhdlStandardArray { row,
        standard_element_subtype(described.element, vhdl_wide_integer_) };
}

bool Lowerer::is_hir_vhdl_reflection_expression(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    // T'REFLECT / O'REFLECT (IEEE 1076-2019 16.2.2), as typing decided it.
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.predefined_attribute
            == semantic::vhdl::PredefinedAttribute::reflect) {
        return source.operands.size() == 1U;
    }
    // A method of a mirror's protected type returning a value or a mirror
    // (16.12); the STRING methods are reflection string expressions, an
    // element of the STRING one returns (`rs.simple_name(1)`, 8.4) a
    // CHARACTER value.
    const auto* method = stored_reflection_method(source);
    if (method == nullptr || !reflection_receiver(source)) {
        return false;
    }
    if (source.interpretation == semantic::vhdl::Interpretation::index) {
        return is_hir_vhdl_reflection_string_element(expression_id);
    }
    return !reflection_string_operation(*method);
}

bool Lowerer::is_hir_vhdl_reflection_class_expression(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_reflection_expression(expression_id)) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto* method = stored_reflection_method(*expression->vhdl);
    using Member = support::VhdlReflectionMember;
    return method != nullptr
        && (method->result.served == Member::type_class
            || method->result.served == Member::value_class);
}

bool Lowerer::is_hir_vhdl_reflection_boolean_expression(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_reflection_expression(expression_id)) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto* method = stored_reflection_method(*expression->vhdl);
    // ASCENDING and IS_NULL return BOOLEAN (16.12).
    return method != nullptr
        && method->result.standard == support::StandardDeclaration::boolean;
}

std::optional<bool> Lowerer::hir_vhdl_reflection_numeric_result(
    const semantic::ExpressionId expression_id) const
{
    if (!is_hir_vhdl_reflection_expression(expression_id)) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto* method = stored_reflection_method(*expression->vhdl);
    if (method == nullptr) {
        return std::nullopt;
    }
    // IEEE 1076-2019 16.12: FLOATING_VALUE_MIRROR.VALUE is REAL; the
    // other VALUE, POS, UNIT_INDEX, LENGTH, UNITS_LENGTH, SCALE,
    // DIMENSIONS and ELEMENT_INDEX are INTEGER, NATURAL or a subtype of
    // INDEX, as are the array subtype mirror's LEFT, RIGHT, LOW and HIGH:
    // the method's result type mark says which.
    using Member = support::VhdlReflectionMember;
    using Standard = support::StandardDeclaration;
    const auto& result = method->result;
    if (result.standard == Standard::real) {
        return true;
    }
    if (result.standard == Standard::integer
        || result.standard == Standard::natural
        || result.served == Member::index
        || result.served == Member::natural_index
        || result.served == Member::positive_index
        || result.served == Member::dimension) {
        return false;
    }
    return std::nullopt;
}

bool Lowerer::is_hir_vhdl_reflection_string_expression(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto* method = stored_reflection_method(*expression->vhdl);
    return method != nullptr && reflection_receiver(*expression->vhdl)
        && expression->vhdl->interpretation
            != semantic::vhdl::Interpretation::index
        && reflection_string_operation(*method).has_value();
}

bool Lowerer::is_hir_vhdl_reflection_string_element(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->interpretation
            != semantic::vhdl::Interpretation::index
        || expression->vhdl->operands.size() != 1U) {
        return false;
    }
    const auto* method = stored_reflection_method(*expression->vhdl);
    return method != nullptr && reflection_receiver(*expression->vhdl)
        && reflection_string_operation(*method).has_value();
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_reflection_string_element(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    if (!is_hir_vhdl_reflection_string_element(expression_id)) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto& source = *expression->vhdl;
    // The method's STRING without actuals (the index is no actual, 4.2.2.1).
    const auto text = lower_hir_vhdl_reflection_string_expression(
        expression_id);
    if (!text) {
        return std::nullopt;
    }
    // The STRING a mirror method returns is indexed from 1 (16.12: its
    // index subtype is POSITIVE); the index must belong to its range (8.4).
    auto index = lower_hir_expression(source.operands.front(), 32U);
    if (!index) {
        return std::nullopt;
    }
    if (register_width(*index) != 32U) {
        index = resize_register(*index, 32U, true);
    }
    const auto one = load_integer(1, 32U, frontend::ValueDomain::Integer);
    const auto offset = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::subtract, offset, *index, one });
    const auto length = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(StringLength { length, *text });
    // Outside when offset < 0 or offset >= length: one unsigned
    // comparison of the 32-bit words (a negative offset reads as at
    // least 2**31, beyond any length).
    const auto outside = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(Binary {
        BinaryOperator::greater_equal_unsigned, outside, offset, length });
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        outside, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto failure = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Report {
        "index outside of the index range of a STRING",
        runtime::simir::AssertionSeverity::failure,
        runtime_source_location(hir_source_span(source.source)),
        runtime::simir::RunTimeCheck::index_range,
    });
    process_.operations.emplace_back(Halt { false });
    process_.operations[branch] = Branch {
        outside, failure,
        static_cast<InstructionIndex>(process_.operations.size()),
        UnknownBranchPolicy::when_false,
    };
    StringMethod method;
    method.operation = runtime::simir::StringMethodOperator::getc;
    method.destination = allocate_register(32U, frontend::ValueDomain::Integer);
    method.source = *text;
    method.first = offset;
    process_.operations.emplace_back(method);
    const auto character = allocate_register(8U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Extract { character, method.destination, 0U, 8U });
    return expected_width == 0U || expected_width == 8U
        ? character
        : resize_register(character, expected_width, false);
}

std::optional<RegisterId>
Lowerer::lower_hir_vhdl_reflection_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    if (is_hir_vhdl_reflection_string_element(expression_id)) {
        return lower_hir_vhdl_reflection_string_element(
            expression_id, expected_width);
    }
    if (source.kind == semantic::vhdl::ExpressionKind::call
        && source.predefined_attribute
            == semantic::vhdl::PredefinedAttribute::reflect) {
        if (source.operands.size() != 1U || expected_width != 32U) {
            report(
                "FSIM-ELAB-VHREFLECT-001",
                "'reflect requires a resolved VHDL type or object and a matching reflection mirror context",
                hir_source_span(source.source));
            return std::nullopt;
        }
        const auto operand = specialized_hir_unit_->find_expression(
            source.operands.front());
        // The declaration the prefix denotes (12.3, 12.4): the type or
        // subtype of T'REFLECT, the object of O'REFLECT, as analysis and
        // typing stored it on the prefix's name.
        const auto declaration_id = operand && operand->vhdl != nullptr
                && operand->vhdl->referenced_name
                && operand->vhdl->referenced_name->selected
            ? operand->vhdl->referenced_name->selected
            : hir_referenced_declaration(source.operands.front());
        // O'REFLECT is a VALUE_MIRROR and T'REFLECT a SUBTYPE_MIRROR
        // (16.2.2): the attribute's typed result says which the prefix is.
        const bool reflects_value = source.type.kind
                == semantic::vhdl::TypeIdentity::Kind::served
            && source.type.served
                == support::VhdlReflectionMember::value_mirror;
        const auto declaration = declaration_id
            ? specialized_hir_unit_->find_declaration(*declaration_id)
            : std::nullopt;
        auto subtype = hir_vhdl_expression_subtype(source.operands.front());
        const semantic::vhdl::TypeDefinition* definition = nullptr;
        const bool value_mirror = subtype.has_value() && reflects_value;
        if (subtype && subtype->type_mark.target.valid()) {
            const auto type = specialized_hir_unit_->find_type(
                subtype->type_mark.target);
            definition = type ? type->vhdl : nullptr;
        } else if (declaration && declaration->vhdl != nullptr
            && declaration->vhdl->declared_type) {
            const auto type = specialized_hir_unit_->find_type(
                *declaration->vhdl->declared_type);
            definition = type ? type->vhdl : nullptr;
            if (definition != nullptr) {
                subtype = definition->base;
                subtype->type_mark.target = definition->id;
                subtype->type_mark.spelling = definition->name;
            }
        }
        if (!operand || !subtype) {
            report(
                "FSIM-ELAB-VHREFLECT-001",
                "'reflect requires a resolved VHDL type or object and a matching reflection mirror context",
                hir_source_span(source.source));
            return std::nullopt;
        }

        std::unordered_set<std::uint32_t> visiting;
        const auto describe = [&](const auto& self,
                                  semantic::vhdl::SubtypeIndication current,
                                  const std::uint64_t offset)
            -> std::optional<VhdlReflectionType> {
            // The STD.STANDARD row the indication's mark denotes, as
            // analysis stored it (12.3, 16.3); kept across the effective
            // subtype, which may not carry the written mark.
            auto standard = written_standard_row(current);
            current = hir_effective_vhdl_subtype(current).value_or(current);
            if (standard == support::StandardDeclaration::none) {
                standard = written_standard_row(current);
            }
            if (!current.type_mark.target.valid()) {
                // A type or subtype of STD.STANDARD, which has no type
                // definition: its row decides the class (16.3, 16.12).
                const auto row = standard_mirror_row(standard);
                if (!row.known) {
                    return std::nullopt;
                }
                VhdlReflectionType result;
                result.simple_name = simple_name_of(
                    current.type_mark.spelling);
                result.signed_value = current.signed_value;
                result.lsb_offset = offset;
                const auto evaluated = [&](const semantic::vhdl::RangeConstraint& constraint)
                    -> std::optional<VhdlReflectionRange> {
                    const auto left = constraint.left_expression
                        ? specialized_hir_unit_
                              ->evaluate_integral_expression(
                                  *constraint.left_expression)
                        : constraint.left;
                    const auto right = constraint.right_expression
                        ? specialized_hir_unit_
                              ->evaluate_integral_expression(
                                  *constraint.right_expression)
                        : constraint.right;
                    return left && right
                        ? std::optional { VhdlReflectionRange {
                              *left, *right, !constraint.descending } }
                        : std::nullopt;
                };
                // A predefined array type (INTEGER_VECTOR, STRING, ...)
                // mirrors as an array of its element type (IEEE 1076-2019
                // 16.12).
                if (row.type_class == VhdlReflectionClass::array) {
                    const auto width = vhdl_subtype_width(current);
                    auto child = self(self,
                        standard_element_subtype(row.element, vhdl_wide_integer_),
                        0U);
                    if (!width || *width == 0U
                        || *width > std::numeric_limits<std::uint32_t>::max()
                        || !child) {
                        return std::nullopt;
                    }
                    result.type_class = VhdlReflectionClass::array;
                    result.packed_width = static_cast<std::uint32_t>(*width);
                    for (const auto& constraint : current.constraints) {
                        if (constraint.kind
                            != semantic::vhdl::RangeKind::array_index) {
                            continue;
                        }
                        const auto converted = evaluated(constraint);
                        if (!converted) {
                            return std::nullopt;
                        }
                        result.ranges.push_back(*converted);
                    }
                    result.children.push_back(std::move(*child));
                    return result;
                }
                const bool floating
                    = row.type_class == VhdlReflectionClass::floating;
                const bool physical
                    = row.type_class == VhdlReflectionClass::physical;
                result.type_class = row.type_class;
                result.names = row.names;
                result.scales = row.scales;
                result.packed_width = static_cast<std::uint32_t>(
                    vhdl_subtype_width(current).value_or(
                        floating || physical ? 64U : 0U));
                const auto constrained = current.constraints.empty()
                    ? std::nullopt
                    : evaluated(current.constraints.front());
                if (constrained) {
                    result.ranges.push_back(*constrained);
                } else if (row.type_class == VhdlReflectionClass::enumeration) {
                    // An enumeration type's range is its literals' positions
                    // in order (5.2.2.1).
                    result.ranges.push_back(VhdlReflectionRange { 0,
                        static_cast<std::int64_t>(row.names.size()) - 1, true });
                }
                return result.packed_width != 0U
                    ? std::optional { std::move(result) }
                    : std::nullopt;
            }
            if (!visiting.insert(current.type_mark.target.value()).second) {
                return std::nullopt;
            }
            const auto view = specialized_hir_unit_->find_type(
                current.type_mark.target);
            if (!view || view->vhdl == nullptr) {
                visiting.erase(current.type_mark.target.value());
                return std::nullopt;
            }
            const auto& type = *view->vhdl;
            // STD.STANDARD's REAL (by the row its mark denotes, 16.3) and a
            // floating type declaration (5.2.5.1, the stored class) are
            // floating types; REAL is not followed to a base.
            const bool standard_real
                = standard == support::StandardDeclaration::real;
            const bool floating = standard_real
                || (type.scalar_type && type.floating_type);
            if ((type.form == semantic::vhdl::TypeForm::subtype
                    || type.form == semantic::vhdl::TypeForm::alias)
                && !standard_real) {
                auto base = type.base;
                if (!current.constraints.empty()) {
                    base.constraints = current.constraints;
                }
                visiting.erase(current.type_mark.target.value());
                auto result = self(self, base, offset);
                if (result) {
                    result->simple_name = type.name;
                }
                return result;
            }
            VhdlReflectionType result;
            result.simple_name = type.name.empty()
                ? current.type_mark.spelling
                : type.name;
            result.signed_value = current.signed_value;
            result.lsb_offset = offset;
            if (const auto width = vhdl_subtype_width(current);
                width && *width <= std::numeric_limits<std::uint32_t>::max()) {
                result.packed_width = static_cast<std::uint32_t>(*width);
            }
            const auto range = [&](const semantic::vhdl::RangeConstraint& input)
                -> std::optional<VhdlReflectionRange> {
                const auto left = input.left_expression
                    ? specialized_hir_unit_->evaluate_integral_expression(
                          *input.left_expression)
                    : input.left;
                const auto right = input.right_expression
                    ? specialized_hir_unit_->evaluate_integral_expression(
                          *input.right_expression)
                    : input.right;
                return left && right
                    ? std::optional { VhdlReflectionRange {
                          *left, *right, !input.descending } }
                    : std::nullopt;
            };
            if (type.form == semantic::vhdl::TypeForm::enumeration) {
                result.type_class = VhdlReflectionClass::enumeration;
                for (const auto& literal : type.enumeration_literals) {
                    result.names.push_back(literal.spelling);
                }
                const auto* selected_range = !current.constraints.empty()
                    ? &current.constraints.front()
                    : type.scalar_range ? &*type.scalar_range : nullptr;
                if (selected_range) {
                    if (const auto converted = range(*selected_range)) {
                        result.ranges.push_back(*converted);
                    }
                }
            } else if (type.form
                == semantic::vhdl::TypeForm::physical) {
                result.type_class = VhdlReflectionClass::physical;
                if (result.packed_width == 0U) {
                    result.packed_width
                        = vhdl_wide_integer_
                        ? 64U
                        : 32U;
                }
                if (type.scalar_range) {
                    if (const auto converted = range(*type.scalar_range)) {
                        result.ranges.push_back(*converted);
                    }
                }
                const auto units = hir_vhdl_physical_unit_scales(type);
                if (!units) {
                    visiting.erase(current.type_mark.target.value());
                    return std::nullopt;
                }
                for (const auto& [name, scale] : *units) {
                    result.names.push_back(name);
                    result.scales.push_back(static_cast<std::uint64_t>(scale));
                }
            } else if (type.form == semantic::vhdl::TypeForm::record) {
                result.type_class = VhdlReflectionClass::record;
                std::uint64_t member_offset { };
                for (auto index = type.record_elements.size();
                    index != 0U; --index) {
                    const auto& member = type.record_elements[index - 1U];
                    const auto child = self(
                        self, member.subtype, member_offset);
                    if (!child) {
                        visiting.erase(current.type_mark.target.value());
                        return std::nullopt;
                    }
                    member_offset += child->packed_width;
                }
                member_offset = 0U;
                for (auto index = type.record_elements.size();
                    index != 0U; --index) {
                    const auto& member = type.record_elements[index - 1U];
                    const auto child = self(
                        self, member.subtype, member_offset);
                    result.names.insert(result.names.begin(), member.name);
                    result.children.insert(
                        result.children.begin(), *child);
                    member_offset += child->packed_width;
                }
            } else if (type.form == semantic::vhdl::TypeForm::array) {
                result.type_class = VhdlReflectionClass::array;
                for (std::size_t index { };
                    index < type.array_dimensions.size(); ++index) {
                    const auto* selected_range
                        = index < current.constraints.size()
                        ? &current.constraints[index]
                        : type.array_dimensions[index].constraint
                        ? &*type.array_dimensions[index].constraint
                        : nullptr;
                    if (selected_range) {
                        if (const auto converted = range(*selected_range)) {
                            result.ranges.push_back(*converted);
                        }
                    }
                }
                if (type.element_subtype) {
                    if (const auto child = self(
                            self, *type.element_subtype, 0U)) {
                        result.children.push_back(*child);
                    }
                }
            } else if (type.form == semantic::vhdl::TypeForm::access) {
                result.type_class = VhdlReflectionClass::access;
                result.packed_width = 32U;
                if (type.designated_subtype) {
                    if (const auto child = self(
                            self, *type.designated_subtype, 0U)) {
                        result.children.push_back(*child);
                    }
                }
            } else if (type.form == semantic::vhdl::TypeForm::file) {
                result.type_class = VhdlReflectionClass::file;
                result.packed_width = 32U;
                if (type.element_subtype) {
                    if (const auto child = self(
                            self, *type.element_subtype, 0U)) {
                        result.children.push_back(*child);
                    }
                }
            } else if (type.form
                    == semantic::vhdl::TypeForm::protected_type
                || type.form
                    == semantic::vhdl::TypeForm::protected_body) {
                result.type_class = VhdlReflectionClass::protected_type;
                result.packed_width = 0U;
            } else if (floating) {
                result.type_class = VhdlReflectionClass::floating;
                result.packed_width = 64U;
            } else {
                result.type_class = VhdlReflectionClass::integer;
                if (type.scalar_range) {
                    if (const auto converted = range(*type.scalar_range)) {
                        result.ranges.push_back(*converted);
                    }
                }
            }
            visiting.erase(current.type_mark.target.value());
            return result;
        };
        auto descriptor = describe(describe, *subtype, 0U);
        if (!descriptor) {
            report(
                "FSIM-ELAB-VHREFLECT-001",
                "'reflect requires a bounded supported VHDL type",
                hir_source_span(source.source));
            return std::nullopt;
        }
        std::optional<RegisterId> value;
        if (value_mirror && descriptor->packed_width != 0U) {
            value = lower_hir_expression(
                source.operands.front(), descriptor->packed_width);
            if (!value) {
                report(
                    "FSIM-ELAB-VHREFLECT-001",
                    "a reflected VHDL value requires executable object storage",
                    hir_source_span(source.source));
                return std::nullopt;
            }
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        VhdlReflectionApi operation;
        operation.kind = value_mirror
            ? VhdlReflectionApiKind::create_value
            : VhdlReflectionApiKind::create_subtype;
        operation.destination = destination;
        operation.source = value;
        operation.result_width = 32U;
        if (value_mirror
            && descriptor->type_class == VhdlReflectionClass::access) {
            const auto access_subtype
                = hir_effective_vhdl_subtype(*subtype).value_or(*subtype);
            const auto heap = access_subtype.type_mark.target.valid()
                ? hir_vhdl_access_heaps_.find(
                      access_subtype.type_mark.target.value())
                : hir_vhdl_access_heaps_.end();
            if (heap != hir_vhdl_access_heaps_.end()) {
                operation.access_heap = heap->second.objects;
            }
        }
        operation.type = std::move(*descriptor);
        operation.source_location = runtime_source_location(
            hir_source_span(source.source));
        process_.operations.emplace_back(std::move(operation));
        return destination;
    }

    // A method of a mirror's protected type (16.12), as typing selected
    // it: the receiver is the mirror object the selected name's prefix
    // denotes.
    const auto* method = stored_reflection_method(source);
    const auto object_id = reflection_receiver(source);
    if (method == nullptr || !object_id || expected_width == 0U
        || expected_width > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    const auto binding
        = hir_runtime_binding(*object_id, hir_process_scope_, true);
    if (!binding || !binding->local) {
        return std::nullopt;
    }
    VhdlReflectionType conversion;
    const auto kind = reflection_scalar_operation(
        *method, conversion.type_class);
    if (!kind) {
        return std::nullopt;
    }
    const auto receiver = lower_hir_vhdl_reflection_receiver(source, *binding->local);
    if (!receiver) {
        return std::nullopt;
    }
    VhdlReflectionApi operation;
    operation.kind = *kind;
    operation.destination = allocate_register(
        expected_width,
        hir_expression_domain(expression_id, hir_process_scope_)
            .value_or(frontend::ValueDomain::Bit2));
    operation.receiver = *receiver;
    operation.result_width = static_cast<std::uint32_t>(expected_width);
    operation.type = std::move(conversion);
    operation.source_location = runtime_source_location(
        hir_source_span(source.source));
    // The actuals in formal order, defaults omitted (6.5.7.1); a STRING
    // formal (ENUMERATION_LITERAL, UNIT_INDEX, GET, ... by name) takes the
    // string argument.
    const auto actuals = reflection_actuals(source, *method);
    if (!actuals) {
        return std::nullopt;
    }
    for (const auto& actual : *actuals) {
        const auto operand_id = actual.operand;
        if (actual.string_formal) {
            if (operation.string_argument) {
                return std::nullopt;
            }
            operation.string_argument = lower_hir_string_expression(
                operand_id);
            if (!operation.string_argument) {
                return std::nullopt;
            }
        } else {
            auto argument = lower_hir_expression(operand_id, 64U);
            if (!argument) {
                return std::nullopt;
            }
            if (register_width(*argument) != 64U) {
                argument = resize_register(*argument, 64U, true);
            }
            operation.arguments.push_back(*argument);
        }
    }
    const auto destination = *operation.destination;
    process_.operations.emplace_back(std::move(operation));
    return destination;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_reflection_receiver(
    const semantic::vhdl::Expression& source, const RegisterId object)
{
    auto receiver = object;
    for (auto rows = source.served_receiver_methods; rows != 0U; rows >>= 16U) {
        const auto* method = support::vhdl_reflection_method(
            static_cast<std::uint16_t>((rows & 0xffffU) - 1U));
        VhdlReflectionType conversion;
        const auto kind = method != nullptr
            ? reflection_scalar_operation(*method, conversion.type_class)
            : std::nullopt;
        if (!kind) {
            return std::nullopt;
        }
        VhdlReflectionApi operation;
        operation.kind = *kind;
        operation.destination = allocate_register(32U, frontend::ValueDomain::Bit2);
        operation.receiver = receiver;
        operation.result_width = 32U;
        operation.type = std::move(conversion);
        operation.source_location = runtime_source_location(
            hir_source_span(source.source));
        receiver = *operation.destination;
        process_.operations.emplace_back(std::move(operation));
    }
    return receiver;
}

std::optional<StringRegisterId>
Lowerer::lower_hir_vhdl_reflection_string_expression(
    const semantic::ExpressionId expression_id)
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    // A STRING method of a mirror's protected type (16.12), as typing
    // selected it, of the mirror object the prefix denotes.
    const auto* method = stored_reflection_method(*expression->vhdl);
    const auto kind = method != nullptr
        ? reflection_string_operation(*method)
        : std::nullopt;
    const auto object_id = reflection_receiver(*expression->vhdl);
    const auto binding = object_id
        ? hir_runtime_binding(*object_id, hir_process_scope_, true)
        : std::nullopt;
    if (!kind || !binding || !binding->local) {
        return std::nullopt;
    }
    const auto receiver = lower_hir_vhdl_reflection_receiver(
        *expression->vhdl, *binding->local);
    if (!receiver) {
        return std::nullopt;
    }
    VhdlReflectionApi operation;
    operation.kind = *kind;
    operation.string_destination = allocate_string_register();
    operation.receiver = *receiver;
    operation.source_location = runtime_source_location(
        hir_source_span(expression->vhdl->source));
    // The actuals in formal order, defaults omitted (6.5.7.1).
    const auto actuals = reflection_actuals(*expression->vhdl, *method);
    if (!actuals) {
        return std::nullopt;
    }
    for (const auto& actual : *actuals) {
        if (actual.string_formal) {
            if (operation.string_argument) {
                return std::nullopt;
            }
            operation.string_argument = lower_hir_string_expression(
                actual.operand);
            if (!operation.string_argument) {
                return std::nullopt;
            }
            continue;
        }
        auto argument = lower_hir_expression(actual.operand, 64U);
        if (!argument) {
            return std::nullopt;
        }
        if (register_width(*argument) != 64U) {
            argument = resize_register(*argument, 64U, true);
        }
        operation.arguments.push_back(*argument);
    }
    const auto destination = *operation.string_destination;
    process_.operations.emplace_back(std::move(operation));
    return destination;
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_reflection_image(
    const semantic::ExpressionId value_id, const bool image_quotes)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(value_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->type.kind
            != semantic::vhdl::TypeIdentity::Kind::served) {
        return std::nullopt;
    }
    using Member = support::VhdlReflectionMember;
    const auto base = support::vhdl_reflection_base_type(
        expression->vhdl->type.served);
    if (base == Member::none
        || support::vhdl_reflection_declaration(base).type_class
            != support::VhdlReflectionClass::enumeration) {
        return std::nullopt;
    }
    // The type's literals in position order (5.2.2.1): the literal rows of
    // the package, which follow its declarations of types, are those of
    // its one enumeration type, TYPE_CLASS.
    semantic::vhdl::TypeDefinition definition;
    definition.form = semantic::vhdl::TypeForm::enumeration;
    definition.name = std::string {
        support::vhdl_reflection_declaration(base).designator };
    for (auto member = static_cast<std::size_t>(Member::class_enumeration);
         member <= static_cast<std::size_t>(Member::last); ++member) {
        const auto& row = support::vhdl_reflection_declaration(
            static_cast<Member>(member));
        if (row.kind != support::VhdlReflectionKind::literal
            || row.related != base) {
            continue;
        }
        semantic::vhdl::EnumerationLiteral literal;
        literal.spelling = std::string { row.designator };
        literal.ordinal = row.position;
        definition.enumeration_literals.push_back(std::move(literal));
    }
    const auto width = hir_expression_width(value_id, hir_process_scope_);
    if (definition.enumeration_literals.empty() || !width || *width == 0U
        || *width > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    const auto value = lower_hir_expression(value_id, *width);
    if (!value) {
        return std::nullopt;
    }
    return lower_hir_vhdl_scalar_image(*value, *width, &definition, false,
        support::StandardDeclaration::none, false,
        runtime::simir::OutputFormat::binary,
        image_quotes, hir_source_span(expression->vhdl->source));
}

std::optional<std::vector<std::pair<std::string, std::int64_t>>>
Lowerer::hir_vhdl_physical_unit_scales(
    const semantic::vhdl::TypeDefinition& type) const
{
    // Each secondary unit is a multiple of an earlier unit (IEEE 1076-2008
    // 5.2.4.1); scales count primary units.
    std::vector<std::pair<std::string, std::int64_t>> result;
    std::unordered_map<std::string, std::int64_t> scales;
    for (const auto& unit : type.physical_units) {
        std::optional<std::int64_t> scale = unit.scale_factor;
        if (!scale && !unit.scale) {
            scale = 1;
        }
        if (!scale && unit.scale) {
            const auto scale_expression
                = specialized_hir_unit_->find_expression(*unit.scale);
            if (scale_expression && scale_expression->vhdl != nullptr
                && scale_expression->vhdl->marker
                    == support::ExpressionMarker::vhdl_physical
                && scale_expression->vhdl->operands.size() == 1U) {
                const auto referenced
                    = scale_expression->vhdl->marker_argument;
                const auto prior = scales.find(referenced);
                const auto multiplier
                    = specialized_hir_unit_->evaluate_integral_expression(
                        scale_expression->vhdl->operands.front());
                if (prior != scales.end() && multiplier && *multiplier >= 0
                    && (*multiplier == 0
                        || prior->second
                            <= std::numeric_limits<std::int64_t>::max()
                                / *multiplier)) {
                    scale = prior->second * *multiplier;
                }
            }
        }
        if (!scale || *scale <= 0) {
            return std::nullopt;
        }
        scales.insert_or_assign(unit.name, *scale);
        result.emplace_back(unit.name, *scale);
    }
    return result;
}

} // namespace fsim::elaboration
