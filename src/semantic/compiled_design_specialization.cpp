// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/trace_location.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/semantic/systemverilog_constant_array.hpp"
#include "fsim/semantic/systemverilog_type_descriptor.hpp"
#include "fsim/support/active_set.hpp"
#include "fsim/support/design_library.hpp"
#include "fsim/support/index_distance.hpp"
#include "fsim/support/vhdl_fixed_bounds.hpp"
#include "fsim/support/vhdl_range_bounds.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"
#include "fsim/support/vhdl_time.hpp"
#include "fsim/semantic/compiled_design_normalization.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "resolution_memo.hpp"
#include "compiled_design_vhdl_instantiation.hpp"
#include "../diagnostic/thread_cpu_clock.hpp"
#include "integral_identity_memo.hpp"

#include <algorithm>
#include <cmath>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <type_traits>
#include <utility>
#include <vector>

namespace fsim::semantic {

namespace detail {

namespace {

std::atomic<bool> shared_caches_concurrent_flag { false };

} // namespace

bool shared_caches_concurrent() noexcept
{
    return shared_caches_concurrent_flag.load(std::memory_order_relaxed);
}

void set_shared_caches_concurrent(const bool concurrent) noexcept
{
    shared_caches_concurrent_flag.store(
        concurrent, std::memory_order_relaxed);
}

std::mutex& shared_cache_creation_mutex() noexcept
{
    static std::mutex mutex;
    return mutex;
}

std::optional<std::uint64_t> decimal_physical_magnitude(
    const std::string_view text, const std::uint64_t factor)
{
    if (factor == 0U) {
        return std::nullopt;
    }
    std::string digits;
    std::int64_t scale = 0;
    bool point = false;
    std::size_t index = 0;
    for (; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '_') {
            continue;
        }
        if (character == '.') {
            if (point) {
                return std::nullopt;
            }
            point = true;
            continue;
        }
        if (character < '0' || character > '9') {
            break;
        }
        digits.push_back(character);
        if (point) {
            if (scale == std::numeric_limits<std::int64_t>::min()) {
                return std::nullopt;
            }
            --scale;
        }
    }
    if (digits.empty()) {
        return std::nullopt;
    }
    if (index < text.size()) {
        if (text[index] != 'e' && text[index] != 'E') {
            return std::nullopt;
        }
        std::int64_t exponent = 0;
        const auto first = text.data() + index + 1U
            + (index + 1U < text.size() && text[index + 1U] == '+' ? 1U : 0U);
        const auto [end, error] = std::from_chars(
            first, text.data() + text.size(), exponent);
        if (error != std::errc { } || end != text.data() + text.size()) {
            return std::nullopt;
        }
        if ((exponent > 0
                && scale > std::numeric_limits<std::int64_t>::max()
                    - exponent)
            || (exponent < 0
                && scale < std::numeric_limits<std::int64_t>::min()
                    - exponent)) {
            return std::nullopt;
        }
        scale += exponent;
    }
    // Keep the same bounded exact-decimal envelope used by TIME normalization.
    using Wide = unsigned __int128;
    Wide numerator = 0;
    for (const char digit : digits) {
        numerator = numerator * 10U
            + static_cast<unsigned>(digit - '0');
        if (numerator > (Wide { 1U } << 100U)) {
            return std::nullopt;
        }
    }
    if (numerator == 0U) {
        return std::uint64_t { 0U };
    }
    constexpr Wide maximum_intermediate = Wide { 1U } << 120U;
    if (numerator > maximum_intermediate / factor) {
        return std::nullopt;
    }
    numerator *= factor;
    for (; scale > 0; --scale) {
        if (numerator > maximum_intermediate / 10U) {
            return std::nullopt;
        }
        numerator *= 10U;
    }
    Wide denominator = 1U;
    for (; scale < 0; ++scale) {
        if (denominator > maximum_intermediate / 10U) {
            return std::nullopt;
        }
        denominator *= 10U;
    }
    const auto rounded = (numerator + denominator / 2U) / denominator;
    if (rounded > std::numeric_limits<std::uint64_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(rounded);
}

struct VhdlInitializerValue {
    enum class Kind : std::uint8_t {
        invalid,
        integer,
        packed,
        array,
        // A record value: one element per record element, in declaration
        // order (IEEE 1076-2008 5.3.3).
        record,
    };

    Kind kind { Kind::invalid };
    std::int64_t integer { };
    SpecializedHirVhdlPackedValue packed;
    TypeId array_type;
    TypeId array_element_type;
    bool boolean_array_element { };
    std::int64_t array_left { };
    std::int64_t array_right { };
    bool array_descending { };
    bool array_null { };
    std::shared_ptr<const vhdl::SubtypeIndication> array_element_subtype;
    TypeId record_type;
    std::vector<VhdlInitializerValue> elements;
};

struct VhdlInitializerMemoContext {
    using Site = std::tuple<UnitId, DeclarationId, ExpressionId>;

    struct Entry {
        SpecializedHirOverlay overlay;
        std::vector<DeclarationId> selected_generates;
        VhdlInitializerValue value;
        std::uint64_t work_delta { };
        /// The evaluation read no hierarchy identity, so the entry also
        /// serves overlays that differ only in hierarchy identities (other
        /// occurrences of a generate).
        bool hierarchy_free { };
    };

    /// Overlay equality apart from hierarchy identities.
    [[nodiscard]] static bool same_except_hierarchy(
        const SpecializedHirOverlay& first, const SpecializedHirOverlay& second)
    {
        return first.unit == second.unit && first.scope == second.scope
            && first.language == second.language
            && first.actual_identities == second.actual_identities
            && first.residual_expressions == second.residual_expressions
            && first.dependent_generates == second.dependent_generates;
    }

    [[nodiscard]] static bool matches(const Entry& entry,
        const SpecializedHirOverlay& overlay,
        const std::span<const DeclarationId> selected_generates)
    {
        return std::ranges::equal(entry.selected_generates, selected_generates)
            && (entry.hierarchy_free
                    ? same_except_hierarchy(entry.overlay, overlay)
                    : entry.overlay == overlay);
    }

    explicit VhdlInitializerMemoContext(const CompiledDesign& design)
        : design_ { &design }
        , profile_enabled_ {
              std::getenv("FSIM_PROFILE_PHASES") != nullptr
          }
    {
    }

    [[nodiscard]] bool find(const CompiledDesign& design,
        const UnitId unit, const DeclarationId declaration,
        const ExpressionId expression, const SpecializedHirOverlay& overlay,
        const std::span<const DeclarationId> selected_generates,
        VhdlInitializerValue& value, std::uint64_t& work_delta,
        bool& hierarchy_free)
    {
        if (&design != design_) {
            return false;
        }
        std::lock_guard lock { mutex_ };
        const auto site = entries_.find({ unit, declaration, expression });
        if (site == entries_.end()) {
            return false;
        }
        for (const auto& entry : site->second) {
            if (matches(entry, overlay, selected_generates)) {
                value = entry.value;
                work_delta = entry.work_delta;
                hierarchy_free = entry.hierarchy_free;
                return true;
            }
        }
        return false;
    }

    void insert(const CompiledDesign& design, const UnitId unit,
        const DeclarationId declaration, const ExpressionId expression,
        const SpecializedHirOverlay& overlay,
        const std::span<const DeclarationId> selected_generates,
        const VhdlInitializerValue& value, const std::uint64_t work_delta,
        const bool hierarchy_free)
    {
        if (&design != design_) {
            return;
        }
        std::lock_guard lock { mutex_ };
        const Site key { unit, declaration, expression };
        const auto existing = entries_.find(key);
        if (existing != entries_.end()) {
            for (const auto& entry : existing->second) {
                if (matches(entry, overlay, selected_generates)) {
                    return;
                }
            }
        }
        if (entry_count_ >= maximum_entries) {
            return;
        }
        Entry entry;
        entry.overlay = overlay;
        entry.selected_generates.assign(
            selected_generates.begin(), selected_generates.end());
        entry.value = value;
        entry.work_delta = work_delta;
        entry.hierarchy_free = hierarchy_free;
        entries_[key].push_back(std::move(entry));
        ++entry_count_;
        if (profile_enabled_) {
            ++admitted_entries_;
        }
    }

    void record_miss()
    {
        if (!profile_enabled_) {
            return;
        }
        std::lock_guard lock { mutex_ };
        ++misses_;
    }

    void record_hit(const std::uint64_t work_delta)
    {
        if (!profile_enabled_) {
            return;
        }
        std::lock_guard lock { mutex_ };
        ++hits_;
        replayed_work_ += work_delta;
    }

    ~VhdlInitializerMemoContext()
    {
        if (!profile_enabled_) {
            return;
        }
        std::fprintf(stderr,
            "FSIM_VHDL_INITIALIZER_MEMO hits=%llu misses=%llu "
            "admitted=%llu replayed_work=%llu entries=%zu\n",
            static_cast<unsigned long long>(hits_),
            static_cast<unsigned long long>(misses_),
            static_cast<unsigned long long>(admitted_entries_),
            static_cast<unsigned long long>(replayed_work_), entry_count_);
    }

    static constexpr std::size_t maximum_entries { 4096U };

    /// Results of pure package functions by callable and arguments
    /// (HirIntegralEvaluator::evaluate_vhdl_callable).
    [[nodiscard]] bool find_call(const CompiledDesign& design,
        const std::string& key, VhdlInitializerValue& value,
        std::uint64_t& work_delta)
    {
        if (&design != design_) {
            return false;
        }
        std::lock_guard lock { mutex_ };
        const auto found = calls_.find(key);
        if (found == calls_.end()) {
            return false;
        }
        value = found->second.first;
        work_delta = found->second.second;
        return true;
    }

    void insert_call(const CompiledDesign& design, std::string key,
        const VhdlInitializerValue& value, const std::uint64_t work_delta)
    {
        if (&design != design_) {
            return;
        }
        std::lock_guard lock { mutex_ };
        if (calls_.size() < maximum_calls) {
            calls_.try_emplace(std::move(key), value, work_delta);
        }
    }

    [[nodiscard]] bool find_integral_call(const CompiledDesign& design,
        const std::string& key, std::optional<std::int64_t>& value,
        std::uint64_t& work_delta)
    {
        if (&design != design_) {
            return false;
        }
        std::lock_guard lock { mutex_ };
        const auto found = integral_calls_.find(key);
        if (found == integral_calls_.end()) {
            return false;
        }
        value = found->second.first;
        work_delta = found->second.second;
        return true;
    }

    void insert_integral_call(const CompiledDesign& design, std::string key,
        const std::optional<std::int64_t> value,
        const std::uint64_t work_delta)
    {
        if (&design != design_) {
            return;
        }
        std::lock_guard lock { mutex_ };
        if (integral_calls_.size() < maximum_calls) {
            integral_calls_.try_emplace(std::move(key), value, work_delta);
        }
    }

    /// Function bodies named by call expressions, for units whose actuals
    /// cannot supply a callable (callable_declaration).
    [[nodiscard]] bool find_callable(const CompiledDesign& design,
        const ExpressionId expression, std::optional<DeclarationId>& callable)
    {
        if (&design != design_) {
            return false;
        }
        std::lock_guard lock { mutex_ };
        const auto found = callables_.find(expression.value());
        if (found == callables_.end()) {
            return false;
        }
        callable = found->second;
        return true;
    }

    void insert_callable(const CompiledDesign& design,
        const ExpressionId expression,
        const std::optional<DeclarationId> callable)
    {
        if (&design != design_) {
            return;
        }
        std::lock_guard lock { mutex_ };
        callables_.try_emplace(expression.value(), callable);
    }

    static constexpr std::size_t maximum_calls { 65536U };

private:
    std::unordered_map<std::string,
        std::pair<std::optional<std::int64_t>, std::uint64_t>> integral_calls_;
    std::unordered_map<std::uint32_t, std::optional<DeclarationId>> callables_;
    const CompiledDesign* design_ { };
    std::unordered_map<std::string,
        std::pair<VhdlInitializerValue, std::uint64_t>> calls_;
    bool profile_enabled_ { };
    std::mutex mutex_;
    std::map<Site, std::vector<Entry>> entries_;
    std::size_t entry_count_ { };
    std::uint64_t hits_ { };
    std::uint64_t misses_ { };
    std::uint64_t admitted_entries_ { };
    std::uint64_t replayed_work_ { };
};

struct VhdlOperatorSelection {
    /// The body of the user operator typing chose, when this fold runs it.
    std::optional<DeclarationId> body;
};

struct VhdlOperatorSelectionMemo {
    /// Held (SharedCacheLock) for each lookup and each insert.
    std::mutex mutex;
    std::unordered_map<std::uint32_t, VhdlOperatorSelection> selections;
};

std::shared_ptr<VhdlInitializerMemoContext>
make_vhdl_initializer_memo_context(const CompiledDesign& design)
{
    return std::make_shared<VhdlInitializerMemoContext>(design);
}

} // namespace detail

std::string systemverilog_string_identity(const std::string_view bytes)
{
    static constexpr std::string_view hexadecimal { "0123456789abcdef" };
    std::string result { "svstring-v1;bytes=" };
    result += std::to_string(bytes.size());
    result += ";hex=";
    for (const char raw_byte : bytes) {
        const auto byte = static_cast<unsigned char>(raw_byte);
        result.push_back(hexadecimal[byte >> 4U]);
        result.push_back(hexadecimal[byte & 0x0fU]);
    }
    return result;
}

namespace {

enum class InferredVhdlTypeClass : std::uint8_t {
    unknown,
    discrete,
    integer,
    physical,
    floating,
    array,
    access,
    file,
    composite,
    protected_type,
};

InferredVhdlTypeClass vhdl_declaration_type_class(
    const CompiledDesign& design, DeclarationId declaration);

const bool semantic_profile_diagnostics_enabled
    = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
// The specialization trace channel names units and declarations as written.
[[nodiscard]] std::string traced_unit_name(const CompiledDesign& design, const UnitId unit)
{
    const auto view = design.find_unit(unit);
    if (view && view->vhdl != nullptr) {
        return view->vhdl->kind == vhdl::UnitKind::architecture
            ? view->vhdl->primary_name + "(" + view->vhdl->name + ")"
            : view->vhdl->name;
    }
    if (view && view->systemverilog != nullptr) {
        return view->systemverilog->name;
    }
    return "unit#" + std::to_string(unit.value());
}

[[nodiscard]] SourceSpanId traced_unit_source(const CompiledDesign& design, const UnitId unit)
{
    const auto view = design.find_unit(unit);
    return view && view->vhdl != nullptr ? view->vhdl->source
        : view && view->systemverilog != nullptr ? view->systemverilog->source
                                                 : SourceSpanId { };
}

[[nodiscard]] std::string traced_declaration_name(const CompiledDesign& design,
    const DeclarationId declaration)
{
    const auto view = design.find_declaration(declaration);
    if (view && view->vhdl != nullptr) {
        return view->vhdl->name;
    }
    if (view && view->systemverilog != nullptr) {
        return view->systemverilog->name;
    }
    return "declaration#" + std::to_string(declaration.value());
}

/// An actual identity in a trace record: identities of large composite
/// values are cut short.
[[nodiscard]] std::string traced_identity(const std::string_view identity)
{
    constexpr std::size_t limit { 96U };
    return identity.size() <= limit ? std::string { identity }
                                    : std::string { identity.substr(0U, limit) } + "...";
}

} // namespace

std::optional<std::string> parse_systemverilog_string_identity(
    const std::string_view identity)
{
    static constexpr std::string_view prefix { "svstring-v1;bytes=" };
    static constexpr std::string_view separator { ";hex=" };
    if (!identity.starts_with(prefix)) {
        return std::nullopt;
    }
    auto remainder = identity.substr(prefix.size());
    const auto separator_offset = remainder.find(separator);
    if (separator_offset == std::string_view::npos) {
        return std::nullopt;
    }
    std::size_t byte_count { };
    const auto count = remainder.substr(0U, separator_offset);
    const auto parsed = std::from_chars(
        count.data(), count.data() + count.size(), byte_count);
    if (count.empty() || parsed.ec != std::errc { }
        || parsed.ptr != count.data() + count.size()) {
        return std::nullopt;
    }
    const auto hexadecimal = remainder.substr(
        separator_offset + separator.size());
    if (hexadecimal.size() % 2U != 0U
        || byte_count != hexadecimal.size() / 2U) {
        return std::nullopt;
    }
    const auto digit = [](const char character)
        -> std::optional<unsigned char> {
        if (character >= '0' && character <= '9') {
            return static_cast<unsigned char>(character - '0');
        }
        if (character >= 'a' && character <= 'f') {
            return static_cast<unsigned char>(
                character - 'a' + 10);
        }
        if (character >= 'A' && character <= 'F') {
            return static_cast<unsigned char>(
                character - 'A' + 10);
        }
        return std::nullopt;
    };
    std::string bytes;
    bytes.reserve(byte_count);
    for (std::size_t offset = 0U; offset < hexadecimal.size();
         offset += 2U) {
        const auto high = digit(hexadecimal[offset]);
        const auto low = digit(hexadecimal[offset + 1U]);
        if (!high || !low) {
            return std::nullopt;
        }
        bytes.push_back(static_cast<char>((*high << 4U) | *low));
    }
    return bytes;
}

namespace {

using support::normalized_library;

// Whether `subtype` denotes STD.STANDARD's STRING (16.3): its written mark's
// stored identity (12.3), followed through retained subtype and alias
// declarations (6.3), or the predefined array type a subtype the front end
// made up records. STANDARD is compiler-served, so a retained array type is
// never its STRING.
bool vhdl_is_predefined_standard_string(
    const SpecializedHirUnit& unit,
    const vhdl::SubtypeIndication& subtype,
    const ScopeId use_scope)
{
    if (subtype.domain != vhdl::ValueDomain::string) {
        return false;
    }
    const auto resolver = CompiledDesignResolver { unit };
    std::set<TypeId> visiting;
    const auto resolves_to_standard_string =
        [&](const auto& self, const TypeId type_id, const ScopeId scope,
            const vhdl::SubtypeIndication* written) -> bool {
        if (type_id.valid()) {
            if (!visiting.insert(type_id).second) {
                return false;
            }
            const auto type = unit.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return false;
            }
            const auto& definition = *type->vhdl;
            if (definition.form != vhdl::TypeForm::subtype
                && definition.form != vhdl::TypeForm::alias) {
                return false;
            }
            const auto declaration
                = unit.find_declaration(definition.declaration);
            const auto base_scope
                = declaration && declaration->vhdl != nullptr
                ? declaration->vhdl->scope : scope;
            return support::with_stack([&] {
                return self(self, definition.base.type_mark.target,
                    base_scope, &definition.base);
            });
        }
        if (written == nullptr) {
            return false;
        }
        if (const auto stored
            = resolver.stored_vhdl_type_identity(*written, scope)) {
            if (stored->type) {
                return support::with_stack([&] {
                    return self(self, *stored->type, scope, nullptr);
                });
            }
            return stored->builtin_type
                == vhdl::BuiltinTypeIdentity::std_standard_string;
        }
        return written->builtin_type
            == vhdl::BuiltinTypeIdentity::std_standard_string;
    };
    return resolves_to_standard_string(resolves_to_standard_string,
        subtype.type_mark.target, use_scope, &subtype);
}

bool systemverilog_actual_form(const sv::DeclarationForm form)
{
    return form == sv::DeclarationForm::parameter
        || form == sv::DeclarationForm::type_parameter;
}

bool vhdl_evaluable_value_form(const vhdl::DeclarationForm form)
{
    return form == vhdl::DeclarationForm::generic_constant
        || form == vhdl::DeclarationForm::constant
        || form == vhdl::DeclarationForm::enumeration_literal
        || form == vhdl::DeclarationForm::port
        || form == vhdl::DeclarationForm::variable
        || form == vhdl::DeclarationForm::generate_parameter;
}

bool vhdl_type_declaration_form(const vhdl::DeclarationForm form)
{
    return form == vhdl::DeclarationForm::type
        || form == vhdl::DeclarationForm::subtype
        || form == vhdl::DeclarationForm::generic_type;
}

bool vhdl_attribute_prefix_form(const vhdl::DeclarationForm form)
{
    return vhdl_type_declaration_form(form)
        || vhdl_evaluable_value_form(form)
        || form == vhdl::DeclarationForm::signal
        || form == vhdl::DeclarationForm::alias;
}

bool declaration_belongs_to(const CompiledDesign& design,
    const DeclarationId declaration, const UnitId unit)
{
    if (!declaration.valid()
        || declaration.value() >= design.semantics.declarations().size()) {
        return false;
    }
    const auto scope
        = design.semantics.declarations()[declaration.value()].scope;
    return scope.valid() && scope.value() < design.semantics.scopes().size()
        && design.semantics.scopes()[scope.value()].unit == unit;
}

// The VHDL entity declaration whose region holds `declaration` (a generic or
// port of its interface lists, IEEE 1076-2019 3.2.2), by the declaration's
// stored scope; none when another unit holds it (a component declaration's
// local generics belong to the unit declaring the component).
std::optional<UnitId> declaring_vhdl_entity(
    const CompiledDesign& design, const DeclarationId declaration)
{
    if (!declaration.valid()
        || declaration.value() >= design.semantics.declarations().size()) {
        return std::nullopt;
    }
    const auto scope
        = design.semantics.declarations()[declaration.value()].scope;
    if (!scope.valid() || scope.value() >= design.semantics.scopes().size()) {
        return std::nullopt;
    }
    const auto unit_id = design.semantics.scopes()[scope.value()].unit;
    const auto unit = design.find_unit(unit_id);
    if (!unit || unit->vhdl == nullptr
        || unit->vhdl->kind != vhdl::UnitKind::entity) {
        return std::nullopt;
    }
    return unit_id;
}

const vhdl::Unit* primary_entity(
    const CompiledDesign& design, const vhdl::Unit& architecture)
{
    if (architecture.kind != vhdl::UnitKind::architecture) {
        return nullptr;
    }
    // BD2 E1 R1b: the first entity (table order) among the units whose name
    // equals the architecture's primary name ignoring case (hub index), by
    // the former predicate.
    const auto is_entity = [&](const vhdl::Unit& candidate) {
        return candidate.kind == vhdl::UnitKind::entity
            && support::equal_ignoring_ascii_case(
                normalized_library(candidate.library),
                normalized_library(architecture.library))
            && support::equal_ignoring_ascii_case(
                candidate.name, architecture.primary_name);
    };
    return checked_find(
        "compiled_design_specialization.cpp:primary_entity: entity of the "
        "architecture",
        [&]() -> const vhdl::Unit* {
            const auto units = design.vhdl_units();
            for (const auto position : design.vhdl_units_named_ignoring_case(
                     architecture.primary_name)) {
                if (is_entity(units[position])) {
                    return &units[position];
                }
            }
            return nullptr;
        },
        [&]() -> const vhdl::Unit* {
            const auto found = std::ranges::find_if(
                design.vhdl_units(), is_entity);
            return found == design.vhdl_units().end() ? nullptr : &*found;
        });
}

void add_systemverilog_actuals(const CompiledDesign& design,
    const sv::Unit& unit, std::set<DeclarationId>& allowed)
{
    for (const auto id : unit.declarations) {
        const auto declaration = design.find_declaration(id);
        if (declaration_belongs_to(design, id, unit.id)
            && declaration && declaration->systemverilog != nullptr
            && (systemverilog_actual_form(
                    declaration->systemverilog->form)
                || declaration->systemverilog->array_parameter)) {
            allowed.insert(id);
        }
    }
}

void add_vhdl_actuals(const CompiledDesign& design,
    const vhdl::Unit& unit, std::set<DeclarationId>& allowed)
{
    for (const auto id : unit.declarations) {
        const auto declaration = design.find_declaration(id);
        if (declaration_belongs_to(design, id, unit.id)
            && declaration && declaration->vhdl != nullptr
            && vhdl::is_generic_formal(declaration->vhdl->form)) {
            allowed.insert(id);
        }
    }
}

std::optional<DeclarationId> find_systemverilog_actual(
    const CompiledDesign& design, const sv::Unit& unit,
    const std::string_view name)
{
    const CompiledDeclarationPredicate actual
        = [&](const CompiledDeclarationView& declaration) {
              return declaration.systemverilog != nullptr
                  && declaration_belongs_to(
                      design, declaration.systemverilog->id, unit.id)
                  && (systemverilog_actual_form(
                          declaration.systemverilog->form)
                      || declaration.systemverilog->array_parameter);
          };
    return CompiledDesignResolver { design, unit.id }
        .resolve_systemverilog(name, unit.scope, actual, false)
        .unique();
}

std::optional<DeclarationId> find_vhdl_actual(
    const CompiledDesign& design, const vhdl::Unit& unit,
    const std::string_view name)
{
    for (const auto id : unit.declarations) {
        const auto declaration = design.find_declaration(id);
        if (declaration_belongs_to(design, id, unit.id) && declaration
            && declaration->vhdl != nullptr
            && vhdl::is_generic_formal(declaration->vhdl->form)
            && support::equal_ignoring_ascii_case(
                declaration->vhdl->name, name)) {
            return id;
        }
    }
    return std::nullopt;
}

std::optional<DeclarationId> find_named_actual(
    const CompiledDesign& design, const CompiledUnitView& selected,
    const std::string_view name)
{
    if (selected.systemverilog != nullptr) {
        return find_systemverilog_actual(
            design, *selected.systemverilog, name);
    }
    if (selected.vhdl == nullptr) {
        return std::nullopt;
    }
    if (const auto* entity = primary_entity(
            design, *selected.vhdl)) {
        if (const auto declaration = find_vhdl_actual(
                design, *entity, name)) {
            return declaration;
        }
    }
    return find_vhdl_actual(design, *selected.vhdl, name);
}

struct ActualDependencies {
    std::set<DeclarationId> declarations;
    std::set<TypeId> types;
};

std::optional<ActualDependencies> validate_actuals(
    const CompiledDesign& design,
    const std::set<DeclarationId>& allowed,
    const std::span<const SpecializedHirActualIdentity> actuals)
{
    ActualDependencies result;
    for (const auto& actual : actuals) {
        // A type actual's context belongs to another unit; it neither binds
        // a formal nor makes this unit's expressions residual.
        if (actual.type_context) {
            if (allowed.contains(actual.declaration)
                || !design.find_declaration(actual.declaration)) {
                return std::nullopt;
            }
            continue;
        }
        if (!allowed.contains(actual.declaration)
            || !result.declarations.insert(actual.declaration).second) {
            return std::nullopt;
        }
        const auto declaration = design.find_declaration(
            actual.declaration);
        if (!declaration) {
            return std::nullopt;
        }
        if (declaration->systemverilog != nullptr
            && declaration->systemverilog->declared_type) {
            result.types.insert(
                *declaration->systemverilog->declared_type);
        }
        if (declaration->vhdl != nullptr
            && declaration->vhdl->declared_type) {
            result.types.insert(*declaration->vhdl->declared_type);
        }
    }
    return result;
}

bool intersects(const ResidualDependencies& dependencies,
    const ActualDependencies& actuals)
{
    const auto declaration_intersects = [&](const auto& values) {
        return std::ranges::any_of(values, [&](const DeclarationId id) {
            return actuals.declarations.contains(id);
        });
    };
    return declaration_intersects(dependencies.parameters)
        || declaration_intersects(dependencies.generics)
        || std::ranges::any_of(
            dependencies.types, [&](const TypeId id) {
                return actuals.types.contains(id);
            });
}

// BD2 E1 R1: reads the design's per-unit SystemVerilog expression index
// (the expressions whose scope belongs to the unit) instead of testing every
// expression of the linked design; callers canonicalize the output, so the
// per-unit order is immaterial.
void collect_expressions(const CompiledDesign& design,
    const std::set<UnitId>& units, const ActualDependencies& actuals,
    std::vector<ExpressionId>& output)
{
    if (actuals.declarations.empty() && actuals.types.empty()) {
        // intersects() cannot hold without an actual.
        return;
    }
    const auto& expressions = design.systemverilog_hir.expressions();
    // Callers canonicalize the output, so the added ids compare sorted.
    const auto added = checked_find(
        "compiled_design_specialization.cpp:collect_expressions: "
        "SystemVerilog expressions of the units",
        [&] {
            std::vector<ExpressionId> ids;
            for (const auto unit : units) {
                const auto& items = design.systemverilog_unit_items(unit);
                for (const auto position : items.expressions) {
                    const auto& expression = expressions[position];
                    if (!expression.folded
                        && intersects(expression.dependencies, actuals)) {
                        ids.push_back(expression.id);
                    }
                }
            }
            return ids;
        },
        [&] {
            std::vector<ExpressionId> ids;
            for (const auto& expression : expressions) {
                if (!expression.folded
                    && expression.scope.valid()
                    && expression.scope.value()
                        < design.semantics.scopes().size()
                    && units.contains(design.semantics
                            .scopes()[expression.scope.value()].unit)
                    && intersects(expression.dependencies, actuals)) {
                    ids.push_back(expression.id);
                }
            }
            return ids;
        },
        [](auto indexed, auto scanned) {
            std::ranges::sort(indexed);
            std::ranges::sort(scanned);
            return indexed == scanned;
        });
    output.insert(output.end(), added.begin(), added.end());
}

// The VHDL variant reads the design's per-unit expression index instead of
// testing every expression of the linked design. The index lists the
// expressions whose scope belongs to the unit, which is exactly what
// the scope test of the former SystemVerilog scan; callers canonicalize the output, so the
// per-unit order is immaterial.
void collect_vhdl_expressions(const CompiledDesign& design,
    const std::set<UnitId>& units, const ActualDependencies& actuals,
    std::vector<ExpressionId>& output)
{
    if (actuals.declarations.empty() && actuals.types.empty()) {
        // intersects() cannot hold without an actual.
        return;
    }
    const auto& expressions = design.vhdl_hir.expressions();
    for (const auto unit : units) {
        const auto* items = design.vhdl_unit_items(unit);
        for (const auto position : items->expressions) {
            const auto& expression = expressions[position];
            if (!expression.folded
                && intersects(expression.dependencies, actuals)) {
                output.push_back(expression.id);
            }
        }
    }
}

template <typename Generate>
void collect_generate(const Generate& generate,
    const ActualDependencies& actuals,
    std::vector<DeclarationId>& output)
{
    if (intersects(generate.dependencies, actuals)) {
        output.push_back(generate.declaration);
    }
    for (const auto& nested : generate.nested) {
        collect_generate(nested, actuals, output);
    }
}

template <typename Unit>
void collect_generates(const Unit& unit,
    const ActualDependencies& actuals,
    std::vector<DeclarationId>& output)
{
    for (const auto& generate : unit.generates) {
        collect_generate(generate, actuals, output);
    }
}

template <typename Id>
void canonicalize(std::vector<Id>& ids)
{
    std::ranges::sort(ids);
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}

bool scope_belongs_to(const CompiledDesign& design, const ScopeId scope,
    const std::vector<UnitId>& units)
{
    return scope.valid() && scope.value() < design.semantics.scopes().size()
        && std::ranges::binary_search(
            units, design.semantics.scopes()[scope.value()].unit);
}

template <typename Record, typename Id>
const Record* find_replacement(
    const std::vector<Record>& records, const Id id)
{
    if (semantic_profile_diagnostics_enabled) {
        struct LookupProfile {
            explicit LookupProfile(const char* record_kind)
                : record_kind { record_kind }
            {
            }

            ~LookupProfile()
            {
                std::fprintf(stderr,
                    "FSIM_REPLACEMENT_LOOKUP type=%s empty=%llu "
                    "below_front=%llu above_back=%llu inside_hit=%llu "
                    "inside_miss=%llu dense_candidate_hit=%llu "
                    "dense_candidate_miss=%llu\n",
                    record_kind,
                    static_cast<unsigned long long>(empty),
                    static_cast<unsigned long long>(below_front),
                    static_cast<unsigned long long>(above_back),
                    static_cast<unsigned long long>(inside_hit),
                    static_cast<unsigned long long>(inside_miss),
                    static_cast<unsigned long long>(dense_candidate_hit),
                    static_cast<unsigned long long>(dense_candidate_miss));
            }

            const char* record_kind;
            std::uint64_t empty { };
            std::uint64_t below_front { };
            std::uint64_t above_back { };
            std::uint64_t inside_hit { };
            std::uint64_t inside_miss { };
            std::uint64_t dense_candidate_hit { };
            std::uint64_t dense_candidate_miss { };
        };

        const auto record_kind = [] {
            if constexpr (std::is_same_v<Id, DeclarationId>) {
                return "declaration";
            } else if constexpr (std::is_same_v<Id, ExpressionId>) {
                return "expression";
            } else {
                return "other";
            }
        };
        static thread_local LookupProfile profile { record_kind() };
        const auto increment = [](std::uint64_t& counter) { ++counter; };
        if (records.empty()) {
            increment(profile.empty);
        } else {
            const auto first_id = records.front().id;
            const auto last_id = records.back().id;
            if (id.value() >= first_id.value()) {
                const auto offset = static_cast<std::size_t>(
                    id.value() - first_id.value());
                if (offset < records.size()) {
                    increment(records[offset].id == id
                            ? profile.dense_candidate_hit
                            : profile.dense_candidate_miss);
                }
            }
            if (id < first_id) {
                increment(profile.below_front);
            } else if (last_id < id) {
                increment(profile.above_back);
            }
        }

        const auto found = std::ranges::lower_bound(
            records, id, { }, &Record::id);
        const auto matched = found != records.end() && found->id == id;
        if (!records.empty() && !(id < records.front().id)
            && !(records.back().id < id)) {
            increment(matched ? profile.inside_hit : profile.inside_miss);
        }
        return matched ? &*found : nullptr;
    }

    // Records are sorted by id and usually dense: an id outside their range
    // misses, and one at its dense position needs no search.
    if (records.empty() || id < records.front().id
        || records.back().id < id) {
        return nullptr;
    }
    if (const auto offset = static_cast<std::size_t>(
            id.value() - records.front().id.value());
        offset < records.size() && records[offset].id == id) {
        return &records[offset];
    }
    const auto found = std::ranges::lower_bound(
        records, id, { }, &Record::id);
    return found != records.end() && found->id == id
        ? &*found
        : nullptr;
}

std::uint64_t next_vhdl_initializer_profile_id() noexcept
{
    static std::atomic<std::uint64_t> next_id { 1U };
    return next_id.fetch_add(1U, std::memory_order_relaxed);
}

// A later replacement of a record already replaced supersedes it: each
// completion of a VHDL object's subtype (an element constraint, then index
// ranges from its actual, IEEE 1076-2019 6.5.6.3) builds on the one before
// (gate BE R4 V28).
template <typename Record>
void upsert_replacement(std::vector<Record>& records, Record replacement)
{
    const auto found = std::ranges::lower_bound(
        records, replacement.id, { }, &Record::id);
    if (found != records.end() && found->id == replacement.id) {
        *found = std::move(replacement);
        return;
    }
    records.insert(found, std::move(replacement));
}

template <typename Record>
bool insert_replacement(std::vector<Record>& records, Record replacement)
{
    const auto found = std::ranges::lower_bound(
        records, replacement.id, { }, &Record::id);
    if (found != records.end() && found->id == replacement.id) {
        return false;
    }
    records.insert(found, std::move(replacement));
    return true;
}

template <typename Record, typename Identity>
bool valid_scoped_replacement(const CompiledDesign& design,
    const std::vector<UnitId>& units, const Record& replacement,
    const Record* original, const std::vector<Identity>& identities)
{
    if (original == nullptr || !replacement.id.valid()
        || replacement.id.value() >= identities.size()) {
        return false;
    }
    const auto& identity = identities[replacement.id.value()];
    return identity.id == replacement.id
        && scope_belongs_to(design, identity.scope, units)
        && replacement.scope == original->scope
        && replacement.scope == identity.scope
        && replacement.source == original->source
        && replacement.origin == original->origin;
}

// The record of `id` in a derived parameter specialization's layer (sorted
// by id), or null.
const vhdl::Declaration* find_parameter_declaration(
    const std::vector<vhdl::Declaration>& records,
    const DeclarationId id) noexcept
{
    if (records.empty()) {
        return nullptr;
    }
    const auto found = std::ranges::lower_bound(
        records, id, { }, &vhdl::Declaration::id);
    return found != records.end() && found->id == id ? &*found : nullptr;
}

// Whether `formal` is a formal of a callable (IEEE 1076-2008 4.2.2.1): it
// is declared in the callable's own declarative region and is one of the
// callable's formals. A subprogram body's formals and its profile's (a
// package declaration's subprogram declaration) are both formals.
bool vhdl_callable_formal(
    const CompiledDesign& design, const DeclarationId formal)
{
    if (!formal.valid()
        || formal.value() >= design.semantics.declarations().size()) {
        return false;
    }
    const auto original = design.find_declaration(formal);
    if (!original || original->vhdl == nullptr) {
        return false;
    }
    const auto& identity = design.semantics.declarations()[formal.value()];
    if (identity.id != formal || identity.scope != original->vhdl->scope) {
        return false;
    }
    const auto callable_id
        = design.callable_of_scope(original->vhdl->scope);
    if (!callable_id) {
        return false;
    }
    const auto callable = design.find_declaration(*callable_id);
    if (!callable || callable->vhdl == nullptr
        || !callable->vhdl->callable
        || callable->vhdl->nested_scope != original->vhdl->scope) {
        return false;
    }
    // A callable's own formal list (its arity), not a design table.
    const auto& formals = callable->vhdl->callable->formals;
    return std::ranges::find(formals, formal) != formals.end();
}

template <typename Record>
bool valid_type_replacement(const CompiledDesign& design,
    const std::vector<UnitId>& units, const Record& replacement,
    const Record* original)
{
    if (original == nullptr || !replacement.id.valid()
        || replacement.id.value() >= design.semantics.types().size()) {
        return false;
    }
    const auto& identity
        = design.semantics.types()[replacement.id.value()];
    return identity.id == replacement.id
        && scope_belongs_to(design, identity.scope, units)
        && replacement.declaration == original->declaration
        && replacement.source == original->source
        && replacement.origin == original->origin;
}

template <typename Generate>
bool contains_generate(const std::vector<Generate>& generates,
    const DeclarationId declaration)
{
    return std::ranges::any_of(generates, [&](const auto& generate) {
        return generate.declaration == declaration
            || contains_generate(generate.nested, declaration);
    });
}

bool is_generate_declaration(const CompiledDesign& design,
    const Language language, const std::vector<UnitId>& units,
    const DeclarationId declaration)
{
    return std::ranges::any_of(units, [&](const UnitId unit) {
        const auto view = design.find_unit(unit);
        if (!view) {
            return false;
        }
        if (language == Language::vhdl) {
            return view->vhdl != nullptr
                && contains_generate(
                    view->vhdl->generates, declaration);
        }
        return view->systemverilog != nullptr
            && contains_generate(
                view->systemverilog->generates, declaration);
    });
}

template <typename Generate, typename AppendGenerate>
void collect_generate_instance_ids(const Generate& generate,
    std::vector<InstanceId>& instances, AppendGenerate append_generate)
{
    instances.insert(instances.end(),
        generate.instances.begin(), generate.instances.end());
    append_generate(generate.declaration, generate.instances);
    for (const auto& nested : generate.nested) {
        collect_generate_instance_ids(
            nested, instances, append_generate);
    }
}

template <typename Unit, typename AppendGenerate>
void collect_unit_instance_ids(const Unit& unit,
    std::vector<InstanceId>& instances, AppendGenerate append_generate)
{
    instances.insert(instances.end(),
        unit.instances.begin(), unit.instances.end());
    for (const auto& generate : unit.generates) {
        collect_generate_instance_ids(
            generate, instances, append_generate);
    }
}

template <typename AppendGenerate>
std::vector<InstanceId> collect_instance_ids(const CompiledDesign& design,
    const Language language, const std::vector<UnitId>& units,
    AppendGenerate append_generate)
{
    std::vector<InstanceId> result;
    for (const auto unit : units) {
        const auto view = design.find_unit(unit);
        if (!view) {
            continue;
        }
        if (language == Language::vhdl) {
            if (view->vhdl != nullptr) {
                collect_unit_instance_ids(
                    *view->vhdl, result, append_generate);
            }
            continue;
        }
        if (view->systemverilog != nullptr) {
            collect_unit_instance_ids(
                *view->systemverilog, result, append_generate);
        }
    }
    canonicalize(result);
    return result;
}

// The name a VHDL call node designates: the type mark of a qualified
// expression, otherwise the node's text.
std::string_view vhdl_call_designator(const vhdl::Expression& expression)
{
    return expression.marker == support::ExpressionMarker::vhdl_qualified
        ? std::string_view { expression.marker_argument }
        : std::string_view { expression.text };
}

std::string normalized_token(const std::string_view input)
{
    std::string result;
    result.reserve(input.size());
    for (const char raw_character : input) {
        const auto character
            = static_cast<unsigned char>(raw_character);
        if (character != '_' && !std::isspace(character)) {
            result.push_back(static_cast<char>(std::tolower(character)));
        }
    }
    return result;
}

std::optional<std::uint64_t> parse_unsigned(
    const std::string_view text, const unsigned base)
{
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value { };
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), value,
        static_cast<int>(base));
    if (parsed.ec != std::errc { }
        || parsed.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::int64_t> signed_bits(
    const std::uint64_t value, const std::size_t width,
    const bool is_signed)
{
    if (width == 0U) {
        return std::nullopt;
    }
    if (width > 64U) {
        return value
                <= static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max())
            ? std::optional { static_cast<std::int64_t>(value) }
            : std::nullopt;
    }
    if (!is_signed || width == 64U) {
        if (!is_signed
            && value > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max())) {
            return std::nullopt;
        }
        if (width == 64U && is_signed
            && (value & (std::uint64_t { 1 } << 63U)) != 0U) {
            const auto magnitude = (~value) + 1U;
            if (magnitude == (std::uint64_t { 1 } << 63U)) {
                return std::numeric_limits<std::int64_t>::min();
            }
            return -static_cast<std::int64_t>(magnitude);
        }
        return static_cast<std::int64_t>(value);
    }
    const auto sign = std::uint64_t { 1 } << (width - 1U);
    if ((value & sign) == 0U) {
        return static_cast<std::int64_t>(value);
    }
    const auto mask = (std::uint64_t { 1 } << width) - 1U;
    return -static_cast<std::int64_t>(((~value) & mask) + 1U);
}

std::optional<std::int64_t> parse_systemverilog_bits(
    const std::string_view bits, const bool signed_value)
{
    if (bits.empty()
        || std::ranges::any_of(bits, [](const char bit) {
               return bit != '0' && bit != '1';
           })) {
        return std::nullopt;
    }
    auto narrowed = bits;
    auto narrowed_signed = signed_value;
    if (bits.size() > 64U) {
        const auto prefix = bits.substr(0U, bits.size() - 64U);
        const auto extension = signed_value && bits.front() == '1'
            ? '1'
            : '0';
        if (!std::ranges::all_of(
                prefix, [&](const char bit) { return bit == extension; })) {
            return std::nullopt;
        }
        narrowed = bits.substr(bits.size() - 64U);
        narrowed_signed = signed_value && extension == '1';
    }
    const auto value = parse_unsigned(narrowed, 2U);
    return value
        ? signed_bits(*value, narrowed.size(), narrowed_signed)
        : std::nullopt;
}

std::optional<std::int64_t> parse_systemverilog_canonical(
    const std::string_view text)
{
    if (!text.starts_with("svconst-v3:")) {
        return std::nullopt;
    }
    const auto value_marker = text.rfind(":v=");
    if (value_marker == std::string_view::npos) {
        return std::nullopt;
    }
    const auto bits = text.substr(value_marker + 3U);
    const auto signed_value
        = text.find(":s=1:") != std::string_view::npos;
    return parse_systemverilog_bits(bits, signed_value);
}

std::optional<std::int64_t> parse_based_literal(
    const std::string_view normalized)
{
    const auto quote = normalized.find('\'');
    if (quote == std::string_view::npos) {
        const auto first_hash = normalized.find('#');
        const auto second_hash = normalized.rfind('#');
        if (first_hash == std::string_view::npos
            || first_hash == second_hash) {
            return std::nullopt;
        }
        const auto base = parse_unsigned(
            normalized.substr(0U, first_hash), 10U);
        if (!base || *base < 2U || *base > 36U) {
            return std::nullopt;
        }
        const auto value = parse_unsigned(normalized.substr(
            first_hash + 1U, second_hash - first_hash - 1U),
            static_cast<unsigned>(*base));
        if (!value
            || *value > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max())) {
            return std::nullopt;
        }
        // A based literal's exponent scales by its base (IEEE 1076-2008
        // 15.5.3): 16#E#E1 is 224.
        auto exponent_text = normalized.substr(second_hash + 1U);
        if (!exponent_text.empty()
            && (exponent_text.front() == 'e' || exponent_text.front() == 'E')) {
            exponent_text.remove_prefix(1U);
            if (!exponent_text.empty() && exponent_text.front() == '+') {
                exponent_text.remove_prefix(1U);
            }
            const auto exponent = parse_unsigned(exponent_text, 10U);
            if (!exponent) {
                return std::nullopt;
            }
            auto scaled = *value;
            for (std::uint64_t step { }; step < *exponent; ++step) {
                if (scaled > static_cast<std::uint64_t>(
                        std::numeric_limits<std::int64_t>::max())
                        / *base) {
                    return std::nullopt;
                }
                scaled *= *base;
            }
            return static_cast<std::int64_t>(scaled);
        }
        return static_cast<std::int64_t>(*value);
    }

    const auto width = quote == 0U
        ? std::optional<std::uint64_t> { }
        : parse_unsigned(normalized.substr(0U, quote), 10U);
    auto cursor = quote + 1U;
    bool is_signed { };
    if (cursor < normalized.size() && normalized[cursor] == 's') {
        is_signed = true;
        ++cursor;
    }
    if (cursor >= normalized.size()) {
        return std::nullopt;
    }
    if (normalized[cursor] == '0' || normalized[cursor] == '1') {
        return normalized[cursor] == '0' ? 0 : 1;
    }
    unsigned base { };
    switch (normalized[cursor++]) {
    case 'b':
        base = 2U;
        break;
    case 'o':
        base = 8U;
        break;
    case 'd':
        base = 10U;
        break;
    case 'h':
        base = 16U;
        break;
    default:
        return std::nullopt;
    }
    const auto digits = normalized.substr(cursor);
    if (digits.empty()
        || std::ranges::any_of(digits, [](const char digit) {
               return digit == 'x' || digit == 'z' || digit == '?';
           })) {
        return std::nullopt;
    }
    const auto value = parse_unsigned(digits, base);
    if (!value) {
        return std::nullopt;
    }
    const auto effective_width = width.value_or(
        std::max<std::uint64_t>(1U,
            base == 2U ? digits.size()
                      : base == 8U ? digits.size() * 3U
                                   : base == 16U ? digits.size() * 4U
                                                 : 64U));
    return signed_bits(*value,
        static_cast<std::size_t>(effective_width), is_signed);
}

std::optional<std::int64_t> parse_integral_identity(std::string_view);

std::optional<std::int64_t> parse_integral_identity_uncached(
    const std::string_view input)
{
    if (const auto canonical = parse_systemverilog_canonical(input)) {
        return canonical;
    }
    if (const auto marker = input.rfind(";value=");
        input.starts_with("vhdlconst-v1;")
        && marker != std::string_view::npos) {
        return parse_integral_identity(input.substr(marker + 7U));
    }
    const auto normalized = normalized_token(input);
    if (normalized == "true") {
        return 1;
    }
    if (normalized == "false") {
        return 0;
    }
    if (const auto based = parse_based_literal(normalized)) {
        return based;
    }
    std::int64_t value { };
    const auto parsed = std::from_chars(normalized.data(),
        normalized.data() + normalized.size(), value, 10);
    if (parsed.ec != std::errc { }
        || parsed.ptr != normalized.data() + normalized.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::int64_t> parse_integral_identity_direct(
    const std::string_view input)
{
    if (input.starts_with("svconst-v3:")) {
        return parse_systemverilog_canonical(input);
    }
    std::int64_t value { };
    const auto parsed = std::from_chars(
        input.data(), input.data() + input.size(), value, 10);
    return parsed.ec == std::errc { }
            && parsed.ptr == input.data() + input.size()
        ? std::optional { value } : std::nullopt;
}

std::optional<std::int64_t> parse_integral_identity(
    const std::string_view input)
{
    // Only canonical identities and complete decimal values use the pure
    // parser. A failed direct parse still takes the original locale-sensitive
    // normalization path, so changing LC_CTYPE cannot stale its result.
    if (!input.empty()
        && (input.starts_with("svconst-v3:") || input.front() == '-'
            || (input.front() >= '0' && input.front() <= '9'))) {
        static constinit thread_local detail::IntegralIdentityMemo memo {
            &parse_integral_identity_direct
        };
        if (const auto value = memo.parse(input)) {
            return value;
        }
    }
    return parse_integral_identity_uncached(input);
}

std::optional<bool> systemverilog_unbounded_identity(
    const std::string_view identity)
{
    if (normalized_token(identity) == "$") {
        return true;
    }
    static constexpr std::string_view prefix { "svconst-v3:b=" };
    if (identity.starts_with(prefix)) {
        const auto remainder = identity.substr(prefix.size());
        if (remainder.size() < 2U || remainder[1U] != ':') {
            return std::nullopt;
        }
        if (remainder.front() == '0') {
            return false;
        }
        return remainder.front() == '1'
            ? std::optional<bool> { true }
            : std::nullopt;
    }
    if (parse_integral_identity(identity)
        || parse_systemverilog_string_identity(identity)) {
        return false;
    }
    return std::nullopt;
}

constexpr std::uint64_t maximum_systemverilog_constant_work_units
    = 64U * 1024U * 1024U;

std::optional<std::uint64_t> systemverilog_explicit_width(
    const std::string_view identity)
{
    if (identity.starts_with("svconst-v3:")) {
        constexpr std::string_view marker { ":w=" };
        const auto begin = identity.find(marker);
        if (begin == std::string_view::npos) {
            return std::nullopt;
        }
        const auto width_begin = begin + marker.size();
        const auto width_end = identity.find(':', width_begin);
        if (width_end == std::string_view::npos) {
            return std::nullopt;
        }
        return parse_unsigned(
            identity.substr(width_begin, width_end - width_begin), 10U);
    }
    const auto quote = identity.find('\'');
    if (quote == std::string_view::npos || quote == 0U) {
        return std::nullopt;
    }
    return parse_unsigned(identity.substr(0U, quote), 10U);
}

std::optional<std::uint64_t> systemverilog_expression_width(
    const SpecializedHirUnit& unit, const ExpressionId expression,
    std::set<ExpressionId>& active)
{
    if (!active.insert(expression).second) {
        return std::nullopt;
    }
    const auto finish = [&](const std::optional<std::uint64_t> width) {
        active.erase(expression);
        return width;
    };
    const auto view = unit.find_expression(expression);
    if (!view || view->systemverilog == nullptr) {
        return finish(std::nullopt);
    }
    const auto& record = *view->systemverilog;
    if (const auto width = systemverilog_explicit_width(record.text)) {
        return finish(width);
    }
    if (record.kind == sv::ExpressionKind::name
        && record.referenced_name && record.referenced_name->selected) {
        const auto declaration = unit.find_declaration(
            *record.referenced_name->selected);
        if (declaration && declaration->systemverilog != nullptr
            && declaration->systemverilog->type
            && declaration->systemverilog->type->executable_width) {
            return finish(
                declaration->systemverilog->type->executable_width);
        }
        const auto actual = std::ranges::find(
            unit.specialization().actual_identities,
            *record.referenced_name->selected,
            &SpecializedHirActualIdentity::declaration);
        if (actual != unit.specialization().actual_identities.end()) {
            return finish(systemverilog_explicit_width(actual->identity));
        }
    }
    if (sv::is_expression_size_cast(record)) {
        const auto size_operand = sv::systemverilog_cast_size_operand(record);
        const auto cast_width = size_operand
            ? unit.evaluate_integral_expression(*size_operand)
            : std::nullopt;
        if (!cast_width || *cast_width <= 0
            || static_cast<std::uint64_t>(*cast_width)
                > std::numeric_limits<std::size_t>::max()) {
            return finish(std::nullopt);
        }
        return finish(static_cast<std::uint64_t>(*cast_width));
    }
    if (record.kind == sv::ExpressionKind::call
        && record.marker == support::ExpressionMarker::sv_cast
        && record.cast_target
            == support::SystemVerilogCastTarget::type_operator) {
        const auto described = record.type_operand.empty()
            ? std::nullopt
            : describe_systemverilog_type(
                  unit, record.type_operand.front(), record.scope);
        return finish(described && described->unpacked.empty()
                ? described->bits
                : std::nullopt);
    }
    if (record.kind == sv::ExpressionKind::call
        && record.marker == support::ExpressionMarker::sv_cast) {
        const auto cast_width = parse_unsigned(
            std::string_view { record.marker_argument }, 10U);
        if (cast_width) {
            return finish(cast_width);
        }
    }
    std::optional<std::uint64_t> width;
    for (const auto operand : record.operands) {
        const auto operand_width = systemverilog_expression_width(
            unit, operand, active);
        if (!operand_width) {
            continue;
        }
        width = std::max(width.value_or(0U), *operand_width);
    }
    return finish(width);
}

bool systemverilog_multiplication_exceeds_work_limit(
    const SpecializedHirUnit& unit, const ExpressionId expression)
{
    const auto view = unit.find_expression(expression);
    if (!view || view->systemverilog == nullptr
        || view->systemverilog->kind != sv::ExpressionKind::binary
        || view->systemverilog->text != "*"
        || view->systemverilog->operands.size() != 2U) {
        return false;
    }
    std::set<ExpressionId> active;
    const auto left = systemverilog_expression_width(
        unit, view->systemverilog->operands.front(), active);
    const auto right = systemverilog_expression_width(
        unit, view->systemverilog->operands.back(), active);
    if (!left || !right) {
        return false;
    }
    const auto width = std::max(*left, *right);
    return width != 0U
        && width > maximum_systemverilog_constant_work_units / width;
}

std::optional<std::int64_t> parse_vhdl_bit_string(
    const std::string_view input)
{
    const auto normalized = normalized_token(input);
    const auto first_quote = normalized.find('"');
    const auto last_quote = normalized.rfind('"');
    if (first_quote == std::string::npos || first_quote == last_quote
        || last_quote + 1U != normalized.size()) {
        return std::nullopt;
    }
    const auto prefix = normalized.substr(0U, first_quote);
    const auto digits = normalized.substr(
        first_quote + 1U, last_quote - first_quote - 1U);
    unsigned base { };
    std::size_t bits_per_digit { };
    if (prefix.empty() || prefix == "b" || prefix == "ub"
        || prefix == "sb") {
        base = 2U;
        bits_per_digit = 1U;
    } else if (prefix == "o" || prefix == "uo" || prefix == "so") {
        base = 8U;
        bits_per_digit = 3U;
    } else if (prefix == "x" || prefix == "ux" || prefix == "sx") {
        base = 16U;
        bits_per_digit = 4U;
    } else {
        return std::nullopt;
    }
    if (digits.empty()
        || digits.size() > 64U / bits_per_digit
        || std::ranges::any_of(digits, [](const char digit) {
               return digit == 'x' || digit == 'z'
                   || digit == 'u' || digit == 'w'
                   || digit == 'l' || digit == 'h'
                   || digit == '-';
           })) {
        return std::nullopt;
    }
    const auto value = parse_unsigned(digits, base);
    if (!value) {
        return std::nullopt;
    }
    return signed_bits(
        *value, digits.size() * bits_per_digit, true);
}

std::optional<std::int64_t> checked_add(
    const std::int64_t left, const std::int64_t right)
{
    if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right)
        || (right < 0
            && left < std::numeric_limits<std::int64_t>::min() - right)) {
        return std::nullopt;
    }
    return left + right;
}

std::optional<std::int64_t> checked_subtract(
    const std::int64_t left, const std::int64_t right)
{
    if ((right < 0 && left > std::numeric_limits<std::int64_t>::max() + right)
        || (right > 0
            && left < std::numeric_limits<std::int64_t>::min() + right)) {
        return std::nullopt;
    }
    return left - right;
}

std::optional<std::int64_t> checked_multiply(
    const std::int64_t left, const std::int64_t right)
{
    if (left == 0 || right == 0) {
        return 0;
    }
    if (left > 0
        && ((right > 0
                && left > std::numeric_limits<std::int64_t>::max() / right)
            || (right < 0
                && right < std::numeric_limits<std::int64_t>::min() / left))) {
        return std::nullopt;
    }
    if (left < 0
        && ((right > 0
                && left < std::numeric_limits<std::int64_t>::min() / right)
            || (right < 0
                && left < std::numeric_limits<std::int64_t>::max() / right))) {
        return std::nullopt;
    }
    return left * right;
}

// A SystemVerilog unary operator (IEEE 1800-2017 11.4) of an integral
// value. VHDL operators fold by their stored operation
// (evaluate_vhdl_unary).
std::optional<std::int64_t> evaluate_unary(
    const std::string_view raw_operator, const std::int64_t operand)
{
    const auto operation = normalized_token(raw_operator);
    if (operation.empty() || operation == "+") {
        return operand;
    }
    if (operation == "-") {
        return operand == std::numeric_limits<std::int64_t>::min()
            ? std::nullopt
            : std::optional<std::int64_t> { -operand };
    }
    if (operation == "!") {
        return operand == 0 ? 1 : 0;
    }
    if (operation == "~") {
        return ~operand;
    }
    if (operation == "++" || operation == "post++") {
        return checked_add(operand, 1);
    }
    if (operation == "--" || operation == "post--") {
        return checked_subtract(operand, 1);
    }
    return std::nullopt;
}

// A SystemVerilog binary operator (IEEE 1800-2017 11.4) of integral
// values. VHDL operators fold by their stored operation
// (evaluate_vhdl_integer_binary).
std::optional<std::int64_t> evaluate_binary(
    const std::string_view raw_operator, const std::int64_t left,
    const std::int64_t right)
{
    const auto operation = normalized_token(raw_operator);
    if (operation == "+") {
        return checked_add(left, right);
    }
    if (operation == "-") {
        return checked_subtract(left, right);
    }
    if (operation == "*") {
        return checked_multiply(left, right);
    }
    if (operation == "/") {
        if (right == 0
            || (left == std::numeric_limits<std::int64_t>::min()
                && right == -1)) {
            return std::nullopt;
        }
        return left / right;
    }
    if (operation == "%") {
        if (right == 0
            || (left == std::numeric_limits<std::int64_t>::min()
                && right == -1)) {
            return std::nullopt;
        }
        return left % right;
    }
    if (operation == "<") {
        return left < right ? 1 : 0;
    }
    if (operation == "<=") {
        return left <= right ? 1 : 0;
    }
    if (operation == ">") {
        return left > right ? 1 : 0;
    }
    if (operation == ">=") {
        return left >= right ? 1 : 0;
    }
    if (operation == "==" || operation == "===") {
        return left == right ? 1 : 0;
    }
    if (operation == "!=" || operation == "!==") {
        return left != right ? 1 : 0;
    }
    if (operation == "&&") {
        return left != 0 && right != 0 ? 1 : 0;
    }
    if (operation == "||") {
        return left != 0 || right != 0 ? 1 : 0;
    }
    if (operation == "&") {
        return left & right;
    }
    if (operation == "|") {
        return left | right;
    }
    if (operation == "^") {
        return left ^ right;
    }
    if (operation == "<<" || operation == "<<<") {
        if (right < 0 || right >= 63 || left < 0
            || static_cast<std::uint64_t>(left)
                > (static_cast<std::uint64_t>(
                       std::numeric_limits<std::int64_t>::max())
                    >> static_cast<unsigned>(right))) {
            return std::nullopt;
        }
        return left << static_cast<unsigned>(right);
    }
    if (operation == ">>" || operation == ">>>") {
        if (right < 0 || right >= 63) {
            return std::nullopt;
        }
        // A logical shift of a negative value depends on its width, which
        // this integral evaluation does not keep (IEEE 1800-2017 11.4.10).
        if (left < 0 && operation == ">>") {
            return std::nullopt;
        }
        return left >> static_cast<unsigned>(right);
    }
    if (operation == "**") {
        if (right < 0) {
            return std::nullopt;
        }
        std::int64_t result = 1;
        for (std::int64_t step { }; step < right; ++step) {
            const auto product = checked_multiply(result, left);
            if (!product) {
                return std::nullopt;
            }
            result = *product;
            if (result == 0 || result == 1) {
                break;
            }
        }
        return result;
    }
    return std::nullopt;
}

// Whether a predefined operation is a logical operator (IEEE 1076-2019
// 9.2.2): AND, OR, NAND, NOR, XOR, XNOR (binary, or unary reductions) and
// NOT.
[[nodiscard]] constexpr bool vhdl_logical_operation(
    const vhdl::PredefinedOperation operation) noexcept
{
    using P = vhdl::PredefinedOperation;
    return operation >= P::logical_and && operation <= P::logical_not;
}

// The value of a predefined VHDL unary operation (IEEE 1076-2019 9.2.2,
// 9.2.6, 9.2.8) of a scalar this evaluator holds as an integer: an integer
// or physical value, or the position of a BOOLEAN or BIT value (0 or 1,
// 5.2.2.1). None for an operation it does not fold (a reduction of an
// array, a result outside the 64-bit range).
std::optional<std::int64_t> evaluate_vhdl_unary(
    const vhdl::PredefinedOperation operation, const std::int64_t operand)
{
    using P = vhdl::PredefinedOperation;
    switch (operation) {
    case P::identity:
        return operand;
    case P::negation:
        return operand == std::numeric_limits<std::int64_t>::min()
            ? std::nullopt
            : std::optional<std::int64_t> { -operand };
    case P::absolute:
        return operand == std::numeric_limits<std::int64_t>::min()
            ? std::nullopt
            : std::optional<std::int64_t> {
                  operand < 0 ? -operand : operand };
    case P::logical_not:
        return operand == 0 ? 1 : 0;
    default:
        return std::nullopt;
    }
}

// The value of a predefined VHDL binary operation (IEEE 1076-2019 9.2.2,
// 9.2.3, 9.2.5, 9.2.7) of two scalars this evaluator holds as integers
// (evaluate_vhdl_unary): the integer and physical arithmetic (/ truncates,
// REM has the sign of the left operand, MOD that of the right one), the
// relations (1 for TRUE), and the logical operators of BOOLEAN and BIT
// (positions 0 and 1). ** is folded by its caller (a bounded loop). None
// for any other operation (a concatenation or shift, whose operands are
// arrays) and for a result outside the 64-bit range or a zero divisor.
std::optional<std::int64_t> evaluate_vhdl_integer_binary(
    const vhdl::PredefinedOperation operation, const std::int64_t left,
    const std::int64_t right)
{
    using P = vhdl::PredefinedOperation;
    const bool divisible = right != 0
        && (left != std::numeric_limits<std::int64_t>::min() || right != -1);
    switch (operation) {
    case P::add:
        return checked_add(left, right);
    case P::subtract:
        return checked_subtract(left, right);
    case P::multiply:
        return checked_multiply(left, right);
    case P::divide:
        return divisible ? std::optional { left / right } : std::nullopt;
    case P::remainder:
        return divisible ? std::optional { left % right } : std::nullopt;
    case P::modulus: {
        if (!divisible) {
            return std::nullopt;
        }
        const auto remainder = left % right;
        return remainder != 0 && ((remainder < 0) != (right < 0))
            ? remainder + right
            : remainder;
    }
    case P::eq:
        return left == right ? 1 : 0;
    case P::ne:
        return left != right ? 1 : 0;
    case P::lt:
        return left < right ? 1 : 0;
    case P::le:
        return left <= right ? 1 : 0;
    case P::gt:
        return left > right ? 1 : 0;
    case P::ge:
        return left >= right ? 1 : 0;
    case P::logical_and:
        return left != 0 && right != 0 ? 1 : 0;
    case P::logical_or:
        return left != 0 || right != 0 ? 1 : 0;
    case P::logical_nand:
        return left != 0 && right != 0 ? 0 : 1;
    case P::logical_nor:
        return left != 0 || right != 0 ? 0 : 1;
    case P::logical_xor:
        return (left != 0) != (right != 0) ? 1 : 0;
    case P::logical_xnor:
        return (left != 0) == (right != 0) ? 1 : 0;
    default:
        return std::nullopt;
    }
}

/// The actuals the generic maps of the unit's block statements associate
/// with the blocks' formal generics (IEEE 1076-2008 11.2, 6.5.6.2): a named
/// association's formal is the declaration analysis stored on it
/// (resolve_block_formals), a positional one's the formal at its position
/// (6.5.7.1). Built once per unit memo; read by declaration.
std::shared_ptr<const detail::ResolutionMemo::VhdlBlockGenericActuals>
vhdl_block_generic_actuals(const SpecializedHirUnit& unit)
{
    auto& memo = unit.resolution_memo();
    {
        detail::SharedCacheLock lock { memo.mutex };
        if (memo.vhdl_block_generic_actuals) {
            return memo.vhdl_block_generic_actuals;
        }
    }
    using Actual = detail::ResolutionMemo::VhdlBlockGenericActual;
    auto actuals = std::make_shared<
        detail::ResolutionMemo::VhdlBlockGenericActuals>();
    const auto block = [&](const vhdl::GenerateRegion& region) {
        std::vector<DeclarationId> formals;
        for (const auto id : region.declarations) {
            const auto declaration = unit.find_declaration(id);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->scope == region.scope
                && vhdl::is_generic_formal(declaration->vhdl->form)) {
                formals.push_back(id);
                actuals->insert_or_assign(id.value(), Actual { });
            }
        }
        std::size_t position { };
        for (const auto& association : region.generic_map) {
            std::optional<DeclarationId> formal;
            if (association.formal) {
                // A formal part analysis did not decide, or one that
                // selects an element (`r.f`, 6.5.7.1): no whole actual for
                // any formal of the block.
                if (!association.formal->selected
                    || association.formal->selected_parts != 0U) {
                    for (const auto id : formals) {
                        (*actuals)[id.value()].individual = true;
                    }
                    continue;
                }
                formal = association.formal->selected;
            } else if (position < formals.size()) {
                formal = formals[position++];
            }
            const auto found = formal
                ? actuals->find(formal->value())
                : actuals->end();
            if (found == actuals->end()) {
                continue;
            }
            // A second association of the formal: an individual one.
            if (found->second.expression) {
                found->second.individual = true;
                continue;
            }
            if (association.kind == vhdl::AssociationKind::expression
                && association.expression) {
                found->second.expression = association.expression;
            }
        }
    };
    const auto visit = [&](const auto& self,
                           const vhdl::GenerateRegion& region) -> void {
        if (region.kind == vhdl::GenerateKind::block) {
            block(region);
        }
        for (const auto& nested : region.nested) {
            self(self, nested);
        }
    };
    if (const auto view = unit.design().find_unit(unit.unit());
        view && view->vhdl != nullptr) {
        for (const auto& region : view->vhdl->generates) {
            visit(visit, region);
        }
    }
    detail::SharedCacheLock lock { memo.mutex };
    if (!memo.vhdl_block_generic_actuals) {
        memo.vhdl_block_generic_actuals = std::move(actuals);
    }
    return memo.vhdl_block_generic_actuals;
}

constexpr std::string_view vhdl_real_identity_prefix { "vhdl-real-v1;" };

/// The specialization identity of a static REAL-class value (IEEE 1076-2008
/// 5.2.5): its IEEE 754 binary64 bits, so equal values share one identity
/// whatever expression gave them.
std::string vhdl_real_identity(const double value)
{
    const auto bits = std::bit_cast<std::uint64_t>(value);
    std::string result { vhdl_real_identity_prefix };
    constexpr std::string_view digits { "0123456789abcdef" };
    for (int shift = 60; shift >= 0; shift -= 4) {
        result.push_back(
            digits[(bits >> static_cast<unsigned>(shift)) & 0xFU]);
    }
    return result;
}

/// The value of a vhdl_real_identity, or none for any other identity.
std::optional<double> parse_vhdl_real_identity(
    const std::string_view identity)
{
    if (!identity.starts_with(vhdl_real_identity_prefix)) {
        return std::nullopt;
    }
    const auto digits = identity.substr(vhdl_real_identity_prefix.size());
    std::uint64_t bits { };
    const auto parsed = std::from_chars(
        digits.data(), digits.data() + digits.size(), bits, 16);
    if (digits.size() != 16U || parsed.ec != std::errc { }
        || parsed.ptr != digits.data() + digits.size()) {
        return std::nullopt;
    }
    return std::bit_cast<double>(bits);
}

/// Whether typing gave a VHDL expression a floating-point type (IEEE
/// 1076-2008 5.2.5): STANDARD's REAL, universal_real, or a declared
/// floating type.
bool vhdl_real_typed(
    const CompiledDesign& design, const vhdl::TypeIdentity& type)
{
    using Kind = vhdl::TypeIdentity::Kind;
    if (type.kind == Kind::universal_real) {
        return true;
    }
    if (type.kind == Kind::standard) {
        return type.standard == support::StandardDeclaration::real;
    }
    if (type.kind != Kind::declared || !type.declared.valid()) {
        return false;
    }
    const auto definition = design.find_type(type.declared);
    return definition && definition->vhdl != nullptr
        && definition->vhdl->scalar_type && definition->vhdl->floating_type;
}

class HirIntegralEvaluator {
    using VhdlConstantValue = detail::VhdlInitializerValue;

    struct CallFrame {
        DeclarationId callable;
        std::map<DeclarationId, std::optional<std::int64_t>> values;
        std::map<DeclarationId, std::optional<std::string>> string_values;
        std::map<DeclarationId, VhdlConstantValue> vhdl_values;
        // The pattern variables a match bound, by their declarations (IEEE
        // 1800-2023 12.6).
        std::map<std::uint32_t, std::optional<std::int64_t>> pattern_values;
        std::optional<std::int64_t> result;
        std::optional<std::string> string_result;
        std::optional<VhdlConstantValue> vhdl_result;
    };

    struct VhdlInitializerProfile {
        ExpressionId expression;
        std::uint64_t calls { };
        std::uint64_t successes { };
        std::uint64_t work_units { };
        std::uint64_t cpu_ns { };
        bool cpu_unavailable { };
        std::size_t min_frame_depth { std::numeric_limits<std::size_t>::max() };
        std::size_t max_frame_depth { };
        std::size_t min_active_declarations {
            std::numeric_limits<std::size_t>::max()
        };
        std::size_t max_active_declarations { };
        bool binding_present { };
    };

    struct VhdlNumericStdIntegerProfile {
        bool signed_value { };
        std::size_t integer_width { };
    };

    enum class VhdlPackedBitwiseTarget : std::uint8_t {
        none,
        ieee_std_logic_1164,
        ieee_numeric_std,
    };

    enum class StatementFlow : std::uint8_t {
        normal,
        returned,
        broke,
        continued,
        failed,
    };

public:
    [[nodiscard]] const SpecializedHirUnit& unit() const noexcept
    {
        return unit_;
    }

    // Whether a type mark written at `scope` denotes INTEGER, NATURAL or
    // POSITIVE of STD.STANDARD there (IEEE 1076-2019 12.3, 12.4, 16.3), not
    // a source declaration of the same name.
    // The compiler-provided type a type mark denotes where it is written
    // (12.3, 12.4, 16.3): from the name analysis stored on the mark when
    // `stored` carries a result (gate BD2 K3: never by its spelling).
    [[nodiscard]] vhdl::ProvidedType vhdl_provided_type_of_mark(
        const vhdl::Expression& node, [[maybe_unused]] const std::string_view mark,
        const ScopeId scope, const vhdl::Name* stored) const
    {
        using Provided = vhdl::ProvidedType;
        using SD = support::StandardDeclaration;
        const CompiledDesignResolver resolver { unit_ };
        if (stored != nullptr && stored->analyzed) {
            switch (stored->standard) {
            case SD::integer: return Provided::integer;
            case SD::natural: return Provided::natural;
            case SD::positive: return Provided::positive;
            case SD::real: return Provided::real;
            default: break;
            }
            if (stored->standard != SD::none) {
                return Provided::none;
            }
            if (const auto identity
                = resolver.stored_vhdl_type_identity(*stored, scope)) {
                return identity->type
                    ? resolver.vhdl_provided_type_of(*identity->type)
                    : Provided::none;
            }
            return Provided::none;
        }
        if (resolver.vhdl_scope_analyzed(scope)) {
            // The call node's own typing (9.3.6, 12.5): a type conversion
            // `T(x)` whose mark analysis left to context is typed as T; every
            // other node (an attribute name 16.2, a function call, an index
            // or slice name) is no type mark, whatever its designator.
            return vhdl_conversion_provided_type(node, resolver);
        }
        // Gate BD2 K3: never the mark's spelling.
        return Provided::none;
    }

    // The provided type a type conversion or qualified expression node is
    // typed as (9.3.5, 9.3.6, 12.5): STANDARD's INTEGER, NATURAL, POSITIVE or
    // REAL by the STANDARD declaration the mark denotes, a declared type by
    // its declaration; none for a node that is not a conversion.
    [[nodiscard]] static vhdl::ProvidedType vhdl_conversion_provided_type(
        const vhdl::Expression& node, const CompiledDesignResolver& resolver)
    {
        using Provided = vhdl::ProvidedType;
        using SD = support::StandardDeclaration;
        const bool qualified
            = node.interpretation == vhdl::Interpretation::qualified;
        if (node.interpretation != vhdl::Interpretation::conversion
            && !qualified) {
            return Provided::none;
        }
        switch (node.resolved_standard) {
        case SD::integer: return Provided::integer;
        case SD::natural: return Provided::natural;
        case SD::positive: return Provided::positive;
        case SD::real: return Provided::real;
        default: break;
        }
        if (node.type.kind == vhdl::TypeIdentity::Kind::declared
            && node.type.declared.valid()) {
            return resolver.vhdl_provided_type_of(node.type.declared);
        }
        if (qualified && node.type.kind == vhdl::TypeIdentity::Kind::standard) {
            return node.type.standard == SD::integer ? Provided::integer
                : node.type.standard == SD::real     ? Provided::real
                                                     : Provided::none;
        }
        return Provided::none;
    }

    // The mark a call node names: a qualified expression's type mark, else
    // the callee name.
    [[nodiscard]] static const vhdl::Name* vhdl_call_mark_name(
        const vhdl::Expression& expression) noexcept
    {
        if (expression.marker == support::ExpressionMarker::vhdl_qualified) {
            return expression.qualified_type_mark
                ? &*expression.qualified_type_mark
                : nullptr;
        }
        return expression.referenced_name ? &*expression.referenced_name
                                          : nullptr;
    }

    [[nodiscard]] bool vhdl_integer_type_mark(const vhdl::Expression& node,
        const std::string_view mark, const ScopeId scope,
        const vhdl::Name* stored = nullptr) const
    {
        using Provided = vhdl::ProvidedType;
        const auto provided
            = vhdl_provided_type_of_mark(node, mark, scope, stored);
        return provided == Provided::integer
            || provided == Provided::natural
            || provided == Provided::positive;
    }

    // Whether a type mark denotes STD.STANDARD.REAL / one of the logic or
    // numeric array types of IEEE.STD_LOGIC_1164, NUMERIC_STD and NUMERIC_BIT
    // where it is written (12.3, 12.4): a type of the same simple name that a
    // design declares is another type, and a conversion to it is not theirs.
    // The subtype a qualified expression or external name names (9.3.5, 8.7):
    // the type or subtype declaration analysis resolved its type mark to
    // (6.3, 12.3, 12.4), which keeps its own constraint; a mark that denotes
    // a compiler-provided type keeps its written name.
    [[nodiscard]] std::optional<vhdl::SubtypeIndication> vhdl_marked_subtype(
        const vhdl::Expression& expression) const
    {
        if (!expression.qualified_type_mark) {
            return std::nullopt;
        }
        const auto& mark = *expression.qualified_type_mark;
        vhdl::SubtypeIndication subtype;
        subtype.type_mark.spelling = mark.spelling;
        if (mark.analyzed) {
            // The mark's stored result (12.3, 12.4): a STANDARD row has no
            // declaration to take a target from.
            subtype.written_type_mark = mark;
        }
        if (mark.selected) {
            if (const auto declaration = unit_.find_declaration(*mark.selected);
                declaration && declaration->vhdl != nullptr
                && declaration->vhdl->declared_type) {
                subtype.type_mark.target = *declaration->vhdl->declared_type;
            }
        }
        return subtype;
    }

    // Whether a call node is a type conversion to a logic array type: the
    // native STD_LOGIC_VECTOR, STD_ULOGIC_VECTOR, NUMERIC_STD or NUMERIC_BIT
    // vector type, or an IEEE std_logic_arith array (by the identity of the
    // type declaration its name denotes, IEEE 1076-2019 9.3.6).
    [[nodiscard]] bool vhdl_logic_array_type_mark(
        const vhdl::Expression& expression) const
    {
        if (expression.referenced_name && expression.referenced_name->selected) {
            const auto declaration = unit_.find_declaration(
                *expression.referenced_name->selected);
            if (declaration && declaration->vhdl != nullptr) {
                // The type mark's own declaration (a native type or
                // subtype), else the nearest native type on its chain.
                const auto* own = vhdl_native_of(*declaration->vhdl);
                const auto* native = own != nullptr
                        && own->kind == VhdlNativeKind::type
                    ? own
                    : declaration->vhdl->declared_type
                    ? vhdl_native_type_of(
                          unit_, *declaration->vhdl->declared_type)
                    : nullptr;
                if (native != nullptr
                    && vhdl_native_domain(*native) != VhdlNativeDomain::none
                    && vhdl_native_provided_type(*native)
                        != vhdl::ProvidedType::std_ulogic
                    && vhdl_native_provided_type(*native)
                        != vhdl::ProvidedType::std_logic) {
                    return true;
                }
            }
        }
        // A mark analysis left unbound: the provided type its name denotes
        // where it is written (12.3, 12.4), a native vector type.
        if (expression.referenced_name
            && expression.referenced_name->selected) {
            return false;
        }
        const auto provided = vhdl_provided_type_of_mark(expression,
            expression.text, expression.scope, vhdl_call_mark_name(expression));
        return native_logic_vector_type(provided);
    }

    explicit HirIntegralEvaluator(const SpecializedHirUnit& unit,
        std::vector<SpecializedHirConstantEffect>* effects = nullptr,
        const std::string_view effect_code = "FSIM-ELAB-SVCONST-002",
        const std::string_view effect_context = "constant evaluation",
        const SpecializedHirIntegralBinding* binding = nullptr,
        std::shared_ptr<detail::VhdlInitializerMemoContext>
            initializer_memo_context = { })
        : unit_ { unit }
        , effects_ { effects }
        , effect_code_ { effect_code }
        , effect_context_ { effect_context }
        , binding_ { binding }
        , initializer_memo_context_ {
              std::move(initializer_memo_context)
          }
        , profile_vhdl_initializers_ {
              semantic_profile_diagnostics_enabled
          }
        , vhdl_initializer_profile_id_ {
              profile_vhdl_initializers_
                  ? next_vhdl_initializer_profile_id()
                  : 0U
          }
    {
        // Actuals are parsed on first use (ensure_actual): most evaluations
        // read a few of a unit's parameters.
        for (const auto& identity :
            unit.specialization().hierarchy_identities) {
            hierarchy_identities_.insert_or_assign(identity.name,
                parse_integral_identity(identity.identity));
            // A parameter bound twice has no one value.
            if (identity.declaration) {
                const auto [bound, inserted] = hierarchy_declarations_.try_emplace(
                    identity.declaration->value(),
                    parse_integral_identity(identity.identity));
                if (!inserted) {
                    bound->second.reset();
                }
            }
        }
    }

    ~HirIntegralEvaluator()
    {
        for (const auto& [declaration, profile]
            : vhdl_initializer_profiles_) {
            std::fprintf(stderr,
                "FSIM_VHDL_INITIALIZER evaluator=%llu unit=%u "
                "declaration=%u expression=%u calls=%llu successes=%llu "
                "work_units=%llu cpu_ns=%lld min_frame_depth=%zu "
                "max_frame_depth=%zu min_active_declarations=%zu "
                "max_active_declarations=%zu binding=%u "
                "nested_inclusive=1\n",
                static_cast<unsigned long long>(
                    vhdl_initializer_profile_id_),
                static_cast<unsigned int>(unit_.unit().value()),
                static_cast<unsigned int>(declaration.value()),
                static_cast<unsigned int>(profile.expression.value()),
                static_cast<unsigned long long>(profile.calls),
                static_cast<unsigned long long>(profile.successes),
                static_cast<unsigned long long>(profile.work_units),
                profile.cpu_unavailable
                    ? -1LL : static_cast<long long>(profile.cpu_ns),
                profile.min_frame_depth, profile.max_frame_depth,
                profile.min_active_declarations,
                profile.max_active_declarations,
                profile.binding_present ? 1U : 0U);
        }
    }

    /// `S(i)` of a constant or generic constant S of STD.STANDARD's STRING
    /// (IEEE 1076-2019 16.3, 8.4) whose subtype has an index constraint (a
    /// generic's unconstrained formal takes its elaborated actual's,
    /// 6.5.6.2): the character at i's offset in that range, as its position
    /// (a CHARACTER's position is its code, 16.3). None for an S whose bounds
    /// only its value gives, an index outside the range or a value whose
    /// length is not the range's.
    [[nodiscard]] std::optional<std::int64_t> evaluate_vhdl_string_element(
        const vhdl::Expression& indexed, const DeclarationId declaration)
    {
        const auto view = unit_.find_declaration(declaration);
        if (!view || view->vhdl == nullptr
            || (view->vhdl->form != vhdl::DeclarationForm::constant
                && view->vhdl->form
                    != vhdl::DeclarationForm::generic_constant)) {
            return std::nullopt;
        }
        const auto* const actual
            = view->vhdl->form == vhdl::DeclarationForm::generic_constant
            ? unit_.specialization().actual_identities.find(declaration)
            : nullptr;
        const auto declared = actual != nullptr
                && actual->vhdl_elaborated_subtype
            ? actual->vhdl_elaborated_subtype
            : vhdl_declaration_subtype(*view->vhdl);
        const auto effective = declared
            ? CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                  *declared, view->vhdl->scope)
            : std::nullopt;
        if (!effective
            || !vhdl_is_predefined_standard_string(
                unit_, *effective, view->vhdl->scope)) {
            return std::nullopt;
        }
        const vhdl::RangeConstraint* index_range = nullptr;
        for (const auto& constraint : effective->constraints) {
            if (constraint.kind != vhdl::RangeKind::array_index) {
                continue;
            }
            if (index_range != nullptr) {
                return std::nullopt;
            }
            index_range = &constraint;
        }
        const auto bounds = index_range != nullptr
            ? vhdl_evaluated_array_range(*index_range)
            : std::nullopt;
        const auto width = bounds ? vhdl_array_range_width(*bounds)
                                  : std::nullopt;
        if (!width) {
            return std::nullopt;
        }
        const auto text = evaluate_string(indexed.operands.front());
        const auto index = evaluate(indexed.operands.back());
        if (!text || !index || text->size() != *width) {
            return std::nullopt;
        }
        const auto offset = bounds->descending
            ? checked_subtract(bounds->left, *index)
            : checked_subtract(*index, bounds->left);
        if (!offset || *offset < 0
            || static_cast<std::uint64_t>(*offset) >= *width) {
            return std::nullopt;
        }
        return static_cast<std::int64_t>(static_cast<unsigned char>(
            (*text)[static_cast<std::size_t>(*offset)]));
    }

    // `C(i)` of a one-dimensional constant array C with an aggregate value
    // and a static index range (IEEE 1076-2008 9.4.2).
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_vhdl_array_constant_element(const vhdl::Expression& indexed)
    {
        const auto base = unit_.find_expression(indexed.operands.front());
        if (!base || base->vhdl == nullptr
            || base->vhdl->kind != vhdl::ExpressionKind::name) {
            return std::nullopt;
        }
        auto constant_id = base->vhdl->referenced_name
            ? base->vhdl->referenced_name->selected
            : std::nullopt;
        // A node without a Name in an analyzed unit (`open`, 6.5.7.1; an
        // external name's path) names no declaration.
        if (!base->vhdl->referenced_name
            && CompiledDesignResolver { unit_ }.vhdl_scope_analyzed(
                base->vhdl->scope)) {
            return std::nullopt;
        }
        if (!constant_id
            && !(base->vhdl->referenced_name
                && base->vhdl->referenced_name->analyzed)) {
            // An analyzed name with no selection denotes no declaration.
            note_unstored_spelling(
                "specialization::evaluate_vhdl_array_constant_element",
                base->vhdl->text, base->vhdl->scope);
            vhdl::Name base_name;
            base_name.spelling = base->vhdl->text;
            constant_id = CompiledDesignResolver { unit_ }
                              .resolve_vhdl(base_name, base->vhdl->scope)
                              .unique();
        }
        if (!constant_id) {
            return std::nullopt;
        }
        if (const auto character
            = evaluate_vhdl_string_element(indexed, *constant_id)) {
            return character;
        }
        const auto constant = unit_.find_declaration(*constant_id);
        if (!constant || constant->vhdl == nullptr
            || constant->vhdl->form != vhdl::DeclarationForm::constant
            || !constant->vhdl->initializer || !constant->vhdl->subtype) {
            return std::nullopt;
        }
        const auto aggregate = unit_.find_expression(
            *constant->vhdl->initializer);
        if (!aggregate || aggregate->vhdl == nullptr
            || aggregate->vhdl->kind != vhdl::ExpressionKind::aggregate) {
            return std::nullopt;
        }
        // The index range: the object's constraint or its array type's.
        const vhdl::RangeConstraint* range = nullptr;
        for (const auto& constraint : constant->vhdl->subtype->constraints) {
            if (constraint.kind == vhdl::RangeKind::array_index) {
                range = &constraint;
                break;
            }
        }
        auto type_id = constant->vhdl->subtype->type_mark.target;
        std::set<TypeId> visited;
        while (range == nullptr && type_id.valid()
            && visited.insert(type_id).second) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                break;
            }
            if (type->vhdl->form == vhdl::TypeForm::array) {
                if (type->vhdl->array_dimensions.size() == 1U
                    && type->vhdl->array_dimensions.front().constraint) {
                    range = &*type->vhdl->array_dimensions.front().constraint;
                }
                break;
            }
            for (const auto& constraint : type->vhdl->base.constraints) {
                if (constraint.kind == vhdl::RangeKind::array_index) {
                    range = &constraint;
                    break;
                }
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        const auto index = evaluate(indexed.operands.back());
        if (range == nullptr || !index) {
            return std::nullopt;
        }
        const auto left = range->left
            ? range->left
            : range->left_expression ? evaluate(*range->left_expression)
                                     : std::nullopt;
        if (!left) {
            return std::nullopt;
        }
        const auto offset = range->descending ? *left - *index : *index - *left;
        if (offset < 0) {
            return std::nullopt;
        }
        std::int64_t positional { };
        std::optional<ExpressionId> others;
        for (const auto& association : aggregate->vhdl->associations) {
            if (association.positional()) {
                if (positional++ == offset) {
                    return evaluate(association.value);
                }
                continue;
            }
            for (const auto choice : association.choices) {
                const auto chosen = unit_.find_expression(choice);
                if (!chosen || chosen->vhdl == nullptr) {
                    continue;
                }
                if (chosen->vhdl->kind == vhdl::ExpressionKind::default_choice
                    || chosen->vhdl->marker
                        == support::ExpressionMarker::vhdl_others_choice) {
                    others = association.value;
                } else if (chosen->vhdl->kind != vhdl::ExpressionKind::slice
                    && evaluate(choice) == index) {
                    return evaluate(association.value);
                }
            }
        }
        return others ? evaluate(*others) : std::nullopt;
    }

    // `C.e` of a constant C whose value is a record aggregate: the value of
    // element e (IEEE 1076-2008 8.3, 9.4.2: a locally static primary).
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_vhdl_record_constant_element(const vhdl::Expression& name)
    {
        // `C(i)` may be retained as a call until overload resolution
        // decides it names an element (IEEE 1076-2008 8.4); a call the
        // typing decided is a function call (9.3.4) names none.
        if (name.interpretation == vhdl::Interpretation::function_call) {
            return std::nullopt;
        }
        if ((name.kind == vhdl::ExpressionKind::index
                || (name.kind == vhdl::ExpressionKind::call
                    && name.marker == support::ExpressionMarker::none
                    && !vhdl::attribute_name_node(name)))
            && name.operands.size() == 2U) {
            return evaluate_vhdl_array_constant_element(name);
        }
        if (name.kind != vhdl::ExpressionKind::name) {
            return std::nullopt;
        }
        const auto dot = name.text.find_last_of('.');
        if (dot == std::string::npos || dot + 1U >= name.text.size()) {
            return std::nullopt;
        }
        const auto prefix = std::string_view { name.text }.substr(0U, dot);
        // The one suffix after the parts that denote the constant selects
        // the element typing found by its lexical identity (15.4, 8.3:
        // Name::element_positions), never by its spelling: a name typing
        // stored no result for selects no element (gate BD2 K3).
        if (!name.referenced_name || !name.referenced_name->analyzed) {
            unstored_record_element(
                "specialization::evaluate_vhdl_record_constant_element", name);
            return std::nullopt;
        }
        if (name.referenced_name->element_positions.size() != 1U) {
            return std::nullopt;
        }
        auto constant_id = name.referenced_name->selected;
        // A name analysis resolved to an entity without a declaration (a
        // library unit such as a package instance named as a generic-map
        // actual, 6.5.7.2) denotes no record constant.
        if (!constant_id
            && name.referenced_name->entity != vhdl::NameEntity::none) {
            return std::nullopt;
        }
        if (!constant_id) {
            note_unstored_name(
                "specialization::evaluate_vhdl_record_constant_element",
                *name.referenced_name, name.scope);
            vhdl::Name prefix_name;
            prefix_name.spelling = std::string { prefix };
            constant_id = CompiledDesignResolver { unit_ }
                              .resolve_vhdl(prefix_name, name.scope)
                              .unique();
        }
        if (!constant_id) {
            return std::nullopt;
        }
        const auto constant = unit_.find_declaration(*constant_id);
        if (!constant || constant->vhdl == nullptr
            || constant->vhdl->form != vhdl::DeclarationForm::constant
            || !constant->vhdl->initializer || !constant->vhdl->subtype) {
            return std::nullopt;
        }
        const vhdl::TypeDefinition* record = nullptr;
        auto type_id = constant->vhdl->subtype->type_mark.target;
        std::set<TypeId> visited;
        while (type_id.valid() && visited.insert(type_id).second) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                break;
            }
            if (type->vhdl->form == vhdl::TypeForm::record) {
                record = type->vhdl;
                break;
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        if (record == nullptr) {
            return std::nullopt;
        }
        const std::size_t index = name.referenced_name->element_positions.front();
        if (index >= record->record_elements.size()) {
            return std::nullopt;
        }
        const auto aggregate = unit_.find_expression(
            *constant->vhdl->initializer);
        if (!aggregate || aggregate->vhdl == nullptr
            || aggregate->vhdl->kind != vhdl::ExpressionKind::aggregate) {
            return std::nullopt;
        }
        std::size_t positional { };
        std::optional<ExpressionId> others;
        for (const auto& association : aggregate->vhdl->associations) {
            if (association.positional()) {
                if (positional++ == index) {
                    return evaluate(association.value);
                }
                continue;
            }
            for (const auto choice : association.choices) {
                const auto chosen = unit_.find_expression(choice);
                if (!chosen || chosen->vhdl == nullptr) {
                    continue;
                }
                if (chosen->vhdl->kind == vhdl::ExpressionKind::default_choice
                    || chosen->vhdl->marker
                        == support::ExpressionMarker::vhdl_others_choice) {
                    others = association.value;
                } else if (vhdl_choice_element_position(*chosen->vhdl)
                    == index) {
                    return evaluate(association.value);
                }
            }
        }
        return others ? evaluate(*others) : std::nullopt;
    }

    /// The position of the record element an element-name choice of a
    /// record aggregate names, as typing found it by the element's lexical
    /// identity (IEEE 1076-2019 9.3.3.2, 15.4: Name::element_positions);
    /// none for any other choice, and for a choice typing stored no result
    /// for (gate BD2 K3: never by its spelling).
    [[nodiscard]] std::optional<std::size_t> vhdl_choice_element_position(
        const vhdl::Expression& choice) const
    {
        if (choice.kind != vhdl::ExpressionKind::name) {
            return std::nullopt;
        }
        if (choice.referenced_name && choice.referenced_name->analyzed) {
            return choice.referenced_name->element_positions.size() == 1U
                ? std::optional<std::size_t> {
                      choice.referenced_name->element_positions.front() }
                : std::nullopt;
        }
        unstored_record_element(
            "specialization::vhdl_choice_element_position", choice);
        return std::nullopt;
    }

    /// The step an element constraint path stores for record element
    /// `element`: its identifier's lexical form (15.4.3: RecordElement::
    /// symbol, a basic identifier folded, an extended one as written), so
    /// f and \F\ address their own constraints (vhdl::
    /// record_element_identifier once the lexical steps of wave m43 wA
    /// land). An element with no stored identity keeps its name.
    [[nodiscard]] static std::string_view vhdl_element_step(
        const vhdl::RecordElement& element)
    {
        return element.symbol.valid()
            ? support::SymbolTable::global().text(element.symbol)
            : std::string_view { element.name };
    }

    /// Gate BD2 K3 (wave m43b R4): typing stores the element every record
    /// element name or element choice names (Name::element_positions), so
    /// no reader finds an element by its spelling; a name with no stored
    /// result selects no element. Verify mode aborts naming the reader.
    static void unstored_record_element(
        const char* site, const vhdl::Expression& name)
    {
        if (lookup_verify_enabled()) {
            std::fprintf(stderr,
                "FSIM_VERIFY_LOOKUP_INDEXES: record element name '%s' has no "
                "stored element position\n",
                name.text.c_str());
            lookup_mismatch(site);
        }
    }

    [[nodiscard]] std::optional<std::int64_t> evaluate(
        const ExpressionId expression)
    {
        if (call_frames_.empty()
            && (expressions_.contains(expression))) {
            const auto cached = expressions_.find(expression);
            return cached->second;
        }
        // A recursive call re-evaluates the same expression in a deeper
        // frame; only re-entry at the same depth is a cycle.
        const auto active_key = std::pair { call_frames_.size(), expression };
        if (!active_expressions_.insert(active_key).second) {
            return std::nullopt;
        }
        const auto view = unit_.find_expression(expression);
        std::optional<std::int64_t> result;
        if (view && view->systemverilog != nullptr) {
            result = evaluate_expression(*view->systemverilog);
        } else if (view && view->vhdl != nullptr) {
            result = evaluate_vhdl_record_constant_element(*view->vhdl);
            // An element of a record-valued constant, generic or function
            // result (IEEE 1076-2008 8.3, 9.4.2).
            if (!result && view->vhdl->kind == vhdl::ExpressionKind::name
                && view->vhdl->text.find('.') != std::string::npos) {
                if (const auto selected
                    = evaluate_vhdl_selected_value(*view->vhdl);
                    selected
                    && selected->kind == VhdlConstantValue::Kind::integer) {
                    result = selected->integer;
                }
            }
            if (!result) {
                result = evaluate_expression(*view->vhdl);
            }
            // A parameterless or user function call whose result is an
            // integer or enumeration value (IEEE 1076-2008 9.4.2, 9.4.3).
            // A name here must denote a function: generics and constants
            // keep their bound values through the paths above.
            const auto names_function = [&] {
                if (view->vhdl->kind != vhdl::ExpressionKind::name) {
                    return true;
                }
                // A synthesized node (an OTHERS choice, 9.3.3.1, is a
                // reserved word) writes no name resolved by visibility.
                if (!view->vhdl->referenced_name
                    || view->vhdl->marker != support::ExpressionMarker::none) {
                    return false;
                }
                const auto& name = *view->vhdl->referenced_name;
                auto candidates = name.overloads;
                if (name.selected) {
                    candidates.push_back(*name.selected);
                }
                // The name's stored result (12.3; gate BD2 K3): the
                // resolver reads it, never the name's spelling.
                if (candidates.empty() && !name.analyzed) {
                    candidates = CompiledDesignResolver { unit_ }
                                     .resolve_vhdl(name, view->vhdl->scope)
                                     .candidates;
                }
                return !candidates.empty()
                    && std::ranges::all_of(candidates,
                        [&](const DeclarationId candidate) {
                            const auto declaration
                                = unit_.find_declaration(candidate);
                            return declaration
                                && declaration->vhdl != nullptr
                                && declaration->vhdl->callable
                                && declaration->vhdl->callable->function;
                        });
            };
            if (!result
                && (view->vhdl->kind == vhdl::ExpressionKind::name
                    || view->vhdl->kind == vhdl::ExpressionKind::call)
                && !view->vhdl->text.starts_with('\'')
                && names_function()) {
                if (const auto value = evaluate_vhdl_value(expression);
                    value && vhdl_scalar_integral(*value, expression)) {
                    result = vhdl_scalar_integral(*value, expression);
                }
            }
            // A scalar subprogram of IEEE.STD_LOGIC_1164 (16.7) has no
            // retained declaration: its mapping is evaluated directly.
            if (!result) {
                if (const auto provided
                    = vhdl_provided_logic_call(*view->vhdl)) {
                    if (const auto value = evaluate_vhdl_value(expression)) {
                        if (provided->result == ProvidedLogicResult::boolean) {
                            result = vhdl_integer(*value);
                        } else if (provided->result
                            == ProvidedLogicResult::std_ulogic) {
                            result = vhdl_std_ulogic_position(*value);
                        } else if (value->kind
                                == VhdlConstantValue::Kind::packed
                            && value->packed.bits.size() == 1U) {
                            result = value->packed.bits.front() == '1' ? 1 : 0;
                        }
                    }
                }
            }
            // IS_X of a vector (16.7) is a BOOLEAN.
            if (!result) {
                if (const auto provided
                    = vhdl_provided_logic_vector_call(*view->vhdl);
                    provided
                    && provided->result == ProvidedLogicVector::boolean) {
                    if (const auto value = evaluate_vhdl_value(expression)) {
                        result = vhdl_integer(*value);
                    }
                }
            }
            // An element of a constant array whose value is a string or
            // bit-string literal, or any other value the typed evaluator
            // holds as bits (IEEE 1076-2019 9.4.2, 8.4): STD_ULOGIC
            // elements are positions, BIT elements their bit.
            // Only a constant whose index range its own declaration gives
            // (an index constraint, or a literal or aggregate initializer)
            // reads its element here: a generic's value is its actual (a
            // block's generic map, 6.5.6.2), and an unconstrained constant
            // takes the bounds of the value its function returns (5.3.2.2).
            const auto declared_bounds = [&] {
                const auto prefix = unit_.find_expression(
                    view->vhdl->operands.front());
                // A vector function of IEEE.STD_LOGIC_1164 returns the
                // bounds its result variable declares (16.7), which the
                // evaluator gives its value (`to_x01(v)(1)`).
                if (prefix && prefix->vhdl != nullptr
                    && prefix->vhdl->kind == vhdl::ExpressionKind::call
                    && vhdl_provided_logic_vector_call(*prefix->vhdl)) {
                    return true;
                }
                // A function call's value carries the bounds of the value
                // its function returns (`to_x01(w)` and `to_x01(w)(1)`,
                // 9.3.4), which the typed evaluator computes.
                if (prefix && prefix->vhdl != nullptr
                    && (prefix->vhdl->kind == vhdl::ExpressionKind::call
                        || prefix->vhdl->kind == vhdl::ExpressionKind::name)
                    && prefix->vhdl->referenced_name) {
                    const auto& callee = *prefix->vhdl->referenced_name;
                    const auto function = [&](const DeclarationId id) {
                        const auto declaration = unit_.find_declaration(id);
                        return declaration && declaration->vhdl != nullptr
                            && declaration->vhdl->callable
                            && declaration->vhdl->callable->function;
                    };
                    if ((callee.selected && function(*callee.selected))
                        || (!callee.selected && !callee.overloads.empty()
                            && std::ranges::all_of(
                                callee.overloads, function))) {
                        return true;
                    }
                    // A call whose analyzed name has no declaration is an
                    // implicit STANDARD operation (5.2.6, 5.3.2.4; Name::
                    // analyzed). Every IEEE package function (TO_X01, the
                    // fixed- and floating-point, Synopsys and VITAL ones) is
                    // a declared artifact function, found above.
                    if (!callee.selected && callee.overloads.empty()
                        && prefix->vhdl->kind == vhdl::ExpressionKind::call
                        && callee.analyzed) {
                        return true;
                    }
                }
                if (!prefix || prefix->vhdl == nullptr
                    || prefix->vhdl->kind != vhdl::ExpressionKind::name
                    || !prefix->vhdl->referenced_name
                    || !prefix->vhdl->referenced_name->selected) {
                    return false;
                }
                const auto declaration = unit_.find_declaration(
                    *prefix->vhdl->referenced_name->selected);
                if (!declaration || declaration->vhdl == nullptr) {
                    return false;
                }
                // Inside a function being evaluated, a parameter, local
                // object or alias holds the value its frame gives, with that
                // value's bounds (the actual's, 4.2.2.2; `sv(i)` of
                // TO_X01's alias).
                using Form = vhdl::DeclarationForm;
                if (!call_frames_.empty()) {
                    const auto& frame = call_frames_.back();
                    const auto id = *prefix->vhdl->referenced_name->selected;
                    if (frame.vhdl_values.contains(id)
                        || frame.values.contains(id)) {
                        return true;
                    }
                    const auto callable
                        = unit_.find_declaration(frame.callable);
                    if (declaration->vhdl->form == Form::alias && callable
                        && callable->vhdl != nullptr
                        && callable->vhdl->nested_scope
                        && declaration->vhdl->scope
                            == *callable->vhdl->nested_scope) {
                        return true;
                    }
                }
                // A generic constant of a constrained subtype has its
                // bounds whatever its actual (6.5.6.2, 14.3.2: the actual
                // is converted to the declared subtype): `g(11)` names an
                // element of the value its actual gives (F148), which
                // evaluate_vhdl_declaration reads from the actual, never
                // the default (vhdl_value_expression).
                if (declaration->vhdl->form == Form::generic_constant) {
                    return declaration->vhdl->subtype
                        && !declaration->vhdl->subtype->constraints.empty();
                }
                if (declaration->vhdl->form != Form::constant) {
                    return false;
                }
                const auto& source = *declaration->vhdl;
                if (source.subtype && !source.subtype->constraints.empty()) {
                    return true;
                }
                const auto initial = source.initializer
                    ? unit_.find_expression(*source.initializer)
                    : std::nullopt;
                // A vector function of IEEE.STD_LOGIC_1164 returns the
                // bounds its result variable declares (16.7), which the
                // evaluator gives its value.
                return initial && initial->vhdl != nullptr
                    && (initial->vhdl->kind
                            == vhdl::ExpressionKind::string_literal
                        || initial->vhdl->kind
                            == vhdl::ExpressionKind::aggregate
                        || vhdl_provided_logic_vector_call(*initial->vhdl));
            };
            if (!result && view->vhdl->operands.size() == 2U
                && (view->vhdl->kind == vhdl::ExpressionKind::index
                    || (view->vhdl->kind == vhdl::ExpressionKind::call
                        && view->vhdl->marker
                            == support::ExpressionMarker::none
                        && !view->vhdl->text.starts_with('\'')))
                && declared_bounds()) {
                if (const auto value = evaluate_vhdl_value(expression)) {
                    result = vhdl_scalar_integral(*value, expression);
                    if (!result
                        && value->kind == VhdlConstantValue::Kind::packed
                        && value->packed.bits.size() == 1U) {
                        const auto element
                            = vhdl_expression_subtype(expression);
                        const auto array = vhdl_expression_subtype(
                            view->vhdl->operands.front());
                        if ((element
                                && vhdl_subtype_intrinsic(
                                       *element, view->vhdl->scope)
                                    == support::VhdlIntrinsicEnumeration::bit)
                            || (array
                                && (array->provided_type
                                        == vhdl::ProvidedType::bit_vector
                                    || CompiledDesignResolver { unit_ }
                                            .effective_vhdl_subtype(
                                                *array, view->vhdl->scope)
                                            .value_or(*array)
                                            .provided_type
                                        == vhdl::ProvidedType::bit_vector))) {
                            result
                                = value->packed.bits.front() == '1' ? 1 : 0;
                        }
                    }
                }
            }
        }
        active_expressions_.erase(active_key);
        if (call_frames_.empty()) {
            expressions_.insert_or_assign(expression, result);
        }
        return result;
    }

    [[nodiscard]] std::optional<std::string> evaluate_string(
        const ExpressionId expression)
    {
        if (call_frames_.empty()
            && string_expressions_.contains(expression)) {
            const auto cached = string_expressions_.find(expression);
            return cached->second;
        }
        if (!active_string_expressions_.insert(expression).second) {
            return std::nullopt;
        }
        const auto view = unit_.find_expression(expression);
        std::optional<std::string> result;
        if (view && view->systemverilog != nullptr) {
            result = evaluate_string_expression(*view->systemverilog);
        } else if (view && view->vhdl != nullptr) {
            result = evaluate_string_expression(*view->vhdl);
        }
        active_string_expressions_.erase(expression);
        if (call_frames_.empty()) {
            string_expressions_.insert_or_assign(expression, result);
        }
        return result;
    }

    [[nodiscard]] std::optional<bool> evaluate_truth(
        const ExpressionId expression)
    {
        return evaluate_nonzero(expression);
    }

    // A generate condition: x or z is false (IEEE 1800-2017 12.4, 27.5).
    [[nodiscard]] std::optional<bool> evaluate_condition_truth(
        const ExpressionId expression)
    {
        if (const auto known = evaluate_nonzero(expression)) {
            return known;
        }
        // A condition that is x or z is false (IEEE 1800-2017 12.4): a
        // value with a 1 bit is true, otherwise any x or z bit makes it
        // false, as does an equality or relational operator with an x or z
        // operand bit.
        const auto unknown = [](const std::string& bits) {
            return bits.find_first_of("xXzZ") != std::string::npos;
        };
        if (const auto bits = canonical_systemverilog_bits(expression)) {
            if (bits->find('1') != std::string::npos) {
                return true;
            }
            return unknown(*bits) ? std::optional { false } : std::nullopt;
        }
        const auto view = unit_.find_expression(expression);
        if (!view || view->systemverilog == nullptr
            || view->systemverilog->kind != sv::ExpressionKind::binary
            || view->systemverilog->operands.size() != 2U) {
            return std::nullopt;
        }
        const auto& operation = view->systemverilog->text;
        if (operation != "==" && operation != "!=" && operation != "<"
            && operation != "<=" && operation != ">" && operation != ">=") {
            return std::nullopt;
        }
        for (const auto operand : view->systemverilog->operands) {
            if (const auto bits = canonical_systemverilog_bits(operand);
                bits && unknown(*bits)) {
                return false;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::string>
    evaluate_systemverilog_bits(const ExpressionId expression)
    {
        return canonical_systemverilog_bits(expression);
    }

    // A bound of a VHDL range as a position in its type (IEEE 1076-2019
    // 5.2.1) where evaluate() gives something else: a typed character
    // literal's position, and a STD_ULOGIC-valued attribute's position
    // rather than this fold's encoding of its value (`X01Z'LEFT` is
    // position 1). None for any other expression.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_vhdl_position(const ExpressionId expression)
    {
        if (const auto literal = vhdl_intrinsic_literal(expression)) {
            return literal->second;
        }
        if (const auto attribute
            = evaluate_vhdl_attribute_position(expression)) {
            return attribute;
        }
        // This fold holds a STD_ULOGIC value as its position (16.7).
        return std_ulogic_expression(expression) ? evaluate(expression)
                                                 : std::nullopt;
    }

    // A folded value as the callers outside this evaluator take it: the
    // bits of a STD_ULOGIC '0' or '1', and no fold of the other seven
    // STD_ULOGIC values, whose lowering keeps them (16.7). Positions stay
    // inside the evaluator and evaluate_vhdl_position.
    [[nodiscard]] std::optional<std::int64_t> runtime_integral(
        const std::optional<std::int64_t> value, const ExpressionId expression)
    {
        // A STD_ULOGIC-valued attribute (`T'SUCC(x)`, `T'VAL(n)`) is held
        // as a position too.
        if (!value || *value < 0 || *value > 8
            || unit_.language() != Language::vhdl
            || (!std_ulogic_expression(expression)
                && !evaluate_vhdl_attribute_position(expression))) {
            return value;
        }
        return *value == 2 ? std::optional<std::int64_t> { 0 }
            : *value == 3  ? std::optional<std::int64_t> { 1 }
                           : std::nullopt;
    }

    [[nodiscard]] std::optional<std::int64_t> runtime_declaration_integral(
        const std::optional<std::int64_t> value,
        const DeclarationId declaration)
    {
        if (!value || *value < 0 || *value > 8
            || unit_.language() != Language::vhdl) {
            return value;
        }
        const auto view = unit_.find_declaration(declaration);
        if (!view || view->vhdl == nullptr || !view->vhdl->subtype
            || vhdl_subtype_intrinsic(*view->vhdl->subtype, view->vhdl->scope)
                != support::VhdlIntrinsicEnumeration::std_ulogic) {
            return value;
        }
        return *value == 2 ? std::optional<std::int64_t> { 0 }
            : *value == 3  ? std::optional<std::int64_t> { 1 }
                           : std::nullopt;
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlConstantValue>
    evaluate_vhdl_constant(const ExpressionId expression)
    {
        const auto value = evaluate_vhdl_value(expression);
        if (!value) {
            return std::nullopt;
        }
        if (value->kind == VhdlConstantValue::Kind::integer) {
            return SpecializedHirVhdlConstantValue { value->integer };
        }
        if (value->kind == VhdlConstantValue::Kind::packed) {
            return SpecializedHirVhdlConstantValue { value->packed };
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlRecordValue>
    evaluate_vhdl_record_expression(const ExpressionId expression)
    {
        const auto value = evaluate_vhdl_value(expression);
        if (!value || value->kind != VhdlConstantValue::Kind::record) {
            return std::nullopt;
        }
        SpecializedHirVhdlRecordValue result;
        result.record_type = value->record_type;
        for (const auto& element : value->elements) {
            if (element.kind != VhdlConstantValue::Kind::integer) {
                return std::nullopt;
            }
            result.elements.push_back(element.integer);
        }
        return result;
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlPackedArrayValue>
    evaluate_vhdl_packed_array_expression(const ExpressionId expression)
    {
        const auto value = evaluate_vhdl_value(expression);
        return value ? vhdl_project_packed_array(*value) : std::nullopt;
    }

    [[nodiscard]] bool is_vhdl_boolean_array_subtype(
        const vhdl::SubtypeIndication& subtype, const ScopeId use_scope)
    {
        const auto effective
            = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                subtype, use_scope);
        return effective
            && vhdl_boolean_array_subtype_info(*effective).has_value();
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlBooleanArrayValue>
    evaluate_vhdl_boolean_array_expression(
        const ExpressionId expression,
        const vhdl::SubtypeIndication& expected_subtype,
        const ScopeId use_scope)
    {
        const auto source = unit_.find_expression(expression);
        const auto effective
            = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                expected_subtype, use_scope);
        if (!effective
            || !vhdl_boolean_array_subtype_info(*effective)) {
            return std::nullopt;
        }
        std::optional<VhdlConstantValue> value;
        if (source && source->vhdl != nullptr
            && source->vhdl->kind == vhdl::ExpressionKind::aggregate) {
            value = evaluate_vhdl_aggregate(expression, *effective);
        } else if (source && source->vhdl != nullptr
            && (source->vhdl->kind == vhdl::ExpressionKind::concatenation
                || (source->vhdl->kind == vhdl::ExpressionKind::binary
                    && vhdl_folded_operation(*source->vhdl).operation
                        == vhdl::PredefinedOperation::concatenate))) {
            value = evaluate_vhdl_concatenation(
                *source->vhdl, &*effective);
        } else {
            value = evaluate_vhdl_value(expression);
        }
        if (!value) {
            return std::nullopt;
        }
        auto coerced = vhdl_coerce_value(std::move(*value), *effective);
        auto result = coerced
            ? vhdl_project_boolean_array(*coerced)
            : std::nullopt;
        return result;
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlPackedValue>
    evaluate_vhdl_packed_value_declaration(
        const DeclarationId declaration_id)
    {
        const auto view = unit_.find_declaration(declaration_id);
        if (!view || view->vhdl == nullptr
            || (view->vhdl->form != vhdl::DeclarationForm::constant
                && view->vhdl->form
                    != vhdl::DeclarationForm::generic_constant)) {
            return std::nullopt;
        }
        const auto declared_subtype
            = vhdl_declaration_subtype(*view->vhdl);
        if (!declared_subtype) {
            return std::nullopt;
        }
        const auto effective_subtype
            = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                *declared_subtype, view->vhdl->scope);
        if (!effective_subtype) {
            return std::nullopt;
        }
        auto value = evaluate_vhdl_declaration(declaration_id);
        if (!value) {
            return std::nullopt;
        }
        auto coerced = vhdl_coerce_value(
            std::move(*value), *effective_subtype);
        if (!coerced
            || coerced->kind != VhdlConstantValue::Kind::packed
            || !vhdl_packed_domain(effective_subtype->domain)
            || std::ranges::any_of(coerced->packed.bits,
                [&](const char bit) {
                    return !vhdl_bit_matches_domain(
                        bit, effective_subtype->domain);
                })) {
            return std::nullopt;
        }
        return std::move(coerced->packed);
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlPackedArrayValue>
    evaluate_vhdl_packed_array_declaration(
        const DeclarationId declaration_id)
    {
        const auto view = unit_.find_declaration(declaration_id);
        if (!view || view->vhdl == nullptr
            || (view->vhdl->form != vhdl::DeclarationForm::constant
                && view->vhdl->form
                    != vhdl::DeclarationForm::generic_constant)) {
            return std::nullopt;
        }
        const auto& declaration = *view->vhdl;
        const auto declared_subtype
            = vhdl_declaration_subtype(declaration);
        if (!declared_subtype) {
            return std::nullopt;
        }
        const auto effective_subtype
            = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                *declared_subtype, declaration.scope);
        if (!effective_subtype) {
            return std::nullopt;
        }
        auto value = evaluate_vhdl_declaration(declaration_id);
        if (!value) {
            return std::nullopt;
        }
        auto coerced = vhdl_coerce_value(
            std::move(*value), *effective_subtype);
        return coerced
            ? vhdl_project_packed_array(*coerced)
            : std::nullopt;
    }

    [[nodiscard]] bool execute_program_statements(
        const std::span<const StatementId> statements)
    {
        call_frames_.push_back(CallFrame { });
        for (const auto statement : statements) {
            if (execute_statement(statement) != StatementFlow::normal) {
                call_frames_.pop_back();
                return false;
            }
        }
        call_frames_.pop_back();
        return true;
    }

    [[nodiscard]] std::optional<std::size_t>
    evaluate_systemverilog_type_width(const sv::TypeReference& type)
    {
        return systemverilog_specialized_type_bit_width(type, 0U);
    }

private:
    [[nodiscard]] static bool vhdl_initializer_value_complete(
        const VhdlConstantValue& value)
    {
        if (value.kind == VhdlConstantValue::Kind::integer
            || value.kind == VhdlConstantValue::Kind::packed) {
            return true;
        }
        if (value.kind != VhdlConstantValue::Kind::array
            || value.array_element_subtype == nullptr) {
            return false;
        }
        return std::ranges::all_of(value.elements,
            [](const VhdlConstantValue& element) {
                return vhdl_initializer_value_complete(element);
            });
    }

    [[nodiscard]] bool vhdl_initializer_memo_eligible() const
    {
        return initializer_memo_context_ != nullptr
            && unit_.language() == Language::vhdl
            && call_frames_.empty() && binding_ == nullptr
            && effects_ == nullptr
            && active_vhdl_declarations_.size() == 1U
            && unit_.systemverilog_declarations().empty()
            && unit_.vhdl_declarations().empty()
            && unit_.systemverilog_types().empty()
            && unit_.vhdl_types().empty()
            && unit_.systemverilog_expressions().empty()
            && unit_.vhdl_expressions().empty()
            && unit_.systemverilog_statements().empty()
            && unit_.vhdl_statements().empty()
            && unit_.systemverilog_processes().empty()
            && unit_.vhdl_processes().empty()
            && unit_.systemverilog_instances().empty()
            && unit_.vhdl_instances().empty();
    }

    [[nodiscard]] bool consume_constant_work_unit(
        const std::uint64_t amount = 1U)
    {
        if (amount > maximum_systemverilog_constant_work_units
                - constant_work_units_) {
            return false;
        }
        constant_work_units_ += amount;
        return true;
    }

    // A literal of SEVERITY_LEVEL, FILE_OPEN_KIND, FILE_OPEN_STATUS,
    // FILE_ORIGIN_KIND or FILE_OPEN_STATE that no declaration claims (IEEE
    // 1076-2019 16.3).
    [[nodiscard]] static std::optional<std::int64_t>
    vhdl_predefined_enumeration_ordinal(const vhdl::Expression& expression)
    {
        if (expression.kind != vhdl::ExpressionKind::name
            || (expression.referenced_name
                && (expression.referenced_name->selected
                    || !expression.referenced_name->overloads.empty()))) {
            return std::nullopt;
        }
        for (const auto& type : support::vhdl_standard_enumerations()) {
            if (const auto position = support::vhdl_standard_enumeration_position(
                    type, expression.text)) {
                return position;
            }
        }
        static constexpr std::array<std::pair<std::string_view, int>, 6U>
            literals {{
                { "read_write_mode", 3 },
                { "file_origin_begin", 0 }, { "file_origin_current", 1 },
                { "file_origin_end", 2 }, { "state_open", 0 },
                { "state_closed", 1 },
            }};
        for (const auto& [name, ordinal] : literals) {
            if (support::equal_ignoring_ascii_case(expression.text, name)) {
                return ordinal;
            }
        }
        // The control-character literals of STANDARD.CHARACTER (IEEE
        // 1076-2008 16.3).
        static constexpr std::array<std::string_view, 32U> controls {
            "nul", "soh", "stx", "etx", "eot", "enq", "ack", "bel",
            "bs", "ht", "lf", "vt", "ff", "cr", "so", "si",
            "dle", "dc1", "dc2", "dc3", "dc4", "nak", "syn", "etb",
            "can", "em", "sub", "esc", "fsp", "gsp", "rsp", "usp",
        };
        for (std::size_t code { }; code < controls.size(); ++code) {
            if (support::equal_ignoring_ascii_case(
                    expression.text, controls[code])) {
                return static_cast<int>(code);
            }
        }
        if (support::equal_ignoring_ascii_case(expression.text, "del")) {
            return 127;
        }
        if (expression.text.size() == 4U
            && (expression.text.front() == 'c'
                || expression.text.front() == 'C')) {
            int code { };
            const auto parsed = std::from_chars(expression.text.data() + 1,
                expression.text.data() + expression.text.size(), code);
            if (parsed.ec == std::errc { }
                && parsed.ptr == expression.text.data() + expression.text.size()
                && code >= 128 && code <= 159) {
                return code;
            }
        }
        return std::nullopt;
    }

    // A character literal the context typed as CHARACTER (9.3.2, 12.5):
    // its position (16.3), even when it looks like a BIT ('0').
    [[nodiscard]] std::optional<std::int64_t> vhdl_character_initializer(
        const ExpressionId initializer) const
    {
        const auto literal = vhdl_intrinsic_literal(initializer);
        return literal
                && literal->first == support::VhdlIntrinsicEnumeration::character
            ? std::optional { literal->second }
            : std::nullopt;
    }

    [[nodiscard]] static VhdlConstantValue vhdl_integer_value(
        const std::int64_t value)
    {
        VhdlConstantValue result;
        result.kind = VhdlConstantValue::Kind::integer;
        result.integer = value;
        return result;
    }

    [[nodiscard]] static VhdlConstantValue vhdl_packed_value(
        std::string bits, const std::int64_t left,
        const std::int64_t right)
    {
        VhdlConstantValue result;
        result.kind = VhdlConstantValue::Kind::packed;
        result.packed = { std::move(bits), left, right };
        return result;
    }

    [[nodiscard]] static std::optional<std::size_t> vhdl_range_width(
        const std::int64_t left, const std::int64_t right)
    {
        const auto distance = left >= right
            ? checked_subtract(left, right)
            : checked_subtract(right, left);
        if (!distance || *distance < 0
            || static_cast<std::uint64_t>(*distance)
                >= maximum_systemverilog_constant_work_units) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(*distance) + 1U;
    }

    [[nodiscard]] static std::optional<std::int64_t> vhdl_integer(
        const VhdlConstantValue& value)
    {
        if (value.kind == VhdlConstantValue::Kind::integer) {
            return value.integer;
        }
        if (value.kind != VhdlConstantValue::Kind::packed
            || value.packed.bits.empty()
            || value.packed.bits.size() > 63U
            || std::ranges::any_of(value.packed.bits,
                [](const char bit) { return bit != '0' && bit != '1'; })) {
            return std::nullopt;
        }
        std::uint64_t result { };
        for (const auto bit : value.packed.bits) {
            result = (result << 1U)
                | static_cast<std::uint64_t>(bit == '1');
        }
        return static_cast<std::int64_t>(result);
    }

    [[nodiscard]] std::optional<std::int64_t> vhdl_integer_expression(
        const ExpressionId expression)
    {
        const auto value = evaluate_vhdl_value(expression);
        if (!value) {
            return std::nullopt;
        }
        // A STD_ULOGIC value is its position (16.7): an index of an array
        // indexed by STD_ULOGIC, or a bound.
        if (value->kind == VhdlConstantValue::Kind::packed
            && value->packed.bits.size() == 1U
            && vhdl_std_ulogic_expression(expression)) {
            return vhdl_std_ulogic_position(*value);
        }
        return vhdl_integer(*value);
    }

    // A condition: a STD_ULOGIC condition is the implicit `??` of it, true
    // for '1' and 'H' only (IEEE 1076-2019 9.2.9, 16.7), never its position.
    [[nodiscard]] std::optional<std::int64_t> vhdl_condition_expression(
        const ExpressionId expression)
    {
        const auto value = evaluate_vhdl_value(expression);
        if (!value) {
            return std::nullopt;
        }
        const auto single_bit = value->kind == VhdlConstantValue::Kind::packed
            && value->packed.bits.size() == 1U;
        // A frame keeps a STD_ULOGIC object's value as its position.
        if ((single_bit || value->kind == VhdlConstantValue::Kind::integer)
            && vhdl_std_ulogic_expression(expression)) {
            const auto position = single_bit
                ? vhdl_std_ulogic_position(*value)
                : std::optional { value->integer };
            if (!position) {
                return std::nullopt;
            }
            return *position == 3 || *position == 7 ? 1 : 0;
        }
        return vhdl_integer(*value);
    }

    [[nodiscard]] std::optional<std::pair<std::int64_t, std::int64_t>>
    vhdl_packed_bounds(const vhdl::SubtypeIndication& subtype)
    {
        for (const auto& constraint : subtype.constraints) {
            const auto left = constraint.left
                    ? constraint.left
                    : constraint.left_expression
                    ? vhdl_integer_expression(
                          *constraint.left_expression)
                    : std::nullopt;
            const auto right = constraint.right
                    ? constraint.right
                    : constraint.right_expression
                    ? vhdl_integer_expression(
                          *constraint.right_expression)
                    : std::nullopt;
            if (left && right) {
                return std::pair { *left, *right };
            }
        }
        if (subtype.unconstrained || !subtype.constraints.empty()) {
            return std::nullopt;
        }
        if (subtype.executable_width
            && *subtype.executable_width != 0U
            && *subtype.executable_width
                <= maximum_systemverilog_constant_work_units) {
            const auto width = static_cast<std::int64_t>(
                *subtype.executable_width);
            return std::pair { width - 1, std::int64_t { 0 } };
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_coerce_packed(
        VhdlConstantValue value, const vhdl::SubtypeIndication& subtype)
    {
        if (value.kind != VhdlConstantValue::Kind::packed) {
            if (value.kind == VhdlConstantValue::Kind::integer
                && subtype.domain == vhdl::ValueDomain::integer) {
                return value;
            }
            // A CHARACTER constant evaluates to its position; as an element
            // it is the 8-bit character code. The mark's provided type says
            // it denotes STANDARD's CHARACTER (12.3, 16.3).
            if (value.kind == VhdlConstantValue::Kind::integer
                && subtype.constraints.empty()
                && subtype.provided_type == vhdl::ProvidedType::character
                && value.integer >= 0 && value.integer <= 255) {
                std::string bits;
                for (int bit = 7; bit >= 0; --bit) {
                    bits.push_back(
                        ((value.integer >> bit) & 1) != 0 ? '1' : '0');
                }
                return vhdl_packed_value(std::move(bits), 7, 0);
            }
            return std::nullopt;
        }
        const auto bounds = vhdl_packed_bounds(subtype);
        if (!bounds) {
            return subtype.constraints.empty()
                ? std::optional { std::move(value) }
                : std::nullopt;
        }
        const auto width = vhdl_range_width(bounds->first, bounds->second);
        if (!width || *width != value.packed.bits.size()) {
            return std::nullopt;
        }
        value.packed.left_bound = bounds->first;
        value.packed.right_bound = bounds->second;
        return value;
    }

    [[nodiscard]] static bool vhdl_packed_domain(
        const vhdl::ValueDomain domain)
    {
        return domain == vhdl::ValueDomain::bit2
            || domain == vhdl::ValueDomain::logic4
            || domain == vhdl::ValueDomain::logic9;
    }

    [[nodiscard]] static bool vhdl_bit_matches_domain(
        const char bit, const vhdl::ValueDomain domain)
    {
        if (bit == '0' || bit == '1') {
            return vhdl_packed_domain(domain);
        }
        const auto upper = static_cast<char>(std::toupper(
            static_cast<unsigned char>(bit)));
        if (domain == vhdl::ValueDomain::logic4) {
            return upper == 'X' || upper == 'Z';
        }
        if (domain == vhdl::ValueDomain::logic9) {
            return upper == 'U' || upper == 'X' || upper == 'Z'
                || upper == 'W' || upper == 'L' || upper == 'H'
                || upper == '-';
        }
        return false;
    }

    [[nodiscard]] std::optional<std::pair<std::int64_t, std::int64_t>>
    vhdl_callable_return_bounds(const vhdl::SubtypeIndication& subtype)
    {
        if (subtype.constraints.size() != 1U
            || subtype.constraints.front().kind
                != vhdl::RangeKind::array_index
            || subtype.constraints.front().null) {
            return std::nullopt;
        }
        const auto& constraint = subtype.constraints.front();
        const auto left = constraint.left
                ? constraint.left
                : constraint.left_expression
                ? vhdl_integer_expression(*constraint.left_expression)
                : std::nullopt;
        const auto right = constraint.right
                ? constraint.right
                : constraint.right_expression
                ? vhdl_integer_expression(*constraint.right_expression)
                : std::nullopt;
        return left && right
            ? std::optional { std::pair { *left, *right } }
            : std::nullopt;
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    vhdl_coerce_callable_return(VhdlConstantValue value,
        const vhdl::SubtypeIndication& subtype)
    {
        // A BOOLEAN result is its position number (IEEE 1076-2008 5.2.2.1).
        if (value.kind == VhdlConstantValue::Kind::integer) {
            return subtype.domain == vhdl::ValueDomain::integer
                    || (subtype.domain == vhdl::ValueDomain::boolean
                        && (value.integer == 0 || value.integer == 1))
                ? std::optional { std::move(value) }
                : std::nullopt;
        }
        // A record result has the function's record type (6.5.6.2).
        if (value.kind == VhdlConstantValue::Kind::record) {
            const auto* record = vhdl_record_definition(subtype);
            return record != nullptr && record->id == value.record_type
                ? std::optional { std::move(value) }
                : std::nullopt;
        }
        if (value.kind == VhdlConstantValue::Kind::array) {
            auto coerced = vhdl_coerce_value(
                std::move(value), subtype);
            if (!coerced) {
                return std::nullopt;
            }
            if (coerced->boolean_array_element) {
                return coerced;
            }
            if (!vhdl_project_packed_array(*coerced)) {
                return std::nullopt;
            }
            return coerced;
        }
        if (value.kind != VhdlConstantValue::Kind::packed) {
            return std::nullopt;
        }
        if (!vhdl_packed_domain(subtype.domain)) {
            return std::nullopt;
        }
        if (value.packed.bits.size()
            > maximum_systemverilog_constant_work_units) {
            return std::nullopt;
        }
        if (!consume_constant_work_unit(value.packed.bits.size())) {
            return std::nullopt;
        }
        if (std::ranges::any_of(value.packed.bits,
                [&](const char bit) {
                    return !vhdl_bit_matches_domain(bit, subtype.domain);
                })) {
            return std::nullopt;
        }

        const auto actual_width = vhdl_range_width(
            value.packed.left_bound, value.packed.right_bound);
        if (!actual_width || *actual_width != value.packed.bits.size()) {
            return std::nullopt;
        }

        if (!subtype.constraints.empty()) {
            const auto bounds = vhdl_callable_return_bounds(subtype);
            const auto expected_width = bounds
                ? vhdl_range_width(bounds->first, bounds->second)
                : std::nullopt;
            if (!bounds || !expected_width
                || *expected_width != value.packed.bits.size()) {
                return std::nullopt;
            }
            value.packed.left_bound = bounds->first;
            value.packed.right_bound = bounds->second;
            return value;
        }

        // Unconstrained packed arrays carry no declared aggregate width.
        // Their executable width can describe only an element or placeholder
        // layout, so preserve the value's actual bounds before consulting it.
        if (subtype.unconstrained) {
            return std::move(value);
        }

        if (subtype.executable_width) {
            if (*subtype.executable_width == 0U
                || *subtype.executable_width
                    != value.packed.bits.size()) {
                return std::nullopt;
            }
            return value;
        }
        return std::nullopt;
    }

    // A logic vector of the IEEE packages (STD_ULOGIC_VECTOR,
    // STD_LOGIC_VECTOR, NUMERIC_STD's and NUMERIC_BIT's UNSIGNED and SIGNED,
    // and their subtypes) is a packed value in this evaluator, by its native
    // identity (gate BD D2): its elements are its bits, not array elements.
    [[nodiscard]] bool vhdl_native_logic_vector(
        const vhdl::SubtypeIndication& subtype) const
    {
        // A mark analysis left unbound carries the provided type the
        // resolution pass found visible where it is written (12.3, 12.4).
        const auto provided = subtype.type_mark.target.valid()
            ? [&] {
                  const auto* native
                      = vhdl_native_type_of(unit_, subtype.type_mark.target);
                  return native != nullptr
                          && vhdl_native_domain(*native)
                              != VhdlNativeDomain::none
                      ? vhdl_native_provided_type(*native)
                      : vhdl::ProvidedType::none;
              }()
            : subtype.provided_type;
        return native_logic_vector_type(provided);
    }

    // The vector types of IEEE.STD_LOGIC_1164, NUMERIC_STD, NUMERIC_BIT and
    // the Synopsys STD_LOGIC_ARITH.
    [[nodiscard]] static bool native_logic_vector_type(
        const vhdl::ProvidedType provided) noexcept
    {
        using Provided = vhdl::ProvidedType;
        switch (provided) {
        case Provided::std_logic_vector:
        case Provided::std_ulogic_vector:
        case Provided::numeric_std_unsigned:
        case Provided::numeric_std_signed:
        case Provided::numeric_bit_unsigned:
        case Provided::numeric_bit_signed:
        case Provided::std_logic_arith_unsigned:
        case Provided::std_logic_arith_signed:
            return true;
        default: return false;
        }
    }

    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    vhdl_array_element_subtype(
        const vhdl::SubtypeIndication& subtype)
    {
        auto type_id = subtype.type_mark.target;
        const auto fail = [](std::string_view) {
            return std::optional<vhdl::SubtypeIndication> { };
        };
        if (!type_id.valid()) {
            return fail("type-target-missing");
        }
        if (vhdl_native_logic_vector(subtype)) {
            return fail("native-logic-vector");
        }
        std::set<TypeId> visited;
        while (type_id.valid() && visited.insert(type_id).second) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return fail(type ? "type-vhdl-missing"
                                 : "type-lookup-missing");
            }
            const auto& definition = *type->vhdl;
            if (definition.form == vhdl::TypeForm::array) {
                if (definition.array_dimensions.size() != 1U) {
                    return fail("array-dimension-count");
                }
                if (!definition.element_subtype) {
                    return fail("array-element-subtype-missing");
                }
                return definition.element_subtype;
            }
            if ((definition.form != vhdl::TypeForm::subtype
                    && definition.form != vhdl::TypeForm::alias)
                || !definition.base.type_mark.target.valid()) {
                return fail("unsupported-form-or-base-target");
            }
            type_id = definition.base.type_mark.target;
        }
        return fail("type-chain-cycle-or-depth");
    }

    struct VhdlBooleanArraySubtypeInfo {
        TypeId array_type;
        TypeId element_type;
        vhdl::SubtypeIndication element_subtype;
    };

    struct VhdlArrayRange {
        std::int64_t left { };
        std::int64_t right { };
        bool descending { };
        bool null { };
    };

    struct VhdlIndexSubtypeRange {
        std::int64_t left { };
        std::int64_t right { };
        std::int64_t minimum { };
        std::int64_t maximum { };
        bool descending { };
    };

    [[nodiscard]] std::optional<TypeId> vhdl_array_base_type(
        const vhdl::SubtypeIndication& subtype)
    {
        if (vhdl_native_logic_vector(subtype)) {
            return std::nullopt;
        }
        auto type_id = subtype.type_mark.target;
        std::set<TypeId> visited;
        while (type_id.valid() && visited.insert(type_id).second) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return std::nullopt;
            }
            const auto& definition = *type->vhdl;
            if (definition.form == vhdl::TypeForm::array) {
                return definition.array_dimensions.size() == 1U
                    ? std::optional { type_id }
                    : std::nullopt;
            }
            if ((definition.form != vhdl::TypeForm::subtype
                    && definition.form != vhdl::TypeForm::alias)
                || !definition.base.type_mark.target.valid()) {
                return std::nullopt;
            }
            type_id = definition.base.type_mark.target;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<VhdlArrayRange>
    vhdl_evaluated_array_range(const vhdl::RangeConstraint& source)
    {
        // The direction of an attribute-derived range is only known after
        // its subtype has been materialized by the resolver. Do not infer it
        // from the evaluated endpoints: null and singleton ranges do not
        // determine direction from their bounds.
        if (source.direction_from_bounds) {
            return std::nullopt;
        }
        const auto left = source.left
                ? source.left
                : source.left_expression
                ? vhdl_integer_expression(*source.left_expression)
                : std::nullopt;
        const auto right = source.right
                ? source.right
                : source.right_expression
                ? vhdl_integer_expression(*source.right_expression)
                : std::nullopt;
        if (!left || !right) {
            return std::nullopt;
        }
        const auto null = source.null
            || (source.descending ? *left < *right : *left > *right);
        return VhdlArrayRange {
            *left, *right, source.descending, null
        };
    }

    [[nodiscard]] std::optional<VhdlIndexSubtypeRange>
    vhdl_array_index_subtype_range(const TypeId array_type)
    {
        const auto array = unit_.find_type(array_type);
        if (!array || array->vhdl == nullptr
            || array->vhdl->form != vhdl::TypeForm::array
            || array->vhdl->array_dimensions.size() != 1U) {
            return std::nullopt;
        }
        const auto& index = array->vhdl->array_dimensions.front()
                                .index_subtype;
        // STD.STANDARD's NATURAL and POSITIVE (16.3), compiler-served with
        // no declaration, by the STANDARD declaration analysis stored for
        // the index subtype name (IEEE.STD_LOGIC_1164's vectors are
        // indexed by NATURAL, 16.7): ascending from 0 or 1.
        if (!index.selected && index.analyzed) {
            using Standard = support::StandardDeclaration;
            if (index.standard == Standard::natural
                || index.standard == Standard::positive) {
                const std::int64_t low
                    = index.standard == Standard::natural ? 0 : 1;
                constexpr auto high = std::numeric_limits<std::int64_t>::max();
                return VhdlIndexSubtypeRange { low, high, low, high, false };
            }
        }
        if (!index.selected) {
            return std::nullopt;
        }
        const auto declaration = unit_.find_declaration(*index.selected);
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        if (declaration->vhdl->subtype) {
            const auto& constraints
                = declaration->vhdl->subtype->constraints;
            const auto scalar = std::ranges::find_if(
                constraints, [](const vhdl::RangeConstraint& range) {
                    return range.kind != vhdl::RangeKind::array_index;
                });
            if (scalar != constraints.end()) {
                const auto range = vhdl_evaluated_array_range(*scalar);
                if (!range || range->null) {
                    return std::nullopt;
                }
                return VhdlIndexSubtypeRange {
                    range->left,
                    range->right,
                    std::min(range->left, range->right),
                    std::max(range->left, range->right),
                    range->descending,
                };
            }
        }
        auto type_id = declaration->vhdl->subtype
                && declaration->vhdl->subtype->type_mark.target.valid()
            ? std::optional {
                  declaration->vhdl->subtype->type_mark.target
              }
            : declaration->vhdl->declared_type;
        if (!type_id) {
            return std::nullopt;
        }
        std::set<TypeId> visited;
        while (type_id->valid() && visited.insert(*type_id).second) {
            const auto type = unit_.find_type(*type_id);
            if (!type || type->vhdl == nullptr) {
                return std::nullopt;
            }
            const auto& definition = *type->vhdl;
            if (definition.form == vhdl::TypeForm::enumeration) {
                if (definition.enumeration_literals.empty()) {
                    return std::nullopt;
                }
                const auto left = static_cast<std::int64_t>(
                    definition.enumeration_literals.front().ordinal);
                const auto right = static_cast<std::int64_t>(
                    definition.enumeration_literals.back().ordinal);
                return VhdlIndexSubtypeRange {
                    left, right, std::min(left, right),
                    std::max(left, right), false
                };
            }
            if (definition.scalar_range) {
                const auto range
                    = vhdl_evaluated_array_range(*definition.scalar_range);
                if (!range || range->null) {
                    return std::nullopt;
                }
                return VhdlIndexSubtypeRange {
                    range->left,
                    range->right,
                    std::min(range->left, range->right),
                    std::max(range->left, range->right),
                    range->descending,
                };
            }
            const auto base_range = std::ranges::find_if(
                definition.base.constraints,
                [](const vhdl::RangeConstraint& range) {
                    return range.kind != vhdl::RangeKind::array_index;
                });
            if (base_range != definition.base.constraints.end()) {
                const auto range
                    = vhdl_evaluated_array_range(*base_range);
                if (!range || range->null) {
                    return std::nullopt;
                }
                return VhdlIndexSubtypeRange {
                    range->left,
                    range->right,
                    std::min(range->left, range->right),
                    std::max(range->left, range->right),
                    range->descending,
                };
            }
            if ((definition.form != vhdl::TypeForm::subtype
                    && definition.form != vhdl::TypeForm::alias)
                || !definition.base.type_mark.target.valid()) {
                return std::nullopt;
            }
            type_id = definition.base.type_mark.target;
        }
        return std::nullopt;
    }

    [[nodiscard]] static std::optional<std::size_t>
    vhdl_array_range_width(const VhdlArrayRange& range)
    {
        if (range.null) {
            const auto null_by_direction = range.descending
                ? range.left < range.right
                : range.left > range.right;
            if (!null_by_direction) {
                return std::nullopt;
            }
            return std::size_t { 0U };
        }
        if ((range.descending && range.left < range.right)
            || (!range.descending && range.left > range.right)) {
            return std::nullopt;
        }
        return vhdl_range_width(range.left, range.right);
    }

    [[nodiscard]] std::optional<VhdlArrayRange>
    vhdl_array_bounds(const vhdl::SubtypeIndication& subtype)
    {
        // BOOLEAN_VECTOR is unconstrained (16.3): only an index constraint
        // gives its bounds.
        if (vhdl_standard_boolean_vector(subtype)) {
            const auto range = std::ranges::find_if(subtype.constraints,
                [](const vhdl::RangeConstraint& constraint) {
                    return constraint.kind == vhdl::RangeKind::array_index;
                });
            return range != subtype.constraints.end()
                    && std::ranges::count_if(subtype.constraints,
                           [](const vhdl::RangeConstraint& constraint) {
                               return constraint.kind
                                   == vhdl::RangeKind::array_index;
                           })
                        == 1
                ? vhdl_evaluated_array_range(*range)
                : std::nullopt;
        }
        const auto array_type = vhdl_array_base_type(subtype);
        const auto type = array_type
            ? unit_.find_type(*array_type)
            : std::nullopt;
        const auto* definition
            = type && type->vhdl != nullptr ? type->vhdl : nullptr;
        if (definition == nullptr
            || definition->array_dimensions.size() != 1U) {
            return std::nullopt;
        }
        const auto range = std::ranges::find_if(
            subtype.constraints, [](const vhdl::RangeConstraint& constraint) {
                return constraint.kind == vhdl::RangeKind::array_index;
            });
        if (range != subtype.constraints.end()) {
            return vhdl_evaluated_array_range(*range);
        }
        if (definition->array_dimensions.front().constraint) {
            return vhdl_evaluated_array_range(
                *definition->array_dimensions.front().constraint);
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<TypeId> vhdl_standard_boolean_type(
        const vhdl::SubtypeIndication& subtype, const ScopeId use_scope)
    {
        const auto effective
            = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                subtype, use_scope);
        if (!effective
            || effective->domain != vhdl::ValueDomain::boolean
            || effective->unconstrained
            || !effective->constraints.empty()
            || effective->predefined_attribute
            || effective->predefined_attribute_dimension
            || !effective->resolution_function.spelling.empty()
            || !effective->resolution_function.canonical.empty()
            || effective->has_unspecified_parts()) {
            return std::nullopt;
        }

        // STANDARD's BOOLEAN is compiler-served (16.3): the mark's provided
        // type says the indication denotes it (12.3), and an invalid TypeId
        // stands for it. A retained type is a user type, never BOOLEAN.
        if (!effective->type_mark.target.valid()) {
            return effective->provided_type == vhdl::ProvidedType::boolean
                ? std::optional { TypeId { } }
                : std::nullopt;
        }
        return std::nullopt;
    }

    /// Whether `subtype` denotes STANDARD's BOOLEAN_VECTOR (IEEE 1076-2019
    /// 16.3), possibly index constrained: compiler-served, so its mark has
    /// no retained type and the stored provided type says it (12.3), as for
    /// BOOLEAN (vhdl_standard_boolean_type).
    [[nodiscard]] static bool vhdl_standard_boolean_vector(
        const vhdl::SubtypeIndication& subtype) noexcept
    {
        return !subtype.type_mark.target.valid()
            && subtype.provided_type == vhdl::ProvidedType::boolean_vector
            && !subtype.predefined_attribute
            && !subtype.has_unspecified_parts();
    }

    /// BOOLEAN_VECTOR's element subtype: BOOLEAN, compiler-served (16.3).
    [[nodiscard]] static vhdl::SubtypeIndication vhdl_standard_boolean_subtype()
    {
        vhdl::SubtypeIndication boolean;
        boolean.domain = vhdl::ValueDomain::boolean;
        boolean.provided_type = vhdl::ProvidedType::boolean;
        return boolean;
    }

    [[nodiscard]] std::optional<VhdlBooleanArraySubtypeInfo>
    vhdl_boolean_array_subtype_info(
        const vhdl::SubtypeIndication& subtype)
    {
        // An invalid TypeId stands for the compiler-served BOOLEAN_VECTOR
        // and for its element type BOOLEAN.
        if (vhdl_standard_boolean_vector(subtype)) {
            return VhdlBooleanArraySubtypeInfo {
                TypeId { }, TypeId { }, vhdl_standard_boolean_subtype()
            };
        }
        const auto array_type = vhdl_array_base_type(subtype);
        const auto element_subtype = vhdl_array_element_subtype(subtype);
        if (!array_type || !element_subtype) {
            return std::nullopt;
        }
        const auto type = unit_.find_type(*array_type);
        const auto* definition
            = type && type->vhdl != nullptr ? type->vhdl : nullptr;
        const auto declaration = definition != nullptr
            ? unit_.find_declaration(definition->declaration)
            : std::nullopt;
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto effective_element
            = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                *element_subtype, declaration->vhdl->scope);
        const auto element_type = effective_element
            ? vhdl_standard_boolean_type(
                  *effective_element, declaration->vhdl->scope)
            : std::nullopt;
        if (!effective_element || !element_type) {
            return std::nullopt;
        }
        return VhdlBooleanArraySubtypeInfo {
            *array_type, *element_type, *effective_element
        };
    }

    [[nodiscard]] static bool vhdl_predefined_integer_range(
        const vhdl::SubtypeIndication& subtype)
    {
        if (subtype.constraints.empty()) {
            return subtype.integer_storage_width == 32U
                || subtype.integer_storage_width == 64U;
        }
        if (subtype.constraints.size() != 1U) {
            return false;
        }
        const auto& constraint = subtype.constraints.front();
        if (constraint.kind != vhdl::RangeKind::integer
            || !constraint.left || !constraint.right
            || constraint.left_expression || constraint.right_expression
            || constraint.descending || constraint.null) {
            return false;
        }
        if (subtype.integer_storage_width == 32U) {
            return *constraint.left
                    == std::numeric_limits<std::int32_t>::min()
                && *constraint.right
                    == std::numeric_limits<std::int32_t>::max();
        }
        if (subtype.integer_storage_width == 64U) {
            return *constraint.left
                    == std::numeric_limits<std::int64_t>::min()
                && *constraint.right
                    == std::numeric_limits<std::int64_t>::max();
        }
        return false;
    }

    /// NATURAL and POSITIVE, the predefined subtypes of INTEGER, bound the
    /// elements by their low bound (IEEE 1076-2019 5.2.3.1, 16.3).
    [[nodiscard]] static bool vhdl_predefined_integer_subtype_range(
        const vhdl::SubtypeIndication& subtype, const std::int64_t low)
    {
        if (subtype.constraints.empty()) {
            return subtype.integer_storage_width == 32U
                || subtype.integer_storage_width == 64U;
        }
        if (subtype.constraints.size() != 1U) {
            return false;
        }
        const auto& constraint = subtype.constraints.front();
        if (constraint.kind != vhdl::RangeKind::integer
            || !constraint.left || !constraint.right
            || constraint.left_expression || constraint.right_expression
            || constraint.descending || constraint.null) {
            return false;
        }
        const auto high = subtype.integer_storage_width == 32U
            ? std::int64_t { std::numeric_limits<std::int32_t>::max() }
            : subtype.integer_storage_width == 64U
            ? std::numeric_limits<std::int64_t>::max()
            : std::int64_t { };
        return high != 0 && *constraint.left == low
            && *constraint.right == high;
    }

    [[nodiscard]] static bool vhdl_integer_array_element_subtype(
        const vhdl::SubtypeIndication& subtype)
    {
        const auto integer
            = subtype.provided_type == vhdl::ProvidedType::integer;
        const auto natural
            = subtype.provided_type == vhdl::ProvidedType::natural;
        const auto positive
            = subtype.provided_type == vhdl::ProvidedType::positive;
        return subtype.domain == vhdl::ValueDomain::integer
            && (integer || natural || positive)
            && !subtype.type_mark.target.valid()
            && (integer
                    ? vhdl_predefined_integer_range(subtype)
                    : vhdl_predefined_integer_subtype_range(
                          subtype, natural ? 0 : 1))
            && !subtype.unconstrained
            && subtype.signed_value && subtype.integer_storage_width != 0U
            && subtype.executable_width == subtype.integer_storage_width
            && subtype.resolution_function.spelling.empty()
            && subtype.resolution_function.canonical.empty()
            && subtype.builtin_type == vhdl::BuiltinTypeIdentity::none
            && !subtype.predefined_attribute
            && !subtype.predefined_attribute_dimension
            && !subtype.has_unspecified_parts();
    }

    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    vhdl_effective_integer_array_element_subtype(
        const vhdl::SubtypeIndication& subtype)
    {
        const auto element_subtype = vhdl_array_element_subtype(subtype);
        if (!element_subtype) {
            return std::nullopt;
        }
        // The element subtype may not yet carry its INTEGER domain.
        auto integer_element = *element_subtype;
        if (integer_element.domain == vhdl::ValueDomain::unknown) {
            integer_element.domain = vhdl::ValueDomain::integer;
        }
        // The element's type mark denotes STD.STANDARD's INTEGER, NATURAL
        // or POSITIVE: the stored provided type (12.3, 16.3), with no
        // declared type as its target (vhdl_integer_array_element_subtype).
        if (!vhdl_integer_array_element_subtype(integer_element)) {
            return std::nullopt;
        }

        auto type_id = subtype.type_mark.target;
        std::set<TypeId> visited;
        while (type_id.valid() && visited.insert(type_id).second) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return std::nullopt;
            }
            const auto& definition = *type->vhdl;
            if (definition.form == vhdl::TypeForm::array) {
                if (definition.array_dimensions.size() != 1U
                    || !definition.element_subtype) {
                    return std::nullopt;
                }
                const auto declaration
                    = unit_.find_declaration(definition.declaration);
                if (!declaration || declaration->vhdl == nullptr) {
                    return std::nullopt;
                }
                const auto effective
                    = CompiledDesignResolver { unit_ }
                          .effective_vhdl_subtype(
                              *definition.element_subtype,
                              declaration->vhdl->scope);
                if (!effective
                    || !vhdl_integer_array_element_subtype(*effective)
                    || element_subtype->integer_storage_width
                        != effective->integer_storage_width) {
                    return std::nullopt;
                }
                return effective;
            }
            if ((definition.form != vhdl::TypeForm::subtype
                    && definition.form != vhdl::TypeForm::alias)
                || !definition.base.type_mark.target.valid()) {
                return std::nullopt;
            }
            type_id = definition.base.type_mark.target;
        }
        return std::nullopt;
    }

    [[nodiscard]] static bool vhdl_same_integer_array_element_subtype(
        const vhdl::SubtypeIndication& expected,
        const vhdl::SubtypeIndication& actual)
    {
        return vhdl_integer_array_element_subtype(expected)
            && vhdl_integer_array_element_subtype(actual)
            && expected.type_mark.target == actual.type_mark.target
            && expected.integer_storage_width
                == actual.integer_storage_width;
    }

    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_array_value(
        const vhdl::SubtypeIndication& subtype)
    {
        const auto bounds = vhdl_array_bounds(subtype);
        const auto boolean_array
            = vhdl_boolean_array_subtype_info(subtype);
        // The compiler-served BOOLEAN_VECTOR has no retained array type.
        const auto array_type = vhdl_standard_boolean_vector(subtype)
            ? std::optional { TypeId { } }
            : vhdl_array_base_type(subtype);
        auto element_subtype = vhdl_array_element_subtype(subtype);
        const auto integer_element_subtype
            = vhdl_effective_integer_array_element_subtype(subtype);
        if (integer_element_subtype) {
            element_subtype = integer_element_subtype;
        } else if (boolean_array) {
            element_subtype = boolean_array->element_subtype;
        }
        if (!bounds || !array_type) {
            return std::nullopt;
        }
        if (!element_subtype) {
            return std::nullopt;
        }
        const bool integer_element
            = integer_element_subtype.has_value();
        const bool boolean_element = boolean_array.has_value();
        const bool unresolved_integer_element
            = element_subtype->domain == vhdl::ValueDomain::integer
            || (element_subtype->signed_value
                && element_subtype->integer_storage_width != 0U);
        if (unresolved_integer_element && !integer_element) {
            return std::nullopt;
        }
        const auto width = bounds
            ? vhdl_array_range_width(*bounds)
            : std::nullopt;
        if (!width || (*width == 0U && !boolean_element)) {
            return std::nullopt;
        }
        const auto element_bounds = integer_element
            ? std::nullopt
            : vhdl_packed_bounds(*element_subtype);
        const auto element_width = element_bounds
            ? vhdl_range_width(element_bounds->first, element_bounds->second)
            : std::nullopt;
        const auto element_work = integer_element
            ? std::optional<std::size_t> { sizeof(std::int64_t) }
            : boolean_element
            ? std::optional<std::size_t> { 1U }
            : element_width;
        if (!element_work) {
            return std::nullopt;
        }
        if (*width > maximum_systemverilog_constant_work_units
            || (*width != 0U
                && *element_work
                    > maximum_systemverilog_constant_work_units / *width)
            || *width > maximum_systemverilog_constant_work_units
                / sizeof(VhdlConstantValue)) {
            return std::nullopt;
        }
        if (!consume_constant_work_unit(
                static_cast<std::uint64_t>(*width)
                * sizeof(VhdlConstantValue))) {
            return std::nullopt;
        }
        if (!consume_constant_work_unit(
                static_cast<std::uint64_t>(*width) * *element_work)) {
            return std::nullopt;
        }
        if (!consume_constant_work_unit(sizeof(vhdl::SubtypeIndication))) {
            return std::nullopt;
        }
        VhdlConstantValue result;
        result.kind = VhdlConstantValue::Kind::array;
        result.array_type = *array_type;
        result.boolean_array_element = boolean_element;
        result.array_element_type = boolean_element
            ? boolean_array->element_type
            : TypeId { };
        result.array_left = bounds->left;
        result.array_right = bounds->right;
        result.array_descending = bounds->descending;
        result.array_null = bounds->null;
        result.array_element_subtype
            = std::make_shared<const vhdl::SubtypeIndication>(
                std::move(*element_subtype));
        result.elements.resize(*width);
        return result;
    }

    [[nodiscard]] std::optional<std::size_t>
    vhdl_boolean_array_width(const VhdlConstantValue& value) const
    {
        if (value.kind != VhdlConstantValue::Kind::array
            || !value.boolean_array_element) {
            return std::nullopt;
        }
        const VhdlArrayRange range {
            value.array_left,
            value.array_right,
            value.array_descending,
            value.array_null,
        };
        const auto width = vhdl_array_range_width(range);
        if (!width || *width != value.elements.size()) {
            return std::nullopt;
        }
        return width;
    }

    /// The range of `width` (> 0) elements starting at the left bound of an
    /// array type's index subtype, as an unconstrained array value takes
    /// (IEEE 1076-2008 9.2.5). An invalid `array_type` is the compiler-served
    /// BOOLEAN_VECTOR (vhdl_boolean_array_subtype_info), indexed by NATURAL
    /// (16.3): 0 to width - 1.
    [[nodiscard]] std::optional<VhdlArrayRange>
    vhdl_index_subtype_leading_range(
        const TypeId array_type, const std::size_t width)
    {
        const auto index_range = array_type.valid()
            ? vhdl_array_index_subtype_range(array_type)
            : std::optional { VhdlIndexSubtypeRange { 0,
                  std::numeric_limits<std::int64_t>::max(), 0,
                  std::numeric_limits<std::int64_t>::max(), false } };
        if (!index_range
            || width - 1U
                > static_cast<std::size_t>(
                    std::numeric_limits<std::int64_t>::max())) {
            return std::nullopt;
        }
        const auto offset = static_cast<std::int64_t>(width - 1U);
        const auto right = index_range->descending
            ? checked_subtract(index_range->left, offset)
            : checked_add(index_range->left, offset);
        if (!right || *right < index_range->minimum
            || *right > index_range->maximum) {
            return std::nullopt;
        }
        return VhdlArrayRange {
            index_range->left, *right, index_range->descending, false };
    }

    [[nodiscard]] bool vhdl_boolean_array_is_unconstrained(
        const vhdl::SubtypeIndication& subtype)
    {
        if (vhdl_standard_boolean_vector(subtype)) {
            return std::ranges::none_of(subtype.constraints,
                [](const vhdl::RangeConstraint& constraint) {
                    return constraint.kind == vhdl::RangeKind::array_index;
                });
        }
        const auto array_type = vhdl_array_base_type(subtype);
        const auto type = array_type
            ? unit_.find_type(*array_type)
            : std::nullopt;
        return array_type && subtype.unconstrained
            && std::ranges::none_of(
                subtype.constraints,
                [](const vhdl::RangeConstraint& constraint) {
                    return constraint.kind == vhdl::RangeKind::array_index;
                })
            && type && type->vhdl != nullptr
            && type->vhdl->array_dimensions.size() == 1U
            && type->vhdl->array_dimensions.front().unconstrained
            && !type->vhdl->array_dimensions.front().constraint;
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    vhdl_boolean_array_value_for_width(
        const vhdl::SubtypeIndication& subtype,
        const std::size_t width)
    {
        auto constrained = vhdl_array_value(subtype);
        if (constrained) {
            if (!constrained->boolean_array_element
                || constrained->elements.size() != width) {
                return std::nullopt;
            }
            return constrained;
        }
        const auto info = vhdl_boolean_array_subtype_info(subtype);
        if (!info || !vhdl_boolean_array_is_unconstrained(subtype)
            || width == 0U
            || width > maximum_systemverilog_constant_work_units
            || width > maximum_systemverilog_constant_work_units
                / sizeof(VhdlConstantValue)) {
            return std::nullopt;
        }
        const auto range
            = vhdl_index_subtype_leading_range(info->array_type, width);
        if (!range) {
            return std::nullopt;
        }
        if (!consume_constant_work_unit(
                static_cast<std::uint64_t>(width)
                * sizeof(VhdlConstantValue))) {
            return std::nullopt;
        }
        VhdlConstantValue value;
        value.kind = VhdlConstantValue::Kind::array;
        value.array_type = info->array_type;
        value.array_element_type = info->element_type;
        value.boolean_array_element = true;
        value.array_left = range->left;
        value.array_right = range->right;
        value.array_descending = range->descending;
        value.array_element_subtype
            = std::make_shared<const vhdl::SubtypeIndication>(
                info->element_subtype);
        value.elements.resize(width);
        return value;
    }

    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_coerce_value(
        VhdlConstantValue value, const vhdl::SubtypeIndication& subtype)
    {
        // A record value keeps its elements; its type must be the subtype's
        // (IEEE 1076-2008 5.3.3).
        if (value.kind == VhdlConstantValue::Kind::record) {
            const auto* record = vhdl_record_definition(subtype);
            return record != nullptr && record->id == value.record_type
                ? std::optional { std::move(value) }
                : std::nullopt;
        }
        if (value.kind == VhdlConstantValue::Kind::array) {
            const auto boolean_array
                = vhdl_boolean_array_subtype_info(subtype);
            if (value.boolean_array_element || boolean_array) {
                const auto actual_width
                    = vhdl_boolean_array_width(value);
                if (!value.boolean_array_element || !boolean_array
                    || !actual_width
                    || value.array_type != boolean_array->array_type
                    || value.array_element_type
                        != boolean_array->element_type) {
                    return std::nullopt;
                }
                for (const auto& element : value.elements) {
                    if (element.kind != VhdlConstantValue::Kind::integer
                        || (element.integer != 0 && element.integer != 1)) {
                        return std::nullopt;
                    }
                }
                if (auto expected = vhdl_array_value(subtype)) {
                    const auto expected_width
                        = vhdl_boolean_array_width(*expected);
                    if (!expected->boolean_array_element
                        || expected->array_type != value.array_type
                        || expected->array_element_type
                            != value.array_element_type
                        || !expected_width
                        || *expected_width != *actual_width) {
                        return std::nullopt;
                    }
                    value.array_left = expected->array_left;
                    value.array_right = expected->array_right;
                    value.array_descending
                        = expected->array_descending;
                    value.array_null = expected->array_null;
                } else if (!vhdl_boolean_array_is_unconstrained(subtype)) {
                    return std::nullopt;
                }
                value.array_element_subtype
                    = std::make_shared<const vhdl::SubtypeIndication>(
                        boolean_array->element_subtype);
                return value;
            }
            const auto expected = vhdl_array_value(subtype);
            if (!expected
                || expected->array_left != value.array_left
                || expected->array_right != value.array_right
                || expected->elements.size() != value.elements.size()) {
                return std::nullopt;
            }
            const bool expected_integer_element
                = vhdl_integer_array_element_subtype(
                    *expected->array_element_subtype);
            const bool actual_integer_element
                = vhdl_integer_array_element_subtype(
                    *value.array_element_subtype);
            const auto expected_element_bounds = expected_integer_element
                ? std::nullopt
                : vhdl_packed_bounds(*expected->array_element_subtype);
            const auto actual_element_bounds = actual_integer_element
                ? std::nullopt
                : vhdl_packed_bounds(*value.array_element_subtype);
            const bool same_packed_element
                = expected_element_bounds && actual_element_bounds
                && *expected_element_bounds == *actual_element_bounds;
            const bool same_integer_element
                = expected_integer_element && actual_integer_element
                && vhdl_same_integer_array_element_subtype(
                       *expected->array_element_subtype,
                       *value.array_element_subtype);
            if (!same_packed_element && !same_integer_element) {
                return std::nullopt;
            }
            for (auto& element : value.elements) {
                if (element.kind == VhdlConstantValue::Kind::invalid) {
                    continue;
                }
                if (same_integer_element
                    && element.kind != VhdlConstantValue::Kind::integer) {
                    return std::nullopt;
                }
                auto coerced = vhdl_coerce_packed(
                    std::move(element), *expected->array_element_subtype);
                if (!coerced) {
                    return std::nullopt;
                }
                element = std::move(*coerced);
            }
            value.array_element_subtype
                = expected->array_element_subtype;
            return value;
        }
        return vhdl_coerce_packed(std::move(value), subtype);
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlPackedArrayValue>
    vhdl_project_packed_array(const VhdlConstantValue& value)
    {
        if (value.kind != VhdlConstantValue::Kind::array
            || !vhdl_packed_domain(
                value.array_element_subtype->domain)) {
            return std::nullopt;
        }
        const auto outer_width = vhdl_range_width(
            value.array_left, value.array_right);
        const auto element_bounds = vhdl_packed_bounds(
            *value.array_element_subtype);
        const auto element_width = element_bounds
            ? vhdl_range_width(element_bounds->first,
                  element_bounds->second)
            : std::nullopt;
        if (!outer_width || *outer_width == 0U
            || *outer_width != value.elements.size()
            || value.elements.size()
                > maximum_systemverilog_constant_work_units
            || !element_bounds || !element_width
            || *element_width == 0U
            || *element_width
                > maximum_systemverilog_constant_work_units
                    / value.elements.size()
            || !consume_constant_work_unit(value.elements.size())) {
            return std::nullopt;
        }

        SpecializedHirVhdlPackedArrayValue result;
        result.left_bound = value.array_left;
        result.right_bound = value.array_right;
        result.element_domain = value.array_element_subtype->domain;
        result.elements.reserve(value.elements.size());
        for (const auto& element : value.elements) {
            if (element.kind != VhdlConstantValue::Kind::packed
                || element.packed.bits.size() != *element_width
                || std::pair { element.packed.left_bound,
                       element.packed.right_bound } != *element_bounds
                || !consume_constant_work_unit(
                    element.packed.bits.size())
                || std::ranges::any_of(element.packed.bits,
                    [&](const char bit) {
                        return !vhdl_bit_matches_domain(bit,
                            result.element_domain);
                    })) {
                return std::nullopt;
            }
            result.elements.push_back(element.packed);
        }
        return result;
    }

    [[nodiscard]] std::optional<SpecializedHirVhdlBooleanArrayValue>
    vhdl_project_boolean_array(const VhdlConstantValue& value)
    {
        // An invalid array type is the compiler-served BOOLEAN_VECTOR
        // (vhdl_boolean_array_subtype_info).
        if (value.kind != VhdlConstantValue::Kind::array
            || !value.boolean_array_element
            || value.array_element_subtype == nullptr) {
            return std::nullopt;
        }
        const auto width = vhdl_boolean_array_width(value);
        if (!width
            || *width > maximum_systemverilog_constant_work_units
            || !consume_constant_work_unit(*width)) {
            return std::nullopt;
        }
        SpecializedHirVhdlBooleanArrayValue result;
        result.array_type = value.array_type;
        result.element_type = value.array_element_type;
        result.left_bound = value.array_left;
        result.right_bound = value.array_right;
        result.descending = value.array_descending;
        result.null_range = value.array_null;
        result.elements.reserve(value.elements.size());
        for (const auto& element : value.elements) {
            if (element.kind != VhdlConstantValue::Kind::integer
                || (element.integer != 0 && element.integer != 1)) {
                return std::nullopt;
            }
            result.elements.push_back(
                static_cast<std::uint8_t>(element.integer));
        }
        return result;
    }

    [[nodiscard]] bool vhdl_aggregate_uses_others(
        const vhdl::AggregateAssociation& association)
    {
        if (association.choice_marker
            == support::ExpressionMarker::vhdl_others_choice) {
            return true;
        }
        if (association.choices.size() != 1U) {
            return false;
        }
        const auto choice = unit_.find_expression(
            association.choices.front());
        return choice && choice->vhdl != nullptr
            && (choice->vhdl->kind == vhdl::ExpressionKind::default_choice
                || choice->vhdl->marker
                    == support::ExpressionMarker::vhdl_others_choice);
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_boolean_element(const ExpressionId expression_id,
        const VhdlBooleanArraySubtypeInfo& array_info)
    {
        const auto expression = unit_.find_expression(expression_id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->vhdl;
        if (source.kind == vhdl::ExpressionKind::boolean_literal) {
            // BOOLEAN's literal as typing decided it (5.2.2.1).
            return source.boolean_value
                ? std::optional { vhdl_integer_value(*source.boolean_value ? 1 : 0) }
                : std::nullopt;
        }
        if (source.kind != vhdl::ExpressionKind::name
            || !source.referenced_name
            || !source.referenced_name->selected) {
            return std::nullopt;
        }
        const auto declaration = unit_.find_declaration(
            *source.referenced_name->selected);
        if (!declaration || declaration->vhdl == nullptr
            || (declaration->vhdl->form
                    != vhdl::DeclarationForm::constant
                && declaration->vhdl->form
                    != vhdl::DeclarationForm::generic_constant)) {
            return std::nullopt;
        }
        const auto subtype
            = vhdl_declaration_subtype(*declaration->vhdl);
        const auto type = subtype
            ? vhdl_standard_boolean_type(
                  *subtype, declaration->vhdl->scope)
            : std::nullopt;
        if (!type || *type != array_info.element_type) {
            return std::nullopt;
        }
        const auto value = evaluate_vhdl_declaration(
            *source.referenced_name->selected);
        return value
                && value->kind == VhdlConstantValue::Kind::integer
                && (value->integer == 0 || value->integer == 1)
            ? value
            : std::nullopt;
    }

    /// The record type a subtype denotes, through subtypes and aliases.
    [[nodiscard]] const vhdl::TypeDefinition* vhdl_record_definition(
        const vhdl::SubtypeIndication& subtype) const
    {
        auto type_id = subtype.type_mark.target;
        std::set<TypeId> visited;
        while (type_id.valid() && visited.insert(type_id).second) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return nullptr;
            }
            if (type->vhdl->form == vhdl::TypeForm::record) {
                return type->vhdl;
            }
            if (type->vhdl->form != vhdl::TypeForm::subtype
                && type->vhdl->form != vhdl::TypeForm::alias) {
                return nullptr;
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        return nullptr;
    }

    /// An element value in its element subtype: an aggregate takes that
    /// subtype as its context (IEEE 1076-2008 9.3.3.1).
    [[nodiscard]] std::optional<VhdlConstantValue> evaluate_vhdl_element(
        const ExpressionId value_id,
        const vhdl::SubtypeIndication& element_subtype,
        const ScopeId element_scope)
    {
        const auto effective = CompiledDesignResolver { unit_ }
                                   .effective_vhdl_subtype(
                                       element_subtype, element_scope)
                                   .value_or(element_subtype);
        const auto value = unit_.find_expression(value_id);
        if (value && value->vhdl != nullptr
            && value->vhdl->kind == vhdl::ExpressionKind::aggregate) {
            return evaluate_vhdl_aggregate(value_id, effective);
        }
        auto result = evaluate_vhdl_value(value_id);
        if (result && result->kind == VhdlConstantValue::Kind::packed) {
            if (auto coerced = vhdl_coerce_value(*result, effective)) {
                result = std::move(coerced);
            }
        }
        return result;
    }

    /// A record aggregate by position, by element name and with OTHERS
    /// (IEEE 1076-2008 9.3.3.2).
    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_record_aggregate(const vhdl::Expression& aggregate,
        const vhdl::TypeDefinition& record)
    {
        const auto owner = unit_.find_declaration(record.declaration);
        if (!owner || owner->vhdl == nullptr
            || !consume_constant_work_unit(record.record_elements.size())) {
            return std::nullopt;
        }
        const auto scope = owner->vhdl->scope;
        const auto& elements = record.record_elements;
        std::vector<std::optional<ExpressionId>> values(elements.size());
        std::optional<ExpressionId> others;
        std::size_t position { };
        for (const auto& association : aggregate.associations) {
            if (association.positional()) {
                if (position >= values.size()) {
                    return std::nullopt;
                }
                values[position++] = association.value;
                continue;
            }
            bool named = false;
            for (const auto choice_id : association.choices) {
                const auto choice = unit_.find_expression(choice_id);
                if (!choice || choice->vhdl == nullptr) {
                    return std::nullopt;
                }
                if (choice->vhdl->kind
                        == vhdl::ExpressionKind::default_choice
                    || choice->vhdl->marker
                        == support::ExpressionMarker::vhdl_others_choice) {
                    others = association.value;
                    named = true;
                    continue;
                }
                // The element the choice names, by its lexical identity
                // (9.3.3.2, 15.4).
                const auto element
                    = vhdl_choice_element_position(*choice->vhdl);
                if (!element || *element >= elements.size()) {
                    return std::nullopt;
                }
                values[*element] = association.value;
                named = true;
            }
            if (!named) {
                return std::nullopt;
            }
        }
        VhdlConstantValue result;
        result.kind = VhdlConstantValue::Kind::record;
        result.record_type = record.id;
        result.elements.reserve(elements.size());
        for (std::size_t index { }; index < elements.size(); ++index) {
            const auto value_id = values[index] ? values[index] : others;
            if (!value_id) {
                return std::nullopt;
            }
            auto element = evaluate_vhdl_element(
                *value_id, elements[index].subtype, scope);
            if (!element) {
                return std::nullopt;
            }
            result.elements.push_back(std::move(*element));
        }
        return result;
    }

    /// The element at `position` (declaration order, 5.3.3) of a record
    /// value (IEEE 1076-2008 8.3).
    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_record_element_at(
        const VhdlConstantValue& value, const std::size_t position) const
    {
        if (value.kind != VhdlConstantValue::Kind::record) {
            return std::nullopt;
        }
        const auto type = unit_.find_type(value.record_type);
        if (!type || type->vhdl == nullptr
            || type->vhdl->record_elements.size() != value.elements.size()
            || position >= value.elements.size()) {
            return std::nullopt;
        }
        return value.elements[position];
    }

    /// A selected name `c.e.f` of a record-valued object: its prefix's value
    /// projected to the elements (IEEE 1076-2008 8.3).
    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_selected_value(const vhdl::Expression& name)
    {
        if (name.kind != vhdl::ExpressionKind::name) {
            return std::nullopt;
        }
        const std::string_view text { name.text };
        // A name typing stored no result for selects no element (gate BD2
        // K3: never found by its spelling).
        if (!name.referenced_name || !name.referenced_name->analyzed) {
            unstored_record_element(
                "specialization::evaluate_vhdl_selected_value", name);
            return std::nullopt;
        }
        // The object a selected name `o.e.f` starts with, as name analysis
        // selected it (8.3, 12.3): the suffixes after the part spelling the
        // object's designator select record elements. Compared as interned
        // symbols (the typing pass does the same).
        if (!name.referenced_name->selected) {
            return std::nullopt;
        }
        const auto declaration = *name.referenced_name->selected;
        const auto object = unit_.find_declaration(declaration);
        if (!object || object->vhdl == nullptr
            || !vhdl_evaluable_value_form(object->vhdl->form)) {
            return std::nullopt;
        }
        std::size_t dot = std::string_view::npos;
        {
            const auto designator = support::vhdl_symbol(
                !object->vhdl->spelling.empty()
                        && support::is_extended_vhdl_identifier(
                            object->vhdl->spelling)
                    ? std::string_view { object->vhdl->spelling }
                    : std::string_view { object->vhdl->name });
            for (std::size_t begin { }; begin < text.size();) {
                const auto end = std::min(text.find('.', begin), text.size());
                if (support::vhdl_symbol(text.substr(begin, end - begin))
                    == designator) {
                    if (end < text.size()) {
                        dot = end;
                    }
                    break;
                }
                begin = end + 1U;
            }
        }
        if (dot == std::string_view::npos) {
            return std::nullopt;
        }
        auto value = evaluate_vhdl_declaration(declaration);
        const bool traced = support::trace_enabled(
            support::TraceChannel::specialization);
        std::string trace_text;
        if (traced) {
            // The prefix object and, for a formal generic, the actual
            // this specialization associates with it (6.5.6.2).
            const auto& actuals = unit_.specialization().actual_identities;
            const auto actual = std::ranges::find(actuals, declaration,
                &SpecializedHirActualIdentity::declaration);
            trace_text = "record element read '" + std::string { text }
                + "' of unit '"
                + traced_unit_name(unit_.design(), unit_.unit())
                + "': prefix '"
                + traced_declaration_name(unit_.design(), declaration)
                + "' " + (value ? "has a value" : "has no value");
            if (actual != actuals.end()) {
                trace_text += ", formal generic with actual "
                    + traced_identity(actual->identity);
                if (actual->actual_declaration) {
                    trace_text += unit_.find_declaration(
                                      *actual->actual_declaration)
                        ? " (declaration found)"
                        : " (declaration missing)";
                }
            }
        }
        // Each suffix selects the element typing found by its lexical
        // identity (15.4, 8.3: Name::element_positions).
        const auto remaining = text.substr(dot + 1U);
        const auto& positions = name.referenced_name->element_positions;
        const auto suffixes = static_cast<std::size_t>(
            std::ranges::count(remaining, '.')) + 1U;
        if (positions.size() != suffixes) {
            value.reset();
        }
        for (std::size_t step { }; value && step < positions.size(); ++step) {
            value = vhdl_record_element_at(*value, positions[step]);
        }
        if (traced) {
            trace_text += value ? ", element projected"
                                : ", element not projected";
            support::trace(support::TraceChannel::specialization,
                trace_location(unit_.design().semantics, name.source),
                trace_text);
        }
        return value;
    }

    /// The bounds of the array aggregate `(l to r => e)` or
    /// `(l downto r => e)` of `width` elements in context `subtype` (IEEE
    /// 1076-2008 9.3.3.3): a context of fully constrained array subtype (a
    /// qualified expression's type mark, an object's subtype) gives its
    /// index range; else the bounds are the smallest and largest choices,
    /// in the direction of the discrete range when `e` has the aggregate's
    /// type, otherwise in that of the index subtype of the base type. A
    /// context range of another length is left to the caller's length check
    /// (the choice's own bounds, as before).
    [[nodiscard]] std::pair<std::int64_t, std::int64_t>
    vhdl_single_range_aggregate_bounds(const vhdl::Expression& aggregate,
        const vhdl::AggregateAssociation& association,
        const vhdl::SubtypeIndication& subtype, const std::int64_t left,
        const std::int64_t right, const bool descending,
        const std::size_t width)
    {
        const auto context = std::ranges::find_if(subtype.constraints,
            [](const vhdl::RangeConstraint& constraint) {
                return constraint.kind == vhdl::RangeKind::array_index;
            });
        if (context != subtype.constraints.end()) {
            const auto range = vhdl_evaluated_array_range(*context);
            const auto length = range && !range->null
                ? vhdl_range_width(range->left, range->right)
                : std::nullopt;
            if (length && *length == width) {
                return { range->left, range->right };
            }
            return { left, right };
        }
        if (!subtype.unconstrained) {
            return { left, right };
        }
        const auto element = unit_.find_expression(association.value);
        const bool aggregate_typed = element && element->vhdl != nullptr
            && element->vhdl->type && element->vhdl->type == aggregate.type;
        bool result_descending = descending;
        if (!aggregate_typed) {
            // NATURAL, the index subtype of the compiler-served vectors
            // (16.3), ascends; a declared array type's index subtype gives
            // its own direction.
            const auto array_type = vhdl_array_base_type(subtype);
            const auto index_range = array_type
                ? vhdl_array_index_subtype_range(*array_type)
                : std::nullopt;
            result_descending = index_range && index_range->descending;
        }
        const auto low = std::min(left, right);
        const auto high = std::max(left, right);
        return result_descending ? std::pair { high, low }
                                 : std::pair { low, high };
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_aggregate(const ExpressionId expression_id,
        const vhdl::SubtypeIndication& subtype)
    {
        const auto expression = unit_.find_expression(expression_id);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind != vhdl::ExpressionKind::aggregate
            || expression->vhdl->associations.empty()) {
            return std::nullopt;
        }
        if (const auto* record = vhdl_record_definition(subtype)) {
            return evaluate_vhdl_record_aggregate(*expression->vhdl, *record);
        }
        // `(1 to n => '1')`: one range choice gives the aggregate its bounds
        // (IEEE 1076-2008 9.3.3.3).
        if (expression->vhdl->associations.size() == 1U
            && expression->vhdl->associations.front().choices.size() == 1U) {
            const auto& association = expression->vhdl->associations.front();
            const auto choice = unit_.find_expression(
                association.choices.front());
            if (choice && choice->vhdl != nullptr
                && (choice->vhdl->kind == vhdl::ExpressionKind::binary
                    || choice->vhdl->kind == vhdl::ExpressionKind::slice)
                && choice->vhdl->operands.size() == 2U
                && choice->vhdl->range_direction
                    != vhdl::WrittenRangeDirection::none) {
                const auto left = vhdl_integer_expression(
                    choice->vhdl->operands[0]);
                const auto right = vhdl_integer_expression(
                    choice->vhdl->operands[1]);
                const bool descending = choice->vhdl->range_direction
                    == vhdl::WrittenRangeDirection::downto;
                const auto fill = evaluate_vhdl_value(association.value);
                const auto width = left && right
                        && (descending ? *left >= *right : *left <= *right)
                    ? vhdl_range_width(*left, *right)
                    : std::nullopt;
                if (width && fill
                    && fill->kind == VhdlConstantValue::Kind::packed
                    && fill->packed.bits.size() == 1U
                    && vhdl_known_bits(fill->packed.bits)
                    && consume_constant_work_unit(*width)) {
                    const auto [value_left, value_right]
                        = vhdl_single_range_aggregate_bounds(*expression->vhdl,
                            association, subtype, *left, *right, descending,
                            *width);
                    return vhdl_packed_value(
                        std::string(*width, fill->packed.bits.front()),
                        value_left, value_right);
                }
            }
        }
        if (!vhdl_aggregate_uses_others(
                expression->vhdl->associations.front())
            && vhdl_effective_integer_array_element_subtype(subtype)) {
            // Positional or named associations of an array of INTEGER or its
            // subtypes cover every element (IEEE 1076-2019 9.3.3.3).
            auto value = vhdl_array_value(subtype);
            if (!value || value->boolean_array_element
                || expression->vhdl->associations.size()
                    > value->elements.size()) {
                return std::nullopt;
            }
            const auto descending = value->array_left >= value->array_right;
            std::vector<bool> assigned(value->elements.size());
            for (std::size_t index { };
                index < expression->vhdl->associations.size(); ++index) {
                const auto& association
                    = expression->vhdl->associations[index];
                std::size_t position = index;
                if (!association.positional()) {
                    if (association.choices.size() != 1U) {
                        return std::nullopt;
                    }
                    const auto choice = vhdl_integer_expression(
                        association.choices.front());
                    const auto offset = choice
                        ? (descending
                                ? checked_subtract(value->array_left, *choice)
                                : checked_subtract(*choice, value->array_left))
                        : std::nullopt;
                    if (!offset || *offset < 0
                        || static_cast<std::uint64_t>(*offset)
                            >= value->elements.size()) {
                        return std::nullopt;
                    }
                    position = static_cast<std::size_t>(*offset);
                }
                auto element = evaluate_vhdl_value(association.value);
                if (!element
                    || element->kind != VhdlConstantValue::Kind::integer
                    || assigned[position]
                    || !consume_constant_work_unit(sizeof(std::int64_t))) {
                    return std::nullopt;
                }
                assigned[position] = true;
                value->elements[position] = std::move(*element);
            }
            if (!std::ranges::all_of(assigned, [](const bool done) {
                    return done;
                })) {
                return std::nullopt;
            }
            return value;
        }
        if (!vhdl_aggregate_uses_others(
                expression->vhdl->associations.front())) {
            const auto array_info
                = vhdl_boolean_array_subtype_info(subtype);
            auto value = vhdl_boolean_array_value_for_width(
                subtype, expression->vhdl->associations.size());
            if (!array_info || !value
                || !value->boolean_array_element
                || expression->vhdl->associations.size()
                    != value->elements.size()) {
                return std::nullopt;
            }
            for (std::size_t index { };
                index < expression->vhdl->associations.size(); ++index) {
                const auto& association
                    = expression->vhdl->associations[index];
                if (!association.positional()) {
                    return std::nullopt;
                }
                auto element = evaluate_vhdl_boolean_element(
                    association.value, *array_info);
                if (!element
                    || !consume_constant_work_unit(sizeof(std::int64_t))) {
                    return std::nullopt;
                }
                value->elements[index] = std::move(*element);
            }
            return value;
        }
        if (expression->vhdl->associations.size() != 1U) {
            return std::nullopt;
        }
        const auto& association = expression->vhdl->associations.front();
        if (const auto array_info
            = vhdl_boolean_array_subtype_info(subtype)) {
            auto value = vhdl_array_value(subtype);
            auto fill = evaluate_vhdl_boolean_element(
                association.value, *array_info);
            if (!value || !value->boolean_array_element || !fill
                || !consume_constant_work_unit(value->elements.size())) {
                return std::nullopt;
            }
            std::ranges::fill(value->elements, *fill);
            return value;
        }
        auto element_subtype = vhdl_array_element_subtype(subtype);
        if (const auto integer_element_subtype
            = vhdl_effective_integer_array_element_subtype(subtype)) {
            element_subtype = integer_element_subtype;
        }
        const auto fill_expression = unit_.find_expression(
            association.value);
        std::optional<VhdlConstantValue> fill;
        if (fill_expression && fill_expression->vhdl != nullptr
            && fill_expression->vhdl->kind
                == vhdl::ExpressionKind::aggregate) {
            if (!element_subtype) {
                return std::nullopt;
            }
            const auto effective_element_subtype
                = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                    *element_subtype, expression->vhdl->scope);
            const bool standard_logic_vector
                = effective_element_subtype
                && (effective_element_subtype->builtin_type
                        == vhdl::BuiltinTypeIdentity::ieee_std_logic_1164_std_logic_vector
                    || effective_element_subtype->builtin_type
                        == vhdl::BuiltinTypeIdentity::ieee_std_logic_1164_std_ulogic_vector);
            if (!standard_logic_vector
                || effective_element_subtype->domain
                    != vhdl::ValueDomain::logic9
                || effective_element_subtype->unconstrained
                || effective_element_subtype->constraints.size() != 1U
                || effective_element_subtype->constraints.front().kind
                    != vhdl::RangeKind::array_index
                || effective_element_subtype->constraints.front().null) {
                return std::nullopt;
            }
            const auto element_bounds
                = vhdl_packed_bounds(*effective_element_subtype);
            const auto element_width = element_bounds
                ? vhdl_range_width(
                      element_bounds->first, element_bounds->second)
                : std::nullopt;
            if (!element_width || *element_width == 0U
                || *element_width
                    > maximum_systemverilog_constant_work_units) {
                return std::nullopt;
            }
            fill = evaluate_vhdl_aggregate(
                association.value, *effective_element_subtype);
        } else {
            fill = evaluate_vhdl_value(association.value);
        }
        if (!fill) {
            return std::nullopt;
        }
        if (element_subtype) {
            auto value = vhdl_array_value(subtype);
            if (!value) {
                return std::nullopt;
            }
            auto element = vhdl_coerce_packed(
                std::move(*fill), *element_subtype);
            if (!element
                || !consume_constant_work_unit(
                    value->elements.size())) {
                return std::nullopt;
            }
            std::ranges::fill(value->elements, *element);
            return value;
        }
        const auto bounds = vhdl_packed_bounds(subtype);
        const auto width = bounds
            ? vhdl_range_width(bounds->first, bounds->second)
            : std::nullopt;
        if (!bounds || !width
            || fill->kind != VhdlConstantValue::Kind::packed
            || fill->packed.bits.size() != 1U
            || !vhdl_known_bits(fill->packed.bits)
            || !consume_constant_work_unit(*width)) {
            return std::nullopt;
        }
        return vhdl_packed_value(
            std::string(*width, fill->packed.bits.front()),
            bounds->first, bounds->second);
    }

    [[nodiscard]] static std::optional<vhdl::SubtypeIndication>
    vhdl_declaration_subtype(const vhdl::Declaration& declaration)
    {
        if (declaration.subtype) {
            return declaration.subtype;
        }
        // The declaration denotes its own type (6.2, 6.3).
        return vhdl::declared_subtype(declaration);
    }

    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    vhdl_lvalue_subtype(const ExpressionId target_id)
    {
        const auto target = unit_.find_expression(target_id);
        if (!target || target->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& expression = *target->vhdl;
        if (expression.kind == vhdl::ExpressionKind::name
            && expression.referenced_name
            && expression.referenced_name->selected) {
            const auto declaration = unit_.find_declaration(
                *expression.referenced_name->selected);
            return declaration && declaration->vhdl != nullptr
                ? vhdl_declaration_subtype(*declaration->vhdl)
                : std::nullopt;
        }
        if (expression.kind == vhdl::ExpressionKind::index
            && expression.operands.size() == 2U) {
            const auto base = evaluate_vhdl_value(
                expression.operands.front());
            return base && base->kind == VhdlConstantValue::Kind::array
                ? std::optional { *base->array_element_subtype }
                : std::nullopt;
        }
        return std::nullopt;
    }

    [[nodiscard]] static std::optional<std::size_t> vhdl_bit_offset(
        const SpecializedHirVhdlPackedValue& vector,
        const std::int64_t index)
    {
        const auto descending
            = vector.left_bound >= vector.right_bound;
        const auto offset = descending
            ? checked_subtract(vector.left_bound, index)
            : checked_subtract(index, vector.left_bound);
        if (!offset || *offset < 0
            || static_cast<std::uint64_t>(*offset)
                >= vector.bits.size()) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(*offset);
    }

    [[nodiscard]] static bool vhdl_known_bits(
        const std::string_view bits)
    {
        return !bits.empty()
            && std::ranges::all_of(bits, [](const char bit) {
                   return bit == '0' || bit == '1';
               });
    }

    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_packed_index(
        const VhdlConstantValue& base, const std::int64_t index)
    {
        if (base.kind == VhdlConstantValue::Kind::packed) {
            const auto offset = vhdl_bit_offset(base.packed, index);
            return offset
                ? std::optional { vhdl_packed_value(
                      base.packed.bits.substr(*offset, 1U), index, index) }
                : std::nullopt;
        }
        if (base.kind != VhdlConstantValue::Kind::array) {
            return std::nullopt;
        }
        const auto descending = base.boolean_array_element
            ? base.array_descending
            : base.array_left >= base.array_right;
        const auto offset = descending
            ? checked_subtract(base.array_left, index)
            : checked_subtract(index, base.array_left);
        const auto position = offset && *offset >= 0
            ? static_cast<std::uint64_t>(*offset)
            : std::numeric_limits<std::uint64_t>::max();
        if (position >= base.elements.size()
            || base.elements[static_cast<std::size_t>(position)].kind
                == VhdlConstantValue::Kind::invalid) {
            return std::nullopt;
        }
        return base.elements[static_cast<std::size_t>(position)];
    }

    // An integer, enumeration or physical object (IEEE 1076-2008 5.2).
    [[nodiscard]] bool vhdl_scalar_declaration(
        const DeclarationId declaration) const
    {
        const auto type_class = vhdl_declaration_type_class(
            unit_.design(), declaration);
        return type_class == InferredVhdlTypeClass::integer
            || type_class == InferredVhdlTypeClass::discrete
            || type_class == InferredVhdlTypeClass::physical;
    }

    // The value of a constant whose initializer is a string literal and
    // whose subtype is a vector of BIT or STD_ULOGIC, or none for any other
    // constant. `folded` is the generic evaluation of the literal, which
    // numbers an unconstrained subtype from the right.
    [[nodiscard]] std::optional<VhdlConstantValue>
    vhdl_string_literal_initializer(const vhdl::Declaration& declaration,
        const ExpressionId initializer,
        const std::optional<VhdlConstantValue>& folded) const
    {
        const auto literal = unit_.find_expression(initializer);
        if (!literal || literal->vhdl == nullptr
            || literal->vhdl->kind != vhdl::ExpressionKind::string_literal
            || !literal->vhdl->decoded_string
            || literal->vhdl->decoded_string->empty()
            || !declaration.subtype) {
            return std::nullopt;
        }
        const auto effective = CompiledDesignResolver { unit_ }
                                   .effective_vhdl_subtype(
                                       *declaration.subtype, declaration.scope);
        if (!effective) {
            return std::nullopt;
        }
        const bool logic_vector = effective->builtin_type
                == vhdl::BuiltinTypeIdentity::
                    ieee_std_logic_1164_std_logic_vector
            || effective->builtin_type
                == vhdl::BuiltinTypeIdentity::
                    ieee_std_logic_1164_std_ulogic_vector;
        const bool bit_vector
            = declaration.subtype->provided_type
                == vhdl::ProvidedType::bit_vector
            || effective->provided_type == vhdl::ProvidedType::bit_vector;
        if (!logic_vector && !bit_vector) {
            return std::nullopt;
        }
        const auto& bits = *literal->vhdl->decoded_string;
        constexpr std::string_view logic_characters { "UX01ZWLH-" };
        if (!std::ranges::all_of(bits, [&](const char bit) {
                return logic_vector ? logic_characters.find(bit)
                        != std::string_view::npos
                                    : bit == '0' || bit == '1';
            })) {
            return std::nullopt;
        }
        if (!effective->constraints.empty()) {
            // The generic evaluation numbers the literal; the constraint
            // then gives it its range.
            return folded ? std::nullopt
                          : std::optional { vhdl_packed_value(bits,
                                static_cast<std::int64_t>(bits.size()) - 1,
                                0) };
        }
        return vhdl_packed_value(
            bits, 0, static_cast<std::int64_t>(bits.size()) - 1);
    }

    /// The value of generic `declaration` whose composite actual the
    /// instantiating region evaluated at elaboration (IEEE 1076-2008
    /// 14.4.2.1, 6.5.6.2): decoded by the formal's subtype from the
    /// actual's stored bits (SpecializedHirActualIdentity::
    /// vhdl_elaborated_bits), the leftmost element first:
    ///  - an array of INTEGER elements: each element its subtype's storage
    ///    width of two's complement bits, most significant first;
    ///  - a one-dimensional array of BIT or STD_ULOGIC elements (5.3.2):
    ///    one digit per element, a value of the element type;
    ///  - an array of BOOLEAN elements: one bit per element (its position);
    ///  - a record whose elements are INTEGER, BIT, BOOLEAN or STD_ULOGIC
    ///    scalars (5.3.3): the elements in declaration order, each its
    ///    storage width (vhdl_elaborated_record).
    /// None for an actual of any other subtype, or bits that are no value of
    /// it (the generic is then read from its signal only).
    [[nodiscard]] std::optional<VhdlConstantValue>
    vhdl_elaborated_composite(const DeclarationId declaration)
    {
        const auto* const actual
            = unit_.specialization().actual_identities.find(declaration);
        const auto view = unit_.find_declaration(declaration);
        if (actual == nullptr || !actual->vhdl_elaborated_bits || !view
            || view->vhdl == nullptr
            || view->vhdl->form != vhdl::DeclarationForm::generic_constant) {
            return std::nullopt;
        }
        const auto declared = actual->vhdl_elaborated_subtype
            ? actual->vhdl_elaborated_subtype
            : vhdl_declaration_subtype(*view->vhdl);
        const auto effective = declared
            ? CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                  *declared, view->vhdl->scope)
            : std::nullopt;
        if (!effective) {
            return std::nullopt;
        }
        const std::string_view bits { *actual->vhdl_elaborated_bits };
        if (vhdl_record_definition(*effective) != nullptr) {
            return vhdl_elaborated_record(*effective, bits);
        }
        if (vhdl_effective_integer_array_element_subtype(*effective)) {
            return vhdl_elaborated_integer_array(*effective, bits);
        }
        // An array of composite elements is none of the forms above.
        if (const auto element = vhdl_array_element_subtype(*effective);
            element
            && (vhdl_array_element_subtype(*element)
                || vhdl_record_definition(*element) != nullptr)) {
            return std::nullopt;
        }
        if (vhdl_boolean_array_subtype_info(*effective)) {
            auto value = vhdl_array_value(*effective);
            if (!value || !value->boolean_array_element
                || bits.size() != value->elements.size()
                || bits.find_first_not_of("01") != std::string_view::npos) {
                return std::nullopt;
            }
            for (std::size_t index { }; index < bits.size(); ++index) {
                value->elements[index] = vhdl_integer_value(bits[index] == '1' ? 1 : 0);
            }
            return vhdl_coerce_value(std::move(*value), *effective);
        }
        // A one-dimensional array of BIT or STD_ULOGIC elements (BIT_VECTOR,
        // STD_ULOGIC_VECTOR, their subtypes; the subtype's domain is its
        // element's): the packed value whose digits are the elements, the
        // formal's one index range (an array_index constraint) its bounds.
        const auto index_ranges = std::ranges::count_if(effective->constraints,
            [](const vhdl::RangeConstraint& constraint) {
                return constraint.kind == vhdl::RangeKind::array_index;
            });
        if (index_ranges != 1 || !vhdl_packed_domain(effective->domain)) {
            return std::nullopt;
        }
        const auto index = std::ranges::find_if(effective->constraints,
            [](const vhdl::RangeConstraint& constraint) {
                return constraint.kind == vhdl::RangeKind::array_index;
            });
        const auto bounds = vhdl_evaluated_array_range(*index);
        const auto width = bounds ? vhdl_array_range_width(*bounds) : std::nullopt;
        if (!width || *width == 0U || *width != bits.size()
            || !std::ranges::all_of(bits, [&](const char digit) {
                   return vhdl_bit_matches_domain(digit, effective->domain);
               })) {
            return std::nullopt;
        }
        return vhdl_packed_value(std::string { bits }, bounds->left, bounds->right);
    }

    /// An elaborated INTEGER array actual (vhdl_elaborated_composite).
    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_elaborated_integer_array(
        const vhdl::SubtypeIndication& effective, const std::string_view bits)
    {
        auto value = vhdl_array_value(effective);
        if (!value || value->boolean_array_element || !value->array_element_subtype) {
            return std::nullopt;
        }
        const auto width = value->array_element_subtype->integer_storage_width;
        if (width == 0U || width > 64U || bits.size() / width != value->elements.size()
            || bits.size() % width != 0U
            || bits.find_first_not_of("01") != std::string_view::npos) {
            return std::nullopt;
        }
        for (std::size_t element { }; element < value->elements.size(); ++element) {
            std::uint64_t word { };
            for (std::size_t bit { }; bit < width; ++bit) {
                word = (word << 1U) | (bits[element * width + bit] == '1' ? 1U : 0U);
            }
            if (width < 64U && (word >> (width - 1U)) != 0U) {
                word |= ~std::uint64_t { } << width; // sign extension
            }
            value->elements[element] = vhdl_integer_value(std::bit_cast<std::int64_t>(word));
        }
        return value;
    }

    /// An elaborated record actual (vhdl_elaborated_composite): each element
    /// in declaration order (5.3.3), as the record actuals of scalar
    /// elements hold it (an integer its value, an enumeration its position,
    /// 5.2.2.1): an INTEGER element its storage width of two's complement
    /// bits, a BIT or BOOLEAN element one bit, a STD_ULOGIC element one
    /// digit of "UX01ZWLH-" (16.7). None for a record with another element.
    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_elaborated_record(
        const vhdl::SubtypeIndication& subtype, const std::string_view bits)
    {
        const auto* record = vhdl_record_definition(subtype);
        const auto owner = record != nullptr
            ? unit_.find_declaration(record->declaration)
            : std::nullopt;
        if (record == nullptr || !owner || owner->vhdl == nullptr) {
            return std::nullopt;
        }
        constexpr std::string_view std_ulogic_digits { "UX01ZWLH-" };
        VhdlConstantValue result;
        result.kind = VhdlConstantValue::Kind::record;
        result.record_type = record->id;
        std::size_t offset { };
        for (const auto& element : record->record_elements) {
            const auto effective = CompiledDesignResolver { unit_ }
                                       .effective_vhdl_subtype(
                                           element.subtype, owner->vhdl->scope)
                                       .value_or(element.subtype);
            if (vhdl_record_definition(effective) != nullptr) {
                return std::nullopt;
            }
            if (vhdl_array_element_subtype(effective)
                || vhdl_native_logic_vector(effective)
                || std::ranges::any_of(effective.constraints,
                    [](const vhdl::RangeConstraint& constraint) {
                        return constraint.kind
                            == vhdl::RangeKind::array_index;
                    })) {
                // A one-dimensional array of BIT or STD_ULOGIC elements: one
                // digit per element, leftmost first, a value of the element
                // type, its bounds the element subtype's index range.
                auto element_value
                    = vhdl_elaborated_packed_element(effective, bits, offset);
                if (!element_value) {
                    return std::nullopt;
                }
                result.elements.push_back(std::move(*element_value));
                continue;
            }
            const auto domain = effective.domain;
            const std::size_t width = domain == vhdl::ValueDomain::integer
                ? effective.integer_storage_width
                : domain == vhdl::ValueDomain::bit2
                    || domain == vhdl::ValueDomain::boolean
                    || domain == vhdl::ValueDomain::logic9
                ? std::size_t { 1U }
                : std::size_t { 0U };
            if (width == 0U || width > 64U || offset + width > bits.size()) {
                return std::nullopt;
            }
            const auto digits = bits.substr(offset, width);
            offset += width;
            if (domain == vhdl::ValueDomain::logic9) {
                const auto position = std_ulogic_digits.find(digits.front());
                if (position == std::string_view::npos) {
                    return std::nullopt;
                }
                result.elements.push_back(
                    vhdl_integer_value(static_cast<std::int64_t>(position)));
                continue;
            }
            if (digits.find_first_not_of("01") != std::string_view::npos) {
                return std::nullopt;
            }
            std::uint64_t word { };
            for (const char digit : digits) {
                word = (word << 1U) | (digit == '1' ? 1U : 0U);
            }
            if (domain == vhdl::ValueDomain::integer && effective.signed_value
                && width < 64U && (word >> (width - 1U)) != 0U) {
                word |= ~std::uint64_t { } << width; // sign extension
            }
            result.elements.push_back(
                vhdl_integer_value(std::bit_cast<std::int64_t>(word)));
        }
        if (offset != bits.size()) {
            return std::nullopt;
        }
        return result;
    }

    /// A constrained one-dimensional array element of BIT or STD_ULOGIC
    /// elements of an elaborated record value (vhdl_elaborated_record): its
    /// digits at `offset` in `bits`, which advances past them.
    [[nodiscard]] std::optional<VhdlConstantValue>
    vhdl_elaborated_packed_element(const vhdl::SubtypeIndication& effective,
        const std::string_view bits, std::size_t& offset)
    {
        // The subtype's domain is its element's (BIT_VECTOR,
        // STD_ULOGIC_VECTOR and their subtypes); an array of composite
        // elements is no such array.
        if (const auto element = vhdl_array_element_subtype(effective);
            (element
                && (vhdl_array_element_subtype(*element)
                    || vhdl_record_definition(*element) != nullptr))
            || !vhdl_packed_domain(effective.domain)) {
            return std::nullopt;
        }
        const auto index_ranges = std::ranges::count_if(effective.constraints,
            [](const vhdl::RangeConstraint& constraint) {
                return constraint.kind == vhdl::RangeKind::array_index;
            });
        if (index_ranges != 1) {
            return std::nullopt;
        }
        const auto index = std::ranges::find_if(effective.constraints,
            [](const vhdl::RangeConstraint& constraint) {
                return constraint.kind == vhdl::RangeKind::array_index;
            });
        const auto bounds = vhdl_evaluated_array_range(*index);
        const auto width
            = bounds ? vhdl_array_range_width(*bounds) : std::nullopt;
        if (!width || *width == 0U || offset + *width > bits.size()) {
            return std::nullopt;
        }
        const auto digits = bits.substr(offset, *width);
        if (!std::ranges::all_of(digits, [&](const char digit) {
                return vhdl_bit_matches_domain(digit, effective.domain);
            })) {
            return std::nullopt;
        }
        offset += *width;
        return vhdl_packed_value(
            std::string { digits }, bounds->left, bounds->right);
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_declaration(const DeclarationId declaration)
    {
        for (auto frame = call_frames_.rbegin();
            frame != call_frames_.rend(); ++frame) {
            if (const auto value = frame->vhdl_values.find(declaration);
                value != frame->vhdl_values.end()) {
                return value->second.kind == VhdlConstantValue::Kind::invalid
                    ? std::nullopt
                    : std::optional { value->second };
            }
            // The integral evaluator binds a scalar formal or local by its
            // value alone; a nested typed evaluation reads it from there.
            if (const auto value = frame->values.find(declaration);
                value != frame->values.end()
                && vhdl_scalar_declaration(declaration)) {
                return value->second
                    ? std::optional { vhdl_integer_value(*value->second) }
                    : std::nullopt;
            }
        }
        ensure_actual(declaration);
        // A composite actual evaluated at elaboration (14.4.2.1): the
        // generic's value is that actual's (6.5.6.2), its stored bits; the
        // formal's default does not apply.
        if (elaborated_actuals_.contains(declaration)) {
            return vhdl_elaborated_composite(declaration);
        }
        // A record actual keeps its elements; its integral identity is
        // only a cache key (IEEE 1076-2008 6.5.6.2).
        if (const auto actual = actual_vhdl_record_values_.find(declaration);
            actual != actual_vhdl_record_values_.end()) {
            const auto type = unit_.find_type(actual->second.record_type);
            if (!type || type->vhdl == nullptr
                || type->vhdl->record_elements.size()
                    != actual->second.elements.size()) {
                return std::nullopt;
            }
            VhdlConstantValue value;
            value.kind = VhdlConstantValue::Kind::record;
            value.record_type = actual->second.record_type;
            for (const auto element : actual->second.elements) {
                value.elements.push_back(vhdl_integer_value(element));
            }
            return value;
        }
        // A BOOLEAN array actual keeps its elements (6.5.6.2); an integral
        // identity the instantiating region gave it (an elaborated constant
        // of a compiler-served BOOLEAN_VECTOR, held as a scalar layout) is
        // only a cache key, as for a record actual above.
        if (const auto actual
            = actual_vhdl_boolean_array_values_.find(declaration);
            actual != actual_vhdl_boolean_array_values_.end()) {
            const auto view = unit_.find_declaration(declaration);
            if (!view || view->vhdl == nullptr
                || view->vhdl->form
                    != vhdl::DeclarationForm::generic_constant) {
                return std::nullopt;
            }
            const auto declared_subtype
                = vhdl_declaration_subtype(*view->vhdl);
            const auto effective_subtype = declared_subtype
                ? CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                      *declared_subtype, view->vhdl->scope)
                : std::nullopt;
            const auto info = effective_subtype
                ? vhdl_boolean_array_subtype_info(*effective_subtype)
                : std::nullopt;
            if (!info
                || info->array_type != actual->second.array_type
                || info->element_type != actual->second.element_type) {
                return std::nullopt;
            }
            VhdlConstantValue value;
            value.kind = VhdlConstantValue::Kind::array;
            value.array_type = actual->second.array_type;
            value.array_element_type = actual->second.element_type;
            value.boolean_array_element = true;
            value.array_left = actual->second.left_bound;
            value.array_right = actual->second.right_bound;
            value.array_descending = actual->second.descending;
            value.array_null = actual->second.null_range;
            value.array_element_subtype
                = std::make_shared<const vhdl::SubtypeIndication>(
                    info->element_subtype);
            value.elements.resize(actual->second.elements.size());
            if (!vhdl_boolean_array_width(value)) {
                return std::nullopt;
            }
            for (std::size_t index { };
                index < actual->second.elements.size(); ++index) {
                const auto element = actual->second.elements[index];
                if (element > 1U) {
                    return std::nullopt;
                }
                value.elements[index]
                    = vhdl_integer_value(element);
            }
            return vhdl_coerce_value(
                std::move(value), *effective_subtype);
        }
        if (const auto actual = actuals_.find(declaration);
            actual != actuals_.end() && actual->second) {
            return vhdl_integer_value(*actual->second);
        }
        if (const auto actual = actual_vhdl_packed_values_.find(declaration);
            actual != actual_vhdl_packed_values_.end()) {
            const auto view = unit_.find_declaration(declaration);
            if (!view || view->vhdl == nullptr
                || view->vhdl->form
                    != vhdl::DeclarationForm::generic_constant) {
                return std::nullopt;
            }
            const auto declared_subtype
                = vhdl_declaration_subtype(*view->vhdl);
            const auto effective_subtype = declared_subtype
                ? CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                      *declared_subtype, view->vhdl->scope)
                : std::nullopt;
            if (!effective_subtype) {
                return std::nullopt;
            }
            auto packed = vhdl_packed_value(
                actual->second.bits,
                actual->second.left_bound,
                actual->second.right_bound);
            auto coerced = vhdl_coerce_callable_return(
                std::move(packed), *effective_subtype);
            return coerced
                && coerced->kind == VhdlConstantValue::Kind::packed
                ? coerced
                : std::nullopt;
        }
        if (const auto actual = actual_declarations_.find(declaration);
            actual != actual_declarations_.end()) {
            return evaluate_vhdl_declaration(actual->second);
        }
        if (!active_vhdl_declarations_.insert(declaration).second) {
            return std::nullopt;
        }
        const auto view = unit_.find_declaration(declaration);
        std::optional<VhdlConstantValue> result;
        if (view && view->vhdl != nullptr
            && (view->vhdl->form == vhdl::DeclarationForm::constant
                || view->vhdl->form
                    == vhdl::DeclarationForm::generic_constant)) {
            if (const auto value_expression
                = vhdl_value_expression(declaration, *view->vhdl)) {
                const auto initializer = *value_expression;
                // A character literal initializing a CHARACTER constant is its
                // STD.STANDARD position even when it looks like a BIT ('0').
                const auto character_code
                    = vhdl_character_initializer(initializer);
                if (character_code) {
                    result = vhdl_integer_value(*character_code);
                } else {
                    const bool memo_eligible
                        = vhdl_initializer_memo_eligible();
                    if (memo_eligible) {
                        VhdlConstantValue cached;
                        std::uint64_t work_delta { };
                        bool cached_hierarchy_free { };
                        if (initializer_memo_context_->find(unit_.design(),
                                unit_.unit(), declaration, initializer,
                                unit_.specialization(), unit_.selected_generates(),
                                cached, work_delta, cached_hierarchy_free)) {
                            if (consume_constant_work_unit(work_delta)) {
                                initializer_memo_context_->record_hit(work_delta);
                                active_vhdl_declarations_.erase(declaration);
                                if (!cached_hierarchy_free) {
                                    ++hierarchy_reads_;
                                }
                                return cached;
                            }
                            // Re-run the evaluator when the saved work would
                            // cross this evaluator's budget. It must consume the
                            // same partial work and fail at the original point.
                        }
                        initializer_memo_context_->record_miss();
                    }
                    const auto work_before = constant_work_units_;
                    const auto hierarchy_reads_before = hierarchy_reads_;
                    if (profile_vhdl_initializers_) {
                        const auto begin = diagnostic::thread_cpu_now();
                        result = evaluate_vhdl_value(initializer);
                        const auto elapsed = diagnostic::thread_cpu_elapsed(
                            begin, diagnostic::thread_cpu_now());
                        auto& profile = vhdl_initializer_profiles_[declaration];
                        profile.expression = initializer;
                        ++profile.calls;
                        profile.successes += result ? 1U : 0U;
                        profile.work_units += constant_work_units_ - work_before;
                        if (elapsed) {
                            profile.cpu_ns += static_cast<std::uint64_t>(
                                elapsed->count());
                        } else {
                            profile.cpu_unavailable = true;
                        }
                        profile.min_frame_depth = std::min(
                            profile.min_frame_depth, call_frames_.size());
                        profile.max_frame_depth = std::max(
                            profile.max_frame_depth, call_frames_.size());
                        profile.min_active_declarations = std::min(
                            profile.min_active_declarations,
                            active_vhdl_declarations_.size());
                        profile.max_active_declarations = std::max(
                            profile.max_active_declarations,
                            active_vhdl_declarations_.size());
                        profile.binding_present |= binding_ != nullptr;
                    } else {
                        result = evaluate_vhdl_value(initializer);
                    }
                    // A string literal initializing a vector of BIT or of
                    // STD_ULOGIC may use all nine characters, and one given
                    // no index constraint takes its range from the index
                    // subtype NATURAL: 0 to its length - 1 (IEEE 1076-2019
                    // 9.3.2, 5.3.2.2, 16.7).
                    if (view->vhdl->subtype) {
                        if (auto typed = vhdl_string_literal_initializer(
                                *view->vhdl, initializer, result)) {
                            result = std::move(typed);
                        }
                    }
                    // An OTHERS aggregate takes its shape from the constant's
                    // subtype (IEEE 1076-2008 9.3.3.3).
                    if (!result && view->vhdl->subtype) {
                        const auto source = unit_.find_expression(initializer);
                        if (source && source->vhdl != nullptr
                            && source->vhdl->kind
                                == vhdl::ExpressionKind::aggregate) {
                            if (const auto effective
                                = CompiledDesignResolver { unit_ }
                                      .effective_vhdl_subtype(
                                          *view->vhdl->subtype,
                                          view->vhdl->scope)) {
                                result = evaluate_vhdl_aggregate(
                                    initializer, *effective);
                            }
                        }
                    }
                    // A packed initial value takes the index range of the
                    // constant's constrained subtype (IEEE 1076-2008 6.4.2.2,
                    // implicit subtype conversion), e.g. a string literal
                    // initializing a BIT_VECTOR(0 to 3).
                    // Resolve the declared subtype before testing for array
                    // bounds: a named constrained subtype stores its range on
                    // the subtype declaration, not inline on this constant.
                    if (result && result->kind == VhdlConstantValue::Kind::packed
                        && view->vhdl->subtype) {
                        if (const auto effective = CompiledDesignResolver { unit_ }
                                .effective_vhdl_subtype(
                                    *view->vhdl->subtype, view->vhdl->scope);
                            effective && !effective->constraints.empty()) {
                            if (auto coerced = vhdl_coerce_callable_return(
                                    *result, *effective);
                                coerced
                                && coerced->kind == VhdlConstantValue::Kind::packed) {
                                result = std::move(coerced);
                            }
                        }
                    }
                    const auto work_delta = constant_work_units_ - work_before;
                    if (memo_eligible && result
                        && vhdl_initializer_value_complete(*result)
                        && work_delta >= 4096U) {
                        initializer_memo_context_->insert(unit_.design(),
                            unit_.unit(), declaration, initializer,
                            unit_.specialization(), unit_.selected_generates(),
                            *result, work_delta,
                            hierarchy_reads_ == hierarchy_reads_before);
                    }
                }
            } else if (view->vhdl->deferred && view->vhdl->completion) {
                result = evaluate_vhdl_declaration(*view->vhdl->completion);
            }
        }
        active_vhdl_declarations_.erase(declaration);
        return result;
    }

    /// The operation a VHDL operator node applies as this evaluator's folds
    /// compute it (gate BD2 E7.1; never the operator's spelling).
    struct VhdlFoldedOperation {
        vhdl::PredefinedOperation operation { vhdl::PredefinedOperation::none };
        /// The operation is that of a native declaration of a compiler-served
        /// IEEE package (vhdl_native_of) typing chose, not a predefined one.
        bool native { };
    };

    /// Typing's stored decision for a VHDL unary or binary operator node
    /// (IEEE 1076-2019 12.5; vhdl::applied_operator): a predefined
    /// operation (9.2) is folded as itself; an explicitly declared function
    /// of a compiler-served IEEE package, whose operations the native folds
    /// implement, as the predefined operation its stored operator symbol
    /// denotes (the symbol only selects within that native family). none
    /// for a user function (a call: evaluate_vhdl_overloaded_operator),
    /// for a node typing left undecided (never folded by its symbol) and
    /// for a node that is no operator.
    [[nodiscard]] VhdlFoldedOperation vhdl_folded_operation(
        const vhdl::Expression& expression) const
    {
        if (expression.kind != vhdl::ExpressionKind::unary
            && expression.kind != vhdl::ExpressionKind::binary) {
            return { };
        }
        const auto applied = vhdl::applied_operator(expression);
        if (applied.application == vhdl::OperatorApplication::predefined) {
            return { applied.operation, false };
        }
        if (applied.application != vhdl::OperatorApplication::declared) {
            return { };
        }
        const auto callee
            = unit_.find_declaration(*expression.resolved_declaration);
        if (!callee || callee->vhdl == nullptr
            || vhdl_native_of(*callee->vhdl) == nullptr) {
            return { };
        }
        return { vhdl::predefined_operation_of(expression.operator_symbol,
                     expression.operands.size()),
            true };
    }

    /// A folded operation of two scalars held as integers
    /// (evaluate_vhdl_integer_binary). A native logical operator
    /// (IEEE.STD_LOGIC_1164's) has nine-valued operands, whose positions
    /// are no BOOLEAN or BIT values: it is not folded here.
    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_integer_binary(
        const VhdlFoldedOperation folded, const std::int64_t left,
        const std::int64_t right)
    {
        if (folded.native && vhdl_logical_operation(folded.operation)) {
            return std::nullopt;
        }
        if (folded.operation == vhdl::PredefinedOperation::power) {
            if (right < 0 || right > 63) {
                return std::nullopt;
            }
            std::int64_t result { 1 };
            for (std::int64_t index { }; index < right; ++index) {
                if (!consume_constant_work_unit()) {
                    return std::nullopt;
                }
                const auto product = checked_multiply(result, left);
                if (!product) {
                    return std::nullopt;
                }
                result = *product;
            }
            return vhdl_integer_value(result);
        }
        const auto result
            = evaluate_vhdl_integer_binary(folded.operation, left, right);
        return result ? std::optional { vhdl_integer_value(*result) }
                      : std::nullopt;
    }

    /// A folded unary operation of a scalar held as an integer
    /// (evaluate_vhdl_unary; a native logical operator is not folded, as
    /// in vhdl_integer_binary).
    [[nodiscard]] static std::optional<std::int64_t> vhdl_integer_unary(
        const VhdlFoldedOperation folded, const std::int64_t operand)
    {
        if (folded.native && vhdl_logical_operation(folded.operation)) {
            return std::nullopt;
        }
        return evaluate_vhdl_unary(folded.operation, operand);
    }

    /// Whether typing gave a VHDL operand an array type (IEEE 1076-2008
    /// 9.3, 12.5); a type left unstored is no array here.
    /// The predefined relations of a scalar type (IEEE 1076-2008 9.2.3).
    [[nodiscard]] static bool vhdl_real_relation(
        const vhdl::PredefinedOperation operation) noexcept
    {
        using P = vhdl::PredefinedOperation;
        return operation == P::eq || operation == P::ne || operation == P::lt
            || operation == P::le || operation == P::gt || operation == P::ge;
    }

    /// Whether typing gave an operand a floating-point type (5.2.5).
    [[nodiscard]] bool vhdl_real_operand(const ExpressionId operand) const
    {
        const auto record = unit_.find_expression(operand);
        return record && record->vhdl != nullptr
            && vhdl_real_typed(unit_.design(), record->vhdl->type);
    }

    /// Whether the characters of a VHDL string literal are bits this fold
    /// holds as an integer (IEEE 1076-2008 9.3.2, 15.7, 15.8): the literal
    /// is a value of the one-dimensional array type typing gave it, and its
    /// elements are the enumeration literals its characters denote. They
    /// are bits only when that element type is, by its stored identity,
    /// STD.STANDARD's BIT (16.3) or IEEE.STD_LOGIC_1164's STD_ULOGIC (16.7),
    /// or a subtype of either, whose '0' and '1' are the bits the fold
    /// reads. A literal of STRING, of another array of CHARACTER or of an
    /// array of any other enumeration type has elements whose values are
    /// positions of their own literals ('1' of CHARACTER is position 49,
    /// '1' of `type rbit is ('1', '0')` is position 0), never a bit value:
    /// it has no integral value here. A literal typing left untyped keeps
    /// the bit interpretation.
    [[nodiscard]] bool vhdl_string_literal_holds_bits(
        const vhdl::Expression& literal) const
    {
        if (literal.type.kind == vhdl::TypeIdentity::Kind::none) {
            return true;
        }
        using Intrinsic = support::VhdlIntrinsicEnumeration;
        const auto element = vhdl_logic_array_element(literal);
        return element && (element->element == Intrinsic::bit
                              || element->element == Intrinsic::std_ulogic);
    }

    /// The array type and element intrinsic of an expression typing gave a
    /// one-dimensional array type whose element type is, by its stored
    /// identity, BIT (16.3) or STD_ULOGIC (16.7), or a subtype of either;
    /// STD.STANDARD's BIT_VECTOR has no TypeId (an invalid array_type).
    struct VhdlLogicArrayElement {
        TypeId array_type;
        support::VhdlIntrinsicEnumeration element;
    };
    [[nodiscard]] std::optional<VhdlLogicArrayElement>
    vhdl_logic_array_element(const vhdl::Expression& expression) const
    {
        using Intrinsic = support::VhdlIntrinsicEnumeration;
        const auto& type = expression.type;
        if (type.kind == vhdl::TypeIdentity::Kind::standard) {
            return type.standard == support::StandardDeclaration::bit_vector
                ? std::optional { VhdlLogicArrayElement {
                      TypeId { }, Intrinsic::bit } }
                : std::nullopt;
        }
        if (type.kind != vhdl::TypeIdentity::Kind::declared
            || !type.declared.valid()) {
            return std::nullopt;
        }
        // The expression's type may be a subtype of the array type (5.3.2).
        const auto* definition = vhdl_base_type_definition(unit_, type.declared);
        if (definition == nullptr || definition->form != vhdl::TypeForm::array
            || !definition->element_subtype
            || definition->array_dimensions.size() != 1U) {
            return std::nullopt;
        }
        const auto declaration = unit_.find_declaration(definition->declaration);
        const auto scope = declaration && declaration->vhdl != nullptr
            ? declaration->vhdl->scope
            : expression.scope;
        const auto element
            = vhdl_subtype_intrinsic(*definition->element_subtype, scope);
        if (element != Intrinsic::bit && element != Intrinsic::std_ulogic) {
            return std::nullopt;
        }
        return VhdlLogicArrayElement { definition->id, *element };
    }

    /// Whether every character is a STD_ULOGIC enumeration literal's
    /// (16.7: 'U', 'X', '0', '1', 'Z', 'W', 'L', 'H', '-'), the form a
    /// packed value of STD_ULOGIC elements holds them in.
    [[nodiscard]] static bool vhdl_std_ulogic_characters(
        const std::string_view bits)
    {
        constexpr std::string_view characters { "UX01ZWLH-" };
        return !bits.empty()
            && std::ranges::all_of(bits, [&](const char bit) {
                   return characters.find(bit) != std::string_view::npos;
               });
    }

    /// Whether a choice of a matching case statement matches its selector
    /// (IEEE 1076-2019 10.9, 9.2.3): the predefined "?=" of the two
    /// arrays of BIT or STD_ULOGIC elements is '1', so every element pair
    /// is a '-' choice element or two equal values of '0'/'L' or '1'/'H'.
    /// None when the lengths differ or the selector contains '-' (an error
    /// 10.9 reports at run time).
    [[nodiscard]] static std::optional<bool> vhdl_matching_choice(
        const std::string_view selector, const std::string_view choice)
    {
        if (selector.size() != choice.size()
            || selector.find('-') != std::string_view::npos) {
            return std::nullopt;
        }
        const auto strength = [](const char bit) -> char {
            return bit == 'H' ? '1' : bit == 'L' ? '0' : bit;
        };
        for (std::size_t index { }; index < selector.size(); ++index) {
            if (choice[index] == '-') {
                continue;
            }
            const auto left = strength(selector[index]);
            const auto right = strength(choice[index]);
            if ((left != '0' && left != '1') || left != right) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool vhdl_array_typed(const ExpressionId operand) const
    {
        const auto record = unit_.find_expression(operand);
        if (!record || record->vhdl == nullptr) {
            return false;
        }
        const auto& type = record->vhdl->type;
        using Standard = support::StandardDeclaration;
        if (type.kind == vhdl::TypeIdentity::Kind::standard) {
            switch (type.standard) {
            case Standard::string:
            case Standard::bit_vector:
            case Standard::boolean_vector:
            case Standard::integer_vector:
            case Standard::real_vector:
            case Standard::time_vector:
                return true;
            default:
                return false;
            }
        }
        if (type.kind != vhdl::TypeIdentity::Kind::declared
            || !type.declared.valid()) {
            return false;
        }
        const auto definition = unit_.find_type(type.declared);
        return definition && definition->vhdl != nullptr
            && definition->vhdl->form == vhdl::TypeForm::array;
    }

    [[nodiscard]] std::optional<VhdlConstantValue> evaluate_vhdl_binary(
        const ExpressionId expression_id,
        const vhdl::Expression& expression)
    {
        using P = vhdl::PredefinedOperation;
        const auto folded = vhdl_folded_operation(expression);
        const auto operation = folded.operation;
        if (operation == P::none) {
            return std::nullopt;
        }
        const auto left = evaluate_vhdl_value(expression.operands[0]);
        const auto right = evaluate_vhdl_value(expression.operands[1]);
        if (!left || !right) {
            return std::nullopt;
        }
        if (left->kind == VhdlConstantValue::Kind::integer
            && right->kind == VhdlConstantValue::Kind::integer) {
            return vhdl_integer_binary(
                folded, left->integer, right->integer);
        }
        if (operation == P::concatenate) {
            return evaluate_vhdl_concatenation(expression);
        }
        if (left->kind != VhdlConstantValue::Kind::packed) {
            return std::nullopt;
        }
        if (operation == P::shift_sll || operation == P::shift_srl) {
            const auto count = vhdl_integer(*right);
            if (!count || *count < 0) {
                return std::nullopt;
            }
            const auto width = left->packed.bits.size();
            if (!consume_constant_work_unit(width)) {
                return std::nullopt;
            }
            auto bits = left->packed.bits;
            const auto shift = static_cast<std::uint64_t>(*count);
            if (shift >= width) {
                std::ranges::fill(bits, '0');
            } else if (operation == P::shift_sll) {
                bits.replace(0U, width - static_cast<std::size_t>(shift),
                    bits.substr(static_cast<std::size_t>(shift)));
                std::ranges::fill(
                    bits.end() - static_cast<std::ptrdiff_t>(shift),
                    bits.end(), '0');
            } else {
                bits.replace(static_cast<std::size_t>(shift),
                    width - static_cast<std::size_t>(shift),
                    bits.substr(0U,
                        width - static_cast<std::size_t>(shift)));
                std::ranges::fill(bits.begin(),
                    bits.begin() + static_cast<std::ptrdiff_t>(shift), '0');
            }
            return vhdl_packed_value(std::move(bits),
                left->packed.left_bound, left->packed.right_bound);
        }
        if (right->kind != VhdlConstantValue::Kind::packed) {
            return std::nullopt;
        }
        if (operation == P::eq || operation == P::ne) {
            // The predefined equality of two arrays (9.2.3) compares
            // elements: of STD_ULOGIC, its nine literals, each held as its
            // own character, so equal characters are equal values.
            if (!vhdl_std_ulogic_characters(left->packed.bits)
                || !vhdl_std_ulogic_characters(right->packed.bits)) {
                return std::nullopt;
            }
            const bool equal
                = left->packed.bits == right->packed.bits;
            return vhdl_integer_value(operation == P::ne ? !equal : equal);
        }
        // The predefined ordering of two arrays of '0' and '1' elements
        // (BIT, or STD_ULOGIC where '0' < '1' too, 16.7) is lexicographic
        // from the leftmost element, a proper prefix being the lesser (IEEE
        // 1076-2008 9.2.3): the order of the element strings. A relation
        // typing resolved to a function (NUMERIC_STD's, 16.8.5.2) is not
        // this one.
        if (!expression.resolved_declaration
            && (operation == P::lt || operation == P::le
                || operation == P::gt || operation == P::ge)) {
            if (!vhdl_known_bits(left->packed.bits)
                || !vhdl_known_bits(right->packed.bits)) {
                return std::nullopt;
            }
            const auto order = left->packed.bits.compare(right->packed.bits);
            return vhdl_integer_value(operation == P::lt ? order < 0
                    : operation == P::le                ? order <= 0
                    : operation == P::gt                ? order > 0
                                                        : order >= 0);
        }
        const bool packed_bitwise_operation = operation == P::logical_and
            || operation == P::logical_or || operation == P::logical_nand
            || operation == P::logical_nor || operation == P::logical_xor
            || operation == P::logical_xnor;
        if (packed_bitwise_operation) {
            auto target = VhdlPackedBitwiseTarget::none;
            // The target depends on immutable HIR, so reuse it across call frames.
            // Operand values remain frame-specific and are evaluated above.
            if (const auto cached
                = vhdl_packed_bitwise_targets_.find(expression_id);
                cached != vhdl_packed_bitwise_targets_.end()) {
                target = cached->second;
            } else {
                target = vhdl_packed_bitwise_target(expression);
                vhdl_packed_bitwise_targets_.emplace(
                    expression_id, target);
            }
            if (target != VhdlPackedBitwiseTarget::none
                && left->packed.bits.size()
                    == right->packed.bits.size()
                && vhdl_known_bits(left->packed.bits)
                && vhdl_known_bits(right->packed.bits)) {
                if (!consume_constant_work_unit(
                        left->packed.bits.size())) {
                    return std::nullopt;
                }
                auto bits = left->packed.bits;
                for (std::size_t index { };
                     index < bits.size(); ++index) {
                    const bool left_bit = bits[index] == '1';
                    const bool right_bit
                        = right->packed.bits[index] == '1';
                    const bool result = operation == P::logical_and
                            || operation == P::logical_nand
                        ? left_bit && right_bit
                        : operation == P::logical_or
                            || operation == P::logical_nor
                        ? left_bit || right_bit
                        : left_bit != right_bit;
                    const bool inverted = operation == P::logical_nand
                        || operation == P::logical_nor
                        || operation == P::logical_xnor;
                    bits[index] = result != inverted ? '1' : '0';
                }
                if (left->packed.bits.empty()
                    || left->packed.bits.size()
                        > static_cast<std::size_t>(
                            std::numeric_limits<std::int64_t>::max())) {
                    return std::nullopt;
                }
                const auto width = static_cast<std::int64_t>(
                    left->packed.bits.size());
                return target
                        == VhdlPackedBitwiseTarget::ieee_std_logic_1164
                    ? vhdl_packed_value(std::move(bits), 1, width)
                    : vhdl_packed_value(std::move(bits), width - 1, 0);
            }
            // A declared operator typing chose (12.5) that the native fold
            // above did not take is no predefined operation: a user
            // operator is folded before this one, so nothing is left.
            if (expression.resolved_declaration) {
                return std::nullopt;
            }
        }
        if (!vhdl_known_bits(left->packed.bits)
            || !vhdl_known_bits(right->packed.bits)) {
            return std::nullopt;
        }
        if (left->packed.bits.size() != right->packed.bits.size()
            || left->packed.left_bound != right->packed.left_bound
            || left->packed.right_bound != right->packed.right_bound
            || (operation != P::logical_xor && operation != P::logical_and
                && operation != P::logical_or)) {
            return std::nullopt;
        }
        if (!consume_constant_work_unit(left->packed.bits.size())) {
            return std::nullopt;
        }
        auto bits = left->packed.bits;
        for (std::size_t index { }; index < bits.size(); ++index) {
            const auto a = left->packed.bits[index] == '1';
            const auto b = right->packed.bits[index] == '1';
            bits[index] = operation == P::logical_xor
                ? (a != b ? '1' : '0')
                : operation == P::logical_and
                ? (a && b ? '1' : '0')
                : (a || b ? '1' : '0');
        }
        return vhdl_packed_value(std::move(bits),
            left->packed.left_bound, left->packed.right_bound);
    }

    /// A positional aggregate of an array of BIT or STD_ULOGIC elements
    /// that typing typed (9.3.3.3) as its packed value: each element a
    /// value of the element type, held as its character. With no index
    /// constraint from a context, its leftmost bound is the index
    /// subtype's left and its direction the index subtype's (9.3.3.3); a
    /// named or OTHERS association is left to the evaluation that knows
    /// the aggregate's subtype (evaluate_vhdl_aggregate).
    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_logic_aggregate(const vhdl::Expression& aggregate)
    {
        const auto element = vhdl_logic_array_element(aggregate);
        if (!element || aggregate.associations.empty()
            || aggregate.associations.size()
                > maximum_systemverilog_constant_work_units
            || !consume_constant_work_unit(aggregate.associations.size())) {
            return std::nullopt;
        }
        std::string bits;
        bits.reserve(aggregate.associations.size());
        for (const auto& association : aggregate.associations) {
            if (!association.positional()) {
                return std::nullopt;
            }
            // A character literal element is a literal of the element type
            // the aggregate's type gives it (9.3.3.3, 9.3.2), whether or
            // not typing typed the element itself: its character.
            const auto source = unit_.find_expression(association.value);
            if (source && source->vhdl != nullptr
                && source->vhdl->kind == vhdl::ExpressionKind::logic_literal) {
                // Character literals are case sensitive (15.6): the
                // token exactly as written, three characters.
                const std::string_view token { source->vhdl->text };
                if (token.size() != 3U || token.front() != '\''
                    || token.back() != '\'') {
                    return std::nullopt;
                }
                bits.push_back(token[1U]);
                continue;
            }
            const auto value = evaluate_vhdl_value(association.value);
            if (!value || value->kind != VhdlConstantValue::Kind::packed
                || value->packed.bits.size() != 1U) {
                return std::nullopt;
            }
            bits.push_back(value->packed.bits.front());
        }
        if (!(element->element == support::VhdlIntrinsicEnumeration::std_ulogic
                    ? vhdl_std_ulogic_characters(bits)
                    : vhdl_known_bits(bits))) {
            return std::nullopt;
        }
        const auto range
            = vhdl_index_subtype_leading_range(element->array_type, bits.size());
        if (!range) {
            return std::nullopt;
        }
        return vhdl_packed_value(std::move(bits), range->left, range->right);
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_concatenation(const vhdl::Expression& expression,
        const vhdl::SubtypeIndication* expected_subtype = nullptr)
    {
        if (expression.operands.empty()) {
            return std::nullopt;
        }
        std::vector<VhdlConstantValue> operands;
        operands.reserve(expression.operands.size());
        for (std::size_t index { }; index < expression.operands.size(); ++index) {
            const auto operand_id = expression.operands[index];
            auto operand = evaluate_vhdl_value(operand_id);
            if (!operand) {
                return std::nullopt;
            }
            operands.push_back(std::move(*operand));
        }
        if (operands.front().kind == VhdlConstantValue::Kind::array) {
            const auto& first = operands.front();
            if (!first.boolean_array_element
                || !first.array_type.valid()
                || first.array_element_subtype == nullptr
                || !vhdl_boolean_array_width(first)) {
                return std::nullopt;
            }
            for (const auto& operand : operands) {
                if (operand.kind != VhdlConstantValue::Kind::array
                    || !operand.boolean_array_element
                    || operand.array_type != first.array_type
                    || operand.array_element_type
                        != first.array_element_type
                    || operand.array_element_subtype == nullptr
                    || !vhdl_boolean_array_width(operand)) {
                    return std::nullopt;
                }
                if (std::ranges::any_of(operand.elements,
                        [](const VhdlConstantValue& element) {
                            return element.kind
                                    != VhdlConstantValue::Kind::integer
                                || (element.integer != 0
                                    && element.integer != 1);
                        })) {
                    return std::nullopt;
                }
            }
            if (expected_subtype) {
                const auto expected_info
                    = vhdl_boolean_array_subtype_info(*expected_subtype);
                if (expected_info
                    && expected_info->array_type == first.array_type
                    && expected_info->element_type
                        == first.array_element_type
                    && !vhdl_boolean_array_is_unconstrained(
                        *expected_subtype)) {
                    std::size_t total_width { };
                    for (const auto& operand : operands) {
                        const auto width
                            = vhdl_boolean_array_width(operand);
                        if (!width
                            || *width
                                > maximum_systemverilog_constant_work_units
                                    - total_width) {
                            return std::nullopt;
                        }
                        total_width += *width;
                    }
                    if (total_width != 0U
                        && total_width
                            <= maximum_systemverilog_constant_work_units
                        && total_width
                            <= maximum_systemverilog_constant_work_units
                                / sizeof(VhdlConstantValue)) {
                        auto expected = vhdl_array_value(*expected_subtype);
                        const auto expected_width = expected
                            ? vhdl_boolean_array_width(*expected)
                            : std::nullopt;
                        if (expected && expected_width
                            && *expected_width == total_width) {
                            if (!consume_constant_work_unit(
                                    static_cast<std::uint64_t>(total_width)
                                    * sizeof(VhdlConstantValue))) {
                                return std::nullopt;
                            }
                            std::vector<VhdlConstantValue> elements;
                            elements.reserve(total_width);
                            for (const auto& operand : operands) {
                                elements.insert(elements.end(),
                                    operand.elements.begin(),
                                    operand.elements.end());
                            }
                            expected->elements = std::move(elements);
                            return expected;
                        }
                    }
                }
            }
            auto result = first;
            for (std::size_t index = 1U;
                 index < operands.size(); ++index) {
                const auto& right_operand = operands[index];
                const auto left_width = vhdl_boolean_array_width(result);
                const auto right_width
                    = vhdl_boolean_array_width(right_operand);
                if (!left_width || !right_width
                    || *right_width
                        > maximum_systemverilog_constant_work_units
                            - *left_width) {
                    return std::nullopt;
                }
                const auto width = *left_width + *right_width;
                if (width == 0U) {
                    // IEEE 1076-1993 7.2.4: when both operands are null,
                    // the result is the right operand.
                    result = right_operand;
                    continue;
                }
                if (width > maximum_systemverilog_constant_work_units
                    || width
                        > maximum_systemverilog_constant_work_units
                            / sizeof(VhdlConstantValue)
                    || !consume_constant_work_unit(
                        static_cast<std::uint64_t>(width)
                        * sizeof(VhdlConstantValue))) {
                    return std::nullopt;
                }
                const auto range = vhdl_index_subtype_leading_range(
                    result.array_type, width);
                if (!range) {
                    return std::nullopt;
                }
                result.elements.reserve(width);
                result.elements.insert(result.elements.end(),
                    right_operand.elements.begin(),
                    right_operand.elements.end());
                result.array_left = range->left;
                result.array_right = range->right;
                result.array_descending = range->descending;
                result.array_null = false;
            }
            return result;
        }
        std::string bits;
        for (const auto& operand : operands) {
            if (operand.kind != VhdlConstantValue::Kind::packed
                || operand.packed.bits.size()
                    > maximum_systemverilog_constant_work_units
                        - bits.size()) {
                return std::nullopt;
            }
            bits += operand.packed.bits;
        }
        if (bits.empty()) {
            return std::nullopt;
        }
        const auto left = static_cast<std::int64_t>(bits.size() - 1U);
        return vhdl_packed_value(std::move(bits), left, 0);
    }

    [[nodiscard]] std::optional<VhdlConstantValue> evaluate_vhdl_slice(
        const vhdl::Expression& expression)
    {
        if (expression.operands.size() != 3U) {
            return std::nullopt;
        }
        const auto base = evaluate_vhdl_value(expression.operands.front());
        if (!base) {
            return std::nullopt;
        }
        if (base->kind != VhdlConstantValue::Kind::packed) {
            return std::nullopt;
        }
        const auto left = vhdl_integer_expression(expression.operands[1U]);
        if (!left) {
            return std::nullopt;
        }
        const auto right = vhdl_integer_expression(expression.operands[2U]);
        if (!right) {
            return std::nullopt;
        }
        const auto width = vhdl_range_width(*left, *right);
        if (!width) {
            return std::nullopt;
        }
        if (!consume_constant_work_unit(*width)) {
            return std::nullopt;
        }
        const auto descending = *left >= *right;
        const auto step = descending ? -1 : 1;
        std::string bits;
        bits.reserve(*width);
        auto index = *left;
        for (std::size_t count { }; count < *width; ++count) {
            const auto offset = vhdl_bit_offset(base->packed, index);
            if (!offset) {
                return std::nullopt;
            }
            bits.push_back(base->packed.bits[*offset]);
            if (count + 1U < *width) {
                const auto next = checked_add(index, step);
                if (!next) {
                    return std::nullopt;
                }
                index = *next;
            }
        }
        return vhdl_packed_value(std::move(bits), *left, *right);
    }

    [[nodiscard]] std::optional<VhdlConstantValue> evaluate_vhdl_value(
        const ExpressionId expression)
    {
        if (!expression.valid()
            || !active_vhdl_value_expressions_.insert(expression).second) {
            return std::nullopt;
        }
        const auto result = evaluate_vhdl_value_record(expression);
        active_vhdl_value_expressions_.erase(expression);
        return result;
    }

    /// Whether compile-time typing interpreted a unary or binary operator
    /// expression as a call of a user function (12.5, 9.2.1: the declaration
    /// Expression::resolved_declaration stores): one that is no native
    /// declaration of a compiler-served package, whose operations the folds
    /// of the predefined and native operators implement.
    [[nodiscard]] bool vhdl_user_operator_call(
        const vhdl::Expression& expression) const
    {
        if ((expression.kind != vhdl::ExpressionKind::unary
                && expression.kind != vhdl::ExpressionKind::binary)
            || !expression.resolved_declaration) {
            return false;
        }
        const auto callee
            = unit_.find_declaration(*expression.resolved_declaration);
        return callee && callee->vhdl != nullptr
            && vhdl_native_of(*callee->vhdl) == nullptr;
    }

    /// The value of a user operator call (vhdl_user_operator_call): the
    /// function typing chose, run with the operand values. Nothing when an
    /// operand is associated by name, or when the callee is no pure, defined
    /// function of this specialization's environment: the actual of a formal
    /// generic subprogram and an operator of a package instance run in their
    /// own environments (6.5.6.2, 4.9, 12.1) and are evaluated later.
    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_overloaded_operator(const vhdl::Expression& expression)
    {
        const auto arity = expression.kind == vhdl::ExpressionKind::unary
            ? std::size_t { 1U }
            : expression.kind == vhdl::ExpressionKind::binary
            ? std::size_t { 2U }
            : std::size_t { };
        if (!expression.resolved_declaration || arity == 0U
            || expression.operands.size() != arity
            || std::ranges::any_of(expression.argument_names,
                [](const std::string& name) { return !name.empty(); })) {
            return std::nullopt;
        }
        // The callee is the stored decision, the same in every call frame
        // and binding of this specialization.
        std::optional<detail::VhdlOperatorSelection> known;
        auto& memo = unit_.vhdl_operator_selections();
        if (expression.id.valid()) {
            detail::SharedCacheLock lock { memo.mutex };
            if (const auto found = memo.selections.find(expression.id.value());
                found != memo.selections.end()) {
                known = found->second;
            }
        }
        if (!known) {
            known.emplace();
            const auto chosen = CompiledDesignResolver { unit_ }
                                    .resolve_vhdl_callable(
                                        *expression.resolved_declaration)
                                    .unique();
            const auto key = chosen ? unit_.find_declaration(chosen->key)
                                    : std::nullopt;
            const auto body = chosen ? unit_.find_declaration(chosen->body)
                                     : std::nullopt;
            const bool formal_subprogram = key && key->vhdl != nullptr
                && (key->vhdl->form == vhdl::DeclarationForm::generic_function
                    || key->vhdl->form
                        == vhdl::DeclarationForm::generic_procedure);
            if (chosen && !chosen->package_instance && !formal_subprogram
                && body && body->vhdl != nullptr && body->vhdl->callable
                && body->vhdl->callable->function
                && body->vhdl->callable->pure
                && body->vhdl->callable->defined) {
                known->body = chosen->body;
            }
            if (expression.id.valid()) {
                detail::SharedCacheLock lock { memo.mutex };
                memo.selections.insert_or_assign(expression.id.value(), *known);
            }
        }
        return known->body ? evaluate_vhdl_callable(expression, *known->body)
                           : std::nullopt;
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_value_record(const ExpressionId expression_id)
    {
        if (!consume_constant_work_unit()) {
            return std::nullopt;
        }
        const auto expression = unit_.find_expression(expression_id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->vhdl;
        using Kind = vhdl::ExpressionKind;
        if (source.kind == Kind::integer_literal
            || source.kind == Kind::boolean_literal) {
            const auto value = parse_integral_identity(source.text);
            return value
                ? std::optional { vhdl_integer_value(*value) }
                : std::nullopt;
        }
        if (source.kind == Kind::logic_literal) {
            // A character literal is a value of the type its context gives
            // it (IEEE 1076-2019 9.3.2, 12.5): of a user enumeration type its
            // position there. BIT's '0' and '1' are this fold's bits, and so
            // are STD_ULOGIC's, which the attribute folds map to positions.
            // A CHARACTER literal is no BIT: '0' and '1' of CHARACTER are
            // left to the CHARACTER folds, as every other CHARACTER literal
            // is (16.3).
            if (const auto literal = vhdl_intrinsic_literal(expression_id);
                literal
                && literal->first
                    == support::VhdlIntrinsicEnumeration::character) {
                return std::nullopt;
            }
            // A STD_ULOGIC literal is its character, any of the nine (16.7).
            if (const auto literal = vhdl_intrinsic_literal(expression_id);
                literal
                && literal->first
                    == support::VhdlIntrinsicEnumeration::std_ulogic) {
                return vhdl_std_ulogic_record(literal->second);
            }
            if (source.type.kind == vhdl::TypeIdentity::Kind::declared) {
                if (const auto ordinal = vhdl_user_character_ordinal(
                        source.type.declared, source.text)) {
                    return vhdl_integer_value(*ordinal);
                }
            }
            const auto token = normalized_token(source.text);
            if (token.size() == 3U && token.front() == '\''
                && token.back() == '\''
                && (token[1U] == '0' || token[1U] == '1')) {
                return vhdl_packed_value(
                    std::string(1U, token[1U]), 0, 0);
            }
            return std::nullopt;
        }
        if (source.kind == Kind::string_literal) {
            auto bits = source.decoded_string.value_or(source.text);
            if (!source.decoded_string) {
                const auto first = bits.find('\"');
                const auto last = bits.rfind('\"');
                if (first == std::string::npos || first == last
                    || last + 1U != bits.size()) {
                    return std::nullopt;
                }
                bits = bits.substr(first + 1U, last - first - 1U);
            }
            // The elements of a literal of an array of STD_ULOGIC are any
            // of its nine literals (9.3.2, 15.7, 16.7), by the literal's
            // stored type; of any other type only '0' and '1' fold here.
            const auto element = vhdl_logic_array_element(source);
            const bool std_ulogic_elements = element
                && element->element
                    == support::VhdlIntrinsicEnumeration::std_ulogic;
            if (bits.empty()
                || bits.size()
                    > maximum_systemverilog_constant_work_units
                || !(std_ulogic_elements
                        ? vhdl_std_ulogic_characters(bits)
                        : vhdl_known_bits(bits))) {
                return std::nullopt;
            }
            const auto left = static_cast<std::int64_t>(bits.size() - 1U);
            return vhdl_packed_value(std::move(bits), left, 0);
        }
        if (source.kind == Kind::aggregate) {
            return evaluate_vhdl_logic_aggregate(source);
        }
        if (source.kind == Kind::name
            && source.text.find('.') != std::string::npos) {
            if (auto selected = evaluate_vhdl_selected_value(source)) {
                return selected;
            }
        }
        // An OTHERS choice (9.3.3.1) is a reserved word, no value.
        if (source.kind == Kind::name
            && source.marker == support::ExpressionMarker::vhdl_others_choice) {
            return std::nullopt;
        }
        if (source.kind == Kind::name) {
            // A generate parameter (11.8) the name selects by its stored
            // result: the occurrence binds its declaration (a nested
            // generate's parameter hides an enclosing one of its name,
            // 12.3).
            const bool generate_parameter = [&] {
                if (!source.referenced_name || !source.referenced_name->selected) {
                    return false;
                }
                const auto declaration = unit_.find_declaration(
                    *source.referenced_name->selected);
                return declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form
                        == vhdl::DeclarationForm::generate_parameter;
            }();
            if (generate_parameter) {
                ++hierarchy_reads_;
                const auto bound = hierarchy_declarations_.find(
                    source.referenced_name->selected->value());
                return bound != hierarchy_declarations_.end() && bound->second
                    ? std::optional { vhdl_integer_value(*bound->second) }
                    : std::nullopt;
            }
            if (source.referenced_name
                && source.referenced_name->selected) {
                const auto selected = unit_.find_declaration(
                    *source.referenced_name->selected);
                if (selected && selected->vhdl != nullptr
                    && selected->vhdl->callable
                    && selected->vhdl->callable->function
                    && selected->vhdl->callable->formals.empty()) {
                    // Use the exact selected declaration when it is already
                    // the defined body. For a separate package declaration,
                    // retain the resolver path that finds its body.
                    return selected->vhdl->callable->defined
                        ? evaluate_vhdl_callable(source,
                              *source.referenced_name->selected)
                        : evaluate_vhdl_callable(source);
                }
                // A generic bound by the active frame has its actual's
                // value (IEEE 1076-2008 6.5.6.2).
                if (binding_ != nullptr) {
                    if (const auto actual = (*binding_)(
                            *source.referenced_name->selected);
                        actual && *actual != expression_id) {
                        return evaluate_vhdl_value(*actual);
                    }
                }
                return evaluate_vhdl_declaration(
                    *source.referenced_name->selected);
            }
            if (source.referenced_name) {
                const auto resolution
                    = CompiledDesignResolver { unit_ }
                          .resolve_vhdl_callables(
                              *source.referenced_name, source.scope)
                          .unique();
                const auto overload_matches = resolution
                    && (source.referenced_name->overloads.empty()
                        || std::ranges::find(
                               source.referenced_name->overloads,
                               resolution->key)
                            != source.referenced_name->overloads.end()
                        || std::ranges::find(
                               source.referenced_name->overloads,
                               resolution->body)
                            != source.referenced_name->overloads.end());
                const auto callable = resolution
                    ? unit_.find_declaration(resolution->body)
                    : std::nullopt;
                if (overload_matches && callable
                    && callable->vhdl != nullptr
                    && callable->vhdl->callable
                    && callable->vhdl->callable->function
                    && callable->vhdl->callable->formals.empty()) {
                    return evaluate_vhdl_callable(source);
                }
            }
            if (const auto declaration = named_declaration(
                    detail::ResolutionMemo::NamedDeclaration::evaluable_value,
                    expression_id, [](const CompiledDeclarationView& view) {
                        return view.vhdl != nullptr
                            && vhdl_evaluable_value_form(view.vhdl->form);
                    })) {
                return evaluate_vhdl_declaration(*declaration);
            }
            return std::nullopt;
        }
        // A user operator is a call of the function typing chose (12.5).
        if (vhdl_user_operator_call(source)) {
            return evaluate_vhdl_overloaded_operator(source);
        }
        if (source.kind == Kind::unary && source.operands.size() == 1U) {
            const auto folded = vhdl_folded_operation(source);
            if (folded.operation == vhdl::PredefinedOperation::none) {
                return std::nullopt;
            }
            const auto operand = evaluate_vhdl_value(
                source.operands.front());
            if (!operand) {
                return std::nullopt;
            }
            if (operand->kind == VhdlConstantValue::Kind::integer) {
                const auto value
                    = vhdl_integer_unary(folded, operand->integer);
                return value
                    ? std::optional { vhdl_integer_value(*value) }
                    : std::nullopt;
            }
            if (operand->kind == VhdlConstantValue::Kind::packed
                && folded.operation == vhdl::PredefinedOperation::logical_not
                && vhdl_known_bits(operand->packed.bits)) {
                auto bits = operand->packed.bits;
                for (auto& bit : bits) {
                    bit = bit == '0' ? '1' : '0';
                }
                return vhdl_packed_value(std::move(bits),
                    operand->packed.left_bound,
                    operand->packed.right_bound);
            }
            return std::nullopt;
        }
        if (source.kind == Kind::concatenation
            || (source.kind == Kind::binary
                && vhdl_folded_operation(source).operation
                    == vhdl::PredefinedOperation::concatenate)) {
            return evaluate_vhdl_concatenation(source);
        }
        if (source.kind == Kind::binary && source.operands.size() == 2U) {
            return evaluate_vhdl_binary(expression_id, source);
        }
        if (source.kind == Kind::index && source.operands.size() == 2U) {
            const auto base = evaluate_vhdl_value(source.operands.front());
            const auto index = vhdl_integer_expression(
                source.operands.back());
            if (!base || !index) {
                return std::nullopt;
            }
            auto value = vhdl_packed_index(*base, *index);
            return value;
        }
        if (source.kind == Kind::slice) {
            return evaluate_vhdl_slice(source);
        }
        if (source.kind == Kind::call) {
            // VHDL attributes are represented as call expressions too. The
            // typed value evaluator must use the existing scoped attribute
            // evaluator rather than trying to resolve the designator as a
            // callable name.
            if (vhdl::attribute_name_node(source)) {
                bool std_ulogic_value { };
                const auto attribute
                    = evaluate_vhdl_attribute(source, &std_ulogic_value);
                if (attribute && std_ulogic_value) {
                    return vhdl_std_ulogic_record(*attribute);
                }
                return attribute
                    ? std::optional { vhdl_integer_value(*attribute) }
                    : std::nullopt;
            }
            return evaluate_vhdl_call(source);
        }
        if (source.kind == Kind::conditional
            && source.operands.size() == 3U) {
            const auto condition = vhdl_condition_expression(
                source.operands.front());
            return condition
                ? evaluate_vhdl_value(source.operands[*condition != 0
                        ? 1U
                        : 2U])
                : std::nullopt;
        }
        return std::nullopt;
    }

    // The native subprogram entry of a declaration (gate BD D2): the
    // precompiled standard library's declaration carries its identity.
    [[nodiscard]] const VhdlNativeIntrinsic* vhdl_native_subprogram(
        const DeclarationId id) const
    {
        const auto declaration = unit_.find_declaration(id);
        if (!declaration || declaration->vhdl == nullptr) {
            return nullptr;
        }
        const auto* entry = vhdl_native_of(*declaration->vhdl);
        return entry != nullptr
                && (entry->kind == VhdlNativeKind::function
                    || entry->kind == VhdlNativeKind::procedure)
            ? entry
            : nullptr;
    }

    // Whether `id` is the native function `name` of IEEE.NUMERIC_STD.
    [[nodiscard]] bool vhdl_numeric_std_callable(
        const DeclarationId id, const VhdlNativeName name) const
    {
        const auto* entry = vhdl_native_subprogram(id);
        return entry != nullptr
            && entry->package_id == VhdlNativePackage::ieee_numeric_std
            && entry->name == name;
    }

    // Whether `id` is a native logical operator of `package`
    // (IEEE.STD_LOGIC_1164 or IEEE.NUMERIC_STD).
    [[nodiscard]] bool vhdl_native_logical_operator(
        const DeclarationId id, const VhdlNativePackage package) const
    {
        const auto* entry = vhdl_native_subprogram(id);
        return entry != nullptr && entry->package_id == package
            && vhdl_native_operator(*entry)
                != vhdl::BuiltinOperatorIdentity::none;
    }

    // The native IEEE.NUMERIC_STD function a call denotes: every
    // declaration its name denotes is that one native function (its
    // overloads differ by profile only, IEEE 1076-2019 4.5.1).
    [[nodiscard]] std::optional<VhdlNativeName> vhdl_numeric_std_call(
        const vhdl::Expression& expression) const
    {
        if (!expression.referenced_name) {
            return std::nullopt;
        }
        const auto& name = *expression.referenced_name;
        std::vector<DeclarationId> denoted;
        if (name.selected) {
            denoted.push_back(*name.selected);
        } else {
            denoted = name.overloads;
        }
        std::optional<VhdlNativeName> result;
        for (const auto declaration : denoted) {
            const auto* entry = vhdl_native_subprogram(declaration);
            if (entry == nullptr
                || entry->package_id != VhdlNativePackage::ieee_numeric_std
                || entry->kind != VhdlNativeKind::function
                || (result && *result != entry->name)) {
                return std::nullopt;
            }
            result = entry->name;
        }
        return result;
    }

    // The native function of `package` a call denotes: every declaration its
    // name denotes is a native function of that package with one designator
    // (overloads differ by profile only, IEEE 1076-2019 4.5.1); none for a
    // user function of the same spelling.
    [[nodiscard]] std::optional<VhdlNativeName> vhdl_native_function_call(
        const vhdl::Expression& expression,
        const VhdlNativePackage package) const
    {
        if (!expression.referenced_name) {
            return std::nullopt;
        }
        const auto& name = *expression.referenced_name;
        std::vector<DeclarationId> denoted;
        if (name.selected) {
            denoted.push_back(*name.selected);
        } else {
            denoted = name.overloads;
        }
        std::optional<VhdlNativeName> result;
        for (const auto declaration : denoted) {
            const auto* entry = vhdl_native_subprogram(declaration);
            if (entry == nullptr || entry->package_id != package
                || entry->kind != VhdlNativeKind::function
                || (result && *result != entry->name)) {
                return std::nullopt;
            }
            result = entry->name;
        }
        return result;
    }

    // Whether a subtype is of IEEE.NUMERIC_STD's SIGNED (true) or UNSIGNED
    // (false) family, by the native identity of its type (16.8.5): the
    // resolved subtypes and the UNRESOLVED_ types alike.
    [[nodiscard]] std::optional<bool> vhdl_numeric_std_vector_signedness(
        const vhdl::SubtypeIndication& subtype,
        const ScopeId use_scope) const
    {
        const auto resolver = CompiledDesignResolver { unit_ };
        const auto effective = resolver.effective_vhdl_subtype(
            subtype, use_scope);
        if (!effective || !effective->type_mark.target.valid()) {
            return std::nullopt;
        }
        const auto* entry
            = vhdl_native_type_of(unit_, effective->type_mark.target);
        if (entry == nullptr
            || entry->package_id != VhdlNativePackage::ieee_numeric_std) {
            return std::nullopt;
        }
        switch (vhdl_native_provided_type(*entry)) {
        case vhdl::ProvidedType::numeric_std_signed: return true;
        case vhdl::ProvidedType::numeric_std_unsigned: return false;
        default: return std::nullopt;
        }
    }

    [[nodiscard]] VhdlPackedBitwiseTarget vhdl_packed_bitwise_target(
        const vhdl::Expression& expression) const
    {
        const auto left_subtype = expression.operands.size() == 2U
            ? vhdl_expression_subtype(expression.operands.front())
            : std::nullopt;
        const auto right_subtype = expression.operands.size() == 2U
            ? vhdl_expression_subtype(expression.operands.back())
            : std::nullopt;
        if (!left_subtype || !right_subtype) {
            return VhdlPackedBitwiseTarget::none;
        }
        const auto resolver = CompiledDesignResolver { unit_ };
        const auto left_effective = resolver.effective_vhdl_subtype(
            *left_subtype, expression.scope);
        const auto right_effective = resolver.effective_vhdl_subtype(
            *right_subtype, expression.scope);
        if (!left_effective || !right_effective) {
            return VhdlPackedBitwiseTarget::none;
        }
        const auto left_numeric = vhdl_numeric_std_vector_signedness(
            *left_effective, expression.scope);
        const auto right_numeric = vhdl_numeric_std_vector_signedness(
            *right_effective, expression.scope);
        const bool numeric_std_operands = left_numeric && right_numeric
            && *left_numeric == *right_numeric;
        const auto is_std_logic_vector = [](const auto& subtype) {
            return subtype.builtin_type
                    == vhdl::BuiltinTypeIdentity::
                        ieee_std_logic_1164_std_logic_vector
                || subtype.builtin_type
                    == vhdl::BuiltinTypeIdentity::
                        ieee_std_logic_1164_std_ulogic_vector;
        };
        const bool std_logic_operands
            = is_std_logic_vector(*left_effective)
            && is_std_logic_vector(*right_effective);
        // The declaration typing chose (12.5): a native logical operator of
        // IEEE.STD_LOGIC_1164 or IEEE.NUMERIC_STD whose operand types it
        // takes. A user operator is folded before this one; a predefined
        // operation has none.
        if (expression.resolved_declaration) {
            const auto id = *expression.resolved_declaration;
            if (std_logic_operands
                && vhdl_native_logical_operator(
                    id, VhdlNativePackage::ieee_std_logic_1164)) {
                return VhdlPackedBitwiseTarget::ieee_std_logic_1164;
            }
            if (numeric_std_operands
                && vhdl_native_logical_operator(
                    id, VhdlNativePackage::ieee_numeric_std)) {
                return VhdlPackedBitwiseTarget::ieee_numeric_std;
            }
            return VhdlPackedBitwiseTarget::none;
        }
        // An operator of the compiler-owned STD_LOGIC_1164 family.
        return std_logic_operands
                && expression.builtin_operator
                    != vhdl::BuiltinOperatorIdentity::none
            ? VhdlPackedBitwiseTarget::ieee_std_logic_1164
            : VhdlPackedBitwiseTarget::none;
    }

    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    vhdl_expression_subtype(const ExpressionId expression_id) const
    {
        const auto expression = unit_.find_expression(expression_id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        // The result of a vector function of IEEE.STD_LOGIC_1164 (16.7) is
        // a STD_ULOGIC_VECTOR, or a BIT_VECTOR for TO_BITVECTOR.
        if (const auto provided
            = vhdl_provided_logic_vector_call(*expression->vhdl);
            provided && provided->result != ProvidedLogicVector::boolean) {
            vhdl::SubtypeIndication result;
            result.unconstrained = true;
            const bool bits
                = provided->result == ProvidedLogicVector::bit_vector;
            result.builtin_type = bits
                ? vhdl::BuiltinTypeIdentity::std_standard_bit_vector
                : vhdl::BuiltinTypeIdentity::ieee_std_logic_1164_std_ulogic_vector;
            result.provided_type = bits
                ? vhdl::ProvidedType::bit_vector
                : vhdl::ProvidedType::std_ulogic_vector;
            return result;
        }
        if (expression->vhdl->kind == vhdl::ExpressionKind::slice) {
            const auto& slice = *expression->vhdl;
            if (slice.operands.size() != 3U
                || slice.range_direction
                    == vhdl::WrittenRangeDirection::none) {
                return std::nullopt;
            }
            // A VHDL array slice retains the prefix's array type. The value
            // evaluator separately checks its bounds and projects the bits;
            // use the prefix only to select the signed/unsigned overload.
            return vhdl_expression_subtype(slice.operands.front());
        }
        if (expression->vhdl->kind == vhdl::ExpressionKind::index
            && expression->vhdl->operands.size() == 2U) {
            const auto base = vhdl_expression_subtype(
                expression->vhdl->operands.front());
            if (!base) {
                return std::nullopt;
            }
            const auto effective = CompiledDesignResolver { unit_ }
                                      .effective_vhdl_subtype(
                                          *base, expression->vhdl->scope);
            if (!effective || !effective->type_mark.target.valid()) {
                return std::nullopt;
            }
            auto type_id = std::optional { effective->type_mark.target };
            std::set<TypeId> visited;
            while (type_id && visited.insert(*type_id).second) {
                const auto type = unit_.find_type(*type_id);
                if (!type || type->vhdl == nullptr) {
                    return std::nullopt;
                }
                const auto& definition = *type->vhdl;
                if (definition.form == vhdl::TypeForm::array
                    && definition.element_subtype) {
                    return CompiledDesignResolver { unit_ }
                        .effective_vhdl_subtype(
                            *definition.element_subtype,
                            expression->vhdl->scope);
                }
                if (definition.form != vhdl::TypeForm::subtype
                    && definition.form != vhdl::TypeForm::alias) {
                    return std::nullopt;
                }
                type_id = definition.base.type_mark.target.valid()
                    ? std::optional { definition.base.type_mark.target }
                    : std::nullopt;
            }
            return std::nullopt;
        }
        if (!expression->vhdl->referenced_name) {
            return std::nullopt;
        }
        const auto& name = *expression->vhdl->referenced_name;
        const auto selected = name.selected;
        if (!selected) {
            return std::nullopt;
        }
        const auto declaration = unit_.find_declaration(*selected);
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& record = *declaration->vhdl;
        if (record.subtype) {
            return record.subtype;
        }
        if (record.callable && record.callable->function
            && record.callable->return_type) {
            return record.callable->return_type;
        }
        return vhdl::declared_subtype(record);
    }

    [[nodiscard]] std::optional<VhdlNumericStdIntegerProfile>
    vhdl_numeric_std_to_integer_profile(
        const vhdl::Expression& expression, bool& recognized) const
    {
        const auto fail = [&]() {
            return std::optional<VhdlNumericStdIntegerProfile> { };
        };
        recognized = false;
        if (!expression.referenced_name
            || expression.operands.size() != 1U
            || std::ranges::any_of(expression.argument_names,
                [](const std::string& argument) {
                    return !argument.empty();
                })) {
            return fail();
        }
        // NUMERIC_STD's TO_INTEGER by the native identity of the declaration
        // the call denotes (gate BD D2; IEEE 1076-2019 16.8.5).
        recognized = vhdl_numeric_std_call(expression)
            == VhdlNativeName::to_integer;
        if (!recognized) {
            return fail();
        }
        // Typing selected the overload the operand's type decides (12.5,
        // gate BD2 K3; resolved_declaration, else the name's unique
        // selection): its formal gives the signedness and its result the
        // integer width. Without a selection (an operand of no type is
        // ambiguous, and typing rejects it) nothing folds.
        const auto& name = *expression.referenced_name;
        const auto chosen = expression.resolved_declaration
            ? expression.resolved_declaration
            : name.selected;
        if (!chosen || !vhdl_numeric_std_callable(
                *chosen, VhdlNativeName::to_integer)) {
            return fail();
        }
        // The profile is the specification's (a native subprogram has no
        // VHDL body).
        const auto callable = unit_.find_declaration(*chosen);
        if (!callable || callable->vhdl == nullptr
            || !callable->vhdl->callable
            || !callable->vhdl->callable->function
            || !callable->vhdl->callable->pure
            || callable->vhdl->callable->formals.size() != 1U
            || !callable->vhdl->callable->return_type) {
            return fail();
        }
        const auto formal = unit_.find_declaration(
            callable->vhdl->callable->formals.front());
        const auto formal_subtype = formal && formal->vhdl != nullptr
            ? vhdl_declaration_subtype(*formal->vhdl)
            : std::nullopt;
        const auto formal_signed = formal_subtype
            ? vhdl_numeric_std_vector_signedness(
                  *formal_subtype, formal->vhdl->scope)
            : std::nullopt;
        if (!formal_signed) {
            return fail();
        }
        const auto result_subtype = CompiledDesignResolver { unit_ }
                                        .effective_vhdl_subtype(
                                            *callable->vhdl->callable
                                                 ->return_type,
                                            callable->vhdl->scope);
        if (!result_subtype
            || result_subtype->domain != vhdl::ValueDomain::integer) {
            return fail();
        }
        const auto integer_width = result_subtype->integer_storage_width
                != 0U
            ? static_cast<std::size_t>(result_subtype->integer_storage_width)
            : result_subtype->executable_width
            ? static_cast<std::size_t>(*result_subtype->executable_width)
            : 0U;
        if (integer_width < 2U || integer_width > 64U) {
            return fail();
        }
        return VhdlNumericStdIntegerProfile { *formal_signed, integer_width };
    }

    [[nodiscard]] std::optional<std::int64_t>
    vhdl_numeric_std_integer_value(const VhdlConstantValue& value,
        const VhdlNumericStdIntegerProfile& profile)
    {
        if (value.kind != VhdlConstantValue::Kind::packed
            || value.packed.bits.size() > 64U
            || !vhdl_known_bits(value.packed.bits)) {
            return std::nullopt;
        }
        const auto width = vhdl_range_width(
            value.packed.left_bound, value.packed.right_bound);
        if (!width || *width != value.packed.bits.size()
            || *width == 0U || !consume_constant_work_unit(*width)) {
            return std::nullopt;
        }
        std::uint64_t raw { };
        for (const char bit : value.packed.bits) {
            raw = (raw << 1U) | static_cast<std::uint64_t>(bit == '1');
        }
        const auto sign_bit
            = std::uint64_t { 1U } << (profile.integer_width - 1U);
        if (!profile.signed_value || value.packed.bits.front() == '0') {
            const auto maximum = sign_bit - 1U;
            return raw <= maximum
                ? std::optional<std::int64_t> {
                      static_cast<std::int64_t>(raw)
                  }
                : std::nullopt;
        }
        const auto magnitude = *width == 64U
            ? (~raw) + 1U
            : (std::uint64_t { 1U } << *width) - raw;
        if (magnitude > sign_bit) {
            return std::nullopt;
        }
        if (magnitude == sign_bit) {
            return std::numeric_limits<std::int64_t>::min();
        }
        return -static_cast<std::int64_t>(magnitude);
    }

    // A static REAL value (IEEE 1076-2008 5.2.5): literals, conversions,
    // arithmetic, named constants and the IEEE.MATH_REAL functions.
public:
    [[nodiscard]] std::optional<double> evaluate_vhdl_real(
        const ExpressionId expression)
    {
        return vhdl_real_expression(expression);
    }

private:

    [[nodiscard]] std::optional<double> vhdl_real_expression(
        const ExpressionId expression_id, const std::size_t depth = 0U)
    {
        const auto expression = unit_.find_expression(expression_id);
        if (!expression || expression->vhdl == nullptr
            || !consume_constant_work_unit()) {
            return std::nullopt;
        }
        const auto& source = *expression->vhdl;
        using Kind = vhdl::ExpressionKind;
        if (source.kind == Kind::real_literal) {
            std::string text;
            for (const auto character : source.text) {
                if (character != '_') {
                    text.push_back(character);
                }
            }
            if (text.find('#') != std::string::npos) {
                return std::nullopt;
            }
            char* end = nullptr;
            const auto value = std::strtod(text.c_str(), &end);
            return end != nullptr && *end == '\0'
                ? std::optional { value }
                : std::nullopt;
        }
        // An operator applies the operation typing stored (12.5): a user
        // function of REAL operands is no static REAL here.
        using P = vhdl::PredefinedOperation;
        const auto operation = vhdl_folded_operation(source).operation;
        if (source.kind == Kind::unary && source.operands.size() == 1U) {
            if (operation != P::negation && operation != P::identity
                && operation != P::absolute) {
                return std::nullopt;
            }
            const auto operand = support::with_stack([&] { return vhdl_real_expression(
                source.operands.front(), depth + 1U); });
            if (!operand) {
                return std::nullopt;
            }
            if (operation == P::negation) {
                return -*operand;
            }
            return operation == P::absolute ? std::fabs(*operand) : *operand;
        }
        if (source.kind == Kind::binary && source.operands.size() == 2U) {
            if (operation == P::none) {
                return std::nullopt;
            }
            const auto left = support::with_stack([&] { return vhdl_real_expression(
                source.operands[0], depth + 1U); });
            if (!left) {
                return std::nullopt;
            }
            if (operation == P::power) {
                if (const auto exponent = vhdl_integer_expression(
                        source.operands[1])) {
                    return std::pow(*left, static_cast<double>(*exponent));
                }
                // IEEE.MATH_REAL "**" with a REAL exponent (1076.2).
                const auto exponent = support::with_stack([&] { return vhdl_real_expression(
                    source.operands[1], depth + 1U); });
                return exponent && *left > 0.0
                    ? std::optional { std::pow(*left, *exponent) }
                    : std::nullopt;
            }
            const auto right = support::with_stack([&] { return vhdl_real_expression(
                source.operands[1], depth + 1U); });
            if (!right) {
                return std::nullopt;
            }
            if (operation == P::add) {
                return *left + *right;
            }
            if (operation == P::subtract) {
                return *left - *right;
            }
            if (operation == P::multiply) {
                return *left * *right;
            }
            if (operation == P::divide && *right != 0.0) {
                return *left / *right;
            }
            // IEEE.MATH_REAL "mod" has the sign of the divisor (1076.2).
            if (operation == P::modulus && *right != 0.0) {
                return *left - *right * std::floor(*left / *right);
            }
            return std::nullopt;
        }
        if (source.kind == Kind::name && source.referenced_name) {
            const auto selected = source.referenced_name->selected;
            const auto declaration = selected
                ? unit_.find_declaration(*selected)
                : std::nullopt;
            if (declaration && declaration->vhdl != nullptr
                && (declaration->vhdl->form
                        == vhdl::DeclarationForm::constant
                    || declaration->vhdl->form
                        == vhdl::DeclarationForm::generic_constant)) {
                // A generic's value is its actual's (6.5.6.2): the REAL
                // value the instantiating region evaluated, else the
                // expression that gives it here (vhdl_value_expression).
                if (const auto* const actual = declaration->vhdl->form
                            == vhdl::DeclarationForm::generic_constant
                        ? unit_.specialization().actual_identities.find(
                              *selected)
                        : nullptr;
                    actual != nullptr) {
                    if (const auto real
                        = parse_vhdl_real_identity(actual->identity)) {
                        return real;
                    }
                    // A value elaboration gave the actual (a call of a
                    // function, 14.4.2.1) is its IEEE 754 encoding.
                    if (!actual->actual_expression && actual->vhdl_elaborated_bits
                        && actual->vhdl_elaborated_bits->size() == 64U
                        && actual->vhdl_elaborated_bits->find_first_not_of("01")
                            == std::string::npos) {
                        std::uint64_t bits { };
                        for (const auto bit : *actual->vhdl_elaborated_bits) {
                            bits = (bits << 1U) | (bit == '1' ? 1U : 0U);
                        }
                        return std::bit_cast<double>(bits);
                    }
                }
                if (const auto value = vhdl_value_expression(
                        *selected, *declaration->vhdl)) {
                    return support::with_stack([&] {
                        return vhdl_real_expression(*value, depth + 1U);
                    });
                }
            }
        }
        if ((source.kind != Kind::call && source.kind != Kind::name)
            || vhdl::attribute_name_node(source)) {
            return std::nullopt;
        }
        // REAL(x) converts an integer or real value (9.3.6): a conversion
        // typing gave STANDARD's REAL.
        if (source.interpretation == vhdl::Interpretation::conversion
            && vhdl_standard_type_is(source.type, support::StandardDeclaration::real)
            && source.operands.size() == 1U) {
            if (const auto real = support::with_stack([&] { return vhdl_real_expression(
                    source.operands.front(), depth + 1U); })) {
                return real;
            }
            const auto integer = vhdl_integer_expression(
                source.operands.front());
            return integer ? std::optional { static_cast<double>(*integer) }
                           : std::nullopt;
        }
        // The callee is an IEEE.MATH_REAL function exactly when every
        // candidate is that package's native declaration of one function.
        // The package constants are ordinary constants folded from their
        // initializers above.
        const auto math_real = [&]() -> std::optional<VhdlNativeName> {
            std::vector<DeclarationId> candidates;
            if (source.referenced_name) {
                candidates = source.referenced_name->overloads;
                if (source.referenced_name->selected) {
                    candidates.push_back(*source.referenced_name->selected);
                }
            }
            if (candidates.empty() && source.referenced_name) {
                const auto resolver = CompiledDesignResolver { unit_ };
                for (const auto& resolution :
                    resolver.resolve_vhdl_callables(
                                *source.referenced_name, source.scope)
                        .candidates) {
                    candidates.push_back(resolution.body);
                }
                if (candidates.empty()) {
                    candidates = resolver.resolve_vhdl(
                        *source.referenced_name, source.scope,
                        [](const CompiledDeclarationView&) { return true; })
                                     .candidates;
                }
            }
            if (candidates.empty()) {
                return std::nullopt;
            }
            std::optional<VhdlNativeName> function;
            for (const auto candidate : candidates) {
                const auto declaration = unit_.find_declaration(candidate);
                const auto* entry = declaration && declaration->vhdl != nullptr
                    ? vhdl_native_of(*declaration->vhdl)
                    : nullptr;
                if (entry == nullptr
                    || entry->package_id != VhdlNativePackage::ieee_math_real
                    || entry->kind != VhdlNativeKind::function
                    || (function && *function != entry->name)) {
                    return std::nullopt;
                }
                function = entry->name;
            }
            return function;
        }();
        if (!math_real) {
            return std::nullopt;
        }
        const auto function_name = *math_real;
        std::vector<double> arguments;
        for (const auto operand : source.operands) {
            const auto value = support::with_stack([&] { return vhdl_real_expression(operand, depth + 1U); });
            if (!value) {
                return std::nullopt;
            }
            arguments.push_back(*value);
        }
        const auto unary = [&](double (*function)(double))
            -> std::optional<double> {
            return arguments.size() == 1U
                ? std::optional { function(arguments.front()) }
                : std::nullopt;
        };
        using N = VhdlNativeName;
        if (function_name == N::ceil) {
            return unary(std::ceil);
        }
        if (function_name == N::floor) {
            return unary(std::floor);
        }
        if (function_name == N::round) {
            return unary(std::round);
        }
        if (function_name == N::trunc) {
            return unary(std::trunc);
        }
        if (function_name == N::sqrt && arguments.size() == 1U
            && arguments.front() >= 0.0) {
            return std::sqrt(arguments.front());
        }
        if (function_name == N::exp) {
            return unary(std::exp);
        }
        if ((function_name == N::log2 || function_name == N::log10 || function_name == N::log)
            && !arguments.empty() && arguments.front() > 0.0) {
            if (function_name == N::log2 && arguments.size() == 1U) {
                return std::log2(arguments.front());
            }
            if (function_name == N::log10 && arguments.size() == 1U) {
                return std::log10(arguments.front());
            }
            if (function_name == N::log && arguments.size() == 1U) {
                return std::log(arguments.front());
            }
            if (function_name == N::log && arguments.size() == 2U
                && arguments.back() > 0.0 && arguments.back() != 1.0) {
                return std::log(arguments.front())
                    / std::log(arguments.back());
            }
            return std::nullopt;
        }
        if (function_name == N::realmax && arguments.size() == 2U) {
            return std::max(arguments[0], arguments[1]);
        }
        if (function_name == N::realmin && arguments.size() == 2U) {
            return std::min(arguments[0], arguments[1]);
        }
        if (function_name == N::sign && arguments.size() == 1U) {
            return arguments.front() > 0.0 ? 1.0
                : arguments.front() < 0.0 ? -1.0
                                          : 0.0;
        }
        if (function_name == N::cbrt) {
            return unary(std::cbrt);
        }
        if (function_name == N::arctan && arguments.size() == 2U) {
            return std::atan2(arguments[0], arguments[1]);
        }
        const auto trigonometric = [&]() -> double (*)(double) {
            switch (function_name) {
            case N::sin: return std::sin;
            case N::cos: return std::cos;
            case N::tan: return std::tan;
            case N::arcsin: return std::asin;
            case N::arccos: return std::acos;
            case N::arctan: return std::atan;
            case N::sinh: return std::sinh;
            case N::cosh: return std::cosh;
            case N::tanh: return std::tanh;
            case N::arcsinh: return std::asinh;
            case N::arccosh: return std::acosh;
            case N::arctanh: return std::atanh;
            default: return nullptr;
            }
        }();
        if (trigonometric != nullptr) {
            const auto value = unary(trigonometric);
            return value && std::isfinite(*value) ? value : std::nullopt;
        }
        return std::nullopt;
    }

    // UFIXED_HIGH, UFIXED_LOW, SFIXED_HIGH and SFIXED_LOW of
    // IEEE.FIXED_GENERIC_PKG and its instances such as FIXED_PKG: (LEFT,
    // RIGHT [, OPERATION [, LEFT2, RIGHT2]]) give an operation's result
    // bounds (IEEE 1076-2019 G.4). The function typing chose (12.5) is
    // identified by its native identity. Nothing when the call is not one of
    // them; an empty value when its operands do not fold.
    [[nodiscard]] std::optional<std::optional<std::int64_t>>
    evaluate_vhdl_fixed_bound(const vhdl::Expression& expression)
    {
        const auto callee = expression.resolved_declaration
            ? unit_.find_declaration(*expression.resolved_declaration)
            : std::nullopt;
        const auto* entry = callee && callee->vhdl != nullptr
            ? vhdl_native_of(*callee->vhdl)
            : nullptr;
        if (entry == nullptr
            || entry->package_id != VhdlNativePackage::ieee_fixed_generic_pkg
            || entry->kind != VhdlNativeKind::function) {
            return std::nullopt;
        }
        using N = VhdlNativeName;
        const bool high = entry->name == N::ufixed_high
            || entry->name == N::sfixed_high;
        const bool is_signed = entry->name == N::sfixed_high
            || entry->name == N::sfixed_low;
        if ((high || is_signed || entry->name == N::ufixed_low)
            && expression.operands.size() >= 2U
            && expression.operands.size() <= 5U
            && expression.operands.size() != 4U) {
            std::array<std::int64_t, 4> bounds { };
            auto operation = 'X';
            for (std::size_t index { }; index < expression.operands.size();
                 ++index) {
                if (index == 2U) {
                    const auto literal = unit_.find_expression(
                        expression.operands[index]);
                    if (!literal || literal->vhdl == nullptr
                        || literal->vhdl->text.size() != 3U
                        || literal->vhdl->text.front() != '\'') {
                        return std::optional<std::int64_t> { };
                    }
                    operation = literal->vhdl->text[1];
                    continue;
                }
                const auto value = evaluate(expression.operands[index]);
                if (!value) {
                    return std::optional<std::int64_t> { };
                }
                bounds[index < 2U ? index : index - 1U] = *value;
            }
            const auto [left, right, left2, right2] = bounds;
            return std::optional { std::optional {
                support::vhdl_fixed_bound(high, is_signed, left, right,
                    operation, left2, right2) } };
        }
        return std::nullopt;
    }

    /// Whether typing typed a call node as a type conversion to, or a
    /// qualified expression of, an integer type (9.3.5, 9.3.6, 5.2.3): its
    /// stored type is STANDARD's INTEGER, universal_integer, or a declared
    /// integer type (a scalar type definition that is no floating one).
    [[nodiscard]] bool vhdl_integer_typed_conversion(
        const vhdl::Expression& expression) const
    {
        if (expression.interpretation != vhdl::Interpretation::conversion
            && expression.interpretation != vhdl::Interpretation::qualified) {
            return false;
        }
        const auto& type = expression.type;
        using TypeKind = vhdl::TypeIdentity::Kind;
        if (type.kind == TypeKind::universal_integer) {
            return true;
        }
        if (type.kind == TypeKind::standard) {
            return type.standard == support::StandardDeclaration::integer;
        }
        if (type.kind != TypeKind::declared || !type.declared.valid()) {
            return false;
        }
        const auto definition = unit_.find_type(type.declared);
        return definition && definition->vhdl != nullptr
            && definition->vhdl->scalar_type
            && !definition->vhdl->floating_type;
    }

    [[nodiscard]] std::optional<VhdlConstantValue> evaluate_vhdl_call(
        const vhdl::Expression& expression)
    {
        // `T'(aggregate)`: the qualifying type is the aggregate's context
        // (IEEE 1076-2008 9.3.5).
        if (expression.marker == support::ExpressionMarker::vhdl_qualified
            && expression.operands.size() == 1U) {
            const auto operand = unit_.find_expression(
                expression.operands.front());
            if (operand && operand->vhdl != nullptr
                && operand->vhdl->kind == vhdl::ExpressionKind::aggregate) {
                if (const auto qualified_type = vhdl_marked_subtype(expression)) {
                    if (const auto effective
                        = CompiledDesignResolver { unit_ }
                              .effective_vhdl_subtype(
                                  *qualified_type, expression.scope)) {
                        if (auto value = evaluate_vhdl_aggregate(
                                expression.operands.front(), *effective)) {
                            return value;
                        }
                    }
                }
            }
        }
        // STD.STANDARD MINIMUM / MAXIMUM of INTEGER or universal_integer
        // (16.3, 2008+), the row compile-time typing selected (12.5).
        {
            using SD = support::StandardDeclaration;
            const auto row = expression.resolved_standard;
            const bool minimum = row == SD::minimum_integer_integer
                || row == SD::minimum_universal_integer_universal_integer;
            const bool maximum = row == SD::maximum_integer_integer
                || row == SD::maximum_universal_integer_universal_integer;
            if ((minimum || maximum) && expression.operands.size() == 2U) {
                const auto left = vhdl_integer_expression(expression.operands[0U]);
                const auto right = vhdl_integer_expression(expression.operands[1U]);
                if (!left || !right) {
                    return std::nullopt;
                }
                return vhdl_integer_value(minimum ? std::min(*left, *right)
                                                  : std::max(*left, *right));
            }
        }
        // UFIXED_HIGH, SFIXED_LOW and their relatives of IEEE.FIXED_PKG give
        // an operation's result bounds (IEEE 1076-2019 G.4).
        if (const auto bound = evaluate_vhdl_fixed_bound(expression)) {
            return *bound ? std::optional { vhdl_integer_value(**bound) }
                          : std::nullopt;
        }
        // INTEGER(x) of a REAL value rounds to the nearest integer
        // (IEEE 1076-2008 9.3.6).
        if (expression.operands.size() == 1U
            && vhdl_integer_type_mark(expression,
                vhdl_call_designator(expression), expression.scope,
                vhdl_call_mark_name(expression))) {
            if (const auto real = vhdl_real_expression(
                    expression.operands.front())) {
                const auto rounded = std::round(*real);
                if (std::isfinite(rounded)
                    && rounded >= static_cast<double>(
                        std::numeric_limits<std::int64_t>::min())
                    && rounded < static_cast<double>(
                        std::numeric_limits<std::int64_t>::max())) {
                    return vhdl_integer_value(
                        static_cast<std::int64_t>(rounded));
                }
            }
        }
        // A type conversion to an integer type, or a qualified expression of
        // one, as typing typed the node (9.3.5, 9.3.6, 12.5): an integer
        // operand keeps its value, a REAL operand rounds to the nearest
        // integer. The result's subtype check is the reader's (the return
        // or object coercion).
        if (expression.operands.size() == 1U
            && vhdl_integer_typed_conversion(expression)) {
            if (const auto value = evaluate_vhdl_value(
                    expression.operands.front());
                value && value->kind == VhdlConstantValue::Kind::integer) {
                return value;
            }
            if (const auto real = vhdl_real_expression(
                    expression.operands.front())) {
                const auto rounded = std::round(*real);
                if (std::isfinite(rounded)
                    && rounded >= static_cast<double>(
                        std::numeric_limits<std::int64_t>::min())
                    && rounded < static_cast<double>(
                        std::numeric_limits<std::int64_t>::max())) {
                    return vhdl_integer_value(
                        static_cast<std::int64_t>(rounded));
                }
            }
            return std::nullopt;
        }
        if (vhdl_numeric_std_call(expression) == VhdlNativeName::to_integer) {
            bool standard_callable { };
            const auto profile = vhdl_numeric_std_to_integer_profile(
                expression, standard_callable);
            if (standard_callable) {
                if (!profile || expression.operands.size() != 1U) {
                    return std::nullopt;
                }
                const auto value = evaluate_vhdl_value(
                    expression.operands.front());
                if (!value) {
                    return std::nullopt;
                }
                const auto converted = value
                    ? vhdl_numeric_std_integer_value(*value, *profile)
                    : std::nullopt;
                return converted
                    ? std::optional { vhdl_integer_value(*converted) }
                    : std::nullopt;
            }
        }
        // NUMERIC_STD's TO_UNSIGNED(ARG, SIZE: NATURAL), a native function,
        // folds from its integer actuals (IEEE 1076-2019 16.8.5).
        if (vhdl_numeric_std_call(expression) == VhdlNativeName::to_unsigned) {
            if (expression.operands.size() != 2U) {
                return std::nullopt;
            }
            const auto value = vhdl_integer_expression(
                expression.operands.front());
            const auto width = vhdl_integer_expression(
                expression.operands.back());
            if (!value || *value < 0 || !width || *width <= 0
                || static_cast<std::uint64_t>(*width)
                    > maximum_systemverilog_constant_work_units
                || !consume_constant_work_unit(
                    static_cast<std::uint64_t>(*width))) {
                return std::nullopt;
            }
            std::string bits(static_cast<std::size_t>(*width), '0');
            auto magnitude = static_cast<std::uint64_t>(*value);
            for (std::size_t index { }; index < bits.size()
                && magnitude != 0U; ++index) {
                bits[bits.size() - 1U - index]
                    = (magnitude & 1U) != 0U ? '1' : '0';
                magnitude >>= 1U;
            }
            if (magnitude != 0U) {
                return std::nullopt;
            }
            return vhdl_packed_value(std::move(bits), *width - 1, 0);
        }
        // NUMERIC_STD's TO_SIGNED(ARG: INTEGER; SIZE: NATURAL), a native
        // function, folds from its integer actuals: ARG in SIZE bits, two's
        // complement (IEEE 1076-2019 16.8.5; gate BD D2 native identity).
        if (vhdl_numeric_std_call(expression) == VhdlNativeName::to_signed) {
            if (expression.operands.size() != 2U
                || std::ranges::any_of(expression.argument_names,
                    [](const std::string& argument) {
                        return !argument.empty();
                    })) {
                return std::nullopt;
            }
            const auto value = vhdl_integer_expression(
                expression.operands[0U]);
            const auto width = vhdl_integer_expression(
                expression.operands[1U]);
            if (!value || !width || *width <= 0
                || static_cast<std::uint64_t>(*width)
                    > maximum_systemverilog_constant_work_units
                || !consume_constant_work_unit(
                    static_cast<std::uint64_t>(*width))) {
                return std::nullopt;
            }
            std::string bits(static_cast<std::size_t>(*width),
                *value < 0 ? '1' : '0');
            const auto raw = static_cast<std::uint64_t>(*value);
            constexpr auto integer_bits = static_cast<std::size_t>(
                std::numeric_limits<std::uint64_t>::digits);
            const auto low_bits = std::min(bits.size(), integer_bits);
            for (std::size_t index { }; index < low_bits; ++index) {
                bits[bits.size() - 1U - index]
                    = ((raw >> index) & 1U) != 0U ? '1' : '0';
            }
            return vhdl_packed_value(std::move(bits), *width - 1, 0);
        }
        if (vhdl_logic_array_type_mark(expression)) {
            if (expression.operands.size() != 1U) {
                return std::nullopt;
            }
            const auto value = evaluate_vhdl_value(
                expression.operands.front());
            return value
                    && value->kind == VhdlConstantValue::Kind::packed
                ? value
                : std::nullopt;
        }
        if (const auto provided = vhdl_provided_logic_call(expression)) {
            return evaluate_vhdl_provided_logic(expression, *provided);
        }
        if (const auto provided = vhdl_provided_logic_vector_call(expression)) {
            if (auto value
                = evaluate_vhdl_provided_logic_vector(expression, *provided)) {
                return value;
            }
        }
        // Named actuals bind by the formal positions typing decided
        // (vhdl_call_actuals_by_formal).
        return evaluate_vhdl_callable(expression);
    }

    /// The actual of each formal of a VHDL subprogram call, in the
    /// callee's formal order. Positional and named association alike bind
    /// by the formal position typing decided for each operand
    /// (resolved_formals; IEEE 1076-2008 6.5.7.1, 4.2.2.1), never by the
    /// written formal name: `h(y => 1, a => 2)` gives a the 2 (found
    /// F-BE-15). No value when a formal has no actual (a default is not
    /// evaluated here) or one formal has two.
    [[nodiscard]] static std::optional<std::vector<ExpressionId>>
    vhdl_call_actuals_by_formal(
        const vhdl::Expression& call, const std::size_t formal_count)
    {
        if (call.operands.size() != formal_count) {
            return std::nullopt;
        }
        const bool named = std::ranges::any_of(call.argument_names,
            [](const std::string& argument) { return !argument.empty(); });
        if (call.resolved_formals.size() != call.operands.size()) {
            if (named) {
                return std::nullopt;
            }
            return call.operands;
        }
        std::vector<ExpressionId> actuals(formal_count);
        for (std::size_t index { }; index < call.operands.size(); ++index) {
            const auto position = call.resolved_formals[index];
            if (position == vhdl::no_formal || position >= formal_count
                || actuals[position].valid()) {
                return std::nullopt;
            }
            actuals[position] = call.operands[index];
        }
        return actuals;
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_callable(const vhdl::Expression& expression)
    {
        const auto callable_id = callable_declaration(expression);
        if (!callable_id) {
            return std::nullopt;
        }
        return evaluate_vhdl_callable(expression, *callable_id);
    }

    /// A call nests as deep as the function recurses: each level runs on a
    /// stack segment with room for it, and the work budget ends a
    /// recursion that never returns.
    [[nodiscard]] std::optional<VhdlConstantValue> evaluate_vhdl_callable(
        const vhdl::Expression& expression, const DeclarationId callable_id)
    {
        return support::with_stack([&] {
            return evaluate_vhdl_callable_in_stack(expression, callable_id);
        });
    }

    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_callable_in_stack(
        const vhdl::Expression& expression, const DeclarationId callable_id)
    {
        if (!consume_constant_work_unit()) {
            return std::nullopt;
        }
        const auto callable = unit_.find_declaration(callable_id);
        // A foreign function's body is never executed (IEEE 1076-2019
        // 14.4.1, 20.4.2), so its result is not an elaboration value.
        if (!callable || callable->vhdl == nullptr
            || !callable->vhdl->callable
            || !callable->vhdl->callable->function
            || !callable->vhdl->callable->defined
            || callable->vhdl->callable->foreign) {
            return std::nullopt;
        }
        // An impure function is evaluated as well: the body executor reads
        // only its own frame, constants and generics, and fails on every
        // other object, file or procedure call, so a result it produces is
        // the one elaboration computes (IEEE 1076-2008 4.2.1, 14.4.2.1).
        const auto& declaration = *callable->vhdl;
        const auto& formals = declaration.callable->formals;
        const auto actuals
            = vhdl_call_actuals_by_formal(expression, formals.size());
        if (!actuals) {
            return std::nullopt;
        }
        std::vector<VhdlConstantValue> actual_values;
        actual_values.reserve(formals.size());
        for (const auto actual : *actuals) {
            const auto value = evaluate_vhdl_value(actual);
            if (!value) {
                return std::nullopt;
            }
            actual_values.push_back(*value);
        }
        // A pure function of a non-generic package computes its result from
        // its arguments alone, so every specialization shares it.
        std::string memo_key;
        const bool memo = initializer_memo_context_ != nullptr
            && binding_ == nullptr && declaration.callable->pure
            && vhdl_package_callable(declaration)
            && vhdl_call_memo_key(callable_id, actual_values, memo_key);
        if (memo) {
            VhdlConstantValue cached;
            std::uint64_t work_delta { };
            if (initializer_memo_context_->find_call(
                    unit_.design(), memo_key, cached, work_delta)
                && consume_constant_work_unit(work_delta)) {
                return cached;
            }
            // Otherwise run the body: it consumes the same partial work and
            // fails at the same point when the budget runs out.
        }
        const auto work_before = constant_work_units_;
        const auto hierarchy_reads_before = hierarchy_reads_;
        auto result = execute_vhdl_callable(
            callable_id, declaration, std::move(actual_values));
        if (memo && result && hierarchy_reads_ == hierarchy_reads_before) {
            initializer_memo_context_->insert_call(unit_.design(),
                std::move(memo_key), *result,
                constant_work_units_ - work_before);
        }
        return result;
    }

    /// Whether `declaration` belongs to a package (declaration or body)
    /// that has no generics.
    [[nodiscard]] bool vhdl_package_callable(
        const vhdl::Declaration& declaration) const
    {
        const auto& scopes = unit_.design().semantics.scopes();
        const auto scope = declaration.scope;
        if (!scope.valid() || scope.value() >= scopes.size()
            || scopes[scope.value()].id != scope) {
            return false;
        }
        const auto owner = unit_.design().find_unit(
            scopes[scope.value()].unit);
        if (!owner || owner->vhdl == nullptr
            || owner->vhdl->kind != vhdl::UnitKind::package) {
            return false;
        }
        const auto generic_free = [&](const vhdl::Unit& unit) {
            return std::ranges::none_of(unit.declarations,
                [&](const DeclarationId id) {
                    const auto member = unit_.design().find_declaration(id);
                    if (!member || member->vhdl == nullptr) {
                        return true;
                    }
                    switch (member->vhdl->form) {
                    case vhdl::DeclarationForm::generic_constant:
                    case vhdl::DeclarationForm::generic_type:
                    case vhdl::DeclarationForm::generic_function:
                    case vhdl::DeclarationForm::generic_procedure:
                    case vhdl::DeclarationForm::generic_package:
                        return true;
                    default:
                        return false;
                    }
                });
        };
        if (!generic_free(*owner->vhdl)) {
            return false;
        }
        const auto primary = unit_.design().vhdl_primary_unit(*owner->vhdl);
        return !primary || *primary == nullptr || *primary == owner->vhdl
            || generic_free(**primary);
    }

    /// The call memo key: callable and argument values. Only integer and
    /// packed arguments are keyed.
    [[nodiscard]] static bool vhdl_call_memo_key(const DeclarationId callable,
        const std::span<const VhdlConstantValue> values, std::string& key)
    {
        key = std::to_string(callable.value());
        for (const auto& value : values) {
            if (value.kind == VhdlConstantValue::Kind::integer) {
                key += "|i" + std::to_string(value.integer);
            } else if (value.kind == VhdlConstantValue::Kind::packed) {
                key += "|p" + std::to_string(value.packed.left_bound) + ":"
                    + std::to_string(value.packed.right_bound) + ":"
                    + value.packed.bits;
            } else {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] std::optional<VhdlConstantValue> execute_vhdl_callable(
        const DeclarationId callable_id, const vhdl::Declaration& declaration,
        std::vector<VhdlConstantValue> actual_values)
    {
        const auto& formals = declaration.callable->formals;
        CallFrame frame;
        frame.callable = callable_id;
        for (std::size_t index { }; index < formals.size(); ++index) {
            if (actual_values[index].kind
                == VhdlConstantValue::Kind::integer) {
                frame.values.emplace(
                    formals[index], actual_values[index].integer);
            }
            frame.vhdl_values.emplace(
                formals[index], std::move(actual_values[index]));
        }
        call_frames_.push_back(std::move(frame));
        for (const auto formal_id : formals) {
            const auto formal = unit_.find_declaration(formal_id);
            if (!formal || formal->vhdl == nullptr) {
                call_frames_.pop_back();
                return std::nullopt;
            }
            if (!formal->vhdl->subtype) {
                continue;
            }
            auto value = call_frames_.back().vhdl_values.find(formal_id);
            if (value == call_frames_.back().vhdl_values.end()) {
                call_frames_.pop_back();
                return std::nullopt;
            }
            const auto effective_subtype
                = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                    *formal->vhdl->subtype, formal->vhdl->scope);
            if (!effective_subtype) {
                call_frames_.pop_back();
                return std::nullopt;
            }
            const auto coerced = vhdl_coerce_packed(
                value->second, *effective_subtype);
            if (!coerced) {
                call_frames_.pop_back();
                return std::nullopt;
            }
            value->second = *coerced;
        }
        for (const auto child : declaration.children) {
            if (std::ranges::find(formals, child) != formals.end()) {
                continue;
            }
            const auto local = unit_.find_declaration(child);
            if (!local || local->vhdl == nullptr
                || (local->vhdl->form != vhdl::DeclarationForm::variable
                    && local->vhdl->form
                        != vhdl::DeclarationForm::constant)) {
                continue;
            }
            VhdlConstantValue local_value;
            const auto subtype
                = vhdl_declaration_subtype(*local->vhdl);
            const auto effective_subtype = subtype
                ? CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                      *subtype, local->vhdl->scope)
                : std::nullopt;
            // Preserve declared-subtype validation if alias resolution is
            // unavailable in this specialized evaluator.
            const auto& local_subtype
                = effective_subtype ? effective_subtype : subtype;
            if (local->vhdl->initializer) {
                const auto initializer = unit_.find_expression(
                    *local->vhdl->initializer);
                auto initialized = local_subtype && initializer
                        && initializer->vhdl != nullptr
                        && initializer->vhdl->kind
                            == vhdl::ExpressionKind::aggregate
                    ? evaluate_vhdl_aggregate(
                          *local->vhdl->initializer, *local_subtype)
                    : evaluate_vhdl_value(*local->vhdl->initializer);
                if (!initialized) {
                    call_frames_.pop_back();
                    return std::nullopt;
                }
                if (local_subtype) {
                    const auto coerced = vhdl_coerce_value(
                        std::move(*initialized), *local_subtype);
                    if (!coerced) {
                        call_frames_.pop_back();
                        return std::nullopt;
                    }
                    local_value = *coerced;
                } else {
                    local_value = std::move(*initialized);
                }
            } else if (local_subtype
                && vhdl_native_logic_vector(*local_subtype)) {
                // The default value is the element type's leftmost value in
                // every element: 'U' for STD_ULOGIC, '0' for BIT (IEEE
                // 1076-2019 6.4.2.3, 5.3.2.2).
                const auto bounds = vhdl_packed_bounds(*local_subtype);
                const auto width = bounds
                    ? vhdl_range_width(bounds->first, bounds->second)
                    : std::nullopt;
                if (!width || *width == 0U
                    || *width > maximum_systemverilog_constant_work_units
                    || !consume_constant_work_unit(*width)) {
                    call_frames_.pop_back();
                    return std::nullopt;
                }
                const auto* native = vhdl_native_type_of(
                    unit_, local_subtype->type_mark.target);
                local_value = vhdl_packed_value(std::string(*width,
                        vhdl_native_domain(*native) == VhdlNativeDomain::bit2
                            ? '0'
                            : 'U'),
                    bounds->first, bounds->second);
            } else if (local_subtype
                && vhdl_array_element_subtype(*local_subtype)) {
                const auto initialized = vhdl_array_value(*local_subtype);
                if (!initialized) {
                    call_frames_.pop_back();
                    return std::nullopt;
                }
                local_value = *initialized;
            } else if (local_subtype
                && vhdl_record_definition(*local_subtype) != nullptr) {
                if (auto initialized = vhdl_default_record_value(
                        *local_subtype)) {
                    local_value = std::move(*initialized);
                }
            }
            call_frames_.back().vhdl_values.insert_or_assign(
                child, std::move(local_value));
            const auto& stored
                = call_frames_.back().vhdl_values.at(child);
            if (stored.kind == VhdlConstantValue::Kind::integer) {
                call_frames_.back().values.insert_or_assign(
                    child, stored.integer);
            }
        }
        auto flow = StatementFlow::normal;
        for (const auto statement : declaration.statements) {
            flow = execute_vhdl_typed_statement(statement);
            if (flow != StatementFlow::normal) {
                break;
            }
        }
        auto result = flow == StatementFlow::returned
                && call_frames_.back().vhdl_result
            ? call_frames_.back().vhdl_result
            : std::nullopt;
        if (result && declaration.callable->return_type) {
            auto cached = vhdl_callable_return_subtypes_.find(callable_id);
            if (cached == vhdl_callable_return_subtypes_.end()) {
                cached = vhdl_callable_return_subtypes_.emplace(
                    callable_id,
                    CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                        *declaration.callable->return_type,
                        declaration.scope)).first;
            }
            if (!cached->second) {
                result.reset();
            } else {
                result = vhdl_coerce_callable_return(
                    std::move(*result), *cached->second);
            }
        }
        call_frames_.pop_back();
        return result;
    }

    /// The default value of a record: each element's leftmost value
    /// (IEEE 1076-2008 6.4.2.3); nullopt when an element has none here.
    [[nodiscard]] std::optional<VhdlConstantValue> vhdl_default_record_value(
        const vhdl::SubtypeIndication& subtype)
    {
        const auto* record = vhdl_record_definition(subtype);
        const auto owner = record != nullptr
            ? unit_.find_declaration(record->declaration)
            : std::nullopt;
        if (record == nullptr || !owner || owner->vhdl == nullptr) {
            return std::nullopt;
        }
        VhdlConstantValue result;
        result.kind = VhdlConstantValue::Kind::record;
        result.record_type = record->id;
        for (const auto& element : record->record_elements) {
            const auto effective = CompiledDesignResolver { unit_ }
                                       .effective_vhdl_subtype(
                                           element.subtype,
                                           owner->vhdl->scope)
                                       .value_or(element.subtype);
            if (vhdl_record_definition(effective) != nullptr) {
                auto nested = vhdl_default_record_value(effective);
                if (!nested) {
                    return std::nullopt;
                }
                result.elements.push_back(std::move(*nested));
            } else if (vhdl_array_element_subtype(effective)) {
                auto array = vhdl_array_value(effective);
                if (!array) {
                    return std::nullopt;
                }
                result.elements.push_back(std::move(*array));
            } else if (effective.domain == vhdl::ValueDomain::integer) {
                const auto range = std::ranges::find_if(effective.constraints,
                    [](const vhdl::RangeConstraint& constraint) {
                        return constraint.kind
                            == vhdl::RangeKind::discrete;
                    });
                const auto left = range != effective.constraints.end()
                    ? (range->left ? range->left
                            : range->left_expression
                            ? evaluate(*range->left_expression)
                            : std::nullopt)
                    : std::optional<std::int64_t> {
                          unit_.design().vhdl_wide_integer()
                              ? std::numeric_limits<std::int64_t>::min()
                              : static_cast<std::int64_t>(
                                    std::numeric_limits<std::int32_t>::min()) };
                if (!left) {
                    return std::nullopt;
                }
                result.elements.push_back(vhdl_integer_value(*left));
            } else {
                return std::nullopt;
            }
        }
        return result;
    }

    /// `v.e.f := x` for a record variable of this frame (IEEE 1076-2008
    /// 10.6.2.1): a read-modify-write of the variable's value.
    [[nodiscard]] bool assign_vhdl_record_element(
        const vhdl::Expression& target, const VhdlConstantValue& value)
    {
        // A target typing stored no result for selects no element (gate BD2
        // K3: never found by its spelling).
        if (!target.referenced_name
            || (!target.referenced_name->analyzed
                && !target.referenced_name->selected)) {
            unstored_record_element(
                "specialization::assign_vhdl_record_element", target);
            return false;
        }
        const std::string_view text { target.text };
        const auto dot = text.find('.');
        // The object the target starts with, as analysis selected it.
        const auto root = target.referenced_name->selected;
        if (!root || call_frames_.empty() || dot == std::string_view::npos) {
            return false;
        }
        const auto found = call_frames_.back().vhdl_values.find(*root);
        if (found == call_frames_.back().vhdl_values.end()) {
            return false;
        }
        auto updated = found->second;
        auto* current = &updated;
        const auto remaining = text.substr(dot + 1U);
        // Each suffix selects the element typing found by its lexical
        // identity (15.4, 8.3: Name::element_positions).
        const auto& positions = target.referenced_name->element_positions;
        if (positions.empty()
            || positions.size()
                != static_cast<std::size_t>(std::ranges::count(remaining, '.'))
                    + 1U) {
            return false;
        }
        for (const auto position : positions) {
            const auto type = current->kind == VhdlConstantValue::Kind::record
                ? unit_.find_type(current->record_type)
                : std::nullopt;
            if (!type || type->vhdl == nullptr
                || type->vhdl->record_elements.size() != current->elements.size()
                || position >= current->elements.size()) {
                return false;
            }
            current = &current->elements[position];
        }
        *current = value;
        return assign_vhdl_name(*root, std::move(updated));
    }

    [[nodiscard]] bool assign_vhdl_name(
        const DeclarationId declaration, VhdlConstantValue value)
    {
        // Only the active call's formals and locals are writable; an
        // object declared outside it (an impure function's shared
        // variable) has elaboration state this evaluator does not own.
        if (call_frames_.empty()
            || value.kind == VhdlConstantValue::Kind::invalid
            || !call_frames_.back().vhdl_values.contains(declaration)) {
            return false;
        }
        const auto integer = value.kind == VhdlConstantValue::Kind::integer
            ? std::optional { value.integer }
            : std::nullopt;
        call_frames_.back().vhdl_values.insert_or_assign(
            declaration, std::move(value));
        if (integer) {
            call_frames_.back().values.insert_or_assign(
                declaration, *integer);
        }
        return true;
    }

    [[nodiscard]] std::optional<std::size_t> vhdl_array_offset(
        const VhdlConstantValue& array, const std::int64_t index) const
    {
        if (array.kind != VhdlConstantValue::Kind::array) {
            return std::nullopt;
        }
        const auto descending = array.boolean_array_element
            ? array.array_descending
            : array.array_left >= array.array_right;
        const auto offset = descending
            ? checked_subtract(array.array_left, index)
            : checked_subtract(index, array.array_left);
        if (!offset || *offset < 0
            || static_cast<std::uint64_t>(*offset)
                >= array.elements.size()) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(*offset);
    }

    [[nodiscard]] bool assign_vhdl_lvalue(
        const ExpressionId target_id, VhdlConstantValue value)
    {
        const auto target = unit_.find_expression(target_id);
        if (!target || target->vhdl == nullptr || call_frames_.empty()) {
            return false;
        }
        const auto& expression = *target->vhdl;
        if (expression.kind == vhdl::ExpressionKind::name
            && expression.text.find('.') != std::string::npos) {
            if (assign_vhdl_record_element(expression, value)) {
                return true;
            }
        }
        if (expression.kind == vhdl::ExpressionKind::name) {
            if (!expression.referenced_name
                || !expression.referenced_name->selected) {
                return false;
            }
            const auto declaration
                = *expression.referenced_name->selected;
            const auto local = unit_.find_declaration(declaration);
            if (!local || local->vhdl == nullptr) {
                return false;
            }
            const auto subtype = vhdl_declaration_subtype(*local->vhdl);
            if (subtype) {
                auto coerced = vhdl_coerce_value(
                    std::move(value), *subtype);
                if (!coerced) {
                    return false;
                }
                value = std::move(*coerced);
            }
            return assign_vhdl_name(declaration, std::move(value));
        }
        if (expression.kind == vhdl::ExpressionKind::index
            && expression.operands.size() == 2U) {
            const auto index = vhdl_integer_expression(
                expression.operands.back());
            if (!index) {
                return false;
            }

            const auto base_expression = unit_.find_expression(
                expression.operands.front());
            if (base_expression && base_expression->vhdl != nullptr
                && base_expression->vhdl->kind
                    == vhdl::ExpressionKind::name
                && base_expression->vhdl->referenced_name
                && base_expression->vhdl->referenced_name->selected) {
                const auto declaration_id
                    = *base_expression->vhdl->referenced_name->selected;
                const auto local = unit_.find_declaration(declaration_id);
                const auto callable = unit_.find_declaration(
                    call_frames_.back().callable);
                const auto local_subtype = local && local->vhdl != nullptr
                    ? vhdl_declaration_subtype(*local->vhdl)
                    : std::nullopt;
                const auto integer_element_subtype = local_subtype
                    ? vhdl_effective_integer_array_element_subtype(
                          *local_subtype)
                    : std::nullopt;
                const bool is_local_array
                    = local && local->vhdl != nullptr
                    && local->vhdl->form
                        == vhdl::DeclarationForm::variable
                    && callable
                    && callable->vhdl != nullptr
                    && std::ranges::find(
                           callable->vhdl->children, declaration_id)
                        != callable->vhdl->children.end();
                if (is_local_array) {
                    auto stored = call_frames_.back().vhdl_values.find(
                        declaration_id);
                    if (stored == call_frames_.back().vhdl_values.end()
                        || stored->second.kind
                            != VhdlConstantValue::Kind::array) {
                        return false;
                    }
                    const auto& element_subtype
                        = *stored->second.array_element_subtype;
                    if (integer_element_subtype
                        && !vhdl_same_integer_array_element_subtype(
                            *integer_element_subtype,
                            element_subtype)) {
                        return false;
                    }
                    const auto offset = vhdl_array_offset(
                        stored->second, *index);
                    if (!offset) {
                        return false;
                    }
                    auto element = vhdl_coerce_packed(
                        std::move(value), element_subtype);
                    const auto expected_kind = integer_element_subtype
                        ? VhdlConstantValue::Kind::integer
                        : VhdlConstantValue::Kind::packed;
                    if (!element || element->kind != expected_kind) {
                        return false;
                    }
                    const auto work = integer_element_subtype
                        ? sizeof(std::int64_t)
                        : element->packed.bits.size();
                    if (!consume_constant_work_unit(work)) {
                        return false;
                    }
                    stored->second.elements[*offset] = std::move(*element);
                    return true;
                }
            }

            const auto base = evaluate_vhdl_value(
                expression.operands.front());
            if (!base) {
                return false;
            }
            auto updated = *base;
            if (updated.kind == VhdlConstantValue::Kind::array) {
                const auto offset = vhdl_array_offset(updated, *index);
                auto element = vhdl_coerce_packed(
                    std::move(value), *updated.array_element_subtype);
                if (!offset || !element
                    || !consume_constant_work_unit(
                        static_cast<std::uint64_t>(
                            updated.elements.size())
                            * sizeof(VhdlConstantValue))) {
                    return false;
                }
                updated.elements[*offset] = std::move(*element);
            } else if (updated.kind
                    == VhdlConstantValue::Kind::packed) {
                const auto offset = vhdl_bit_offset(
                    updated.packed, *index);
                if (!offset
                    || value.kind != VhdlConstantValue::Kind::packed
                    || value.packed.bits.size() != 1U
                    || !vhdl_known_bits(value.packed.bits)
                    || !consume_constant_work_unit(
                        updated.packed.bits.size())) {
                    return false;
                }
                updated.packed.bits[*offset] = value.packed.bits.front();
            } else {
                return false;
            }
            return assign_vhdl_lvalue(
                expression.operands.front(), std::move(updated));
        }
        if (expression.kind == vhdl::ExpressionKind::slice
            && expression.operands.size() == 3U) {
            const auto base = evaluate_vhdl_value(
                expression.operands.front());
            const auto left = vhdl_integer_expression(
                expression.operands[1U]);
            const auto right = vhdl_integer_expression(
                expression.operands[2U]);
            const auto width = left && right
                ? vhdl_range_width(*left, *right)
                : std::nullopt;
            if (!base || base->kind != VhdlConstantValue::Kind::packed
                || !left || !right || !width
                || value.kind != VhdlConstantValue::Kind::packed
                || value.packed.bits.size() != *width
                || !vhdl_known_bits(value.packed.bits)
                || !consume_constant_work_unit(
                    base->packed.bits.size())) {
                return false;
            }
            auto updated = *base;
            auto index = *left;
            for (std::size_t offset { }; offset < *width; ++offset) {
                const auto destination = vhdl_bit_offset(
                    updated.packed, index);
                if (!destination) {
                    return false;
                }
                updated.packed.bits[*destination]
                    = value.packed.bits[offset];
                if (offset + 1U < *width) {
                    const auto next = *left >= *right
                  ? checked_subtract(index, 1)
                          : checked_add(index, 1);
                    if (!next) {
                        return false;
                    }
                    index = *next;
                }
            }
            return assign_vhdl_lvalue(
                expression.operands.front(), std::move(updated));
        }
        return false;
    }

    [[nodiscard]] StatementFlow execute_vhdl_typed_sequence(
        const std::span<const StatementId> statements)
    {
        for (const auto statement : statements) {
            const auto flow = execute_vhdl_typed_statement(statement);
            if (flow != StatementFlow::normal) {
                return flow;
            }
        }
        return StatementFlow::normal;
    }

    [[nodiscard]] StatementFlow execute_vhdl_typed_statement(
        const StatementId statement_id)
    {
        return execute_vhdl_typed_statement_record(statement_id);
    }

    [[nodiscard]] StatementFlow execute_vhdl_typed_statement_record(
        const StatementId statement_id)
    {
        const auto view = unit_.find_statement(statement_id);
        if (!view || view->vhdl == nullptr || call_frames_.empty()) {
            return StatementFlow::failed;
        }
        const auto& statement = *view->vhdl;
        const auto fail = [] {
            return StatementFlow::failed;
        };
        switch (statement.kind) {
        case vhdl::StatementKind::block:
            return execute_vhdl_typed_sequence(statement.statements);
        case vhdl::StatementKind::conditional: {
            if (!statement.condition) {
                return fail();
            }
            const auto condition = vhdl_condition_expression(
                *statement.condition);
            if (!condition) {
                return fail();
            }
            return *condition != 0
                ? execute_vhdl_typed_sequence(statement.statements)
                : execute_vhdl_typed_sequence(statement.else_statements);
        }
        case vhdl::StatementKind::selection: {
            if (!statement.condition || statement.alternatives.empty()) {
                return fail();
            }
            // An array selector matches a choice of the same length and
            // elements only (IEEE 1076-2008 10.9).
            const auto array_selector = evaluate_vhdl_value(
                *statement.condition);
            const auto* packed_selector = array_selector
                    && array_selector->kind == VhdlConstantValue::Kind::packed
                ? &array_selector->packed
                : nullptr;
            // A matching case statement (10.9) selects by the predefined
            // "?=" of its one-dimensional array of BIT or STD_ULOGIC; a
            // scalar selector is left to run time.
            if (statement.matching_case && packed_selector == nullptr) {
                return fail();
            }
            const auto selector = packed_selector != nullptr
                ? std::optional<std::int64_t> { 0 }
                : vhdl_integer_expression(*statement.condition);
            if (!selector) {
                return fail();
            }
            const auto choice_matches = [&](const ExpressionId choice)
                -> std::optional<bool> {
                if (packed_selector != nullptr) {
                    const auto value = evaluate_vhdl_value(choice);
                    if (!value || value->kind != VhdlConstantValue::Kind::packed) {
                        return std::nullopt;
                    }
                    return statement.matching_case
                        ? vhdl_matching_choice(
                              packed_selector->bits, value->packed.bits)
                        : std::optional {
                              value->packed.bits == packed_selector->bits };
                }
                const auto value = vhdl_integer_expression(choice);
                return value ? std::optional { *value == *selector }
                             : std::nullopt;
            };
            const vhdl::CaseAlternative* matched = nullptr;
            const vhdl::CaseAlternative* default_alternative = nullptr;
            for (const auto& alternative : statement.alternatives) {
                if (!consume_constant_work_unit()) {
                    return fail();
                }
                if (alternative.is_default) {
                    if (default_alternative != nullptr
                        || !alternative.choices.empty()) {
                        return fail();
                    }
                    default_alternative = &alternative;
                    continue;
                }
                if (alternative.choices.empty()) {
                    return fail();
                }
                for (const auto choice : alternative.choices) {
                    if (!consume_constant_work_unit()) {
                        return fail();
                    }
                    const auto matches = choice_matches(choice);
                    if (!matches) {
                        return fail();
                    }
                    if (!*matches) {
                        continue;
                    }
                    if (matched != nullptr) {
                        return fail();
                    }
                    matched = &alternative;
                }
            }
            if (matched != nullptr) {
                return execute_vhdl_typed_sequence(matched->statements);
            }
            if (default_alternative != nullptr) {
                return execute_vhdl_typed_sequence(
                    default_alternative->statements);
            }
            return fail();
        }
        case vhdl::StatementKind::variable_assignment: {
            if (!statement.target || !statement.value) {
                return fail();
            }
            const auto source = unit_.find_expression(*statement.value);
            const bool aggregate_source = source && source->vhdl != nullptr
                && source->vhdl->kind == vhdl::ExpressionKind::aggregate;
            const auto target_subtype = aggregate_source
                ? vhdl_lvalue_subtype(*statement.target)
                : std::nullopt;
            auto value = aggregate_source && target_subtype
                ? evaluate_vhdl_aggregate(
                      *statement.value, *target_subtype)
                : evaluate_vhdl_value(*statement.value);
            if (!value) {
                return fail();
            }
            const auto assigned = assign_vhdl_lvalue(
                *statement.target, std::move(*value));
            if (!assigned) {
                return fail();
            }
            return StatementFlow::normal;
        }
        case vhdl::StatementKind::loop: {
            if (!statement.loop_initial || !statement.loop_limit
                || !statement.nested_scope
                || statement.declarations.size() != 1U) {
                return fail();
            }
            const auto initial = vhdl_integer_expression(
                *statement.loop_initial);
            const auto limit = vhdl_integer_expression(
                *statement.loop_limit);
            if (!initial) {
                return fail();
            }
            if (!limit) {
                return fail();
            }
            const auto parameter = statement.declarations.front();
            const auto declaration = unit_.find_declaration(parameter);
            if (!declaration
                || declaration->vhdl == nullptr
                || declaration->vhdl->form
                    != vhdl::DeclarationForm::constant
                || !support::equal_ignoring_ascii_case(
                    declaration->vhdl->name, statement.loop_variable)) {
                return fail();
            }
            if ((!statement.loop_descending && *initial > *limit)
                || (statement.loop_descending && *initial < *limit)) {
                return StatementFlow::normal;
            }
            auto value = *initial;
            while (true) {
                if (!consume_constant_work_unit()) {
                    call_frames_.back().vhdl_values.erase(parameter);
                    call_frames_.back().values.erase(parameter);
                    return fail();
                }
                call_frames_.back().vhdl_values.insert_or_assign(
                    parameter, vhdl_integer_value(value));
                call_frames_.back().values.insert_or_assign(parameter, value);
                const auto flow = execute_vhdl_typed_sequence(
                    statement.statements);
                if (flow == StatementFlow::failed
                    || flow == StatementFlow::returned) {
                    call_frames_.back().vhdl_values.erase(parameter);
                    call_frames_.back().values.erase(parameter);
                    return flow;
                }
                if (value == *limit) {
                    call_frames_.back().vhdl_values.erase(parameter);
                    call_frames_.back().values.erase(parameter);
                    return StatementFlow::normal;
                }
                const auto next = statement.loop_descending
                    ? checked_subtract(value, 1)
                    : checked_add(value, 1);
                if (!next) {
                    call_frames_.back().vhdl_values.erase(parameter);
                    call_frames_.back().values.erase(parameter);
                    return fail();
                }
                value = *next;
            }
        }
        case vhdl::StatementKind::return_statement: {
            if (!statement.value) {
                return fail();
            }
            std::optional<VhdlConstantValue> value;
            const auto result_expression = unit_.find_expression(
                *statement.value);
            const auto callable = unit_.find_declaration(
                call_frames_.back().callable);
            if (result_expression && result_expression->vhdl != nullptr
                && result_expression->vhdl->kind
                    == vhdl::ExpressionKind::aggregate
                && callable && callable->vhdl != nullptr
                && callable->vhdl->callable
                && callable->vhdl->callable->return_type) {
                const auto result_subtype
                    = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                        *callable->vhdl->callable->return_type,
                        callable->vhdl->scope);
                if (result_subtype) {
                    value = evaluate_vhdl_aggregate(
                        *statement.value, *result_subtype);
                }
            }
            if (!value) {
                value = evaluate_vhdl_value(*statement.value);
            }
            if (!value) {
                return fail();
            }
            call_frames_.back().vhdl_result = std::move(*value);
            return StatementFlow::returned;
        }
        case vhdl::StatementKind::null_statement:
            return StatementFlow::normal;
        default:
            return fail();
        }
    }

    [[nodiscard]] std::optional<std::int64_t>
    coerce_systemverilog_value(const DeclarationId declaration,
        const std::optional<std::int64_t> value)
    {
        if (!value) {
            return std::nullopt;
        }
        const auto view = unit_.find_declaration(declaration);
        if (!view || view->systemverilog == nullptr
            || !view->systemverilog->type) {
            return value;
        }
        const auto& type = *view->systemverilog->type;
        // An implicitly typed parameter takes the type of its final value
        // (IEEE 1800-2017 6.20.2); its identity is already that value.
        if (type.implicit && !type.packed_range) {
            return value;
        }
        auto width = type.executable_width;
        if (!width && type.packed_range) {
            const auto boundary = [&](const std::optional<std::int64_t> folded,
                                      const std::optional<ExpressionId> residual)
                -> std::optional<std::int64_t> {
                if (folded) {
                    return folded;
                }
                return residual ? evaluate(*residual) : std::nullopt;
            };
            const auto left = boundary(type.packed_range->left,
                type.packed_range->left_expression);
            const auto right = boundary(type.packed_range->right,
                type.packed_range->right_expression);
            if (left && right) {
                const auto distance = support::index_distance(*left, *right);
                if (distance < std::numeric_limits<std::uint64_t>::max()) {
                    width = distance + 1U;
                }
            }
        }
        if (!width) {
            return value;
        }
        if (*width == 0U) {
            return value;
        }
        const auto is_signed = type.signed_value;
        if (*width > 64U) {
            return is_signed || *value >= 0
                ? value
                : std::nullopt;
        }
        auto bits = static_cast<std::uint64_t>(*value);
        if (*width < 64U) {
            bits &= (std::uint64_t { 1U } << *width) - 1U;
        }
        return signed_bits(
            bits, static_cast<std::size_t>(*width), is_signed);
    }

    // Gate BD D6': a lookup by spelling in a unit compile-time analysis
    // resolved found nothing stored; count it for the census.
    void note_unstored_spelling(const std::string_view site,
        const std::string_view text, const ScopeId scope) const
    {
        if (CompiledDesignResolver { unit_ }.vhdl_scope_analyzed(scope)) {
            note_vhdl_unstored_reference(site, text, scope);
        }
    }

    // As above for a name analysis may have stored or exempted (BD2 R1/R2).
    void note_unstored_name(const std::string_view site,
        const vhdl::Name& name, const ScopeId scope) const
    {
        if (CompiledDesignResolver { unit_ }.vhdl_scope_analyzed(scope)) {
            note_vhdl_unstored_name(site, name, scope);
        }
    }

    // The declaration of `kind` an expression names: it depends only on the
    // unit, so loop bodies and instances of one specialization resolve it
    // once.
    [[nodiscard]] std::optional<DeclarationId> named_declaration(
        const detail::ResolutionMemo::NamedDeclaration kind,
        const ExpressionId expression,
        const CompiledDeclarationPredicate& predicate) const
    {
        auto& memo = unit_.resolution_memo();
        const auto key = detail::ResolutionMemo::named_key(kind, expression);
        {
            detail::SharedCacheLock lock { memo.mutex };
            if (const auto found = memo.named_declarations.find(key);
                found != memo.named_declarations.end()) {
                return found->second;
            }
        }
        const auto declaration
            = resolve_vhdl_expression_declaration(expression, predicate);
        detail::SharedCacheLock lock { memo.mutex };
        memo.named_declarations.emplace(key, declaration);
        return declaration;
    }

    [[nodiscard]] bool character_literal_fits_context(
        const vhdl::Expression& expression,
        const DeclarationId declaration) const
    {
        return CompiledDesignResolver { unit_ }
            .vhdl_character_literal_fits_context(expression, declaration);
    }

    [[nodiscard]] std::optional<DeclarationId>
    resolve_vhdl_expression_declaration(const ExpressionId expression,
        const CompiledDeclarationPredicate& predicate) const
    {
        const auto resolution = CompiledDesignResolver { unit_ }
                                    .resolve_expression_name(
                                        expression, predicate);
        const auto view = unit_.find_expression(expression);
        if (const auto unique = resolution.unique()) {
            return view && view->vhdl != nullptr
                    && !character_literal_fits_context(*view->vhdl, *unique)
                ? std::nullopt
                : std::optional { *unique };
        }
        if (!view || view->vhdl == nullptr) {
            return std::nullopt;
        }
        if (view->vhdl->referenced_name
            && view->vhdl->referenced_name->selected) {
            const auto selected
                = *view->vhdl->referenced_name->selected;
            const auto declaration = unit_.find_declaration(selected);
            if (declaration && (!predicate || predicate(*declaration))
                && character_literal_fits_context(*view->vhdl, selected)) {
                return selected;
            }
        }
        if (!view->vhdl->referenced_name && view->vhdl->resolved_declaration) {
            // A literal or name 12.5 resolved to a declaration (9.3.2): the
            // stored selection, not a lookup of its spelling.
            const auto stored = *view->vhdl->resolved_declaration;
            const auto declaration = unit_.find_declaration(stored);
            if (declaration && (!predicate || predicate(*declaration))
                && character_literal_fits_context(*view->vhdl, stored)) {
                return stored;
            }
        }
        // Nothing else is stored: a node without a Name (a literal, 9.3.2; a
        // STANDARD literal, function or unit 12.5 typed; a conditional
        // expression `?:`, 9.3.8) names no declaration of the design beyond
        // resolved_declaration, and a Name's whole 12.3 result (including a
        // configuration block's names, 3.4.2) is what analysis stored, read
        // by resolve_expression_name above. No spelling is looked up (gate
        // BD2 K3): a name analysis did not resolve names nothing.
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DeclarationId> find_actual_declaration(
        const std::string_view name, const ScopeId use_scope,
        const bool systemverilog,
        const std::uint64_t source_order = 0U) const
    {
        const CompiledDesignResolver resolver { unit_ };
        if (systemverilog) {
            const CompiledDeclarationPredicate actual = [](const auto& view) {
                return view.systemverilog != nullptr
                    && systemverilog_actual_form(
                        view.systemverilog->form);
            };
            return resolver.resolve_systemverilog(
                name, use_scope, actual, false, std::nullopt, source_order)
                .unique();
        }
        note_unstored_spelling(
            "specialization::find_actual_declaration", name, use_scope);
        vhdl::Name reference;
        reference.spelling = std::string { name };
        reference.canonical = reference.spelling;
        const CompiledDeclarationPredicate actual = [](const auto& view) {
            return view.vhdl != nullptr
                && vhdl::is_generic_formal(view.vhdl->form);
        };
        return resolver.resolve_vhdl(reference, use_scope, actual).unique();
    }

    [[nodiscard]] std::optional<DeclarationId>
    find_systemverilog_package_declaration(
        const std::string_view name, const ScopeId lookup_scope,
        const std::uint64_t source_order = 0U) const
    {
        return CompiledDesignResolver { unit_ }
            .resolve_systemverilog_constant(
                name, lookup_scope, false, source_order)
            .unique();
    }

    [[nodiscard]] std::optional<bool>
    evaluate_systemverilog_unbounded_declaration(
        const DeclarationId declaration)
    {
        if (!active_unbounded_declarations_.insert(declaration).second) {
            return std::nullopt;
        }
        const auto finish = [&](const std::optional<bool> result) {
            active_unbounded_declarations_.erase(declaration);
            return result;
        };
        const auto& actuals = unit_.specialization().actual_identities;
        const auto actual = std::ranges::find(actuals, declaration,
            &SpecializedHirActualIdentity::declaration);
        if (actual != actuals.end()) {
            if (const auto unbounded
                = systemverilog_unbounded_identity(actual->identity)) {
                return finish(unbounded);
            }
            if (actual->actual_expression) {
                return finish(evaluate_systemverilog_unbounded_expression(
                    *actual->actual_expression));
            }
            if (actual->actual_declaration) {
                return finish(evaluate_systemverilog_unbounded_declaration(
                    *actual->actual_declaration));
            }
            return finish(std::nullopt);
        }
        const auto view = unit_.find_declaration(declaration);
        if (!view || view->systemverilog == nullptr) {
            return finish(std::nullopt);
        }
        const auto form = view->systemverilog->form;
        const auto constant = form == sv::DeclarationForm::parameter
            || form == sv::DeclarationForm::local_parameter
            || form == sv::DeclarationForm::enumeration_literal;
        if (constant && view->systemverilog->initializer) {
            return finish(evaluate_systemverilog_unbounded_expression(
                *view->systemverilog->initializer));
        }
        return finish(evaluate_declaration(declaration)
                ? std::optional<bool> { false }
                : std::nullopt);
    }

    [[nodiscard]] std::optional<bool>
    evaluate_systemverilog_unbounded_expression(
        const ExpressionId expression)
    {
        if (!active_unbounded_expressions_.insert(expression).second) {
            return std::nullopt;
        }
        const auto finish = [&](const std::optional<bool> result) {
            active_unbounded_expressions_.erase(expression);
            return result;
        };
        const auto view = unit_.find_expression(expression);
        if (!view || view->systemverilog == nullptr) {
            return finish(std::nullopt);
        }
        const auto& record = *view->systemverilog;
        if (record.kind == sv::ExpressionKind::name) {
            if (normalized_token(record.text) == "$") {
                return finish(true);
            }
            if (record.referenced_name
                && record.referenced_name->selected) {
                return finish(
                    evaluate_systemverilog_unbounded_declaration(
                        *record.referenced_name->selected));
            }
            const auto source_order = record.referenced_name
                ? record.referenced_name->source_order
                : 0U;
            if (const auto declaration = find_actual_declaration(
                    record.text, record.scope, true, source_order)) {
                return finish(
                    evaluate_systemverilog_unbounded_declaration(
                        *declaration));
            }
            if (const auto declaration
                = find_systemverilog_package_declaration(
                    record.text, record.scope, source_order)) {
                return finish(
                    evaluate_systemverilog_unbounded_declaration(
                        *declaration));
            }
        }
        if (evaluate(expression) || evaluate_string(expression)
            || canonical_systemverilog_bits(expression)) {
            return finish(false);
        }
        return finish(std::nullopt);
    }

    [[nodiscard]] std::optional<std::int64_t>
    evaluate_vhdl_enumeration_literal(
        const vhdl::SubtypeIndication& subtype,
        const ExpressionId expression) const
    {
        const auto candidate = unit_.find_expression(expression);
        if (!candidate || candidate->vhdl == nullptr
            || (candidate->vhdl->kind != vhdl::ExpressionKind::name
                && candidate->vhdl->kind
                    != vhdl::ExpressionKind::logic_literal)) {
            return std::nullopt;
        }
        const auto spelling = std::string_view { candidate->vhdl->text };
        const auto matches = [&](const std::string_view literal) {
            return spelling.starts_with('\'')
                ? spelling == literal
                : support::equal_ignoring_ascii_case(spelling, literal);
        };
        std::set<TypeId> visiting;
        const auto resolve = [&](const auto& self,
                                 const TypeId type_id)
            -> std::optional<std::int64_t> {
            if (!type_id.valid() || !visiting.insert(type_id).second) {
                return std::nullopt;
            }
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return std::nullopt;
            }
            const auto literal = std::ranges::find_if(
                type->vhdl->enumeration_literals,
                [&](const vhdl::EnumerationLiteral& value) {
                    return matches(value.spelling);
                });
            if (literal != type->vhdl->enumeration_literals.end()) {
                return static_cast<std::int64_t>(literal->ordinal);
            }
            return type->vhdl->base.type_mark.target.valid()
                ? self(self, type->vhdl->base.type_mark.target)
                : std::nullopt;
        };
        return resolve(resolve, subtype.type_mark.target);
    }

public:
    // Whether a VHDL expression is a value of STD_ULOGIC (16.7).
    [[nodiscard]] bool std_ulogic_expression(const ExpressionId id) const
    {
        return vhdl_std_ulogic_expression(id);
    }

    [[nodiscard]] std::optional<std::int64_t> evaluate_declaration(
        const DeclarationId declaration)
    {
        for (auto frame = call_frames_.rbegin();
            frame != call_frames_.rend(); ++frame) {
            if (const auto value = frame->values.find(declaration);
                value != frame->values.end()) {
                return value->second;
            }
            // A function's name inside its body is its result variable
            // (IEEE 1800-2017 13.4.1).
            if (frame->callable == declaration && frame->result) {
                return frame->result;
            }
        }
        ensure_actual(declaration);
        if (const auto actual = actuals_.find(declaration);
            actual != actuals_.end()) {
            if (actual->second) {
                return actual->second;
            }
            const auto mapped = actual_declarations_.find(declaration);
            return mapped == actual_declarations_.end()
                ? std::nullopt
                : evaluate_declaration(mapped->second);
        }
        if (call_frames_.empty() && declarations_.contains(declaration)) {
            const auto cached = declarations_.find(declaration);
            return cached->second;
        }
        if (!active_declarations_.insert(declaration).second) {
            return std::nullopt;
        }
        const auto view = unit_.find_declaration(declaration);
        std::optional<std::int64_t> result;
        if (view && view->systemverilog != nullptr) {
            const auto form = view->systemverilog->form;
            const auto constant
                = form == sv::DeclarationForm::parameter
                || form == sv::DeclarationForm::local_parameter
                || form == sv::DeclarationForm::enumeration_literal
                || (form == sv::DeclarationForm::variable
                    && view->systemverilog->array_local_parameter
                    && view->systemverilog->initializer);
            if (constant && view->systemverilog->initializer) {
                result = evaluate(*view->systemverilog->initializer);
                // The fill literal `'1` sets every bit of the declared type
                // (IEEE 1800-2017 5.7.1); the coercion below sizes it.
                const auto literal = unit_.find_expression(
                    *view->systemverilog->initializer);
                if (result && *result == 1 && literal
                    && literal->systemverilog != nullptr
                    && literal->systemverilog->unbased_unsized
                        == support::UnbasedUnsizedLiteral::one) {
                    result = -1;
                }
            } else if (constant) {
                result = parse_integral_identity(
                    view->systemverilog->name);
            }
            result = coerce_systemverilog_value(declaration, result);
        } else if (view && view->vhdl != nullptr
            && view->vhdl->form == vhdl::DeclarationForm::generate_parameter) {
            // A generate parameter's value is the elaborated iteration's
            // (11.8, 14.5.3): the occurrence binds its declaration.
            if (const auto hierarchy
                = hierarchy_declarations_.find(declaration.value());
                hierarchy != hierarchy_declarations_.end()) {
                ++hierarchy_reads_;
                result = hierarchy->second;
            }
        } else if (view && view->vhdl != nullptr) {
            const auto form = view->vhdl->form;
            const auto constant
                = form == vhdl::DeclarationForm::generic_constant
                || form == vhdl::DeclarationForm::constant
                || form == vhdl::DeclarationForm::enumeration_literal;
            if (form == vhdl::DeclarationForm::enumeration_literal
                && view->vhdl->subtype
                && view->vhdl->subtype->type_mark.target.valid()) {
                const auto type = unit_.find_type(
                    view->vhdl->subtype->type_mark.target);
                if (type && type->vhdl != nullptr) {
                    const auto literal = std::ranges::find(
                        type->vhdl->enumeration_literals, declaration,
                        &vhdl::EnumerationLiteral::declaration);
                    if (literal
                        != type->vhdl->enumeration_literals.end()) {
                        result = static_cast<std::int64_t>(
                            literal->ordinal);
                    }
                }
            }
            const auto value_expression = constant
                ? vhdl_value_expression(declaration, *view->vhdl)
                : std::nullopt;
            if (!result && value_expression) {
                result = vhdl_character_initializer(*value_expression);
                if (!result) {
                    result = evaluate(*value_expression);
                }
                if (!result && view->vhdl->subtype) {
                    result = evaluate_vhdl_enumeration_literal(
                        *view->vhdl->subtype, *value_expression);
                }
            } else if (!result && constant && !view->vhdl->initializer
                && view->vhdl->deferred && view->vhdl->completion) {
                result = evaluate_declaration(*view->vhdl->completion);
            } else if (!result && constant && !view->vhdl->initializer) {
                result = parse_integral_identity(view->vhdl->name);
            }
        }
        active_declarations_.erase(declaration);
        if (call_frames_.empty()) {
            declarations_.insert_or_assign(declaration, result);
        }
        return result;
    }

    [[nodiscard]] std::optional<std::string>
    evaluate_string_declaration(const DeclarationId declaration)
    {
        for (auto frame = call_frames_.rbegin();
            frame != call_frames_.rend(); ++frame) {
            if (const auto value = frame->string_values.find(declaration);
                value != frame->string_values.end()) {
                return value->second;
            }
            if (frame->callable == declaration && frame->string_result) {
                return frame->string_result;
            }
        }
        // A STRING generic whose actual was evaluated when the parent
        // region was elaborated (IEEE 1076-2019 14.4.2.1) has that value,
        // eight bits per character, most significant first.
        if (const auto* const actual
            = unit_.specialization().actual_identities.find(declaration);
            actual != nullptr && actual->vhdl_elaborated_bits
            && actual->vhdl_elaborated_subtype
            && actual->vhdl_elaborated_subtype->domain == vhdl::ValueDomain::string
            && actual->vhdl_elaborated_bits->size() % 8U == 0U
            && actual->vhdl_elaborated_bits->find_first_not_of("01")
                == std::string::npos) {
            const auto& bits = *actual->vhdl_elaborated_bits;
            std::string text;
            text.reserve(bits.size() / 8U);
            for (std::size_t offset { }; offset < bits.size(); offset += 8U) {
                unsigned value { };
                for (std::size_t bit { }; bit < 8U; ++bit) {
                    value = (value << 1U) | (bits[offset + bit] == '1' ? 1U : 0U);
                }
                text.push_back(static_cast<char>(value));
            }
            return text;
        }
        ensure_actual(declaration);
        if (const auto actual = string_actuals_.find(declaration);
            actual != string_actuals_.end()) {
            if (actual->second) {
                return actual->second;
            }
            // An actual naming a declaration has that declaration's value;
            // any other actual whose identity holds no string (the
            // formal's own default appended as a composite identity,
            // 6.5.6.2) is read through its value expression below.
            if (const auto mapped = actual_declarations_.find(declaration);
                mapped != actual_declarations_.end()) {
                return evaluate_string_declaration(mapped->second);
            }
        }
        if (call_frames_.empty()
            && string_declarations_.contains(declaration)) {
            const auto cached = string_declarations_.find(declaration);
            return cached->second;
        }
        if (!active_string_declarations_.insert(declaration).second) {
            return std::nullopt;
        }
        const auto view = unit_.find_declaration(declaration);
        std::optional<std::string> result;
        if (view && view->systemverilog != nullptr) {
            const auto form = view->systemverilog->form;
            const auto constant
                = form == sv::DeclarationForm::parameter
                || form == sv::DeclarationForm::local_parameter;
            if (constant && view->systemverilog->initializer) {
                result = evaluate_string(
                    *view->systemverilog->initializer);
            }
        } else if (view && view->vhdl != nullptr) {
            const auto form = view->vhdl->form;
            const auto constant
                = form == vhdl::DeclarationForm::generic_constant
                || form == vhdl::DeclarationForm::constant;
            const auto value_expression = constant
                ? vhdl_value_expression(declaration, *view->vhdl)
                : std::nullopt;
            if (value_expression) {
                result = evaluate_string(*value_expression);
            } else if (constant && !view->vhdl->initializer
                && view->vhdl->deferred && view->vhdl->completion) {
                result = evaluate_string_declaration(*view->vhdl->completion);
            }
        }
        active_string_declarations_.erase(declaration);
        if (call_frames_.empty()) {
            string_declarations_.insert_or_assign(declaration, result);
        }
        return result;
    }

private:

    /// The members of a packed structure or union type, or null. With
    /// `aggregate`, the type that names them (its class unit types them,
    /// semantic::SystemVerilogMemberType) is stored there.
    [[nodiscard]] const std::vector<sv::PackedMember>*
    systemverilog_packed_members(sv::TypeReference type,
        sv::TypeReference* const aggregate = nullptr) const
    {
        const CompiledDesignResolver resolver { unit_ };
        if (const auto effective
            = resolver.effective_systemverilog_type(type, unit_.scope())) {
            type = *effective;
        }
        // A type resolved in a class unit (8.25.1) names its typedefs
        // there: the resolver follows them.
        if (type.class_scope_unit) {
            type = resolver.underlying_systemverilog_type(type, unit_.scope())
                       .value_or(type);
        }
        auto definition = type.target.target.valid()
            ? unit_.find_type(type.target.target)
            : std::nullopt;
        // A typedef of a package type (`typedef pkg::S t;`) names that type
        // in the typedef's own scope.
        std::vector<std::uint32_t> visited_aliases;
        while (definition
             && definition->systemverilog != nullptr
             && definition->systemverilog->form == sv::TypeForm::alias) {
            const auto alias_key
                = definition->systemverilog->declaration.value();
            if (std::ranges::find(visited_aliases, alias_key)
                != visited_aliases.end()) {
                return nullptr;
            }
            visited_aliases.push_back(alias_key);
            const auto alias = unit_.find_declaration(
                definition->systemverilog->declaration);
            auto base = definition->systemverilog->base;
            if (const auto effective = CompiledDesignResolver { unit_ }
                    .effective_systemverilog_type(base,
                        alias && alias->systemverilog != nullptr
                            ? alias->systemverilog->scope
                            : unit_.scope())) {
                base = *effective;
            }
            definition = base.target.target.valid()
                ? unit_.find_type(base.target.target)
                : std::nullopt;
        }
        if (!definition || definition->systemverilog == nullptr
            || (definition->systemverilog->form
                    != sv::TypeForm::packed_structure
                && definition->systemverilog->form
                    != sv::TypeForm::packed_union)) {
            return nullptr;
        }
        if (aggregate != nullptr) {
            *aggregate = std::move(type);
        }
        return &definition->systemverilog->members;
    }

    /// The bit offset of `members[index]` of the packed aggregate
    /// `aggregate` names (systemverilog_packed_members): the analysis
    /// offset, or, for members typed in a class unit (8.25.1), the widths
    /// of the later members there (7.2.1); a union's members are at 0.
    [[nodiscard]] std::optional<std::uint64_t> systemverilog_member_lsb(
        const sv::TypeReference& aggregate,
        const std::vector<sv::PackedMember>& members,
        const std::size_t index)
    {
        if (!aggregate.class_scope_unit) {
            return members[index].lsb_offset;
        }
        const auto definition = aggregate.target.target.valid()
            ? unit_.find_type(aggregate.target.target)
            : std::nullopt;
        if (definition && definition->systemverilog != nullptr
            && definition->systemverilog->form == sv::TypeForm::packed_union) {
            return 0U;
        }
        std::uint64_t offset { };
        for (auto later = index + 1U; later < members.size(); ++later) {
            const auto width = systemverilog_type_bit_width(
                *SystemVerilogMemberType { aggregate, members[later].type });
            if (!width
                || *width > maximum_systemverilog_constant_work_units
                    - offset) {
                return std::nullopt;
            }
            offset += *width;
        }
        return offset;
    }

    /// The packed width of the typedef or object a name denotes,
    /// following typedefs and enumeration base types.
    [[nodiscard]] std::optional<std::size_t> systemverilog_named_bits(
        const ExpressionId operand)
    {
        const auto view = unit_.find_expression(operand);
        // A member selection (`word.high`) names part of its object.
        if (!view || view->systemverilog == nullptr
            || view->systemverilog->kind != sv::ExpressionKind::name
            || view->systemverilog->text.find('.') != std::string::npos) {
            return std::nullopt;
        }
        const CompiledDesignResolver resolver { unit_ };
        auto declaration_id = expression_declaration(operand);
        if (!declaration_id) {
            declaration_id
                = resolver.resolve_systemverilog_expression(operand).unique();
        }
        const auto declaration = declaration_id
            ? unit_.find_declaration(*declaration_id) : std::nullopt;
        if (!declaration || declaration->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto retained_actual_base_width = [](
            const SpecializedHirActualIdentity& actual)
            -> std::optional<std::size_t> {
            if (!actual.systemverilog_type
                || actual.systemverilog_type->container_form
                || !actual.systemverilog_type->unpacked_dimensions.empty()
                || actual.systemverilog_type->virtual_interface
                || !actual.systemverilog_type->interface_type.empty()) {
                return std::nullopt;
            }
            if (const auto width = systemverilog_native_integral_width(
                    *actual.systemverilog_type)) {
                return width;
            }
            if (!actual.systemverilog_type->executable_width
                || *actual.systemverilog_type->executable_width == 0U
                || *actual.systemverilog_type->executable_width
                    > maximum_systemverilog_constant_work_units) {
                return std::nullopt;
            }
            return static_cast<std::size_t>(
                *actual.systemverilog_type->executable_width);
        };
        const auto retained_actual_reference_width = [&](
            const SpecializedHirActualIdentity& actual,
            const sv::TypeReference& reference)
            -> std::optional<std::size_t> {
            const auto base_width = retained_actual_base_width(actual);
            if (!base_width
                || (reference.container_form
                    && *reference.container_form
                        != sv::TypeForm::static_array)
                || (reference.container_form
                    == sv::TypeForm::static_array
                    && (reference.unpacked_dimensions.empty()
                        || reference.container_element_types.size() > 1U))
                || reference.virtual_interface
                || !reference.interface_type.empty()) {
                return std::nullopt;
            }
            std::size_t extent { 1U };
            const auto include_range = [&](const sv::PackedRange& range) {
                return include_packed_extent(range, true, extent);
            };
            for (const auto& dimension : reference.packed_dimensions) {
                if (!include_range(dimension)) {
                    return std::nullopt;
                }
            }
            // A native fixed-width integral type already contributes its
            // intrinsic packed extent to base_width. When substitution
            // projects the same range onto the formal reference, count it
            // once. Other retained ranges continue through extent folding.
            const auto& actual_type = *actual.systemverilog_type;
            const auto native_actual_width
                = systemverilog_native_integral_width(actual_type);
            // A packed aggregate's own flat range is likewise already its
            // width (7.2.1).
            const bool flat_actual_range = actual_type.packed_range
                && actual_type.packed_dimensions.empty()
                && actual_type.packed_range->left
                && actual_type.packed_range->right
                && support::index_distance(*actual_type.packed_range->left,
                       *actual_type.packed_range->right)
                        + 1U
                    == *base_width;
            const bool native_range_is_already_in_base
                = (native_actual_width || flat_actual_range)
                && reference.packed_range
                && reference.packed_dimensions.empty()
                && reference.packed_range->left
                    == actual_type.packed_range->left
                && reference.packed_range->right
                    == actual_type.packed_range->right
                && reference.packed_range->descending
                    == actual_type.packed_range->descending
                && !reference.packed_range->left_expression
                && !reference.packed_range->right_expression
                && !actual_type.packed_range->left_expression
                && !actual_type.packed_range->right_expression;
            if (reference.packed_dimensions.empty()
                && reference.packed_range
                && !native_range_is_already_in_base
                && !include_range(*reference.packed_range)) {
                return std::nullopt;
            }
            for (const auto& dimension : reference.unpacked_dimensions) {
                if (!include_range(dimension)) {
                    return std::nullopt;
                }
            }
            if (extent
                > maximum_systemverilog_constant_work_units / *base_width) {
                return std::nullopt;
            }
            return extent * *base_width;
        };
        // An untyped parameter takes its width from its value (6.20.2).
        if ((declaration->systemverilog->form == sv::DeclarationForm::parameter
                || declaration->systemverilog->form
                    == sv::DeclarationForm::local_parameter)
            && (!declaration->systemverilog->type
                || (declaration->systemverilog->type->implicit
                    && !declaration->systemverilog->type->packed_range))) {
            return std::nullopt;
        }
        if (declaration->systemverilog->form
            == sv::DeclarationForm::type_parameter) {
            // A type parameter's declared type is a formal marker, not the
            // selected type. Use the exact type actual retained by this
            // specialization while folding `$bits(T)` in its parent scope.
            const auto& actuals
                = unit_.specialization().actual_identities;
            const auto actual = std::ranges::find(actuals,
                *declaration_id,
                &SpecializedHirActualIdentity::declaration);
            if (actual != actuals.end() && actual->systemverilog_type) {
                if (const auto width = retained_actual_base_width(*actual)) {
                    return width;
                }
                return systemverilog_specialized_type_bit_width(
                    *actual->systemverilog_type, 0U);
            }
        }
        std::optional<sv::TypeReference> type;
        if (declaration->systemverilog->type) {
            type = declaration->systemverilog->type;
        } else if (declaration->systemverilog->declared_type) {
            sv::TypeReference reference;
            reference.target.target = *declaration->systemverilog->declared_type;
            type = std::move(reference);
        }
        if (!type
            || (type->container_form
                && *type->container_form != sv::TypeForm::static_array)) {
            return std::nullopt;
        }
        // An object declared with a type parameter (for example `T data` in
        // a parameterized interface) has the same retained type actual as
        // that formal in this owner specialization. Use the exact formal
        // identity before asking packed-member layout code to inspect a
        // possibly specialized aggregate; the latter cannot size such a
        // member from the template declaration alone. Resolving the original
        // reference preserves its packed declarator dimensions.
        std::optional<DeclarationId> type_parameter_id;
        bool ambiguous_type_parameter { };
        const auto& actuals = unit_.specialization().actual_identities;
        if (type->target.target.valid()) {
            for (const auto& actual : actuals) {
                const auto formal = unit_.find_declaration(
                    actual.declaration);
                if (!formal || formal->systemverilog == nullptr
                    || formal->systemverilog->form
                        != sv::DeclarationForm::type_parameter
                    || !formal->systemverilog->declared_type
                    || *formal->systemverilog->declared_type
                        != type->target.target) {
                    continue;
                }
                if (type_parameter_id
                    && *type_parameter_id != actual.declaration) {
                    type_parameter_id.reset();
                    ambiguous_type_parameter = true;
                    break;
                }
                type_parameter_id = actual.declaration;
            }
        }
        if (!ambiguous_type_parameter && !type_parameter_id
            && type->names_type()
            && !sv::names_builtin_type(*type)) {
            const auto named = resolver.resolve_systemverilog_named_type(
                                           type->target.spelling,
                                           declaration->systemverilog->scope,
                                           false)
                                   .unique();
            const auto formal = named
                ? unit_.find_declaration(*named)
                : std::nullopt;
            if (formal && formal->systemverilog != nullptr
                && formal->systemverilog->form
                    == sv::DeclarationForm::type_parameter) {
                type_parameter_id = *named;
            }
        }
        if (type_parameter_id) {
            const auto actual = std::ranges::find(actuals,
                *type_parameter_id,
                &SpecializedHirActualIdentity::declaration);
            if (actual != actuals.end() && actual->systemverilog_type) {
                if (const auto width
                    = retained_actual_reference_width(*actual, *type)) {
                    return width;
                }
                const auto effective = resolver.effective_systemverilog_type(
                    *type, declaration->systemverilog->scope);
                if (effective) {
                    if (const auto width
                        = systemverilog_specialized_type_bit_width(
                            *effective, 0U)) {
                        return width;
                    }
                }
            }
        }
        if (const auto width = systemverilog_unpacked_structure_bits(
                *type, declaration->systemverilog->scope, 0U)) {
            return width;
        }
        // A fixed-size unpacked array's bit-stream width counts every
        // element (IEEE 1800-2017 20.6.2).
        if (type->container_form == sv::TypeForm::static_array) {
            const auto described = describe_systemverilog_type(
                unit_, *type, declaration->systemverilog->scope);
            const auto total = described ? described->total_bits()
                                         : std::nullopt;
            if (!total || *total == 0U
                || *total > static_cast<std::uint64_t>(
                       std::numeric_limits<std::int64_t>::max())) {
                return std::nullopt;
            }
            return static_cast<std::size_t>(*total);
        }
        if (type->container_form) {
            return std::nullopt;
        }
        std::vector<sv::TypeReference> visited_types;
        for (int depth = 0;; ++depth) {
            if (std::ranges::find(visited_types, *type)
                != visited_types.end()) {
                return std::nullopt;
            }
            visited_types.push_back(*type);
            // A typedef taken from an element of an interface instance
            // array (`if0[0].rq_t`) has that element's specialization; the
            // lowering sizes it.
            // A structure's member widths may depend on another unit's
            // specialization; the lowering sizes it.
            if (systemverilog_packed_members(*type) != nullptr) {
                // $bits is constant for packed aggregates. Resolve member
                // types in this specialization and keep the walk bounded.
                return systemverilog_specialized_type_bit_width(*type, 0U);
            }
            const auto alias = type->target.target.valid()
                ? unit_.find_type(type->target.target) : std::nullopt;
            if (type->target.spelling.find('[') != std::string::npos
                || (alias && alias->systemverilog != nullptr
                    && alias->systemverilog->form == sv::TypeForm::alias
                    && alias->systemverilog->base.target.spelling.find('[')
                        != std::string::npos)) {
                return std::nullopt;
            }
            // A packed array of a named type (`w_t [1:0]`) has elements of
            // that type's width (IEEE 1800-2017 7.4.1).
            if (type->target.target.valid()
                && (type->packed_range || !type->packed_dimensions.empty())
                && depth == 0) {
                if (const auto width
                    = systemverilog_specialized_type_bit_width(*type, 0U)) {
                    return width;
                }
            }
            if (const auto width = systemverilog_type_bit_width(*type)) {
                return width;
            }
            if (type->target.target.valid()) {
                const auto definition = unit_.find_type(type->target.target);
                if (definition && definition->systemverilog != nullptr
                    && (definition->systemverilog->form
                            == sv::TypeForm::alias
                        || definition->systemverilog->form
                            == sv::TypeForm::enumeration)) {
                    type = definition->systemverilog->base;
                    continue;
                }
            }
            const auto effective = resolver.effective_systemverilog_type(
                *type, declaration->systemverilog->scope);
            if (!effective || *effective == *type) {
                return std::nullopt;
            }
            type = *effective;
        }
    }

    /// The native width already includes the built-in packed range. The
    /// range survives HIR projection, so generic packed-shape code must not
    /// multiply it by the built-in width a second time. Require the exact
    /// native type spelling, no explicit packed-dimension metadata, and the
    /// built-in canonical bounds.
    [[nodiscard]] static std::optional<std::size_t>
    systemverilog_native_integral_width(const sv::TypeReference& type)
    {
        if (type.target.target.valid() || type.container_form
            || !type.unpacked_dimensions.empty() || type.virtual_interface
            || !type.interface_type.empty() || !type.packed_range
            || !type.packed_dimensions.empty()) {
            return std::nullopt;
        }
        std::optional<std::size_t> width;
        if (support::systemverilog_integer_atom(type.builtin)) {
            width = support::systemverilog_builtin_width(type.builtin);
        }
        if (!width) {
            return std::nullopt;
        }
        const auto& range = *type.packed_range;
        if (range.left != static_cast<std::int64_t>(*width - 1U)
            || range.right != 0 || !range.descending
            || range.left_expression || range.right_expression) {
            return std::nullopt;
        }
        return width;
    }

    /// Multiplies `extent` by the element count of a packed range, within
    /// the constant work limit. `prefer_residual` evaluates a retained bound
    /// expression in this specialization instead of its folded value.
    [[nodiscard]] bool include_packed_extent(const sv::PackedRange& range,
        const bool prefer_residual, std::size_t& extent)
    {
        const auto boundary = [&](const std::optional<std::int64_t> folded,
                                  const std::optional<ExpressionId> residual) {
            if (prefer_residual) {
                return residual ? evaluate(*residual) : folded;
            }
            return folded ? folded
                : residual ? evaluate(*residual)
                           : std::nullopt;
        };
        const auto left = boundary(range.left, range.left_expression);
        const auto right = boundary(range.right, range.right_expression);
        if (!left || !right) {
            return false;
        }
        const auto distance = support::index_distance(*left, *right);
        if (distance >= maximum_systemverilog_constant_work_units) {
            return false;
        }
        const auto dimension_extent = static_cast<std::size_t>(distance + 1U);
        if (dimension_extent
            > maximum_systemverilog_constant_work_units / extent) {
            return false;
        }
        extent *= dimension_extent;
        return true;
    }

    support::ActiveSet<sv::TypeReference> unpacked_structure_active_;
    support::ActiveSet<sv::TypeReference> specialized_width_active_;

    /// The bit width of a packed type, when evident.
    /// The bit-stream width of an unpacked structure: every member element,
    /// unpacked array members included (IEEE 1800-2017 6.24.3, 20.6.2).
    [[nodiscard]] std::optional<std::size_t>
    systemverilog_unpacked_structure_bits(const sv::TypeReference& type,
        const ScopeId scope, const std::size_t depth)
    {
        if (type.container_form || !type.unpacked_dimensions.empty()) {
            return std::nullopt;
        }
        // A structure that holds itself has no width.
        if (!unpacked_structure_active_.enter(type)) {
            return std::nullopt;
        }
        const support::ActiveSet<sv::TypeReference>::Entry
            unpacked_structure_entry { unpacked_structure_active_ };
        const auto layout = CompiledDesignResolver { unit_ }
                                .underlying_systemverilog_type(type, scope)
                                .value_or(type);
        const auto definition = layout.target.target.valid()
            ? unit_.find_type(layout.target.target)
            : std::nullopt;
        if (!definition || definition->systemverilog == nullptr
            || definition->systemverilog->form
                != sv::TypeForm::unpacked_structure
            || definition->systemverilog->members.empty()) {
            return std::nullopt;
        }
        std::size_t total { };
        for (const auto& member : definition->systemverilog->members) {
            const SystemVerilogMemberType member_type { layout, member.type };
            const auto described
                = describe_systemverilog_type(unit_, *member_type, scope);
            auto width = described ? described->total_bits() : std::nullopt;
            if (!width || !described->bits || *described->bits == 0U) {
                return std::nullopt;
            }
            auto element = *member_type;
            element.container_form.reset();
            element.unpacked_dimensions.clear();
            if (const auto nested = support::with_stack([&] { return systemverilog_unpacked_structure_bits(
                    element, scope, depth + 1U); })) {
                width = *width / *described->bits * *nested;
            }
            if (*width > maximum_systemverilog_constant_work_units - total) {
                return std::nullopt;
            }
            total += static_cast<std::size_t>(*width);
        }
        return total;
    }

    [[nodiscard]] std::optional<std::size_t> systemverilog_type_bit_width(
        const sv::TypeReference& type)
    {
        if (type.container_form || !type.unpacked_dimensions.empty()
            || type.virtual_interface || !type.interface_type.empty()) {
            return std::nullopt;
        }
        if (const auto width = systemverilog_native_integral_width(type)) {
            return width;
        }
        if (type.executable_width) {
            return *type.executable_width
                    > maximum_systemverilog_constant_work_units
                ? std::nullopt
                : std::optional<std::size_t> {
                      static_cast<std::size_t>(*type.executable_width) };
        }
        const auto packed_extent = [&]() -> std::optional<std::size_t> {
            if (type.packed_dimensions.empty() && !type.packed_range) {
                return std::nullopt;
            }
            std::size_t extent { 1U };
            const auto include_range = [&](const sv::PackedRange& range) {
                return include_packed_extent(range, false, extent);
            };
            for (const auto& dimension : type.packed_dimensions) {
                if (!include_range(dimension)) {
                    return std::nullopt;
                }
            }
            if (type.packed_dimensions.empty()
                && !include_range(*type.packed_range)) {
                return std::nullopt;
            }
            return extent;
        }();
        if ((type.packed_range || !type.packed_dimensions.empty())
            && !packed_extent) {
            return std::nullopt;
        }
        if (packed_extent) {
            auto element_type = type;
            element_type.executable_width.reset();
            element_type.packed_range.reset();
            element_type.packed_dimensions.clear();
            const auto element_width
                = systemverilog_type_bit_width(element_type);
            if (!element_width || *element_width == 0U
                || *packed_extent
                    > maximum_systemverilog_constant_work_units
                        / *element_width) {
                return std::nullopt;
            }
            return *packed_extent * *element_width;
        }
        if (support::systemverilog_integral(type.builtin)) {
            return support::systemverilog_builtin_width(type.builtin);
        }
        const auto resolver = CompiledDesignResolver { unit_ };
        const auto underlying = resolver.underlying_systemverilog_type(
            type, unit_.scope());
        const auto layout_type = underlying.value_or(type);
        const auto definition = layout_type.target.target.valid()
            ? unit_.find_type(layout_type.target.target)
            : std::nullopt;
        if (definition && definition->systemverilog != nullptr) {
            const auto& record = *definition->systemverilog;
            const bool packed_structure
                = record.form == sv::TypeForm::packed_structure;
            if (packed_structure && !record.members.empty()) {
                std::size_t aggregate_width { };
                for (const auto& member : record.members) {
                    const auto member_width = systemverilog_type_bit_width(
                        *SystemVerilogMemberType { layout_type, member.type });
                    if (!member_width || *member_width == 0U
                        || *member_width
                            > maximum_systemverilog_constant_work_units
                                - aggregate_width) {
                        return std::nullopt;
                    }
                    aggregate_width += *member_width;
                }
                return aggregate_width;
            }
        }
        sv::TypeReference aggregate;
        if (const auto* members
            = systemverilog_packed_members(type, &aggregate)) {
            std::size_t width { };
            for (std::size_t index { }; index < members->size(); ++index) {
                const auto member_width = systemverilog_type_bit_width(
                    *SystemVerilogMemberType {
                        aggregate, (*members)[index].type });
                const auto lsb
                    = systemverilog_member_lsb(aggregate, *members, index);
                if (!member_width || !lsb) {
                    return std::nullopt;
                }
                width = std::max(width,
                    static_cast<std::size_t>(*lsb) + *member_width);
            }
            return width == 0U ? std::nullopt
                               : std::optional<std::size_t> { width };
        }
        return std::nullopt;
    }

    /// Recompute a materialized type actual from its retained nominal layout
    /// while the parent specialization's parameter values are still in scope.
    /// Parser-projected widths on packed arrays can contain only the outer
    /// extent, and resolving a typedef first can reduce a packed structure to
    /// its scalar base member.
    // Class scopes `X::name` one type's width selects through, at most
    // (a scope selecting through itself has no width).
    static constexpr std::size_t maximum_class_scope_depth { 256U };

    [[nodiscard]] std::optional<std::size_t>
    systemverilog_specialized_type_bit_width(
        const sv::TypeReference& type, const std::size_t depth)
    {
        if (type.container_form || !type.unpacked_dimensions.empty()
            || type.virtual_interface || !type.interface_type.empty()) {
            return std::nullopt;
        }
        // A type that holds itself has no width.
        if (!specialized_width_active_.enter(type)) {
            return std::nullopt;
        }
        const support::ActiveSet<sv::TypeReference>::Entry
            specialized_width_entry { specialized_width_active_ };

        const auto scoped = !type.packed_range
                && type.packed_dimensions.empty()
                && !type.class_scope_unit.resolved()
            ? CompiledDesignResolver { unit_ }
                  .systemverilog_class_scoped_typedef(
                      type, unit_.scope())
            : std::nullopt;
        // The typedef is sized in the unit its class's actuals derive
        // (gate BD2 K4: no binding frame); a scope that selects through
        // itself has no width.
        if (scoped && depth < maximum_class_scope_depth) {
            const auto derived = scoped->actuals.empty()
                ? std::shared_ptr<const SpecializedHirUnit> { }
                : unit_.with_class_scope_actuals(scoped->actuals);
            std::optional<std::size_t> width;
            if (derived == nullptr) {
                width = support::with_stack([&] {
                    return systemverilog_specialized_type_bit_width(
                        scoped->type, depth + 1U);
                });
            } else {
                HirIntegralEvaluator nested { *derived, effects_,
                    effect_code_, effect_context_, binding_ };
                width = support::with_stack([&] {
                    return nested.systemverilog_specialized_type_bit_width(
                        scoped->type, depth + 1U);
                });
            }
            if (width) {
                return width;
            }
        }

        if (const auto width = systemverilog_native_integral_width(type)) {
            return width;
        }

        const bool has_packed_shape
            = type.packed_range.has_value()
            || !type.packed_dimensions.empty();
        if (has_packed_shape) {
            std::size_t extent { 1U };
            const auto include_range = [&](const sv::PackedRange& range) {
                return include_packed_extent(range, true, extent);
            };
            for (const auto& dimension : type.packed_dimensions) {
                if (!include_range(dimension)) {
                    return std::nullopt;
                }
            }
            if (type.packed_dimensions.empty()
                && type.packed_range
                && !include_range(*type.packed_range)) {
                return std::nullopt;
            }
            // A packed structure or union described by its own members
            // carries its flattened bit range; a packed array of one keeps
            // that range as its innermost dimension, so the dimensions
            // already span the aggregate (IEEE 1800-2017 7.2.1, 7.4.1).
            if (type.value_form
                && (*type.value_form == sv::TypeForm::packed_structure
                    || *type.value_form == sv::TypeForm::packed_union)
                && systemverilog_packed_members(type) != nullptr) {
                return extent;
            }

            auto element_type = type;
            element_type.executable_width.reset();
            element_type.packed_range.reset();
            element_type.packed_dimensions.clear();
            const auto element_width
                = support::with_stack([&] { return systemverilog_specialized_type_bit_width(
                    element_type, depth + 1U); });
            if (!element_width || *element_width == 0U
                || extent > maximum_systemverilog_constant_work_units
                        / *element_width) {
                return std::nullopt;
            }
            return extent * *element_width;
        }

        const auto definition = type.target.target.valid()
            ? unit_.find_type(type.target.target)
            : std::nullopt;
        if (definition && definition->systemverilog != nullptr) {
            const auto& record = *definition->systemverilog;
            if (record.form == sv::TypeForm::packed_structure
                && !record.members.empty()) {
                std::size_t aggregate_width { };
                for (const auto& member : record.members) {
                    const SystemVerilogMemberType member_type {
                        type, member.type };
                    const auto member_width
                        = support::with_stack([&] { return systemverilog_specialized_type_bit_width(
                            *member_type, depth + 1U); });
                    if (!member_width || *member_width == 0U
                        || *member_width
                            > maximum_systemverilog_constant_work_units
                                - aggregate_width) {
                        return std::nullopt;
                    }
                    aggregate_width += *member_width;
                }
                return aggregate_width;
            }
            if (record.form == sv::TypeForm::alias
                || record.form == sv::TypeForm::enumeration) {
                if (const auto width
                    = support::with_stack([&] { return systemverilog_specialized_type_bit_width(
                        record.base, depth + 1U); })) {
                    return width;
                }
            }
        }

        sv::TypeReference aggregate;
        if (const auto* members
            = systemverilog_packed_members(type, &aggregate)) {
            std::size_t width { };
            for (std::size_t index { }; index < members->size(); ++index) {
                const SystemVerilogMemberType member_type {
                    aggregate, (*members)[index].type };
                const auto member_width
                    = support::with_stack([&] { return systemverilog_specialized_type_bit_width(
                        *member_type, depth + 1U); });
                const auto lsb
                    = systemverilog_member_lsb(aggregate, *members, index);
                if (!member_width || *member_width == 0U || !lsb
                    || *member_width
                        > maximum_systemverilog_constant_work_units
                    || static_cast<std::size_t>(*lsb)
                            > maximum_systemverilog_constant_work_units
                        - *member_width) {
                    return std::nullopt;
                }
                width = std::max(width,
                    static_cast<std::size_t>(*lsb) + *member_width);
            }
            if (width != 0U) {
                return width;
            }
        }

        if (support::systemverilog_integral(type.builtin)) {
            return support::systemverilog_builtin_width(type.builtin);
        }

        const CompiledDesignResolver resolver { unit_ };
        const auto underlying = resolver.underlying_systemverilog_type(
            type, unit_.scope());
        if (underlying && *underlying != type) {
            auto resolved = *underlying;
            auto original = type;
            resolved.executable_width.reset();
            original.executable_width.reset();
            if (resolved != original) {
                if (const auto width
                    = support::with_stack([&] { return systemverilog_specialized_type_bit_width(
                        resolved, depth + 1U); })) {
                    return width;
                }
            }
        }

        if (type.executable_width
            && *type.executable_width
                <= maximum_systemverilog_constant_work_units) {
            return static_cast<std::size_t>(*type.executable_width);
        }
        return std::nullopt;
    }

    /// The bits, most significant first, of a value of a packed type: an
    /// assignment pattern keyed by member names and `default:` places each
    /// value in its member (IEEE 1800-2017 10.9.2).
    [[nodiscard]] std::optional<std::string> systemverilog_typed_bits(
        const ExpressionId value, const sv::TypeReference& type)
    {
        const auto width = systemverilog_type_bit_width(type);
        if (!width) {
            return std::nullopt;
        }
        const auto view = unit_.find_expression(value);
        sv::TypeReference aggregate;
        const auto* const members
            = systemverilog_packed_members(type, &aggregate);
        if (view && view->systemverilog != nullptr && members != nullptr
            && view->systemverilog->kind == sv::ExpressionKind::assignment_pattern
            && !std::ranges::all_of(view->systemverilog->associations,
                [](const auto& association) {
                    return association.choice_spelling.empty()
                        && association.choice_marker
                            == support::ExpressionMarker::none;
                })) {
            std::string bits(*width, 'x');
            std::unordered_set<std::string> assigned;
            std::optional<ExpressionId> default_value;
            const auto place = [&](const sv::PackedMember& member,
                                   const ExpressionId member_value) {
                const SystemVerilogMemberType member_type {
                    aggregate, member.type };
                const auto member_width
                    = systemverilog_type_bit_width(*member_type);
                auto member_bits = member_width
                    ? systemverilog_typed_bits(member_value, *member_type)
                    : std::nullopt;
                const auto lsb = systemverilog_member_lsb(aggregate,
                    *members,
                    static_cast<std::size_t>(&member - members->data()));
                if (!member_bits || !lsb
                    || *lsb + *member_width > *width) {
                    return false;
                }
                member_bits = resize_systemverilog_bits(
                    std::move(*member_bits), *member_width, false);
                for (std::size_t bit { }; bit < *member_width; ++bit) {
                    bits[*width - 1U - (*lsb + bit)]
                        = (*member_bits)[*member_width - 1U - bit];
                }
                return true;
            };
            for (const auto& association : view->systemverilog->associations) {
                if (association.choice_marker == support::ExpressionMarker::sv_default_choice) {
                    default_value = association.value;
                    continue;
                }
                std::string_view member_name = association.choice_spelling;
                if (association.choice_marker
                        == support::ExpressionMarker::key
                    && association.choices.size() == 1U) {
                    const auto choice
                        = unit_.find_expression(association.choices.front());
                    if (choice && choice->systemverilog != nullptr
                        && choice->systemverilog->kind
                            == sv::ExpressionKind::name) {
                        member_name = choice->systemverilog->text;
                    }
                }
                const auto member = std::ranges::find(*members,
                    member_name, &sv::PackedMember::name);
                if (member == members->end()
                    || !place(*member, association.value)) {
                    return std::nullopt;
                }
                assigned.insert(member->name);
            }
            if (default_value) {
                for (const auto& member : *members) {
                    if (!assigned.contains(member.name)
                        && !place(member, *default_value)) {
                        return std::nullopt;
                    }
                }
            }
            return bits;
        }
        if (auto bits = canonical_systemverilog_bits(value)) {
            return resize_systemverilog_bits(std::move(*bits), *width, false);
        }
        if (const auto integral = evaluate(value)) {
            return systemverilog_integer_bits(*integral, *width);
        }
        return std::nullopt;
    }

    /// The bits of a structure-typed parameter's value: its actual's
    /// canonical value or its initializer.
    [[nodiscard]] std::optional<std::string> systemverilog_declaration_bits(
        const DeclarationId declaration)
    {
        const auto selected = unit_.find_declaration(declaration);
        if (!selected || selected->systemverilog == nullptr
            || !selected->systemverilog->type) {
            return std::nullopt;
        }
        const auto& actuals = unit_.specialization().actual_identities;
        const auto actual = std::ranges::find(actuals, declaration,
            &SpecializedHirActualIdentity::declaration);
        if (actual != actuals.end()) {
            const std::string_view identity = actual->identity;
            const auto marker = identity.rfind(":v=");
            if (!identity.starts_with("svconst-v3:")
                || marker == std::string_view::npos) {
                return std::nullopt;
            }
            return std::string { identity.substr(marker + 3U) };
        }
        if (!selected->systemverilog->initializer) {
            return std::nullopt;
        }
        return systemverilog_typed_bits(*selected->systemverilog->initializer,
            *selected->systemverilog->type);
    }

    /// The value of `P.m` (`P.m.n`) for a structure-typed parameter `P`.
    [[nodiscard]] std::optional<std::int64_t> systemverilog_member_value(
        const DeclarationId declaration, std::string_view path)
    {
        const auto selected = unit_.find_declaration(declaration);
        if (!selected || selected->systemverilog == nullptr
            || !selected->systemverilog->type) {
            return std::nullopt;
        }
        const auto bits = systemverilog_declaration_bits(declaration);
        if (!bits) {
            return std::nullopt;
        }
        auto type = *selected->systemverilog->type;
        std::uint64_t offset { };
        while (!path.empty()) {
            const auto separator = path.find('.');
            const auto segment = path.substr(0U, separator);
            sv::TypeReference aggregate;
            const auto* const members
                = systemverilog_packed_members(type, &aggregate);
            if (members == nullptr) {
                return std::nullopt;
            }
            const auto member = std::ranges::find(
                *members, segment, &sv::PackedMember::name);
            if (member == members->end()) {
                return std::nullopt;
            }
            const auto lsb = systemverilog_member_lsb(aggregate, *members,
                static_cast<std::size_t>(member - members->begin()));
            if (!lsb) {
                return std::nullopt;
            }
            offset += *lsb;
            type = *SystemVerilogMemberType { aggregate, member->type };
            path = separator == std::string_view::npos
                ? std::string_view { }
                : path.substr(separator + 1U);
        }
        const auto width = systemverilog_type_bit_width(type);
        if (!width || *width > 63U || offset + *width > bits->size()) {
            return std::nullopt;
        }
        std::uint64_t value { };
        for (std::size_t bit = *width; bit > 0U; --bit) {
            const auto character
                = (*bits)[bits->size() - 1U - (offset + bit - 1U)];
            if (character != '0' && character != '1') {
                return std::nullopt;
            }
            value = (value << 1U) | static_cast<std::uint64_t>(character == '1');
        }
        const bool signed_member = type.signed_value
            || support::systemverilog_builtin_default_signed(type.builtin);
        if (signed_member && *width < 64U
            && (value >> (*width - 1U)) != 0U) {
            value |= ~std::uint64_t { 0 } << *width;
        }
        return static_cast<std::int64_t>(value);
    }

    [[nodiscard]] std::optional<std::size_t>
    systemverilog_declaration_bit_width(
        const DeclarationId declaration)
    {
        const auto selected = unit_.find_declaration(declaration);
        if (!selected || selected->systemverilog == nullptr
            || !selected->systemverilog->type) {
            return std::nullopt;
        }
        const auto& type = *selected->systemverilog->type;
        if (type.executable_width) {
            return *type.executable_width
                    > maximum_systemverilog_constant_work_units
                ? std::nullopt
                : std::optional<std::size_t> {
                      static_cast<std::size_t>(*type.executable_width) };
        }
        if (!type.packed_range) {
            return std::nullopt;
        }
        const auto boundary
            = [&](const std::optional<std::int64_t> folded,
                  const std::optional<ExpressionId> residual) {
                  return folded ? folded
                      : residual ? evaluate(*residual) : std::nullopt;
              };
        const auto left = boundary(type.packed_range->left,
            type.packed_range->left_expression);
        const auto right = boundary(type.packed_range->right,
            type.packed_range->right_expression);
        if (!left || !right) {
            return std::nullopt;
        }
        const auto distance = support::index_distance(*left, *right);
        return distance >= maximum_systemverilog_constant_work_units
            ? std::nullopt
            : std::optional<std::size_t> {
                  static_cast<std::size_t>(distance + 1U) };
    }

    [[nodiscard]] static std::string systemverilog_integer_bits(
        const std::int64_t value, const std::size_t width)
    {
        std::string bits(width, value < 0 ? '1' : '0');
        const auto encoded = static_cast<std::uint64_t>(value);
        const auto bounded = std::min<std::size_t>(width, 64U);
        for (std::size_t offset { }; offset < bounded; ++offset) {
            bits[width - 1U - offset]
                = (encoded & (std::uint64_t { 1U } << offset)) != 0U
                ? '1' : '0';
        }
        return bits;
    }

    [[nodiscard]] static std::string resize_systemverilog_bits(
        std::string bits, const std::size_t width,
        const bool signed_source)
    {
        if (bits.size() < width) {
            const auto unknown = !bits.empty()
                && (bits.front() == 'x' || bits.front() == 'z');
            const auto extension = !bits.empty()
                    && (unknown || signed_source)
                ? bits.front() : '0';
            bits.insert(bits.begin(), width - bits.size(), extension);
        } else if (bits.size() > width) {
            bits.erase(0U, bits.size() - width);
        }
        return bits;
    }

    [[nodiscard]] std::optional<char> systemverilog_selected_bit(
        const ExpressionId base, const std::string_view bits,
        const std::int64_t index)
    {
        std::optional<std::uint64_t> offset;
        const auto declaration = expression_declaration(base);
        if (declaration) {
            const auto selected = unit_.find_declaration(*declaration);
            if (selected && selected->systemverilog != nullptr
                && selected->systemverilog->type
                && selected->systemverilog->type->packed_range) {
                const auto& range
                    = *selected->systemverilog->type->packed_range;
                const auto boundary
                    = [&](const std::optional<std::int64_t> folded,
                          const std::optional<ExpressionId> residual) {
                          return folded ? folded
                              : residual ? evaluate(*residual)
                                         : std::nullopt;
                      };
                const auto left = boundary(
                    range.left, range.left_expression);
                const auto right = boundary(
                    range.right, range.right_expression);
                if (!left || !right) {
                    return std::nullopt;
                }
                if (index < std::min(*left, *right)
                    || index > std::max(*left, *right)) {
                    return 'x';
                }
                offset = *left >= *right
                    ? static_cast<std::uint64_t>(index)
                        - static_cast<std::uint64_t>(*right)
                    : static_cast<std::uint64_t>(*right)
                        - static_cast<std::uint64_t>(index);
            }
        }
        if (!offset) {
            if (index < 0) {
                return 'x';
            }
            offset = static_cast<std::uint64_t>(index);
        }
        if (*offset >= bits.size()) {
            return 'x';
        }
        return bits[bits.size() - 1U
            - static_cast<std::size_t>(*offset)];
    }

    [[nodiscard]] std::optional<bool> systemverilog_range_descending(
        const ExpressionId expression)
    {
        const auto declaration = expression_declaration(expression);
        if (!declaration) {
            return true;
        }
        const auto selected = unit_.find_declaration(*declaration);
        if (!selected || selected->systemverilog == nullptr
            || !selected->systemverilog->type
            || !selected->systemverilog->type->packed_range) {
            return true;
        }
        const auto& range = *selected->systemverilog->type->packed_range;
        const auto boundary
            = [&](const std::optional<std::int64_t> folded,
                  const std::optional<ExpressionId> residual) {
                  return folded ? folded
                      : residual ? evaluate(*residual) : std::nullopt;
              };
        const auto left = boundary(range.left, range.left_expression);
        const auto right = boundary(range.right, range.right_expression);
        if (!left || !right
            || (*left != *right
                && range.descending != (*left > *right))) {
            return std::nullopt;
        }
        return range.descending;
    }

    [[nodiscard]] std::optional<std::string>
    canonical_systemverilog_bits(const ExpressionId expression)
    {
        if (!active_bit_expressions_.insert(expression).second) {
            return std::nullopt;
        }
        auto result = canonical_systemverilog_bits_impl(expression);
        active_bit_expressions_.erase(expression);
        return result;
    }

    [[nodiscard]] std::optional<std::string>
    canonical_systemverilog_bits_impl(const ExpressionId expression)
    {
        const auto view = unit_.find_expression(expression);
        if (!view || view->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& expression_record = *view->systemverilog;
        if (expression_record.kind == sv::ExpressionKind::index
            && expression_record.operands.size() == 2U) {
            // An index of a multidimensional packed array selects an
            // element, not a bit (IEEE 1800-2017 7.4.5); leave it unfolded.
            if (const auto declaration
                = expression_declaration(expression_record.operands.front());
                declaration) {
                const auto selected = unit_.find_declaration(*declaration);
                if (selected && selected->systemverilog != nullptr
                    && selected->systemverilog->type) {
                    auto type = *selected->systemverilog->type;
                    if (const auto effective
                        = CompiledDesignResolver { unit_ }
                              .effective_systemverilog_type(
                                  type, selected->systemverilog->scope)) {
                        type = *effective;
                    }
                    std::vector<sv::TypeReference> visited_types;
                    for (;;) {
                        if (type.packed_dimensions.size() > 1U) {
                            return std::nullopt;
                        }
                        if (std::ranges::find(visited_types, type)
                            != visited_types.end()) {
                            break;
                        }
                        visited_types.push_back(type);
                        const auto definition = type.packed_dimensions.empty()
                                && type.target.target.valid()
                            ? unit_.find_type(type.target.target)
                            : std::nullopt;
                        if (!definition
                            || definition->systemverilog == nullptr) {
                            break;
                        }
                        type = definition->systemverilog->base;
                    }
                }
            }
            const auto bits = canonical_systemverilog_bits(
                expression_record.operands.front());
            const auto index = evaluate(
                expression_record.operands.back());
            if (!bits || !index) {
                return std::nullopt;
            }
            const auto selected = systemverilog_selected_bit(
                expression_record.operands.front(), *bits, *index);
            return selected
                ? std::optional<std::string> {
                      std::string(1U, *selected) }
                : std::nullopt;
        }
        if (expression_record.kind == sv::ExpressionKind::slice
            && expression_record.operands.size() == 3U) {
            const auto bits = canonical_systemverilog_bits(
                expression_record.operands[0]);
            const auto first = bits
                ? evaluate(expression_record.operands[1]) : std::nullopt;
            const auto second = first
                ? evaluate(expression_record.operands[2]) : std::nullopt;
            if (!bits || !first || !second) {
                return std::nullopt;
            }
            const auto descending = systemverilog_range_descending(
                expression_record.operands[0]);
            if (!descending) {
                return std::nullopt;
            }
            std::uint64_t width;
            if (expression_record.text == "+:"
                || expression_record.text == "-:") {
                if (*second <= 0) {
                    return std::nullopt;
                }
                width = static_cast<std::uint64_t>(*second);
            } else {
                const auto distance = support::index_distance(*first, *second);
                if (distance == std::numeric_limits<std::uint64_t>::max()) {
                    return std::nullopt;
                }
                width = distance + 1U;
            }
            if (expression_record.text != "+:"
                && expression_record.text != "-:"
                && *first != *second
                && *descending != (*first > *second)) {
                return std::nullopt;
            }
            if (width == 0U
                || width > maximum_systemverilog_constant_work_units) {
                return std::nullopt;
            }
            const auto distance = width - 1U;
            if ((expression_record.text == "+:"
                    && *first > std::numeric_limits<std::int64_t>::max()
                        - static_cast<std::int64_t>(distance))
                || (expression_record.text == "-:"
                    && *first < std::numeric_limits<std::int64_t>::min()
                        + static_cast<std::int64_t>(distance))) {
                return std::nullopt;
            }
            std::string result;
            result.reserve(static_cast<std::size_t>(width));
            for (std::uint64_t position { }; position < width;
                ++position) {
                const auto delta = static_cast<std::int64_t>(position);
                const auto source_index = expression_record.text == "+:"
                    ? *descending
                        ? *first + static_cast<std::int64_t>(distance)
                            - delta
                        : *first + delta
                    : expression_record.text == "-:"
                    ? *descending ? *first - delta
                                  : *first
                            - static_cast<std::int64_t>(distance) + delta
                    : *first >= *second ? *first - delta : *first + delta;
                const auto selected = systemverilog_selected_bit(
                    expression_record.operands[0], *bits, source_index);
                if (!selected) {
                    return std::nullopt;
                }
                result.push_back(*selected);
            }
            return result;
        }
        if (expression_record.kind == sv::ExpressionKind::concatenation
            || expression_record.kind == sv::ExpressionKind::replication) {
            std::size_t first { };
            std::uint64_t repetitions { 1U };
            if (expression_record.kind
                == sv::ExpressionKind::replication) {
                if (expression_record.operands.size() < 2U) {
                    return std::nullopt;
                }
                const auto count = evaluate(
                    expression_record.operands.front());
                if (!count || *count < 0
                    || static_cast<std::uint64_t>(*count)
                        > maximum_systemverilog_constant_work_units) {
                    return std::nullopt;
                }
                repetitions = static_cast<std::uint64_t>(*count);
                first = 1U;
            }
            std::string element;
            for (auto index = first;
                index < expression_record.operands.size(); ++index) {
                const auto operand = canonical_systemverilog_bits(
                    expression_record.operands[index]);
                if (!operand
                    || operand->size()
                        > maximum_systemverilog_constant_work_units
                            - element.size()) {
                    return std::nullopt;
                }
                element += *operand;
            }
            if (element.empty() || repetitions == 0U) {
                return std::string { };
            }
            if (repetitions
                > maximum_systemverilog_constant_work_units
                    / element.size()) {
                return std::nullopt;
            }
            std::string result;
            result.reserve(element.size() * repetitions);
            for (std::uint64_t index { }; index < repetitions; ++index) {
                result += element;
            }
            return result;
        }
        auto identity = std::string_view { expression_record.text };
        std::optional<std::size_t> contextual_width;
        bool contextual_signed_source { };
        const auto finish_bits = [&](std::string bits) {
            return contextual_width
                ? resize_systemverilog_bits(std::move(bits),
                      *contextual_width, contextual_signed_source)
                : bits;
        };
        if (expression_record.kind == sv::ExpressionKind::name
            && expression_record.referenced_name
            && expression_record.referenced_name->selected) {
            const auto declaration
                = *expression_record.referenced_name->selected;
            const auto selected = unit_.find_declaration(declaration);
            const bool requires_context = selected
                && selected->systemverilog != nullptr
                && selected->systemverilog->type
                && (selected->systemverilog->type->executable_width
                    || selected->systemverilog->type->packed_range);
            contextual_width
                = systemverilog_declaration_bit_width(declaration);
            if (requires_context && !contextual_width) {
                return std::nullopt;
            }
            if (contextual_width) {
                if (const auto value = evaluate_declaration(declaration)) {
                    return systemverilog_integer_bits(
                        *value, *contextual_width);
                }
            }
            const auto& actuals
                = unit_.specialization().actual_identities;
            const auto actual = std::ranges::find(actuals, declaration,
                &SpecializedHirActualIdentity::declaration);
            if (actual != actuals.end()) {
                identity = actual->identity;
                contextual_signed_source
                    = identity.find(":s=1:") != std::string_view::npos
                    || (identity.find('\'') != std::string_view::npos
                        && identity.find('\'') + 1U < identity.size()
                        && std::tolower(static_cast<unsigned char>(
                               identity[identity.find('\'') + 1U]))
                            == 's');
            } else {
                // A variable's initializer is only its starting value.
                const auto form = selected && selected->systemverilog != nullptr
                    ? selected->systemverilog->form
                    : sv::DeclarationForm::variable;
                if (!selected || selected->systemverilog == nullptr
                    || !selected->systemverilog->initializer
                    || ((form == sv::DeclarationForm::variable
                            || form == sv::DeclarationForm::net
                            || form == sv::DeclarationForm::port)
                        && !selected->systemverilog->array_local_parameter)) {
                    return std::nullopt;
                }
                const auto initializer
                    = *selected->systemverilog->initializer;
                const auto initializer_view
                    = unit_.find_expression(initializer);
                contextual_signed_source = initializer_view
                    && initializer_view->systemverilog != nullptr
                    && (initializer_view->systemverilog->signed_value
                        || normalized_token(
                               initializer_view->systemverilog->text)
                               .find("'s")
                            != std::string::npos);
                auto bits = selected->systemverilog->type
                        && systemverilog_packed_members(
                            *selected->systemverilog->type)
                    ? systemverilog_typed_bits(initializer,
                          *selected->systemverilog->type)
                    : canonical_systemverilog_bits(initializer);
                return bits ? std::optional<std::string> {
                                  finish_bits(std::move(*bits)) }
                            : std::nullopt;
            }
        } else if (expression_record.kind
                != sv::ExpressionKind::integer_literal
            && expression_record.kind
                != sv::ExpressionKind::logic_literal
            && expression_record.kind
                != sv::ExpressionKind::boolean_literal) {
            return std::nullopt;
        }
        if (identity.starts_with("svconst-v3:")) {
            const auto marker = identity.rfind(":v=");
            if (marker == std::string::npos) {
                return std::nullopt;
            }
            auto bits = identity.substr(marker + 3U);
            if (bits.empty()
                || std::ranges::any_of(bits, [](const char bit) {
                       return bit != '0' && bit != '1'
                           && bit != 'x' && bit != 'z';
                   })) {
                return std::nullopt;
            }
            return finish_bits(std::string { bits });
        }
        const auto quote = identity.find('\'');
        if (quote == std::string::npos || quote + 2U > identity.size()) {
            return std::nullopt;
        }
        const bool unsized_based = quote == 0U;
        std::size_t width { };
        if (!unsized_based) {
            const auto parsed_width = std::from_chars(
                identity.data(), identity.data() + quote, width);
            if (parsed_width.ec != std::errc { }
                || parsed_width.ptr != identity.data() + quote
                || width == 0U || width > 1'048'576U) {
                return std::nullopt;
            }
        }
        auto cursor = quote + 1U;
        const bool signed_value = cursor < identity.size()
            && (identity[cursor] == 's'
                || identity[cursor] == 'S');
        if (signed_value) {
            ++cursor;
        }
        if (cursor >= identity.size()) {
            return std::nullopt;
        }
        // Unbased unsized literals are self-determined one-bit values; an
        // unsized based number below uses the 32-bit minimum from 5.7.1.
        if (unsized_based && !signed_value
            && cursor + 1U == identity.size()) {
            const auto fill = static_cast<char>(std::tolower(
                static_cast<unsigned char>(identity[cursor])));
            if (fill == '0' || fill == '1' || fill == 'x'
                || fill == 'z') {
                return std::string(1U, fill);
            }
        }
        const auto base = static_cast<char>(std::tolower(
            static_cast<unsigned char>(identity[cursor++])));
        std::string bits;
        const auto append_digit = [&](const char digit,
                                      const unsigned digit_width) {
            unsigned value { };
            if (digit >= '0' && digit <= '9') {
                value = static_cast<unsigned>(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                value = static_cast<unsigned>(digit - 'a' + 10);
            } else if (digit >= 'A' && digit <= 'F') {
                value = static_cast<unsigned>(digit - 'A' + 10);
            } else {
                return false;
            }
            if (value >= (1U << digit_width)) {
                return false;
            }
            for (auto bit = digit_width; bit > 0U; --bit) {
                bits.push_back(
                    (value & (1U << (bit - 1U))) != 0U ? '1' : '0');
            }
            return true;
        };
        const auto digits = identity.substr(cursor);
        const auto bits_per_digit = base == 'b' ? 1U
            : base == 'o'                       ? 3U
            : base == 'h'                       ? 4U
                                                : 0U;
        const auto digit_count = static_cast<std::size_t>(
            std::ranges::count_if(digits, [](const char digit) {
                return digit != '_';
            }));
        if (digit_count == 0U) {
            return std::nullopt;
        }
        if (base == 'd') {
            const auto unknown = std::ranges::find_if(
                digits, [](const char digit) {
                    const auto folded = static_cast<char>(std::tolower(
                        static_cast<unsigned char>(digit)));
                    return folded == 'x' || folded == 'z' || folded == '?';
                });
            if (unknown != digits.end()) {
                if (digit_count != 1U) {
                    return std::nullopt;
                }
                if (unsized_based) {
                    width = 32U;
                }
                const auto folded = static_cast<char>(std::tolower(
                    static_cast<unsigned char>(*unknown)));
                bits.assign(width, folded == 'x' ? 'x' : 'z');
                return finish_bits(std::move(bits));
            }
            std::string decimal_digits;
            decimal_digits.reserve(digit_count);
            for (const auto digit : digits) {
                if (digit == '_') {
                    continue;
                }
                if (digit < '0' || digit > '9') {
                    return std::nullopt;
                }
                decimal_digits.push_back(digit);
            }
            const auto value = parse_unsigned(decimal_digits, 10U);
            if (!value) {
                return std::nullopt;
            }
            if (unsized_based) {
                std::size_t value_bits = 1U;
                for (auto remaining = *value; remaining > 1U;
                    remaining >>= 1U) {
                    ++value_bits;
                }
                width = std::max<std::size_t>(
                    32U, value_bits + (signed_value ? 1U : 0U));
            }
            bits.assign(width, '0');
            for (std::size_t bit = 0U;
                bit < width && bit < 64U; ++bit) {
                if (((*value >> bit) & 1U) != 0U) {
                    bits[width - bit - 1U] = '1';
                }
            }
            return finish_bits(std::move(bits));
        }
        if (bits_per_digit == 0U) {
            return std::nullopt;
        }
        if (unsized_based) {
            if (digit_count
                > maximum_systemverilog_constant_work_units
                    / bits_per_digit) {
                return std::nullopt;
            }
            width = std::max<std::size_t>(
                32U, digit_count * bits_per_digit);
            if (width > maximum_systemverilog_constant_work_units) {
                return std::nullopt;
            }
        }
        for (; cursor < identity.size(); ++cursor) {
            const auto digit = identity[cursor];
            if (digit == '_') {
                continue;
            }
            const auto normalized = static_cast<char>(std::tolower(
                static_cast<unsigned char>(digit)));
            if (normalized == 'x' || normalized == 'z'
                || normalized == '?') {
                const auto digit_width = bits_per_digit;
                bits.append(digit_width,
                    normalized == 'x' ? 'x' : 'z');
                continue;
            }
            if (!append_digit(digit, bits_per_digit)) {
                return std::nullopt;
            }
        }
        if (bits.size() < width) {
            const auto extension = !bits.empty()
                    && (bits.front() == 'x' || bits.front() == 'z')
                ? bits.front()
                : '0';
            bits.insert(bits.begin(), width - bits.size(), extension);
        } else if (bits.size() > width) {
            bits.erase(0U, bits.size() - width);
        }
        return finish_bits(std::move(bits));
    }

    [[nodiscard]] std::optional<bool> evaluate_nonzero(
        const ExpressionId expression)
    {
        if (const auto narrowed = evaluate(expression)) {
            return *narrowed != 0;
        }
        if (const auto bits = canonical_systemverilog_bits(expression)) {
            if (bits->find('1') != std::string_view::npos) {
                return true;
            }
            return bits->find_first_of("xz") == std::string_view::npos
                ? std::optional<bool> { false }
                : std::nullopt;
        }
        const auto view = unit_.find_expression(expression);
        if (!view || view->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& record = *view->systemverilog;
        if (record.kind == sv::ExpressionKind::binary
            && record.text == ">>" && record.operands.size() == 2U) {
            const auto bits = canonical_systemverilog_bits(
                record.operands.front());
            const auto shift = evaluate(record.operands.back());
            if (!bits || !shift || *shift < 0) {
                return std::nullopt;
            }
            const auto count = static_cast<std::uint64_t>(*shift);
            if (count >= bits->size()) {
                return false;
            }
            return bits->substr(0U, bits->size() - count).find('1')
                != std::string_view::npos;
        }
        if (record.kind == sv::ExpressionKind::unary
            && record.text == "!" && record.operands.size() == 1U) {
            const auto operand = evaluate_nonzero(record.operands.front());
            return operand ? std::optional<bool> { !*operand }
                           : std::nullopt;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DeclarationId> expression_declaration(
        const ExpressionId expression) const
    {
        const auto view = unit_.find_expression(expression);
        if (!view || view->systemverilog == nullptr
            || !view->systemverilog->referenced_name) {
            return std::nullopt;
        }
        if (view->systemverilog->referenced_name->selected) {
            return view->systemverilog->referenced_name->selected;
        }
        if (call_frames_.empty()) {
            return std::nullopt;
        }
        const auto callable = unit_.find_declaration(
            call_frames_.back().callable);
        if (!callable || callable->systemverilog == nullptr) {
            return std::nullopt;
        }
        if (view->systemverilog->text
            == callable->systemverilog->name) {
            return call_frames_.back().callable;
        }
        const auto lexical_declaration = [&](const DeclarationId id) {
            const auto candidate = unit_.find_declaration(id);
            return candidate && candidate->systemverilog != nullptr
                && candidate->systemverilog->name
                    == view->systemverilog->text;
        };
        if (callable->systemverilog->callable) {
            for (const auto formal :
                callable->systemverilog->callable->formals) {
                if (lexical_declaration(formal)) {
                    return formal;
                }
            }
        }
        const auto child = std::ranges::find_if(
            callable->systemverilog->children, lexical_declaration);
        return child != callable->systemverilog->children.end()
            ? std::optional<DeclarationId> { *child }
            : std::nullopt;
    }

    [[nodiscard]] std::optional<DeclarationId> callable_declaration(
        const sv::Expression& expression) const
    {
        if (expression.referenced_name
            && expression.referenced_name->selected) {
            const auto selected
                = *expression.referenced_name->selected;
            const auto declaration = unit_.find_declaration(selected);
            if (declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->callable
                && declaration->systemverilog->callable->function) {
                return selected;
            }
        }
        // Inside a function its name is also the result variable; a call
        // of that name is a recursive call (IEEE 1800-2017 13.4.1).
        for (auto frame = call_frames_.rbegin();
            frame != call_frames_.rend(); ++frame) {
            const auto active = unit_.find_declaration(frame->callable);
            if (active && active->systemverilog != nullptr
                && active->systemverilog->name == expression.text
                && active->systemverilog->callable
                && active->systemverilog->callable->function) {
                return frame->callable;
            }
        }
        const CompiledDeclarationPredicate function
            = [](const CompiledDeclarationView& candidate) {
                  return candidate.systemverilog != nullptr
                      && candidate.systemverilog->form
                          == sv::DeclarationForm::function
                      && candidate.systemverilog->callable
                      && candidate.systemverilog->callable->function;
              };
        return CompiledDesignResolver { unit_ }
            .resolve_systemverilog(
                expression.text, expression.scope, function, false)
            .unique();
    }

    [[nodiscard]] std::size_t expression_bit_width(
        const ExpressionId expression) const
    {
        const auto declaration = expression_declaration(expression);
        if (!declaration) {
            return 64U;
        }
        const auto view = unit_.find_declaration(*declaration);
        if (!view || view->systemverilog == nullptr
            || !view->systemverilog->type) {
            return 64U;
        }
        return static_cast<std::size_t>(
            view->systemverilog->type->executable_width.value_or(64U));
    }

    [[nodiscard]] static std::string formatted_integer(
        const std::int64_t value, const char format,
        const std::size_t minimum_width,
        const std::size_t expression_width,
        const bool zero_pad)
    {
        std::ostringstream stream;
        auto width = minimum_width;
        if (format == 'h' || format == 'x') {
            width = std::max(width, (expression_width + 3U) / 4U);
            stream << std::hex;
        } else if (format == 'o') {
            width = std::max(width, (expression_width + 2U) / 3U);
            stream << std::oct;
        }
        if (zero_pad || format == 'h' || format == 'x'
            || format == 'o') {
            stream << std::setfill('0');
        }
        stream << std::setw(static_cast<int>(width));
        if (format == 'c') {
            stream << static_cast<char>(value);
        } else if (format == 'h' || format == 'x'
            || format == 'o') {
            stream << static_cast<std::uint64_t>(value);
        } else {
            stream << value;
        }
        return stream.str();
    }

    [[nodiscard]] std::optional<std::string> format_effect(
        const sv::Statement& statement)
    {
        std::vector<ExpressionId> values;
        // A format literal is both the message text and the first value;
        // it formats the remaining arguments (IEEE 1800-2017 20.10).
        const auto format_literal = [&] {
            const auto view = statement.value
                ? unit_.find_expression(*statement.value)
                : std::nullopt;
            return view && view->systemverilog != nullptr
                && view->systemverilog->kind == sv::ExpressionKind::string_literal
                && view->systemverilog->decoded_string
                && *view->systemverilog->decoded_string
                    == statement.output_text;
        };
        if (statement.value && !format_literal()) {
            values.push_back(*statement.value);
        }
        for (const auto& argument : statement.task_arguments) {
            if (argument.actual) {
                values.push_back(*argument.actual);
            }
        }
        return format_values(statement.output_text, values);
    }

    /// Whether a declaration, or a function's result, has type string.
    [[nodiscard]] bool systemverilog_string_typed(
        const DeclarationId declaration) const
    {
        const auto view = unit_.find_declaration(declaration);
        if (!view || view->systemverilog == nullptr) {
            return false;
        }
        // A typedef of string names no `string` spelling but carries the
        // form of its definition (IEEE 1800-2023 6.18, 6.16).
        const auto is_string = [](const sv::TypeReference& type) {
            return type.builtin == support::SystemVerilogBuiltinType::string
                || (!type.container_form
                    && type.value_form == sv::TypeForm::string);
        };
        if (view->systemverilog->callable) {
            return is_string(view->systemverilog->callable->return_type);
        }
        return view->systemverilog->type
            && is_string(*view->systemverilog->type);
    }

    /// The literals of the enumerated type of an expression that names a
    /// variable or applies an enumeration method to one, in declaration
    /// order; null otherwise.
    [[nodiscard]] const std::vector<sv::EnumerationLiteral>*
    systemverilog_enumeration_literals(const ExpressionId expression)
    {
        const auto view = unit_.find_expression(expression);
        if (!view || view->systemverilog == nullptr) {
            return nullptr;
        }
        const auto& source = *view->systemverilog;
        if (source.kind == sv::ExpressionKind::call
            && !source.operands.empty()
            && (source.builtin_method == support::BuiltinMethod::next
                || source.builtin_method == support::BuiltinMethod::prev
                || source.builtin_method == support::BuiltinMethod::first
                || source.builtin_method == support::BuiltinMethod::last)) {
            return systemverilog_enumeration_literals(
                source.operands.front());
        }
        if (const auto dotted = systemverilog_dotted_enumeration_method(
                source)) {
            return systemverilog_declaration_enumeration_literals(
                dotted->declaration);
        }
        const auto declaration = expression_declaration(expression);
        return declaration
            ? systemverilog_declaration_enumeration_literals(*declaration)
            : nullptr;
    }

    /// The literals of a variable's enumerated type, or null.
    [[nodiscard]] const std::vector<sv::EnumerationLiteral>*
    systemverilog_declaration_enumeration_literals(
        const DeclarationId declaration) const
    {
        const auto record = unit_.find_declaration(declaration);
        if (!record || record->systemverilog == nullptr) {
            return nullptr;
        }
        std::optional<TypeId> type;
        if (record->systemverilog->type) {
            // A typedef of the compilation unit or a package is resolved
            // by name.
            auto reference = *record->systemverilog->type;
            if (!reference.target.target.valid()) {
                if (const auto effective = CompiledDesignResolver { unit_ }
                        .effective_systemverilog_type(
                            reference, record->systemverilog->scope)) {
                    reference = *effective;
                }
            }
            if (reference.target.target.valid()) {
                type = reference.target.target;
            }
        }
        if (!type && record->systemverilog->declared_type) {
            type = record->systemverilog->declared_type;
        }
        std::vector<std::uint32_t> visited_types;
        while (type) {
            if (std::ranges::find(visited_types, type->value())
                != visited_types.end()) {
                return nullptr;
            }
            visited_types.push_back(type->value());
            const auto definition = unit_.find_type(*type);
            if (!definition || definition->systemverilog == nullptr) {
                return nullptr;
            }
            if (definition->systemverilog->form
                == sv::TypeForm::enumeration) {
                return &definition->systemverilog->enumeration_literals;
            }
            if (definition->systemverilog->form != sv::TypeForm::alias
                || !definition->systemverilog->base.target.target.valid()) {
                return nullptr;
            }
            type = definition->systemverilog->base.target.target;
        }
        return nullptr;
    }

    /// The position of an enumerated value among its type's literals.
    [[nodiscard]] std::optional<std::size_t> systemverilog_enumeration_index(
        const std::vector<sv::EnumerationLiteral>& literals,
        const std::int64_t value)
    {
        for (std::size_t index { }; index < literals.size(); ++index) {
            if (evaluate_declaration(literals[index].declaration) == value) {
                return index;
            }
        }
        return std::nullopt;
    }

    /// An enumeration method of a constant receiver (IEEE 1800-2017
    /// 6.19.5): first, last, next, prev or num.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_systemverilog_enumeration_method(const sv::Expression& call)
    {
        if (call.operands.empty()) {
            return std::nullopt;
        }
        const auto* literals = systemverilog_enumeration_literals(
            call.operands.front());
        if (literals == nullptr) {
            return std::nullopt;
        }
        return systemverilog_enumeration_method_value(*literals,
            std::string_view { call.text }.substr(1U),
            [&] { return evaluate(call.operands.front()); },
            call.operands.size() > 1U
                ? evaluate(call.operands[1])
                : std::optional<std::int64_t> { 1 });
    }

    template <typename Receiver>
    [[nodiscard]] std::optional<std::int64_t>
    systemverilog_enumeration_method_value(
        const std::vector<sv::EnumerationLiteral>& literals,
        const std::string_view method, const Receiver& receiver_value,
        const std::optional<std::int64_t> step)
    {
        if (literals.empty()) {
            return std::nullopt;
        }
        if (method == "num") {
            return static_cast<std::int64_t>(literals.size());
        }
        if (method == "first") {
            return evaluate_declaration(literals.front().declaration);
        }
        if (method == "last") {
            return evaluate_declaration(literals.back().declaration);
        }
        if (method != "next" && method != "prev") {
            return std::nullopt;
        }
        const auto receiver = receiver_value();
        if (!receiver || !step || *step < 0) {
            return std::nullopt;
        }
        const auto index = systemverilog_enumeration_index(
            literals, *receiver);
        if (!index) {
            return std::nullopt;
        }
        const auto count = static_cast<std::int64_t>(literals.size());
        const auto offset = *step % count;
        const auto position = method == "next"
            ? (static_cast<std::int64_t>(*index) + offset) % count
            : (static_cast<std::int64_t>(*index) - offset + count) % count;
        return evaluate_declaration(
            literals[static_cast<std::size_t>(position)].declaration);
    }

    /// `variable.method` written without parentheses (13.4.5) for
    /// enumeration methods, possibly chained (`e.next.next`).
    struct DottedEnumerationMethods {
        std::vector<std::string> methods;
        DeclarationId declaration;
    };

    [[nodiscard]] std::optional<DottedEnumerationMethods>
    systemverilog_dotted_enumeration_method(const sv::Expression& name)
    {
        if (name.kind != sv::ExpressionKind::name) {
            return std::nullopt;
        }
        DottedEnumerationMethods result;
        auto prefix = std::string_view { name.text };
        for (auto separator = prefix.rfind('.');
            separator != std::string_view::npos;
            separator = prefix.rfind('.')) {
            const auto method = prefix.substr(separator + 1U);
            const bool final_only = method == "num" || method == "name";
            if ((!final_only && method != "first" && method != "last"
                    && method != "next" && method != "prev")
                || (final_only && !result.methods.empty())) {
                break;
            }
            result.methods.insert(result.methods.begin(), std::string { method });
            prefix = prefix.substr(0U, separator);
        }
        if (result.methods.empty()) {
            return std::nullopt;
        }
        auto root = prefix;
        if (const auto scope = root.rfind("::");
            scope != std::string_view::npos) {
            root.remove_prefix(scope + 2U);
        }
        auto declaration = result.methods.size() == 1U
            ? expression_declaration(name.id)
            : std::nullopt;
        if (!declaration) {
            const CompiledDeclarationPredicate object
                = [](const CompiledDeclarationView& candidate) {
                      return candidate.systemverilog != nullptr
                          && candidate.systemverilog->type.has_value();
                  };
            declaration = CompiledDesignResolver { unit_ }
                              .resolve_systemverilog(
                                  prefix, name.scope, object, false)
                              .unique();
        }
        const auto view = declaration
            ? unit_.find_declaration(*declaration) : std::nullopt;
        if (!view || view->systemverilog == nullptr
            || view->systemverilog->name != root
            || systemverilog_declaration_enumeration_literals(*declaration)
                == nullptr) {
            return std::nullopt;
        }
        result.declaration = *declaration;
        return result;
    }

    /// The value of a chain of enumeration methods up to, not including,
    /// a final `name` or `num`.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_dotted_enumeration_value(const DottedEnumerationMethods& dotted,
        const bool through_final)
    {
        const auto& literals = *systemverilog_declaration_enumeration_literals(
            dotted.declaration);
        auto value = evaluate_declaration(dotted.declaration);
        const auto count = through_final
            ? dotted.methods.size()
            : dotted.methods.size() - 1U;
        for (std::size_t index { }; index < count; ++index) {
            value = systemverilog_enumeration_method_value(literals,
                dotted.methods[index], [&] { return value; },
                std::optional<std::int64_t> { 1 });
        }
        return value;
    }

    /// Whether a function keeps state between calls: a static function
    /// whose variables are initialized once (IEEE 1800-2017 13.4.2).
    [[nodiscard]] bool systemverilog_retains_state(
        const DeclarationId callable) const
    {
        const auto view = unit_.find_declaration(callable);
        if (!view || view->systemverilog == nullptr
            || !view->systemverilog->callable) {
            return true;
        }
        const auto lifetime = view->systemverilog->callable->lifetime;
        if (lifetime == sv::Lifetime::static_lifetime) {
            return true;
        }
        return std::ranges::any_of(view->systemverilog->children,
            [&](const DeclarationId child) {
                const auto local = unit_.find_declaration(child);
                if (!local || local->systemverilog == nullptr
                    || local->systemverilog->form
                        != sv::DeclarationForm::variable) {
                    return false;
                }
                const auto local_lifetime = local->systemverilog->lifetime;
                return local_lifetime == sv::Lifetime::static_lifetime
                    || (lifetime == sv::Lifetime::implicit
                        && local_lifetime != sv::Lifetime::automatic
                        && local->systemverilog->initializer.has_value());
            });
    }

    /// Whether the declaration an expression names has a signed type.
    [[nodiscard]] bool expression_signed(const ExpressionId expression)
    {
        const auto declaration = expression_declaration(expression);
        const auto view = declaration
            ? unit_.find_declaration(*declaration) : std::nullopt;
        return view && view->systemverilog != nullptr
            && view->systemverilog->type
            && view->systemverilog->type->signed_value;
    }

    /// `format` with its conversions applied to `values` in order
    /// (IEEE 1800-2017 21.2.1).
    [[nodiscard]] std::optional<std::string> format_values(
        const std::string_view format,
        const std::span<const ExpressionId> values)
    {
        std::string output;
        std::size_t value_index { };
        for (std::size_t index { }; index < format.size(); ++index) {
            if (format[index] != '%') {
                output.push_back(format[index]);
                continue;
            }
            if (++index >= format.size()) {
                return std::nullopt;
            }
            if (format[index] == '%') {
                output.push_back('%');
                continue;
            }
            bool zero_pad { };
            std::size_t minimum_width { };
            if (format[index] == '0') {
                zero_pad = true;
                ++index;
            }
            while (index < format.size()
                && std::isdigit(static_cast<unsigned char>(format[index]))) {
                minimum_width = minimum_width * 10U
                    + static_cast<std::size_t>(format[index] - '0');
                ++index;
            }
            if (index >= format.size()) {
                return std::nullopt;
            }
            const auto conversion = static_cast<char>(std::tolower(
                static_cast<unsigned char>(format[index])));
            if (conversion == 'm') {
                output += call_frames_.empty()
                    ? std::string { "<elaboration>" }
                    : unit_.find_declaration(call_frames_.back().callable)
                              ->systemverilog->name;
                continue;
            }
            if (conversion == 't') {
                output += "0";
                continue;
            }
            if (value_index >= values.size()) {
                return std::nullopt;
            }
            const auto value_expression = values[value_index++];
            if (conversion == 's') {
                const auto value = evaluate_string(value_expression);
                if (!value) {
                    return std::nullopt;
                }
                output += *value;
                continue;
            }
            if (conversion != 'd' && conversion != 'h'
                && conversion != 'x' && conversion != 'o'
                && conversion != 'c' && conversion != 'b') {
                return std::nullopt;
            }
            const auto value = evaluate(value_expression);
            if (!value) {
                return std::nullopt;
            }
            if (conversion == 'b') {
                auto width = std::max(
                    minimum_width, expression_bit_width(value_expression));
                std::string bits(width, '0');
                auto raw = static_cast<std::uint64_t>(*value);
                for (std::size_t bit { }; bit < width && bit < 64U; ++bit) {
                    bits[width - bit - 1U]
                        = (raw & (std::uint64_t { 1U } << bit)) != 0U
                        ? '1'
                        : '0';
                }
                output += bits;
            } else {
                const auto bits = expression_bit_width(value_expression);
                // `%d` without a width pads to the widest value of the
                // expression's type (21.2.1.3).
                if (conversion == 'd' && !zero_pad && minimum_width == 0U
                    && bits > 0U && bits <= 64U) {
                    const auto signed_value
                        = expression_signed(value_expression);
                    const auto magnitude = signed_value
                        ? std::uint64_t { 1U } << (bits - 1U)
                        : (bits == 64U
                              ? std::numeric_limits<std::uint64_t>::max()
                              : (std::uint64_t { 1U } << bits) - 1U);
                    minimum_width = std::to_string(magnitude).size()
                        + (signed_value ? 1U : 0U);
                }
                output += formatted_integer(*value, conversion,
                    minimum_width, bits, zero_pad);
            }
        }
        for (; value_index < values.size(); ++value_index) {
            const auto value = evaluate(values[value_index]);
            if (!value) {
                return std::nullopt;
            }
            output += std::to_string(*value);
        }
        return output;
    }

    [[nodiscard]] StatementFlow execute_statement(
        const StatementId statement_id)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return execute_statement(statement_id); });
        }
        const auto view = unit_.find_statement(statement_id);
        if (!view || view->systemverilog == nullptr
            || call_frames_.empty()) {
            return StatementFlow::failed;
        }
        const auto& statement = *view->systemverilog;
        const auto execute = [&](const std::span<const StatementId> body) {
            for (const auto child : body) {
                const auto flow = execute_statement(child);
                if (flow != StatementFlow::normal) {
                    return flow;
                }
            }
            return StatementFlow::normal;
        };
        const auto assign = [&](const ExpressionId target,
                                const ExpressionId value) {
            const auto declaration = expression_declaration(target);
            if (!declaration) {
                return false;
            }
            // A step such as `i++` written as `i = i++` updates the
            // variable once.
            if (const auto record = unit_.find_expression(value);
                record && record->systemverilog != nullptr
                && record->systemverilog->kind == sv::ExpressionKind::update
                && record->systemverilog->operands.size() == 1U
                && expression_declaration(
                       record->systemverilog->operands.front())
                    == declaration) {
                return evaluate(value).has_value();
            }
            const auto string_target
                = systemverilog_string_typed(*declaration);
            auto integral = string_target
                ? std::optional<std::int64_t> { }
                : coerce_systemverilog_value(*declaration, evaluate(value));
            // A value is evaluated once, so its side effects happen once.
            auto string = integral
                ? std::optional<std::string> { }
                : evaluate_string(value);
            if (!integral && !string) {
                return false;
            }
            auto& frame = call_frames_.back();
            if (*declaration == frame.callable) {
                frame.result = integral;
                frame.string_result = std::move(string);
            } else {
                frame.values.insert_or_assign(
                    *declaration, std::move(integral));
                frame.string_values.insert_or_assign(
                    *declaration, std::move(string));
            }
            return true;
        };
        // When any case operand is unsigned, the comparison is unsigned at
        // the widest operand's width (IEEE 1800-2017 12.5).
        // The selector's and the current choice's own-width masks.
        std::optional<std::pair<std::uint64_t, std::uint64_t>> case_mask;
        const auto match_pattern = [&](const auto& self,
                                       const ExpressionId pattern_id,
                                       const std::int64_t selector,
                                       const bool pattern_matching,
                                       const bool inside_matching)
            -> std::optional<bool> {
            const auto pattern = unit_.find_expression(pattern_id);
            if (!pattern || pattern->systemverilog == nullptr) {
                return std::nullopt;
            }
            const auto& source = *pattern->systemverilog;
            if (pattern_matching
                && source.kind == sv::ExpressionKind::pattern) {
                if (source.pattern == sv::PatternKind::wildcard) {
                    return true;
                }
                if (source.pattern == sv::PatternKind::guard) {
                    if (source.operands.size() != 2U) {
                        return std::nullopt;
                    }
                    const auto bindings
                        = call_frames_.back().pattern_values;
                    const auto raw = self(
                        self, source.operands[0], selector, true, false);
                    if (!raw || !*raw) {
                        call_frames_.back().pattern_values = bindings;
                        return raw;
                    }
                    const auto guard = evaluate_nonzero(
                        source.operands[1]);
                    if (!guard || !*guard) {
                        call_frames_.back().pattern_values = bindings;
                    }
                    return guard;
                }
                if (source.pattern == sv::PatternKind::bind) {
                    if (!source.referenced_name
                        || !source.referenced_name->selected) {
                        return std::nullopt;
                    }
                    call_frames_.back().pattern_values.insert_or_assign(
                        source.referenced_name->selected->value(), selector);
                    return true;
                }
                return std::nullopt;
            }
            if (inside_matching
                && source.kind == sv::ExpressionKind::call
                && source.marker == support::ExpressionMarker::inside_range) {
                if (source.operands.size() != 2U) {
                    return std::nullopt;
                }
                const auto low = evaluate(source.operands[0]);
                const auto high = evaluate(source.operands[1]);
                if (!low || !high) {
                    return std::nullopt;
                }
                return *low <= *high
                    && selector >= *low && selector <= *high;
            }
            const auto value = evaluate(pattern_id);
            if (value && case_mask) {
                return std::optional {
                    (static_cast<std::uint64_t>(*value) & case_mask->second)
                    == (static_cast<std::uint64_t>(selector)
                        & case_mask->first) };
            }
            return value ? std::optional { *value == selector }
                         : std::nullopt;
        };
        const auto operand_signed = [&](const auto& self,
                                        const ExpressionId id)
            -> std::optional<bool> {
            const auto view = unit_.find_expression(id);
            if (!view || view->systemverilog == nullptr) {
                return std::nullopt;
            }
            const auto& record = *view->systemverilog;
            if (record.kind == sv::ExpressionKind::integer_literal
                || record.kind == sv::ExpressionKind::logic_literal) {
                const auto quote = record.text.find('\'');
                if (quote == std::string::npos) {
                    return record.text.find_first_of(".eE")
                            == std::string::npos
                        ? std::optional { true } : std::nullopt;
                }
                return quote + 1U < record.text.size()
                    && (record.text[quote + 1U] == 's'
                        || record.text[quote + 1U] == 'S');
            }
            if (record.kind == sv::ExpressionKind::unary
                && record.operands.size() == 1U
                && (record.text == "-" || record.text == "+")) {
                return self(self, record.operands.front());
            }
            if (record.kind == sv::ExpressionKind::name) {
                const auto declaration = expression_declaration(id);
                const auto found = declaration
                    ? unit_.find_declaration(*declaration) : std::nullopt;
                if (!found || found->systemverilog == nullptr
                    || !found->systemverilog->type) {
                    return std::nullopt;
                }
                const auto& type = *found->systemverilog->type;
                if (support::systemverilog_real_family(type.builtin)) {
                    return std::nullopt;
                }
                return type.signed_value
                    || support::systemverilog_builtin_default_signed(
                        type.builtin);
            }
            return std::nullopt;
        };
        const auto unsigned_case_mask = [&](const sv::Statement& selection)
            -> std::optional<std::uint64_t> {
            if (selection.case_match != sv::CaseMatchKind::exact
                || !selection.condition) {
                return std::nullopt;
            }
            std::vector<ExpressionId> operands { *selection.condition };
            for (const auto& alternative : selection.case_alternatives) {
                for (const auto choice : alternative.choices) {
                    operands.push_back(choice);
                }
            }
            bool all_signed = true;
            std::uint64_t width { };
            for (const auto operand : operands) {
                const auto is_signed = operand_signed(operand_signed, operand);
                std::set<ExpressionId> active;
                const auto operand_width = systemverilog_expression_width(
                    unit_, operand, active);
                if (!is_signed || !operand_width) {
                    return std::nullopt;
                }
                all_signed = all_signed && *is_signed;
                width = std::max(width, *operand_width);
            }
            if (all_signed || width == 0U || width >= 64U) {
                return std::nullopt;
            }
            return width;
        };
        const auto own_mask = [&](const ExpressionId id) -> std::uint64_t {
            std::set<ExpressionId> active;
            const auto width = systemverilog_expression_width(
                unit_, id, active).value_or(64U);
            return width >= 64U ? ~std::uint64_t { 0 }
                                : (std::uint64_t { 1 } << width) - 1U;
        };
        switch (statement.kind) {
        case sv::StatementKind::block:
            return execute(statement.statements);
        case sv::StatementKind::conditional: {
            if (!statement.condition) {
                return StatementFlow::failed;
            }
            const auto condition = evaluate_nonzero(*statement.condition);
                if (!condition) {
                return StatementFlow::failed;
            }
            return execute(*condition
                    ? std::span<const StatementId> { statement.statements }
                    : std::span<const StatementId> {
                        statement.else_statements });
        }
        case sv::StatementKind::selection: {
            if (!statement.condition) {
                return StatementFlow::failed;
            }
            const auto selector = evaluate(*statement.condition);
            if (!selector) {
                return StatementFlow::failed;
            }
            const auto pattern_matching
                = statement.case_match == sv::CaseMatchKind::matches;
            const auto inside_matching
                = statement.case_match == sv::CaseMatchKind::inside;
            const auto selection_mask = unsigned_case_mask(statement);
            const sv::CaseAlternative* default_alternative = nullptr;
            for (const auto& alternative :
                statement.case_alternatives) {
                if (alternative.is_default) {
                    default_alternative = &alternative;
                    continue;
                }
                for (const auto choice : alternative.choices) {
                    const auto bindings
                        = call_frames_.back().pattern_values;
                    if (selection_mask) {
                        case_mask = std::pair {
                            own_mask(*statement.condition), own_mask(choice) };
                    }
                    const auto matched = match_pattern(
                        match_pattern, choice, *selector,
                        pattern_matching, inside_matching);
                    case_mask.reset();
                    if (!matched) {
                        call_frames_.back().pattern_values = bindings;
                        return StatementFlow::failed;
                    }
                    if (!*matched) {
                        call_frames_.back().pattern_values = bindings;
                        continue;
                    }
                    const auto flow = execute(alternative.statements);
                    call_frames_.back().pattern_values = bindings;
                    return flow;
                }
            }
            return default_alternative != nullptr
                ? execute(default_alternative->statements)
                : StatementFlow::failed;
        }
        case sv::StatementKind::assignment: {
            if (!statement.target || !statement.value) {
                return StatementFlow::failed;
            }
            {
            const auto ok_assign = assign(*statement.target, *statement.value);
                return ok_assign ? StatementFlow::normal : StatementFlow::failed;
            }
        }
        case sv::StatementKind::loop: {
            if (statement.loop_repeat) {
                if (!statement.loop_limit) {
                    return StatementFlow::failed;
                }
                const auto count = evaluate(*statement.loop_limit);
                if (!count || *count < 0
                    || static_cast<std::uint64_t>(*count)
                        > maximum_systemverilog_constant_work_units) {
                    return StatementFlow::failed;
                }
                for (std::int64_t iteration { };
                    iteration < *count; ++iteration) {
                    if (!consume_constant_work_unit()) {
                        return StatementFlow::failed;
                    }
                    const auto flow = execute(statement.statements);
                    if (flow == StatementFlow::returned
                        || flow == StatementFlow::failed) {
                        return flow;
                    }
                    if (flow == StatementFlow::broke) {
                        return StatementFlow::normal;
                    }
                }
                return StatementFlow::normal;
            }
            if (statement.loop_initial) {
                const auto target = statement.target
                    ? statement.target : statement.loop_update_target;
                if (!target
                    || !assign(*target, *statement.loop_initial)) {
                    return StatementFlow::failed;
                }
            }
            // The further for-loop initializations run once, after the
            // first (IEEE 1800-2023 12.7.1).
            if (const auto initialization
                = execute(statement.loop_initializations);
                initialization != StatementFlow::normal) {
                return initialization == StatementFlow::returned
                    ? initialization
                    : StatementFlow::failed;
            }
            while (consume_constant_work_unit()) {
                if (!statement.loop_post_test && statement.condition) {
                    const auto condition = evaluate_nonzero(
                        *statement.condition);
                    if (!condition) {
                        return StatementFlow::failed;
                    }
                    if (!*condition) {
                        return StatementFlow::normal;
                    }
                }
                const auto body = execute(statement.statements);
                if (body == StatementFlow::returned
                    || body == StatementFlow::failed) {
                    return body;
                }
                if (body == StatementFlow::broke) {
                    return StatementFlow::normal;
                }
                if (statement.value) {
                    const auto target = statement.loop_update_target
                        ? statement.loop_update_target : statement.target;
                    if (!target || !assign(*target, *statement.value)) {
                        return StatementFlow::failed;
                    }
                }
                const auto update = execute(statement.loop_updates);
                if (update == StatementFlow::returned
                    || update == StatementFlow::failed) {
                    return update;
                }
                if (update == StatementFlow::broke) {
                    return StatementFlow::normal;
                }
                if (statement.loop_post_test && statement.condition) {
                    const auto condition = evaluate_nonzero(
                        *statement.condition);
                    if (!condition) {
                        return StatementFlow::failed;
                    }
                    if (!*condition) {
                        return StatementFlow::normal;
                    }
                }
            }
            return StatementFlow::failed;
        }
        case sv::StatementKind::break_loop:
            return StatementFlow::broke;
        case sv::StatementKind::continue_loop:
            return StatementFlow::continued;
        case sv::StatementKind::return_statement:
            if (systemverilog_string_typed(call_frames_.back().callable)) {
                if (statement.value) {
                    call_frames_.back().string_result
                        = evaluate_string(*statement.value);
                }
                return call_frames_.back().string_result
                    ? StatementFlow::returned
                    : StatementFlow::failed;
            }
            if (statement.value) {
                call_frames_.back().result = evaluate(*statement.value);
            }
            return call_frames_.back().result
                ? StatementFlow::returned
                : StatementFlow::failed;
        case sv::StatementKind::display:
            // A $display in a constant function call is ignored
            // (IEEE 1800-2017 13.4.3); severity tasks are reported.
            return StatementFlow::normal;
        case sv::StatementKind::report: {
            if (effects_ != nullptr && effects_->size() >= 4'096U) {
                return StatementFlow::failed;
            }
            const auto text = format_effect(statement);
            if (!text) {
                return StatementFlow::failed;
            }
            if (effects_ == nullptr) {
                return StatementFlow::normal;
            }
            const auto task = statement.assertion_severity
                    == sv::AssertionSeverity::note
                ? "$info"
                : statement.assertion_severity
                        == sv::AssertionSeverity::warning
                ? "$warning"
                : statement.assertion_severity
                        == sv::AssertionSeverity::failure
                ? "$fatal"
                : "$error";
            SpecializedHirConstantEffect effect;
            effect.severity = static_cast<
                SpecializedHirConstantEffectSeverity>(
                statement.assertion_severity);
            effect.code = effect_code_;
            effect.message = std::string { task }
                + " during " + effect_context_;
            if (!text->empty()) {
                effect.message += ": " + *text;
            }
            effect.source = statement.source;
            effects_->push_back(std::move(effect));
            return StatementFlow::normal;
        }
        case sv::StatementKind::null_statement:
            return StatementFlow::normal;
        default:
            return StatementFlow::failed;
        }
    }

    [[nodiscard]] std::optional<std::int64_t> evaluate_callable(
        const sv::Expression& expression,
        std::optional<std::string>* const string_result = nullptr)
    {
        return support::with_stack([&] {
            return evaluate_callable_in_stack(expression, string_result);
        });
    }

    [[nodiscard]] std::optional<std::int64_t> evaluate_callable_in_stack(
        const sv::Expression& expression,
        std::optional<std::string>* const string_result)
    {
        const auto callable_id = callable_declaration(expression);
        if (!callable_id || !consume_constant_work_unit()) {
            return std::nullopt;
        }
        const auto callable = unit_.find_declaration(*callable_id);
        if (!callable || callable->systemverilog == nullptr
            || !callable->systemverilog->callable) {
            return std::nullopt;
        }
        const auto& declaration = *callable->systemverilog;
        const auto& formals = declaration.callable->formals;
        if (expression.call_arguments.size() > formals.size()
            || (expression.call_arguments.empty()
                && expression.operands.size() > formals.size())) {
            return std::nullopt;
        }
        // A real result or argument is outside integral evaluation.
        const auto real_type = [](const sv::TypeReference& type) {
            return support::systemverilog_real_family(type.builtin);
        };
        if (real_type(declaration.callable->return_type)
            || std::ranges::any_of(formals, [&](const DeclarationId formal) {
                   const auto view = unit_.find_declaration(formal);
                   return view && view->systemverilog != nullptr
                       && view->systemverilog->type
                       && real_type(*view->systemverilog->type);
               })) {
            return std::nullopt;
        }
        CallFrame frame;
        frame.callable = *callable_id;
        // Actuals bind to formals by position, then by name (13.5.4).
        std::vector<std::optional<ExpressionId>> bound(formals.size());
        if (expression.call_arguments.empty()) {
            for (std::size_t index { };
                index < expression.operands.size(); ++index) {
                bound[index] = expression.operands[index];
            }
        } else {
            std::size_t positional { };
            for (const auto& association : expression.call_arguments) {
                if (!association.actual) {
                    return std::nullopt;
                }
                auto target = positional;
                if (association.formal && !association.formal->empty()) {
                    target = formals.size();
                    for (std::size_t index { }; index < formals.size();
                        ++index) {
                        const auto formal = unit_.find_declaration(
                            formals[index]);
                        if (formal && formal->systemverilog != nullptr
                            && formal->systemverilog->name
                                == *association.formal) {
                            target = index;
                            break;
                        }
                    }
                } else {
                    ++positional;
                }
                if (target >= formals.size() || bound[target]) {
                    return std::nullopt;
                }
                bound[target] = association.actual;
            }
        }
        for (std::size_t index { }; index < formals.size(); ++index) {
            if (!bound[index]) {
                continue;
            }
            const auto actual = bound[index];
            // An argument is assigned to its formal, taking the formal's
            // width and signedness (IEEE 1800-2017 13.3).
            const auto formal_view = unit_.find_declaration(formals[index]);
            auto value = evaluate(*actual);
            if (value && formal_view && formal_view->systemverilog != nullptr
                && formal_view->systemverilog->type) {
                value = fit_integral_to_type(
                    *value, *formal_view->systemverilog->type);
            }
            frame.values.emplace(formals[index], value);
            frame.string_values.emplace(
                formals[index], evaluate_string(*actual));
        }
        for (std::size_t index { }; index < formals.size(); ++index) {
            if (bound[index]) {
                continue;
            }
            const auto formal = unit_.find_declaration(formals[index]);
            if (!formal || formal->systemverilog == nullptr
                || !formal->systemverilog->initializer) {
                return std::nullopt;
            }
            frame.values.emplace(formals[index], evaluate(
                *formal->systemverilog->initializer));
            frame.string_values.emplace(formals[index], evaluate_string(
                *formal->systemverilog->initializer));
        }
        call_frames_.push_back(std::move(frame));
        for (const auto child : declaration.children) {
            const auto local = unit_.find_declaration(child);
            if (!local || local->systemverilog == nullptr
                || local->systemverilog->form
                    != sv::DeclarationForm::variable) {
                continue;
            }
            const auto initializer = local->systemverilog->initializer;
            const auto value = initializer
                ? evaluate(*initializer)
                : std::optional<std::int64_t> { 0 };
            auto string_value = initializer
                ? evaluate_string(*initializer)
                : std::nullopt;
            call_frames_.back().values.emplace(child, value);
            call_frames_.back().string_values.emplace(
                child, std::move(string_value));
        }
        const auto flow = [&]() {
            for (const auto statement : declaration.statements) {
                const auto result = execute_statement(statement);
                if (result != StatementFlow::normal) {
                    return result;
                }
            }
            return StatementFlow::normal;
        }();
        auto result = flow == StatementFlow::returned
                || (flow == StatementFlow::normal
                    && call_frames_.back().result)
            ? call_frames_.back().result
            : std::nullopt;
        if (string_result != nullptr) {
            *string_result = flow == StatementFlow::returned
                    || flow == StatementFlow::normal
                ? call_frames_.back().string_result
                : std::nullopt;
        }
        call_frames_.pop_back();
        if (result && declaration.callable->function) {
            result = fit_integral_to_type(
                *result, declaration.callable->return_type);
        }
        return result;
    }

    // An integral value truncated to a type's width and extended by its
    // signedness; a type without a bounded width keeps the value.
    [[nodiscard]] static std::int64_t fit_integral_to_type(
        const std::int64_t value, const sv::TypeReference& type)
    {
        if (!type.executable_width || *type.executable_width == 0U
            || *type.executable_width >= 64U
            || support::systemverilog_real_family(type.builtin)) {
            return value;
        }
        const auto width = static_cast<unsigned>(*type.executable_width);
        const auto mask = (std::uint64_t { 1 } << width) - 1U;
        auto bits = static_cast<std::uint64_t>(value) & mask;
        if (type.signed_value && ((bits >> (width - 1U)) & 1U) != 0U) {
            bits |= ~mask;
        }
        return static_cast<std::int64_t>(bits);
    }

    [[nodiscard]] std::optional<DeclarationId> callable_declaration(
        const vhdl::Expression& expression)
    {
        if (expression.id.valid()) {
            if (const auto cached
                = vhdl_callable_declarations_.find(expression.id);
                cached != vhdl_callable_declarations_.end()) {
                return cached->second;
            }
        }
        const bool shared = expression.id.valid()
            && initializer_memo_context_ != nullptr
            && actuals_supply_no_callable();
        if (shared) {
            std::optional<DeclarationId> callable;
            if (initializer_memo_context_->find_callable(
                    unit_.design(), expression.id, callable)) {
                vhdl_callable_declarations_.emplace(expression.id, callable);
                return callable;
            }
        }
        const auto resolved = [&]() -> std::optional<DeclarationId> {
            // A synthesized node (a qualified expression, null, ...) and an
            // attribute name (16.2) call no function: their names, if any,
            // denote no callee (gate BD2 K3).
            if (!expression.referenced_name
                || expression.marker != support::ExpressionMarker::none
                || vhdl::attribute_name_node(expression)) {
                return std::nullopt;
            }
            const auto candidate = CompiledDesignResolver { unit_ }
                                       .resolve_vhdl_callables(
                                           *expression.referenced_name,
                                           expression.scope)
                                       .unique();
            if (!candidate) {
                return std::nullopt;
            }
            const auto declaration
                = unit_.find_declaration(candidate->body);
            return declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->callable
                    && declaration->vhdl->callable->function
                ? std::optional<DeclarationId> { candidate->body }
                : std::nullopt;
        }();
        // Resolution uses immutable HIR; call-frame values stay live.
        if (expression.id.valid()) {
            vhdl_callable_declarations_.emplace(expression.id, resolved);
        }
        if (shared) {
            initializer_memo_context_->insert_callable(
                unit_.design(), expression.id, resolved);
        }
        return resolved;
    }

    /// Whether every actual of the unit is a generic constant: resolving a
    /// callable name then ignores the unit (no subprogram, package or type
    /// actual can name or supply one).
    [[nodiscard]] bool actuals_supply_no_callable()
    {
        if (!actuals_supply_no_callable_) {
            actuals_supply_no_callable_ = std::ranges::all_of(
                unit_.specialization().actual_identities,
                [&](const SpecializedHirActualIdentity& actual) {
                    const auto formal = unit_.design().find_declaration(
                        actual.declaration);
                    return formal && formal->vhdl != nullptr
                        && formal->vhdl->form
                            == vhdl::DeclarationForm::generic_constant;
                });
        }
        return *actuals_supply_no_callable_;
    }

    // A condition of this fold's integral evaluation: a STD_ULOGIC value is
    // its position here, and the condition is its implicit `??`, true for
    // '1' and 'H' only (IEEE 1076-2019 9.2.9, 16.7).
    [[nodiscard]] std::optional<std::int64_t> vhdl_untyped_condition(
        const ExpressionId expression)
    {
        const auto value = evaluate(expression);
        if (!value || !vhdl_std_ulogic_expression(expression)) {
            return value;
        }
        return *value == 3 || *value == 7 ? 1 : 0;
    }

    [[nodiscard]] StatementFlow execute_vhdl_statement(
        const StatementId statement_id)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return execute_vhdl_statement(statement_id); });
        }
        const auto view = unit_.find_statement(statement_id);
        if (!view || view->vhdl == nullptr || call_frames_.empty()) {
            return StatementFlow::failed;
        }
        const auto& statement = *view->vhdl;
        const auto execute = [&](const std::span<const StatementId> body) {
            for (const auto child : body) {
                const auto flow = execute_vhdl_statement(child);
                if (flow != StatementFlow::normal) {
                    return flow;
                }
            }
            return StatementFlow::normal;
        };
        switch (statement.kind) {
        case vhdl::StatementKind::block:
            return execute(statement.statements);
        case vhdl::StatementKind::conditional: {
            if (!statement.condition) {
                return StatementFlow::failed;
            }
            const auto condition = vhdl_untyped_condition(*statement.condition);
            if (!condition) {
                return StatementFlow::failed;
            }
            return execute(*condition != 0
                    ? std::span<const StatementId> { statement.statements }
                    : std::span<const StatementId> {
                        statement.else_statements });
        }
        case vhdl::StatementKind::selection: {
            // A matching case statement (10.9) compares by "?=", which
            // integral values do not show ('H' matches '1', '-' anything).
            if (!statement.condition || statement.matching_case) {
                return StatementFlow::failed;
            }
            const auto selector = evaluate(*statement.condition);
            if (!selector) {
                return StatementFlow::failed;
            }
            // An array choice matches only a selector of its length (IEEE
            // 1076-2008 10.9); integral values alone do not show lengths.
            std::optional<std::optional<std::int64_t>> selector_length;
            const auto array_selector_length = [&] {
                if (selector_length) {
                    return *selector_length;
                }
                selector_length = vhdl_value_shape_length(
                    *statement.condition, 0U);
                const auto view = unit_.find_expression(*statement.condition);
                const auto declaration = !*selector_length && view
                        && view->vhdl != nullptr
                        && view->vhdl->kind == vhdl::ExpressionKind::name
                        && view->vhdl->referenced_name
                        && view->vhdl->referenced_name->selected
                    ? unit_.find_declaration(
                          *view->vhdl->referenced_name->selected)
                    : std::nullopt;
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->subtype
                    && declaration->vhdl->subtype->constraints.size() == 1U) {
                    const auto& range
                        = declaration->vhdl->subtype->constraints.front();
                    const auto left = range.left ? range.left
                        : range.left_expression
                        ? evaluate(*range.left_expression)
                        : std::nullopt;
                    const auto right = range.right ? range.right
                        : range.right_expression
                        ? evaluate(*range.right_expression)
                        : std::nullopt;
                    if (left && right) {
                        *selector_length = std::max<std::int64_t>(
                            0, (range.descending ? *left - *right
                                                 : *right - *left) + 1);
                    }
                }
                return *selector_length;
            };
            const vhdl::CaseAlternative* matched = nullptr;
            const vhdl::CaseAlternative* default_alternative = nullptr;
            for (const auto& alternative : statement.alternatives) {
                if (alternative.is_default) {
                    if (default_alternative != nullptr) {
                        return StatementFlow::failed;
                    }
                    default_alternative = &alternative;
                    continue;
                }
                for (const auto choice : alternative.choices) {
                    if (const auto choice_view = unit_.find_expression(choice);
                        choice_view && choice_view->vhdl != nullptr
                        && choice_view->vhdl->kind
                            == vhdl::ExpressionKind::string_literal) {
                        const auto length = array_selector_length();
                        if (!length || !choice_view->vhdl->decoded_string) {
                            return StatementFlow::failed;
                        }
                        if (static_cast<std::int64_t>(
                                choice_view->vhdl->decoded_string->size())
                            != *length) {
                            continue;
                        }
                    }
                    const auto value = evaluate(choice);
                    if (!value) {
                        return StatementFlow::failed;
                    }
                    if (*value != *selector) {
                        continue;
                    }
                    if (matched != nullptr) {
                        return StatementFlow::failed;
                    }
                    matched = &alternative;
                }
            }
            if (matched != nullptr) {
                return execute(matched->statements);
            }
            return default_alternative != nullptr
                ? execute(default_alternative->statements)
                : StatementFlow::normal;
        }
        case vhdl::StatementKind::variable_assignment: {
            if (!statement.target || !statement.value) {
                return StatementFlow::failed;
            }
            const auto target = unit_.find_expression(*statement.target);
            if (!target || target->vhdl == nullptr
                || !target->vhdl->referenced_name
                || !target->vhdl->referenced_name->selected) {
                return StatementFlow::failed;
            }
            const auto value = evaluate(*statement.value);
            if (!value) {
                return StatementFlow::failed;
            }
            // The value belongs to the target's subtype (10.6.2.1).
            const auto variable = unit_.find_declaration(
                *target->vhdl->referenced_name->selected);
            if (variable && variable->vhdl != nullptr) {
                const auto inside = vhdl_value_in_frame_subtype(
                    *target->vhdl->referenced_name->selected, *variable->vhdl,
                    false, *value);
                if (!inside || !*inside) {
                    return StatementFlow::failed;
                }
            }
            call_frames_.back().values.insert_or_assign(
                *target->vhdl->referenced_name->selected, value);
            return StatementFlow::normal;
        }
        case vhdl::StatementKind::loop: {
            if (statement.loop_initial || statement.loop_limit) {
                if (!statement.loop_initial || !statement.loop_limit
                    || !statement.nested_scope
                    || statement.declarations.size() != 1U) {
                    return StatementFlow::failed;
                }
                const auto loop_parameter
                    = statement.declarations.front();
                const auto declaration
                    = unit_.find_declaration(loop_parameter);
                if (!declaration || declaration->vhdl == nullptr
                    || declaration->vhdl->form
                        != vhdl::DeclarationForm::constant
                    || !support::equal_ignoring_ascii_case(
                        declaration->vhdl->name,
                        statement.loop_variable)) {
                    return StatementFlow::failed;
                }
                auto value = evaluate(*statement.loop_initial);
                const auto limit = evaluate(*statement.loop_limit);
                if (!value || !limit) {
                    return StatementFlow::failed;
                }
                if ((!statement.loop_descending && *value > *limit)
                    || (statement.loop_descending && *value < *limit)) {
                    return StatementFlow::normal;
                }
                const auto finish = [&](const StatementFlow flow) {
                    call_frames_.back().values.erase(loop_parameter);
                    return flow;
                };
                while (true) {
                    if (!consume_constant_work_unit()) {
                        return finish(StatementFlow::failed);
                    }
                    call_frames_.back().values.insert_or_assign(
                        loop_parameter, value);
                    const auto flow = execute(statement.statements);
                    if (flow == StatementFlow::returned
                        || flow == StatementFlow::failed) {
                        return finish(flow);
                    }
                    if (flow == StatementFlow::broke) {
                        return finish(StatementFlow::normal);
                    }
                    if (value == limit) {
                        return finish(StatementFlow::normal);
                    }
                    const auto next = statement.loop_descending
                        ? checked_subtract(*value, 1)
                        : checked_add(*value, 1);
                    if (!next) {
                        return finish(StatementFlow::failed);
                    }
                    value = next;
                }
            }
            if (!statement.condition) {
                return StatementFlow::failed;
            }
            while (consume_constant_work_unit()) {
                const auto condition = vhdl_untyped_condition(*statement.condition);
                if (!condition) {
                    return StatementFlow::failed;
                }
                if (*condition == 0) {
                    return StatementFlow::normal;
                }
                const auto flow = execute(statement.statements);
                if (flow == StatementFlow::returned
                    || flow == StatementFlow::failed) {
                    return flow;
                }
            }
            return StatementFlow::failed;
        }
        case vhdl::StatementKind::return_statement:
            if (!statement.value) {
                return StatementFlow::failed;
            }
            call_frames_.back().result = evaluate(*statement.value);
            return call_frames_.back().result
                ? StatementFlow::returned
                : StatementFlow::failed;
        case vhdl::StatementKind::null_statement:
            return StatementFlow::normal;
        default:
            return StatementFlow::failed;
        }
    }

    [[nodiscard]] std::optional<std::int64_t> evaluate_callable(
        const vhdl::Expression& expression)
    {
        return support::with_stack(
            [&] { return evaluate_callable_in_stack(expression); });
    }

    [[nodiscard]] std::optional<std::int64_t> evaluate_callable_in_stack(
        const vhdl::Expression& expression)
    {
        const auto callable_id = callable_declaration(expression);
        if (!callable_id || !consume_constant_work_unit()) {
            return std::nullopt;
        }
        const auto callable = unit_.find_declaration(*callable_id);
        if (!callable || callable->vhdl == nullptr
            || !callable->vhdl->callable
            || callable->vhdl->callable->foreign) {
            return std::nullopt;
        }
        const auto& declaration = *callable->vhdl;
        const auto& formals = declaration.callable->formals;
        const auto actuals
            = vhdl_call_actuals_by_formal(expression, formals.size());
        if (!actuals) {
            return std::nullopt;
        }
        CallFrame frame;
        frame.callable = *callable_id;
        for (std::size_t index { }; index < formals.size(); ++index) {
            frame.values.emplace(formals[index], evaluate((*actuals)[index]));
            frame.string_values.emplace(
                formals[index], evaluate_string((*actuals)[index]));
        }
        // As evaluate_vhdl_callable: package functions depend only on their
        // arguments.
        const bool memo = initializer_memo_context_ != nullptr
            && binding_ == nullptr && declaration.callable->pure
            && vhdl_package_callable(declaration);
        // A pure function's result depends only on its arguments, so a call
        // that repeats an active call's arguments repeats it forever: it has
        // no value here.
        std::string memo_key;
        if (memo || declaration.callable->pure) {
            memo_key = std::to_string(callable_id->value());
            for (const auto formal : formals) {
                const auto& value = frame.values.at(formal);
                const auto& text = frame.string_values.at(formal);
                memo_key += value ? "|i" + std::to_string(*value) : "|-";
                memo_key += text ? "|s" + std::to_string(text->size()) + ":"
                        + *text
                                 : "|-";
            }
        }
        if (declaration.callable->pure
            && active_integral_calls_.contains(memo_key)) {
            return std::nullopt;
        }
        if (memo) {
            std::optional<std::int64_t> cached;
            std::uint64_t work_delta { };
            if (initializer_memo_context_->find_integral_call(
                    unit_.design(), memo_key, cached, work_delta)
                && consume_constant_work_unit(work_delta)) {
                return cached;
            }
        }
        const auto work_before = constant_work_units_;
        const auto hierarchy_reads_before = hierarchy_reads_;
        const bool tracked = declaration.callable->pure
            && active_integral_calls_.insert(memo_key).second;
        const auto result = execute_vhdl_integral_callable(
            declaration, std::move(frame));
        if (tracked) {
            active_integral_calls_.erase(memo_key);
        }
        if (memo && result && hierarchy_reads_ == hierarchy_reads_before) {
            initializer_memo_context_->insert_integral_call(unit_.design(),
                std::move(memo_key), result,
                constant_work_units_ - work_before);
        }
        return result;
    }

    // The scalar range of the subtype of a VHDL object (or, `result`, of a
    // function's result), its bounds evaluated in the active call frame (a
    // bound may read a formal, IEEE 1076-2008 14.4.2.1, 5.2.1):
    // `std::nullopt` when the range does not evaluate here; an engaged
    // empty value when the subtype has no range along its chain.
    struct VhdlFrameScalarRange {
        std::int64_t left { };
        std::int64_t right { };
        bool descending { };
    };
    [[nodiscard]] std::optional<std::optional<VhdlFrameScalarRange>>
    vhdl_frame_scalar_range(const DeclarationId owner,
        const vhdl::Declaration& declaration, const bool result)
    {
        // The range constraint the subtype's chain ends at depends only on
        // the declaration; its bounds are evaluated per frame.
        const auto key = (static_cast<std::uint64_t>(owner.value()) << 1U)
            | (result ? 1U : 0U);
        auto found = vhdl_frame_scalar_constraints_.find(key);
        if (found == vhdl_frame_scalar_constraints_.end()) {
            std::optional<vhdl::RangeConstraint> range;
            const auto& declared = result && declaration.callable
                ? declaration.callable->return_type
                : declaration.subtype;
            if (declared) {
                const auto effective
                    = CompiledDesignResolver { unit_ }.effective_vhdl_subtype(
                        *declared, declaration.scope);
                const auto& subtype = effective ? *effective : *declared;
                const auto constraint = std::ranges::find_if(
                    subtype.constraints,
                    [](const vhdl::RangeConstraint& candidate) {
                        return candidate.kind == vhdl::RangeKind::integer
                            || candidate.kind == vhdl::RangeKind::discrete;
                    });
                if (constraint != subtype.constraints.end()) {
                    range = *constraint;
                }
            }
            found = vhdl_frame_scalar_constraints_.emplace(key, range).first;
        }
        if (!found->second) {
            return std::optional<VhdlFrameScalarRange> { };
        }
        const auto constraint = *found->second;
        if (constraint.direction_from_bounds) {
            return std::nullopt;
        }
        const auto bound = [&](const std::optional<std::int64_t> folded,
                               const std::optional<ExpressionId> expression)
            -> std::optional<std::int64_t> {
            if (folded) {
                return folded;
            }
            return expression ? evaluate(*expression) : std::nullopt;
        };
        const auto left = bound(constraint.left, constraint.left_expression);
        const auto right
            = bound(constraint.right, constraint.right_expression);
        if (!left || !right) {
            return std::nullopt;
        }
        return std::optional { VhdlFrameScalarRange {
            *left, *right, constraint.descending } };
    }
    std::unordered_map<std::uint64_t, std::optional<vhdl::RangeConstraint>>
        vhdl_frame_scalar_constraints_;

    // Whether `value` belongs to the scalar subtype of a VHDL object or
    // function result (IEEE 1076-2008 10.6.2.1, 4.2.2.2, 10.13): unknown
    // when the subtype's range does not evaluate in the active frame. A
    // call whose execution fails such a check has no value here; it is
    // left to run time, where the check is reported.
    [[nodiscard]] std::optional<bool> vhdl_value_in_frame_subtype(
        const DeclarationId owner, const vhdl::Declaration& declaration,
        const bool result, const std::int64_t value)
    {
        const auto range = vhdl_frame_scalar_range(owner, declaration, result);
        if (!range) {
            return std::nullopt;
        }
        if (!*range) {
            return true;
        }
        const auto low = (*range)->descending ? (*range)->right
                                              : (*range)->left;
        const auto high = (*range)->descending ? (*range)->left
                                               : (*range)->right;
        return value >= low && value <= high;
    }

    [[nodiscard]] std::optional<std::int64_t> execute_vhdl_integral_callable(
        const vhdl::Declaration& declaration, CallFrame frame)
    {
        call_frames_.push_back(std::move(frame));
        const auto refuse = [&] {
            call_frames_.pop_back();
            return std::optional<std::int64_t> { };
        };
        // Each actual belongs to its formal's subtype (4.2.2.2).
        if (declaration.callable) {
            for (const auto formal : declaration.callable->formals) {
                const auto found = call_frames_.back().values.find(formal);
                const auto view = unit_.find_declaration(formal);
                if (found == call_frames_.back().values.end()
                    || !found->second || !view || view->vhdl == nullptr) {
                    continue;
                }
                const auto inside = vhdl_value_in_frame_subtype(
                    formal, *view->vhdl, false, *found->second);
                if (!inside || !*inside) {
                    return refuse();
                }
            }
        }
        for (const auto child : declaration.children) {
            const auto local = unit_.find_declaration(child);
            if (!local || local->vhdl == nullptr
                || local->vhdl->form != vhdl::DeclarationForm::variable) {
                continue;
            }
            // A variable without an initial value starts at its subtype's
            // left bound (6.4.2.4); one whose left bound is not known here
            // has no value until it is assigned.
            std::optional<std::int64_t> value;
            if (local->vhdl->initializer) {
                value = evaluate(*local->vhdl->initializer);
                if (value) {
                    const auto inside = vhdl_value_in_frame_subtype(
                        child, *local->vhdl, false, *value);
                    if (!inside || !*inside) {
                        return refuse();
                    }
                }
            } else {
                const auto range
                    = vhdl_frame_scalar_range(child, *local->vhdl, false);
                if (range && *range) {
                    value = (*range)->left;
                }
            }
            call_frames_.back().values.emplace(child, value);
        }
        StatementFlow flow = StatementFlow::normal;
        for (const auto statement : declaration.statements) {
            flow = execute_vhdl_statement(statement);
            if (flow != StatementFlow::normal) {
                break;
            }
        }
        auto result = flow == StatementFlow::returned
            ? call_frames_.back().result
            : std::nullopt;
        // The value returned belongs to the result subtype (10.13).
        if (result && declaration.callable) {
            const auto inside = vhdl_value_in_frame_subtype(
                call_frames_.back().callable, declaration, true, *result);
            if (!inside || !*inside) {
                result.reset();
            }
        }
        call_frames_.pop_back();
        return result;
    }

    // The element count of a one-dimensional value whose shape is evident
    // without evaluating its elements: a string literal, a positional
    // aggregate, a constant with such a value, or a call of a parameterless
    // function whose return statements all have such values.
    [[nodiscard]] std::optional<std::int64_t> vhdl_value_shape_length(
        const ExpressionId id, const std::size_t depth)
    {
        const auto view = unit_.find_expression(id);
        if (!view || view->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& value = *view->vhdl;
        if (value.kind == vhdl::ExpressionKind::string_literal) {
            if (value.decoded_string) {
                return static_cast<std::int64_t>(value.decoded_string->size());
            }
            return std::nullopt;
        }
        if (value.kind == vhdl::ExpressionKind::aggregate) {
            if (!vhdl::positional_aggregate(value)) {
                return std::nullopt;
            }
            return static_cast<std::int64_t>(value.associations.size());
        }
        if (value.kind == vhdl::ExpressionKind::call
            && value.marker == support::ExpressionMarker::vhdl_qualified
            && value.operands.size() == 1U) {
            return support::with_stack([&] { return vhdl_value_shape_length(value.operands.front(), depth + 1U); });
        }
        if ((value.kind != vhdl::ExpressionKind::name
                && value.kind != vhdl::ExpressionKind::call)
            || !value.referenced_name || !value.referenced_name->selected
            || !value.operands.empty()) {
            return std::nullopt;
        }
        const auto declaration = unit_.find_declaration(*value.referenced_name->selected);
        if (!declaration || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        if (declaration->vhdl->form == vhdl::DeclarationForm::constant
            && declaration->vhdl->initializer && *declaration->vhdl->initializer != id) {
            return support::with_stack([&] { return vhdl_value_shape_length(*declaration->vhdl->initializer, depth + 1U); });
        }
        if (declaration->vhdl->form != vhdl::DeclarationForm::function
            || !declaration->vhdl->callable
            || !declaration->vhdl->callable->formals.empty()
            || declaration->vhdl->statements.empty()) {
            return std::nullopt;
        }
        std::optional<std::int64_t> result;
        for (const auto statement_id : declaration->vhdl->statements) {
            const auto statement = unit_.find_statement(statement_id);
            if (!statement || statement->vhdl == nullptr
                || statement->vhdl->kind != vhdl::StatementKind::return_statement) {
                continue;
            }
            const auto length = statement->vhdl->value
                ? support::with_stack([&] { return vhdl_value_shape_length(*statement->vhdl->value, depth + 1U); })
                : std::nullopt;
            if (!length || (result && *result != *length)) {
                return std::nullopt;
            }
            result = length;
        }
        return result;
    }

    // The subtype of `obj'element` and `x.m` selected from an object
    // (IEEE 1076-2008 16.2.3, 8.3): the element subtype under the
    // prefix's element constraints.
    [[nodiscard]] std::optional<vhdl::SubtypeIndication>
    vhdl_selected_element_subtype(const ExpressionId id, const ScopeId scope,
        const std::size_t depth = 0U) const
    {
        const auto source = unit_.find_expression(id);
        if (!source || source->vhdl == nullptr) {
            return std::nullopt;
        }
        const CompiledDesignResolver resolver { unit_ };
        if (source->vhdl->kind == vhdl::ExpressionKind::name) {
            const auto declaration_id = named_declaration(
                detail::ResolutionMemo::NamedDeclaration::value_object, id,
                [](const CompiledDeclarationView& candidate) {
                    return candidate.vhdl != nullptr
                        && vhdl::is_value_object_form(candidate.vhdl->form);
                });
            const auto declaration = declaration_id
                ? unit_.find_declaration(*declaration_id)
                : std::nullopt;
            if (!declaration || declaration->vhdl == nullptr
                || !declaration->vhdl->subtype) {
                return std::nullopt;
            }
            return resolver.effective_vhdl_subtype(
                *declaration->vhdl->subtype, scope);
        }
        const bool element = source->vhdl->predefined_attribute
            == vhdl::PredefinedAttribute::element;
        if (source->vhdl->kind != vhdl::ExpressionKind::call
            || source->vhdl->operands.size() != 1U
            || (!element
                && source->vhdl->marker
                    != support::ExpressionMarker::vhdl_member)) {
            return std::nullopt;
        }
        const auto owner = support::with_stack([&] { return vhdl_selected_element_subtype(
            source->vhdl->operands.front(), scope, depth + 1U); });
        if (!owner) {
            return std::nullopt;
        }
        const vhdl::TypeDefinition* composite { };
        std::set<TypeId> visited;
        for (auto type_id = owner->type_mark.target;
             type_id.valid() && visited.insert(type_id).second;) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                break;
            }
            if (type->vhdl->form == vhdl::TypeForm::array
                || type->vhdl->form == vhdl::TypeForm::record) {
                composite = type->vhdl;
                break;
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        if (composite == nullptr) {
            return std::nullopt;
        }
        if (element) {
            if (composite->form != vhdl::TypeForm::array
                || !composite->element_subtype) {
                return std::nullopt;
            }
            return resolver.effective_vhdl_subtype(
                vhdl::constrained_element_subtype(
                    *owner, "", *composite->element_subtype),
                scope);
        }
        // The element the suffix names, by its lexical identity (15.4:
        // RecordElement::symbol, as typing's member selection compares it).
        const auto name = source->vhdl->marker_argument.empty()
            ? support::SymbolId { }
            : support::vhdl_symbol(source->vhdl->marker_argument);
        const auto member = composite->form == vhdl::TypeForm::record
                && name.valid()
            ? std::ranges::find(composite->record_elements, name,
                  &vhdl::RecordElement::symbol)
            : composite->record_elements.end();
        if (member == composite->record_elements.end()) {
            return std::nullopt;
        }
        return resolver.effective_vhdl_subtype(
            vhdl::constrained_element_subtype(
                *owner, vhdl_element_step(*member), member->subtype),
            scope);
    }

    // A value of an enumeration type is its position (16.2.2), STD_ULOGIC's
    // included. `std_ulogic_value`, when given, says whether the result is a
    // value of STD_ULOGIC, whose value records hold its character instead.
    [[nodiscard]] std::optional<std::int64_t> evaluate_vhdl_attribute(
        const vhdl::Expression& expression,
        bool* const std_ulogic_value = nullptr)
    {
        if (expression.kind != vhdl::ExpressionKind::call
            || expression.operands.empty()) {
            return std::nullopt;
        }
        // The predefined attribute typing classified the name as (16.2).
        using Attribute = vhdl::PredefinedAttribute;
        if (!expression.predefined_attribute) {
            return std::nullopt;
        }
        const auto attribute = *expression.predefined_attribute;
        switch (attribute) {
        case Attribute::left:
        case Attribute::right:
        case Attribute::low:
        case Attribute::high:
        case Attribute::length:
        case Attribute::ascending:
        case Attribute::pos:
        case Attribute::val:
        case Attribute::succ:
        case Attribute::pred:
        case Attribute::leftof:
        case Attribute::rightof:
            break;
        default:
            return std::nullopt;
        }

        const auto prefix = unit_.find_expression(
            expression.operands.front());
        if (!prefix || prefix->vhdl == nullptr) {
            return std::nullopt;
        }
        const CompiledDeclarationPredicate attribute_prefix
            = [](const CompiledDeclarationView& candidate) {
                  return candidate.vhdl != nullptr
                      && vhdl_attribute_prefix_form(
                          candidate.vhdl->form);
              };
        auto declaration_id = named_declaration(
            detail::ResolutionMemo::NamedDeclaration::attribute_prefix,
            expression.operands.front(), attribute_prefix);
        // `obj(i)'attr`: the indexed or sliced object is the named prefix
        // (IEEE 1076-2008 8.4, 8.5).
        if (!declaration_id
            && (prefix->vhdl->kind == vhdl::ExpressionKind::index
                || prefix->vhdl->kind == vhdl::ExpressionKind::slice)
            && !prefix->vhdl->operands.empty()) {
            declaration_id = named_declaration(
                detail::ResolutionMemo::NamedDeclaration::attribute_prefix,
                prefix->vhdl->operands.front(), attribute_prefix);
        }
        // `obj.elem'attr`: the object is the longest leading part of the
        // selected name that denotes one (IEEE 1076-2008 8.3). An expanded
        // name analysis stored as a STANDARD type or subtype mark
        // (`std.standard.time'low`, 8.3, 16.3: Name::standard, no
        // declaration) denotes no object: it is the type mark read below.
        const bool standard_mark = prefix->vhdl->referenced_name
            && prefix->vhdl->referenced_name->analyzed
            && prefix->vhdl->referenced_name->standard
                != support::StandardDeclaration::none;
        if (!declaration_id && !standard_mark
            && prefix->vhdl->kind == vhdl::ExpressionKind::name
            && prefix->vhdl->text.find('.') != std::string::npos) {
            const CompiledDesignResolver resolver { unit_ };
            note_unstored_spelling(
                "specialization::evaluate_vhdl_attribute_prefix_object",
                prefix->vhdl->text, prefix->vhdl->scope);
            for (auto end = prefix->vhdl->text.rfind('.');
                 !declaration_id && end != std::string::npos && end != 0U;
                 end = prefix->vhdl->text.rfind('.', end - 1U)) {
                vhdl::Name name;
                name.spelling = prefix->vhdl->text.substr(0U, end);
                name.canonical = name.spelling;
                name.source = prefix->vhdl->source;
                declaration_id = resolver
                    .resolve_vhdl(name, prefix->vhdl->scope,
                        attribute_prefix)
                    .unique();
            }
        }
        const auto declaration = declaration_id
            ? unit_.find_declaration(*declaration_id)
            : std::nullopt;
        std::optional<vhdl::SubtypeIndication> effective_subtype;
        if (declaration && declaration->vhdl != nullptr) {
            if (declaration->vhdl->subtype) {
                effective_subtype = declaration->vhdl->subtype;
            } else if (declaration->vhdl->declared_type) {
                effective_subtype.emplace();
                effective_subtype->type_mark.target
                    = *declaration->vhdl->declared_type;
                effective_subtype->type_mark.spelling
                    = declaration->vhdl->name;
            }
        }
        // A member of a package instance is the instance's 4.9 copy, which
        // analysis selected (gate BD2 K3): its subtype names the instance's
        // actuals, with no generic environment to bind.
        if (effective_subtype) {
            effective_subtype = CompiledDesignResolver { unit_ }
                .effective_vhdl_subtype(
                    *effective_subtype, expression.scope);
        }
        // A selected element of a record object (`p.x'range`) has the
        // element's subtype under the object's element constraints (IEEE
        // 1076-2008 8.3, 6.5.6.3).
        if (effective_subtype && declaration && declaration->vhdl != nullptr
            && !vhdl_type_declaration_form(declaration->vhdl->form)
            && !declaration->vhdl->callable
            && prefix->vhdl->kind == vhdl::ExpressionKind::name
            && prefix->vhdl->text.find('.') != std::string::npos) {
            // Each suffix after the object selects the element typing found
            // by its lexical identity (15.4: Name::element_positions); a
            // name typing stored no result for selects no element (gate BD2
            // K3: never found by its spelling).
            if (!prefix->vhdl->referenced_name
                || !prefix->vhdl->referenced_name->analyzed) {
                unstored_record_element(
                    "specialization::evaluate_vhdl_attribute_prefix_object",
                    *prefix->vhdl);
                return std::nullopt;
            }
            const auto& positions = prefix->vhdl->referenced_name->element_positions;
            // Leading parts that denote an object followed by suffixes
            // typing could not position select nothing evaluable; a name
            // the stored result denotes whole (an expanded name,
            // selected_parts 0) selects no element.
            if (positions.empty()
                && prefix->vhdl->referenced_name->selected_parts != 0U) {
                return std::nullopt;
            }
            for (const auto position : positions) {
                const vhdl::TypeDefinition* record { };
                std::set<TypeId> visited;
                for (auto id = effective_subtype
                         ? std::optional { effective_subtype->type_mark.target }
                         : std::nullopt;
                     id && id->valid() && visited.insert(*id).second;) {
                    const auto type = unit_.find_type(*id);
                    if (!type || type->vhdl == nullptr) {
                        break;
                    }
                    if (type->vhdl->form == vhdl::TypeForm::record) {
                        record = type->vhdl;
                        break;
                    }
                    id = type->vhdl->base.type_mark.target;
                }
                if (record == nullptr
                    || position >= record->record_elements.size()) {
                    return std::nullopt;
                }
                const auto& element = record->record_elements[position];
                effective_subtype = CompiledDesignResolver { unit_ }
                    .effective_vhdl_subtype(
                        vhdl::constrained_element_subtype(
                            *effective_subtype,
                            vhdl_element_step(element),
                            element.subtype),
                        expression.scope);
            }
        }
        // An indexed name denotes an element of the named array, so the
        // attribute is the element subtype's (IEEE 1076-2008 8.4, 16.2.3).
        // A slice or a nested selection is left to elaboration.
        // Integer indices of a multidimensional object keep the call form,
        // the object's name with one actual per index.
        const bool indexed_call = prefix->vhdl->kind == vhdl::ExpressionKind::call
            && !prefix->vhdl->operands.empty()
            && !vhdl::attribute_name_node(*prefix->vhdl)
            && prefix->vhdl->marker == support::ExpressionMarker::none;
        if (declaration && declaration->vhdl != nullptr
            && !vhdl_type_declaration_form(declaration->vhdl->form)
            && !declaration->vhdl->callable
            && (prefix->vhdl->kind == vhdl::ExpressionKind::index
                || prefix->vhdl->kind == vhdl::ExpressionKind::slice
                || indexed_call)) {
            const auto root = prefix->vhdl->operands.empty() || indexed_call
                ? std::nullopt
                : unit_.find_expression(prefix->vhdl->operands.front());
            if ((!indexed_call
                    && (prefix->vhdl->kind != vhdl::ExpressionKind::index
                        || !root || root->vhdl == nullptr
                        || root->vhdl->kind != vhdl::ExpressionKind::name))
                || !effective_subtype) {
                return std::nullopt;
            }
            const auto selectors = indexed_call
                ? prefix->vhdl->operands.size()
                : prefix->vhdl->operands.size() - 1U;
            const vhdl::TypeDefinition* array { };
            std::set<TypeId> visited;
            for (auto id = std::optional { effective_subtype->type_mark.target };
                 id && id->valid() && visited.insert(*id).second;) {
                const auto type = unit_.find_type(*id);
                if (!type || type->vhdl == nullptr) {
                    break;
                }
                if (type->vhdl->form == vhdl::TypeForm::array) {
                    array = type->vhdl;
                    break;
                }
                id = type->vhdl->base.type_mark.target;
            }
            if (array == nullptr || !array->element_subtype
                || array->array_dimensions.size() != selectors) {
                return std::nullopt;
            }
            effective_subtype = CompiledDesignResolver { unit_ }
                .effective_vhdl_subtype(
                    vhdl::constrained_element_subtype(*effective_subtype, "",
                        *array->element_subtype),
                    expression.scope);
            if (!effective_subtype) {
                return std::nullopt;
            }
        }
        if (prefix->vhdl->kind == vhdl::ExpressionKind::call
            && prefix->vhdl->operands.size() == 1U
            && (prefix->vhdl->predefined_attribute == Attribute::element
                || prefix->vhdl->marker
                    == support::ExpressionMarker::vhdl_member)) {
            effective_subtype = vhdl_selected_element_subtype(
                expression.operands.front(), expression.scope);
            if (!effective_subtype) {
                return std::nullopt;
            }
        }
        const auto* subtype = effective_subtype
            ? &*effective_subtype
            : nullptr;
        auto type_id = subtype != nullptr
                && subtype->type_mark.target.valid()
            ? std::optional { subtype->type_mark.target }
            : declaration && declaration->vhdl != nullptr
            ? declaration->vhdl->declared_type
            : std::nullopt;
        const vhdl::TypeDefinition* definition { };
        std::set<TypeId> visited_types;
        while (type_id && visited_types.insert(*type_id).second) {
            const auto type = unit_.find_type(*type_id);
            if (!type || type->vhdl == nullptr) {
                break;
            }
            definition = type->vhdl;
            if ((definition->form != vhdl::TypeForm::subtype
                    && definition->form != vhdl::TypeForm::alias
                    && definition->form != vhdl::TypeForm::scalar)
                || !definition->base.type_mark.target.valid()) {
                break;
            }
            type_id = definition->base.type_mark.target;
        }

        // The prefix's type when it is BOOLEAN, BIT, CHARACTER or STD_ULOGIC,
        // whose literals the compiler provides (IEEE 1076-2019 16.3, 16.7):
        // a retained declaration of one, or a range whose bounds the context
        // typed as one. Bounds and 'POS operands are then positions in it,
        // and a STD_ULOGIC result goes back to this fold's encoding of the
        // type's values, where '0' and '1' are 0 and 1 and no other value has
        // one.
        std::optional<support::VhdlIntrinsicEnumeration> intrinsic;
        if (definition != nullptr
            && definition->form == vhdl::TypeForm::enumeration) {
            intrinsic = vhdl_intrinsic_enumeration_type(*definition);
        }
        const auto note_intrinsic = [&](const std::optional<ExpressionId> id) {
            if (!intrinsic && id) {
                if (const auto literal = vhdl_intrinsic_literal(*id)) {
                    intrinsic = literal->first;
                }
            }
        };
        const auto std_ulogic = [&] {
            return intrinsic == support::VhdlIntrinsicEnumeration::std_ulogic;
        };
        // A CHARACTER literal bound is its position, its character code
        // (IEEE 1076-2008 16.3): of a subtype whose mark denotes CHARACTER
        // where it is written (12.3).
        const auto denotes_character = [&](const vhdl::SubtypeIndication& mark,
                                           const ScopeId scope) {
            return !mark.type_mark.target.valid()
                && !mark.type_mark.spelling.empty()
                && vhdl_subtype_intrinsic(mark, scope)
                == support::VhdlIntrinsicEnumeration::character;
        };
        const bool character_typed = [&] {
            if (definition != nullptr) {
                const auto owner
                    = unit_.find_declaration(definition->declaration);
                return denotes_character(definition->base,
                    owner && owner->vhdl != nullptr ? owner->vhdl->scope
                                                    : expression.scope);
            }
            return subtype != nullptr
                && denotes_character(*subtype, expression.scope);
        }();
        const auto bound = [&](const ExpressionId id)
            -> std::optional<std::int64_t> {
            if (const auto literal = vhdl_intrinsic_literal(id)) {
                return literal->second;
            }
            // `array (X01Z)` is bounded by X01Z'LEFT and X01Z'RIGHT.
            if (const auto position = evaluate_vhdl_attribute_position(id)) {
                return position;
            }
            if (const auto value = evaluate(id)) {
                return value;
            }
            const auto literal = unit_.find_expression(id);
            if (character_typed && literal && literal->vhdl != nullptr
                && literal->vhdl->kind == vhdl::ExpressionKind::logic_literal
                && literal->vhdl->text.size() == 3U
                && literal->vhdl->text.front() == '\'') {
                return static_cast<std::int64_t>(
                    static_cast<unsigned char>(literal->vhdl->text[1]));
            }
            return std::nullopt;
        };
        const auto concrete_range = [&](const vhdl::RangeConstraint& range)
            -> std::optional<vhdl::RangeConstraint> {
            auto result = range;
            note_intrinsic(result.left_expression);
            note_intrinsic(result.right_expression);
            // A typed literal bound is its position, whatever an earlier fold
            // of its spelling took.
            for (const auto& [endpoint, written] :
                { std::pair { &result.left, result.left_expression },
                    std::pair { &result.right, result.right_expression } }) {
                if (written) {
                    if (const auto literal = vhdl_intrinsic_literal(*written)) {
                        *endpoint = literal->second;
                    }
                }
            }
            if (!result.left && result.left_expression) {
                result.left = bound(*result.left_expression);
            }
            if (!result.right && result.right_expression) {
                result.right = bound(*result.right_expression);
            }
            return result.left && result.right
                ? std::optional { std::move(result) }
                : std::nullopt;
        };

        std::optional<vhdl::RangeConstraint> range;
        // STANDARD's BIT_VECTOR (the indication's provided type, 12.3, 16.3)
        // or a native logic vector type has no retained definition.
        const auto predefined_array = subtype != nullptr
            && (subtype->provided_type == vhdl::ProvidedType::bit_vector
                || subtype->builtin_type
                    == vhdl::BuiltinTypeIdentity::std_standard_bit_vector
                || vhdl_native_logic_vector(*subtype));
        const auto constrained_array = subtype != nullptr
            && std::ranges::any_of(
                subtype->constraints,
                [](const vhdl::RangeConstraint& candidate) {
                    return candidate.kind == vhdl::RangeKind::array_index;
                });
        const auto array_subtype = subtype != nullptr
            && ((definition != nullptr
                    && definition->form == vhdl::TypeForm::array)
                || predefined_array || constrained_array);
        if (array_subtype) {
            std::int64_t dimension { 1 };
            if (expression.operands.size() == 2U) {
                const auto selected = evaluate(expression.operands[1]);
                if (!selected) {
                    return std::nullopt;
                }
                dimension = *selected;
            } else if (expression.operands.size() != 1U) {
                return std::nullopt;
            }
            if (dimension <= 0
                || static_cast<std::uint64_t>(dimension)
                    > std::numeric_limits<std::size_t>::max()) {
                return std::nullopt;
            }
            const auto index = static_cast<std::size_t>(dimension - 1);
            if (index < subtype->constraints.size()) {
                range = concrete_range(subtype->constraints[index]);
            }
            // An unconstrained constant's length is its value's (IEEE
            // 1076-2008 5.3.2.2).
            if (!range && index == 0U && attribute == Attribute::length
                && (definition == nullptr || definition->array_dimensions.empty()
                    || definition->array_dimensions.front().unconstrained)
                && declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form == vhdl::DeclarationForm::constant
                && declaration->vhdl->initializer) {
                if (const auto value = evaluate_vhdl_value(*declaration->vhdl->initializer)) {
                    if (value->kind == VhdlConstantValue::Kind::array) {
                        return static_cast<std::int64_t>(value->elements.size());
                    }
                    if (value->kind == VhdlConstantValue::Kind::packed) {
                        const auto distance = value->packed.left_bound > value->packed.right_bound
                            ? value->packed.left_bound - value->packed.right_bound
                            : value->packed.right_bound - value->packed.left_bound;
                        return value->packed.bits.empty() ? 0 : distance + 1;
                    }
                }
                if (const auto length = vhdl_value_shape_length(
                        *declaration->vhdl->initializer, 0U)) {
                    return length;
                }
            }
            // An unconstrained constant has the bounds of its value (IEEE
            // 1076-2008 5.3.2.2): a packed value holds its two bounds, a
            // null one the bounds its producer declares.
            if (!range && index == 0U
                && (attribute == Attribute::left || attribute == Attribute::right)
                && (definition == nullptr || definition->array_dimensions.empty()
                    || definition->array_dimensions.front().unconstrained)
                && declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form == vhdl::DeclarationForm::constant
                && declaration->vhdl->initializer) {
                if (const auto value
                    = evaluate_vhdl_value(*declaration->vhdl->initializer);
                    value && value->kind == VhdlConstantValue::Kind::packed
                    && (value->packed.bits.empty()
                        || vhdl_range_width(value->packed.left_bound,
                               value->packed.right_bound)
                            == value->packed.bits.size())) {
                    return attribute == Attribute::left
                        ? value->packed.left_bound
                        : value->packed.right_bound;
                }
            }
            // An unconstrained generic constant has the bounds of the
            // actual its binding frame associates (IEEE 1076-2008
            // 6.5.6.2); 'LENGTH, 'HIGH and 'LOW do not depend on the
            // direction a literal actual takes from its context.
            if (!range && index == 0U && binding_ != nullptr && declaration_id
                && (attribute == Attribute::length || attribute == Attribute::high
                    || attribute == Attribute::low)
                && (definition == nullptr || definition->array_dimensions.empty()
                    || definition->array_dimensions.front().unconstrained)
                && declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form
                    == vhdl::DeclarationForm::generic_constant) {
                // An unassociated generic takes its default (6.5.6.2).
                auto actual = (*binding_)(*declaration_id);
                if (!actual) {
                    actual = declaration->vhdl->initializer;
                }
                const auto value = actual ? evaluate_vhdl_value(*actual)
                                          : std::nullopt;
                std::optional<std::pair<std::int64_t, std::int64_t>> bounds;
                if (value && value->kind == VhdlConstantValue::Kind::array
                    && !value->array_null) {
                    bounds = std::pair { value->array_left, value->array_right };
                } else if (value
                    && value->kind == VhdlConstantValue::Kind::packed
                    && !value->packed.bits.empty()) {
                    // One-bit elements only: the packed bounds then count
                    // elements.
                    const auto span = value->packed.left_bound
                            > value->packed.right_bound
                        ? value->packed.left_bound - value->packed.right_bound
                        : value->packed.right_bound - value->packed.left_bound;
                    if (static_cast<std::uint64_t>(span) + 1U
                        == value->packed.bits.size()) {
                        bounds = std::pair { value->packed.left_bound,
                            value->packed.right_bound };
                    }
                }
                if (bounds) {
                    const auto low = std::min(bounds->first, bounds->second);
                    const auto high = std::max(bounds->first, bounds->second);
                    return attribute == Attribute::length ? high - low + 1
                        : attribute == Attribute::high    ? high
                                                        : low;
                }
            }
            // A targetless implicit STD.STANDARD.BIT_VECTOR formal is the
            // one packed representation here whose bit count is also its
            // array-element count: every element has exactly one BIT. Keep
            // this fallback scoped to a proven formal identity, and check
            // retained actual bounds against the packed width before using
            // that one-bit representation as a length.
            const auto unconstrained_standard_bit_vector_formal = [&] {
                if (!range && index == 0U
                    && attribute == Attribute::length
                    && declaration_id && declaration
                    && declaration->vhdl != nullptr
                    && std::ranges::any_of(
                        call_frames_, [&](const CallFrame& frame) {
                            const auto callable
                                = unit_.find_declaration(frame.callable);
                            return callable && callable->vhdl != nullptr
                                && callable->vhdl->callable
                                && std::ranges::find(
                                       callable->vhdl->callable->formals,
                                       *declaration_id)
                                    != callable->vhdl->callable->formals.end();
                        })
                    && subtype != nullptr && subtype->unconstrained
                    && subtype->constraints.empty()
                    && subtype->domain == vhdl::ValueDomain::bit2
                    && !subtype->type_mark.target.valid()) {
                    // The mark's stored identity (12.3, 16.3): STANDARD's
                    // BIT_VECTOR, not a declaration that hides it; a subtype
                    // the front end made up records its predefined array
                    // type as builtin_type.
                    if (declaration->vhdl->scope.valid()) {
                        if (const auto stored = CompiledDesignResolver { unit_ }
                                .stored_vhdl_type_identity(
                                    *subtype, declaration->vhdl->scope)) {
                            return !stored->type
                                && stored->builtin_type
                                == vhdl::BuiltinTypeIdentity::
                                    std_standard_bit_vector;
                        }
                    }
                    return subtype->builtin_type
                        == vhdl::BuiltinTypeIdentity::std_standard_bit_vector;
                }
                return false;
            }();
            if (unconstrained_standard_bit_vector_formal) {
                const auto actual = evaluate_vhdl_declaration(
                    *declaration_id);
                if (actual
                    && actual->kind == VhdlConstantValue::Kind::packed) {
                    const auto actual_width = vhdl_range_width(
                        actual->packed.left_bound,
                        actual->packed.right_bound);
                    if (actual_width
                        && *actual_width == actual->packed.bits.size()
                        && *actual_width
                            <= static_cast<std::size_t>(
                                std::numeric_limits<std::int64_t>::max())) {
                        return static_cast<std::int64_t>(*actual_width);
                    }
                }
            }
            if (!range && definition != nullptr
                && definition->form == vhdl::TypeForm::array
                && index < definition->array_dimensions.size()
                && definition->array_dimensions[index].constraint) {
                range = concrete_range(
                    *definition->array_dimensions[index].constraint);
            }
        } else if (subtype != nullptr) {
            const auto constraint = std::ranges::find_if(
                subtype->constraints,
                [](const vhdl::RangeConstraint& candidate) {
                    return candidate.kind == vhdl::RangeKind::integer
                        || candidate.kind == vhdl::RangeKind::enumeration
                        || candidate.kind == vhdl::RangeKind::discrete;
                });
            // A subtype's own range whose bounds do not fold leaves the
            // attribute unknown; it is not the base type's range.
            const bool own_range = constraint != subtype->constraints.end();
            if (own_range) {
                range = concrete_range(*constraint);
            }
            if (!range && !own_range && definition != nullptr
                && definition->scalar_range) {
                range = concrete_range(*definition->scalar_range);
            }
            if (!range && !own_range && definition != nullptr
                && !definition->enumeration_literals.empty()
                && definition->enumeration_literals.size() - 1U
                    <= static_cast<std::size_t>(
                        std::numeric_limits<std::int64_t>::max())) {
                range = vhdl::RangeConstraint {
                    vhdl::RangeKind::enumeration,
                    0,
                    static_cast<std::int64_t>(
                        definition->enumeration_literals.size() - 1U),
                    std::nullopt,
                    std::nullopt,
                    false,
                    false,
                    { },
                };
            }
        }
        if (!range) {
            // The type the compiler provides that the prefix's mark, or the
            // base type mark its subtype chain ends at, denotes where it is
            // written (12.3, 13.2): a type or subtype of STD.STANDARD
            // (16.3), or STD_ULOGIC of IEEE.STD_LOGIC_1164 (16.7), by the
            // resolver's identity.
            std::string_view mark;
            ScopeId mark_scope = expression.scope;
            // The mark as analysis stored it, when the prefix has one.
            const vhdl::SubtypeIndication* mark_subtype = nullptr;
            const vhdl::Name* mark_name = nullptr;
            if (definition != nullptr) {
                // A subtype's own range that did not fold (`subtype s is
                // integer range n + f(n) downto 0`) is not its base type's.
                if ((definition->form == vhdl::TypeForm::subtype
                        || definition->form == vhdl::TypeForm::alias)
                    && !definition->base.type_mark.target.valid()
                    && std::ranges::none_of(definition->base.constraints,
                        [](const vhdl::RangeConstraint& candidate) {
                            return candidate.kind
                                != vhdl::RangeKind::array_index;
                        })) {
                    mark = definition->base.type_mark.spelling;
                    mark_subtype = &definition->base;
                    const auto owner
                        = unit_.find_declaration(definition->declaration);
                    if (owner && owner->vhdl != nullptr) {
                        mark_scope = owner->vhdl->scope;
                    }
                }
            } else if (subtype != nullptr) {
                // A subtype's own range that did not fold is not its base
                // type's.
                if (!subtype->type_mark.target.valid()
                    && std::ranges::none_of(subtype->constraints,
                        [](const vhdl::RangeConstraint& candidate) {
                            return candidate.kind != vhdl::RangeKind::array_index;
                        })) {
                    mark = subtype->type_mark.spelling;
                    mark_subtype = subtype;
                }
            } else if ((!declaration || declaration->vhdl == nullptr)
                // Only a name can be a type mark; a value prefix such as
                // `integer'image(x)'length` (IEEE 1076-2019 8.1, 16.2) has
                // no mark and nothing to look up, nor has a name typing
                // interpreted as the call of a function without actuals
                // (`vhdl_version'length`, 9.3.4, 16.2.3).
                && prefix->vhdl->kind == vhdl::ExpressionKind::name
                && prefix->vhdl->interpretation
                    != vhdl::Interpretation::function_call) {
                mark = prefix->vhdl->text;
                mark_scope = prefix->vhdl->scope;
                if (prefix->vhdl->referenced_name) {
                    mark_name = &*prefix->vhdl->referenced_name;
                }
            }
            const CompiledDesignResolver resolver { unit_ };
            // The stored identity of the written mark (12.3, 16.3); the
            // spelling only where nothing is stored (generic types bound by
            // a frame, unanalyzed units).
            const auto stored_identity
                = mark.empty() ? std::nullopt
                : mark_subtype != nullptr
                ? resolver.stored_vhdl_type_identity(*mark_subtype, mark_scope)
                : mark_name != nullptr
                ? resolver.stored_vhdl_type_identity(*mark_name, mark_scope)
                : std::nullopt;
            // A subtype the front end made up for a predefined array type
            // (STRING, BIT_VECTOR, INTEGER_VECTOR, ...) records it as
            // builtin_type: no scalar identity, no declared type (16.3).
            const bool stored_builtin = !mark.empty() && !stored_identity
                && mark_subtype != nullptr
                && mark_subtype->builtin_type
                    != vhdl::BuiltinTypeIdentity::none
                && resolver.vhdl_scope_analyzed(mark_scope);
            if (!mark.empty() && !stored_identity && !stored_builtin) {
                const auto* const written = mark_subtype != nullptr
                        && mark_subtype->written_type_mark
                    ? &*mark_subtype->written_type_mark
                    : mark_name;
                if (written != nullptr) {
                    note_unstored_name(
                        "specialization::evaluate_vhdl_attribute", *written,
                        mark_scope);
                } else {
                    note_unstored_spelling(
                        "specialization::evaluate_vhdl_attribute", mark,
                        mark_scope);
                }
            }
            const auto identity = mark.empty()
                ? CompiledVhdlTypeIdentityResolution { }
                : stored_identity
                ? *stored_identity
                : CompiledVhdlTypeIdentityResolution { };
            using Scalar = CompiledVhdlStandardScalarIdentity;
            using ScalarSubtype = CompiledVhdlStandardScalarSubtype;
            const auto scalar = identity.type ? Scalar::none
                                              : identity.standard_scalar_type;
            if (scalar == Scalar::integer) {
                // INTEGER is 64 bits for every unit of a design that has a
                // VHDL-2019 unit (IEEE 1076-2019 5.2.3.1).
                const bool vhdl_2019 = unit_.design().vhdl_wide_integer();
                const auto first
                    = identity.standard_scalar_subtype == ScalarSubtype::natural
                    ? 0
                    : identity.standard_scalar_subtype
                        == ScalarSubtype::positive
                    ? 1
                    : vhdl_2019
                    ? std::numeric_limits<std::int64_t>::min()
                    : static_cast<std::int64_t>(
                          std::numeric_limits<std::int32_t>::min());
                const auto last = vhdl_2019
                    ? std::numeric_limits<std::int64_t>::max()
                    : static_cast<std::int64_t>(
                          std::numeric_limits<std::int32_t>::max());
                range = vhdl::RangeConstraint {
                    vhdl::RangeKind::integer,
                    first,
                    last,
                    std::nullopt,
                    std::nullopt,
                    false,
                    false,
                    prefix->vhdl->source,
                };
            }
            // TIME spans the 64-bit femtosecond count and DELAY_LENGTH is its
            // nonnegative subtype (IEEE 1076-2008 16.3).
            if (!range && scalar == Scalar::time) {
                range = vhdl::RangeConstraint {
                    vhdl::RangeKind::integer,
                    identity.standard_scalar_subtype
                            == ScalarSubtype::delay_length
                        ? 0
                        : std::numeric_limits<std::int64_t>::min(),
                    std::numeric_limits<std::int64_t>::max(),
                    std::nullopt,
                    std::nullopt,
                    false,
                    false,
                    prefix->vhdl->source,
                };
            }
            // The predefined enumeration types without a HIR definition
            // (IEEE 1076-2008 16.3; IEEE 1164 STD_ULOGIC).
            std::optional<std::int64_t> last_ordinal;
            if (!intrinsic && !mark.empty()) {
                intrinsic = scalar == Scalar::boolean
                    ? std::optional { support::VhdlIntrinsicEnumeration::boolean }
                    : scalar == Scalar::bit
                    ? std::optional { support::VhdlIntrinsicEnumeration::bit }
                    : scalar == Scalar::character
                    ? std::optional {
                          support::VhdlIntrinsicEnumeration::character }
                    // The identity above is the mark's one resolution:
                    // only STANDARD's BOOLEAN, BIT and CHARACTER are
                    // predefined enumerations of no HIR definition (16.3).
                    : std::optional<support::VhdlIntrinsicEnumeration> {};
            }
            if (intrinsic) {
                last_ordinal
                    = support::vhdl_intrinsic_enumeration_last(*intrinsic);
            } else {
                // The STANDARD type declaration the stored scalar identity
                // is (16.3), by its row.
                using Row = support::StandardDeclaration;
                const auto row = scalar == Scalar::severity_level
                    ? Row::severity_level
                    : scalar == Scalar::file_open_kind ? Row::file_open_kind
                    : scalar == Scalar::file_open_status
                    ? Row::file_open_status
                    : scalar == Scalar::range_direction ? Row::range_direction
                                                       : Row::none;
                if (const auto* enumeration
                    = support::vhdl_standard_enumeration_of(row)) {
                    last_ordinal = static_cast<std::int64_t>(
                                       enumeration->literals.size())
                        - 1;
                }
            }
            if (!range && last_ordinal) {
                range = vhdl::RangeConstraint {
                    vhdl::RangeKind::enumeration,
                    0,
                    *last_ordinal,
                    std::nullopt,
                    std::nullopt,
                    false,
                    false,
                    prefix->vhdl->source,
                };
            }
        }
        if (!range || !range->left || !range->right) {
            return std::nullopt;
        }
        const auto left = *range->left;
        const auto right = *range->right;
        // T'LOW, T'HIGH and the range's values follow its direction, never
        // the bounds' order (16.2.2): (5 to 2)'LOW is 5 and no value belongs
        // to it (5.2.1). A direction inherited from a referenced range is
        // not known here; its bounds are then taken as a non-null range.
        const bool descending = range->direction_from_bounds
            ? left > right
            : range->descending;
        const auto low = support::vhdl_range_low(left, right, descending);
        const auto high = support::vhdl_range_high(left, right, descending);
        // A value of the type, from its position.
        const auto value_at = [&](const std::int64_t position)
            -> std::optional<std::int64_t> {
            if (std_ulogic_value != nullptr) {
                *std_ulogic_value = std_ulogic();
            }
            return std::optional { position };
        };
        if (attribute == Attribute::pos || attribute == Attribute::val) {
            if (expression.operands.size() != 2U) {
                return std::nullopt;
            }
            // T'POS's argument has the type T (16.2.2).
            std::optional<std::int64_t> position;
            if (attribute == Attribute::pos) {
                if (const auto literal
                    = vhdl_intrinsic_literal(expression.operands[1])) {
                    position = literal->second;
                } else {
                    // `T'POS(S'RIGHT)`: the attribute's value as a position.
                    position = evaluate_vhdl_attribute_position(
                        expression.operands[1]);
                }
            }
            if (!position) {
                position = evaluate(expression.operands[1]);
            }
            if (!position || *position < low || *position > high) {
                return std::nullopt;
            }
            return attribute == Attribute::val ? value_at(*position) : position;
        }
        // T'SUCC, T'PRED, T'LEFTOF and T'RIGHTOF of a discrete type: the
        // value at the next or previous position (16.2.2); LEFTOF and
        // RIGHTOF follow the direction of T's range.
        if (attribute == Attribute::succ || attribute == Attribute::pred
            || attribute == Attribute::leftof || attribute == Attribute::rightof) {
            if (expression.operands.size() != 2U) {
                return std::nullopt;
            }
            auto position = evaluate_vhdl_attribute_position(
                expression.operands[1]);
            if (!position) {
                position = evaluate(expression.operands[1]);
            }
            if (!position || *position < low || *position > high) {
                return std::nullopt;
            }
            const bool ascending = !descending;
            const bool next = attribute == Attribute::succ
                || (attribute == Attribute::rightof && ascending)
                || (attribute == Attribute::leftof && !ascending);
            const auto result = next ? checked_add(*position, 1)
                                     : checked_subtract(*position, 1);
            if (!result || *result < low || *result > high) {
                return std::nullopt;
            }
            return value_at(*result);
        }
        if (attribute == Attribute::left) {
            return value_at(left);
        }
        if (attribute == Attribute::right) {
            return value_at(right);
        }
        if (attribute == Attribute::low) {
            return value_at(low);
        }
        if (attribute == Attribute::high) {
            return value_at(high);
        }
        if (attribute == Attribute::ascending) {
            if (range->direction_from_bounds) {
                return std::nullopt;
            }
            return range->descending ? 0 : 1;
        }
        const auto null_range = !range->direction_from_bounds
            && (range->null
                || (range->descending ? left < right : left > right));
        if (null_range) {
            return 0;
        }
        if (range->direction_from_bounds && left != right) {
            return std::nullopt;
        }
        const auto distance = support::index_distance(left, right);
        return distance
                < static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max())
            ? std::optional {
                  static_cast<std::int64_t>(distance + 1U) }
            : std::nullopt;
    }

    [[nodiscard]] std::optional<std::int64_t>
    evaluate_vhdl_physical(const vhdl::Expression& expression)
    {
        if (expression.kind != vhdl::ExpressionKind::call
            || expression.marker != support::ExpressionMarker::vhdl_physical
            || expression.operands.size() != 1U) {
            return std::nullopt;
        }
        const std::string_view unit_name { expression.marker_argument };
        if (!expression.scope.valid()) {
            return std::nullopt;
        }
        const auto resolver = CompiledDesignResolver { unit_ };
        // A literal 12.5 typed as STANDARD's TIME (9.3.2, 5.2.4) denotes a
        // TIME unit, which has no declaration. A literal typed as a declared
        // physical type denotes the unit of that type whose designator is
        // the literal's unit name (5.2.4.1; a unit name is a simple name of
        // the type's own units, compared as interned symbols).
        bool stored_type = false;
        std::optional<DeclarationId> stored_unit;
        if (resolver.vhdl_scope_analyzed(expression.scope)
            && expression.type.kind == vhdl::TypeIdentity::Kind::standard
            && vhdl_standard_type_is(
                expression.type, support::StandardDeclaration::time)) {
            stored_type = true;
        } else if (resolver.vhdl_scope_analyzed(expression.scope)
            && expression.type.kind == vhdl::TypeIdentity::Kind::declared) {
            if (const auto type = unit_.find_type(expression.type.declared);
                type && type->vhdl != nullptr
                && type->vhdl->form == vhdl::TypeForm::physical) {
                const auto unit_symbol = support::vhdl_symbol(unit_name);
                for (const auto& candidate : type->vhdl->physical_units) {
                    if (support::vhdl_symbol(candidate.name) == unit_symbol
                        && candidate.declaration.valid()) {
                        stored_unit = candidate.declaration;
                        break;
                    }
                }
            }
        }
        vhdl::Name name;
        CompiledDeclarationResolution selected_resolution;
        if (!stored_type && !stored_unit) {
            note_unstored_spelling("specialization::evaluate_vhdl_physical",
                unit_name, expression.scope);
            name.spelling = std::string { unit_name };
            name.canonical = name.spelling;
            selected_resolution = resolver.resolve_vhdl(
                name, expression.scope,
                [&](const CompiledDeclarationView& candidate) {
                    return candidate.vhdl != nullptr
                        && std::ranges::any_of(
                            unit_.vhdl_physical_units_declared_by(
                                candidate.vhdl->id),
                            [&](const SpecializedHirUnit::VhdlTypeMember&
                                    member) {
                                return member.type->form
                                    == vhdl::TypeForm::physical
                                    && support::equal_ignoring_ascii_case(
                                        member.type
                                            ->physical_units[member.position]
                                            .name,
                                        unit_name);
                            });
                });
        }
        const auto selected_unit
            = stored_type || stored_unit ? stored_unit
                                         : selected_resolution.unique();
        if (!selected_unit) {
            if (!stored_type
                && (selected_resolution.status
                        != CompiledResolutionStatus::not_found
                    || resolver.resolve_vhdl(
                            name, expression.scope,
                            [](const CompiledDeclarationView&) {
                                return true;
                            }).status
                        != CompiledResolutionStatus::not_found)) {
                return std::nullopt;
            }
            const auto standard_unit = std::ranges::find(
                support::vhdl_time_units, unit_name,
                &std::pair<std::string_view, std::uint64_t>::first);
            if (standard_unit == support::vhdl_time_units.end()) {
                return std::nullopt;
            }
            const auto magnitude_expression = unit_.find_expression(
                expression.operands.front());
            if (magnitude_expression && magnitude_expression->vhdl != nullptr
                && magnitude_expression->vhdl->kind
                    == vhdl::ExpressionKind::real_literal) {
                const auto rounded = detail::decimal_physical_magnitude(
                    magnitude_expression->vhdl->text,
                    standard_unit->second);
                return rounded
                        && *rounded
                            <= static_cast<std::uint64_t>(
                                std::numeric_limits<std::int64_t>::max())
                    ? std::optional { static_cast<std::int64_t>(*rounded) }
                    : std::nullopt;
            }
            const auto magnitude = evaluate(expression.operands.front());
            const auto scale = static_cast<std::int64_t>(
                standard_unit->second);
            if (!magnitude
                || (*magnitude > 0
                    && *magnitude
                        > std::numeric_limits<std::int64_t>::max() / scale)
                || (*magnitude < 0
                    && *magnitude
                        < std::numeric_limits<std::int64_t>::min() / scale)) {
                return std::nullopt;
            }
            return *magnitude * scale;
        }
        std::optional<TypeId> selected_type;
        if (stored_type) {
            selected_type = expression.type.declared;
        }
        for (const auto& member : stored_type
                ? std::vector<SpecializedHirUnit::VhdlTypeMember> { }
                : unit_.vhdl_physical_units_declared_by(*selected_unit)) {
            if (member.type->form != vhdl::TypeForm::physical) {
                continue;
            }
            if (selected_type && *selected_type != member.type->id) {
                return std::nullopt;
            }
            selected_type = member.type->id;
        }
        if (!selected_type) {
            return std::nullopt;
        }
        const auto magnitude_expression = unit_.find_expression(
            expression.operands.front());
        for (const auto stored_id : { *selected_type }) {
            const auto type = unit_.find_type(stored_id);
            if (!type || type->vhdl == nullptr
                || type->vhdl->form != vhdl::TypeForm::physical) {
                continue;
            }
            const auto selected = std::ranges::find_if(
                type->vhdl->physical_units,
                [&](const vhdl::PhysicalUnit& candidate) {
                    return candidate.declaration == *selected_unit;
                });
            if (selected == type->vhdl->physical_units.end()) {
                continue;
            }
            auto scale = selected->scale_factor;
            if (!scale && !selected->scale) {
                scale = 1;
            }
            if (!scale && selected->scale) {
                scale = evaluate(*selected->scale);
            }
            if (!scale || *scale <= 0) {
                return std::nullopt;
            }
            if (magnitude_expression && magnitude_expression->vhdl != nullptr
                && magnitude_expression->vhdl->kind
                    == vhdl::ExpressionKind::real_literal) {
                const auto rounded = detail::decimal_physical_magnitude(
                    magnitude_expression->vhdl->text,
                    static_cast<std::uint64_t>(*scale));
                return rounded
                        && *rounded
                            <= static_cast<std::uint64_t>(
                                std::numeric_limits<std::int64_t>::max())
                    ? std::optional { static_cast<std::int64_t>(*rounded) }
                    : std::nullopt;
            }
            const auto magnitude = evaluate(expression.operands.front());
            if (!magnitude) {
                return std::nullopt;
            }
            if (*magnitude > 0
                && *magnitude
                    > std::numeric_limits<std::int64_t>::max() / *scale) {
                return std::nullopt;
            }
            if (*magnitude < 0
                && *magnitude
                    < std::numeric_limits<std::int64_t>::min() / *scale) {
                return std::nullopt;
            }
            return *magnitude * *scale;
        }
        return std::nullopt;
    }

    template <typename Expression>
    [[nodiscard]] std::optional<std::int64_t> evaluate_expression(
        const Expression& expression)
    {
        using Kind = decltype(expression.kind);
        constexpr bool systemverilog
            = std::is_same_v<Expression, sv::Expression>;
        if constexpr (!systemverilog) {
            // INTEGER(x) of a REAL value rounds to the nearest integer
            // (IEEE 1076-2008 9.3.6).
            if ((expression.kind == Kind::call
                    || expression.kind == Kind::index)
                && !expression.operands.empty()) {
                const auto operand = expression.kind == Kind::index
                    ? (expression.operands.size() == 2U
                            ? std::optional { expression.operands[1] }
                            : std::nullopt)
                    : (expression.operands.size() == 1U
                            ? std::optional { expression.operands[0] }
                            : std::nullopt);
                auto mark = vhdl_call_designator(expression);
                const vhdl::Name* mark_name = vhdl_call_mark_name(expression);
                if (expression.kind == Kind::index) {
                    const auto designator = unit_.find_expression(
                        expression.operands.front());
                    mark = designator && designator->vhdl != nullptr
                        ? std::string_view { designator->vhdl->text }
                        : std::string_view { };
                    mark_name = designator && designator->vhdl != nullptr
                            && designator->vhdl->referenced_name
                        ? &*designator->vhdl->referenced_name
                        : nullptr;
                }
                if (operand && !mark.empty()
                    && vhdl_integer_type_mark(
                        expression, mark, expression.scope, mark_name)) {
                    if (const auto real = vhdl_real_expression(*operand)) {
                        const auto rounded = std::round(*real);
                        if (std::isfinite(rounded)
                            && rounded >= static_cast<double>(
                                std::numeric_limits<std::int64_t>::min())
                            && rounded < static_cast<double>(
                                std::numeric_limits<std::int64_t>::max())) {
                            return static_cast<std::int64_t>(rounded);
                        }
                    }
                }
            }
        }
        if constexpr (!systemverilog) {
            // A physical value multiplied or divided by a REAL is rounded to
            // its primary unit (IEEE 1076-2008 9.2.7).
            const auto physical_operation
                = vhdl_folded_operation(expression).operation;
            if (expression.kind == Kind::binary
                && expression.operands.size() == 2U
                && (physical_operation == vhdl::PredefinedOperation::multiply
                    || physical_operation
                        == vhdl::PredefinedOperation::divide)) {
                const auto is_real_literal = [&](const ExpressionId id) {
                    const auto operand = unit_.find_expression(id);
                    return operand && operand->vhdl != nullptr
                        && operand->vhdl->kind == Kind::real_literal;
                };
                // Elaboration folds a physical literal to its primary-unit
                // count, keeping the physical type as its nominal type; an
                // untyped integer literal is universal_integer (9.2.7).
                const auto physical_literal = [&](const ExpressionId id) {
                    const auto operand = unit_.find_expression(id);
                    return operand && operand->vhdl != nullptr
                        && ((operand->vhdl->kind == Kind::call
                                && operand->vhdl->marker
                                    == support::ExpressionMarker::
                                        vhdl_physical)
                            || (operand->vhdl->kind == Kind::integer_literal
                                && !operand->vhdl->nominal_type.empty()));
                };
                const auto& left = expression.operands[0];
                const auto& right = expression.operands[1];
                std::optional<std::int64_t> physical;
                std::optional<double> factor;
                if (physical_literal(left) && is_real_literal(right)) {
                    physical = evaluate(left);
                    factor = vhdl_real_expression(right);
                } else if (physical_operation
                        == vhdl::PredefinedOperation::multiply
                    && is_real_literal(left) && physical_literal(right)) {
                    physical = evaluate(right);
                    factor = vhdl_real_expression(left);
                }
                if (physical && factor) {
                    const auto scaled = physical_operation
                            == vhdl::PredefinedOperation::multiply
                        ? static_cast<double>(*physical) * *factor
                        : (*factor == 0.0
                                ? std::numeric_limits<double>::infinity()
                                : static_cast<double>(*physical) / *factor);
                    const auto rounded = std::round(scaled);
                    if (std::isfinite(rounded)
                        && rounded >= static_cast<double>(
                            std::numeric_limits<std::int64_t>::min())
                        && rounded < static_cast<double>(
                            std::numeric_limits<std::int64_t>::max())) {
                        return static_cast<std::int64_t>(rounded);
                    }
                    return std::nullopt;
                }
            }
        }
        if constexpr (systemverilog) {
            if (const auto dotted
                = systemverilog_dotted_enumeration_method(expression)) {
                // Folded only inside constant functions, as for the
                // parenthesized methods.
                return dotted->methods.back() == "name"
                        || (call_frames_.empty()
                            && dotted->methods.back() != "num")
                    ? std::nullopt
                    : evaluate_dotted_enumeration_value(*dotted, true);
            }
        }
        // A character literal that fits more than one overload is
        // ambiguous (IEEE 1076-2019 12.5): no value, so that the lowering
        // that follows reports it.
        if constexpr (!systemverilog) {
            if (expression.kind == Kind::logic_literal
                && expression.ambiguous_literal) {
                return std::nullopt;
            }
        }
        if (expression.kind == Kind::integer_literal
            || expression.kind == Kind::boolean_literal
            || expression.kind == Kind::logic_literal) {
            const auto literal = [&]() -> std::optional<std::int64_t> {
                if constexpr (systemverilog) {
                    if (expression.kind == Kind::logic_literal) {
                        if (expression.text.starts_with("svconst-v3:")) {
                            return parse_systemverilog_canonical(
                                expression.text);
                        }
                        if (const auto bits
                            = canonical_systemverilog_bits(expression.id)) {
                            const auto quote
                                = expression.text.find('\'');
                            const bool signed_literal
                                = quote != std::string::npos
                                && quote + 1U < expression.text.size()
                                && (expression.text[quote + 1U] == 's'
                                    || expression.text[quote + 1U] == 'S');
                            return parse_systemverilog_bits(
                                *bits, signed_literal);
                        }
                    }
                }
                return parse_integral_identity(expression.text);
            }();
            if constexpr (!systemverilog) {
                // A decimal integer literal with an exponent (`2E9`, IEEE
                // 1076-2008 15.5.2).
                if (!literal && expression.kind == Kind::integer_literal
                    && expression.text.find('#') == std::string::npos) {
                    const auto exponent_at = expression.text.find_first_of("eE");
                    if (exponent_at != std::string::npos) {
                        std::string mantissa;
                        for (const auto character : expression.text.substr(0, exponent_at)) {
                            if (character != '_') {
                                mantissa.push_back(character);
                            }
                        }
                        auto exponent_text = expression.text.substr(exponent_at + 1U);
                        if (!exponent_text.empty() && exponent_text.front() == '+') {
                            exponent_text.erase(0, 1);
                        }
                        std::int64_t value { };
                        std::int64_t exponent { };
                        const auto parsed_mantissa = std::from_chars(mantissa.data(),
                            mantissa.data() + mantissa.size(), value);
                        const auto parsed_exponent = std::from_chars(exponent_text.data(),
                            exponent_text.data() + exponent_text.size(), exponent);
                        if (!mantissa.empty() && parsed_mantissa.ec == std::errc { }
                            && parsed_mantissa.ptr == mantissa.data() + mantissa.size()
                            && parsed_exponent.ec == std::errc { }
                            && parsed_exponent.ptr == exponent_text.data() + exponent_text.size()
                            && exponent >= 0 && exponent <= 18) {
                            for (std::int64_t step { }; step < exponent; ++step) {
                                if (__builtin_mul_overflow(value, std::int64_t { 10 }, &value)) {
                                    return std::nullopt;
                                }
                            }
                            return value;
                        }
                    }
                }
            }
            if constexpr (!systemverilog) {
                // A character literal of a user enumeration type (resolved
                // by its context, IEEE 1076-2008 9.3.2) is its position in
                // that type, not a bit value. BIT, CHARACTER and the IEEE
                // logic types keep their established encodings.
                if (expression.kind == Kind::logic_literal
                    && expression.type.kind == vhdl::TypeIdentity::Kind::declared) {
                    if (const auto ordinal = vhdl_user_character_ordinal(
                            expression.type.declared, expression.text)) {
                        return ordinal;
                    }
                }
                // A CHARACTER or STD_ULOGIC literal is its position in its
                // type (16.3, 16.7): this fold's value of every enumeration
                // value, '0' of STD_ULOGIC included.
                if (expression.kind == Kind::logic_literal) {
                    if (const auto intrinsic
                        = vhdl_intrinsic_literal(expression.id);
                        intrinsic
                        && (intrinsic->first
                                == support::VhdlIntrinsicEnumeration::character
                            || intrinsic->first
                                == support::VhdlIntrinsicEnumeration::
                                    std_ulogic)) {
                        return intrinsic->second;
                    }
                }
            }
            if (literal || systemverilog
                || expression.kind != Kind::logic_literal) {
                return literal;
            }
        }
        if constexpr (!systemverilog) {
            if (expression.kind == Kind::string_literal) {
                return vhdl_string_literal_holds_bits(expression)
                    ? parse_vhdl_bit_string(expression.text)
                    : std::nullopt;
            }
        }
        if (expression.kind == Kind::name
            || (!systemverilog
                && expression.kind == Kind::logic_literal)) {
            if constexpr (systemverilog) {
                for (auto frame = call_frames_.rbegin();
                    frame != call_frames_.rend()
                    && expression.referenced_name
                    && expression.referenced_name->selected;
                    ++frame) {
                    if (const auto value = frame->pattern_values.find(
                            expression.referenced_name->selected->value());
                        value != frame->pattern_values.end()) {
                        return value->second;
                    }
                }
            }
            if constexpr (!systemverilog) {
                const CompiledDeclarationPredicate value_declaration
                    = [](const CompiledDeclarationView& candidate) {
                          return candidate.vhdl != nullptr
                              && vhdl_evaluable_value_form(
                                  candidate.vhdl->form);
                      };
                const auto declaration = named_declaration(
                    detail::ResolutionMemo::NamedDeclaration::evaluable_value,
                    expression.id, value_declaration);
                if (declaration) {
                    // A member of a package is held by no call frame or
                    // generic binding, so it has its declaration's value; a
                    // member of a package instance is the instance's 4.9 copy
                    // analysis selected (gate BD2 K3), whose initializer
                    // names the instance's actuals.
                    for (auto frame = call_frames_.rbegin();
                        frame != call_frames_.rend(); ++frame) {
                        if (const auto value = frame->values.find(
                                *declaration);
                            value != frame->values.end()) {
                            return value->second;
                        }
                    }
                    if (binding_ != nullptr) {
                        if (const auto actual = (*binding_)(*declaration)) {
                            if (*actual == expression.id) {
                                return std::nullopt;
                            }
                            return evaluate(*actual);
                        }
                    }
                    return evaluate_declaration(*declaration);
                }
                // An object alias has the value of the object it denotes
                // (IEEE 1076-2008 6.6.2).
                const CompiledDeclarationPredicate alias_declaration
                    = [](const CompiledDeclarationView& candidate) {
                          return candidate.vhdl != nullptr
                              && candidate.vhdl->form
                              == vhdl::DeclarationForm::alias;
                      };
                if (const auto alias = named_declaration(
                        detail::ResolutionMemo::NamedDeclaration::alias,
                        expression.id, alias_declaration)) {
                    const auto view = unit_.find_declaration(*alias);
                    if (view && view->vhdl != nullptr) {
                        if (view->vhdl->initializer
                            && *view->vhdl->initializer != expression.id) {
                            return evaluate(*view->vhdl->initializer);
                        }
                        if (view->vhdl->alias_target
                            && view->vhdl->alias_target->selected
                            && *view->vhdl->alias_target->selected
                                != *alias) {
                            return evaluate_declaration(
                                *view->vhdl->alias_target->selected);
                        }
                    }
                }
                // A parameterless function called by its name (`limit`,
                // IEEE 1076-2008 9.3.4) evaluates like the call.
                const CompiledDeclarationPredicate function_declaration
                    = [](const CompiledDeclarationView& candidate) {
                          return candidate.vhdl != nullptr
                              && candidate.vhdl->form
                              == vhdl::DeclarationForm::function;
                      };
                if (named_declaration(
                        detail::ResolutionMemo::NamedDeclaration::function,
                        expression.id, function_declaration)) {
                    if (const auto value = evaluate_vhdl_value(expression.id)) {
                        if (const auto integral
                            = vhdl_scalar_integral(*value, expression.id)) {
                            return integral;
                        }
                    }
                }
                if (const auto hierarchy = hierarchy_identities_.find(
                        std::string { expression.text });
                    hierarchy != hierarchy_identities_.end()) {
                    ++hierarchy_reads_;
                    return hierarchy->second;
                }
                if (const auto ordinal
                    = vhdl_predefined_enumeration_ordinal(expression)) {
                    return ordinal;
                }
                return parse_integral_identity(expression.text);
            }
            if (expression.referenced_name) {
                // A binding substitutes the actual of a parameter the
                // caller specializes (a class value parameter, 8.25).
                if (binding_ != nullptr && expression.referenced_name->selected) {
                    if (const auto actual = (*binding_)(
                            *expression.referenced_name->selected)) {
                        if (*actual == expression.id) {
                            return std::nullopt;
                        }
                        return evaluate(*actual);
                    }
                }
                if (expression.referenced_name->selected) {
                    // A member of a structure parameter (`P.m`, 7.2.1).
                    const auto selected_view = unit_.find_declaration(
                        *expression.referenced_name->selected);
                    const auto dot = expression.text.find('.');
                    if (dot != std::string::npos && selected_view
                        && selected_view->systemverilog != nullptr
                        && selected_view->systemverilog->name
                            == std::string_view { expression.text }.substr(
                                0U, dot)) {
                        return systemverilog_member_value(
                            *expression.referenced_name->selected,
                            std::string_view { expression.text }.substr(
                                dot + 1U));
                    }
                    if (const auto value = evaluate_declaration(
                            *expression.referenced_name->selected)) {
                        return value;
                    }
                }
                std::optional<std::int64_t> overload_value;
                for (const auto declaration :
                    expression.referenced_name->overloads) {
                    const auto value = evaluate_declaration(declaration);
                    if (!value) {
                        continue;
                    }
                    if (overload_value && *overload_value != *value) {
                        return std::nullopt;
                    }
                    overload_value = value;
                }
                if (overload_value) {
                    return overload_value;
                }
            }
            if constexpr (systemverilog) {
                // A member of a structure parameter (`P.m`, 7.2.1) the
                // reference left unresolved.
                if (const auto dot = expression.text.find('.');
                    dot != std::string::npos) {
                    const auto prefix = expression.text.substr(0U, dot);
                    const auto source_order = expression.referenced_name
                        ? expression.referenced_name->source_order
                        : 0U;
                    auto declaration = find_actual_declaration(
                        prefix, expression.scope, systemverilog,
                        source_order);
                    if (!declaration) {
                        declaration = find_systemverilog_package_declaration(
                            prefix, expression.scope, source_order);
                    }
                    if (declaration) {
                        const auto selected
                            = unit_.find_declaration(*declaration);
                        if (selected && selected->systemverilog != nullptr
                            && selected->systemverilog->type
                            && systemverilog_packed_members(
                                *selected->systemverilog->type)) {
                            return systemverilog_member_value(*declaration,
                                std::string_view { expression.text }.substr(
                                    dot + 1U));
                        }
                    }
                }
            }
            const auto source_order = [&] {
                if constexpr (systemverilog) {
                    return expression.referenced_name
                        ? expression.referenced_name->source_order
                        : std::uint64_t { 0U };
                }
                return std::uint64_t { 0U };
            }();
            if (const auto declaration = find_actual_declaration(
                    expression.text, expression.scope, systemverilog,
                    source_order)) {
                // A member of a structure parameter (`P.m`) is not the
                // whole parameter's value.
                const auto selected = unit_.find_declaration(*declaration);
                if (systemverilog && selected
                    && selected->systemverilog != nullptr) {
                    if (const auto hierarchy = hierarchy_identities_.find(
                            std::string { expression.text });
                        hierarchy != hierarchy_identities_.end()
                        && systemverilog_genvar_hides(unit_.design(),
                            expression.scope,
                            selected->systemverilog->scope,
                            expression.text)) {
                        ++hierarchy_reads_;
                        return hierarchy->second;
                    }
                }
                const auto dot = expression.text.find('.');
                if (dot != std::string::npos && selected
                    && selected->systemverilog != nullptr
                    && selected->systemverilog->name
                        == std::string_view { expression.text }.substr(
                            0U, dot)) {
                    if constexpr (systemverilog) {
                        return systemverilog_member_value(*declaration,
                            std::string_view { expression.text }.substr(
                                dot + 1U));
                    }
                    return std::nullopt;
                }
                return evaluate_declaration(*declaration);
            }
            if (const auto declaration
                = find_systemverilog_package_declaration(
                    expression.text, expression.scope, source_order)) {
                return evaluate_declaration(*declaration);
            }
            if (const auto hierarchy = hierarchy_identities_.find(
                    std::string { expression.text });
                hierarchy != hierarchy_identities_.end()) {
                ++hierarchy_reads_;
                    return hierarchy->second;
            }
            return parse_integral_identity(expression.text);
        }
        // A VHDL user operator is a call of the function typing chose
        // (12.5).
        if constexpr (!systemverilog) {
            if (vhdl_user_operator_call(expression)) {
                const auto value = evaluate_vhdl_overloaded_operator(expression);
                return value && value->kind == VhdlConstantValue::Kind::integer
                    ? std::optional { value->integer }
                    : std::nullopt;
            }
        }
        // An increment or decrement in a constant function updates its
        // variable and yields the old (post) or new (pre) value (IEEE
        // 1800-2017 11.4.2); elsewhere it is not a constant.
        if constexpr (systemverilog) {
            if (expression.kind == Kind::update) {
                if (expression.operands.size() != 1U
                    || call_frames_.empty()) {
                    return std::nullopt;
                }
                const auto operand = unit_.find_expression(
                    expression.operands.front());
                if (!operand || operand->systemverilog == nullptr
                    || operand->systemverilog->kind != Kind::name) {
                    return std::nullopt;
                }
                const auto source_order
                    = operand->systemverilog->referenced_name
                    ? operand->systemverilog->referenced_name->source_order
                    : 0U;
                const auto declaration = find_actual_declaration(
                    operand->systemverilog->text,
                    operand->systemverilog->scope, systemverilog,
                    source_order);
                if (!declaration) {
                    return std::nullopt;
                }
                auto& frame = call_frames_.back();
                const auto found = frame.values.find(*declaration);
                if (found == frame.values.end() || !found->second) {
                    return std::nullopt;
                }
                const auto old_value = *found->second;
                const bool increment = expression.text.ends_with("++");
                const auto new_value = increment
                    ? checked_add(old_value, 1)
                    : checked_subtract(old_value, 1);
                if (!new_value) {
                    return std::nullopt;
                }
                frame.values.insert_or_assign(*declaration, *new_value);
                return expression.text.starts_with("post")
                    ? std::optional<std::int64_t> { old_value }
                    : new_value;
            }
        }
        if (expression.kind == Kind::unary
            || expression.kind == Kind::update) {
            if (expression.operands.size() != 1U) {
                return std::nullopt;
            }
            // The predefined NOT of an array is elementwise (IEEE 1076-2008
            // 9.2.2): an array value has no integer result.
            if constexpr (!systemverilog) {
                if (!expression.resolved_declaration
                    && vhdl_array_typed(expression.operands.front())) {
                    return std::nullopt;
                }
                const auto folded = vhdl_folded_operation(expression);
                if (folded.operation == vhdl::PredefinedOperation::none) {
                    return std::nullopt;
                }
                const auto operand = evaluate(expression.operands.front());
                return operand ? vhdl_integer_unary(folded, *operand)
                               : std::nullopt;
            } else {
                const auto operand = evaluate(expression.operands.front());
                return operand
                    ? evaluate_unary(expression.text, *operand)
                    : std::nullopt;
            }
        }
        if (expression.kind == Kind::binary) {
            if (expression.operands.size() != 2U) {
                return std::nullopt;
            }
            // An unsized `'1`, `'x` or `'z` fills the operation's width,
            // which an integer value cannot express (5.7.1).
            if constexpr (systemverilog) {
                const auto fill_literal = [&](const auto operand) {
                    const auto record = unit_.find_expression(operand);
                    if (!record || record->systemverilog == nullptr
                        || record->systemverilog->kind
                            != Kind::logic_literal) {
                        return false;
                    }
                    const auto& text = record->systemverilog->text;
                    return text.size() == 2U && text.front() == '\''
                        && std::string_view { "1xXzZ?" }.find(text[1])
                            != std::string_view::npos;
                };
                if (fill_literal(expression.operands[0])
                    || fill_literal(expression.operands[1])) {
                    return std::nullopt;
                }
            }
            if constexpr (systemverilog) {
                // `type(a) == type(b)` compares two types for a match (IEEE
                // 1800-2017 6.23, 6.22.1).
                const auto type_operator = [&](const ExpressionId id) {
                    const auto record = unit_.find_expression(id);
                    return record && record->systemverilog != nullptr
                        && record->systemverilog->kind == Kind::call
                        && record->systemverilog->marker
                            == support::ExpressionMarker::sv_type;
                };
                const auto operation = normalized_token(expression.text);
                if ((operation == "==" || operation == "!="
                        || operation == "===" || operation == "!==")
                    && type_operator(expression.operands[0])
                    && type_operator(expression.operands[1])) {
                    const auto left_type
                        = describe_systemverilog_expression_type(
                            unit_, expression.operands[0]);
                    const auto right_type
                        = describe_systemverilog_expression_type(
                            unit_, expression.operands[1]);
                    if (!left_type || !right_type) {
                        return std::nullopt;
                    }
                    const bool equal = systemverilog_types_match(
                        *left_type, *right_type);
                    return operation == "!=" || operation == "!=="
                        ? !equal
                        : equal;
                }
            }
            // An array operand read as an integer has lost its length and
            // the order of its elements: the predefined relations order it
            // lexicographically (IEEE 1076-2008 9.2.3), the predefined
            // logical operators apply elementwise (9.2.2). Only the typed
            // value evaluator, which keeps them, folds such an operation.
            bool array_operands { };
            [[maybe_unused]] VhdlFoldedOperation folded;
            if constexpr (!systemverilog) {
                folded = vhdl_folded_operation(expression);
                if (folded.operation == vhdl::PredefinedOperation::none) {
                    return std::nullopt;
                }
                array_operands = !expression.resolved_declaration
                    && (vhdl_array_typed(expression.operands[0])
                        || vhdl_array_typed(expression.operands[1]));
                if (array_operands) {
                    const auto typed = evaluate_vhdl_binary(
                        expression.id, expression);
                    if (typed
                        && typed->kind == VhdlConstantValue::Kind::integer) {
                        return typed->integer;
                    }
                }
                // A relation of floating-point operands (IEEE 1076-2008
                // 9.2.3) compares their static REAL values, which this
                // integral evaluation does not hold.
                if (!array_operands && !expression.resolved_declaration
                    && vhdl_real_relation(folded.operation)
                    && (vhdl_real_operand(expression.operands[0])
                        || vhdl_real_operand(expression.operands[1]))) {
                    const auto left
                        = vhdl_real_expression(expression.operands[0]);
                    const auto right = left
                        ? vhdl_real_expression(expression.operands[1])
                        : std::nullopt;
                    if (!left || !right) {
                        return std::nullopt;
                    }
                    using P = vhdl::PredefinedOperation;
                    switch (folded.operation) {
                    case P::eq:
                        return *left == *right ? 1 : 0;
                    case P::ne:
                        return *left != *right ? 1 : 0;
                    case P::lt:
                        return *left < *right ? 1 : 0;
                    case P::le:
                        return *left <= *right ? 1 : 0;
                    case P::gt:
                        return *left > *right ? 1 : 0;
                    default:
                        return *left >= *right ? 1 : 0;
                    }
                }
            }
            const auto left = array_operands
                ? std::nullopt
                : evaluate(expression.operands[0]);
            const auto right = array_operands
                ? std::nullopt
                : evaluate(expression.operands[1]);
            if (left && right) {
                if constexpr (!systemverilog) {
                    const auto value
                        = vhdl_integer_binary(folded, *left, *right);
                    return value ? vhdl_integer(*value) : std::nullopt;
                } else {
                    return evaluate_binary(expression.text, *left, *right);
                }
            }
            bool inequality { };
            if constexpr (!systemverilog) {
                if (folded.operation != vhdl::PredefinedOperation::eq
                    && folded.operation != vhdl::PredefinedOperation::ne) {
                    return std::nullopt;
                }
                inequality = folded.operation == vhdl::PredefinedOperation::ne;
            } else {
                const auto operation = normalized_token(expression.text);
                if (operation != "==" && operation != "!="
                    && operation != "===" && operation != "!==") {
                    return std::nullopt;
                }
                inequality = operation == "!=" || operation == "!==";
            }
            const auto left_string = evaluate_string(
                expression.operands[0]);
            const auto right_string = evaluate_string(
                expression.operands[1]);
            if (!left_string || !right_string) {
                return std::nullopt;
            }
            const bool equal = *left_string == *right_string;
            return inequality ? !equal : equal;
        }
        if constexpr (systemverilog) {
            if (expression.kind == Kind::concatenation
                || expression.kind == Kind::replication
                || expression.kind == Kind::index
                || expression.kind == Kind::slice) {
                const auto bits = canonical_systemverilog_bits(
                    expression.id);
                if (!bits || bits->size() > 63U
                    || std::ranges::any_of(*bits, [](const char bit) {
                           return bit != '0' && bit != '1';
                       })) {
                    return std::nullopt;
                }
                std::uint64_t value { };
                for (const auto bit : *bits) {
                    value = (value << 1U)
                        | static_cast<std::uint64_t>(bit == '1');
                }
                return static_cast<std::int64_t>(value);
            }
            if (expression.kind == Kind::call
                && expression.text == "?:"
                && expression.operands.size() == 3U) {
                const auto condition = evaluate_nonzero(
                    expression.operands[0]);
                return condition
                    ? evaluate(expression.operands[*condition ? 1U : 2U])
                    : std::nullopt;
            }
            if (expression.kind == Kind::call
                && expression.system_tf == support::SystemTf::isunbounded) {
                if (expression.operands.size() != 1U) {
                    return std::nullopt;
                }
                const auto unbounded
                    = evaluate_systemverilog_unbounded_expression(
                        expression.operands.front());
                return unbounded
                    ? std::optional<std::int64_t> { *unbounded ? 1 : 0 }
                    : std::nullopt;
            }
            if (expression.kind == Kind::call
                && (expression.system_tf == support::SystemTf::signed_conversion
                    || expression.system_tf == support::SystemTf::unsigned_conversion)) {
                return expression.operands.size() == 1U
                    ? evaluate(expression.operands.front())
                    : std::nullopt;
            }
            // A size cast `N'(v)` keeps v when v fits as a nonnegative value
            // of either signedness, and reduces an unsigned operand modulo
            // 2**N (IEEE 1800-2017 6.24.1).
            if (systemverilog && expression.kind == Kind::call
                && expression.marker == support::ExpressionMarker::sv_cast
                && expression.operands.size() == 1U) {
                const auto width = parse_unsigned(
                    std::string_view { expression.marker_argument }, 10U);
                if (!width || *width == 0U || *width > 63U) {
                    return std::nullopt;
                }
                const auto operand = evaluate(expression.operands.front());
                if (!operand) {
                    return std::nullopt;
                }
                const auto modulus = std::int64_t { 1 }
                    << static_cast<unsigned>(*width);
                if (*operand >= 0 && *operand < modulus / 2) {
                    return operand;
                }
                const auto operand_view = unit_.find_expression(
                    expression.operands.front());
                if (operand_view && operand_view->systemverilog != nullptr
                    && operand_view->systemverilog->kind == Kind::call
                    && operand_view->systemverilog->system_tf == support::SystemTf::unsigned_conversion) {
                    return ((*operand % modulus) + modulus) % modulus;
                }
                return std::nullopt;
            }
            if (expression.kind == Kind::call
                && expression.system_tf == support::SystemTf::clog2) {
                if (expression.operands.size() != 1U) {
                    return std::nullopt;
                }
                const auto operand_id = expression.operands.front();
                const auto operand = evaluate(operand_id);
                if (!operand) {
                    return std::nullopt;
                }
                std::set<ExpressionId> active;
                auto operand_width = systemverilog_expression_width(
                    unit_, operand_id, active);
                if (!operand_width && *operand < 0) {
                    // An unsized decimal integer is at least 32 bits wide.
                    // Keep this fallback limited to the direct unary form;
                    // other expressions need an actual width to interpret a
                    // negative scalar as a packed unsigned bit pattern.
                    const auto unary = unit_.find_expression(operand_id);
                    if (!unary || unary->systemverilog == nullptr
                        || unary->systemverilog->kind != sv::ExpressionKind::unary
                        || unary->systemverilog->text != "-"
                        || unary->systemverilog->operands.size() != 1U) {
                        return std::nullopt;
                    }
                    const auto literal = unit_.find_expression(
                        unary->systemverilog->operands.front());
                    const auto literal_value = literal
                            && literal->systemverilog != nullptr
                            && literal->systemverilog->kind
                                == sv::ExpressionKind::integer_literal
                        ? parse_integral_identity(
                              literal->systemverilog->text)
                        : std::nullopt;
                    if (!literal_value || *literal_value < 0
                        || *literal_value
                            > std::numeric_limits<std::int32_t>::max()) {
                        return std::nullopt;
                    }
                    operand_width = 32U;
                }
                if (operand_width
                    && (*operand_width == 0U
                        || *operand_width
                        > static_cast<std::uint64_t>(
                            std::numeric_limits<std::int64_t>::max()))) {
                    return std::nullopt;
                }
                // This scalar evaluator cannot hold an arbitrary-width
                // unsigned value. For a negative signed scalar at width>64,
                // however, unsigned interpretation is greater than 2^63 and
                // below 2^width; its $clog2 is exactly the operand width.
                if (*operand < 0 && operand_width
                    && *operand_width > 64U) {
                    return static_cast<std::int64_t>(*operand_width);
                }
                auto magnitude = static_cast<std::uint64_t>(*operand);
                if (operand_width && *operand_width < 64U) {
                    magnitude &= (std::uint64_t { 1 } << *operand_width) - 1U;
                }
                std::int64_t result { };
                if (magnitude > 1U) {
                    --magnitude;
                    while (magnitude != 0U) {
                        ++result;
                        magnitude >>= 1U;
                    }
                }
                return result;
            }
            // `$bits` of a typedef or a variable is its packed width
            // (IEEE 1800-2017 20.6.2).
            if (expression.kind == Kind::call
                && expression.system_tf == support::SystemTf::bits
                && expression.operands.size() == 1U) {
                if (const auto value = evaluate_callable(expression)) {
                    return value;
                }
                if (const auto bits = systemverilog_named_bits(
                        expression.operands.front())) {
                    return static_cast<std::int64_t>(*bits);
                }
                return std::nullopt;
            }
            // Enumeration methods are folded inside constant functions. In
            // other expressions this width-free evaluator would lose the
            // value's enumerated type (its width and signedness) that
            // `$signed` and mixed-sign comparisons depend on (11.8.1).
            if (expression.kind == Kind::call
                && (expression.builtin_method
                        == support::BuiltinMethod::first
                    || expression.builtin_method
                        == support::BuiltinMethod::last
                    || expression.builtin_method
                        == support::BuiltinMethod::next
                    || expression.builtin_method
                        == support::BuiltinMethod::prev
                    || expression.builtin_method
                        == support::BuiltinMethod::num)) {
                if (call_frames_.empty()
                    && expression.builtin_method
                        != support::BuiltinMethod::num) {
                    return std::nullopt;
                }
                return evaluate_systemverilog_enumeration_method(expression);
            }
            if (expression.kind == Kind::call) {
                return evaluate_callable(expression);
            }
        }
        if constexpr (!systemverilog) {
            if (const auto physical = evaluate_vhdl_physical(expression)) {
                return physical;
            }
            if (const auto attribute = evaluate_vhdl_attribute(expression)) {
                return attribute;
            }
            if (expression.kind == Kind::call) {
                const CompiledDeclarationPredicate type_declaration
                    = [](const CompiledDeclarationView& candidate) {
                          return candidate.vhdl != nullptr
                              && vhdl_type_declaration_form(
                                  candidate.vhdl->form);
                      };
                const auto conversion = named_declaration(
                    detail::ResolutionMemo::NamedDeclaration::type,
                    expression.id, type_declaration);
                const bool predefined_scalar_conversion
                    = vhdl_integer_type_mark(expression,
                        vhdl_call_designator(expression), expression.scope,
                        vhdl_call_mark_name(expression));
                if (expression.operands.size() == 1U
                    && (conversion
                        || predefined_scalar_conversion
                        || expression.marker == support::ExpressionMarker::vhdl_qualified)) {
                    return evaluate(expression.operands.front());
                }
                if (const auto bound = evaluate_vhdl_fixed_bound(expression)) {
                    return *bound;
                }
                return evaluate_callable(expression);
            }
            if (expression.kind == Kind::conditional
                && expression.operands.size() == 3U) {
                const auto condition = evaluate(expression.operands[0]);
                if (!condition) {
                    return std::nullopt;
                }
                return evaluate(expression.operands[*condition != 0
                        ? 1U
                        : 2U]);
            }
        }
        return std::nullopt;
    }

    // Whether a $sformatf argument has a signed type; nothing when the
    // type is not known here.
    [[nodiscard]] std::optional<bool> format_argument_signed(
        const ExpressionId id)
    {
        const auto view = unit_.find_expression(id);
        if (!view || view->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& record = *view->systemverilog;
        const auto signed_type = [](const sv::TypeReference& type) {
            return type.signed_value
                || support::systemverilog_builtin_default_signed(
                    type.builtin);
        };
        if (record.kind == sv::ExpressionKind::integer_literal) {
            return true;
        }
        if (record.kind == sv::ExpressionKind::logic_literal) {
            const auto quote = record.text.find('\'');
            return quote != std::string::npos && quote + 1U < record.text.size()
                && (record.text[quote + 1U] == 's'
                    || record.text[quote + 1U] == 'S');
        }
        if (record.kind == sv::ExpressionKind::unary
            && record.operands.size() == 1U
            && (record.text == "-" || record.text == "+")) {
            return format_argument_signed(record.operands.front());
        }
        if (record.kind == sv::ExpressionKind::name) {
            const auto declaration = expression_declaration(id);
            const auto found = declaration
                ? unit_.find_declaration(*declaration) : std::nullopt;
            if (!found || found->systemverilog == nullptr
                || !found->systemverilog->type) {
                return std::nullopt;
            }
            return signed_type(*found->systemverilog->type);
        }
        if (record.kind == sv::ExpressionKind::call) {
            const auto callable = callable_declaration(record);
            const auto found = callable
                ? unit_.find_declaration(*callable) : std::nullopt;
            if (!found || found->systemverilog == nullptr
                || !found->systemverilog->callable) {
                return std::nullopt;
            }
            return signed_type(found->systemverilog->callable->return_type);
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::string> format_constant_string(
        const sv::Expression& expression)
    {
        const auto format = evaluate_string(expression.operands.front());
        if (!format) {
            return std::nullopt;
        }
        std::string result;
        std::size_t argument = 1U;
        for (std::size_t index = 0; index < format->size(); ++index) {
            const auto character = (*format)[index];
            if (character != '%') {
                result.push_back(character);
                continue;
            }
            ++index;
            std::optional<std::size_t> field;
            std::size_t digits { };
            while (index < format->size()
                && std::isdigit(static_cast<unsigned char>(
                    (*format)[index]))) {
                digits = digits * 10U
                    + static_cast<std::size_t>((*format)[index] - '0');
                field = digits;
                ++index;
            }
            if (index >= format->size()) {
                return std::nullopt;
            }
            const auto conversion = static_cast<char>(std::tolower(
                static_cast<unsigned char>((*format)[index])));
            if (conversion == '%') {
                result.push_back('%');
                continue;
            }
            if (argument >= expression.operands.size()) {
                return std::nullopt;
            }
            const auto operand = expression.operands[argument++];
            if (conversion == 's') {
                auto text = evaluate_string(operand);
                // An integral value formats as its bytes, most significant
                // first, without leading NULs (IEEE 1800-2017 21.2.1.2).
                if (!text) {
                    if (const auto value = evaluate(operand)) {
                        std::set<ExpressionId> active;
                        const auto width = std::clamp<std::uint64_t>(
                            systemverilog_expression_width(unit_, operand, active)
                                .value_or(64U), 8U, 64U);
                        text.emplace();
                        for (auto shift = static_cast<int>((width + 7U) / 8U) * 8 - 8;
                             shift >= 0; shift -= 8) {
                            const auto byte = static_cast<char>(
                                (static_cast<std::uint64_t>(*value) >> shift)
                                & 0xffU);
                            if (byte != '\0' || !text->empty()) {
                                text->push_back(byte);
                            }
                        }
                    }
                }
                if (!text) {
                    return std::nullopt;
                }
                if (field && text->size() < *field) {
                    text->insert(0, *field - text->size(), ' ');
                }
                result += *text;
                continue;
            }
            const auto value = evaluate(operand);
            if (!value) {
                return std::nullopt;
            }
            std::set<ExpressionId> active;
            const auto width = static_cast<std::size_t>(std::clamp<std::uint64_t>(
                systemverilog_expression_width(unit_, operand, active)
                    .value_or(32U), 1U, 64U));
            const auto mask = width >= 64U ? ~std::uint64_t { 0 }
                : (std::uint64_t { 1 } << width) - 1U;
            const auto bits = static_cast<std::uint64_t>(*value) & mask;
            const auto signedness = format_argument_signed(operand);
            if (!signedness) {
                return std::nullopt;
            }
            const bool is_signed = *signedness;
            std::string text;
            std::size_t natural { };
            if (conversion == 'c') {
                result.push_back(static_cast<char>(bits & 0xffU));
                continue;
            }
            // %p of an enumeration value is its literal name; of another
            // integral value, its unpadded decimal (IEEE 1800-2017 21.2.1.7).
            if (conversion == 'p') {
                if (const auto* literals
                    = systemverilog_enumeration_literals(operand)) {
                    if (const auto literal_index
                        = systemverilog_enumeration_index(*literals, *value)) {
                        result += (*literals)[*literal_index].name;
                        continue;
                    }
                }
                if (is_signed && width < 64U
                    && ((bits >> (width - 1U)) & 1U) != 0U) {
                    result += std::to_string(
                        static_cast<std::int64_t>(bits | ~mask));
                } else if (is_signed && width == 64U) {
                    result += std::to_string(static_cast<std::int64_t>(bits));
                } else {
                    result += std::to_string(bits);
                }
                continue;
            }
            if (conversion == 'd') {
                if (is_signed && width < 64U
                    && ((bits >> (width - 1U)) & 1U) != 0U) {
                    text = std::to_string(static_cast<std::int64_t>(
                        bits | ~mask));
                } else if (is_signed && width == 64U) {
                    text = std::to_string(static_cast<std::int64_t>(bits));
                } else {
                    text = std::to_string(bits);
                }
                // The default field holds the largest value of the width
                // (IEEE 1800-2017 21.2.1.3).
                const auto largest = is_signed
                    ? std::to_string(width >= 64U
                          ? std::numeric_limits<std::uint64_t>::max() / 2U + 1U
                          : std::uint64_t { 1 } << (width - 1U))
                    : std::to_string(mask);
                natural = largest.size() + (is_signed ? 1U : 0U);
            } else if (conversion == 'h' || conversion == 'x'
                || conversion == 'b' || conversion == 'o') {
                const unsigned shift = conversion == 'b' ? 1U
                    : conversion == 'o' ? 3U : 4U;
                natural = (width + shift - 1U) / shift;
                auto remaining = bits;
                do {
                    text.insert(text.begin(),
                        "0123456789abcdef"[remaining & ((1U << shift) - 1U)]);
                    remaining >>= shift;
                } while (remaining != 0U);
                if (!field && text.size() < natural) {
                    text.insert(0, natural - text.size(), '0');
                }
            } else {
                return std::nullopt;
            }
            const auto target = field ? *field : natural;
            if (text.size() < target) {
                text.insert(0, target - text.size(),
                    conversion == 'd' ? ' ' : '0');
            }
            result += text;
        }
        if (argument != expression.operands.size()) {
            return std::nullopt;
        }
        return result;
    }

    template <typename Expression>
    [[nodiscard]] std::optional<std::string> evaluate_string_expression(
        const Expression& expression)
    {
        using Kind = decltype(expression.kind);
        constexpr bool systemverilog
            = std::is_same_v<Expression, sv::Expression>;
        if (expression.kind == Kind::string_literal) {
            return expression.decoded_string;
        }
        if constexpr (systemverilog) {
            if (const auto dotted
                = systemverilog_dotted_enumeration_method(expression);
                dotted && dotted->methods.back() == "name") {
                const auto* literals
                    = systemverilog_declaration_enumeration_literals(
                        dotted->declaration);
                const auto value = evaluate_dotted_enumeration_value(
                    *dotted, false);
                if (!value) {
                    return std::nullopt;
                }
                const auto index = systemverilog_enumeration_index(
                    *literals, *value);
                return index ? (*literals)[*index].name : std::string { };
            }
        }
        if (expression.kind == Kind::name) {
            if constexpr (!systemverilog) {
                const CompiledDeclarationPredicate value_declaration
                    = [](const CompiledDeclarationView& candidate) {
                          return candidate.vhdl != nullptr
                              && vhdl_evaluable_value_form(
                                  candidate.vhdl->form);
                      };
                const auto declaration = named_declaration(
                    detail::ResolutionMemo::NamedDeclaration::evaluable_value,
                    expression.id, value_declaration);
                if (!declaration) {
                    return std::nullopt;
                }
                // A member of a package instance is the instance's 4.9 copy
                // analysis selected (gate BD2 K3).
                return evaluate_string_declaration(*declaration);
            }
            if (expression.referenced_name) {
                if (expression.referenced_name->selected) {
                    if (const auto value = evaluate_string_declaration(
                            *expression.referenced_name->selected)) {
                        return value;
                    }
                }
                std::optional<std::string> overload_value;
                for (const auto declaration :
                    expression.referenced_name->overloads) {
                    const auto value = evaluate_string_declaration(
                        declaration);
                    if (!value) {
                        continue;
                    }
                    if (overload_value && *overload_value != *value) {
                        return std::nullopt;
                    }
                    overload_value = value;
                }
                if (overload_value) {
                    return overload_value;
                }
            }
            const auto source_order = [&] {
                if constexpr (systemverilog) {
                    return expression.referenced_name
                        ? expression.referenced_name->source_order
                        : std::uint64_t { 0U };
                }
                return std::uint64_t { 0U };
            }();
            if (const auto declaration = find_actual_declaration(
                    expression.text, expression.scope, systemverilog,
                    source_order)) {
                return evaluate_string_declaration(*declaration);
            }
            if (const auto declaration
                = find_systemverilog_package_declaration(
                    expression.text, expression.scope, source_order)) {
                return evaluate_string_declaration(*declaration);
            }
            return std::nullopt;
        }
        if (expression.kind == Kind::concatenation) {
            if (expression.operands.empty()) {
                return std::nullopt;
            }
            std::string result;
            for (const auto operand : expression.operands) {
                const auto value = evaluate_string(operand);
                if (!value
                    || value->size()
                        > std::numeric_limits<std::size_t>::max()
                            - result.size()) {
                    return std::nullopt;
                }
                result += *value;
            }
            return result;
        }
        if constexpr (!systemverilog) {
            // A VHDL qualified expression preserves its operand value. Fold
            // only an unconstrained subtype whose resolved declaration proves
            // it is the predefined STD.STANDARD.STRING type.
            if (expression.kind == Kind::call
                && expression.marker == support::ExpressionMarker::vhdl_qualified
                && expression.operands.size() == 1U) {
                const auto qualified_type = vhdl_marked_subtype(expression);
                const auto effective_type = qualified_type
                    ? CompiledDesignResolver { unit_ }
                          .effective_vhdl_subtype(
                              *qualified_type, expression.scope)
                    : std::nullopt;
                if (effective_type
                    && vhdl_is_predefined_standard_string(
                        unit_, *effective_type, expression.scope)
                    && effective_type->constraints.empty()
                    && effective_type->unconstrained) {
                    return evaluate_string(expression.operands.front());
                }
            }
            // VHDL's predefined string concatenation is represented as a
            // binary operator by the parser. Keep this evaluator restricted
            // to the predefined operator and string-valued operands so a
            // user overload is never folded as string concatenation.
            if (expression.kind == Kind::binary
                && expression.operands.size() == 2U
                && vhdl::applied_operator(expression).operation
                    == vhdl::PredefinedOperation::concatenate) {
                auto left = evaluate_string(expression.operands.front());
                const auto right = evaluate_string(
                    expression.operands.back());
                if (!left || !right
                    || right->size()
                        > std::numeric_limits<std::size_t>::max()
                            - left->size()) {
                    return std::nullopt;
                }
                left->append(*right);
                return left;
            }
        }
        if constexpr (systemverilog) {
            if (expression.kind == Kind::call
                && expression.text == "?:"
                && expression.operands.size() == 3U) {
                const auto condition = evaluate(expression.operands[0]);
                return condition
                    ? evaluate_string(expression.operands[*condition != 0
                            ? 1U
                            : 2U])
                    : std::nullopt;
            }
            if (expression.kind == Kind::call
                && expression.builtin_method == support::BuiltinMethod::name
                && expression.operands.size() == 1U) {
                const auto* literals = systemverilog_enumeration_literals(
                    expression.operands.front());
                const auto value = literals == nullptr
                    ? std::nullopt
                    : evaluate(expression.operands.front());
                if (!value) {
                    return std::nullopt;
                }
                const auto index = systemverilog_enumeration_index(
                    *literals, *value);
                // A value outside the enumeration has an empty name.
                return index ? (*literals)[*index].name : std::string { };
            }
            // $sformatf in a constant expression (IEEE 1800-2017 21.3.3),
            // for the integral and string conversions.
            if (expression.kind == Kind::call
                && expression.system_tf == support::SystemTf::sformatf
                && !expression.operands.empty()) {
                return format_constant_string(expression);
            }
            // A constant function returning a string (13.4.3).
            if (expression.kind == Kind::call) {
                if (const auto callable = callable_declaration(expression);
                    callable && systemverilog_string_typed(*callable)
                    && !systemverilog_retains_state(*callable)) {
                    std::optional<std::string> result;
                    static_cast<void>(evaluate_callable(expression, &result));
                    return result;
                }
            }
        } else {
            if (expression.kind == Kind::conditional
                && expression.operands.size() == 3U) {
                const auto condition = evaluate(expression.operands[0]);
                return condition
                    ? evaluate_string(expression.operands[*condition != 0
                            ? 1U
                            : 2U])
                    : std::nullopt;
            }
        }
        return std::nullopt;
    }

    /// Parses `declaration`'s actual into actuals_, string_actuals_,
    /// actual_vhdl_packed_values_ and actual_declarations_ once.
    // The character of a one-element composite actual identity
    // (`vhdlcomposite-v1;...;value=Z`), none for any other identity.
    [[nodiscard]] static std::optional<char> std_ulogic_composite_identity(
        const std::string_view identity)
    {
        constexpr std::string_view prefix { "vhdlcomposite-v1;" };
        constexpr std::string_view marker { ";value=" };
        const auto at = identity.rfind(marker);
        if (!identity.starts_with(prefix) || at == std::string_view::npos
            || identity.size() != at + marker.size() + 1U) {
            return std::nullopt;
        }
        const auto state = identity.back();
        constexpr std::string_view states { "UX01ZWLH-" };
        return states.find(state) != std::string_view::npos
            ? std::optional { state }
            : std::nullopt;
    }

    /// The expression that gives a VHDL constant or generic constant its
    /// value in this evaluation (IEEE 1076-2008 6.5.6.2, 14.4.2.1), read
    /// after the value forms of an actual the specialization holds; none
    /// when no expression this evaluator can evaluate gives it:
    ///  - a formal generic of a block statement of this unit: the actual
    ///    its block's generic map associates, written in the enclosing
    ///    region of this same unit (11.2); the default only when the map
    ///    leaves the formal unassociated or associates `open`; none for an
    ///    individual association;
    ///  - another generic for which the specialization holds an actual:
    ///    none (an actual expression of the instantiating unit means
    ///    nothing here), unless the actual is the formal's own default;
    ///  - otherwise the initializer: a constant's value, the default of a
    ///    generic no actual is given for.
    [[nodiscard]] std::optional<ExpressionId> vhdl_value_expression(
        const DeclarationId id, const vhdl::Declaration& declaration)
    {
        if (declaration.form != vhdl::DeclarationForm::generic_constant) {
            return declaration.initializer;
        }
        if (block_generic_actuals_ == nullptr) {
            block_generic_actuals_ = vhdl_block_generic_actuals(unit_);
        }
        if (const auto block = block_generic_actuals_->find(id.value());
            block != block_generic_actuals_->end()) {
            if (block->second.individual) {
                return std::nullopt;
            }
            return block->second.expression ? block->second.expression
                                            : declaration.initializer;
        }
        if (const auto* const actual
            = unit_.specialization().actual_identities.find(id)) {
            return actual->actual_expression && declaration.initializer
                    && *actual->actual_expression == *declaration.initializer
                ? declaration.initializer
                : std::nullopt;
        }
        return declaration.initializer;
    }

    std::shared_ptr<const detail::ResolutionMemo::VhdlBlockGenericActuals>
        block_generic_actuals_;

    void ensure_actual(const DeclarationId declaration)
    {
        if (!resolved_actuals_.insert(declaration).second) {
            return;
        }
        const auto* const actual
            = unit_.specialization().actual_identities.find(declaration);
        if (actual == nullptr) {
            return;
        }
        auto value = coerce_systemverilog_value(actual->declaration,
            parse_integral_identity(actual->identity));
        // An actual's identity holds a STD_ULOGIC '0' or '1' as its bit,
        // and any of the nine values as its one-element packed value; this
        // fold holds the position (16.7). A formal's parameter value is the
        // position already.
        if (unit_.language() == Language::vhdl && !actual->parameter_value
            && ((value && (*value == 0 || *value == 1))
                || (!value && actual->actual_expression)
                || (!value && actual->vhdl_packed_value
                    && actual->vhdl_packed_value->bits.size() == 1U))) {
            const auto formal = unit_.find_declaration(actual->declaration);
            if (formal && formal->vhdl != nullptr && formal->vhdl->subtype
                && vhdl_subtype_intrinsic(
                       *formal->vhdl->subtype, formal->vhdl->scope)
                    == support::VhdlIntrinsicEnumeration::std_ulogic) {
                const auto literal = !value && actual->actual_expression
                    ? vhdl_intrinsic_literal(*actual->actual_expression)
                    : std::nullopt;
                if (value) {
                    *value += 2;
                } else if (literal
                    && literal->first
                        == support::VhdlIntrinsicEnumeration::std_ulogic) {
                    // A literal actual, or the formal's default (6.5.6.2).
                    value = literal->second;
                } else if (const auto encoded
                    = std_ulogic_composite_identity(actual->identity)) {
                    // An actual the enclosing region evaluated (an attribute,
                    // a function or another generic) is recorded by the
                    // character it has (14.4.2.1, 16.7).
                    value = support::vhdl_intrinsic_enumeration_position(
                        support::VhdlIntrinsicEnumeration::std_ulogic,
                        std::string { '\'', *encoded, '\'' });
                } else if (actual->vhdl_packed_value
                    && actual->vhdl_packed_value->bits.size() == 1U) {
                    // STD_ULOGIC's literals are upper case or '-'.
                    const auto bit = actual->vhdl_packed_value->bits.front();
                    const char spelled[] { '\'',
                        bit >= 'a' && bit <= 'z'
                            ? static_cast<char>(bit - 'a' + 'A')
                            : bit,
                        '\'' };
                    value = support::vhdl_intrinsic_enumeration_position(
                        support::VhdlIntrinsicEnumeration::std_ulogic,
                        std::string_view { spelled, 3U });
                }
            }
        }
        actuals_.emplace(actual->declaration, value);
        string_actuals_.emplace(actual->declaration,
            parse_systemverilog_string_identity(actual->identity));
        if (actual->vhdl_packed_value) {
            actual_vhdl_packed_values_.emplace(
                actual->declaration, *actual->vhdl_packed_value);
        }
        if (actual->vhdl_boolean_array_value) {
            actual_vhdl_boolean_array_values_.emplace(
                actual->declaration,
                *actual->vhdl_boolean_array_value);
        }
        if (actual->vhdl_record_value) {
            actual_vhdl_record_values_.emplace(
                actual->declaration, *actual->vhdl_record_value);
        }
        if (actual->vhdl_elaborated_bits) {
            elaborated_actuals_.insert(actual->declaration);
        }
        if (actual->actual_declaration
            && *actual->actual_declaration != actual->declaration) {
            actual_declarations_.emplace(
                actual->declaration, *actual->actual_declaration);
        }
    }

    // The value of a STD_ULOGIC-valued attribute (`X01Z'LEFT`, `T'VAL(4)`)
    // as its position in STD_ULOGIC rather than this fold's encoding of it.
    // None for any other expression, whose evaluate() is its position.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_vhdl_attribute_position(const ExpressionId id)
    {
        const auto attribute = unit_.find_expression(id);
        if (!attribute || attribute->vhdl == nullptr
            || attribute->vhdl->kind != vhdl::ExpressionKind::call
            || !attribute->vhdl->text.starts_with('\'')) {
            return std::nullopt;
        }
        // Re-entry is a cycle of bounds, as in evaluate().
        const auto active_key = std::pair { call_frames_.size(), id };
        if (!active_expressions_.insert(active_key).second) {
            return std::nullopt;
        }
        bool std_ulogic_value { };
        const auto position = evaluate_vhdl_attribute(
            *attribute->vhdl, &std_ulogic_value);
        active_expressions_.erase(active_key);
        return std_ulogic_value ? position : std::nullopt;
    }

    // A character literal the context typed (9.3.2) as BOOLEAN, BIT,
    // CHARACTER or STD_ULOGIC: that type and the literal's position in it.
    [[nodiscard]] std::optional<
        std::pair<support::VhdlIntrinsicEnumeration, std::int64_t>>
    vhdl_intrinsic_literal(const ExpressionId id) const
    {
        const auto literal = unit_.find_expression(id);
        if (!literal || literal->vhdl == nullptr
            || literal->vhdl->kind != vhdl::ExpressionKind::logic_literal) {
            return std::nullopt;
        }
        const auto type
            = vhdl_intrinsic_enumeration_of(unit_, literal->vhdl->type);
        if (!type) {
            return std::nullopt;
        }
        const auto position = support::vhdl_intrinsic_enumeration_position(
            *type, literal->vhdl->text);
        return position ? std::optional { std::pair { *type, *position } }
                        : std::nullopt;
    }

    // The intrinsic enumeration a retained enumeration type declaration
    // declares: IEEE.STD_LOGIC_1164's STD_ULOGIC, by its native identity
    // (16.7). STD.STANDARD's BOOLEAN, BIT and CHARACTER are compiler-served
    // and have no retained declaration (16.3).
    [[nodiscard]] std::optional<support::VhdlIntrinsicEnumeration>
    vhdl_intrinsic_enumeration_type(
        const vhdl::TypeDefinition& definition) const
    {
        const auto declaration = unit_.find_declaration(definition.declaration);
        if (definition.form != vhdl::TypeForm::enumeration || !declaration
            || declaration->vhdl == nullptr) {
            return std::nullopt;
        }
        if (vhdl_native_is(*declaration->vhdl,
                VhdlNativePackage::ieee_std_logic_1164,
                VhdlNativeName::std_ulogic)) {
            return support::VhdlIntrinsicEnumeration::std_ulogic;
        }
        return std::nullopt;
    }

    // The value record of the STD_ULOGIC value at a position (16.7): its
    // character, as packed vectors of STD_ULOGIC hold their elements.
    [[nodiscard]] static std::optional<VhdlConstantValue>
    vhdl_std_ulogic_record(const std::int64_t position)
    {
        constexpr std::string_view characters { "UX01ZWLH-" };
        if (position < 0
            || static_cast<std::size_t>(position) >= characters.size()) {
            return std::nullopt;
        }
        return vhdl_packed_value(
            std::string(1U,
                characters[static_cast<std::size_t>(position)]),
            0, 0);
    }

    // The position of a STD_ULOGIC value held as a value record's character.
    [[nodiscard]] static std::optional<std::int64_t> vhdl_std_ulogic_position(
        const VhdlConstantValue& value)
    {
        if (value.kind == VhdlConstantValue::Kind::integer) {
            return value.integer;
        }
        if (value.kind != VhdlConstantValue::Kind::packed
            || value.packed.bits.size() != 1U) {
            return std::nullopt;
        }
        return support::vhdl_intrinsic_enumeration_position(
            support::VhdlIntrinsicEnumeration::std_ulogic,
            std::string { '\'', value.packed.bits.front(), '\'' });
    }

    // The intrinsic enumeration type (16.3, 16.7) a subtype indication
    // denotes, through the subtypes it names, where `scope` sees it.
    [[nodiscard]] std::optional<support::VhdlIntrinsicEnumeration>
    vhdl_subtype_intrinsic(const vhdl::SubtypeIndication& subtype,
        ScopeId scope) const
    {
        using Intrinsic = support::VhdlIntrinsicEnumeration;
        using Provided = vhdl::ProvidedType;
        // The resolution pass stamped the provided type a mark denotes.
        const auto stamped = [](const Provided provided)
            -> std::optional<Intrinsic> {
            switch (provided) {
            case Provided::std_ulogic:
            case Provided::std_logic:
                return Intrinsic::std_ulogic;
            case Provided::bit:
                return Intrinsic::bit;
            case Provided::boolean:
                return Intrinsic::boolean;
            case Provided::character:
                return Intrinsic::character;
            default:
                return std::nullopt;
            }
        };
        const vhdl::SubtypeIndication* current = &subtype;
        std::set<TypeId> visited;
        while (true) {
            if (const auto intrinsic = stamped(current->provided_type)) {
                return intrinsic;
            }
            if (!current->type_mark.target.valid()
                || !visited.insert(current->type_mark.target).second) {
                break;
            }
            const auto type = unit_.find_type(current->type_mark.target);
            if (!type || type->vhdl == nullptr) {
                return std::nullopt;
            }
            const auto& definition = *type->vhdl;
            if (definition.form == vhdl::TypeForm::enumeration) {
                return vhdl_intrinsic_enumeration_type(definition);
            }
            if (definition.form != vhdl::TypeForm::subtype
                && definition.form != vhdl::TypeForm::alias) {
                return std::nullopt;
            }
            if (const auto owner
                = unit_.find_declaration(definition.declaration);
                owner && owner->vhdl != nullptr) {
                scope = owner->vhdl->scope;
            }
            current = &definition.base;
        }
        if (current->type_mark.target.valid()
            || current->type_mark.spelling.empty() || !scope.valid()) {
            return std::nullopt;
        }
        const CompiledDesignResolver resolver { unit_ };
        // The written mark's stored identity (12.3, 16.3): STANDARD's
        // BOOLEAN, BIT or CHARACTER, or a retained declaration.
        if (const auto stored
            = resolver.stored_vhdl_type_identity(*current, scope)) {
            using Scalar = CompiledVhdlStandardScalarIdentity;
            if (stored->type) {
                return std::nullopt;
            }
            if (stored->standard_scalar_type == Scalar::boolean) {
                return Intrinsic::boolean;
            }
            if (stored->standard_scalar_type == Scalar::bit) {
                return Intrinsic::bit;
            }
            if (stored->standard_scalar_type == Scalar::character) {
                return Intrinsic::character;
            }
        }
        // A mark with no stored identity names no BOOLEAN, BIT or CHARACTER
        // (the resolution pass stamped those as provided_type above): a
        // subtype indication the front end made up, or a STANDARD type of
        // another kind. Only a generic type the binding frames bind (6.5.3)
        // is left to the spelling path.
        if (resolver.vhdl_scope_analyzed(scope)
            && !(current->written_type_mark
                && current->written_type_mark->selected)) {
            return std::nullopt;
        }
        // A generic type's actual (6.5.3) is bound by the binding frames:
        // the spelling path below reads them (BD2 V4), nothing is missing.
        const auto generic_mark = current->written_type_mark
                && current->written_type_mark->selected
            ? unit_.find_declaration(*current->written_type_mark->selected)
            : std::nullopt;
        if (!(generic_mark && generic_mark->vhdl != nullptr
                && generic_mark->vhdl->form == vhdl::DeclarationForm::generic_type)) {
            note_unstored_spelling("specialization::vhdl_subtype_intrinsic",
                current->type_mark.spelling, scope);
        }
        // Gate BD2 K3: no mark is looked up by its spelling.
        return std::nullopt;
    }

    // Whether an expression is a value of STD_ULOGIC (16.7): a literal its
    // context typed so, an object, an element of an array of STD_ULOGIC, or
    // a function result whose subtype denotes it.
    [[nodiscard]] bool vhdl_std_ulogic_expression(const ExpressionId id) const
    {
        using Intrinsic = support::VhdlIntrinsicEnumeration;
        if (const auto literal = vhdl_intrinsic_literal(id)) {
            return literal->first == Intrinsic::std_ulogic;
        }
        const auto expression = unit_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return false;
        }
        const auto& source = *expression->vhdl;
        if (const auto provided = vhdl_provided_logic_call(source)) {
            return provided->result == ProvidedLogicResult::std_ulogic;
        }
        if (source.kind == vhdl::ExpressionKind::index
            && source.operands.size() == 2U) {
            if (const auto base = vhdl_expression_subtype(
                    source.operands.front())) {
                const auto effective = CompiledDesignResolver { unit_ }
                                           .effective_vhdl_subtype(
                                               *base, source.scope)
                                           .value_or(*base);
                if (effective.builtin_type
                        == vhdl::BuiltinTypeIdentity::
                            ieee_std_logic_1164_std_logic_vector
                    || effective.builtin_type
                        == vhdl::BuiltinTypeIdentity::
                            ieee_std_logic_1164_std_ulogic_vector) {
                    return true;
                }
            }
        }
        if (source.referenced_name) {
            const auto& name = *source.referenced_name;
            const auto selected = name.selected;
            const auto declaration = selected
                ? unit_.find_declaration(*selected)
                : std::nullopt;
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->callable
                && declaration->vhdl->callable->function) {
                const auto& result = declaration->vhdl->callable->return_type;
                return result
                    && vhdl_subtype_intrinsic(
                           *result, declaration->vhdl->scope)
                    == Intrinsic::std_ulogic;
            }
            // An object or alias names its declared subtype (6.4.2, 6.6).
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->subtype && source.operands.empty()
                && source.kind == vhdl::ExpressionKind::name) {
                return vhdl_subtype_intrinsic(*declaration->vhdl->subtype,
                           declaration->vhdl->scope)
                    == Intrinsic::std_ulogic;
            }
        }
        const auto subtype = vhdl_expression_subtype(id);
        return subtype
            && vhdl_subtype_intrinsic(*subtype, source.scope)
            == Intrinsic::std_ulogic;
    }

    /// A call of a scalar subprogram of the compiler-provided
    /// IEEE.STD_LOGIC_1164 (IEEE 1076-2019 16.7): the package keeps no
    /// declaration or body of it, so elaboration evaluates its mapping.
    enum class ProvidedLogicResult : std::uint8_t {
        std_ulogic,
        bit,
        boolean,
    };

    struct ProvidedLogicCall {
        VhdlNativeName function;
        ProvidedLogicResult result;
    };

    // Whether an expression is a scalar STD_ULOGIC or BIT value, so that a
    // one-element vector does not select the scalar overload (12.5).
    [[nodiscard]] bool vhdl_scalar_logic_operand(const ExpressionId id) const
    {
        using Intrinsic = support::VhdlIntrinsicEnumeration;
        if (const auto literal = vhdl_intrinsic_literal(id)) {
            return literal->first == Intrinsic::std_ulogic
                || literal->first == Intrinsic::bit;
        }
        if (vhdl_std_ulogic_expression(id)) {
            return true;
        }
        const auto expression = unit_.find_expression(id);
        const auto subtype = vhdl_expression_subtype(id);
        return expression && expression->vhdl != nullptr && subtype
            && vhdl_subtype_intrinsic(*subtype, expression->vhdl->scope)
            == Intrinsic::bit;
    }

    [[nodiscard]] std::optional<ProvidedLogicCall> vhdl_provided_logic_call(
        const vhdl::Expression& call) const
    {
        using Result = ProvidedLogicResult;
        using N = VhdlNativeName;
        struct Entry {
            VhdlNativeName name;
            Result result;
            std::size_t operands;
        };
        static constexpr std::array<Entry, 7U> table {{
            { N::to_x01, Result::std_ulogic, 1U },
            { N::to_x01z, Result::std_ulogic, 1U },
            { N::to_ux01, Result::std_ulogic, 1U },
            { N::to_01, Result::std_ulogic, 2U },
            { N::to_bit, Result::bit, 2U },
            { N::to_stdulogic, Result::std_ulogic, 1U },
            { N::is_x, Result::boolean, 1U },
        }};
        if (call.kind != vhdl::ExpressionKind::call || call.operands.empty()
            || call.text.starts_with('\'')
            || call.marker != support::ExpressionMarker::none
            || std::ranges::any_of(call.argument_names,
                [](const std::string& argument) {
                    return !argument.empty();
                })) {
            return std::nullopt;
        }
        const auto native = vhdl_native_function_call(
            call, VhdlNativePackage::ieee_std_logic_1164);
        if (!native) {
            return std::nullopt;
        }
        const auto entry = std::ranges::find_if(table, [&](const Entry& e) {
            return e.name == *native;
        });
        if (entry == table.end() || call.operands.size() > entry->operands
            || !vhdl_scalar_logic_operand(call.operands.front())) {
            return std::nullopt;
        }
        return ProvidedLogicCall { entry->name, entry->result };
    }

    /// A call of a vector subprogram of the compiler-provided
    /// IEEE.STD_LOGIC_1164 (16.7, 16.8): TO_X01, TO_X01Z, TO_UX01, TO_01,
    /// TO_BITVECTOR, TO_STDLOGICVECTOR, TO_STDULOGICVECTOR and IS_X of a
    /// STD_(U)LOGIC_VECTOR or BIT_VECTOR. The result is a vector of the
    /// element type `result`, or BOOLEAN for IS_X.
    enum class ProvidedLogicVector : std::uint8_t {
        none,
        bit_vector,
        ulogic_vector,
        boolean,
    };

    struct ProvidedLogicVectorCall {
        VhdlNativeName function;
        ProvidedLogicVector result;
    };

    // The characters of a string-valued operand of those functions that the
    // generic evaluator does not hold as bits: a string literal, possibly
    // under a qualified expression, or a constant initialized by one (IEEE
    // 1076-2019 9.3.2, 9.3.5, 4.3). It includes the null string.
    [[nodiscard]] std::optional<std::string> vhdl_logic_vector_string(
        const ExpressionId id,
        std::set<DeclarationId> visited = { }) const
    {
        const auto expression = unit_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& source = *expression->vhdl;
        if (source.kind == vhdl::ExpressionKind::string_literal
            && source.decoded_string) {
            return *source.decoded_string;
        }
        if (source.kind == vhdl::ExpressionKind::call
            && source.marker == support::ExpressionMarker::vhdl_qualified
            && source.operands.size() == 1U) {
            return vhdl_logic_vector_string(
                source.operands.front(), std::move(visited));
        }
        if (source.kind == vhdl::ExpressionKind::name
            && source.referenced_name) {
            const auto& name = *source.referenced_name;
            const auto declaration = name.selected
                ? unit_.find_declaration(*name.selected)
                : std::nullopt;
            // A constant whose initializer leads back to itself (malformed
            // input) has no string.
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form == vhdl::DeclarationForm::constant
                && declaration->vhdl->initializer
                && visited.insert(*name.selected).second) {
                return vhdl_logic_vector_string(
                    *declaration->vhdl->initializer, std::move(visited));
            }
        }
        return std::nullopt;
    }

    // The vector type of a value that the provided functions above take:
    // BIT_VECTOR, or STD_ULOGIC_VECTOR (which STD_LOGIC_VECTOR subtypes).
    [[nodiscard]] ProvidedLogicVector vhdl_logic_vector_kind(
        const ExpressionId id) const
    {
        const auto expression = unit_.find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return ProvidedLogicVector::none;
        }
        if (const auto nested
            = vhdl_provided_logic_vector_call(*expression->vhdl)) {
            return nested->result;
        }
        // T'(...): the operand has the type T names (9.3.5), which analysis
        // resolved.
        if (expression->vhdl->kind == vhdl::ExpressionKind::call
            && expression->vhdl->marker == support::ExpressionMarker::vhdl_qualified
            && expression->vhdl->operands.size() == 1U) {
            const auto marked = vhdl_marked_subtype(*expression->vhdl);
            if (!marked) {
                return ProvidedLogicVector::none;
            }
            const auto effective = CompiledDesignResolver { unit_ }
                                       .effective_vhdl_subtype(
                                           *marked, expression->vhdl->scope)
                                       .value_or(*marked);
            switch (effective.builtin_type) {
            case vhdl::BuiltinTypeIdentity::
                ieee_std_logic_1164_std_logic_vector:
            case vhdl::BuiltinTypeIdentity::
                ieee_std_logic_1164_std_ulogic_vector:
                return ProvidedLogicVector::ulogic_vector;
            case vhdl::BuiltinTypeIdentity::std_standard_bit_vector:
                return ProvidedLogicVector::bit_vector;
            default: return ProvidedLogicVector::none;
            }
        }
        // An unqualified string literal has no type of its own: its context
        // alone gives one (9.3.2), so it is no operand here; analysis marks
        // one that fits several overloads as ambiguous (12.5).
        if (expression->vhdl->kind == vhdl::ExpressionKind::string_literal) {
            return ProvidedLogicVector::none;
        }
        const auto subtype = vhdl_expression_subtype(id);
        if (!subtype) {
            return ProvidedLogicVector::none;
        }
        const auto effective = CompiledDesignResolver { unit_ }
                                   .effective_vhdl_subtype(
                                       *subtype, expression->vhdl->scope)
                                   .value_or(*subtype);
        switch (effective.builtin_type) {
        case vhdl::BuiltinTypeIdentity::ieee_std_logic_1164_std_logic_vector:
        case vhdl::BuiltinTypeIdentity::ieee_std_logic_1164_std_ulogic_vector:
            return ProvidedLogicVector::ulogic_vector;
        case vhdl::BuiltinTypeIdentity::std_standard_bit_vector:
            return ProvidedLogicVector::bit_vector;
        default: return ProvidedLogicVector::none;
        }
    }

    [[nodiscard]] std::optional<ProvidedLogicVectorCall>
    vhdl_provided_logic_vector_call(const vhdl::Expression& call) const
    {
        using Result = ProvidedLogicVector;
        using N = VhdlNativeName;
        struct Entry {
            VhdlNativeName name;
            Result result;
            std::size_t operands;
            // Whether a BIT_VECTOR operand has an overload.
            bool bit_operand;
        };
        static constexpr std::array<Entry, 8U> table {{
            { N::to_x01, Result::ulogic_vector, 1U, true },
            { N::to_x01z, Result::ulogic_vector, 1U, true },
            { N::to_ux01, Result::ulogic_vector, 1U, true },
            { N::to_01, Result::ulogic_vector, 2U, true },
            { N::to_bitvector, Result::bit_vector, 2U, false },
            { N::to_stdlogicvector, Result::ulogic_vector, 1U, true },
            { N::to_stdulogicvector, Result::ulogic_vector, 1U, true },
            { N::is_x, Result::boolean, 1U, false },
        }};
        if (call.kind != vhdl::ExpressionKind::call || call.operands.empty()
            || call.text.starts_with('\'')
            || call.marker != support::ExpressionMarker::none
            || std::ranges::any_of(call.argument_names,
                [](const std::string& argument) {
                    return !argument.empty();
                })) {
            return std::nullopt;
        }
        const auto native = vhdl_native_function_call(
            call, VhdlNativePackage::ieee_std_logic_1164);
        if (!native) {
            return std::nullopt;
        }
        const auto entry = std::ranges::find_if(table, [&](const Entry& e) {
            return e.name == *native;
        });
        if (entry == table.end() || call.operands.size() > entry->operands) {
            return std::nullopt;
        }
        const auto operand = vhdl_logic_vector_kind(call.operands.front());
        if (operand == Result::none
            || (operand == Result::bit_vector && !entry->bit_operand)) {
            return std::nullopt;
        }
        return ProvidedLogicVectorCall { entry->name, entry->result };
    }

    // The value of such a call: the element mapping of the package body
    // (16.7, 16.8) applied position by position, with the bounds its result
    // variable declares.
    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_provided_logic_vector(
        const vhdl::Expression& call, const ProvidedLogicVectorCall& function)
    {
        constexpr std::string_view states { "UX01ZWLH-" };
        auto operand = evaluate_vhdl_value(call.operands.front());
        if (!operand || operand->kind != VhdlConstantValue::Kind::packed) {
            // A string the generic evaluator holds no bits for: logic
            // characters, or the null string.
            const auto text = vhdl_logic_vector_string(call.operands.front());
            if (!text) {
                return std::nullopt;
            }
            operand = vhdl_packed_value(*text, 0,
                static_cast<std::int64_t>(text->size()) - 1);
        }
        if (!std::ranges::all_of(operand->packed.bits, [&](const char c) {
                return states.find(c) != std::string_view::npos;
            })) {
            return std::nullopt;
        }
        const auto& bits = operand->packed.bits;
        using N = VhdlNativeName;
        const auto name = function.function;
        if (name == N::is_x) {
            // IS_X: true when any element is 'U', 'X', 'Z', 'W' or '-'; a
            // null vector has none.
            return vhdl_integer_value(std::ranges::any_of(bits,
                                          [](const char c) {
                                              return c == 'U' || c == 'X'
                                                  || c == 'Z' || c == 'W'
                                                  || c == '-';
                                          })
                    ? 1
                    : 0);
        }
        // A null operand gives a null result with the bounds the result
        // variable declares: (1 to 0) for TO_X01, TO_X01Z and TO_UX01, and
        // (-1 downto 0) for the others.
        const auto length = static_cast<std::int64_t>(bits.size());
        const auto strong = [](const char c) {
            return c == '0' || c == '1' || c == 'L' || c == 'H';
        };
        const auto level = [](const char c) {
            return c == '0' || c == 'L' ? '0' : '1';
        };
        std::string result(bits.size(), '0');
        if (name == N::to_x01 || name == N::to_x01z || name == N::to_ux01) {
            // The result variable is (1 to s'length).
            for (std::size_t index { }; index < bits.size(); ++index) {
                result[index] = vhdl_logic_mapped(name, bits[index]);
            }
            return vhdl_packed_value(std::move(result), 1, length);
        }
        // The remaining results are (s'length-1 downto 0).
        if (name == N::to_stdlogicvector || name == N::to_stdulogicvector) {
            result = bits;
        } else {
            char xmap = '0';
            if (call.operands.size() == 2U) {
                const auto mapping = vhdl_logic_state(call.operands.back());
                if (!mapping) {
                    return std::nullopt;
                }
                xmap = *mapping;
            }
            if (name == N::to_bitvector) {
                // TO_BITVECTOR(s, xmap): an element that is not strong
                // becomes the BIT xmap.
                if (xmap != '0' && xmap != '1') {
                    return std::nullopt;
                }
                for (std::size_t index { }; index < bits.size(); ++index) {
                    result[index] = strong(bits[index])
                        ? level(bits[index])
                        : xmap;
                }
            } else {
                // TO_01(s, xmap): one element that is not strong replaces
                // every element by xmap.
                const bool bad = !std::ranges::all_of(bits, strong);
                for (std::size_t index { }; index < bits.size(); ++index) {
                    result[index] = bad ? xmap : level(bits[index]);
                }
            }
        }
        return vhdl_packed_value(std::move(result), length - 1, 0);
    }

    // The character a scalar STD_ULOGIC or BIT operand holds: a packed
    // character, or the position of a STD_ULOGIC generic (16.7) or the
    // value of a BIT one.
    [[nodiscard]] std::optional<char> vhdl_logic_state(const ExpressionId id)
    {
        constexpr std::string_view states { "UX01ZWLH-" };
        const auto value = evaluate_vhdl_value(id);
        if (!value) {
            return std::nullopt;
        }
        std::optional<char> state;
        if (value->kind == VhdlConstantValue::Kind::integer) {
            const bool logic = vhdl_std_ulogic_expression(id);
            if (value->integer >= 0 && value->integer < (logic ? 9 : 2)) {
                state = logic
                    ? states[static_cast<std::size_t>(value->integer)]
                    : static_cast<char>('0' + value->integer);
            }
        } else if (value->kind == VhdlConstantValue::Kind::packed
            && value->packed.bits.size() == 1U) {
            state = value->packed.bits.front();
        }
        return state && states.find(*state) != std::string_view::npos
            ? state
            : std::nullopt;
    }

    // The mapping of IEEE.STD_LOGIC_1164 (16.7) that a function applies to
    // one element: TO_X01, TO_X01Z and TO_UX01 keep the states their name
    // lists and map the others to 'X', 'L' and 'H' to '0' and '1'.
    [[nodiscard]] static char vhdl_logic_mapped(
        const VhdlNativeName name, const char state)
    {
        if ((name == VhdlNativeName::to_x01z && state == 'Z')
            || (name == VhdlNativeName::to_ux01 && state == 'U')) {
            return state;
        }
        return state == '0' || state == 'L' ? '0'
            : state == '1' || state == 'H' ? '1'
                                           : 'X';
    }

    // The value of such a call: the 9-value mapping of IEEE.STD_LOGIC_1164
    // (16.7) applied to the scalar operand.
    [[nodiscard]] std::optional<VhdlConstantValue>
    evaluate_vhdl_provided_logic(
        const vhdl::Expression& call, const ProvidedLogicCall& function)
    {
        const auto operand_state = vhdl_logic_state(call.operands.front());
        if (!operand_state) {
            return std::nullopt;
        }
        const char state = *operand_state;
        char xmap = '0';
        if (call.operands.size() == 2U) {
            // TO_01 maps an element that is not a '0', '1', 'L' or 'H' to
            // its second actual, any STD_ULOGIC value; TO_BIT's is a BIT.
            const auto mapping = vhdl_logic_state(call.operands.back());
            if (!mapping) {
                return std::nullopt;
            }
            xmap = *mapping;
        }
        using N = VhdlNativeName;
        const auto name = function.function;
        const bool low = state == '0' || state == 'L';
        const bool high = state == '1' || state == 'H';
        const auto packed = [](const char value) {
            return vhdl_packed_value(std::string(1U, value), 0, 0);
        };
        if (name == N::is_x) {
            return vhdl_integer_value(low || high ? 0 : 1);
        }
        if (name == N::to_stdulogic) {
            return packed(state);
        }
        if (name == N::to_01 || name == N::to_bit) {
            return packed(low ? '0' : high ? '1' : xmap);
        }
        return packed(vhdl_logic_mapped(name, state));
    }

    // This fold's integral value of a scalar value record: an integer, or
    // the position of a STD_ULOGIC value (16.7).
    [[nodiscard]] std::optional<std::int64_t> vhdl_scalar_integral(
        const VhdlConstantValue& value, const ExpressionId expression) const
    {
        if (value.kind == VhdlConstantValue::Kind::integer) {
            return value.integer;
        }
        return value.kind == VhdlConstantValue::Kind::packed
                && value.packed.bits.size() == 1U
                && vhdl_std_ulogic_expression(expression)
            ? vhdl_std_ulogic_position(value)
            : std::nullopt;
    }

    [[nodiscard]] std::optional<std::int64_t> vhdl_user_character_ordinal(
        TypeId type_id, const std::string_view text) const
    {
        std::set<TypeId> visiting;
        while (type_id.valid() && visiting.insert(type_id).second) {
            const auto type = unit_.find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                return std::nullopt;
            }
            const auto& literals = type->vhdl->enumeration_literals;
            // A subtype's literal list is not the base type's positions.
            if (!literals.empty()
                && type->vhdl->form == vhdl::TypeForm::enumeration) {
                const auto spelled = [&](const std::size_t position,
                                         const std::string_view spelling) {
                    return position < literals.size()
                        && literals[position].spelling == spelling;
                };
                // BIT-like types ('0', '1' first) and the IEEE logic types
                // keep their encodings.
                if ((spelled(0U, "'0'") && spelled(1U, "'1'"))
                    || (spelled(0U, "'U'") && spelled(1U, "'X'")
                        && spelled(2U, "'0'") && spelled(3U, "'1'"))) {
                    return std::nullopt;
                }
                const auto found = std::ranges::find_if(literals,
                    [&](const auto& literal) {
                        return literal.spelling == text;
                    });
                return found != literals.end()
                    ? std::optional { static_cast<std::int64_t>(
                          found->ordinal) }
                    : std::nullopt;
            }
            type_id = type->vhdl->base.type_mark.target;
        }
        return std::nullopt;
    }

    const SpecializedHirUnit& unit_;
    /// Hierarchy identities read, including through memo entries that read
    /// one (VhdlInitializerMemoContext::Entry::hierarchy_free).
    std::size_t hierarchy_reads_ { };
    std::set<DeclarationId> resolved_actuals_;
    std::map<DeclarationId, std::optional<std::int64_t>> actuals_;
    std::map<DeclarationId, std::optional<std::string>> string_actuals_;
    std::map<DeclarationId, DeclarationId> actual_declarations_;
    std::map<DeclarationId, SpecializedHirVhdlPackedValue>
        actual_vhdl_packed_values_;
    std::map<DeclarationId, SpecializedHirVhdlBooleanArrayValue>
        actual_vhdl_boolean_array_values_;
    std::map<DeclarationId, SpecializedHirVhdlRecordValue>
        actual_vhdl_record_values_;
    std::set<DeclarationId> elaborated_actuals_;
    std::map<std::string, std::optional<std::int64_t>>
        hierarchy_identities_;
    /// The VHDL generate parameters' values, by declaration (11.8).
    std::unordered_map<std::uint32_t, std::optional<std::int64_t>>
        hierarchy_declarations_;
    std::map<DeclarationId, std::optional<std::int64_t>> declarations_;
    std::map<ExpressionId, std::optional<std::int64_t>> expressions_;
    std::map<ExpressionId, VhdlPackedBitwiseTarget>
        vhdl_packed_bitwise_targets_;
    std::map<ExpressionId, std::optional<DeclarationId>>
        vhdl_callable_declarations_;
    std::optional<bool> actuals_supply_no_callable_;
    std::map<DeclarationId, std::optional<vhdl::SubtypeIndication>>
        vhdl_callable_return_subtypes_;
    std::map<DeclarationId, std::optional<std::string>>
        string_declarations_;
    std::map<ExpressionId, std::optional<std::string>> string_expressions_;
    std::set<DeclarationId> active_declarations_;
    std::set<std::pair<std::size_t, ExpressionId>> active_expressions_;
    std::set<DeclarationId> active_vhdl_declarations_;
    std::set<ExpressionId> active_vhdl_value_expressions_;
    std::set<DeclarationId> active_string_declarations_;
    std::set<ExpressionId> active_string_expressions_;
    std::set<ExpressionId> active_bit_expressions_;
    std::set<DeclarationId> active_unbounded_declarations_;
    std::set<ExpressionId> active_unbounded_expressions_;
    std::uint64_t constant_work_units_ { };
    std::vector<CallFrame> call_frames_;
    // The argument keys of the pure integral calls being evaluated.
    std::unordered_set<std::string> active_integral_calls_;
    std::vector<SpecializedHirConstantEffect>* effects_ { };
    std::string effect_code_;
    std::string effect_context_;
    const SpecializedHirIntegralBinding* binding_ { };
    std::shared_ptr<detail::VhdlInitializerMemoContext>
        initializer_memo_context_;
    bool profile_vhdl_initializers_ { };
    std::uint64_t vhdl_initializer_profile_id_ { };
    std::map<DeclarationId, VhdlInitializerProfile>
        vhdl_initializer_profiles_;
};

struct GenerateSelection {
    std::vector<DeclarationId> selected;
    // The generate blocks a decided condition leaves out (IEEE 1800-2023
    // 27.5): the arm of a conditional generate it does not take, the
    // alternatives of a case generate it does not select.
    std::vector<DeclarationId> unselected;
    std::vector<InstanceId> fallback_instances;
    // Genvars of enclosing loop generates that the specialization leaves
    // unbound.
    std::vector<std::string_view> loop_genvars;
};

template <typename Generate>
void preserve_generate_subtree(
    const Generate& generate, GenerateSelection& output)
{
    output.fallback_instances.insert(output.fallback_instances.end(),
        generate.instances.begin(), generate.instances.end());
    for (const auto& nested : generate.nested) {
        preserve_generate_subtree(nested, output);
    }
}

std::atomic<SystemVerilogConstantIntegral> shared_constant_integral_ {
    nullptr
};

std::atomic<SystemVerilogConstantArray> shared_constant_array_ { nullptr };

/// The shared constant evaluator, not re-entered from inside itself: its
/// own use of the integral fast path must not loop back. `consulted` is set
/// when the evaluator ran, so that its answer is final.
std::optional<std::int64_t> shared_constant_integral(
    const SpecializedHirUnit& unit, const ExpressionId expression,
    bool* const consulted = nullptr)
{
    thread_local bool active { };
    const auto evaluator = shared_constant_integral_.load(
        std::memory_order_acquire);
    if (evaluator == nullptr || active) {
        return std::nullopt;
    }
    if (consulted != nullptr) {
        *consulted = true;
    }
    struct Reentry {
        bool& flag;
        explicit Reentry(bool& value) : flag { value } { flag = true; }
        ~Reentry() { flag = false; }
        Reentry(const Reentry&) = delete;
        Reentry& operator=(const Reentry&) = delete;
    } reentry { active };
    return evaluator(unit, expression);
}

/// A generate expression: the integral fast path, then the shared
/// constant evaluator.
std::optional<std::int64_t> generate_integral(
    HirIntegralEvaluator& evaluator, const ExpressionId expression)
{
    if (const auto value = evaluator.evaluate(expression)) {
        return value;
    }
    return shared_constant_integral(evaluator.unit(), expression);
}

template <typename Choice>
std::optional<bool> choice_matches(const Choice& choice,
    const std::int64_t selector, HirIntegralEvaluator& evaluator)
{
    const auto left = generate_integral(evaluator, choice.left);
    if (!left) {
        return std::nullopt;
    }
    auto right = left;
    if (choice.right) {
        right = generate_integral(evaluator, *choice.right);
        if (!right) {
            return std::nullopt;
        }
        const bool empty = choice.descending
            ? *left < *right
            : *left > *right;
        if (empty) {
            return false;
        }
    }
    return std::min(*left, *right) <= selector
        && selector <= std::max(*left, *right);
}

std::optional<bool> systemverilog_string_choice_matches(
    const sv::GenerateChoice& choice, const std::string_view selector,
    HirIntegralEvaluator& evaluator)
{
    if (choice.right) {
        return std::nullopt;
    }
    const auto value = evaluator.evaluate_string(choice.left);
    return value ? std::optional<bool> { *value == selector }
                 : std::nullopt;
}

std::optional<bool> systemverilog_bits_choice_matches(
    const sv::GenerateChoice& choice, const std::string_view selector,
    HirIntegralEvaluator& evaluator)
{
    const auto normalize = [](std::string_view bits) {
        const auto first = bits.find('1');
        return first == std::string_view::npos
            ? bits.substr(bits.empty() ? 0U : bits.size() - 1U)
            : bits.substr(first);
    };
    const auto left = evaluator.evaluate_systemverilog_bits(choice.left);
    if (!left) {
        return std::nullopt;
    }
    const auto normalized_selector = normalize(selector);
    const auto normalized_left = normalize(*left);
    if (!choice.right) {
        return normalized_left == normalized_selector;
    }
    const auto right = evaluator.evaluate_systemverilog_bits(*choice.right);
    if (!right) {
        return std::nullopt;
    }
    const auto normalized_right = normalize(*right);
    const auto compare = [](const std::string_view lhs,
                            const std::string_view rhs) {
        if (lhs.size() != rhs.size()) {
            return lhs.size() < rhs.size() ? -1 : 1;
        }
        return lhs == rhs ? 0 : lhs < rhs ? -1 : 1;
    };
    const auto low = choice.descending
        ? normalized_right : normalized_left;
    const auto high = choice.descending
        ? normalized_left : normalized_right;
    return compare(low, normalized_selector) <= 0
        && compare(normalized_selector, high) <= 0;
}

void select_systemverilog_generate(const sv::GenerateRegion& generate,
    HirIntegralEvaluator& evaluator, GenerateSelection& output);
void select_vhdl_generate(const vhdl::GenerateRegion& generate,
    HirIntegralEvaluator& evaluator, GenerateSelection& output);

// Records every alternative block of a case generate but `selected` as left
// out (IEEE 1800-2023 27.5).
void leave_out_alternatives(const sv::GenerateRegion& generate,
    const sv::GenerateRegion* const selected, GenerateSelection& output)
{
    for (const auto& alternative : generate.alternatives) {
        const auto nested = std::ranges::find(generate.nested,
            alternative.alternative_discriminator,
            &sv::GenerateRegion::alternative_discriminator);
        if (nested != generate.nested.end() && &*nested != selected) {
            output.unselected.push_back(nested->declaration);
        }
    }
}

void select_systemverilog_children(
    const std::span<const sv::GenerateRegion> children,
    HirIntegralEvaluator& evaluator, GenerateSelection& output)
{
    for (const auto& child : children) {
        select_systemverilog_generate(child, evaluator, output);
    }
}

// Whether a SystemVerilog expression names a genvar of an enclosing loop
// generate.
bool names_loop_genvar(const SpecializedHirUnit& unit,
    const ExpressionId expression,
    const std::span<const std::string_view> genvars)
{
    const auto view = unit.find_expression(expression);
    if (!view || view->systemverilog == nullptr) {
        return false;
    }
    const auto& record = *view->systemverilog;
    if (record.kind == sv::ExpressionKind::name
        && std::ranges::find(genvars, std::string_view { record.text })
            != genvars.end()) {
        return true;
    }
    const auto names = [&](const ExpressionId operand) {
        return names_loop_genvar(unit, operand, genvars);
    };
    return std::ranges::any_of(record.operands, names)
        || std::ranges::any_of(record.call_arguments,
            [&](const sv::CallAssociation& argument) {
                return argument.actual && names(*argument.actual);
            })
        || std::ranges::any_of(record.associations,
            [&](const sv::AssignmentPatternAssociation& association) {
                return names(association.value)
                    || std::ranges::any_of(association.choices, names);
            });
}

void select_systemverilog_generate(const sv::GenerateRegion& generate,
    HirIntegralEvaluator& evaluator, GenerateSelection& output)
{
    if (generate.kind == sv::GenerateKind::block) {
        output.selected.push_back(generate.declaration);
        select_systemverilog_children(generate.nested, evaluator, output);
        return;
    }
    if (generate.kind == sv::GenerateKind::iterative) {
        output.fallback_instances.insert(
            output.fallback_instances.end(),
            generate.instances.begin(), generate.instances.end());
        // A loop occurrence's specialization binds its genvar.
        const bool bound = std::ranges::any_of(
            evaluator.unit().specialization().hierarchy_identities,
            [&](const auto& identity) {
                return identity.name == generate.iterator;
            });
        if (!bound) {
            output.loop_genvars.push_back(generate.iterator);
        }
        select_systemverilog_children(
            generate.nested, evaluator, output);
        if (!bound) {
            output.loop_genvars.pop_back();
        }
        return;
    }
    // A condition naming a genvar of an enclosing loop depends on the
    // iteration (IEEE 1800-2017 27.4) and is decided per iteration when the
    // loop elaborates.
    if (!generate.condition
        || (!output.loop_genvars.empty()
            && names_loop_genvar(evaluator.unit(), *generate.condition,
                output.loop_genvars))) {
        preserve_generate_subtree(generate, output);
        return;
    }
    // `case (type(x))` selects the alternative whose type matches (IEEE
    // 1800-2017 6.23, 27.5).
    if (generate.kind == sv::GenerateKind::selection) {
        if (const auto type_selector
            = evaluator.unit().systemverilog_type_identity(
                *generate.condition)) {
            const sv::GenerateAlternative* selected = nullptr;
            const sv::GenerateAlternative* fallback = nullptr;
            for (const auto& alternative : generate.alternatives) {
                if (alternative.is_default) {
                    fallback = &alternative;
                    continue;
                }
                for (const auto& choice : alternative.choices) {
                    const auto choice_type
                        = evaluator.unit().systemverilog_type_identity(
                            choice.left);
                    if (!choice_type) {
                        preserve_generate_subtree(generate, output);
                        return;
                    }
                    if (*choice_type == *type_selector) {
                        selected = &alternative;
                        break;
                    }
                }
                if (selected != nullptr) {
                    break;
                }
            }
            selected = selected != nullptr ? selected : fallback;
            if (selected == nullptr) {
                leave_out_alternatives(generate, nullptr, output);
                return;
            }
            const auto nested = std::ranges::find(
                generate.nested, selected->alternative_discriminator,
                &sv::GenerateRegion::alternative_discriminator);
            if (nested == generate.nested.end()) {
                preserve_generate_subtree(generate, output);
                return;
            }
            leave_out_alternatives(generate, &*nested, output);
            select_systemverilog_generate(*nested, evaluator, output);
            return;
        }
    }
    const auto selector = generate_integral(evaluator, *generate.condition);
    const auto bit_selector = selector
        ? std::optional<std::string> { }
        : evaluator.evaluate_systemverilog_bits(*generate.condition);
    if (generate.kind == sv::GenerateKind::conditional) {
        const auto condition = selector
            ? std::optional<bool> { *selector != 0 }
            : evaluator.evaluate_condition_truth(*generate.condition);
        if (!condition) {
            preserve_generate_subtree(generate, output);
            return;
        }
        const auto else_discriminator
            = generate.alternative_discriminator.empty()
            ? std::string { "else" }
            : generate.alternative_discriminator + "/else";
        const auto alternative = std::ranges::find(
            generate.nested, else_discriminator,
            &sv::GenerateRegion::alternative_discriminator);
        if (*condition) {
            output.selected.push_back(generate.declaration);
            if (alternative != generate.nested.end()) {
                output.unselected.push_back(alternative->declaration);
            }
            for (const auto& nested : generate.nested) {
                if (nested.alternative_discriminator
                    == generate.alternative_discriminator) {
                    select_systemverilog_generate(
                        nested, evaluator, output);
                }
            }
            return;
        }
        output.unselected.push_back(generate.declaration);
        if (alternative != generate.nested.end()) {
            select_systemverilog_generate(
                *alternative, evaluator, output);
        }
        return;
    }

    const auto string_selector = selector || bit_selector
        ? std::optional<std::string> { }
        : evaluator.evaluate_string(*generate.condition);
    if (!selector && !bit_selector && !string_selector) {
        preserve_generate_subtree(generate, output);
        return;
    }

    const sv::GenerateAlternative* selected = nullptr;
    const sv::GenerateAlternative* fallback = nullptr;
    for (const auto& alternative : generate.alternatives) {
        if (alternative.is_default) {
            fallback = &alternative;
            continue;
        }
        for (const auto& choice : alternative.choices) {
            const auto matches = selector
                ? choice_matches(choice, *selector, evaluator)
                : bit_selector
                ? systemverilog_bits_choice_matches(
                    choice, *bit_selector, evaluator)
                : systemverilog_string_choice_matches(
                    choice, *string_selector, evaluator);
            if (!matches) {
                preserve_generate_subtree(generate, output);
                return;
            }
            if (*matches) {
                selected = &alternative;
                break;
            }
        }
        if (selected != nullptr) {
            break;
        }
    }
    selected = selected != nullptr ? selected : fallback;
    if (selected == nullptr) {
        leave_out_alternatives(generate, nullptr, output);
        return;
    }
    const auto nested = std::ranges::find(
        generate.nested, selected->alternative_discriminator,
        &sv::GenerateRegion::alternative_discriminator);
    if (nested == generate.nested.end()) {
        preserve_generate_subtree(generate, output);
        return;
    }
    leave_out_alternatives(generate, &*nested, output);
    select_systemverilog_generate(*nested, evaluator, output);
}

const vhdl::GenerateRegion* vhdl_else_generate(
    const vhdl::GenerateRegion& generate)
{
    const auto found = std::ranges::find(
        generate.nested, true, &vhdl::GenerateRegion::else_branch);
    return found == generate.nested.end() ? nullptr : &*found;
}

// The body of an alternative of a case-generate (IEEE 1076-2008 11.8): the
// HIR keeps one nested region per alternative, in the alternatives' order,
// after any other nested region; the alternative's position selects it
// (never its label's spelling).
const vhdl::GenerateRegion* vhdl_alternative_generate(
    const vhdl::GenerateRegion& generate,
    const vhdl::GenerateRegion::Alternative& alternative)
{
    const auto position = static_cast<std::size_t>(
        &alternative - generate.alternatives.data());
    if (position >= generate.alternatives.size()
        || generate.nested.size() < generate.alternatives.size()) {
        return nullptr;
    }
    return &generate.nested[generate.nested.size()
        - generate.alternatives.size() + position];
}

void select_vhdl_generate(const vhdl::GenerateRegion& generate,
    HirIntegralEvaluator& evaluator, GenerateSelection& output)
{
    if (generate.kind == vhdl::GenerateKind::block) {
        output.selected.push_back(generate.declaration);
        for (const auto& nested : generate.nested) {
            select_vhdl_generate(nested, evaluator, output);
        }
        return;
    }
    if (generate.kind == vhdl::GenerateKind::iterative) {
        preserve_generate_subtree(generate, output);
        return;
    }
    if (!generate.condition) {
        preserve_generate_subtree(generate, output);
        return;
    }
    const auto selector = evaluator.evaluate(*generate.condition);
    if (!selector) {
        preserve_generate_subtree(generate, output);
        return;
    }
    if (generate.kind == vhdl::GenerateKind::conditional) {
        const auto* alternative = vhdl_else_generate(generate);
        if (*selector != 0) {
            output.selected.push_back(generate.declaration);
            for (const auto& nested : generate.nested) {
                if (&nested != alternative) {
                    select_vhdl_generate(nested, evaluator, output);
                }
            }
        } else if (alternative != nullptr) {
            select_vhdl_generate(*alternative, evaluator, output);
        }
        return;
    }

    const vhdl::GenerateRegion::Alternative* selected = nullptr;
    const vhdl::GenerateRegion::Alternative* fallback = nullptr;
    for (const auto& alternative : generate.alternatives) {
        if (alternative.is_default) {
            fallback = &alternative;
            continue;
        }
        for (const auto& choice : alternative.choices) {
            const auto matches = choice_matches(
                choice, *selector, evaluator);
            if (!matches) {
                preserve_generate_subtree(generate, output);
                return;
            }
            if (*matches) {
                selected = &alternative;
                break;
            }
        }
        if (selected != nullptr) {
            break;
        }
    }
    selected = selected != nullptr ? selected : fallback;
    if (selected == nullptr) {
        return;
    }
    const auto* nested = vhdl_alternative_generate(
        generate, *selected);
    if (nested == nullptr) {
        preserve_generate_subtree(generate, output);
        return;
    }
    select_vhdl_generate(*nested, evaluator, output);
}

GenerateSelection select_generates(SpecializedHirUnit& specialization,
    const std::span<const UnitId> units,
    const std::shared_ptr<detail::VhdlInitializerMemoContext>& memo_context)
{
    GenerateSelection result;
    HirIntegralEvaluator evaluator { specialization, nullptr,
        "FSIM-ELAB-SVCONST-002", "constant evaluation", nullptr,
        memo_context };
    for (const auto unit : units) {
        const auto view = specialization.design().find_unit(unit);
        if (!view) {
            continue;
        }
        if (view->systemverilog != nullptr) {
            for (const auto& generate : view->systemverilog->generates) {
                select_systemverilog_generate(
                    generate, evaluator, result);
            }
        } else if (view->vhdl != nullptr) {
            for (const auto& generate : view->vhdl->generates) {
                select_vhdl_generate(generate, evaluator, result);
            }
        }
    }
    canonicalize(result.selected);
    canonicalize(result.fallback_instances);
    return result;
}

} // namespace

struct SpecializedHirUnitFactory {
    static SpecializedHirUnit make(const CompiledDesign& design,
        SpecializedHirOverlay specialization,
        std::vector<UnitId> replacement_units,
        const bool validated_lookup_indexes,
        std::shared_ptr<detail::VhdlInitializerMemoContext> memo_context)
    {
        return SpecializedHirUnit { design, std::move(specialization),
            std::move(replacement_units), validated_lookup_indexes,
            std::move(memo_context) };
    }
};

namespace {

// A declaration typed `type(expression)` takes the expression's type in
// this specialization (IEEE 1800-2017 6.23), so that layout and storage see
// a concrete data type. The declarator's own unpacked dimensions remain.
void concretize_type_operator_declarations(
    SpecializedHirUnit& unit, const sv::Unit& source)
{
    const auto concrete = [&](const sv::TypeReference& original)
        -> std::optional<sv::TypeReference> {
        const auto described = describe_systemverilog_expression_type(
            unit, *original.type_of);
        auto result = described ? systemverilog_type_reference(*described)
                                : std::nullopt;
        if (!result) {
            return std::nullopt;
        }
        result->unpacked_dimensions.insert(
            result->unpacked_dimensions.begin(),
            original.unpacked_dimensions.begin(),
            original.unpacked_dimensions.end());
        if (!result->unpacked_dimensions.empty()) {
            result->container_form = sv::TypeForm::static_array;
        }
        result->source_order = original.source_order;
        return result;
    };
    for (const auto id : source.declarations) {
        const auto declaration = unit.find_declaration(id);
        if (!declaration || declaration->systemverilog == nullptr) {
            continue;
        }
        const auto& record = *declaration->systemverilog;
        const bool typed = record.type && record.type->type_of;
        const bool defaulted
            = record.default_type && record.default_type->type_of;
        if (!typed && !defaulted) {
            continue;
        }
        auto replacement = record;
        if (typed) {
            replacement.type = concrete(*record.type);
        }
        if (defaulted) {
            replacement.default_type = concrete(*record.default_type);
        }
        if ((typed && !replacement.type)
            || (defaulted && !replacement.default_type)) {
            continue;
        }
        static_cast<void>(unit.replace(std::move(replacement)));
    }
}

// Packed dimensions declared over a type parameter (`T [N-1:0] x`) compose
// with this specialization's actual (IEEE 1800-2023 7.4.1), so every reader
// of the declaration sees the packed array. An actual that is no packed type
// leaves the declaration as written, which elaboration reports.
void compose_type_parameter_packed_declarations(
    SpecializedHirUnit& unit, const sv::Unit& source)
{
    const CompiledDesignResolver resolver { unit };
    for (const auto id : source.declarations) {
        const auto declaration = unit.find_declaration(id);
        if (!declaration || declaration->systemverilog == nullptr) {
            continue;
        }
        const auto& record = *declaration->systemverilog;
        if (!record.type || !record.type->packed_over_named_type) {
            continue;
        }
        auto composed = resolver.effective_systemverilog_type(
            *record.type, record.scope);
        if (!composed || composed->packed_over_named_type) {
            continue;
        }
        composed->source_order = record.type->source_order;
        auto replacement = record;
        replacement.type = std::move(*composed);
        static_cast<void>(unit.replace(std::move(replacement)));
    }
}

std::optional<SpecializedHirUnit> working_specialization(
    const CompiledDesign& design,
    std::optional<SpecializedHirOverlay> specialization,
    const bool validated_lookup_indexes,
    std::shared_ptr<detail::VhdlInitializerMemoContext> memo_context)
{
    if (!specialization) {
        return std::nullopt;
    }
    const auto selected = design.find_unit(specialization->unit);
    if (!selected) {
        return std::nullopt;
    }
    std::vector<UnitId> replacement_units { specialization->unit };
    if (selected->vhdl != nullptr) {
        if (const auto* entity = primary_entity(
                design, *selected->vhdl)) {
            replacement_units.push_back(entity->id);
        }
    }
    const auto substitution_units = replacement_units;
    auto result = SpecializedHirUnitFactory::make(design,
        std::move(*specialization), std::move(replacement_units),
        validated_lookup_indexes, std::move(memo_context));
    // An unconstrained formal takes its index ranges from an actual
    // evaluated at elaboration (IEEE 1076-2008 6.5.6.2, 5.3.2.2).
    for (const auto& actual : result.specialization().actual_identities) {
        if (!actual.vhdl_elaborated_subtype) {
            continue;
        }
        const auto declaration = result.find_declaration(actual.declaration);
        if (!declaration || declaration->vhdl == nullptr) {
            continue;
        }
        auto replacement = *declaration->vhdl;
        replacement.subtype = *actual.vhdl_elaborated_subtype;
        static_cast<void>(result.replace(std::move(replacement)));
    }
    if (selected->vhdl != nullptr) {
        const auto bound = result.specialization().actual_identities;
        substitute_vhdl_interface_actuals(result, substitution_units, bound);
    }
    if (selected->systemverilog != nullptr) {
        concretize_type_operator_declarations(
            result, *selected->systemverilog);
        compose_type_parameter_packed_declarations(
            result, *selected->systemverilog);
    }
    return result;
}

struct AssociationFormal {
    DeclarationId declaration;
    std::string_view name;
    bool type_parameter { };
    bool empty_port_slot { };
    bool malformed_port_slot { };
};

struct AssociationActual {
    std::optional<std::string_view> formal;
    SpecializedHirAssociationKind kind {
        SpecializedHirAssociationKind::expression
    };
    std::optional<ExpressionId> expression;
    const sv::TypeReference* systemverilog_type { };
    const vhdl::SubtypeIndication* vhdl_type { };
    SourceSpanId source;
    /// A VHDL association analysis made for a formal generic subprogram
    /// left to its default (vhdl::AssociationKind::implied, 6.5.6.2), and
    /// the formal analysis decided it for (Name::selected of its formal).
    bool implied { };
    std::optional<DeclarationId> stored_formal;
};

void append_identity_component(
    std::string& output, const std::string_view component)
{
    output += std::to_string(component.size());
    output += ':';
    output += component;
    output += ';';
}

std::optional<std::string_view> parent_actual_identity(
    const SpecializedHirUnit* const parent,
    const DeclarationId declaration)
{
    if (parent == nullptr) {
        return std::nullopt;
    }
    const auto& actuals = parent->specialization().actual_identities;
    const auto found = std::ranges::find(
        actuals, declaration,
        &SpecializedHirActualIdentity::declaration);
    return found == actuals.end()
        ? std::optional<std::string_view> { }
        : std::optional<std::string_view> { found->identity };
}

constexpr std::string_view systemverilog_array_identity_prefix {
    "sv-array-v1;"
};

constexpr std::string_view systemverilog_typed_array_identity_prefix {
    "sv-array-v2;"
};

/// The extents of a type's unpacked dimensions, outermost first.
std::optional<std::vector<std::size_t>> systemverilog_unpacked_extents(
    const sv::TypeReference& type, const SpecializedHirUnit& context,
    const SpecializedHirIntegralBinding* const binding = nullptr)
{
    std::vector<std::size_t> extents;
    for (const auto& dimension : type.unpacked_dimensions) {
        const auto bound = [&](const std::optional<std::int64_t> value,
                               const std::optional<ExpressionId> expression)
            -> std::optional<std::int64_t> {
            if (value) {
                return value;
            }
            if (!expression) {
                return std::nullopt;
            }
            const auto evaluated = binding != nullptr
                ? context.evaluate_integral_expression(*expression, *binding)
                : context.evaluate_integral_expression(*expression);
            // An element of an array parameter (`A[B[0]]`, 6.20.2) reaches
            // the shared constant evaluator.
            return evaluated
                ? evaluated
                : shared_constant_integral(context, *expression);
        };
        const auto left = bound(dimension.left, dimension.left_expression);
        // `[n]` has only a size.
        const auto right = dimension.right || dimension.right_expression
            ? bound(dimension.right, dimension.right_expression)
            : left ? std::optional<std::int64_t> { *left - 1 }
                   : std::nullopt;
        const auto first = dimension.right || dimension.right_expression
            ? left
            : std::optional<std::int64_t> { 0 };
        if (!first || !right) {
            return std::nullopt;
        }
        const auto extent = (*first >= *right ? *first - *right
                                              : *right - *first) + 1;
        if (extent <= 0 || extent > (std::int64_t { 1 } << 16)) {
            return std::nullopt;
        }
        extents.push_back(static_cast<std::size_t>(extent));
    }
    return extents;
}

/// An element of an unpacked array actual: the integral fast path, then
/// the shared constant evaluator (a parameter-sized cast `W'(v)`, IEEE
/// 1800-2023 6.24.1).
std::optional<std::int64_t> systemverilog_array_element_value(
    const SpecializedHirUnit& parent, const ExpressionId expression)
{
    if (const auto value = parent.evaluate_integral_expression(expression)) {
        return value;
    }
    return shared_constant_integral(parent, expression);
}

/// The identity of one element of an unpacked array actual.
using SystemVerilogArrayLeaf
    = std::function<std::optional<std::string>(ExpressionId)>;

/// The element identities of an unpacked array actual of the given extents:
/// a positional or `default:` pattern, nested for each dimension, or the
/// name of an unpacked array constant or parameter of the parent. A typed
/// collection reads a parent array parameter's typed elements too.
bool append_systemverilog_array_values(const CompiledDesign& design,
    const ExpressionId expression, const SpecializedHirUnit& parent,
    const std::span<const std::size_t> extents,
    std::vector<std::string>& values, const int depth,
    const SystemVerilogArrayLeaf& leaf, const bool typed)
{
    const auto view = design.find_expression(expression);
    if (extents.empty() || !view
        || view->systemverilog == nullptr
        || values.size() > (std::size_t { 1 } << 16U)) {
        return false;
    }
    const auto& source = *view->systemverilog;
    if (source.kind == sv::ExpressionKind::assignment_pattern) {
        if (source.associations.size() == 1U
            && source.associations.front().choice_marker == support::ExpressionMarker::sv_default_choice) {
            std::size_t count = 1U;
            for (const auto extent : extents) {
                count *= extent;
            }
            const auto value = leaf(source.associations.front().value);
            if (!value || count > (std::size_t { 1 } << 16U)) {
                return false;
            }
            values.insert(values.end(), count, *value);
            return true;
        }
        if (source.associations.size() != extents.front()) {
            return false;
        }
        for (const auto& association : source.associations) {
            if ((!association.choice_spelling.empty()
                || association.choice_marker != support::ExpressionMarker::none)
                || association.choice_marker
                    != support::ExpressionMarker::none) {
                return false;
            }
            if (extents.size() > 1U) {
                if (!support::with_stack([&] { return append_systemverilog_array_values(design,
                        association.value, parent, extents.subspan(1U),
                        values, depth + 1, leaf, typed); })) {
                    return false;
                }
                continue;
            }
            const auto value = leaf(association.value);
            if (!value) {
                return false;
            }
            values.push_back(*value);
        }
        return true;
    }
    // A constant slice of a one-dimensional array value (`L[1+:2]`,
    // IEEE 1800-2017 7.4.6) selects its elements in order.
    if (source.kind == sv::ExpressionKind::slice && extents.size() == 1U
        && source.operands.size() == 3U) {
        const auto base = design.find_expression(source.operands[0]);
        if (!base || base->systemverilog == nullptr
            || base->systemverilog->kind != sv::ExpressionKind::name
            || !base->systemverilog->referenced_name
            || !base->systemverilog->referenced_name->selected) {
            return false;
        }
        const auto base_declaration = design.find_declaration(
            *base->systemverilog->referenced_name->selected);
        if (!base_declaration || base_declaration->systemverilog == nullptr
            || !base_declaration->systemverilog->type
            || base_declaration->systemverilog->type->unpacked_dimensions.size()
                != 1U) {
            return false;
        }
        const auto& range
            = base_declaration->systemverilog->type->unpacked_dimensions.front();
        const auto bound = [&](const std::optional<std::int64_t> value,
                               const std::optional<ExpressionId> id) {
            return value ? value
                : id ? parent.evaluate_integral_expression(*id)
                     : std::optional<std::int64_t> { };
        };
        const auto declared_left = bound(range.left, range.left_expression);
        const auto declared_right = bound(range.right, range.right_expression);
        const auto first = parent.evaluate_integral_expression(source.operands[1]);
        const auto second = parent.evaluate_integral_expression(source.operands[2]);
        if (!declared_left || !declared_right || !first || !second) {
            return false;
        }
        std::int64_t low { };
        std::int64_t high { };
        if (source.text == "+:") {
            low = *first;
            high = *first + *second - 1;
        } else if (source.text == "-:") {
            low = *first - *second + 1;
            high = *first;
        } else {
            low = std::min(*first, *second);
            high = std::max(*first, *second);
        }
        std::vector<std::string> all;
        const auto count = static_cast<std::size_t>(
            std::abs(*declared_left - *declared_right) + 1);
        const std::array extent { count };
        if (!support::with_stack([&] { return append_systemverilog_array_values(design, source.operands[0],
                parent, extent, all, depth + 1, leaf, typed); })
            || all.size() != count) {
            return false;
        }
        // Elements are stored from the declared left bound.
        const bool ascending = *declared_left <= *declared_right;
        std::vector<std::string> picked;
        for (std::size_t position { }; position < count; ++position) {
            const auto index = ascending
                ? *declared_left + static_cast<std::int64_t>(position)
                : *declared_left - static_cast<std::int64_t>(position);
            if (index >= low && index <= high) {
                picked.push_back(std::move(all[position]));
            }
        }
        // A slice keeps the direction of the base array (7.4.6).
        if (picked.size() != extents.front()) {
            return false;
        }
        values.insert(values.end(), std::make_move_iterator(picked.begin()),
            std::make_move_iterator(picked.end()));
        return true;
    }
    // A constant function call, or another constant array expression, is
    // evaluated by elaboration's constant evaluator (13.4.3).
    if (source.kind == sv::ExpressionKind::call) {
        const auto evaluator
            = shared_constant_array_.load(std::memory_order_acquire);
        std::size_t count = 1U;
        for (const auto extent : extents) {
            count *= extent;
        }
        const auto elements = evaluator != nullptr
            ? evaluator(parent, expression)
            : std::nullopt;
        if (!elements || elements->size() != count) {
            return false;
        }
        for (const auto element : *elements) {
            values.push_back(std::to_string(element));
        }
        return true;
    }
    if (source.kind != sv::ExpressionKind::name || !source.referenced_name
        || !source.referenced_name->selected) {
        return false;
    }
    const auto selected = *source.referenced_name->selected;
    if (typed) {
        if (const auto actual = parent.systemverilog_array_elements(selected)) {
            values.insert(values.end(), actual->begin(), actual->end());
            return true;
        }
    } else if (const auto actual = parent.systemverilog_array_actual(selected)) {
        for (const auto element : *actual) {
            values.push_back(std::to_string(element));
        }
        return true;
    }
    const auto declaration = design.find_declaration(selected);
    if (!declaration || declaration->systemverilog == nullptr
        || !declaration->systemverilog->type
        || !declaration->systemverilog->initializer) {
        return false;
    }
    const auto own = systemverilog_unpacked_extents(
        *declaration->systemverilog->type, parent);
    return own && !own->empty()
        && support::with_stack([&] { return append_systemverilog_array_values(design,
            *declaration->systemverilog->initializer, parent, *own, values,
            depth + 1, leaf, typed); });
}

std::atomic<SystemVerilogConstantElement> shared_constant_element_ {
    nullptr
};

/// The identity of an unpacked array parameter actual: its element values,
/// as 64-bit integers where every element is one, else as the canonical
/// constants of the formal's element type (6.20.2).
std::optional<std::string> systemverilog_array_identity(
    const CompiledDesign& design, const ExpressionId expression,
    const sv::TypeReference& formal_type, const SpecializedHirUnit& parent,
    const SpecializedHirIntegralBinding* const siblings = nullptr,
    const std::span<const SpecializedHirActualIdentity> sibling_actuals = { },
    const UnitId child = { })
{
    // The formal's dimensions read the instance's other parameters
    // (`parameter int N = 2, parameter T A[N]`, 6.20.2), so they evaluate
    // with the actuals already bound for this instance.
    const auto extents
        = systemverilog_unpacked_extents(formal_type, parent, siblings);
    if (!extents) {
        return std::nullopt;
    }
    const SystemVerilogArrayLeaf integral
        = [&](const ExpressionId element) -> std::optional<std::string> {
        // A structure or array pattern element takes the element type's
        // layout (10.9), which only the typed collection applies.
        const auto view = design.find_expression(element);
        if (view && view->systemverilog != nullptr
            && view->systemverilog->kind
                == sv::ExpressionKind::assignment_pattern) {
            return std::nullopt;
        }
        const auto value = systemverilog_array_element_value(parent, element);
        return value ? std::optional { std::to_string(*value) }
                     : std::nullopt;
    };
    // Real-family and string elements are never read as integers.
    const bool integral_elements
        = formal_type.value_form != sv::TypeForm::string
        && formal_type.builtin != support::SystemVerilogBuiltinType::string
        && !support::systemverilog_real_family(formal_type.builtin);
    std::vector<std::string> values;
    std::string_view prefix { systemverilog_array_identity_prefix };
    if (!integral_elements
        || !append_systemverilog_array_values(design, expression, parent,
            *extents, values, 0, integral, false)) {
        values.clear();
        const auto evaluator
            = shared_constant_element_.load(std::memory_order_acquire);
        if (evaluator == nullptr) {
            return std::nullopt;
        }
        auto element_type = formal_type;
        element_type.unpacked_dimensions.clear();
        element_type.container_form.reset();
        // The element type is laid out with the instance's other actuals
        // (`logic [W-1:0] A[2]`), unless the instance is of the parent's own
        // unit, whose formals the actual's expressions read.
        const auto typing = !sibling_actuals.empty() && child.valid()
                && child != parent.unit()
            ? std::optional { parent.with_local_actual_identities(
                  sibling_actuals) }
            : std::nullopt;
        const auto& context = typing ? *typing : parent;
        const SystemVerilogArrayLeaf typed
            = [&](const ExpressionId element) {
                  return evaluator(context, element, element_type);
              };
        if (!append_systemverilog_array_values(design, expression, parent,
                *extents, values, 0, typed, true)) {
            return std::nullopt;
        }
        prefix = systemverilog_typed_array_identity_prefix;
    }
    if (values.empty()) {
        return std::nullopt;
    }
    std::string identity { prefix };
    for (const auto& value : values) {
        append_identity_component(identity, value);
    }
    return identity;
}

DeclarationId concrete_actual_declaration(
    const SpecializedHirUnit* const parent,
    const DeclarationId declaration)
{
    if (parent == nullptr) {
        return declaration;
    }
    return CompiledDesignResolver { *parent }
        .actual_declaration(declaration)
        .value_or(declaration);
}

/// Whether the declarations analysis stored for the actual `name` of a
/// formal generic subprogram (its selected declaration and overloads)
/// include a subprogram and none of the formal's kind, a function when
/// `function` is true and a procedure otherwise (6.5.6.2, 6.5.7.2). An alias
/// of a subprogram stands for the subprogram its analyzed name selects
/// (6.6.3), also through an alias of an alias.
bool vhdl_name_denotes_other_kind_only(const CompiledDesign& design,
    const vhdl::Name& name, const bool function)
{
    constexpr std::size_t max_alias_hops = 64U;
    bool other_kind { };
    const auto same_kind = [&](const DeclarationId id) {
        auto declaration = design.find_declaration(id);
        for (std::size_t hop { }; declaration && declaration->vhdl != nullptr
             && hop < max_alias_hops
             && declaration->vhdl->form == vhdl::DeclarationForm::alias
             && declaration->vhdl->alias_target
             && declaration->vhdl->alias_target->selected;
             ++hop) {
            declaration = design.find_declaration(
                *declaration->vhdl->alias_target->selected);
        }
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->callable) {
            return false;
        }
        if (declaration->vhdl->callable->function == function) {
            return true;
        }
        other_kind = true;
        return false;
    };
    if (name.selected && same_kind(*name.selected)) {
        return false;
    }
    if (std::ranges::any_of(name.overloads, same_kind)) {
        return false;
    }
    return other_kind;
}

/// The stored subprogram actual of a formal generic subprogram (C4b): the
/// resolution of the declaration analysis chose, checked as an actual
/// (6.5.7.2: a body to execute, a pure function, a time-free procedure).
/// False with the association rejected.
template <typename Actual, typename Binding, typename Reject>
bool bind_stored_vhdl_subprogram_actual(const CompiledDesign& design,
    const UnitId target_unit, const SpecializedHirUnit* const parent,
    const auto& formal, const vhdl::Declaration& formal_record,
    const Actual& actual, const vhdl::Expression& source, Binding& binding,
    Reject& reject)
{
    const CompiledDesignResolver resolver { design, target_unit,
        parent != nullptr && &parent->design() == &design ? parent : nullptr };
    const auto resolved
        = resolver.resolve_vhdl_callable(*source.resolved_declaration);
    const auto name = [&] {
        const auto* const declaration
            = design.vhdl_hir.find_declaration(*source.resolved_declaration);
        return declaration != nullptr ? declaration->name : source.text;
    }();
    if (resolved.candidates.empty()) {
        reject(actual,
            SpecializedHirAssociationDiagnostic::callable_body_missing,
            "VHDL interface subprogram actual '" + name
                + "' has no executable body",
            formal.declaration);
        return false;
    }
    const auto& match = resolved.candidates.front();
    const bool function = formal_record.callable->function;
    auto selected = parent != nullptr && &parent->design() == &design
        ? parent->find_declaration(match.body)
        : std::optional<CompiledDeclarationView> { };
    if (!selected) {
        selected = design.find_declaration(match.body);
    }
    if (function && selected && selected->vhdl != nullptr
        && selected->vhdl->callable && !selected->vhdl->callable->pure) {
        reject(actual, SpecializedHirAssociationDiagnostic::callable_impure,
            "VHDL interface function actual '" + name + "' must be pure",
            formal.declaration);
        return false;
    }
    if (!function && !resolver.vhdl_procedure_is_time_free(match.body)) {
        reject(actual,
            SpecializedHirAssociationDiagnostic::callable_time_dependent,
            "VHDL interface procedure actual '" + name
                + "' must be time-free and may update only variables and "
                  "formals",
            formal.declaration);
        return false;
    }
    binding.actual_declaration = match.key;
    if (parent != nullptr && &parent->design() == &design) {
        binding.actual_declaration
            = concrete_actual_declaration(parent, *binding.actual_declaration);
    }
    return true;
}

std::optional<DeclarationId> expression_declaration(
    const CompiledDesign& design, const ExpressionId expression,
    const SpecializedHirUnit* const parent)
{
    const auto view = design.find_expression(expression);
    if (!view) {
        return std::nullopt;
    }
    const auto effective = parent != nullptr
            && &parent->design() == &design
        ? parent
        : nullptr;
    auto selected_unit = effective != nullptr
        ? effective->unit()
        : UnitId { };
    const auto scope = view->systemverilog != nullptr
        ? view->systemverilog->scope
        : view->vhdl->scope;
    if (!selected_unit.valid() && scope.valid()
        && scope.value() < design.semantics.scopes().size()) {
        selected_unit = design.semantics.scopes()[scope.value()].unit;
    }
    if (!selected_unit.valid()) {
        return std::nullopt;
    }
    const CompiledDesignResolver resolver {
        design, selected_unit, effective
    };
    const auto selected
        = resolver.resolve_expression_name(expression).unique();
    if (!selected) {
        return std::nullopt;
    }
    return resolver.actual_declaration(*selected).value_or(*selected);
}

std::string expression_identity(const CompiledDesign& design,
    ExpressionId expression, const SpecializedHirUnit* parent,
    std::set<ExpressionId>& active);

std::string source_identity(
    const CompiledDesign& design, const SourceSpanId source)
{
    if (!source.valid()
        || source.value() >= design.semantics.source_spans().size()) {
        return "missing-source";
    }
    const auto& span = design.semantics.source_spans()[source.value()];
    const auto digest = span.file.valid()
            && span.file.value() < design.semantics.source_files().size()
        ? design.semantics.source_files()[span.file.value()].content_digest
        : std::string { };
    std::string result;
    append_identity_component(result, span.logical_name);
    append_identity_component(result, digest);
    append_identity_component(result, std::to_string(span.begin.offset));
    append_identity_component(result, std::to_string(span.end.offset));
    return result;
}

std::string vhdl_reference_spelling(const vhdl::Name& name)
{
    return name.canonical.empty() ? name.spelling : name.canonical;
}

std::string vhdl_reference_spelling(const TypeReference& reference)
{
    return reference.spelling;
}

std::string vhdl_declaration_identity(
    const CompiledDesign& design, const DeclarationId declaration_id,
    const SpecializedHirUnit* const parent,
    std::set<DeclarationId>& active_declarations)
{
    if (!active_declarations.insert(declaration_id).second) {
        return "recursive-vhdl-declaration";
    }
    const auto finish = [&](std::string value) {
        active_declarations.erase(declaration_id);
        return value;
    };
    const auto declaration = design.find_declaration(declaration_id);
    if (!declaration || declaration->vhdl == nullptr) {
        return finish({ });
    }
    const auto& record = *declaration->vhdl;
    using Form = vhdl::DeclarationForm;
    const bool generic_subprogram
        = record.form == Form::generic_function_instance
        || record.form == Form::generic_procedure_instance;
    const bool package_instance = record.form == Form::package_instance;
    const bool callable = record.form == Form::function
        || record.form == Form::procedure;
    if (!generic_subprogram && !package_instance && !callable) {
        return finish({ });
    }

    std::string result = generic_subprogram
        ? "vhdl-generic-subprogram-v1;"
        : package_instance ? "vhdl-package-instance-v1;"
                           : "vhdl-callable-v1;";
    append_identity_component(result, record.name);
    append_identity_component(result, source_identity(design, record.source));
    std::vector<std::pair<std::string, std::string>> display_actuals;
    if (record.package) {
        append_identity_component(result,
            vhdl_reference_spelling(record.package->template_name));
        append_identity_component(result,
            record.package->generic_map_box ? "box" : "explicit");
        for (const auto& association : record.package->generic_map) {
            append_identity_component(result,
                association.formal
                    ? vhdl_reference_spelling(*association.formal)
                    : std::string { });
            append_identity_component(result,
                std::to_string(static_cast<unsigned>(association.kind)));
            if (association.expression) {
                std::set<ExpressionId> active_expressions;
                append_identity_component(result,
                    expression_identity(design, *association.expression,
                        parent, active_expressions));
                if ((package_instance || generic_subprogram)
                    && association.formal
                    && parent != nullptr
                    && &parent->design() == &design) {
                    if (const auto value
                        = parent->evaluate_integral_expression(
                            *association.expression)) {
                        display_actuals.emplace_back(
                            vhdl_reference_spelling(*association.formal),
                            std::to_string(*value));
                    }
                }
            } else if (association.type) {
                append_identity_component(result,
                    vhdl_reference_spelling(association.type->type_mark));
                append_identity_component(result,
                    association.type->executable_width
                        ? std::to_string(
                              *association.type->executable_width)
                        : std::string { });
            }
        }
        if (package_instance) {
            result.append("template=");
            result.append(vhdl_reference_spelling(
                record.package->template_name));
            for (const auto& [name, value] : display_actuals) {
                result.push_back(';');
                result.append(name);
                result.push_back('=');
                result.append(value);
            }
            result.push_back(';');
        } else if (generic_subprogram) {
            result.append("kind=");
            result.append(record.form == Form::generic_function_instance
                    ? "function"
                    : "procedure");
            result.append(";template=");
            result.append(vhdl_reference_spelling(
                record.package->template_name));
            for (const auto& [name, value] : display_actuals) {
                result.append(";generic=");
                result.append(name);
                result.push_back('=');
                result.append(value);
            }
            result.push_back(';');
        }
    }

    // A callable declared in a package specification executes the matching
    // package-body declaration. Include that body's source digest directly in
    // the actual identity so changing only the body invalidates the cache.
    if (callable && record.callable && !record.callable->defined
        && record.scope.valid()
        && record.scope.value() < design.semantics.scopes().size()) {
        const auto owner_id
            = design.semantics.scopes()[record.scope.value()].unit;
        const auto owner = design.find_unit(owner_id);
        if (owner && owner->vhdl != nullptr
            && owner->vhdl->kind == vhdl::UnitKind::package) {
            // BD2 E1 R1b: the package bodies (unit order) among the units of
            // the package's name (hub index, ignoring case), by the former
            // predicate.
            const auto is_body = [&](const vhdl::Unit& unit) {
                return unit.kind == vhdl::UnitKind::package
                    && !unit.primary_name.empty()
                    && support::equal_ignoring_ascii_case(
                        unit.library, owner->vhdl->library)
                    && support::equal_ignoring_ascii_case(
                        unit.name, owner->vhdl->name);
            };
            const auto bodies = checked_find(
                "compiled_design_specialization.cpp:"
                "vhdl_declaration_identity: package body units",
                [&] {
                    std::vector<const vhdl::Unit*> found;
                    const auto vhdl_units = design.vhdl_units();
                    for (const auto position :
                        design.vhdl_units_named_ignoring_case(
                            owner->vhdl->name)) {
                        if (is_body(vhdl_units[position])) {
                            found.push_back(&vhdl_units[position]);
                        }
                    }
                    return found;
                },
                [&] {
                    std::vector<const vhdl::Unit*> found;
                    for (const auto& unit : design.vhdl_units()) {
                        if (is_body(unit)) {
                            found.push_back(&unit);
                        }
                    }
                    return found;
                });
            for (const auto* unit_pointer : bodies) {
                const auto& unit = *unit_pointer;
                for (const auto candidate_id : unit.declarations) {
                    const auto candidate
                        = design.find_declaration(candidate_id);
                    if (candidate && candidate->vhdl != nullptr
                        && candidate->vhdl->form == record.form
                        && candidate->vhdl->callable
                        && candidate->vhdl->callable->defined
                        && support::equal_ignoring_ascii_case(
                            candidate->vhdl->name, record.name)) {
                        append_identity_component(result,
                            source_identity(
                                design, candidate->vhdl->source));
                    }
                }
            }
        }
    }
    return finish(std::move(result));
}

std::string expression_identity(const CompiledDesign& design,
    const ExpressionId expression,
    const SpecializedHirUnit* const parent,
    std::set<ExpressionId>& active)
{
    if (parent != nullptr && &parent->design() == &design) {
        if (const auto value = parent->evaluate_integral_expression(
                expression)) {
            return std::to_string(*value);
        }
        // A REAL-class actual is its value (6.5.6.2, 14.4.2.1), which the
        // instance's evaluator reads (vhdl_real_expression).
        if (const auto view = design.find_expression(expression);
            view && view->vhdl != nullptr
            && vhdl_real_typed(design, view->vhdl->type)) {
            if (const auto value
                = parent->evaluate_vhdl_real_expression(expression)) {
                return vhdl_real_identity(*value);
            }
        }
    }
    if (!active.insert(expression).second) {
        return "recursive-expression";
    }
    const auto view = design.find_expression(expression);
    if (!view) {
        active.erase(expression);
        return "missing-expression";
    }
    const auto selected = view->systemverilog != nullptr
            && view->systemverilog->kind == sv::ExpressionKind::name
            && view->systemverilog->referenced_name
        ? view->systemverilog->referenced_name->selected
        : view->vhdl != nullptr
                && view->vhdl->kind == vhdl::ExpressionKind::name
                && view->vhdl->referenced_name
        ? view->vhdl->referenced_name->selected
        : std::nullopt;
    if (selected) {
        if (const auto actual = parent_actual_identity(parent, *selected)) {
            active.erase(expression);
            return std::string { *actual };
        }
    }
    std::string result = view->systemverilog != nullptr
        ? "sv-expression-v1;"
        : "vhdl-expression-v1;";
    const auto append_expression = [&](const auto& record) {
        using Expression = std::remove_cvref_t<decltype(record)>;
        using Kind = decltype(record.kind);
        append_identity_component(result,
            std::to_string(static_cast<unsigned>(record.kind)));
        if (record.kind == Kind::name && record.referenced_name
            && record.referenced_name->selected) {
            if (const auto actual = parent_actual_identity(
                    parent, *record.referenced_name->selected)) {
                append_identity_component(result, *actual);
            } else {
                std::set<DeclarationId> active_declarations;
                const auto declaration_identity
                    = vhdl_declaration_identity(design,
                        *record.referenced_name->selected, parent,
                        active_declarations);
                append_identity_component(result,
                    declaration_identity.empty()
                        ? std::string_view { record.text }
                        : std::string_view { declaration_identity });
            }
        } else {
            append_identity_component(result, record.text);
        }
        append_identity_component(result, record.nominal_type);
        if (record.decoded_string) {
            append_identity_component(result, *record.decoded_string);
        }
        for (const auto operand : record.operands) {
            append_identity_component(result,
                expression_identity(design, operand, parent, active));
        }
        if constexpr (std::is_same_v<Expression, sv::Expression>) {
            append_identity_component(result, record.class_identity);
            append_identity_component(
                result, record.class_member_identity);
        }
    };
    if (view->systemverilog != nullptr) {
        if ((view->systemverilog->kind
                    == sv::ExpressionKind::integer_literal
                || view->systemverilog->kind
                    == sv::ExpressionKind::boolean_literal
                || view->systemverilog->kind
                    == sv::ExpressionKind::logic_literal)
            && parse_integral_identity(view->systemverilog->text)) {
            result = std::to_string(
                *parse_integral_identity(view->systemverilog->text));
        } else {
            append_expression(*view->systemverilog);
        }
    } else if (view->vhdl->kind == vhdl::ExpressionKind::boolean_literal
        && view->vhdl->boolean_value) {
        // BOOLEAN's literal as typing decided it (5.2.2.1).
        result = *view->vhdl->boolean_value ? "1" : "0";
    } else if ((view->vhdl->kind
                       == vhdl::ExpressionKind::integer_literal
                   || view->vhdl->kind
                       == vhdl::ExpressionKind::logic_literal)
        && parse_integral_identity(view->vhdl->text)) {
        result = std::to_string(
            *parse_integral_identity(view->vhdl->text));
    } else {
        append_expression(*view->vhdl);
    }
    active.erase(expression);
    return result;
}

std::string expression_identity(const CompiledDesign& design,
    const ExpressionId expression,
    const SpecializedHirUnit* const parent)
{
    std::set<ExpressionId> active;
    return expression_identity(design, expression, parent, active);
}

std::string systemverilog_type_identity(
    const CompiledDesign& design, const sv::TypeReference& type,
    const SpecializedHirUnit* const parent)
{
    std::string result = "sv-type-v1;";
    append_identity_component(result, type.target.spelling);
    append_identity_component(result, type.class_identity);
    append_identity_component(
        result, type.virtual_interface ? "virtual-interface" : "value");
    append_identity_component(result, type.interface_type);
    append_identity_component(result, type.interface_modport);
    for (const auto& actual : type.interface_parameter_actuals) {
        append_identity_component(
            result, actual.formal.value_or(std::string { }));
        if (actual.expression) {
            append_identity_component(result,
                expression_identity(design, *actual.expression, parent));
        } else if (actual.type) {
            append_identity_component(result,
                systemverilog_type_identity(
                    design, *actual.type, parent));
        } else {
            append_identity_component(result, "default");
        }
    }
    append_identity_component(result, type.systemverilog_net_type);
    append_identity_component(
        result, type.systemverilog_resolution_function);
    append_identity_component(result,
        type.value_form
            ? std::to_string(static_cast<unsigned>(*type.value_form))
            : std::string { });
    append_identity_component(result,
        type.executable_width
            ? std::to_string(*type.executable_width)
            : std::string { });
    // Signedness of the stored subtype (identity text, not a type name).
    append_identity_component(result, type.signed_value ? "+sign" : "-sign");
    append_identity_component(result, type.four_state ? "four" : "two");
    if (type.packed_range) {
        append_identity_component(result,
            type.packed_range->left
                ? std::to_string(*type.packed_range->left)
                : type.packed_range->left_expression
                ? expression_identity(design,
                    *type.packed_range->left_expression, parent)
                : std::string { });
        append_identity_component(result,
            type.packed_range->right
                ? std::to_string(*type.packed_range->right)
                : type.packed_range->right_expression
                ? expression_identity(design,
                    *type.packed_range->right_expression, parent)
                : std::string { });
        append_identity_component(result,
            type.packed_range->descending ? "downto" : "to");
    }
    for (const auto& dimension : type.unpacked_dimensions) {
        append_identity_component(result,
            dimension.left ? std::to_string(*dimension.left)
                           : std::string { });
        append_identity_component(result,
            dimension.right ? std::to_string(*dimension.right)
                            : std::string { });
        append_identity_component(result,
            dimension.descending ? "downto" : "to");
    }
    for (const auto& element : type.container_element_types) {
        append_identity_component(result,
            systemverilog_type_identity(design, element, parent));
    }
    return result;
}

std::string vhdl_type_definition_identity(const CompiledDesign& design,
    TypeId type, const SpecializedHirUnit* parent,
    std::set<TypeId>& active_types);

void append_vhdl_range_identity(std::string& result,
    const CompiledDesign& design,
    const vhdl::RangeConstraint& constraint,
    const SpecializedHirUnit* const parent)
{
    const auto boundary_identity = [&](const auto value,
                                       const auto expression) {
        if (value) {
            return std::to_string(*value);
        }
        return expression
            ? expression_identity(design, *expression, parent)
            : std::string { };
    };
    append_identity_component(result,
        std::to_string(static_cast<unsigned>(constraint.kind)));
    append_identity_component(result,
        boundary_identity(
            constraint.left, constraint.left_expression));
    append_identity_component(result,
        boundary_identity(
            constraint.right, constraint.right_expression));
    append_identity_component(result,
        constraint.descending ? "downto" : "to");
    append_identity_component(result,
        constraint.null ? "null" : "non-null");
}

std::string vhdl_subtype_identity(const CompiledDesign& design,
    const vhdl::SubtypeIndication& type,
    const SpecializedHirUnit* const parent,
    std::set<TypeId>& active_types)
{
    std::string result = "vhdl-type-v1;";
    if (type.type_mark.target.valid()) {
        append_identity_component(result,
            vhdl_type_definition_identity(design,
                type.type_mark.target, parent, active_types));
    } else {
        append_identity_component(result, type.type_mark.spelling);
    }
    append_identity_component(result,
        std::to_string(static_cast<unsigned>(type.domain)));
    append_identity_component(result,
        type.executable_width
            ? std::to_string(*type.executable_width)
            : std::string { });
    // Signedness of the stored subtype (identity text, not a type name).
    append_identity_component(result,
        type.signed_value ? "+sign" : "-sign");
    append_identity_component(result,
        type.unconstrained ? "unconstrained" : "constrained");
    append_identity_component(result,
        std::to_string(type.integer_storage_width));
    append_identity_component(result,
        std::to_string(static_cast<unsigned>(
            type.unspecified_class)));
    append_identity_component(result,
        std::to_string(type.unspecified_array_index_count));
    append_identity_component(result,
        type.unspecified_inference_identity);
    append_identity_component(result,
        type.resolution_function.text());
    append_identity_component(result,
        type.predefined_attribute
            ? std::to_string(static_cast<unsigned>(
                  *type.predefined_attribute))
            : std::string { });
    append_identity_component(result,
        type.predefined_attribute_dimension
            ? expression_identity(design,
                  *type.predefined_attribute_dimension, parent)
            : std::string { });
    for (const auto& component : type.unspecified_components) {
        append_identity_component(result,
            vhdl_subtype_identity(design, component, parent, active_types));
    }
    for (const auto& constraint : type.constraints) {
        append_vhdl_range_identity(
            result, design, constraint, parent);
    }
    return result;
}

std::string vhdl_type_definition_identity(const CompiledDesign& design,
    const TypeId type_id, const SpecializedHirUnit* const parent,
    std::set<TypeId>& active_types)
{
    if (!active_types.insert(type_id).second) {
        return "recursive-vhdl-type";
    }
    const auto finish = [&](std::string value) {
        active_types.erase(type_id);
        return value;
    };
    const auto selected = design.find_type(type_id);
    if (!selected || selected->vhdl == nullptr) {
        return finish("missing-vhdl-type");
    }
    // A named type actual must carry its declaration's shape rather than its
    // source-file digest. That makes the identity sensitive to the selected
    // type while keeping unrelated declarations in the same unit out of a
    // child's specialization key.
    const auto& type = *selected->vhdl;
    std::string result = "vhdl-type-v1;structural;";
    append_identity_component(result,
        std::to_string(static_cast<unsigned>(type.form)));
    append_identity_component(result, type.name);
    append_identity_component(result,
        vhdl_subtype_identity(
            design, type.base, parent, active_types));
    for (const auto& literal : type.enumeration_literals) {
        append_identity_component(result, literal.spelling);
        append_identity_component(result,
            std::to_string(literal.ordinal));
    }
    for (const auto& dimension : type.array_dimensions) {
        append_identity_component(result,
            dimension.index_subtype.text());
        append_identity_component(result,
            dimension.unconstrained
                ? "unconstrained"
                : "constrained");
        if (dimension.constraint) {
            append_vhdl_range_identity(
                result, design, *dimension.constraint, parent);
        } else {
            append_identity_component(result, "no-constraint");
        }
    }
    if (type.element_subtype) {
        append_identity_component(result,
            vhdl_subtype_identity(design, *type.element_subtype,
                parent, active_types));
    }
    for (const auto& element : type.record_elements) {
        // The element's lexical identity (15.4: an extended identifier
        // exact, a basic one case-folded), as typing finds it.
        append_identity_component(result,
            element.symbol.valid()
                ? std::string { support::SymbolTable::global().text(
                      element.symbol) }
                : element.name);
        append_identity_component(result,
            vhdl_subtype_identity(design, element.subtype,
                parent, active_types));
    }
    if (type.designated_subtype) {
        append_identity_component(result,
            vhdl_subtype_identity(design,
                *type.designated_subtype, parent, active_types));
    }
    append_identity_component(
        result, std::to_string(type.maximum_objects));
    append_identity_component(result,
        type.deallocate_releases_storage ? "release" : "retain");
    append_identity_component(result,
        type.reclaim_when_unreachable ? "reclaim" : "explicit");
    for (const auto member : type.protected_members) {
        const auto declaration = design.find_declaration(member);
        append_identity_component(result,
            declaration && declaration->vhdl != nullptr
                ? std::string_view { declaration->vhdl->name }
                : std::string_view { "missing-member" });
    }
    for (const auto& unit : type.physical_units) {
        append_identity_component(result, unit.name);
        const auto scale_identity = unit.scale_factor
            ? std::to_string(*unit.scale_factor)
            : unit.scale
            ? expression_identity(design, *unit.scale, parent)
            : std::string { };
        append_identity_component(result,
            scale_identity);
    }
    for (const auto attribute : type.attributes) {
        append_identity_component(result,
            std::to_string(static_cast<unsigned>(attribute)));
    }
    if (type.scalar_range) {
        append_vhdl_range_identity(
            result, design, *type.scalar_range, parent);
    }
    using Form = vhdl::TypeForm;
    if (type.form == Form::protected_type
        || type.form == Form::protected_body) {
        append_identity_component(result,
            source_identity(design, type.source));
    }
    return finish(std::move(result));
}

std::string vhdl_type_identity(const CompiledDesign& design,
    const vhdl::SubtypeIndication& type,
    const SpecializedHirUnit* const parent)
{
    std::set<TypeId> active_types;
    auto result = vhdl_subtype_identity(
        design, type, parent, active_types);
    if (parent == nullptr) {
        return result;
    }
    for (const auto& constraint : type.constraints) {
        if ((constraint.kind != vhdl::RangeKind::discrete
                && constraint.kind != vhdl::RangeKind::enumeration)
            || (!constraint.left && !constraint.left_expression)
            || (!constraint.right && !constraint.right_expression)) {
            continue;
        }
        const auto left = constraint.left
            ? constraint.left
            : parent->evaluate_integral_expression(
                  *constraint.left_expression);
        const auto right = constraint.right
            ? constraint.right
            : parent->evaluate_integral_expression(
                  *constraint.right_expression);
        if (left && right) {
            result += ";enum-range=" + std::to_string(*left)
                + ":" + std::to_string(*right) + ":"
                + (constraint.descending ? "1" : "0");
        }
    }
    return result;
}

// The class of a type the compiler serves (5.8.x): `row` is the STANDARD
// declaration (16.3) analysis stored for the mark (none when there is no
// stored name), else the value domain decides.
InferredVhdlTypeClass vhdl_builtin_type_class(const vhdl::ValueDomain domain,
    const support::StandardDeclaration row = support::StandardDeclaration::none)
{
    using SD = support::StandardDeclaration;
    switch (row) {
    case SD::string:
    case SD::bit_vector:
    case SD::boolean_vector:
    case SD::integer_vector:
    case SD::real_vector:
    case SD::time_vector:
        return InferredVhdlTypeClass::array;
    case SD::integer:
    case SD::natural:
    case SD::positive:
        return InferredVhdlTypeClass::integer;
    case SD::real:
        return InferredVhdlTypeClass::floating;
    case SD::time:
    case SD::delay_length:
        return InferredVhdlTypeClass::physical;
    case SD::boolean:
    case SD::bit:
    case SD::character:
        return InferredVhdlTypeClass::discrete;
    default:
        break;
    }
    if (support::vhdl_standard_enumeration_of(row) != nullptr) {
        return InferredVhdlTypeClass::discrete;
    }
    if (domain == vhdl::ValueDomain::integer) {
        return InferredVhdlTypeClass::integer;
    }
    if (domain == vhdl::ValueDomain::boolean
        || domain == vhdl::ValueDomain::bit2
        || domain == vhdl::ValueDomain::logic4
        || domain == vhdl::ValueDomain::logic9) {
        return InferredVhdlTypeClass::discrete;
    }
    if (domain == vhdl::ValueDomain::string) {
        return InferredVhdlTypeClass::array;
    }
    return InferredVhdlTypeClass::unknown;
}

InferredVhdlTypeClass vhdl_subtype_class(
    const CompiledDesign& design, const vhdl::SubtypeIndication& subtype,
    std::set<TypeId>& active)
{
    if (subtype.type_mark.target.valid()
        && active.insert(subtype.type_mark.target).second) {
        const auto type = design.find_type(subtype.type_mark.target);
        if (type && type->vhdl != nullptr) {
            const auto& definition = *type->vhdl;
            auto result = InferredVhdlTypeClass::unknown;
            switch (definition.form) {
            case vhdl::TypeForm::enumeration:
                result = InferredVhdlTypeClass::discrete;
                break;
            case vhdl::TypeForm::array:
                result = InferredVhdlTypeClass::array;
                break;
            case vhdl::TypeForm::record:
                result = InferredVhdlTypeClass::composite;
                break;
            case vhdl::TypeForm::access:
                result = InferredVhdlTypeClass::access;
                break;
            case vhdl::TypeForm::file:
                result = InferredVhdlTypeClass::file;
                break;
            case vhdl::TypeForm::protected_type:
            case vhdl::TypeForm::protected_body:
                result = InferredVhdlTypeClass::protected_type;
                break;
            case vhdl::TypeForm::physical:
                result = InferredVhdlTypeClass::physical;
                break;
            case vhdl::TypeForm::subtype:
            case vhdl::TypeForm::alias:
                result = vhdl_subtype_class(
                    design, definition.base, active);
                break;
            case vhdl::TypeForm::scalar:
                result = vhdl_builtin_type_class(definition.base.domain);
                break;
            case vhdl::TypeForm::unresolved:
                result = InferredVhdlTypeClass::unknown;
                break;
            }
            active.erase(subtype.type_mark.target);
            if (result != InferredVhdlTypeClass::unknown) {
                return result;
            }
        } else {
            active.erase(subtype.type_mark.target);
        }
    }
    return vhdl_builtin_type_class(subtype.domain,
        subtype.written_type_mark ? subtype.written_type_mark->standard
                                  : support::StandardDeclaration::none);
}

InferredVhdlTypeClass vhdl_subtype_class(
    const CompiledDesign& design, const vhdl::SubtypeIndication& subtype)
{
    std::set<TypeId> active;
    return vhdl_subtype_class(design, subtype, active);
}

InferredVhdlTypeClass vhdl_declaration_type_class(
    const CompiledDesign& design, const DeclarationId declaration)
{
    const auto selected = design.find_declaration(declaration);
    return selected && selected->vhdl != nullptr
            && selected->vhdl->subtype
        ? vhdl_subtype_class(design, *selected->vhdl->subtype)
        : InferredVhdlTypeClass::unknown;
}

bool vhdl_unspecified_type_accepts(
    const vhdl::UnspecifiedTypeClass formal,
    const InferredVhdlTypeClass actual)
{
    if (formal == vhdl::UnspecifiedTypeClass::none) {
        return true;
    }
    // A restricted unspecified type generic is not a wildcard.  Failing to
    // recover the actual's class cannot make an otherwise incompatible
    // actual legal; doing so used to accept an array for "type T is range <>".
    if (actual == InferredVhdlTypeClass::unknown) {
        return false;
    }
    using Formal = vhdl::UnspecifiedTypeClass;
    using Actual = InferredVhdlTypeClass;
    switch (formal) {
    case Formal::private_type:
        return actual != Actual::file
            && actual != Actual::protected_type;
    case Formal::scalar:
        return actual == Actual::discrete
            || actual == Actual::integer
            || actual == Actual::physical
            || actual == Actual::floating;
    case Formal::discrete:
        return actual == Actual::discrete
            || actual == Actual::integer;
    case Formal::integer:
        return actual == Actual::integer;
    case Formal::physical:
        return actual == Actual::physical;
    case Formal::floating:
        return actual == Actual::floating;
    case Formal::array:
        return actual == Actual::array;
    case Formal::access:
        return actual == Actual::access;
    case Formal::file:
        return actual == Actual::file;
    case Formal::none:
        return true;
    }
    return false;
}

struct InferredVhdlTypeActual {
    std::string identity;
    std::optional<DeclarationId> declaration;
    InferredVhdlTypeClass type_class {
        InferredVhdlTypeClass::unknown
    };
    std::optional<ExpressionId> expression { };
    std::optional<vhdl::SubtypeIndication> subtype;
};

std::optional<InferredVhdlTypeActual> vhdl_type_mark_actual(
    const CompiledDesign& design, const vhdl::Expression& expression,
    const SpecializedHirUnit* const parent)
{
    // A type mark is a name analysis resolved (12.3, 12.4): with no name
    // there is no type it denotes.
    if (!expression.referenced_name) {
        return std::nullopt;
    }
    const auto& reference = *expression.referenced_name;
    const auto type_name = !expression.text.empty()
        ? std::string_view { expression.text }
        : reference.text();
    if (parent != nullptr && &parent->design() == &design) {
        const auto& actuals = parent->specialization().actual_identities;
        const auto actual = std::ranges::find_if(
            actuals, [&](const SpecializedHirActualIdentity& candidate) {
                if (reference.selected
                    && candidate.declaration == *reference.selected) {
                    return true;
                }
                const auto declaration = parent->find_declaration(
                    candidate.declaration);
                return declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form
                        == vhdl::DeclarationForm::generic_type
                    && support::equal_ignoring_ascii_case(
                        declaration->vhdl->name, type_name);
            });
        if (actual != actuals.end()) {
            if (actual->identity.empty()) {
                return std::nullopt;
            }
            return InferredVhdlTypeActual {
                actual->identity, actual->actual_declaration,
                actual->actual_declaration
                    ? vhdl_declaration_type_class(design,
                          *actual->actual_declaration)
                    : InferredVhdlTypeClass::unknown,
                actual->actual_expression,
                actual->vhdl_type };
        }
    }

    std::optional<DeclarationId> declaration = reference.selected;
    std::optional<std::string> structural_identity;
    std::optional<vhdl::SubtypeIndication> subtype;
    // The mark denotes the type visible where the actual is written (IEEE
    // 1076-2019 12.3, 12.4), a provided type such as FIXED_PKG's SFIXED
    // included, whatever other declarations share its name.
    std::optional<CompiledDesignResolver> resolver;
    if (expression.scope.valid()
        && expression.scope.value() < design.semantics.scopes().size()) {
        resolver.emplace(design,
            design.semantics.scopes()[expression.scope.value()].unit,
            parent != nullptr && &parent->design() == &design ? parent
                                                               : nullptr);
    }
    // A STANDARD type mark as name analysis stored it (16.3, 12.3): no
    // declaration of the design.
    const bool standard_mark = reference.analyzed
        && reference.standard != support::StandardDeclaration::none
        && provided_type_of(reference.standard).value_or(vhdl::ProvidedType::none)
            != vhdl::ProvidedType::none;
    if (!declaration && resolver && !standard_mark) {
        if (resolver->vhdl_scope_analyzed(expression.scope)) {
            note_vhdl_unstored_name(
                "specialization::infer_vhdl_type_actual(named_type)",
                reference, expression.scope);
        }
        // Gate BD2 K3: never looked up by its spelling.
    }
    if (!declaration && !standard_mark) {
        auto scope = std::optional<ScopeId> { expression.scope };
        while (scope && !declaration) {
            // BD2 E1 R1c: the scope's declarations (one scope's list) with the
            // former predicate.
            const auto candidate = checked_find(
                "compiled_design_specialization.cpp:"
                "vhdl_type_mark_actual: type declaration in scope",
                [&] {
                    std::optional<DeclarationId> unique;
                    const auto in_scope
                        = design.vhdl_declarations_in_scope(*scope);
                    for (const auto record_id : in_scope
                            ? *in_scope : std::span<const DeclarationId> { }) {
                        const auto* record
                            = design.vhdl_hir.find_declaration(record_id);
                        if (record == nullptr
                            || !vhdl_type_declaration_form(record->form)
                            || !support::equal_ignoring_ascii_case(
                                record->name, type_name)) {
                            continue;
                        }
                        if (unique) {
                            unique.reset();
                            break;
                        }
                        unique = record->id;
                    }
                    return unique;
                },
                [&] {
                    std::optional<DeclarationId> unique;
                    for (const auto& record : design.vhdl_hir.declarations()) {
                        if (record.scope != *scope
                            || !vhdl_type_declaration_form(record.form)
                            || !support::equal_ignoring_ascii_case(
                                record.name, type_name)) {
                            continue;
                        }
                        if (unique) {
                            unique.reset();
                            break;
                        }
                        unique = record.id;
                    }
                    return unique;
                });
            if (candidate) {
                declaration = candidate;
                break;
            }
            const auto* found = design.find_scope(*scope);
            scope = found != nullptr ? found->parent : std::nullopt;
        }
    }
    if (!declaration && !standard_mark) {
        auto simple_type_name = type_name;
        if (const auto separator = simple_type_name.find_last_of('.');
            separator != std::string_view::npos) {
            simple_type_name.remove_prefix(separator + 1U);
        }
        // BD2 E1 R1c: the declarations of that name ignoring case (hub
        // index) with the former type-form filter; exactly one is the answer.
        const auto candidate = checked_find(
            "compiled_design_specialization.cpp:"
            "vhdl_type_mark_actual: type declaration by name",
            [&] {
                std::optional<DeclarationId> unique;
                std::size_t matches { };
                for (const auto record_id :
                    design.vhdl_declarations_named_ignoring_case(
                        simple_type_name)) {
                    const auto* record
                        = design.vhdl_hir.find_declaration(record_id);
                    if (record == nullptr
                        || !vhdl_type_declaration_form(record->form)
                        || !support::equal_ignoring_ascii_case(
                            record->name, simple_type_name)) {
                        continue;
                    }
                    ++matches;
                    unique = record->id;
                }
                if (matches != 1U) {
                    unique.reset();
                }
                return unique;
            },
            [&] {
                std::optional<DeclarationId> unique;
                for (const auto& record : design.vhdl_hir.declarations()) {
                    if (!vhdl_type_declaration_form(record.form)
                        || !support::equal_ignoring_ascii_case(
                            record.name, simple_type_name)) {
                        continue;
                    }
                    if (unique) {
                        unique.reset();
                        break;
                    }
                    unique = record.id;
                }
                return unique;
            });
        declaration = candidate;
    }
    if (declaration) {
        const auto selected = design.find_declaration(*declaration);
        if (!selected || selected->vhdl == nullptr
            || !vhdl_type_declaration_form(
                selected->vhdl->form)) {
            return std::nullopt;
        }
        if (selected->vhdl->declared_type) {
            subtype.emplace();
            subtype->type_mark.target = *selected->vhdl->declared_type;
            subtype->type_mark.spelling = std::string { type_name };
            subtype->type_mark.source = expression.source;
            if (reference.analyzed
                || reference.entity != vhdl::NameEntity::none) {
                // The mark as analysis resolved it (12.3, 12.4).
                subtype->written_type_mark = reference;
            }
            std::set<TypeId> active_types;
            structural_identity = vhdl_type_definition_identity(
                design, *selected->vhdl->declared_type,
                parent, active_types);
        } else if (selected->vhdl->subtype) {
            subtype = *selected->vhdl->subtype;
            structural_identity = vhdl_type_identity(
                design, *selected->vhdl->subtype, parent);
        }
    } else {
        if (vhdl_builtin_type_class(
                vhdl::ValueDomain::unknown, reference.standard)
            == InferredVhdlTypeClass::unknown) {
            return std::nullopt;
        }
        subtype.emplace();
        subtype->type_mark.spelling = std::string { type_name };
        subtype->type_mark.source = expression.source;
        if (reference.analyzed
            || reference.entity != vhdl::NameEntity::none) {
            subtype->written_type_mark = reference;
        }
    }
    if (subtype && standard_mark) {
        subtype->provided_type
            = provided_type_of(reference.standard).value_or(vhdl::ProvidedType::none);
    }
    if (subtype && resolver
        && subtype->provided_type == vhdl::ProvidedType::none) {
        if (!subtype->type_mark.target.valid()
            && resolver->vhdl_scope_analyzed(expression.scope)) {
            note_vhdl_unstored_reference(
                "specialization::infer_vhdl_type_actual(provided_type)",
                type_name, expression.scope);
        }
        subtype->provided_type = subtype->type_mark.target.valid()
            ? resolver->vhdl_provided_type_of(subtype->type_mark.target)
            : vhdl::ProvidedType::none;
    }

    std::string identity;
    if (structural_identity) {
        identity = std::move(*structural_identity);
    } else {
        identity = "vhdl-type-v1;";
        append_identity_component(identity,
            reference.canonical.empty()
                ? type_name
                : std::string_view { reference.canonical });
    }
    return InferredVhdlTypeActual {
        std::move(identity), declaration,
        declaration
            ? vhdl_declaration_type_class(design, *declaration)
            : vhdl_builtin_type_class(
                  vhdl::ValueDomain::unknown, reference.standard),
        std::nullopt,
        std::move(subtype) };
}

std::optional<InferredVhdlTypeActual> infer_vhdl_type_actual(
    const CompiledDesign& design, const ExpressionId expression_id,
    const SpecializedHirUnit* const parent)
{
    const auto expression = design.find_expression(expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& record = *expression->vhdl;
    if (record.kind == vhdl::ExpressionKind::name) {
        auto inferred = vhdl_type_mark_actual(design, record, parent);
        if (inferred && !inferred->expression) {
            inferred->expression = expression_id;
        }
        return inferred;
    }

    // `obj'subtype` names the subtype of an object (IEEE 1076-2019
    // 16.2.2); a call's generic map may use it as the actual of a generic
    // type (9.3.4).
    if (record.kind == vhdl::ExpressionKind::call
        && record.predefined_attribute == vhdl::PredefinedAttribute::subtype
        && record.operands.size() == 1U) {
        const auto prefix = design.find_expression(record.operands.front());
        const auto refuse = [&](const std::string_view reason) {
            if (support::trace_enabled(support::TraceChannel::specialization)) {
                support::trace(support::TraceChannel::specialization,
                    trace_location(design.semantics, record.source),
                    "'SUBTYPE actual of a generic type refused: "
                        + std::string { reason });
            }
            return std::nullopt;
        };
        if (!prefix || prefix->vhdl == nullptr
            || !prefix->vhdl->referenced_name) {
            return refuse("its prefix has no name");
        }
        const auto& reference = *prefix->vhdl->referenced_name;
        const auto selected = reference.selected;
        const auto object = selected ? design.find_declaration(*selected)
                                     : std::nullopt;
        if (!object || object->vhdl == nullptr) {
            return refuse("its prefix '" + prefix->vhdl->text
                + "' selects no object");
        }
        if (!object->vhdl->subtype
            || object->vhdl->subtype->has_unspecified_parts()) {
            return refuse("the object '" + object->vhdl->name
                + "' has no complete subtype");
        }
        InferredVhdlTypeActual result;
        result.subtype = *object->vhdl->subtype;
        // The instance's formals take their index ranges from each call's
        // actuals (the template's `x'subtype` re-derives them from the
        // formal), so the generic type stands for the object's type mark
        // and its scalar constraint.
        if (std::erase_if(result.subtype->constraints,
                [](const vhdl::RangeConstraint& constraint) {
                    return constraint.kind == vhdl::RangeKind::array_index;
                })
            != 0U) {
            result.subtype->unconstrained = true;
            result.subtype->executable_width.reset();
        }
        result.identity = "vhdl-object-subtype-v1;";
        append_identity_component(result.identity,
            vhdl_type_identity(design, *result.subtype, parent));
        result.type_class = vhdl_subtype_class(design, *result.subtype);
        result.expression = expression_id;
        return result;
    }

    const auto append_constraint = [&](std::string& identity,
                                       const vhdl::Expression& constraint)
        -> bool {
        if (constraint.kind != vhdl::ExpressionKind::binary
            || constraint.operands.size() != 2U
            || constraint.range_direction
                == vhdl::WrittenRangeDirection::none) {
            return false;
        }
        append_identity_component(identity,
            constraint.range_direction
                    == vhdl::WrittenRangeDirection::downto
                ? "downto"
                : "to");
        append_identity_component(identity,
            expression_identity(
                design, constraint.operands[0], parent));
        append_identity_component(identity,
            expression_identity(
                design, constraint.operands[1], parent));
        return true;
    };

    if (record.kind == vhdl::ExpressionKind::slice
        && record.operands.size() == 3U
        && record.range_direction != vhdl::WrittenRangeDirection::none) {
        const auto type_mark = design.find_expression(
            record.operands.front());
        if (!type_mark || type_mark->vhdl == nullptr
            || type_mark->vhdl->kind
                != vhdl::ExpressionKind::name) {
            return std::nullopt;
        }
        auto inferred = vhdl_type_mark_actual(
            design, *type_mark->vhdl, parent);
        if (!inferred) {
            return std::nullopt;
        }
        std::string identity { "vhdl-type-constraint-v1;" };
        append_identity_component(identity, inferred->identity);
        append_identity_component(identity,
            record.range_direction == vhdl::WrittenRangeDirection::downto
                ? "downto"
                : "to");
        append_identity_component(identity,
            expression_identity(design, record.operands[1], parent));
        append_identity_component(identity,
            expression_identity(design, record.operands[2], parent));
        if (parent != nullptr) {
            const auto left = parent->evaluate_integral_expression(
                record.operands[1]);
            const auto right = parent->evaluate_integral_expression(
                record.operands[2]);
            if (left && right) {
                identity += ";enum-range=" + std::to_string(*left)
                    + ":" + std::to_string(*right) + ":"
                    + (record.range_direction
                                == vhdl::WrittenRangeDirection::downto
                            ? "1"
                            : "0");
            }
        }
        if (inferred->subtype) {
            vhdl::RangeConstraint constraint;
            constraint.kind = vhdl::RangeKind::discrete;
            constraint.left_expression = record.operands[1];
            constraint.right_expression = record.operands[2];
            constraint.descending = record.range_direction
                == vhdl::WrittenRangeDirection::downto;
            constraint.source = record.source;
            inferred->subtype->constraints = { std::move(constraint) };
            inferred->subtype->unconstrained = false;
            inferred->subtype->executable_width.reset();
        }
        inferred->identity = std::move(identity);
        if (inferred->type_class == InferredVhdlTypeClass::unknown) {
            inferred->type_class = InferredVhdlTypeClass::array;
        }
        inferred->expression = expression_id;
        return inferred;
    }

    if (record.kind != vhdl::ExpressionKind::call
        || record.operands.empty()) {
        return std::nullopt;
    }
    auto inferred = vhdl_type_mark_actual(design, record, parent);
    if (!inferred) {
        return std::nullopt;
    }
    std::string identity { "vhdl-type-constraint-v1;" };
    append_identity_component(identity, inferred->identity);
    for (const auto operand : record.operands) {
        const auto constraint = design.find_expression(operand);
        if (!constraint || constraint->vhdl == nullptr
            || !append_constraint(identity, *constraint->vhdl)) {
            return std::nullopt;
        }
        if (inferred->subtype
            && constraint->vhdl->operands.size() == 2U) {
            vhdl::RangeConstraint range;
            range.kind = vhdl::RangeKind::discrete;
            range.left_expression = constraint->vhdl->operands[0];
            range.right_expression = constraint->vhdl->operands[1];
            range.descending = constraint->vhdl->range_direction
                == vhdl::WrittenRangeDirection::downto;
            range.source = constraint->vhdl->source;
            inferred->subtype->constraints.push_back(std::move(range));
            inferred->subtype->unconstrained = false;
            inferred->subtype->executable_width.reset();
        }
    }
    if (parent != nullptr && record.operands.size() == 1U) {
        const auto constraint = design.find_expression(
            record.operands.front());
        if (constraint && constraint->vhdl != nullptr
            && constraint->vhdl->kind
                == vhdl::ExpressionKind::binary
            && constraint->vhdl->operands.size() == 2U) {
            const auto left = parent->evaluate_integral_expression(
                constraint->vhdl->operands[0]);
            const auto right = parent->evaluate_integral_expression(
                constraint->vhdl->operands[1]);
            if (left && right) {
                identity += ";enum-range="
                    + std::to_string(*left) + ":"
                    + std::to_string(*right) + ":"
                    + (constraint->vhdl->range_direction
                                == vhdl::WrittenRangeDirection::downto
                            ? "1"
                            : "0");
            }
        }
    }
    inferred->identity = std::move(identity);
    if (inferred->type_class == InferredVhdlTypeClass::unknown) {
        inferred->type_class = InferredVhdlTypeClass::array;
    }
    inferred->expression = expression_id;
    return inferred;
}

void append_systemverilog_formals(const CompiledDesign& design,
    const sv::Unit& unit,
    const SpecializedHirAssociationSurface surface,
    std::vector<AssociationFormal>& formals)
{
    if (surface == SpecializedHirAssociationSurface::ports
        && unit.port_slots) {
        for (const auto& slot : *unit.port_slots) {
            if (!slot) {
                formals.push_back({ DeclarationId { }, { }, false, true });
                continue;
            }
            const auto declaration = std::ranges::find_if(
                unit.declarations, [&](const DeclarationId id) {
                    const auto candidate = design.find_declaration(id);
                    return candidate && candidate->systemverilog != nullptr
                        && declaration_belongs_to(design, id, unit.id)
                        && candidate->systemverilog->form
                            == sv::DeclarationForm::port
                        && candidate->systemverilog->name == *slot;
                });
            if (declaration == unit.declarations.end()) {
                // A malformed unit is rejected by HIR validation. Preserve
                // the bad identity so unchecked units fail closed during
                // association resolution instead of treating it as an empty
                // external slot.
                formals.push_back({
                    DeclarationId { }, *slot, false, false, true });
                continue;
            }
            formals.push_back({ *declaration, *slot, false, false });
        }
        return;
    }
    for (const auto id : unit.declarations) {
        const auto declaration = design.find_declaration(id);
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration_belongs_to(design, id, unit.id)) {
            continue;
        }
        const auto form = declaration->systemverilog->form;
        const bool parameter = form == sv::DeclarationForm::parameter
            || (form == sv::DeclarationForm::type_parameter
                && !declaration->systemverilog->local_type_parameter)
            || (form == sv::DeclarationForm::variable
                && declaration->systemverilog->array_parameter);
        const bool port = form == sv::DeclarationForm::port;
        if ((surface == SpecializedHirAssociationSurface::parameters
                && parameter)
            || (surface == SpecializedHirAssociationSurface::ports
                && port)) {
            formals.push_back({ id, declaration->systemverilog->name,
                form == sv::DeclarationForm::type_parameter });
        }
    }
}

void append_vhdl_formals(const CompiledDesign& design,
    const vhdl::Unit& unit,
    const SpecializedHirAssociationSurface surface,
    std::vector<AssociationFormal>& formals)
{
    for (const auto id : unit.declarations) {
        const auto declaration = design.find_declaration(id);
        // A declaration of a generic-mapped package copy (4.9) or of an
        // interface package's formal copy (6.5.5, its open formals) is no
        // formal of this unit.
        if (!declaration || declaration->vhdl == nullptr
            || declaration->vhdl->instance_origin
            || !declaration_belongs_to(design, id, unit.id)) {
            continue;
        }
        const auto form = declaration->vhdl->form;
        const bool parameter = vhdl::is_generic_formal(form);
        const bool port = form == vhdl::DeclarationForm::port;
        if ((surface == SpecializedHirAssociationSurface::parameters
                && parameter)
            || (surface == SpecializedHirAssociationSurface::ports
                && port)) {
            formals.push_back({ id, declaration->vhdl->name,
                form == vhdl::DeclarationForm::generic_type });
        }
    }
}

std::vector<AssociationFormal> association_formals(
    const CompiledDesign& design, const CompiledUnitView target,
    const SpecializedHirAssociationSurface surface)
{
    std::vector<AssociationFormal> result;
    if (target.systemverilog != nullptr) {
        append_systemverilog_formals(
            design, *target.systemverilog, surface, result);
        return result;
    }
    if (target.vhdl == nullptr) {
        return result;
    }
    if (const auto* entity = primary_entity(design, *target.vhdl)) {
        append_vhdl_formals(design, *entity, surface, result);
    }
    append_vhdl_formals(design, *target.vhdl, surface, result);
    return result;
}

bool association_formal_has_default(
    const CompiledDesign& design, const AssociationFormal& formal)
{
    const auto declaration = design.find_declaration(formal.declaration);
    if (!declaration) {
        return false;
    }
    if (declaration->systemverilog != nullptr) {
        return declaration->systemverilog->initializer.has_value()
            || declaration->systemverilog->default_type.has_value();
    }
    if (declaration->vhdl == nullptr) {
        return false;
    }
    const auto& record = *declaration->vhdl;
    if (record.initializer || record.default_type) {
        return true;
    }
    if (record.callable
        && (record.callable->default_callable
            || record.callable->default_box)) {
        return true;
    }
    return record.package && record.package->generic_map_box;
}

SpecializedHirAssociationKind association_kind(
    const sv::ActualKind kind)
{
    switch (kind) {
    case sv::ActualKind::expression:
        return SpecializedHirAssociationKind::expression;
    case sv::ActualKind::type:
        return SpecializedHirAssociationKind::type;
    case sv::ActualKind::default_value:
        return SpecializedHirAssociationKind::default_value;
    case sv::ActualKind::open:
        return SpecializedHirAssociationKind::open;
    }
    return SpecializedHirAssociationKind::expression;
}

SpecializedHirAssociationKind association_kind(
    const vhdl::AssociationKind kind)
{
    switch (kind) {
    case vhdl::AssociationKind::expression:
        return SpecializedHirAssociationKind::expression;
    case vhdl::AssociationKind::type:
        return SpecializedHirAssociationKind::type;
    case vhdl::AssociationKind::open:
        return SpecializedHirAssociationKind::open;
    case vhdl::AssociationKind::default_box:
        return SpecializedHirAssociationKind::default_value;
    case vhdl::AssociationKind::implied:
        return SpecializedHirAssociationKind::expression;
    }
    return SpecializedHirAssociationKind::expression;
}

std::vector<AssociationActual> association_actuals(
    const CompiledInstanceView instance,
    const SpecializedHirAssociationSurface surface)
{
    std::vector<AssociationActual> result;
    if (instance.systemverilog != nullptr) {
        const auto& actuals
            = surface == SpecializedHirAssociationSurface::parameters
            ? instance.systemverilog->parameters
            : instance.systemverilog->ports;
        result.reserve(actuals.size());
        for (const auto& actual : actuals) {
            result.push_back({
                actual.formal
                    ? std::optional<std::string_view> { *actual.formal }
                    : std::nullopt,
                association_kind(actual.kind), actual.expression,
                actual.type ? &*actual.type : nullptr, nullptr,
                actual.source, false, std::nullopt });
        }
    } else if (instance.vhdl != nullptr) {
        const auto& actuals
            = surface == SpecializedHirAssociationSurface::parameters
            ? instance.vhdl->generic_map
            : instance.vhdl->port_map;
        result.reserve(actuals.size());
        for (const auto& actual : actuals) {
            result.push_back({
                actual.formal
                    ? std::optional<std::string_view> {
                          actual.formal->spelling }
                    : std::nullopt,
                association_kind(actual.kind), actual.expression,
                nullptr, actual.type ? &*actual.type : nullptr,
                actual.source,
                actual.kind == vhdl::AssociationKind::implied,
                actual.formal ? actual.formal->selected : std::nullopt });
        }
    }
    return result;
}

bool association_name_equal(const std::string_view formal,
    const std::string_view actual, const bool vhdl_names)
{
    return vhdl_names ? support::equal_ignoring_ascii_case(formal, actual)
                      : formal == actual;
}

std::optional<sv::TypeReference> specialized_systemverilog_type_actual(
    const sv::TypeReference& input,
    const SpecializedHirUnit* const parent)
{
    if (parent == nullptr) {
        return input;
    }
    auto result = input;
    // `U [1:0]` with U the parent's type parameter composes with the
    // parent's actual for U (IEEE 1800-2023 7.4.1).
    if (input.packed_over_named_type && !input.packed_dimensions.empty()) {
        auto composed = CompiledDesignResolver { *parent }
            .effective_systemverilog_type(input, parent->scope());
        if (!composed || composed->packed_over_named_type) {
            return input;
        }
        result = std::move(*composed);
    }
    std::set<DeclarationId> visited;
    for (;;) {
        const auto separator = result.target.spelling.rfind("::");
        const auto name = separator == std::string::npos
            ? std::string_view { result.target.spelling }
            : std::string_view { result.target.spelling }.substr(
                  separator + 2U);
        const SpecializedHirActualIdentity* selected = nullptr;
        for (const auto& actual :
            parent->specialization().actual_identities) {
            const auto declaration = parent->find_declaration(
                actual.declaration);
            if (!declaration || declaration->systemverilog == nullptr
                || declaration->systemverilog->form
                    != sv::DeclarationForm::type_parameter) {
                continue;
            }
            const auto& formal = *declaration->systemverilog;
            const bool identity_match = result.target.target.valid()
                && formal.declared_type
                && *formal.declared_type == result.target.target;
            // Another unit's type parameter in the context is found only
            // by identity, never by a coincident name.
            const bool name_match = !actual.type_context && !name.empty()
                && formal.name == name;
            if (identity_match || name_match) {
                selected = &actual;
                break;
            }
        }
        if (selected == nullptr || !selected->systemverilog_type
            || !visited.insert(selected->declaration).second) {
            const auto specialize_range = [&](sv::PackedRange& range) {
                if (range.left_expression) {
                    const auto value = parent->evaluate_integral_expression(
                        *range.left_expression);
                    if (value) {
                        range.left = *value;
                        range.left_expression.reset();
                    }
                }
                if (range.right_expression) {
                    const auto value = parent->evaluate_integral_expression(
                        *range.right_expression);
                    if (value) {
                        range.right = *value;
                        range.right_expression.reset();
                    }
                }
            };
            if (result.packed_range) {
                specialize_range(*result.packed_range);
            }
            for (auto& dimension : result.packed_dimensions) {
                specialize_range(dimension);
            }
            if (!result.container_form
                && result.unpacked_dimensions.empty()
                && !result.virtual_interface
                && result.interface_type.empty()) {
                auto width_type = result;
                width_type.executable_width.reset();
                if (const auto width
                    = parent->evaluate_systemverilog_type_width(width_type)) {
                    result.executable_width = *width;
                }
            }
            return result;
        }
        result = *selected->systemverilog_type;
    }
}

bool systemverilog_wildcard_object_form(
    const sv::DeclarationForm form)
{
    return form == sv::DeclarationForm::port
        || form == sv::DeclarationForm::net
        || form == sv::DeclarationForm::variable;
}

std::optional<DeclarationId> systemverilog_wildcard_actual(
    const CompiledDesign& design,
    const SpecializedHirUnit& parent,
    ScopeId scope,
    const std::string_view name)
{
    const CompiledDeclarationPredicate object
        = [](const CompiledDeclarationView& candidate) {
              return candidate.systemverilog != nullptr
                  && systemverilog_wildcard_object_form(
                      candidate.systemverilog->form);
          };
    return CompiledDesignResolver { design, parent.unit(), &parent }
        .resolve_systemverilog(
            name, scope, object, false, parent.scope())
        .unique();
}

} // namespace

namespace {

std::optional<SpecializedHirOverlay>
make_specialized_hir_overlay_from_validated_design(
    const CompiledDesign& design, const UnitId selected_unit,
    const std::span<const SpecializedHirActualIdentity> actuals)
{
    const auto selected = design.find_unit(selected_unit);
    if (!selected || selected->identity == nullptr) {
        return std::nullopt;
    }
    std::set<DeclarationId> allowed;
    std::set<UnitId> dependency_units { selected_unit };
    const vhdl::Unit* entity = nullptr;
    if (selected->systemverilog != nullptr) {
        add_systemverilog_actuals(
            design, *selected->systemverilog, allowed);
        // A defparam can redefine a parameter of a named block, task or
        // function of the unit (IEEE 1800-2017 23.10.1).
        for (const auto& actual : actuals) {
            const auto declaration = design.find_declaration(
                actual.declaration);
            if (!allowed.contains(actual.declaration) && declaration
                && declaration->systemverilog != nullptr
                && declaration->systemverilog->form
                    == sv::DeclarationForm::parameter
                && declaration->systemverilog->scope
                    != selected->systemverilog->scope
                && declaration_belongs_to(
                    design, actual.declaration, selected_unit)) {
                allowed.insert(actual.declaration);
            }
        }
    } else if (selected->vhdl != nullptr
        && (selected->vhdl->kind == vhdl::UnitKind::entity
            || selected->vhdl->kind == vhdl::UnitKind::architecture)) {
        entity = primary_entity(design, *selected->vhdl);
        if (selected->vhdl->kind == vhdl::UnitKind::architecture
            && entity == nullptr) {
            return std::nullopt;
        }
        if (entity != nullptr) {
            add_vhdl_actuals(design, *entity, allowed);
            dependency_units.insert(entity->id);
        }
        add_vhdl_actuals(design, *selected->vhdl, allowed);
    } else if (selected->vhdl != nullptr
        && selected->vhdl->kind == vhdl::UnitKind::package
        && actuals.empty()) {
        // A package declaration or body as analyzed (4.7, 4.8): no actuals,
        // so nothing is replaced; its own rules are checked on it (gate BD2
        // K5).
    } else {
        return std::nullopt;
    }
    const auto dependencies = validate_actuals(design, allowed, actuals);
    if (!dependencies) {
        return std::nullopt;
    }
    SpecializedHirOverlay result;
    result.unit = selected_unit;
    result.scope = selected->identity->scope;
    result.language = selected->language;
    result.actual_identities.assign(actuals.begin(), actuals.end());
    std::ranges::sort(result.actual_identities, {},
        &SpecializedHirActualIdentity::declaration);
    if (selected->systemverilog != nullptr) {
        collect_expressions(design, dependency_units,
            *dependencies, result.residual_expressions);
        collect_generates(*selected->systemverilog,
            *dependencies, result.dependent_generates);
    } else {
        collect_vhdl_expressions(design, dependency_units,
            *dependencies, result.residual_expressions);
        if (entity != nullptr) {
            collect_generates(
                *entity, *dependencies, result.dependent_generates);
        }
        collect_generates(*selected->vhdl,
            *dependencies, result.dependent_generates);
    }
    canonicalize(result.residual_expressions);
    canonicalize(result.dependent_generates);
    return result;
}

} // namespace

std::optional<SpecializedHirOverlay> make_specialized_hir_overlay(
    const CompiledDesign& design, const UnitId selected_unit,
    const std::span<const SpecializedHirActualIdentity> actuals)
{
    if (!design.valid()) {
        return std::nullopt;
    }
    return make_specialized_hir_overlay_from_validated_design(
        design, selected_unit, actuals);
}

std::optional<SpecializedHirOverlay> make_specialized_hir_overlay(
    const CompiledDesign& design, const UnitId selected_unit,
    const std::span<const SpecializedHirNamedIdentity> canonical_actuals,
    const std::span<const SpecializedHirNamedIdentity> fallback_actuals)
{
    const auto selected = design.find_unit(selected_unit);
    if (!selected || selected->identity == nullptr) {
        return std::nullopt;
    }
    std::vector<SpecializedHirActualIdentity> actuals;
    std::set<DeclarationId> resolved;
    const auto append = [&](const auto& named_actuals) {
        for (const auto& actual : named_actuals) {
            const auto declaration = find_named_actual(
                design, *selected, actual.name);
            if (!declaration
                || !resolved.insert(*declaration).second) {
                continue;
            }
            actuals.push_back({
                *declaration, actual.identity, std::nullopt });
        }
    };
    append(canonical_actuals);
    append(fallback_actuals);
    return make_specialized_hir_overlay(
        design, selected_unit, actuals);
}

SpecializedHirAssociationResult resolve_specialized_hir_associations_impl(
    const CompiledDesign& design, const UnitId target_unit,
    const CompiledInstanceView instance,
    const SpecializedHirAssociationSurface surface,
    const SpecializedHirUnit* const parent,
    const std::vector<AssociationFormal>* const formal_override)
{
    SpecializedHirAssociationResult result;
    const auto target = design.find_unit(target_unit);
    if (!target || target->identity == nullptr || !instance) {
        result.error
            = "compiled association has no valid instance or target unit";
        return result;
    }
    if (parent != nullptr && &parent->design() != &design) {
        result.error
            = "compiled association parent belongs to another design";
        return result;
    }
    const auto formals = formal_override != nullptr
        ? *formal_override
        : association_formals(design, *target, surface);
    if (std::ranges::any_of(formals, [](const AssociationFormal& formal) {
            return formal.malformed_port_slot;
        })) {
        result.error
            = "SystemVerilog port-slot metadata refers to a missing port declaration";
        return result;
    }
    const auto actuals = association_actuals(instance, surface);
    const bool vhdl_names = target->language == Language::vhdl
        || instance.vhdl != nullptr;
    std::vector<bool> bound(formals.size());
    std::size_t positional { };
    bool saw_named { };
    bool saw_systemverilog_wildcard { };
    std::optional<SourceSpanId> systemverilog_wildcard_source;
    const auto reject = [&](const AssociationActual& actual,
                            const SpecializedHirAssociationDiagnostic diagnostic,
                            std::string message,
                            const std::optional<DeclarationId> formal
                                = std::nullopt,
                            std::optional<bool> callable_function
                                = std::nullopt) {
        if (result.error.empty()) {
            result.error = message;
            result.error_source = actual.source;
            result.error_formal = formal;
        }
        if (!callable_function && formal) {
            const auto declaration = design.find_declaration(*formal);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->callable) {
                callable_function
                    = declaration->vhdl->callable->function;
            }
        }
        result.issues.push_back({ diagnostic, std::move(message),
            actual.source, formal, callable_function });
    };
    for (const auto& actual : actuals) {
        const bool systemverilog_wildcard
            = surface == SpecializedHirAssociationSurface::ports
            && instance.systemverilog != nullptr && actual.formal
            && *actual.formal == "*";
        if (systemverilog_wildcard) {
            saw_named = true;
            if (saw_systemverilog_wildcard) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::duplicate_actual,
                    "duplicate SystemVerilog wildcard port association");
                continue;
            }
            saw_systemverilog_wildcard = true;
            systemverilog_wildcard_source = actual.source;
            continue;
        }
        std::size_t formal_index = formals.size();
        // Owner decision 11-24: analysis applies only the project bindings
        // `TOP.L`, so an instance a deeper path retargets was analyzed as
        // written. The actual analysis decided for a formal generic
        // subprogram left to its default (6.5.6.2) is then the one of the
        // written entity's formal: the declaring entity of the stored formal
        // (by its scope) is not the entity elaborated. A component's local
        // generic is no entity's: its default binding associates the
        // entity's formals with the locals (7.3.3).
        const auto stale_entity = instance.vhdl != nullptr
                && !instance.vhdl->component && actual.implied
                && actual.stored_formal
            ? declaring_vhdl_entity(design, *actual.stored_formal)
            : std::nullopt;
        if (actual.formal) {
            saw_named = true;
            std::optional<std::size_t> found_index;
            bool ambiguous { };
            for (std::size_t index { }; index < formals.size(); ++index) {
                if (formals[index].empty_port_slot
                    || !association_name_equal(
                        formals[index].name, *actual.formal, vhdl_names)) {
                    continue;
                }
                if (found_index) {
                    ambiguous = true;
                    break;
                }
                found_index = index;
            }
            if (!found_index) {
                if (stale_entity) {
                    // The entity elaborated has no such formal: the written
                    // map leaves nothing of it to a default.
                    continue;
                }
                reject(actual,
                    SpecializedHirAssociationDiagnostic::invalid_actual,
                    "unknown compiled association formal '"
                        + std::string { *actual.formal } + "'");
                continue;
            }
            if (ambiguous) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::ambiguous_name,
                    "compiled association formal '"
                        + std::string { *actual.formal }
                        + "' ambiguously matches multiple target formals");
                continue;
            }
            formal_index = *found_index;
        } else {
            if (saw_named) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::association_order,
                    "positional compiled association follows a named actual");
                continue;
            }
            while (positional < bound.size() && bound[positional]) {
                ++positional;
            }
            if (positional == bound.size()) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::invalid_actual,
                    "too many positional compiled associations");
                continue;
            }
            formal_index = positional++;
        }
        if (stale_entity
            && declaring_vhdl_entity(design, formals[formal_index].declaration)
                != stale_entity) {
            // The formal of the entity elaborated is left to its own default.
            // A box default is decided at the instantiation, by analysis,
            // which did not see this target: an error. Any other default is
            // the formal's own (the unassociated formals below).
            const auto declaration = design.find_declaration(
                formals[formal_index].declaration);
            if (!bound[formal_index] && declaration
                && declaration->vhdl != nullptr
                && declaration->vhdl->callable
                && declaration->vhdl->callable->default_box) {
                bound[formal_index] = true;
                const auto entity_id = declaring_vhdl_entity(
                    design, formals[formal_index].declaration);
                const auto entity = entity_id
                    ? design.find_unit(*entity_id)
                    : std::optional<CompiledUnitView> { };
                reject(actual,
                    SpecializedHirAssociationDiagnostic::
                        callable_box_default_retargeted,
                    "the box default of formal generic subprogram '"
                        + std::string { formals[formal_index].name }
                        + "' cannot be decided for instance '"
                        + instance.vhdl->name + "' retargeted to entity '"
                        + (entity && entity->vhdl != nullptr
                                ? entity->vhdl->name
                                : std::string { })
                        + "': analysis decides box defaults only for project "
                          "bindings TOP.L (IEEE 1076-2019 6.5.6.2)",
                    formals[formal_index].declaration,
                    declaration->vhdl->callable->function);
            }
            continue;
        }
        if (bound[formal_index]) {
            reject(actual,
                SpecializedHirAssociationDiagnostic::duplicate_actual,
                "duplicate compiled association for formal '"
                    + std::string { formals[formal_index].name } + "'");
            continue;
        }
        bound[formal_index] = true;
        const auto& formal = formals[formal_index];
        if (formal.empty_port_slot) {
            // Empty external port positions consume ordered actuals, but do
            // not name an internal formal and therefore produce no binding.
            // The ordinary parser/elaborator has already validated the
            // actual expression itself.
            continue;
        }
        if (surface == SpecializedHirAssociationSurface::parameters
            && (actual.kind == SpecializedHirAssociationKind::open
                || actual.kind
                    == SpecializedHirAssociationKind::default_value)
            && !association_formal_has_default(design, formal)) {
            reject(actual,
                SpecializedHirAssociationDiagnostic::invalid_actual,
                "open/default compiled association for formal '"
                    + std::string { formal.name }
                    + "' has no default",
                formal.declaration);
            continue;
        }
        if (actual.kind == SpecializedHirAssociationKind::type
            && (surface != SpecializedHirAssociationSurface::parameters
                || !formal.type_parameter)) {
            reject(actual,
                SpecializedHirAssociationDiagnostic::
                    type_actual_for_value_parameter,
                "type actual is not legal for compiled formal '"
                    + std::string { formal.name } + "'",
                formal.declaration);
            continue;
        }
        auto effective_kind = actual.kind;
        std::optional<std::string> inferred_type_identity;
        std::optional<DeclarationId> inferred_type_declaration;
        std::optional<ExpressionId> inferred_type_expression;
        std::optional<sv::TypeReference> inferred_systemverilog_type;
        std::optional<vhdl::SubtypeIndication> inferred_vhdl_type;
        auto inferred_vhdl_type_class
            = InferredVhdlTypeClass::unknown;
        bool inferred_vhdl_type_actual { };
        if (actual.kind == SpecializedHirAssociationKind::expression
            && formal.type_parameter) {
            const auto expression = actual.expression
                ? design.find_expression(*actual.expression)
                : std::nullopt;
            const auto* systemverilog_expression
                = expression && expression->systemverilog != nullptr
                ? expression->systemverilog
                : nullptr;
            const auto* vhdl_expression
                = expression && expression->vhdl != nullptr
                ? expression->vhdl
                : nullptr;
            const auto vhdl_type_actual
                = vhdl_expression != nullptr && actual.expression
                ? infer_vhdl_type_actual(
                    design, *actual.expression, parent)
                : std::nullopt;
            const bool systemverilog_type_name
                = systemverilog_expression != nullptr
                && systemverilog_expression->kind
                    == sv::ExpressionKind::name;
            if (!systemverilog_type_name && !vhdl_type_actual) {
                bool visible_vhdl_non_type_name { };
                if (vhdl_expression != nullptr
                    && vhdl_expression->kind
                        == vhdl::ExpressionKind::name
                    && vhdl_expression->referenced_name) {
                    const auto& name = *vhdl_expression->referenced_name;
                    const auto non_type = [&](const DeclarationId id) {
                        const auto declaration = design.find_declaration(id);
                        if (!declaration
                            || declaration->vhdl == nullptr) {
                            return false;
                        }
                        const auto form = declaration->vhdl->form;
                        return form != vhdl::DeclarationForm::type
                            && form != vhdl::DeclarationForm::subtype
                            && form
                                != vhdl::DeclarationForm::generic_type;
                    };
                    visible_vhdl_non_type_name
                        = (name.selected && non_type(*name.selected))
                        || std::ranges::any_of(name.overloads, non_type);
                }
                const auto diagnostic
                    = vhdl_expression != nullptr
                        && vhdl_expression->kind
                            == vhdl::ExpressionKind::name
                        && !visible_vhdl_non_type_name
                    ? SpecializedHirAssociationDiagnostic::invalid_actual
                    : SpecializedHirAssociationDiagnostic::
                          value_actual_for_type_parameter;
                reject(actual,
                    diagnostic,
                    "value actual is not legal for compiled type formal '"
                        + std::string { formal.name } + "'",
                    formal.declaration);
                continue;
            }
            effective_kind = SpecializedHirAssociationKind::type;
            if (vhdl_type_actual) {
                inferred_vhdl_type_actual = true;
                inferred_type_identity
                    = std::move(vhdl_type_actual->identity);
                inferred_type_declaration
                    = vhdl_type_actual->declaration;
                inferred_type_expression
                    = vhdl_type_actual->expression;
                inferred_vhdl_type = vhdl_type_actual->subtype;
                inferred_vhdl_type_class
                    = vhdl_type_actual->type_class;
            } else {
                const auto* actual_name
                    = systemverilog_expression->referenced_name
                    ? &*systemverilog_expression->referenced_name
                    : nullptr;
                const bool same_design_parent = parent != nullptr
                    && &parent->design() == &design;
                // `X::name` with X a type parameter of the parent (a
                // dependent name, analysis marks it class-scoped) names the
                // typedef of the class X's actual binds: resolved in the
                // parent's specialization, where X is bound, to the type it
                // denotes there (IEEE 1800-2023 8.25.1, 6.20.3).
                auto dependent = actual_name != nullptr && same_design_parent
                    ? CompiledDesignResolver { *parent }
                          .systemverilog_dependent_type(*actual_name,
                              systemverilog_expression->scope)
                    : std::nullopt;
                if (actual_name != nullptr && !actual_name->selected
                    && !actual_name->selected_class.empty()) {
                    // A class name (`m #(C)`) is the class analysis
                    // recorded for it (8.25: no declaration record).
                    inferred_systemverilog_type
                        = CompiledDesignResolver { design, target_unit }
                              .systemverilog_class_handle_type(
                                  actual_name->selected_class,
                                  actual_name->source);
                } else if (dependent) {
                    inferred_systemverilog_type = std::move(*dependent);
                } else {
                    // The type a name actual denotes is the declaration
                    // analysis recorded for it, which the library objects
                    // keep (gate BD2 K3); it is never looked up again by
                    // the actual's text.
                    inferred_type_declaration = expression_declaration(
                        design, *actual.expression, parent);
                }
                if (inferred_type_declaration) {
                    const auto declaration = design.find_declaration(
                        *inferred_type_declaration);
                    if (declaration
                        && declaration->systemverilog != nullptr) {
                        const auto& record = *declaration->systemverilog;
                        bool retained_type_actual { };
                        if (record.form
                                == sv::DeclarationForm::type_parameter
                            && parent != nullptr
                            && &parent->design() == &design) {
                            // Forward the selected parent type actual through
                            // `.T(T)`; the formal's default is only applicable
                            // when this parent has no retained association.
                            const auto& parent_actuals
                                = parent->specialization()
                                      .actual_identities;
                            const auto parent_actual = std::ranges::find(
                                parent_actuals,
                                *inferred_type_declaration,
                                &SpecializedHirActualIdentity::declaration);
                            retained_type_actual
                                = parent_actual != parent_actuals.end();
                            if (retained_type_actual) {
                                inferred_systemverilog_type
                                    = parent_actual->systemverilog_type;
                            }
                        }
                        if (!retained_type_actual) {
                            inferred_systemverilog_type
                                = record.form
                                        == sv::DeclarationForm::type_parameter
                                    && record.default_type
                                ? record.default_type
                                : record.type;
                        }
                    }
                }
                if (inferred_systemverilog_type) {
                    inferred_type_identity = systemverilog_type_identity(
                        design, *inferred_systemverilog_type, parent);
                } else {
                    inferred_type_identity = "type-name-v1;";
                    append_identity_component(*inferred_type_identity,
                        systemverilog_expression->text);
                }
            }
        }
        if (effective_kind == SpecializedHirAssociationKind::type) {
            const auto formal_declaration = design.find_declaration(
                formal.declaration);
            if (formal_declaration
                && formal_declaration->vhdl != nullptr
                && formal_declaration->vhdl->subtype) {
                const auto actual_type_class
                    = inferred_vhdl_type_actual
                    ? inferred_vhdl_type_class
                    : actual.vhdl_type != nullptr
                    ? vhdl_subtype_class(design, *actual.vhdl_type)
                    : InferredVhdlTypeClass::unknown;
                if (!vhdl_unspecified_type_accepts(
                        formal_declaration->vhdl->subtype
                            ->unspecified_class,
                        actual_type_class)) {
                    reject(actual,
                        SpecializedHirAssociationDiagnostic::invalid_actual,
                        "compiled VHDL type actual does not satisfy the "
                        "unspecified type class for formal '"
                            + std::string { formal.name } + "'",
                        formal.declaration);
                    continue;
                }
            }
        }
        SpecializedHirAssociationBinding binding;
        binding.formal = formal.declaration;
        binding.kind = effective_kind;
        binding.expression = inferred_type_expression
            ? inferred_type_expression
            : actual.expression;
        if (actual.expression) {
            binding.actual_declaration = inferred_type_declaration
                ? inferred_type_declaration
                : expression_declaration(
                      design, *actual.expression, parent);
            const auto formal_declaration = design.find_declaration(
                formal.declaration);
            const auto expression = design.find_expression(
                *actual.expression);
            if (formal_declaration
                && formal_declaration->vhdl != nullptr
                && formal_declaration->vhdl->form
                    == vhdl::DeclarationForm::generic_package
                && expression && expression->vhdl == nullptr) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::
                        package_language_mismatch,
                    "VHDL interface package actual for '"
                        + std::string { formal.name }
                        + "' must denote a same-language VHDL package "
                          "instance",
                    formal.declaration);
                continue;
            }
            if (formal_declaration
                && formal_declaration->vhdl != nullptr
                && formal_declaration->vhdl->callable
                && expression && expression->vhdl == nullptr) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::
                        callable_language_mismatch,
                    "VHDL interface subprogram actual for '"
                        + std::string { formal.name }
                        + "' must denote a same-language VHDL subprogram",
                    formal.declaration,
                    formal_declaration->vhdl->callable->function);
                continue;
            }
            if (formal_declaration
                && formal_declaration->vhdl != nullptr
                && formal_declaration->vhdl->callable
                && expression && expression->vhdl != nullptr) {
                const auto& source = *expression->vhdl;
                // The actual analysis decided at the instantiation (6.5.6.2,
                // 6.5.7.2; gate BD2 K4 C4b): its subprogram, or a predefined
                // operation (no declaration: the formal stays bound to the
                // actual expression, whose calls are that operation).
                const bool stored = source.resolved_declaration
                    || source.resolved_standard
                        != support::StandardDeclaration::none
                    || source.predefined_operation
                        != vhdl::PredefinedOperation::none;
                if (!stored
                    && (source.kind != vhdl::ExpressionKind::name
                        || !source.referenced_name)) {
                    reject(actual,
                        SpecializedHirAssociationDiagnostic::
                            callable_name_required,
                        "VHDL interface subprogram actual for '"
                            + std::string { formal.name }
                            + "' must be a visible subprogram name",
                        formal.declaration);
                    continue;
                }
                if (!stored) {
                    // Analysis decides the actual of every formal generic
                    // subprogram a generic map associates with a name
                    // (bind_instance_subprograms, bind_block_subprograms,
                    // bind_binding_subprograms; IEEE 1076-2019 6.5.7.2,
                    // 12.5; gate BD2 K4): a name it left undecided denotes
                    // no subprogram of the formal's kind whose profile
                    // conforms to the formal's. Nothing is resolved again.
                    reject(actual,
                        vhdl_name_denotes_other_kind_only(design,
                            *source.referenced_name,
                            formal_declaration->vhdl->callable->function)
                            ? SpecializedHirAssociationDiagnostic::
                                  callable_wrong_kind
                            : SpecializedHirAssociationDiagnostic::
                                  callable_no_match,
                        "VHDL interface subprogram actual '"
                            + std::string { source.referenced_name->text() }
                            + "' is not visible with a conforming profile",
                        formal.declaration);
                    continue;
                }
                if (source.resolved_declaration
                    && !bind_stored_vhdl_subprogram_actual(design,
                        target_unit, parent, formal,
                        *formal_declaration->vhdl, actual, source,
                        binding, reject)) {
                    continue;
                }
            }
        }
        binding.source = actual.source;
        binding.named = actual.formal.has_value();
        if (effective_kind
            == SpecializedHirAssociationKind::expression) {
            if (!actual.expression) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::invalid_actual,
                    "compiled expression actual for formal '"
                        + std::string { formal.name }
                        + "' has no expression identity");
                continue;
            }
            const auto formal_declaration = design.find_declaration(
                formal.declaration);
            // A bind instance's port actual is a name of the bind target's
            // scope (IEEE 1800-2023 23.11), which analysis of the bind
            // directive's unit leaves unselected: resolved here in the
            // target's specialization, so elaboration reads a declaration
            // (gate BE H6).
            if (!binding.actual_declaration
                && surface == SpecializedHirAssociationSurface::ports
                && instance.systemverilog != nullptr && parent != nullptr
                && instance.systemverilog->scope.valid()
                && instance.systemverilog->scope.value()
                    < design.semantics.scopes().size()
                && design.semantics.scopes()[
                       instance.systemverilog->scope.value()].unit
                    != parent->unit()) {
                if (const auto record = design.find_expression(
                        *actual.expression);
                    record && record->systemverilog != nullptr
                    && !record->systemverilog->hierarchical
                    && record->systemverilog->referenced_name
                    && !record->systemverilog->referenced_name->selected) {
                    binding.actual_declaration = systemverilog_wildcard_actual(
                        design, *parent, parent->scope(),
                        record->systemverilog->referenced_name->spelling);
                }
            }
            // A record generic whose actual names a constant or generic has
            // that object's value (IEEE 1076-2008 6.5.6.2); the instance's
            // evaluator reads its elements (`params.scale`) through it.
            if (!binding.actual_declaration && formal_declaration
                && formal_declaration->vhdl != nullptr
                && formal_declaration->vhdl->form
                    == vhdl::DeclarationForm::generic_constant
                && formal_declaration->vhdl->subtype) {
                bool record { };
                std::set<TypeId> visited;
                for (auto type_id
                     = formal_declaration->vhdl->subtype->type_mark.target;
                     type_id.valid() && visited.insert(type_id).second;) {
                    const auto type = design.find_type(type_id);
                    if (!type || type->vhdl == nullptr) {
                        break;
                    }
                    if (type->vhdl->form == vhdl::TypeForm::record) {
                        record = true;
                        break;
                    }
                    type_id = type->vhdl->base.type_mark.target;
                }
                const auto named = record
                    ? expression_declaration(
                          design, *actual.expression, parent)
                    : std::nullopt;
                const auto object = named
                    ? design.find_declaration(*named)
                    : std::nullopt;
                if (object && object->vhdl != nullptr
                    && (object->vhdl->form == vhdl::DeclarationForm::constant
                        || object->vhdl->form
                            == vhdl::DeclarationForm::generic_constant)) {
                    binding.actual_declaration = *named;
                }
            }
            if (formal_declaration
                && formal_declaration->vhdl != nullptr
                && formal_declaration->vhdl->subtype
                && parent != nullptr) {
                const auto& subtype
                    = *formal_declaration->vhdl->subtype;
                const auto value = parent->evaluate_integral_expression(
                    *actual.expression);
                bool violates_constraint = value
                    && subtype.domain == vhdl::ValueDomain::boolean
                    && *value != 0 && *value != 1;
                if (value
                    && subtype.domain == vhdl::ValueDomain::integer) {
                    for (const auto& constraint : subtype.constraints) {
                        if (!constraint.left || !constraint.right
                            || constraint.null
                            || (constraint.kind
                                    != vhdl::RangeKind::integer
                                && constraint.kind
                                    != vhdl::RangeKind::discrete)) {
                            continue;
                        }
                        const auto lower = std::min(
                            *constraint.left, *constraint.right);
                        const auto upper = std::max(
                            *constraint.left, *constraint.right);
                        violates_constraint = violates_constraint
                            || *value < lower || *value > upper;
                    }
                }
                if (violates_constraint) {
                    reject(actual,
                        SpecializedHirAssociationDiagnostic::
                            subtype_constraint,
                        "compiled value actual violates the subtype "
                        "constraint for formal '"
                            + std::string { formal.name } + "'",
                        formal.declaration);
                    continue;
                }
            }
            const bool systemverilog_string_parameter
                = surface
                    == SpecializedHirAssociationSurface::parameters
                && formal_declaration
                && formal_declaration->systemverilog != nullptr
                && formal_declaration->systemverilog->type
                && formal_declaration->systemverilog->type->value_form
                    == sv::TypeForm::string;
            const auto string_value = systemverilog_string_parameter
                    && parent != nullptr
                ? parent->evaluate_string_expression(*actual.expression)
                : std::optional<std::string> { };
            const bool systemverilog_array_parameter
                = formal_declaration
                && formal_declaration->systemverilog != nullptr
                && formal_declaration->systemverilog->array_parameter;
            const SpecializedHirIntegralBinding siblings {
                [&](const DeclarationId declaration)
                    -> std::optional<ExpressionId> {
                    const auto bound = std::ranges::find_if(result.bindings,
                        [&](const SpecializedHirAssociationBinding& prior) {
                            return prior.formal == declaration
                                && prior.kind
                                    == SpecializedHirAssociationKind::
                                        expression;
                        });
                    return bound == result.bindings.end()
                        ? std::nullopt
                        : bound->expression;
                }
            };
            std::vector<SpecializedHirActualIdentity> sibling_actuals;
            if (systemverilog_array_parameter) {
                for (const auto& prior : result.bindings) {
                    if (!prior.identity.empty()) {
                        sibling_actuals.push_back({ prior.formal,
                            prior.identity, prior.actual_declaration,
                            prior.expression, prior.systemverilog_type });
                    }
                }
            }
            const auto array_identity = systemverilog_array_parameter
                    && parent != nullptr
                    && formal_declaration->systemverilog->type
                ? systemverilog_array_identity(design, *actual.expression,
                      *formal_declaration->systemverilog->type, *parent,
                      &siblings, sibling_actuals, target_unit)
                : std::optional<std::string> { };
            if (systemverilog_array_parameter && !array_identity) {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::invalid_actual,
                    "unpacked array parameter '"
                        + std::string { formal.name }
                        + "' requires a constant array actual",
                    formal.declaration);
                continue;
            }
            binding.identity = array_identity
                ? *array_identity
                : string_value
                ? systemverilog_string_identity(*string_value)
                : expression_identity(
                    design, *actual.expression, parent);
            if (formal_declaration
                && formal_declaration->vhdl != nullptr) {
                using Form = vhdl::DeclarationForm;
                const auto form = formal_declaration->vhdl->form;
                const auto prefix = form == Form::generic_function
                    ? std::string_view { "vhdl-function-v1;" }
                    : form == Form::generic_procedure
                    ? std::string_view { "vhdl-procedure-v1;" }
                    : form == Form::generic_package
                    ? std::string_view { "vhdl-package-v1;" }
                    : std::string_view { };
                if (!prefix.empty()) {
                    binding.identity.insert(0U, prefix);
                }
            }
        } else if (effective_kind
            == SpecializedHirAssociationKind::type) {
            if (inferred_systemverilog_type) {
                auto specialized = specialized_systemverilog_type_actual(
                    *inferred_systemverilog_type, parent);
                binding.systemverilog_type = specialized
                    ? std::move(*specialized)
                    : std::move(*inferred_systemverilog_type);
            } else if (actual.systemverilog_type != nullptr) {
                binding.systemverilog_type
                    = specialized_systemverilog_type_actual(
                        *actual.systemverilog_type, parent);
                if (binding.systemverilog_type
                    && binding.systemverilog_type->packed_over_named_type) {
                    reject(actual,
                        SpecializedHirAssociationDiagnostic::
                            type_actual_not_packed,
                        "type actual of '" + std::string { formal.name }
                            + "' declares packed dimensions over '"
                            + actual.systemverilog_type->target.spelling
                            + "', whose actual type is not a packed type "
                              "(IEEE 1800-2023 7.4.1)",
                        formal.declaration);
                    continue;
                }
            }
            if (actual.vhdl_type != nullptr) {
                binding.vhdl_type = *actual.vhdl_type;
                // The mark denotes the type visible where the generic map
                // is written (IEEE 1076-2019 12.3, 12.4).
                if (instance.vhdl != nullptr && instance.vhdl->scope.valid()
                    && instance.vhdl->scope.value()
                        < design.semantics.scopes().size()) {
                    const auto scope = instance.vhdl->scope;
                    const CompiledDesignResolver resolver { design,
                        design.semantics.scopes()[scope.value()].unit,
                        parent };
                    resolver.complete_vhdl_type_actual(
                        *binding.vhdl_type, scope);
                }
            } else if (inferred_vhdl_type) {
                binding.vhdl_type = std::move(*inferred_vhdl_type);
            }
            if (inferred_type_identity) {
                binding.identity = std::move(*inferred_type_identity);
            } else if (binding.systemverilog_type) {
                binding.identity = systemverilog_type_identity(
                    design, *binding.systemverilog_type, parent);
            } else if (actual.vhdl_type != nullptr) {
                binding.identity = vhdl_type_identity(
                    design, *actual.vhdl_type, parent);
            } else {
                reject(actual,
                    SpecializedHirAssociationDiagnostic::invalid_actual,
                    "compiled type actual for formal '"
                        + std::string { formal.name }
                        + "' has no type identity");
                continue;
            }
        }
        result.bindings.push_back(std::move(binding));
    }

    if (systemverilog_wildcard_source) {
        if (parent == nullptr || instance.systemverilog == nullptr) {
            AssociationActual wildcard;
            wildcard.formal = "*";
            wildcard.source = *systemverilog_wildcard_source;
            reject(wildcard,
                SpecializedHirAssociationDiagnostic::invalid_actual,
                "SystemVerilog wildcard port association has no parent "
                "specialization");
        } else {
            for (std::size_t index = 0U; index < formals.size(); ++index) {
                if (bound[index] || formals[index].empty_port_slot) {
                    bound[index] = bound[index]
                        || formals[index].empty_port_slot;
                    continue;
                }
                const auto actual = systemverilog_wildcard_actual(
                    design, *parent, instance.systemverilog->scope,
                    formals[index].name);
                if (!actual) {
                    const auto formal = design.find_declaration(
                        formals[index].declaration);
                    // An interface port takes the interface instance of
                    // its name, which is no object of this lookup:
                    // elaboration finds it by occurrence (23.3.2.4, 23.9;
                    // found F-BE-16: the port was left unbound).
                    if (formal && formal->systemverilog != nullptr
                        && formal->systemverilog->form
                            == sv::DeclarationForm::port
                        && (!formal->systemverilog->interface_type.empty()
                            || (formal->systemverilog->type
                                && formal->systemverilog->type->target
                                        .spelling
                                    == "interface"))) {
                        bound[index] = true;
                        SpecializedHirAssociationBinding binding;
                        binding.formal = formals[index].declaration;
                        binding.kind
                            = SpecializedHirAssociationKind::expression;
                        binding.wildcard = true;
                        binding.identity = "wildcard-interface-v1";
                        binding.source = *systemverilog_wildcard_source;
                        result.bindings.push_back(std::move(binding));
                        continue;
                    }
                    // `.*` requires a same-named object for each port
                    // without a default (IEEE 1800-2017 23.3.2.4).
                    if (formal && formal->systemverilog != nullptr
                        && formal->systemverilog->form
                            == sv::DeclarationForm::port
                        && !formal->systemverilog->initializer
                        // Interface ports bind to interface instances,
                        // which are not objects of this lookup.
                        && formal->systemverilog->interface_type.empty()
                        && (!formal->systemverilog->type
                            || formal->systemverilog->type->interface_type
                                .empty())) {
                        AssociationActual wildcard;
                        wildcard.formal = "*";
                        wildcard.source = *systemverilog_wildcard_source;
                        reject(wildcard,
                            SpecializedHirAssociationDiagnostic::invalid_actual,
                            "SystemVerilog wildcard port association finds no "
                            "object named '" + std::string { formals[index].name }
                                + "'");
                    }
                    continue;
                }
                bound[index] = true;
                SpecializedHirAssociationBinding binding;
                binding.formal = formals[index].declaration;
                binding.kind = SpecializedHirAssociationKind::expression;
                binding.actual_declaration = *actual;
                binding.wildcard = true;
                binding.identity = "declaration-v1;"
                    + std::to_string(actual->value());
                binding.source = *systemverilog_wildcard_source;
                result.bindings.push_back(std::move(binding));
            }
        }
    }

    if (surface == SpecializedHirAssociationSurface::parameters
        && instance.vhdl != nullptr) {
        // The default of a formal generic subprogram left unassociated or
        // associated with open (IEEE 1076-2019 6.5.6.2) is decided by
        // analysis where the generic map is written and stored as an implied
        // association whose expression carries it (store_map_subprograms;
        // gate BD2 K4), bound above. A formal with a default reaching here
        // has none decided; nothing is resolved again here.
        for (std::size_t index = 0U; index < formals.size(); ++index) {
            const auto existing = std::ranges::find(
                result.bindings, formals[index].declaration,
                &SpecializedHirAssociationBinding::formal);
            const bool explicit_default = existing != result.bindings.end()
                && (existing->kind
                        == SpecializedHirAssociationKind::open
                    || existing->kind
                        == SpecializedHirAssociationKind::default_value)
                && !existing->actual_declaration;
            if (bound[index] && !explicit_default) {
                continue;
            }
            const auto formal_view = design.find_declaration(
                formals[index].declaration);
            if (!formal_view || formal_view->vhdl == nullptr
                || !formal_view->vhdl->callable
                || (!formal_view->vhdl->callable->default_callable
                    && !formal_view->vhdl->callable->default_box)) {
                continue;
            }
            const auto& callable = *formal_view->vhdl->callable;
            if (!callable.default_box) {
                // A subprogram-name default denotes the subprogram its name
                // denotes where the formal is declared (6.5.6.2); analysis
                // decides it for the instance whose map it binds.
                note_vhdl_unstored_reference(
                    "resolve_specialized_hir_associations (the subprogram-name "
                    "default of formal generic subprogram '"
                        + std::string { formals[index].name } + "')",
                    callable.default_callable->text(),
                    formal_view->vhdl->scope);
                continue;
            }
            // A box default for an operator with no visible user-declared
            // match denotes the predefined operator of the actual types
            // (IEEE 1076-2008 6.5.6.2, 9.2): the formal stays unbound and
            // its calls are the predefined operation.
            if (vhdl::operator_designator(formals[index].name)) {
                continue;
            }
            // No subprogram with the formal's designator and a conforming
            // profile is directly visible at the generic association list
            // (6.5.6.2).
            AssociationActual default_actual;
            default_actual.formal = formals[index].name;
            default_actual.source = instance.vhdl->source;
            reject(default_actual,
                SpecializedHirAssociationDiagnostic::callable_ambiguous,
                "default VHDL interface subprogram for '"
                    + std::string { formals[index].name }
                    + "' is not uniquely resolvable",
                formals[index].declaration);
        }
    }
    if (surface == SpecializedHirAssociationSurface::parameters
        && instance.systemverilog != nullptr && parent != nullptr
        && &parent->design() == &design) {
        // Parameter defaults are expressions in the child unit, but their
        // names bind to the child's already resolved formals. Evaluating each
        // default only in the parent specialization leaves dependent defaults
        // (for example, {LABEL, "!"}) stuck on the declaration-time value.
        // Build a temporary child-formal overlay and converge identities in
        // declaration order. This remains an in-memory specialization view;
        // it neither copies HIR nor creates a persistent recipe/cache layer.
        // An actual written on the instance is an expression of the parent,
        // which the child's formals cannot change (IEEE 1800-2017 23.10);
        // only the child's own defaults converge.
        const auto child_default
            = [&](const SpecializedHirAssociationBinding& binding) {
                  if (!binding.expression) {
                      return false;
                  }
                  const auto view = design.find_expression(*binding.expression);
                  return view && view->systemverilog != nullptr
                      && scope_belongs_to(design, view->systemverilog->scope,
                          { target_unit });
              };
        const auto passes = std::ranges::any_of(result.bindings, child_default)
            ? result.bindings.size()
            : std::size_t { };
        for (std::size_t pass { }; pass < passes; ++pass) {
            std::vector<SpecializedHirActualIdentity> local_actuals;
            local_actuals.reserve(result.bindings.size());
            for (const auto& binding : result.bindings) {
                local_actuals.push_back({
                    binding.formal,
                    binding.identity,
                    binding.actual_declaration,
                    binding.expression,
                    binding.systemverilog_type,
                    binding.vhdl_type,
                    binding.source,
                });
            }
            const auto working
                = parent->with_local_actual_identities(local_actuals);
            bool changed { };
            for (auto& binding : result.bindings) {
                if (!child_default(binding)) {
                    continue;
                }
                const auto formal = design.find_declaration(binding.formal);
                if (!formal || formal->systemverilog == nullptr
                    || formal->systemverilog->form
                        != sv::DeclarationForm::parameter) {
                    continue;
                }
                const bool string_parameter
                    = formal->systemverilog->type
                    && formal->systemverilog->type->value_form
                        == sv::TypeForm::string;
                const auto identity = string_parameter
                    ? [&]() -> std::optional<std::string> {
                        const auto value = working.evaluate_string_expression(
                            *binding.expression);
                        return value
                            ? std::optional {
                                  systemverilog_string_identity(*value) }
                            : std::nullopt;
                    }()
                    : [&]() -> std::optional<std::string> {
                        const auto value
                            = working.evaluate_integral_expression(
                                *binding.expression);
                        return value
                            ? std::optional { std::to_string(*value) }
                            : std::nullopt;
                    }();
                if (identity && *identity != binding.identity) {
                    binding.identity = *identity;
                    changed = true;
                }
            }
            if (!changed) {
                break;
            }
        }
    }
    if (surface == SpecializedHirAssociationSurface::parameters
        && (instance.systemverilog != nullptr
            || instance.vhdl != nullptr)) {
        for (std::size_t index = 0U; index < formals.size(); ++index) {
            // A hidden parameter of an interface port is bound from the
            // connected interface when the instance is elaborated.
            const auto formal_declaration
                = design.find_declaration(formals[index].declaration);
            if (bound[index] || !formals[index].type_parameter
                || association_formal_has_default(design, formals[index])
                || (formal_declaration
                    && formal_declaration->systemverilog != nullptr
                    && !formal_declaration->systemverilog->interface_port
                            .empty())) {
                continue;
            }
            AssociationActual missing;
            missing.formal = formals[index].name;
            missing.source = instance.systemverilog != nullptr
                ? instance.systemverilog->source
                : instance.vhdl->source;
            reject(missing,
                SpecializedHirAssociationDiagnostic::missing_type_actual,
                std::string { instance.systemverilog != nullptr
                        ? "SystemVerilog type parameter '"
                        : "VHDL interface type generic '" }
                    + std::string { formals[index].name }
                    + "' requires an actual or default",
                formals[index].declaration);
        }
    }
    return result;
}

SpecializedHirAssociationResult resolve_specialized_hir_associations(
    const CompiledDesign& design, const UnitId target_unit,
    const CompiledInstanceView instance,
    const SpecializedHirAssociationSurface surface,
    const SpecializedHirUnit* const parent)
{
    return resolve_specialized_hir_associations_impl(
        design, target_unit, instance, surface, parent, nullptr);
}

SpecializedHirAssociationResult
resolve_specialized_hir_scoped_parameter_association(
    const CompiledDesign& design,
    const UnitId target_unit,
    const DeclarationId parameter,
    const CompiledInstanceView instance,
    const SpecializedHirUnit* const parent)
{
    const auto declaration = design.find_declaration(parameter);
    if (!declaration || declaration->systemverilog == nullptr) {
        SpecializedHirAssociationResult result;
        result.error = "scoped parameter is not a SystemVerilog declaration";
        return result;
    }
    const std::vector<AssociationFormal> formals {
        { parameter, declaration->systemverilog->name, false },
    };
    return resolve_specialized_hir_associations_impl(design, target_unit,
        instance, SpecializedHirAssociationSurface::parameters, parent,
        &formals);
}

SpecializedHirAssociationResult
resolve_specialized_hir_vhdl_block_associations(
    const CompiledDesign& design,
    const vhdl::GenerateRegion& block,
    const SpecializedHirUnit& parent)
{
    std::vector<AssociationFormal> formals;
    formals.reserve(block.declarations.size());
    for (const auto declaration_id : block.declarations) {
        const auto declaration = parent.find_declaration(declaration_id);
        if (!declaration || declaration->vhdl == nullptr
            || !vhdl::is_generic_formal(declaration->vhdl->form)) {
            continue;
        }
        formals.push_back({ declaration_id, declaration->vhdl->name,
            declaration->vhdl->form
                == vhdl::DeclarationForm::generic_type });
    }
    vhdl::Instance instance;
    instance.scope = block.scope;
    instance.generic_map = block.generic_map;
    instance.source = block.source;
    return resolve_specialized_hir_associations_impl(
        design, parent.unit(), { nullptr, &instance },
        SpecializedHirAssociationSurface::parameters,
        &parent, &formals);
}

SpecializedHirAssociationResult
resolve_specialized_hir_vhdl_package_associations(
    const CompiledDesign& design,
    const vhdl::Declaration& instance,
    const vhdl::Unit& template_package,
    const SpecializedHirUnit& parent)
{
    std::vector<AssociationFormal> formals;
    for (const auto declaration_id : template_package.declarations) {
        const auto declaration = parent.find_declaration(declaration_id);
        if (!declaration || declaration->vhdl == nullptr
            || !vhdl::is_generic_formal(declaration->vhdl->form)) {
            continue;
        }
        formals.push_back({ declaration_id, declaration->vhdl->name,
            declaration->vhdl->form
                == vhdl::DeclarationForm::generic_type });
    }
    vhdl::Instance association;
    association.scope = instance.scope;
    if (instance.package) {
        association.generic_map = instance.package->generic_map;
    }
    association.source = instance.source;
    return resolve_specialized_hir_associations_impl(
        design, parent.unit(), { nullptr, &association },
        SpecializedHirAssociationSurface::parameters,
        &parent, &formals);
}

SpecializedHirUnit::SpecializedHirUnit(const CompiledDesign& design,
    SpecializedHirOverlay specialization,
    std::vector<UnitId> replacement_units,
    const bool validated_lookup_indexes,
    std::shared_ptr<detail::VhdlInitializerMemoContext> memo_context)
    : design_ { &design }
    , initializer_memo_context_ { std::move(memo_context) }
    , validated_lookup_indexes_ { validated_lookup_indexes }
    , specialization_ { std::move(specialization) }
    , replacement_units_ { std::move(replacement_units) }
{
    canonicalize(replacement_units_);
    const auto append_generate = [&](const DeclarationId declaration,
                                     const auto& instances) {
        GenerateInstances entry;
        entry.declaration = declaration;
        entry.instances.assign(instances.begin(), instances.end());
        canonicalize(entry.instances);
        generate_instances_.push_back(std::move(entry));
    };
    instance_ids_ = collect_instance_ids(design,
        specialization_.language, replacement_units_, append_generate);
    std::ranges::sort(generate_instances_, { },
        &GenerateInstances::declaration);
    for (const auto unit : replacement_units_) {
        const auto view = design.find_unit(unit);
        if (!view) {
            continue;
        }
        if (view->systemverilog != nullptr) {
            active_instance_ids_.insert(active_instance_ids_.end(),
                view->systemverilog->instances.begin(),
                view->systemverilog->instances.end());
        } else if (view->vhdl != nullptr) {
            active_instance_ids_.insert(active_instance_ids_.end(),
                view->vhdl->instances.begin(),
                view->vhdl->instances.end());
        }
    }
    canonicalize(active_instance_ids_);
    auto generate_selection = select_generates(
        *this, replacement_units_, initializer_memo_context_);
    for (const auto declaration : generate_selection.selected) {
        static_cast<void>(select_generate(declaration));
    }
    unselected_generates_ = std::move(generate_selection.unselected);
    canonicalize(unselected_generates_);
    active_instance_ids_.insert(active_instance_ids_.end(),
        generate_selection.fallback_instances.begin(),
        generate_selection.fallback_instances.end());
    canonicalize(active_instance_ids_);
    if (support::trace_enabled(support::TraceChannel::specialization)) {
        std::string text = std::string { "created " }
            + (specialization_.language == Language::vhdl ? "VHDL" : "SystemVerilog")
            + " specialization of '" + traced_unit_name(design, specialization_.unit) + "': "
            + std::to_string(specialization_.actual_identities.size()) + " actuals";
        for (std::size_t index { }; index < specialization_.actual_identities.size(); ++index) {
            const auto& actual = specialization_.actual_identities[index];
            text += (index == 0U ? " [" : ", ")
                + traced_declaration_name(design, actual.declaration) + "="
                + traced_identity(actual.identity);
        }
        text += specialization_.actual_identities.empty() ? "" : "]";
        text += ", " + std::to_string(specialization_.hierarchy_identities.size())
            + " hierarchy identities, " + std::to_string(replacement_units_.size())
            + " units, " + std::to_string(selected_generates_.size())
            + " generates selected, " + std::to_string(unselected_generates_.size())
            + " left out";
        support::trace(support::TraceChannel::specialization,
            trace_location(design.semantics,
                traced_unit_source(design, specialization_.unit)),
            text);
    }
}

const CompiledDesign& SpecializedHirUnit::design() const noexcept
{
    return *design_;
}

const SpecializedHirOverlay&
SpecializedHirUnit::specialization() const noexcept
{
    return specialization_;
}

UnitId SpecializedHirUnit::unit() const noexcept
{
    return specialization_.unit;
}

ScopeId SpecializedHirUnit::scope() const noexcept
{
    return specialization_.scope;
}

detail::VhdlOperatorSelectionMemo&
SpecializedHirUnit::vhdl_operator_selections() const
{
    auto& selections = vhdl_operator_selections_.get();
    detail::SharedCacheLock lock { detail::shared_cache_creation_mutex() };
    if (!selections) {
        selections = std::make_shared<detail::VhdlOperatorSelectionMemo>();
    }
    return *selections;
}

detail::ResolutionMemo& SpecializedHirUnit::resolution_memo() const
{
    auto& memo = resolution_memo_.get();
    detail::SharedCacheLock lock { detail::shared_cache_creation_mutex() };
    if (!memo) {
        memo = std::make_shared<detail::ResolutionMemo>();
    }
    return *memo;
}

Language SpecializedHirUnit::language() const noexcept
{
    return specialization_.language;
}

std::optional<std::int64_t>
SpecializedHirUnit::evaluate_integral_expression(
    const ExpressionId expression) const
{
    // A value reads only this specialization. A failure is kept only when
    // the shared constant evaluator ran: inside it, its fallback is
    // unavailable. Every iteration of a generate body shares the value of
    // an expression that names nothing of the iteration.
    auto* memo = &resolution_memo();
    if (auto* const family = iteration_family_memo(); family != nullptr) {
        if (const auto found = find_expression(expression);
            found && found->vhdl != nullptr
            && detail::vhdl_expression_iteration_independent(*this,
                expression,
                detail::iteration_variant_names(
                    *this, found->vhdl->scope, *family))) {
            memo = family;
        }
    }
    {
        detail::SharedCacheLock lock { memo->mutex };
        const auto& values = memo->integral_values;
        if (const auto found = values.find(expression.value());
            found != values.end()) {
            return found->second;
        }
    }
    if (systemverilog_multiplication_exceeds_work_limit(
            *this, expression)) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    auto value = evaluator.runtime_integral(
        evaluator.evaluate(expression), expression);
    bool consulted { };
    if (!value) {
        value = shared_constant_integral(*this, expression, &consulted);
    }
    if (value || consulted) {
        detail::SharedCacheLock lock { memo->mutex };
        memo->integral_values.emplace(expression.value(), value);
    }
    return value;
}

std::optional<std::int64_t>
SpecializedHirUnit::evaluate_integral_expression(
    const ExpressionId expression,
    const SpecializedHirIntegralBinding& binding) const
{
    if (systemverilog_multiplication_exceeds_work_limit(
            *this, expression)) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        &binding, initializer_memo_context_
    };
    return evaluator.runtime_integral(
        evaluator.evaluate(expression), expression);
}

std::optional<std::int64_t> SpecializedHirUnit::evaluate_vhdl_position(
    const ExpressionId expression,
    const SpecializedHirIntegralBinding* const binding) const
{
    if (language() != Language::vhdl) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        binding, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_position(expression);
}

std::optional<SpecializedHirVhdlConstantValue>
SpecializedHirUnit::evaluate_vhdl_constant_expression(
    const ExpressionId expression) const
{
    if (language() != Language::vhdl) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_constant(expression);
}

bool SpecializedHirUnit::vhdl_std_ulogic_expression(
    const ExpressionId expression) const
{
    if (language() != Language::vhdl) {
        return false;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.std_ulogic_expression(expression);
}

std::optional<SpecializedHirVhdlRecordValue>
SpecializedHirUnit::evaluate_vhdl_record_expression(
    const ExpressionId expression) const
{
    if (language() != Language::vhdl) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_record_expression(expression);
}

std::optional<SpecializedHirVhdlPackedArrayValue>
SpecializedHirUnit::evaluate_vhdl_packed_array_expression(
    const ExpressionId expression) const
{
    if (language() != Language::vhdl) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_packed_array_expression(expression);
}

namespace {

    // The members of the indexed (or, with stale indexes, every) VHDL type
    // that `matches` accepts, read through the specialization's view. The
    // design's indexes describe original types, so replaced types are read
    // from the overlay itself; the result is in type id order.
    template <typename Members, typename Matches>
    std::vector<SpecializedHirUnit::VhdlTypeMember> specialized_vhdl_type_members(
        const SpecializedHirUnit& unit,
        const std::optional<std::span<const CompiledVhdlTypeMemberIndexEntry>>
            indexed,
        const Members members, const Matches matches)
    {
        std::vector<SpecializedHirUnit::VhdlTypeMember> result;
        const auto consider = [&](const vhdl::TypeDefinition& type,
                                  const std::optional<std::size_t> member) {
            const auto& list = members(type);
            const auto check = [&](const std::size_t position) {
                if (position < list.size() && matches(list[position])) {
                    result.push_back({ &type, position });
                }
            };
            if (member) {
                check(*member);
                return;
            }
            for (std::size_t position { }; position < list.size(); ++position) {
                check(position);
            }
        };
        const auto replaced = unit.vhdl_types();
        const auto is_replaced = [&](const TypeId id) {
            const auto found = std::ranges::lower_bound(
                replaced, id, { }, &vhdl::TypeDefinition::id);
            return found != replaced.end() && found->id == id;
        };
        for (const auto& type : replaced) {
            consider(type, std::nullopt);
        }
        const auto& types = unit.design().vhdl_hir.types();
        for (const auto& entry : indexed.value_or(
                 std::span<const CompiledVhdlTypeMemberIndexEntry> { })) {
            if (entry.type_position < types.size()
                && !is_replaced(types[entry.type_position].id)) {
                consider(types[entry.type_position], entry.member_position);
            }
        }
        if (!replaced.empty()) {
            std::ranges::stable_sort(result, { },
                [](const SpecializedHirUnit::VhdlTypeMember& member) {
                    return member.type->id.value();
                });
        }
        return result;
    }

    const auto enumeration_literals_of = [](const vhdl::TypeDefinition& type)
        -> const std::vector<vhdl::EnumerationLiteral>& {
        return type.enumeration_literals;
    };
    const auto physical_units_of = [](const vhdl::TypeDefinition& type)
        -> const std::vector<vhdl::PhysicalUnit>& {
        return type.physical_units;
    };

} // namespace

const SpecializedHirActualIdentity* SpecializedHirActualIdentities::find(
    const DeclarationId declaration) const
{
    if (values_ == nullptr) {
        return nullptr;
    }
    const auto& entries = values_->values;
    const auto* index = values_->index.load(std::memory_order_acquire);
    if (index == nullptr) {
        auto built = std::make_unique<Index>();
        built->reserve(entries.size());
        for (std::size_t position { }; position < entries.size(); ++position) {
            built->try_emplace(entries[position].declaration.value(),
                static_cast<std::uint32_t>(position));
        }
        const Index* expected = nullptr;
        if (values_->index.compare_exchange_strong(expected, built.get(),
                std::memory_order_acq_rel, std::memory_order_acquire)) {
            index = built.release();
        } else {
            index = expected;
        }
    }
    const auto found = index->find(declaration.value());
    return found == index->end() || found->second >= entries.size()
        ? nullptr
        : &entries[found->second];
}

void SpecializedHirActualIdentities::set(value_type value)
{
    if (values_ == nullptr) {
        values_ = std::make_shared<Storage>();
    } else if (values_.use_count() != 1) {
        values_ = std::make_shared<Storage>(*values_);
    }
    // The storage is this object's alone: find() builds its index, which
    // this update keeps (a replacement has the same formal).
    auto& entries = values_->values;
    if (const auto* const existing = find(value.declaration)) {
        entries[static_cast<std::size_t>(existing - entries.data())]
            = std::move(value);
        return;
    }
    const auto key = value.declaration.value();
    const auto position = static_cast<std::uint32_t>(entries.size());
    entries.push_back(std::move(value));
    // The index was allocated non-const by find().
    if (auto* const index = const_cast<Index*>(
            values_->index.load(std::memory_order_acquire))) {
        index->try_emplace(key, position);
    }
}

std::vector<SpecializedHirUnit::VhdlTypeMember>
SpecializedHirUnit::vhdl_enumeration_literals_declared_by(
    const DeclarationId literal) const
{
    return specialized_vhdl_type_members(*this,
        design_->vhdl_enumeration_literals_declared_by(literal),
        enumeration_literals_of,
        [&](const vhdl::EnumerationLiteral& candidate) {
            return candidate.declaration == literal;
        });
}

std::vector<SpecializedHirUnit::VhdlTypeMember>
SpecializedHirUnit::vhdl_enumeration_literals_spelled(
    const std::string_view spelling) const
{
    const bool character = spelling.starts_with('\'');
    return specialized_vhdl_type_members(*this,
        design_->vhdl_enumeration_literals_spelled(spelling),
        enumeration_literals_of,
        [&](const vhdl::EnumerationLiteral& candidate) {
            return character
                ? candidate.spelling == spelling
                : support::same_vhdl_identifier(candidate.spelling, spelling);
        });
}

std::vector<SpecializedHirUnit::VhdlTypeMember>
SpecializedHirUnit::vhdl_physical_units_declared_by(
    const DeclarationId unit) const
{
    return specialized_vhdl_type_members(*this,
        design_->vhdl_physical_units_declared_by(unit), physical_units_of,
        [&](const vhdl::PhysicalUnit& candidate) {
            return candidate.declaration == unit;
        });
}

std::vector<SpecializedHirUnit::VhdlTypeMember>
SpecializedHirUnit::vhdl_physical_units_named(
    const std::string_view name) const
{
    return specialized_vhdl_type_members(*this,
        design_->vhdl_physical_units_named(name), physical_units_of,
        [&](const vhdl::PhysicalUnit& candidate) {
            return support::equal_ignoring_ascii_case(candidate.name, name);
        });
}

const vhdl::TypeDefinition* SpecializedHirUnit::vhdl_protected_counterpart(
    const vhdl::TypeDefinition& type, const vhdl::TypeForm form) const
{
    if (type.form == form) {
        return &type;
    }
    // 5.6.3: a protected type body completes the protected type its
    // designator denotes; the analysis stores that type as the body's base
    // type mark (Analysis::link_protected_bodies).
    const auto completed = [](const vhdl::TypeDefinition& body) {
        return body.base.type_mark.target;
    };
    if (form == vhdl::TypeForm::protected_type) {
        if (type.form != vhdl::TypeForm::protected_body || !completed(type).valid()) {
            return nullptr;
        }
        const auto declared = find_type(completed(type));
        return declared && declared->vhdl != nullptr
                && declared->vhdl->form == vhdl::TypeForm::protected_type
            ? declared->vhdl
            : nullptr;
    }
    if (form != vhdl::TypeForm::protected_body
        || type.form != vhdl::TypeForm::protected_type) {
        return nullptr;
    }
    // The body that completes `type`: the one whose stored link is it, by
    // the design's index of those links (a replacement keeps its
    // original's id, so this view's record is read and checked).
    const auto& types = design_->vhdl_hir.types();
    const vhdl::TypeDefinition* selected = nullptr;
    for (const auto position : design_->vhdl_protected_bodies_of(type.id)) {
        const auto candidate = position < types.size()
            ? find_type(types[position].id)
            : std::nullopt;
        if (!candidate || candidate->vhdl == nullptr
            || candidate->vhdl->form != vhdl::TypeForm::protected_body
            || completed(*candidate->vhdl) != type.id) {
            continue;
        }
        if (selected != nullptr && selected->id != candidate->vhdl->id) {
            return nullptr;
        }
        selected = candidate->vhdl;
    }
    return selected;
}

bool SpecializedHirUnit::is_vhdl_boolean_array_subtype(
    const vhdl::SubtypeIndication& subtype, const ScopeId use_scope) const
{
    if (language() != Language::vhdl) {
        return false;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.is_vhdl_boolean_array_subtype(subtype, use_scope);
}

std::optional<SpecializedHirVhdlBooleanArrayValue>
SpecializedHirUnit::evaluate_vhdl_boolean_array_expression(
    const ExpressionId expression,
    const vhdl::SubtypeIndication& expected_subtype,
    const ScopeId use_scope) const
{
    if (language() != Language::vhdl) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_boolean_array_expression(
        expression, expected_subtype, use_scope);
}

std::optional<SpecializedHirVhdlPackedValue>
SpecializedHirUnit::evaluate_vhdl_packed_value_declaration(
    const DeclarationId declaration) const
{
    if (language() != Language::vhdl) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_packed_value_declaration(declaration);
}

std::optional<SpecializedHirVhdlPackedArrayValue>
SpecializedHirUnit::evaluate_vhdl_packed_array_declaration(
    const DeclarationId declaration) const
{
    if (language() != Language::vhdl) {
        return std::nullopt;
    }
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_packed_array_declaration(declaration);
}

std::optional<bool>
SpecializedHirUnit::evaluate_systemverilog_truth_expression(
    const ExpressionId expression) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_truth(expression);
}

std::optional<bool>
SpecializedHirUnit::evaluate_systemverilog_condition_truth(
    const ExpressionId expression) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    if (const auto truth = evaluator.evaluate_condition_truth(expression)) {
        return truth;
    }
    const auto value = shared_constant_integral(*this, expression);
    return value ? std::optional<bool> { *value != 0 } : std::nullopt;
}

void set_systemverilog_constant_integral(
    const SystemVerilogConstantIntegral evaluator) noexcept
{
    shared_constant_integral_.store(evaluator, std::memory_order_release);
}

void set_systemverilog_constant_array(
    const SystemVerilogConstantArray evaluator) noexcept
{
    shared_constant_array_.store(evaluator, std::memory_order_release);
}

void set_systemverilog_constant_element(
    const SystemVerilogConstantElement evaluator) noexcept
{
    shared_constant_element_.store(evaluator, std::memory_order_release);
}

std::optional<std::string>
SpecializedHirUnit::evaluate_systemverilog_bits_expression(
    const ExpressionId expression) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_systemverilog_bits(expression);
}

std::optional<std::string>
SpecializedHirUnit::systemverilog_type_identity(
    const ExpressionId expression) const
{
    const auto record = find_expression(expression);
    if (!record || record->systemverilog == nullptr
        || record->systemverilog->kind != sv::ExpressionKind::call
        || record->systemverilog->marker
            != support::ExpressionMarker::sv_type) {
        return std::nullopt;
    }
    const auto type = describe_systemverilog_expression_type(
        *this, expression);
    return type ? std::optional { type->canonical() } : std::nullopt;
}

std::optional<std::size_t>
SpecializedHirUnit::evaluate_systemverilog_type_width(
    const sv::TypeReference& type) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_systemverilog_type_width(type);
}

SpecializedHirIntegralEvaluation
SpecializedHirUnit::evaluate_integral_expression_with_effects(
    const ExpressionId expression) const
{
    SpecializedHirIntegralEvaluation result;
    if (systemverilog_multiplication_exceeds_work_limit(
            *this, expression)) {
        return result;
    }
    HirIntegralEvaluator evaluator { *this, &result.effects,
        "FSIM-ELAB-SVCONST-002", "constant evaluation", nullptr,
        initializer_memo_context_ };
    result.value = evaluator.runtime_integral(
        evaluator.evaluate(expression), expression);
    return result;
}

std::optional<std::vector<SpecializedHirConstantEffect>>
SpecializedHirUnit::evaluate_systemverilog_program_statements(
    const std::span<const StatementId> statements) const
{
    std::vector<SpecializedHirConstantEffect> effects;
    HirIntegralEvaluator evaluator { *this, &effects,
        "FSIM-ELAB-SVPROGRAM-002", "program elaboration", nullptr,
        initializer_memo_context_ };
    if (!evaluator.execute_program_statements(statements)) {
        return std::nullopt;
    }
    return effects;
}

std::optional<std::int64_t>
SpecializedHirUnit::evaluate_integral_declaration(
    const DeclarationId declaration) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.runtime_declaration_integral(
        evaluator.evaluate_declaration(declaration), declaration);
}

std::optional<std::vector<std::string>>
SpecializedHirUnit::systemverilog_array_elements(
    const DeclarationId declaration) const
{
    const auto& actuals = specialization().actual_identities;
    const auto found = std::ranges::find(
        actuals, declaration, &SpecializedHirActualIdentity::declaration);
    if (found == actuals.end()) {
        return std::nullopt;
    }
    auto rest = std::string_view { found->identity };
    if (rest.starts_with(systemverilog_array_identity_prefix)) {
        rest.remove_prefix(systemverilog_array_identity_prefix.size());
    } else if (rest.starts_with(systemverilog_typed_array_identity_prefix)) {
        rest.remove_prefix(systemverilog_typed_array_identity_prefix.size());
    } else {
        return std::nullopt;
    }
    std::vector<std::string> values;
    while (!rest.empty()) {
        const auto colon = rest.find(':');
        std::size_t length { };
        if (colon == std::string_view::npos
            || std::from_chars(rest.data(), rest.data() + colon, length).ec
                != std::errc { }
            || colon + 1U + length >= rest.size()
            || rest[colon + 1U + length] != ';') {
            return std::nullopt;
        }
        values.emplace_back(rest.substr(colon + 1U, length));
        rest.remove_prefix(colon + 2U + length);
    }
    return values;
}

std::optional<std::vector<std::int64_t>>
SpecializedHirUnit::systemverilog_array_actual(
    const DeclarationId declaration) const
{
    const auto elements = systemverilog_array_elements(declaration);
    if (!elements) {
        return std::nullopt;
    }
    std::vector<std::int64_t> values;
    values.reserve(elements->size());
    for (const auto& text : *elements) {
        std::int64_t value { };
        const auto parsed = std::from_chars(
            text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc { }
            || parsed.ptr != text.data() + text.size()) {
            return std::nullopt;
        }
        values.push_back(value);
    }
    return values;
}

std::optional<std::string>
SpecializedHirUnit::evaluate_string_expression(
    const ExpressionId expression) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_string(expression);
}

std::optional<double> SpecializedHirUnit::evaluate_vhdl_real_expression(
    const ExpressionId expression) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_vhdl_real(expression);
}

std::optional<std::string>
SpecializedHirUnit::evaluate_string_declaration(
    const DeclarationId declaration) const
{
    HirIntegralEvaluator evaluator {
        *this, nullptr, "FSIM-ELAB-SVCONST-002", "constant evaluation",
        nullptr, initializer_memo_context_
    };
    return evaluator.evaluate_string_declaration(declaration);
}

std::optional<std::string>
SpecializedHirUnit::vhdl_declaration_identity(
    const DeclarationId declaration) const
{
    std::set<DeclarationId> active;
    auto identity = semantic::vhdl_declaration_identity(
        *design_, declaration, this, active);
    return identity.empty()
        ? std::optional<std::string> { }
        : std::optional<std::string> { std::move(identity) };
}

std::vector<UnitId>
SpecializedHirUnit::vhdl_declaration_dependency_units(
    const DeclarationId declaration) const
{
    std::set<UnitId> units;
    std::set<DeclarationId> visited;
    const auto add_matching_package_units = [&](
                                                const std::string_view library,
                                                const std::string_view name) {
        // BD2 E1 R1b: the units of that name (hub index, ignoring case).
        const auto is_named_unit = [&](const vhdl::Unit& candidate) {
            return candidate.kind == vhdl::UnitKind::package
                && support::equal_ignoring_ascii_case(
                    normalized_library(candidate.library),
                    normalized_library(library))
                && support::equal_ignoring_ascii_case(candidate.name, name);
        };
        const auto matched = checked_find(
            "compiled_design_specialization.cpp:"
            "vhdl_declaration_dependency_units: package units",
            [&] {
                std::vector<UnitId> found;
                const auto package_units = design_->vhdl_units();
                for (const auto position :
                    design_->vhdl_units_named_ignoring_case(name)) {
                    if (is_named_unit(package_units[position])) {
                        found.push_back(package_units[position].id);
                    }
                }
                return found;
            },
            [&] {
                std::vector<UnitId> found;
                for (const auto& candidate : design_->vhdl_units()) {
                    if (is_named_unit(candidate)) {
                        found.push_back(candidate.id);
                    }
                }
                return found;
            });
        units.insert(matched.begin(), matched.end());
    };
    std::function<void(DeclarationId)> visit;
    std::function<void(const vhdl::SubtypeIndication&)> visit_subtype;
    visit_subtype = [&](const vhdl::SubtypeIndication& subtype) {
        if (subtype.type_mark.target.valid()) {
            const auto type = find_type(subtype.type_mark.target);
            if (type && type->vhdl != nullptr) {
                visit(type->vhdl->declaration);
            }
        }
        if (subtype.resolution_function.selected) {
            visit(*subtype.resolution_function.selected);
        }
    };
    visit = [&](const DeclarationId current) {
        if (!visited.insert(current).second) {
            return;
        }
        const auto view = find_declaration(current);
        if (!view || view->vhdl == nullptr) {
            return;
        }
        const auto& record = *view->vhdl;
        if (record.scope.valid()
            && record.scope.value() < design_->semantics.scopes().size()) {
            const auto owner_id
                = design_->semantics.scopes()[record.scope.value()].unit;
            const auto owner = design_->find_unit(owner_id);
            // The declaration identity and hierarchy provenance already
            // retain a local callable's physical source. Treating its entire
            // architecture as a dependency would also retain every unrelated
            // context import. Package members, by contrast, depend on the
            // matching declaration/body pair.
            if (owner && owner->vhdl != nullptr
                && owner->vhdl->kind == vhdl::UnitKind::package) {
                add_matching_package_units(
                    owner->vhdl->library, owner->vhdl->name);
            }
        }
        if (record.completion) {
            visit(*record.completion);
        }
        if (record.subtype) {
            visit_subtype(*record.subtype);
        }
        if (record.default_type) {
            visit_subtype(*record.default_type);
        }
        if (record.callable) {
            if (record.callable->return_type) {
                visit_subtype(*record.callable->return_type);
            }
            for (const auto formal : record.callable->formals) {
                visit(formal);
            }
        }
        if (record.package) {
            const auto& package = *record.package;
            if (package.template_name.selected) {
                visit(*package.template_name.selected);
            }
            auto target = std::string_view {
                package.template_name.canonical.empty()
                    ? package.template_name.spelling
                    : package.template_name.canonical };
            auto library = std::string_view { "work" };
            auto name = target;
            if (const auto separator = target.rfind('.');
                separator != std::string_view::npos) {
                library = target.substr(0U, separator);
                name = target.substr(separator + 1U);
            }
            add_matching_package_units(library, name);
            for (const auto& association : package.generic_map) {
                if (!association.expression) {
                    continue;
                }
                const auto expression
                    = find_expression(*association.expression);
                if (expression && expression->vhdl != nullptr
                    && expression->vhdl->referenced_name
                    && expression->vhdl->referenced_name->selected) {
                    visit(
                        *expression->vhdl->referenced_name->selected);
                }
            }
        }
        if (!record.nested_scope) {
            return;
        }
        // BD2 E1 R1: the expressions whose scope is the nested scope or one
        // of its descendants, from the per-scope expression index and the
        // scope children (the order does not matter: the visit is a
        // closure over sets).
        const auto scope_within = [&](ScopeId scope, const ScopeId owner) {
            std::set<ScopeId> visited_scopes;
            while (scope.valid()
                && scope.value() < design_->semantics.scopes().size()
                && visited_scopes.insert(scope).second) {
                if (scope == owner) {
                    return true;
                }
                const auto parent
                    = design_->semantics.scopes()[scope.value()].parent;
                if (!parent) {
                    break;
                }
                scope = *parent;
            }
            return false;
        };
        const auto nested_expressions = checked_find(
            "compiled_design_specialization.cpp:"
            "vhdl_declaration_dependency_units: nested-scope expressions",
            [&] {
                std::vector<const vhdl::Expression*> found;
                std::set<ScopeId> seen_scopes;
                std::vector<ScopeId> pending { *record.nested_scope };
                while (!pending.empty()) {
                    const auto scope_now = pending.back();
                    pending.pop_back();
                    if (!scope_now.valid()
                        || scope_now.value()
                            >= design_->semantics.scopes().size()
                        || !seen_scopes.insert(scope_now).second) {
                        continue;
                    }
                    for (const auto position :
                        design_->vhdl_expressions_in_scope(scope_now)) {
                        found.push_back(
                            &design_->vhdl_hir.expressions()[position]);
                    }
                    for (const auto child :
                        design_->scope_children(scope_now)) {
                        pending.push_back(child);
                    }
                }
                return found;
            },
            [&] {
                std::vector<const vhdl::Expression*> found;
                for (const auto& expression :
                    design_->vhdl_hir.expressions()) {
                    if (scope_within(expression.scope, *record.nested_scope)) {
                        found.push_back(&expression);
                    }
                }
                return found;
            },
            [](auto indexed, auto scanned) {
                std::ranges::sort(indexed);
                std::ranges::sort(scanned);
                indexed.erase(std::unique(indexed.begin(), indexed.end()),
                    indexed.end());
                return indexed == scanned;
            });
        for (const auto* expression_pointer : nested_expressions) {
            const auto& expression = *expression_pointer;
            for (const auto package : expression.dependencies.packages) {
                units.insert(package);
            }
            for (const auto dependency :
                expression.dependencies.parameters) {
                visit(dependency);
            }
            for (const auto dependency :
                expression.dependencies.generics) {
                visit(dependency);
            }
            for (const auto type_id : expression.dependencies.types) {
                const auto type = find_type(type_id);
                if (type && type->vhdl != nullptr) {
                    visit(type->vhdl->declaration);
                }
            }
        }
    };
    visit(declaration);
    return { units.begin(), units.end() };
}

SpecializedHirUnit SpecializedHirUnit::with_overlay(
    SpecializedHirOverlay overlay) const
{
    const bool replacements_empty
        = systemverilog_declarations_.get().empty()
        && vhdl_declarations_.get().empty()
        && vhdl_parameter_declarations_.get().empty()
        && systemverilog_types_.get().empty() && vhdl_types_.get().empty()
        && systemverilog_expressions_.get().empty()
        && vhdl_expressions_.get().empty()
        && systemverilog_statements_.get().empty()
        && vhdl_statements_.get().empty()
        && systemverilog_processes_.get().empty()
        && vhdl_processes_.get().empty()
        && systemverilog_instances_.get().empty()
        && vhdl_instances_.get().empty();
    auto result = SpecializedHirUnit {
        *design_, std::move(overlay), replacement_units_,
        validated_lookup_indexes_,
        replacements_empty ? initializer_memo_context_
                           : std::shared_ptr<
                                 detail::VhdlInitializerMemoContext> { }
    };
    result.systemverilog_declarations_ = systemverilog_declarations_;
    result.renames_systemverilog_declarations_
        = renames_systemverilog_declarations_;
    result.vhdl_declarations_ = vhdl_declarations_;
    result.vhdl_parameter_declarations_ = vhdl_parameter_declarations_;
    result.systemverilog_types_ = systemverilog_types_;
    result.vhdl_types_ = vhdl_types_;
    result.systemverilog_expressions_ = systemverilog_expressions_;
    result.vhdl_expressions_ = vhdl_expressions_;
    result.systemverilog_statements_ = systemverilog_statements_;
    result.vhdl_statements_ = vhdl_statements_;
    result.systemverilog_processes_ = systemverilog_processes_;
    result.vhdl_processes_ = vhdl_processes_;
    result.systemverilog_instances_ = systemverilog_instances_;
    result.vhdl_instances_ = vhdl_instances_;
    // A family member's derivative with the same overlay up to the generate
    // parameters' values stays in the family.
    if (iteration_family_memo_ != nullptr
        && result.specialization_.unit == specialization_.unit
        && result.specialization_.scope == specialization_.scope
        && result.specialization_.language == specialization_.language
        && result.specialization_.actual_identities
            == specialization_.actual_identities
        && result.specialization_.residual_expressions
            == specialization_.residual_expressions
        && result.specialization_.dependent_generates
            == specialization_.dependent_generates
        && std::ranges::equal(result.specialization_.hierarchy_identities,
            specialization_.hierarchy_identities, std::ranges::equal_to { },
            &SpecializedHirNamedIdentity::name,
            &SpecializedHirNamedIdentity::name)
        && result.selected_generates_ == selected_generates_) {
        result.iteration_family_memo_ = iteration_family_memo_;
    }
    return result;
}

SpecializedHirUnit SpecializedHirUnit::with_hierarchy_identities(
    const std::span<const SpecializedHirNamedIdentity> identities) const
{
    auto overlay = specialization_;
    overlay.hierarchy_identities.assign(
        identities.begin(), identities.end());
    auto result = with_overlay(std::move(overlay));
    // The iterations derived from this unit (or from its own iteration
    // family) with the same generate parameters form one family.
    std::vector<std::string> names;
    names.reserve(identities.size());
    for (const auto& identity : identities) {
        names.push_back(identity.name);
    }
    auto& owner = iteration_family_memo_ != nullptr
        ? *iteration_family_memo_
        : resolution_memo();
    detail::SharedCacheLock lock { owner.mutex };
    auto& family = owner.iteration_families[std::move(names)];
    if (family == nullptr) {
        family = std::make_shared<detail::ResolutionMemo>();
    }
    result.iteration_family_memo_ = family;
    return result;
}

SpecializedHirUnit SpecializedHirUnit::with_local_actual_identities(
    const std::span<const SpecializedHirActualIdentity> actuals) const
{
    auto overlay = specialization_;
    for (const auto& actual : actuals) {
        overlay.actual_identities.set(actual);
    }
    auto result = with_overlay(std::move(overlay));
    // The local generics (a component's, a block's; 6.5.6.1, 11.2) are
    // substituted like the entity's (C4: no binding frames).
    if (const auto unit = design_->find_unit(specialization_.unit); unit && unit->vhdl != nullptr) {
        substitute_vhdl_interface_actuals(result, replacement_units_, actuals);
    }
    return result;
}

namespace detail {

struct ClassScopeUnits {
    /// Held (SharedCacheLock) for each lookup and insert, never while a
    /// unit is derived.
    mutable std::mutex mutex;
    struct Entry {
        std::vector<SpecializedHirActualIdentity> actuals;
        std::shared_ptr<const SpecializedHirUnit> unit;
    };
    /// By a hash of the actuals; equal actuals share one entry.
    std::unordered_map<std::size_t, std::vector<Entry>> units;
};

} // namespace detail

std::shared_ptr<const SpecializedHirUnit>
SpecializedHirUnit::with_class_scope_actuals(
    const std::span<const SpecializedHirActualIdentity> actuals) const
{
    std::size_t key = actuals.size();
    const auto mix = [&](const std::size_t value) {
        key = key * 1099511628211U + value;
    };
    for (const auto& actual : actuals) {
        mix(actual.declaration.value());
        mix(std::hash<std::string_view> { }(actual.identity));
        mix(actual.actual_expression ? actual.actual_expression->value() + 1U
                                     : 0U);
        if (actual.systemverilog_type) {
            mix(actual.systemverilog_type->target.target.value() + 1U);
            mix(std::hash<std::string_view> { }(
                actual.systemverilog_type->target.spelling));
        }
    }
    std::shared_ptr<detail::ClassScopeUnits> memo;
    {
        auto& slot = class_scope_units_.get();
        detail::SharedCacheLock lock { detail::shared_cache_creation_mutex() };
        if (!slot) {
            slot = std::make_shared<detail::ClassScopeUnits>();
        }
        memo = slot;
    }
    const auto find = [&]() -> std::shared_ptr<const SpecializedHirUnit> {
        const auto found = memo->units.find(key);
        if (found == memo->units.end()) {
            return nullptr;
        }
        for (const auto& entry : found->second) {
            if (std::ranges::equal(entry.actuals, actuals)) {
                return entry.unit;
            }
        }
        return nullptr;
    };
    {
        detail::SharedCacheLock lock { memo->mutex };
        if (auto unit = find()) {
            return unit;
        }
    }
    auto derived = std::make_shared<const SpecializedHirUnit>(
        with_local_actual_identities(actuals));
    detail::SharedCacheLock lock { memo->mutex };
    if (auto unit = find()) {
        return unit;
    }
    memo->units[key].push_back(
        { { actuals.begin(), actuals.end() }, derived });
    return derived;
}

std::optional<SpecializedHirUnit> SpecializedHirUnit::with_parameter_bindings(
    const std::span<const SpecializedHirParameterBinding> bindings) const
{
    // The specialization channel records each refusal with its reason and
    // each derived unit with the formals it fixes.
    const bool traced = support::trace_enabled(support::TraceChannel::specialization);
    const auto formal_location = [&](const DeclarationId formal) {
        const auto view = design_->find_declaration(formal);
        return trace_location(design_->semantics,
            view && view->vhdl != nullptr ? view->vhdl->source : SourceSpanId { });
    };
    const auto refuse = [&](const std::string_view reason,
                            const std::optional<DeclarationId> formal
                            = std::nullopt) -> std::optional<SpecializedHirUnit> {
        if (traced) {
            support::trace(support::TraceChannel::specialization,
                formal ? formal_location(*formal) : support::TraceLocation { },
                "refused a derived parameter specialization of '"
                    + traced_unit_name(*design_, specialization_.unit) + "' ("
                    + std::to_string(bindings.size()) + " bindings)"
                    + (formal ? " at formal '" + traced_declaration_name(*design_, *formal) + "'"
                              : std::string { })
                    + ": " + std::string { reason });
        }
        return std::nullopt;
    };
    if (specialization_.language != Language::vhdl || bindings.empty()) {
        return refuse(bindings.empty() ? "no bindings" : "the unit is not VHDL");
    }
    // One binding per formal: a formal is fixed once.
    std::vector<DeclarationId> formals;
    formals.reserve(bindings.size());
    for (const auto& binding : bindings) {
        formals.push_back(binding.formal);
    }
    std::ranges::sort(formals);
    if (const auto twice = std::ranges::adjacent_find(formals); twice != formals.end()) {
        return refuse("a formal is bound twice", *twice);
    }
    std::vector<vhdl::Declaration> records;
    std::vector<SpecializedHirActualIdentity> values;
    for (const auto& binding : bindings) {
        if ((!binding.value && !binding.subtype)
            || !vhdl_callable_formal(*design_, binding.formal)) {
            return refuse(!binding.value && !binding.subtype
                    ? "a binding fixes nothing"
                    : "not a formal of a callable",
                binding.formal);
        }
        // Never fixed twice: the base of a derivation is the root unit or
        // the lexical parent's derived unit, which fix other formals.
        if (find_parameter_declaration(
                vhdl_parameter_declarations_.get(), binding.formal)
            != nullptr) {
            return refuse("the base unit already fixes the formal", binding.formal);
        }
        const auto original = design_->find_declaration(binding.formal);
        // This unit's view: a replacement of it keeps its scope, source and
        // origin, and an interface actual it substituted stays.
        const auto current = find_declaration(binding.formal);
        if (!original || original->vhdl == nullptr || !current
            || current->vhdl == nullptr
            || current->vhdl->scope != original->vhdl->scope
            || current->vhdl->source != original->vhdl->source
            || current->vhdl->origin != original->vhdl->origin) {
            return refuse("the unit's view of the formal is a substituted declaration",
                binding.formal);
        }
        if (binding.value) {
            // Only a constant formal (mode in) keeps one value through the
            // activation (IEEE 1076-2008 6.5.2, 4.2.2.2).
            if (current->vhdl->object_class != vhdl::ObjectClass::constant
                || specialization_.actual_identities.find(binding.formal)
                    != nullptr) {
                return refuse(current->vhdl->object_class != vhdl::ObjectClass::constant
                        ? "a value for a formal not of the constant class"
                        : "the formal already has an actual identity",
                    binding.formal);
            }
            SpecializedHirActualIdentity identity;
            identity.declaration = binding.formal;
            identity.identity = std::to_string(*binding.value);
            identity.parameter_value = true;
            values.push_back(std::move(identity));
        }
        if (binding.subtype) {
            // The formal takes index ranges and element constraints from
            // its actual, never another type (5.3.2.2 e) 3)).
            // The same mark: the type and the written mark's denotation
            // analysis stored (12.3; gate BD2 K3), never its spelling.
            const auto& declared = current->vhdl->subtype;
            const auto& given = *binding.subtype;
            if (!declared
                || given.type_mark.target != declared->type_mark.target
                || given.provided_type != declared->provided_type
                || given.written_type_mark.has_value()
                    != declared->written_type_mark.has_value()
                || (given.written_type_mark
                    && (given.written_type_mark->selected
                            != declared->written_type_mark->selected
                        || given.written_type_mark->standard
                            != declared->written_type_mark->standard))) {
                return refuse("the subtype's type mark is not the formal's", binding.formal);
            }
            auto record = *current->vhdl;
            record.subtype = *binding.subtype;
            if (!insert_replacement(records, std::move(record))) {
                return refuse("the subtype replacement was not inserted", binding.formal);
            }
        }
    }
    // Copy, do not reconstruct: generate selection and the instance tables
    // stay as they are (no generate condition can name a formal), and the
    // replacement records stay shared.
    auto result = *this;
    // Constant tables an elaboration client keeps per exact overlay
    // (src/elaboration/specialization_cache.hpp) and the resolutions and
    // values of this unit may read the formals: the derived unit starts
    // its own. The initializer memo context is design-wide and keys pure
    // package calls by their arguments alone, which a fixed formal read
    // up-level from a nested callable would escape. Operator selections
    // depend only on types, which the bindings keep.
    result.client_cache_.detach();
    result.resolution_memo_.detach();
    result.class_scope_units_.detach();
    result.iteration_family_memo_.reset();
    result.initializer_memo_context_.reset();
    if (!records.empty()) {
        auto& layer = result.vhdl_parameter_declarations_.mutate();
        for (auto& record : records) {
            const auto formal = record.id;
            if (!insert_replacement(layer, std::move(record))) {
                return refuse("the parameter layer already holds the formal", formal);
            }
        }
    }
    if (traced) {
        std::string fixed;
        for (const auto& binding : bindings) {
            const auto at = formal_location(binding.formal);
            fixed += (fixed.empty() ? "" : ", ")
                + traced_declaration_name(*design_, binding.formal) + " (line "
                + std::to_string(at.line) + ")"
                + (binding.value ? "=" + std::to_string(*binding.value) : std::string { })
                + (binding.subtype ? std::string { " (subtype)" } : std::string { });
        }
        support::trace(support::TraceChannel::specialization,
            formal_location(bindings.front().formal),
            "derived a parameter specialization of '"
                + traced_unit_name(*design_, specialization_.unit) + "' fixing "
                + std::to_string(bindings.size()) + " formals: " + fixed);
    }
    for (auto& value : values) {
        result.specialization_.actual_identities.push_back(std::move(value));
    }
    return result;
}

std::span<const DeclarationId>
SpecializedHirUnit::selected_generates() const noexcept
{
    return selected_generates_;
}

std::span<const DeclarationId>
SpecializedHirUnit::unselected_generates() const noexcept
{
    return unselected_generates_;
}

bool SpecializedHirUnit::select_generate(
    const DeclarationId declaration)
{
    if (!declaration_belongs_to(
            *design_, declaration, specialization_.unit)
        && std::ranges::none_of(
            replacement_units_, [&](const UnitId unit) {
                return declaration_belongs_to(
                    *design_, declaration, unit);
            })) {
        return false;
    }
    if (!is_generate_declaration(*design_, specialization_.language,
            replacement_units_, declaration)) {
        return false;
    }
    const auto found = std::ranges::lower_bound(
        selected_generates_, declaration);
    if (found != selected_generates_.end() && *found == declaration) {
        return false;
    }
    selected_generates_.insert(found, declaration);
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    const auto generated = generate_instance_ids(declaration);
    selected_generate_instance_ids_.insert(
        selected_generate_instance_ids_.end(),
        generated.begin(), generated.end());
    canonicalize(selected_generate_instance_ids_);
    active_instance_ids_.insert(active_instance_ids_.end(),
        generated.begin(), generated.end());
    canonicalize(active_instance_ids_);
    return true;
}

bool SpecializedHirUnit::replace(sv::Declaration replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language == Language::vhdl) {
        return false;
    }
    const auto original = design_->find_declaration(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->systemverilog,
            design_->semantics.declarations())) {
        return false;
    }
    const bool renamed = replacement.name != original->systemverilog->name;
    if (!insert_replacement(
            systemverilog_declarations_.mutate(), std::move(replacement))) {
        return false;
    }
    renames_systemverilog_declarations_
        = renames_systemverilog_declarations_ || renamed;
    return true;
}

bool SpecializedHirUnit::replace(vhdl::Declaration replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language != Language::vhdl) {
        return false;
    }
    const auto original = design_->find_declaration(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->vhdl,
            design_->semantics.declarations())) {
        return false;
    }
    // The parameter layer would shadow the record (find_declaration).
    if (find_parameter_declaration(
            vhdl_parameter_declarations_.get(), replacement.id)
        != nullptr) {
        return false;
    }
    upsert_replacement(vhdl_declarations_.mutate(), std::move(replacement));
    return true;
}

bool SpecializedHirUnit::replace(sv::TypeDefinition replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language == Language::vhdl) {
        return false;
    }
    const auto original = design_->find_type(replacement.id);
    if (!original || !valid_type_replacement(*design_,
            replacement_units_, replacement, original->systemverilog)) {
        return false;
    }
    return insert_replacement(
        systemverilog_types_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(vhdl::TypeDefinition replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language != Language::vhdl) {
        return false;
    }
    const auto original = design_->find_type(replacement.id);
    if (!original || !valid_type_replacement(*design_,
            replacement_units_, replacement, original->vhdl)) {
        return false;
    }
    return insert_replacement(vhdl_types_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(sv::Expression replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language == Language::vhdl) {
        return false;
    }
    const auto original = design_->find_expression(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->systemverilog,
            design_->semantics.expression_identities())) {
        return false;
    }
    return insert_replacement(
        systemverilog_expressions_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(vhdl::Expression replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language != Language::vhdl) {
        return false;
    }
    const auto original = design_->find_expression(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->vhdl,
            design_->semantics.expression_identities())) {
        return false;
    }
    return insert_replacement(
        vhdl_expressions_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(sv::Statement replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language == Language::vhdl) {
        return false;
    }
    const auto original = design_->find_statement(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->systemverilog,
            design_->semantics.statement_identities())) {
        return false;
    }
    return insert_replacement(
        systemverilog_statements_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(vhdl::Statement replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language != Language::vhdl) {
        return false;
    }
    const auto original = design_->find_statement(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->vhdl,
            design_->semantics.statement_identities())) {
        return false;
    }
    return insert_replacement(
        vhdl_statements_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(sv::Process replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language == Language::vhdl) {
        return false;
    }
    const auto original = design_->find_process(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->systemverilog,
            design_->semantics.process_identities())) {
        return false;
    }
    return insert_replacement(
        systemverilog_processes_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(vhdl::Process replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language != Language::vhdl) {
        return false;
    }
    const auto original = design_->find_process(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->vhdl,
            design_->semantics.process_identities())) {
        return false;
    }
    return insert_replacement(
        vhdl_processes_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(sv::Instance replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language == Language::vhdl) {
        return false;
    }
    const auto original = design_->find_instance(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->systemverilog,
            design_->semantics.instances())) {
        return false;
    }
    return insert_replacement(
        systemverilog_instances_.mutate(), std::move(replacement));
}

bool SpecializedHirUnit::replace(vhdl::Instance replacement)
{
    client_cache_.detach();
    vhdl_operator_selections_.detach();
    resolution_memo_.detach();
    class_scope_units_.detach();
    iteration_family_memo_.reset();
    if (specialization_.language != Language::vhdl) {
        return false;
    }
    const auto original = design_->find_instance(replacement.id);
    if (!original || !valid_scoped_replacement(*design_,
            replacement_units_, replacement, original->vhdl,
            design_->semantics.instances())) {
        return false;
    }
    return insert_replacement(
        vhdl_instances_.mutate(), std::move(replacement));
}

std::optional<CompiledDeclarationView>
SpecializedHirUnit::find_declaration(const DeclarationId id) const noexcept
{
    if (specialization_.language == Language::system_verilog) {
        if (const auto* replacement = find_replacement(
                systemverilog_declarations_.get(), id)) {
            return CompiledDeclarationView { replacement, nullptr };
        }
    } else {
        // A derived parameter specialization's formals shadow the records
        // of the unit it was derived from.
        if (const auto* parameter = find_parameter_declaration(
                vhdl_parameter_declarations_.get(), id)) {
            return CompiledDeclarationView { nullptr, parameter };
        }
        if (const auto* replacement = find_replacement(
                vhdl_declarations_.get(), id)) {
            return CompiledDeclarationView { nullptr, replacement };
        }
    }
    // The design's record lookups are current after any in-place HIR
    // change (positions catch up, gate BD2 E1): no whole-index currency
    // check per lookup (V8: it was a third of a mixed VHDL compile).
    return design_->find_declaration(id);
}

std::optional<CompiledTypeView>
SpecializedHirUnit::find_type(const TypeId id) const noexcept
{
    if (specialization_.language == Language::system_verilog) {
        if (const auto* replacement = find_replacement(
                systemverilog_types_.get(), id)) {
            return CompiledTypeView { replacement, nullptr };
        }
    } else {
        if (const auto* replacement
            = find_replacement(vhdl_types_.get(), id)) {
            return CompiledTypeView { nullptr, replacement };
        }
    }
    return design_->find_type(id);
}

std::optional<CompiledExpressionView>
SpecializedHirUnit::find_expression(const ExpressionId id) const noexcept
{
    if (specialization_.language == Language::system_verilog) {
        if (const auto* replacement = find_replacement(
                systemverilog_expressions_.get(), id)) {
            return CompiledExpressionView { replacement, nullptr };
        }
        // A dependent member selection or method call denotes what its
        // receiver's type in this unit selects (IEEE 1800-2023 8.25).
        const auto original = design_->find_expression(id);
        if (original && original->systemverilog != nullptr
            && support::sv_dependent_member(original->systemverilog->marker)) {
            if (const auto* bound
                = bound_dependent_select(*original->systemverilog)) {
                return CompiledExpressionView { bound, nullptr };
            }
        }
        return original;
    } else {
        if (const auto* replacement = find_replacement(
                vhdl_expressions_.get(), id)) {
            return CompiledExpressionView { nullptr, replacement };
        }
    }
    return design_->find_expression(id);
}

const sv::Expression* SpecializedHirUnit::bound_dependent_select(
    const sv::Expression& record) const
{
    auto& memo = resolution_memo();
    {
        detail::SharedCacheLock lock { memo.mutex };
        if (const auto found = memo.dependent_selects.find(record.id.value());
            found != memo.dependent_selects.end()) {
            return found->second.get();
        }
    }
    // Computed without the lock: binding types the receiver, which may
    // bind another selection of this unit.
    std::string reason;
    auto bound = bind_systemverilog_dependent_select(*this, record, &reason);
    if (!bound && support::trace_enabled(support::TraceChannel::sv_class_scope)) {
        support::trace(support::TraceChannel::sv_class_scope,
            "dependent select " + std::to_string(record.id.value()) + " ."
                + record.marker_argument + " unbound in unit "
                + std::to_string(reinterpret_cast<std::uintptr_t>(this))
                + ": " + reason);
    }
    std::unique_ptr<const sv::Expression> held = bound
        ? std::make_unique<const sv::Expression>(std::move(*bound))
        : nullptr;
    detail::SharedCacheLock lock { memo.mutex };
    const auto [entry, inserted] = memo.dependent_selects.try_emplace(
        record.id.value(), std::move(held));
    return entry->second.get();
}

const sv::Statement* SpecializedHirUnit::bound_dependent_task(
    const sv::Statement& record) const
{
    auto& memo = resolution_memo();
    {
        detail::SharedCacheLock lock { memo.mutex };
        if (const auto found = memo.dependent_tasks.find(record.id.value());
            found != memo.dependent_tasks.end()) {
            return found->second.get();
        }
    }
    // Computed without the lock, as bound_dependent_select is.
    std::string reason;
    auto bound = bind_systemverilog_dependent_task(*this, record, &reason);
    if (!bound && support::trace_enabled(support::TraceChannel::sv_class_scope)) {
        support::trace(support::TraceChannel::sv_class_scope,
            "dependent task " + std::to_string(record.id.value()) + " ."
                + record.task_marker_argument + " unbound in unit "
                + std::to_string(reinterpret_cast<std::uintptr_t>(this))
                + ": " + reason);
    }
    std::unique_ptr<const sv::Statement> held = bound
        ? std::make_unique<const sv::Statement>(std::move(*bound))
        : nullptr;
    detail::SharedCacheLock lock { memo.mutex };
    const auto [entry, inserted] = memo.dependent_tasks.try_emplace(
        record.id.value(), std::move(held));
    return entry->second.get();
}

std::optional<CompiledStatementView>
SpecializedHirUnit::find_statement(const StatementId id) const noexcept
{
    if (specialization_.language == Language::system_verilog) {
        if (const auto* replacement = find_replacement(
                systemverilog_statements_.get(), id)) {
            return CompiledStatementView { replacement, nullptr };
        }
        // A dependent method call statement denotes what its receiver's
        // type in this unit selects (IEEE 1800-2023 8.25).
        const auto original = design_->find_statement(id);
        if (original && original->systemverilog != nullptr
            && original->systemverilog->task_marker
                == support::ExpressionMarker::sv_dependent_method) {
            if (const auto* bound
                = bound_dependent_task(*original->systemverilog)) {
                return CompiledStatementView { bound, nullptr };
            }
        }
        return original;
    } else {
        if (const auto* replacement = find_replacement(
                vhdl_statements_.get(), id)) {
            return CompiledStatementView { nullptr, replacement };
        }
    }
    return design_->find_statement(id);
}

std::optional<CompiledProcessView>
SpecializedHirUnit::find_process(const ProcessId id) const noexcept
{
    if (specialization_.language == Language::system_verilog) {
        if (const auto* replacement = find_replacement(
                systemverilog_processes_.get(), id)) {
            return CompiledProcessView { replacement, nullptr };
        }
    } else {
        if (const auto* replacement = find_replacement(
                vhdl_processes_.get(), id)) {
            return CompiledProcessView { nullptr, replacement };
        }
    }
    return design_->find_process(id);
}

std::optional<CompiledInstanceView>
SpecializedHirUnit::find_instance(const InstanceId id) const noexcept
{
    if (!std::ranges::binary_search(instance_ids_, id)) {
        return std::nullopt;
    }
    if (specialization_.language == Language::system_verilog) {
        if (const auto* replacement = find_replacement(
                systemverilog_instances_.get(), id)) {
            return CompiledInstanceView { replacement, nullptr };
        }
    } else {
        if (const auto* replacement = find_replacement(
                vhdl_instances_.get(), id)) {
            return CompiledInstanceView { nullptr, replacement };
        }
    }
    return design_->find_instance(id);
}

std::optional<CompiledInstanceView>
SpecializedHirUnit::find_instance(const ScopeId scope,
    const std::string_view name) const noexcept
{
    for (const auto id : instance_ids_) {
        const auto view = find_instance(id);
        if (!view) {
            continue;
        }
        if (view->systemverilog != nullptr
            && view->systemverilog->scope == scope
            && view->systemverilog->name == name) {
            return view;
        }
        if (view->vhdl != nullptr && view->vhdl->scope == scope
            && support::equal_ignoring_ascii_case(view->vhdl->name, name)) {
            return view;
        }
    }
    return std::nullopt;
}

std::span<const InstanceId>
SpecializedHirUnit::instance_ids() const noexcept
{
    return instance_ids_;
}

std::vector<CompiledInstanceView> SpecializedHirUnit::instances() const
{
    std::vector<CompiledInstanceView> result;
    result.reserve(instance_ids_.size());
    for (const auto id : instance_ids_) {
        if (const auto view = find_instance(id)) {
            result.push_back(*view);
        }
    }
    return result;
}

std::span<const InstanceId>
SpecializedHirUnit::active_instance_ids() const noexcept
{
    return active_instance_ids_;
}

std::vector<CompiledInstanceView>
SpecializedHirUnit::active_instances() const
{
    std::vector<CompiledInstanceView> result;
    result.reserve(active_instance_ids_.size());
    for (const auto id : active_instance_ids_) {
        if (const auto view = find_instance(id)) {
            result.push_back(*view);
        }
    }
    return result;
}

std::span<const InstanceId>
SpecializedHirUnit::generate_instance_ids(
    const DeclarationId declaration) const noexcept
{
    const auto found = std::ranges::lower_bound(generate_instances_,
        declaration, { }, &GenerateInstances::declaration);
    if (found == generate_instances_.end()
        || found->declaration != declaration) {
        return { };
    }
    return found->instances;
}

std::span<const InstanceId>
SpecializedHirUnit::selected_generate_instance_ids() const noexcept
{
    return selected_generate_instance_ids_;
}

std::vector<CompiledInstanceView>
SpecializedHirUnit::generate_instances(
    const DeclarationId declaration) const
{
    std::vector<CompiledInstanceView> result;
    const auto ids = generate_instance_ids(declaration);
    result.reserve(ids.size());
    for (const auto id : ids) {
        if (const auto view = find_instance(id)) {
            result.push_back(*view);
        }
    }
    return result;
}

std::vector<CompiledInstanceView>
SpecializedHirUnit::selected_generate_instances() const
{
    std::vector<CompiledInstanceView> result;
    result.reserve(selected_generate_instance_ids_.size());
    for (const auto id : selected_generate_instance_ids_) {
        if (const auto view = find_instance(id)) {
            result.push_back(*view);
        }
    }
    return result;
}

std::span<const sv::Declaration>
SpecializedHirUnit::systemverilog_declarations() const noexcept
{
    return systemverilog_declarations_.get();
}

std::span<const vhdl::Declaration>
SpecializedHirUnit::vhdl_declarations() const noexcept
{
    return vhdl_declarations_.get();
}

std::span<const vhdl::Declaration>
SpecializedHirUnit::vhdl_parameter_declarations() const noexcept
{
    return vhdl_parameter_declarations_.get();
}

std::span<const sv::TypeDefinition>
SpecializedHirUnit::systemverilog_types() const noexcept
{
    return systemverilog_types_.get();
}

std::span<const vhdl::TypeDefinition>
SpecializedHirUnit::vhdl_types() const noexcept
{
    return vhdl_types_.get();
}

std::span<const sv::Expression>
SpecializedHirUnit::systemverilog_expressions() const noexcept
{
    return systemverilog_expressions_.get();
}

std::span<const vhdl::Expression>
SpecializedHirUnit::vhdl_expressions() const noexcept
{
    return vhdl_expressions_.get();
}

std::span<const sv::Statement>
SpecializedHirUnit::systemverilog_statements() const noexcept
{
    return systemverilog_statements_.get();
}

std::span<const vhdl::Statement>
SpecializedHirUnit::vhdl_statements() const noexcept
{
    return vhdl_statements_.get();
}

std::span<const sv::Process>
SpecializedHirUnit::systemverilog_processes() const noexcept
{
    return systemverilog_processes_.get();
}

std::span<const vhdl::Process>
SpecializedHirUnit::vhdl_processes() const noexcept
{
    return vhdl_processes_.get();
}

std::span<const sv::Instance>
SpecializedHirUnit::systemverilog_instances() const noexcept
{
    return systemverilog_instances_.get();
}

std::span<const vhdl::Instance>
SpecializedHirUnit::vhdl_instances() const noexcept
{
    return vhdl_instances_.get();
}

std::optional<SpecializedHirUnit> make_specialized_hir_unit(
    const CompiledDesign& design, const UnitId selected_unit,
    const std::span<const SpecializedHirActualIdentity> actuals)
{
    return working_specialization(design,
        make_specialized_hir_overlay(
            design, selected_unit, actuals), false, { });
}

std::optional<SpecializedHirUnit> make_specialized_hir_unit(
    const CompiledDesign& design, const UnitId selected_unit,
    const std::span<const SpecializedHirNamedIdentity> canonical_actuals,
    const std::span<const SpecializedHirNamedIdentity> fallback_actuals)
{
    return working_specialization(design,
        make_specialized_hir_overlay(design, selected_unit,
            canonical_actuals, fallback_actuals), false, { });
}

std::optional<SpecializedHirUnit> make_specialized_hir_unit(
    const ValidatedCompiledDesign& validated,
    const UnitId selected_unit,
    const std::span<const SpecializedHirActualIdentity> actuals)
{
    const auto& design = validated.design();
    return working_specialization(design,
        make_specialized_hir_overlay_from_validated_design(
            design, selected_unit, actuals), true,
        validated.initializer_memo_context());
}

std::optional<SpecializedHirUnit> make_specialized_hir_unit(
    const ValidatedCompiledDesign& validated,
    const UnitId selected_unit,
    const std::span<const SpecializedHirNamedIdentity> canonical_actuals,
    const std::span<const SpecializedHirNamedIdentity> fallback_actuals)
{
    const auto& design = validated.design();
    const auto selected = design.find_unit(selected_unit);
    if (!selected || selected->identity == nullptr) {
        return std::nullopt;
    }
    std::vector<SpecializedHirActualIdentity> actuals;
    std::set<DeclarationId> resolved;
    const auto append = [&](const auto& named_actuals) {
        for (const auto& actual : named_actuals) {
            const auto declaration = find_named_actual(
                design, *selected, actual.name);
            if (!declaration
                || !resolved.insert(*declaration).second) {
                continue;
            }
            actuals.push_back({
                *declaration, actual.identity, std::nullopt });
        }
    };
    append(canonical_actuals);
    append(fallback_actuals);
    return make_specialized_hir_unit(
        validated, selected_unit, actuals);
}

} // namespace fsim::semantic
