// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/compiled_design.hpp"

#include "fsim/support/design_library.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <mutex>
#include <cstdio>
#include <cctype>
#include <charconv>
#include <optional>
#include <set>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace fsim::semantic {
namespace {

using support::same_vhdl_identifier;

using support::normalized_library;

std::optional<vhdl::UnitKind> primary_vhdl_kind(
    const vhdl::Unit& secondary)
{
    if (secondary.kind == vhdl::UnitKind::architecture) {
        return vhdl::UnitKind::entity;
    }
    if (secondary.kind == vhdl::UnitKind::package
        && !secondary.primary_name.empty()) {
        return vhdl::UnitKind::package;
    }
    return std::nullopt;
}

std::string canonical_vhdl_identifier(std::string_view value);

// A secondary unit's primary unit: same kind (entity of an architecture,
// package declaration of a package body), library and name (15.4:
// identifiers compared as canonical text).
std::string primary_vhdl_unit_key(const vhdl::UnitKind kind,
    const std::string_view library, const std::string_view name)
{
    std::string key;
    key.push_back(static_cast<char>(kind));
    key.push_back('\0');
    key += canonical_vhdl_identifier(normalized_library(library));
    key.push_back('\0');
    key += canonical_vhdl_identifier(name);
    return key;
}

// The key of a secondary unit's primary unit, if it has one.
std::optional<std::string> primary_vhdl_unit_key_of(
    const vhdl::Unit& secondary)
{
    const auto primary_kind = primary_vhdl_kind(secondary);
    if (!primary_kind) {
        return std::nullopt;
    }
    return primary_vhdl_unit_key(*primary_kind, secondary.library,
        *primary_kind == vhdl::UnitKind::package
            ? std::string_view { secondary.name }
            : std::string_view { secondary.primary_name });
}

// The key under which `candidate` is a primary unit (entity, package
// declaration), if it is one.
std::optional<std::string> primary_vhdl_unit_key_as_primary(
    const vhdl::Unit& candidate)
{
    if (candidate.kind == vhdl::UnitKind::entity
        || (candidate.kind == vhdl::UnitKind::package
            && candidate.primary_name.empty())) {
        return primary_vhdl_unit_key(
            candidate.kind, candidate.library, candidate.name);
    }
    return std::nullopt;
}

std::string canonical_vhdl_identifier(const std::string_view value)
{
    if (support::is_extended_vhdl_identifier(value)) {
        return std::string { value };
    }
    std::string result;
    result.reserve(value.size());
    for (const auto character : value) {
        const auto byte = static_cast<unsigned char>(character);
        result.push_back(static_cast<char>(
            byte >= 'A' && byte <= 'Z'
                ? byte - 'A' + 'a'
                : byte));
    }
    return result;
}

std::size_t hash_vhdl_identifier(const std::string_view value) noexcept
{
    constexpr std::size_t offset = 1469598103934665603ULL;
    constexpr std::size_t prime = 1099511628211ULL;
    const bool extended = support::is_extended_vhdl_identifier(value);
    auto result = offset;
    for (const auto character : value) {
        auto byte = static_cast<unsigned char>(character);
        if (!extended && byte >= 'A' && byte <= 'Z') {
            byte = static_cast<unsigned char>(byte - 'A' + 'a');
        }
        result ^= byte;
        result *= prime;
    }
    return result;
}

std::string_view vhdl_spelling(const vhdl::Name& name)
{
    return name.text();
}

constexpr std::uint8_t missing_record = 0U;
constexpr std::uint8_t systemverilog_record_language = 1U;
constexpr std::uint8_t vhdl_record_language = 2U;
constexpr std::uint8_t duplicate_record = 3U;

template <typename HirRecord>
const HirRecord* find_unique_by_id(
    const std::span<const HirRecord> records, const auto id) noexcept
{
    const HirRecord* result = nullptr;
    for (const auto& record : records) {
        if (record.id != id) {
            continue;
        }
        if (result != nullptr) {
            return nullptr;
        }
        result = &record;
    }
    return result;
}

// Index the records of one language table from position `first` into
// `index` (by id value): a second record with an id makes the id a duplicate.
template <typename Index>
void index_record_language(Index& index, const auto& records,
    const std::size_t first, const std::uint8_t language) noexcept
{
    for (std::size_t position = first; position < records.size(); ++position) {
        const auto id = records[position].id;
        if (!id.valid() || id.value() >= index.size()) {
            continue;
        }
        auto& indexed = index[id.value()];
        if (indexed.language == missing_record) {
            indexed.position = static_cast<std::uint32_t>(position);
            indexed.language = language;
        } else {
            indexed.position = 0U;
            indexed.language = duplicate_record;
        }
    }
}

bool verify_record_positions() noexcept
{
    static const bool verify = [] {
        const char* value = std::getenv("FSIM_VERIFY_LOOKUP_INDEXES");
        return value != nullptr && value[0] == '1';
    }();
    return verify;
}

template <typename Identity, typename Positions,
    typename SystemVerilogRecords, typename VhdlRecords>
auto find_language_record(
    const std::span<const Identity> identities,
    const Positions positions,
    const bool use_indexes,
    const auto id,
    SystemVerilogRecords&& systemverilog_records,
    VhdlRecords&& vhdl_records) noexcept
{
    using SystemVerilogSpan = decltype(systemverilog_records());
    using VhdlSpan = decltype(vhdl_records());
    using SystemVerilogRecord =
        std::remove_const_t<typename SystemVerilogSpan::element_type>;
    using VhdlRecord =
        std::remove_const_t<typename VhdlSpan::element_type>;
    using View = CompiledLanguageView<SystemVerilogRecord, VhdlRecord>;

    if (!id.valid() || id.value() >= identities.size()
        || identities[id.value()].id != id) {
        return std::optional<View> { };
    }
    if (use_indexes && id.value() < positions.size()) {
        const auto& indexed = positions[id.value()];
        if (indexed.language == systemverilog_record_language) {
            const auto records = systemverilog_records();
            if (indexed.position < records.size()
                && records[indexed.position].id == id) {
                return std::optional<View> {
                    View { &records[indexed.position], nullptr } };
            }
            return std::optional<View> { };
        }
        if (indexed.language == vhdl_record_language) {
            const auto records = vhdl_records();
            if (indexed.position < records.size()
                && records[indexed.position].id == id) {
                return std::optional<View> {
                    View { nullptr, &records[indexed.position] } };
            }
            return std::optional<View> { };
        }
        return std::optional<View> { };
    }

    const auto systemverilog = systemverilog_records();
    const auto vhdl = vhdl_records();
    const auto* systemverilog_record = find_unique_by_id(systemverilog, id);
    const auto* vhdl_record = find_unique_by_id(vhdl, id);
    if ((systemverilog_record != nullptr) == (vhdl_record != nullptr)) {
        return std::optional<View> { };
    }
    return std::optional<View> {
        View { systemverilog_record, vhdl_record } };
}

std::optional<UnitKind> semantic_kind(const sv::UnitKind kind) noexcept
{
    switch (kind) {
    case sv::UnitKind::module:
        return UnitKind::verilog_module;
    case sv::UnitKind::package:
        return UnitKind::systemverilog_package;
    case sv::UnitKind::interface:
        return UnitKind::systemverilog_interface;
    case sv::UnitKind::program:
        return UnitKind::systemverilog_program;
    case sv::UnitKind::configuration:
        return UnitKind::systemverilog_configuration;
    case sv::UnitKind::bind:
        return UnitKind::systemverilog_bind;
    case sv::UnitKind::compilation_unit:
        return UnitKind::systemverilog_compilation_unit;
    }
    return std::nullopt;
}

std::optional<UnitKind> semantic_kind(const vhdl::UnitKind kind) noexcept
{
    switch (kind) {
    case vhdl::UnitKind::entity:
        return UnitKind::vhdl_entity;
    case vhdl::UnitKind::architecture:
        return UnitKind::vhdl_architecture;
    case vhdl::UnitKind::configuration:
        return UnitKind::vhdl_configuration;
    case vhdl::UnitKind::package:
        return UnitKind::vhdl_package;
    case vhdl::UnitKind::context:
        return UnitKind::vhdl_context;
    case vhdl::UnitKind::psl_verification_unit:
        return UnitKind::vhdl_psl_verification_unit;
    }
    return std::nullopt;
}

bool same_identity(const Unit& identity, const sv::Unit& unit) noexcept
{
    return identity.id == unit.id
        && identity.scope == unit.scope
        && semantic_kind(unit.kind) == identity.kind
        && normalized_library(identity.library)
            == normalized_library(unit.library)
        && identity.name == unit.name
        && identity.secondary_name.empty()
        && identity.source == unit.source
        && identity.origin == unit.origin;
}

bool same_identity(const Unit& identity, const vhdl::Unit& unit) noexcept
{
    return identity.id == unit.id
        && identity.scope == unit.scope
        && semantic_kind(unit.kind) == identity.kind
        && normalized_library(identity.library)
            == normalized_library(unit.library)
        && identity.name == unit.name
        && identity.secondary_name == unit.primary_name
        && identity.source == unit.source
        && identity.origin == unit.origin;
}

bool language_matches(
    const Language requested, const Language actual) noexcept
{
    return requested == actual;
}

bool lookup_name_matches(const Unit& unit, const std::string_view name,
    const std::string_view secondary_name) noexcept
{
    if (unit.kind == UnitKind::vhdl_architecture) {
        return unit.secondary_name == name && unit.name == secondary_name;
    }
    return unit.name == name && unit.secondary_name == secondary_name;
}

bool lookup_identity_matches(const Unit& unit, const UnitKind kind,
    const std::string_view library, const std::string_view name,
    const std::string_view secondary_name) noexcept
{
    return unit.kind == kind
        && normalized_library(unit.library) == normalized_library(library)
        && lookup_name_matches(unit, name, secondary_name);
}

template <typename HirInstance>
std::vector<std::optional<const HirInstance*>> index_instances(
    const std::vector<HirInstance>& instances,
    const std::size_t identity_count)
{
    std::vector<std::optional<const HirInstance*>> result(identity_count);
    for (const auto& instance : instances) {
        if (!instance.id.valid() || instance.id.value() >= result.size()) {
            continue;
        }
        auto& indexed = result[instance.id.value()];
        if (indexed.has_value()) {
            indexed = nullptr;
        } else {
            indexed = &instance;
        }
    }
    return result;
}

std::string claim_systemverilog_instance(
    const CompiledDesign& design,
    const InstanceId id,
    const ScopeId scope,
    const std::vector<std::optional<const sv::Instance*>>& instances,
    std::vector<std::size_t>& claims)
{
    if (!id.valid() || id.value() >= claims.size()) {
        return "SystemVerilog instance owner contains an out-of-range "
               "InstanceId";
    }
    const auto* instance = instances[id.value()].value_or(nullptr);
    if (instance == nullptr) {
        return "SystemVerilog instance owner references a missing or "
               "duplicate HIR instance ID "
            + std::to_string(id.value());
    }
    if (instance->scope != scope
        || id.value() >= design.semantics.instances().size()
        || design.semantics.instances()[id.value()].scope != scope) {
        return "SystemVerilog instance ID " + std::to_string(id.value())
            + " is claimed by a foreign unit or generate scope";
    }
    if (++claims[id.value()] != 1U) {
        return "SystemVerilog instance ID " + std::to_string(id.value())
            + " is claimed more than once";
    }
    return { };
}

bool valid_scope_owner(
    const CompiledDesign& design,
    const ScopeId scope,
    const UnitId unit,
    const std::optional<ScopeId> parent)
{
    if (!scope.valid() || scope.value() >= design.semantics.scopes().size()) {
        return false;
    }
    const auto& record = design.semantics.scopes()[scope.value()];
    return record.unit == unit && record.parent == parent;
}

std::string claim_vhdl_instance(
    const CompiledDesign& design,
    const InstanceId id,
    const ScopeId scope,
    const std::vector<std::optional<const vhdl::Instance*>>& instances,
    std::vector<std::size_t>& claims)
{
    if (!id.valid() || id.value() >= claims.size()) {
        return "VHDL instance owner contains an out-of-range InstanceId";
    }
    const auto* instance = instances[id.value()].value_or(nullptr);
    if (instance == nullptr) {
        return "VHDL instance owner references a missing or duplicate HIR "
               "instance ID "
            + std::to_string(id.value());
    }
    if (instance->scope != scope
        || id.value() >= design.semantics.instances().size()
        || design.semantics.instances()[id.value()].scope != scope) {
        return "VHDL instance ID " + std::to_string(id.value())
            + " is claimed by a foreign unit or generate scope";
    }
    if (++claims[id.value()] != 1U) {
        return "VHDL instance ID " + std::to_string(id.value())
            + " is claimed more than once";
    }
    return { };
}

std::string claim_systemverilog_generate_instances(
    const CompiledDesign& design,
    const UnitId unit,
    const ScopeId parent,
    const sv::GenerateRegion& region,
    const std::vector<std::optional<const sv::Instance*>>& instances,
    std::vector<std::size_t>& claims)
{
    // An unscoped generate wrapper shares its enclosing scope. Named and
    // nested generate blocks own a child scope.
    if (region.scope != parent
        && !valid_scope_owner(design, region.scope, unit, parent)) {
        return "SystemVerilog generate region has a foreign scope owner";
    }
    for (const auto id : region.instances) {
        if (auto error = claim_systemverilog_instance(
                design, id, region.scope, instances, claims);
            !error.empty()) {
            return error;
        }
    }
    for (const auto& nested : region.nested) {
        // Conditional and selection alternatives are represented beneath the
        // selector region so selection remains deterministic, but their
        // language scopes are siblings of the selected branch. Preserve that
        // source-language ownership instead of requiring an artificial scope
        // nesting relationship.
        auto nested_parent = region.scope;
        if (nested.scope.valid()
            && nested.scope != region.scope
            && nested.scope.value() < design.semantics.scopes().size()
            && design.semantics.scopes()[nested.scope.value()].parent
                == parent) {
            nested_parent = parent;
        }
        if (auto error = claim_systemverilog_generate_instances(
                design, unit, nested_parent, nested, instances, claims);
            !error.empty()) {
            return error;
        }
    }
    return { };
}

std::string systemverilog_instance_ownership_error(
    const CompiledDesign& design)
{
    std::vector<std::size_t> claims(design.semantics.instances().size());
    const auto instances = index_instances(
        design.systemverilog_hir.instances(), claims.size());
    for (const auto& unit : design.systemverilog_hir.units()) {
        if (!unit.scope.valid()
            || unit.scope.value() >= design.semantics.scopes().size()
            || design.semantics.scopes()[unit.scope.value()].unit != unit.id) {
            return "SystemVerilog unit has a foreign semantic scope owner";
        }
        for (const auto id : unit.instances) {
            if (auto error = claim_systemverilog_instance(
                    design, id, unit.scope, instances, claims);
                !error.empty()) {
                return error;
            }
        }
        for (const auto& bind : unit.binds) {
            for (const auto id : bind.instances) {
                if (auto error = claim_systemverilog_instance(
                        design, id, unit.scope, instances, claims);
                    !error.empty()) {
                    return error;
                }
            }
        }
        for (const auto& generate : unit.generates) {
            if (auto error = claim_systemverilog_generate_instances(
                    design, unit.id, unit.scope, generate,
                    instances, claims);
                !error.empty()) {
                return error;
            }
        }
    }
    for (const auto& instance : design.systemverilog_hir.instances()) {
        if (!instance.id.valid()
            || instance.id.value() >= claims.size()
            || claims[instance.id.value()] != 1U) {
            return "SystemVerilog instance ID "
                + std::to_string(instance.id.value())
                + " is not claimed exactly once by a unit, bind, or generate region";
        }
    }
    return { };
}

std::string claim_vhdl_generate_instances(
    const CompiledDesign& design,
    const UnitId unit,
    const ScopeId parent,
    const vhdl::GenerateRegion& region,
    const std::vector<std::optional<const vhdl::Instance*>>& instances,
    std::vector<std::size_t>& claims)
{
    if (!valid_scope_owner(design, region.scope, unit, parent)) {
        return "VHDL generate region has a foreign scope owner";
    }
    for (const auto id : region.instances) {
        if (auto error = claim_vhdl_instance(
                design, id, region.scope, instances, claims);
            !error.empty()) {
            return error;
        }
    }
    for (const auto& nested : region.nested) {
        if (auto error = claim_vhdl_generate_instances(
                design, unit, region.scope, nested, instances, claims);
            !error.empty()) {
            return error;
        }
    }
    return { };
}

} // namespace

std::size_t CompiledDesign::LookupIndexContent::VhdlIdentifierHash::operator()(
    const std::string_view value) const noexcept
{
    return hash_vhdl_identifier(value);
}

bool CompiledDesign::LookupIndexContent::VhdlIdentifierEqual::operator()(
    const std::string_view left, const std::string_view right) const noexcept
{
    return same_vhdl_identifier(left, right);
}

std::optional<VhdlDeclarationIdentity> parse_vhdl_declaration_identity(
    const std::string_view spelling)
{
    const auto last_colon = spelling.rfind(':');
    if (last_colon == std::string_view::npos || last_colon == 0U) {
        return std::nullopt;
    }
    const auto offset_colon = spelling.rfind(':', last_colon - 1U);
    if (offset_colon == std::string_view::npos
        || offset_colon + 1U >= last_colon) {
        return std::nullopt;
    }
    auto position = spelling.substr(
        offset_colon + 1U, last_colon - offset_colon - 1U);
    VhdlDeclarationIdentity identity;
    if (const auto at = position.find('@'); at != std::string_view::npos) {
        identity.instance = position.substr(at + 1U);
        position = position.substr(0U, at);
    }
    const auto parsed = std::from_chars(
        position.data(), position.data() + position.size(), identity.offset);
    if (parsed.ec != std::errc { }
        || parsed.ptr != position.data() + position.size()) {
        return std::nullopt;
    }
    identity.source = spelling.substr(0U, offset_colon);
    identity.name = spelling.substr(last_colon + 1U);
    return identity;
}

bool vhdl_type_in_identity_unit(const CompiledDesign& design,
    const vhdl::TypeDefinition& type, const VhdlDeclarationIdentity& identity)
{
    const auto* declaration
        = design.vhdl_hir.find_declaration(type.declaration);
    const auto* scope = declaration != nullptr
        ? design.find_scope(declaration->scope)
        : nullptr;
    const auto unit = scope != nullptr ? design.find_unit(scope->unit)
                                       : std::nullopt;
    if (!unit || unit->vhdl == nullptr) {
        return false;
    }
    const auto& owner = *unit->vhdl;
    if (!identity.instance.empty()) {
        return support::same_vhdl_identifier(owner.name, identity.instance)
            || support::same_vhdl_identifier(
                owner.primary_name, identity.instance);
    }
    const auto& spans = design.semantics.source_spans();
    if (!owner.source.valid() || owner.source.value() >= spans.size()) {
        return false;
    }
    const auto& text = spans[owner.source.value()];
    return text.begin.offset <= identity.offset
        && identity.offset < text.end.offset;
}

VhdlIdentityTypeSelection select_vhdl_identity_type(
    const CompiledDesign& design,
    const std::span<const vhdl::TypeDefinition* const> named,
    const VhdlDeclarationIdentity& identity)
{
    using Status = VhdlIdentityTypeSelection::Status;
    const auto& spans = design.semantics.source_spans();
    std::vector<const vhdl::TypeDefinition*> declared;
    std::vector<const vhdl::TypeDefinition*> relocated;
    for (const auto* type : named) {
        if (type == nullptr || !type->source.valid()
            || type->source.value() >= spans.size()) {
            continue;
        }
        const auto& source = spans[type->source.value()];
        const auto known = [&](const vhdl::TypeDefinition* existing) {
            return existing->id == type->id;
        };
        if (source.begin.offset != identity.offset
            || std::ranges::any_of(declared, known)
            || std::ranges::any_of(relocated, known)) {
            continue;
        }
        if (source.logical_name == identity.source) {
            declared.push_back(type);
        } else if (!identity.instance.empty()) {
            relocated.push_back(type);
        }
    }
    // A loaded design names its sources by their relocated copies while an
    // instance identity keeps the analysed name; the instance's unit still
    // selects the declaration.
    const auto in_unit = [&](std::vector<const vhdl::TypeDefinition*> types) {
        std::erase_if(types, [&](const vhdl::TypeDefinition* type) {
            return !vhdl_type_in_identity_unit(design, *type, identity);
        });
        return types;
    };
    if (declared.empty()) {
        const auto selected = in_unit(std::move(relocated));
        return selected.size() == 1U
            ? VhdlIdentityTypeSelection { Status::unique,
                  selected.front()->id }
            : VhdlIdentityTypeSelection { };
    }
    if (declared.size() == 1U) {
        // Without a matching unit the one declaration at the position is
        // still the identity's.
        return { Status::unique, declared.front()->id };
    }
    const auto selected = in_unit(std::move(declared));
    return selected.size() == 1U
        ? VhdlIdentityTypeSelection { Status::unique, selected.front()->id }
        : VhdlIdentityTypeSelection { Status::ambiguous, { } };
}

std::string vhdl_instance_ownership_error(const CompiledDesign& design)
{
    std::vector<std::size_t> claims(design.semantics.instances().size());
    const auto instances = index_instances(
        design.vhdl_hir.instances(), claims.size());
    for (const auto& unit : design.vhdl_hir.units()) {
        if (!unit.scope.valid()
            || unit.scope.value() >= design.semantics.scopes().size()
            || design.semantics.scopes()[unit.scope.value()].unit != unit.id) {
            return "VHDL unit has a foreign semantic scope owner";
        }
        for (const auto id : unit.instances) {
            if (auto error = claim_vhdl_instance(
                    design, id, unit.scope, instances, claims);
                !error.empty()) {
                return error;
            }
        }
        for (const auto& generate : unit.generates) {
            if (auto error = claim_vhdl_generate_instances(
                    design, unit.id, unit.scope, generate,
                    instances, claims);
                !error.empty()) {
                return error;
            }
        }
    }
    for (const auto& instance : design.vhdl_hir.instances()) {
        if (!instance.id.valid()
            || instance.id.value() >= claims.size()
            || claims[instance.id.value()] != 1U) {
            return "VHDL instance ID "
                + std::to_string(instance.id.value())
                + " is not claimed exactly once by a unit or generate region";
        }
    }
    return { };
}

CompiledDesign::CompiledDesign(Model semantic_model, sv::Hir systemverilog,
    vhdl::Hir vhdl, std::vector<CompiledDependency> dependencies,
    std::vector<CompiledReference> references)
    : semantics { std::move(semantic_model) }
    , systemverilog_hir { std::move(systemverilog) }
    , vhdl_hir { std::move(vhdl) }
    , dependencies_ { std::move(dependencies) }
    , references_ { std::move(references) }
{
    refresh_lookup_indexes();
}

CompiledDesign::CompiledDesign(const CompiledDesign& other)
    : semantics { other.semantics }
    , systemverilog_hir { other.systemverilog_hir }
    , vhdl_hir { other.vhdl_hir }
    , dependencies_ { other.dependencies_ }
    , references_ { other.references_ }
    , vhdl_analysis_order_ { other.vhdl_analysis_order_ }
{
    refresh_lookup_indexes();
}

CompiledDesign::CompiledDesign(CompiledDesign&& other)
    // Moved tables keep their storage, so current indexes move with them.
    // Indexes whose tables were replaced are dropped first: their string
    // keys may name freed storage, and moving a hash table re-hashes its
    // first key.
    : semantics { [&other]() -> Model&& {
          if (!other.lookup_indexes_current()) {
              other.lookup_indexes_ = LookupIndexes { };
          }
          return std::move(other.semantics);
      }() }
    , systemverilog_hir { std::move(other.systemverilog_hir) }
    , vhdl_hir { std::move(other.vhdl_hir) }
    , dependencies_ { std::move(other.dependencies_) }
    , references_ { std::move(other.references_) }
    , vhdl_analysis_order_ { std::move(other.vhdl_analysis_order_) }
    , lookup_indexes_ { std::move(other.lookup_indexes_) }
{
    lookup_indexes_.owner = this;
    other.lookup_indexes_.initialized = false;
    other.lookup_indexes_.owner = nullptr;
    other.unit_identity_index_ = UnitIdentityIndex { };
    other.stale_lookup_indexes_.clear();
}

CompiledDesign& CompiledDesign::operator=(const CompiledDesign& other)
{
    if (this == &other) {
        return *this;
    }
    CompiledDesign copy { other };
    *this = std::move(copy);
    return *this;
}

CompiledDesign& CompiledDesign::operator=(CompiledDesign&& other)
{
    if (this == &other) {
        return *this;
    }
    // Moved tables keep their storage, so current indexes move with them
    // (stale ones are dropped first, as in the move constructor).
    if (!other.lookup_indexes_current()) {
        other.lookup_indexes_ = LookupIndexes { };
    }
    lookup_indexes_ = LookupIndexes { };
    semantics = std::move(other.semantics);
    systemverilog_hir = std::move(other.systemverilog_hir);
    vhdl_hir = std::move(other.vhdl_hir);
    dependencies_ = std::move(other.dependencies_);
    references_ = std::move(other.references_);
    vhdl_analysis_order_ = std::move(other.vhdl_analysis_order_);
    lookup_indexes_ = std::move(other.lookup_indexes_);
    lookup_indexes_.owner = this;
    other.lookup_indexes_.initialized = false;
    other.lookup_indexes_.owner = nullptr;
    // A reused allocation must never pass as the indexed storage.
    unit_identity_index_ = UnitIdentityIndex { };
    other.unit_identity_index_ = UnitIdentityIndex { };
    stale_lookup_indexes_.clear();
    other.stale_lookup_indexes_.clear();
    return *this;
}

namespace {

std::pair<const void*, std::size_t> vhdl_table_storage(
    const vhdl::Hir& hir, const vhdl::HirTable table) noexcept
{
    const auto storage = [](const auto& records) {
        return std::pair<const void*, std::size_t> {
            records.data(), records.size() };
    };
    switch (table) {
    case vhdl::HirTable::units: return storage(hir.units());
    case vhdl::HirTable::declarations: return storage(hir.declarations());
    case vhdl::HirTable::types: return storage(hir.types());
    case vhdl::HirTable::overload_sets: return storage(hir.overload_sets());
    case vhdl::HirTable::expressions: return storage(hir.expressions());
    case vhdl::HirTable::statements: return storage(hir.statements());
    case vhdl::HirTable::processes: return storage(hir.processes());
    case vhdl::HirTable::instances: return storage(hir.instances());
    case vhdl::HirTable::count_: break;
    }
    return { };
}

} // namespace

std::array<const void*, CompiledDesign::LookupIndexes::systemverilog_table_count>
CompiledDesign::systemverilog_table_storage_data() const noexcept
{
    return { systemverilog_hir.units().data(),
        systemverilog_hir.declarations().data(),
        systemverilog_hir.statements().data(),
        systemverilog_hir.processes().data(),
        systemverilog_hir.types().data(),
        systemverilog_hir.expressions().data(),
        systemverilog_hir.classes().data(),
        systemverilog_hir.udps().data(),
        systemverilog_hir.instances().data() };
}

std::array<std::size_t, CompiledDesign::LookupIndexes::systemverilog_table_count>
CompiledDesign::systemverilog_table_storage_sizes() const noexcept
{
    return { systemverilog_hir.units().size(),
        systemverilog_hir.declarations().size(),
        systemverilog_hir.statements().size(),
        systemverilog_hir.processes().size(),
        systemverilog_hir.types().size(),
        systemverilog_hir.expressions().size(),
        systemverilog_hir.classes().size(),
        systemverilog_hir.udps().size(),
        systemverilog_hir.instances().size() };
}

// Gate BD2 E1 (V8): indexes stay current while the tables they derive from
// keep their storage and size and no writer reported a key change in place
// (Hir::note_structure_changed). In-place writes of other fields (analysis
// results) leave them current; FSIM_VERIFY_LOOKUP_INDEXES cross-checks that
// contract against a fresh build (indexes_for).
bool CompiledDesign::structure_current(const LookupIndexes& indexes,
    const std::span<const vhdl::HirTable> tables) const noexcept
{
    if (!indexes.initialized || indexes.owner != this
        || indexes.systemverilog_structure_generation
            != systemverilog_hir.structure_generation()
        || indexes.vhdl_structure_generation != vhdl_hir.structure_generation()
        || indexes.systemverilog_table_data != systemverilog_table_storage_data()
        || indexes.systemverilog_table_sizes
            != systemverilog_table_storage_sizes()
        || indexes.model_table_data != model_table_storage_data()
        || indexes.model_table_sizes != model_table_storage_sizes()) {
        return false;
    }
    for (const auto table : tables) {
        const auto index = static_cast<std::size_t>(table);
        const auto [data, size] = vhdl_table_storage(vhdl_hir, table);
        if (indexes.vhdl_table_data[index] != data
            || indexes.vhdl_table_sizes[index] != size) {
            return false;
        }
    }
    return true;
}

// The former rule (any mutable access invalidates): the verify-mode
// cross-check compares indexes the new rule keeps against a fresh build
// whenever this one would have rebuilt them.
bool CompiledDesign::revisions_current(const LookupIndexes& indexes,
    const std::span<const vhdl::HirTable> tables) const noexcept
{
    if (indexes.systemverilog_revision != systemverilog_hir.revision()) {
        return false;
    }
    for (const auto table : tables) {
        const auto index = static_cast<std::size_t>(table);
        if (indexes.vhdl_table_revisions[index] != vhdl_hir.revision(table)) {
            return false;
        }
    }
    return true;
}

bool CompiledDesign::systemverilog_current() const noexcept
{
    return structure_current(lookup_indexes_, { });
}

bool CompiledDesign::vhdl_tables_current(
    const std::initializer_list<vhdl::HirTable> tables) const noexcept
{
    return structure_current(lookup_indexes_,
        std::span<const vhdl::HirTable> { tables.begin(), tables.size() });
}

bool CompiledDesign::lookup_indexes_current() const noexcept
{
    static constexpr auto all = [] {
        std::array<vhdl::HirTable, LookupIndexes::vhdl_table_count> tables { };
        for (std::size_t index { }; index < tables.size(); ++index) {
            tables[index] = static_cast<vhdl::HirTable>(index);
        }
        return tables;
    }();
    return structure_current(lookup_indexes_, std::span<const vhdl::HirTable> { all });
}

CompiledDesign::LookupIndexes CompiledDesign::build_lookup_indexes() const
{
    LookupIndexes rebuilt;
    const auto build = [](RecordPositions& positions,
                           const std::size_t identity_count,
                           const auto& systemverilog_records,
                           const auto& vhdl_records) {
        positions.records.assign(identity_count, RecordPositions::Record { });
        index_record_language(positions.records, systemverilog_records, 0U,
            systemverilog_record_language);
        index_record_language(
            positions.records, vhdl_records, 0U, vhdl_record_language);
        positions.built = true;
        positions.systemverilog_size = systemverilog_records.size();
        positions.vhdl_size = vhdl_records.size();
        positions.full_systemverilog_data = systemverilog_records.data();
        positions.full_vhdl_data = vhdl_records.data();
    };

    build(rebuilt.units, semantics.units().size(),
        systemverilog_hir.units(), vhdl_hir.units());
    // Primary units by (kind, library, name); a key held by two units
    // selects none (as the former search did).
    for (const auto& candidate : vhdl_hir.units()) {
        if (auto key = primary_vhdl_unit_key_as_primary(candidate)) {
            auto& entry = rebuilt.vhdl_primary_units_by_key[std::move(*key)];
            entry.first = &candidate;
            ++entry.second;
        }
    }
    rebuilt.vhdl_wide_integer = std::ranges::any_of(vhdl_hir.units(),
        [](const vhdl::Unit& unit) { return unit.standard == "2019"; });
    build(rebuilt.declarations, semantics.declarations().size(),
        systemverilog_hir.declarations(), vhdl_hir.declarations());
    build(rebuilt.types, semantics.types().size(),
        systemverilog_hir.types(), vhdl_hir.types());
    build(rebuilt.expressions, semantics.expression_identities().size(),
        systemverilog_hir.expressions(), vhdl_hir.expressions());
    build(rebuilt.statements, semantics.statement_identities().size(),
        systemverilog_hir.statements(), vhdl_hir.statements());
    build(rebuilt.processes, semantics.process_identities().size(),
        systemverilog_hir.processes(), vhdl_hir.processes());
    build(rebuilt.instances, semantics.instances().size(),
        systemverilog_hir.instances(), vhdl_hir.instances());
    rebuilt.systemverilog_declarations_by_scope.resize(
        semantics.scopes().size());
    rebuilt.systemverilog_declarations_by_scope_and_name.resize(
        semantics.scopes().size());
    for (const auto& declaration : systemverilog_hir.declarations()) {
        if (!declaration.scope.valid()) {
            rebuilt.systemverilog_unscoped_declarations.push_back(declaration.id);
            rebuilt.systemverilog_unscoped_declarations_by_name[declaration.name]
                .push_back(declaration.id);
            continue;
        }
        // A scope the model does not hold (yet) keeps its declarations too.
        if (declaration.scope.value()
            >= rebuilt.systemverilog_declarations_by_scope.size()) {
            rebuilt.systemverilog_declarations_by_scope.resize(
                declaration.scope.value() + 1U);
            rebuilt.systemverilog_declarations_by_scope_and_name.resize(
                declaration.scope.value() + 1U);
        }
        rebuilt.systemverilog_declarations_by_scope[
            declaration.scope.value()].push_back(declaration.id);
        rebuilt.systemverilog_declarations_by_scope_and_name[
            declaration.scope.value()][declaration.name]
                .push_back(declaration.id);
    }
    {
        std::unordered_map<std::uint32_t, ScopeId> process_scopes;
        for (const auto& process : systemverilog_hir.processes()) {
            process_scopes.try_emplace(process.id.value(), process.scope);
        }
        std::unordered_map<std::uint32_t, std::size_t> region_scopes;
        std::unordered_set<std::uint32_t> process_opened;
        std::vector<const sv::GenerateRegion*> path;
        const auto visit = [&](const auto& self, const UnitId unit,
                               const sv::GenerateRegion& region) -> void {
            path.push_back(&region);
            std::vector<DeclarationId> held { region.declarations };
            if (region.declaration.valid()) {
                held.push_back(region.declaration);
            }
            std::ranges::sort(held);
            const auto [end, last] = std::ranges::unique(held);
            held.erase(end, last);
            for (const auto declaration : held) {
                rebuilt.systemverilog_generate_paths[declaration.value()]
                    .push_back({ unit, path });
            }
            ++region_scopes[region.scope.value()];
            if (region.kind == sv::GenerateKind::iterative) {
                rebuilt.systemverilog_scope_genvars[region.scope.value()]
                    .push_back({ unit, region.iterator });
                for (const auto process : region.processes) {
                    const auto found = process_scopes.find(process.value());
                    if (found == process_scopes.end()) {
                        continue;
                    }
                    process_opened.insert(found->second.value());
                    rebuilt.systemverilog_scope_genvars[
                        found->second.value()]
                        .push_back({ unit, region.iterator });
                }
            }
            for (const auto& nested : region.nested) {
                self(self, unit, nested);
            }
            path.pop_back();
        };
        for (const auto& unit : systemverilog_hir.units()) {
            for (const auto& region : unit.generates) {
                visit(visit, unit.id, region);
            }
        }
        for (const auto& [scope, count] : region_scopes) {
            if (count > 1U || process_opened.contains(scope)) {
                rebuilt.systemverilog_genvar_unordered_scopes.insert(scope);
            }
        }
    }
    {
        // The compilation-unit packages by library and compilation unit; a key
        // with more than one package selects none.
        std::unordered_map<std::string, std::pair<const sv::Unit*, std::size_t>>
            packages;
        const auto key = [](const sv::Unit& unit) {
            auto result = std::string {
                support::normalized_library(unit.library) };
            result.push_back('\0');
            result += unit.compilation_unit_identity;
            return result;
        };
        for (const auto& unit : systemverilog_hir.units()) {
            if (unit.kind == sv::UnitKind::package
                && unit.compilation_unit_package) {
                auto& entry = packages[key(unit)];
                entry.first = &unit;
                ++entry.second;
            }
        }
        rebuilt.systemverilog_compilation_unit_packages.assign(
            semantics.units().size(), nullptr);
        for (const auto& unit : systemverilog_hir.units()) {
            const auto owner_has_compilation_unit_scope
                = unit.kind == sv::UnitKind::compilation_unit
                || unit.kind == sv::UnitKind::module
                || unit.kind == sv::UnitKind::interface
                || unit.kind == sv::UnitKind::program;
            if (!owner_has_compilation_unit_scope
                || unit.compilation_unit_identity.empty() || !unit.id.valid()
                || unit.id.value()
                    >= rebuilt.systemverilog_compilation_unit_packages
                           .size()) {
                continue;
            }
            const auto found = packages.find(key(unit));
            if (found != packages.end() && found->second.second == 1U) {
                rebuilt.systemverilog_compilation_unit_packages[
                    unit.id.value()] = found->second.first;
            }
        }
    }
    rebuilt.systemverilog_import_statements_by_scope.resize(
        semantics.scopes().size());
    const auto& statements = systemverilog_hir.statements();
    for (std::size_t position { }; position < statements.size(); ++position) {
        const auto& scope = statements[position].nested_scope;
        if (statements[position].imports.empty() || !scope
            || !scope->valid()
            || scope->value()
                >= rebuilt.systemverilog_import_statements_by_scope.size()) {
            continue;
        }
        rebuilt.systemverilog_import_statements_by_scope[scope->value()]
            .push_back(static_cast<std::uint32_t>(position));
    }
    rebuilt.vhdl_declarations_by_scope.resize(semantics.scopes().size());
    rebuilt.vhdl_declarations_by_scope_and_name.resize(
        semantics.scopes().size());
    for (const auto& declaration : vhdl_hir.declarations()) {
        if (declaration.form == vhdl::DeclarationForm::type
            || declaration.form == vhdl::DeclarationForm::subtype
            || declaration.form
                == vhdl::DeclarationForm::generic_type) {
            rebuilt.vhdl_type_declarations_by_name[declaration.name]
                .push_back(declaration.id);
        }
        if (!declaration.scope.valid()) {
            rebuilt.vhdl_unscoped_declarations.push_back(declaration.id);
            rebuilt.vhdl_unscoped_declarations_by_name[declaration.name]
                .push_back(declaration.id);
            continue;
        }
        // A scope the model does not hold (yet) keeps its declarations too.
        if (declaration.scope.value()
            >= rebuilt.vhdl_declarations_by_scope.size()) {
            rebuilt.vhdl_declarations_by_scope.resize(
                declaration.scope.value() + 1U);
            rebuilt.vhdl_declarations_by_scope_and_name.resize(
                declaration.scope.value() + 1U);
        }
        const auto scope_index = declaration.scope.value();
        rebuilt.vhdl_declarations_by_scope[scope_index]
            .push_back(declaration.id);
        rebuilt.vhdl_declarations_by_scope_and_name[scope_index]
            [declaration.name]
                .push_back(declaration.id);
    }
    const auto& vhdl_types = vhdl_hir.types();
    for (std::size_t position { }; position < vhdl_types.size(); ++position) {
        const auto& type = vhdl_types[position];
        const auto type_position = static_cast<std::uint32_t>(position);
        rebuilt.vhdl_type_positions_by_name[type.name].push_back(type_position);
        for (std::size_t member { };
             member < type.enumeration_literals.size(); ++member) {
            const auto& literal = type.enumeration_literals[member];
            const CompiledVhdlTypeMemberIndexEntry entry {
                type_position, static_cast<std::uint32_t>(member)
            };
            if (literal.declaration.valid()) {
                rebuilt.vhdl_enumeration_literals_by_declaration
                    [literal.declaration.value()].push_back(entry);
            }
            rebuilt.vhdl_enumeration_literals_by_spelling[literal.spelling]
                .push_back(entry);
        }
        for (std::size_t member { }; member < type.physical_units.size();
             ++member) {
            const auto& unit = type.physical_units[member];
            const CompiledVhdlTypeMemberIndexEntry entry {
                type_position, static_cast<std::uint32_t>(member)
            };
            if (unit.declaration.valid()) {
                rebuilt.vhdl_physical_units_by_declaration
                    [unit.declaration.value()].push_back(entry);
            }
            rebuilt.vhdl_physical_units_by_name[unit.name].push_back(entry);
        }
    }
    rebuilt.vhdl_unit_items.resize(semantics.units().size());
    {
        const auto& scopes = semantics.scopes();
        const auto unit_items = [&](const ScopeId scope)
            -> CompiledVhdlUnitItems* {
            if (!scope.valid() || scope.value() >= scopes.size()) {
                return nullptr;
            }
            const auto unit = scopes[scope.value()].unit;
            return unit.valid() && unit.value() < rebuilt.vhdl_unit_items.size()
                ? &rebuilt.vhdl_unit_items[unit.value()]
                : nullptr;
        };
        const auto add = [&](const auto positions, const auto& collection,
                             const auto scope_of) {
            for (std::uint32_t position { };
                 position < collection.size(); ++position) {
                if (auto* items = unit_items(scope_of(collection[position]))) {
                    (items->*positions).push_back(position);
                }
            }
        };
        const auto scope = [](const auto& item) { return item.scope; };
        add(&CompiledVhdlUnitItems::declarations, vhdl_hir.declarations(),
            scope);
        add(&CompiledVhdlUnitItems::expressions, vhdl_hir.expressions(),
            scope);
        add(&CompiledVhdlUnitItems::statements, vhdl_hir.statements(),
            scope);
        add(&CompiledVhdlUnitItems::processes, vhdl_hir.processes(), scope);
        add(&CompiledVhdlUnitItems::instances, vhdl_hir.instances(), scope);
        std::unordered_map<std::uint32_t, ScopeId> declaration_scopes;
        for (const auto& declaration : vhdl_hir.declarations()) {
            declaration_scopes.try_emplace(
                declaration.id.value(), declaration.scope);
        }
        add(&CompiledVhdlUnitItems::types, vhdl_hir.types(),
            [&](const vhdl::TypeDefinition& type) {
                const auto found
                    = declaration_scopes.find(type.declaration.value());
                return found == declaration_scopes.end() ? ScopeId { }
                                                         : found->second;
            });
    }
    rebuilt.vhdl_imports_by_unit.resize(semantics.units().size());
    std::vector<std::vector<const CompiledReference*>>
        package_references_by_owner(rebuilt.vhdl_imports_by_unit.size());
    for (const auto& reference : references_) {
        if (reference.kind != CompiledReferenceKind::package
            || !reference.owner.valid()
            || reference.owner.value() >= package_references_by_owner.size()) {
            continue;
        }
        package_references_by_owner[reference.owner.value()].push_back(
            &reference);
    }
    for (const auto& unit : vhdl_hir.units()) {
        if (!unit.id.valid()
            || unit.id.value() >= rebuilt.vhdl_imports_by_unit.size()) {
            continue;
        }
        auto& imports = rebuilt.vhdl_imports_by_unit[unit.id.value()];
        for (const auto* reference :
             package_references_by_owner[unit.id.value()]) {
            for (const auto& item : unit.context) {
                if (item.kind != vhdl::ContextKind::use_clause) {
                    continue;
                }
                for (const auto& selected : item.selected_names) {
                    const auto parts = support::split_vhdl_selected_name(
                        vhdl_spelling(selected));
                    if (parts.size() != 2U && parts.size() != 3U) {
                        continue;
                    }
                    const bool library_prefix
                        = vhdl::use_name_has_library_prefix(
                            unit, parts.size(), parts.front());
                    const auto specified_library = library_prefix
                        ? std::string_view { parts.front() }
                        : normalized_library(unit.library);
                    const auto library = same_vhdl_identifier(
                            specified_library, "work")
                        ? normalized_library(unit.library)
                        : specified_library;
                    const auto package = library_prefix
                        ? std::string_view { parts[1] }
                        : std::string_view { parts.front() };
                    if (!same_vhdl_identifier(
                            library, reference->library)
                        || !same_vhdl_identifier(
                            package, reference->name)) {
                        continue;
                    }
                    CompiledVhdlImport imported {
                        canonical_vhdl_identifier(reference->library),
                        canonical_vhdl_identifier(reference->name),
                        canonical_vhdl_identifier(parts.back()),
                    };
                    const auto duplicate = std::ranges::find_if(
                        imports,
                        [&](const CompiledVhdlImport& item) {
                            return item.library == imported.library
                                && item.package == imported.package
                                && item.member == imported.member;
                        });
                    if (duplicate == imports.end()) {
                        imports.push_back(std::move(imported));
                    }
                }
            }
        }
    }
    const auto indexed_vhdl_declaration = [&](const DeclarationId id)
        -> const vhdl::Declaration* {
        if (!id.valid()
            || id.value() >= rebuilt.declarations.records.size()) {
            return nullptr;
        }
        const auto& record = rebuilt.declarations.records[id.value()];
        return record.language == vhdl_record_language
            && record.position < vhdl_hir.declarations().size()
            ? &vhdl_hir.declarations()[record.position]
            : nullptr;
    };
    const auto indexed_vhdl_type = [&](const TypeId id)
        -> const vhdl::TypeDefinition* {
        if (!id.valid() || id.value() >= rebuilt.types.records.size()) {
            return nullptr;
        }
        const auto& record = rebuilt.types.records[id.value()];
        return record.language == vhdl_record_language
            && record.position < vhdl_hir.types().size()
            ? &vhdl_hir.types()[record.position]
            : nullptr;
    };
    const auto index_vhdl_package_member = [&](const vhdl::Unit& package,
                                               const std::string_view name,
                                               const DeclarationId member) {
        rebuilt.vhdl_package_members[name].push_back(
            { normalized_library(package.library), package.name,
                package.id, member });
    };
    for (const auto& package : vhdl_hir.units()) {
        if (package.kind != vhdl::UnitKind::package
            || !package.primary_name.empty()) {
            continue;
        }
        for (const auto declaration_id : package.declarations) {
            const auto* declaration = indexed_vhdl_declaration(
                declaration_id);
            if (declaration == nullptr) {
                continue;
            }
            index_vhdl_package_member(
                package, declaration->name, declaration_id);
            if (!declaration->declared_type) {
                continue;
            }
            const auto* type = indexed_vhdl_type(
                *declaration->declared_type);
            if (type == nullptr) {
                continue;
            }
            for (const auto& literal : type->enumeration_literals) {
                index_vhdl_package_member(
                    package, literal.spelling, literal.declaration);
            }
            for (const auto& unit : type->physical_units) {
                index_vhdl_package_member(
                    package, unit.name, unit.declaration);
            }
        }
    }
    rebuilt.systemverilog_revision = systemverilog_hir.revision();
    rebuilt.vhdl_revision = vhdl_hir.revision();
    for (std::size_t index { }; index < LookupIndexes::vhdl_table_count; ++index) {
        const auto table = static_cast<vhdl::HirTable>(index);
        const auto [data, size] = vhdl_table_storage(vhdl_hir, table);
        rebuilt.vhdl_table_revisions[index] = vhdl_hir.revision(table);
        rebuilt.vhdl_table_data[index] = data;
        rebuilt.vhdl_table_sizes[index] = size;
    }
    build_extended_lookup_indexes(rebuilt);
    rebuilt.model_table_data = model_table_storage_data();
    rebuilt.model_table_sizes = model_table_storage_sizes();
    rebuilt.systemverilog_table_data = systemverilog_table_storage_data();
    rebuilt.systemverilog_table_sizes = systemverilog_table_storage_sizes();
    rebuilt.systemverilog_structure_generation
        = systemverilog_hir.structure_generation();
    rebuilt.vhdl_structure_generation = vhdl_hir.structure_generation();
    rebuilt.owner = this;
    rebuilt.initialized = true;
    // find_unit compares each unit's identity with its HIR record in full
    // while the indexes in use are not current (their checks unused).
    std::vector<std::uint8_t> checks(semantics.units().size());
    for (std::size_t index = 0; index < checks.size(); ++index) {
        checks[index] = find_unit(UnitId::from_index(
            static_cast<std::uint32_t>(index))) ? 1U : 0U;
    }
    rebuilt.unit_identity_checks = std::move(checks);
    const auto& scopes = semantics.scopes();
    std::vector<std::vector<const vhdl::Unit*>> scope_units(scopes.size());
    for (std::size_t index = 0; index < scopes.size(); ++index) {
        auto& units = scope_units[index];
        auto scope = ScopeId::from_index(static_cast<std::uint32_t>(index));
        for (std::size_t depth { };
             scope.valid() && depth <= scopes.size(); ++depth) {
            if (scope.value() >= scopes.size()
                || scopes[scope.value()].id != scope) {
                break;
            }
            const auto& record = scopes[scope.value()];
            const auto owner = find_unit(record.unit);
            if (owner && owner->vhdl != nullptr
                && std::ranges::find(units, owner->vhdl) == units.end()) {
                units.push_back(owner->vhdl);
            }
            if (!record.parent) {
                break;
            }
            scope = *record.parent;
        }
    }
    rebuilt.vhdl_scope_units = std::move(scope_units);
    return rebuilt;
}

void CompiledDesign::refresh_lookup_indexes()
{
    auto rebuilt = build_lookup_indexes();
    lookup_indexes_ = std::move(rebuilt);
    std::scoped_lock lock { stale_lookup_indexes_mutex_ };
    stale_lookup_indexes_.clear();
}

bool CompiledDesign::indexes_current(const LookupIndexes& indexes,
    const std::span<const vhdl::HirTable> tables) const noexcept
{
    return structure_current(indexes, tables);
}

void CompiledDesign::verify_unchanged_structure(const LookupIndexes& indexes,
    const std::span<const vhdl::HirTable> tables) const noexcept
{
    if (!verify_record_positions() || revisions_current(indexes, tables)) {
        return;
    }
    std::scoped_lock lock { stale_lookup_indexes_mutex_ };
    if (revisions_current(indexes, tables)) {
        return;
    }
    const auto fresh = build_lookup_indexes();
    if (!(static_cast<const LookupIndexContent&>(fresh)
            == static_cast<const LookupIndexContent&>(indexes))) {
        std::fprintf(stderr,
            "FSIM_VERIFY_LOOKUP_INDEXES: lookup indexes differ from a fresh "
            "build after an in-place HIR change no writer reported "
            "(Hir::note_structure_changed)\n");
        std::abort();
    }
    // Checked at these revisions: later lookups compare again only after
    // the next change.
    auto& checked = const_cast<LookupIndexes&>(indexes);
    checked.systemverilog_revision = fresh.systemverilog_revision;
    checked.vhdl_revision = fresh.vhdl_revision;
    checked.vhdl_table_revisions = fresh.vhdl_table_revisions;
}

const CompiledDesign::LookupIndexes& CompiledDesign::indexes_for(
    const std::span<const vhdl::HirTable> tables) const noexcept
{
    if (indexes_current(lookup_indexes_, tables)) {
        verify_unchanged_structure(lookup_indexes_, tables);
        return lookup_indexes_;
    }
    // The HIR changed since the last refresh: answer from indexes built
    // from the current HIR (once per change), never by searching. Earlier
    // builds stay alive until the next refresh, so a span or pointer handed
    // out from them stays valid as it did before (gate BD2 E1, V8: no scan
    // fallback).
    std::scoped_lock lock { stale_lookup_indexes_mutex_ };
    if (stale_lookup_indexes_.empty()
        || !indexes_current(*stale_lookup_indexes_.back(), tables)) {
        stale_lookup_indexes_.push_back(
            std::make_unique<LookupIndexes>(build_lookup_indexes()));
    }
    return *stale_lookup_indexes_.back();
}

const CompiledDesign::LookupIndexes& CompiledDesign::indexes_for(
    const std::initializer_list<vhdl::HirTable> tables) const noexcept
{
    return indexes_for(std::span<const vhdl::HirTable> { tables.begin(), tables.size() });
}

const CompiledDesign::LookupIndexes&
CompiledDesign::indexes_for_all_tables() const noexcept
{
    static constexpr auto all = [] {
        std::array<vhdl::HirTable, LookupIndexes::vhdl_table_count> tables { };
        for (std::size_t index { }; index < tables.size(); ++index) {
            tables[index] = static_cast<vhdl::HirTable>(index);
        }
        return tables;
    }();
    return indexes_for(std::span<const vhdl::HirTable> { all });
}

const std::vector<const vhdl::Unit*>* CompiledDesign::vhdl_scope_units(
    const ScopeId scope) const noexcept
{
    const auto& units = indexes_for({ vhdl::HirTable::units }).vhdl_scope_units;
    if (!scope.valid()
        || scope.value() >= units.size()
        || semantics.scopes()[scope.value()].id != scope) {
        return nullptr;
    }
    return &units[scope.value()];
}

bool CompiledDesign::apply_linked_vhdl_expression_annotations(
    std::vector<CompiledVhdlExpressionAnnotation>& annotations)
{
    const auto& current_expressions = vhdl_hir.expressions();
    if (!lookup_indexes_current()
        || annotations.size() != current_expressions.size()) {
        return false;
    }
    for (std::size_t position = 0; position < annotations.size();
        ++position) {
        if (annotations[position].expression
                != current_expressions[position].id
            || (annotations[position].name_resolution
                && !current_expressions[position].referenced_name)) {
            return false;
        }
    }

    // This scoped write changes no expression identity, vector position, or
    // other index-driving collection. The mutable accessor advances the HIR
    // revision, so retain the already-current index addresses by updating
    // only their VHDL revision stamp after the annotation writes complete.
    auto& expressions = vhdl_hir.mutable_expressions();
    for (std::size_t position = 0; position < annotations.size();
        ++position) {
        auto& expression = expressions[position];
        auto& annotation = annotations[position];
        expression.builtin_operator = annotation.builtin_operator;
        if (!annotation.name_resolution) {
            continue;
        }
        auto& referenced_name = *expression.referenced_name;
        referenced_name.selected = annotation.name_resolution->selected;
        referenced_name.overloads.swap(
            annotation.name_resolution->overloads);
    }
    lookup_indexes_.vhdl_revision = vhdl_hir.revision();
    {
        const auto index = static_cast<std::size_t>(vhdl::HirTable::expressions);
        lookup_indexes_.vhdl_table_revisions[index]
            = vhdl_hir.revision(vhdl::HirTable::expressions);
    }
    return true;
}

std::span<const CompiledDependency>
CompiledDesign::dependencies() const noexcept
{
    return dependencies_;
}

std::span<const CompiledReference> CompiledDesign::references() const noexcept
{
    return references_;
}

std::span<const Unit> CompiledDesign::units() const noexcept
{
    return semantics.units();
}

std::span<const sv::Unit>
CompiledDesign::systemverilog_units() const noexcept
{
    return systemverilog_hir.units();
}

std::span<const vhdl::Unit> CompiledDesign::vhdl_units() const noexcept
{
    return vhdl_hir.units();
}

void CompiledDesign::set_vhdl_analysis_order(
    std::vector<std::string> content_digests)
{
    vhdl_analysis_order_ = std::move(content_digests);
}

std::optional<std::size_t> CompiledDesign::vhdl_analysis_rank(
    const std::string_view content_digest) const noexcept
{
    if (content_digest.empty()) {
        return std::nullopt;
    }
    for (auto index = vhdl_analysis_order_.size(); index > 0U; --index) {
        if (vhdl_analysis_order_[index - 1U] == content_digest) {
            return index - 1U;
        }
    }
    return std::nullopt;
}

bool CompiledDesign::vhdl_wide_integer() const noexcept
{
    return indexes_for({ vhdl::HirTable::units }).vhdl_wide_integer;
}

std::optional<const vhdl::Unit*> CompiledDesign::vhdl_primary_unit(
    const vhdl::Unit& secondary) const
{
    const auto key = primary_vhdl_unit_key_of(secondary);
    if (!key) {
        return std::nullopt;
    }
    const auto& primaries
        = indexes_for({ vhdl::HirTable::units }).vhdl_primary_units_by_key;
    const auto found = primaries.find(*key);
    if (found == primaries.end() || found->second.second != 1U) {
        return std::nullopt;
    }
    return found->second.first;
}

template <typename Identities, typename SystemVerilogRecords,
    typename VhdlRecords, typename Id>
auto CompiledDesign::find_indexed(const Identities& identities,
    RecordPositions& positions, const vhdl::HirTable table, const Id id,
    const SystemVerilogRecords& systemverilog_records,
    const VhdlRecords& vhdl_records) const noexcept
{
    const auto lookup = [&](const bool use_indexes) {
        return find_language_record(std::span { identities },
            std::span { positions.records }, use_indexes, id,
            [&] { return std::span { systemverilog_records }; },
            [&] { return std::span { vhdl_records }; });
    };
    // Current indexes: lock-free. The positions' own sizes and structure
    // generations cover both languages' tables (an append to either one
    // takes the catch-up below); hits are checked by id at their position,
    // and FSIM_VERIFY_LOOKUP_INDEXES cross-checks misses.
    if (vhdl_tables_current({ table }) && positions.built
        && positions.records.size() == identities.size()
        && positions.systemverilog_size == systemverilog_records.size()
        && positions.vhdl_size == vhdl_records.size()
        && positions.systemverilog_generation
            == systemverilog_hir.structure_generation()
        && positions.vhdl_generation == vhdl_hir.structure_generation()) {
        return lookup(true);
    }
    std::scoped_lock lock { record_positions_mutex_ };
    const auto systemverilog_generation = systemverilog_hir.structure_generation();
    const auto vhdl_generation = vhdl_hir.structure_generation();
    const auto reindex = [&] {
        positions.records.assign(identities.size(), RecordPositions::Record { });
        index_record_language(positions.records, systemverilog_records, 0U,
            systemverilog_record_language);
        index_record_language(
            positions.records, vhdl_records, 0U, vhdl_record_language);
        positions.built = true;
        positions.systemverilog_size = systemverilog_records.size();
        positions.vhdl_size = vhdl_records.size();
        positions.systemverilog_generation = systemverilog_generation;
        positions.vhdl_generation = vhdl_generation;
        positions.full_systemverilog_data = systemverilog_records.data();
        positions.full_vhdl_data = vhdl_records.data();
    };
    if (!positions.built
        || positions.systemverilog_generation != systemverilog_generation
        || positions.vhdl_generation != vhdl_generation
        || systemverilog_records.size() < positions.systemverilog_size
        || vhdl_records.size() < positions.vhdl_size
        || identities.size() < positions.records.size()) {
        reindex();
    } else if (positions.records.size() != identities.size()
        || positions.systemverilog_size != systemverilog_records.size()
        || positions.vhdl_size != vhdl_records.size()) {
        // The tables grew (in place or reallocated; positions keep):
        // index their new records only.
        positions.records.resize(identities.size(), RecordPositions::Record { });
        index_record_language(positions.records, systemverilog_records,
            positions.systemverilog_size, systemverilog_record_language);
        index_record_language(positions.records, vhdl_records,
            positions.vhdl_size, vhdl_record_language);
        positions.systemverilog_size = systemverilog_records.size();
        positions.vhdl_size = vhdl_records.size();
    }
    // A position that no longer holds its id (a reorder no writer reported)
    // or a miss in storage replaced since the last full index: index the
    // tables again (once per change; FSIM_VERIFY_LOOKUP_INDEXES finds the
    // writer).
    if (id.valid() && id.value() < positions.records.size()) {
        const auto& indexed = positions.records[id.value()];
        const auto holds = [&](const auto& records) {
            return indexed.position < records.size()
                && records[indexed.position].id == id;
        };
        const bool stale
            = (indexed.language == systemverilog_record_language
                  && !holds(systemverilog_records))
            || (indexed.language == vhdl_record_language
                && !holds(vhdl_records));
        const bool replaced = indexed.language == missing_record
            && (positions.full_systemverilog_data != systemverilog_records.data()
                || positions.full_vhdl_data != vhdl_records.data());
        if (stale || replaced) {
            reindex();
        }
    }
    auto found = lookup(true);
    if (verify_record_positions()) {
        const auto searched = lookup(false);
        const bool same = found.has_value() == searched.has_value()
            && (!found || (found->systemverilog == searched->systemverilog
                && found->vhdl == searched->vhdl));
        if (!same) {
            std::fprintf(stderr,
                "FSIM_VERIFY_LOOKUP_INDEXES: record positions disagree with the search for id %u\n",
                static_cast<unsigned>(id.value()));
            std::abort();
        }
    }
    return found;
}

std::optional<CompiledUnitView>
CompiledDesign::find_unit(const UnitId id) const noexcept
{
    if (!id.valid() || id.value() >= semantics.units().size()) {
        return std::nullopt;
    }
    const auto& identity = semantics.units()[id.value()];
    if (identity.id != id) {
        return std::nullopt;
    }
    const auto record = find_indexed(semantics.units(), lookup_indexes_.units,
        vhdl::HirTable::units, id, systemverilog_hir.units(), vhdl_hir.units());
    if (!record) {
        return std::nullopt;
    }
    const auto* systemverilog = record->systemverilog;
    const auto* vhdl = record->vhdl;
    const auto& checks = lookup_indexes_.unit_identity_checks;
    if (vhdl_tables_current({ vhdl::HirTable::units })
        && id.value() < checks.size()) {
        if (checks[id.value()] == 0U) {
            return std::nullopt;
        }
    } else if (systemverilog != nullptr) {
        if ((identity.language != Language::verilog
                && identity.language != Language::system_verilog)
            || !same_identity(identity, *systemverilog)) {
            return std::nullopt;
        }
    } else if (identity.language != Language::vhdl
        || !same_identity(identity, *vhdl)) {
        return std::nullopt;
    }
    return CompiledUnitView {
        identity.language, &identity, systemverilog, vhdl };
}

namespace {

std::string unit_lookup_key(const char tag,
    const std::string_view library, const std::string_view first,
    const std::string_view second)
{
    std::string key;
    key.reserve(library.size() + first.size() + second.size() + 4U);
    key.push_back(tag);
    key.push_back('\0');
    key.append(normalized_library(library));
    key.push_back('\0');
    key.append(first);
    key.push_back('\0');
    key.append(second);
    return key;
}

std::string unit_identity_key(const UnitKind kind,
    const std::string_view library, const std::string_view first,
    const std::string_view second)
{
    return unit_lookup_key(static_cast<char>(kind), library, first, second);
}

// The key lookup_identity_matches compares: an architecture is looked up
// as (entity name, architecture name).
std::string unit_identity_key(const Unit& unit)
{
    return unit.kind == UnitKind::vhdl_architecture
        ? unit_identity_key(unit.kind, unit.library, unit.secondary_name, unit.name)
        : unit_identity_key(unit.kind, unit.library, unit.name, unit.secondary_name);
}

// The same names keyed by the unit's language (find_unit(Language, ...)).
std::string unit_language_key(const Language language,
    const std::string_view library, const std::string_view first,
    const std::string_view second)
{
    return unit_lookup_key(static_cast<char>(language), library, first, second);
}

std::string unit_language_key(const Unit& unit)
{
    return unit.kind == UnitKind::vhdl_architecture
        ? unit_language_key(unit.language, unit.library, unit.secondary_name, unit.name)
        : unit_language_key(unit.language, unit.library, unit.name, unit.secondary_name);
}

} // namespace

void CompiledDesign::catch_up_unit_identity_index() const
{
    const auto& units = semantics.units();
    auto& index = unit_identity_index_;
    std::size_t first = index.size;
    if (index.data != units.data() || index.size > units.size()) {
        index.positions.clear();
        index.by_language.clear();
        first = 0U;
    }
    for (std::size_t position = first; position < units.size(); ++position) {
        index.positions[unit_identity_key(units[position])].push_back(
            static_cast<std::uint32_t>(position));
        index.by_language[unit_language_key(units[position])].push_back(
            static_cast<std::uint32_t>(position));
    }
    index.data = units.data();
    index.size = units.size();
}

std::vector<std::uint32_t> CompiledDesign::unit_language_positions(
    const Language language, const std::string_view library,
    const std::string_view name, const std::string_view secondary_name) const
{
    const auto& units = semantics.units();
    std::vector<std::uint32_t> found;
    {
        std::scoped_lock lock { record_positions_mutex_ };
        catch_up_unit_identity_index();
        const auto entry = unit_identity_index_.by_language.find(
            unit_language_key(language, library, name, secondary_name));
        if (entry != unit_identity_index_.by_language.end()) {
            found = entry->second;
        }
    }
    if (verify_record_positions()) {
        std::vector<std::uint32_t> searched;
        for (std::size_t position = 0; position < units.size(); ++position) {
            const auto& unit = units[position];
            if (language_matches(language, unit.language)
                && normalized_library(unit.library) == normalized_library(library)
                && lookup_name_matches(unit, name, secondary_name)) {
                searched.push_back(static_cast<std::uint32_t>(position));
            }
        }
        if (searched != found) {
            std::fprintf(stderr,
                "FSIM_VERIFY_LOOKUP_INDEXES: unit language index disagrees with the search\n");
            std::abort();
        }
    }
    return found;
}

std::vector<std::uint32_t> CompiledDesign::unit_positions(const UnitKind kind,
    const std::string_view library, const std::string_view name,
    const std::string_view secondary_name) const
{
    const auto& units = semantics.units();
    std::vector<std::uint32_t> found;
    {
        std::scoped_lock lock { record_positions_mutex_ };
        catch_up_unit_identity_index();
        const auto entry = unit_identity_index_.positions.find(
            unit_identity_key(kind, library, name, secondary_name));
        if (entry != unit_identity_index_.positions.end()) {
            found = entry->second;
        }
    }
    // A unit renamed in place (same storage and size) would be missed;
    // the test-only cross-check catches such a writer.
    if (verify_record_positions()) {
        std::vector<std::uint32_t> searched;
        for (std::size_t position = 0; position < units.size(); ++position) {
            if (lookup_identity_matches(
                    units[position], kind, library, name, secondary_name)) {
                searched.push_back(static_cast<std::uint32_t>(position));
            }
        }
        if (searched != found) {
            std::fprintf(stderr,
                "FSIM_VERIFY_LOOKUP_INDEXES: unit identity index disagrees with the search\n");
            std::abort();
        }
    }
    return found;
}

std::optional<CompiledUnitView> CompiledDesign::find_unit(
    const UnitKind kind, const std::string_view library,
    const std::string_view name,
    const std::string_view secondary_name) const noexcept
{
    std::optional<CompiledUnitView> result;
    bool result_is_external = false;
    std::vector<std::uint32_t> positions;
    try {
        positions = unit_positions(kind, library, name, secondary_name);
    } catch (...) {
        return std::nullopt;
    }
    for (const auto position : positions) {
        const auto& unit = semantics.units()[position];
        const auto candidate = find_unit(unit.id);
        if (!candidate) {
            return std::nullopt;
        }
        const auto candidate_is_external = candidate->systemverilog != nullptr
            && candidate->systemverilog->external;
        if (!result) {
            result = candidate;
            result_is_external = candidate_is_external;
            continue;
        }
        if (result_is_external && !candidate_is_external) {
            result = candidate;
            result_is_external = false;
            continue;
        }
        if (candidate_is_external) {
            continue;
        }
        return std::nullopt;
    }
    return result;
}

std::vector<CompiledUnitView> CompiledDesign::find_units(
    const UnitKind kind, const std::string_view library,
    const std::string_view name,
    const std::string_view secondary_name) const noexcept
{
    std::vector<CompiledUnitView> result;
    std::vector<std::uint32_t> positions;
    try {
        positions = unit_positions(kind, library, name, secondary_name);
    } catch (...) {
        return result;
    }
    for (const auto position : positions) {
        const auto& unit = semantics.units()[position];
        const auto candidate = find_unit(unit.id);
        if (!candidate) {
            return {};
        }
        result.push_back(*candidate);
    }
    return result;
}

std::optional<CompiledUnitView> CompiledDesign::find_unit(
    const Language language, const std::string_view library,
    const std::string_view name,
    const std::string_view secondary_name) const
{
    std::optional<CompiledUnitView> result;
    bool result_is_external = false;
    for (const auto position :
        unit_language_positions(language, library, name, secondary_name)) {
        const auto& unit = semantics.units()[position];
        const auto candidate = find_unit(unit.id);
        if (!candidate) {
            return std::nullopt;
        }
        const auto candidate_is_external = candidate->systemverilog != nullptr
            && candidate->systemverilog->external;
        if (!result) {
            result = candidate;
            result_is_external = candidate_is_external;
            continue;
        }
        if (result_is_external && !candidate_is_external) {
            result = candidate;
            result_is_external = false;
            continue;
        }
        if (candidate_is_external) {
            continue;
        }
        return std::nullopt;
    }
    return result;
}

std::optional<CompiledDeclarationView>
CompiledDesign::find_declaration(const DeclarationId id) const noexcept
{
    return find_indexed(semantics.declarations(), lookup_indexes_.declarations,
        vhdl::HirTable::declarations, id, systemverilog_hir.declarations(), vhdl_hir.declarations());
}

std::optional<CompiledTypeView>
CompiledDesign::find_type(const TypeId id) const noexcept
{
    return find_indexed(semantics.types(), lookup_indexes_.types,
        vhdl::HirTable::types, id, systemverilog_hir.types(), vhdl_hir.types());
}

std::optional<CompiledExpressionView>
CompiledDesign::find_expression(const ExpressionId id) const noexcept
{
    // A constant a class specialization binding was folded to (Hir).
    if (id.valid() && id.value() >= sv::interned_constant_base) {
        const auto* interned = systemverilog_hir.find_interned_constant(id);
        return interned != nullptr
            ? std::optional<CompiledExpressionView> {
                  CompiledExpressionView { interned, nullptr } }
            : std::nullopt;
    }
    return find_indexed(semantics.expression_identities(), lookup_indexes_.expressions,
        vhdl::HirTable::expressions, id, systemverilog_hir.expressions(), vhdl_hir.expressions());
}

std::optional<CompiledStatementView>
CompiledDesign::find_statement(const StatementId id) const noexcept
{
    return find_indexed(semantics.statement_identities(), lookup_indexes_.statements,
        vhdl::HirTable::statements, id, systemverilog_hir.statements(), vhdl_hir.statements());
}

std::optional<CompiledProcessView>
CompiledDesign::find_process(const ProcessId id) const noexcept
{
    return find_indexed(semantics.process_identities(), lookup_indexes_.processes,
        vhdl::HirTable::processes, id, systemverilog_hir.processes(), vhdl_hir.processes());
}

std::optional<CompiledInstanceView>
CompiledDesign::find_instance(const InstanceId id) const noexcept
{
    return find_indexed(semantics.instances(), lookup_indexes_.instances,
        vhdl::HirTable::instances, id, systemverilog_hir.instances(), vhdl_hir.instances());
}

const Scope* CompiledDesign::find_scope(const ScopeId id) const noexcept
{
    const auto& scopes = semantics.scopes();
    if (!id.valid()) {
        return nullptr;
    }
    return find_by_id(scopes, id);
}

const vhdl::Unit* CompiledDesign::vhdl_scope_unit(
    const ScopeId scope) const noexcept
{
    const auto* record = find_scope(scope);
    if (record == nullptr) {
        return nullptr;
    }
    const auto owner = find_unit(record->unit);
    return owner ? owner->vhdl : nullptr;
}

bool CompiledDesign::vhdl_scope_in_package(const ScopeId scope,
    const std::string_view library,
    const std::string_view package) const noexcept
{
    return vhdl::is_package(vhdl_scope_unit(scope), library, package);
}

std::optional<std::span<const std::uint32_t>>
CompiledDesign::vhdl_type_positions_named(
    const std::string_view name) const noexcept
{
    const auto& positions
        = indexes_for({ vhdl::HirTable::types }).vhdl_type_positions_by_name;
    const auto found = positions.find(name);
    return found == positions.end()
        ? std::span<const std::uint32_t> { }
        : std::span<const std::uint32_t> { found->second };
}

std::optional<const sv::Unit*>
CompiledDesign::systemverilog_compilation_unit_package(
    const sv::Unit& unit) const noexcept
{
    const auto& packages
        = indexes_for({ }).systemverilog_compilation_unit_packages;
    return unit.id.valid() && unit.id.value() < packages.size()
        ? packages[unit.id.value()]
        : nullptr;
}

std::optional<std::span<const std::uint32_t>>
CompiledDesign::systemverilog_import_statements_in_scope(
    const ScopeId scope) const noexcept
{
    const auto& by_scope
        = indexes_for({ }).systemverilog_import_statements_by_scope;
    if (!scope.valid() || scope.value() >= by_scope.size()) {
        return std::span<const std::uint32_t> { };
    }
    return std::span<const std::uint32_t> { by_scope[scope.value()] };
}

std::optional<std::span<const DeclarationId>>
CompiledDesign::systemverilog_declarations_in_scope(
    const ScopeId scope) const noexcept
{
    const auto& indexes = indexes_for({ });
    if (!scope.valid()) {
        return std::span<const DeclarationId> {
            indexes.systemverilog_unscoped_declarations };
    }
    if (scope.value() >= indexes.systemverilog_declarations_by_scope.size()) {
        return std::span<const DeclarationId> { };
    }
    return std::span<const DeclarationId> {
        indexes.systemverilog_declarations_by_scope[scope.value()] };
}

std::optional<std::span<const DeclarationId>>
CompiledDesign::systemverilog_declarations_named_in_scope(
    const ScopeId scope, const std::string_view name) const noexcept
{
    const auto& indexes = indexes_for({ });
    if (scope.valid()
        && scope.value()
            >= indexes.systemverilog_declarations_by_scope_and_name.size()) {
        return std::span<const DeclarationId> { };
    }
    const auto& declarations = scope.valid()
        ? indexes.systemverilog_declarations_by_scope_and_name[scope.value()]
        : indexes.systemverilog_unscoped_declarations_by_name;
    const auto found = declarations.find(name);
    if (found == declarations.end()) {
        return std::span<const DeclarationId> { };
    }
    return std::span<const DeclarationId> { found->second };
}

std::optional<std::span<const CompiledSystemVerilogGeneratePath>>
CompiledDesign::systemverilog_generate_paths(
    const DeclarationId declaration) const noexcept
{
    const auto& paths = indexes_for({ }).systemverilog_generate_paths;
    const auto found = paths.find(declaration.value());
    if (found == paths.end()) {
        return std::span<const CompiledSystemVerilogGeneratePath> { };
    }
    return std::span<const CompiledSystemVerilogGeneratePath> {
        found->second };
}

std::optional<std::span<const CompiledSystemVerilogScopeGenvar>>
CompiledDesign::systemverilog_scope_genvars(
    const ScopeId scope) const noexcept
{
    const auto& indexes = indexes_for({ });
    // A scope opened by both a generate block and a process: genvar
    // visibility follows region order there (the caller decides it).
    if (indexes.systemverilog_genvar_unordered_scopes.contains(scope.value())) {
        return std::nullopt;
    }
    const auto found = indexes.systemverilog_scope_genvars.find(scope.value());
    if (found == indexes.systemverilog_scope_genvars.end()) {
        return std::span<const CompiledSystemVerilogScopeGenvar> { };
    }
    return std::span<const CompiledSystemVerilogScopeGenvar> {
        found->second };
}

std::optional<std::span<const DeclarationId>>
CompiledDesign::vhdl_declarations_in_scope(
    const ScopeId scope) const noexcept
{
    const auto& indexes = indexes_for({ vhdl::HirTable::declarations });
    if (!scope.valid()) {
        return std::span<const DeclarationId> {
            indexes.vhdl_unscoped_declarations };
    }
    if (scope.value() >= indexes.vhdl_declarations_by_scope.size()) {
        return std::span<const DeclarationId> { };
    }
    return std::span<const DeclarationId> {
        indexes.vhdl_declarations_by_scope[scope.value()] };
}

const CompiledVhdlUnitItems* CompiledDesign::vhdl_unit_items(
    const UnitId unit) const noexcept
{
    static const CompiledVhdlUnitItems none;
    const auto& items = indexes_for_all_tables().vhdl_unit_items;
    return unit.valid() && unit.value() < items.size()
        ? &items[unit.value()]
        : &none;
}

std::optional<std::span<const DeclarationId>>
CompiledDesign::vhdl_declarations_named_in_scope(
    const ScopeId scope, const std::string_view name) const noexcept
{
    const auto& indexes = indexes_for({ vhdl::HirTable::declarations });
    if (scope.valid()
        && scope.value() >= indexes.vhdl_declarations_by_scope_and_name.size()) {
        return std::span<const DeclarationId> { };
    }
    const auto& declarations = scope.valid()
        ? indexes.vhdl_declarations_by_scope_and_name[scope.value()]
        : indexes.vhdl_unscoped_declarations_by_name;
    const auto found = declarations.find(name);
    if (found == declarations.end()) {
        return std::span<const DeclarationId> { };
    }
    return std::span<const DeclarationId> { found->second };
}

std::optional<std::span<const DeclarationId>>
CompiledDesign::vhdl_type_declarations_named(
    const std::string_view name) const noexcept
{
    const auto& by_name = indexes_for({ vhdl::HirTable::declarations })
                              .vhdl_type_declarations_by_name;
    const auto found = by_name.find(name);
    if (found == by_name.end()) {
        return std::span<const DeclarationId> { };
    }
    return std::span<const DeclarationId> { found->second };
}

std::optional<std::span<const CompiledVhdlImport>>
CompiledDesign::vhdl_linked_imports(const UnitId owner) const noexcept
{
    const auto& imports = indexes_for_all_tables().vhdl_imports_by_unit;
    if (!owner.valid() || owner.value() >= imports.size()) {
        return std::span<const CompiledVhdlImport> { };
    }
    return std::span<const CompiledVhdlImport> { imports[owner.value()] };
}

std::optional<std::span<const CompiledVhdlPackageMemberIndexEntry>>
CompiledDesign::vhdl_package_members(
    const std::string_view member) const noexcept
{
    const auto& members
        = indexes_for({ vhdl::HirTable::units, vhdl::HirTable::declarations })
              .vhdl_package_members;
    const auto found = members.find(member);
    if (found == members.end()) {
        return std::span<const CompiledVhdlPackageMemberIndexEntry> { };
    }
    return std::span<const CompiledVhdlPackageMemberIndexEntry> {
        found->second };
}

namespace {

    template <typename Map, typename Key>
    std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
    find_type_members(const Map& map, const Key& key)
    {
        const auto found = map.find(key);
        return found == map.end()
            ? std::span<const CompiledVhdlTypeMemberIndexEntry> { }
            : std::span<const CompiledVhdlTypeMemberIndexEntry> {
                  found->second };
    }

} // namespace

std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
CompiledDesign::vhdl_enumeration_literals_declared_by(
    const DeclarationId declaration) const noexcept
{
    return find_type_members(
        indexes_for({ vhdl::HirTable::declarations, vhdl::HirTable::types }).vhdl_enumeration_literals_by_declaration,
        declaration.value());
}

std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
CompiledDesign::vhdl_enumeration_literals_spelled(
    const std::string_view name) const noexcept
{
    return find_type_members(
        indexes_for({ vhdl::HirTable::declarations, vhdl::HirTable::types }).vhdl_enumeration_literals_by_spelling, name);
}

std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
CompiledDesign::vhdl_physical_units_declared_by(
    const DeclarationId declaration) const noexcept
{
    return find_type_members(
        indexes_for({ vhdl::HirTable::declarations, vhdl::HirTable::types }).vhdl_physical_units_by_declaration,
        declaration.value());
}

std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
CompiledDesign::vhdl_physical_units_named(
    const std::string_view name) const noexcept
{
    return find_type_members(
        indexes_for({ vhdl::HirTable::declarations, vhdl::HirTable::types }).vhdl_physical_units_by_name, name);
}

bool CompiledDesign::valid() const
{
    if (!semantics.valid()
        || !sv::top_level_hir_collections_well_formed(semantics,
            { systemverilog_hir.instances(), systemverilog_hir.udps(),
                systemverilog_hir.dpi_declarations(),
                systemverilog_hir.covergroup_instances() })
        || !vhdl::top_level_hir_collections_well_formed(semantics,
            { vhdl_hir.declarations(), vhdl_hir.overload_sets(),
                vhdl_hir.instances() })) {
        return false;
    }
    // Validation compares every unit's identity with its HIR record in
    // full: find_unit's cached identity checks assume reported structural
    // writes (Hir::note_structure_changed), validation assumes nothing.
    const auto& identities = semantics.units();
    const auto identity_of = [&](const UnitId id) -> const Unit* {
        return id.valid() && id.value() < identities.size()
                && identities[id.value()].id == id
            ? &identities[id.value()] : nullptr;
    };
    std::set<UnitId> language_units;
    for (const auto& unit : systemverilog_hir.units()) {
        const auto* identity = identity_of(unit.id);
        if (!language_units.insert(unit.id).second || identity == nullptr
            || (identity->language != Language::verilog
                && identity->language != Language::system_verilog)
            || !same_identity(*identity, unit) || !find_unit(unit.id)) {
            return false;
        }
    }
    for (const auto& unit : vhdl_hir.units()) {
        const auto* identity = identity_of(unit.id);
        if (!language_units.insert(unit.id).second || identity == nullptr
            || identity->language != Language::vhdl
            || !same_identity(*identity, unit) || !find_unit(unit.id)) {
            return false;
        }
    }
    for (const auto& unit : semantics.units()) {
        if (unit.language != Language::systemc
            && !language_units.contains(unit.id)) {
            return false;
        }
    }
    if (!systemverilog_instance_ownership_error(*this).empty()
        || !vhdl_instance_ownership_error(*this).empty()) {
        return false;
    }
    for (const auto& dependency : dependencies_) {
        if (!dependency.owner.valid()
            || dependency.owner.value() >= semantics.units().size()
            || dependency.logical_name.empty()) {
            return false;
        }
    }
    for (const auto& reference : references_) {
        if (!reference.owner.valid()
            || reference.owner.value() >= semantics.units().size()
            || reference.name.empty()
            || (reference.target
                && reference.target->value() >= semantics.units().size())) {
            return false;
        }
        if (!reference.systemverilog_package_member) {
            continue;
        }
        if (reference.kind != CompiledReferenceKind::package) {
            return false;
        }
        const auto& use = *reference.systemverilog_package_member;
        if (use.expression.has_value() == use.statement.has_value()) {
            return false;
        }
        const auto valid_identity = [](
            const CompiledSystemVerilogPackageDeclarationIdentity& identity) {
            return !identity.library.empty() && !identity.package.empty()
                && (identity.form == sv::DeclarationForm::function
                    || identity.form == sv::DeclarationForm::task
                    || identity.form == sv::DeclarationForm::variable
                    || identity.form == sv::DeclarationForm::net
                    || identity.form == sv::DeclarationForm::parameter
                    || identity.form == sv::DeclarationForm::local_parameter)
                && !identity.name.empty() && !identity.source_digest.empty()
                && identity.source_begin < identity.source_end;
        };
        const auto valid_callable_declaration = [&](const DeclarationId id) {
            if (!id.valid() || id.value() >= semantics.declarations().size()) {
                return false;
            }
            const auto* declaration = systemverilog_hir.find_declaration(id);
            return declaration != nullptr
                && (declaration->form == sv::DeclarationForm::function
                    || declaration->form == sv::DeclarationForm::task);
        };
        const auto valid_callsite_owner = [&](const ScopeId scope) {
            return scope.valid() && scope.value() < semantics.scopes().size()
                && semantics.scopes()[scope.value()].unit == reference.owner;
        };
        if (use.expression) {
            if (!use.expression->valid()
                || use.expression->value()
                    >= semantics.expression_identities().size()) {
                return false;
            }
            const auto* expression
                = systemverilog_hir.find_expression(*use.expression);
            if (expression == nullptr
                || (expression->kind != sv::ExpressionKind::call
                    && expression->kind != sv::ExpressionKind::name)
                || !expression->referenced_name
                || !valid_callsite_owner(expression->scope)) {
                return false;
            }
        } else {
            if (!use.statement->valid()
                || use.statement->value()
                    >= semantics.statement_identities().size()) {
                return false;
            }
            const auto* statement
                = systemverilog_hir.find_statement(*use.statement);
            if (statement == nullptr
                || statement->kind != sv::StatementKind::task_call
                || !valid_callsite_owner(statement->scope)) {
                return false;
            }
        }
        if (use.selected_present && use.selected_complete) {
            if (use.retained_selected.has_value()
                    == use.package_selected.has_value()
                || (use.retained_selected
                    && !valid_callable_declaration(*use.retained_selected))
                || (use.package_selected
                    && !valid_identity(*use.package_selected))) {
                return false;
            }
        } else if ((!use.selected_present
                       && (use.retained_selected || use.package_selected))
            || (!use.selected_complete
                && (use.retained_selected || use.package_selected))) {
            return false;
        }
        if (use.overloads.size() != use.overload_count) {
            return false;
        }
        std::uint32_t expected_position { };
        for (const auto& overload : use.overloads) {
            if (overload.position != expected_position
                || (overload.retained_declaration
                    && overload.package_declaration)
                || (use.overloads_complete
                    && !overload.retained_declaration
                    && !overload.package_declaration)) {
                return false;
            }
            ++expected_position;
            if (overload.retained_declaration
                && !valid_callable_declaration(
                    *overload.retained_declaration)) {
                return false;
            }
            if (overload.package_declaration
                && !valid_identity(*overload.package_declaration)) {
                return false;
            }
        }
    }
    return true;
}

ValidatedCompiledDesign::ValidatedCompiledDesign(
    const CompiledDesign& design) noexcept
    : design_ { &design }
{
}

const CompiledDesign& ValidatedCompiledDesign::design() const noexcept
{
    return *design_;
}

const std::shared_ptr<detail::VhdlInitializerMemoContext>&
ValidatedCompiledDesign::initializer_memo_context() const noexcept
{
    return initializer_memo_context_;
}

bool ValidatedCompiledDesign::can_validate(
    const CompiledDesign& design) noexcept
{
    return design.lookup_indexes_current();
}

std::optional<ValidatedCompiledDesign>
validate_compiled_design(const CompiledDesign& design)
{
    if (!ValidatedCompiledDesign::can_validate(design) || !design.valid()) {
        return std::nullopt;
    }
    ValidatedCompiledDesign validated { design };
    validated.initializer_memo_context_
        = detail::make_vhdl_initializer_memo_context(design);
    return validated;
}

Model& CompiledDesign::mutable_semantics() noexcept
{
    return semantics;
}

sv::Hir& CompiledDesign::mutable_systemverilog() noexcept
{
    return systemverilog_hir;
}

vhdl::Hir& CompiledDesign::mutable_vhdl() noexcept
{
    return vhdl_hir;
}

std::vector<CompiledDependency>&
CompiledDesign::mutable_dependencies() noexcept
{
    return dependencies_;
}

std::vector<CompiledReference>& CompiledDesign::mutable_references() noexcept
{
    return references_;
}

} // namespace fsim::semantic
