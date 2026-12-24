// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/systemverilog_type_descriptor.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_structure_image.hpp"
#include "fsim/support/systemverilog_literal.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <set>
#include <string>
#include <string_view>

namespace fsim::semantic {
namespace {

    using Kind = SystemVerilogTypeDescriptor::Kind;

    [[nodiscard]] std::string lowered(std::string_view text)
    {
        std::string result { text };
        std::ranges::transform(result, result.begin(), [](const char c) {
            return static_cast<char>(
                c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        });
        return result;
    }

    struct Atom {
        support::SystemVerilogBuiltinType builtin;
        std::uint64_t bits;
        bool is_signed;
        bool four_state;
    };

    constexpr std::array atoms {
        Atom { support::SystemVerilogBuiltinType::byte, 8U, true, false },
        Atom { support::SystemVerilogBuiltinType::shortint, 16U, true, false },
        Atom { support::SystemVerilogBuiltinType::int_type, 32U, true, false },
        Atom { support::SystemVerilogBuiltinType::longint, 64U, true, false },
        Atom { support::SystemVerilogBuiltinType::integer, 32U, true, true },
        Atom { support::SystemVerilogBuiltinType::time, 64U, false, true },
    };

    [[nodiscard]] std::optional<std::int64_t> bound(
        const SpecializedHirUnit& unit,
        const std::optional<std::int64_t> value,
        const std::optional<ExpressionId> expression)
    {
        if (value) {
            return value;
        }
        return expression ? unit.evaluate_integral_expression(*expression)
                          : std::nullopt;
    }

    [[nodiscard]] SystemVerilogTypeDescriptor::Dimension dimension(
        const SpecializedHirUnit& unit, const sv::PackedRange& range)
    {
        return SystemVerilogTypeDescriptor::Dimension {
            bound(unit, range.left, range.left_expression),
            bound(unit, range.right, range.right_expression),
            { },
            { },
            false,
            std::nullopt,
        };
    }

    [[nodiscard]] std::optional<std::uint64_t> dimension_length(
        const SystemVerilogTypeDescriptor::Dimension& dimension)
    {
        if (!dimension.left || !dimension.right) {
            return std::nullopt;
        }
        const auto distance = *dimension.left >= *dimension.right
            ? static_cast<std::uint64_t>(*dimension.left - *dimension.right)
            : static_cast<std::uint64_t>(*dimension.right - *dimension.left);
        return distance + 1U;
    }

    [[nodiscard]] SystemVerilogTypeDescriptor vector_type(
        const std::uint64_t bits, const bool is_signed, const bool four_state)
    {
        SystemVerilogTypeDescriptor result;
        result.kind = Kind::integer_vector;
        result.builtin = four_state ? support::SystemVerilogBuiltinType::logic : support::SystemVerilogBuiltinType::bit;
        result.is_signed = is_signed;
        result.four_state = four_state;
        result.bits = bits;
        if (bits > 1U) {
            result.packed.push_back({
                static_cast<std::int64_t>(bits - 1U), 0, { }, { }, false,
                std::nullopt });
        }
        return result;
    }

    [[nodiscard]] bool real_kind(const Kind kind) noexcept
    {
        return kind == Kind::real || kind == Kind::shortreal
            || kind == Kind::realtime;
    }

    [[nodiscard]] bool integral_kind(const Kind kind) noexcept
    {
        return kind == Kind::integer_atom || kind == Kind::integer_vector
            || kind == Kind::enumeration;
    }

    [[nodiscard]] std::optional<SystemVerilogTypeDescriptor>
    describe_declaration(const SpecializedHirUnit& unit,
        const DeclarationId declaration)
    {
        const auto view = unit.find_declaration(declaration);
        if (!view || view->systemverilog == nullptr
            || !view->systemverilog->type) {
            return std::nullopt;
        }
        return describe_systemverilog_type(
            unit, *view->systemverilog->type, view->systemverilog->scope);
    }

} // namespace

std::optional<std::uint64_t> SystemVerilogTypeDescriptor::total_bits() const
{
    if (!bits) {
        return std::nullopt;
    }
    auto total = *bits;
    for (const auto& dimension : unpacked) {
        const auto length = dimension_length(dimension);
        if (!dimension.container.empty() || !length) {
            return std::nullopt;
        }
        total *= *length;
    }
    return total;
}

std::string SystemVerilogTypeDescriptor::canonical(const bool queue_bounds) const
{
    std::string result;
    // An integer atom of predefined width matches the simple bit vector of
    // the same state count, signedness and [width-1:0] range (IEEE
    // 1800-2023 6.22.1 e), so both spell that vector; reg is logic (6.11.2).
    const bool atom_vector = kind == Kind::integer_atom && bits
        && packed.empty()
        && support::systemverilog_integer_atom(builtin);
    switch (kind) {
    case Kind::integer_atom:
    case Kind::integer_vector:
        result = atom_vector ? (four_state ? "logic" : "bit")
            : builtin == support::SystemVerilogBuiltinType::reg ? std::string { "logic" }
                                  : std::string {
                                        support::systemverilog_builtin_type_name(
                                            builtin) };
        break;
    case Kind::real:
        result = "real";
        break;
    case Kind::shortreal:
        result = "shortreal";
        break;
    case Kind::realtime:
        // realtime is a synonym for real (IEEE 1800-2017 6.12).
        result = "real";
        break;
    case Kind::string:
        result = "string";
        break;
    case Kind::chandle:
        result = "chandle";
        break;
    case Kind::event:
        result = "event";
        break;
    case Kind::enumeration:
    case Kind::structure:
    case Kind::union_type:
    case Kind::class_handle:
    case Kind::interface:
    case Kind::other:
        result = "@" + std::to_string(static_cast<int>(kind)) + ":"
            + (nominal && kind != Kind::class_handle
                    ? std::to_string(nominal->value()) : nominal_name);
        break;
    }
    if (kind == Kind::integer_vector || kind == Kind::integer_atom) {
        result += is_signed ? " signed" : " unsigned";
    }
    const auto append = [&](const std::vector<Dimension>& dimensions) {
        for (const auto& dimension : dimensions) {
            result += '[';
            if (!dimension.container.empty()) {
                result += dimension.container;
                // Associative arrays match with matching index types
                // (6.22.1 f).
                if (!dimension.index.empty()) {
                    result += dimension.index.front().canonical(queue_bounds);
                }
                if (queue_bounds && dimension.right) {
                    result += ':' + std::to_string(*dimension.right);
                }
            } else {
                result += dimension.left ? std::to_string(*dimension.left)
                                         : std::string { "?" };
                result += ':';
                result += dimension.right ? std::to_string(*dimension.right)
                                          : std::string { "?" };
            }
            result += ']';
        }
    };
    if (atom_vector) {
        result += '[' + std::to_string(*bits - 1U) + ":0]";
    }
    append(packed);
    if (!unpacked.empty()) {
        result += " $";
        append(unpacked);
    }
    return result;
}

std::optional<sv::TypeReference> systemverilog_type_reference(
    const SystemVerilogTypeDescriptor& type)
{
    sv::TypeReference result;
    result.signed_value = type.is_signed;
    result.four_state = type.four_state;
    switch (type.kind) {
    case Kind::integer_atom:
        sv::set_builtin_type(result, type.builtin);
        result.value_form = sv::TypeForm::packed_integral;
        result.executable_width = type.bits;
        // An integer atom carries its native range, as declared.
        if (type.bits) {
            sv::PackedRange native;
            native.left = static_cast<std::int64_t>(*type.bits - 1U);
            native.right = 0;
            native.descending = true;
            result.packed_range = native;
        }
        break;
    case Kind::integer_vector: {
        sv::set_builtin_type(result, type.builtin);
        result.value_form = sv::TypeForm::packed_integral;
        for (const auto& dimension : type.packed) {
            if (!dimension.left || !dimension.right) {
                return std::nullopt;
            }
            sv::PackedRange range;
            range.left = dimension.left;
            range.right = dimension.right;
            range.descending = *dimension.left >= *dimension.right;
            result.packed_dimensions.push_back(range);
        }
        if (result.packed_dimensions.size() == 1U) {
            result.packed_range = result.packed_dimensions.front();
            result.packed_dimensions.clear();
        } else if (!result.packed_dimensions.empty() && type.bits) {
            sv::PackedRange flattened;
            flattened.left = static_cast<std::int64_t>(*type.bits - 1U);
            flattened.right = 0;
            flattened.descending = true;
            result.packed_range = flattened;
        }
        result.executable_width = type.bits;
        break;
    }
    case Kind::real:
    case Kind::realtime:
        sv::set_builtin_type(result, support::SystemVerilogBuiltinType::real);
        result.executable_width = 64U;
        break;
    case Kind::shortreal:
        sv::set_builtin_type(result, support::SystemVerilogBuiltinType::shortreal);
        result.executable_width = 32U;
        break;
    case Kind::string:
        sv::set_builtin_type(result, support::SystemVerilogBuiltinType::string);
        result.value_form = sv::TypeForm::string;
        break;
    case Kind::chandle:
        sv::set_builtin_type(result, support::SystemVerilogBuiltinType::chandle);
        break;
    case Kind::event:
        sv::set_builtin_type(result, support::SystemVerilogBuiltinType::event);
        break;
    default:
        if (!type.nominal) {
            return std::nullopt;
        }
        result.target.target = *type.nominal;
        sv::set_type_target_identifier(result, type.nominal_name);
        break;
    }
    if (!type.unpacked.empty()) {
        for (const auto& dimension : type.unpacked) {
            if (!dimension.container.empty() || !dimension.left
                || !dimension.right) {
                return std::nullopt;
            }
            sv::PackedRange range;
            range.left = dimension.left;
            range.right = dimension.right;
            range.descending = *dimension.left >= *dimension.right;
            result.unpacked_dimensions.push_back(range);
        }
        result.container_form = sv::TypeForm::static_array;
    }
    return result;
}

bool systemverilog_types_match(const SystemVerilogTypeDescriptor& left,
    const SystemVerilogTypeDescriptor& right)
{
    return left.canonical() == right.canonical();
}

std::optional<SystemVerilogTypeDescriptor> describe_systemverilog_type_shape(
    const sv::TypeReference& resolved,
    const SystemVerilogTypeShapeContext& context)
{
    SystemVerilogTypeDescriptor result;
    result.is_signed = resolved.signed_value;
    result.four_state = resolved.four_state;
    const auto form = resolved.value_form.value_or(sv::TypeForm::unresolved);
    for (const auto& range : resolved.unpacked_dimensions) {
        result.unpacked.push_back(context.dimension(range));
    }
    if (resolved.container_form) {
        // A dynamic array, queue or associative array is an unpacked
        // dimension without bounds of its element type.
        std::string container;
        switch (*resolved.container_form) {
        case sv::TypeForm::dynamic_array:
            container = "dynamic";
            break;
        case sv::TypeForm::queue:
            container = "queue";
            break;
        case sv::TypeForm::associative_array:
            container = resolved.associative_index ? "associative:"
                                                   : "associative:*";
            break;
        default:
            break;
        }
        if (!container.empty() && resolved.container_element_types.size() == 1U) {
            auto element
                = context.describe(resolved.container_element_types.front());
            if (!element) {
                return std::nullopt;
            }
            SystemVerilogTypeDescriptor::Dimension dimension {
                std::nullopt, std::nullopt, container, { }, false,
                resolved.container_form };
            if (resolved.queue_maximum) {
                sv::PackedRange range;
                range.right_expression = resolved.queue_maximum;
                dimension.right = context.dimension(range).right;
            }
            if (*resolved.container_form == sv::TypeForm::associative_array) {
                dimension.wildcard_index = !resolved.associative_index;
                if (resolved.associative_index_metadata) {
                    auto written
                        = sv::type_reference_from_associative_index_metadata(
                            *resolved.associative_index_metadata);
                    // A named index type is what its name denotes; the shape
                    // beside the name is a copy.
                    if (written.target.target.valid()) {
                        sv::TypeReference named;
                        named.target = written.target;
                        named.target_components
                            = std::move(written.target_components);
                        named.named = true;
                        written = std::move(named);
                    }
                    if (auto index = context.describe(written)) {
                        dimension.index.push_back(std::move(*index));
                    }
                }
            }
            element->unpacked.insert(
                element->unpacked.begin(), std::move(dimension));
            return element;
        }
        // A fixed-size array whose element type is an array itself, as it is
        // written or through its name (`typedef bit u_t[2]; u_t x[3];`).
        if (container.empty() && resolved.container_element_types.size() == 1U) {
            auto element
                = context.describe(resolved.container_element_types.front());
            if (element && !element->unpacked.empty()) {
                element->unpacked.insert(element->unpacked.begin(),
                    result.unpacked.begin(), result.unpacked.end());
                return element;
            }
        }
    }
    const auto atom = std::ranges::find(
        atoms, resolved.builtin, &Atom::builtin);
    // An integer atom may carry its native range ([31:0] for int).
    const auto native_range = [&] {
        if (!resolved.packed_range) {
            return true;
        }
        const auto& range = *resolved.packed_range;
        return atom != atoms.end() && !range.left_expression
            && !range.right_expression && range.descending
            && range.left == static_cast<std::int64_t>(atom->bits - 1U)
            && range.right == 0;
    };
    if (atom != atoms.end() && resolved.packed_dimensions.empty()
        && native_range()) {
        result.kind = Kind::integer_atom;
        result.builtin = atom->builtin;
        result.bits = atom->bits;
        result.four_state = atom->four_state;
        return result;
    }
    if (support::systemverilog_real_family(resolved.builtin)) {
        result.kind = resolved.builtin == support::SystemVerilogBuiltinType::shortreal ? Kind::shortreal
            : resolved.builtin == support::SystemVerilogBuiltinType::realtime        ? Kind::realtime
                                                     : Kind::real;
        result.bits = resolved.builtin == support::SystemVerilogBuiltinType::shortreal ? 32U : 64U;
        return result;
    }
    if (resolved.builtin == support::SystemVerilogBuiltinType::string || form == sv::TypeForm::string) {
        result.kind = Kind::string;
        return result;
    }
    if (resolved.builtin == support::SystemVerilogBuiltinType::chandle) {
        result.kind = Kind::chandle;
        return result;
    }
    if (resolved.builtin == support::SystemVerilogBuiltinType::event) {
        result.kind = Kind::event;
        return result;
    }
    if (form == sv::TypeForm::enumeration
        || form == sv::TypeForm::packed_structure
        || form == sv::TypeForm::unpacked_structure
        || form == sv::TypeForm::packed_union
        || form == sv::TypeForm::unpacked_union
        || form == sv::TypeForm::tagged_union
        || form == sv::TypeForm::class_handle) {
        result.kind = form == sv::TypeForm::enumeration ? Kind::enumeration
            : form == sv::TypeForm::class_handle         ? Kind::class_handle
            : form == sv::TypeForm::packed_structure
                || form == sv::TypeForm::unpacked_structure
            ? Kind::structure
            : Kind::union_type;
        result.packed_aggregate = form == sv::TypeForm::packed_structure
            || form == sv::TypeForm::packed_union;
        context.name(resolved, result);
        // A packed array of a named structure or union (`s_t [1:0]`, 7.4.1):
        // that type under the dimensions written over its name, without the
        // range of its own bits.
        if (result.packed_aggregate && resolved.composed_over.target.valid()
            && !resolved.packed_dimensions.empty()) {
            sv::TypeReference element;
            element.target = resolved.composed_over;
            element.target_components = resolved.composed_over_components;
            element.named = true;
            if (const auto named = context.describe(element);
                named && named->kind == result.kind) {
                result.nominal = named->nominal;
                result.nominal_name = named->nominal_name;
                for (auto range = resolved.packed_dimensions.begin();
                    std::next(range) != resolved.packed_dimensions.end();
                    ++range) {
                    result.packed.push_back(context.dimension(*range));
                }
                result.packed.insert(result.packed.end(),
                    named->packed.begin(), named->packed.end());
                return result;
            }
        }
    } else if (!resolved.interface_type.empty()) {
        result.kind = Kind::interface;
        result.nominal_name = resolved.interface_type + "."
            + resolved.interface_modport;
        return result;
    } else {
        result.kind = Kind::integer_vector;
        // `reg` and `logic` are the same type (IEEE 1800-2017 6.11.2).
        result.builtin = resolved.builtin == support::SystemVerilogBuiltinType::bit ? support::SystemVerilogBuiltinType::bit : support::SystemVerilogBuiltinType::logic;
        result.four_state = result.builtin == support::SystemVerilogBuiltinType::logic;
    }
    if (!resolved.packed_dimensions.empty()) {
        for (const auto& range : resolved.packed_dimensions) {
            result.packed.push_back(context.dimension(range));
        }
    } else if (resolved.packed_range) {
        result.packed.push_back(context.dimension(*resolved.packed_range));
    }
    return result;
}

std::optional<SystemVerilogTypeDescriptor> describe_systemverilog_type(
    const SpecializedHirUnit& unit, const sv::TypeReference& type,
    const ScopeId scope)
{
    // `type(expression)` as a data type (6.23).
    if (type.type_of) {
        return describe_systemverilog_expression_type(unit, *type.type_of);
    }
    const CompiledDesignResolver resolver { unit };
    const auto resolved
        = resolver.underlying_systemverilog_type(type, scope).value_or(type);
    SystemVerilogTypeDescriptor result;
    result.is_signed = resolved.signed_value;
    result.four_state = resolved.four_state;
    // An enumeration matches only itself (6.22.1), so the typedef chain is
    // followed only as far as an enumeration declaration.
    if (!resolved.container_form && !type.packed_range
        && type.packed_dimensions.empty()) {
        auto current = resolver.effective_systemverilog_type(type, scope)
                           .value_or(type);
        std::vector<TypeId> visited;
        while (current.target.target.valid()
            && std::ranges::find(visited, current.target.target)
                == visited.end()
            && current.unpacked_dimensions.empty()) {
            visited.push_back(current.target.target);
            const auto definition = unit.find_type(current.target.target);
            if (!definition || definition->systemverilog == nullptr) {
                break;
            }
            if (definition->systemverilog->form
                == sv::TypeForm::enumeration) {
                result.kind = Kind::enumeration;
                result.nominal = current.target.target;
                result.nominal_name = definition->systemverilog->name;
                // The typedef's declared type repeats the enumeration's
                // base range, which the nominal type already carries.
                sv::TypeReference nominal;
                nominal.target = current.target;
                nominal.target_components = current.target_components;
                if (const auto width
                    = unit.evaluate_systemverilog_type_width(nominal)) {
                    result.bits = *width;
                }
                return result;
            }
            if (definition->systemverilog->form != sv::TypeForm::alias) {
                break;
            }
            const auto& base = definition->systemverilog->base;
            current = resolver.effective_systemverilog_type(base, scope)
                          .value_or(base);
        }
    }
    const SystemVerilogTypeShapeContext context {
        [&](const sv::TypeReference& part) {
            return describe_systemverilog_type(unit, part, scope);
        },
        [&](const sv::PackedRange& range) { return dimension(unit, range); },
        [](const sv::TypeReference& named, SystemVerilogTypeDescriptor& named_type) {
            if (named.target.target.valid()) {
                named_type.nominal = named.target.target;
            }
            named_type.nominal_name = named_type.kind != Kind::class_handle
                    || named.class_identity.empty()
                ? lowered(named.target.spelling)
                : named.class_specialization.empty()
                ? named.class_identity
                : named.class_specialization;
        },
    };
    auto shape = describe_systemverilog_type_shape(resolved, context);
    if (!shape || (!shape->unpacked.empty() && shape->bits)
        || (resolved.container_form
            && *resolved.container_form != sv::TypeForm::static_array)) {
        return shape;
    }
    result = std::move(*shape);
    if (result.kind != Kind::integer_vector && result.kind != Kind::structure
        && result.kind != Kind::union_type && result.kind != Kind::enumeration
        && result.kind != Kind::class_handle) {
        return result;
    }
    // `bits` is the element width; unpacked dimensions are counted by
    // total_bits().
    auto element = type;
    if (element.container_form == sv::TypeForm::static_array) {
        element.container_form.reset();
    }
    element.unpacked_dimensions.clear();
    const bool own_unpacked = !type.unpacked_dimensions.empty();
    if (const auto width = own_unpacked || resolved.unpacked_dimensions.empty()
            ? unit.evaluate_systemverilog_type_width(element)
            : std::nullopt) {
        result.bits = *width;
    } else if (result.kind == Kind::integer_vector) {
        std::uint64_t bits = 1U;
        for (const auto& packed_dimension : result.packed) {
            const auto length = dimension_length(packed_dimension);
            if (!length) {
                return result;
            }
            bits *= *length;
        }
        result.bits = bits;
    }
    return result;
}

std::optional<SystemVerilogTypeDescriptor>
describe_systemverilog_expression_type(const SpecializedHirUnit& unit,
    const ExpressionId expression)
{
    const auto view = unit.find_expression(expression);
    if (!view || view->systemverilog == nullptr) {
        return std::nullopt;
    }
    const auto& record = *view->systemverilog;
    const auto operand = [&](const std::size_t index)
        -> std::optional<SystemVerilogTypeDescriptor> {
        return index < record.operands.size()
            ? describe_systemverilog_expression_type(
                  unit, record.operands[index])
            : std::nullopt;
    };
    switch (record.kind) {
    case sv::ExpressionKind::name: {
        if (!record.referenced_name || !record.referenced_name->selected) {
            return std::nullopt;
        }
        const auto declaration = unit.find_declaration(
            *record.referenced_name->selected);
        if (!declaration || declaration->systemverilog == nullptr) {
            return std::nullopt;
        }
        // A name of a type in `type(...)` denotes that type.
        if (declaration->systemverilog->form
                == sv::DeclarationForm::typedef_declaration
            || declaration->systemverilog->form
                == sv::DeclarationForm::type_parameter) {
            // The declaration the name selects, as analysis stored it.
            return describe_systemverilog_type(unit,
                sv::named_type_reference(*declaration->systemverilog),
                record.scope);
        }
        return describe_declaration(unit, *record.referenced_name->selected);
    }
    case sv::ExpressionKind::logic_literal:
        // An unbased unsized literal ('0, '1, 'x, 'z) is one bit when
        // self-determined (IEEE 1800-2023 5.7.1); a based literal has its
        // size, signedness and 4-state values like an integer literal.
        if (record.text.starts_with('\'')) {
            return vector_type(1U, false, true);
        }
        [[fallthrough]];
    case sv::ExpressionKind::integer_literal: {
        if (record.decimal_literal) {
            SystemVerilogTypeDescriptor result;
            result.kind = record.decimal_literal->kind
                    == sv::DecimalLiteralKind::time
                ? Kind::realtime
                : Kind::real;
            result.bits = 64U;
            return result;
        }
        // 5.7.1: an unsized decimal is an int, a based literal a vector of
        // its size, unsigned unless `s` is given.
        const auto literal = support::systemverilog_literal(record.text);
        if (!literal) {
            return std::nullopt;
        }
        if (literal->form == support::SystemVerilogLiteral::Form::decimal
            && literal->width() == 32U) {
            SystemVerilogTypeDescriptor result;
            result.kind = Kind::integer_atom;
            result.builtin = support::SystemVerilogBuiltinType::int_type;
            result.is_signed = true;
            result.bits = 32U;
            return result;
        }
        return vector_type(literal->width(), literal->is_signed,
            literal->form != support::SystemVerilogLiteral::Form::decimal);
    }
    case sv::ExpressionKind::boolean_literal:
        return vector_type(1U, false, false);
    case sv::ExpressionKind::string_literal: {
        const auto bytes = record.decoded_string
            ? std::max<std::size_t>(record.decoded_string->size(), 1U)
            : 1U;
        return vector_type(bytes * 8U, false, false);
    }
    case sv::ExpressionKind::unary: {
        const auto value = operand(0U);
        if (!value) {
            return std::nullopt;
        }
        if (sv::gives_one_bit(record)) {
            return vector_type(1U, false, value->four_state);
        }
        return value;
    }
    case sv::ExpressionKind::binary: {
        const auto left = operand(0U);
        const auto right = operand(1U);
        if (!left || !right) {
            return std::nullopt;
        }
        if (sv::gives_one_bit(record)) {
            return vector_type(1U, false,
                left->four_state || right->four_state);
        }
        if (real_kind(left->kind) || real_kind(right->kind)) {
            SystemVerilogTypeDescriptor result;
            result.kind = left->kind == Kind::shortreal
                    && right->kind == Kind::shortreal
                ? Kind::shortreal
                : Kind::real;
            result.bits = result.kind == Kind::shortreal ? 32U : 64U;
            return result;
        }
        if (!integral_kind(left->kind) || !integral_kind(right->kind)
            || !left->bits || !right->bits) {
            return std::nullopt;
        }
        if (sv::left_operand_decides(record)) {
            return vector_type(*left->bits, left->is_signed,
                left->four_state || right->four_state);
        }
        return vector_type(std::max(*left->bits, *right->bits),
            left->is_signed && right->is_signed,
            left->four_state || right->four_state);
    }
    case sv::ExpressionKind::assignment_pattern: {
        // A typed assignment pattern `T'{...}` has the type T (IEEE
        // 1800-2023 10.9); an untyped one takes its type from its context.
        if (!record.nominal_type_target) {
            return std::nullopt;
        }
        sv::TypeReference pattern_type;
        pattern_type.target.target = *record.nominal_type_target;
        pattern_type.named = true;
        return describe_systemverilog_type(unit, pattern_type, record.scope);
    }
    case sv::ExpressionKind::concatenation: {
        std::uint64_t bits { };
        bool four_state { };
        for (std::size_t index = 0U; index < record.operands.size(); ++index) {
            const auto part = operand(index);
            if (!part || !part->bits) {
                return std::nullopt;
            }
            bits += *part->bits;
            four_state = four_state || part->four_state;
        }
        return vector_type(bits, false, four_state);
    }
    case sv::ExpressionKind::call:
        // `type(x)` denotes the type of x; a type operand denotes itself.
        if (record.marker == support::ExpressionMarker::sv_type) {
            if (!record.type_operand.empty()) {
                return describe_systemverilog_type(
                    unit, record.type_operand.front(), record.scope);
            }
            return operand(0U);
        }
        if (record.text == "?:") {
            const auto left = operand(1U);
            const auto right = operand(2U);
            if (!left || !right) {
                return std::nullopt;
            }
            if (real_kind(left->kind) || real_kind(right->kind)) {
                return left;
            }
            if (left->bits && right->bits) {
                return vector_type(std::max(*left->bits, *right->bits),
                    left->is_signed && right->is_signed,
                    left->four_state || right->four_state);
            }
            return std::nullopt;
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

std::optional<sv::TypeReference> systemverilog_element_type(
    const sv::TypeReference& type)
{
    // A fixed-size dimension: the outermost is selected (IEEE 1800-2023
    // 7.4.6); the last one leaves the element the array was declared over.
    if (!type.unpacked_dimensions.empty()) {
        auto element = type;
        element.unpacked_dimensions.erase(element.unpacked_dimensions.begin());
        if (element.unpacked_dimensions.empty()) {
            if (element.container_element_types.size() == 1U
                && element.container_element_types.front().container_form) {
                return element.container_element_types.front();
            }
            if (element.container_form == sv::TypeForm::static_array) {
                element.container_form.reset();
            }
            element.container_element_types.clear();
        }
        return element;
    }
    // A dynamic array, queue or associative array selects its element
    // (7.5, 7.10, 7.8).
    if (type.container_form
        && (*type.container_form == sv::TypeForm::dynamic_array
            || *type.container_form == sv::TypeForm::queue
            || *type.container_form == sv::TypeForm::associative_array)) {
        if (type.container_element_types.size() != 1U) {
            return std::nullopt;
        }
        return type.container_element_types.front();
    }
    return std::nullopt;
}

std::vector<std::string_view> systemverilog_dotted_segments(
    const std::string_view text)
{
    // `a.b.c` split at each '.' outside an escaped identifier, which runs
    // from its backslash to the next white space (IEEE 1800-2023 5.6.1).
    std::vector<std::string_view> segments;
    std::size_t begin { };
    bool escaped { };
    for (std::size_t position { }; position < text.size(); ++position) {
        const char c = text[position];
        if (escaped) {
            escaped = c != ' ' && c != '\t' && c != '\n' && c != '\r';
            continue;
        }
        if (c == '\\') {
            escaped = true;
        } else if (c == '.') {
            segments.push_back(text.substr(begin, position - begin));
            begin = position + 1U;
        }
    }
    segments.push_back(text.substr(begin));
    return segments;
}

namespace {

    // Member `name` of a value of the structure or union type `current`
    // (IEEE 1800-2023 7.2, 7.3), typed in the unit `current` carries.
    [[nodiscard]] std::optional<sv::TypeReference> structure_member_type(
        const sv::Hir& hir, const sv::TypeReference& current,
        const std::string_view name)
    {
        if (!current.unpacked_dimensions.empty() || current.container_form) {
            return std::nullopt;
        }
        const auto* structure
            = sv::systemverilog_structure_definition(hir, current);
        if (structure == nullptr) {
            return std::nullopt;
        }
        const auto member = std::ranges::find(
            structure->members, name, &sv::PackedMember::name);
        if (member == structure->members.end()) {
            return std::nullopt;
        }
        const SystemVerilogMemberType typed { current, member->type };
        return *typed;
    }

    // `s.m1.m2`: a member of a structure or union data object (IEEE
    // 1800-2023 7.2, 7.3), its first segment the object as the name's scope
    // sees it (23.9). Nothing for any other dotted name: a hierarchical
    // reference or a member reached through a class handle (8.4), which
    // 6.23 excludes from a type operator.
    [[nodiscard]] std::optional<sv::TypeReference> dotted_member_type(
        const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
        const sv::Expression& record)
    {
        // A name written with `::` names no data object of this scope
        // (gate BE R5: its components, never its text).
        if (record.referenced_name
            && !record.referenced_name->components.empty()) {
            return std::nullopt;
        }
        const auto segments = systemverilog_dotted_segments(record.text);
        if (segments.size() < 2U
            || std::ranges::any_of(segments, [](const std::string_view part) {
                   return part.empty() || part.find('[') != std::string_view::npos;
               })) {
            return std::nullopt;
        }
        const auto id = resolver
                            .resolve_systemverilog(segments.front(),
                                record.scope,
                                [](const CompiledDeclarationView& candidate) {
                                    return candidate.systemverilog != nullptr
                                        && candidate.systemverilog->type
                                               .has_value();
                                })
                            .unique();
        const auto declaration = id ? unit.find_declaration(*id) : std::nullopt;
        if (!declaration || declaration->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& declared = *declaration->systemverilog->type;
        auto current = resolver
                           .effective_systemverilog_type(
                               declared, declaration->systemverilog->scope)
                           .value_or(declared);
        const auto& hir = unit.design().systemverilog_hir;
        for (std::size_t index = 1U; index < segments.size(); ++index) {
            auto next = structure_member_type(hir, current, segments[index]);
            if (!next) {
                return std::nullopt;
            }
            current = std::move(*next);
        }
        return current;
    }

    // The type of a foreach position's loop variable over an element of
    // type `element` (IEEE 1800-2023 12.7.3): an associative array's index
    // type (7.8), int for an array's or string's dimension.
    [[nodiscard]] sv::TypeReference foreach_position_type(
        const sv::TypeReference& element)
    {
        if (element.container_form == sv::TypeForm::associative_array
            && element.associative_index_metadata) {
            return sv::type_reference_from_associative_index_metadata(
                *element.associative_index_metadata);
        }
        sv::TypeReference result;
        sv::set_builtin_type(result, support::SystemVerilogBuiltinType::int_type);
        result.signed_value = true;
        result.value_form = sv::TypeForm::packed_integral;
        result.executable_width = 32U;
        sv::PackedRange native;
        native.left = 31;
        native.right = 0;
        native.descending = true;
        result.packed_range = native;
        return result;
    }

    // Whether `record` accesses a member of the running object or class:
    // it names no receiver, or `this` or `super` (lexical keywords, 5.6.2).
    [[nodiscard]] bool own_member(
        const SystemVerilogExpressionTypeContext& context,
        const sv::Expression& record)
    {
        const auto receiver = record.class_receiver ? record.class_receiver
            : record.operands.empty()
                || (record.kind != sv::ExpressionKind::class_property
                    && record.kind != sv::ExpressionKind::class_method_call)
            ? std::optional<ExpressionId> { }
            : std::optional { record.operands.front() };
        if (!receiver) {
            return record.class_owner.empty();
        }
        const auto* const object = context.expression(*receiver);
        return object != nullptr && object->kind == sv::ExpressionKind::name
            && support::systemverilog_running_object(object->text)
            && !(object->referenced_name && object->referenced_name->selected);
    }

    // The type of the class member `record` accesses as its receiver sees
    // it (context.class_member): the receiver is the selected class of a
    // static access (`C#(A)::p`, 8.25.1) or the handle it is selected
    // through (`h.p`, 8.9), else the object operand.
    [[nodiscard]] std::optional<sv::TypeReference> receiver_member(
        const SystemVerilogExpressionTypeContext& context,
        const sv::Expression& record)
    {
        if (!context.class_member || record.class_member_identity.empty()) {
            return std::nullopt;
        }
        std::optional<sv::TypeReference> receiver;
        if (!record.class_owner.empty()) {
            receiver = record.class_owner.front();
        } else if (record.class_receiver) {
            receiver = systemverilog_expression_type(
                context, *record.class_receiver);
        } else if ((record.kind == sv::ExpressionKind::class_property
                       || record.kind == sv::ExpressionKind::class_method_call)
            && !record.operands.empty()) {
            receiver = systemverilog_expression_type(
                context, record.operands.front());
        }
        // `get()`, `this.get()`, `super.get()` in a class body: the running
        // object's member (8.11, 8.15), which has no receiver type of its own.
        if (!receiver && own_member(context, record)) {
            receiver.emplace();
        }
        if (!receiver) {
            return std::nullopt;
        }
        return context.class_member(*receiver, record);
    }

    // The declared type of the class member `record` accesses (its member
    // identity: a property, or a method's return type) and the scope it
    // is declared in, with its class's canonical identity.
    struct DeclaredClassMember {
        std::string_view owner;
        const sv::TypeReference* type { };
        ScopeId scope;
    };
    [[nodiscard]] std::optional<DeclaredClassMember> declared_class_member(
        const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
        const sv::Expression& record)
    {
        const auto method = record.kind == sv::ExpressionKind::class_method_call
            || record.kind == sv::ExpressionKind::class_static_method_call;
        if (method) {
            const auto* found = resolver
                .resolve_systemverilog_class_method(
                    record.class_member_identity)
                .unique();
            if (found == nullptr) {
                return std::nullopt;
            }
            const auto declaration = unit.find_declaration(found->declaration);
            if (!declaration || declaration->systemverilog == nullptr
                || !declaration->systemverilog->callable) {
                return std::nullopt;
            }
            return DeclaredClassMember { found->owner_identity,
                &declaration->systemverilog->callable->return_type,
                declaration->systemverilog->scope };
        }
        const auto* found = resolver
            .resolve_systemverilog_class_property(record.class_member_identity,
                record.kind == sv::ExpressionKind::class_static_property)
            .unique();
        if (found == nullptr) {
            return std::nullopt;
        }
        const auto declaration = unit.find_declaration(found->declaration);
        if (!declaration || declaration->systemverilog == nullptr) {
            return std::nullopt;
        }
        return DeclaredClassMember { found->owner_identity, &found->type,
            declaration->systemverilog->scope };
    }

    [[nodiscard]] std::optional<sv::TypeReference> receiver_member_type(
        const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
        const sv::TypeReference& receiver, const sv::Expression& record)
    {
        if (sv::selected_from_class(receiver)) {
            // Its actuals are read in the unit of the class it is selected
            // from (IEEE 1800-2023 8.25.1).
            const auto denoted
                = resolver.effective_systemverilog_type(receiver, record.scope);
            if (!denoted || denoted->class_identity.empty()) {
                return std::nullopt;
            }
            const auto* const scope = denoted->class_scope_unit.unit();
            const auto& selected = scope != nullptr ? *scope : unit;
            return receiver_member_type(selected,
                CompiledDesignResolver { selected }, *denoted, record);
        }
        if (receiver.class_identity.empty()) {
            return std::nullopt;
        }
        const auto declared = declared_class_member(unit, resolver, record);
        if (!declared) {
            return std::nullopt;
        }
        return resolver.systemverilog_receiver_member_type(
            receiver, declared->owner, *declared->type, declared->scope);
    }

    // Whether `unit` binds parameters of `declaration` (a class-scope
    // unit, SpecializedHirUnit::with_class_scope_actuals, IEEE 1800-2023
    // 8.25).
    [[nodiscard]] bool binds_class_parameters(
        const SpecializedHirUnit& unit, const sv::ClassDeclaration& declaration)
    {
        const auto& actuals = unit.specialization().actual_identities;
        return std::ranges::any_of(declaration.parameters,
            [&](const sv::ClassParameter& parameter) {
                return actuals.find(parameter.declaration) != nullptr;
            });
    }

    // The innermost parameterized class whose body encloses `scope` (its
    // code is shared by every specialization, 8.25); none outside one.
    [[nodiscard]] const sv::ClassDeclaration* enclosing_parameterized_class(
        const CompiledDesign& design, ScopeId scope)
    {
        for (std::optional<ScopeId> current { scope };
             current && current->valid();) {
            if (const auto* enclosing
                = design.systemverilog_class_of_body_scope(*current);
                enclosing != nullptr && !enclosing->parameters.empty()) {
                return enclosing;
            }
            const auto* entry = design.find_scope(*current);
            current = entry != nullptr ? entry->parent : std::nullopt;
        }
        return nullptr;
    }

    // The declared type of the class member `record` accesses when the
    // class declaring it has no parameters (8.4); none otherwise, where
    // what it denotes is a specialization's (8.25).
    [[nodiscard]] std::optional<sv::TypeReference> unparameterized_class_member(
        const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
        const sv::Expression& record)
    {
        const auto declared = declared_class_member(unit, resolver, record);
        if (!declared) {
            return std::nullopt;
        }
        const auto* const owner
            = unit.design().systemverilog_class_with_declaration_identity(
                declared->owner);
        if (owner == nullptr || !owner->parameters.empty()) {
            return std::nullopt;
        }
        return resolver
            .effective_systemverilog_type(*declared->type, declared->scope)
            .value_or(*declared->type);
    }

    // The type of the class member `record` accesses in a unit that binds
    // its class's parameters (the class scope of one specialization): its
    // declared type as they bind it (8.25). None in any other unit, where
    // the member's declared type is kept.
    [[nodiscard]] std::optional<sv::TypeReference> class_scope_member(
        const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
        const sv::Expression& record)
    {
        const auto declared = declared_class_member(unit, resolver, record);
        if (!declared) {
            return std::nullopt;
        }
        const auto* const owner
            = unit.design().systemverilog_class_with_declaration_identity(
                declared->owner);
        if (owner == nullptr || !binds_class_parameters(unit, *owner)) {
            return std::nullopt;
        }
        return resolver
            .effective_systemverilog_type(*declared->type, declared->scope)
            .value_or(*declared->type);
    }

} // namespace

std::optional<sv::TypeReference> systemverilog_class_property_type(
    const CompiledDesignResolver& resolver, const sv::Expression& record)
{
    // A property access names its member identity; a container property
    // node, and an element select of one, carry it as their marker argument.
    const bool static_container
        = record.marker == support::ExpressionMarker::sv_static_container_property;
    const bool container = static_container
        || record.marker == support::ExpressionMarker::sv_container_property
        || record.marker == support::ExpressionMarker::sv_container_index;
    const auto& identity = !record.class_member_identity.empty()
        ? record.class_member_identity
        : container ? record.marker_argument
                    : record.class_member_identity;
    if (identity.empty()) {
        return std::nullopt;
    }
    const auto* property
        = resolver
              .resolve_systemverilog_class_property(identity,
                  static_container
                      || record.kind == sv::ExpressionKind::class_static_property)
              .unique();
    return property != nullptr
        ? std::optional<sv::TypeReference> { property->type }
        : std::nullopt;
}

bool systemverilog_element_select(const sv::Expression& record) noexcept
{
    return record.kind == sv::ExpressionKind::index
        && record.operands.size() == 2U && record.text == "index";
}

std::optional<sv::TypeReference> systemverilog_expression_type(
    const SystemVerilogExpressionTypeContext& context,
    const ExpressionId expression)
{
    const auto* record = context.expression(expression);
    if (record == nullptr) {
        return std::nullopt;
    }
    switch (record->kind) {
    case sv::ExpressionKind::name:
        // A data object denotes its declared type, as the context resolves
        // it (6.23).
        if (record->referenced_name && record->referenced_name->selected) {
            if (auto declared = context.declared_type(
                    *record->referenced_name->selected)) {
                return declared;
            }
        }
        if (context.dotted) {
            if (auto member = context.dotted(*record)) {
                return member;
            }
        }
        break;
    case sv::ExpressionKind::index:
        // An element select denotes the element type of its prefix.
        if (systemverilog_element_select(*record)) {
            const auto prefix = systemverilog_expression_type(
                context, record->operands.front());
            auto element
                = prefix ? systemverilog_element_type(*prefix) : std::nullopt;
            if (element && context.effective) {
                element = context.effective(*element, record->scope);
            }
            return element;
        }
        break;
    case sv::ExpressionKind::call:
        // A container property through a class handle (`h.m`, 8.4) or of the
        // class itself (`C::m`, 8.9) denotes the property's declared type,
        // in the receiver's specialization that its member identity names;
        // an element select of one (`h.m[i]`) its element type.
        if (record->marker == support::ExpressionMarker::sv_container_property
            || record->marker == support::ExpressionMarker::sv_static_container_property
            || record->marker == support::ExpressionMarker::sv_container_index) {
            auto property = context.class_property
                ? context.class_property(*record)
                : std::nullopt;
            if (property
                && record->marker
                    == support::ExpressionMarker::sv_container_index) {
                property = systemverilog_element_type(*property);
                if (property && context.effective) {
                    property = context.effective(*property, record->scope);
                }
            }
            if (property) {
                return property;
            }
            break;
        }
        if (record->marker == support::ExpressionMarker::sv_foreach_index
            && record->operands.size() == 1U) {
            auto element = systemverilog_expression_type(
                context, record->operands.front());
            if (element && context.effective) {
                element = context.effective(*element, record->scope);
            }
            return foreach_position_type(
                element.value_or(sv::TypeReference { }));
        }
        // A member of a structure value (`f().m`, `a[i].m`, IEEE 1800-2023
        // 7.2) denotes the member's type.
        if (record->marker == support::ExpressionMarker::sv_select
            && record->operands.size() == 1U && context.structure_member) {
            auto receiver = systemverilog_expression_type(
                context, record->operands.front());
            if (receiver && context.effective) {
                receiver = context.effective(*receiver, record->scope);
            }
            // The member is typed in the unit its structure carries.
            auto member = receiver
                ? context.structure_member(*receiver, record->marker_argument)
                : std::nullopt;
            if (member) {
                return member;
            }
            break;
        }
        // A function call denotes its function's return type (IEEE
        // 1800-2023 13.4.1).
        if (record->marker == support::ExpressionMarker::none
            && record->system_tf == support::SystemTf::none
            && record->referenced_name && record->referenced_name->selected
            && context.callable_return) {
            if (auto result = context.callable_return(
                    *record->referenced_name->selected)) {
                return result;
            }
        }
        break;
    case sv::ExpressionKind::class_property:
    case sv::ExpressionKind::class_static_property:
        // A property denotes its declared type (8.4, 8.9), as the
        // specialization its receiver's class type, or the selected class
        // (8.25.1), binds it (8.25).
        if (context.class_property) {
            if (auto property = context.class_property(*record)) {
                if (auto member = receiver_member(context, *record)) {
                    return member;
                }
                return property;
            }
        }
        break;
    case sv::ExpressionKind::class_method_call:
    case sv::ExpressionKind::class_static_method_call:
        // A method's result, as its receiver's specialization binds the
        // return type (8.25).
        if (auto member = receiver_member(context, *record)) {
            return member;
        }
        break;
    default:
        break;
    }
    return context.fallback ? context.fallback(expression) : std::nullopt;
}

namespace {

// The typing context of a specialized unit (`resolver` resolves in it).
SystemVerilogExpressionTypeContext unit_type_context(
    const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver)
{
    SystemVerilogExpressionTypeContext context;
    context.expression = [&unit](const ExpressionId id) -> const sv::Expression* {
        const auto view = unit.find_expression(id);
        return view ? view->systemverilog : nullptr;
    };
    context.declared_type = [&unit, &resolver](const DeclarationId id)
        -> std::optional<sv::TypeReference> {
        const auto declaration = unit.find_declaration(id);
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration->systemverilog->type
            || declaration->systemverilog->form
                == sv::DeclarationForm::typedef_declaration
            || declaration->systemverilog->form
                == sv::DeclarationForm::type_parameter) {
            return std::nullopt;
        }
        const auto& declared = *declaration->systemverilog->type;
        return resolver
            .effective_systemverilog_type(
                declared, declaration->systemverilog->scope)
            .value_or(declared);
    };
    context.dotted = [&unit, &resolver](const sv::Expression& record) {
        return dotted_member_type(unit, resolver, record);
    };
    context.effective = [&resolver](const sv::TypeReference& type, const ScopeId scope) {
        return resolver.effective_systemverilog_type(type, scope).value_or(type);
    };
    context.class_property = [&unit, &resolver](const sv::Expression& record) {
        if (auto scoped = class_scope_member(unit, resolver, record)) {
            return scoped;
        }
        if (auto member = unparameterized_class_member(unit, resolver, record)) {
            return member;
        }
        return systemverilog_class_property_type(resolver, record);
    };
    context.class_member = [&unit, &resolver](
                               const sv::TypeReference& receiver,
                               const sv::Expression& record) {
        if (auto member = receiver_member_type(unit, resolver, receiver, record)) {
            return member;
        }
        // A member of the class whose specialization this unit's class
        // scope binds (`this.t`, `get()` in its body, 8.25).
        if (auto member = class_scope_member(unit, resolver, record)) {
            return member;
        }
        // A member of a class without parameters has its declared type in
        // every unit (8.4: a property's type, a method's return type).
        return unparameterized_class_member(unit, resolver, record);
    };
    context.structure_member = [&unit](const sv::TypeReference& aggregate,
                                   const std::string_view member) {
        return structure_member_type(
            unit.design().systemverilog_hir, aggregate, member);
    };
    context.callable_return = [&unit, &resolver](const DeclarationId id)
        -> std::optional<sv::TypeReference> {
        const auto declaration = unit.find_declaration(id);
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration->systemverilog->callable
            || !declaration->systemverilog->callable->function) {
            return std::nullopt;
        }
        const auto& result = declaration->systemverilog->callable->return_type;
        if (result.builtin == support::SystemVerilogBuiltinType::void_type) {
            return std::nullopt;
        }
        return resolver
            .effective_systemverilog_type(
                result, declaration->systemverilog->scope)
            .value_or(result);
    };
    context.fallback = [&unit](const ExpressionId id)
        -> std::optional<sv::TypeReference> {
        const auto described = describe_systemverilog_expression_type(unit, id);
        return described ? systemverilog_type_reference(*described)
                         : std::nullopt;
    };
    return context;
}

} // namespace

std::optional<sv::TypeReference> systemverilog_expression_type_reference(
    const SpecializedHirUnit& unit, const ExpressionId expression)
{
    const CompiledDesignResolver resolver { unit };
    const auto context = unit_type_context(unit, resolver);
    return systemverilog_expression_type(context, expression);
}

std::optional<sv::TypeReference> systemverilog_dependent_type(
    const SpecializedHirUnit& unit, const ExpressionId expression)
{
    const auto view = unit.find_expression(expression);
    if (!view || view->systemverilog == nullptr
        || view->systemverilog->kind != sv::ExpressionKind::name
        || !view->systemverilog->referenced_name
        || !view->systemverilog->referenced_name->qualifier.type_parameter) {
        return std::nullopt;
    }
    return CompiledDesignResolver { unit }.systemverilog_dependent_type(
        *view->systemverilog->referenced_name, view->systemverilog->scope);
}

std::optional<sv::TypeReference> systemverilog_selected_class(
    const SpecializedHirUnit& unit, const sv::Expression& record)
{
    if (const auto* const owner = sv::class_owner_type(
            unit.design().systemverilog_hir, record)) {
        if (!sv::selected_from_class(*owner)) {
            return *owner;
        }
        auto denoted = CompiledDesignResolver { unit }
            .effective_systemverilog_type(*owner, record.scope);
        return denoted && !denoted->class_identity.empty() ? denoted : std::nullopt;
    }
    auto type = record.class_receiver
        ? systemverilog_expression_type_reference(unit, *record.class_receiver)
        : std::nullopt;
    return type && !type->class_identity.empty() ? type : std::nullopt;
}

namespace {

    // Why the local or protected member `member` of class `owner` is not
    // visible at `use_scope` (IEEE 1800-2023 8.18): a local member is
    // visible in its own class, a protected one also in the classes derived
    // from it, the class whose body encloses the use. None when visible.
    [[nodiscard]] std::optional<std::string> member_invisible(
        const CompiledDesign& design, const ScopeId use_scope,
        const sv::ClassVisibility visibility, const std::string& owner,
        const std::string_view what, const std::string_view member)
    {
        if (visibility == sv::ClassVisibility::public_access) {
            return std::nullopt;
        }
        const auto derives = [&](const sv::ClassDeclaration& derived) {
            std::set<std::string_view> seen;
            for (const auto* current = &derived;
                 current != nullptr
                 && seen.insert(current->canonical_identity).second;
                 current = current->base
                     ? design.systemverilog_class_with_declaration_identity(
                         current->base->declaration_identity)
                     : nullptr) {
                if (current->canonical_identity == owner) {
                    return true;
                }
            }
            return false;
        };
        for (std::optional<ScopeId> scope { use_scope };
             scope && scope->valid();) {
            if (const auto* enclosing
                = design.systemverilog_class_of_body_scope(*scope)) {
                if (enclosing->canonical_identity == owner
                    || (visibility == sv::ClassVisibility::protected_access
                        && derives(*enclosing))) {
                    return std::nullopt;
                }
            }
            const auto* entry = design.find_scope(*scope);
            scope = entry != nullptr ? entry->parent : std::nullopt;
        }
        return std::string { what } + " '" + std::string { member }
            + "' of class '" + owner + "' is "
            + (visibility == sv::ClassVisibility::local_access ? "local"
                                                              : "protected")
            + " (IEEE 1800-2023 8.18)";
    }

    // The type of `receiver`, the receiver of a dependent member at
    // `scope`, in `unit` (IEEE 1800-2023 8.25). None, with `why`, for a
    // member of a parameterized class's body, which each specialization's
    // class scope binds rather than a unit sharing the body among them, and
    // for a receiver with no type here.
    [[nodiscard]] std::optional<sv::TypeReference> dependent_receiver_type(
        const SpecializedHirUnit& unit, const CompiledDesignResolver& resolver,
        const ScopeId scope, const ExpressionId receiver, bool& self,
        std::string& why)
    {
        const auto* const owner
            = enclosing_parameterized_class(unit.design(), scope);
        if (owner != nullptr && !binds_class_parameters(unit, *owner)) {
            why = "it is in the body of class '" + owner->canonical_identity
                + "', which each specialization's class scope binds";
            return std::nullopt;
        }
        // `this` is the object of the specialization this unit binds
        // (8.11, 8.25); the keyword is lexical (5.6.2).
        const auto record = unit.find_expression(receiver);
        self = owner != nullptr && record && record->systemverilog != nullptr
            && record->systemverilog->kind == sv::ExpressionKind::name
            && record->systemverilog->text == "this"
            && !(record->systemverilog->referenced_name
                && record->systemverilog->referenced_name->selected);
        if (self) {
            sv::TypeReference type;
            type.value_form = sv::TypeForm::class_handle;
            type.class_identity = sv::class_declaration_identity(*owner);
            sv::set_type_target_identifier(type, owner->name);
            return type;
        }
        const auto context = unit_type_context(unit, resolver);
        auto type = systemverilog_expression_type(context, receiver);
        if (!type) {
            why = "its receiver has no type in this specialization";
        }
        return type;
    }

    // The method `member` the class of `receiver` declares or inherits, the
    // nearest first (IEEE 1800-2023 8.13), visible at `use_scope` (8.18).
    // Null, with `why`, otherwise; `declared` tells whether any class of
    // the chain declares it.
    [[nodiscard]] const sv::ClassMethod* receiver_method(
        const CompiledDesign& design, const CompiledDesignResolver& resolver,
        const sv::TypeReference& receiver, const bool self,
        const std::string& member, const ScopeId use_scope, bool& declared,
        std::string& why)
    {
        const sv::ClassMethod* method { };
        (void)resolver.systemverilog_receiver_class(receiver,
            [&](const sv::ClassDeclaration& current) {
                method = resolver
                             .resolve_systemverilog_class_method(
                                 support::member_identity(
                                     current.canonical_identity, member))
                             .unique();
                return method != nullptr;
            },
            self);
        declared = method != nullptr;
        if (method == nullptr) {
            why = "class '" + receiver.class_identity
                + "' has no property or method '" + member + "'";
            return nullptr;
        }
        if (auto hidden = member_invisible(design, use_scope,
                method->visibility, method->owner_identity, "method",
                member)) {
            why = std::move(*hidden);
            return nullptr;
        }
        return method;
    }

} // namespace

std::optional<sv::Expression> bind_systemverilog_dependent_select(
    const SpecializedHirUnit& unit, const sv::Expression& record,
    std::string* reason)
{
    std::string why;
    const auto fail = [&](std::string text) -> std::optional<sv::Expression> {
        if (reason != nullptr) {
            *reason = std::move(text);
        }
        return std::nullopt;
    };
    const auto& member = record.marker_argument;
    // A selection has its receiver alone; a method call the receiver,
    // then the arguments.
    if (record.operands.empty() || member.empty()
        || (record.operands.size() != 1U
            && record.marker
                != support::ExpressionMarker::sv_dependent_method)) {
        return fail("the selection has no receiver");
    }
    const CompiledDesignResolver resolver { unit };
    bool self { };
    const auto receiver = dependent_receiver_type(
        unit, resolver, record.scope, record.operands.front(), self, why);
    if (!receiver) {
        return fail(std::move(why));
    }
    auto bound = record;
    const bool method_call
        = record.marker == support::ExpressionMarker::sv_dependent_method;
    if (receiver->class_identity.empty() && method_call) {
        return fail("its receiver is not of a class type in this "
                    "specialization");
    }
    // The method of that name the receiver's class declares or inherits,
    // called as the frontend writes a call of a known method (sv_method,
    // sv_static_method; 8.10).
    const auto bind_method = [&]() -> std::optional<sv::Expression> {
        bool declared { };
        const auto* const method = receiver_method(unit.design(),
            resolver, *receiver, self, member, record.scope, declared, why);
        if (method == nullptr) {
            return fail(std::move(why));
        }
        bound.text.clear();
        bound.marker_argument = method->canonical_identity;
        bound.marker_member = method->name;
        bound.class_member_identity = method->canonical_identity;
        if (method->static_method) {
            // A static method called through a handle (8.10): the handle
            // is no argument, and its type selects the class (8.25).
            bound.kind = sv::ExpressionKind::class_static_method_call;
            bound.marker = support::ExpressionMarker::sv_static_method;
            bound.class_receiver = bound.operands.front();
            bound.operands.erase(bound.operands.begin());
            if (!bound.call_arguments.empty()) {
                bound.call_arguments.erase(bound.call_arguments.begin());
            }
            if (!bound.argument_names.empty()) {
                bound.argument_names.erase(bound.argument_names.begin());
            }
        } else {
            bound.kind = sv::ExpressionKind::class_method_call;
            bound.marker = support::ExpressionMarker::sv_method;
        }
        // The class of a class-typed result, else the method's owner
        // (bind_systemverilog_class_operation's rule).
        const auto callable = unit.find_declaration(method->declaration);
        const auto* const returned = callable && callable->systemverilog != nullptr
                && callable->systemverilog->callable
            ? &callable->systemverilog->callable->return_type
            : nullptr;
        bound.nominal_type = returned != nullptr ? returned->class_identity
                                                 : std::string { };
        bound.class_identity = !bound.nominal_type.empty()
            ? bound.nominal_type
            : method->owner_identity;
        return bound;
    };
    if (method_call) {
        return bind_method();
    }
    if (receiver->class_identity.empty()) {
        // A member of a structure, union or interface value (7.2, 25.9),
        // which its lowering selects by the receiver's type. A receiver of
        // any other type here (a type parameter this unit leaves unbound,
        // 8.25) is not one: the selection binds where it is bound.
        if (!receiver->virtual_interface
            && !structure_member_type(
                unit.design().systemverilog_hir, *receiver, member)) {
            const bool structure = receiver->unpacked_dimensions.empty()
                && !receiver->container_form
                && sv::systemverilog_structure_definition(
                       unit.design().systemverilog_hir, *receiver)
                    != nullptr;
            return fail(structure
                    ? "its receiver's structure or union type '"
                        + receiver->target.spelling + "' has no member '"
                        + member + "'"
                    : "its receiver is not of a structure, union, "
                      "interface or class type in this specialization");
        }
        // A member of a data object (`x.f`, `x.f.g`) is the name analysis
        // records for one of a known structure (23.7).
        const auto object = unit.find_expression(record.operands.front());
        if (!receiver->virtual_interface && object
            && object->systemverilog != nullptr
            && object->systemverilog->kind == sv::ExpressionKind::name
            && object->systemverilog->referenced_name
            && object->systemverilog->referenced_name->components.empty()) {
            const auto& source = *object->systemverilog;
            std::optional<sv::HierarchicalName> path;
            if (source.hierarchical
                && source.hierarchical->start
                    == sv::HierarchicalStart::data_object) {
                path = source.hierarchical;
            } else if (!source.hierarchical && !source.member_select
                && source.referenced_name->selected) {
                path.emplace();
                path->start = sv::HierarchicalStart::data_object;
                path->declaration = *source.referenced_name->selected;
                path->components.push_back({ *source.referenced_name, { } });
            }
            if (path) {
                sv::HierarchicalComponent selected;
                selected.name.spelling = member;
                selected.name.symbol = support::systemverilog_symbol(member);
                selected.name.source = record.source;
                path->components.push_back(std::move(selected));
                bound.kind = sv::ExpressionKind::name;
                bound.text = source.text + "." + member;
                bound.marker = support::ExpressionMarker::none;
                bound.marker_argument.clear();
                bound.operands.clear();
                bound.call_arguments.clear();
                bound.argument_names.clear();
                bound.referenced_name = source.referenced_name;
                bound.referenced_name->spelling = bound.text;
                bound.referenced_name->symbol
                    = support::systemverilog_symbol(bound.text);
                bound.referenced_name->selected.reset();
                bound.referenced_name->overloads.clear();
                bound.hierarchical = std::move(path);
                return bound;
            }
        }
        bound.marker = support::ExpressionMarker::sv_select;
        return bound;
    }
    // The property of that name the class declares or inherits, the
    // nearest first (8.13). The chain binds a base named by a type
    // parameter (`extends T`) to the class the receiver's actuals give T,
    // or this unit's own for `this` (8.25).
    const sv::ClassProperty* property { };
    (void)resolver.systemverilog_receiver_class(*receiver,
        [&](const sv::ClassDeclaration& current) {
            property = resolver
                           .resolve_systemverilog_class_property(
                               support::member_identity(
                                   current.canonical_identity, member))
                           .unique();
            return property != nullptr;
        },
        self);
    if (property == nullptr) {
        // A method the class inherits through a type-parameter base,
        // called without an argument list (`h.f`, 13.4.1).
        return bind_method();
    }
    if (auto hidden = member_invisible(unit.design(), record.scope,
            property->visibility, property->owner_identity, "property",
            member)) {
        return fail(std::move(*hidden));
    }
    // The access a known class's property is written as (the HIR the
    // frontend gives `h.p`, 8.4, 8.9): its member identity, the class of
    // its value in the receiver's specialization (8.25).
    const auto& identity = property->canonical_identity;
    const auto container = property->type.container_form.has_value()
        || !property->type.unpacked_dimensions.empty();
    bound.text.clear();
    bound.marker_argument = identity;
    bound.marker_member = property->name;
    if (property->static_storage) {
        bound.kind = container ? sv::ExpressionKind::call
                               : sv::ExpressionKind::class_static_property;
        bound.marker = container
            ? support::ExpressionMarker::sv_static_container_property
            : support::ExpressionMarker::sv_static_property;
        bound.class_receiver = bound.operands.front();
        bound.operands.clear();
    } else {
        bound.kind = container ? sv::ExpressionKind::call
                               : sv::ExpressionKind::class_property;
        bound.marker = container
            ? support::ExpressionMarker::sv_container_property
            : support::ExpressionMarker::sv_property;
    }
    bound.class_member_identity = container ? std::string { } : identity;
    auto typed = bound;
    typed.class_member_identity = identity;
    const auto value = receiver_member_type(unit, resolver, *receiver, typed)
                           .value_or(property->type);
    bound.nominal_type = value.class_identity;
    bound.class_identity = !value.class_identity.empty() || container
        ? value.class_identity
        : property->owner_identity;
    return bound;
}

std::optional<sv::Statement> bind_systemverilog_dependent_task(
    const SpecializedHirUnit& unit, const sv::Statement& record,
    std::string* reason)
{
    std::string why;
    const auto fail = [&](std::string text) -> std::optional<sv::Statement> {
        if (reason != nullptr) {
            *reason = std::move(text);
        }
        return std::nullopt;
    };
    const auto& member = record.task_marker_argument;
    if (record.task_arguments.empty() || !record.task_arguments.front().actual
        || member.empty()) {
        return fail("the call has no receiver");
    }
    const CompiledDesignResolver resolver { unit };
    bool self { };
    const auto receiver = dependent_receiver_type(unit, resolver,
        record.scope, *record.task_arguments.front().actual, self, why);
    if (!receiver) {
        return fail(std::move(why));
    }
    if (receiver->class_identity.empty()) {
        return fail("its receiver is not of a class type in this "
                    "specialization");
    }
    bool declared { };
    const auto* const method = receiver_method(unit.design(),
        resolver, *receiver, self, member, record.scope, declared, why);
    auto bound = record;
    if (method == nullptr) {
        // The built-in pre_randomize and post_randomize do nothing
        // (IEEE 1800-2023 18.6.2).
        if (!declared
            && (member == "pre_randomize" || member == "post_randomize")) {
            bound.kind = sv::StatementKind::null_statement;
            bound.task_marker = support::ExpressionMarker::none;
            bound.task_marker_argument.clear();
            bound.task_arguments.clear();
            return bound;
        }
        return fail(std::move(why));
    }
    bound.task_marker_argument = method->canonical_identity;
    if (method->static_method) {
        // A static method called through a handle runs without an object
        // (8.10); the handle names the class (8.25).
        bound.task_marker = support::ExpressionMarker::sv_static_task;
        bound.class_receiver = bound.task_arguments.front().actual;
        bound.task_arguments.erase(bound.task_arguments.begin());
    } else {
        bound.task_marker = support::ExpressionMarker::sv_task;
    }
    return bound;
}

std::size_t systemverilog_foreach_positions(
    const sv::Expression& condition) noexcept
{
    const auto operands = condition.operands.size();
    constexpr auto stride = 1U + support::kForeachPositionQueries;
    return operands > 1U && (operands - 1U) % stride == 0U
        ? (operands - 1U) / stride
        : 0U;
}

ExpressionId systemverilog_foreach_query(const sv::Expression& condition,
    const std::size_t position, const support::ForeachQuery query)
{
    const auto positions = systemverilog_foreach_positions(condition);
    return condition.operands.at(1U + positions
        + position * support::kForeachPositionQueries
        + static_cast<std::size_t>(query));
}

std::optional<SystemVerilogForeachPlan> systemverilog_foreach_plan(
    const SpecializedHirUnit& unit, const sv::Expression& condition)
{
    const CompiledDesignResolver resolver { unit };
    return systemverilog_foreach_plan(unit_type_context(unit, resolver),
        condition, [&](const DeclarationId id) {
            const auto declaration = unit.find_declaration(id);
            return declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->synthesized;
        });
}

std::optional<SystemVerilogForeachPlan> systemverilog_foreach_plan(
    const SystemVerilogExpressionTypeContext& context,
    const sv::Expression& condition,
    const std::function<bool(DeclarationId)>& synthesized)
{
    const auto positions = systemverilog_foreach_positions(condition);
    if (positions == 0U || condition.operands.empty()) {
        return std::nullopt;
    }
    const auto effective = [&](const sv::TypeReference& type,
                               const ScopeId scope) {
        return context.effective ? context.effective(type, scope) : type;
    };
    const auto scope_of = [&](const ExpressionId id) {
        const auto* record = context.expression(id);
        return record != nullptr ? record->scope : ScopeId { };
    };
    const auto typed = [&](const ExpressionId id)
        -> std::optional<sv::TypeReference> {
        auto type = systemverilog_expression_type(context, id);
        if (type) {
            type = effective(*type, scope_of(id));
        }
        return type;
    };
    const auto is_string = [](const sv::TypeReference& type) {
        return !type.container_form && type.unpacked_dimensions.empty()
            && (type.value_form == sv::TypeForm::string
                || type.builtin == support::SystemVerilogBuiltinType::string);
    };
    const auto collection = typed(condition.operands.front());
    if (!collection) {
        return std::nullopt;
    }
    // The collection's dimensions: each unpacked level, then the packed
    // ones of its element, or the one of an integral element without
    // declared ranges (an integer atom, an enumeration, a packed structure
    // or union; 6.11.1, 20.7); unknown through a type the shape of which is
    // not known here (an unpacked structure or union).
    const auto collection_scope = scope_of(condition.operands.front());
    bool fixed = true;
    std::optional<std::size_t> rank { 0U };
    if (is_string(*collection)) {
        rank = 1U;
        fixed = false;
    } else {
        auto level = *collection;
        for (std::size_t depth { }; depth < 64U; ++depth) {
            if (level.container_form
                && *level.container_form != sv::TypeForm::static_array) {
                fixed = false;
            }
            if (!level.container_form && level.unpacked_dimensions.empty()) {
                break;
            }
            auto element = systemverilog_element_type(level);
            if (!element) {
                break;
            }
            *rank += 1U;
            level = effective(*element, collection_scope);
        }
        const auto atom = support::systemverilog_integer_atom(level.builtin);
        if (is_string(level)) {
            // A string element is a dynamic array of bytes (12.7.3).
            *rank += 1U;
        } else if (!level.packed_dimensions.empty()) {
            *rank += level.packed_dimensions.size();
        } else if (level.value_form == sv::TypeForm::packed_structure
            || level.value_form == sv::TypeForm::packed_union
            || (level.value_form == sv::TypeForm::tagged_union
                && level.packed_range)) {
            // A packed structure or union is integral (6.11.1), and the
            // array query functions describe a dimension of an integral
            // type (20.7): it has one, as an enumeration and an integer
            // atom do (owner Q-m45-33). Vivado xsim 2025.2.1 counts 0
            // (VRFC 10-9240 for a loop variable over it).
            *rank += 1U;
        } else if (level.packed_range && !atom
            && level.builtin != support::SystemVerilogBuiltinType::none) {
            *rank += 1U;
        } else if (atom) {
            // An integer type with a predefined width n is treated as a
            // packed array with a single [n-1:0] dimension (7.4.1, 20.7).
            *rank += 1U;
        } else if (level.value_form == sv::TypeForm::tagged_union
            || (level.builtin == support::SystemVerilogBuiltinType::none
                && level.value_form != sv::TypeForm::class_handle
                && level.value_form != sv::TypeForm::string)) {
            rank.reset();
        }
    }
    // The frontend synthesizes the loop variable of an omitted position.
    const auto omitted = [&](const std::size_t position) {
        const auto* variable = context.expression(
            condition.operands.at(1U + position));
        return variable != nullptr && variable->referenced_name
            && variable->referenced_name->selected
            && synthesized(*variable->referenced_name->selected);
    };
    SystemVerilogForeachPlan plan;
    plan.rank = rank;
    plan.positions.resize(positions, SystemVerilogForeachForm::bounded);
    std::vector<std::optional<sv::TypeReference>> elements(positions);
    for (std::size_t position { }; position < positions; ++position) {
        elements[position] = typed(systemverilog_foreach_query(
            condition, position, support::ForeachQuery::element));
        if (!elements[position]) {
            continue;
        }
        if (elements[position]->container_form
            == sv::TypeForm::associative_array) {
            plan.positions[position] = SystemVerilogForeachForm::associative;
            fixed = false;
        } else if (is_string(*elements[position])) {
            plan.positions[position] = SystemVerilogForeachForm::string;
            fixed = false;
        }
    }
    // An omitted loop variable iterates no dimension (12.7.3); the element
    // of a later position is then not selected, so its bounds are the
    // collection's by dimension number (20.7), as are those of every
    // position of a collection whose dimensions all have fixed bounds.
    bool after_skipped = false;
    for (std::size_t position { }; position < positions; ++position) {
        auto& form = plan.positions[position];
        if (omitted(position)) {
            form = SystemVerilogForeachForm::skipped;
            after_skipped = true;
        } else if (form == SystemVerilogForeachForm::bounded
            && (fixed || after_skipped)) {
            form = SystemVerilogForeachForm::numbered;
        } else if (after_skipped) {
            plan.unselected_element = position;
        }
    }
    return plan;
}

} // namespace fsim::semantic
