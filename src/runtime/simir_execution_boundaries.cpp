// SPDX-License-Identifier: Apache-2.0

#include "fsim/runtime/file_scanning.hpp"
#include "fsim/runtime/foreign_call_process.hpp"
#include "fsim/runtime/scope_randomize.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/string_methods.hpp"
#include "fsim/support/vhdl_tool_identity.hpp"
#include "fsim/support/environment.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "simir_container_ops.hpp"
#include "simir_execution_context.hpp"
#include "simir_execution_shared.hpp"
#include "simir_events.hpp"
#include "simir_internal.hpp"
#include "simir_signal_attributes.hpp"
#include "fsim/runtime/constraint_solver.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/output_format.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/simir_shared_vector.hpp"
#include "simir_process_program.hpp"

#include <deque>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <exception>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include "fsim/runtime/systemverilog_string.hpp"
#include "simir_static_kernel_state.hpp"
#include <bit>
#include <charconv>
#include <numeric>
#include <boost/multiprecision/cpp_int.hpp>


namespace fsim::runtime::simir {
namespace {

// The solver profile of a std::randomize variable: the kind of a built-in
// declared type, the identity and name of a user type.
[[nodiscard]] SystemVerilogConstraintVariableProfile scope_randomize_profile(
    const SystemVerilogConstraintDomainKind kind, const std::size_t width,
    const bool signed_value, const std::string& nominal_type,
    const support::SystemVerilogBuiltinType builtin,
    const std::optional<std::uint32_t> nominal_type_id)
{
    SystemVerilogConstraintVariableProfile result { kind, width, signed_value,
        nominal_type, false, builtin };
    result.nominal_type_id = nominal_type_id;
    return result;
}

// The strings a DPI import gave back for an array actual (an actual of kind
// 5), stored into the array whatever its storage.
void store_dpi_string_array(
    ContainerValue& container, std::vector<std::string> strings)
{
    if (!container.type.sparse) {
        container.string_elements = std::move(strings);
        return;
    }
    ContainerValue image;
    image.type = container.type;
    image.type.sparse = false;
    image.string_elements = std::move(strings);
    store_dense_container_image(container, std::move(image));
}

constexpr std::size_t vhdl_time_record_width = 515U;

struct VhdlCalendarFields {
    std::int64_t microsecond { };
    std::int64_t second { };
    std::int64_t minute { };
    std::int64_t hour { };
    std::int64_t day { };
    std::int64_t month { };
    std::int64_t year { };
    std::int64_t weekday { };
    std::int64_t dayofyear { };
};

[[nodiscard]] std::int64_t known_calendar_member(
    const PackedLogic4& value,
    const std::size_t offset,
    const std::size_t width,
    const char* name)
{
    const auto selected = value.extract_bits(offset, width);
    auto known = selected.known_signed_value();
    if (width != 64U) {
        const auto unsigned_value = selected.known_unsigned_value();
        known = unsigned_value
            ? std::optional<std::int64_t> {
                  static_cast<std::int64_t>(*unsigned_value) }
            : std::nullopt;
    }
    if (!known) {
        throw std::invalid_argument {
            std::string { "STD.ENV TIME_RECORD " } + name
                + " is not a known value"
        };
    }
    return *known;
}

[[nodiscard]] VhdlCalendarFields unpack_calendar(
    const PackedLogic4& value)
{
    if (value.width() != vhdl_time_record_width || value.is_logic9()) {
        throw std::invalid_argument {
            "STD.ENV TIME_RECORD has an invalid packed representation"
        };
    }
    VhdlCalendarFields result {
        known_calendar_member(value, 451U, 64U, "microsecond"),
        known_calendar_member(value, 387U, 64U, "second"),
        known_calendar_member(value, 323U, 64U, "minute"),
        known_calendar_member(value, 259U, 64U, "hour"),
        known_calendar_member(value, 195U, 64U, "day"),
        known_calendar_member(value, 131U, 64U, "month"),
        known_calendar_member(value, 67U, 64U, "year"),
        known_calendar_member(value, 64U, 3U, "weekday"),
        known_calendar_member(value, 0U, 64U, "dayofyear")
    };
    const auto in_range = [](const std::int64_t member,
                              const std::int64_t lower,
                              const std::int64_t upper) {
        return member >= lower && member <= upper;
    };
    if (!in_range(result.microsecond, 0, 999'999)
        || !in_range(result.second, 0, 61)
        || !in_range(result.minute, 0, 59)
        || !in_range(result.hour, 0, 23)
        || !in_range(result.day, 1, 31)
        || !in_range(result.month, 0, 11)
        || !in_range(result.year, 1, 4095)
        || !in_range(result.weekday, 0, 6)
        || !in_range(result.dayofyear, 0, 365)) {
        throw std::invalid_argument {
            "STD.ENV TIME_RECORD contains a field outside its subtype"
        };
    }
    return result;
}

[[nodiscard]] PackedLogic4 pack_calendar(
    const VhdlCalendarFields& value)
{
    PackedLogic4 result(vhdl_time_record_width, Logic4::zero);
    const auto insert = [&](const std::int64_t field,
                            const std::size_t offset,
                            const std::size_t width) {
        result.insert_bits(
            PackedLogic4::from_aval_bval(
                width, static_cast<std::uint64_t>(field), 0U),
            offset);
    };
    insert(value.microsecond, 451U, 64U);
    insert(value.second, 387U, 64U);
    insert(value.minute, 323U, 64U);
    insert(value.hour, 259U, 64U);
    insert(value.day, 195U, 64U);
    insert(value.month, 131U, 64U);
    insert(value.year, 67U, 64U);
    insert(value.weekday, 64U, 3U);
    insert(value.dayofyear, 0U, 64U);
    return result;
}



[[nodiscard]] std::tm local_calendar(const std::time_t value)
{
    std::tm result { };
#if defined(_WIN32)
    if (::localtime_s(&result, &value) != 0) {
#else
    if (::localtime_r(&value, &result) == nullptr) {
#endif
        throw std::invalid_argument {
            "STD.ENV local-time conversion is outside the host calendar range"
        };
    }
    return result;
}

[[nodiscard]] std::pair<std::int64_t, std::int64_t> split_epoch(
    const double epoch)
{
    if (!std::isfinite(epoch)) {
        throw std::invalid_argument {
            "STD.ENV epoch value must be finite"
        };
    }
    auto integral = std::floor(epoch);
    if (integral < static_cast<double>(
            std::numeric_limits<std::int64_t>::min())
        || integral > static_cast<double>(
            std::numeric_limits<std::int64_t>::max())) {
        throw std::invalid_argument {
            "STD.ENV epoch value is outside the supported calendar range"
        };
    }
    auto whole = static_cast<std::int64_t>(integral);
    auto microseconds = static_cast<std::int64_t>(
        std::llround((epoch - integral) * 1'000'000.0));
    if (microseconds == 1'000'000) {
        if (whole == std::numeric_limits<std::int64_t>::max()) {
            throw std::invalid_argument {
                "STD.ENV epoch value is outside the supported calendar range"
            };
        }
        ++whole;
        microseconds = 0;
    }
    return {whole, microseconds};
}

[[nodiscard]] VhdlCalendarFields utc_calendar_from_epoch(
    const double epoch)
{
    using namespace std::chrono;
    const auto [whole, microseconds] = split_epoch(epoch);
    const auto instant = sys_seconds { seconds { whole } };
    const auto date = floor<days>(instant);
    const auto ymd = year_month_day { date };
    if (!ymd.ok()) {
        throw std::invalid_argument {
            "STD.ENV UTC conversion produced an invalid calendar date"
        };
    }
    const auto clock = hh_mm_ss { instant - date };
    const auto first_day = sys_days {
        ymd.year() / January / day { 1U }
    };
    return VhdlCalendarFields {
        microseconds,
        clock.seconds().count(),
        clock.minutes().count(),
        clock.hours().count(),
        static_cast<std::int64_t>(static_cast<unsigned>(ymd.day())),
        static_cast<std::int64_t>(static_cast<unsigned>(ymd.month())) - 1,
        static_cast<std::int64_t>(static_cast<int>(ymd.year())),
        static_cast<std::int64_t>(weekday { date }.c_encoding()),
        (date - first_day).count()
    };
}

[[nodiscard]] std::time_t checked_time_t(const std::int64_t seconds)
{
    const auto value = static_cast<long double>(seconds);
    if (value < static_cast<long double>(
            std::numeric_limits<std::time_t>::lowest())
        || value > static_cast<long double>(
            std::numeric_limits<std::time_t>::max())) {
        throw std::invalid_argument {
            "STD.ENV local-time conversion is outside the host calendar range"
        };
    }
    return static_cast<std::time_t>(seconds);
}

[[nodiscard]] VhdlCalendarFields local_calendar_from_epoch(
    const double epoch)
{
    const auto [whole, microseconds] = split_epoch(epoch);
    const auto calendar = local_calendar(checked_time_t(whole));
    return VhdlCalendarFields {
        microseconds,
        calendar.tm_sec,
        calendar.tm_min,
        calendar.tm_hour,
        calendar.tm_mday,
        calendar.tm_mon,
        calendar.tm_year + 1900,
        calendar.tm_wday,
        calendar.tm_yday
    };
}

[[nodiscard]] double utc_epoch_from_calendar(
    const VhdlCalendarFields& value)
{
    using namespace std::chrono;
    const auto date = year { static_cast<int>(value.year) }
        / month { static_cast<unsigned>(value.month + 1) }
        / day { static_cast<unsigned>(value.day) };
    if (!date.ok()) {
        throw std::invalid_argument {
            "STD.ENV TIME_RECORD contains an invalid calendar date"
        };
    }
    const auto leap = std::max<std::int64_t>(value.second - 59, 0);
    const auto second = std::min<std::int64_t>(value.second, 59);
    const auto instant = sys_days { date }
        + hours { value.hour } + minutes { value.minute }
        + seconds { second + leap };
    return duration<double>(instant.time_since_epoch()).count()
        + static_cast<double>(value.microsecond) / 1'000'000.0;
}

[[nodiscard]] double local_epoch_from_calendar(
    const VhdlCalendarFields& value)
{
    std::tm calendar { };
    calendar.tm_year = static_cast<int>(value.year - 1900);
    calendar.tm_mon = static_cast<int>(value.month);
    calendar.tm_mday = static_cast<int>(value.day);
    calendar.tm_hour = static_cast<int>(value.hour);
    calendar.tm_min = static_cast<int>(value.minute);
    calendar.tm_sec = static_cast<int>(std::min<std::int64_t>(value.second, 59));
    calendar.tm_isdst = -1;
    const auto requested = calendar;
    const auto seconds = std::mktime(&calendar);
    const auto round_trip = local_calendar(seconds);
    if (round_trip.tm_year != requested.tm_year
        || round_trip.tm_mon != requested.tm_mon
        || round_trip.tm_mday != requested.tm_mday
        || round_trip.tm_hour != requested.tm_hour
        || round_trip.tm_min != requested.tm_min
        || round_trip.tm_sec != requested.tm_sec) {
        throw std::invalid_argument {
            "STD.ENV TIME_RECORD is not a representable local calendar time"
        };
    }
    const auto leap = std::max<std::int64_t>(value.second - 59, 0);
    return static_cast<double>(seconds)
        + static_cast<double>(leap)
        + static_cast<double>(value.microsecond) / 1'000'000.0;
}

[[nodiscard]] std::string calendar_string(
    const VhdlCalendarFields& value,
    const std::uint32_t fractional_digits)
{
    if (fractional_digits > 6U) {
        throw std::invalid_argument {
            "STD.ENV TO_STRING FRAC_DIGITS must be in 0 through 6"
        };
    }
    std::ostringstream output;
    output << std::setfill('0') << std::setw(4) << value.year
           << '-' << std::setw(2) << value.month + 1
           << '-' << std::setw(2) << value.day
           << 'T' << std::setw(2) << value.hour
           << ':' << std::setw(2) << value.minute
           << ':' << std::setw(2) << value.second;
    if (fractional_digits != 0U) {
        auto fractional = value.microsecond;
        for (auto omitted = 6U; omitted > fractional_digits; --omitted) {
            fractional /= 10;
        }
        output << '.' << std::setw(static_cast<int>(fractional_digits))
               << fractional;
    }
    return output.str();
}

constexpr std::size_t vhdl_directory_item_limit = 4096U;
constexpr std::size_t vhdl_directory_text_limit = 1024U * 1024U;

// Fills each placeholder of a calling-scope value a with-clause reads (IEEE
// 1800-2017 18.7) from `values`, numbered as the lowering numbered them.
void bind_inline_constraint_values(
    std::vector<SystemVerilogConstraintTemplate>& constraints,
    const std::span<const PackedLogic4> values)
{
    const auto fill = [&](const auto& self,
                          SystemVerilogConstraintTemplate& node) -> void {
        if (node.kind == SystemVerilogConstraintTemplateKind::Constant
            && node.role == SystemVerilogConstraintTemplateRole::inline_value) {
            if (node.slot >= values.size()
                || values[node.slot].width() != node.constant.width()) {
                throw std::invalid_argument {
                    "randomize inline value does not match its constraint"
                };
            }
            node.constant = values[node.slot];
            node.role = SystemVerilogConstraintTemplateRole::none;
            return;
        }
        for (auto& operand : node.operands) {
            self(self, operand);
        }
    };
    for (auto& node : constraints) {
        fill(fill, node);
    }
}







} // namespace

std::optional<std::vector<SystemVerilogConstraintTemplate>>
bind_inline_constraint_containers(
    const std::span<const SystemVerilogConstraintTemplate> constraints,
    const std::function<ContainerValue(ContainerRegisterId)>& read)
{
    const auto names_container = [&](const auto& self,
                                     const SystemVerilogConstraintTemplate&
                                         node) -> bool {
        return node.role
                == SystemVerilogConstraintTemplateRole::
                    inline_container_register
            || std::ranges::any_of(node.operands,
                [&](const auto& operand) { return self(self, operand); });
    };
    if (!std::ranges::any_of(constraints, [&](const auto& node) {
            return names_container(names_container, node);
        })) {
        return std::nullopt;
    }
    std::vector<SystemVerilogConstraintTemplate> bound {
        constraints.begin(), constraints.end() };
    const auto fill = [&](const auto& self,
                          SystemVerilogConstraintTemplate& node) -> void {
        if (node.role
            != SystemVerilogConstraintTemplateRole::inline_container_register) {
            for (auto& operand : node.operands) {
                self(self, operand);
            }
            return;
        }
        // A sparse fixed array names every element (IEEE 1800-2023 7.4).
        const auto value = dense_container_image(
            read(static_cast<ContainerRegisterId>(node.slot)));
        if (value.type.element_kind != ContainerElementKind::Packed) {
            throw std::invalid_argument {
                "randomize with-clause array must hold packed elements"
            };
        }
        // A fixed-size array's size is that of its first dimension (IEEE
        // 1800-2017 7.4.5, 7.5.1).
        auto size = value.elements.size();
        if (value.type.fixed && value.type.dimensions.size() > 1U) {
            const auto [left, right] = value.type.dimensions.front();
            size = static_cast<std::size_t>(
                       left >= right ? left - right : right - left)
                + 1U;
        }
        node.kind = SystemVerilogConstraintTemplateKind::Name;
        node.role = SystemVerilogConstraintTemplateRole::inline_elements;
        node.slot = 0U;
        node.text.clear();
        node.constant = PackedLogic4::from_aval_bval(32U, size, 0U);
        node.operands.clear();
        for (const auto& element : value.elements) {
            SystemVerilogConstraintTemplate constant;
            constant.kind = SystemVerilogConstraintTemplateKind::Constant;
            constant.profile = node.profile;
            if (element.width() != node.profile.width) {
                throw std::invalid_argument {
                    "randomize with-clause array element does not match its "
                    "constraint"
                };
            }
            constant.constant = element;
            node.operands.push_back(std::move(constant));
        }
    };
    for (auto& node : bound) {
        fill(fill, node);
    }
    return bound;
}

// The reference process's frame, or its executor's registers.
struct Interpreter::Impl::ProcessRandomizeStorage final : RandomizeStorage {
    ProcessRandomizeStorage(Impl& owner_value, ProcessState& state_value) noexcept
        : owner { owner_value }, state { state_value }
    {
    }
    [[nodiscard]] PackedLogic4 packed(const RegisterId id, const std::size_t width) override
    {
        return state.executor ? state.executor->read_register(id, width)
                              : owner.get_register(state, id);
    }
    void write_packed(const RegisterId id, PackedLogic4 value) override
    {
        if (state.executor) {
            state.executor->write_register(id, value);
        } else {
            owner.get_register(state, id) = std::move(value);
        }
    }
    [[nodiscard]] ContainerValue container(const ContainerRegisterId id) override
    {
        return state.executor ? state.executor->read_container_register(id)
                              : owner.read_container_register(state, id);
    }
    void write_container(const ContainerRegisterId id, ContainerValue value) override
    {
        if (state.executor) {
            state.executor->write_container_register(id, value);
        } else {
            owner.get_container_register(state, id) = std::move(value);
        }
    }
    [[nodiscard]] std::uint32_t next_random() override
    {
        return owner.next_random(state);
    }
    [[nodiscard]] std::string scope() override
    {
        return std::string { state.program().name() };
    }
    Impl& owner;
    ProcessState& state;
};

void Interpreter::Impl::execute_scope_randomize(
    ProcessState& process,
    const InstructionIndex instruction,
    const ScopeRandomize& operation)
{
    ProcessRandomizeStorage storage { *this, process };
    run_scope_randomize(storage, instruction, operation);
}

void Interpreter::Impl::run_scope_randomize(RandomizeStorage& storage,
    const InstructionIndex instruction, const ScopeRandomize& operation)
{
    SystemVerilogScopeRandomizeRequest request;
    request.limits.maximum_domain_values = operation.maximum_domain_values;
    const auto high = storage.next_random();
    request.selection = (static_cast<std::uint64_t>(high) << 32U)
        | storage.next_random();
    request.variables.reserve(operation.targets.size());

    std::vector<RegisterId> target_registers;
    target_registers.reserve(operation.targets.size());
    std::vector<PackedLogic4> staged_targets;
    staged_targets.reserve(operation.targets.size());
    for (const auto& target : operation.targets) {
        const auto found = std::ranges::find(
            target_registers, target.target);
        std::size_t target_index { };
        if (found == target_registers.end()) {
            target_index = target_registers.size();
            target_registers.push_back(target.target);
            staged_targets.push_back(
                storage.packed(target.target, target.width));
        } else {
            target_index = static_cast<std::size_t>(
                std::distance(target_registers.begin(), found));
        }
        request.variables.push_back({
            target.canonical_identity,
            scope_randomize_profile(
                target.domain_kind == ScopeRandomizeDomainKind::enumeration
                    ? SystemVerilogConstraintDomainKind::Enumeration
                    : target.domain_kind
                        == ScopeRandomizeDomainKind::integer
                    ? SystemVerilogConstraintDomainKind::Integer
                    : SystemVerilogConstraintDomainKind::BitVector,
                target.width,
                target.signed_value,
                target.nominal_type,
                target.builtin,
                target.nominal_type_id),
            target.domain,
            &staged_targets[target_index] });
    }

    // An array's packed elements join the solve as `<identity>[i]`, with
    // `<identity>[]` holding their count, as a class's do (18.12, 18.5.8.1).
    struct StagedContainer {
        ContainerRegisterId id { };
        ContainerValue value;
        std::size_t first { };
        bool randomized { };
    };
    std::vector<StagedContainer> staged_containers;
    std::deque<PackedLogic4> container_elements;
    for (const auto& container : operation.containers) {
        // A sparse fixed array joins the solve with every element (IEEE
        // 1800-2023 7.4); its dense image is stored back below.
        auto value = dense_container_image(storage.container(container.container));
        if ((value.type.element_kind != ContainerElementKind::Packed
                && value.type.element_kind != ContainerElementKind::Scalar)
            || std::ranges::any_of(value.elements, [&](const auto& element) {
                   return element.width() != container.element_width
                       || element.is_logic9();
               })) {
            throw std::invalid_argument {
                "std::randomize array elements do not match their profile"
            };
        }
        const auto element_profile = scope_randomize_profile(
            container.domain_kind == ScopeRandomizeDomainKind::enumeration
                ? SystemVerilogConstraintDomainKind::Enumeration
                : container.domain_kind == ScopeRandomizeDomainKind::integer
                ? SystemVerilogConstraintDomainKind::Integer
                : SystemVerilogConstraintDomainKind::BitVector,
            container.element_width,
            container.signed_value,
            container.nominal_type,
            support::SystemVerilogBuiltinType::none,
            container.nominal_type_id);
        // A fixed-size multidimensional array is nested arrays: element
        // `a[i][j]` in row-major order, with each subarray `a[i]` holding
        // its count in `a[i][]` (IEEE 1800-2017 7.4.5).
        std::vector<std::size_t> extents;
        if (value.type.dimensions.size() > 1U) {
            std::size_t total = 1U;
            for (const auto& [left, right] : value.type.dimensions) {
                extents.push_back(static_cast<std::size_t>(
                    (left >= right
                            ? static_cast<std::int64_t>(left) - right
                            : static_cast<std::int64_t>(right) - left)
                    + 1));
                total *= extents.back();
            }
            if (total != value.elements.size()) {
                throw std::invalid_argument {
                    "std::randomize array elements do not match their shape"
                };
            }
        }
        const auto element_name = [&](std::size_t index,
                                      const std::size_t levels) {
            if (extents.empty())
                return "[" + std::to_string(index) + "]";
            std::string suffix;
            for (std::size_t level = extents.size(); level-- > 0U;) {
                if (level < levels) {
                    suffix.insert(0U,
                        "[" + std::to_string(index % extents[level]) + "]");
                }
                index /= extents[level];
            }
            return suffix;
        };
        const auto first = container_elements.size();
        for (std::size_t index = 0; index < value.elements.size(); ++index) {
            container_elements.push_back(value.elements[index]);
            request.variables.push_back({
                container.canonical_identity
                    + element_name(index, extents.size()),
                element_profile,
                container.randomized
                    ? container.domain
                    : std::vector<PackedLogic4> { value.elements[index] },
                &container_elements.back() });
        }
        for (std::size_t level = 1U; level < extents.size(); ++level) {
            // Each subarray of the outer `level` dimensions.
            std::size_t span = 1U;
            for (auto inner = level; inner < extents.size(); ++inner) {
                span *= extents[inner];
            }
            for (std::size_t index = 0; index < value.elements.size();
                 index += span) {
                container_elements.push_back(PackedLogic4::from_aval_bval(
                    32U, extents[level], 0U));
                request.variables.push_back({
                    container.canonical_identity
                        + element_name(index, level) + "[]",
                    { SystemVerilogConstraintDomainKind::Integer, 32U, true,
                        std::string { }, false,
                        support::SystemVerilogBuiltinType::int_type },
                    { container_elements.back() },
                    &container_elements.back() });
            }
        }
        container_elements.push_back(PackedLogic4::from_aval_bval(
            32U, extents.empty() ? value.elements.size() : extents.front(),
            0U));
        request.variables.push_back({
            container.canonical_identity + "[]",
            { SystemVerilogConstraintDomainKind::Integer, 32U, true,
                std::string { }, false,
                support::SystemVerilogBuiltinType::int_type },
            { container_elements.back() },
            &container_elements.back() });
        staged_containers.push_back({ container.container, std::move(value),
            first, container.randomized });
    }

    // Calling-scope values named by the with-clause are read now
    // (IEEE 1800-2017 18.7).
    std::vector<SystemVerilogConstraintTemplate> bound_constraints;
    const auto has_register = [&](const auto& self,
                                  const SystemVerilogConstraintTemplate& node)
        -> bool {
        return node.role == SystemVerilogConstraintTemplateRole::inline_register
            || std::ranges::any_of(node.operands,
                [&](const auto& operand) { return self(self, operand); });
    };
    if (std::ranges::any_of(operation.inline_constraints,
            [&](const auto& node) { return has_register(has_register, node); })) {
        bound_constraints.assign(operation.inline_constraints.begin(),
            operation.inline_constraints.end());
        const auto fill = [&](const auto& self,
                              SystemVerilogConstraintTemplate& node) -> void {
            if (node.kind == SystemVerilogConstraintTemplateKind::Constant
                && node.role
                    == SystemVerilogConstraintTemplateRole::inline_register) {
                const auto source = static_cast<RegisterId>(node.slot);
                const auto width = node.constant.width();
                auto value = storage.packed(source, width);
                if (value.width() != width || value.is_logic9()) {
                    throw std::invalid_argument {
                        "std::randomize inline value does not match its constraint"
                    };
                }
                node.constant = std::move(value);
                node.role = SystemVerilogConstraintTemplateRole::none;
                return;
            }
            for (auto& operand : node.operands) {
                self(self, operand);
            }
        };
        for (auto& node : bound_constraints) {
            fill(fill, node);
        }
    }
    if (!operation.inline_constraints.empty()) {
        request.inline_constraints = [scope = storage.scope(), &operation,
                                         &bound_constraints, instruction](
                                        auto& solver,
                                        const auto& variables) {
            configure_systemverilog_inline_constraints(
                solver,
                variables,
                bound_constraints.empty()
                    ? std::span<const SystemVerilogConstraintTemplate> {
                          operation.inline_constraints.begin(),
                          operation.inline_constraints.end() }
                    : std::span<const SystemVerilogConstraintTemplate> {
                          bound_constraints },
                scope + "::std::randomize@" + std::to_string(instruction));
        };
    }

    const auto result = randomize_systemverilog_scope(request);
    if (result.status == SystemVerilogConstraintSolveStatus::Satisfied) {
        for (std::size_t index = 0; index < target_registers.size(); ++index) {
            storage.write_packed(target_registers[index],
                std::move(staged_targets[index]));
        }
        for (auto& staged : staged_containers) {
            if (!staged.randomized) {
                continue;
            }
            for (std::size_t index = 0; index < staged.value.elements.size();
                 ++index) {
                staged.value.elements[index]
                    = std::move(container_elements[staged.first + index]);
            }
            auto stored = storage.container(staged.id);
            store_dense_container_image(stored, std::move(staged.value));
            storage.write_container(staged.id, std::move(stored));
        }
    }

    auto result_value = PackedLogic4::from_aval_bval(
        32U, result.language_result(), 0U);
    storage.write_packed(operation.destination, std::move(result_value));
}

struct Interpreter::Impl::ProcessVhdlApiStorage final : VhdlApiStorage {
    ProcessVhdlApiStorage(Impl& owner_value, ProcessState& state_value,
        const std::optional<InstructionIndex> instruction_value) noexcept
        : owner { owner_value }, state { state_value },
          instruction { instruction_value }
    {
    }
    [[nodiscard]] PackedLogic4 packed(const RegisterId id, const std::size_t width) override
    {
        return state.executor ? state.executor->read_register(id, width)
                              : owner.get_register(state, id);
    }
    void write_packed(const RegisterId id, const PackedLogic4& value) override
    {
        owner.write_process_register(state, id, value);
    }
    [[nodiscard]] std::string text(const StringRegisterId id) override
    {
        return state.executor ? state.executor->read_string_register(id)
                              : owner.get_string_register(state, id);
    }
    void write_text(const StringRegisterId id, const std::string_view value) override
    {
        if (state.executor) {
            state.executor->write_string_register(id, value);
        } else {
            owner.get_string_register(state, id) = value;
        }
    }
    [[nodiscard]] ContainerValue container(const ContainerRegisterId id) override
    {
        return state.executor ? state.executor->read_container_register(id)
                              : owner.read_container_register(state, id);
    }
    void write_container(const ContainerRegisterId id, ContainerValue value) override
    {
        if (state.executor) {
            state.executor->write_container_register(id, value);
        } else {
            owner.set_container_register_storage(state, id,
                std::make_shared<ContainerValue>(std::move(value)));
        }
    }
    [[nodiscard]] ProcessProgramView program() override
    {
        return state.program();
    }
    [[nodiscard]] std::vector<InstructionIndex> call_stack() override
    {
        return state.cold().dynamic_call_stack;
    }
    void report(const std::string_view message, const AssertionSeverity severity,
        const SourceLocation& source, const bool standalone) override
    {
        owner.execute_vhdl_report(state, state.pc, message, severity, source,
            standalone);
    }
    [[noreturn]] void fail(const std::string& message) override
    {
        if (instruction) {
            state.pc = *instruction;
        }
        owner.fail(state, message);
    }
    Impl& owner;
    ProcessState& state;
    std::optional<InstructionIndex> instruction;
};

void Interpreter::Impl::execute_stochastic_queue(
    ProcessState& process,
    const StochasticQueueOperation& operation)
{
    ProcessVhdlApiStorage storage { *this, process, std::nullopt };
    run_stochastic_queue(storage, operation, scheduler.now());
}

void Interpreter::Impl::execute_vhdl_psl_api(
    ProcessState& process, const VhdlPslApi& operation)
{
    ProcessVhdlApiStorage storage { *this, process, std::nullopt };
    run_vhdl_psl_api(storage, operation);
}

void Interpreter::Impl::execute_vhdl_psl_sample(
    ProcessState& process, const VhdlPslSample& operation)
{
    ProcessVhdlApiStorage storage { *this, process, std::nullopt };
    run_vhdl_psl_sample(storage, process.id, operation);
}

void Interpreter::Impl::execute_vhdl_assert_api(
    ProcessState& process, const VhdlAssertApi& operation)
{
    ProcessVhdlApiStorage storage { *this, process, std::nullopt };
    run_vhdl_assert_api(storage, operation);
}

void Interpreter::Impl::execute_vhdl_reflection_api(
    ProcessState& process, const VhdlReflectionApi& operation)
{
    ProcessVhdlApiStorage storage { *this, process, std::nullopt };
    run_vhdl_reflection_api(storage, operation);
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassAllocate& operation,
    const ProcessId process, const ProcessId design_process,
    const std::string_view scope)
{
    if (!class_allocate_context_hook) {
        return "class allocation service is unavailable";
    }
    std::vector<PackedLogic4> actuals;
    std::vector<std::string> string_actuals;
    actuals.reserve(operation.constructor_actuals.size());
    string_actuals.reserve(operation.constructor_actuals.size());
    for (std::size_t index = 0;
        index < operation.constructor_actuals.size(); ++index) {
        const auto actual = operation.constructor_actuals[index];
        const auto string_actual = !operation.constructor_actual_kinds.empty()
            && operation.constructor_actual_kinds[index] == 1U;
        actuals.push_back(string_actual ? PackedLogic4(64) : access.read(actual));
        string_actuals.push_back(
            string_actual ? std::string { access.read_string(actual) } : std::string { });
    }
    // The object's random seed (IEEE 1800-2023 18.14.1) is the next two
    // draws of the allocating process's stream.
    const auto high = access.next_random();
    pending_class_allocation_seed
        = (static_cast<std::uint64_t>(high) << 32U) | access.next_random();
    // An object the service creates takes the calling thread's next random
    // values (IEEE 1800-2023 18.14.1), drawn only when it is created.
    const AllocationRandomScope random_scope { *this,
        [&access] { return access.next_random(); } };
    const auto handle = class_allocate_context_hook(process, design_process,
        scope, operation.specialization_identity, operation.declared_type,
        operation.construction, actuals, string_actuals,
        operation.constructor_actual_names);
    access.write(operation.destination,
        PackedLogic4::from_aval_bval(64, handle, 0));
    return nullptr;
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassPropertyRead& operation)
{
    if (!class_property_read_hook) {
        return "class property service is unavailable";
    }
    const auto handle = access.read(operation.receiver).low_word().aval;
    access.write(operation.destination,
        resize_class_value(
            class_property_read_hook(handle, operation.property_identity),
            operation.width));
    return nullptr;
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassPropertyWrite& operation)
{
    if (!class_property_write_hook) {
        return "class property service is unavailable";
    }
    const auto handle = access.read(operation.receiver).low_word().aval;
    class_property_write_hook(
        handle, operation.property_identity, access.read(operation.source));
    return nullptr;
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassStaticPropertyRead& operation)
{
    if (!class_static_property_read_hook) {
        return "class static property service is unavailable";
    }
    access.write(operation.destination,
        resize_class_value(
            class_static_property_read_hook(operation.property_identity),
            operation.width));
    return nullptr;
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassStaticPropertyWrite& operation)
{
    if (!class_static_property_write_hook) {
        return "class static property service is unavailable";
    }
    class_static_property_write_hook(
        operation.property_identity, access.read(operation.source));
    return nullptr;
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassPropertyContainerRead& operation)
{
    if (!class_property_container_hook) {
        return "class property service is unavailable";
    }
    // The destination keeps its declared type; a property never written
    // reads as that type's default value.
    auto value = default_container_value(
        access.read_container(operation.destination).type);
    class_property_container_hook(
        access.read(operation.receiver).low_word().aval,
        operation.property_identity, value, false);
    access.container(operation.destination) = std::move(value);
    return nullptr;
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassPropertyContainerWrite& operation)
{
    const auto handle = access.read(operation.receiver).low_word().aval;
    if (operation.when_watched
        && !class_container_watched(handle, operation.property_identity)) {
        return nullptr;
    }
    if (!class_property_container_hook) {
        return "class property service is unavailable";
    }
    auto value = access.read_container(operation.source);
    class_property_container_hook(
        handle, operation.property_identity, value, true);
    return nullptr;
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassMethodCall& operation,
    const ProcessId process)
{
    if (!class_method_call_context_hook) {
        return "class method service is unavailable";
    }
    // A queue or dynamic array of class handles (kind 6 in, kind 7 in and
    // out) is a container register; the service sees the handles as one
    // encoded string actual, in decimal (encode_dpi_string_array), and
    // returns them the same way.
    const auto handle_queue = [&](const std::size_t index) {
        return !operation.actual_kinds.empty()
            && (operation.actual_kinds[index] == 6U
                || operation.actual_kinds[index] == 7U);
    };
    std::vector<PackedLogic4> actuals;
    std::vector<std::string> string_actuals;
    std::vector<PackedLogic4> inline_values;
    actuals.reserve(operation.actuals.size());
    string_actuals.reserve(operation.actuals.size());
    for (std::size_t index = 0; index < operation.actuals.size(); ++index) {
        const auto string_actual = !operation.actual_kinds.empty()
            && operation.actual_kinds[index] == 1U;
        // The values a with-clause reads follow the arguments; they bind into
        // its constraints and are no actuals of the method.
        if (!operation.actual_kinds.empty()
            && operation.actual_kinds[index] == inline_value_actual_kind) {
            inline_values.push_back(access.read(operation.actuals[index]));
            continue;
        }
        if (!inline_values.empty()) {
            return "class method call has an argument after an inline value";
        }
        if (handle_queue(index)) {
            std::vector<std::string> handles;
            for (const auto& element
                : access.read_container(operation.actuals[index]).elements) {
                handles.push_back(std::to_string(element.low_word().aval));
            }
            actuals.emplace_back(64);
            string_actuals.push_back(encode_dpi_string_array(handles));
            continue;
        }
        actuals.push_back(string_actual
                ? PackedLogic4(64)
                : access.read(operation.actuals[index]));
        string_actuals.push_back(string_actual
                ? std::string { access.read_string(operation.actuals[index]) }
                : std::string { });
    }
    const auto handle = access.read(operation.receiver).low_word().aval;
    auto bound_constraints = bind_inline_constraint_containers(
        operation.inline_constraints, [&](const ContainerRegisterId id) {
            return access.read_container(id);
        });
    if (!inline_values.empty()) {
        if (!bound_constraints) {
            bound_constraints.emplace(operation.inline_constraints.begin(),
                operation.inline_constraints.end());
        }
        bind_inline_constraint_values(*bound_constraints, inline_values);
    }
    const auto argument_count = std::min(actuals.size(),
        std::min(operation.actual_names.size(),
            operation.actual_directions.size()));
    // An object the service creates takes the calling thread's next random
    // values (IEEE 1800-2023 18.14.1), drawn only when it is created.
    const AllocationRandomScope random_scope { *this,
        [&access] { return access.next_random(); } };
    auto result = class_method_call_context_hook(process, handle,
        operation.method_identity, operation.hook, actuals, string_actuals,
        std::span<const std::string> { operation.actual_names }.first(
            argument_count),
        std::span<const CallActualRole> { operation.actual_roles }.first(
            std::min(operation.actual_roles.size(), argument_count)),
        std::span<const std::uint8_t> { operation.actual_directions }.first(
            argument_count),
        bound_constraints
            ? std::span<const SystemVerilogConstraintTemplate> {
                  *bound_constraints }
            : std::span<const SystemVerilogConstraintTemplate> {
                  operation.inline_constraints },
        operation.virtual_dispatch, operation.randomize_no_properties);
    access.write(operation.destination, std::move(result));
    for (std::size_t index = 0; index < actuals.size(); ++index) {
        const auto string_actual = !operation.actual_kinds.empty()
            && operation.actual_kinds[index] == 1U;
        if (handle_queue(index)) {
            if (operation.actual_kinds[index] == 7U) {
                auto& queue = access.container(operation.actuals[index]);
                queue.elements.clear();
                for (const auto& text
                    : decode_dpi_string_array(string_actuals[index])) {
                    queue.elements.push_back(PackedLogic4::from_aval_bval(
                        64, std::stoull(text), 0));
                }
            }
        } else if (string_actual) {
            access.string(operation.actuals[index])
                = std::move(string_actuals[index]);
        } else {
            access.write(operation.actuals[index], std::move(actuals[index]));
        }
    }
    return nullptr;
}

PackedLogic4 Interpreter::Impl::call_dpi_import(
    const ClassStaticMethodCall& operation,
    std::vector<PackedLogic4>& actuals, std::vector<std::string>& strings,
    const DpiBoundSite* const bound)
{
    if (bound != nullptr) {
        return bound->site != nullptr
            ? dpi_site_hooks.call(bound->site, actuals, strings)
            : dpi_function_call_hook(operation, actuals, strings,
                operation.actual_names, operation.actual_roles,
                operation.actual_directions);
    }
    if (operation.call_kind != StaticCallKind::dpi_import
        || !dpi_site_hooks.bind) {
        return dpi_function_call_hook(operation, actuals, strings,
            operation.actual_names, operation.actual_roles,
            operation.actual_directions);
    }
    auto& entry = dpi_sites[&operation];
    if (entry.identity != operation.dpi) {
        // First run of the operation (or another one at its address): bind
        // it once.
        entry.site = dpi_site_hooks.bind(operation.dpi);
        entry.identity = operation.dpi;
    }
    if (entry.site == nullptr) {
        return dpi_function_call_hook(operation, actuals, strings,
            operation.actual_names, operation.actual_roles,
            operation.actual_directions);
    }
    return dpi_site_hooks.call(entry.site, actuals, strings);
}

const char* Interpreter::Impl::run_class_operation(
    ContainerRegisterAccess& access, const ClassStaticMethodCall& operation,
    const ProcessId process, const DpiBoundSite* const bound)
{
    const auto dpi = operation.call_kind != StaticCallKind::class_method;
    if ((dpi && !dpi_function_call_hook)
        || (!dpi && !class_static_method_call_context_hook)) {
        return dpi ? "SystemVerilog DPI function service is unavailable"
                   : "class static method service is unavailable";
    }
    std::vector<PackedLogic4> actuals;
    std::vector<std::string> string_actuals;
    actuals.reserve(operation.actuals.size());
    string_actuals.reserve(operation.actuals.size());
    for (std::size_t index = 0; index < operation.actuals.size(); ++index) {
        const auto actual = operation.actuals[index];
        const auto string_actual = !operation.actual_kinds.empty()
            && operation.actual_kinds[index] == 1U;
        // A stream actual (kind 2 in, kind 3 in and out) is a container
        // register of bits.
        const auto stream_actual = !operation.actual_kinds.empty()
            && (operation.actual_kinds[index] == 2U
                || operation.actual_kinds[index] == 3U);
        // A dynamic array or queue of strings (kind 4 in, kind 5 in and
        // out) passes its strings as the one encoded string actual.
        const auto strings_actual = !operation.actual_kinds.empty()
            && (operation.actual_kinds[index] == 4U
                || operation.actual_kinds[index] == 5U);
        actuals.push_back(string_actual || strings_actual ? PackedLogic4(64)
                : stream_actual
                ? bit_stream_value(access.read_container(actual))
                : access.read(actual));
        string_actuals.push_back(
            string_actual ? std::string { access.read_string(actual) }
            : strings_actual
            ? encode_dpi_string_array(
                  dense_container_image(access.read_container(actual))
                      .string_elements)
            : std::string { });
    }
    const auto identity = std::string_view { operation.method_identity };
    if (dpi) {
        // The service keys an import call chain by its process (IEEE
        // 1800-2023 35.9).
        DpiCallProcess::set_current(process);
    }
    // An object the service creates takes the calling thread's next random
    // values (IEEE 1800-2023 18.14.1), drawn only when it is created.
    const AllocationRandomScope random_scope { *this,
        [&access] { return access.next_random(); } };
    auto result = dpi
        ? call_dpi_import(operation, actuals, string_actuals, bound)
        : class_static_method_call_context_hook(process, identity,
              operation.hook, actuals, string_actuals, operation.actual_names,
              operation.actual_roles, operation.actual_directions,
              operation.class_specialization);
    access.write(operation.destination, std::move(result));
    for (std::size_t index = 0; index < actuals.size(); ++index) {
        const auto string_actual = !operation.actual_kinds.empty()
            && operation.actual_kinds[index] == 1U;
        if (string_actual) {
            access.string(operation.actuals[index])
                = std::move(string_actuals[index]);
        } else if (!operation.actual_kinds.empty()
            && operation.actual_kinds[index] == 3U) {
            set_bit_stream(access.container(operation.actuals[index]),
                actuals[index]);
        } else if (!operation.actual_kinds.empty()
            && operation.actual_kinds[index] == 5U) {
            store_dpi_string_array(access.container(operation.actuals[index]),
                decode_dpi_string_array(string_actuals[index]));
        } else if (operation.actual_kinds.empty()
            || (operation.actual_kinds[index] != 2U
                && operation.actual_kinds[index] != 4U)) {
            access.write(operation.actuals[index], std::move(actuals[index]));
        }
    }
    return nullptr;
}

void Interpreter::Impl::run_vhdl_environment_time(
    VhdlApiStorage& storage, const VhdlEnvironmentTime& operation)
{
    const auto* time = &operation;
    const auto require = [&](const std::optional<RegisterId> value,
                             const char* name) -> PackedLogic4 {
        if (!value) {
            throw std::invalid_argument {
                std::string { "STD.ENV date/time operation is missing " }
                    + name
            };
        }
        return storage.packed(
            *value, ProcessExecutor::native_register_width);
    };
    try {
        PackedLogic4 result;
        const auto now = [] {
            return std::chrono::duration<double>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
        };
        switch (time->kind) {
        case VhdlEnvironmentTimeKind::current_local:
            result = pack_calendar(local_calendar_from_epoch(now()));
            break;
        case VhdlEnvironmentTimeKind::current_utc:
            result = pack_calendar(utc_calendar_from_epoch(now()));
            break;
        case VhdlEnvironmentTimeKind::current_epoch:
            result = real_value(now());
            break;
        case VhdlEnvironmentTimeKind::local_from_epoch:
            result = pack_calendar(local_calendar_from_epoch(
                known_real(require(time->first, "TIMER"), "TIMER")));
            break;
        case VhdlEnvironmentTimeKind::utc_from_epoch:
            result = pack_calendar(utc_calendar_from_epoch(
                known_real(require(time->first, "TIMER"), "TIMER")));
            break;
        case VhdlEnvironmentTimeKind::epoch_from_local:
            result = real_value(local_epoch_from_calendar(
                unpack_calendar(require(time->first, "TREC"))));
            break;
        case VhdlEnvironmentTimeKind::local_from_utc_record:
            result = pack_calendar(local_calendar_from_epoch(
                utc_epoch_from_calendar(
                    unpack_calendar(require(time->first, "TREC")))));
            break;
        case VhdlEnvironmentTimeKind::utc_from_local_record:
            result = pack_calendar(utc_calendar_from_epoch(
                local_epoch_from_calendar(
                    unpack_calendar(require(time->first, "TREC")))));
            break;
        case VhdlEnvironmentTimeKind::add_seconds:
        case VhdlEnvironmentTimeKind::subtract_seconds:
        case VhdlEnvironmentTimeKind::reverse_subtract_seconds: {
            const auto record = unpack_calendar(
                require(time->first, "TREC"));
            const auto delta = known_real(
                require(time->second, "DELTA"), "DELTA");
            const auto subtract = time->kind
                != VhdlEnvironmentTimeKind::add_seconds;
            result = pack_calendar(utc_calendar_from_epoch(
                utc_epoch_from_calendar(record)
                    + (subtract ? -delta : delta)));
            break;
        }
        case VhdlEnvironmentTimeKind::difference_seconds: {
            const auto first = unpack_calendar(
                require(time->first, "TR1"));
            const auto second = unpack_calendar(
                require(time->second, "TR2"));
            result = real_value(
                utc_epoch_from_calendar(first)
                - utc_epoch_from_calendar(second));
            break;
        }
        case VhdlEnvironmentTimeKind::time_to_seconds: {
            const auto ticks = require(time->first, "TIME_VAL")
                .known_unsigned_value();
            if (!ticks) {
                throw std::invalid_argument {
                    "STD.ENV TIME_TO_SECONDS requires a known nonnegative TIME"
                };
            }
            const auto seconds = static_cast<long double>(*ticks)
                * static_cast<long double>(
                    time_format.resolution_femtoseconds)
                / 1'000'000'000'000'000.0L;
            result = real_value(static_cast<double>(seconds));
            break;
        }
        case VhdlEnvironmentTimeKind::seconds_to_time: {
            const auto seconds = known_real(
                require(time->first, "REAL_VAL"), "REAL_VAL");
            const auto ticks = static_cast<long double>(seconds)
                * 1'000'000'000'000'000.0L
                / static_cast<long double>(
                    time_format.resolution_femtoseconds);
            if (ticks < 0.0L
                || ticks > static_cast<long double>(
                    std::numeric_limits<std::int64_t>::max())) {
                throw std::invalid_argument {
                    "STD.ENV SECONDS_TO_TIME result is outside TIME'LOW through TIME'HIGH"
                };
            }
            const auto rounded = std::round(ticks);
            if (rounded > static_cast<long double>(
                    std::numeric_limits<std::int64_t>::max())) {
                throw std::invalid_argument {
                    "STD.ENV SECONDS_TO_TIME result is outside TIME'LOW through TIME'HIGH"
                };
            }
            result = PackedLogic4::from_aval_bval(
                64U, static_cast<std::uint64_t>(rounded), 0U);
            break;
        }
        }
        storage.write_packed(time->destination, result);
    } catch (const std::invalid_argument& error) {
        storage.fail(error.what());
    }
}

void Interpreter::Impl::run_vhdl_environment_time_string(
    VhdlApiStorage& storage, const VhdlEnvironmentTimeToString& format)
{
    try {
        const auto digits = storage.packed(format.fractional_digits,
            ProcessExecutor::native_register_width).known_signed_value();
        if (!digits || *digits < 0 || *digits > 6) {
            throw std::invalid_argument {
                "STD.ENV TO_STRING FRAC_DIGITS must be in 0 through 6"
            };
        }
        storage.write_text(format.destination,
            calendar_string(
                unpack_calendar(storage.packed(format.record,
                    ProcessExecutor::native_register_width)),
                static_cast<std::uint32_t>(*digits)));
    } catch (const std::invalid_argument& error) {
        storage.fail(error.what());
    }
}

void Interpreter::Impl::run_vhdl_environment_getenv(
    VhdlApiStorage& storage, const VhdlEnvironmentGetenv& environment)
{
    const auto name = storage.text(environment.name);
    if (name.find('\0') != std::string::npos) {
        storage.fail("STD.ENV GETENV name contains an embedded null character");
    }
    // Conditional analysis identifiers take precedence over the
    // environment (IEEE 1076-2019 16.5.6).
    const auto identity = fsim::support::vhdl_tool_identity(name);
    const auto variable = identity
        ? std::optional<std::string> { std::string { *identity } }
        : fsim::support::environment_variable(name);
    const auto value = variable.value_or(std::string { });
    if (value.size() > maximum_string_bytes) {
        storage.fail("STD.ENV GETENV result exceeds the bounded string limit");
    }
    storage.write_text(environment.destination, value);
    if (environment.defined) {
        storage.write_packed(*environment.defined,
            PackedLogic4::from_aval_bval(1U, variable ? 1U : 0U, 0U));
    }
}

namespace {

struct VhdlCallPathFrame {
    SourceLocation source;
    std::string scope;
};

// The current subprogram's frame and its callers' (IEEE 1076-2019 16.5.6):
// each return address of the call stack names the Call before it and the
// debug point before that Call.
std::vector<VhdlCallPathFrame> vhdl_call_path(const ProcessProgramView& program,
    const std::vector<InstructionIndex>& call_stack,
    const SourceLocation& source, const InternedString& scope)
{
    std::vector<VhdlCallPathFrame> frames;
    frames.push_back(VhdlCallPathFrame { source, scope.str() });
    const auto& operations = program.operations();
    for (auto returns = call_stack.rbegin(); returns != call_stack.rend();
         ++returns) {
        const DebugPoint* caller = nullptr;
        for (std::size_t cursor = *returns; cursor != 0U; --cursor) {
            const auto candidate = cursor - 1U;
            const auto* call = operation_get_if<Call>(
                &std::as_const(operations)[candidate]);
            if (call == nullptr || call->return_target != *returns) {
                continue;
            }
            for (std::size_t debug_cursor = candidate; debug_cursor != 0U;
                 --debug_cursor) {
                const auto debug_candidate = debug_cursor - 1U;
                const auto* point = operation_get_if<DebugPoint>(
                    &std::as_const(operations)[debug_candidate]);
                if (point != nullptr) {
                    caller = &operations.debug_point(debug_candidate, *point);
                    break;
                }
            }
            break;
        }
        if (caller != nullptr) {
            frames.push_back(VhdlCallPathFrame { caller->source,
                operations.debug_scope(caller->scope).str() });
        }
    }
    return frames;
}

} // namespace

void Interpreter::Impl::run_vhdl_environment_get_call_path(
    VhdlApiStorage& storage, const VhdlEnvironmentGetCallPath& operation)
{
    try {
        const auto program = storage.program();
        const auto container_register_types
            = process_layout_detail::ProcessLayoutAccess::view(
                program.container_register_types());
        const auto& type = container_register_types.at(operation.destination);
        if (type.element_kind != ContainerElementKind::Aggregate
            || type.element_types.size() != 4U
            || type.member_names != std::vector<std::string> {
                "name", "file_name", "file_path", "file_line" }) {
            throw std::invalid_argument {
                "STD.ENV GET_CALL_PATH destination has an invalid profile" };
        }
        const auto frames = vhdl_call_path(program, storage.call_stack(),
            operation.source, operation.scope);
        auto value = default_container_value(type);
        resize_container_value(value, frames.size());
        for (std::size_t index = 0; index < frames.size(); ++index) {
            auto& element = value.nested_elements.at(index);
            if (element.nested_elements.size() != 4U
                || element.nested_elements[0].string_elements.size() != 1U
                || element.nested_elements[1].string_elements.size() != 1U
                || element.nested_elements[2].string_elements.size() != 1U
                || element.nested_elements[3].elements.size() != 1U) {
                throw std::invalid_argument {
                    "STD.ENV GET_CALL_PATH storage profile is invalid" };
            }
            const auto path = std::filesystem::path {
                frames[index].source.path.str() }
                .lexically_normal();
            // A frame is named by its subprogram, the root by its process
            // (IEEE 1076-2019 16.5.6).
            const auto& scope = frames[index].scope.empty()
                ? std::string { program.name() } : frames[index].scope;
            const auto leaf = scope.rfind('.');
            element.nested_elements[0].string_elements[0]
                = leaf == std::string::npos ? scope : scope.substr(leaf + 1U);
            element.nested_elements[1].string_elements[0]
                = path.filename().generic_string();
            element.nested_elements[2].string_elements[0]
                = fsim::support::vhdl_environment_file_path(path);
            element.nested_elements[3].elements[0]
                = PackedLogic4::from_aval_bval(
                    64U, frames[index].source.line, 0U);
        }
        validate_container_value(value);
        storage.write_container(operation.destination, std::move(value));
    } catch (const std::exception& error) {
        storage.fail(error.what());
    }
}

void Interpreter::Impl::run_vhdl_environment_call_path(
    VhdlApiStorage& storage, const VhdlEnvironmentCallPath& operation)
{
    const auto* call_path = &operation;
    // An element's text is its file path, the directory separator, its file
    // name, a colon, its line, a colon and its name (IEEE 1076-2019 16.5.6).
    struct Frame {
        std::string directory;
        std::string file_name;
        std::uint64_t line { };
        std::string name;
    };
    std::vector<Frame> frames;
    if (call_path->source_value) {
        const auto value = storage.container(*call_path->source_value);
        if (value.type.element_kind != ContainerElementKind::Aggregate) {
            storage.fail("STD.ENV TO_STRING call path has an invalid profile");
        }
        std::size_t first = 0U;
        std::size_t count = value.nested_elements.size();
        if (call_path->source_index) {
            const auto selected = storage.packed(*call_path->source_index,
                ProcessExecutor::native_register_width).known_signed_value();
            if (!selected || *selected < 0
                || static_cast<std::uint64_t>(*selected)
                    >= value.nested_elements.size()) {
                storage.fail("STD.ENV TO_STRING call-path index is out of range");
            }
            first = static_cast<std::size_t>(*selected);
            count = 1U;
        }
        frames.reserve(count);
        for (std::size_t index = first; index < first + count; ++index) {
            const auto& element = value.nested_elements[index];
            if (element.nested_elements.size() != 4U
                || element.nested_elements[0].string_elements.size() != 1U
                || element.nested_elements[1].string_elements.size() != 1U
                || element.nested_elements[2].string_elements.size() != 1U
                || element.nested_elements[3].elements.size() != 1U) {
                storage.fail("STD.ENV TO_STRING call path storage is invalid");
            }
            const auto line = element.nested_elements[3]
                .elements[0].known_unsigned_value();
            if (!line || *line == 0U
                || *line > std::numeric_limits<std::uint32_t>::max()) {
                storage.fail("STD.ENV TO_STRING call path line is invalid");
            }
            frames.push_back(Frame {
                element.nested_elements[2].string_elements[0],
                element.nested_elements[1].string_elements[0],
                *line,
                element.nested_elements[0].string_elements[0] });
        }
    } else {
        const auto program = storage.program();
        std::vector<VhdlCallPathFrame> current;
        try {
            current = vhdl_call_path(program, storage.call_stack(),
                call_path->source, call_path->scope);
        } catch (const std::invalid_argument& error) {
            storage.fail(error.what());
        }
        frames.reserve(current.size());
        for (const auto& frame : current) {
            const auto path = std::filesystem::path {
                frame.source.path.str() }.lexically_normal();
            const auto& scope = frame.scope.empty()
                ? std::string { program.name() } : frame.scope;
            const auto leaf = scope.rfind('.');
            frames.push_back(Frame {
                fsim::support::vhdl_environment_file_path(path),
                path.filename().generic_string(),
                frame.source.line,
                leaf == std::string::npos ? scope : scope.substr(leaf + 1U) });
        }
    }
    const auto separator = storage.text(call_path->separator);
    std::string text;
    for (std::size_t index = 0; index < frames.size(); ++index) {
        const auto& frame = frames[index];
        const auto line = std::to_string(frame.line);
        const auto required = frame.directory.size()
            + frame.file_name.size() + line.size() + frame.name.size()
            + 3U + (index == 0U ? 0U : separator.size());
        if (required > maximum_string_bytes
            || text.size() > maximum_string_bytes - required) {
            storage.fail(
                "STD.ENV call-path text exceeds the bounded string limit");
        }
        if (index != 0U) {
            text += separator;
        }
        text += frame.directory;
        text += '/';
        text += frame.file_name;
        text += ':';
        text += line;
        text += ':';
        text += frame.name;
    }
    storage.write_text(call_path->destination, text);
}

void Interpreter::Impl::run_vhdl_environment_directory(
    VhdlApiStorage& storage, const VhdlEnvironmentDirectory& operation)
{
    const auto* directory = &operation;
    const auto write_result = [&](const std::uint64_t value) {
        if (!directory->result) {
            throw std::invalid_argument {
                "STD.ENV directory operation is missing its result"
            };
        }
        const auto width = directory->kind
                == VhdlEnvironmentDirectoryKind::item_exists
                || directory->kind
                    == VhdlEnvironmentDirectoryKind::item_is_directory
                || directory->kind
                    == VhdlEnvironmentDirectoryKind::item_is_file
            ? 1U : 3U;
        storage.write_packed(*directory->result,
            PackedLogic4::from_aval_bval(width, value, 0U));
    };
    const auto path_text = [&]() -> std::string {
        if (!directory->path) {
            throw std::invalid_argument {
                "STD.ENV directory operation is missing PATH"
            };
        }
        return storage.text(*directory->path);
    };
    const auto option = [&]() {
        if (!directory->option) {
            return false;
        }
        const auto known = storage.packed(*directory->option,
            ProcessExecutor::native_register_width).known_unsigned_value();
        if (!known || *known > 1U) {
            throw std::invalid_argument {
                "STD.ENV directory option must be a known BOOLEAN"
            };
        }
        return *known != 0U;
    };
    try {
        using Kind = VhdlEnvironmentDirectoryKind;
        if (directory->kind == Kind::separator) {
            if (!directory->string_result) {
                throw std::invalid_argument {
                    "STD.ENV DIR_SEPARATOR is missing its result"
                };
            }
            storage.write_text(*directory->string_result,
                std::string(1U,
                    std::filesystem::path::preferred_separator));
            return;
        }
        if (directory->kind == Kind::get_working_directory) {
            if (!directory->string_result) {
                throw std::invalid_argument {
                    "STD.ENV DIR_WORKINGDIR is missing its result"
                };
            }
            storage.write_text(*directory->string_result,
                fsim::support::path_to_utf8(vhdl_working_directory));
            return;
        }
        if (directory->kind == Kind::close) {
            if (!directory->directory) {
                throw std::invalid_argument {
                    "STD.ENV DIR_CLOSE is missing DIR"
                };
            }
            auto value = storage.container(*directory->directory);
            value.string_elements.clear();
            storage.write_container(*directory->directory, std::move(value));
            return;
        }

        std::error_code error;
        const auto resolved = vhdl_directory_path(
            file_root, vhdl_working_directory, path_text(), error);
        if (directory->kind == Kind::item_exists
            || directory->kind == Kind::item_is_directory
            || directory->kind == Kind::item_is_file) {
            bool result = false;
            if (resolved) {
                if (directory->kind == Kind::item_exists) {
                    result = support::native_fs::exists(*resolved, error);
                } else if (directory->kind == Kind::item_is_directory) {
                    result = support::native_fs::is_directory(*resolved, error);
                } else {
                    result = support::native_fs::is_regular_file(*resolved, error);
                }
            }
            write_result(!error && result ? 1U : 0U);
            return;
        }
        if (directory->kind == Kind::open) {
            std::uint64_t status = 0U;
            if (!resolved) {
                status = vhdl_access_denied(error) ? 3U
                    : error == std::errc::no_such_file_or_directory
                    ? 1U
                    : 4U;
            } else if (!support::native_fs::exists(*resolved, error)) {
                status = error && vhdl_access_denied(error) ? 3U : 1U;
            } else if (!support::native_fs::is_directory(*resolved, error)) {
                status = error && vhdl_access_denied(error) ? 3U : 2U;
            } else {
                if (!directory->directory) {
                    throw std::invalid_argument {
                        "STD.ENV DIR_OPEN is missing DIR"
                    };
                }
                auto value = storage.container(*directory->directory);
                std::vector<std::string> items;
                std::size_t text_bytes = 0U;
                for (auto iterator = support::native_fs::directory_iterator(
                         *resolved, error),
                     end = std::filesystem::directory_iterator {};
                     !error && iterator != end; iterator.increment(error)) {
                    auto item = fsim::support::path_to_utf8(
                        iterator->path().filename());
                    if (items.size() >= vhdl_directory_item_limit
                        || item.size() > vhdl_directory_text_limit
                        || text_bytes > vhdl_directory_text_limit
                            - item.size()) {
                        error = std::make_error_code(
                            std::errc::value_too_large);
                        break;
                    }
                    text_bytes += item.size();
                    items.push_back(std::move(item));
                }
                if (error) {
                    status = vhdl_access_denied(error) ? 3U : 4U;
                } else {
                    std::sort(items.begin(), items.end());
                    value.elements.clear();
                    value.nested_elements.clear();
                    value.keys.clear();
                    value.string_keys.clear();
                    value.string_elements.clear();
                    value.string_elements.reserve(items.size() + 1U);
                    value.string_elements.push_back(
                        fsim::support::path_to_utf8(*resolved));
                    value.string_elements.insert(
                        value.string_elements.end(),
                        std::make_move_iterator(items.begin()),
                        std::make_move_iterator(items.end()));
                    validate_container_value(value);
                    storage.write_container(*directory->directory, std::move(value));
                }
            }
            write_result(status);
            return;
        }
        if (directory->kind == Kind::set_working_directory) {
            std::uint64_t status = 0U;
            if (!resolved) {
                status = vhdl_access_denied(error) ? 3U
                    : error == std::errc::no_such_file_or_directory
                    ? 1U
                    : 4U;
            } else if (!support::native_fs::exists(*resolved, error)) {
                status = error && vhdl_access_denied(error) ? 3U : 1U;
            } else if (!support::native_fs::is_directory(*resolved, error)) {
                status = error && vhdl_access_denied(error) ? 3U : 2U;
            } else {
                vhdl_working_directory = *resolved;
            }
            write_result(status);
            return;
        }
        if (directory->kind == Kind::create_directory) {
            std::uint64_t status = 0U;
            if (!resolved) {
                status = vhdl_access_denied(error) ? 2U : 3U;
            } else if (support::native_fs::exists(*resolved, error)) {
                status = error && vhdl_access_denied(error) ? 2U : 1U;
            } else {
                const bool created = option()
                    ? support::native_fs::create_directories(*resolved, error)
                    : support::native_fs::create_directory(*resolved, error);
                if (error || !created) {
                    status = vhdl_access_denied(error) ? 2U : 3U;
                }
            }
            write_result(status);
            return;
        }
        // The workspace's library and snapshot store (.fsim) the run uses
        // (owner 12-02): its folder and everything in it.
        const auto in_workspace_store = [&](const std::filesystem::path& path) {
            return !file_root.empty()
                && vhdl_path_below_root(file_root / ".fsim", path);
        };
        if (directory->kind == Kind::delete_directory) {
            std::uint64_t status = 0U;
            if (!resolved) {
                status = vhdl_access_denied(error) ? 3U : 4U;
            } else if (vhdl_path_below_root(*resolved, file_root)
                || vhdl_path_below_root(
                    *resolved, vhdl_working_directory)
                || in_workspace_store(*resolved)) {
                // The workspace root, a directory holding it (reachable by
                // an absolute name or `..`), the workspace's .fsim store
                // and what it holds, and the logical working directory's
                // chain are never deleted (owner 12-02, gate BE NGF 56):
                // STATUS_ACCESS_DENIED.
                status = 3U;
            } else if (!support::native_fs::is_directory(*resolved, error)) {
                status = error && vhdl_access_denied(error) ? 3U : 1U;
            } else if (option()) {
                static_cast<void>(
                    support::native_fs::remove_all(*resolved, error));
                if (error) {
                    status = vhdl_access_denied(error) ? 3U : 4U;
                }
            } else if (!support::native_fs::remove(*resolved, error)) {
                status = error == std::errc::directory_not_empty
                    ? 2U : vhdl_access_denied(error) ? 3U : 4U;
            }
            write_result(status);
            return;
        }
        if (directory->kind == Kind::delete_file) {
            std::uint64_t status = 0U;
            if (!resolved) {
                status = vhdl_access_denied(error) ? 2U : 3U;
            } else if (in_workspace_store(*resolved)) {
                // A file of the workspace's .fsim store (owner 12-02).
                status = 2U;
            } else if (!support::native_fs::is_regular_file(*resolved, error)) {
                status = error && vhdl_access_denied(error) ? 2U : 1U;
            } else if (!support::native_fs::remove(*resolved, error)) {
                status = vhdl_access_denied(error) ? 2U : 3U;
            }
            write_result(status);
            return;
        }
        throw std::invalid_argument {
            "STD.ENV directory operation kind is invalid"
        };
    } catch (const std::exception& error) {
        storage.fail(error.what());
    }
}

void Interpreter::Impl::handle_boundary(
    ProcessState& process,
    const InstructionIndex instruction,
    const InstructionIndex next_instruction)
{
    if (instruction >= process.program().operations().size()) {
        process.pc = instruction;
        fail(process, "executor returned an invalid boundary instruction");
    }

    const auto& operation
        = std::as_const(process.program().operations())[instruction];
    const auto ensure_dynamic_wait_state = [&]() -> ProcessDynamicWaitState& {
        const auto resume_pc = process.pc;
        process.pc = instruction;
        auto& dynamic_wait = process.cold().ensure_dynamic_wait_state();
        process.pc = resume_pc;
        return dynamic_wait;
    };
    const auto* dynamic_call = fsim::runtime::simir::operation_get_if<Call>(&operation);
    const auto* dynamic_return = fsim::runtime::simir::operation_get_if<Return>(&operation);
    const auto* frame_push = fsim::runtime::simir::operation_get_if<CallableFramePush>(&operation);
    const auto* frame_pop = fsim::runtime::simir::operation_get_if<CallableFramePop>(&operation);
    const bool callable_boundary = (dynamic_call && dynamic_call->stack.capacity == 0)
        || (dynamic_return && dynamic_return->stack.capacity == 0)
        || frame_push || frame_pop;
    const auto expected_next = callable_boundary
        ? instruction
        : instruction + 1;
    if (instruction == std::numeric_limits<InstructionIndex>::max()
        || next_instruction != expected_next) {
        process.pc = instruction;
        fail(
            process,
            "executor returned a non-sequential boundary resume instruction");
    }

    process.pc = callable_boundary ? instruction : next_instruction;
    if (dynamic_call && dynamic_call->stack.capacity == 0) {
        execute_dynamic_call(process, *dynamic_call);
        return;
    }
    if (dynamic_return && dynamic_return->stack.capacity == 0) {
        execute_dynamic_return(process, *dynamic_return);
        return;
    }
    if (frame_push) {
        if (jit_skip_callable_frames) {
            ++process.pc;
            return;
        }
        push_callable_frame(process, *frame_push);
        return;
    }
    if (frame_pop) {
        if (jit_skip_callable_frames) {
            ++process.pc;
            return;
        }
        pop_callable_frame(process, *frame_pop);
        return;
    }
    if (const auto* read = operation_get_if<ReadSignal>(&operation);
        read && read->kind != SignalReadKind::current) {
        execute_sampled_read(process, *read);
        return;
    }
    if (const auto* report = operation_get_if<Report>(&operation);
        report && report->severity == AssertionSeverity::failure) {
        return;
    }
    if (const auto* sample
        = fsim::runtime::simir::operation_get_if<CoverageSample>(&operation)) {
        if (!coverage_sample_hook) {
            process.pc = instruction;
            fail(process, "coverage sampling service is unavailable");
        }
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "coverage sampling boundary requires an executor");
        }
        std::vector<PackedLogic4> actuals;
        actuals.reserve(sample->actuals.size());
        for (std::size_t index = 0; index < sample->actuals.size(); ++index) {
            actuals.push_back(process.executor->read_register(
                sample->actuals[index], sample->actual_widths[index]));
        }
        coverage_sample_hook(
            sample->instance_identity, actuals, sample->signed_actuals,
            sample->scalar_kinds, sample->enum_values,
            sample->trigger, scheduler.now(), scheduler.delta());
        return;
    }
    if (fsim::runtime::simir::operation_holds<CodeCoverageHit>(operation)
        || fsim::runtime::simir::operation_holds<CodeCoverageToggle>(
            operation)) {
        process.pc = instruction;
        fail(process, "code coverage counter service is unavailable");
    }
    if (const auto* query
        = fsim::runtime::simir::operation_get_if<CoverageQuery>(&operation)) {
        if (query->kind > CoverageQueryKind::covergroup_instance
            || (query->kind >= CoverageQueryKind::covergroup_type
                && query->identity.empty())) {
            process.pc = instruction;
            fail(process, "coverage query kind is invalid");
        }
        if (!coverage_query_hook) {
            process.pc = instruction;
            fail(process, "coverage query service is unavailable");
        }
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "coverage query boundary requires an executor");
        }
        auto value = coverage_query_hook(*query);
        if (value.width() != 64U || value.is_logic9()) {
            process.pc = instruction;
            fail(process, "coverage query service returned an invalid real payload");
        }
        process.executor->write_register(query->destination, value);
        return;
    }
    if (const auto* option
        = fsim::runtime::simir::operation_get_if<CoverageOption>(&operation)) {
        if (!coverage_option_hook || !process.executor) {
            process.pc = instruction;
            fail(process, "coverage option service is unavailable");
        }
        const bool text = support::coverage_option_string(option->option);
        PackedLogic4 value;
        std::string string;
        if (option->write && text) {
            string = process.executor->read_string_register(option->text);
        } else if (option->write) {
            value = process.executor->read_register(option->value, 32U);
        }
        if (option->write && option->nonblocking) {
            // `v.option.m <= e` (IEEE 1800-2023 10.4.2): the value
            // evaluated now, set in the time slot's NBA region (4.4.2.6).
            const auto origin = capture_signal_change_origin(
                process.id, SignalUpdateDomain::systemverilog_nba);
            scheduler.schedule_systemverilog(origin.phase, process.id,
                [this, deferred = *option, deferred_value = std::move(value),
                    deferred_text = std::move(string)](Scheduler&) mutable {
                    coverage_option_hook(deferred, deferred_value, deferred_text);
                });
            return;
        }
        coverage_option_hook(*option, value, string);
        if (!option->write && text) {
            process.executor->write_string_register(option->text, string);
        } else if (!option->write) {
            if (value.width() != 32U || value.is_logic9()) {
                process.pc = instruction;
                fail(process, "coverage option service returned an invalid value");
            }
            process.executor->write_register(option->value, value);
        }
        return;
    }
    if (const auto* api
        = fsim::runtime::simir::operation_get_if<VhdlPslApi>(&operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_psl_api(storage, *api);
        return;
    }
    if (const auto* sample
        = fsim::runtime::simir::operation_get_if<VhdlPslSample>(&operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_psl_sample(storage, process.id, *sample);
        return;
    }
    if (const auto* api
        = fsim::runtime::simir::operation_get_if<VhdlAssertApi>(&operation)) {
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "VHDL assert API boundary requires an executor");
        }
        execute_vhdl_assert_api(process, *api);
        return;
    }
    if (const auto* api
        = fsim::runtime::simir::operation_get_if<VhdlReflectionApi>(&operation)) {
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "VHDL reflection boundary requires an executor");
        }
        execute_vhdl_reflection_api(process, *api);
        return;
    }
    if (const auto* control
        = fsim::runtime::simir::operation_get_if<CoverageControl>(
            &operation)) {
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "coverage control boundary requires an executor");
        }
        const auto decode = [&](const RegisterId id)
            -> std::optional<std::int32_t> {
            const auto value = process.executor->read_register(id, 32U);
            if (value.width() != 32U || value.is_logic9()) {
                return std::nullopt;
            }
            const auto word = value.low_word();
            if (word.bval != 0U) {
                return std::nullopt;
            }
            return static_cast<std::int32_t>(
                static_cast<std::uint32_t>(word.aval));
        };
        const auto command = decode(control->command);
        const auto coverage_type = decode(control->coverage_type);
        const auto scope = decode(control->scope);
        auto status = static_cast<std::int32_t>(
            SystemVerilogCoverageStatus::error);
        if (command && coverage_type && scope) {
            CoverageControlEvent event;
            event.command = *command;
            event.coverage_type = *coverage_type;
            event.scope = *scope;
            event.selector = process.executor->read_string_register(
                control->selector);
            event.instance_context = control->instance_context;
            event.selector_is_instance = control->selector_is_instance;
            status = control_coverage(event);
        }
        process.executor->write_register(
            control->destination,
            PackedLogic4::from_aval_bval(
                32U, static_cast<std::uint32_t>(status), 0U));
        return;
    }
    if (const auto* access
        = fsim::runtime::simir::operation_get_if<CoverageAccess>(
            &operation)) {
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "coverage access boundary requires an executor");
        }
        const auto value = process.executor->read_register(
            access->coverage_type, 32U);
        auto status = static_cast<std::int32_t>(
            SystemVerilogCoverageStatus::error);
        if (value.width() == 32U && !value.is_logic9()
            && value.low_word().bval == 0U) {
            CoverageAccessEvent event;
            event.kind = access->kind;
            event.coverage_type = static_cast<std::int32_t>(
                static_cast<std::uint32_t>(value.low_word().aval));
            if (access->scope && access->selector) {
                const auto scope_value = process.executor->read_register(
                    *access->scope, 32U);
                if (scope_value.width() == 32U
                    && !scope_value.is_logic9()
                    && scope_value.low_word().bval == 0U) {
                    event.scope = static_cast<std::int32_t>(
                        static_cast<std::uint32_t>(
                            scope_value.low_word().aval));
                }
                event.selector = process.executor->read_string_register(
                    *access->selector);
                event.instance_context = access->instance_context;
                event.selector_is_instance = access->selector_is_instance;
            }
            if (access->filename) {
                event.filename = process.executor->read_string_register(
                    *access->filename);
            }
            if ((!access->scope && !access->selector)
                || (event.scope && !event.selector.empty())) {
                status = access_coverage(event);
            }
        }
        process.executor->write_register(
            access->destination,
            PackedLogic4::from_aval_bval(
                32U, static_cast<std::uint32_t>(status), 0U));
        return;
    }
    if (const auto* query
        = fsim::runtime::simir::operation_get_if<PlusArgSelect>(&operation)) {
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "plusarg boundary requires an executor");
        }
        if (query->host_value != 0U) {
            // $reset_count and $reset_value (IEEE 1800-2023 D.8).
            write_process_register(process, query->destination,
                PackedLogic4::from_aval_bval(32,
                    static_cast<std::uint32_t>(query->host_value == 1U
                            ? reset_count_result
                            : reset_value_result),
                    0));
            return;
        }
        const auto selected = select_plusarg(plusargs,
            process.executor->read_string_register(query->query),
            query->format_query);
        if (query->selected) {
            process.executor->write_string_register(
                *query->selected, selected.value_or(std::string_view { }));
        }
        write_process_register(
            process,
            query->destination,
            PackedLogic4::from_aval_bval(32, selected ? 1U : 0U, 0));
        return;
    }
    if (const auto* command
        = fsim::runtime::simir::operation_get_if<SystemCommand>(&operation)) {
        if (!system_command_hook) {
            process.pc = instruction;
            fail(process, "$system service is unavailable");
        }
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "$system boundary requires an executor");
        }
        std::optional<std::string> owned_text;
        if (command->command) {
            owned_text = process.executor->read_string_register(
                *command->command);
        }
        const auto status = system_command_hook(
            owned_text
                ? std::optional<std::string_view> { *owned_text }
                : std::nullopt);
        if (command->destination) {
            process.executor->write_register(
                *command->destination,
                PackedLogic4::from_aval_bval(
                    32, static_cast<std::uint32_t>(status), 0));
        }
        return;
    }
    if (const auto* control
        = fsim::runtime::simir::operation_get_if<VcdControl>(&operation)) {
        if (!vcd_control_hook || !process.executor) {
            process.pc = instruction;
            fail(process, "VCD control service is unavailable");
        }
        VcdControlEvent event;
        event.kind = control->kind;
        if (control->filename) {
            event.filename = process.executor->read_string_register(
                *control->filename);
        }
        if (control->value) {
            const auto converted = process.executor
                                       ->read_register(*control->value, 64U)
                                       .known_unsigned_value();
            if (!converted) {
                process.pc = instruction;
                fail(process,
                    "VCD control value must be a known unsigned 64-bit integer");
            }
            event.value = *converted;
        }
        control_vcd(process.id, *control, std::move(event));
        return;
    }
    if (const auto* control
        = fsim::runtime::simir::operation_get_if<CoverageDatabaseControl>(
            &operation)) {
        if (!coverage_database_control_hook || !process.executor) {
            process.pc = instruction;
            fail(process, "coverage database service is unavailable");
        }
        coverage_database_control_hook({ control->kind,
            process.executor->read_string_register(control->filename) });
        return;
    }
    if (const auto* queue
        = fsim::runtime::simir::operation_get_if<StochasticQueueOperation>(
            &operation)) {
        execute_stochastic_queue(process, *queue);
        return;
    }
    if (const auto* sva
        = fsim::runtime::simir::operation_get_if<SvaOperation>(&operation)) {
        execute_sva(process, *sva);
        return;
    }
    if (const auto* pla
        = fsim::runtime::simir::operation_get_if<PlaEvaluate>(&operation)) {
        execute_pla(process, *pla);
        return;
    }
    if (const auto* distribution = operation_get_if<RandomDistribution>(&operation)) {
        execute_random_distribution(process, *distribution); return;
    }
    if (const auto* format
        = fsim::runtime::simir::operation_get_if<TimeFormatControl>(
            &operation)) {
        if (!process.executor) {
            process.pc = instruction;
            fail(process, "$timeformat boundary requires an executor");
        }
        const auto decode = [&](const RegisterId id, const char* name) {
            const auto value = process.executor->read_register(id, 32);
            const auto word = value.low_word();
            if (word.bval != 0) {
                process.pc = instruction;
                fail(
                    process,
                    std::string { "$timeformat " } + name
                        + " must be a known 32-bit value");
            }
            return static_cast<std::uint32_t>(word.aval);
        };
        const auto units = static_cast<std::int32_t>(
            decode(format->units, "units"));
        const auto precision = decode(format->precision, "precision");
        const auto minimum_width = decode(
            format->minimum_width, "minimum width");
        const auto suffix = process.executor->read_string_register(
            format->suffix);
        if (units < -15 || units > 0
            || precision > maximum_string_bytes
            || minimum_width > maximum_string_bytes
            || suffix.size() > maximum_string_bytes) {
            process.pc = instruction;
            fail(
                process,
                "$timeformat arguments exceed their supported IEEE profile");
        }
        time_format.units = units;
        time_format.precision = precision;
        time_format.suffix = suffix;
        time_format.minimum_width = minimum_width;
        return;
    }
    if (const auto* point = fsim::runtime::simir::operation_get_if<DebugPoint>(&operation)) {
        const auto& actual_point = process.program().operations().debug_point(
            instruction, *point);
        if (actual_point.kind == DebugPointKind::block_entry) {
            return;
        }
        // A thread leaving a disable target tells the foreign observers
        // (IEEE 1800-2023 38.36.1 cbDisable), as the kernel's probe plan
        // does; the process stays at its last statement.
        if (actual_point.kind == DebugPointKind::block_exit) {
            notify_execution_point(process, instruction,
                ExecutionPointKind::block_exit, actual_point.source,
                process.program().operations().debug_scope(actual_point.scope));
            return;
        }
        // A wait's deadline stays: a function its condition calls has
        // statements too, and each wait drops the deadline of the one before.
        auto& cold = process.cold();
        // A frame or constructor point only informs the foreign observers:
        // the process stays at its last statement, as in the kernel.
        const bool probe_only = actual_point.kind == DebugPointKind::frame_entry
            || actual_point.kind == DebugPointKind::frame_exit
            || actual_point.kind == DebugPointKind::class_constructed
            || actual_point.kind == DebugPointKind::assertion_pass
            || actual_point.kind == DebugPointKind::assertion_fail
            || actual_point.kind == DebugPointKind::call_value;
        if (!probe_only) {
            cold.current_source = actual_point.source;
            cold.current_scope = process.program().operations().debug_scope(
                actual_point.scope);
        }
        auto kind = ExecutionPointKind::statement;
        switch (actual_point.kind) {
        case DebugPointKind::statement:
            kind = ExecutionPointKind::statement;
            break;
        case DebugPointKind::call:
            kind = ExecutionPointKind::call;
            break;
        case DebugPointKind::wait:
            kind = ExecutionPointKind::wait;
            break;
        case DebugPointKind::assertion:
            kind = ExecutionPointKind::assertion;
            break;
        case DebugPointKind::process_entry:
            kind = ExecutionPointKind::process_entry;
            break;
        case DebugPointKind::call_return:
            kind = ExecutionPointKind::call_return;
            break;
        case DebugPointKind::frame_entry:
            kind = ExecutionPointKind::frame_start;
            break;
        case DebugPointKind::frame_exit:
            kind = ExecutionPointKind::frame_end;
            break;
        case DebugPointKind::class_constructed:
            kind = ExecutionPointKind::object_created;
            break;
        case DebugPointKind::assertion_pass:
            kind = ExecutionPointKind::assertion_pass;
            break;
        case DebugPointKind::assertion_fail:
            kind = ExecutionPointKind::assertion_fail;
            break;
        case DebugPointKind::call_value:
            kind = ExecutionPointKind::call_value;
            break;
        case DebugPointKind::block_entry:
        case DebugPointKind::block_exit:
            break;
        }
        if (probe_only) {
            notify_execution_point(process, instruction, kind,
                actual_point.source,
                process.program().operations().debug_scope(actual_point.scope),
                actual_point.callee.str(), &actual_point);
            return;
        }
        notify_execution_point(
            process, instruction, kind, process.cold().current_source,
            process.cold().current_scope, actual_point.callee.str(),
            &actual_point);
        if (scheduler.stop_requested()) {
            queue_current(process.id);
        }
        return;
    }
    if (const auto* wait = fsim::runtime::simir::operation_get_if<WaitRegion>(&operation)) {
        clear_wait_timeout(process);
        const auto current = scheduler.current_phase();
        // A process already in the target region continues there.
        if (current && wait->phase == *current) {
            queue_current(process.id);
            return;
        }
        if (!current || wait->phase < *current) {
            process.pc = instruction;
            fail(process, "WaitRegion must target a later scheduler region");
        }
        process.status = ProcessStatus::waiting;
        // Hosted tier: the kernel resumes the process in the region (S25).
        if (static_kernel_hosts(process.id)
            && static_kernel->enqueue_hosted_region(process.id, wait->phase)) {
            notify_execution_point(
                process, instruction, ExecutionPointKind::process_suspend,
                process.cold().current_source);
            return;
        }
        process.queued = true;
        const auto task = events::make<events::ProcessRegionResume>(
            events::ProcessRegionResume::Payload { this, process.id });
        if (process.program().scheduling_domain()
            == ProcessSchedulingDomain::systemverilog) {
            scheduler.schedule_internal_systemverilog(
                wait->phase, process.id, task);
        } else {
            scheduler.schedule_internal(
                wait->phase, process.id, task);
        }
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (const auto* wait = fsim::runtime::simir::operation_get_if<WaitFor>(&operation)) {
        clear_wait_timeout(process);
        auto delay = wait->delay;
        if (wait->source) {
            try {
                const auto payload = process.executor
                    ? process.executor->read_register(
                          *wait->source, wait->source_width)
                    : get_register(process, *wait->source);
                delay = normalized_dynamic_wait_delay(*wait, payload);
            } catch (const std::exception& error) {
                process.pc = instruction;
                fail(process, error.what());
            }
        }
        if (delay == 0) {
            process.status = ProcessStatus::waiting;
            queue_zero_delay_resume(process);
            notify_execution_point(
                process, instruction, ExecutionPointKind::process_suspend,
                process.cold().current_source);
            return;
        }
        // A wait that would end beyond the last representable time never
        // resumes: simulation stops at TIME'HIGH (IEEE 1076-2008 14.7.5.1).
        if (delay
            > std::numeric_limits<SimulationTick>::max() - scheduler.now()) {
            process.status = ProcessStatus::waiting;
            notify_execution_point(
                process, instruction, ExecutionPointKind::process_suspend,
                process.cold().current_source);
            return;
        }
        queue_timeout(process, scheduler.now() + delay);
        process.status = ProcessStatus::waiting;
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (const auto* element
        = fsim::runtime::simir::operation_get_if<EventArrayElement>(&operation)) {
        // The element of a named-event array a run-time index selects (IEEE
        // 1800-2023 7.4, 15.5); an invalid index selects none (7.4.6).
        PackedLogic4 index;
        try {
            index = process.executor
                ? process.executor->read_register(
                      element->index, element->index_width)
                : get_register(process, element->index);
        } catch (const std::exception& error) {
            process.pc = instruction;
            fail(process, error.what());
        }
        const auto signal = event_array_element_signal(*element, index);
        switch (element->operation) {
        case EventArrayOperation::wait:
            // `@(e[i])` (9.4.2): without an element the wait never resumes.
            clear_wait_timeout(process);
            process.status = ProcessStatus::waiting;
            if (signal) {
                auto& dynamic_wait = ensure_dynamic_wait_state();
                process.waiting_on_signal = true;
                dynamic_wait.dynamic_sensitivity.clear();
                const auto identity = get_signal(*signal).event_variable
                    ? event_identities.at(*signal)
                    : std::optional<SignalId> { *signal };
                if (identity) {
                    dynamic_wait.dynamic_sensitivity.push_back(
                        { *identity, EdgeKind::any });
                }
                register_dynamic_wait_fanout(process);
            }
            notify_execution_point(
                process, instruction, ExecutionPointKind::process_suspend,
                process.cold().current_source);
            return;
        case EventArrayOperation::trigger:
        case EventArrayOperation::trigger_nonblocking:
            // `-> e[i]` and `->> e[i]` (15.5.1), as for a named event.
            if (signal) {
                auto value = unary_not(logical_signal_value(*signal));
                if (element->operation == EventArrayOperation::trigger) {
                    commit_driver(process.id, *signal, std::move(value));
                } else if (element->delay) {
                    schedule_after_update(process.id, *signal, std::move(value),
                        std::nullopt, SignalUpdateDomain::systemverilog_nba,
                        *element->delay);
                } else {
                    stage_update(process.id, *signal, std::move(value),
                        SignalUpdateDomain::systemverilog_nba);
                }
            }
            process.status = ProcessStatus::running;
            return;
        case EventArrayOperation::object:
            if (!element->destination) {
                process.pc = instruction;
                fail(process, "EventArrayElement event object has no destination");
            }
            write_process_register(process, *element->destination,
                PackedLogic4::from_aval_bval(
                    64, signal ? named_event_object(*signal) : 0U, 0));
            process.status = ProcessStatus::running;
            return;
        case EventArrayOperation::triggered:
            // `e[i].triggered` (15.5.3).
            if (!element->destination) {
                process.pc = instruction;
                fail(process, "EventArrayElement triggered state has no destination");
            }
            write_process_register(process, *element->destination,
                PackedLogic4::from_aval_bval(1,
                    signal && event_triggered_now(*signal) ? 1U : 0U, 0));
            process.status = ProcessStatus::running;
            return;
        }
        process.pc = instruction;
        fail(process, "EventArrayElement has an invalid operation");
    }
    if (const auto* wait = fsim::runtime::simir::operation_get_if<WaitOn>(&operation)) {
        if (wait->signals.empty() && !wait->timeout) {
            process.pc = instruction;
            fail(
                process,
                "WaitOn requires at least one signal or a timeout");
        }
        if (!wait->edges.empty()
            && wait->edges.size() != wait->signals.size()) {
            process.pc = instruction;
            fail(process, "WaitOn edge count must match its signal count");
        }
        if (!wait->timeout
            && (wait->timeout_result
                || wait->timeout_origin)) {
            process.pc = instruction;
            fail(
                process,
                "WaitOn timeout metadata requires a timeout");
        }
        if (wait->timeout_origin
            && !wait->timeout_result) {
            process.pc = instruction;
            fail(
                process,
                "WaitOn timeout rearm requires a result register");
        }
        if (wait->timeout_origin) {
            if (*wait->timeout_origin >= instruction) {
                process.pc = instruction;
                fail(
                    process,
                    "WaitOn timeout origin must precede its rearm");
            }
            const auto* origin = fsim::runtime::simir::operation_get_if<WaitOn>(
                &std::as_const(process.program().operations())[
                    *wait->timeout_origin]);
            if (origin == nullptr
                || !origin->timeout
                || origin->timeout_origin
                || origin->timeout != wait->timeout
                || origin->timeout_result
                    != wait->timeout_result
                || origin->timeout_source != wait->timeout_source
                || origin->signals != wait->signals
                || origin->edges != wait->edges) {
                process.pc = instruction;
                fail(
                    process,
                    "WaitOn timeout rearm does not match its origin");
            }
        }
        auto& dynamic_wait = ensure_dynamic_wait_state();
        process.waiting_on_signal = true;
        process.status = ProcessStatus::waiting;
        dynamic_wait.dynamic_sensitivity.clear();
        dynamic_wait.dynamic_sensitivity.reserve(wait->signals.size());
        for (std::size_t index = 0; index < wait->signals.size(); ++index) {
            const auto source_signal = signal_of(process, wait->signals[index]);
            const auto& source = get_signal(source_signal);
            const auto identity = source.event_variable
                ? event_identities.at(source_signal)
                : std::optional<SignalId> { source_signal };
            const auto edge = wait->edges.empty() ? EdgeKind::any : wait->edges[index];
            switch (edge) {
            case EdgeKind::any:
            case EdgeKind::transaction:
                break;
            case EdgeKind::posedge:
            case EdgeKind::negedge:
            case EdgeKind::rising:
            case EdgeKind::falling:
                if (source.initial_value.width() == 0U) {
                    process.pc = instruction;
                    fail(process, "WaitOn edge requires a non-empty signal");
                }
                break;
            default:
                process.pc = instruction;
                fail(process, "WaitOn has an invalid edge kind");
            }
            if (identity) {
                dynamic_wait.dynamic_sensitivity.push_back(
                    { *identity, edge });
            }
        }
        std::sort(
            dynamic_wait.dynamic_sensitivity.begin(),
            dynamic_wait.dynamic_sensitivity.end(),
            [](const Sensitivity& lhs, const Sensitivity& rhs) {
                return lhs.signal < rhs.signal
                    || (lhs.signal == rhs.signal
                        && lhs.edge < rhs.edge);
            });
        dynamic_wait.dynamic_sensitivity.erase(
            std::unique(
                dynamic_wait.dynamic_sensitivity.begin(),
                dynamic_wait.dynamic_sensitivity.end(),
                [](const Sensitivity& lhs, const Sensitivity& rhs) {
                    return lhs.signal == rhs.signal
                        && lhs.edge == rhs.edge;
                }),
            dynamic_wait.dynamic_sensitivity.end());
        register_dynamic_wait_fanout(process);
        if (wait->timeout) {
            if (wait->timeout_origin) {
                rearm_wait_timeout(
                    process,
                    instruction,
                    *wait->timeout_origin,
                    wait->timeout_result);
            } else {
                auto timeout = *wait->timeout;
                if (wait->timeout_source) {
                    // A runtime TIME timeout (IEEE 1076-2019 10.2); the
                    // lowering has already rejected a negative value.
                    WaitFor scale;
                    scale.delay = 1U;
                    scale.source = wait->timeout_source;
                    scale.source_width = wait->timeout_source_width;
                    scale.source_signed = true;
                    try {
                        const auto payload = process.executor
                            ? process.executor->read_register(
                                  *wait->timeout_source,
                                  wait->timeout_source_width)
                            : get_register(process, *wait->timeout_source);
                        timeout = normalized_dynamic_wait_delay(scale, payload);
                    } catch (const std::exception& error) {
                        process.pc = instruction;
                        fail(process, error.what());
                    }
                }
                begin_wait_timeout(
                    process,
                    instruction,
                    timeout,
                    wait->timeout_result);
            }
        } else {
            clear_wait_timeout(process);
        }
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (const auto* wait = fsim::runtime::simir::operation_get_if<WaitPla>(
            &operation)) {
        clear_wait_timeout(process);
        (void)get_container_object(wait->memory);
        auto& dynamic_wait = ensure_dynamic_wait_state();
        process.waiting_on_signal = true;
        process.status = ProcessStatus::waiting;
        dynamic_wait.waiting_on_container = wait->memory;
        dynamic_wait.dynamic_sensitivity.clear();
        dynamic_wait.dynamic_sensitivity.reserve(wait->signals.size());
        for (const auto signal : signal_ids(wait->signals)) {
            (void)get_signal(signal);
            dynamic_wait.dynamic_sensitivity.push_back(
                { signal, EdgeKind::any });
        }
        std::ranges::sort(
            dynamic_wait.dynamic_sensitivity,
            [](const Sensitivity& lhs, const Sensitivity& rhs) {
                return lhs.signal < rhs.signal;
            });
        dynamic_wait.dynamic_sensitivity.erase(
            std::ranges::unique(dynamic_wait.dynamic_sensitivity).begin(),
            dynamic_wait.dynamic_sensitivity.end());
        register_dynamic_wait_fanout(process);
        auto& memory_waiters = container_dynamic_fanout.at(wait->memory);
        if (std::ranges::find(memory_waiters, process.id)
            == memory_waiters.end()) {
            memory_waiters.push_back(process.id);
        }
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (const auto* wait = fsim::runtime::simir::operation_get_if<WaitOrder>(
            &operation)) {
        if (wait->events.empty()) {
            process.pc = instruction;
            fail(process, "WaitOrder requires at least one event");
        }
        clear_wait_timeout(process);
        auto& dynamic_wait = ensure_dynamic_wait_state();
        process.waiting_on_signal = true;
        process.status = ProcessStatus::waiting;
        dynamic_wait.wait_order_events.clear();
        dynamic_wait.wait_order_events.reserve(wait->events.size());
        dynamic_wait.wait_order_index = 0;
        dynamic_wait.wait_order_result = wait->result;
        dynamic_wait.dynamic_sensitivity.clear();
        dynamic_wait.dynamic_sensitivity.reserve(wait->events.size());
        for (const auto event : signal_ids(wait->events)) {
            const auto& signal = get_signal(event);
            if (!signal.event_variable) {
                process.pc = instruction;
                fail(process, "WaitOrder requires named-event variables");
            }
            const auto identity = event_identities.at(event);
            dynamic_wait.wait_order_events.push_back(identity);
            if (identity) {
                dynamic_wait.dynamic_sensitivity.push_back(
                    { *identity, EdgeKind::any });
            }
        }
        std::ranges::sort(
            dynamic_wait.dynamic_sensitivity,
            [](const Sensitivity& lhs, const Sensitivity& rhs) {
                return lhs.signal < rhs.signal;
            });
        dynamic_wait.dynamic_sensitivity.erase(
            std::ranges::unique(dynamic_wait.dynamic_sensitivity).begin(),
            dynamic_wait.dynamic_sensitivity.end());
        register_dynamic_wait_fanout(process);
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (fsim::runtime::simir::operation_holds<WaitSensitivity>(operation)) {
        clear_wait_timeout(process);
        if (process.program().static_sensitivity().empty()) {
            process.pc = instruction;
            fail(process, "WaitSensitivity requires a static sensitivity list");
        }
        process.waiting_on_static = true;
        process.static_trigger_mask = 0U;
        process.status = ProcessStatus::waiting;
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (fsim::runtime::simir::operation_holds<WaitForever>(operation)) {
        clear_wait_timeout(process);
        process.status = ProcessStatus::waiting;
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (fsim::runtime::simir::operation_holds<Yield>(operation)) {
        clear_wait_timeout(process);
        process.status = ProcessStatus::waiting;
        queue_next_delta(process.id);
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    const auto read_boundary_value = [&](const RegisterId id) {
        return process.executor
            ? process.executor->read_register(
                  id, ProcessExecutor::native_register_width)
            : get_register(process, id);
    };
    const auto read_boundary_handle = [&](const RegisterId id) {
        return process.executor->read_register(id, 64U);
    };
    if (const auto* randomize
        = fsim::runtime::simir::operation_get_if<ScopeRandomize>(
            &operation)) {
        execute_scope_randomize(process, instruction, *randomize);
        return;
    }
    if (const auto* format_display
        = fsim::runtime::simir::operation_get_if<FormatDisplay>(
            &operation)) {
        const auto value = read_boundary_value(format_display->source);
        ExecutionContext context { *this, process.id };
        context.display_formatted(
            format_display->prefix,
            format_display->suffix,
            format_display->format,
            value,
            format_display->newline,
            format_display->postponed,
            format_display->signed_decimal,
            format_display->suppress_leading_zero,
            format_display->minimum_width,
            format_display->left_justify,
            format_display->zero_pad,
            format_display->scalar_kind);
        return;
    }
    if (const auto* event
        = operation_get_if<SignalEvent>(&operation);
        event && event->selection) {
        const auto* selected = find_signal_selection_history(
            signal_of(process, event->signal), *event->selection);
        if (selected == nullptr) {
            process.pc = instruction;
            fail(process,
                "selected SimIR event range was not registered");
        }
        const auto stamp = selected->last_event;
        const auto active
            = signal_attribute_detail::in_current_delta(
                *this, stamp, selected->last_event_systemverilog);
        write_process_register(
            process, event->destination,
            PackedLogic4(1U, active ? Logic4::one : Logic4::zero));
        return;
    }
    if (const auto* last_event
        = operation_get_if<SignalLastEvent>(&operation);
        last_event && last_event->selection) {
        const auto* selected = find_signal_selection_history(
            signal_of(process, last_event->signal), *last_event->selection);
        if (selected == nullptr) {
            process.pc = instruction;
            fail(process,
                "selected SimIR last-event range was not registered");
        }
        const auto elapsed = signal_attribute_detail::elapsed_since(
            *this, selected->last_event);
        write_process_register(
            process, last_event->destination,
            PackedLogic4::from_aval_bval(64U, elapsed, 0U));
        return;
    }
    if (const auto* active
        = operation_get_if<SignalActive>(&operation);
        active && active->selection) {
        const auto* selected = find_signal_selection_history(
            signal_of(process, active->signal), *active->selection);
        if (selected == nullptr) {
            process.pc = instruction;
            fail(process,
                "selected SimIR active range was not registered");
        }
        const auto stamp = selected->last_transaction;
        const auto in_current_delta
            = signal_attribute_detail::in_current_delta(
                *this, stamp, selected->last_transaction_systemverilog);
        write_process_register(
            process, active->destination,
            PackedLogic4(1U,
                in_current_delta ? Logic4::one : Logic4::zero));
        return;
    }
    if (const auto* last_active
        = operation_get_if<SignalLastActive>(&operation);
        last_active && last_active->selection) {
        const auto* selected = find_signal_selection_history(
            signal_of(process, last_active->signal), *last_active->selection);
        if (selected == nullptr) {
            process.pc = instruction;
            fail(process,
                "selected SimIR last-active range was not registered");
        }
        const auto elapsed = signal_attribute_detail::elapsed_since(
            *this, selected->last_transaction);
        write_process_register(
            process, last_active->destination,
            PackedLogic4::from_aval_bval(64U, elapsed, 0U));
        return;
    }
    if (const auto* driving
        = operation_get_if<SignalDriving>(&operation);
        driving && driving->selection) {
        write_process_register(
            process, driving->destination, signal_driving(process.id, *driving));
        return;
    }
    if (const auto* last_value
        = operation_get_if<SignalLastValue>(&operation)) {
        (void)get_signal(signal_of(process, last_value->signal));
        const auto* selected = last_value->selection
            ? find_signal_selection_history(
                  signal_of(process, last_value->signal), *last_value->selection)
            : nullptr;
        if (last_value->selection && selected == nullptr) {
            process.pc = instruction;
            fail(process,
                "selected SimIR last-value range was not registered");
        }
        write_process_register(
            process, last_value->destination,
            selected != nullptr
                ? selected->last_value
                : signal_last_values[signal_of(process, last_value->signal)]);
        return;
    }
    if (const auto* driving_value
        = operation_get_if<SignalDrivingValue>(&operation)) {
        auto value = signal_driving_value(process.id, *driving_value);
        if (!value) {
            process.pc = instruction;
            fail(process,
                "VHDL 'driving_value queried a signal without a driver");
        }
        write_process_register(
            process, driving_value->destination, std::move(*value));
        return;
    }
    if (const auto* time
        = fsim::runtime::simir::operation_get_if<VhdlEnvironmentTime>(
            &operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_environment_time(storage, *time);
        return;
    }
    if (const auto* format
        = fsim::runtime::simir::operation_get_if<
            VhdlEnvironmentTimeToString>(&operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_environment_time_string(storage, *format);
        return;
    }
    if (const auto* directory
        = fsim::runtime::simir::operation_get_if<
            VhdlEnvironmentDirectory>(&operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_environment_directory(storage, *directory);
        return;
    }
    if (const auto* strength
        = fsim::runtime::simir::operation_get_if<
            SignalStrengthText>(&operation)) {
        (void)get_signal(signal_of(process, strength->signal));
        auto text = signal_strength_text(
            signal_of(process, strength->signal), strength->offset, strength->width);
        if (process.executor) {
            process.executor->write_string_register(
                strength->destination, text);
        } else {
            get_string_register(process, strength->destination)
                = std::move(text);
        }
        return;
    }
    if (const auto* format
        = fsim::runtime::simir::operation_get_if<
            RuntimeStringFormat>(&operation)) {
        try {
            auto text = format_runtime_string(*format,
                process.executor
                    ? process.executor->read_string_register(format->format)
                    : get_string_register(process, format->format),
                [&](const RuntimeFormatArgument& argument) {
                    return process.executor
                        ? process.executor->read_register(
                              argument.value, argument.width)
                        : get_register(process, argument.value);
                },
                [&](const RuntimeFormatArgument& argument) {
                    return process.executor
                        ? process.executor->read_string_register(
                              argument.value)
                        : get_string_register(process, argument.value);
                },
                scheduler.now(), time_format);
            if (process.executor) {
                process.executor->write_string_register(
                    format->destination, text);
            } else {
                get_string_register(process, format->destination)
                    = std::move(text);
            }
        } catch (const std::exception& error) {
            process.pc = instruction;
            fail(process, error.what());
        }
        return;
    }
    if (const auto* environment
        = fsim::runtime::simir::operation_get_if<
            VhdlEnvironmentGetenv>(&operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_environment_getenv(storage, *environment);
        return;
    }
    if (const auto* get_call_path
        = fsim::runtime::simir::operation_get_if<
            VhdlEnvironmentGetCallPath>(&operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_environment_get_call_path(storage, *get_call_path);
        return;
    }
    if (const auto* call_path
        = fsim::runtime::simir::operation_get_if<
            VhdlEnvironmentCallPath>(&operation)) {
        ProcessVhdlApiStorage storage { *this, process, instruction };
        run_vhdl_environment_call_path(storage, *call_path);
        return;
    }
    if (const auto* class_allocate = fsim::runtime::simir::operation_get_if<ClassAllocate>(&operation)) {
        if (!class_allocate_context_hook) {
            fail(process, "class allocation service is unavailable");
        }
        std::vector<PackedLogic4> actuals;
        std::vector<std::string> string_actuals;
        actuals.reserve(class_allocate->constructor_actuals.size());
        string_actuals.reserve(class_allocate->constructor_actuals.size());
        for (std::size_t index = 0;
            index < class_allocate->constructor_actuals.size(); ++index) {
            const auto actual = class_allocate->constructor_actuals[index];
            const auto string_actual = !class_allocate->constructor_actual_kinds.empty()
                && class_allocate->constructor_actual_kinds[index] == 1U;
            actuals.push_back(
                string_actual ? PackedLogic4(64) : read_boundary_value(actual));
            string_actuals.push_back(
                string_actual
                    ? process.executor->read_string_register(actual)
                    : std::string { });
        }
        pending_class_allocation_seed
            = (static_cast<std::uint64_t>(next_random(process)) << 32U)
            | next_random(process);
        // An object the service creates takes the calling thread's next
        // random values (IEEE 1800-2023 18.14.1), drawn only when it is
        // created.
        const AllocationRandomScope random_scope { *this,
            [this, id = process.id] { return next_random(get_process(id)); } };
        const auto handle = class_allocate_context_hook(
                  process.id,
                  process.cold().design_process,
                  process.program().name(),
                  class_allocate->specialization_identity,
                  class_allocate->declared_type,
                  class_allocate->construction,
                  actuals,
                  string_actuals,
                  class_allocate->constructor_actual_names);
        write_process_register(
            process,
            class_allocate->destination,
            PackedLogic4::from_aval_bval(64, handle, 0));
        return;
    }
    if (const auto* property = fsim::runtime::simir::operation_get_if<ClassPropertyRead>(
            &operation)) {
        if (!class_property_read_hook) {
            fail(process, "class property service is unavailable");
        }
        const auto handle = read_boundary_handle(
            property->receiver)
                                .low_word()
                                .aval;
        write_process_register(
            process,
            property->destination,
            resize_class_value(
                class_property_read_hook(handle, property->property_identity),
                property->width));
        return;
    }
    if (const auto* property = fsim::runtime::simir::operation_get_if<ClassPropertyWrite>(
            &operation)) {
        if (!class_property_write_hook) {
            fail(process, "class property service is unavailable");
        }
        class_property_write_hook(
            read_boundary_handle(property->receiver).low_word().aval,
            property->property_identity,
            read_boundary_value(property->source));
        return;
    }
    if (const auto* property = fsim::runtime::simir::operation_get_if<
            ClassPropertyContainerRead>(&operation)) {
        if (!class_property_container_hook) {
            fail(process, "class property service is unavailable");
        }
        // The destination keeps its declared type; a property never
        // written reads as that type's default value.
        auto value = default_container_value(
            (process.executor
                    ? process.executor->read_container_register(
                          property->destination)
                    : read_container_register(process, property->destination))
                .type);
        class_property_container_hook(
            read_boundary_value(property->receiver).low_word().aval,
            property->property_identity, value, false);
        if (process.executor) {
            process.executor->write_container_register(
                property->destination, value);
        } else {
            get_container_register(process, property->destination)
                = std::move(value);
        }
        return;
    }
    if (const auto* property = fsim::runtime::simir::operation_get_if<
            ClassPropertyContainerWrite>(&operation)) {
        const auto handle
            = read_boundary_value(property->receiver).low_word().aval;
        if (property->when_watched
            && !class_container_watched(handle, property->property_identity)) {
            return;
        }
        if (!class_property_container_hook) {
            fail(process, "class property service is unavailable");
        }
        auto value = process.executor
            ? process.executor->read_container_register(property->source)
            : read_container_register(process, property->source);
        class_property_container_hook(
            handle, property->property_identity, value, true);
        return;
    }
    if (const auto* method = fsim::runtime::simir::operation_get_if<ClassMethodCall>(
            &operation)) {
        if (!class_method_call_context_hook) {
            fail(process, "class method service is unavailable");
        }
        std::vector<PackedLogic4> actuals;
        std::vector<std::string> string_actuals;
        std::vector<PackedLogic4> inline_values;
        actuals.reserve(method->actuals.size());
        string_actuals.reserve(method->actuals.size());
        for (std::size_t index = 0; index < method->actuals.size(); ++index) {
            const auto actual = method->actuals[index];
            const auto string_actual = !method->actual_kinds.empty()
                && method->actual_kinds[index] == 1U;
            // The values a with-clause reads follow the arguments; they bind
            // into its constraints and are no actuals of the method.
            if (!method->actual_kinds.empty()
                && method->actual_kinds[index] == inline_value_actual_kind) {
                inline_values.push_back(read_boundary_value(actual));
                continue;
            }
            if (!inline_values.empty()) {
                fail(process,
                    "class method call has an argument after an inline value");
            }
            // A queue of class handles (kind 6 in, kind 7 in and out) is a
            // container register, passed as one encoded string.
            const auto handle_queue = !method->actual_kinds.empty()
                && (method->actual_kinds[index] == 6U
                    || method->actual_kinds[index] == 7U);
            std::vector<std::string> handles;
            if (handle_queue) {
                for (const auto& element
                    : read_container_register(process, actual).elements) {
                    handles.push_back(
                        std::to_string(element.low_word().aval));
                }
            }
            actuals.push_back(string_actual || handle_queue
                    ? PackedLogic4(64) : read_boundary_value(actual));
            string_actuals.push_back(
                string_actual
                    ? process.executor->read_string_register(actual)
                : handle_queue ? encode_dpi_string_array(handles)
                    : std::string { });
        }
        const auto handle = read_boundary_handle(
            method->receiver)
                                .low_word()
                                .aval;
        auto bound_constraints = bind_inline_constraint_containers(
            method->inline_constraints, [&](const ContainerRegisterId id) {
                return process.executor
                    ? process.executor->read_container_register(id)
                    : read_container_register(process, id);
            });
        if (!inline_values.empty()) {
            if (!bound_constraints) {
                bound_constraints.emplace(method->inline_constraints.begin(),
                    method->inline_constraints.end());
            }
            bind_inline_constraint_values(*bound_constraints, inline_values);
        }
        const auto argument_count = std::min(actuals.size(),
            std::min(method->actual_names.size(),
                method->actual_directions.size()));
        // An object the service creates takes the calling thread's next
        // random values (IEEE 1800-2023 18.14.1), drawn only when it is
        // created.
        const AllocationRandomScope random_scope { *this,
            [this, id = process.id] { return next_random(get_process(id)); } };
        write_process_register(
            process,
            method->destination,
            resize_class_value(
                class_method_call_context_hook(
                          process.id,
                          handle,
                          method->method_identity,
                          method->hook,
                          actuals,
                          string_actuals,
                          std::span<const std::string> {
                              method->actual_names }.first(argument_count),
                          std::span<const CallActualRole> {
                              method->actual_roles }.first(
                              std::min(method->actual_roles.size(),
                                  argument_count)),
                          std::span<const std::uint8_t> {
                              method->actual_directions }.first(argument_count),
                          bound_constraints
                              ? std::span<const SystemVerilogConstraintTemplate> {
                                    *bound_constraints }
                              : std::span<const SystemVerilogConstraintTemplate> {
                                    method->inline_constraints },
                          method->virtual_dispatch,
                          method->randomize_no_properties),
                method->result_width));
        for (std::size_t index = 0; index < actuals.size(); ++index) {
            const auto string_actual = !method->actual_kinds.empty()
                && method->actual_kinds[index] == 1U;
            if (!method->actual_kinds.empty()
                && (method->actual_kinds[index] == 6U
                    || method->actual_kinds[index] == 7U)) {
                if (method->actual_kinds[index] == 7U) {
                    auto& queue = get_container_register(
                        process, method->actuals[index]);
                    queue.elements.clear();
                    for (const auto& text
                        : decode_dpi_string_array(string_actuals[index])) {
                        queue.elements.push_back(PackedLogic4::from_aval_bval(
                            64, std::stoull(text), 0));
                    }
                }
            } else if (string_actual) {
                process.executor->write_string_register(
                    method->actuals[index], string_actuals[index]);
            } else {
                write_process_register(process, method->actuals[index], actuals[index]);
            }
        }
        return;
    }
    if (const auto* property = fsim::runtime::simir::operation_get_if<ClassStaticPropertyRead>(
            &operation)) {
        if (!class_static_property_read_hook) {
            fail(process, "class static property service is unavailable");
        }
        write_process_register(
            process,
            property->destination,
            resize_class_value(
                class_static_property_read_hook(property->property_identity),
                property->width));
        return;
    }
    if (const auto* property = fsim::runtime::simir::operation_get_if<ClassStaticPropertyWrite>(
            &operation)) {
        if (!class_static_property_write_hook) {
            fail(process, "class static property service is unavailable");
        }
        class_static_property_write_hook(
            property->property_identity,
            read_boundary_value(property->source));
        return;
    }
    if (const auto* method = fsim::runtime::simir::operation_get_if<ClassStaticMethodCall>(
            &operation)) {
        const auto dpi = method->call_kind != StaticCallKind::class_method;
        if ((dpi && !dpi_function_call_hook)
            || (!dpi && !class_static_method_call_context_hook)) {
            fail(process, dpi
                ? "SystemVerilog DPI function service is unavailable"
                : "class static method service is unavailable");
        }
        std::vector<PackedLogic4> actuals;
        std::vector<std::string> string_actuals;
        actuals.reserve(method->actuals.size());
        string_actuals.reserve(method->actuals.size());
        for (std::size_t index = 0; index < method->actuals.size(); ++index) {
            const auto actual = method->actuals[index];
            const auto string_actual = !method->actual_kinds.empty()
                && method->actual_kinds[index] == 1U;
            const auto stream_actual = !method->actual_kinds.empty()
                && (method->actual_kinds[index] == 2U
                    || method->actual_kinds[index] == 3U);
            const auto strings_actual = !method->actual_kinds.empty()
                && (method->actual_kinds[index] == 4U
                    || method->actual_kinds[index] == 5U);
            actuals.push_back(
                string_actual || strings_actual ? PackedLogic4(64)
                : stream_actual
                ? bit_stream_value(read_container_register(process, actual))
                : read_boundary_value(actual));
            string_actuals.push_back(
                string_actual
                    ? process.executor->read_string_register(actual)
                : strings_actual
                    ? encode_dpi_string_array(
                          dense_container_image(
                              read_container_register(process, actual))
                              .string_elements)
                    : std::string { });
        }
        const auto identity = std::string_view { method->method_identity };
        if (dpi) {
            DpiCallProcess::set_current(process.id);
            // The call's position names it for the disable protocol (IEEE
            // 1800-2023 35.9), as the compiled kernel's does.
            DpiCallProcess::set_position(instruction);
        }
        // An object the service creates takes the calling thread's next
        // random values (IEEE 1800-2023 18.14.1), drawn only when it is
        // created.
        const AllocationRandomScope random_scope { *this,
            [this, id = process.id] { return next_random(get_process(id)); } };
        write_process_register(
            process,
            method->destination,
            resize_class_value(
                dpi
                    ? call_dpi_import(*method, actuals, string_actuals)
                    : class_static_method_call_context_hook(
                          process.id,
                          identity,
                          method->hook,
                          actuals,
                          string_actuals,
                          method->actual_names,
                          method->actual_roles,
                          method->actual_directions,
                          method->class_specialization),
                method->result_width));
        for (std::size_t index = 0; index < actuals.size(); ++index) {
            const auto string_actual = !method->actual_kinds.empty()
                && method->actual_kinds[index] == 1U;
            if (string_actual) {
                process.executor->write_string_register(
                    method->actuals[index], string_actuals[index]);
            } else if (!method->actual_kinds.empty()
                && method->actual_kinds[index] == 3U) {
                set_bit_stream(
                    get_container_register(process, method->actuals[index]),
                    actuals[index]);
            } else if (!method->actual_kinds.empty()
                && method->actual_kinds[index] == 5U) {
                store_dpi_string_array(
                    get_container_register(process, method->actuals[index]),
                    decode_dpi_string_array(string_actuals[index]));
            } else if (method->actual_kinds.empty()
                || (method->actual_kinds[index] != 2U
                    && method->actual_kinds[index] != 4U)) {
                write_process_register(process, method->actuals[index], actuals[index]);
            }
        }
        return;
    }
    if (handle_synchronization_boundary(process, instruction, operation)) {
        return;
    }
    if (handle_process_boundary(process, instruction, operation)) {
        return;
    }
    if (handle_fork_boundary(process, instruction, operation)) {
        return;
    }
    const auto capture_simulator_status = [&](const auto& control) {
        if (!control.status) {
            simulator_status.reset();
            return;
        }
        const auto value = read_boundary_value(
            *control.status).known_signed_value();
        if (!value) {
            throw InterpreterError {
                process.id,
                instruction,
                "STD.ENV simulator status is not a known signed INTEGER"
            };
        }
        simulator_status = *value;
    };
    if (const auto* pause
        = fsim::runtime::simir::operation_get_if<Pause>(&operation)) {
        capture_simulator_status(*pause);
        clear_wait_timeout(process);
        paused_in_final = paused_in_final || process.program().final();
        scheduler.request_stop();
        queue_current(process.id);
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (const auto* stop
        = fsim::runtime::simir::operation_get_if<Stop>(&operation)) {
        capture_simulator_status(*stop);
        clear_wait_timeout(process);
        process.halted = true;
        stopped_by_design = true;
        scheduler.request_stop();
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        return;
    }
    if (fsim::runtime::simir::operation_holds<Halt>(operation)) {
        const auto halt = *fsim::runtime::simir::operation_get_if<Halt>(
            &operation);
        clear_wait_timeout(process);
        notify_execution_point(
            process, instruction, ExecutionPointKind::process_suspend,
            process.cold().current_source);
        if (halt.program_exit) {
            exit_program(process);
        } else if (process.cold().fork_parent) {
            complete_fork_child(process);
        } else {
            complete_process(process, ProcessStatus::finished);
            complete_program_process(process);
        }
        return;
    }

    process.pc = instruction;
    fail(
        process,
        "executor returned at an operation that is not a kernel boundary");
}

PackedLogic4 Interpreter::Impl::signal_driving(
    const ProcessId process, const SignalDriving& operation)
{
    return PackedLogic4(1U, signal_attribute_detail::driving(
        *this, process, operation.signal.id(), operation.selection)
            ? Logic4::one : Logic4::zero);
}

std::optional<PackedLogic4> Interpreter::Impl::signal_driving_value(
    const ProcessId process, const SignalDrivingValue& operation)
{
    if (!signal_attribute_detail::driving(
            *this, process, operation.signal.id(), operation.selection)) {
        return std::nullopt;
    }
    return signal_attribute_detail::driving_value(
        *this, process, operation.signal.id(), operation.selection);
}

} // namespace fsim::runtime::simir
