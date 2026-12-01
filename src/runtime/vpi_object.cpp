// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/vpi_object.hpp"

#include "fsim/runtime/vpi_type_descriptor.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <limits>
#include <unordered_set>
#include <utility>

namespace fsim::runtime {

namespace {

// The ends of the scope prefixes of a full name, in order (IEEE 1800-2023
// 23.6, 37.10; gate BE H5): each '.' between components, each '[' opening a
// select (its brackets skipped whole), each "::" of a class scope. An
// escaped identifier runs to the white space ending it (5.6.1) and may hold
// any of these characters.
[[nodiscard]] std::vector<std::size_t> full_name_prefix_ends(
    const std::string_view name)
{
    std::vector<std::size_t> ends;
    std::size_t position { };
    while (position < name.size()) {
        if (name[position] == '\\') {
            while (position < name.size()
                && std::isspace(static_cast<unsigned char>(name[position]))
                    == 0) {
                ++position;
            }
            if (position < name.size()) {
                ++position;
            }
            continue;
        }
        const auto character = name[position];
        if (character == '.') {
            ends.push_back(position);
            ++position;
        } else if (character == '[') {
            ends.push_back(position);
            std::size_t depth { };
            for (; position < name.size(); ++position) {
                if (name[position] == '[') {
                    ++depth;
                } else if (name[position] == ']' && --depth == 0U) {
                    ++position;
                    break;
                }
            }
        } else if (character == ':' && position + 1U < name.size()
            && name[position + 1U] == ':') {
            ends.push_back(position);
            position += 2U;
        } else {
            ++position;
        }
    }
    return ends;
}

// A copy of the registered observers, taken under the registry lock so
// they can be notified after it is released.
template <typename Observer>
std::vector<Observer> snapshot_observers(
    const std::map<std::uint64_t, Observer>& registered)
{
    std::vector<Observer> result;
    result.reserve(registered.size());
    for (const auto& [id, observer] : registered) {
        (void)id;
        result.push_back(observer);
    }
    return result;
}


    constexpr std::uint64_t slot_mask = (1ULL << 24U) - 1U;
    constexpr std::uint64_t epoch_mask = (1ULL << 16U) - 1U;
    constexpr std::uint64_t iterator_bit = 1ULL << 63U;
    constexpr std::uint64_t coverage_bit = 1ULL << 62U;
    // Bit 62 is reserved for v3 coverage objects. Ordinary VPI object handles
    // therefore use only bits 40..61 for their registry identity.
    constexpr std::uint64_t registry_mask = (1ULL << 22U) - 1U;
    constexpr std::uint32_t maximum_registry_identity = (1U << 22U) - 1U;
    constexpr std::size_t maximum_name_size = 4096;
    constexpr std::size_t maximum_source_size = 1U << 20U;
    constexpr std::size_t maximum_iterator_objects = 1U << 20U;
    std::atomic<std::uint32_t> next_registry_identity { 1 };

    SystemVerilogVpiTypeInfo default_type(
        const SystemVerilogVpiObjectKind kind)
    {
        SystemVerilogVpiTypeInfo type;
        switch (kind) {
        case SystemVerilogVpiObjectKind::Port:
            type.category = SystemVerilogVpiValueCategory::Logic4;
            type.direction = SystemVerilogVpiDirection::Inout;
            type.width = 1;
            break;
        case SystemVerilogVpiObjectKind::Net:
            type.category = SystemVerilogVpiValueCategory::Logic4;
            type.net_kind = SystemVerilogVpiNetKind::Wire;
            type.width = 1;
            break;
        case SystemVerilogVpiObjectKind::Variable:
        case SystemVerilogVpiObjectKind::Memory:
        case SystemVerilogVpiObjectKind::Array:
        case SystemVerilogVpiObjectKind::ClassProperty:
            type.category = SystemVerilogVpiValueCategory::Logic4;
            type.width = 1;
            break;
        case SystemVerilogVpiObjectKind::Parameter:
        case SystemVerilogVpiObjectKind::Constant:
            type.category = SystemVerilogVpiValueCategory::Integer4;
            type.width = 32;
            type.is_signed = true;
            type.is_constant = true;
            break;
        case SystemVerilogVpiObjectKind::Concatenation:
        case SystemVerilogVpiObjectKind::Operation:
        case SystemVerilogVpiObjectKind::MinTypMax:
            type.category = SystemVerilogVpiValueCategory::Logic4;
            type.width = 1;
            break;
        case SystemVerilogVpiObjectKind::NamedEvent:
            type.category = SystemVerilogVpiValueCategory::Event;
            break;
        default:
            break;
        }
        return type;
    }
    constexpr bool structural_object(
        const SystemVerilogVpiObjectKind kind) noexcept
    {
        return kind >= SystemVerilogVpiObjectKind::ModuleArray;
    }
    constexpr bool scope_object(
        const SystemVerilogVpiObjectKind kind) noexcept
    {
        switch (kind) {
        case SystemVerilogVpiObjectKind::Root:
        case SystemVerilogVpiObjectKind::Module:
        case SystemVerilogVpiObjectKind::Interface:
        case SystemVerilogVpiObjectKind::Program:
        case SystemVerilogVpiObjectKind::Package:
        case SystemVerilogVpiObjectKind::GenerateScope:
        case SystemVerilogVpiObjectKind::Class:
        case SystemVerilogVpiObjectKind::Process:
        case SystemVerilogVpiObjectKind::Assertion:
        case SystemVerilogVpiObjectKind::ModuleArray:
        case SystemVerilogVpiObjectKind::InterfaceArray:
        case SystemVerilogVpiObjectKind::ProgramArray:
        case SystemVerilogVpiObjectKind::GenerateScopeArray:
        case SystemVerilogVpiObjectKind::Modport:
        case SystemVerilogVpiObjectKind::ClockingBlock:
        case SystemVerilogVpiObjectKind::Task:
        case SystemVerilogVpiObjectKind::Function:
        case SystemVerilogVpiObjectKind::Method:
        case SystemVerilogVpiObjectKind::Begin:
        case SystemVerilogVpiObjectKind::Fork:
        case SystemVerilogVpiObjectKind::For:
        case SystemVerilogVpiObjectKind::Foreach:
        case SystemVerilogVpiObjectKind::Covergroup:
            return true;
        default:
            return false;
        }
    }
    constexpr bool relationship_matches(
        const SystemVerilogVpiRelationshipKind relationship,
        const SystemVerilogVpiObjectKind kind) noexcept
    {
        using Kind = SystemVerilogVpiObjectKind;
        switch (relationship) {
        case SystemVerilogVpiRelationshipKind::Children:
            return true;
        case SystemVerilogVpiRelationshipKind::Parent:
            return false;
        case SystemVerilogVpiRelationshipKind::InternalScopes:
            return scope_object(kind);
        case SystemVerilogVpiRelationshipKind::Declarations:
            return !scope_object(kind);
        case SystemVerilogVpiRelationshipKind::Ports:
            return kind == Kind::Port || kind == Kind::PortBit
                || kind == Kind::ModportPort || kind == Kind::ClockingIo;
        case SystemVerilogVpiRelationshipKind::Nets:
            return kind == Kind::Net || kind == Kind::NetBit;
        case SystemVerilogVpiRelationshipKind::Variables:
            return kind == Kind::Variable || kind == Kind::VariableBit
                || kind == Kind::Memory || kind == Kind::MemoryWord
                || kind == Kind::Array || kind == Kind::ArrayWord
                || kind == Kind::ClassProperty || kind == Kind::NamedEvent;
        case SystemVerilogVpiRelationshipKind::Parameters:
            return kind == Kind::Parameter || kind == Kind::ParameterAssignment
                || kind == Kind::GenVar || kind == Kind::TypeParameter;
        case SystemVerilogVpiRelationshipKind::Processes:
            return kind == Kind::Process || kind == Kind::Initial
                || kind == Kind::Always;
        case SystemVerilogVpiRelationshipKind::Assertions:
            return kind == Kind::Assertion || kind == Kind::PropertyDeclaration
                || kind == Kind::SequenceDeclaration;
        case SystemVerilogVpiRelationshipKind::Drivers:
            return kind == Kind::Driver || kind == Kind::ContinuousAssignment
                || kind == Kind::Assignment || kind == Kind::Force
                || kind == Kind::Release;
        case SystemVerilogVpiRelationshipKind::Expressions:
            return kind == Kind::Constant || kind == Kind::Concatenation
                || kind == Kind::Operation || kind == Kind::MinTypMax
                || kind == Kind::Expression || kind == Kind::Range
                || kind == Kind::PartSelect || kind == Kind::IndexedPartSelect
                || kind == Kind::BitSelect || kind == Kind::Call;
        case SystemVerilogVpiRelationshipKind::Arguments:
            return kind == Kind::Argument;
        case SystemVerilogVpiRelationshipKind::Types:
            return kind == Kind::TypeSpecification
                || kind == Kind::EnumerationConstant
                || kind == Kind::StructureMember || kind == Kind::PackedArrayType
                || kind == Kind::UnpackedArrayType || kind == Kind::QueueType
                || kind == Kind::AssociativeArrayType
                || kind == Kind::DynamicArrayType || kind == Kind::StringType
                || kind == Kind::ClassType || kind == Kind::InterfaceType;
        case SystemVerilogVpiRelationshipKind::Coverage:
            return kind == Kind::Covergroup || kind == Kind::CoverPoint
                || kind == Kind::CoverageCross || kind == Kind::CoverageBin;
        }
        return false;
    }
    SystemVerilogVpiValueError value_error(
        const SystemVerilogVpiObjectError error)
    {
        switch (error) {
        case SystemVerilogVpiObjectError::InvalidSimulation:
            return SystemVerilogVpiValueError::InvalidSimulation;
        case SystemVerilogVpiObjectError::InvalidHandle:
            return SystemVerilogVpiValueError::InvalidHandle;
        case SystemVerilogVpiObjectError::CrossSimulation:
            return SystemVerilogVpiValueError::CrossSimulation;
        case SystemVerilogVpiObjectError::StaleHandle:
            return SystemVerilogVpiValueError::StaleHandle;
        case SystemVerilogVpiObjectError::ReleasedHandle:
            return SystemVerilogVpiValueError::ReleasedHandle;
        default:
            return SystemVerilogVpiValueError::InvalidHandle;
        }
    }

    SystemVerilogVpiValueReadResult value_failure(
        const SystemVerilogVpiValueError error)
    {
        SystemVerilogVpiValueReadResult result;
        result.error = error;
        return result;
    }

    bool writable_value(
        const SystemVerilogVpiObjectKind kind,
        const SystemVerilogVpiTypeInfo& type)
    {
        if (type.is_constant) {
            return false;
        }
        switch (kind) {
        // A port object stands for the net or variable its declaration
        // declares, which takes puts like any other (IEEE 1800-2023 38.34);
        // an input's connection updates it again when the actual changes
        // (23.3.3.2).
        case SystemVerilogVpiObjectKind::Port:
        case SystemVerilogVpiObjectKind::Net:
        case SystemVerilogVpiObjectKind::Variable:
        case SystemVerilogVpiObjectKind::Memory:
        case SystemVerilogVpiObjectKind::Array:
        case SystemVerilogVpiObjectKind::ClassProperty:
        case SystemVerilogVpiObjectKind::NamedEvent:
            return true;
        default:
            return false;
        }
    }


    void notify_value_observers(
        const std::vector<SystemVerilogVpiValueObserver>& observers,
        const fsim_vpi_handle_v1 handle,
        const SystemVerilogVpiStoredValue& value) noexcept
    {
        for (const auto& observer : observers) {
            try {
                observer(handle, value);
            } catch (...) {
            }
        }
    }

    SystemVerilogVpiValueError notify_value_state_observers(
        const std::vector<SystemVerilogVpiValueStateObserver>& observers,
        const SystemVerilogVpiValueStateUpdate& update) noexcept
    {
        for (const auto& observer : observers) {
            try {
                const auto error = observer(update);
                if (error != SystemVerilogVpiValueError::None) {
                    return error;
                }
            } catch (...) {
                return SystemVerilogVpiValueError::ResourceLimit;
            }
        }
        return SystemVerilogVpiValueError::None;
    }

    bool equivalent_type(
        const SystemVerilogVpiTypeInfo& lhs,
        const SystemVerilogVpiTypeInfo& rhs)
    {
        const bool descriptors_equal = (!lhs.descriptor && !rhs.descriptor)
            || (lhs.descriptor && rhs.descriptor
                && *lhs.descriptor == *rhs.descriptor);
        return lhs.language == rhs.language
            && lhs.category == rhs.category
            && lhs.net_kind == rhs.net_kind
            && lhs.direction == rhs.direction
            && lhs.lifetime == rhs.lifetime
            && lhs.width == rhs.width
            && lhs.is_signed == rhs.is_signed
            && lhs.is_constant == rhs.is_constant
            && lhs.string_literal == rhs.string_literal
            && lhs.driver_range == rhs.driver_range
            && descriptors_equal;
    }

    constexpr bool valid_language(
        const SystemVerilogVpiLanguage language) noexcept
    {
        switch (language) {
        case SystemVerilogVpiLanguage::Verilog1995:
        case SystemVerilogVpiLanguage::Verilog2001:
        case SystemVerilogVpiLanguage::Verilog2001NoConfig:
        case SystemVerilogVpiLanguage::Verilog2005:
        case SystemVerilogVpiLanguage::SystemVerilog2005:
        case SystemVerilogVpiLanguage::SystemVerilog2009:
        case SystemVerilogVpiLanguage::SystemVerilog2012:
        case SystemVerilogVpiLanguage::SystemVerilog2017:
            return true;
        }
        return false;
    }

    constexpr bool systemverilog_language(
        const SystemVerilogVpiLanguage language) noexcept
    {
        switch (language) {
        case SystemVerilogVpiLanguage::SystemVerilog2005:
        case SystemVerilogVpiLanguage::SystemVerilog2009:
        case SystemVerilogVpiLanguage::SystemVerilog2012:
        case SystemVerilogVpiLanguage::SystemVerilog2017:
            return true;
        default:
            return false;
        }
    }

    bool valid_type(
        const SystemVerilogVpiObjectKind kind,
        const std::optional<SystemVerilogVpiTypeInfo>& candidate)
    {
        if (!candidate) {
            return false;
        }
        const auto& type = *candidate;
        if (!valid_language(type.language)
            || static_cast<unsigned>(type.category)
                > static_cast<unsigned>(SystemVerilogVpiValueCategory::Event)
            || static_cast<unsigned>(type.net_kind)
                > static_cast<unsigned>(SystemVerilogVpiNetKind::TriOr)
            || static_cast<unsigned>(type.direction)
                > static_cast<unsigned>(SystemVerilogVpiDirection::Inout)
            || static_cast<unsigned>(type.lifetime)
                > static_cast<unsigned>(SystemVerilogVpiLifetime::Automatic)) {
            return false;
        }
        const bool has_provenance = type.semantic_unit_id.has_value()
            || type.source_id.has_value() || !type.semantic_unit.empty()
            || !type.source_path.empty() || !type.standard.empty()
            || !type.compatibility_profile.empty();
        if (has_provenance
            && (!type.semantic_unit_id || !type.source_id
                || type.semantic_unit.empty() || type.source_path.empty()
                || type.standard.empty()
                || type.compatibility_profile.empty()
                || type.semantic_unit.size() > maximum_name_size
                || type.source_path.size() > maximum_source_size
                || type.standard.size() > maximum_name_size
                || type.compatibility_profile.size() > maximum_name_size)) {
            return false;
        }
        const bool systemverilog_only = kind == SystemVerilogVpiObjectKind::Interface
            || kind == SystemVerilogVpiObjectKind::Program
            || kind == SystemVerilogVpiObjectKind::Package
            || kind == SystemVerilogVpiObjectKind::Class
            || kind == SystemVerilogVpiObjectKind::ClassProperty
            || kind == SystemVerilogVpiObjectKind::Assertion;
        if (systemverilog_only && !systemverilog_language(type.language)) {
            return false;
        }

        switch (type.category) {
        case SystemVerilogVpiValueCategory::None:
        case SystemVerilogVpiValueCategory::String:
        case SystemVerilogVpiValueCategory::Event:
            if (type.width != 0U) {
                return false;
            }
            break;
        case SystemVerilogVpiValueCategory::Real:
            if (type.width != 64U) {
                return false;
            }
            break;
        case SystemVerilogVpiValueCategory::ShortReal:
            if (type.width != 32U) {
                return false;
            }
            break;
        case SystemVerilogVpiValueCategory::Time:
            if (type.width != 64U) {
                return false;
            }
            break;
        default:
            if (type.width == 0U) {
                return false;
            }
            break;
        }
        if ((type.category == SystemVerilogVpiValueCategory::None
                || type.category == SystemVerilogVpiValueCategory::String
                || type.category == SystemVerilogVpiValueCategory::Event
                || type.category == SystemVerilogVpiValueCategory::Real
                || type.category == SystemVerilogVpiValueCategory::ShortReal)
            && type.is_signed) {
            return false;
        }

        const bool scope = scope_object(kind);
        if (scope && type.category != SystemVerilogVpiValueCategory::None) {
            return false;
        }
        if (kind == SystemVerilogVpiObjectKind::NamedEvent
            && (type.category != SystemVerilogVpiValueCategory::Event
                || type.descriptor)) {
            return false;
        }
        if (!scope && !structural_object(kind)
            && kind != SystemVerilogVpiObjectKind::NamedEvent
            && type.category == SystemVerilogVpiValueCategory::None
            && !type.descriptor) {
            return false;
        }

        if (kind == SystemVerilogVpiObjectKind::Net) {
            if (type.net_kind == SystemVerilogVpiNetKind::None
                || type.lifetime != SystemVerilogVpiLifetime::Static) {
                return false;
            }
        } else if (kind != SystemVerilogVpiObjectKind::Port
            // An unpacked array of nets is a net array (IEEE 1800-2023
            // 37.16, 37.17).
            && kind != SystemVerilogVpiObjectKind::Memory
            && type.net_kind != SystemVerilogVpiNetKind::None) {
            return false;
        }
        if (kind == SystemVerilogVpiObjectKind::Port) {
            if (type.direction == SystemVerilogVpiDirection::None
                || type.lifetime != SystemVerilogVpiLifetime::Static) {
                return false;
            }
        } else if (type.direction != SystemVerilogVpiDirection::None) {
            return false;
        }
        if (type.lifetime == SystemVerilogVpiLifetime::Automatic
            && kind != SystemVerilogVpiObjectKind::Variable
            && kind != SystemVerilogVpiObjectKind::ClassProperty) {
            return false;
        }
        if (type.is_constant
            != (kind == SystemVerilogVpiObjectKind::Parameter
                || kind == SystemVerilogVpiObjectKind::Driver
                || kind == SystemVerilogVpiObjectKind::Constant)) {
            return false;
        }
        if (type.driver_range) {
            const auto range_end
                = static_cast<std::uint64_t>(type.driver_range->offset)
                + type.driver_range->width;
            if (kind != SystemVerilogVpiObjectKind::Driver
                || type.driver_range->width == 0U
                || range_end > type.width
                || (type.driver_range->whole
                    && (type.driver_range->offset != 0U
                        || type.driver_range->width != type.width))) {
                return false;
            }
        }
        if (!type.descriptor) {
            return true;
        }

        const auto descriptor_result = validate_systemverilog_vpi_descriptor(*type.descriptor);
        if (!descriptor_result) {
            return false;
        }
        const auto descriptor_kind = type.descriptor->kind;
        const bool descriptor_requires_systemverilog = descriptor_kind == SystemVerilogVpiDescriptorKind::DynamicArray
            || descriptor_kind == SystemVerilogVpiDescriptorKind::Queue
            || descriptor_kind == SystemVerilogVpiDescriptorKind::AssociativeArray
            || descriptor_kind == SystemVerilogVpiDescriptorKind::Struct
            || descriptor_kind == SystemVerilogVpiDescriptorKind::Union
            || descriptor_kind == SystemVerilogVpiDescriptorKind::Enum
            || descriptor_kind == SystemVerilogVpiDescriptorKind::String
            || descriptor_kind == SystemVerilogVpiDescriptorKind::Class
            || descriptor_kind == SystemVerilogVpiDescriptorKind::ClassHandle;
        if (descriptor_requires_systemverilog
            && !systemverilog_language(type.language)) {
            return false;
        }

        if (descriptor_kind == SystemVerilogVpiDescriptorKind::String) {
            if (type.category != SystemVerilogVpiValueCategory::String
                || type.width != 0U || type.is_signed) {
                return false;
            }
        } else if (descriptor_kind
            == SystemVerilogVpiDescriptorKind::PackedArray) {
            const auto* element = &type.descriptor->children.front();
            while (element->kind
                == SystemVerilogVpiDescriptorKind::PackedArray) {
                element = &element->children.front();
            }
            const auto element_category = element->category;
            const bool category_matches
                = type.category == element_category
                || (type.category
                        == SystemVerilogVpiValueCategory::Integer2
                    && element_category
                        == SystemVerilogVpiValueCategory::Bit2)
                || (type.category
                        == SystemVerilogVpiValueCategory::Integer4
                    && element_category
                        == SystemVerilogVpiValueCategory::Logic4);
            if (descriptor_result.value.dynamic
                || descriptor_result.value.fixed_bits != type.width
                || !category_matches) {
                return false;
            }
        } else if (descriptor_kind == SystemVerilogVpiDescriptorKind::Enum
            || descriptor_kind == SystemVerilogVpiDescriptorKind::Scalar) {
            if (type.category != type.descriptor->category
                || type.width != type.descriptor->width
                || type.is_signed != type.descriptor->is_signed) {
                return false;
            }
        } else if (type.category != SystemVerilogVpiValueCategory::None
            || type.width != 0U || type.is_signed) {
            return false;
        }

        if (scope) {
            return kind == SystemVerilogVpiObjectKind::Class
                && descriptor_kind == SystemVerilogVpiDescriptorKind::Class;
        }
        // A memory is a fixed unpacked array, or a dynamic array, queue or
        // associative array whose words follow its size (IEEE 1800-2023
        // 37.17).
        if (kind == SystemVerilogVpiObjectKind::Memory) {
            return descriptor_kind
                == SystemVerilogVpiDescriptorKind::UnpackedArray
                || descriptor_kind
                == SystemVerilogVpiDescriptorKind::DynamicArray
                || descriptor_kind == SystemVerilogVpiDescriptorKind::Queue
                || descriptor_kind
                == SystemVerilogVpiDescriptorKind::AssociativeArray;
        }
        if (kind == SystemVerilogVpiObjectKind::Array) {
            return descriptor_kind == SystemVerilogVpiDescriptorKind::PackedArray
                || descriptor_kind
                == SystemVerilogVpiDescriptorKind::UnpackedArray
                || descriptor_kind
                == SystemVerilogVpiDescriptorKind::DynamicArray
                || descriptor_kind == SystemVerilogVpiDescriptorKind::Queue
                || descriptor_kind
                == SystemVerilogVpiDescriptorKind::AssociativeArray;
        }
        // A variable port may also be a string (IEEE 1800-2023 23.2.2.3).
        if (kind == SystemVerilogVpiObjectKind::Port
            && descriptor_kind == SystemVerilogVpiDescriptorKind::String) {
            return true;
        }
        if (kind == SystemVerilogVpiObjectKind::Net
            || kind == SystemVerilogVpiObjectKind::Port) {
            return descriptor_kind == SystemVerilogVpiDescriptorKind::Scalar
                || descriptor_kind == SystemVerilogVpiDescriptorKind::PackedArray
                || descriptor_kind == SystemVerilogVpiDescriptorKind::Enum;
        }
        return descriptor_kind != SystemVerilogVpiDescriptorKind::Class;
    }

} // namespace

SystemVerilogVpiObjectRegistry::SystemVerilogVpiObjectRegistry(
    const std::uint64_t simulation_identity) noexcept
    : simulation_identity_(simulation_identity)
{
    const auto identity = next_registry_identity.fetch_add(1, std::memory_order_relaxed);
    if (simulation_identity != 0U && identity <= maximum_registry_identity) {
        registry_identity_ = identity;
    }
}

std::uint64_t SystemVerilogVpiObjectRegistry::simulation_identity()
    const noexcept
{
    return simulation_identity_;
}

bool SystemVerilogVpiObjectRegistry::valid() const noexcept
{
    return simulation_identity_ != 0U && registry_identity_ != 0U;
}
SystemVerilogVpiObjectCapabilities
SystemVerilogVpiObjectRegistry::capabilities() noexcept
{
    return {
        2023U,
        static_cast<std::uint32_t>(
            SystemVerilogVpiObjectKind::TypeParameter) + 1U,
        static_cast<std::uint32_t>(
            SystemVerilogVpiRelationshipKind::Coverage) + 1U,
        static_cast<std::uint32_t>(
            SystemVerilogVpiPropertyKind::HasTypeDescriptor) + 1U,
        static_cast<std::uint32_t>(maximum_iterator_objects),
        true,
        true,
        true,
        true,
    };
}
bool SystemVerilogVpiObjectRegistry::supports(
    const SystemVerilogVpiObjectKind kind) noexcept
{
    return static_cast<std::uint32_t>(kind)
        <= static_cast<std::uint32_t>(
            SystemVerilogVpiObjectKind::TypeParameter);
}
bool SystemVerilogVpiObjectRegistry::supports(
    const SystemVerilogVpiRelationshipKind relationship) noexcept
{
    return static_cast<std::uint32_t>(relationship)
        <= static_cast<std::uint32_t>(
            SystemVerilogVpiRelationshipKind::Coverage);
}
bool SystemVerilogVpiObjectRegistry::supports(
    const SystemVerilogVpiPropertyKind property) noexcept
{
    return static_cast<std::uint32_t>(property)
        <= static_cast<std::uint32_t>(
            SystemVerilogVpiPropertyKind::HasTypeDescriptor);
}
fsim_vpi_handle_v1 SystemVerilogVpiObjectRegistry::encode_object(
    const std::uint32_t slot, const std::uint16_t epoch) const noexcept
{
    return (static_cast<std::uint64_t>(registry_identity_) << 40U)
        | (static_cast<std::uint64_t>(epoch) << 24U)
        | (static_cast<std::uint64_t>(slot) + 1U);
}

fsim_vpi_handle_v1 SystemVerilogVpiObjectRegistry::encode_iterator(
    const std::uint32_t slot, const std::uint16_t epoch) const noexcept
{
    return iterator_bit | encode_object(slot, epoch);
}

SystemVerilogVpiObjectError SystemVerilogVpiObjectRegistry::resolve_object(
    const fsim_vpi_handle_v1 handle, std::uint32_t& slot) const noexcept
{
    if (handle == 0U || (handle & iterator_bit) != 0U
        || (handle & coverage_bit) != 0U
        || (handle & slot_mask) == 0U) {
        return SystemVerilogVpiObjectError::InvalidHandle;
    }
    if (static_cast<std::uint32_t>((handle >> 40U) & registry_mask)
        != registry_identity_) {
        return SystemVerilogVpiObjectError::CrossSimulation;
    }
    const auto decoded_slot = static_cast<std::uint32_t>((handle & slot_mask) - 1U);
    if (decoded_slot >= records_.size()) {
        return SystemVerilogVpiObjectError::InvalidHandle;
    }
    const auto& record = records_[decoded_slot];
    const auto epoch = static_cast<std::uint16_t>((handle >> 24U) & epoch_mask);
    if (epoch != record.epoch) {
        return SystemVerilogVpiObjectError::StaleHandle;
    }
    if (!record.live) {
        return SystemVerilogVpiObjectError::ReleasedHandle;
    }
    slot = decoded_slot;
    return SystemVerilogVpiObjectError::None;
}

SystemVerilogVpiIteratorError SystemVerilogVpiObjectRegistry::resolve_iterator(
    const fsim_vpi_handle_v1 handle, std::uint32_t& slot) const noexcept
{
    if (handle == 0U || (handle & iterator_bit) == 0U
        || (handle & coverage_bit) != 0U
        || (handle & slot_mask) == 0U) {
        return SystemVerilogVpiIteratorError::InvalidHandle;
    }
    if (static_cast<std::uint32_t>((handle >> 40U) & registry_mask)
        != registry_identity_) {
        return SystemVerilogVpiIteratorError::CrossSimulation;
    }
    const auto decoded_slot = static_cast<std::uint32_t>((handle & slot_mask) - 1U);
    if (decoded_slot >= iterators_.size()) {
        return SystemVerilogVpiIteratorError::InvalidHandle;
    }
    const auto& record = iterators_[decoded_slot];
    const auto epoch = static_cast<std::uint16_t>((handle >> 24U) & epoch_mask);
    if (epoch != record.epoch) {
        return SystemVerilogVpiIteratorError::StaleHandle;
    }
    if (!record.live) {
        return SystemVerilogVpiIteratorError::ReleasedHandle;
    }
    slot = decoded_slot;
    return SystemVerilogVpiIteratorError::None;
}

bool SystemVerilogVpiObjectRegistry::normalize_name(
    const std::string_view input,
    std::string& normalized,
    std::string& hierarchy_segment)
{
    if (input.empty() || input.size() > maximum_name_size
        || input.find('\0') != std::string_view::npos) {
        return false;
    }
    if (input.front() != '\\') {
        // A string literal index (an associative array word, IEEE 1800-2023
        // 37.17 detail 28) may hold '.' and white space; the rest of a name
        // may not.
        std::size_t depth { };
        bool quoted { };
        for (std::size_t index = 0; index < input.size(); ++index) {
            const auto character = input[index];
            if (quoted) {
                if (character == '\\') {
                    ++index;
                } else if (character == '"') {
                    quoted = false;
                }
            } else if (character == '"' && depth != 0U) {
                quoted = true;
            } else if (character == '[') {
                ++depth;
            } else if (character == ']' && depth != 0U) {
                --depth;
            } else if (character == '.'
                || std::isspace(static_cast<unsigned char>(character)) != 0) {
                return false;
            }
        }
        if (quoted) {
            return false;
        }
        normalized.assign(input);
        hierarchy_segment = normalized;
        return true;
    }

    auto end = input.size();
    while (end > 1U
        && std::isspace(static_cast<unsigned char>(input[end - 1U])) != 0) {
        --end;
    }
    if (end == 1U
        || std::ranges::any_of(input.substr(1U, end - 1U),
            [](const char character) {
                return std::isspace(
                           static_cast<unsigned char>(character))
                    != 0;
            })) {
        return false;
    }
    normalized.assign(input.substr(0U, end));
    hierarchy_segment = normalized;
    hierarchy_segment.push_back(' ');
    return true;
}

std::string SystemVerilogVpiObjectRegistry::sibling_key(
    const fsim_vpi_handle_v1 parent, const std::string_view name)
{
    auto key = std::to_string(parent);
    key.push_back('\0');
    key.append(name);
    return key;
}

SystemVerilogVpiObjectResult SystemVerilogVpiObjectRegistry::create(
    const SystemVerilogVpiObjectKind kind,
    const fsim_vpi_handle_v1 parent,
    const std::string_view name)
{
    return create(SystemVerilogVpiObjectDescriptor {
        kind,
        parent,
        std::string { name },
        std::nullopt,
        default_type(kind),
        std::nullopt,
        { },
    });
}

SystemVerilogVpiObjectResult SystemVerilogVpiObjectRegistry::create(
    const SystemVerilogVpiObjectDescriptor& descriptor)
{
    return create(SystemVerilogVpiObjectDescriptor { descriptor });
}

std::uint64_t SystemVerilogVpiObjectRegistry::reserve_ordinals(
    const std::uint64_t count)
{
    std::scoped_lock lock { mutex_ };
    const auto first = next_ordinal_;
    next_ordinal_ += count;
    return first;
}

void SystemVerilogVpiObjectRegistry::reserve(const std::size_t objects)
{
    std::scoped_lock lock { mutex_ };
    records_.reserve(records_.size() + objects);
    siblings_.reserve(siblings_.size() + objects);
    full_names_.reserve(full_names_.size() + objects);
}

SystemVerilogVpiObjectResult SystemVerilogVpiObjectRegistry::create(
    SystemVerilogVpiObjectDescriptor&& descriptor)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return { { }, SystemVerilogVpiObjectError::InvalidSimulation };
    }
    if (!supports(descriptor.kind)) {
        return { { }, SystemVerilogVpiObjectError::InvalidKind };
    }

    std::string normalized_name;
    std::string hierarchy_segment;
    const bool anonymous = descriptor.anonymous;
    if (anonymous) {
        if (!descriptor.name.empty()
            || (descriptor.kind != SystemVerilogVpiObjectKind::Begin
                && descriptor.kind != SystemVerilogVpiObjectKind::Fork
                && descriptor.kind != SystemVerilogVpiObjectKind::For
                && descriptor.kind != SystemVerilogVpiObjectKind::Foreach)) {
            return { { }, SystemVerilogVpiObjectError::InvalidName };
        }
    } else if (!normalize_name(
                   descriptor.name, normalized_name, hierarchy_segment)) {
        return { { }, SystemVerilogVpiObjectError::InvalidName };
    }
    if (descriptor.source
        && (descriptor.source->file.empty()
            || descriptor.source->file.size() > maximum_source_size
            || descriptor.source->file.find('\0') != std::string::npos
            || descriptor.source->line == 0U
            || descriptor.source->column == 0U)) {
        return { { }, SystemVerilogVpiObjectError::InvalidSource };
    }
    if (!valid_type(descriptor.kind, descriptor.type)) {
        return { { }, SystemVerilogVpiObjectError::InvalidType };
    }
    auto owned_type = std::move(descriptor.type);
    if (owned_type && owned_type->descriptor) {
        owned_type->descriptor = std::make_shared<const SystemVerilogVpiTypeDescriptor>(
            *owned_type->descriptor);
    }

    std::uint32_t parent_slot { };
    const bool top_level
        = descriptor.kind == SystemVerilogVpiObjectKind::Root
        || ((descriptor.kind == SystemVerilogVpiObjectKind::Package
                || descriptor.kind == SystemVerilogVpiObjectKind::Class)
            && descriptor.parent == 0U);
    if (top_level) {
        if (descriptor.kind == SystemVerilogVpiObjectKind::Root
            && descriptor.parent != 0U) {
            return { { }, SystemVerilogVpiObjectError::InvalidParent };
        }
    } else {
        const auto parent_error = resolve_object(descriptor.parent, parent_slot);
        if (parent_error != SystemVerilogVpiObjectError::None) {
            return { { }, SystemVerilogVpiObjectError::InvalidParent };
        }
    }

    // Packages are a namespace apart from the design's instances: a
    // package's full name is `name::`, which prefixes its members' names
    // (IEEE 1800-2023 3.13, 37.10).
    const bool package_scope = top_level
        && descriptor.kind == SystemVerilogVpiObjectKind::Package;
    const auto& prefix = descriptor.name_prefix;
    if (!prefix.empty()
        && (top_level || prefix.size() > maximum_name_size
            || prefix.front() == '.' || prefix.back() == '.'
            || prefix.find("..") != std::string::npos
            || prefix.find('\0') != std::string::npos)) {
        return { { }, SystemVerilogVpiObjectError::InvalidName };
    }
    if (anonymous && (top_level || !prefix.empty())) {
        return { { }, SystemVerilogVpiObjectError::InvalidParent };
    }
    std::string key;
    if (!anonymous) {
        key = sibling_key(descriptor.parent,
            package_scope ? normalized_name + "::"
                : prefix.empty() ? normalized_name
                                 : prefix + "." + normalized_name);
        if (siblings_.contains(key)) {
            return { { }, SystemVerilogVpiObjectError::DuplicateName };
        }
    }
    // An unnamed scope and what it holds have no full name (9.3.5, 6.21).
    const bool nameless = anonymous
        || (!top_level && records_[parent_slot].full_name.empty());
    std::string full_name;
    if (nameless) {
    } else if (top_level) {
        full_name = hierarchy_segment;
        if (package_scope) {
            full_name.append("::");
        }
    } else {
        full_name = records_[parent_slot].full_name;
        const bool indexed_child
            = (records_[parent_slot].kind
                      == SystemVerilogVpiObjectKind::Memory
                  || records_[parent_slot].kind
                      == SystemVerilogVpiObjectKind::Array)
            && normalized_name.starts_with('[')
            && normalized_name.ends_with(']');
        // A member of a class defn is named through the class with `::`
        // (IEEE 1800-2023 37.10, 37.33 detail 25: `top.Packet::Id`).
        const bool class_member = records_[parent_slot].kind
            == SystemVerilogVpiObjectKind::Class;
        if (class_member && !full_name.ends_with("::")) {
            full_name.append("::");
        } else if (!indexed_child && !full_name.ends_with("::")) {
            full_name.push_back('.');
        }
        if (!prefix.empty()) {
            full_name.append(prefix);
            full_name.push_back('.');
        }
        full_name.append(hierarchy_segment);
    }
    if (!nameless && full_names_.contains(full_name)) {
        return { { }, SystemVerilogVpiObjectError::DuplicateName };
    }

    std::uint32_t slot { };
    bool reused { };
    while (!free_slots_.empty()) {
        slot = free_slots_.back();
        free_slots_.pop_back();
        if (records_[slot].epoch != std::numeric_limits<std::uint16_t>::max()) {
            reused = true;
            break;
        }
    }
    const auto ordinal = descriptor.ordinal && *descriptor.ordinal < next_ordinal_
        ? *descriptor.ordinal
        : next_ordinal_++;
    // A newline is in no identifier (5.6.1), so no full name is a key.
    std::string state_key;
    if (nameless) {
        const auto& parent = records_[parent_slot];
        state_key = (parent.full_name.empty() ? parent.state_key
                                              : parent.full_name)
            + "\n#" + std::to_string(ordinal);
        if (state_keys_.contains(state_key)) {
            return { { }, SystemVerilogVpiObjectError::DuplicateName };
        }
    }
    if (reused) {
        auto& record = records_[slot];
        ++record.epoch;
        record.live = true;
        record.live_children = 0;
        record.pending_children = 0;
        record.on_demand_children = false;
        record.children.clear();
        record.ordinal = ordinal;
        record.parent = descriptor.parent;
        record.kind = descriptor.kind;
        record.name = std::move(normalized_name);
        record.full_name = std::move(full_name);
        record.source = std::move(descriptor.source);
        record.type = std::move(owned_type);
        record.forced_value.reset();
        record.value.reset();
        record.initial_value.reset();
        record.live_value = false;
        record.name_prefix = std::move(descriptor.name_prefix);
        record.anonymous = anonymous;
        record.state_key = std::move(state_key);
        record.compilation_unit = descriptor.compilation_unit;
        record.synthesized = descriptor.synthesized;
        record.driver_index = descriptor.driver_index;
    } else {
        if (records_.size() >= slot_mask) {
            return { { }, SystemVerilogVpiObjectError::ResourceLimit };
        }
        slot = static_cast<std::uint32_t>(records_.size());
        records_.push_back(Record {
            0,
            true,
            0,
            0,
            ordinal,
            descriptor.parent,
            descriptor.kind,
            std::move(normalized_name),
            std::move(full_name),
            std::move(descriptor.source),
            std::move(owned_type),
            std::nullopt,
            std::nullopt,
            std::nullopt,
            false,
            { },
            std::move(descriptor.name_prefix),
            anonymous,
            std::move(state_key),
            false,
            descriptor.compilation_unit,
            descriptor.synthesized,
            descriptor.driver_index,
        });
    }

    const auto handle = encode_object(slot, records_[slot].epoch);
    if (!anonymous) {
        siblings_.emplace(std::move(key), handle);
    }
    if (nameless) {
        state_keys_.emplace(records_[slot].state_key, handle);
    } else {
        full_names_.emplace(records_[slot].full_name, handle);
    }
    if (!top_level) {
        auto& parent = records_[parent_slot];
        ++parent.live_children;
        // Children stay in ordinal order; only a reserved place is earlier
        // than the last.
        if (parent.children.empty()
            || records_[parent.children.back()].ordinal < ordinal) {
            parent.children.push_back(slot);
        } else {
            parent.children.insert(
                std::ranges::upper_bound(parent.children, ordinal, { },
                    [this](const std::uint32_t child) {
                        return records_[child].ordinal;
                    }),
                slot);
        }
    }
    return { handle, { } };
}

SystemVerilogVpiObjectLookupResult
SystemVerilogVpiObjectRegistry::lookup_locked(
    const fsim_vpi_handle_v1 handle) const
{
    if (!valid()) {
        return { { }, SystemVerilogVpiObjectError::InvalidSimulation };
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return { { }, error };
    }
    const auto& record = records_[slot];
    auto type = record.type;
    if (type && type->semantic_unit.empty()) {
        auto parent = record.parent;
        while (parent != 0U) {
            std::uint32_t parent_slot { };
            if (resolve_object(parent, parent_slot)
                != SystemVerilogVpiObjectError::None) {
                break;
            }
            const auto& ancestor = records_[parent_slot];
            if (ancestor.type && !ancestor.type->semantic_unit.empty()) {
                type->language = ancestor.type->language;
                type->semantic_unit_id = ancestor.type->semantic_unit_id;
                type->source_id = ancestor.type->source_id;
                type->semantic_unit = ancestor.type->semantic_unit;
                type->source_path = ancestor.type->source_path;
                type->source_line = ancestor.type->source_line;
                type->source_column = ancestor.type->source_column;
                type->standard = ancestor.type->standard;
                type->compatibility_profile
                    = ancestor.type->compatibility_profile;
                break;
            }
            parent = ancestor.parent;
        }
    }
    return { SystemVerilogVpiObjectInfo {
                 handle,
                 record.parent,
                 record.kind,
                 record.live_children + record.pending_children,
                 record.ordinal,
                 record.name,
                 record.full_name,
                 record.source,
                 std::move(type),
                 record.compilation_unit,
                 record.synthesized,
                 record.driver_index,
             },
        { } };
}

SystemVerilogVpiObjectLookupResult SystemVerilogVpiObjectRegistry::lookup(
    const fsim_vpi_handle_v1 handle) const
{
    std::scoped_lock lock { mutex_ };
    return lookup_locked(handle);
}

bool SystemVerilogVpiObjectRegistry::contains(
    const std::string& full_name) const
{
    std::scoped_lock lock { mutex_ };
    return valid() && full_names_.contains(full_name);
}

std::optional<SystemVerilogVpiObjectKind>
SystemVerilogVpiObjectRegistry::kind_of(const fsim_vpi_handle_v1 handle) const
{
    std::scoped_lock lock { mutex_ };
    std::uint32_t slot { };
    if (!valid()
        || resolve_object(handle, slot) != SystemVerilogVpiObjectError::None) {
        return std::nullopt;
    }
    return records_[slot].kind;
}

std::string SystemVerilogVpiObjectRegistry::state_key(
    const fsim_vpi_handle_v1 handle) const
{
    std::scoped_lock lock { mutex_ };
    std::uint32_t slot { };
    if (!valid()
        || resolve_object(handle, slot) != SystemVerilogVpiObjectError::None) {
        return { };
    }
    const auto& record = records_[slot];
    return record.full_name.empty() ? record.state_key : record.full_name;
}

SystemVerilogVpiObjectLookupResult SystemVerilogVpiObjectRegistry::find(
    const std::string_view full_name) const
{
    std::size_t prefix { };
    if (const auto owner = deferred_owner(full_name, &prefix); owner != 0U
        && !materialize_named(owner, full_name.substr(prefix))) {
        materialize(owner);
    }
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return { { }, SystemVerilogVpiObjectError::InvalidSimulation };
    }
    const auto found = full_names_.find(std::string { full_name });
    if (found == full_names_.end()) {
        return { { }, SystemVerilogVpiObjectError::NotFound };
    }
    return lookup_locked(found->second);
}

SystemVerilogVpiObjectLookupResult
SystemVerilogVpiObjectRegistry::find_child(
    const fsim_vpi_handle_v1 parent, const std::string_view name) const
{
    std::string normalized;
    std::string segment;
    if (!normalize_name(name, normalized, segment)) {
        std::scoped_lock lock { mutex_ };
        if (!valid()) {
            return { { }, SystemVerilogVpiObjectError::InvalidSimulation };
        }
        std::uint32_t parent_slot { };
        if (resolve_object(parent, parent_slot)
            != SystemVerilogVpiObjectError::None) {
            return { { }, SystemVerilogVpiObjectError::InvalidParent };
        }
        return { { }, SystemVerilogVpiObjectError::InvalidName };
    }
    const auto key = sibling_key(parent, normalized);
    for (bool materialized = false;; materialized = true) {
        {
            std::scoped_lock lock { mutex_ };
            if (!valid()) {
                return { { }, SystemVerilogVpiObjectError::InvalidSimulation };
            }
            std::uint32_t parent_slot { };
            if (resolve_object(parent, parent_slot)
                != SystemVerilogVpiObjectError::None) {
                return { { }, SystemVerilogVpiObjectError::InvalidParent };
            }
            if (const auto found = siblings_.find(key);
                found != siblings_.end()) {
                return lookup_locked(found->second);
            }
            if (materialized
                || records_[parent_slot].pending_children == 0U) {
                return { { }, SystemVerilogVpiObjectError::NotFound };
            }
        }
        if (!materialize_named(parent, normalized)) {
            materialize(parent);
        }
    }
}

SystemVerilogVpiTypeLookupResult
SystemVerilogVpiObjectRegistry::type_info(
    const fsim_vpi_handle_v1 handle) const
{
    std::scoped_lock lock { mutex_ };
    const auto object = lookup_locked(handle);
    if (!object) {
        return { { }, object.error };
    }
    if (!object.value->type) {
        return { { }, SystemVerilogVpiObjectError::InvalidType };
    }
    return { object.value->type, { } };
}

SystemVerilogVpiPropertyResult SystemVerilogVpiObjectRegistry::property(
    const fsim_vpi_handle_v1 handle,
    const SystemVerilogVpiPropertyKind property_kind) const
{
    std::scoped_lock lock { mutex_ };
    const auto object = lookup_locked(handle);
    if (!object) {
        SystemVerilogVpiPropertyResult result;
        result.error = object.error;
        return result;
    }
    if (!supports(property_kind)) {
        SystemVerilogVpiPropertyResult result;
        result.error = SystemVerilogVpiObjectError::InvalidProperty;
        return result;
    }
    const auto unsigned_result = [](const std::uint64_t value) {
        SystemVerilogVpiPropertyResult result;
        result.kind = SystemVerilogVpiPropertyValueKind::UnsignedInteger;
        result.unsigned_integer = value;
        return result;
    };
    const auto string_result = [](const std::string& value) {
        SystemVerilogVpiPropertyResult result;
        result.kind = SystemVerilogVpiPropertyValueKind::String;
        result.string = value;
        return result;
    };
    const auto boolean_result = [](const bool value) {
        SystemVerilogVpiPropertyResult result;
        result.kind = SystemVerilogVpiPropertyValueKind::Boolean;
        result.boolean = value;
        return result;
    };
    const auto missing = [] {
        SystemVerilogVpiPropertyResult result;
        result.error = SystemVerilogVpiObjectError::NotFound;
        return result;
    };
    const auto& value = *object.value;
    switch (property_kind) {
    case SystemVerilogVpiPropertyKind::ObjectKind: {
        SystemVerilogVpiPropertyResult result;
        result.kind = SystemVerilogVpiPropertyValueKind::ObjectKind;
        result.object_kind = value.kind;
        return result;
    }
    case SystemVerilogVpiPropertyKind::Parent: {
        SystemVerilogVpiPropertyResult result;
        result.kind = SystemVerilogVpiPropertyValueKind::Handle;
        result.handle = value.parent;
        return result;
    }
    case SystemVerilogVpiPropertyKind::LiveChildren:
        return unsigned_result(value.live_children);
    case SystemVerilogVpiPropertyKind::Ordinal:
        return unsigned_result(value.ordinal);
    case SystemVerilogVpiPropertyKind::Name:
        return string_result(value.name);
    case SystemVerilogVpiPropertyKind::FullName:
        return string_result(value.full_name);
    case SystemVerilogVpiPropertyKind::SourceFile:
        return value.source ? string_result(value.source->file) : missing();
    case SystemVerilogVpiPropertyKind::SourceLine:
        return value.source ? unsigned_result(value.source->line) : missing();
    case SystemVerilogVpiPropertyKind::SourceColumn:
        return value.source ? unsigned_result(value.source->column) : missing();
    default:
        break;
    }
    if (!value.type) {
        return missing();
    }
    const auto& type = *value.type;
    switch (property_kind) {
    case SystemVerilogVpiPropertyKind::Language:
        return unsigned_result(static_cast<std::uint32_t>(type.language));
    case SystemVerilogVpiPropertyKind::SemanticUnitId:
        return type.semantic_unit_id
            ? unsigned_result(*type.semantic_unit_id) : missing();
    case SystemVerilogVpiPropertyKind::SourceId:
        return type.source_id ? unsigned_result(*type.source_id) : missing();
    case SystemVerilogVpiPropertyKind::SemanticUnit:
        return type.semantic_unit.empty()
            ? missing() : string_result(type.semantic_unit);
    case SystemVerilogVpiPropertyKind::SourcePath:
        return type.source_path.empty()
            ? missing() : string_result(type.source_path);
    case SystemVerilogVpiPropertyKind::Standard:
        return type.standard.empty() ? missing() : string_result(type.standard);
    case SystemVerilogVpiPropertyKind::CompatibilityProfile:
        return type.compatibility_profile.empty()
            ? missing() : string_result(type.compatibility_profile);
    case SystemVerilogVpiPropertyKind::ValueCategory:
        return unsigned_result(static_cast<std::uint32_t>(type.category));
    case SystemVerilogVpiPropertyKind::NetKind:
        return unsigned_result(static_cast<std::uint32_t>(type.net_kind));
    case SystemVerilogVpiPropertyKind::Direction:
        return unsigned_result(static_cast<std::uint32_t>(type.direction));
    case SystemVerilogVpiPropertyKind::Lifetime:
        return unsigned_result(static_cast<std::uint32_t>(type.lifetime));
    case SystemVerilogVpiPropertyKind::Width:
        return unsigned_result(type.width);
    case SystemVerilogVpiPropertyKind::IsSigned:
        return boolean_result(type.is_signed);
    case SystemVerilogVpiPropertyKind::IsConstant:
        return boolean_result(type.is_constant);
    case SystemVerilogVpiPropertyKind::HasTypeDescriptor:
        return boolean_result(static_cast<bool>(type.descriptor));
    default:
        return missing();
    }
}
std::optional<std::uint64_t>
SystemVerilogVpiObjectRegistry::add_value_observer(
    SystemVerilogVpiValueObserver observer)
{
    std::scoped_lock lock { mutex_ };
    constexpr std::size_t maximum_observers = 65'536;
    if (!valid() || !observer
        || value_observers_.size() >= maximum_observers
        || next_value_observer_ == 0U) {
        return std::nullopt;
    }
    const auto id = next_value_observer_++;
    value_observers_.emplace(id, std::move(observer));
    return id;
}

bool SystemVerilogVpiObjectRegistry::remove_value_observer(
    const std::uint64_t observer)
{
    std::scoped_lock lock { mutex_ };
    return observer != 0U && value_observers_.erase(observer) == 1U;
}

std::optional<std::uint64_t>
SystemVerilogVpiObjectRegistry::add_value_state_observer(
    SystemVerilogVpiValueStateObserver observer)
{
    std::scoped_lock lock { mutex_ };
    constexpr std::size_t maximum_observers = 65'536;
    if (!valid() || !observer
        || value_state_observers_.size() >= maximum_observers
        || next_value_state_observer_ == 0U) {
        return std::nullopt;
    }
    const auto id = next_value_state_observer_++;
    value_state_observers_.emplace(id, std::move(observer));
    return id;
}

bool SystemVerilogVpiObjectRegistry::remove_value_state_observer(
    const std::uint64_t observer)
{
    std::scoped_lock lock { mutex_ };
    return observer != 0U
        && value_state_observers_.erase(observer) == 1U;
}

SystemVerilogVpiValueError SystemVerilogVpiObjectRegistry::bind_value(
    const fsim_vpi_handle_v1 handle,
    SystemVerilogVpiStoredValue value)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type) {
        return SystemVerilogVpiValueError::NotReadable;
    }
    if (record.value || record.live_value) {
        return SystemVerilogVpiValueError::AlreadyBound;
    }
    if (!validate_systemverilog_vpi_stored_value(*record.type, value)) {
        return SystemVerilogVpiValueError::TypeMismatch;
    }
    record.initial_value = value;
    record.value = std::move(value);
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError SystemVerilogVpiObjectRegistry::bind_live_value(
    const fsim_vpi_handle_v1 handle)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type) {
        return SystemVerilogVpiValueError::NotReadable;
    }
    if (record.value || record.live_value) {
        return SystemVerilogVpiValueError::AlreadyBound;
    }
    record.live_value = true;
    return SystemVerilogVpiValueError::None;
}

void SystemVerilogVpiObjectRegistry::set_live_value_source(
    SystemVerilogVpiLiveValueSource source)
{
    std::scoped_lock lock { mutex_ };
    live_source_ = std::move(source);
}

void SystemVerilogVpiObjectRegistry::watch_value(
    const fsim_vpi_handle_v1 handle) const
{
    std::function<void(fsim_vpi_handle_v1)> hook;
    {
        std::scoped_lock lock { mutex_ };
        hook = watch_hook_;
    }
    if (hook) {
        hook(handle);
    }
}

void SystemVerilogVpiObjectRegistry::set_value_watch_hook(
    std::function<void(fsim_vpi_handle_v1)> hook)
{
    std::scoped_lock lock { mutex_ };
    watch_hook_ = std::move(hook);
}

std::optional<SystemVerilogVpiStoredValue>
SystemVerilogVpiObjectRegistry::visible_value(
    const Record& record, const fsim_vpi_handle_v1 handle,
    const bool stored) const
{
    if (!record.live_value || !live_source_) {
        return record.forced_value && !stored ? record.forced_value
                                              : record.value;
    }
    return live_source_(handle, stored);
}

SystemVerilogVpiValueError SystemVerilogVpiObjectRegistry::notify_live_value(
    const fsim_vpi_handle_v1 handle, const SystemVerilogVpiStoredValue& value)
{
    std::vector<SystemVerilogVpiValueObserver> observers;
    {
        std::scoped_lock lock { mutex_ };
        if (!valid()) {
            return SystemVerilogVpiValueError::InvalidSimulation;
        }
        std::uint32_t slot { };
        const auto error = resolve_object(handle, slot);
        if (error != SystemVerilogVpiObjectError::None) {
            return value_error(error);
        }
        const auto& record = records_[slot];
        if (!record.type || !record.live_value) {
            return record.type ? SystemVerilogVpiValueError::NotBound
                               : SystemVerilogVpiValueError::NotReadable;
        }
        if (value_observers_.empty()) {
            return SystemVerilogVpiValueError::None;
        }
        observers = snapshot_observers(value_observers_);
    }
    notify_value_observers(observers, handle, value);
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError
SystemVerilogVpiObjectRegistry::initialize_bound_value(
    const fsim_vpi_handle_v1 handle,
    SystemVerilogVpiStoredValue value)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type) {
        return SystemVerilogVpiValueError::NotReadable;
    }
    if (record.live_value) {
        return SystemVerilogVpiValueError::None;
    }
    if (!record.value) {
        return SystemVerilogVpiValueError::NotBound;
    }
    if (!validate_systemverilog_vpi_stored_value(*record.type, value)) {
        return SystemVerilogVpiValueError::TypeMismatch;
    }
    record.initial_value = value;
    record.value = std::move(value);
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError
SystemVerilogVpiObjectRegistry::validate_value_write(
    const fsim_vpi_handle_v1 handle,
    const SystemVerilogVpiStoredValue* const value) const
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    const auto& record = records_[slot];
    if (!record.type) {
        return SystemVerilogVpiValueError::NotReadable;
    }
    if (!writable_value(record.kind, *record.type)) {
        return SystemVerilogVpiValueError::ReadOnly;
    }
    if (value
        && !validate_systemverilog_vpi_stored_value(*record.type, *value)) {
        return SystemVerilogVpiValueError::TypeMismatch;
    }
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError
SystemVerilogVpiObjectRegistry::update_bound_value(
    const fsim_vpi_handle_v1 handle,
    SystemVerilogVpiStoredValue value)
{
    std::vector<SystemVerilogVpiValueObserver> observers;
    std::optional<SystemVerilogVpiStoredValue> published;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type || !record.value) {
        return record.type ? SystemVerilogVpiValueError::NotBound
                           : SystemVerilogVpiValueError::NotReadable;
    }
    if (!validate_systemverilog_vpi_stored_value(*record.type, value)) {
        return SystemVerilogVpiValueError::TypeMismatch;
    }
    const bool changed = !record.forced_value && *record.value != value;
    if (changed && !value_observers_.empty()) {
        published = value;
        observers = snapshot_observers(value_observers_);
    }
    record.value = std::move(value);
    lock.unlock();
    if (published) {
        notify_value_observers(observers, handle, *published);
    }
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError
SystemVerilogVpiObjectRegistry::update_forced_value(
    const fsim_vpi_handle_v1 handle,
    SystemVerilogVpiStoredValue value)
{
    std::vector<SystemVerilogVpiValueObserver> observers;
    std::optional<SystemVerilogVpiStoredValue> published;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type || !record.value) {
        return record.type ? SystemVerilogVpiValueError::NotBound
                           : SystemVerilogVpiValueError::NotReadable;
    }
    if (!validate_systemverilog_vpi_stored_value(*record.type, value)) {
        return SystemVerilogVpiValueError::TypeMismatch;
    }
    const bool changed = !record.forced_value || *record.forced_value != value;
    if (changed && !value_observers_.empty()) {
        published = value;
        observers = snapshot_observers(value_observers_);
    }
    record.forced_value = std::move(value);
    lock.unlock();
    if (published) {
        notify_value_observers(observers, handle, *published);
    }
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError
SystemVerilogVpiObjectRegistry::release_bound_force(
    const fsim_vpi_handle_v1 handle)
{
    std::vector<SystemVerilogVpiValueObserver> observers;
    std::optional<SystemVerilogVpiStoredValue> published;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type || !record.value) {
        return record.type ? SystemVerilogVpiValueError::NotBound
                           : SystemVerilogVpiValueError::NotReadable;
    }
    if (!record.forced_value) {
        return SystemVerilogVpiValueError::NotForced;
    }
    if (*record.forced_value != *record.value
        && !value_observers_.empty()) {
        published = record.value;
        observers = snapshot_observers(value_observers_);
    }
    record.forced_value.reset();
    lock.unlock();
    if (published) {
        notify_value_observers(observers, handle, *published);
    }
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError SystemVerilogVpiObjectRegistry::deposit_value(
    const fsim_vpi_handle_v1 handle,
    SystemVerilogVpiStoredValue value)
{
    std::vector<SystemVerilogVpiValueObserver> observers;
    std::vector<SystemVerilogVpiValueStateObserver> state_observers;
    std::optional<SystemVerilogVpiStoredValue> published;
    std::optional<SystemVerilogVpiValueStateUpdate> state_update;
    std::optional<SystemVerilogVpiStoredValue> previous_value;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type) {
        return SystemVerilogVpiValueError::NotReadable;
    }
    if (!writable_value(record.kind, *record.type)) {
        return SystemVerilogVpiValueError::ReadOnly;
    }
    if (!validate_systemverilog_vpi_stored_value(*record.type, value)) {
        return SystemVerilogVpiValueError::TypeMismatch;
    }
    // A trigger token only reaches the state observers; an event keeps no
    // value to publish or read back.
    const bool event = record.type->category
        == SystemVerilogVpiValueCategory::Event;
    // A live object's change reaches the observers from the simulation.
    const bool changed = !event && !record.live_value && !record.forced_value
        && (!record.value || *record.value != value);
    if (changed && !value_observers_.empty()) {
        published = value;
        observers = snapshot_observers(value_observers_);
    }
    if (!value_state_observers_.empty()) {
        state_update = SystemVerilogVpiValueStateUpdate {
            handle, value, record.forced_value
        };
        state_observers = snapshot_observers(value_state_observers_);
    }
    previous_value = record.value;
    if (!event && !record.live_value) {
        record.value = std::move(value);
    }
    lock.unlock();
    if (state_update) {
        const auto state_error
            = notify_value_state_observers(state_observers, *state_update);
        if (state_error != SystemVerilogVpiValueError::None) {
            std::scoped_lock rollback_lock { mutex_ };
            records_[slot].value = std::move(previous_value);
            return state_error;
        }
    }
    if (published) {
        notify_value_observers(observers, handle, *published);
    }
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError SystemVerilogVpiObjectRegistry::force_value(
    const fsim_vpi_handle_v1 handle,
    SystemVerilogVpiStoredValue value)
{
    std::vector<SystemVerilogVpiValueObserver> observers;
    std::vector<SystemVerilogVpiValueStateObserver> state_observers;
    std::optional<SystemVerilogVpiStoredValue> published;
    std::optional<SystemVerilogVpiValueStateUpdate> state_update;
    std::optional<SystemVerilogVpiStoredValue> previous_forced_value;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type) {
        return SystemVerilogVpiValueError::NotReadable;
    }
    if (!writable_value(record.kind, *record.type)) {
        return SystemVerilogVpiValueError::ReadOnly;
    }
    if (!validate_systemverilog_vpi_stored_value(*record.type, value)) {
        return SystemVerilogVpiValueError::TypeMismatch;
    }
    const bool changed = !record.live_value
        && (!record.forced_value || *record.forced_value != value);
    if (changed && !value_observers_.empty()) {
        published = value;
        observers = snapshot_observers(value_observers_);
    }
    // A live value is asked of the simulation with the lock released: the
    // kernel may publish changes (notify_live_value) while it answers.
    const bool ask_live = record.live_value && live_source_;
    const auto source = ask_live ? live_source_ : SystemVerilogVpiLiveValueSource {};
    std::optional<SystemVerilogVpiStoredValue> current;
    if (!ask_live) {
        current = visible_value(record, handle);
    }
    const auto forcing = value;
    if (!value_state_observers_.empty()) {
        state_observers = snapshot_observers(value_state_observers_);
    }
    previous_forced_value = record.forced_value;
    record.forced_value = std::move(value);
    lock.unlock();
    if (ask_live) {
        current = source(handle, false);
    }
    if (!state_observers.empty() && current) {
        state_update = SystemVerilogVpiValueStateUpdate {
            handle, *current, forcing
        };
    }
    if (state_update) {
        const auto state_error
            = notify_value_state_observers(state_observers, *state_update);
        if (state_error != SystemVerilogVpiValueError::None) {
            std::scoped_lock rollback_lock { mutex_ };
            records_[slot].forced_value = std::move(previous_forced_value);
            return state_error;
        }
    }
    if (published) {
        notify_value_observers(observers, handle, *published);
    }
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiValueError
SystemVerilogVpiObjectRegistry::release_forced_value(
    const fsim_vpi_handle_v1 handle)
{
    std::vector<SystemVerilogVpiValueObserver> observers;
    std::vector<SystemVerilogVpiValueStateObserver> state_observers;
    std::optional<SystemVerilogVpiStoredValue> published;
    std::optional<SystemVerilogVpiValueStateUpdate> state_update;
    std::optional<SystemVerilogVpiStoredValue> previous_forced_value;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_error(error);
    }
    auto& record = records_[slot];
    if (!record.type) {
        return SystemVerilogVpiValueError::NotReadable;
    }
    if (!writable_value(record.kind, *record.type)) {
        return SystemVerilogVpiValueError::ReadOnly;
    }
    if (!record.forced_value) {
        return SystemVerilogVpiValueError::NotForced;
    }
    // A released variable keeps its forced value until its next assignment;
    // a net returns to its drivers (IEEE 1800-2023 10.6.2, 38.34).
    auto previous_value = record.value;
    if (record.kind == SystemVerilogVpiObjectKind::Variable
        && !record.live_value) {
        record.value = record.forced_value;
    }
    const bool changed = !record.live_value && record.value
        && *record.forced_value != *record.value;
    if (changed && !value_observers_.empty()) {
        published = record.value;
        observers = snapshot_observers(value_observers_);
    }
    // The simulation releases a live object (10.6.2); its variable keeps
    // the forced value there.
    const auto current = record.live_value ? record.forced_value : record.value;
    if (!value_state_observers_.empty() && current) {
        state_update = SystemVerilogVpiValueStateUpdate {
            handle, *current, std::nullopt
        };
        state_observers = snapshot_observers(value_state_observers_);
    }
    previous_forced_value = record.forced_value;
    record.forced_value.reset();
    lock.unlock();
    if (state_update) {
        const auto state_error
            = notify_value_state_observers(state_observers, *state_update);
        if (state_error != SystemVerilogVpiValueError::None) {
            std::scoped_lock rollback_lock { mutex_ };
            records_[slot].forced_value = std::move(previous_forced_value);
            records_[slot].value = std::move(previous_value);
            return state_error;
        }
    }
    if (published) {
        notify_value_observers(observers, handle, *published);
    }
    return SystemVerilogVpiValueError::None;
}
SystemVerilogVpiValueError
SystemVerilogVpiObjectRegistry::reset_values()
{
    struct ResetChange {
        std::size_t slot { };
        fsim_vpi_handle_v1 handle { };
        SystemVerilogVpiStoredValue reset_value;
        std::optional<SystemVerilogVpiStoredValue> published;
        SystemVerilogVpiValueStateUpdate state_update;
    };

    std::vector<ResetChange> changes;
    std::vector<SystemVerilogVpiValueObserver> observers;
    std::vector<SystemVerilogVpiValueStateObserver> state_observers;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiValueError::InvalidSimulation;
    }
    try {
        changes.reserve(records_.size());
        for (std::size_t slot = 0; slot < records_.size(); ++slot) {
            const auto& record = records_[slot];
            if (!record.live || !record.value || !record.initial_value) {
                continue;
            }
            const auto& visible = record.forced_value ? *record.forced_value : *record.value;
            ResetChange change;
            change.slot = slot;
            change.handle = encode_object(
                static_cast<std::uint32_t>(slot), record.epoch);
            change.reset_value = *record.initial_value;
            change.state_update = SystemVerilogVpiValueStateUpdate {
                change.handle, *record.initial_value, std::nullopt
            };
            if (visible != *record.initial_value
                && !value_observers_.empty()) {
                change.published = *record.initial_value;
            }
            changes.push_back(std::move(change));
        }
        if (std::ranges::any_of(
                changes,
                [](const ResetChange& change) {
                    return change.published.has_value();
                })) {
            observers = snapshot_observers(value_observers_);
        }
        if (!changes.empty() && !value_state_observers_.empty()) {
            state_observers = snapshot_observers(value_state_observers_);
        }
    } catch (...) {
        return SystemVerilogVpiValueError::ResourceLimit;
    }

    for (auto& change : changes) {
        auto& record = records_[change.slot];
        record.value = std::move(change.reset_value);
        record.forced_value.reset();
    }
    lock.unlock();

    for (const auto& change : changes) {
        if (change.published) {
            notify_value_observers(
                observers, change.handle, *change.published);
        }
        if (!state_observers.empty()) {
            const auto state_error = notify_value_state_observers(
                state_observers, change.state_update);
            if (state_error != SystemVerilogVpiValueError::None) {
                return state_error;
            }
        }
    }
    return SystemVerilogVpiValueError::None;
}

SystemVerilogVpiObjectStateSnapshot
SystemVerilogVpiObjectRegistry::snapshot_values() const
{
    materialize_all(false);
    SystemVerilogVpiObjectStateSnapshot snapshot;
    // Live values are asked of the simulation with the lock released (the
    // kernel may publish changes through notify_live_value while it
    // answers).
    struct Live {
        std::size_t index { };
        fsim_vpi_handle_v1 handle { };
    };
    std::vector<Live> live;
    SystemVerilogVpiLiveValueSource source;
    {
        std::scoped_lock lock { mutex_ };
        if (!valid()) {
            snapshot.error = SystemVerilogVpiObjectStateError::InvalidSimulation;
            return snapshot;
        }
        snapshot.simulation_identity = simulation_identity_;
        source = live_source_;
        try {
            snapshot.objects.reserve(records_.size());
            for (std::size_t slot = 0; slot < records_.size(); ++slot) {
                const auto& record = records_[slot];
                if (!record.live || !record.type) {
                    continue;
                }
                const auto handle = encode_object(
                    static_cast<std::uint32_t>(slot), record.epoch);
                const bool ask_live = record.live_value && source;
                if (ask_live) {
                    live.push_back({ snapshot.objects.size(), handle });
                }
                snapshot.objects.push_back(SystemVerilogVpiObjectState {
                    handle,
                    record.full_name.empty() ? record.state_key
                                             : record.full_name,
                    *record.type,
                    ask_live ? std::nullopt
                             : visible_value(record, handle, true),
                    record.forced_value,
                });
            }
        } catch (...) {
            snapshot.objects.clear();
            snapshot.error = SystemVerilogVpiObjectStateError::ResourceLimit;
            return snapshot;
        }
    }
    try {
        for (const auto& entry : live) {
            snapshot.objects[entry.index].value = source(entry.handle, true);
        }
    } catch (...) {
        snapshot.objects.clear();
        snapshot.error = SystemVerilogVpiObjectStateError::ResourceLimit;
    }
    return snapshot;
}

SystemVerilogVpiObjectStateRestoreResult
SystemVerilogVpiObjectRegistry::restore_values(
    const SystemVerilogVpiObjectStateSnapshot& snapshot)
{
    struct PendingRestore {
        std::uint32_t slot { };
        fsim_vpi_handle_v1 handle { };
        std::optional<SystemVerilogVpiStoredValue> value;
        std::optional<SystemVerilogVpiStoredValue> forced_value;
    };

    materialize_all(false);
    // The objects created on demand that the snapshot holds are created
    // now; the others hold no state of their own.
    for (const auto& state : snapshot.objects) {
        (void)find(state.full_name);
    }
    SystemVerilogVpiObjectStateRestoreResult result;
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        result.error = SystemVerilogVpiObjectStateError::InvalidSimulation;
        return result;
    }
    if (snapshot.error != SystemVerilogVpiObjectStateError::None
        || snapshot.simulation_identity == 0) {
        result.error = SystemVerilogVpiObjectStateError::InvalidState;
        return result;
    }

    std::vector<PendingRestore> pending;
    std::unordered_set<std::string> names;
    std::unordered_set<fsim_vpi_handle_v1> handles;
    try {
        // An object created on demand need not be in the snapshot; every
        // other one must.
        const auto optional = [this](const Record& record) {
            std::uint32_t parent { };
            return record.parent != 0U
                && resolve_object(record.parent, parent)
                    == SystemVerilogVpiObjectError::None
                && records_[parent].on_demand_children;
        };
        const auto restorable_objects = std::ranges::count_if(
            records_, [](const Record& record) {
                return record.live && record.type.has_value();
            });
        const auto required_objects = std::ranges::count_if(
            records_, [&](const Record& record) {
                return record.live && record.type.has_value()
                    && !optional(record);
            });
        if (snapshot.objects.size()
                > static_cast<std::size_t>(restorable_objects)
            || snapshot.objects.size()
                < static_cast<std::size_t>(required_objects)) {
            result.error = SystemVerilogVpiObjectStateError::InvalidState;
            return result;
        }
        std::size_t required_matched { };
        pending.reserve(snapshot.objects.size());
        result.handles.reserve(snapshot.objects.size());
        names.reserve(snapshot.objects.size());
        handles.reserve(snapshot.objects.size());
        for (const auto& state : snapshot.objects) {
            if (state.source_handle == 0U || state.full_name.empty()
                || !names.insert(state.full_name).second
                || !handles.insert(state.source_handle).second) {
                result.error = SystemVerilogVpiObjectStateError::InvalidState;
                return result;
            }
            auto found = full_names_.find(state.full_name);
            if (found == full_names_.end()) {
                found = state_keys_.find(state.full_name);
                if (found == state_keys_.end()) {
                    result.error
                        = SystemVerilogVpiObjectStateError::MissingObject;
                    return result;
                }
            }
            std::uint32_t slot { };
            if (resolve_object(found->second, slot)
                != SystemVerilogVpiObjectError::None) {
                result.error = SystemVerilogVpiObjectStateError::MissingObject;
                return result;
            }
            const auto& record = records_[slot];
            if (!record.type || !equivalent_type(*record.type, state.type)
                || (state.value
                    && !validate_systemverilog_vpi_stored_value(
                        *record.type, *state.value))
                || (state.forced_value
                    && !validate_systemverilog_vpi_stored_value(
                        *record.type, *state.forced_value))) {
                result.error = SystemVerilogVpiObjectStateError::TypeMismatch;
                return result;
            }
            if (!optional(record)) {
                ++required_matched;
            }
            pending.push_back(
                { slot, found->second, state.value, state.forced_value });
            result.handles.push_back(
                { state.source_handle, found->second });
        }
        if (required_matched != static_cast<std::size_t>(required_objects)) {
            result.handles.clear();
            result.error = SystemVerilogVpiObjectStateError::InvalidState;
            return result;
        }
    } catch (...) {
        result.handles.clear();
        result.error = SystemVerilogVpiObjectStateError::ResourceLimit;
        return result;
    }

    std::vector<SystemVerilogVpiValueStateObserver> state_observers;
    std::vector<SystemVerilogVpiValueStateUpdate> state_updates;
    try {
        if (!value_state_observers_.empty()) {
            state_observers = snapshot_observers(value_state_observers_);
            state_updates.reserve(pending.size());
            for (const auto& restore : pending) {
                if (restore.value) {
                    state_updates.push_back(SystemVerilogVpiValueStateUpdate {
                        restore.handle, *restore.value, restore.forced_value });
                }
            }
        }
    } catch (...) {
        result.handles.clear();
        result.error = SystemVerilogVpiObjectStateError::ResourceLimit;
        return result;
    }

    for (auto& restore : pending) {
        auto& record = records_[restore.slot];
        if (!record.live_value) {
            record.value = std::move(restore.value);
        }
        record.forced_value = std::move(restore.forced_value);
    }
    lock.unlock();
    for (const auto& update : state_updates) {
        if (notify_value_state_observers(state_observers, update)
            != SystemVerilogVpiValueError::None) {
            result.handles.clear();
            result.error = SystemVerilogVpiObjectStateError::ResourceLimit;
            return result;
        }
    }
    return result;
}

SystemVerilogVpiValueReadResult SystemVerilogVpiObjectRegistry::read_value(
    const fsim_vpi_handle_v1 handle,
    const SystemVerilogVpiValueFormat format,
    const SystemVerilogVpiValueReadBuffers buffers) const
{
    std::unique_lock lock { mutex_ };
    if (!valid()) {
        return value_failure(SystemVerilogVpiValueError::InvalidSimulation);
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return value_failure(value_error(error));
    }
    const auto& record = records_[slot];
    if (!record.type) {
        return value_failure(SystemVerilogVpiValueError::NotReadable);
    }
    if (record.live_value && live_source_) {
        // The simulation answers with the lock released: the kernel may
        // publish changes (notify_live_value) while it does.
        const auto source = live_source_;
        const auto type = *record.type;
        lock.unlock();
        const auto live = source(handle, false);
        if (!live) {
            return value_failure(SystemVerilogVpiValueError::NotBound);
        }
        return read_systemverilog_vpi_value(type, *live, format, buffers);
    }
    const auto visible = visible_value(record, handle);
    if (!visible) {
        return value_failure(SystemVerilogVpiValueError::NotBound);
    }
    return read_systemverilog_vpi_value(
        *record.type, *visible, format, buffers);
}

SystemVerilogVpiObjectError SystemVerilogVpiObjectRegistry::release(
    const fsim_vpi_handle_v1 handle)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiObjectError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(handle, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return error;
    }
    auto& record = records_[slot];
    if (record.live_children != 0U || record.pending_children != 0U) {
        return SystemVerilogVpiObjectError::HasChildren;
    }

    if (!record.anonymous) {
        siblings_.erase(sibling_key(record.parent,
            record.name_prefix.empty()
                ? record.name
                : record.name_prefix + "." + record.name));
    }
    record.value.reset();
    record.forced_value.reset();
    record.initial_value.reset();
    if (record.full_name.empty()) {
        state_keys_.erase(record.state_key);
    } else {
        full_names_.erase(record.full_name);
    }
    record.live = false;
    if (record.kind != SystemVerilogVpiObjectKind::Root) {
        std::uint32_t parent_slot { };
        if (resolve_object(record.parent, parent_slot)
            == SystemVerilogVpiObjectError::None) {
            auto& parent = records_[parent_slot];
            --parent.live_children;
            std::erase(parent.children, slot);
        }
    }
    free_slots_.push_back(slot);
    return SystemVerilogVpiObjectError::None;
}
SystemVerilogVpiIteratorResult
SystemVerilogVpiObjectRegistry::create_iterator_locked(
    std::vector<fsim_vpi_handle_v1> objects)
{
    if (!valid()) {
        return { { }, SystemVerilogVpiIteratorError::InvalidSimulation };
    }
    if (objects.size() > maximum_iterator_objects) {
        return { { }, SystemVerilogVpiIteratorError::ResourceLimit };
    }

    std::uint32_t slot { };
    bool reused { };
    while (!free_iterators_.empty()) {
        slot = free_iterators_.back();
        free_iterators_.pop_back();
        if (iterators_[slot].epoch
            != std::numeric_limits<std::uint16_t>::max()) {
            reused = true;
            break;
        }
    }
    if (reused) {
        auto& iterator = iterators_[slot];
        ++iterator.epoch;
        iterator.live = true;
        iterator.cursor = 0;
        iterator.objects = std::move(objects);
    } else {
        if (iterators_.size() >= slot_mask) {
            return { { }, SystemVerilogVpiIteratorError::ResourceLimit };
        }
        slot = static_cast<std::uint32_t>(iterators_.size());
        try {
            iterators_.push_back(
                IteratorRecord { 0, true, 0, std::move(objects) });
        } catch (...) {
            return { { }, SystemVerilogVpiIteratorError::ResourceLimit };
        }
    }
    return { encode_iterator(slot, iterators_[slot].epoch), { } };
}
SystemVerilogVpiIteratorResult
SystemVerilogVpiObjectRegistry::iterate_children(
    const fsim_vpi_handle_v1 parent)
{
    return iterate_relationship(
        parent, SystemVerilogVpiRelationshipKind::Children);
}
SystemVerilogVpiIteratorResult
SystemVerilogVpiObjectRegistry::iterate_objects(
    const SystemVerilogVpiObjectKind kind,
    const fsim_vpi_handle_v1 parent)
{
    if (parent != 0U) {
        materialize(parent);
    } else if (kind == SystemVerilogVpiObjectKind::Variable
        || kind == SystemVerilogVpiObjectKind::Net
        || kind == SystemVerilogVpiObjectKind::Process
        || kind == SystemVerilogVpiObjectKind::Driver
        || kind == SystemVerilogVpiObjectKind::GenerateScope
        || kind == SystemVerilogVpiObjectKind::GenerateScopeArray
        || kind == SystemVerilogVpiObjectKind::Parameter) {
        materialize_all();
    }
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return { { }, SystemVerilogVpiIteratorError::InvalidSimulation };
    }
    if (!supports(kind)) {
        return { { }, SystemVerilogVpiIteratorError::InvalidKind };
    }
    if (parent != 0U) {
        std::uint32_t parent_slot { };
        if (resolve_object(parent, parent_slot)
            != SystemVerilogVpiObjectError::None) {
            return { { }, SystemVerilogVpiIteratorError::InvalidObject };
        }
    }
    std::vector<std::pair<std::uint64_t, fsim_vpi_handle_v1>> ordered;
    try {
        for (std::uint32_t slot = 0; slot < records_.size(); ++slot) {
            const auto& record = records_[slot];
            if (record.live && record.kind == kind
                && (parent == 0U || record.parent == parent)) {
                ordered.emplace_back(
                    record.ordinal, encode_object(slot, record.epoch));
            }
        }
        std::ranges::sort(ordered);
        std::vector<fsim_vpi_handle_v1> objects;
        objects.reserve(ordered.size());
        for (const auto& [ordinal, handle] : ordered) {
            (void)ordinal;
            objects.push_back(handle);
        }
        return create_iterator_locked(std::move(objects));
    } catch (...) {
        return { { }, SystemVerilogVpiIteratorError::ResourceLimit };
    }
}

SystemVerilogVpiIteratorResult
SystemVerilogVpiObjectRegistry::iterate_relationship(
    const fsim_vpi_handle_v1 object,
    const SystemVerilogVpiRelationshipKind relationship)
{
    if (relationship != SystemVerilogVpiRelationshipKind::Parent) {
        materialize(object);
    }
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return { { }, SystemVerilogVpiIteratorError::InvalidSimulation };
    }
    if (!supports(relationship)) {
        return { { }, SystemVerilogVpiIteratorError::InvalidRelationship };
    }
    std::uint32_t object_slot { };
    if (resolve_object(object, object_slot)
        != SystemVerilogVpiObjectError::None) {
        return { { }, SystemVerilogVpiIteratorError::InvalidObject };
    }
    if (relationship == SystemVerilogVpiRelationshipKind::Parent) {
        const auto parent = records_[object_slot].parent;
        if (parent == 0U) {
            return create_iterator_locked({ });
        }
        return create_iterator_locked({ parent });
    }
    try {
        std::vector<fsim_vpi_handle_v1> objects;
        for (const auto slot : records_[object_slot].children) {
            const auto& record = records_[slot];
            if (relationship_matches(relationship, record.kind)) {
                objects.push_back(encode_object(slot, record.epoch));
            }
        }
        return create_iterator_locked(std::move(objects));
    } catch (...) {
        return { { }, SystemVerilogVpiIteratorError::ResourceLimit };
    }
}

SystemVerilogVpiObjectError SystemVerilogVpiObjectRegistry::defer_children(
    const fsim_vpi_handle_v1 parent, const std::uint32_t count,
    const bool on_demand)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiObjectError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_object(parent, slot);
    if (error != SystemVerilogVpiObjectError::None) {
        return error;
    }
    auto& record = records_[slot];
    if (count > std::numeric_limits<std::uint32_t>::max()
            - record.live_children - record.pending_children) {
        return SystemVerilogVpiObjectError::ResourceLimit;
    }
    if (record.pending_children == 0U && count != 0U) {
        ++deferred_parents_;
    }
    record.pending_children += count;
    record.on_demand_children = record.on_demand_children || on_demand;
    return SystemVerilogVpiObjectError::None;
}

void SystemVerilogVpiObjectRegistry::set_child_materializer(
    std::function<void(fsim_vpi_handle_v1)> materializer)
{
    std::scoped_lock guard { materialize_mutex_ };
    std::scoped_lock lock { mutex_ };
    materializer_ = std::move(materializer);
}

void SystemVerilogVpiObjectRegistry::materialize(
    const fsim_vpi_handle_v1 parent) const
{
    std::scoped_lock guard { materialize_mutex_ };
    {
        std::scoped_lock lock { mutex_ };
        if (deferred_parents_ == 0U || !materializer_) {
            return;
        }
        std::uint32_t slot { };
        if (resolve_object(parent, slot) != SystemVerilogVpiObjectError::None
            || records_[slot].pending_children == 0U) {
            return;
        }
        records_[slot].pending_children = 0U;
        --deferred_parents_;
    }
    materializer_(parent);
}

void SystemVerilogVpiObjectRegistry::set_named_child_materializer(
    std::function<bool(fsim_vpi_handle_v1, std::string_view)> materializer)
{
    std::scoped_lock guard { materialize_mutex_ };
    named_materializer_ = std::move(materializer);
}

bool SystemVerilogVpiObjectRegistry::materialize_named(
    const fsim_vpi_handle_v1 parent, const std::string_view name) const
{
    std::scoped_lock guard { materialize_mutex_ };
    {
        std::scoped_lock lock { mutex_ };
        std::uint32_t slot { };
        if (!named_materializer_ || deferred_parents_ == 0U
            || resolve_object(parent, slot) != SystemVerilogVpiObjectError::None
            || records_[slot].pending_children == 0U) {
            return false;
        }
    }
    return named_materializer_(parent, name);
}

void SystemVerilogVpiObjectRegistry::claim_deferred_child(
    const fsim_vpi_handle_v1 parent)
{
    std::scoped_lock lock { mutex_ };
    std::uint32_t slot { };
    if (resolve_object(parent, slot) != SystemVerilogVpiObjectError::None
        || records_[slot].pending_children == 0U) {
        return;
    }
    if (--records_[slot].pending_children == 0U) {
        --deferred_parents_;
    }
}

void SystemVerilogVpiObjectRegistry::materialize_all(
    const bool on_demand) const
{
    std::vector<fsim_vpi_handle_v1> parents;
    {
        std::scoped_lock lock { mutex_ };
        if (deferred_parents_ == 0U) {
            return;
        }
        for (std::uint32_t slot = 0; slot < records_.size(); ++slot) {
            const auto& record = records_[slot];
            if (record.live && record.pending_children != 0U
                && (on_demand || !record.on_demand_children)) {
                parents.push_back(encode_object(slot, record.epoch));
            }
        }
    }
    for (const auto parent : parents) {
        materialize(parent);
    }
}

fsim_vpi_handle_v1 SystemVerilogVpiObjectRegistry::deferred_owner(
    const std::string_view full_name, std::size_t* const prefix) const
{
    std::scoped_lock lock { mutex_ };
    if (deferred_parents_ == 0U) {
        return 0U;
    }
    std::string candidate { full_name };
    if (full_names_.contains(candidate)) {
        return 0U;
    }
    // A deferred child's name is its parent's name with an index suffix or
    // a `.name` segment, or a `::name` one under a class (37.10). The
    // elements `name[i]` of an array are not its children but its siblings,
    // so the search goes on past an array. The name is parsed once into its
    // scope prefixes (gate BE H5).
    const auto ends = full_name_prefix_ends(full_name);
    for (auto end = ends.rbegin(); end != ends.rend() && *end != 0U; ++end) {
        const auto split = *end;
        candidate.resize(split);
        const auto found = full_names_.find(candidate);
        if (found == full_names_.end()) {
            continue;
        }
        std::uint32_t slot { };
        if (resolve_object(found->second, slot)
            != SystemVerilogVpiObjectError::None) {
            return 0U;
        }
        const auto& record = records_[slot];
        if (record.pending_children != 0U) {
            if (prefix != nullptr) {
                *prefix = split;
            }
            return found->second;
        }
        if (record.kind != SystemVerilogVpiObjectKind::GenerateScopeArray
            && record.kind != SystemVerilogVpiObjectKind::ModuleArray
            && record.kind != SystemVerilogVpiObjectKind::InterfaceArray
            && record.kind != SystemVerilogVpiObjectKind::ProgramArray) {
            return 0U;
        }
    }
    return 0U;
}

SystemVerilogVpiIteratorScanResult SystemVerilogVpiObjectRegistry::scan(
    const fsim_vpi_handle_v1 iterator)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return { { }, SystemVerilogVpiIteratorError::InvalidSimulation };
    }
    std::uint32_t slot { };
    const auto error = resolve_iterator(iterator, slot);
    if (error != SystemVerilogVpiIteratorError::None) {
        return { { }, error };
    }
    auto& record = iterators_[slot];
    if (record.cursor == record.objects.size()) {
        return { { }, SystemVerilogVpiIteratorError::End };
    }
    const auto object = record.objects[record.cursor];
    std::uint32_t object_slot { };
    const auto object_error = resolve_object(object, object_slot);
    if (object_error != SystemVerilogVpiObjectError::None) {
        return { { }, object_error == SystemVerilogVpiObjectError::CrossSimulation
                ? SystemVerilogVpiIteratorError::CrossSimulation
                : object_error == SystemVerilogVpiObjectError::StaleHandle
                    ? SystemVerilogVpiIteratorError::StaleHandle
                    : object_error == SystemVerilogVpiObjectError::ReleasedHandle
                        ? SystemVerilogVpiIteratorError::ReleasedHandle
                        : SystemVerilogVpiIteratorError::InvalidObject };
    }
    ++record.cursor;
    return { object, { } };
}

SystemVerilogVpiIteratorError
SystemVerilogVpiObjectRegistry::release_iterator(
    const fsim_vpi_handle_v1 iterator)
{
    std::scoped_lock lock { mutex_ };
    if (!valid()) {
        return SystemVerilogVpiIteratorError::InvalidSimulation;
    }
    std::uint32_t slot { };
    const auto error = resolve_iterator(iterator, slot);
    if (error != SystemVerilogVpiIteratorError::None) {
        return error;
    }
    iterators_[slot].live = false;
    iterators_[slot].objects.clear();
    free_iterators_.push_back(slot);
    return SystemVerilogVpiIteratorError::None;
}

} // namespace fsim::runtime
