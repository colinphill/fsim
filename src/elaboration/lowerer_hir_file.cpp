// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"
#include "hir_output_conversion.hpp"


#include "fsim/frontend/input_format.hpp"
#include "fsim/frontend/output_format.hpp"
#include "fsim/runtime/file_scanning.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"
#include "fsim/support/stack_growth.hpp"
#include <cstdio>

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>

namespace fsim::elaboration {
namespace {

    using runtime::simir::VhdlTextioRead;

// The file I/O functions and plusarg queries (IEEE 1800-2023 21.3, 21.6).
[[nodiscard]] bool hir_file_call(const support::SystemTf routine) noexcept
{
    using Routine = support::SystemTf;
    switch (routine) {
    case Routine::fopen:
    case Routine::fgets:
    case Routine::fgetc:
    case Routine::ungetc:
    case Routine::feof:
    case Routine::ferror:
    case Routine::fscanf:
    case Routine::sscanf:
    case Routine::fread:
    case Routine::fseek:
    case Routine::ftell:
    case Routine::rewind:
    case Routine::test_plusargs:
    case Routine::value_plusargs:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] bool hir_sscanf_unknown_integral_format(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& call)
{
    // A variable with an X/Z initializer is not a language constant
    // expression. Do not fold it here and skip its run-time evaluation.
    if (call.system_tf != support::SystemTf::sscanf || call.operands.size() < 2U
        || !hir_systemverilog_constant_expression(
            specialization, call.operands[1])) {
        return false;
    }
    const auto bits = specialization.evaluate_systemverilog_bits_expression(
        call.operands[1]);
    return bits && bits->find_first_of("xXzZ") != std::string::npos;
}

[[nodiscard]] bool hir_sscanf_unknown_format_simple_source(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& call)
{
    if (call.system_tf != support::SystemTf::sscanf || call.operands.size() < 2U) {
        return false;
    }
    const auto source = specialization.find_expression(call.operands[0]);
    return source && source->systemverilog != nullptr
        && (source->systemverilog->kind
                == semantic::sv::ExpressionKind::name
            || source->systemverilog->kind
                == semantic::sv::ExpressionKind::string_literal);
}

[[nodiscard]] bool text_input_format(
    const frontend::InputScanFormat format) noexcept
{
    return format == frontend::InputScanFormat::String
        || format == frontend::InputScanFormat::Character
        || format == frontend::InputScanFormat::Hierarchy;
}

[[nodiscard]] bool output_conversion_consumes_value(
    const frontend::OutputFormat format) noexcept
{
    return format != frontend::OutputFormat::Hierarchy
        && format != frontend::OutputFormat::Library
        && format != frontend::OutputFormat::Time;
}

[[nodiscard]] std::string_view vhdl_simple_name(
    std::string_view name) noexcept
{
    const auto separator = name.find_last_of('.');
    if (separator != std::string_view::npos) {
        name.remove_prefix(separator + 1U);
    }
    return name;
}

// The file procedures this lowering handles.
enum class FileProcedure : std::uint8_t {
    none,
    file_open,
    file_close,
    file_rewind,
    file_seek,
    file_truncate,
    flush,
    read,
    write,
    readline,
    writeline,
    tee,
    hread,
    hwrite,
    oread,
    owrite,
    sread
};

// The file procedure an implicitly declared operation of a procedure call is
// (IEEE 1076-2019 5.5.2); none for any other operation.
[[nodiscard]] FileProcedure file_predefined_procedure(
    const semantic::vhdl::PredefinedOperation operation) noexcept
{
    using Operation = semantic::vhdl::PredefinedOperation;
    switch (operation) {
    case Operation::file_open:
    case Operation::file_open_status: return FileProcedure::file_open;
    case Operation::file_close: return FileProcedure::file_close;
    case Operation::read: return FileProcedure::read;
    case Operation::write: return FileProcedure::write;
    case Operation::flush: return FileProcedure::flush;
    case Operation::file_rewind: return FileProcedure::file_rewind;
    case Operation::file_seek: return FileProcedure::file_seek;
    case Operation::file_truncate: return FileProcedure::file_truncate;
    default: return FileProcedure::none;
    }
}

// The native entry `declaration` denotes when it is a declaration of
// STD.TEXTIO, IEEE.STD_LOGIC_1164 or the Synopsys IEEE.STD_LOGIC_TEXTIO (the
// VHDL-2008 STD_LOGIC_TEXTIO declares aliases of the 1164 procedures), or a
// subprogram alias of one (the TEXTIO aliases BREAD, SWRITE, HEX_READ, ...);
// null for any other.
[[nodiscard]] const semantic::VhdlNativeIntrinsic*
file_native_declaration(const semantic::SpecializedHirUnit& unit,
    const semantic::DeclarationId declaration_id,
    const unsigned depth = 0U)
{
    const auto declaration = unit.find_declaration(declaration_id);
    if (!declaration || declaration->vhdl == nullptr) {
        return nullptr;
    }
    if (const auto* entry = semantic::vhdl_native_of(*declaration->vhdl)) {
        return entry->package_id == semantic::VhdlNativePackage::std_textio
                || entry->package_id
                    == semantic::VhdlNativePackage::ieee_std_logic_1164
                || entry->package_id
                    == semantic::VhdlNativePackage::ieee_std_logic_textio
            ? entry
            : nullptr;
    }
    if (depth >= 4U || !declaration->vhdl->alias_target) {
        return nullptr;
    }
    const auto& target = *declaration->vhdl->alias_target;
    if (target.selected) {
        if (const auto* entry
            = file_native_declaration(unit, *target.selected, depth + 1U)) {
            return entry;
        }
    }
    for (const auto overload : target.overloads) {
        if (const auto* entry
            = file_native_declaration(unit, overload, depth + 1U)) {
            return entry;
        }
    }
    return nullptr;
}

// Whether `type` is STD.TEXTIO.TEXT, or a subtype of it.
[[nodiscard]] bool is_textio_text_type(
    const semantic::SpecializedHirUnit& unit, const semantic::TypeId type)
{
    const auto* entry = semantic::vhdl_native_type_of(unit, type);
    return entry != nullptr
        && entry->package_id == semantic::VhdlNativePackage::std_textio
        && entry->name == semantic::VhdlNativeName::text;
}

// The TextIO procedure a native entry stands for: READ, WRITE, READLINE,
// WRITELINE, TEE, HREAD, HWRITE, OREAD, OWRITE, SREAD (IEEE 1076-2019
// 16.4, 16.7); empty for any other entry.
[[nodiscard]] FileProcedure file_native_procedure(
    const semantic::VhdlNativeIntrinsic* entry) noexcept
{
    if (entry == nullptr
        || entry->kind != semantic::VhdlNativeKind::procedure) {
        return FileProcedure::none;
    }
    switch (entry->name) {
    case semantic::VhdlNativeName::read:
        return FileProcedure::read;
    case semantic::VhdlNativeName::write:
        return FileProcedure::write;
    case semantic::VhdlNativeName::readline:
        return FileProcedure::readline;
    case semantic::VhdlNativeName::writeline:
        return FileProcedure::writeline;
    case semantic::VhdlNativeName::tee:
        return FileProcedure::tee;
    case semantic::VhdlNativeName::hread:
        return FileProcedure::hread;
    case semantic::VhdlNativeName::hwrite:
        return FileProcedure::hwrite;
    case semantic::VhdlNativeName::oread:
        return FileProcedure::oread;
    case semantic::VhdlNativeName::owrite:
        return FileProcedure::owrite;
    case semantic::VhdlNativeName::sread:
        return FileProcedure::sread;
    default:
        return FileProcedure::none;
    }
}

// The VHDL-2019 file functions other than ENDFILE (IEEE 1076-2019 5.5.2);
// FILE_OPEN is also an impure function.
[[nodiscard]] std::optional<FilePositionKind> vhdl_file_function_kind(
    const std::string_view simple) noexcept
{
    return simple == "file_state" ? std::optional { FilePositionKind::state }
        : simple == "file_mode"   ? std::optional { FilePositionKind::mode }
        : simple == "file_position"
        ? std::optional { FilePositionKind::position }
        : simple == "file_size" ? std::optional { FilePositionKind::size }
        : simple == "file_canseek"
        ? std::optional { FilePositionKind::canseek }
        : std::nullopt;
}

// The predefined file function an expression applies (IEEE 1076-2019 5.5.2):
// ENDFILE, the impure FILE_OPEN function, or one of the VHDL-2019 state and
// position functions. Analysis stores the operation on the expression
// (Expression::predefined_operation, gate BD2 E1).
struct VhdlFileFunction {
    bool endfile { };
    bool file_open { };
    std::optional<FilePositionKind> position;
};

[[nodiscard]] VhdlFileFunction vhdl_file_function(
    const semantic::vhdl::Expression& expression,
    const std::string_view simple) noexcept
{
    using Operation = semantic::vhdl::PredefinedOperation;
    switch (expression.predefined_operation) {
    case Operation::endfile:
        return { true, false, std::nullopt };
    case Operation::file_open:
        return { false, true, std::nullopt };
    case Operation::file_state:
        return { false, false, FilePositionKind::state };
    case Operation::file_mode:
        return { false, false, FilePositionKind::mode };
    case Operation::file_position:
        return { false, false, FilePositionKind::position };
    case Operation::file_size:
        return { false, false, FilePositionKind::size };
    case Operation::file_canseek:
        return { false, false, FilePositionKind::canseek };
    default:
        break;
    }
    // Another stored operation, or a declared function, is no file
    // operation. A call the typing did not decide (generic file types,
    // BD2 E4) and a unit analysis did not type (BD2 E6) read the spelling.
    if (expression.predefined_operation != Operation::none
        || expression.resolved_declaration) {
        return { };
    }
    return { simple == "endfile", simple == "file_open",
        vhdl_file_function_kind(simple) };
}

// The mode string a FILE_OPEN_KIND literal opens with (IEEE 1076-2019
// 5.5.2, 16.3).
// The mode of the fopen-style open for a static FILE_OPEN_KIND value (IEEE
// 1076-2019 6.4.2.5): its position, READ_MODE, WRITE_MODE, APPEND_MODE and
// READ_WRITE_MODE being 0 to 3, however the expression spells it.
[[nodiscard]] std::string_view vhdl_file_open_mode(
    const std::optional<std::int64_t> position) noexcept
{
    return !position            ? std::string_view { }
        : *position == 0        ? std::string_view { "r" }
        : *position == 1        ? std::string_view { "w" }
        : *position == 2        ? std::string_view { "a" }
        : *position == 3        ? std::string_view { "r+" }
                                : std::string_view { };
}

// The STD.STANDARD base type of a VHDL value (IEEE 1076-2008 16.3): the one
// compile-time typing stored on it (12.5), else `subtype_row`, the STANDARD
// row its subtype's type mark denotes (Lowerer::hir_vhdl_standard_type,
// 12.3); none for a type of the design or another package. Never read from
// a spelling.
support::StandardDeclaration vhdl_value_standard_type(
    const semantic::vhdl::Expression* expression,
    const support::StandardDeclaration subtype_row)
{
    if (expression != nullptr
        && expression->type.kind
            == semantic::vhdl::TypeIdentity::Kind::standard) {
        return semantic::vhdl::standard_base_type(expression->type.standard);
    }
    return subtype_row;
}

} // namespace

Lowerer::HirSystemVerilogScanValueKind
Lowerer::hir_systemverilog_scan_value_kind(
    const semantic::ExpressionId expression_id) const
{
    using Kind = HirSystemVerilogScanValueKind;
    using TypeForm = semantic::sv::TypeForm;
    if (specialized_hir_unit_ == nullptr) {
        return Kind::unsupported;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->systemverilog == nullptr) {
        return Kind::unsupported;
    }
    const auto& source = *expression->systemverilog;
    if (hir_expression_is_string(expression_id, source.scope)) {
        return Kind::string;
    }
    if (source.kind != semantic::sv::ExpressionKind::name) {
        return Kind::unsupported;
    }
    const auto declared = hir_systemverilog_value_type(expression_id);
    if (!declared) {
        return Kind::unsupported;
    }
    const auto invalid_shape = [](const semantic::sv::TypeReference& type) {
        return type.container_form.has_value()
            || !type.unpacked_dimensions.empty()
            || !type.container_element_types.empty()
            || !type.class_identity.empty()
            || type.virtual_interface
            || !type.interface_type.empty()
            || !type.interface_modport.empty();
    };
    if (invalid_shape(*declared)) {
        return Kind::unsupported;
    }
    const auto scalar_kind = hir_systemverilog_scalar_kind(expression_id);
    if (scalar_kind == frontend::SystemVerilogScalarKind::Chandle) {
        return Kind::unsupported;
    }
    if (frontend::is_real_scalar_kind(scalar_kind)) {
        const auto width = hir_expression_width(expression_id, source.scope);
        return width && *width != 0U ? Kind::real : Kind::unsupported;
    }

    const auto resolver = hir_resolver();
    auto resolved = resolver.effective_systemverilog_type(
        *declared, source.scope).value_or(*declared);
    std::unordered_set<std::uint32_t> visited;
    std::optional<TypeForm> form;
    while (true) {
        if (invalid_shape(resolved)) {
            return Kind::unsupported;
        }
        if (!resolved.target.target.valid()) {
            form = resolved.value_form;
            break;
        }
        if (!visited.insert(resolved.target.target.value()).second) {
            return Kind::unsupported;
        }
        const auto definition = specialized_hir_unit_->find_type(
            resolved.target.target);
        if (!definition || definition->systemverilog == nullptr) {
            form = resolved.value_form;
            break;
        }
        const auto& definition_form = definition->systemverilog->form;
        const auto& type_definition = *definition->systemverilog;
        // The HIR form of a scalar typedef records its value category rather
        // than an alias marker. Follow that base unless it carries an
        // aggregate or enumeration payload of its own.
        const bool transparent_integral_alias
            = definition_form == TypeForm::packed_integral
            && type_definition.members.empty()
            && type_definition.enumeration_literals.empty()
            && !type_definition.container;
        if (definition_form != TypeForm::alias
            && !transparent_integral_alias) {
            form = definition_form;
            break;
        }
        const auto& base = type_definition.base;
        resolved = resolver.effective_systemverilog_type(
            base, source.scope).value_or(base);
    }
    if (!form) {
        return Kind::unsupported;
    }
    if (*form == TypeForm::string) {
        return Kind::string;
    }
    const auto width = hir_expression_width(expression_id, source.scope);
    if (!width || *width == 0U) {
        return Kind::unsupported;
    }
    const bool packed_integral = *form == TypeForm::packed_integral
        || *form == TypeForm::enumeration
        || *form == TypeForm::packed_structure
        || *form == TypeForm::packed_union;
    if (!packed_integral) {
        return Kind::unsupported;
    }
    // A width/domain alone is not proof of an integral type: event and
    // handles can have scalar storage too. Once aliases are followed, a
    // plain packed-integral form must name a standard integral type.
    if (*form == TypeForm::packed_integral
        && !support::systemverilog_integral(resolved.builtin)) {
        return Kind::unsupported;
    }
    const auto domain = hir_expression_domain(expression_id, source.scope);
    if (!domain
        || (*domain != frontend::ValueDomain::Bit2
            && *domain != frontend::ValueDomain::Logic4
            && *domain != frontend::ValueDomain::Integer)) {
        return Kind::unsupported;
    }
    return Kind::packed_integral;
}

bool Lowerer::set_hir_string_scan_target(
    InputScanTarget& target, const HirStringBinding& binding) const
{
    if (binding.kind == HirStringBindingKind::local && binding.local) {
        target = { InputScanTargetKind::string_register, *binding.local, 1U,
            false };
        return true;
    }
    if (binding.object
        && !read_only_string_objects_.contains(*binding.object)) {
        target = { InputScanTargetKind::string_object, *binding.object, 1U,
            false };
        return true;
    }
    return false;
}

bool Lowerer::set_hir_packed_scan_target(
    InputScanTarget& target, const HirRuntimeBinding& binding) const
{
    if (binding.kind == HirRuntimeBindingKind::local && binding.local) {
        target.kind = InputScanTargetKind::packed_register;
        target.id = *binding.local;
        return true;
    }
    if (binding.signal && !hir_read_only_signal(*binding.signal)) {
        target.kind = InputScanTargetKind::packed_signal;
        target.id = *hir_identity_signal(binding.signal, "file target");
        return true;
    }
    return false;
}

bool Lowerer::is_hir_systemverilog_file_call(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    return expression && expression->systemverilog != nullptr
        && expression->systemverilog->kind
            == semantic::sv::ExpressionKind::call
        && hir_file_call(expression->systemverilog->system_tf);
}

bool Lowerer::is_hir_vhdl_file_call(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    const auto name = expression && expression->vhdl != nullptr
            && expression->vhdl->referenced_name
        ? expression->vhdl->referenced_name->text()
        : expression && expression->vhdl != nullptr
        ? std::string_view { expression->vhdl->text }
        : std::string_view { };
    if (!expression || expression->vhdl == nullptr
        || (expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::call
            && expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::index)) {
        return false;
    }
    // ENDLINE (VHDL-1987 STD.TEXTIO) is a native declaration; every other
    // declared callee is an ordinary or native function, not a predefined
    // file operation (IEEE 1076-2019 5.5.2).
    if (const auto* native = hir_vhdl_native_callee(expression_id)) {
        return native->package_id == semantic::VhdlNativePackage::std_textio
            && native->kind == semantic::VhdlNativeKind::function
            && native->name == semantic::VhdlNativeName::endline;
    }
    const auto function = vhdl_file_function(*expression->vhdl,
        vhdl_simple_name(name));
    if (function.endfile) {
        return true;
    }
    if ((function.position || function.file_open)
        && !expression->vhdl->operands.empty()) {
        const auto file = hir_referenced_declaration(
            expression->vhdl->operands.front());
        const auto declaration = file
            ? specialized_hir_unit_->find_declaration(*file)
            : std::nullopt;
        return declaration && declaration->vhdl != nullptr
            && (declaration->vhdl->form
                    == semantic::vhdl::DeclarationForm::file
                || declaration->vhdl->object_class
                    == semantic::vhdl::ObjectClass::file);
    }
    if (expression->vhdl->referenced_name
        || expression->vhdl->operands.size() != 1U) {
        return false;
    }
    const auto file = hir_referenced_declaration(
        expression->vhdl->operands.front());
    const auto declaration = file
        ? specialized_hir_unit_->find_declaration(*file)
        : std::nullopt;
    return declaration && declaration->vhdl != nullptr
        && (declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::file
            || declaration->vhdl->object_class
                == semantic::vhdl::ObjectClass::file);
}

std::pair<std::size_t, frontend::ValueDomain>
Lowerer::hir_vhdl_file_call_type(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    const auto name = expression && expression->vhdl != nullptr
            && expression->vhdl->referenced_name
        ? expression->vhdl->referenced_name->text()
        : expression && expression->vhdl != nullptr
        ? std::string_view { expression->vhdl->text }
        : std::string_view { };
    const auto function = expression && expression->vhdl != nullptr
        ? vhdl_file_function(*expression->vhdl, vhdl_simple_name(name))
        : VhdlFileFunction { };
    const auto kind = function.position;
    if (hir_vhdl_native_callee(expression_id) != nullptr) {
        // ENDLINE: BOOLEAN.
        return { 1U, frontend::ValueDomain::Boolean };
    }
    if (function.file_open || kind == FilePositionKind::state
        || kind == FilePositionKind::mode) {
        return { 2U, frontend::ValueDomain::Bit2 };
    }
    if (kind == FilePositionKind::position
        || kind == FilePositionKind::size) {
        return { 32U, frontend::ValueDomain::Integer };
    }
    return { 1U, frontend::ValueDomain::Boolean };
}

std::optional<std::uint64_t>
Lowerer::hir_vhdl_standard_enumeration_literal(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind
            != semantic::vhdl::ExpressionKind::name) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto name = vhdl_simple_name(source.text);
    // Typing decided the literal's STANDARD type (12.5, 16.3): its position
    // among that type's literals. Typing decides alone (gate BE H6
    // close-out, F-BE-STDNAME); the spelled route below only verifies it.
    std::optional<std::uint64_t> keyed;
    if (source.interpretation
            == semantic::vhdl::Interpretation::enumeration_literal
        && source.type.kind == semantic::vhdl::TypeIdentity::Kind::standard) {
        if (const auto* enumeration
            = support::vhdl_standard_enumeration_of(source.type.standard)) {
            if (const auto position
                = support::vhdl_standard_enumeration_position(
                    *enumeration, name)) {
                keyed = static_cast<std::uint64_t>(*position);
            }
        }
    }
    if (!semantic::lookup_verify_enabled()) {
        return keyed;
    }
    // The old spelled route (verify only): the STD.STANDARD literal by its
    // name and the owner type's spelling.
    const auto by_spelling = [&]() -> std::optional<std::uint64_t> {
        const auto predefined_type = name == "open_ok"
                || name == "status_error" || name == "name_error"
                || name == "mode_error"
            ? std::string_view { "file_open_status" }
            : name == "read_mode" || name == "write_mode"
                    || name == "append_mode" || name == "read_write_mode"
            ? std::string_view { "file_open_kind" }
            : name == "file_origin_begin" || name == "file_origin_current"
                    || name == "file_origin_end"
            ? std::string_view { "file_origin_kind" }
            : name == "state_open" || name == "state_closed"
            ? std::string_view { "file_open_state" }
            : name == "note" || name == "warning" || name == "error"
                    || name == "failure"
            ? std::string_view { "severity_level" }
            : std::string_view { };
        if (source.referenced_name && source.referenced_name->selected) {
            if (predefined_type.empty()) {
                return std::nullopt;
            }
            const auto selected = *source.referenced_name->selected;
            std::optional<std::uint64_t> selected_ordinal;
            bool conflicting_owner { };
            for (const auto& member :
                specialized_hir_unit_->vhdl_enumeration_literals_declared_by(
                    selected)) {
                const auto& type = *member.type;
                const auto* literal = &type.enumeration_literals[member.position];
                const auto declaration
                    = specialized_hir_unit_->find_declaration(
                        type.declaration);
                const auto owner = declaration
                        && declaration->vhdl != nullptr
                    ? vhdl_simple_name(declaration->vhdl->name)
                    : std::string_view { };
                if (owner != predefined_type) {
                    conflicting_owner = true;
                    continue;
                }
                if (selected_ordinal
                    && *selected_ordinal != literal->ordinal) {
                    conflicting_owner = true;
                    continue;
                }
                selected_ordinal = literal->ordinal;
            }
            if (conflicting_owner || !selected_ordinal) {
                return std::nullopt;
            }
            return selected_ordinal;
        } else if (source.referenced_name
            && !source.referenced_name->overloads.empty()) {
            return std::nullopt;
        }
        // A selected name that is not a package prefix of STD.STANDARD selects
        // an element of a record object, not one of its literals (IEEE
        // 1076-2008 8.3).
        if (const auto dot = std::string_view { source.text }.rfind('.');
            dot != std::string_view::npos) {
            auto prefix = std::string { std::string_view { source.text }
                                            .substr(0U, dot) };
            std::ranges::transform(prefix, prefix.begin(), [](const char c) {
                return static_cast<char>(
                    std::tolower(static_cast<unsigned char>(c)));
            });
            const auto package = std::string_view { prefix }.substr(
                prefix.rfind('.') == std::string::npos ? 0U
                                                       : prefix.rfind('.') + 1U);
            if (package != "standard") {
                return std::nullopt;
            }
        }
        // These predefined enumeration literals are represented without an
        // owning declaration when their standard-package profile is implicit.
        // Keep their language-defined ordinals available to all HIR lowering,
        // including severity_level variables used by report/assert statements.
        if (name == "open_ok" || name == "read_mode" || name == "note"
            || name == "file_origin_begin"
            || name == "state_open") {
            return 0U;
        }
        if (name == "status_error" || name == "write_mode"
            || name == "warning"
            || name == "file_origin_current" || name == "state_closed") {
            return 1U;
        }
        if (name == "name_error" || name == "append_mode"
            || name == "error" || name == "file_origin_end") {
            return 2U;
        }
        if (name == "mode_error" || name == "failure"
            || name == "read_write_mode") {
            return 3U;
        }
        return std::nullopt;
    };
    // The spelled route never knew 2019 RANGE_DIRECTION: it verifies only
    // the literals it answers.
    if (const auto old = by_spelling(); old && old != keyed) {
        std::fprintf(stderr,
            "hir_vhdl_standard_enumeration_literal: '%s': keyed %lld, "
            "spelled %lld\n",
            source.text.c_str(),
            keyed ? static_cast<long long>(*keyed) : -1LL,
            old ? static_cast<long long>(*old) : -1LL);
        semantic::lookup_mismatch("hir_vhdl_standard_enumeration_literal");
    }
    return keyed;
}

std::optional<std::uint64_t> Lowerer::hir_vhdl_reflection_class_literal(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    // The TYPE_CLASS literal (2019 16.12, 5.2.2.1) the name denotes as name
    // analysis stored it (Name::served_member, entity served): its position
    // is the literal row's (gate BD2 K3: never the designator's spelling).
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::name
        || !expression->vhdl->referenced_name
        || expression->vhdl->referenced_name->entity
            != semantic::vhdl::NameEntity::served
        || expression->vhdl->referenced_name->served_member
            == support::VhdlReflectionMember::none) {
        return std::nullopt;
    }
    const auto& row = support::vhdl_reflection_declaration(
        expression->vhdl->referenced_name->served_member);
    if (row.kind != support::VhdlReflectionKind::literal) {
        return std::nullopt;
    }
    return std::uint64_t { row.position };
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_file_open_mode(
    const std::optional<semantic::ExpressionId> kind)
{
    // FILE_OPEN_KIND positions 0 to 3: READ_MODE, WRITE_MODE, APPEND_MODE,
    // READ_WRITE_MODE (IEEE 1076-2019 16.3).
    constexpr std::int64_t last_position { 3 };
    const auto mode = allocate_string_register();
    const auto position = kind ? hir_constant_integer(*kind)
                               : std::optional<std::int64_t> { 0 };
    if (position) {
        const auto text = vhdl_file_open_mode(position);
        if (text.empty()) {
            return std::nullopt;
        }
        process_.operations.emplace_back(
            LoadStringConstant { mode, std::string { text } });
        return mode;
    }
    // The kind is known when the call executes (a formal, 9.4.3): its value
    // is one of the four positions (5.2.2.1), each selecting its mode.
    const auto width = hir_expression_width(*kind, hir_process_scope_);
    const auto value = width ? lower_hir_expression(*kind, *width)
                             : std::nullopt;
    if (!value) {
        return std::nullopt;
    }
    process_.operations.emplace_back(LoadStringConstant {
        mode, std::string { vhdl_file_open_mode(0) } });
    for (std::int64_t candidate { 1 }; candidate <= last_position;
         ++candidate) {
        const auto matches
            = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary { BinaryOperator::equal,
            matches, *value,
            load_constant(unsigned_value(static_cast<std::uint64_t>(candidate),
                              register_width(*value)),
                frontend::ValueDomain::Bit2) });
        const auto branch
            = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch { });
        process_.operations.emplace_back(LoadStringConstant {
            mode, std::string { vhdl_file_open_mode(candidate) } });
        process_.operations[branch] = Branch { matches, branch + 1U,
            static_cast<InstructionIndex>(process_.operations.size()),
            UnknownBranchPolicy::when_false };
    }
    return mode;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_file_call(
    const semantic::ExpressionId expression_id)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    const auto name = expression && expression->vhdl != nullptr
            && expression->vhdl->referenced_name
        ? expression->vhdl->referenced_name->text()
        : expression && expression->vhdl != nullptr
        ? std::string_view { expression->vhdl->text }
        : std::string_view { };
    if (expression && expression->vhdl != nullptr
        && hir_vhdl_native_callee(expression_id) != nullptr) {
        // ENDLINE (L) is TRUE when L holds no more characters, that is when
        // the designated string is empty (IEEE 1076-1987 14.3); a null LINE
        // is the empty string.
        const auto span = hir_source_span(expression->vhdl->source);
        if (expression->vhdl->operands.size() != 1U) {
            report("FSIM-ELAB-VHTEXTIO-001",
                "ENDLINE requires exactly one line object", span);
            return std::nullopt;
        }
        const auto line_declaration
            = hir_target_declaration(expression->vhdl->operands.front());
        const auto line = line_declaration
            ? hir_string_binding(
                  *line_declaration, hir_process_scope_, false)
            : std::nullopt;
        if (!line || !line->local) {
            report("FSIM-ELAB-VHTEXTIO-001",
                "ENDLINE requires a line object", span);
            return std::nullopt;
        }
        const auto length = allocate_register(
            32U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(StringLength { length, *line->local });
        const auto zero = allocate_register(
            32U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(
            LoadConstant { zero, unsigned_value(0U, 32U) });
        const auto empty = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(
            Binary { BinaryOperator::equal, empty, length, zero });
        return empty;
    }
    const auto function = expression && expression->vhdl != nullptr
        ? vhdl_file_function(*expression->vhdl, vhdl_simple_name(name))
        : VhdlFileFunction { };
    if (expression && expression->vhdl != nullptr
        && !expression->vhdl->operands.empty()
        && (function.position || function.file_open)) {
        const auto simple = vhdl_simple_name(name);
        const auto& operands = expression->vhdl->operands;
        const auto span = hir_source_span(expression->vhdl->source);
        const auto file = hir_referenced_declaration(operands.front());
        const auto binding = file
            ? hir_runtime_binding(*file, hir_process_scope_, true)
            : std::nullopt;
        if (!binding || binding->kind != HirRuntimeBindingKind::local
            || !binding->local) {
            report("FSIM-ELAB-VHFILE-005",
                "VHDL file operation requires a whole file object", span);
            return std::nullopt;
        }
        if (function.file_open) {
            // The impure function form returns the FILE_OPEN_STATUS.
            if (operands.size() < 2U || operands.size() > 3U
                || !hir_expression_is_string(
                    operands[1], hir_process_scope_)) {
                report("FSIM-ELAB-VHFILE-007",
                    "file_open requires a file object, string logical "
                    "name, and optional file_open_kind",
                    span);
                return std::nullopt;
            }
            const auto path = lower_hir_string_expression(operands[1]);
            if (!path) {
                return std::nullopt;
            }
            const auto mode = lower_hir_vhdl_file_open_mode(
                operands.size() > 2U
                    ? std::optional { operands[2] }
                    : std::nullopt);
            if (!mode) {
                report("FSIM-ELAB-VHFILE-007",
                    "file_open requires a file object, string logical "
                    "name, and optional file_open_kind",
                    span);
                return std::nullopt;
            }
            const auto status = allocate_register(
                2U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(FileOpen {
                *binding->local, *path, *mode, status, true });
            return status;
        }
        const auto kind = *function.position;
        if (operands.size()
            > (kind == FilePositionKind::position ? 2U : 1U)) {
            report("FSIM-ELAB-VHFILE-009",
                std::string { simple }
                    + " takes one file object"
                    + (kind == FilePositionKind::position
                            ? " and an optional FILE_ORIGIN_KIND"
                            : ""),
                span);
            return std::nullopt;
        }
        const auto result = lower_hir_vhdl_file_position(kind,
            *binding->local, operands.front(), std::nullopt,
            operands.size() > 1U ? std::optional { operands[1] }
                                 : std::nullopt);
        if (!result) {
            return std::nullopt;
        }
        // FILE_OPEN_STATE and FILE_OPEN_KIND are enumerations and
        // FILE_CANSEEK a BOOLEAN; FILE_POSITION and FILE_SIZE INTEGER.
        const auto narrow = kind == FilePositionKind::canseek ? 1U
            : kind == FilePositionKind::state
                || kind == FilePositionKind::mode
            ? 2U
            : 0U;
        if (narrow == 0U) {
            return result;
        }
        const auto destination = allocate_register(narrow,
            narrow == 1U ? frontend::ValueDomain::Boolean
                         : frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(
            Extract { destination, *result, 0U, narrow });
        return destination;
    }
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    const auto file = hir_referenced_declaration(
        expression->vhdl->operands.front());
    const auto declaration = file && specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(*file)
        : std::nullopt;
    const auto unnamed_file_call
        = !expression->vhdl->referenced_name
        && declaration && declaration->vhdl != nullptr
        && (declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::file
            || declaration->vhdl->object_class
                == semantic::vhdl::ObjectClass::file);
    if (!function.endfile && !unnamed_file_call) {
        return std::nullopt;
    }
    const auto binding = file
        ? hir_runtime_binding(*file, hir_process_scope_, true)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || (declaration->vhdl->form
                != semantic::vhdl::DeclarationForm::file
            && declaration->vhdl->object_class
                != semantic::vhdl::ObjectClass::file)
        || !binding || binding->kind != HirRuntimeBindingKind::local
        || !binding->local) {
        report("FSIM-ELAB-VHFILE-009",
            "endfile requires exactly one whole VHDL file object",
            hir_source_span(expression->vhdl->source));
        return std::nullopt;
    }
    const auto destination = allocate_register(
        1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(FileEndOfFile {
        destination, *binding->local, true });
    return destination;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_file_position(
    const FilePositionKind kind,
    const RegisterId file,
    const semantic::ExpressionId file_expression,
    const std::optional<semantic::ExpressionId> amount,
    const std::optional<semantic::ExpressionId> origin)
{
    // The unit is the file's element, or the element of an unconstrained
    // array element type (5.5.2). TEXT and other files of unconstrained
    // arrays count characters; other typed files hold one element per line.
    bool lines { };
    const auto declaration_id = hir_target_declaration(file_expression);
    const auto declaration = declaration_id
        ? specialized_hir_unit_->find_declaration(*declaration_id)
        : std::nullopt;
    const auto subtype = declaration && declaration->vhdl != nullptr
            && declaration->vhdl->subtype
        ? hir_effective_vhdl_subtype(*declaration->vhdl->subtype)
        : std::nullopt;
    const auto type = subtype && subtype->type_mark.target.valid()
        ? specialized_hir_unit_->find_type(subtype->type_mark.target)
        : std::nullopt;
    if (type && type->vhdl != nullptr
        && type->vhdl->form == semantic::vhdl::TypeForm::file
        && type->vhdl->element_subtype
        && !is_textio_text_type(*specialized_hir_unit_,
            subtype->type_mark.target)) {
        const auto element
            = hir_effective_vhdl_subtype(*type->vhdl->element_subtype);
        lines = element
            && element->domain != semantic::vhdl::ValueDomain::string
            && !element->unconstrained;
    }
    const auto integer = [&](const std::optional<semantic::ExpressionId>
                                 expression) -> std::optional<RegisterId> {
        if (!expression) {
            return load_constant(unsigned_value(0U, 32U),
                frontend::ValueDomain::Integer);
        }
        const auto value = lower_hir_expression(*expression, 32U);
        if (!value) {
            return std::nullopt;
        }
        return resize_register(*value, 32U, false);
    };
    const auto offset = integer(amount);
    const auto start = integer(origin);
    if (!offset || !start) {
        return std::nullopt;
    }
    const auto destination = allocate_register(
        32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(FilePosition {
        destination, file, *offset, *start, kind, lines });
    return destination;
}

bool Lowerer::is_hir_vhdl_file_statement(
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
    // A declared callee is a file operation only when it is a native
    // STD.TEXTIO, IEEE.STD_LOGIC_1164 or IEEE.STD_LOGIC_TEXTIO procedure;
    // every other declared procedure is ordinary VHDL, whatever its name.
    if (statement->vhdl->resolved_procedure) {
        return file_native_procedure(file_native_declaration(
                   *specialized_hir_unit_,
                   *statement->vhdl->resolved_procedure))
            != FileProcedure::none;
    }
    // A call of an analyzed unit names the implicit operation it applies
    // (5.5.2) on the Statement.
    if (statement->vhdl->predefined_operation
        != semantic::vhdl::PredefinedOperation::none) {
        return file_predefined_procedure(
                   statement->vhdl->predefined_operation)
            != FileProcedure::none;
    }
    // The predefined file operations (IEEE 1076-2019 5.5.2) have no
    // declaration: a call of one is the implicit operation typing stored
    // above. A call with neither stored identity is no file operation (gate
    // BD2 E8: never decided by the procedure's spelling).
    return false;
}

Lowerer::HirStringFormatStatus
Lowerer::hir_string_format_expression_status(
    const semantic::ExpressionId expression_id,
    const semantic::ScopeId process_scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return HirStringFormatStatus::not_applicable;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->systemverilog == nullptr
        || expression->systemverilog->kind
            != semantic::sv::ExpressionKind::call
        || expression->systemverilog->system_tf != support::SystemTf::sformatf) {
        return HirStringFormatStatus::not_applicable;
    }
    const auto& call = *expression->systemverilog;
    const auto named = std::ranges::any_of(
        call.call_arguments,
        [](const semantic::sv::CallAssociation& association) {
            return association.formal && !association.formal->empty();
        });
    if (named || call.operands.empty()
        || call.operands.size() > 65U) {
        return HirStringFormatStatus::invalid;
    }
    const auto format = specialized_hir_unit_->find_expression(
        call.operands.front());
    if (format && format->systemverilog != nullptr
        && format->systemverilog->kind
            != semantic::sv::ExpressionKind::string_literal) {
        return hir_runtime_format_status(call.operands, process_scope);
    }
    if (!format || format->systemverilog == nullptr
        || !format->systemverilog->decoded_string) {
        return HirStringFormatStatus::invalid;
    }
    const auto parsed = frontend::parse_output_format(
        *format->systemverilog->decoded_string);
    const auto consumes_value = [](const frontend::OutputFormat output) {
        return output != frontend::OutputFormat::Hierarchy
            && output != frontend::OutputFormat::Library
            && output != frontend::OutputFormat::Time;
    };
    const auto required = static_cast<std::size_t>(
        std::ranges::count_if(parsed.conversions,
            [&](const frontend::ParsedOutputConversion& conversion) {
                return consumes_value(conversion.format);
            }));
    if (!parsed.valid
        || parsed.conversions.size() > 64U
        || call.operands.size() - 1U < required) {
        return HirStringFormatStatus::invalid;
    }
    std::size_t value_index = 1U;
    for (const auto& conversion : parsed.conversions) {
        if (!consumes_value(conversion.format)) {
            continue;
        }
        const auto value = call.operands[value_index++];
        if (conversion.format == frontend::OutputFormat::Pattern) {
            continue;
        }
        // `%u` and `%z` write an integral value's unformatted bits (IEEE
        // 1800-2017 21.2.1.7).
        if ((conversion.format == frontend::OutputFormat::Unformatted2
                || conversion.format == frontend::OutputFormat::Unformatted4)
            && hir_systemverilog_scan_value_kind(value)
                != HirSystemVerilogScanValueKind::packed_integral) {
            const auto literal = specialized_hir_unit_->find_expression(value);
            if (!literal || literal->systemverilog == nullptr
                || literal->systemverilog->kind
                    != semantic::sv::ExpressionKind::string_literal) {
                return HirStringFormatStatus::invalid;
            }
        }
        // `%s` of an integral value shows its 8-bit characters.
        if (!hir_expression_width(value, process_scope)
            && (conversion.format != frontend::OutputFormat::String
                || !hir_expression_is_string(value, process_scope))) {
            return HirStringFormatStatus::invalid;
        }
    }
    return HirStringFormatStatus::valid;
}

Lowerer::HirStringFormatStatus Lowerer::hir_runtime_format_status(
    const std::span<const semantic::ExpressionId> arguments,
    const semantic::ScopeId process_scope) const
{
    if (arguments.empty()
        || !hir_text_operand(arguments.front(), process_scope)) {
        return HirStringFormatStatus::invalid;
    }
    return std::all_of(arguments.begin() + 1, arguments.end(),
               [&](const semantic::ExpressionId value) {
                   if (hir_expression_is_string(value, process_scope)) {
                       return true;
                   }
                   const auto width
                       = hir_expression_width(value, process_scope);
                   return width && *width != 0U
                       && *width <= std::numeric_limits<std::uint32_t>::max();
               })
        ? HirStringFormatStatus::valid
        : HirStringFormatStatus::invalid;
}

std::optional<StringRegisterId>
Lowerer::lower_hir_runtime_formatted_string(
    const std::span<const semantic::ExpressionId> arguments)
{
    const auto format = lower_hir_text_value(arguments.front());
    if (!format) {
        return std::nullopt;
    }
    RuntimeStringFormat operation;
    operation.format = *format;
    for (const auto value : arguments.subspan(1U)) {
        RuntimeFormatArgument argument;
        if (hir_expression_is_string(value, hir_process_scope_)) {
            const auto lowered = lower_hir_string_expression(value);
            if (!lowered) {
                return std::nullopt;
            }
            argument.value = *lowered;
            argument.string = true;
            operation.arguments.push_back(argument);
            continue;
        }
        const auto width = hir_expression_width(value, hir_process_scope_);
        if (!width || *width == 0U
            || *width > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        auto scalar = hir_systemverilog_scalar_kind(value);
        const auto lowered = lower_hir_expression(value, *width, scalar);
        if (!lowered) {
            return std::nullopt;
        }
        const auto record = specialized_hir_unit_->find_expression(value);
        argument.value = *lowered;
        argument.width = static_cast<std::uint32_t>(*width);
        argument.is_signed = hir_expression_signed(value);
        argument.scalar_kind = scalar;
        argument.current_time = record && record->systemverilog != nullptr
            && record->systemverilog->kind
                == semantic::sv::ExpressionKind::call
            && record->systemverilog->system_tf == support::SystemTf::time;
        operation.arguments.push_back(argument);
    }
    operation.destination = allocate_string_register();
    operation.time_unit_femtoseconds = hir_time_unit_femtoseconds();
    operation.hierarchy = hir_scope_hierarchy();
    operation.library_cell = hir_library_cell();
    const auto destination = operation.destination;
    process_.operations.emplace_back(std::move(operation));
    return destination;
}

std::optional<StringRegisterId>
Lowerer::lower_hir_formatted_string(
    const std::span<const semantic::ExpressionId> arguments,
    const std::optional<frontend::OutputFormat> default_format)
{
    if (specialized_hir_unit_ == nullptr
        || (arguments.empty() && !default_format)) {
        return std::nullopt;
    }
    frontend::ParsedOutputFormat parsed;
    if (default_format) {
        parsed.conversions.resize(arguments.size());
        for (std::size_t index = 0; index < parsed.conversions.size(); ++index) {
            auto& conversion = parsed.conversions[index];
            conversion.format = *default_format;
            if (*default_format == frontend::OutputFormat::Decimal
                && hir_expression_is_string(
                    arguments[index], hir_process_scope_)) {
                conversion.format = frontend::OutputFormat::String;
            }
        }
    } else {
        const auto format = specialized_hir_unit_->find_expression(
            arguments.front());
        if (!format || format->systemverilog == nullptr) {
            return std::nullopt;
        }
        if (format->systemverilog->kind
            != semantic::sv::ExpressionKind::string_literal) {
            return lower_hir_runtime_formatted_string(arguments);
        }
        if (!format->systemverilog->decoded_string) {
            return std::nullopt;
        }
        parsed = frontend::parse_output_format(
            *format->systemverilog->decoded_string);
    }
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(LoadStringConstant {
        destination, { } });
    const auto append_literal = [&](const std::string_view text) {
        if (text.empty()) {
            return;
        }
        const auto literal = allocate_string_register();
        process_.operations.emplace_back(LoadStringConstant {
            literal, std::string { text } });
        process_.operations.emplace_back(ConcatenateStrings {
            destination, { destination, literal } });
    };
    const auto append_value_impl = [&](const frontend::ParsedOutputConversion& conversion,
                                  const std::optional<semantic::ExpressionId> value) {
        append_literal(conversion.prefix);
        if (conversion.format == frontend::OutputFormat::Hierarchy) {
            append_literal(hir_scope_hierarchy());
            return true;
        }
        if (conversion.format == frontend::OutputFormat::Library) {
            append_literal(hir_library_cell());
            return true;
        }
        StringMethod operation;
        operation.source = destination;
        operation.minimum_width = conversion.minimum_width;
        operation.precision = conversion.precision;
        operation.left_justify = conversion.left_justify;
        operation.zero_pad = conversion.zero_pad;
        operation.suppress_leading_zero
            = conversion.suppress_leading_zero;
        if (conversion.format == frontend::OutputFormat::Time) {
            operation.operation = StringMethodOperator::format_time;
            operation.use_timeformat_width
                = use_systemverilog_timeformat_width(
                    conversion.minimum_width,
                    conversion.suppress_leading_zero);
            // An integral value other than $time is in the module's time
            // unit (IEEE 1800-2017 21.2.1.3).
            const auto record = value
                ? specialized_hir_unit_->find_expression(*value)
                : std::nullopt;
            const bool current_time = !record || record->systemverilog == nullptr
                || (record->systemverilog->kind
                        == semantic::sv::ExpressionKind::call
                    && record->systemverilog->system_tf == support::SystemTf::time);
            const auto width = value
                ? hir_expression_width(*value, hir_process_scope_)
                : std::nullopt;
            const auto value_kind = value
                ? hir_systemverilog_scalar_kind(*value)
                : frontend::SystemVerilogScalarKind::None;
            if (!current_time && width && *width != 0U && *width <= 64U
                && (value_kind == frontend::SystemVerilogScalarKind::None
                    || value_kind == frontend::SystemVerilogScalarKind::Time)) {
                const auto lowered = lower_hir_expression(*value, *width);
                if (!lowered) {
                    return false;
                }
                operation.first = *lowered;
                operation.time_unit_femtoseconds
                    = hir_time_unit_femtoseconds();
                operation.time_signed = hir_expression_signed(*value);
            }
            process_.operations.emplace_back(operation);
            return true;
        }
        if (!value) {
            return false;
        }
        if (conversion.format == frontend::OutputFormat::String
            && hir_expression_is_string(
                *value, hir_process_scope_)) {
            const auto lowered = lower_hir_string_expression(*value);
            if (!lowered) {
                return false;
            }
            operation.operation
                = StringMethodOperator::format_string;
            operation.argument = *lowered;
            process_.operations.emplace_back(operation);
            return true;
        }
        const auto width = hir_expression_width(
            *value, hir_process_scope_);
        if (!width || *width == 0U
            || *width > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        // %e/%f/%g convert an integral value to real (21.2.1.3).
        const auto real_conversion = conversion.format
                == frontend::OutputFormat::RealScientific
            || conversion.format == frontend::OutputFormat::RealFixed
            || conversion.format == frontend::OutputFormat::RealGeneral;
        auto scalar = hir_systemverilog_scalar_kind(*value);
        auto value_width = *width;
        auto lowered = lower_hir_expression(*value, value_width, scalar);
        if (!lowered) {
            return false;
        }
        if (real_conversion
            && scalar == frontend::SystemVerilogScalarKind::None) {
            lowered = convert_hir_integral_to_real(*lowered,
                hir_expression_signed(*value),
                frontend::SystemVerilogScalarKind::Real);
            scalar = frontend::SystemVerilogScalarKind::Real;
            value_width = 64U;
        }
        // %d of a real shows it rounded to an integer (21.2.1.3, 6.12.2).
        const bool real_decimal = conversion.format
                == frontend::OutputFormat::Decimal
            && frontend::is_real_scalar_kind(scalar);
        if (real_decimal) {
            lowered = convert_hir_real_to_integral(*lowered, scalar, 64U);
            scalar = frontend::SystemVerilogScalarKind::None;
            value_width = register_width(*lowered);
        }
        const auto width_register = load_constant(
            unsigned_value(value_width, 32U), frontend::ValueDomain::Bit2);
        operation.operation = StringMethodOperator::format_packed;
        operation.first = *lowered;
        operation.second = width_register;
        operation.format = runtime_output_format(conversion.format);
        operation.scalar_kind = scalar;
        operation.signed_decimal
            = operation.format == OutputFormat::decimal
            && (real_decimal || hir_expression_signed(*value));
        operation.minimum_width = real_decimal
            ? conversion.minimum_width
            : hir_systemverilog_decimal_width(*value,
                  operation.format,
                  conversion.suppress_leading_zero || conversion.left_justify,
                  conversion.minimum_width);
        process_.operations.emplace_back(operation);
        return true;
    };
    // `%p` (IEEE 1800-2017 21.2.1.7): an unpacked value as an assignment
    // pattern, a string in quotes, an enumeration by name, and other
    // singular values as `%0d` or `%g`.
    const auto append_value = [&](const frontend::ParsedOutputConversion& conversion,
                                  const std::optional<semantic::ExpressionId> value) {
        const auto append_text = [&](const StringRegisterId text) {
            process_.operations.emplace_back(ConcatenateStrings {
                destination, { destination, text } });
        };
        if (conversion.format == frontend::OutputFormat::Strength && value) {
            const auto text = lower_hir_strength_text(*value);
            if (!text) {
                return false;
            }
            append_literal(conversion.prefix);
            append_text(*text);
            return true;
        }
        if (conversion.format != frontend::OutputFormat::Pattern || !value) {
            return append_value_impl(conversion, value);
        }
        const auto pattern = lower_hir_pattern_text(*value);
        if (pattern.failed) {
            return false;
        }
        if (pattern.text) {
            append_literal(conversion.prefix + (pattern.quoted ? "\"" : ""));
            append_text(*pattern.text);
            if (pattern.quoted) {
                append_literal("\"");
            }
            return true;
        }
        auto singular = conversion;
        const auto kind = hir_systemverilog_scalar_kind(*value);
        singular.format = frontend::is_real_scalar_kind(kind)
            ? frontend::OutputFormat::RealGeneral
            : frontend::OutputFormat::Decimal;
        singular.suppress_leading_zero = conversion.minimum_width == 0U
            || conversion.suppress_leading_zero;
        return append_value_impl(singular, value);
    };

    std::size_t value_index = default_format ? 0U : 1U;
    // %t takes an argument when the arguments outnumber the other
    // conversions; otherwise it shows the current time.
    const auto other_values = static_cast<std::size_t>(std::ranges::count_if(
        parsed.conversions,
        [](const frontend::ParsedOutputConversion& conversion) {
            return output_conversion_consumes_value(conversion.format);
        }));
    auto time_values = arguments.size() > value_index + other_values
        ? arguments.size() - value_index - other_values
        : std::size_t { };
    const auto append_format = [&](const frontend::ParsedOutputFormat& format) {
        for (const auto& conversion : format.conversions) {
            std::optional<semantic::ExpressionId> value;
            if (conversion.format == frontend::OutputFormat::Time) {
                if (time_values != 0U && value_index < arguments.size()) {
                    value = arguments[value_index++];
                    --time_values;
                }
            } else if (output_conversion_consumes_value(conversion.format)) {
                if (value_index >= arguments.size()) {
                    return false;
                }
                value = arguments[value_index++];
            }
            if (!append_value(conversion, value)) {
                return false;
            }
        }
        append_literal(format.trailing_text);
        return true;
    };
    if (!append_format(parsed)) {
        return std::nullopt;
    }
    // Arguments past the format show as $display shows them (IEEE
    // 1800-2017 21.2.1): a string literal is more format text, a string
    // value its characters, and another value its decimal form.
    while (value_index < arguments.size()) {
        const auto argument = arguments[value_index++];
        const auto record = specialized_hir_unit_->find_expression(argument);
        if (!default_format && record && record->systemverilog != nullptr
            && record->systemverilog->kind
                == semantic::sv::ExpressionKind::string_literal
            && record->systemverilog->decoded_string) {
            const auto format = frontend::parse_output_format(
                *record->systemverilog->decoded_string);
            if (!format.valid || !append_format(format)) {
                return std::nullopt;
            }
            continue;
        }
        frontend::ParsedOutputConversion conversion;
        conversion.format = hir_expression_is_string(
                                argument, hir_process_scope_)
            ? frontend::OutputFormat::String
            : frontend::OutputFormat::Decimal;
        if (!append_value(conversion, argument)) {
            return std::nullopt;
        }
    }
    return destination;
}

std::optional<StringRegisterId>
Lowerer::lower_hir_string_format_expression(
    const semantic::ExpressionId expression_id)
{
    if (specialized_hir_unit_ == nullptr
        || hir_string_format_expression_status(
               expression_id, hir_process_scope_)
            != HirStringFormatStatus::valid) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->systemverilog == nullptr) {
        return std::nullopt;
    }
    const auto& call = *expression->systemverilog;
    emit_debug_point(
        DebugPointKind::call, hir_source_span(call.source));
    return lower_hir_formatted_string(call.operands, std::nullopt);
}

Lowerer::HirStringFormatStatus Lowerer::hir_string_format_task_status(
    const semantic::StatementId statement_id,
    const semantic::ScopeId process_scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return HirStringFormatStatus::not_applicable;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->systemverilog == nullptr
        || statement->systemverilog->kind
            != semantic::sv::StatementKind::task_call) {
        return HirStringFormatStatus::not_applicable;
    }
    const auto& call = *statement->systemverilog;
    const bool string_write = call.task_system_tf == support::SystemTf::swrite;
    const bool string_format = call.task_system_tf == support::SystemTf::sformat;
    const auto format_task = string_write || string_format
        || call.task_system_tf == support::SystemTf::swriteb
        || call.task_system_tf == support::SystemTf::swriteh
        || call.task_system_tf == support::SystemTf::swriteo;
    if (!format_task) {
        return HirStringFormatStatus::not_applicable;
    }
    const auto named = std::ranges::any_of(
        call.task_arguments,
        [](const semantic::sv::TaskAssociation& association) {
            return association.formal && !association.formal->empty();
        });
    const auto minimum_arguments = string_format ? 2U : 1U;
    if (named || call.task_arguments.size() < minimum_arguments
        || call.task_arguments.size() > 65U
        || std::ranges::any_of(
            call.task_arguments,
            [](const semantic::sv::TaskAssociation& association) {
                return !association.actual;
            })) {
        return HirStringFormatStatus::invalid;
    }
    const auto target = *call.task_arguments.front().actual;
    const auto target_expression
        = specialized_hir_unit_->find_expression(target);
    const auto target_declaration = hir_target_declaration(target);
    // A hierarchical reference to a string variable (IEEE 1800-2017 23.6).
    auto binding = hir_hierarchical_string_binding(target);
    const bool hierarchical_target = binding.has_value();
    if (!binding && target_declaration) {
        binding = hir_string_binding(*target_declaration, process_scope, false);
    }
    // The output variable may also be integral (IEEE 1800-2017 21.3.3).
    const bool packed_target_type
        = hir_systemverilog_scan_value_kind(target)
            == HirSystemVerilogScanValueKind::packed_integral;
    const auto packed_target_width = !binding && target_declaration
            && target_expression
            && target_expression->systemverilog != nullptr
            && packed_target_type
        ? hir_expression_width(target, process_scope)
        : std::nullopt;
    const bool packed_target = packed_target_width
        && *packed_target_width != 0U
        && *packed_target_width <= (std::size_t { 1 } << 16U);
    if (!packed_target
        && (!target_expression || target_expression->systemverilog == nullptr
            || (target_expression->systemverilog->kind
                    != semantic::sv::ExpressionKind::name
                && !hierarchical_target)
            || !binding
            || (binding->kind == HirStringBindingKind::object
                && (!binding->object
                    || read_only_string_objects_.contains(
                        *binding->object))))) {
        return HirStringFormatStatus::invalid;
    }
    const bool default_radix_format = call.task_system_tf == support::SystemTf::swriteb
        || call.task_system_tf == support::SystemTf::swriteh
        || call.task_system_tf == support::SystemTf::swriteo;
    const auto first_value = call.task_arguments.size() > 1U
        ? specialized_hir_unit_->find_expression(
              *call.task_arguments[1].actual)
        : std::nullopt;
    const bool swrite_format_literal = string_write && first_value
        && first_value->systemverilog != nullptr
        && first_value->systemverilog->kind
            == semantic::sv::ExpressionKind::string_literal
        && first_value->systemverilog->decoded_string.has_value();
    const bool default_decimal_format = string_write
        && !swrite_format_literal;
    // A later string literal can introduce another format segment in the
    // SystemVerilog output-task argument model. This lowering handles one
    // leading format string, so reject mixed format segments instead of
    // treating their conversion text as ordinary string data.
    const bool unsupported_mixed_format_literal = default_decimal_format
        && call.task_arguments.size() > 2U
        && std::ranges::any_of(
            call.task_arguments.begin() + 2,
            call.task_arguments.end(),
            [&](const semantic::sv::TaskAssociation& argument) {
                const auto expression = specialized_hir_unit_->find_expression(
                    *argument.actual);
                return expression && expression->systemverilog != nullptr
                    && expression->systemverilog->kind
                        == semantic::sv::ExpressionKind::string_literal
                    && expression->systemverilog->decoded_string
                    && expression->systemverilog->decoded_string->find('%')
                        != std::string::npos;
            });
    if (unsupported_mixed_format_literal) {
        return HirStringFormatStatus::invalid;
    }
    if (default_radix_format || default_decimal_format) {
        return std::ranges::all_of(
                   call.task_arguments.begin() + 1,
                   call.task_arguments.end(),
                   [&](const semantic::sv::TaskAssociation& argument) {
                       const auto value = *argument.actual;
                       if (default_decimal_format
                           && hir_expression_is_string(value, process_scope)) {
                           return true;
                       }
                       const auto width = hir_expression_width(
                           value, process_scope);
                       return width && *width != 0U
                           && *width
                           <= std::numeric_limits<std::uint32_t>::max();
                   })
            ? HirStringFormatStatus::valid
            : HirStringFormatStatus::invalid;
    }
    const auto format_id = *call.task_arguments[1].actual;
    const auto format = specialized_hir_unit_->find_expression(format_id);
    if (format && format->systemverilog != nullptr
        && format->systemverilog->kind
            != semantic::sv::ExpressionKind::string_literal) {
        std::vector<semantic::ExpressionId> arguments;
        for (std::size_t index = 1U; index < call.task_arguments.size();
            ++index) {
            arguments.push_back(*call.task_arguments[index].actual);
        }
        return hir_runtime_format_status(arguments, process_scope);
    }
    if (!format || format->systemverilog == nullptr
        || !format->systemverilog->decoded_string) {
        return HirStringFormatStatus::invalid;
    }
    const auto parsed = frontend::parse_output_format(
        *format->systemverilog->decoded_string);
    const auto consumes_value = [](const frontend::OutputFormat output) {
        return output != frontend::OutputFormat::Hierarchy
            && output != frontend::OutputFormat::Library
            && output != frontend::OutputFormat::Time;
    };
    const auto required = static_cast<std::size_t>(
        std::ranges::count_if(parsed.conversions,
            [&](const frontend::ParsedOutputConversion& conversion) {
                return consumes_value(conversion.format);
            }));
    if (!parsed.valid || parsed.conversions.size() > 64U
        || call.task_arguments.size() - 2U < required) {
        return HirStringFormatStatus::invalid;
    }
    std::size_t value_index { 2U };
    for (const auto& conversion : parsed.conversions) {
        if (!consumes_value(conversion.format)) {
            continue;
        }
        const auto value
            = *call.task_arguments[value_index++].actual;
        if (conversion.format == frontend::OutputFormat::Pattern) {
            continue;
        }
        const auto unformatted = conversion.format
                == frontend::OutputFormat::Unformatted2
            || conversion.format == frontend::OutputFormat::Unformatted4;
        const bool string_target
            = hir_expression_is_string(target, process_scope);
        const auto value_expression
            = specialized_hir_unit_->find_expression(value);
        const bool packed_string_literal = value_expression
            && value_expression->systemverilog != nullptr
            && value_expression->systemverilog->kind
                == semantic::sv::ExpressionKind::string_literal
            && value_expression->systemverilog->decoded_string.has_value();
        const bool integral_value
            = hir_systemverilog_scan_value_kind(value)
                == HirSystemVerilogScanValueKind::packed_integral
            || packed_string_literal;
        const bool unsupported_unformatted = unformatted
            && ((!packed_target && !string_target) || !integral_value);
        const auto width = hir_expression_width(value, process_scope);
        // `%s` of an integral value shows its 8-bit characters.
        if (unsupported_unformatted
            || (conversion.format == frontend::OutputFormat::String
                && !hir_expression_is_string(value, process_scope)
                && (!width || *width == 0U))
            || (conversion.format != frontend::OutputFormat::String
                && (!width || *width == 0U
                    || *width
                        > std::numeric_limits<std::uint32_t>::max()))) {
            return HirStringFormatStatus::invalid;
        }
    }
    for (; value_index < call.task_arguments.size(); ++value_index) {
        const auto width = hir_expression_width(
            *call.task_arguments[value_index].actual, process_scope);
        if (!width || *width == 0U
            || *width > std::numeric_limits<std::uint32_t>::max()) {
            return HirStringFormatStatus::invalid;
        }
    }
    return HirStringFormatStatus::valid;
}

bool Lowerer::lower_hir_string_format_task(
    const semantic::StatementId statement_id)
{
    const auto status = hir_string_format_task_status(
        statement_id, hir_process_scope_);
    if (status == HirStringFormatStatus::not_applicable) {
        return false;
    }
    if (status == HirStringFormatStatus::invalid) {
        // A hierarchical reference to a later instance retries the process
        // (IEEE 1800-2023 23.6); any other refusal is a diagnostic, never a
        // skipped statement.
        if (hierarchical_reference_missed_) {
            return false;
        }
        const auto refused = specialized_hir_unit_->find_statement(
            statement_id);
        if (refused && refused->systemverilog != nullptr) {
            const auto span = hir_source_span(refused->systemverilog->source);
            const auto target_refused = std::ranges::any_of(diagnostics_,
                [&](const Diagnostic& diagnostic) {
                    return diagnostic.code == "FSIM-ELAB-SVSTRING-020"
                        && diagnostic.span.begin.offset == span.begin.offset
                        && diagnostic.span.end.offset == span.end.offset
                        && diagnostic.span.source_name.str()
                            == span.source_name.str();
                });
            if (!target_refused) {
                report_once("FSIM-ELAB-SVSTRING-019",
                    refused->systemverilog->task.spelling
                        + " has an invalid or target-mismatched format",
                    span);
            }
        }
        return true;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->systemverilog == nullptr) {
        return false;
    }
    const auto& call = *statement->systemverilog;
    std::vector<semantic::ExpressionId> arguments;
    arguments.reserve(call.task_arguments.size() - 1U);
    for (std::size_t index { 1U };
        index < call.task_arguments.size(); ++index) {
        arguments.push_back(*call.task_arguments[index].actual);
    }
    std::optional<frontend::OutputFormat> default_format;
    if (call.task_system_tf == support::SystemTf::swriteb) {
        default_format = frontend::OutputFormat::Binary;
    } else if (call.task_system_tf == support::SystemTf::swriteh) {
        default_format = frontend::OutputFormat::Hexadecimal;
    } else if (call.task_system_tf == support::SystemTf::swriteo) {
        default_format = frontend::OutputFormat::Octal;
    } else if (call.task_system_tf == support::SystemTf::swrite) {
        const auto first = arguments.empty()
            ? std::optional<semantic::CompiledExpressionView> { }
            : specialized_hir_unit_->find_expression(arguments.front());
        const bool format_literal = first
            && first->systemverilog != nullptr
            && first->systemverilog->kind
                == semantic::sv::ExpressionKind::string_literal
            && first->systemverilog->decoded_string.has_value();
        if (!format_literal) {
            default_format = frontend::OutputFormat::Decimal;
        }
    }
    emit_debug_point(
        DebugPointKind::call, hir_source_span(call.source));
    const auto result = lower_hir_formatted_string(
        arguments, default_format);
    if (!result) {
        return false;
    }
    const auto target = *call.task_arguments.front().actual;
    const auto target_declaration = hir_target_declaration(target);
    const auto string_target = hir_hierarchical_string_binding(target)
        || (target_declaration
            && hir_string_binding(
                *target_declaration, hir_process_scope_, false));
    if (string_target || hir_expression_is_string(target, hir_process_scope_)) {
        return lower_hir_string_copy_out(target, *result);
    }
    // An integral output variable receives the string's characters, the
    // last character least significant, zero-filled on the left (IEEE
    // 1800-2017 21.3.3, 5.9).
    const auto width = hir_expression_width(target, hir_process_scope_);
    if (!width || *width == 0U) {
        return false;
    }
    const auto length = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(StringLength { length, *result });
    auto packed = load_constant(
        unsigned_value(0U, *width), frontend::ValueDomain::Bit2);
    const auto bytes = (*width + 7U) / 8U;
    for (std::size_t byte = 0; byte < bytes; ++byte) {
        const auto distance = load_constant(
            unsigned_value(byte + 1U, 32U), frontend::ValueDomain::Bit2);
        const auto index = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::subtract_unsigned, index, length, distance });
        // getc of an index outside the string is zero (6.16.3).
        const auto character = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        StringMethod getc;
        getc.operation = StringMethodOperator::getc;
        getc.destination = character;
        getc.source = *result;
        getc.first = index;
        process_.operations.emplace_back(getc);
        const auto bits = std::min<std::size_t>(8U, *width - byte * 8U);
        const auto part = allocate_register(bits, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Extract {
            part, character, 0U, static_cast<std::uint32_t>(bits) });
        const auto next = allocate_register(*width, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Insert {
            next, packed, part, static_cast<std::uint32_t>(byte * 8U) });
        packed = next;
    }
    return lower_hir_packed_copy_out(target, packed);
}

void Lowerer::diagnose_hir_systemverilog_file_process(
    const semantic::ProcessId process_id, const std::string_view hierarchy)
{
    if (specialized_hir_unit_ == nullptr) {
        return;
    }
    // Hierarchical references resolve from this instance (IEEE 1800-2017
    // 23.6).
    if (!hierarchy.empty()) {
        hierarchy_ = std::string { hierarchy };
    }
    const auto process = specialized_hir_unit_->find_process(process_id);
    if (!process || process->systemverilog == nullptr) {
        return;
    }
    const auto process_scope = process->systemverilog->scope;
    const auto expression_scope = [&](const semantic::ExpressionId input) {
        const auto expression = specialized_hir_unit_->find_expression(
            input);
        return expression && expression->systemverilog != nullptr
            ? expression->systemverilog->scope
            : process_scope;
    };
    const auto report_expression = [&]
        (const semantic::ExpressionId expression,
         std::string code,
         std::string message) {
            const auto source = specialized_hir_unit_->find_expression(
                expression);
            if (source && source->systemverilog != nullptr) {
                report(std::move(code), std::move(message),
                    hir_source_span(source->systemverilog->source));
            }
        };
    const auto expression_scalar_kind = [&]
        (const semantic::ExpressionId expression) {
            const auto declaration_id = hir_referenced_declaration(
                expression);
            const auto declaration = declaration_id
                ? specialized_hir_unit_->find_declaration(*declaration_id)
                : std::nullopt;
            return declaration && declaration->systemverilog != nullptr
                    && declaration->systemverilog->type
                ? hir_declared_type_scalar_kind(
                      *declaration->systemverilog->type,
                      declaration->systemverilog->scope)
                : frontend::SystemVerilogScalarKind::None;
        };
    const auto integral_expression = [&]
        (const semantic::ExpressionId expression) {
            const auto scope = expression_scope(expression);
            if (hir_expression_is_string(expression, scope)) {
                return false;
            }
            const auto kind = expression_scalar_kind(expression);
            if (frontend::is_real_scalar_kind(kind)
                || kind == frontend::SystemVerilogScalarKind::Chandle) {
                return false;
            }
            const auto width = hir_expression_width(
                expression, scope);
            const auto domain = hir_expression_domain(
                expression, scope);
            return width && *width != 0U && domain
                && (*domain == frontend::ValueDomain::Bit2
                    || *domain == frontend::ValueDomain::Logic4
                    || *domain == frontend::ValueDomain::Integer);
        };
    const auto file_handle = [&]
        (const semantic::ExpressionId expression) {
            const auto source = specialized_hir_unit_->find_expression(
                expression);
            if (!source || source->systemverilog == nullptr) {
                return false;
            }
            if (source->systemverilog->kind
                == semantic::sv::ExpressionKind::integer_literal) {
                return true;
            }
            if (is_hir_systemverilog_file_call(expression)) {
                return true;
            }
            return expression_scalar_kind(expression)
                    == frontend::SystemVerilogScalarKind::None
                && hir_expression_width(
                       expression, expression_scope(expression))
                    == std::optional<std::size_t> { 32U }
                && integral_expression(expression);
        };
    const auto writable_runtime_binding = [&]
        (const HirRuntimeBinding& binding) {
            return binding.kind == HirRuntimeBindingKind::local
                || (binding.signal
                    && !hir_read_only_signal(*binding.signal));
        };
    const auto writable_string_binding = [&]
        (const HirStringBinding& binding) {
            return binding.kind == HirStringBindingKind::local
                || (binding.object
                    && !read_only_string_objects_.contains(
                        *binding.object));
        };
    const auto writable_text_target = [&]
        (const semantic::ExpressionId expression) {
            const auto declaration = hir_target_declaration(expression);
            if (!declaration) {
                return false;
            }
            if (const auto binding = hir_string_binding(
                    *declaration, expression_scope(expression), false)) {
                return writable_string_binding(*binding);
            }
            const auto binding = hir_runtime_binding(
                *declaration, expression_scope(expression), false);
            return binding && binding->width != 0U
                && binding->width
                    <= std::numeric_limits<std::uint32_t>::max()
                && writable_runtime_binding(*binding);
        };
    const auto scan_target_supported = [&]
        (const semantic::ExpressionId expression,
         const frontend::InputScanFormat format) {
            const auto declaration = hir_target_declaration(expression);
            if (!declaration) {
                return false;
            }
            if (const auto binding = hir_string_binding(
                    *declaration, expression_scope(expression), false)) {
                return text_input_format(format)
                    && writable_string_binding(*binding);
            }
            const auto binding = hir_runtime_binding(
                *declaration, expression_scope(expression), false);
            if (!binding || binding->width == 0U
                || binding->width
                    > std::numeric_limits<std::uint32_t>::max()
                || !writable_runtime_binding(*binding)) {
                return false;
            }
            const auto kind = expression_scalar_kind(expression);
            const auto real_target
                = frontend::is_real_scalar_kind(kind);
            if (kind == frontend::SystemVerilogScalarKind::None) {
                return format != frontend::InputScanFormat::Real
                    && format != frontend::InputScanFormat::Time;
            }
            if (real_target) {
                return format == frontend::InputScanFormat::Real
                    || format == frontend::InputScanFormat::Time;
            }
            if (kind == frontend::SystemVerilogScalarKind::Time) {
                return format == frontend::InputScanFormat::Decimal
                    || format
                        == frontend::InputScanFormat::UnsignedDecimal
                    || format == frontend::InputScanFormat::Real
                    || format == frontend::InputScanFormat::Unformatted2
                    || format == frontend::InputScanFormat::Unformatted4;
            }
            return kind == frontend::SystemVerilogScalarKind::Chandle
                && format == frontend::InputScanFormat::Hexadecimal;
        };
    const auto writable_container_target = [&]
        (const semantic::ExpressionId expression) {
            const auto object = hir_file_container_target(expression);
            if (!object || object->read_only
                || static_cast<std::size_t>(object->object)
                    >= design_.container_object_info_.size()) {
                return false;
            }
            const auto& type
                = design_.container_object_info_[object->object].type;
            const auto width = container_packed_element_width(type);
            return type.fixed && width
                && *width <= std::numeric_limits<std::uint32_t>::max();
        };

    std::unordered_set<std::uint32_t> visited_expressions;
    const auto diagnose_expression = [&]
        (const auto& self,
         const semantic::ExpressionId expression_id) -> void {
            if (!visited_expressions.insert(
                    expression_id.value()).second) {
                return;
            }
            const auto expression = specialized_hir_unit_->find_expression(
                expression_id);
            if (!expression || expression->systemverilog == nullptr) {
                return;
            }
            const auto& call = *expression->systemverilog;
            if (call.kind == semantic::sv::ExpressionKind::call
                && hir_file_call(call.system_tf)) {
                const auto fail = [&](std::string code,
                                      std::string message) {
                    report_expression(
                        expression_id, std::move(code), std::move(message));
                };
                const auto named = std::ranges::any_of(
                    call.call_arguments,
                    [](const semantic::sv::CallAssociation& association) {
                        return association.formal
                            && !association.formal->empty();
                    });
                const auto plusarg = call.system_tf == support::SystemTf::test_plusargs
                    || call.system_tf == support::SystemTf::value_plusargs;
                if (named && !plusarg) {
                    fail("FSIM-ELAB-SVFILE-011",
                        call.text + " requires positional arguments");
                } else if (call.system_tf == support::SystemTf::fopen) {
                    if (call.operands.empty()
                        || call.operands.size() > 2U
                        || !hir_filename_operand(
                            call.operands.front(), call.scope)
                        || (call.operands.size() == 2U
                            && !hir_expression_is_string(
                                call.operands.back(), call.scope))) {
                        fail("FSIM-ELAB-SVFILE-003",
                            "$fopen requires a byte-string filename and "
                            "optional mode");
                    }
                } else if (call.system_tf == support::SystemTf::fgets) {
                    if (call.operands.size() != 2U) {
                        fail("FSIM-ELAB-SVFILE-004",
                            "$fgets requires a target and integer handle");
                    } else if (!writable_text_target(call.operands[0])) {
                        fail("FSIM-ELAB-SVFILE-002",
                            "$fgets target must be a writable packed or "
                            "string variable");
                    } else if (!file_handle(call.operands[1])) {
                        fail("FSIM-ELAB-SVFILE-001",
                            "$fgets handle must be an integer expression");
                    }
                } else if (call.system_tf == support::SystemTf::fgetc
                    || call.system_tf == support::SystemTf::feof || call.system_tf == support::SystemTf::ftell
                    || call.system_tf == support::SystemTf::rewind) {
                    if (call.operands.size() != 1U) {
                        fail("FSIM-ELAB-SVFILE-009",
                            call.text + " requires one integer handle");
                    } else if (!file_handle(call.operands.front())) {
                        fail("FSIM-ELAB-SVFILE-001",
                            call.text
                                + " handle must be an integer expression");
                    }
                } else if (call.system_tf == support::SystemTf::ungetc) {
                    // A string literal ("x") is an integral value (IEEE
                    // 1800-2017 5.9).
                    const auto literal_character = call.operands.size() == 2U
                        && [&] {
                               const auto found = specialized_hir_unit_->find_expression(
                                   call.operands[0]);
                               return found && found->systemverilog != nullptr
                                   && found->systemverilog->kind
                                       == semantic::sv::ExpressionKind::string_literal;
                           }();
                    if (call.operands.size() != 2U
                        || (!integral_expression(call.operands[0]) && !literal_character)
                        || !file_handle(call.operands[1])) {
                        fail("FSIM-ELAB-SVFILE-010",
                            "$ungetc requires a character and integer "
                            "handle");
                    }
                } else if (call.system_tf == support::SystemTf::ferror) {
                    if (call.operands.size() != 2U) {
                        fail("FSIM-ELAB-SVFILE-006",
                            "$ferror requires an integer handle and "
                            "writable target");
                    } else if (!file_handle(call.operands[0])
                        || !writable_text_target(call.operands[1])) {
                        fail("FSIM-ELAB-SVFILE-002",
                            "$ferror target must be a writable packed or "
                            "string variable");
                    }
                } else if (call.system_tf == support::SystemTf::fseek) {
                    if (call.operands.size() != 3U
                        || !file_handle(call.operands[0])
                        || !integral_expression(call.operands[1])
                        || !integral_expression(call.operands[2])) {
                        fail("FSIM-ELAB-SVFILE-015",
                            "$fseek requires integral handle, offset, and "
                            "origin expressions");
                    }
                } else if (call.system_tf == support::SystemTf::fscanf
                    || call.system_tf == support::SystemTf::sscanf) {
                    const auto string_source = call.system_tf == support::SystemTf::sscanf;
                    if (call.operands.size() < 2U) {
                        fail("FSIM-ELAB-SVFILE-011",
                            call.text + " requires source, literal format, "
                            "and targets");
                    } else {
                        const auto source_expression
                            = specialized_hir_unit_->find_expression(
                                call.operands[0]);
                        const auto source_kind
                            = hir_systemverilog_scan_value_kind(
                                call.operands[0]);
                        const bool string_source_value
                            = source_kind
                                    == HirSystemVerilogScanValueKind::string
                            || (source_expression
                                && source_expression->systemverilog != nullptr
                                && source_expression->systemverilog->kind
                                    == semantic::sv::ExpressionKind::string_literal);
                        const bool integral_source_value
                            = source_kind
                                == HirSystemVerilogScanValueKind::packed_integral;
                        const bool unknown_integral_format = string_source
                            && (string_source_value || integral_source_value)
                            && hir_sscanf_unknown_integral_format(
                                *specialized_hir_unit_, call)
                            && hir_sscanf_unknown_format_simple_source(
                                *specialized_hir_unit_, call);
                        const auto format
                            = specialized_hir_unit_->find_expression(
                                call.operands[1]);
                        if ((!format || format->systemverilog == nullptr
                                || format->systemverilog->kind
                                    != semantic::sv::ExpressionKind::string_literal
                                || !format->systemverilog->decoded_string)
                            && !unknown_integral_format) {
                            fail("FSIM-ELAB-SVFILE-011",
                                call.text
                                    + " format must be a string literal");
                        } else if (unknown_integral_format) {
                            const auto writable_unknown_format_target =
                                [&](const semantic::ExpressionId target_id) {
                                    const auto target_expression
                                        = specialized_hir_unit_->find_expression(
                                            target_id);
                                    const auto declaration_id
                                        = hir_target_declaration(target_id);
                                    const auto declaration = declaration_id
                                        ? specialized_hir_unit_->find_declaration(
                                            *declaration_id)
                                        : std::nullopt;
                                    if (!target_expression
                                        || target_expression->systemverilog == nullptr
                                        || target_expression->systemverilog->kind
                                            != semantic::sv::ExpressionKind::name
                                        || !declaration
                                        || declaration->systemverilog == nullptr) {
                                        return false;
                                    }
                                    const auto form
                                        = declaration->systemverilog->form;
                                    const auto direction
                                        = declaration->systemverilog->direction;
                                    const auto& target_type
                                        = declaration->systemverilog->type;
                                    const bool net_typed_port = form
                                            == semantic::sv::DeclarationForm::
                                                port
                                        && target_type
                                        && (!target_type->systemverilog_net_type
                                                .empty()
                                            || target_type->net_kind
                                                != support::
                                                    SystemVerilogNetKind::none
                                            || target_type
                                                   ->systemverilog_interconnect);
                                    const bool writable_port_direction
                                        = direction
                                                == semantic::sv::Direction::output
                                        || direction
                                                == semantic::sv::Direction::ref;
                                    const bool writable_form
                                        = form
                                            == semantic::sv::DeclarationForm::variable
                                        || (form
                                                == semantic::sv::DeclarationForm::port
                                            && writable_port_direction
                                            && !net_typed_port);
                                    using ScanValueKind
                                        = HirSystemVerilogScanValueKind;
                                    const auto target_kind
                                        = hir_systemverilog_scan_value_kind(
                                            target_id);
                                    const bool supported_target_type
                                        = target_kind
                                            == ScanValueKind::packed_integral
                                        || target_kind
                                            == ScanValueKind::string
                                        || target_kind
                                            == ScanValueKind::real;
                                    return writable_form
                                        && supported_target_type
                                        && writable_text_target(target_id);
                                };
                            if (!std::ranges::all_of(
                                    call.operands.begin() + 2,
                                    call.operands.end(),
                                    writable_unknown_format_target)) {
                                fail("FSIM-ELAB-SVFILE-012",
                                    "scan target is incompatible, read-only, "
                                    "or unsupported");
                            }
                        } else {
                            const auto parsed = frontend::parse_input_format(
                                *format->systemverilog->decoded_string);
                            const auto required = static_cast<std::size_t>(
                                std::ranges::count_if(
                                    parsed.conversions,
                                    [](const auto& conversion) {
                                        return !conversion.suppress;
                                    }));
                            if ((string_source || parsed.trailing_text.empty())
                                && parsed.valid
                                && parsed.conversions.empty()
                                && call.operands.size() == 2U) {
                                // No conversions: the call is 0.
                            } else if (!parsed.valid || parsed.conversions.empty()
                                || parsed.conversions.size() > 64U
                                || required != call.operands.size() - 2U
                                || parsed.trailing_text.size()
                                    > maximum_string_bytes
                                // A field width only bounds the scan.
                                || std::ranges::any_of(
                                    parsed.conversions,
                                    [](const auto& conversion) {
                                        return conversion.prefix.size()
                                            > maximum_string_bytes;
                                    })) {
                                fail("FSIM-ELAB-SVFILE-011",
                                    call.text + " has an invalid or "
                                    "target-mismatched format");
                            } else if ((string_source
                                    && !hir_expression_is_string(
                                        call.operands[0], call.scope)
                                    && !integral_expression(call.operands[0]))
                                || (!string_source
                                    && !file_handle(call.operands[0]))) {
                                fail("FSIM-ELAB-SVFILE-011",
                                    call.text
                                        + " source has an incompatible "
                                        "type");
                            } else {
                                std::size_t target_index = 2U;
                                for (const auto& conversion :
                                    parsed.conversions) {
                                    if (conversion.suppress) {
                                        continue;
                                    }
                                    const auto target
                                        = call.operands[target_index++];
                                    if (!scan_target_supported(
                                            target, conversion.format)) {
                                        fail("FSIM-ELAB-SVFILE-012",
                                            "scan target is incompatible, "
                                            "read-only, or unsupported");
                                        break;
                                    }
                                }
                            }
                        }
                    }
                } else if (call.system_tf == support::SystemTf::fread) {
                    if (call.operands.size() < 2U
                        || call.operands.size() > 4U) {
                        fail("FSIM-ELAB-SVFILE-013",
                            "$fread requires target, handle, and optional "
                            "start/count");
                    } else {
                        const auto declaration = hir_target_declaration(
                            call.operands[0]);
                        const auto binding = declaration
                            ? hir_runtime_binding(
                                *declaration, call.scope, false)
                            : std::nullopt;
                        const auto packed_target = binding
                            && call.operands.size() == 2U
                            && binding->width != 0U
                            && binding->width
                                <= std::numeric_limits<std::uint32_t>::max()
                            && writable_runtime_binding(*binding);
                        if (!writable_container_target(call.operands[0])
                            && !packed_target) {
                            fail("FSIM-ELAB-SVFILE-014",
                                "$fread target must be a writable packed "
                                "value or memory");
                        } else if (!file_handle(call.operands[1])
                            || (call.operands.size() >= 3U
                                && !integral_expression(call.operands[2]))
                            || (call.operands.size() == 4U
                                && !integral_expression(
                                    call.operands[3]))) {
                            fail("FSIM-ELAB-SVFILE-013",
                                "$fread handle and bounds must be integral "
                                "expressions");
                        }
                    }
                }
            }
            if (call.kind == semantic::sv::ExpressionKind::call
                && call.system_tf == support::SystemTf::sformatf) {
                bool refused { };
                const auto fail = [&](std::string message) {
                    refused = true;
                    report_expression(expression_id,
                        "FSIM-ELAB-SVSTRING-019",
                        std::move(message));
                };
                // A hierarchical reference to an instance elaborated after
                // this process has no type yet, nor has a method call on
                // one (`i.q.size()`); its lowering retries once the instance
                // exists (IEEE 1800-2023 23.6). A method call on a local
                // receiver (`a.exists(k)`) is no such reference.
                const auto forward_reference = [&](
                    semantic::ExpressionId value) {
                    auto expression
                        = specialized_hir_unit_->find_expression(value);
                    while (expression && expression->systemverilog != nullptr
                        && expression->systemverilog->kind
                            == semantic::sv::ExpressionKind::call
                        && expression->systemverilog->member_call
                        && !expression->systemverilog->operands.empty()) {
                        value = expression->systemverilog->operands.front();
                        expression
                            = specialized_hir_unit_->find_expression(value);
                    }
                    return expression && expression->systemverilog != nullptr
                        && expression->systemverilog->kind
                            != semantic::sv::ExpressionKind::call
                        && expression->systemverilog->kind
                            != semantic::sv::ExpressionKind::class_method_call
                        && elaboration_detail::systemverilog_selected_name(*expression->systemverilog)
                        && !hir_referenced_declaration(value);
                };
                const auto format = call.operands.empty()
                    ? std::optional<semantic::CompiledExpressionView> { }
                    : specialized_hir_unit_->find_expression(
                        call.operands.front());
                if (format && format->systemverilog != nullptr
                    && format->systemverilog->kind
                        != semantic::sv::ExpressionKind::string_literal) {
                    if (hir_runtime_format_status(call.operands, call.scope)
                        == HirStringFormatStatus::invalid) {
                        fail("$sformatf run-time format and values must be "
                            "strings or integral values");
                    }
                } else if (!format || format->systemverilog == nullptr
                    || !format->systemverilog->decoded_string) {
                    fail("$sformatf requires a literal SystemVerilog "
                        "format string");
                } else {
                    const auto parsed = frontend::parse_output_format(
                        *format->systemverilog->decoded_string);
                    const auto consumes_value = []
                        (const frontend::OutputFormat output) {
                            return output
                                    != frontend::OutputFormat::Hierarchy
                                && output
                                    != frontend::OutputFormat::Library
                                && output
                                    != frontend::OutputFormat::Time;
                        };
                    const auto has_unformatted = std::ranges::any_of(
                        parsed.conversions,
                        [](const auto& conversion) {
                            return conversion.format
                                    == frontend::OutputFormat::Unformatted2
                                || conversion.format
                                    == frontend::OutputFormat::Unformatted4;
                        });
                    const auto required = static_cast<std::size_t>(
                        std::ranges::count_if(
                            parsed.conversions,
                            [&](const auto& conversion) {
                                return consumes_value(conversion.format);
                            }));
                    const auto supplied = call.operands.size() - 1U;
                    if (!parsed.valid || has_unformatted
                        || parsed.conversions.size() > 64U
                        || supplied > 64U) {
                        fail("$sformatf has an invalid or oversized "
                            "bounded format");
                    } else if (supplied < required) {
                        fail("$sformatf format conversions require "
                            "matching value arguments");
                    } else {
                        const auto unresolved_hierarchical = [&]
                            (const semantic::ExpressionId value) {
                                return forward_reference(value);
                            };
                        const auto compatible = [&]
                            (const semantic::ExpressionId value,
                             const frontend::OutputFormat output) {
                                // `%p` formats a value of any type.
                                if (output
                                    == frontend::OutputFormat::Pattern) {
                                    return true;
                                }
                                if (output
                                        == frontend::OutputFormat::String
                                    && hir_expression_is_string(
                                        value, call.scope)) {
                                    return true;
                                }
                                const auto kind
                                    = expression_scalar_kind(value);
                                const auto real_scalar
                                    = frontend::is_real_scalar_kind(kind);
                                const auto real_format
                                    = output
                                        == frontend::OutputFormat::
                                            RealScientific
                                    || output
                                        == frontend::OutputFormat::RealFixed
                                    || output
                                        == frontend::OutputFormat::
                                            RealGeneral;
                                // A real format converts an integral
                                // value (21.2.1.3).
                                if ((real_scalar && !real_format)
                                    || (kind
                                            == frontend::
                                                SystemVerilogScalarKind::Time
                                        && output
                                            != frontend::OutputFormat::
                                                Decimal)
                                    || (kind
                                            == frontend::
                                                SystemVerilogScalarKind::
                                                    Chandle
                                        && output
                                            != frontend::OutputFormat::
                                                Hexadecimal)) {
                                    return false;
                                }
                                const auto width = hir_expression_width(
                                    value, call.scope);
                                // A hierarchical reference to an instance
                                // elaborated after this process has no
                                // type yet; its lowering retries once the
                                // instance exists (IEEE 1800-2023 23.6).
                                if (!width && unresolved_hierarchical(value)) {
                                    return true;
                                }
                                return width && *width != 0U;
                            };
                        std::size_t value_index = 1U;
                        for (const auto& conversion :
                            parsed.conversions) {
                            if (!consumes_value(conversion.format)) {
                                continue;
                            }
                            if (!compatible(call.operands[value_index++],
                                    conversion.format)) {
                                fail("formatted string conversion is "
                                    "incompatible with the value type");
                                break;
                            }
                        }
                        for (; value_index < call.operands.size();
                            ++value_index) {
                            if (!compatible(call.operands[value_index],
                                    frontend::OutputFormat::Decimal)) {
                                fail("formatted string conversion is "
                                    "incompatible with the value type");
                                break;
                            }
                        }
                    }
                }
                // Lowering skips a call this check refuses, so a refusal
                // that slipped past the checks above is still reported.
                const auto forward_hierarchical = std::ranges::any_of(
                    call.operands,
                    [&](const semantic::ExpressionId value) {
                        return forward_reference(value)
                            && !hir_expression_width(value, call.scope);
                    });
                if (!refused && !forward_hierarchical
                    && hir_string_format_expression_status(
                           expression_id, call.scope)
                        == HirStringFormatStatus::invalid) {
                    fail("$sformatf arguments must be strings or integral "
                        "values of a known type");
                }
            }
            if (call.kind == semantic::sv::ExpressionKind::call
                && (call.system_tf == support::SystemTf::test_plusargs
                    || call.system_tf == support::SystemTf::value_plusargs)) {
                const auto value_query
                    = call.system_tf == support::SystemTf::value_plusargs;
                const auto expected_operands = value_query ? 2U : 1U;
                const auto fail = [&](std::string code,
                                      std::string message) {
                    report_expression(expression_id,
                        std::move(code), std::move(message));
                };
                const auto named = std::ranges::any_of(
                    call.call_arguments,
                    [](const semantic::sv::CallAssociation& association) {
                        return association.formal
                            && !association.formal->empty();
                    });
                if (named || call.operands.size() != expected_operands
                    || call.operands.empty()
                    || !hir_text_operand(
                        call.operands.front(), call.scope)) {
                    fail("FSIM-ELAB-SVCLI-001",
                        call.text
                            + (value_query
                                    ? " requires a format string and "
                                      "writable target"
                                    : " requires one string expression"));
                } else if (value_query) {
                    const auto format
                        = specialized_hir_unit_->find_expression(
                            call.operands.front());
                    if (!format || format->systemverilog == nullptr
                        || format->systemverilog->kind
                            != semantic::sv::ExpressionKind::string_literal
                        || !format->systemverilog->decoded_string) {
                        // A run-time user string is checked as it executes;
                        // the target must accept some conversion.
                        if (!scan_target_supported(call.operands[1],
                                frontend::InputScanFormat::Decimal)
                            && !scan_target_supported(call.operands[1],
                                frontend::InputScanFormat::String)
                            && !scan_target_supported(call.operands[1],
                                frontend::InputScanFormat::Real)) {
                            fail("FSIM-ELAB-SVCLI-003",
                                "$value$plusargs target is read-only, "
                                "incompatible, or unsupported");
                        }
                    } else {
                        const auto parsed = frontend::parse_input_format(
                            *format->systemverilog->decoded_string);
                        if (!parsed.valid
                            || parsed.conversions.size() != 1U
                            || parsed.conversions.front().suppress) {
                            fail("FSIM-ELAB-SVCLI-002",
                                "$value$plusargs format must contain "
                                "exactly one assignment conversion");
                        } else {
                            const auto conversion
                                = parsed.conversions.front().format;
                            if (conversion
                                    == frontend::InputScanFormat::
                                        Unformatted2
                                || conversion
                                    == frontend::InputScanFormat::
                                        Unformatted4) {
                                fail("FSIM-ELAB-SVCLI-002",
                                    "$value$plusargs does not accept "
                                    "unformatted %u or %z conversions");
                            } else if (conversion
                                == frontend::InputScanFormat::Hierarchy) {
                                fail("FSIM-ELAB-SVCLI-002",
                                    "$value$plusargs does not accept %m");
                            } else if (conversion
                                == frontend::InputScanFormat::Time) {
                                fail("FSIM-ELAB-SVCLI-002",
                                    "$value$plusargs does not support %t");
                            } else if (!scan_target_supported(
                                    call.operands[1], conversion)) {
                                fail("FSIM-ELAB-SVCLI-003",
                                    "$value$plusargs target is read-only, "
                                    "incompatible, or unsupported");
                            }
                        }
                    }
                }
            }
            for (const auto operand : call.operands) {
                self(self, operand);
            }
            for (const auto& association : call.call_arguments) {
                if (association.actual) {
                    self(self, *association.actual);
                }
            }
        };

    std::unordered_set<std::uint32_t> visited_statements;
    const auto diagnose_statement = [&]
        (const auto& self,
         const semantic::StatementId statement_id) -> void {
            if (!visited_statements.insert(statement_id.value()).second) {
                return;
            }
            const auto statement = specialized_hir_unit_->find_statement(
                statement_id);
            if (!statement || statement->systemverilog == nullptr) {
                return;
            }
            const auto& source = *statement->systemverilog;
            const auto statement_fail = [&](std::string code,
                                            std::string message) {
                report(std::move(code), std::move(message),
                    hir_source_span(source.source));
            };
            if ((source.kind == semantic::sv::StatementKind::display
                    || source.kind
                        == semantic::sv::StatementKind::report)
                && source.value
                && source.output_values.empty()
                && source.task_arguments.empty()
                && !source.output_format
                && !hir_expression_width(*source.value, source.scope)
                && !specialized_hir_unit_->evaluate_string_expression(
                    *source.value)
                && !(source.kind == semantic::sv::StatementKind::report
                    && hir_expression_is_string(*source.value, source.scope))) {
                statement_fail("FSIM-ELAB-SVSTRING-003",
                    "report message is not a constant string expression");
            } else if (hir_string_format_task_status(
                           statement_id, source.scope)
                == HirStringFormatStatus::invalid) {
                const auto target = !source.task_arguments.empty()
                        && source.task_arguments.front().actual
                    ? specialized_hir_unit_->find_expression(
                        *source.task_arguments.front().actual)
                    : std::nullopt;
                const auto declaration = target
                    ? hir_target_declaration(
                        *source.task_arguments.front().actual)
                    : std::nullopt;
                auto binding = target
                    ? hir_hierarchical_string_binding(
                          *source.task_arguments.front().actual)
                    : std::nullopt;
                const bool hierarchical_target = binding.has_value();
                if (!binding && declaration) {
                    binding = hir_string_binding(
                        *declaration, source.scope, false);
                }
                const auto direct_string_target = target
                    && target->systemverilog != nullptr
                    && (target->systemverilog->kind
                            == semantic::sv::ExpressionKind::name
                        || hierarchical_target)
                    && binding.has_value();
                statement_fail(
                    direct_string_target
                        ? "FSIM-ELAB-SVSTRING-019"
                        : "FSIM-ELAB-SVSTRING-020",
                    direct_string_target
                        ? source.task.spelling
                            + " has an invalid or target-mismatched format"
                        : source.task.spelling
                            + " requires a direct writable string target");
            } else if (source.kind
                    == semantic::sv::StatementKind::file_close
                && (!source.file_handle
                    || !file_handle(*source.file_handle))) {
                statement_fail("FSIM-ELAB-SVFILE-001",
                    "$fclose handle must be an integer expression");
            } else if (source.kind
                    == semantic::sv::StatementKind::file_flush
                && source.file_handle
                && !file_handle(*source.file_handle)) {
                statement_fail("FSIM-ELAB-SVFILE-016",
                    "$fflush handle must be an integer expression");
            } else if (source.kind
                    == semantic::sv::StatementKind::file_display
                && (!source.file_handle
                    || !file_handle(*source.file_handle))) {
                statement_fail("FSIM-ELAB-SVFILE-001",
                    "file output handle must be an integer expression");
            } else if (source.kind
                == semantic::sv::StatementKind::memory_transfer) {
                const auto object = source.target
                    ? hir_file_container_target(*source.target)
                    : std::nullopt;
                // A memory is an unpacked array; a dynamic array, queue or
                // integral-indexed associative array holds packed elements
                // (IEEE 1800-2017 21.4.1).
                const auto memory_type = [](const ContainerType& type) {
                    return type.fixed
                        || (type.element_kind == ContainerElementKind::Packed
                            && (!type.associative
                                || (!type.string_indices
                                    && type.index_width <= 64U)));
                };
                // A subprogram's local or formal unpacked array is bound
                // when its body is lowered (IEEE 1800-2017 21.4).
                const auto declared_fixed_local = [&] {
                    const auto id = source.target
                        ? hir_referenced_declaration(*source.target)
                        : std::nullopt;
                    const auto record = id
                        ? specialized_hir_unit_->find_declaration(*id)
                        : std::nullopt;
                    if (!record || record->systemverilog == nullptr
                        || !record->systemverilog->type) {
                        return false;
                    }
                    const auto type = hir_systemverilog_container_type(
                        *record->systemverilog->type);
                    return type && memory_type(*type);
                };
                const auto valid_object = source.value && source.target
                    && hir_filename_operand(*source.value, source.scope)
                    && ((object
                            && (source.memory_write || !object->read_only)
                            && static_cast<std::size_t>(object->object)
                                < design_.container_object_info_.size()
                            && memory_type(design_.container_object_info_
                                    [object->object].type))
                        || (!object
                            && declared_fixed_local()));
                if (!valid_object) {
                    statement_fail("FSIM-ELAB-SVMEMORY-003",
                        "memory transfer requires a writable unpacked-array "
                        "object");
                }
            }
            const auto diagnose_optional = [&](const auto& expression) {
                if (expression) {
                    diagnose_expression(
                        diagnose_expression, *expression);
                }
            };
            diagnose_optional(source.target);
            diagnose_optional(source.value);
            diagnose_optional(source.condition);
            diagnose_optional(source.loop_initial);
            diagnose_optional(source.loop_limit);
            diagnose_optional(source.loop_update_target);
            diagnose_optional(source.file_handle);
            if (source.delay) {
                diagnose_optional(source.delay->primary.expression);
                diagnose_optional(source.delay->minimum
                        ? source.delay->minimum->expression
                        : std::optional<semantic::ExpressionId> { });
                diagnose_optional(source.delay->typical
                        ? source.delay->typical->expression
                        : std::optional<semantic::ExpressionId> { });
                diagnose_optional(source.delay->maximum
                        ? source.delay->maximum->expression
                        : std::optional<semantic::ExpressionId> { });
            }
            for (const auto& sensitivity : source.sensitivities) {
                diagnose_optional(sensitivity.expression);
                diagnose_optional(sensitivity.guard);
            }
            for (const auto& argument : source.task_arguments) {
                diagnose_optional(argument.actual);
            }
            for (const auto& output : source.output_values) {
                diagnose_optional(output.value);
            }
            for (const auto nested : source.statements) {
                self(self, nested);
            }
            for (const auto nested : source.else_statements) {
                self(self, nested);
            }
            for (const auto nested : source.loop_updates) {
                self(self, nested);
            }
            for (const auto nested : source.loop_initializations) {
                self(self, nested);
            }
            for (const auto& alternative : source.case_alternatives) {
                for (const auto choice : alternative.choices) {
                    diagnose_expression(diagnose_expression, choice);
                }
                for (const auto nested : alternative.statements) {
                    self(self, nested);
                }
            }
        };
    for (const auto statement : process->systemverilog->statements) {
        diagnose_statement(diagnose_statement, statement);
    }
}

std::optional<RegisterId> Lowerer::lower_hir_systemverilog_file_call(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->systemverilog == nullptr
        || expression->systemverilog->kind
            != semantic::sv::ExpressionKind::call
        || !hir_file_call(expression->systemverilog->system_tf)) {
        return std::nullopt;
    }
    const auto& call = *expression->systemverilog;
    const auto span = hir_source_span(call.source);
    const auto fail = [&](std::string code, std::string message) {
        report(std::move(code), std::move(message), span);
        return std::optional<RegisterId> { };
    };
    const auto named = std::ranges::any_of(
        call.call_arguments,
        [](const semantic::sv::CallAssociation& association) {
            return association.formal && !association.formal->empty();
        });
    if (named) {
        return fail(
            call.system_tf == support::SystemTf::test_plusargs
                    || call.system_tf == support::SystemTf::value_plusargs
                ? "FSIM-ELAB-SVCLI-001"
                : "FSIM-ELAB-SVFILE-011",
            call.text + " requires positional arguments");
    }
    emit_debug_point(DebugPointKind::call, span);
    const auto finish = [&](const RegisterId result)
        -> std::optional<RegisterId> {
        return expected_width != 0U && expected_width != 32U
            ? std::optional { resize_register(result, expected_width, true) }
            : std::optional { result };
    };
    const auto lower_integer = [&](const semantic::ExpressionId operand)
        -> std::optional<RegisterId> {
        const auto width = hir_expression_width(
            operand, hir_process_scope_).value_or(32U);
        auto result = lower_hir_expression(operand, width);
        if (result && register_width(*result) != 32U) {
            result = resize_register(
                *result, 32U, hir_expression_signed(operand));
        }
        return result;
    };
    const auto expression_scalar_kind = [&](
                                             const semantic::ExpressionId operand) {
        const auto declaration_id = hir_referenced_declaration(operand);
        const auto declaration = declaration_id
            ? specialized_hir_unit_->find_declaration(*declaration_id)
            : std::nullopt;
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration->systemverilog->type) {
            return frontend::SystemVerilogScalarKind::None;
        }
        return hir_declared_type_scalar_kind(
            *declaration->systemverilog->type,
            declaration->systemverilog->scope);
    };
    struct TextTarget {
        FileTextTargetKind kind { FileTextTargetKind::string_register };
        std::uint32_t id { };
        std::uint32_t width { 1U };
        std::optional<StringObjectId> copied_object;
    };
    const auto text_target = [&](const semantic::ExpressionId operand)
        -> std::optional<TextTarget> {
        const auto declaration_id = hir_target_declaration(operand);
        if (!declaration_id) {
            return std::nullopt;
        }
        if (const auto binding = hir_string_binding(
                *declaration_id, hir_process_scope_, true)) {
            if (binding->kind == HirStringBindingKind::local
                && binding->local) {
                return TextTarget {
                    FileTextTargetKind::string_register,
                    *binding->local,
                    1U,
                    std::nullopt,
                };
            }
            if (binding->object
                && !read_only_string_objects_.contains(*binding->object)) {
                return TextTarget {
                    FileTextTargetKind::string_register,
                    allocate_string_register(),
                    1U,
                    *binding->object,
                };
            }
            return std::nullopt;
        }
        const auto binding = hir_runtime_binding(
            *declaration_id, hir_process_scope_, true);
        if (!binding || binding->width == 0U
            || binding->width
                > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        if (binding->kind == HirRuntimeBindingKind::local
            && binding->local) {
            return TextTarget {
                FileTextTargetKind::packed_register,
                *binding->local,
                static_cast<std::uint32_t>(binding->width),
                std::nullopt,
            };
        }
        if (binding->signal
            && !hir_read_only_signal(*binding->signal)) {
            return TextTarget {
                FileTextTargetKind::packed_signal,
                *hir_identity_signal(binding->signal, "file target"),
                static_cast<std::uint32_t>(binding->width),
                std::nullopt,
            };
        }
        return std::nullopt;
    };

    if (call.system_tf == support::SystemTf::test_plusargs
        || call.system_tf == support::SystemTf::value_plusargs) {
        const auto value_query = call.system_tf == support::SystemTf::value_plusargs;
        const auto expected_operands = value_query ? 2U : 1U;
        if (call.operands.size() != expected_operands
            || call.operands.empty()
            || !hir_text_operand(
                call.operands.front(), hir_process_scope_)) {
            return fail("FSIM-ELAB-SVCLI-001",
                call.text
                    + (value_query
                            ? " requires a format string and writable target"
                            : " requires one string expression"));
        }
        if (!value_query) {
            const auto query = lower_hir_text_value(call.operands.front());
            if (!query) {
                return std::nullopt;
            }
            const auto destination = allocate_register(
                32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(PlusArgSelect {
                destination, *query, std::nullopt, false });
            return finish(destination);
        }

        // A user string that is not a literal is parsed as it executes
        // (IEEE 1800-2017 21.6).
        const auto format = specialized_hir_unit_->find_expression(
            call.operands.front());
        const bool literal_format = format && format->systemverilog != nullptr
            && format->systemverilog->kind
                == semantic::sv::ExpressionKind::string_literal
            && format->systemverilog->decoded_string;
        frontend::ParsedInputFormat parsed;
        if (literal_format) {
            parsed = frontend::parse_input_format(
                *format->systemverilog->decoded_string);
            if (!parsed.valid || parsed.conversions.size() != 1U
                || parsed.conversions.front().suppress) {
                return fail("FSIM-ELAB-SVCLI-002",
                    "$value$plusargs format must contain exactly one "
                    "assignment conversion");
            }
            const auto parsed_format = parsed.conversions.front().format;
            if (parsed_format == frontend::InputScanFormat::Unformatted2
                || parsed_format == frontend::InputScanFormat::Unformatted4) {
                return fail("FSIM-ELAB-SVCLI-002",
                    "$value$plusargs does not accept unformatted %u or %z "
                    "conversions");
            }
            if (parsed_format == frontend::InputScanFormat::Hierarchy) {
                return fail("FSIM-ELAB-SVCLI-002",
                    "$value$plusargs does not accept %m");
            }
            if (parsed_format == frontend::InputScanFormat::Time) {
                return fail("FSIM-ELAB-SVCLI-002",
                    "$value$plusargs does not support %t");
            }
        }

        const auto target_id = call.operands[1];
        const auto target_declaration = hir_target_declaration(target_id);
        // A class property target (8.5) is scanned into a copy of its value,
        // which is stored back whether or not a plusarg matched.
        std::optional<RegisterId> packed_copy;
        std::optional<StringRegisterId> string_copy;
        if (!target_declaration) {
            if (const auto property
                = hir_class_property_profile(target_id, true);
                property && property->writable
                && hir_expression_is_string(target_id, hir_process_scope_)) {
                string_copy = lower_hir_string_expression(target_id);
            } else if (hir_class_property_profile(target_id)
                || hir_class_property_member(target_id)
                || hir_class_property_select_path(target_id)) {
                if (const auto width
                    = hir_expression_width(target_id, hir_process_scope_);
                    width && *width != 0U
                    && *width <= std::numeric_limits<std::uint32_t>::max()) {
                    packed_copy = lower_hir_expression(target_id, *width);
                }
            }
            if (!string_copy && !packed_copy) {
                return fail("FSIM-ELAB-SVCLI-003",
                    "$value$plusargs target must be a direct writable "
                    "packed or string variable");
            }
        }
        InputScanConversion conversion;
        if (literal_format) {
            const auto& parsed_conversion = parsed.conversions.front();
            conversion.prefix = parsed_conversion.prefix;
            conversion.format = runtime_input_format(parsed_conversion.format);
            conversion.maximum_characters
                = parsed_conversion.maximum_characters;
        }
        if (const auto string_binding = string_copy
                ? std::optional { HirStringBinding {
                      semantic::DeclarationId { },
                      HirStringBindingKind::local, { }, *string_copy,
                      std::nullopt } }
                : hir_string_binding(
                      *target_declaration, hir_process_scope_, true)) {
            // A run-time format's conversion is a placeholder this target
            // accepts until the format is parsed.
            if (!literal_format) {
                conversion.format = InputScanFormat::string;
            }
            InputScanTarget string_target;
            string_target.kind = InputScanTargetKind::string_register;
            if (!input_scan_target_accepts(string_target, conversion.format)) {
                return fail("FSIM-ELAB-SVCLI-003",
                    "$value$plusargs numeric conversion requires a packed "
                    "target");
            }
            if (!set_hir_string_scan_target(
                    conversion.target, *string_binding)) {
                return fail("FSIM-ELAB-SVCLI-003",
                    "$value$plusargs string target is read-only");
            }
        } else {
            auto binding = packed_copy
                ? std::optional<HirRuntimeBinding> { }
                : hir_runtime_binding(
                      *target_declaration, hir_process_scope_, true);
            if (packed_copy) {
                binding.emplace();
                binding->kind = HirRuntimeBindingKind::local;
                binding->local = *packed_copy;
                binding->width = register_width(*packed_copy);
                binding->domain = register_domain(*packed_copy);
            }
            if (!binding || binding->width == 0U
                || binding->width
                    > std::numeric_limits<std::uint32_t>::max()) {
                return fail("FSIM-ELAB-SVCLI-003",
                    "$value$plusargs target has no writable packed "
                    "storage");
            }
            const auto kind = hir_systemverilog_scalar_kind(target_id);
            conversion.target.width = static_cast<std::uint32_t>(
                binding->width);
            conversion.target.scalar_kind = kind;
            conversion.target.two_state
                = kind != frontend::SystemVerilogScalarKind::None
                || binding->domain == frontend::ValueDomain::Bit2;
            if (!literal_format) {
                conversion.format = frontend::is_real_scalar_kind(kind)
                    ? InputScanFormat::real
                    : kind == frontend::SystemVerilogScalarKind::Chandle
                    ? InputScanFormat::hexadecimal
                    : InputScanFormat::decimal;
            }
            if (!input_scan_target_accepts(
                    conversion.target, conversion.format)) {
                return fail("FSIM-ELAB-SVCLI-003",
                    "$value$plusargs conversion is incompatible with the "
                    "target type");
            }
            if (!set_hir_packed_scan_target(
                    conversion.target, *binding)) {
                return fail("FSIM-ELAB-SVCLI-003",
                    "$value$plusargs target is read-only");
            }
        }

        std::optional<StringRegisterId> query;
        if (literal_format) {
            query = allocate_string_register();
            process_.operations.emplace_back(LoadStringConstant {
                *query, parsed.conversions.front().prefix });
        } else {
            query = lower_hir_text_value(call.operands.front());
            if (!query) {
                return std::nullopt;
            }
        }
        const auto selected = allocate_string_register();
        const auto found = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(PlusArgSelect {
            found, *query, selected, !literal_format });
        const auto scanned = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        FileScan scan {
            scanned,
            0U,
            selected,
            true,
            { std::move(conversion) },
            parsed.trailing_text,
        };
        if (!literal_format) {
            scan.runtime_format = *query;
        }
        scan.plusarg_value = true;
        process_.operations.emplace_back(std::move(scan));
        if (string_copy
            && !lower_hir_class_string_property_write(target_id, *string_copy)) {
            return std::nullopt;
        }
        if (packed_copy && !lower_hir_packed_copy_out(target_id, *packed_copy)) {
            return std::nullopt;
        }
        // The result tells whether a plusarg matched, whatever the
        // conversion stored (IEEE 1800-2017 21.6).
        return expected_width != 0U && expected_width != 32U
            ? std::optional { resize_register(found, expected_width, false) }
            : std::optional { found };
    }

    if (call.system_tf == support::SystemTf::fopen) {
        if (call.operands.empty() || call.operands.size() > 2U
            || !hir_filename_operand(
                call.operands.front(), hir_process_scope_)
            || (call.operands.size() == 2U
                && !hir_expression_is_string(
                    call.operands.back(), hir_process_scope_))) {
            return fail("FSIM-ELAB-SVFILE-003",
                "$fopen requires a byte-string filename and optional mode");
        }
        const auto path = lower_hir_filename(call.operands.front());
        const bool multichannel = call.operands.size() != 2U;
        const auto mode = multichannel
            ? std::optional<StringRegisterId> { }
            : lower_hir_string_expression(call.operands.back());
        if (!path || (!multichannel && !mode)) {
            return std::nullopt;
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(FileOpen { destination, *path,
            mode.value_or(StringRegisterId { }), std::nullopt, false,
            multichannel });
        return finish(destination);
    }
    if (call.system_tf == support::SystemTf::fgets) {
        if (call.operands.size() != 2U) {
            return fail("FSIM-ELAB-SVFILE-004",
                "$fgets requires a target and integer handle");
        }
        const auto target = text_target(call.operands[0]);
        const auto handle = lower_integer(call.operands[1]);
        if (!target || !handle) {
            return fail("FSIM-ELAB-SVFILE-002",
                "$fgets target must be a writable packed or string variable");
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        FileReadLine operation {
            destination, *handle, target->id, 0U, FileReadKind::line
        };
        operation.target_kind = target->kind;
        operation.target_width = target->width;
        process_.operations.emplace_back(operation);
        if (target->copied_object) {
            process_.operations.emplace_back(WriteStringObject {
                *target->copied_object, target->id });
        }
        return finish(destination);
    }
    if (call.system_tf == support::SystemTf::fgetc || call.system_tf == support::SystemTf::feof
        || call.system_tf == support::SystemTf::ftell || call.system_tf == support::SystemTf::rewind) {
        if (call.operands.size() != 1U) {
            return fail("FSIM-ELAB-SVFILE-009",
                call.text + " requires one integer handle");
        }
        const auto handle = lower_integer(call.operands.front());
        if (!handle) {
            return fail("FSIM-ELAB-SVFILE-001",
                call.text + " handle must be an integer expression");
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        if (call.system_tf == support::SystemTf::fgetc) {
            process_.operations.emplace_back(FileReadLine {
                destination, *handle, 0U, 0U, FileReadKind::character });
        } else if (call.system_tf == support::SystemTf::feof) {
            process_.operations.emplace_back(FileEndOfFile {
                destination, *handle });
        } else {
            process_.operations.emplace_back(FilePosition {
                destination,
                *handle,
                0U,
                0U,
                call.system_tf == support::SystemTf::ftell
                    ? FilePositionKind::tell
                    : FilePositionKind::rewind,
            });
        }
        return finish(destination);
    }
    if (call.system_tf == support::SystemTf::ungetc) {
        if (call.operands.size() != 2U) {
            return fail("FSIM-ELAB-SVFILE-010",
                "$ungetc requires a character and integer handle");
        }
        const auto character = lower_integer(call.operands[0]);
        const auto handle = lower_integer(call.operands[1]);
        if (!character || !handle) {
            return std::nullopt;
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(FileReadLine {
            destination, *handle, 0U, *character, FileReadKind::unget });
        return finish(destination);
    }
    if (call.system_tf == support::SystemTf::ferror) {
        if (call.operands.size() != 2U) {
            return fail("FSIM-ELAB-SVFILE-006",
                "$ferror requires an integer handle and writable target");
        }
        const auto handle = lower_integer(call.operands[0]);
        const auto target = text_target(call.operands[1]);
        if (!handle || !target) {
            return fail("FSIM-ELAB-SVFILE-002",
                "$ferror target must be a writable packed or string variable");
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(FileErrorStatus {
            destination, *handle, target->id,
            target->kind, target->width,
        });
        if (target->copied_object) {
            process_.operations.emplace_back(WriteStringObject {
                *target->copied_object, target->id });
        }
        return finish(destination);
    }
    if (call.system_tf == support::SystemTf::fseek) {
        if (call.operands.size() != 3U) {
            return fail("FSIM-ELAB-SVFILE-015",
                "$fseek requires handle, offset, and origin expressions");
        }
        const auto handle = lower_integer(call.operands[0]);
        const auto offset = lower_integer(call.operands[1]);
        const auto origin = lower_integer(call.operands[2]);
        if (!handle || !offset || !origin) {
            return fail("FSIM-ELAB-SVFILE-015",
                "$fseek arguments must be integral expressions");
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(FilePosition {
            destination, *handle, convert_to_two_state(*offset),
            convert_to_two_state(*origin), FilePositionKind::seek });
        return finish(destination);
    }

    if (call.system_tf == support::SystemTf::fscanf || call.system_tf == support::SystemTf::sscanf) {
        const auto string_source = call.system_tf == support::SystemTf::sscanf;
        if (call.operands.size() < 2U) {
            return fail("FSIM-ELAB-SVFILE-011",
                call.text + " requires source, literal format, and targets");
        }
        const auto source_expression
            = specialized_hir_unit_->find_expression(call.operands[0]);
        const auto source_kind
            = hir_systemverilog_scan_value_kind(call.operands[0]);
        const bool packed_integral_source
            = source_kind
                == HirSystemVerilogScanValueKind::packed_integral;
        const bool string_source_value
            = source_kind == HirSystemVerilogScanValueKind::string
            || packed_integral_source
            || (source_expression
                && source_expression->systemverilog != nullptr
                && source_expression->systemverilog->kind
                    == semantic::sv::ExpressionKind::string_literal);
        const bool unknown_integral_format = string_source
            && string_source_value
            && hir_sscanf_unknown_integral_format(
                *specialized_hir_unit_, call)
            && hir_sscanf_unknown_format_simple_source(
                *specialized_hir_unit_, call);
        const auto format = specialized_hir_unit_->find_expression(
            call.operands[1]);
        if ((!format || format->systemverilog == nullptr
                || format->systemverilog->kind
                    != semantic::sv::ExpressionKind::string_literal
                || !format->systemverilog->decoded_string)
            && !unknown_integral_format) {
            return fail("FSIM-ELAB-SVFILE-011",
                call.text + " format must be a string literal");
        }
        if (unknown_integral_format) {
            // IEEE 1800-2017 21.3.4.3 requires EOF for an unknown bit in
            // the format; no scan target is assigned.
            const auto destination = load_constant(
                unsigned_value(std::numeric_limits<std::uint32_t>::max(), 32U),
                frontend::ValueDomain::Bit2);
            return finish(destination);
        }
        const auto parsed = frontend::parse_input_format(
            *format->systemverilog->decoded_string);
        // A format without conversions assigns nothing: `$sscanf("x", "")`
        // is 0 (IEEE 1800-2017 21.3.4.3).
        if ((string_source || parsed.trailing_text.empty()) && parsed.valid
            && parsed.conversions.empty() && call.operands.size() == 2U) {
            const auto destination = load_constant(
                unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
            return finish(destination);
        }
        const auto required = static_cast<std::size_t>(std::ranges::count_if(
            parsed.conversions,
            [](const auto& conversion) { return !conversion.suppress; }));
        if (!parsed.valid || parsed.conversions.empty()
            || parsed.conversions.size() > 64U
            || required != call.operands.size() - 2U) {
            return fail("FSIM-ELAB-SVFILE-011",
                call.text + " has an invalid or target-mismatched format");
        }
        FileScan operation;
        operation.string_source = string_source;
        if (std::ranges::any_of(parsed.conversions,
                [](const auto& conversion) {
                    return conversion.format
                        == frontend::InputScanFormat::Time;
                })) {
            operation.time_unit_femtoseconds
                = hir_time_unit_femtoseconds();
        }
        if (std::ranges::any_of(
                parsed.conversions,
                [](const auto& conversion) {
                    return conversion.format
                        == frontend::InputScanFormat::Hierarchy;
                })) {
            operation.hierarchy_path = hir_scope_hierarchy();
        }
        if (string_source) {
            auto source = lower_hir_string_expression(call.operands[0]);
            // Verilog packed strings are integral vectors whose rightmost
            // character occupies the least-significant byte (IEEE 1800-2017
            // 21.3.4.3). Convert once before any scan destination is written.
            if (!source) {
                const auto operand = call.operands[0];
                const auto width = hir_expression_width(
                    operand, hir_process_scope_);
                const auto domain = hir_expression_domain(
                    operand, hir_process_scope_);
                const auto kind = hir_systemverilog_scalar_kind(operand);
                if (width && *width != 0U && domain
                    && !frontend::is_real_scalar_kind(kind)
                    && kind != frontend::SystemVerilogScalarKind::Chandle
                    && (*domain == frontend::ValueDomain::Bit2
                        || *domain == frontend::ValueDomain::Logic4
                        || *domain == frontend::ValueDomain::Integer)) {
                    if (const auto packed = lower_hir_expression(operand, *width)) {
                        source = allocate_string_register();
                        process_.operations.emplace_back(
                            LoadStringConstant { *source, std::string { } });
                        auto format_packed = hir_format_packed(
                            *source, *packed, *width, OutputFormat::string);
                        format_packed.suppress_leading_zero = true;
                        process_.operations.emplace_back(format_packed);
                    }
                }
            }
            if (!source) {
                return fail("FSIM-ELAB-SVFILE-011",
                    "$sscanf source must be a string or packed integral expression");
            }
            operation.source = *source;
        } else {
            const auto handle = lower_integer(call.operands[0]);
            if (!handle) {
                return fail("FSIM-ELAB-SVFILE-011",
                    "$fscanf source must be an integer file handle");
            }
            operation.handle = *handle;
        }
        std::size_t target_index = 2U;
        std::vector<std::pair<semantic::ExpressionId, RegisterId>>
            selected_scan_targets;
        for (const auto& parsed_conversion : parsed.conversions) {
            InputScanConversion conversion;
            conversion.prefix = parsed_conversion.prefix;
            conversion.format = runtime_input_format(
                parsed_conversion.format);
            conversion.maximum_characters
                = parsed_conversion.maximum_characters;
            conversion.suppress = parsed_conversion.suppress;
            if (conversion.suppress) {
                operation.conversions.push_back(std::move(conversion));
                continue;
            }
            const auto target_id = call.operands[target_index++];
            const auto target_declaration = hir_target_declaration(target_id);
            if (!target_declaration) {
                return fail("FSIM-ELAB-SVFILE-012",
                    "scan targets must be direct writable variables");
            }
            if (const auto string_binding = hir_string_binding(
                    *target_declaration, hir_process_scope_, true)) {
                if (!text_input_format(parsed_conversion.format)) {
                    return fail("FSIM-ELAB-SVFILE-012",
                        "numeric scan conversions require a packed target");
                }
                if (!set_hir_string_scan_target(
                        conversion.target, *string_binding)) {
                    return fail("FSIM-ELAB-SVFILE-012",
                        "scan string target is read-only");
                }
            } else if (const auto target_expression
                = specialized_hir_unit_->find_expression(target_id);
                target_expression
                && target_expression->systemverilog != nullptr
                && target_expression->systemverilog->kind
                    != semantic::sv::ExpressionKind::name) {
                // A selected target (`v[i]`, `x[7:0]`, `s.m`) scans into a
                // copy of its value that is written back afterwards, so an
                // unconverted target keeps its value (21.3.4.3).
                const auto width = hir_expression_width(
                    target_id, hir_process_scope_);
                if (!width || *width == 0U
                    || *width > std::numeric_limits<std::uint32_t>::max()) {
                    return fail("FSIM-ELAB-SVFILE-012",
                        "scan target has no writable packed storage");
                }
                const auto copy = lower_hir_expression(target_id, *width);
                if (!copy) {
                    return fail("FSIM-ELAB-SVFILE-012",
                        "scan target has no writable packed storage");
                }
                conversion.target.width = static_cast<std::uint32_t>(*width);
                conversion.target.scalar_kind
                    = expression_scalar_kind(target_id);
                conversion.target.two_state
                    = conversion.target.scalar_kind
                        != frontend::SystemVerilogScalarKind::None
                    || register_domain(*copy) == frontend::ValueDomain::Bit2;
                conversion.target.kind = InputScanTargetKind::packed_register;
                conversion.target.id = *copy;
                selected_scan_targets.emplace_back(target_id, *copy);
            } else {
                const auto binding = hir_runtime_binding(
                    *target_declaration, hir_process_scope_, true);
                if (!binding || binding->width == 0U
                    || binding->width
                        > std::numeric_limits<std::uint32_t>::max()) {
                    return fail("FSIM-ELAB-SVFILE-012",
                        "scan target has no writable packed storage");
                }
                conversion.target.width = static_cast<std::uint32_t>(
                    binding->width);
                conversion.target.scalar_kind
                    = expression_scalar_kind(target_id);
                conversion.target.two_state
                    = conversion.target.scalar_kind
                        != frontend::SystemVerilogScalarKind::None
                    || binding->domain == frontend::ValueDomain::Bit2;
                if (!set_hir_packed_scan_target(
                        conversion.target, *binding)) {
                    return fail("FSIM-ELAB-SVFILE-012",
                        "scan target is read-only");
                }
            }
            operation.conversions.push_back(std::move(conversion));
        }
        operation.trailing_text = parsed.trailing_text;
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        operation.destination = destination;
        process_.operations.emplace_back(std::move(operation));
        for (const auto& [target, copy] : selected_scan_targets) {
            if (!lower_hir_output_actual_write(target, copy)) {
                return fail("FSIM-ELAB-SVFILE-012",
                    "scan target has no writable packed storage");
            }
        }
        return finish(destination);
    }

    if (call.system_tf == support::SystemTf::fread) {
        if (call.operands.size() < 2U || call.operands.size() > 4U) {
            return fail("FSIM-ELAB-SVFILE-013",
                "$fread requires target, handle, and optional start/count");
        }
        FileBinaryRead operation;
        const auto target_id = call.operands.front();
        const auto object = hir_file_container_target(target_id);
        if (object && !object->read_only
            && static_cast<std::size_t>(object->object)
                < design_.container_object_info_.size()) {
            const auto& type
                = design_.container_object_info_[object->object].type;
            const auto width = container_packed_element_width(type);
            if (!type.fixed || !width
                || *width > std::numeric_limits<std::uint32_t>::max()) {
                return fail("FSIM-ELAB-SVFILE-014",
                    "$fread memory target must have fixed packed elements");
            }
            operation.target_kind = FileBinaryTargetKind::container_object;
            operation.target = object->object;
            operation.width = static_cast<std::uint32_t>(*width);
            operation.two_state = type.two_state;
            operation.scalar_kind = type.scalar_kind;
        } else {
            const auto declaration_id = hir_target_declaration(target_id);
            const auto binding = declaration_id
                ? hir_runtime_binding(
                    *declaration_id, hir_process_scope_, true)
                : std::nullopt;
            if (!binding || call.operands.size() != 2U
                || binding->width == 0U
                || binding->width
                    > std::numeric_limits<std::uint32_t>::max()) {
                return fail("FSIM-ELAB-SVFILE-014",
                    "$fread target must be a writable packed value or memory");
            }
            operation.width = static_cast<std::uint32_t>(binding->width);
            operation.scalar_kind = expression_scalar_kind(target_id);
            operation.two_state = operation.scalar_kind
                    != frontend::SystemVerilogScalarKind::None
                || binding->domain == frontend::ValueDomain::Bit2;
            if (binding->kind == HirRuntimeBindingKind::local
                && binding->local) {
                operation.target_kind
                    = FileBinaryTargetKind::packed_register;
                operation.target = *binding->local;
            } else if (binding->signal
                && !hir_read_only_signal(*binding->signal)) {
                operation.target_kind
                    = FileBinaryTargetKind::packed_signal;
                operation.target = *hir_identity_signal(binding->signal, "file target");
            } else {
                return fail("FSIM-ELAB-SVFILE-014",
                    "$fread target is read-only");
            }
        }
        const auto handle = lower_integer(call.operands[1]);
        if (!handle) {
            return fail("FSIM-ELAB-SVFILE-013",
                "$fread handle must be an integer expression");
        }
        operation.handle = *handle;
        if (call.operands.size() >= 3U) {
            const auto start = lower_integer(call.operands[2]);
            if (!start) {
                return std::nullopt;
            }
            operation.start = *start;
            operation.has_start = true;
        }
        if (call.operands.size() == 4U) {
            const auto count = lower_integer(call.operands[3]);
            if (!count) {
                return std::nullopt;
            }
            operation.count = *count;
            operation.has_count = true;
        }
        const auto destination = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        operation.destination = destination;
        process_.operations.emplace_back(std::move(operation));
        return finish(destination);
    }
    return std::nullopt;
}

std::optional<semantic::DeclarationId> Lowerer::hir_vhdl_file_object(
    const semantic::ExpressionId expression) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    // An object alias of a file denotes that file (IEEE 1076-2008 6.6.2).
    auto declaration = hir_target_declaration(expression);
    std::unordered_set<std::uint32_t> visited;
    while (declaration && visited.insert(declaration->value()).second) {
        const auto record = specialized_hir_unit_->find_declaration(
            *declaration);
        if (!record || record->vhdl == nullptr) {
            return std::nullopt;
        }
        if (record->vhdl->form == semantic::vhdl::DeclarationForm::alias) {
            declaration = hir_vhdl_alias_object(*declaration);
            continue;
        }
        if (record->vhdl->form == semantic::vhdl::DeclarationForm::file
            || record->vhdl->object_class
                == semantic::vhdl::ObjectClass::file) {
            return declaration;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

bool Lowerer::hir_vhdl_standard_output_file(
    const semantic::ExpressionId expression) const
{
    const auto declared = hir_vhdl_file_object(expression);
    if (!declared) {
        return false;
    }
    // A file opened on STD_OUTPUT, the logical name std.textio gives
    // OUTPUT, is that same host file (IEEE 1076-2008 16.4).
    const auto file = specialized_hir_unit_->find_declaration(*declared);
    if (file && file->vhdl != nullptr
        && semantic::vhdl_native_is(*file->vhdl,
            semantic::VhdlNativePackage::std_textio,
            semantic::VhdlNativeName::output)) {
        return true;
    }
    if (!file || file->vhdl == nullptr
        || file->vhdl->form != semantic::vhdl::DeclarationForm::file
        || !file->vhdl->initializer) {
        return false;
    }
    return hir_vhdl_standard_output_logical_name(*file->vhdl->initializer);
}

bool Lowerer::hir_vhdl_standard_output_logical_name(
    const semantic::ExpressionId logical_name) const
{
    // The host file logical name (IEEE 1076-2008 5.5.2, 16.4).
    const auto value
        = specialized_hir_unit_->evaluate_string_expression(logical_name);
    return value && *value == "STD_OUTPUT";
}

bool Lowerer::hir_vhdl_standard_input_logical_name(
    const semantic::ExpressionId logical_name) const
{
    // The host file logical name of the host standard input, the one
    // std.textio gives INPUT (IEEE 1076-2008 5.5.2, 16.4).
    const auto value
        = specialized_hir_unit_->evaluate_string_expression(logical_name);
    return value && *value == "STD_INPUT";
}

bool Lowerer::lower_hir_vhdl_file_statement(
    const semantic::StatementId statement_id)
{
    const auto statement = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_statement(statement_id)
        : std::nullopt;
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::procedure_call) {
        return false;
    }
    hir_vhdl_line_native_actuals_.clear();
    const auto& call = *statement->vhdl;
    // A declared callee is a native STD.TEXTIO, IEEE.STD_LOGIC_1164 or
    // IEEE.STD_LOGIC_TEXTIO procedure (an alias such as SWRITE or BREAD
    // denotes its target) or an ordinary procedure; the predefined file
    // operations (IEEE 1076-2019 5.5.2) have no declaration.
    FileProcedure name;
    bool predefined { };
    const semantic::VhdlNativeIntrinsic* native { };
    if (call.resolved_procedure) {
        native = file_native_declaration(
            *specialized_hir_unit_, *call.resolved_procedure);
        name = file_native_procedure(native);
    } else if (call.predefined_operation
        != semantic::vhdl::PredefinedOperation::none) {
        name = file_predefined_procedure(call.predefined_operation);
        predefined = true;
    } else {
        // Neither stored identity (is_hir_vhdl_file_statement): no file
        // operation (gate BD2 E8: never decided by spelling).
        name = FileProcedure::none;
    }
    if (name == FileProcedure::none) {
        return false;
    }
    // The Synopsys STD_LOGIC_TEXTIO procedures (its own native declarations,
    // by identity: the VHDL-2008 package's aliases denote the 1164
    // procedures) follow that package's body, not the 1164 or STD.TEXTIO
    // semantics (third_party/synopsys-ieee/std_logic_textio.vhdl).
    const bool synopsys_textio = native != nullptr
        && native->kind == semantic::VhdlNativeKind::procedure
        && native->package_id
            == semantic::VhdlNativePackage::ieee_std_logic_textio;
    if (predefined
        && call.resolved_formals.size() != call.procedure_arguments.size()) {
        throw std::logic_error(
            "predefined file operation call has no stored formals");
    }
    // The procedure for diagnostics: a native one's designator (an alias
    // names its target), else the call's spelling (canonical form).
    const auto called_name = native != nullptr
        ? semantic::vhdl_native_designator(*native)
        : vhdl_simple_name(call.procedure.canonical.empty()
                  ? call.procedure.spelling
                  : call.procedure.canonical);
    const auto span = hir_source_span(call.source);
    const auto fail = [&](std::string code, std::string message) {
        report(std::move(code), std::move(message), span);
        return true;
    };
    const auto actual = [&](const std::string_view formal,
                            const std::size_t position)
        -> std::optional<semantic::ExpressionId> {
        if (predefined) {
            // The implicit profile's formal order (file_operations of the
            // typing, IEEE 1076-2019 5.5.2): `position` is the stored
            // position of the formal, whatever the association's form.
            for (std::size_t index { };
                index < call.procedure_arguments.size(); ++index) {
                if (call.resolved_formals[index] == position) {
                    return call.procedure_arguments[index].actual;
                }
            }
            return std::nullopt;
        }
        std::size_t positional { };
        for (const auto& association : call.procedure_arguments) {
            if (association.formal) {
                const auto formal_name = association.formal->text();
                if (vhdl_simple_name(formal_name) == formal) {
                    return association.actual;
                }
                continue;
            }
            if (positional++ == position) {
                return association.actual;
            }
        }
        return std::nullopt;
    };
    const auto runtime_binding = [&](const semantic::ExpressionId value)
        -> std::optional<HirRuntimeBinding> {
        const auto declaration = hir_target_declaration(value);
        return declaration
            ? hir_runtime_binding(
                  *declaration, hir_process_scope_, true)
            : std::nullopt;
    };
    const auto string_binding = [&](const semantic::ExpressionId value)
        -> std::optional<HirStringBinding> {
        const auto declaration = hir_target_declaration(value);
        return declaration
            ? hir_string_binding(
                  *declaration, hir_process_scope_, true)
            : std::nullopt;
    };
    const auto file_binding = [&](const semantic::ExpressionId value)
        -> std::optional<HirRuntimeBinding> {
        const auto declaration_id = hir_vhdl_file_object(value);
        const auto declaration = declaration_id
            ? specialized_hir_unit_->find_declaration(*declaration_id)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr
            || (declaration->vhdl->form
                    != semantic::vhdl::DeclarationForm::file
                && declaration->vhdl->object_class
                    != semantic::vhdl::ObjectClass::file)) {
            return std::nullopt;
        }
        return hir_runtime_binding(
            *declaration_id, hir_process_scope_, true);
    };
    const auto file_actual = [&](const std::size_t position)
        -> std::optional<std::pair<semantic::ExpressionId,
            HirRuntimeBinding>> {
        const auto expression = actual("f", position);
        const auto binding = expression
            ? file_binding(*expression)
            : std::nullopt;
        return expression && binding && binding->local
            ? std::optional { std::pair { *expression, *binding } }
            : std::nullopt;
    };
    const auto file_element_subtype = [&](const semantic::ExpressionId value)
        -> std::optional<semantic::vhdl::SubtypeIndication> {
        // The file type of a predefined operation is stored on the call
        // (Statement::predefined_operation_type, the base type of operand 0).
        if (predefined
            && call.predefined_operation_type.kind
                == semantic::vhdl::TypeIdentity::Kind::declared) {
            const auto stored = specialized_hir_unit_->find_type(
                call.predefined_operation_type.declared);
            if (stored && stored->vhdl != nullptr
                && stored->vhdl->form == semantic::vhdl::TypeForm::file
                && stored->vhdl->element_subtype) {
                return hir_effective_vhdl_subtype(
                    *stored->vhdl->element_subtype);
            }
        }
        const auto declaration_id = hir_vhdl_file_object(value);
        const auto declaration = declaration_id
            ? specialized_hir_unit_->find_declaration(*declaration_id)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->subtype) {
            return std::nullopt;
        }
        const auto subtype = hir_effective_vhdl_subtype(
            *declaration->vhdl->subtype);
        if (!subtype || !subtype->type_mark.target.valid()) {
            return std::nullopt;
        }
        const auto type = specialized_hir_unit_->find_type(
            subtype->type_mark.target);
        if (!type || type->vhdl == nullptr
            || type->vhdl->form != semantic::vhdl::TypeForm::file
            || !type->vhdl->element_subtype) {
            return std::nullopt;
        }
        return hir_effective_vhdl_subtype(
            *type->vhdl->element_subtype);
    };
    const auto standard_text_file = [&](const semantic::ExpressionId value) {
        const auto declaration_id = hir_vhdl_file_object(value);
        const auto declaration = declaration_id
            ? specialized_hir_unit_->find_declaration(*declaration_id)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->subtype) {
            return false;
        }
        const auto subtype = hir_effective_vhdl_subtype(
            *declaration->vhdl->subtype);
        return subtype
            && is_textio_text_type(
                *specialized_hir_unit_, subtype->type_mark.target);
    };
    // READLINE, WRITELINE and TEE take a file of std.textio.TEXT (IEEE
    // 1076-2019 16.4); a file type declared `is file of string` is another
    // type (5.5.1) and matches none of them.
    const auto textio_text_file = [&](const semantic::ExpressionId value) {
        const auto declaration_id = hir_vhdl_file_object(value);
        const auto declaration = declaration_id
            ? specialized_hir_unit_->find_declaration(*declaration_id)
            : std::nullopt;
        return declaration && declaration->vhdl != nullptr
            && declaration->vhdl->subtype
            && declaration->vhdl->subtype->provided_type
                == semantic::vhdl::ProvidedType::textio_text;
    };
    const auto standard_output = [&](const semantic::ExpressionId value) {
        return hir_vhdl_standard_output_file(value);
    };
    enum class TextioScalarClass : std::uint8_t {
        unsupported,
        integer,
        boolean,
        bit,
        bit_vector,
        character,
        real,
        string,
        // STD_ULOGIC and STD_ULOGIC_VECTOR with their subtypes: the
        // IEEE 1164 TextIO subprograms (IEEE 1076-2019 16.7).
        logic9_scalar,
        logic9_vector,
    };
    // The nearest native type of IEEE.STD_LOGIC_1164 on the subtype chain:
    // STD_ULOGIC, STD_LOGIC and their ordinary subtypes (X01, UX01, ...)
    // are scalars; STD_ULOGIC_VECTOR and STD_LOGIC_VECTOR are vectors.
    const auto logic9_class = [&](const semantic::TypeId type)
        -> std::optional<TextioScalarClass> {
        const auto* entry
            = semantic::vhdl_native_type_of(*specialized_hir_unit_, type);
        if (entry == nullptr
            || entry->package_id
                != semantic::VhdlNativePackage::ieee_std_logic_1164) {
            return std::nullopt;
        }
        switch (entry->name) {
        case semantic::VhdlNativeName::std_ulogic:
        case semantic::VhdlNativeName::std_logic:
            return TextioScalarClass::logic9_scalar;
        case semantic::VhdlNativeName::std_ulogic_vector:
        case semantic::VhdlNativeName::std_logic_vector:
            return TextioScalarClass::logic9_vector;
        default:
            return std::nullopt;
        }
    };
    const auto textio_scalar_class = [&](const semantic::ExpressionId value) {
        // A qualified expression of STD_ULOGIC or STD_LOGIC (`std_ulogic'('X')`)
        // is a STD_ULOGIC value, not a CHARACTER literal, whatever literal it
        // qualifies (IEEE 1076-2019 9.3.5).
        if (const auto qualified_expression
            = specialized_hir_unit_->find_expression(value);
            qualified_expression && qualified_expression->vhdl != nullptr
            && qualified_expression->vhdl->interpretation
                == semantic::vhdl::Interpretation::qualified) {
            if (const auto qualified_subtype
                = hir_vhdl_expression_subtype(value)) {
                if (const auto logic9
                    = logic9_class(qualified_subtype->type_mark.target)) {
                    return *logic9;
                }
            }
        }
        if (hir_expression_is_string(value, hir_process_scope_)) {
            return TextioScalarClass::string;
        }
        if (hir_vhdl_character_expression(value)) {
            return TextioScalarClass::character;
        }
        if (hir_systemverilog_scalar_kind(value)
            == frontend::SystemVerilogScalarKind::Real) {
            return TextioScalarClass::real;
        }
        const auto expression = specialized_hir_unit_->find_expression(
            value);
        if (expression && expression->vhdl != nullptr) {
            switch (expression->vhdl->kind) {
            case semantic::vhdl::ExpressionKind::integer_literal:
                return TextioScalarClass::integer;
            case semantic::vhdl::ExpressionKind::boolean_literal:
                return TextioScalarClass::boolean;
            case semantic::vhdl::ExpressionKind::logic_literal:
                return TextioScalarClass::bit;
            default:
                break;
            }
        }
        const auto subtype = hir_vhdl_expression_subtype(value);
        if (!subtype) {
            return TextioScalarClass::unsupported;
        }
        // The STD.STANDARD type typing gave the value (IEEE 1076-2008 12.5,
        // 16.3), else the provided type its subtype's mark denotes (12.3);
        // never a spelling.
        const auto standard = vhdl_value_standard_type(
            expression ? expression->vhdl : nullptr,
            hir_vhdl_standard_type(*subtype));
        switch (standard) {
        case support::StandardDeclaration::character:
            return TextioScalarClass::character;
        case support::StandardDeclaration::integer:
            return TextioScalarClass::integer;
        case support::StandardDeclaration::boolean:
            return TextioScalarClass::boolean;
        case support::StandardDeclaration::bit:
            return TextioScalarClass::bit;
        case support::StandardDeclaration::bit_vector:
            return TextioScalarClass::bit_vector;
        default:
            break;
        }
        if (const auto logic9 = logic9_class(subtype->type_mark.target)) {
            return *logic9;
        }
        // Another enumeration type has no TextIO image here.
        auto type_id = subtype->type_mark.target;
        std::unordered_set<std::uint32_t> visiting;
        while (type_id.valid()
            && visiting.insert(type_id.value()).second) {
            const auto type = specialized_hir_unit_->find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                break;
            }
            if (type->vhdl->form
                == semantic::vhdl::TypeForm::enumeration) {
                return TextioScalarClass::unsupported;
            }
            if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
                && type->vhdl->form
                    != semantic::vhdl::TypeForm::alias) {
                break;
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        return subtype->domain == semantic::vhdl::ValueDomain::integer
            ? TextioScalarClass::integer
            : subtype->domain == semantic::vhdl::ValueDomain::boolean
            ? TextioScalarClass::boolean
            : subtype->domain == semantic::vhdl::ValueDomain::bit2
                    && subtype->executable_width
                    && *subtype->executable_width == 1U
            ? TextioScalarClass::bit
            : TextioScalarClass::unsupported;
    };

    const auto output_handle = [&] {
        const auto handle = load_constant(
            unsigned_value(1U, 32U), frontend::ValueDomain::Bit2);
        return handle;
    };
    // VHDL-2008 FLUSH (5.5.2) writes out buffered data of an open file.
    if (name == FileProcedure::flush) {
        const auto target = actual("f", 0U);
        if (call.procedure_arguments.size() == 1U && target
            && standard_output(*target)) {
            process_.operations.emplace_back(
                FileFlush { output_handle(), false });
            return true;
        }
        const auto file = file_actual(0U);
        if (call.procedure_arguments.size() != 1U || !file) {
            return fail("FSIM-ELAB-VHFILE-005",
                "VHDL file operation requires a whole file object");
        }
        process_.operations.emplace_back(
            FileFlush { *file->second.local, false });
        return true;
    }
    if (name == FileProcedure::readline || name == FileProcedure::writeline || name == FileProcedure::tee) {
        const auto line = actual("l", 1U);
        const auto line_local = line ? string_binding(*line) : std::nullopt;
        // READLINE, WRITELINE and TEE leave L a new line (16.4).
        if (line) {
            hir_vhdl_line_native_actuals_.push_back(*line);
        }
        // IEEE 1076-2008 16.4: std.textio.OUTPUT is the host standard
        // output, the runtime's multichannel stdout channel.
        if (const auto target = actual("f", 0U);
            name != FileProcedure::readline && target && standard_output(*target)
            && call.procedure_arguments.size() == 2U && line_local
            && line_local->local) {
            if (name == FileProcedure::tee) {
                process_.operations.emplace_back(FileWriteString {
                    output_handle(), *line_local->local, { }, { }, true,
                    false });
            }
            process_.operations.emplace_back(FileWriteString {
                output_handle(), *line_local->local, { }, { }, true, true });
            return true;
        }
        const auto file = file_actual(0U);
        const auto element_subtype = file
            ? file_element_subtype(file->first)
            : std::nullopt;
        if (call.procedure_arguments.size() != 2U || !file
            || !element_subtype
            || element_subtype->domain
                != semantic::vhdl::ValueDomain::string
            || !textio_text_file(file->first)
            || !line_local || !line_local->local) {
            return fail("FSIM-ELAB-VHTEXTIO-001",
                std::string { called_name }
                    + " requires a file of std.textio.TEXT and a writable "
                      "line object");
        }
        if (name == FileProcedure::readline) {
            const auto count = allocate_register(
                32U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(FileReadLine {
                count, *file->second.local, *line_local->local, 0U,
                FileReadKind::line, true });
        } else if (name == FileProcedure::tee) {
            // VHDL-2008 TEE (16.4) writes the line to the file and to
            // OUTPUT, then empties it like WRITELINE.
            process_.operations.emplace_back(FileWriteString {
                *file->second.local, *line_local->local,
                { }, { }, true, false });
            process_.operations.emplace_back(FileWriteString {
                output_handle(), *line_local->local,
                { }, { }, true, true });
        } else {
            process_.operations.emplace_back(FileWriteString {
                *file->second.local, *line_local->local,
                { }, { }, true, true });
        }
        return true;
    }

    // FILE_OPEN has two implicit procedures (5.5.2): (F, EXTERNAL_NAME,
    // OPEN_KIND) and (STATUS, F, EXTERNAL_NAME, OPEN_KIND), told apart by
    // PredefinedOperation::file_open and file_open_status; the stored formal
    // positions are those of the picked profile.
    bool status_form { };
    if (name == FileProcedure::file_open) {
        if (predefined) {
            status_form = call.predefined_operation
                == semantic::vhdl::PredefinedOperation::file_open_status;
        } else {
            // BD2 E6: a unit analysis did not type.
            status_form = call.procedure_arguments.size() == 4U
                || std::ranges::any_of(
                    call.procedure_arguments,
                    [](const semantic::vhdl::ProcedureAssociation& association) {
                        return association.formal
                            && vhdl_simple_name(
                                association.formal->canonical.empty()
                                    ? association.formal->spelling
                                    : association.formal->canonical)
                                == "status";
                    });
        }
    }
    const auto file = file_actual(status_form ? 1U : 0U);
    const bool positioning = name == FileProcedure::file_rewind || name == FileProcedure::file_seek
        || name == FileProcedure::file_truncate;
    if ((name == FileProcedure::file_open || name == FileProcedure::file_close || positioning)
        && !file) {
        return fail("FSIM-ELAB-VHFILE-005",
            "VHDL file operation requires a whole file object");
    }
    if (positioning) {
        // IEEE 1076-2019 5.5.2.
        const auto rewind = name == FileProcedure::file_rewind;
        const auto amount = rewind
            ? std::nullopt
            : actual(name == FileProcedure::file_seek ? "offset" : "size", 1U);
        const auto origin = rewind ? std::nullopt : actual("origin", 2U);
        if (rewind ? call.procedure_arguments.size() != 1U
                   : !amount || call.procedure_arguments.size() > 3U) {
            return fail("FSIM-ELAB-VHFILE-005",
                std::string { called_name }
                    + (rewind ? " requires exactly one file object"
                              : " requires a file object, an INTEGER, and "
                                "an optional FILE_ORIGIN_KIND"));
        }
        return lower_hir_vhdl_file_position(rewind
                    ? FilePositionKind::rewind
                    : name == FileProcedure::file_seek ? FilePositionKind::seek
                                          : FilePositionKind::truncate,
                   *file->second.local, file->first, amount, origin)
            .has_value();
    }
    if (name == FileProcedure::file_close) {
        if (call.procedure_arguments.size() != 1U) {
            return fail("FSIM-ELAB-VHFILE-006",
                "file_close requires exactly one file object");
        }
        // Closing a file that is not open has no effect (IEEE 1076-2008
        // 5.5.2).
        process_.operations.emplace_back(FileClose {
            *file->second.local, true, true });
        return true;
    }
    if (name == FileProcedure::file_open) {
        const auto path = actual(
            "external_name", status_form ? 2U : 1U);
        const auto kind = actual(
            "open_kind", status_form ? 3U : 2U);
        const auto minimum = status_form ? 3U : 2U;
        const auto maximum = status_form ? 4U : 3U;
        if (call.procedure_arguments.size() < minimum
            || call.procedure_arguments.size() > maximum || !path
            || !hir_expression_is_string(*path, hir_process_scope_)) {
            return fail("FSIM-ELAB-VHFILE-007",
                "file_open requires a file object, string logical name, "
                "and optional file_open_kind");
        }
        std::optional<RegisterId> status;
        if (status_form) {
            const auto status_actual = actual("status", 0U);
            const auto status_binding = status_actual
                ? runtime_binding(*status_actual)
                : std::nullopt;
            const auto status_subtype = status_actual
                ? hir_vhdl_expression_subtype(*status_actual)
                : std::nullopt;
            // An object of type FILE_OPEN_STATUS (16.3), by its stored
            // type identity.
            const auto status_expression = status_actual
                ? specialized_hir_unit_->find_expression(*status_actual)
                : std::nullopt;
            const auto status_type = vhdl_value_standard_type(
                status_expression ? status_expression->vhdl : nullptr,
                status_subtype ? hir_vhdl_standard_type(*status_subtype)
                               : support::StandardDeclaration::none);
            if (!status_binding || !status_binding->local
                || status_type
                    != support::StandardDeclaration::file_open_status) {
                return fail("FSIM-ELAB-VHFILE-008",
                    "file_open status actual must be a writable "
                    "file_open_status object");
            }
            status = *status_binding->local;
        }
        const auto path_register = lower_hir_string_expression(*path);
        if (!path_register) {
            return false;
        }
        const auto mode_register = lower_hir_vhdl_file_open_mode(kind);
        if (!mode_register) {
            return fail("FSIM-ELAB-VHFILE-004",
                "VHDL file open kind must be read_mode, write_mode, "
                "append_mode, or read_write_mode");
        }
        process_.operations.emplace_back(FileOpen {
            *file->second.local, *path_register, *mode_register,
            status, true });
        return true;
    }

    const auto first = actual("l", 0U);
    const auto line = first ? string_binding(*first) : std::nullopt;
    if (line && line->local) {
        // READ and WRITE of a line leave L a new line (16.4).
        hir_vhdl_line_native_actuals_.push_back(*first);
        if (name == FileProcedure::sread) {
            const auto value = actual("value", 1U);
            const auto length = actual("strlen", 2U);
            if (call.procedure_arguments.size() != 3U || !value || !length) {
                return fail("FSIM-ELAB-VHTEXTIO-003",
                    "TextIO SREAD requires line, string value, and "
                    "character-count actuals");
            }
            // (The whole variable only: a slice or element VALUE is not
            // the variable's register.)
            const auto sread_value = specialized_hir_unit_->find_expression(*value);
            const auto target = sread_value && sread_value->vhdl != nullptr
                    && sread_value->vhdl->kind == semantic::vhdl::ExpressionKind::name
                ? string_binding(*value)
                : std::nullopt;
            const auto width = hir_expression_width(
                *value, hir_process_scope_);
            const auto length_binding = runtime_binding(*length);
            if (textio_scalar_class(*value) != TextioScalarClass::string
                || !target || !target->local || !width || *width % 8U != 0U
                || *width / 8U
                    > static_cast<std::uint64_t>(
                        std::numeric_limits<std::int32_t>::max())
                || !length_binding || !length_binding->local
                || length_binding->domain != frontend::ValueDomain::Integer
                || length_binding->width != 32U
                || textio_scalar_class(*length) != TextioScalarClass::integer) {
                return fail("FSIM-ELAB-VHTEXTIO-004",
                    "TextIO SREAD requires a bounded writable STRING and "
                    "a writable NATURAL-compatible integer count");
            }
            InputScanConversion conversion;
            conversion.vhdl_textio = VhdlTextioRead::sread;
            conversion.format = InputScanFormat::string;
            conversion.maximum_characters
                = static_cast<std::uint32_t>(*width / 8U);
            conversion.target = {
                InputScanTargetKind::string_register,
                *target->local, 1U, true,
            };
            process_.operations.emplace_back(FileScan {
                *length_binding->local, 0U, *line->local, true,
                { std::move(conversion) }, { }, false,
                std::nullopt, true });
            return true;
        }
        const auto value = actual("value", 1U);
        if (!value) {
            return fail("FSIM-ELAB-VHTEXTIO-003",
                "TextIO read/write requires a value actual");
        }
        if (name == FileProcedure::read || name == FileProcedure::hread || name == FileProcedure::oread) {
            const bool radix_read = name == FileProcedure::hread || name == FileProcedure::oread;
            if (call.procedure_arguments.size() < 2U
                || call.procedure_arguments.size() > 3U) {
                return fail("FSIM-ELAB-VHTEXTIO-003",
                    "TextIO read accepts line, value, and optional good "
                    "actuals");
            }
            InputScanConversion conversion;
            conversion.vhdl_textio = radix_read
                ? VhdlTextioRead::radix_read_2008
                : vhdl_standard_ >= frontend::VhdlStandard::Vhdl2008
                ? VhdlTextioRead::read_2008
                : VhdlTextioRead::read;
            const auto value_class = textio_scalar_class(*value);
            // READ, OREAD and HREAD of STD_ULOGIC(_VECTOR) are the
            // subprograms of STD_LOGIC_1164 (IEEE 1076-2019 16.7); the
            // runtime scans them as the package body does.
            const bool logic9_read
                = value_class == TextioScalarClass::logic9_scalar
                || value_class == TextioScalarClass::logic9_vector;
            if (logic9_read) {
                // The Synopsys body: its own white space, vector read and
                // digit rules (std_logic_textio.vhdl T:92-143, T:291-512).
                conversion.vhdl_textio = synopsys_textio
                    ? VhdlTextioRead::logic9_synopsys
                    : VhdlTextioRead::logic9;
            }
            std::optional<RegisterId> selection_target;
            std::optional<RegisterId> selection_scan_target;
            std::optional<std::uint32_t> selection_offset;
            // The offset of an element at a run-time index (`m(i)`).
            std::optional<RegisterId> selection_dynamic_offset;
            // A part of the object written after the scan (`r.f`, `a(i)`).
            std::optional<semantic::ExpressionId> selection_part;
            // A slice of a STRING variable (`s(2 to 4)`): the characters
            // read go into that part only (IEEE 1076-2008 16.4, 8.5).
            struct StringSlicePart {
                StringRegisterId whole;
                StringRegisterId scanned;
                HirVhdlSlicePositions positions;
            };
            std::optional<StringSlicePart> string_slice;
            // The text read for a STRING element of a variable (`v(i).name`),
            // written to it after the scan.
            std::optional<StringRegisterId> string_part;
            std::optional<HirVhdlRuntimeSlice> runtime_slice;
            if (radix_read || logic9_read) {
                const auto target = runtime_binding(*value);
                const auto target_width = hir_expression_width(
                    *value, hir_process_scope_);
                const auto target_expression
                    = specialized_hir_unit_->find_expression(*value);
                bool selected_target = false;
                std::optional<HirConstantSelection> target_selection;
                if (target_expression
                    && target_expression->vhdl != nullptr) {
                    const auto& selected = *target_expression->vhdl;
                    if (selected.kind
                            == semantic::vhdl::ExpressionKind::index
                        || selected.kind
                            == semantic::vhdl::ExpressionKind::slice) {
                        selected_target = true;
                        if (!selected.operands.empty()) {
                            const auto base = selected.operands.front();
                            const auto base_expression
                                = specialized_hir_unit_->find_expression(base);
                            if (base_expression
                                && base_expression->vhdl != nullptr
                                && base_expression->vhdl->kind
                                    == semantic::vhdl::ExpressionKind::name
                                && hir_target_declaration(base)
                                    == hir_target_declaration(*value)
                                && !hir_vhdl_member_selection(base)) {
                                target_selection = hir_constant_selection(
                                    *value, hir_process_scope_);
                            }
                        }
                    } else if (hir_vhdl_member_selection(*value)) {
                        // A record member needs its own range-relative
                        // storage mapping; do not treat the record register
                        // as the selected BIT_VECTOR.
                        selected_target = true;
                    }
                }
                const bool readable_class = logic9_read
                    ? !radix_read
                        || value_class == TextioScalarClass::logic9_vector
                    : value_class == TextioScalarClass::bit_vector;
                if (!readable_class
                    || !target || !target->local || !target_width
                    || *target_width == 0U
                    || *target_width
                        > std::numeric_limits<std::uint32_t>::max()) {
                    return fail("FSIM-ELAB-VHTEXTIO-004",
                        logic9_read
                            ? "TextIO READ, HREAD, and OREAD require a "
                              "writable bounded STD_ULOGIC or "
                              "STD_ULOGIC_VECTOR value"
                            : "TextIO HREAD and OREAD require a writable "
                              "bounded BIT_VECTOR value");
                }
                // An element at a run-time index of the whole object
                // (`m(i)` of an array of vectors): its offset is evaluated
                // with the actual (IEEE 1076-2008 14.6, 8.4) and the value
                // read is written there.
                std::optional<RegisterId> dynamic_offset;
                if (selected_target && !target_selection
                    && target_expression->vhdl->kind
                        == semantic::vhdl::ExpressionKind::index
                    && target_expression->vhdl->operands.size() == 2U
                    && !hir_vhdl_member_selection(
                        target_expression->vhdl->operands.front())
                    && hir_target_declaration(
                           target_expression->vhdl->operands.front())
                        == hir_target_declaration(*value)
                    && hir_expression_width(
                           target_expression->vhdl->operands.front(),
                           hir_process_scope_)
                        == std::optional { target->width }
                    && target->width - 1U
                        <= static_cast<std::size_t>(
                            std::numeric_limits<std::int32_t>::max())) {
                    dynamic_offset = lower_hir_vhdl_dynamic_element_offset(
                        target_expression->vhdl->operands.front(),
                        target_expression->vhdl->operands[1],
                        *target_width);
                    if (!dynamic_offset) {
                        return false;
                    }
                }
                if (selected_target && !dynamic_offset
                    && (!target_selection
                        || target_selection->width != *target_width
                        || target_selection->offset
                            > std::numeric_limits<std::uint32_t>::max()
                        || target_selection->offset > target->width
                        || target_selection->width
                            > target->width - target_selection->offset)) {
                    return fail("FSIM-ELAB-VHTEXTIO-004",
                        "TextIO HREAD and OREAD require a statically "
                        "bounded writable BIT_VECTOR selection");
                }
                const auto scan_target = selected_target
                    ? allocate_register(
                          static_cast<std::uint32_t>(*target_width),
                          target->domain)
                    : *target->local;
                conversion.format = logic9_read
                    ? (radix_read
                              ? (name == FileProcedure::hread
                                      ? InputScanFormat::vhdl_logic9_hexadecimal
                                      : InputScanFormat::vhdl_logic9_octal)
                              : value_class
                                      == TextioScalarClass::logic9_scalar
                                  ? InputScanFormat::vhdl_logic9_scalar
                                  : InputScanFormat::vhdl_logic9_vector)
                    : name == FileProcedure::hread ? InputScanFormat::hexadecimal
                                      : InputScanFormat::octal;
                conversion.target = {
                    InputScanTargetKind::packed_register,
                    scan_target,
                    static_cast<std::uint32_t>(*target_width),
                    true,
                };
                if (selected_target) {
                    selection_target = *target->local;
                    selection_scan_target = scan_target;
                    if (dynamic_offset) {
                        selection_dynamic_offset = dynamic_offset;
                    } else {
                        selection_offset = static_cast<std::uint32_t>(
                            target_selection->offset);
                    }
                }
            } else if (value_class == TextioScalarClass::string) {
                const auto written = specialized_hir_unit_->find_expression(*value);
                const bool slice_value = written && written->vhdl != nullptr
                    && ((written->vhdl->kind == semantic::vhdl::ExpressionKind::slice
                            && !written->vhdl->operands.empty())
                        || (written->vhdl->kind == semantic::vhdl::ExpressionKind::index
                            && written->vhdl->interpretation
                                == semantic::vhdl::Interpretation::slice));
                if (slice_value) {
                    const auto whole = hir_vhdl_written_name_slice(*value)
                        ? string_binding(written->vhdl->operands.front())
                        : std::nullopt;
                    const auto positions = whole && whole->local
                        ? lower_hir_vhdl_slice_positions(*value)
                        : std::nullopt;
                    // The slice's value: its bounds are checked as the
                    // slice is evaluated, and its length is the scan's
                    // (the register's retained bound, any slice length).
                    const auto current = positions
                        ? lower_hir_string_expression(*value)
                        : std::nullopt;
                    if (!current) {
                        return fail("FSIM-ELAB-VHTEXTIO-004",
                            "TextIO string read into a slice requires a slice "
                            "`l to r` of a writable STRING variable");
                    }
                    const auto scanned = allocate_string_register();
                    process_.operations.emplace_back(CopyStringRegister { scanned, *current });
                    string_slice = StringSlicePart { *whole->local, scanned, *positions };
                }
                const auto target = slice_value
                    ? std::optional<HirStringBinding> { HirStringBinding {
                          semantic::DeclarationId { }, HirStringBindingKind::local, { },
                          string_slice->scanned, std::nullopt } }
                    : hir_vhdl_packed_string_part(*value)
                    ? std::optional<HirStringBinding> { HirStringBinding {
                          semantic::DeclarationId { }, HirStringBindingKind::local, { },
                          string_part.emplace(allocate_string_register()), std::nullopt } }
                    : string_binding(*value);
                const auto width = hir_expression_width(
                    *value, hir_process_scope_);
                if (!target || !target->local
                    || (width && *width % 8U != 0U)
                    || (width && *width / 8U
                        > std::numeric_limits<std::uint32_t>::max())) {
                    return fail("FSIM-ELAB-VHTEXTIO-004",
                        "TextIO string read requires a writable STRING "
                        "target");
                }
                conversion.target = {
                    InputScanTargetKind::string_register,
                    *target->local, 1U, true,
                };
                conversion.format = InputScanFormat::string;
                // Zero asks the runtime to use the target string's
                // retained bound. This covers dynamically constrained and
                // null STRING targets without changing the FileScan shape.
                conversion.maximum_characters = width
                        && *width / 8U
                            <= std::numeric_limits<std::uint32_t>::max()
                    ? static_cast<std::uint32_t>(*width / 8U)
                    : 0U;
            } else {
                auto target = runtime_binding(*value);
                // A part of an array whose bounds only run time gives is
                // read into a temporary of its width and then written
                // (8.3, 8.4, 16.4).
                const auto shaped_width = (!target || !target->local)
                        && (hir_vhdl_shaped_part(*value)
                            || hir_vhdl_nested_local_part(*value))
                    ? hir_expression_width(*value, hir_process_scope_)
                    : std::nullopt;
                const auto shaped_domain = shaped_width
                    ? hir_expression_domain(*value, hir_process_scope_)
                    : std::nullopt;
                if (shaped_width && *shaped_width != 0U && shaped_domain) {
                    target = HirRuntimeBinding { };
                    target->kind = HirRuntimeBindingKind::local;
                    target->width = *shaped_width;
                    target->domain = *shaped_domain;
                    target->local = allocate_register(*shaped_width, *shaped_domain);
                    selection_scan_target = *target->local;
                    selection_part = *value;
                }
                if (!target || !target->local || target->width == 0U
                    || target->width
                        > std::numeric_limits<std::uint32_t>::max()) {
                    return fail("FSIM-ELAB-VHTEXTIO-004",
                        "TextIO read value must be a writable bounded "
                        "object");
                }
                // A static slice of a BIT_VECTOR reads into that part of
                // the object (IEEE 1076-2008 16.4).
                auto scan_target = *target->local;
                auto scan_width = static_cast<std::uint32_t>(target->width);
                if (value_class == TextioScalarClass::bit_vector && !selection_part) {
                    const auto selected
                        = specialized_hir_unit_->find_expression(*value);
                    const auto base = selected && selected->vhdl != nullptr
                            && selected->vhdl->kind
                                == semantic::vhdl::ExpressionKind::slice
                            && !selected->vhdl->operands.empty()
                        ? specialized_hir_unit_->find_expression(
                              selected->vhdl->operands.front())
                        : std::nullopt;
                    const auto selection = base && base->vhdl != nullptr
                            && base->vhdl->kind
                                == semantic::vhdl::ExpressionKind::name
                            && hir_target_declaration(
                                   selected->vhdl->operands.front())
                                == hir_target_declaration(*value)
                            && !hir_vhdl_member_selection(
                                selected->vhdl->operands.front())
                        ? hir_constant_selection(*value, hir_process_scope_)
                        : std::nullopt;
                    if (selection && selection->width != 0U
                        && selection->offset <= target->width
                        && selection->width
                            <= target->width - selection->offset) {
                        scan_width = static_cast<std::uint32_t>(
                            selection->width);
                        scan_target = allocate_register(
                            scan_width, target->domain);
                        selection_target = *target->local;
                        selection_scan_target = scan_target;
                        selection_offset = static_cast<std::uint32_t>(
                            selection->offset);
                    } else if (selected && selected->vhdl != nullptr
                        && selected->vhdl->kind
                            == semantic::vhdl::ExpressionKind::slice) {
                        // A slice with run-time bounds reads exactly its
                        // length (16.4, 8.5).
                        runtime_slice = base && base->vhdl != nullptr
                                && base->vhdl->kind
                                    == semantic::vhdl::ExpressionKind::name
                                && hir_target_declaration(
                                       selected->vhdl->operands.front())
                                    == hir_target_declaration(*value)
                                && !hir_vhdl_member_selection(
                                    selected->vhdl->operands.front())
                                && target->width <= 4096U
                            ? lower_hir_vhdl_runtime_slice(
                                  *value, target->width)
                            : std::nullopt;
                        if (!runtime_slice
                            || runtime_slice->element_width == 0U) {
                            return fail("FSIM-ELAB-VHTEXTIO-004",
                                "TextIO read value must be a writable "
                                "bounded object");
                        }
                        selection_target = *target->local;
                    }
                }
                // Any other part of the object (`r.f`, `a(i)`, `v.bv(i).n`;
                // IEEE 1076-2008 8.1, 16.4): the value is read into a
                // temporary of the part's width and, read successfully,
                // written to that part only, never to the whole object.
                if (!selection_target && !selection_part) {
                    const auto part_width = hir_expression_width(
                        *value, hir_process_scope_);
                    const auto part_domain = hir_expression_domain(
                        *value, hir_process_scope_);
                    // (Also a part of the target's width: `p.k` through an
                    // access value `p`, whose handle register has the
                    // width of an INTEGER field, 8.3.)
                    const auto written = specialized_hir_unit_->find_expression(*value);
                    const bool whole_object = written && written->vhdl != nullptr
                        && written->vhdl->kind == semantic::vhdl::ExpressionKind::name;
                    // A part whose width only run time knows (`pb.all` of
                    // an access to BIT_VECTOR) is not the declaration's
                    // register either: refused, never read into the handle.
                    if (!whole_object && !part_width) {
                        return fail("FSIM-ELAB-VHTEXTIO-004",
                            "TextIO read into an object of run-time length "
                            "through an access value is not supported");
                    }
                    if (part_width && (*part_width != target->width || !whole_object)) {
                        if (*part_width == 0U || !part_domain) {
                            return fail("FSIM-ELAB-VHTEXTIO-004",
                                "TextIO read value must be a writable "
                                "bounded object");
                        }
                        scan_width = static_cast<std::uint32_t>(*part_width);
                        scan_target = allocate_register(
                            scan_width, *part_domain);
                        selection_scan_target = scan_target;
                        selection_part = *value;
                    }
                }
                conversion.target = {
                    InputScanTargetKind::packed_register,
                    scan_target,
                    scan_width,
                    true,
                };
                // A TIME value is an abstract literal and a unit name
                // (IEEE 1076-2008 16.4, 15.5.3).
                const auto time_target = [&] {
                    const auto subtype = hir_vhdl_expression_subtype(*value);
                    if (!subtype) {
                        return false;
                    }
                    // TIME or a subtype of it (DELAY_LENGTH), by the
                    // stored type identity (16.3).
                    const auto typed
                        = specialized_hir_unit_->find_expression(*value);
                    if (vhdl_value_standard_type(
                            typed ? typed->vhdl : nullptr,
                            hir_vhdl_standard_type(*subtype))
                        == support::StandardDeclaration::time) {
                        return true;
                    }
                    // A subtype of TIME declared in the design.
                    return hir_vhdl_time_expression(*value);
                };
                if (value_class == TextioScalarClass::integer
                    && time_target()) {
                    conversion.format = InputScanFormat::time;
                } else if (value_class == TextioScalarClass::integer) {
                    conversion.format = InputScanFormat::decimal;
                } else if (value_class == TextioScalarClass::boolean) {
                    conversion.format = InputScanFormat::boolean_value;
                } else if (value_class == TextioScalarClass::bit
                    || value_class == TextioScalarClass::bit_vector) {
                    conversion.format = InputScanFormat::binary;
                } else if (value_class == TextioScalarClass::character) {
                    conversion.format = InputScanFormat::character;
                } else if (value_class == TextioScalarClass::real) {
                    conversion.format = InputScanFormat::real;
                    conversion.target.scalar_kind
                        = frontend::SystemVerilogScalarKind::Real;
                } else {
                    return fail("FSIM-ELAB-VHTEXTIO-005",
                        "TextIO read supports INTEGER, BOOLEAN, BIT, "
                        "BIT_VECTOR, CHARACTER, REAL, and STRING values");
                }
            }
            std::optional<RegisterId> success;
            if (const auto good = actual("good", 2U)) {
                const auto good_binding = runtime_binding(*good);
                if (!good_binding || !good_binding->local
                    || good_binding->domain
                        != frontend::ValueDomain::Boolean) {
                    return fail("FSIM-ELAB-VHTEXTIO-006",
                        "TextIO read good actual must be a writable "
                        "boolean");
                }
                success = *good_binding->local;
            } else if (logic9_read
                || vhdl_standard_ >= frontend::VhdlStandard::Vhdl2019) {
                success = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
            }
            // Without GOOD the 1164 READ, OREAD and HREAD report their own
            // message (severity ERROR) for the failure they found.
            std::optional<StringRegisterId> diagnostic;
            if (logic9_read && !actual("good", 2U)) {
                diagnostic = allocate_string_register();
            }
            const auto count = allocate_register(
                32U, frontend::ValueDomain::Integer);
            const bool time_conversion
                = conversion.format == InputScanFormat::time;
            if (runtime_slice) {
                // One scan per possible length, each into a temporary of
                // that width inserted at the slice's run-time offset; a
                // null slice reads nothing (IEEE 1076-2008 16.4).
                const auto& slice = *runtime_slice;
                const auto object_width = register_width(*selection_target);
                const auto element_width = slice.element_width;
                std::vector<InstructionIndex> exits;
                if (success) {
                    process_.operations.emplace_back(LoadConstant {
                        *success, unsigned_value(1U, 1U) });
                }
                for (std::size_t elements = 1U;
                     elements * element_width <= object_width; ++elements) {
                    const auto width = elements * element_width;
                    const auto matches = allocate_register(
                        1U, frontend::ValueDomain::Bit2);
                    process_.operations.emplace_back(Binary {
                        BinaryOperator::equal, matches, slice.length,
                        load_constant(unsigned_value(elements,
                                          register_width(slice.length)),
                            frontend::ValueDomain::Bit2) });
                    const auto branch = static_cast<InstructionIndex>(
                        process_.operations.size());
                    process_.operations.emplace_back(Branch { });
                    const auto temporary = allocate_register(
                        width, register_domain(*selection_target));
                    auto sized = conversion;
                    sized.target = { InputScanTargetKind::packed_register,
                        temporary, static_cast<std::uint32_t>(width), true };
                    process_.operations.emplace_back(FileScan { count, 0U,
                        *line->local, true, { std::move(sized) }, { },
                        !success, success, true });
                    std::optional<InstructionIndex> skip_insert;
                    if (success) {
                        skip_insert = static_cast<InstructionIndex>(
                            process_.operations.size());
                        process_.operations.emplace_back(Branch { });
                    }
                    const auto insert = static_cast<InstructionIndex>(
                        process_.operations.size());
                    process_.operations.emplace_back(DynamicPartInsert {
                        *selection_target, *selection_target, temporary,
                        DynamicPartIndex { slice.base,
                            static_cast<std::int64_t>(object_width - 1U), 0,
                            0U, static_cast<std::uint32_t>(width), true,
                            true } });
                    exits.push_back(static_cast<InstructionIndex>(
                        process_.operations.size()));
                    process_.operations.emplace_back(Jump { });
                    if (skip_insert) {
                        process_.operations[*skip_insert] = Branch {
                            *success, insert, exits.back(),
                            UnknownBranchPolicy::when_false };
                    }
                    process_.operations[branch] = Branch { matches,
                        branch + 1U,
                        static_cast<InstructionIndex>(
                            process_.operations.size()),
                        UnknownBranchPolicy::when_false };
                }
                const auto end = static_cast<InstructionIndex>(
                    process_.operations.size());
                for (const auto exit : exits) {
                    process_.operations[exit] = Jump { end };
                }
            } else {
            FileScan scan { count, 0U, *line->local, true,
                { std::move(conversion) }, { }, !success,
                success, true };
            scan.diagnostic = diagnostic;
            if (time_conversion) {
                scan.time_unit_femtoseconds = hir_time_unit_femtoseconds();
            }
            process_.operations.emplace_back(std::move(scan));
            }
            if (string_slice) {
                // Read successfully, the characters replace the slice's
                // positions; the rest of the variable keeps its value.
                std::optional<InstructionIndex> skip;
                if (success) {
                    skip = static_cast<InstructionIndex>(process_.operations.size());
                    process_.operations.emplace_back(Branch {
                        *success, *skip + 1U, *skip + 1U, UnknownBranchPolicy::when_false });
                }
                emit_hir_vhdl_string_splice(
                    string_slice->whole, string_slice->scanned, string_slice->positions);
                if (skip) {
                    process_.operations[*skip] = Branch { *success, *skip + 1U,
                        static_cast<InstructionIndex>(process_.operations.size()),
                        UnknownBranchPolicy::when_false };
                }
            }
            if (string_part) {
                std::optional<InstructionIndex> skip;
                if (success) {
                    skip = static_cast<InstructionIndex>(process_.operations.size());
                    process_.operations.emplace_back(Branch {
                        *success, *skip + 1U, *skip + 1U, UnknownBranchPolicy::when_false });
                }
                if (!write_hir_vhdl_packed_string_part(*value, *string_part)) {
                    return fail("FSIM-ELAB-VHTEXTIO-004",
                        "TextIO string read requires a writable STRING target");
                }
                if (skip) {
                    process_.operations[*skip] = Branch { *success, *skip + 1U,
                        static_cast<InstructionIndex>(process_.operations.size()),
                        UnknownBranchPolicy::when_false };
                }
            }
            if (selection_part && selection_scan_target) {
                // A failed read leaves VALUE undefined (16.4): the part
                // keeps its value; the rest of the object is never written.
                std::optional<InstructionIndex> skip;
                if (success) {
                    skip = static_cast<InstructionIndex>(
                        process_.operations.size());
                    process_.operations.emplace_back(Branch {
                        *success, *skip + 1U, *skip + 1U,
                        UnknownBranchPolicy::when_false });
                }
                if (!lower_hir_packed_copy_out(
                        *selection_part, *selection_scan_target)) {
                    return fail("FSIM-ELAB-VHTEXTIO-004",
                        "TextIO read value must be a writable "
                        "bounded object");
                }
                if (skip) {
                    process_.operations[*skip] = Branch {
                        *success, *skip + 1U,
                        static_cast<InstructionIndex>(
                            process_.operations.size()),
                        UnknownBranchPolicy::when_false };
                }
            }
            if (selection_target && selection_scan_target
                && (selection_offset || selection_dynamic_offset)) {
                // FileScan writes a full temporary value. Update the
                // selected part only after a successful conversion so
                // GOOD failures preserve the original target.
                const auto update_target = [&] {
                    if (selection_dynamic_offset) {
                        const auto object_width
                            = register_width(*selection_target);
                        const auto offset = *selection_dynamic_offset;
                        process_.operations.emplace_back(DynamicPartInsert {
                            *selection_target,
                            *selection_target,
                            *selection_scan_target,
                            DynamicPartIndex {
                                register_width(offset) == 32U
                                    ? offset
                                    : resize_register(offset, 32U, true),
                                static_cast<std::int64_t>(object_width) - 1,
                                0,
                                0U,
                                static_cast<std::uint32_t>(register_width(
                                    *selection_scan_target)),
                                true,
                                true,
                            },
                        });
                        return;
                    }
                    process_.operations.emplace_back(Insert {
                        *selection_target,
                        *selection_target,
                        *selection_scan_target,
                        *selection_offset,
                    });
                };
                // A failed 1164 read leaves 'U' in every element of the
                // value, so its part is always updated.
                if (success && !logic9_read) {
                    const auto branch = static_cast<InstructionIndex>(
                        process_.operations.size());
                    process_.operations.emplace_back(Branch {
                        *success,
                        branch + 1U,
                        branch + 2U,
                        UnknownBranchPolicy::when_false,
                    });
                    update_target();
                } else {
                    update_target();
                }
            }
            if (diagnostic) {
                const auto severity = load_constant(
                    unsigned_value(
                        static_cast<std::uint64_t>(
                            runtime::simir::AssertionSeverity::error),
                        2U),
                    frontend::ValueDomain::Bit2);
                const auto branch = static_cast<InstructionIndex>(
                    process_.operations.size());
                process_.operations.emplace_back(Branch {
                    *success, branch + 2U, branch + 1U,
                    UnknownBranchPolicy::when_false });
                process_.operations.emplace_back(StringReport {
                    *diagnostic, severity, runtime_source_location(span),
                    true });
            }
            if (!actual("good", 2U) && !logic9_read
                && vhdl_standard_ >= frontend::VhdlStandard::Vhdl2019) {
                const auto branch = static_cast<InstructionIndex>(
                    process_.operations.size());
                process_.operations.emplace_back(Branch {
                    *success, branch + 2U, branch + 1U,
                    UnknownBranchPolicy::when_false });
                process_.operations.emplace_back(VhdlAssertApi {
                    VhdlAssertApiKind::record_read_failure,
                    std::nullopt, std::nullopt, std::nullopt,
                    std::nullopt, std::nullopt, std::nullopt,
                    runtime_source_location(span),
                });
            }
            return true;
        }

        // IEEE 1076-2008 16.4: WRITE of TIME takes a UNIT and WRITE of
        // REAL takes DIGITS as the fifth parameter.
        const bool time_value = hir_vhdl_time_expression(*value);
        // REAL by the value's stored type identity (16.3).
        const auto value_standard_type = [&] {
            const auto subtype = hir_vhdl_expression_subtype(*value);
            const auto typed = specialized_hir_unit_->find_expression(*value);
            return vhdl_value_standard_type(typed ? typed->vhdl : nullptr,
                subtype ? hir_vhdl_standard_type(*subtype)
                        : support::StandardDeclaration::none);
        }();
        const bool real_value
            = value_standard_type == support::StandardDeclaration::real
            || hir_systemverilog_scalar_kind(*value)
                == frontend::SystemVerilogScalarKind::Real
            || hir_vhdl_expression_is_real(*value);
        const auto fifth = actual(time_value ? "unit" : "digits", 4U);
        if (call.procedure_arguments.size() < 2U
            || call.procedure_arguments.size()
                > (time_value || real_value ? 5U : 4U)) {
            return fail("FSIM-ELAB-VHTEXTIO-003",
                "TextIO write accepts line, value, justified, and field "
                "actuals");
        }
        bool left_justify { };
        if (const auto justified = actual("justified", 2U)) {
            // JUSTIFIED is a STD.TEXTIO SIDE literal.
            const auto justified_subtype
                = hir_vhdl_expression_subtype(*justified);
            const auto* side = justified_subtype
                ? semantic::vhdl_native_type_of(*specialized_hir_unit_,
                      justified_subtype->type_mark.target)
                : nullptr;
            if (side == nullptr
                || side->package_id
                    != semantic::VhdlNativePackage::std_textio
                || side->name != semantic::VhdlNativeName::side) {
                return fail("FSIM-ELAB-VHTEXTIO-007",
                    "bounded TextIO justification must be static left or "
                    "right");
            }
            const auto expression
                = specialized_hir_unit_->find_expression(*justified);
            auto justification = expression && expression->vhdl != nullptr
                ? std::string_view { expression->vhdl->text }
                : std::string_view { };
            justification = vhdl_simple_name(justification);
            if (justification != "left" && justification != "right") {
                return fail("FSIM-ELAB-VHTEXTIO-007",
                    "bounded TextIO justification must be static left or "
                    "right");
            }
            left_justify = justification == "left";
        }
        std::uint32_t minimum_width { };
        const auto field_actual = actual("field", 3U);
        bool dynamic_field { };
        if (field_actual) {
            if (const auto width = hir_constant_integer(*field_actual)) {
                if (*width < 0) {
                    // WIDTH is a NATURAL formal. Its subtype check belongs to
                    // the executed call; defer it so a statically false branch
                    // containing -TIME_WIDTH does not reject the whole unit.
                    // The dynamic-field operation performs the full-width
                    // 0..4096 check if this path executes.
                    dynamic_field = true;
                } else if (*width
                    > static_cast<std::int64_t>(maximum_string_bytes)) {
                    return fail("FSIM-ELAB-VHTEXTIO-008",
                        "bounded TextIO field must be in 0..4096");
                } else {
                    minimum_width = static_cast<std::uint32_t>(*width);
                }
            } else {
                dynamic_field = true;
            }
        }
        std::optional<RegisterId> dynamic_field_register;
        const auto lower_dynamic_field = [&] {
            if (!dynamic_field) {
                return true;
            }
            const auto lowered = lower_hir_expression(*field_actual, 64U);
            if (!lowered) {
                return false;
            }
            const auto width = register_width(*lowered);
            if (width > 64U) {
                return false;
            }
            dynamic_field_register = width == 64U
                ? *lowered
                : resize_register(*lowered, 64U,
                      hir_expression_signed(*field_actual));
            return true;
        };
        const auto append_string = [&](const StringRegisterId source) {
            StringMethod operation;
            operation.operation = dynamic_field_register
                ? StringMethodOperator::format_string_dynamic_field
                : StringMethodOperator::format_string;
            operation.source = *line->local;
            operation.argument = source;
            if (dynamic_field_register) {
                operation.first = *dynamic_field_register;
            } else {
                operation.minimum_width = minimum_width;
            }
            operation.left_justify = left_justify;
            process_.operations.emplace_back(operation);
        };
        const auto append_radix_string = [&](const RegisterId value_register,
                                             const std::uint64_t value_width,
                                             const OutputFormat format) {
            if (value_width == 0U
                || value_width
                    > std::numeric_limits<std::uint32_t>::max()) {
                return false;
            }
            const auto formatted = allocate_string_register();
            process_.operations.emplace_back(
                LoadStringConstant { formatted, std::string { } });
            auto format_operation = hir_format_packed(
                formatted, value_register, value_width, format);
            process_.operations.emplace_back(format_operation);

            // TextIO TO_HSTRING and TO_OSTRING use uppercase digits. The
            // shared SystemVerilog formatter intentionally emits lowercase.
            StringMethod uppercase;
            uppercase.operation = StringMethodOperator::toupper;
            uppercase.source = formatted;
            uppercase.string_destination = formatted;
            process_.operations.emplace_back(uppercase);
            append_string(formatted);
            return true;
        };
        if (name == FileProcedure::hwrite || name == FileProcedure::owrite) {
            // A direct string literal in this context is a context-dependent
            // BIT_VECTOR actual (IEEE 1076-2008 8.6). Materialize its decoded
            // bit payload explicitly: generic STRING lowering may choose an
            // 8-bit CHARACTER representation for the same syntax.
            std::optional<std::string> literal_bits;
            if (const auto expression
                = specialized_hir_unit_->find_expression(*value);
                expression && expression->vhdl != nullptr
                && expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal
                && expression->vhdl->decoded_string) {
                const auto& decoded = *expression->vhdl->decoded_string;
                if (std::ranges::all_of(decoded, [](const char bit) {
                        return bit == '0' || bit == '1';
                    })) {
                    literal_bits = decoded;
                }
            }
            // The Synopsys HWRITE and OWRITE of STD_ULOGIC_VECTOR and
            // STD_LOGIC_VECTOR write TO_BITVECTOR of the value (L and 0 give
            // 0, H and 1 give 1, every other element 0) as one hex or octal
            // digit per 4 or 3 bits; a length that is not a multiple writes
            // nothing (T:372-408, T:515-543, T:560-564, T:582-586, T:604-608,
            // T:626-630).
            if (synopsys_textio && !literal_bits
                && textio_scalar_class(*value)
                    == TextioScalarClass::logic9_vector) {
                const auto vector_width
                    = hir_expression_width(*value, hir_process_scope_);
                const std::size_t group
                    = name == FileProcedure::hwrite ? 4U : 3U;
                if (vector_width && *vector_width != 0U
                    && *vector_width
                        <= std::numeric_limits<std::uint32_t>::max()) {
                    if (*vector_width % group != 0U) {
                        // T:380-384, T:523-527: assertion of the default
                        // severity ERROR, nothing is written.
                        const auto message = allocate_string_register();
                        process_.operations.emplace_back(LoadStringConstant {
                            message,
                            std::string {
                                name == FileProcedure::hwrite
                                    ? "HWRITE Error: Trying to read vector "
                                      "with an odd (non multiple of 4) "
                                      "length"
                                    : "OWRITE Error: Trying to read vector "
                                      "with an odd (non multiple of 3) "
                                      "length" } });
                        const auto severity = load_constant(
                            unsigned_value(
                                static_cast<std::uint64_t>(
                                    runtime::simir::AssertionSeverity::error),
                                2U),
                            frontend::ValueDomain::Bit2);
                        process_.operations.emplace_back(StringReport {
                            message, severity, runtime_source_location(span),
                            true });
                        return true;
                    }
                    const auto logic_value
                        = lower_hir_expression(*value, *vector_width);
                    if (!logic_value || !lower_dynamic_field()) {
                        return false;
                    }
                    const auto element_at = [&](const std::size_t bit) {
                        if (*vector_width == 1U) {
                            return *logic_value;
                        }
                        const auto element = allocate_register(
                            1U, frontend::ValueDomain::Logic9);
                        process_.operations.emplace_back(Extract {
                            element, *logic_value,
                            static_cast<std::uint32_t>(bit), 1U });
                        return element;
                    };
                    // The '1' and 'H' constants are loaded once per call
                    // site (5 operations per element: extract, two tests,
                    // join, select).
                    const auto load_state = [&](const char state) {
                        const auto literal = allocate_register(
                            1U, frontend::ValueDomain::Logic9);
                        process_.operations.emplace_back(LoadConstant {
                            literal,
                            PackedLogic4::from_logic9_msb_string(
                                std::string(1U, state)) });
                        return literal;
                    };
                    const auto one_state = load_state('1');
                    const auto high_state = load_state('H');
                    const auto exactly = [&](const RegisterId element,
                                             const RegisterId literal) {
                        const auto matched = allocate_register(
                            1U, frontend::ValueDomain::Boolean);
                        process_.operations.emplace_back(Binary {
                            BinaryOperator::case_equal, matched, element,
                            literal });
                        return matched;
                    };
                    const auto bit_constant = [&](const std::uint64_t one) {
                        const auto constant = allocate_register(
                            1U, frontend::ValueDomain::Bit2);
                        process_.operations.emplace_back(LoadConstant {
                            constant, unsigned_value(one, 1U) });
                        return constant;
                    };
                    const auto zero_bit = bit_constant(0U);
                    const auto one_bit = bit_constant(1U);
                    std::vector<RegisterId> bits(*vector_width);
                    for (std::size_t bit { }; bit < *vector_width; ++bit) {
                        const auto element = element_at(bit);
                        const auto is_one = exactly(element, one_state);
                        const auto is_high = exactly(element, high_state);
                        const auto high = allocate_register(
                            1U, frontend::ValueDomain::Boolean);
                        process_.operations.emplace_back(Binary {
                            BinaryOperator::bit_or, high, is_one, is_high });
                        const auto mapped = allocate_register(
                            1U, frontend::ValueDomain::Bit2);
                        process_.operations.emplace_back(ConditionalSelect {
                            mapped, high, one_bit, zero_bit });
                        bits[*vector_width - bit - 1U] = mapped;
                    }
                    auto two_state = bits.front();
                    if (*vector_width != 1U) {
                        two_state = allocate_register(
                            *vector_width, frontend::ValueDomain::Bit2);
                        process_.operations.emplace_back(Concatenate {
                            two_state, std::move(bits),
                            static_cast<std::uint32_t>(*vector_width) });
                    }
                    return append_radix_string(two_state, *vector_width,
                        name == FileProcedure::hwrite
                            ? OutputFormat::hexadecimal
                            : OutputFormat::octal);
                }
            }
            // HWRITE and OWRITE of STD_ULOGIC_VECTOR write TO_HSTRING and
            // TO_OSTRING of the value (IEEE 1076-2019 16.7).
            if (!literal_bits
                && textio_scalar_class(*value)
                    == TextioScalarClass::logic9_vector) {
                const auto image = lower_hir_vhdl_runtime_image(*value,
                    std::nullopt, OutputFormat::binary, false);
                if (!image || !lower_dynamic_field()) {
                    return false;
                }
                const auto formatted = allocate_string_register();
                StringMethod conversion;
                conversion.operation = name == FileProcedure::hwrite
                    ? StringMethodOperator::vhdl_logic9_hstring
                    : StringMethodOperator::vhdl_logic9_ostring;
                conversion.source = *image;
                conversion.string_destination = formatted;
                process_.operations.emplace_back(conversion);
                append_string(formatted);
                return true;
            }
            const bool is_bit_vector = literal_bits.has_value()
                || textio_scalar_class(*value)
                    == TextioScalarClass::bit_vector;
            const auto width = literal_bits
                ? std::optional<std::size_t> { literal_bits->size() }
                : hir_expression_width(*value, hir_process_scope_);
            if (!is_bit_vector || !width || *width == 0U
                || *width
                    > std::numeric_limits<std::uint32_t>::max()) {
                return fail("FSIM-ELAB-VHTEXTIO-009",
                    "TextIO HWRITE and OWRITE require a bounded "
                    "BIT_VECTOR or STD_ULOGIC_VECTOR value");
            }
            std::optional<RegisterId> lowered;
            if (literal_bits) {
                const auto destination = allocate_register(
                    *width, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(LoadConstant {
                    destination,
                    PackedLogic4::from_msb_string(*literal_bits),
                });
                lowered = destination;
            } else {
                lowered = lower_hir_expression(*value, *width);
            }
            if (!lowered || !lower_dynamic_field()) {
                return false;
            }
            return append_radix_string(*lowered, *width,
                name == FileProcedure::hwrite
                    ? OutputFormat::hexadecimal
                    : OutputFormat::octal);
        }
        if (hir_expression_is_string(*value, hir_process_scope_)) {
            const auto lowered = lower_hir_string_expression(*value);
            if (!lowered) {
                return false;
            }
            if (!lower_dynamic_field()) {
                return false;
            }
            append_string(*lowered);
            return true;
        }
        if (time_value) {
            // The value is written as an integer multiple of UNIT followed
            // by the unit name; the default unit is NS.
            std::string unit_name { "ns" };
            // The unit of TIME whose value UNIT has (IEEE 1076-2008 16.4,
            // 5.2.6): a constant names it as well as a unit name does.
            const auto unit_index = fifth
                ? hir_vhdl_time_unit_index(*fifth)
                : std::nullopt;
            if (unit_index) {
                unit_name = std::string { vhdl_time_units[*unit_index].first };
            } else if (fifth) {
                const auto expression
                    = specialized_hir_unit_->find_expression(*fifth);
                const auto* vhdl_expression
                    = expression ? expression->vhdl : nullptr;
                const bool normalized_time_unit
                    = vhdl_expression != nullptr
                    && vhdl_expression->kind
                        == semantic::vhdl::ExpressionKind::integer_literal
                    && vhdl_expression->type.kind
                        == semantic::vhdl::TypeIdentity::Kind::standard
                    && vhdl_expression->type.standard
                        == support::StandardDeclaration::time
                    && vhdl_expression->folded
                    && vhdl_expression->referenced_name
                    && !vhdl_expression->referenced_name->selected
                    && vhdl_expression->referenced_name->overloads.empty();
                if (normalized_time_unit) {
                    const auto& referenced
                        = *vhdl_expression->referenced_name;
                    const auto text = referenced.text();
                    unit_name = std::string { text };
                } else {
                    auto text = expression && expression->vhdl != nullptr
                        ? std::string_view { expression->vhdl->text }
                        : std::string_view { };
                    if (expression && expression->vhdl != nullptr
                        && expression->vhdl->marker
                            == support::ExpressionMarker::vhdl_physical) {
                        text = expression->vhdl->marker_argument;
                    }
                    unit_name = std::string { vhdl_simple_name(text) };
                }
                lowercase_ascii(unit_name);
            }
            const auto unit = std::ranges::find(vhdl_time_units, unit_name,
                &std::pair<std::string_view, std::uint64_t>::first);
            const auto text = allocate_string_register();
            process_.operations.emplace_back(
                LoadStringConstant { text, std::string { } });
            // A UNIT known only at run time selects its unit then (16.4).
            if (unit == vhdl_time_units.end()) {
                if (!fifth || !append_hir_vhdl_time_text_runtime_unit(text, *value,
                        *fifth, span)) {
                    return fail("FSIM-ELAB-VHTEXTIO-010",
                        "TextIO write of TIME requires a unit of TIME");
                }
            } else if (!append_hir_vhdl_time_text(text, *value,
                    static_cast<std::uint32_t>(unit - vhdl_time_units.begin()))) {
                return false;
            }
            if (!lower_dynamic_field()) {
                return false;
            }
            append_string(text);
            return true;
        }
        if (real_value) {
            const auto digits = fifth
                ? hir_constant_integer(*fifth)
                : std::optional<std::int64_t> { 0 };
            if (!digits || *digits < 0 || *digits > 64) {
                return fail("FSIM-ELAB-VHTEXTIO-011",
                    "TextIO write of REAL requires static DIGITS in 0..64");
            }
            {
                // Nonzero DIGITS selects fixed-point notation with that many
                // digits after the point; zero, the default, selects the
                // exponent form (IEEE 1076-2008 16.4).
                const auto lowered = lower_hir_expression(*value, 64U);
                if (!lowered) {
                    return false;
                }
                if (!lower_dynamic_field()) {
                    return false;
                }
                StringMethod operation;
                operation.operation = dynamic_field_register
                    ? StringMethodOperator::format_packed_dynamic_field
                    : StringMethodOperator::format_packed;
                operation.source = *line->local;
                operation.first = *lowered;
                if (dynamic_field_register) {
                    operation.second = *dynamic_field_register;
                } else {
                    operation.second = allocate_register(
                        32U, frontend::ValueDomain::Bit2);
                    process_.operations.emplace_back(LoadConstant {
                        operation.second, unsigned_value(64U, 32U) });
                }
                operation.format = *digits > 0
                    ? OutputFormat::real_fixed
                    : OutputFormat::real_scientific;
                operation.scalar_kind
                    = frontend::SystemVerilogScalarKind::Real;
                operation.precision = *digits > 0
                    ? static_cast<std::uint32_t>(*digits)
                    : 6U;
                if (!dynamic_field_register) {
                    operation.minimum_width = minimum_width;
                }
                operation.left_justify = left_justify;
                process_.operations.emplace_back(operation);
                return true;
            }
        }
        // A BIT_VECTOR slice with run-time bounds has no fixed width: its
        // characters are those of the prefix at the slice's positions
        // (IEEE 1076-2019 8.5, 16.4).
        if (textio_scalar_class(*value) == TextioScalarClass::bit_vector
            && !hir_expression_width(*value, hir_process_scope_)) {
            const auto text = lower_hir_vhdl_bit_slice_text(*value);
            if (!text || !lower_dynamic_field()) {
                return false;
            }
            append_string(*text);
            return true;
        }
        const auto domain = hir_expression_domain(
            *value, hir_process_scope_);
        const auto width = hir_expression_width(
            *value, hir_process_scope_);
        if (!domain || !width || *width == 0U) {
            return false;
        }
        const auto value_class = textio_scalar_class(*value);
        // A CHARACTER literal appends that character (IEEE 1076-2008 5.7,
        // 16.4).
        if (const auto expression
            = specialized_hir_unit_->find_expression(*value);
            value_class == TextioScalarClass::character && expression
            && expression->vhdl != nullptr
            && expression->vhdl->kind
                == semantic::vhdl::ExpressionKind::logic_literal
            && expression->vhdl->text.size() == 3U) {
            if (!lower_dynamic_field()) {
                return false;
            }
            const auto text = allocate_string_register();
            process_.operations.emplace_back(LoadStringConstant {
                text, std::string(1U, expression->vhdl->text[1]) });
            append_string(text);
            return true;
        }
        if (value_class == TextioScalarClass::integer
            || value_class == TextioScalarClass::bit) {
            const auto lowered = lower_hir_expression(*value, *width);
            if (!lowered) {
                return false;
            }
            if (!lower_dynamic_field()) {
                return false;
            }
            StringMethod operation;
            operation.operation = dynamic_field_register
                ? StringMethodOperator::format_packed_dynamic_field
                : StringMethodOperator::format_packed;
            operation.source = *line->local;
            operation.first = *lowered;
            if (dynamic_field_register) {
                operation.second = *dynamic_field_register;
            } else {
                operation.second = allocate_register(
                    32U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(LoadConstant {
                    operation.second, unsigned_value(*width, 32U) });
            }
            operation.format
                = value_class == TextioScalarClass::integer
                ? OutputFormat::decimal
                : OutputFormat::binary;
            operation.signed_decimal
                = value_class == TextioScalarClass::integer;
            if (!dynamic_field_register) {
                operation.minimum_width = minimum_width;
            }
            operation.left_justify = left_justify;
            process_.operations.emplace_back(operation);
            return true;
        }
        if (value_class == TextioScalarClass::boolean) {
            const auto condition = lower_hir_expression(*value, 1U);
            if (!condition) {
                return false;
            }
            if (!lower_dynamic_field()) {
                return false;
            }
            const auto branch = static_cast<InstructionIndex>(
                process_.operations.size());
            process_.operations.emplace_back(Branch {
                *condition, 0U, 0U, UnknownBranchPolicy::error });
            const auto true_start = static_cast<InstructionIndex>(
                process_.operations.size());
            const auto true_text = allocate_string_register();
            // The string representation of an identifier value is in
            // lower case (IEEE 1076-2008 5.7), as 'IMAGE gives it.
            process_.operations.emplace_back(LoadStringConstant {
                true_text, "true" });
            append_string(true_text);
            const auto skip_false = static_cast<InstructionIndex>(
                process_.operations.size());
            process_.operations.emplace_back(Jump { });
            const auto false_start = static_cast<InstructionIndex>(
                process_.operations.size());
            const auto false_text = allocate_string_register();
            process_.operations.emplace_back(LoadStringConstant {
                false_text, "false" });
            append_string(false_text);
            const auto end = static_cast<InstructionIndex>(
                process_.operations.size());
            process_.operations[branch] = Branch {
                *condition, true_start, false_start,
                UnknownBranchPolicy::error };
            process_.operations[skip_false] = Jump { end };
            return true;
        }
        // STD.TEXTIO declares WRITE for the predefined scalar and vector
        // types only; an enumeration type declared in the design has none
        // (IEEE 1076-2008 16.4).
        const auto user_enumeration = [&] {
            const auto subtype = hir_vhdl_expression_subtype(*value);
            // Nor does it for the STANDARD enumerations SEVERITY_LEVEL,
            // FILE_OPEN_KIND and FILE_OPEN_STATUS; it does for BIT,
            // BOOLEAN and CHARACTER (by the stored type identity, 16.3).
            const auto typed = specialized_hir_unit_->find_expression(*value);
            switch (vhdl_value_standard_type(typed ? typed->vhdl : nullptr,
                subtype ? hir_vhdl_standard_type(*subtype)
                        : support::StandardDeclaration::none)) {
            case support::StandardDeclaration::severity_level:
            case support::StandardDeclaration::file_open_kind:
            case support::StandardDeclaration::file_open_status:
                return true;
            case support::StandardDeclaration::bit:
            case support::StandardDeclaration::boolean:
            case support::StandardDeclaration::character:
                return false;
            default:
                break;
            }
            auto type_id = subtype ? subtype->type_mark.target
                                   : semantic::TypeId { };
            std::unordered_set<std::uint32_t> visited;
            while (type_id.valid() && visited.insert(type_id.value()).second) {
                const auto type = specialized_hir_unit_->find_type(type_id);
                if (!type || type->vhdl == nullptr) {
                    return false;
                }
                if (type->vhdl->form
                    == semantic::vhdl::TypeForm::enumeration) {
                    return !semantic::vhdl_native_logic9(
                        *specialized_hir_unit_, type_id);
                }
                if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
                    && type->vhdl->form
                        != semantic::vhdl::TypeForm::alias) {
                    return false;
                }
                type_id = type->vhdl->base.type_mark.target;
            }
            return false;
        }();
        // Other scalar and array values: WRITE appends the value's image
        // without character-literal quotes (IEEE 1076-2008 16.4), as
        // TO_STRING produces it.
        if (user_enumeration) {
            return fail("FSIM-ELAB-VHTEXTIO-009",
                "STD.TEXTIO declares no WRITE for a value of this "
                "enumeration type");
        }
        // WRITE of a CHARACTER appends the character itself, a control
        // character too (16.4: VALUE is the element written), never its
        // image (audit r36 O1: `write(l, soh)` wrote "soh").
        if (const auto subtype = hir_vhdl_expression_subtype(*value);
            [&] {
                const auto typed = specialized_hir_unit_->find_expression(*value);
                return vhdl_value_standard_type(typed ? typed->vhdl : nullptr,
                           subtype ? hir_vhdl_standard_type(*subtype)
                                   : support::StandardDeclaration::none)
                    == support::StandardDeclaration::character;
            }()) {
            if (const auto code = lower_hir_expression(*value, 8U);
                code && register_width(*code) == 8U) {
                const auto text = allocate_string_register();
                process_.operations.emplace_back(LoadStringConstant { text, { } });
                process_.operations.emplace_back(hir_format_packed(text, *code,
                    8U, OutputFormat::character));
                if (!lower_dynamic_field()) {
                    return false;
                }
                append_string(text);
                return true;
            }
        }
        if (const auto image = lower_hir_vhdl_runtime_image(*value,
                std::nullopt, OutputFormat::binary, false)) {
            if (!lower_dynamic_field()) {
                return false;
            }
            append_string(*image);
            return true;
        }
        return fail("FSIM-ELAB-VHTEXTIO-009",
            "bounded TextIO write supports integer, boolean, bit, and "
            "string values");
    }

    // VHDL-2008 implicit WRITE(F, VALUE) of a STRING to a TEXT file such as
    // OUTPUT appends the characters without a line terminator (5.5.2).
    if (const auto target = actual("f", 0U), text = actual("value", 1U);
        name == FileProcedure::write && target && text
        && call.procedure_arguments.size() == 2U
        && hir_expression_is_string(*text, hir_process_scope_)) {
        std::optional<RegisterId> handle;
        if (standard_output(*target)) {
            handle = allocate_register(32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(
                LoadConstant { *handle, unsigned_value(1U, 32U) });
        } else if (const auto text_file = file_actual(0U);
            text_file && standard_text_file(text_file->first)) {
            handle = *text_file->second.local;
        }
        if (handle) {
            const auto lowered = lower_hir_string_expression(*text);
            if (!lowered) {
                return false;
            }
            process_.operations.emplace_back(FileWriteString {
                *handle, *lowered, { }, { }, false, false });
            return true;
        }
    }
    const auto direct_file = file_actual(0U);
    const auto value = actual("value", 1U);
    const auto length = name == FileProcedure::read ? actual("length", 2U) : std::nullopt;
    if (!direct_file || !value
        || (call.procedure_arguments.size() != 2U
            && !(length && call.procedure_arguments.size() == 3U))) {
        return fail("FSIM-ELAB-VHFILE-010",
            "direct VHDL file read/write requires a file object and one "
            "value");
    }
    const auto element_subtype = file_element_subtype(
        direct_file->first);
    const auto result = element_subtype
        ? lower_hir_vhdl_file_image(name == FileProcedure::write,
              *direct_file->second.local, *element_subtype, *value, length, span)
        : HirVhdlFileImageResult::unsupported;
    if (result == HirVhdlFileImageResult::unsupported) {
        return fail("FSIM-ELAB-VHFILE-011",
            "direct VHDL file I/O supports scalar, record and array "
            "elements with text images");
    }
    return result == HirVhdlFileImageResult::lowered;
}

void Lowerer::emit_hir_vhdl_string_splice(const StringRegisterId whole,
    const StringRegisterId part, const HirVhdlSlicePositions& positions)
{
    // head = whole[0 .. first-1], tail = whole[max(last+1, first) ..]: a
    // null slice (last before first) keeps every character.
    const auto one = load_integer(1, 32U, frontend::ValueDomain::Integer);
    const auto zero_index = load_integer(0, 32U, frontend::ValueDomain::Integer);
    const auto length = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(StringLength { length, whole });
    const auto last_index = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::subtract, last_index, length, one });
    // (A null slice may lie past the end, `s(20 to 10)`: the head is then
    // the whole string.)
    const auto first_before = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::subtract, first_before, positions.first, one });
    const auto beyond = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(
        Binary { BinaryOperator::less_signed, beyond, last_index, first_before });
    const auto before = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(
        ConditionalSelect { before, beyond, last_index, first_before });
    const auto past = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::add, past, positions.last, one });
    const auto behind = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(
        Binary { BinaryOperator::less_signed, behind, past, positions.first });
    const auto after = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(
        ConditionalSelect { after, behind, positions.first, past });
    const auto substring = [&](const RegisterId first, const RegisterId last) {
        StringMethod method;
        method.operation = StringMethodOperator::substr;
        method.source = whole;
        method.string_destination = allocate_string_register();
        method.first = first;
        method.second = last;
        process_.operations.emplace_back(method);
        return method.string_destination;
    };
    const auto head = substring(zero_index, before);
    const auto tail = substring(after, last_index);
    process_.operations.emplace_back(ConcatenateStrings { whole, { head, part, tail } });
}

bool Lowerer::hir_vhdl_written_name_slice(const semantic::ExpressionId slice) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto written = specialized_hir_unit_->find_expression(slice);
    // (A written slice is prefix, left and right with its direction; a
    // range-attribute slice `s(r'range)` is an index node typed as a
    // slice.)
    if (!written || written->vhdl == nullptr
        || written->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || written->vhdl->operands.size() != 3U
        || written->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none) {
        return false;
    }
    const auto base = specialized_hir_unit_->find_expression(written->vhdl->operands.front());
    return base && base->vhdl != nullptr
        && base->vhdl->kind == semantic::vhdl::ExpressionKind::name;
}

bool Lowerer::hir_vhdl_slice_form(const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& form = *expression->vhdl;
    return (form.kind == semantic::vhdl::ExpressionKind::slice
               && form.operands.size() == 3U)
        || (form.kind == semantic::vhdl::ExpressionKind::index
            && form.operands.size() == 2U
            && form.interpretation == semantic::vhdl::Interpretation::slice);
}

std::optional<Lowerer::HirVhdlSlicePositions>
Lowerer::lower_hir_vhdl_slice_root_positions(
    const semantic::ExpressionId slice_id, const std::size_t depth)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(slice_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.empty()) {
        return std::nullopt;
    }
    const auto prefix = expression->vhdl->operands.front();
    if (!hir_vhdl_slice_form(prefix)) {
        return lower_hir_vhdl_slice_positions(slice_id);
    }
    if (depth >= 64U) {
        return std::nullopt;
    }
    // A slice keeps its prefix's index values (8.5): the positions within
    // the inner slice, moved by the inner slice's first position in the
    // object (positions count from 0; audit r35 O1: `v(2 to 5)(2 to 3) :=
    // "XY"` wrote from the first character).
    const auto inner = lower_hir_vhdl_slice_root_positions(prefix, depth + 1U);
    const auto outer = inner ? lower_hir_vhdl_slice_positions(slice_id)
                             : std::nullopt;
    if (!outer) {
        return std::nullopt;
    }
    const auto offset = inner->first;
    const auto moved = [&](const RegisterId position) {
        const auto result = allocate_register(32U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(IntegerBinary {
            IntegerBinaryOperator::add, result, position, offset });
        return result;
    };
    return HirVhdlSlicePositions { moved(outer->first), moved(outer->last) };
}

std::optional<Lowerer::HirVhdlSlicePositions>
Lowerer::lower_hir_vhdl_slice_positions(const semantic::ExpressionId slice_id)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(slice_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.empty()) {
        return std::nullopt;
    }
    const auto& slice = *expression->vhdl;
    // A written slice's bounds, or a range selector's (`s(r'RANGE)`, 8.5).
    const auto bounds = lower_hir_vhdl_slice_bounds(slice_id);
    if (!bounds) {
        return std::nullopt;
    }
    // The positions of a null slice, whose bounds may lie anywhere (8.5):
    // no character, from the first on.
    const auto selected_positions = [&](const RegisterId not_null,
                                        const RegisterId first,
                                        const RegisterId last) {
        const auto select = [&](const RegisterId position,
                                const std::int64_t of_null) {
            const auto result
                = allocate_register(32U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(ConditionalSelect { result,
                not_null, position,
                load_integer(of_null, 32U, frontend::ValueDomain::Integer) });
            return result;
        };
        const auto first_position = select(first, 0);
        return HirVhdlSlicePositions { first_position, select(last, -1) };
    };
    const auto prefix_subtype
        = hir_vhdl_expression_subtype(slice.operands.front());
    const auto range = prefix_subtype
        ? std::ranges::find_if(prefix_subtype->constraints,
              [](const semantic::vhdl::RangeConstraint& constraint) {
                  return constraint.kind == semantic::vhdl::RangeKind::array_index;
              })
        : decltype(prefix_subtype->constraints.end()) { };
    if (!prefix_subtype || range == prefix_subtype->constraints.end()
        || !hir_range_left(*range)) {
        // A STRING whose index range only run time gives (a LINE's
        // designated STRING, a formal's, KF-1217-54): positions from its
        // run-time left bound and direction. The slice's direction against
        // its prefix's is checked where the slice is read.
        std::optional<HirVhdlStringIndexBase> base;
        if (hir_vhdl_runtime_string_prefix(slice.operands.front())) {
            base = lower_hir_vhdl_string_index_base(
                hir_vhdl_runtime_string_bounds(slice.operands.front()));
        } else if (hir_vhdl_slice_form(slice.operands.front())) {
            // A slice of a slice whose range only run time gives
            // (`v(k to 5)(3 to 4)`): the inner slice's own index range
            // (8.5), as its value is read (audit r35 O1).
            const auto inner = lower_hir_vhdl_string_slice(slice.operands.front());
            if (inner) {
                base = HirVhdlStringIndexBase {
                    inner->left, inner->descending_register, inner->descending };
            }
        }
        if (!base) {
            return std::nullopt;
        }
        const auto first_position = lower_hir_vhdl_string_position(*base, bounds->left);
        const auto last_position = lower_hir_vhdl_string_position(*base, bounds->right);
        const auto compare = [&](const BinaryOperator operation,
                                 const RegisterId lhs, const RegisterId rhs) {
            const auto result = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary { operation, result, lhs, rhs });
            return result;
        };
        const auto ascending_not_null = compare(
            BinaryOperator::less_equal_signed, bounds->left, bounds->right);
        const auto descending_not_null = compare(
            BinaryOperator::greater_equal_signed, bounds->left, bounds->right);
        auto not_null = bounds->descending ? descending_not_null : ascending_not_null;
        if (bounds->descending_register) {
            not_null = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(ConditionalSelect { not_null,
                *bounds->descending_register, descending_not_null, ascending_not_null });
        }
        return selected_positions(not_null, first_position, last_position);
    }
    // A slice has its prefix's direction, a null one too (8.5; owner
    // Q-R31-1): a direction known only at run time (the range of a formal
    // that takes its actual's, 4.2.2.2) is checked when the slice is
    // evaluated, and a null slice selects no position.
    std::optional<RegisterId> not_null;
    if (bounds->descending_register) {
        const auto compare = [&](const BinaryOperator operation,
                                 const RegisterId lhs, const RegisterId rhs) {
            const auto result
                = allocate_register(1U, frontend::ValueDomain::Logic4);
            process_.operations.emplace_back(
                Binary { operation, result, lhs, rhs });
            return result;
        };
        const auto ascending_not_null = compare(
            BinaryOperator::less_equal_signed, bounds->left, bounds->right);
        const auto descending_not_null = compare(
            BinaryOperator::greater_equal_signed, bounds->left, bounds->right);
        not_null = allocate_register(1U, frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(ConditionalSelect { *not_null,
            *bounds->descending_register, descending_not_null,
            ascending_not_null });
        // A null slice too (owner Q-R31-1).
        const auto wrong_direction = compare(BinaryOperator::bit_xor,
            *bounds->descending_register,
            load_integer(range->descending ? 1 : 0, 1U, frontend::ValueDomain::Bit2));
        const auto branch
            = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Branch { });
        const auto failure
            = static_cast<InstructionIndex>(process_.operations.size());
        process_.operations.emplace_back(Report {
            "VHDL slice direction differs from the direction of the index "
            "range of its prefix",
            runtime::simir::AssertionSeverity::failure,
            runtime_source_location(hir_source_span(slice.source)),
            runtime::simir::RunTimeCheck::index_range,
        });
        process_.operations.emplace_back(Halt { false });
        process_.operations[branch] = Branch { wrong_direction, failure,
            static_cast<InstructionIndex>(process_.operations.size()),
            UnknownBranchPolicy::when_false };
    } else if (range->descending != bounds->descending) {
        return std::nullopt;
    }
    const bool descending = range->descending;
    const auto base_left = hir_range_left(*range);
    if (!base_left) {
        return std::nullopt;
    }
    const std::optional<RegisterId> first = bounds->left;
    const std::optional<RegisterId> last = bounds->right;
    const auto base
        = load_integer(*base_left, 32U, frontend::ValueDomain::Integer);
    const auto position = [&](const RegisterId bound) {
        const auto result
            = allocate_register(32U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(IntegerBinary {
            IntegerBinaryOperator::subtract, result,
            descending ? base : bound, descending ? bound : base });
        return result;
    };
    const auto first_position = position(*first);
    const auto last_position = position(*last);
    if (!not_null) {
        // (A slice whose length is known isn't checked when it executes.)
        const auto length = hir_vhdl_symbolic_slice_length(slice_id);
        if (length && *length != 0U) {
            return HirVhdlSlicePositions { first_position, last_position };
        }
        not_null = allocate_register(1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::less_equal_signed, *not_null, first_position,
            last_position });
    }
    return selected_positions(*not_null, first_position, last_position);
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_bit_slice_text(
    const semantic::ExpressionId slice_id)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(slice_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || expression->vhdl->operands.size() != 3U) {
        return std::nullopt;
    }
    const auto prefix = expression->vhdl->operands.front();
    const auto width = hir_expression_width(prefix, hir_process_scope_);
    const auto domain = hir_expression_domain(prefix, hir_process_scope_);
    if (!width || *width == 0U || *width > maximum_string_bytes || !domain
        || *domain != frontend::ValueDomain::Bit2) {
        return std::nullopt;
    }
    const auto positions = lower_hir_vhdl_slice_positions(slice_id);
    const auto packed
        = positions ? lower_hir_expression(prefix, *width) : std::nullopt;
    if (!packed) {
        return std::nullopt;
    }
    const auto characters = allocate_string_register();
    process_.operations.emplace_back(
        LoadStringConstant { characters, std::string { } });
    process_.operations.emplace_back(
        hir_format_packed(characters, *packed, *width, OutputFormat::binary));
    StringMethod method;
    method.operation = StringMethodOperator::substr;
    method.source = characters;
    method.string_destination = allocate_string_register();
    method.first = positions->first;
    method.second = positions->last;
    process_.operations.emplace_back(method);
    return method.string_destination;
}

bool Lowerer::lower_hir_systemverilog_file_statement(
    const semantic::StatementId statement_id)
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->systemverilog == nullptr) {
        return false;
    }
    const auto& source = *statement->systemverilog;
    const auto lower_integer = [&](const semantic::ExpressionId expression)
        -> std::optional<RegisterId> {
        auto value = lower_hir_expression(
            expression,
            hir_expression_width(expression, hir_process_scope_)
                .value_or(32U));
        if (value && register_width(*value) != 32U) {
            value = resize_register(
                *value, 32U, hir_expression_signed(expression));
        }
        return value;
    };
    if (source.kind == semantic::sv::StatementKind::file_display) {
        if (!source.file_handle) {
            return false;
        }
        const auto handle = lower_integer(*source.file_handle);
        if (!handle) {
            return false;
        }
        const auto expression_scalar_kind = [&]
            (const semantic::ExpressionId expression) {
                const auto declaration_id = hir_referenced_declaration(
                    expression);
                const auto declaration = declaration_id
                    ? specialized_hir_unit_->find_declaration(
                          *declaration_id)
                    : std::nullopt;
                return declaration
                        && declaration->systemverilog != nullptr
                        && declaration->systemverilog->type
                    ? hir_declared_type_scalar_kind(
                          *declaration->systemverilog->type,
                          declaration->systemverilog->scope)
                    : frontend::SystemVerilogScalarKind::None;
            };
        const auto scalar_format_matches = [&]
            (const semantic::ExpressionId expression,
             const semantic::sv::OutputFormat format) {
                const auto kind = expression_scalar_kind(expression);
                const auto real_kind
                    = frontend::is_real_scalar_kind(kind);
                const auto real_format
                    = format == semantic::sv::OutputFormat::real_scientific
                    || format == semantic::sv::OutputFormat::real_fixed
                    || format == semantic::sv::OutputFormat::real_general;
                return real_kind ? real_format
                    : kind == frontend::SystemVerilogScalarKind::Time
                    ? format == semantic::sv::OutputFormat::time
                        || format == semantic::sv::OutputFormat::decimal
                    : kind == frontend::SystemVerilogScalarKind::Chandle
                    ? format == semantic::sv::OutputFormat::hexadecimal
                    : !real_format
                        && format != semantic::sv::OutputFormat::time;
            };
        if (source.output_postponed) {
            MonitorInstall monitor;
            monitor.file_handle = *handle;
            monitor.newline = source.output_newline;
            monitor.one_shot = !source.output_monitor;
            const auto task_name = source.output_monitor
                ? std::string_view { "$fmonitor" }
                : std::string_view { "$fstrobe" };
            if (source.output_values.empty() && !source.output_format) {
                monitor.trailing_text = source.output_text;
                process_.operations.emplace_back(std::move(monitor));
                return true;
            }
            bool valid = true;
            std::string pending_prefix;
            const auto append_value = [&]
                (const semantic::sv::OutputValue& output) {
                    auto prefix = std::move(pending_prefix)
                        + output.prefix;
                    if (output.format
                        == semantic::sv::OutputFormat::hierarchy) {
                        pending_prefix = std::move(prefix) + hir_scope_hierarchy();
                        return;
                    }
                    if (output.format
                        == semantic::sv::OutputFormat::library) {
                        pending_prefix = std::move(prefix) + hir_library_cell();
                        return;
                    }
                    MonitorValue value;
                    value.prefix = std::move(prefix);
                    value.minimum_width = output.minimum_width;
                    value.left_justify = output.left_justify;
                    value.zero_pad = output.zero_pad;
                    value.suppress_leading_zero
                        = output.suppress_leading_zero;
                    if (output.format
                        == semantic::sv::OutputFormat::time) {
                        value.kind = MonitorValueKind::time;
                        value.use_timeformat_width
                            = use_systemverilog_timeformat_width(
                                output.minimum_width,
                                output.suppress_leading_zero);
                        monitor.values.push_back(std::move(value));
                        return;
                    }
                    const auto expression = output.value
                        ? specialized_hir_unit_->find_expression(
                              *output.value)
                        : std::nullopt;
                    const auto span = expression
                            && expression->systemverilog != nullptr
                        ? hir_source_span(expression->systemverilog->source)
                        : hir_source_span(source.source);
                    if (!output.value
                        || !scalar_format_matches(
                            *output.value, output.format)) {
                        report("FSIM-ELAB-SVFILE-007",
                            std::string { task_name }
                                + " conversion is incompatible with the "
                                  "value type",
                            span);
                        valid = false;
                        return;
                    }
                    if (!expression
                        || expression->systemverilog == nullptr
                        || expression->systemverilog->kind
                            != semantic::sv::ExpressionKind::name) {
                        report("FSIM-ELAB-SVFILE-007",
                            std::string { task_name }
                                + " requires direct packed-signal value "
                                  "expressions",
                            span);
                        valid = false;
                        return;
                    }
                    const auto declaration = hir_referenced_declaration(
                        *output.value);
                    const auto binding = declaration
                        ? hir_runtime_binding(
                              *declaration, hir_process_scope_, false)
                        : std::nullopt;
                    if (!binding || !binding->signal) {
                        report("FSIM-ELAB-020",
                            "unknown file-strobe signal '"
                                + expression->systemverilog->text + "'",
                            span);
                        valid = false;
                        return;
                    }
                    value.kind = MonitorValueKind::signal;
                    value.signal = *binding->signal;
                    value.format = runtime_output_format(output.format);
                    value.minimum_width = hir_systemverilog_decimal_width(
                        *output.value, value.format,
                        output.suppress_leading_zero || output.left_justify,
                        output.minimum_width);
                    value.scalar_kind = expression_scalar_kind(
                        *output.value);
                    value.signed_decimal
                        = value.format
                            == runtime::simir::OutputFormat::decimal
                        && hir_expression_signed(*output.value);
                    monitor.values.push_back(std::move(value));
                };
            if (!source.output_values.empty()) {
                for (const auto& output : source.output_values) {
                    append_value(output);
                }
                monitor.trailing_text = std::move(pending_prefix)
                    + source.output_trailing_text;
            } else {
                append_value(semantic::sv::OutputValue {
                    source.value,
                    *source.output_format,
                    source.output_prefix,
                    source.output_suppress_leading_zero,
                    source.output_minimum_width,
                    source.output_left_justify,
                    source.output_zero_pad,
                });
                monitor.trailing_text = std::move(pending_prefix)
                    + source.output_suffix;
            }
            if (valid && (!monitor.values.empty()
                    || !monitor.trailing_text.empty())) {
                process_.operations.emplace_back(std::move(monitor));
            }
            return true;
        }
        if (source.output_monitor) {
            return false;
        }
        const auto lower_output = [&]
            (const semantic::sv::OutputValue& output,
             std::string suffix,
             const bool newline) {
                if (output.format == semantic::sv::OutputFormat::hierarchy
                    || output.format == semantic::sv::OutputFormat::library) {
                    emit_deferred_assertion_action_effect(FileWriteLiteral {
                        *handle,
                        output.prefix
                            + (output.format
                                    == semantic::sv::OutputFormat::library
                                ? hir_library_cell()
                                : hir_scope_hierarchy())
                            + std::move(suffix),
                        newline,
                    });
                    return true;
                }
                if (!output.value) {
                    return false;
                }
                const bool pattern
                    = output.format == semantic::sv::OutputFormat::pattern;
                // `%p` writes an unpacked value as an assignment pattern,
                // a string in quotes and an enumeration value by name
                // (IEEE 1800-2017 21.2.1.7).
                if (pattern) {
                    const auto text = lower_hir_pattern_text(*output.value);
                    if (text.failed) {
                        return false;
                    }
                    if (text.text) {
                        const auto quote = text.quoted ? "\"" : "";
                        emit_deferred_assertion_action_effect(FileWriteString {
                            *handle, *text.text, output.prefix + quote,
                            quote + std::move(suffix), newline,
                        });
                        return true;
                    }
                }
                // A string variable printed with a radix format prints its
                // text, as `$display` does.
                const auto value_record
                    = specialized_hir_unit_->find_expression(*output.value);
                const bool string_variable = value_record
                    && value_record->systemverilog != nullptr
                    && value_record->systemverilog->kind
                        != semantic::sv::ExpressionKind::string_literal;
                if ((output.format == semantic::sv::OutputFormat::string
                        || output.format
                            == semantic::sv::OutputFormat::decimal
                        || (string_variable
                            && (output.format
                                    == semantic::sv::OutputFormat::binary
                                || output.format
                                    == semantic::sv::OutputFormat::octal
                                || output.format
                                    == semantic::sv::OutputFormat::
                                        hexadecimal)))
                    && hir_expression_is_string(
                        *output.value, hir_process_scope_)) {
                    const auto value = lower_hir_string_expression(
                        *output.value);
                    if (!value) {
                        return false;
                    }
                    emit_deferred_assertion_action_effect(FileWriteString {
                        *handle, *value, output.prefix,
                        std::move(suffix), newline,
                    });
                    return true;
                }
                auto kind = pattern
                    ? hir_systemverilog_scalar_kind(*output.value)
                    : expression_scalar_kind(*output.value);
                const auto format = pattern
                        && (frontend::is_real_scalar_kind(kind))
                    ? runtime::simir::OutputFormat::real_general
                    : runtime_output_format(output.format);
                const bool suppress_leading_zero
                    = output.suppress_leading_zero
                    || (pattern && output.minimum_width == 0U);
                const bool real_conversion
                    = (format == runtime::simir::OutputFormat::real_scientific
                        || format == runtime::simir::OutputFormat::real_fixed
                        || format == runtime::simir::OutputFormat::real_general)
                    && kind == frontend::SystemVerilogScalarKind::None;
                if (real_conversion) {
                    kind = frontend::SystemVerilogScalarKind::Real;
                }
                auto width = hir_expression_width(
                    *output.value, hir_process_scope_).value_or(32U);
                auto value = lower_hir_expression(*output.value, width,
                    real_conversion ? frontend::SystemVerilogScalarKind::None
                                    : kind);
                if (!value
                    || width > std::numeric_limits<std::uint32_t>::max()) {
                    return false;
                }
                if (real_conversion) {
                    value = convert_hir_integral_to_real(*value,
                        hir_expression_signed(*output.value),
                        frontend::SystemVerilogScalarKind::Real);
                    width = 64U;
                }
                emit_deferred_assertion_action_effect(FileWriteFormatted {
                    *handle,
                    *value,
                    static_cast<std::uint32_t>(width),
                    format,
                    output.prefix,
                    std::move(suffix),
                    newline,
                    format == runtime::simir::OutputFormat::decimal
                        && hir_expression_signed(*output.value),
                    suppress_leading_zero,
                    hir_systemverilog_decimal_width(*output.value, format,
                        suppress_leading_zero || output.left_justify,
                        output.minimum_width),
                    output.left_justify,
                    output.zero_pad,
                    kind,
                    output.precision,
                    format == runtime::simir::OutputFormat::time
                        ? hir_time_unit_femtoseconds()
                        : 0U,
                });
                return true;
            };
        if (!source.output_values.empty()) {
            for (std::size_t index { };
                index < source.output_values.size(); ++index) {
                const auto last = index + 1U
                    == source.output_values.size();
                if (!lower_output(
                        source.output_values[index],
                        last ? source.output_trailing_text
                             : std::string { },
                        last && source.output_newline)) {
                    return false;
                }
            }
            return true;
        }
        if (!source.output_format) {
            emit_deferred_assertion_action_effect(FileWriteLiteral {
                *handle, source.output_text, source.output_newline });
            return true;
        }
        if (!source.value) {
            return false;
        }
        return lower_output(
            semantic::sv::OutputValue {
                *source.value,
                *source.output_format,
                source.output_prefix,
                source.output_suppress_leading_zero,
                source.output_minimum_width,
                source.output_left_justify,
                source.output_zero_pad,
                source.output_precision,
            },
            source.output_suffix,
            source.output_newline);
    }
    if (source.kind != semantic::sv::StatementKind::memory_transfer
        || !source.value || !source.target) {
        return false;
    }
    const auto path = lower_hir_filename(*source.value);
    // The memory is a module's array or a subprogram's local or formal one
    // (IEEE 1800-2017 21.4).
    const auto binding = hir_container_object_binding(*source.target);
    if (!path || !binding || binding->type == nullptr
        || (!source.memory_write && binding->read_only)
        || (!binding->local
            && static_cast<std::size_t>(binding->object)
                >= design_.container_object_info_.size())) {
        report("FSIM-ELAB-SVMEMORY-003",
            "memory transfer requires a writable fixed-array object",
            hir_source_span(source.source));
        return true;
    }
    // A dynamic array, queue or integral-indexed associative array of
    // packed elements is a memory too (IEEE 1800-2017 21.4.1, 21.5.3).
    const auto& type = *binding->type;
    if (!type.fixed
        && (type.element_kind != ContainerElementKind::Packed
            || (type.associative
                && (type.string_indices || type.index_width > 64U)))) {
        report("FSIM-ELAB-SVMEMORY-003",
            "$readmem*/$writemem* requires an array of packed elements with "
            "integral indices",
            hir_source_span(source.source));
        return true;
    }
    const auto target = binding->local
        ? *binding->local
        : allocate_container_register(type);
    if (!binding->local) {
        process_.operations.emplace_back(ReadContainerObject {
            target, ContainerRef::direct(binding->object) });
    }
    const auto lower_bound = [&](const std::size_t index)
        -> std::optional<RegisterId> {
        return index < source.task_arguments.size()
                && source.task_arguments[index].actual
            ? lower_integer(*source.task_arguments[index].actual)
            : std::optional<RegisterId> { };
    };
    const auto start = lower_bound(0U);
    const auto finish = lower_bound(1U);
    process_.operations.emplace_back(LoadMemory {
        target, *path, start, finish,
        source.memory_hex, source.memory_write,
    });
    if (!source.memory_write && !binding->local) {
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(binding->object), target, std::nullopt });
    }
    return true;
}

Lowerer::HirPatternText Lowerer::lower_hir_pattern_text(
    const semantic::ExpressionId value)
{
    if (hir_static_container_expression_type(value)) {
        const auto container = lower_hir_static_container_value(value);
        if (!container) {
            return { .failed = true, .text = std::nullopt };
        }
        const auto text = allocate_string_register();
        process_.operations.emplace_back(
            FormatContainerPattern { text, container->value });
        return { .failed = false, .text = text };
    }
    if (hir_expression_is_string(value, hir_process_scope_)) {
        const auto text = lower_hir_string_expression(value);
        if (!text) {
            return { .failed = true, .text = std::nullopt };
        }
        return { .failed = false, .text = *text, .quoted = true };
    }
    if (const auto name
        = lower_hir_systemverilog_enumeration_value_name(value)) {
        return { .failed = false, .text = *name };
    }
    return { };
}


bool Lowerer::hir_filename_operand(const semantic::ExpressionId expression,
    const semantic::ScopeId scope) const
{
    if (hir_expression_is_string(expression, scope)) {
        return true;
    }
    // An integral variable may hold the name (IEEE 1800-2017 21.3.1); a
    // numeric literal is not a filename.
    if (const auto literal = specialized_hir_unit_ != nullptr
            ? specialized_hir_unit_->find_expression(expression)
            : std::nullopt;
        literal && literal->systemverilog != nullptr
        && (literal->systemverilog->kind
                == semantic::sv::ExpressionKind::integer_literal
            || literal->systemverilog->kind
                == semantic::sv::ExpressionKind::logic_literal)) {
        return false;
    }
    const auto width = hir_expression_width(expression, scope);
    const auto domain = hir_expression_domain(expression, scope);
    return width && *width != 0U && domain
        && (*domain == frontend::ValueDomain::Bit2
            || *domain == frontend::ValueDomain::Logic4);
}

std::optional<StringRegisterId> Lowerer::lower_hir_filename(
    const semantic::ExpressionId expression)
{
    if (hir_expression_is_string(expression, hir_process_scope_)) {
        return lower_hir_string_expression(expression);
    }
    const auto width = hir_expression_width(expression, hir_process_scope_);
    if (!width || *width == 0U) {
        return std::nullopt;
    }
    const auto value = lower_hir_expression(expression, *width);
    if (!value) {
        return std::nullopt;
    }
    // The characters of an integral file name; leading zero bytes are not
    // part of the name (IEEE 1800-2017 11.10).
    const auto destination = allocate_string_register();
    process_.operations.emplace_back(LoadStringConstant { destination, { } });
    auto operation = hir_format_packed(destination, *value,
        register_width(*value), runtime::simir::OutputFormat::string);
    operation.suppress_leading_zero = true;
    process_.operations.emplace_back(operation);
    return destination;
}

bool Lowerer::hir_text_operand(
    const semantic::ExpressionId expression,
    const semantic::ScopeId process_scope) const
{
    if (hir_expression_is_string(expression, process_scope)) {
        return true;
    }
    const auto width = hir_expression_width(expression, process_scope);
    return width && *width != 0U
        && !frontend::is_real_scalar_kind(
            hir_systemverilog_scalar_kind(expression));
}

std::optional<Lowerer::HirFileContainerTarget>
Lowerer::hir_file_container_target(const semantic::ExpressionId expression) const
{
    std::optional<HirFileContainerTarget> keyed;
    if (const auto binding = hir_container_object_binding(expression);
        binding && !binding->local) {
        keyed = HirFileContainerTarget { binding->object, binding->read_only };
    }
    if (semantic::lookup_verify_enabled() && !hierarchical_verifying_) {
        const auto name = hir_name(expression);
        const auto object = name ? container_objects_.find(*name)
                                 : container_objects_.end();
        const auto old = object == container_objects_.end()
            ? std::nullopt
            : std::optional { HirFileContainerTarget { object->second,
                  read_only_container_objects_.contains(object->second) } };
        if (old.has_value() != keyed.has_value()
            || (old
                && (old->object != keyed->object
                    || old->read_only != keyed->read_only))) {
            std::fprintf(stderr,
                "hir_file_container_target: '%s' in '%s': keyed %d, name %d\n",
                name ? name->c_str() : "?", hierarchy_.c_str(),
                keyed ? static_cast<int>(keyed->object) : -1,
                old ? static_cast<int>(old->object) : -1);
            semantic::lookup_mismatch("hir_file_container_target");
        }
    }
    return keyed;
}

} // namespace fsim::elaboration
