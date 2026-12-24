// SPDX-License-Identifier: Apache-2.0
#include "fsim/frontend/coverage_sampling.hpp"
#include "fsim/frontend/coverage_cross_inventory.hpp"
#include "fsim/frontend/coverage_limits.hpp"
#include "fsim/frontend/coverage_options.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/coverage_identity.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/support/systemverilog_literal.hpp"


#include <algorithm>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <unordered_set>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <boost/multiprecision/cpp_int.hpp>

namespace fsim::frontend {

std::optional<double>
SystemVerilogCoverageSampleValue::real_value() const noexcept
{
    if (scalar_kind == SystemVerilogScalarKind::ShortReal) {
        return static_cast<double>(
            std::bit_cast<float>(static_cast<std::uint32_t>(scalar_bits)));
    }
    if (scalar_kind == SystemVerilogScalarKind::Real
        || scalar_kind == SystemVerilogScalarKind::Realtime) {
        return std::bit_cast<double>(scalar_bits);
    }
    return std::nullopt;
}

namespace {

    [[nodiscard]] bool valid_binary_plane(const std::string_view plane)
    {
        return std::ranges::all_of(plane, [](const char bit) {
            return bit == '0' || bit == '1';
        });
    }

    [[nodiscard]] std::string scalar_coverage_plane(
        const std::uint64_t value,
        const std::uint32_t width)
    {
        std::string result(width, '0');
        for (std::uint32_t offset = 0U; offset < width; ++offset) {
            const auto bit = width - offset - 1U;
            result[offset] = ((value >> bit) & 1U) != 0U ? '1' : '0';
        }
        return result;
    }

    [[nodiscard]] std::string normalized_coverage_plane(
        std::string plane,
        const std::size_t width,
        const bool signed_value,
        const char unsigned_extension)
    {
        if (plane.size() > width) {
            plane.erase(0U, plane.size() - width);
        } else if (plane.size() < width) {
            const auto extension = signed_value && !plane.empty()
                ? plane.front()
                : unsigned_extension;
            plane.insert(0U, width - plane.size(), extension);
        }
        return plane;
    }

    [[nodiscard]] bool sample_has_unknown(
        const SystemVerilogCoverageSampleValue& sample)
    {
        return sample.unknown_mask != 0U
            || sample.unknown_bits.find('1') != std::string::npos;
    }

    [[nodiscard]] std::string sample_identity(
        const SystemVerilogCoverageSampleValue& sample)
    {
        if (const auto real = sample.real_value()) {
            char buffer[64] { };
            const auto converted = std::to_chars(
                std::begin(buffer), std::end(buffer), *real,
                std::chars_format::general,
                std::numeric_limits<double>::max_digits10);
            return converted.ec == std::errc { }
                ? std::string { buffer, converted.ptr }
                : std::string { "nonfinite" };
        }
        if (sample.value_bits.empty() && !sample_has_unknown(sample)
            && sample.width <= 64U) {
            return std::to_string(sample.value);
        }
        auto raw_value = sample.value_bits;
        auto raw_unknown = sample.unknown_bits;
        if (raw_value.empty() && sample.width <= 64U) {
            raw_value = scalar_coverage_plane(
                static_cast<std::uint64_t>(sample.value), sample.width);
            raw_unknown = scalar_coverage_plane(
                sample.unknown_mask, sample.width);
        }
        if (raw_value.empty()) {
            return "invalid";
        }
        auto value = normalized_coverage_plane(
            std::move(raw_value), sample.width, sample.signed_value, '0');
        auto unknown = raw_unknown.empty()
            ? std::string(sample.width, '0')
            : normalized_coverage_plane(
                  std::move(raw_unknown), sample.width, sample.signed_value, '0');
        std::string digits;
        digits.reserve(sample.width);
        for (std::size_t index = 0U; index < sample.width; ++index) {
            digits.push_back(unknown[index] == '0'
                    ? value[index]
                    : value[index] == '1' ? 'x'
                                          : 'z');
        }
        return std::to_string(sample.width) + "'"
            + (sample.signed_value ? "s" : "") + "b" + digits;
    }

    [[nodiscard]] std::string bin_identity(
        const SystemVerilogCovergroupDeclaration& declaration,
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SystemVerilogCoverageBin& bin,
        const SystemVerilogCoverageSampleValue* automatic_value)
    {
        const auto& origin = coverpoint.origin_covergroup_identity.empty()
            ? declaration.canonical_identity
            : coverpoint.origin_covergroup_identity;
        auto identity = coverage_bin_identity(origin, coverpoint.name, bin.name);
        if (automatic_value != nullptr) {
            identity += "[" + sample_identity(*automatic_value) + "]";
        }
        return identity;
    }

    // Automatic bins (IEEE 1800-2023 19.5.3). The coverpoint's values
    // (2^M of an M-bit expression, signed ones in two's complement order,
    // or the named values of an enumeration) less those of its ignore and
    // illegal bins (19.5.5, 19.5.6) are split over N bins: one per named
    // value of an enumeration, otherwise N = min(values, auto_bin_max), each
    // of the first N-1 taking floor(values/N) consecutive values and the
    // last the rest. A value with an X or Z bit is in no automatic bin.
    using AutomaticNumber = boost::multiprecision::cpp_int;

    [[nodiscard]] AutomaticNumber plane_number(
        const std::string_view plane, const bool signed_value)
    {
        AutomaticNumber result;
        for (const char bit : plane) {
            result <<= 1;
            if (bit == '1')
                result += 1;
        }
        if (signed_value && !plane.empty() && plane.front() == '1')
            result -= AutomaticNumber { 1 } << plane.size();
        return result;
    }

    // `value` (its low `width` bits) in the domain of an M-bit coverpoint.
    [[nodiscard]] AutomaticNumber domain_number(
        AutomaticNumber value, const std::uint32_t width, const bool signed_value)
    {
        const AutomaticNumber modulus = AutomaticNumber { 1 } << width;
        value %= modulus;
        if (value < 0)
            value += modulus;
        if (signed_value && boost::multiprecision::bit_test(value, width - 1U))
            value -= modulus;
        return value;
    }

    [[nodiscard]] std::optional<AutomaticNumber> automatic_number(
        const SystemVerilogCoverageSampleValue& sample)
    {
        if (sample.is_real() || sample.width == 0U || sample_has_unknown(sample))
            return std::nullopt;
        if (!sample.value_bits.empty()) {
            return plane_number(normalized_coverage_plane(sample.value_bits,
                                    sample.width, sample.signed_value, '0'),
                sample.signed_value);
        }
        return domain_number(
            AutomaticNumber { static_cast<std::uint64_t>(sample.value) },
            sample.width, sample.signed_value);
    }

    using AutomaticInterval = std::pair<AutomaticNumber, AutomaticNumber>;

    struct AutomaticDomain {
        AutomaticNumber low;
        AutomaticNumber high;
        // Sorted, disjoint, inside [low, high].
        std::vector<AutomaticInterval> excluded;
        bool enumeration { };
        // An enumeration's named values less the excluded ones, ascending.
        std::vector<AutomaticNumber> enumeration_values;
        AutomaticNumber count;
    };

    // The values one bin value names, as intervals in the domain; none when
    // it cannot be enumerated here (a real value, an X/Z bit, a wildcard of
    // more than 16 free bits).
    [[nodiscard]] std::optional<std::vector<AutomaticInterval>> bin_value_intervals(
        const SystemVerilogCoverageBinValue& value, const AutomaticDomain& domain,
        const std::uint32_t width, const bool signed_value)
    {
        if (value.exact_real_bits || value.range_left_real_bits
            || value.range_right_real_bits)
            return std::nullopt;
        std::vector<AutomaticInterval> result;
        if (value.wildcard) {
            // A scalar pattern and mask are planes of the value's own width
            // (as the matcher builds them).
            const auto scalar_width = value.width != 0U ? value.width : std::min(width, 64U);
            const auto plane = [&](const std::string& bits, const std::uint64_t scalar) {
                return normalized_coverage_plane(
                    bits.empty() ? scalar_coverage_plane(scalar, scalar_width) : bits,
                    width, false, '0');
            };
            const auto pattern = plane(value.wildcard_value_bits, value.wildcard_value);
            // As the sample-time matcher reads it: a mask bit 1 is compared,
            // a 0 is a wildcard (?, x, z), and bits beyond the mask are
            // compared.
            const auto mask = normalized_coverage_plane(
                value.wildcard_mask_bits.empty()
                    ? scalar_coverage_plane(value.wildcard_mask, scalar_width)
                    : value.wildcard_mask_bits,
                width, false, '1');
            std::vector<std::size_t> free;
            for (std::size_t index = 0U; index < mask.size(); ++index) {
                if (mask[index] == '0')
                    free.push_back(index);
            }
            if (free.size() > 16U)
                return std::nullopt;
            for (std::uint32_t choice = 0U; choice < (1U << free.size()); ++choice) {
                auto bits = pattern;
                for (std::size_t at = 0U; at < free.size(); ++at)
                    bits[free[at]] = ((choice >> at) & 1U) != 0U ? '1' : '0';
                const auto number = plane_number(bits, signed_value);
                result.emplace_back(number, number);
            }
            return result;
        }
        if (value.exact_value || !value.exact_bits.empty()) {
            if (value.exact_unknown_bits.find('1') != std::string::npos)
                return std::nullopt;
            // As the matcher compares them (wide_value_match): the value's
            // bits and a sample's, each extended by its own sign to the
            // wider width, are equal. So the value excludes the sample whose
            // M bits are its low M bits, if extending those back gives the
            // value; otherwise no sample (a value outside the coverpoint's
            // type: xsim drops it with a warning, not reduced modulo 2^M).
            const auto own = value.exact_bits.empty()
                ? scalar_coverage_plane(static_cast<std::uint64_t>(*value.exact_value),
                      value.width != 0U ? value.width : 64U)
                : value.exact_bits;
            const auto wide = std::max<std::size_t>(own.size(), width);
            const auto full = normalized_coverage_plane(own, wide, value.exact_signed, '0');
            const auto low = full.substr(wide - width);
            if (normalized_coverage_plane(low, wide, signed_value, '0') != full)
                return result;
            const auto number = plane_number(low, signed_value);
            result.emplace_back(number, number);
            return result;
        }
        const bool left_known = value.range_left || !value.range_left_bits.empty();
        const bool right_known = value.range_right || !value.range_right_bits.empty();
        if (!(left_known || value.range_left_open) || !(right_known || value.range_right_open))
            return std::nullopt;
        auto low = value.range_left_open ? domain.low
            : value.range_left_bits.empty() ? AutomaticNumber { *value.range_left }
                                            : plane_number(value.range_left_bits,
                                                  value.range_left_signed);
        auto high = value.range_right_open ? domain.high
            : value.range_right_bits.empty() ? AutomaticNumber { *value.range_right }
                                             : plane_number(value.range_right_bits,
                                                   value.range_right_signed);
        if (!value.range_left_open && !value.range_left_inclusive)
            ++low;
        if (!value.range_right_open && !value.range_right_inclusive)
            --high;
        if (high < low)
            std::swap(low, high);
        low = std::max(low, domain.low);
        high = std::min(high, domain.high);
        if (low <= high)
            result.emplace_back(std::move(low), std::move(high));
        return result;
    }

    [[nodiscard]] bool automatic_excluded(
        const AutomaticDomain& domain, const AutomaticNumber& value)
    {
        const auto found = std::ranges::upper_bound(domain.excluded, value, { },
            [](const AutomaticInterval& interval) -> const AutomaticNumber& {
                return interval.first;
            });
        return found != domain.excluded.begin() && value <= std::prev(found)->second;
    }

    [[nodiscard]] AutomaticDomain automatic_domain(
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SystemVerilogCoverageSampleValue& sample)
    {
        AutomaticDomain domain;
        const auto width = sample.width;
        const AutomaticNumber span = AutomaticNumber { 1 } << width;
        domain.low = sample.signed_value ? -(span >> 1) : AutomaticNumber { 0 };
        domain.high = domain.low + span - 1;
        for (const auto& bin : coverpoint.bins) {
            // A value set filtered by `with` is not enumerated here.
            if (bin.kind == SystemVerilogCoverageBinKind::Regular
                || bin.selection != SystemVerilogCoverageBinSelection::Explicit
                || !bin.transitions.empty() || !bin.with_tokens.empty())
                continue;
            for (const auto& value : bin.values) {
                if (auto intervals = bin_value_intervals(
                        value, domain, width, sample.signed_value)) {
                    for (auto& interval : *intervals) {
                        if (interval.first >= domain.low && interval.second <= domain.high)
                            domain.excluded.push_back(std::move(interval));
                    }
                }
            }
        }
        std::ranges::sort(domain.excluded);
        std::vector<AutomaticInterval> merged;
        for (auto& interval : domain.excluded) {
            if (!merged.empty() && interval.first <= merged.back().second + 1) {
                merged.back().second = std::max(merged.back().second, interval.second);
            } else {
                merged.push_back(std::move(interval));
            }
        }
        domain.excluded = std::move(merged);
        if (!sample.enum_values.empty()) {
            domain.enumeration = true;
            for (const auto named : sample.enum_values) {
                auto number = domain_number(
                    AutomaticNumber { named }, width, sample.signed_value);
                if (!automatic_excluded(domain, number))
                    domain.enumeration_values.push_back(std::move(number));
            }
            std::ranges::sort(domain.enumeration_values);
            const auto [first, last] = std::ranges::unique(domain.enumeration_values);
            domain.enumeration_values.erase(first, last);
            domain.count = domain.enumeration_values.size();
            return domain;
        }
        // The bins divide every value of the type; ignored and illegal
        // values are then taken out of them, and a bin left with no value
        // is not made (19.5.3, 19.5.5; xsim: 8 bits with [0:127] ignored
        // gives 32 bins).
        domain.count = span;
        return domain;
    }

    // Whether every value of [low, high] is excluded.
    [[nodiscard]] bool automatic_wholly_excluded(const AutomaticDomain& domain,
        const AutomaticNumber& low, const AutomaticNumber& high)
    {
        const auto found = std::ranges::upper_bound(domain.excluded, low, { },
            [](const AutomaticInterval& interval) -> const AutomaticNumber& {
                return interval.first;
            });
        return found != domain.excluded.begin() && high <= std::prev(found)->second;
    }

    [[nodiscard]] const SystemVerilogCoverageBin* automatic_bin(
        const SystemVerilogCoverageDeclaration& coverpoint)
    {
        const auto found = std::ranges::find(coverpoint.bins,
            SystemVerilogCoverageBinSelection::Automatic,
            &SystemVerilogCoverageBin::selection);
        return found == coverpoint.bins.end() ? nullptr : &*found;
    }

    [[nodiscard]] AutomaticNumber automatic_low(const SystemVerilogCoverageBinHit& hit)
    {
        return hit.automatic_value_bits.empty()
            ? AutomaticNumber { hit.automatic_value.value_or(0) }
            : plane_number(hit.automatic_value_bits, hit.automatic_signed);
    }

    // Makes the automatic bins of `coverpoint` in `instance` the first time
    // it is sampled (every sample of the covergroup samples each
    // coverpoint, its iff aside, so a coverpoint its iff never admits has
    // them too). False on a resource error.
    bool ensure_automatic_bins(
        SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCovergroupDeclaration& declaration,
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SystemVerilogCoverageSampleValue& sample,
        bool& created,
        std::vector<Diagnostic>& diagnostics)
    {
        const auto* const bin = automatic_bin(coverpoint);
        if (bin == nullptr || sample.is_real() || sample.width == 0U)
            return true;
        const auto exists = std::ranges::any_of(instance.bin_hits,
            [&](const SystemVerilogCoverageBinHit& hit) {
                return hit.coverage_declaration_index == coverpoint.declaration_index
                    && hit.bin_declaration_index == bin->declaration_index;
            });
        if (exists)
            return true;
        const auto domain = automatic_domain(coverpoint, sample);
        if (domain.count == 0)
            return true;
        std::uint32_t maximum { 64U };
        if (domain.enumeration) {
            maximum = std::numeric_limits<std::uint32_t>::max();
        } else {
            const auto options = instance.options
                ? *instance.options
                : systemverilog_covergroup_initial_options(declaration, instance.name);
            maximum = coverpoint.declaration_index < options.items.size()
                ? options.items[coverpoint.declaration_index].auto_bin_max
                : options.covergroup.auto_bin_max;
            maximum = std::max(maximum, 1U);
        }
        const AutomaticNumber bins = std::min(domain.count, AutomaticNumber { maximum });
        if (bins + instance.bin_hits.size() > kSystemVerilogCoverageMaximumStateRecords) {
            diagnostics.push_back(Diagnostic {
                DiagnosticSeverity::Error,
                "FSIM-SV-COV-005",
                "the automatic bins of coverpoint '" + coverpoint.name
                    + "' exceed the governed coverage state budget",
                bin->span,
                { } });
            return false;
        }
        const auto count = static_cast<std::size_t>(bins);
        const AutomaticNumber size = domain.count / bins;
        const auto prefix = bin_identity(declaration, coverpoint, *bin, nullptr);
        instance.bin_hits.reserve(instance.bin_hits.size() + count);
        for (std::size_t index = 0U; index < count; ++index) {
            AutomaticNumber low;
            AutomaticNumber high;
            if (domain.enumeration) {
                low = domain.enumeration_values[index];
                high = low;
            } else {
                const AutomaticNumber first = size * index;
                const AutomaticNumber last = index + 1U == count
                    ? AutomaticNumber { domain.count - 1 }
                    : AutomaticNumber { first + size - 1 };
                low = domain.low + first;
                high = domain.low + last;
                if (automatic_wholly_excluded(domain, low, high))
                    continue;
            }
            SystemVerilogCoverageBinHit hit;
            hit.coverage_declaration_index = coverpoint.declaration_index;
            hit.bin_declaration_index = bin->declaration_index;
            hit.identity = prefix + "[" + low.str()
                + (low == high ? std::string { } : ":" + high.str()) + "]";
            if (low >= std::numeric_limits<std::int64_t>::min()
                && low <= std::numeric_limits<std::int64_t>::max()) {
                hit.automatic_value = static_cast<std::int64_t>(low);
            } else {
                const AutomaticNumber modulus = AutomaticNumber { 1 } << sample.width;
                const AutomaticNumber raw = low < 0 ? low + modulus : low;
                hit.automatic_value_bits.resize(sample.width);
                for (std::uint32_t offset = 0U; offset < sample.width; ++offset) {
                    hit.automatic_value_bits[offset]
                        = boost::multiprecision::bit_test(raw, sample.width - offset - 1U)
                        ? '1' : '0';
                }
            }
            hit.automatic_width = sample.width;
            hit.automatic_signed = sample.signed_value;
            hit.at_least = bin->at_least;
            hit.covered = hit.hit_count >= hit.at_least;
            instance.bin_hits.push_back(std::move(hit));
        }
        created = true;
        return true;
    }

    // The automatic bin `sample` falls in: the named value's for an
    // enumeration, else the one whose first value is the greatest not above
    // it.
    [[nodiscard]] SystemVerilogCoverageBinHit* automatic_bucket(
        SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SystemVerilogCoverageBin& bin,
        const SystemVerilogCoverageSampleValue& sample)
    {
        const auto value = automatic_number(sample);
        if (!value)
            return nullptr;
        SystemVerilogCoverageBinHit* best { };
        AutomaticNumber best_low;
        for (auto& hit : instance.bin_hits) {
            if (hit.coverage_declaration_index != coverpoint.declaration_index
                || hit.bin_declaration_index != bin.declaration_index)
                continue;
            auto low = automatic_low(hit);
            if (!sample.enum_values.empty()) {
                if (low == *value)
                    return &hit;
                continue;
            }
            if (low <= *value && (best == nullptr || low > best_low)) {
                best = &hit;
                best_low = std::move(low);
            }
        }
        return sample.enum_values.empty() ? best : nullptr;
    }

    bool record_hit(
        SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SystemVerilogCoverageBin& bin,
        std::string identity,
        SystemVerilogCoverageSampleResult& result,
        std::vector<Diagnostic>& diagnostics)
    {
        auto hit = std::ranges::find(
            instance.bin_hits, identity, &SystemVerilogCoverageBinHit::identity);
        if (hit == instance.bin_hits.end()) {
            SystemVerilogCoverageBinHit created;
            created.coverage_declaration_index = coverpoint.declaration_index;
            created.bin_declaration_index = bin.declaration_index;
            created.identity = identity;
            created.hit_count = 1U;
            created.at_least = bin.at_least;
            created.covered = created.hit_count >= created.at_least;
            result.threshold_reached = created.covered;
            instance.bin_hits.push_back(std::move(created));
        } else {
            if (hit->hit_count == std::numeric_limits<std::uint64_t>::max()) {
                result.hit_count_overflow = true;
                diagnostics.push_back(Diagnostic {
                    DiagnosticSeverity::Error,
                    "FSIM-SV-COV-002",
                    "coverage hit count overflow for bin '" + identity + "'",
                    bin.span,
                    { } });
                return false;
            }
            ++hit->hit_count;
            hit->covered = hit->hit_count >= hit->at_least;
            result.threshold_reached = hit->covered;
        }
        result.hit_bin_identities.push_back(std::move(identity));
        return true;
    }

    [[nodiscard]] int compare_coverage_planes(
        const std::string_view left,
        const std::string_view right,
        const bool signed_value)
    {
        if (signed_value && left.front() != right.front()) {
            return left.front() == '1' ? -1 : 1;
        }
        if (left < right) {
            return -1;
        }
        return left == right ? 0 : 1;
    }

    [[nodiscard]] bool wide_value_match(
        const SystemVerilogCoverageBinValue& candidate,
        const SystemVerilogCoverageSampleValue& sample)
    {
        if (sample.width == 0U) {
            return false;
        }
        auto raw_sample_value = sample.value_bits;
        auto raw_sample_unknown = sample.unknown_bits;
        if (raw_sample_value.empty()) {
            if (sample.width > 64U) {
                return false;
            }
            raw_sample_value = scalar_coverage_plane(
                static_cast<std::uint64_t>(sample.value), sample.width);
            raw_sample_unknown = scalar_coverage_plane(
                sample.unknown_mask, sample.width);
        } else if (raw_sample_unknown.empty()) {
            raw_sample_unknown.assign(raw_sample_value.size(), '0');
        }
        if (!valid_binary_plane(raw_sample_value)
            || !valid_binary_plane(raw_sample_unknown)) {
            return false;
        }
        auto sample_value = normalized_coverage_plane(
            std::move(raw_sample_value), sample.width, sample.signed_value, '0');
        auto sample_unknown = normalized_coverage_plane(
            std::move(raw_sample_unknown), sample.width, sample.signed_value, '0');

        if (!candidate.exact_bits.empty() || candidate.exact_value) {
            auto exact_bits = candidate.exact_bits;
            auto exact_unknown = candidate.exact_unknown_bits;
            if (exact_bits.empty()) {
                exact_bits = scalar_coverage_plane(
                    static_cast<std::uint64_t>(*candidate.exact_value),
                    candidate.width);
            }
            if (exact_unknown.empty()) {
                exact_unknown.assign(exact_bits.size(), '0');
            }
            if (!valid_binary_plane(exact_bits)
                || !valid_binary_plane(exact_unknown)) {
                return false;
            }
            const auto width = std::max<std::size_t>(
                candidate.width, sample.width);
            return normalized_coverage_plane(
                       std::move(exact_bits), width, candidate.exact_signed, '0')
                == normalized_coverage_plane(
                    std::move(sample_value), width, sample.signed_value, '0')
                && normalized_coverage_plane(
                       std::move(exact_unknown), width,
                       candidate.exact_signed, '0')
                == normalized_coverage_plane(
                    std::move(sample_unknown), width,
                    sample.signed_value, '0');
        }

        if ((!candidate.range_left_bits.empty()
                && !candidate.range_right_bits.empty())
            || (candidate.range_left && candidate.range_right)) {
            auto left_bits = candidate.range_left_bits;
            auto right_bits = candidate.range_right_bits;
            if (left_bits.empty()) {
                left_bits = scalar_coverage_plane(
                    static_cast<std::uint64_t>(*candidate.range_left),
                    candidate.width);
                right_bits = scalar_coverage_plane(
                    static_cast<std::uint64_t>(*candidate.range_right),
                    candidate.width);
            }
            if (!valid_binary_plane(left_bits)
                || !valid_binary_plane(right_bits)
                || sample_unknown.find('1') != std::string::npos) {
                return false;
            }
            const auto width = std::max<std::size_t>(
                { candidate.width, sample.width,
                    left_bits.size(), right_bits.size() });
            auto left = normalized_coverage_plane(
                std::move(left_bits), width,
                candidate.range_left_signed, '0');
            auto right = normalized_coverage_plane(
                std::move(right_bits), width,
                candidate.range_right_signed, '0');
            const bool signed_range = candidate.range_left_signed
                && candidate.range_right_signed;
            auto sampled = normalized_coverage_plane(
                std::move(sample_value), width,
                signed_range && sample.signed_value, '0');
            if (compare_coverage_planes(left, right, signed_range) > 0) {
                std::swap(left, right);
            }
            // A `$` side is bounded only by the sampled type (19.5.1).
            return (candidate.range_left_open
                       || compare_coverage_planes(
                              sampled, left, signed_range) >= 0)
                && (candidate.range_right_open
                    || compare_coverage_planes(
                           sampled, right, signed_range) <= 0);
        }

        if ((!candidate.wildcard_value_bits.empty()
                && !candidate.wildcard_mask_bits.empty())
            || candidate.wildcard) {
            auto wildcard_bits = candidate.wildcard_value_bits;
            auto wildcard_mask = candidate.wildcard_mask_bits;
            if (wildcard_bits.empty()) {
                wildcard_bits = scalar_coverage_plane(
                    candidate.wildcard_value, candidate.width);
                wildcard_mask = scalar_coverage_plane(
                    candidate.wildcard_mask, candidate.width);
            }
            if (!valid_binary_plane(wildcard_bits)
                || !valid_binary_plane(wildcard_mask)) {
                return false;
            }
            const auto width = std::max<std::size_t>(
                candidate.width, sample.width);
            const auto expected = normalized_coverage_plane(
                std::move(wildcard_bits), width, false, '0');
            const auto mask = normalized_coverage_plane(
                std::move(wildcard_mask), width, false, '1');
            sample_value = normalized_coverage_plane(
                std::move(sample_value), width, sample.signed_value, '0');
            sample_unknown = normalized_coverage_plane(
                std::move(sample_unknown), width, sample.signed_value, '0');
            for (std::size_t index = 0U; index < width; ++index) {
                if (mask[index] == '1'
                    && (sample_unknown[index] == '1'
                        || sample_value[index] != expected[index])) {
                    return false;
                }
            }
            return true;
        }
        return false;
    }

    bool values_match(
        const std::vector<SystemVerilogCoverageBinValue>& values,
        const SystemVerilogCoverageSampleValue& sample)
    {
        return std::ranges::any_of(
            values,
            [&](const SystemVerilogCoverageBinValue& candidate) {
                if (const auto sampled_real = sample.real_value()) {
                    if (!std::isfinite(*sampled_real)) {
                        return false;
                    }
                    if (candidate.exact_real_bits
                        && *sampled_real
                            == std::bit_cast<double>(
                                *candidate.exact_real_bits)) {
                        return true;
                    }
                    if (candidate.range_left_real_bits
                        && candidate.range_right_real_bits) {
                        const auto left = std::bit_cast<double>(
                            *candidate.range_left_real_bits);
                        const auto right = std::bit_cast<double>(
                            *candidate.range_right_real_bits);
                        const auto lower = std::min(left, right);
                        const auto upper = std::max(left, right);
                        const auto lower_inclusive = left <= right
                            ? candidate.range_left_inclusive
                            : candidate.range_right_inclusive;
                        const auto upper_inclusive = left <= right
                            ? candidate.range_right_inclusive
                            : candidate.range_left_inclusive;
                        return (lower_inclusive
                                ? *sampled_real >= lower
                                : *sampled_real > lower)
                            && (upper_inclusive
                                ? *sampled_real <= upper
                                : *sampled_real < upper);
                    }
                    return false;
                }
                if (!sample.value_bits.empty() || !candidate.exact_bits.empty()
                    || !candidate.exact_unknown_bits.empty()
                    || !candidate.range_left_bits.empty()
                    || !candidate.range_right_bits.empty()
                    || !candidate.wildcard_value_bits.empty()
                    || !candidate.wildcard_mask_bits.empty()) {
                    return wide_value_match(candidate, sample);
                }
                if (sample.unknown_mask == 0U
                    && candidate.exact_value == sample.value) {
                    return true;
                }
                if (candidate.range_left && candidate.range_right) {
                    const auto lower = candidate.range_left_open
                        ? std::numeric_limits<std::int64_t>::min()
                        : std::min(
                              *candidate.range_left, *candidate.range_right);
                    const auto upper = candidate.range_right_open
                        ? std::numeric_limits<std::int64_t>::max()
                        : std::max(
                              *candidate.range_left, *candidate.range_right);
                    if (sample.unknown_mask == 0U
                        && sample.value >= lower && sample.value <= upper) {
                        return true;
                    }
                }
                if (candidate.wildcard) {
                    const auto sampled = static_cast<std::uint64_t>(sample.value);
                    if ((sample.unknown_mask & candidate.wildcard_mask) != 0U) {
                        return false;
                    }
                    return (sampled & candidate.wildcard_mask)
                        == (candidate.wildcard_value & candidate.wildcard_mask);
                }
                return false;
            });
    }

    bool with_allows(
        const std::vector<Token>& tokens,
        const SystemVerilogCoverageSampleValue& sample);

    // The place of the guard `tokens` write in `guards`.
    [[nodiscard]] std::optional<std::size_t> guard_number(
        const std::span<const std::vector<Token>* const> guards,
        const std::vector<Token>& tokens)
    {
        const auto found = std::ranges::find_if(
            guards, [&](const std::vector<Token>* const guard) {
                return std::ranges::equal(*guard, tokens, { },
                    &Token::text, &Token::text);
            });
        return found == guards.end()
            ? std::nullopt
            : std::optional<std::size_t> { found - guards.begin() };
    }

    // The values one sample gave the `iff` guards of a coverpoint or cross.
    class SampledGuards {
    public:
        SampledGuards(const SystemVerilogCoverageDeclaration& item,
            const std::vector<bool>& values)
            : guards_(systemverilog_coverage_guards(item))
            , values_(values)
        {
            if (guards_.size() != values_.size()) {
                throw std::logic_error {
                    "a coverage sample has not one value for each iff guard of '"
                    + item.name + "'"
                };
            }
        }

        [[nodiscard]] bool allows(const std::vector<Token>& tokens) const
        {
            return tokens.empty() || values_[*guard_number(guards_, tokens)];
        }

    private:
        std::vector<const std::vector<Token>*> guards_;
        const std::vector<bool>& values_;
    };

    bool exact_match(
        const SystemVerilogCoverageBin& bin,
        const SystemVerilogCoverageSampleValue& value)
    {
        const bool base_match = bin.values.empty()
            ? !bin.with_tokens.empty()
            : values_match(bin.values, value);
        return base_match && with_allows(bin.with_tokens, value);
    }

    enum class GuardTruth { False,
        True,
        Unknown };

    struct GuardOperand {
        boost::multiprecision::cpp_int value { };
        std::optional<double> real;
        bool known { };
    };

    struct NamedGuardSample {
        std::string_view name;
        const SystemVerilogCoverageSampleValue* value { };
    };

    /// The width and sign an expression is evaluated in: the most bits of
    /// its operands, signed when all of them are (IEEE 1800-2023 11.6.1,
    /// 11.8.1). An operand of a real one is evaluated in its own.
    struct GuardContext {
        std::uint64_t width { };
        bool is_signed { true };
        bool real { };

        [[nodiscard]] GuardContext with(const GuardContext& other) const
        {
            return { std::max(width, other.width),
                is_signed && other.is_signed, real || other.real };
        }
        /// `value` as the context's bits hold it.
        [[nodiscard]] boost::multiprecision::cpp_int held(
            boost::multiprecision::cpp_int value) const
        {
            const auto size = boost::multiprecision::cpp_int { 1 } << width;
            value %= size;
            if (value < 0)
                value += size;
            if (is_signed && width != 0U && value >= size / 2)
                value -= size;
            return value;
        }
    };

    /// An operand's bits, extended by its sign only in a signed context
    /// (11.8.2).
    [[nodiscard]] GuardOperand guard_bits_operand(
        const std::string_view bits, const GuardContext& context)
    {
        boost::multiprecision::cpp_int value { };
        for (const auto bit : bits) {
            value <<= 1U;
            if (bit == '1')
                ++value;
        }
        if (context.is_signed && !bits.empty() && bits.front() == '1')
            value -= boost::multiprecision::cpp_int { 1 } << bits.size();
        return { std::move(value), std::nullopt, true };
    }

    [[nodiscard]] GuardOperand sample_guard_operand(
        const SystemVerilogCoverageSampleValue& sample,
        const GuardContext& context)
    {
        if (const auto real = sample.real_value()) {
            return std::isfinite(*real)
                ? GuardOperand { { }, *real, true }
                : GuardOperand { };
        }
        if (sample_has_unknown(sample))
            return { };
        auto bits = sample.value_bits;
        if (bits.empty()) {
            if (sample.width > 64U)
                return { };
            bits = scalar_coverage_plane(
                static_cast<std::uint64_t>(sample.value), sample.width);
        }
        return guard_bits_operand(
            normalized_coverage_plane(
                std::move(bits), sample.width, sample.signed_value, '0'),
            context);
    }

    /// The sample alone, in its own width and sign.
    [[nodiscard]] GuardOperand sample_guard_operand(
        const SystemVerilogCoverageSampleValue& sample)
    {
        return sample_guard_operand(
            sample, GuardContext { sample.width, sample.signed_value });
    }

    [[nodiscard]] GuardOperand number_guard_operand(
        const std::string_view spelling, const GuardContext& context)
    {
        using Form = support::SystemVerilogLiteral::Form;
        const auto literal = support::systemverilog_literal(spelling);
        if (!literal || literal->unknown())
            return { };
        if (literal->form == Form::real) {
            const auto value = literal->real();
            return value ? GuardOperand { { }, *value, true } : GuardOperand { };
        }
        const auto width
            = literal->form == Form::fill ? context.width : literal->width();
        return width > support::maximum_systemverilog_literal_width
            ? GuardOperand { }
            : guard_bits_operand(literal->bits(width), context);
    }

    std::span<const Token> strip_guard_parentheses(
        std::span<const Token> tokens)
    {
        while (tokens.size() >= 2U
            && tokens.front().kind == TokenKind::LeftParen
            && tokens.back().kind == TokenKind::RightParen) {
            int depth { };
            bool encloses_all { true };
            for (std::size_t index = 0; index < tokens.size(); ++index) {
                if (tokens[index].kind == TokenKind::LeftParen)
                    ++depth;
                if (tokens[index].kind == TokenKind::RightParen)
                    --depth;
                if (depth == 0 && index + 1U != tokens.size()) {
                    encloses_all = false;
                    break;
                }
            }
            if (!encloses_all)
                break;
            tokens = tokens.subspan(1U, tokens.size() - 2U);
        }
        return tokens;
    }

    std::optional<std::size_t> guard_operator(
        const std::span<const Token> tokens,
        const TokenKind sought)
    {
        int parentheses { };
        for (std::size_t index = 0; index < tokens.size(); ++index) {
            if (tokens[index].kind == TokenKind::LeftParen)
                ++parentheses;
            if (tokens[index].kind == TokenKind::RightParen)
                --parentheses;
            if (tokens[index].kind == sought && parentheses == 0)
                return index;
        }
        return std::nullopt;
    }

    std::optional<std::size_t> guard_binary_operator(
        const std::span<const Token> tokens,
        const std::span<const TokenKind> sought)
    {
        int parentheses { };
        for (std::size_t index = tokens.size(); index-- > 0U;) {
            if (tokens[index].kind == TokenKind::RightParen)
                ++parentheses;
            if (tokens[index].kind == TokenKind::LeftParen)
                --parentheses;
            if (parentheses == 0 && index != 0U
                && std::ranges::find(sought, tokens[index].kind)
                    != sought.end()) {
                return index;
            }
        }
        return std::nullopt;
    }

    /// The operator an expression without outer parentheses applies last.
    std::optional<std::size_t> guard_operation(
        const std::span<const Token> tokens)
    {
        constexpr TokenKind bitwise_or[] = { TokenKind::Pipe };
        constexpr TokenKind bitwise_xor[] = { TokenKind::Caret };
        constexpr TokenKind bitwise_and[] = { TokenKind::Ampersand };
        constexpr TokenKind shifts[] = {
            TokenKind::ShiftLeft, TokenKind::ArithmeticShiftLeft,
            TokenKind::ShiftRight, TokenKind::ArithmeticShiftRight
        };
        constexpr TokenKind additive[] = { TokenKind::Plus, TokenKind::Minus };
        constexpr TokenKind multiplicative[] = {
            TokenKind::Star, TokenKind::Slash, TokenKind::Percent
        };
        std::optional<std::size_t> operation;
        for (const auto operators : {
                 std::span<const TokenKind> { bitwise_or },
                 std::span<const TokenKind> { bitwise_xor },
                 std::span<const TokenKind> { bitwise_and },
                 std::span<const TokenKind> { shifts },
                 std::span<const TokenKind> { additive },
                 std::span<const TokenKind> { multiplicative } }) {
            operation = guard_binary_operator(tokens, operators);
            if (operation)
                break;
        }
        return operation;
    }

    /// The sample a guard's name denotes.
    const SystemVerilogCoverageSampleValue* guard_sample(
        const Token& name,
        const SystemVerilogCoverageSampleValue& sample,
        const std::span<const NamedGuardSample> named_samples)
    {
        if (named_samples.empty())
            return &sample;
        const auto found = std::ranges::find(
            named_samples, name.text, &NamedGuardSample::name);
        return found == named_samples.end() ? nullptr : found->value;
    }

    GuardContext guard_context(
        std::span<const Token> tokens,
        const SystemVerilogCoverageSampleValue& sample,
        const std::span<const NamedGuardSample> named_samples)
    {
        tokens = strip_guard_parentheses(tokens);
        if (const auto operation = guard_operation(tokens)) {
            const auto left = guard_context(
                tokens.first(*operation), sample, named_samples);
            const auto kind = tokens[*operation].kind;
            // A shift has its left operand's width and sign (11.4.10).
            return kind == TokenKind::ShiftLeft
                    || kind == TokenKind::ArithmeticShiftLeft
                    || kind == TokenKind::ShiftRight
                    || kind == TokenKind::ArithmeticShiftRight
                ? left
                : left.with(guard_context(
                      tokens.subspan(*operation + 1U), sample, named_samples));
        }
        if (tokens.size() == 2U && tokens.front().kind == TokenKind::Minus)
            tokens = tokens.subspan(1U);
        if (tokens.size() != 1U)
            return { };
        if (tokens.front().kind == TokenKind::Identifier) {
            const auto* named
                = guard_sample(tokens.front(), sample, named_samples);
            return named ? GuardContext { named->width, named->signed_value,
                       named->real_value().has_value() }
                         : GuardContext { };
        }
        const auto literal = support::systemverilog_literal(tokens.front().text);
        return literal ? GuardContext { literal->width(), literal->is_signed,
                   literal->form == support::SystemVerilogLiteral::Form::real }
                       : GuardContext { };
    }

    GuardOperand guard_operand(
        std::span<const Token> tokens,
        const SystemVerilogCoverageSampleValue& sample,
        const std::span<const NamedGuardSample> named_samples,
        GuardContext context)
    {
        tokens = strip_guard_parentheses(tokens);
        if (context.real)
            context = guard_context(tokens, sample, named_samples);
        const auto operation = guard_operation(tokens);
        if (operation) {
            const auto kind = tokens[*operation].kind;
            const bool shift = kind == TokenKind::ShiftLeft
                || kind == TokenKind::ArithmeticShiftLeft
                || kind == TokenKind::ShiftRight
                || kind == TokenKind::ArithmeticShiftRight;
            const auto amount_tokens = tokens.subspan(*operation + 1U);
            const auto left = guard_operand(
                tokens.first(*operation), sample, named_samples, context);
            // A shift amount is an unsigned number of its own width (11.4.10).
            auto right_context = context;
            if (shift) {
                right_context
                    = guard_context(amount_tokens, sample, named_samples);
                right_context.is_signed = false;
            }
            const auto right = guard_operand(
                amount_tokens, sample, named_samples, right_context);
            if (!left.known || !right.known) {
                return { };
            }
            const auto integer = [&](boost::multiprecision::cpp_int value) {
                return GuardOperand {
                    context.held(std::move(value)), std::nullopt, true
                };
            };
            if (left.real || right.real) {
                if (kind == TokenKind::Pipe || kind == TokenKind::Caret
                    || kind == TokenKind::Ampersand
                    || kind == TokenKind::Percent || shift) {
                    return { };
                }
                const auto left_value = left.real.value_or(
                    left.value.convert_to<double>());
                const auto right_value = right.real.value_or(
                    right.value.convert_to<double>());
                if (kind == TokenKind::Slash && right_value == 0.0) {
                    return { };
                }
                const auto value = kind == TokenKind::Plus
                    ? left_value + right_value
                    : kind == TokenKind::Minus
                    ? left_value - right_value
                    : kind == TokenKind::Star
                    ? left_value * right_value
                    : left_value / right_value;
                return std::isfinite(value)
                    ? GuardOperand { { }, value, true }
                    : GuardOperand { };
            }
            if ((kind == TokenKind::Slash || kind == TokenKind::Percent)
                && right.value == 0) {
                return { };
            }
            if (kind == TokenKind::Pipe)
                return integer(left.value | right.value);
            if (kind == TokenKind::Caret)
                return integer(left.value ^ right.value);
            if (kind == TokenKind::Ampersand)
                return integer(left.value & right.value);
            if (kind == TokenKind::Plus)
                return integer(left.value + right.value);
            if (kind == TokenKind::Minus)
                return integer(left.value - right.value);
            if (kind == TokenKind::Star)
                return integer(left.value * right.value);
            if (kind == TokenKind::Slash)
                return integer(left.value / right.value);
            if (kind == TokenKind::Percent)
                return integer(left.value % right.value);
            // An amount past the width shifts every bit out.
            const auto amount = right.value > context.width
                ? static_cast<std::size_t>(context.width)
                : right.value.convert_to<std::size_t>();
            if (kind == TokenKind::ShiftLeft
                || kind == TokenKind::ArithmeticShiftLeft) {
                return integer(left.value << amount);
            }
            // `>>` shifts zeros in, whatever the sign.
            auto shifted = left.value;
            if (kind == TokenKind::ShiftRight && shifted < 0)
                shifted += boost::multiprecision::cpp_int { 1 } << context.width;
            return integer(shifted >> amount);
        }
        if (tokens.size() == 1U && tokens.front().kind == TokenKind::Identifier) {
            const auto* named
                = guard_sample(tokens.front(), sample, named_samples);
            return named ? sample_guard_operand(*named, context) : GuardOperand { };
        }
        bool negative { };
        if (tokens.size() == 2U && tokens.front().kind == TokenKind::Minus) {
            negative = true;
            tokens = tokens.subspan(1U);
        }
        if (tokens.size() != 1U || tokens.front().kind != TokenKind::Number) {
            return { };
        }
        auto value = number_guard_operand(tokens.front().text, context);
        if (negative && value.known) {
            if (value.real) value.real = -*value.real;
            else value.value = context.held(-value.value);
        }
        return value;
    }

    /// The expression alone, in its own width and sign.
    GuardOperand guard_operand(
        const std::span<const Token> tokens,
        const SystemVerilogCoverageSampleValue& sample,
        const std::span<const NamedGuardSample> named_samples = { })
    {
        return guard_operand(tokens, sample, named_samples,
            guard_context(tokens, sample, named_samples));
    }

    GuardTruth evaluate_guard(
        std::span<const Token> tokens,
        const SystemVerilogCoverageSampleValue& sample,
        const std::span<const NamedGuardSample> named_samples = { })
    {
        tokens = strip_guard_parentheses(tokens);
        if (tokens.empty())
            return GuardTruth::True;
        if (const auto operation = guard_operator(tokens, TokenKind::OrOr)) {
            const auto left = evaluate_guard(
                tokens.first(*operation), sample, named_samples);
            const auto right = evaluate_guard(
                tokens.subspan(*operation + 1U), sample, named_samples);
            if (left == GuardTruth::True || right == GuardTruth::True) {
                return GuardTruth::True;
            }
            return left == GuardTruth::Unknown || right == GuardTruth::Unknown
                ? GuardTruth::Unknown
                : GuardTruth::False;
        }
        if (const auto operation = guard_operator(tokens, TokenKind::AndAnd)) {
            const auto left = evaluate_guard(
                tokens.first(*operation), sample, named_samples);
            const auto right = evaluate_guard(
                tokens.subspan(*operation + 1U), sample, named_samples);
            if (left == GuardTruth::False || right == GuardTruth::False) {
                return GuardTruth::False;
            }
            return left == GuardTruth::Unknown || right == GuardTruth::Unknown
                ? GuardTruth::Unknown
                : GuardTruth::True;
        }
        if (tokens.front().text == "!") {
            const auto inner = evaluate_guard(
                tokens.subspan(1U), sample, named_samples);
            return inner == GuardTruth::True
                ? GuardTruth::False
                : inner == GuardTruth::False
                ? GuardTruth::True
                : GuardTruth::Unknown;
        }
        constexpr TokenKind comparisons[] = {
            TokenKind::EqualEqual, TokenKind::CaseEqual, TokenKind::NotEqual,
            TokenKind::CaseNotEqual, TokenKind::Less, TokenKind::LessEqual,
            TokenKind::Greater, TokenKind::GreaterEqual
        };
        for (const auto comparison : comparisons) {
            const auto operation = guard_operator(tokens, comparison);
            if (!operation)
                continue;
            const auto left_tokens = tokens.first(*operation);
            const auto right_tokens = tokens.subspan(*operation + 1U);
            const auto context
                = guard_context(left_tokens, sample, named_samples)
                      .with(guard_context(right_tokens, sample, named_samples));
            const auto left = guard_operand(
                left_tokens, sample, named_samples, context);
            const auto right = guard_operand(
                right_tokens, sample, named_samples, context);
            if (!left.known || !right.known)
                return GuardTruth::Unknown;
            if (left.real || right.real) {
                const auto left_value = left.real.value_or(
                    left.value.convert_to<double>());
                const auto right_value = right.real.value_or(
                    right.value.convert_to<double>());
                const bool result = comparison == TokenKind::EqualEqual
                        || comparison == TokenKind::CaseEqual
                    ? left_value == right_value
                    : comparison == TokenKind::NotEqual
                            || comparison == TokenKind::CaseNotEqual
                    ? left_value != right_value
                    : comparison == TokenKind::Less
                    ? left_value < right_value
                    : comparison == TokenKind::LessEqual
                    ? left_value <= right_value
                    : comparison == TokenKind::Greater
                    ? left_value > right_value
                    : left_value >= right_value;
                return result ? GuardTruth::True : GuardTruth::False;
            }
            bool result { };
            if (comparison == TokenKind::EqualEqual
                || comparison == TokenKind::CaseEqual) {
                result = left.value == right.value;
            } else if (
                comparison == TokenKind::NotEqual
                || comparison == TokenKind::CaseNotEqual) {
                result = left.value != right.value;
            } else if (comparison == TokenKind::Less) {
                result = left.value < right.value;
            } else if (comparison == TokenKind::LessEqual) {
                result = left.value <= right.value;
            } else if (comparison == TokenKind::Greater) {
                result = left.value > right.value;
            } else {
                result = left.value >= right.value;
            }
            return result ? GuardTruth::True : GuardTruth::False;
        }
        const auto operand = guard_operand(tokens, sample, named_samples);
        if (!operand.known)
            return GuardTruth::Unknown;
        return operand.real ? (*operand.real != 0.0 ? GuardTruth::True
                                                   : GuardTruth::False)
            : operand.value != 0 ? GuardTruth::True : GuardTruth::False;
    }

    bool with_allows(
        const std::vector<Token>& tokens,
        const SystemVerilogCoverageSampleValue& sample)
    {
        return tokens.empty()
            || evaluate_guard(tokens, sample) == GuardTruth::True;
    }

    void append_unique_progress(
        std::vector<SystemVerilogCoverageTransitionProgress>& progress,
        SystemVerilogCoverageTransitionProgress candidate)
    {
        const auto duplicate = std::ranges::any_of(
            progress,
            [&](const SystemVerilogCoverageTransitionProgress& existing) {
                return existing.coverage_declaration_index
                    == candidate.coverage_declaration_index
                    && existing.bin_declaration_index
                    == candidate.bin_declaration_index
                    && existing.sequence_index == candidate.sequence_index
                    && existing.step_index == candidate.step_index
                    && existing.repetition_count == candidate.repetition_count
                    && existing.samples_since_step == candidate.samples_since_step;
            });
        if (!duplicate)
            progress.push_back(std::move(candidate));
    }

    bool advance_transition_bin(
        SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SystemVerilogCoverageBin& bin,
        const SystemVerilogCoverageSampleValue& value)
    {
        std::vector<SystemVerilogCoverageTransitionProgress> retained;
        std::vector<SystemVerilogCoverageTransitionProgress> active;
        for (const auto& progress : instance.transition_progress) {
            if (progress.coverage_declaration_index
                    == coverpoint.declaration_index
                && progress.bin_declaration_index == bin.declaration_index) {
                active.push_back(progress);
            } else {
                retained.push_back(progress);
            }
        }

        bool completed { };
        for (const auto& progress : active) {
            if (progress.sequence_index >= bin.transitions.size())
                continue;
            const auto& sequence = bin.transitions[progress.sequence_index];
            if (progress.step_index >= sequence.steps.size())
                continue;
            const auto& step = sequence.steps[progress.step_index];
            const auto maximum = step.repetition.maximum.value_or(65'536U);
            const auto repeat_kind = step.repetition.kind;
            const bool repeating = repeat_kind
                != SystemVerilogCoverageTransitionRepetitionKind::None;
            const bool step_matches = values_match(step.values, value);
            if (repeating && step_matches
                && progress.repetition_count < maximum) {
                auto repeated = progress;
                ++repeated.repetition_count;
                repeated.samples_since_step = 0U;
                if (repeated.step_index + 1U == sequence.steps.size()
                    && repeated.repetition_count >= step.repetition.minimum) {
                    completed = true;
                } else {
                    append_unique_progress(retained, std::move(repeated));
                }
            }

            const bool repetition_satisfied = progress.repetition_count >= step.repetition.minimum;
            if (progress.step_index + 1U < sequence.steps.size()
                && repetition_satisfied) {
                const auto age = progress.samples_since_step + 1U;
                const auto& delay = sequence.delays[progress.step_index];
                const bool nonconsecutive = repeat_kind
                    == SystemVerilogCoverageTransitionRepetitionKind::Nonconsecutive;
                const bool within_delay = age >= delay.minimum
                    && (nonconsecutive || age <= delay.maximum);
                const auto& next_step = sequence.steps[progress.step_index + 1U];
                if (within_delay && values_match(next_step.values, value)) {
                    auto advanced = progress;
                    ++advanced.step_index;
                    advanced.repetition_count = 1U;
                    advanced.samples_since_step = 0U;
                    if (advanced.step_index + 1U == sequence.steps.size()
                        && advanced.repetition_count
                            >= next_step.repetition.minimum) {
                        completed = true;
                    } else {
                        append_unique_progress(retained, std::move(advanced));
                    }
                }
                const bool wait_for_delay = age < delay.maximum;
                const bool wait_for_more_repetitions = repeating
                    && repeat_kind
                        != SystemVerilogCoverageTransitionRepetitionKind::Consecutive
                    && progress.repetition_count < maximum;
                if (wait_for_delay || nonconsecutive || wait_for_more_repetitions) {
                    auto waiting = progress;
                    waiting.samples_since_step = age;
                    append_unique_progress(retained, std::move(waiting));
                }
            } else if (repeating
                && repeat_kind
                    != SystemVerilogCoverageTransitionRepetitionKind::Consecutive
                && progress.repetition_count < maximum) {
                auto waiting = progress;
                ++waiting.samples_since_step;
                append_unique_progress(retained, std::move(waiting));
            }
        }

        for (std::size_t sequence_index = 0;
            sequence_index < bin.transitions.size(); ++sequence_index) {
            const auto& sequence = bin.transitions[sequence_index];
            if (sequence.steps.empty()
                || !values_match(sequence.steps.front().values, value)) {
                continue;
            }
            SystemVerilogCoverageTransitionProgress started;
            started.coverage_declaration_index = coverpoint.declaration_index;
            started.bin_declaration_index = bin.declaration_index;
            started.sequence_index = sequence_index;
            started.repetition_count = 1U;
            append_unique_progress(retained, std::move(started));
        }
        instance.transition_progress = std::move(retained);
        return completed;
    }

    void reset_transition_bin(
        SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SystemVerilogCoverageBin& bin)
    {
        std::erase_if(
            instance.transition_progress,
            [&](const SystemVerilogCoverageTransitionProgress& progress) {
                return progress.coverage_declaration_index
                    == coverpoint.declaration_index
                    && progress.bin_declaration_index == bin.declaration_index;
            });
    }

    bool cross_intersect_match(
        const std::span<const Token> tokens,
        const SystemVerilogCoverageSampleValue& sample)
    {
        const auto sampled = sample_guard_operand(sample);
        if (!sampled.known || tokens.size() < 3U
            || tokens.front().kind != TokenKind::LeftBrace
            || tokens.back().kind != TokenKind::RightBrace) {
            return false;
        }
        const auto values = tokens.subspan(1U, tokens.size() - 2U);
        std::size_t begin { };
        int brackets { };
        for (std::size_t index = 0; index <= values.size(); ++index) {
            const bool separator = index == values.size()
                || (values[index].kind == TokenKind::Comma && brackets == 0);
            if (!separator) {
                if (values[index].kind == TokenKind::LeftBracket)
                    ++brackets;
                if (values[index].kind == TokenKind::RightBracket)
                    --brackets;
                continue;
            }
            const auto candidate = values.subspan(begin, index - begin);
            if (candidate.size() == 1U) {
                const auto operand = guard_operand(candidate, sample);
                if (operand.known && operand.value == sampled.value)
                    return true;
            } else if (candidate.size() == 5U
                && candidate.front().kind == TokenKind::LeftBracket
                && candidate[2].kind == TokenKind::Colon
                && candidate.back().kind == TokenKind::RightBracket) {
                const auto left = guard_operand(candidate.subspan(1U, 1U), sample);
                const auto right = guard_operand(candidate.subspan(3U, 1U), sample);
                if (left.known && right.known) {
                    const auto lower = std::min(left.value, right.value);
                    const auto upper = std::max(left.value, right.value);
                    if (sampled.value >= lower && sampled.value <= upper)
                        return true;
                }
            }
            begin = index + 1U;
        }
        return false;
    }

    struct CrossFactorDomain {
        std::string_view name;
        std::vector<SystemVerilogCoverageSampleValue> values;
    };

    [[nodiscard]] std::optional<std::size_t> top_level_keyword(
        const std::span<const Token> tokens,
        const std::string_view keyword)
    {
        int parentheses { };
        for (std::size_t index = 0U; index < tokens.size(); ++index) {
            if (tokens[index].kind == TokenKind::LeftParen)
                ++parentheses;
            if (tokens[index].kind == TokenKind::RightParen)
                --parentheses;
            if (parentheses == 0 && tokens[index].text == keyword)
                return index;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::size_t> matching_parenthesis(
        const std::span<const Token> tokens,
        const std::size_t left)
    {
        if (left >= tokens.size()
            || tokens[left].kind != TokenKind::LeftParen) {
            return std::nullopt;
        }
        int depth { };
        for (std::size_t index = left; index < tokens.size(); ++index) {
            if (tokens[index].kind == TokenKind::LeftParen)
                ++depth;
            if (tokens[index].kind == TokenKind::RightParen)
                --depth;
            if (depth == 0)
                return index;
        }
        return std::nullopt;
    }

    [[nodiscard]] SystemVerilogCoverageSampleValue bin_exact_sample(
        const SystemVerilogCoverageBinValue& value)
    {
        auto unknown_mask = std::uint64_t { };
        if (value.exact_unknown_bits.empty() && value.width <= 64U) {
            unknown_mask = value.wildcard ? value.wildcard_mask : 0U;
        }
        return {
            value.exact_value.value_or(0), unknown_mask, value.width,
            value.exact_bits, value.exact_unknown_bits, value.exact_signed
        };
    }

    [[nodiscard]] std::string coverage_integer_plane(
        boost::multiprecision::cpp_int value,
        const std::size_t width)
    {
        const auto modulus = boost::multiprecision::cpp_int { 1 } << width;
        value %= modulus;
        if (value < 0)
            value += modulus;
        std::string result(width, '0');
        for (std::size_t offset = 0U; offset < width; ++offset) {
            const auto bit = width - offset - 1U;
            result[offset] = ((value >> bit) & 1U) != 0U ? '1' : '0';
        }
        return result;
    }

    /// A bin's value in the type of its coverpoint, which `sampled` has: a
    /// `with` expression sees it so (IEEE 1800-2023 19.5.1.1, 19.6.1.2).
    [[nodiscard]] SystemVerilogCoverageSampleValue in_coverpoint_type(
        const SystemVerilogCoverageSampleValue& value,
        const SystemVerilogCoverageSampleValue& sampled)
    {
        if (value.real_value() || sampled.real_value()
            || sample_has_unknown(value)) {
            return value;
        }
        const auto held = sample_guard_operand(value);
        if (!held.known)
            return value;
        auto bits = coverage_integer_plane(held.value, sampled.width);
        std::uint64_t scalar { };
        if (sampled.width <= 64U) {
            for (const auto bit : bits)
                scalar = (scalar << 1U) | (bit == '1' ? 1U : 0U);
            bits.clear();
        }
        return { std::bit_cast<std::int64_t>(scalar), 0U, sampled.width,
            std::move(bits), { }, sampled.signed_value };
    }

    [[nodiscard]] bool append_cross_candidate(
        std::vector<SystemVerilogCoverageSampleValue>& result,
        std::unordered_set<std::string>& identities,
        const SystemVerilogCoverageSampleValue& bin_value,
        const SystemVerilogCoverageSampleValue& sampled,
        const SystemVerilogCoverageBin& bin)
    {
        auto candidate = in_coverpoint_type(bin_value, sampled);
        if (!with_allows(bin.with_tokens, candidate))
            return true;
        const auto identity = sample_identity(candidate);
        if (identities.insert(identity).second) {
            if (result.size() >= kSystemVerilogCoverageMaximumWork)
                return false;
            result.push_back(std::move(candidate));
        }
        return true;
    }

    [[nodiscard]] std::optional<std::vector<SystemVerilogCoverageSampleValue>>
    cross_bin_domain(
        const SystemVerilogCoverageBin& bin,
        const SystemVerilogCoverageSampleValue& current,
        const SystemVerilogCoverageDeclaration& coverpoint,
        const SampledGuards& guards)
    {
        std::vector<SystemVerilogCoverageSampleValue> result;
        std::unordered_set<std::string> identities;
        if (bin.selection == SystemVerilogCoverageBinSelection::Automatic) {
            result.push_back(current);
            return result;
        }
        if (bin.selection == SystemVerilogCoverageBinSelection::Default) {
            if (current.width == 0U
                || current.width >= std::numeric_limits<std::size_t>::digits) {
                return std::nullopt;
            }
            const auto combinations = std::size_t { 1 } << current.width;
            if (combinations > kSystemVerilogCoverageMaximumWork)
                return std::nullopt;
            for (std::size_t value = 0U; value < combinations; ++value) {
                SystemVerilogCoverageSampleValue candidate {
                    static_cast<std::int64_t>(value), 0U, current.width,
                    { }, { }, current.signed_value
                };
                const auto claimed = std::ranges::any_of(
                    coverpoint.bins,
                    [&](const SystemVerilogCoverageBin& other) {
                        return &other != &bin
                            && other.selection
                            == SystemVerilogCoverageBinSelection::Explicit
                            && other.transitions.empty()
                            && guards.allows(other.iff_tokens)
                            && exact_match(other, candidate);
                    });
                if (!claimed
                    && !append_cross_candidate(
                        result, identities, candidate, current, bin)) {
                    return std::nullopt;
                }
            }
            return result;
        }
        if (bin.selection != SystemVerilogCoverageBinSelection::Explicit
            || !bin.transitions.empty() || bin.values.empty()) {
            return std::nullopt;
        }
        for (const auto& value : bin.values) {
            if (value.wildcard) {
                auto bits = value.wildcard_value_bits;
                auto mask = value.wildcard_mask_bits;
                if (bits.empty() || mask.empty()) {
                    bits = scalar_coverage_plane(
                        value.wildcard_value, value.width);
                    mask = scalar_coverage_plane(
                        value.wildcard_mask, value.width);
                }
                if (!valid_binary_plane(bits) || !valid_binary_plane(mask)
                    || bits.size() != value.width
                    || mask.size() != value.width) {
                    return std::nullopt;
                }
                std::vector<std::size_t> variable_bits;
                for (std::size_t index = 0U; index < mask.size(); ++index) {
                    if (mask[index] == '0')
                        variable_bits.push_back(index);
                }
                std::size_t combinations { 1U };
                for ([[maybe_unused]] const auto index : variable_bits) {
                    if (combinations
                        > kSystemVerilogCoverageMaximumWork / 2U) {
                        return std::nullopt;
                    }
                    combinations *= 2U;
                }
                for (std::size_t combination = 0U;
                    combination < combinations; ++combination) {
                    auto candidate_bits = bits;
                    for (std::size_t bit = 0U; bit < variable_bits.size(); ++bit) {
                        candidate_bits[variable_bits[bit]]
                            = ((combination >> bit) & 1U) != 0U ? '1' : '0';
                    }
                    SystemVerilogCoverageSampleValue candidate {
                        0, 0U, value.width,
                        value.width > 64U ? candidate_bits : std::string { },
                        { }, false
                    };
                    if (value.width <= 64U) {
                        std::uint64_t scalar { };
                        for (const auto bit : candidate_bits) {
                            scalar = (scalar << 1U)
                                | static_cast<std::uint64_t>(bit == '1');
                        }
                        candidate.value = static_cast<std::int64_t>(scalar);
                    }
                    if (!append_cross_candidate(
                            result, identities, candidate, current, bin)) {
                        return std::nullopt;
                    }
                }
                continue;
            }
            if (value.exact_value || !value.exact_bits.empty()
                || !value.exact_unknown_bits.empty()) {
                if (!append_cross_candidate(
                        result, identities, bin_exact_sample(value), current, bin)) {
                    return std::nullopt;
                }
                continue;
            }
            if ((!value.range_left || !value.range_right)
                && (value.range_left_bits.empty()
                    || value.range_right_bits.empty())) {
                return std::nullopt;
            }
            SystemVerilogCoverageSampleValue left {
                value.range_left.value_or(0), 0U, value.width,
                value.range_left_bits, { }, value.range_left_signed
            };
            SystemVerilogCoverageSampleValue right {
                value.range_right.value_or(0), 0U, value.width,
                value.range_right_bits, { }, value.range_right_signed
            };
            const auto left_value = sample_guard_operand(left);
            const auto right_value = sample_guard_operand(right);
            if (!left_value.known || !right_value.known)
                return std::nullopt;
            const auto ascending = left_value.value <= right_value.value;
            auto candidate_value = left_value.value;
            for (;;) {
                const auto bits = coverage_integer_plane(
                    candidate_value, value.width);
                SystemVerilogCoverageSampleValue candidate {
                    0, 0U, value.width,
                    value.width > 64U ? bits : std::string { }, { },
                    value.range_left_signed && value.range_right_signed
                };
                if (value.width <= 64U) {
                    std::uint64_t scalar { };
                    for (const auto bit : bits) {
                        scalar = (scalar << 1U)
                            | static_cast<std::uint64_t>(bit == '1');
                    }
                    candidate.value = static_cast<std::int64_t>(scalar);
                }
                if (!append_cross_candidate(
                        result, identities, candidate, current, bin))
                    return std::nullopt;
                if (candidate_value == right_value.value)
                    break;
                candidate_value += ascending ? 1 : -1;
                if (result.size() >= kSystemVerilogCoverageMaximumWork)
                    return std::nullopt;
            }
        }
        return result;
    }

    [[nodiscard]] std::optional<std::vector<CrossFactorDomain>>
    cross_factor_domains(
        const SystemVerilogCovergroupDeclaration& declaration,
        const SystemVerilogCoverageDeclaration& cross,
        const SystemVerilogCovergroupSampleResult& sampled,
        const std::span<const SystemVerilogCovergroupSampleInput> inputs,
        bool& work_exceeded)
    {
        std::vector<CrossFactorDomain> result;
        result.reserve(cross.cross_operands.size());
        std::size_t product { 1U };
        for (const auto& operand : cross.cross_operands) {
            if (!operand.resolved_declaration_index
                || *operand.resolved_declaration_index
                    >= declaration.coverage_declarations.size()) {
                return std::nullopt;
            }
            const auto sampled_coverpoint = std::ranges::find(
                sampled.coverpoints,
                *operand.resolved_declaration_index,
                &SystemVerilogCovergroupSampledCoverpoint::coverage_declaration_index);
            const auto input = std::ranges::find(
                inputs,
                *operand.resolved_declaration_index,
                &SystemVerilogCovergroupSampleInput::coverage_declaration_index);
            if (sampled_coverpoint == sampled.coverpoints.end()
                || !sampled_coverpoint->result.selected_bin_identity
                || input == inputs.end()) {
                return std::nullopt;
            }
            const auto& coverpoint = declaration.coverage_declarations[*operand.resolved_declaration_index];
            const auto& selected_identity
                = *sampled_coverpoint->result.selected_bin_identity;
            const auto selected_bin = std::ranges::find_if(
                coverpoint.bins,
                [&](const SystemVerilogCoverageBin& bin) {
                    const auto identity
                        = bin_identity(declaration, coverpoint, bin, nullptr);
                    // An automatic bin's identity is its own with the
                    // values it holds appended.
                    return bin.selection
                            == SystemVerilogCoverageBinSelection::Automatic
                        ? selected_identity.size() > identity.size()
                            && selected_identity.starts_with(identity)
                            && selected_identity[identity.size()] == '['
                        : identity == selected_identity;
                });
            if (selected_bin == coverpoint.bins.end())
                return std::nullopt;
            auto domain = cross_bin_domain(
                *selected_bin, input->value, coverpoint,
                SampledGuards { coverpoint, input->guards });
            if (!domain || domain->empty()
                || domain->size()
                    > kSystemVerilogCoverageMaximumWork / product) {
                work_exceeded = true;
                return std::nullopt;
            }
            product *= domain->size();
            result.push_back({ operand.name, std::move(*domain) });
        }
        return result;
    }

    [[nodiscard]] bool cross_with_matches(
        const std::span<const Token> predicate,
        const std::span<const CrossFactorDomain> factors,
        const boost::multiprecision::cpp_int& required,
        const bool match_all)
    {
        if (factors.empty())
            return false;
        std::vector<NamedGuardSample> samples(factors.size());
        boost::multiprecision::cpp_int matches { };
        bool failed_all { };
        const auto visit = [&](const auto& self, const std::size_t index) -> bool {
            if (index == factors.size()) {
                const auto truth = evaluate_guard(
                    predicate, *samples.front().value, samples);
                if (truth == GuardTruth::True) {
                    ++matches;
                    return !match_all && matches >= required;
                }
                failed_all = true;
                return match_all;
            }
            samples[index].name = factors[index].name;
            for (const auto& value : factors[index].values) {
                samples[index].value = &value;
                if (self(self, index + 1U))
                    return true;
            }
            return false;
        };
        if (required == 0)
            return true;
        const auto short_circuited = visit(visit, 0U);
        return match_all ? !failed_all : short_circuited;
    }

    bool cross_selection_match(
        std::span<const Token> tokens,
        const SystemVerilogCovergroupDeclaration& declaration,
        const SystemVerilogCovergroupInstance& instance,
        const SystemVerilogCoverageDeclaration& cross,
        const SystemVerilogCovergroupSampleResult& sampled,
        const std::span<const SystemVerilogCovergroupSampleInput> inputs,
        bool& work_exceeded)
    {
        tokens = strip_guard_parentheses(tokens);
        if (tokens.empty())
            return false;
        if (const auto with = top_level_keyword(tokens, "with")) {
            const auto left = *with + 1U;
            const auto right = matching_parenthesis(tokens, left);
            if (*with == 0U || !right || *right == left + 1U)
                return false;
            boost::multiprecision::cpp_int required { 1 };
            bool match_all { };
            auto suffix = *right + 1U;
            if (suffix < tokens.size()) {
                if (tokens[suffix].text != "matches")
                    return false;
                auto matches_tokens = strip_guard_parentheses(
                    tokens.subspan(suffix + 1U));
                if (matches_tokens.size() == 1U
                    && matches_tokens.front().text == "$") {
                    match_all = true;
                } else {
                    const auto parsed = guard_operand(
                        matches_tokens,
                        SystemVerilogCoverageSampleValue { });
                    if (!parsed.known || parsed.value < 0)
                        return false;
                    required = parsed.value;
                }
            }
            if (!cross_selection_match(
                    tokens.first(*with), declaration, instance, cross, sampled, inputs,
                    work_exceeded)) {
                return false;
            }
            const auto factors = cross_factor_domains(
                declaration, cross, sampled, inputs, work_exceeded);
            return factors && cross_with_matches(tokens.subspan(left + 1U, *right - left - 1U), *factors, required, match_all);
        }
        if (const auto operation = guard_operator(tokens, TokenKind::OrOr)) {
            return cross_selection_match(
                       tokens.first(*operation), declaration, instance, cross, sampled,
                       inputs, work_exceeded)
                || cross_selection_match(
                    tokens.subspan(*operation + 1U), declaration, instance, cross,
                    sampled, inputs, work_exceeded);
        }
        if (const auto operation = guard_operator(tokens, TokenKind::AndAnd)) {
            return cross_selection_match(
                       tokens.first(*operation), declaration, instance, cross, sampled,
                       inputs, work_exceeded)
                && cross_selection_match(
                    tokens.subspan(*operation + 1U), declaration, instance, cross,
                    sampled, inputs, work_exceeded);
        }
        if (tokens.front().text == "!") {
            return !cross_selection_match(
                tokens.subspan(1U), declaration, instance, cross, sampled, inputs,
                work_exceeded);
        }
        if (tokens.size() == 1U && tokens.front().kind == TokenKind::Identifier
            && tokens.front().text == cross.name) {
            return true;
        }
        if (tokens.size() < 4U || tokens.front().text != "binsof"
            || tokens[1].kind != TokenKind::LeftParen
            || tokens[2].kind != TokenKind::Identifier) {
            return false;
        }
        std::size_t right { 2U };
        int depth { 1 };
        for (; right < tokens.size(); ++right) {
            if (tokens[right].kind == TokenKind::LeftParen)
                ++depth;
            if (tokens[right].kind == TokenKind::RightParen)
                --depth;
            if (depth == 0)
                break;
        }
        if (right >= tokens.size())
            return false;
        const auto operand = std::ranges::find(
            cross.cross_operands,
            tokens[2].text,
            &SystemVerilogCoverageCrossOperand::name);
        if (operand == cross.cross_operands.end()
            || !operand->resolved_declaration_index) {
            return false;
        }
        const auto coverpoint = std::ranges::find(
            sampled.coverpoints,
            *operand->resolved_declaration_index,
            &SystemVerilogCovergroupSampledCoverpoint::coverage_declaration_index);
        if (coverpoint == sampled.coverpoints.end()
            || !coverpoint->result.selected_bin_identity) {
            return false;
        }
        std::optional<std::string_view> bin_name;
        std::size_t suffix = right + 1U;
        if (right >= 5U && tokens[3].kind == TokenKind::Dot
            && tokens[4].kind == TokenKind::Identifier) {
            bin_name = tokens[4].text;
        } else if (suffix + 1U < tokens.size()
            && tokens[suffix].kind == TokenKind::Dot
            && tokens[suffix + 1U].kind == TokenKind::Identifier) {
            bin_name = tokens[suffix + 1U].text;
            suffix += 2U;
        }
        if (bin_name) {
            const auto marker = "." + std::string { *bin_name };
            const auto position = coverpoint->result.selected_bin_identity->rfind(marker);
            if (position == std::string::npos)
                return false;
            const auto after = position + marker.size();
            if (after != coverpoint->result.selected_bin_identity->size()
                && (*coverpoint->result.selected_bin_identity)[after] != '[') {
                return false;
            }
        }
        if (suffix == tokens.size())
            return true;
        if (suffix + 1U >= tokens.size()
            || tokens[suffix].text != "intersect") {
            return false;
        }
        const auto input = std::ranges::find(
            inputs,
            *operand->resolved_declaration_index,
            &SystemVerilogCovergroupSampleInput::coverage_declaration_index);
        // binsof(x) intersect {...} selects the bins of x that have a value
        // in the set (19.6.1.1): the bin the sample selected is tested, not
        // the sampled value (xsim: bin {1,2,3} intersect {1} takes a sample
        // of 3). A bin not found by its identity (an element of an array
        // of bins) is tested by the sampled value.
        if (*operand->resolved_declaration_index < declaration.coverage_declarations.size()) {
            const auto& point = declaration.coverage_declarations[
                *operand->resolved_declaration_index];
            if (const auto intersects = systemverilog_coverage_bin_intersects(
                    instance, declaration, point,
                    *coverpoint->result.selected_bin_identity,
                    tokens.subspan(suffix + 1U))) {
                return *intersects;
            }
        }
        return input != inputs.end()
            && cross_intersect_match(tokens.subspan(suffix + 1U), input->value);
    }

} // namespace

std::vector<const std::vector<Token>*> systemverilog_coverage_guards(
    const SystemVerilogCoverageDeclaration& item)
{
    std::vector<const std::vector<Token>*> guards;
    const auto add = [&](const std::vector<Token>& tokens) {
        if (!tokens.empty() && !guard_number(guards, tokens))
            guards.push_back(&tokens);
    };
    add(item.iff_tokens);
    for (const auto& bin : item.bins)
        add(bin.iff_tokens);
    return guards;
}

bool systemverilog_coverage_with_allows(
    const std::span<const Token> tokens,
    const SystemVerilogCoverageSampleValue& value)
{
    if (tokens.empty())
        return true;
    // The bins are read before the coverpoint's type is known. The literal's
    // own type is not it (19.5.1.1), so the value is taken wide enough that
    // the expression's products and sums do not wrap.
    const auto held = sample_guard_operand(value);
    if (!held.known || held.real)
        return evaluate_guard(tokens, value) == GuardTruth::True;
    const auto width = 2U * std::max<std::uint32_t>(64U, value.width);
    const SystemVerilogCoverageSampleValue wide { 0, 0U, width,
        coverage_integer_plane(held.value, width), { }, true };
    return evaluate_guard(tokens, wide) == GuardTruth::True;
}

SystemVerilogCoverageSampleResult sample_systemverilog_coverpoint(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const std::size_t coverage_declaration_index,
    const SystemVerilogCoverageSampleValue& value,
    std::vector<Diagnostic>& diagnostics,
    const std::vector<bool>& guard_values)
{
    SystemVerilogCoverageSampleResult result;
    if (instance.declaration_identity != declaration.canonical_identity
        || coverage_declaration_index
            >= declaration.coverage_declarations.size()) {
        return result;
    }
    const auto& coverpoint = declaration.coverage_declarations[coverage_declaration_index];
    if (coverpoint.kind
        != SystemVerilogCoverageDeclarationKind::Coverpoint) {
        return result;
    }
    if (!ensure_automatic_bins(instance, declaration, coverpoint, value,
            result.automatic_bins_created, diagnostics))
        return result;
    const SampledGuards guards { coverpoint, guard_values };
    if (!guards.allows(coverpoint.iff_tokens))
        return result;

    auto previous = std::ranges::find(
        instance.previous_samples,
        coverpoint.declaration_index,
        &SystemVerilogCoveragePreviousSample::coverage_declaration_index);
    const bool had_previous = previous != instance.previous_samples.end();

    const SystemVerilogCoverageBin* regular_match { };
    const SystemVerilogCoverageBin* illegal_match { };
    const SystemVerilogCoverageBin* ignore_match { };
    bool has_transition_bins { };
    for (const auto& bin : coverpoint.bins) {
        if (bin.selection != SystemVerilogCoverageBinSelection::Explicit) {
            continue;
        }
        has_transition_bins = has_transition_bins || !bin.transitions.empty();
        // A false guard keeps the count from being incremented at this
        // sample; the transition takes place all the same (19.5.1).
        const bool matched = bin.transitions.empty()
            ? exact_match(bin, value)
            : advance_transition_bin(instance, coverpoint, bin, value);
        if (!matched || !guards.allows(bin.iff_tokens))
            continue;
        if (bin.kind == SystemVerilogCoverageBinKind::Ignore) {
            if (!ignore_match)
                ignore_match = &bin;
        } else if (bin.kind == SystemVerilogCoverageBinKind::Illegal) {
            if (!illegal_match)
                illegal_match = &bin;
        } else if (!regular_match) {
            regular_match = &bin;
        }
    }
    const SystemVerilogCoverageBin* selected = ignore_match
        ? ignore_match
        : illegal_match ? illegal_match
                        : regular_match;
    if (!selected) {
        const bool active_transition = std::ranges::any_of(
            instance.transition_progress,
            [&](const SystemVerilogCoverageTransitionProgress& progress) {
                return progress.coverage_declaration_index
                    == coverpoint.declaration_index;
            });
        const auto fallback_selection = has_transition_bins
            ? SystemVerilogCoverageBinSelection::DefaultSequence
            : SystemVerilogCoverageBinSelection::Default;
        const auto found = std::ranges::find_if(
            coverpoint.bins,
            [&](const SystemVerilogCoverageBin& bin) {
                return bin.selection == fallback_selection
                    && guards.allows(bin.iff_tokens)
                    && (!has_transition_bins
                        || (had_previous && !active_transition));
            });
        if (found != coverpoint.bins.end())
            selected = &*found;
    }
    // A coverpoint with automatic bins has no regular bin, so its
    // transition bins are ignore or illegal ones; they do not stop the
    // automatic bins (19.5.5: cg23).
    if (!selected && !sample_has_unknown(value)) {
        const auto found = std::ranges::find_if(
            coverpoint.bins,
            [&](const SystemVerilogCoverageBin& bin) {
                return bin.selection
                    == SystemVerilogCoverageBinSelection::Automatic
                    && guards.allows(bin.iff_tokens);
            });
        if (found != coverpoint.bins.end())
            selected = &*found;
    }

    if (!value.is_real() && !had_previous) {
        SystemVerilogCoveragePreviousSample created;
        created.coverage_declaration_index = coverpoint.declaration_index;
        created.value = value.value;
        created.unknown_mask = value.unknown_mask;
        created.width = value.width;
        created.value_bits = value.value_bits;
        created.unknown_bits = value.unknown_bits;
        created.signed_value = value.signed_value;
        instance.previous_samples.push_back(std::move(created));
    } else if (!value.is_real()) {
        previous->value = value.value;
        previous->unknown_mask = value.unknown_mask;
        previous->width = value.width;
        previous->value_bits = value.value_bits;
        previous->unknown_bits = value.unknown_bits;
        previous->signed_value = value.signed_value;
    }
    if (!selected)
        return result;
    if (selected->selection == SystemVerilogCoverageBinSelection::Automatic) {
        const auto* const bucket = automatic_bucket(instance, coverpoint, *selected, value);
        if (bucket == nullptr)
            return result;
        result.selected_bin_identity = bucket->identity;
    } else {
        result.selected_bin_identity = bin_identity(
            declaration, coverpoint, *selected, nullptr);
    }
    if (!selected->transitions.empty()) {
        reset_transition_bin(instance, coverpoint, *selected);
    }
    if (selected->kind == SystemVerilogCoverageBinKind::Ignore) {
        result.ignored = true;
        return result;
    }

    if (!record_hit(
            instance,
            coverpoint,
            *selected,
            *result.selected_bin_identity,
            result,
            diagnostics)) {
        return result;
    }
    if (selected->kind == SystemVerilogCoverageBinKind::Illegal) {
        result.illegal = true;
        const auto identity = result.hit_bin_identities.back();
        SystemVerilogCoverageIllegalBinReport report;
        report.bin_identity = identity;
        report.sampled_value = value.value;
        report.sampled_unknown_mask = value.unknown_mask;
        report.sampled_width = value.width;
        report.sampled_value_bits = value.value_bits;
        report.sampled_unknown_bits = value.unknown_bits;
        report.sampled_signed = value.signed_value;
        report.sampled_scalar_kind = value.scalar_kind;
        report.sampled_scalar_bits = value.scalar_bits;
        report.span = selected->span;
        instance.illegal_bin_reports.push_back(std::move(report));
        diagnostics.push_back(Diagnostic {
            DiagnosticSeverity::Error,
            "FSIM-SV-COV-001",
            "sampled value " + sample_identity(value)
                + " matched illegal coverage bin '" + identity + "'",
            selected->span,
            { } });
    }
    return result;
}

SystemVerilogCoverageSampleResult sample_systemverilog_coverpoint(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const std::size_t coverage_declaration_index,
    const std::int64_t value,
    std::vector<Diagnostic>& diagnostics,
    const std::vector<bool>& guard_values)
{
    return sample_systemverilog_coverpoint(
        instance,
        declaration,
        coverage_declaration_index,
        SystemVerilogCoverageSampleValue { value, 0U, 64U },
        diagnostics, guard_values);
}

SystemVerilogCovergroupSampleResult sample_systemverilog_covergroup(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const std::span<const SystemVerilogCovergroupSampleInput> inputs,
    std::vector<Diagnostic>& diagnostics)
{
    SystemVerilogCovergroupSampleResult result;
    if (instance.declaration_identity != declaration.canonical_identity) {
        return result;
    }
    if (!validate_systemverilog_coverage_sample_resources(
            instance, declaration, inputs.size(), diagnostics)) {
        return result;
    }
    std::vector<std::size_t> seen;
    seen.reserve(inputs.size());
    for (const auto& input : inputs) {
        if (input.coverage_declaration_index
                >= declaration.coverage_declarations.size()
            || std::ranges::find(seen, input.coverage_declaration_index)
                != seen.end()) {
            return { };
        }
        seen.push_back(input.coverage_declaration_index);
    }

    const auto has_cross_with = std::ranges::any_of(
        declaration.coverage_declarations,
        [](const SystemVerilogCoverageDeclaration& coverage) {
            return coverage.kind
                == SystemVerilogCoverageDeclarationKind::Cross
                && std::ranges::any_of(
                    coverage.bins,
                    [](const SystemVerilogCoverageBin& bin) {
                        return std::ranges::any_of(
                            bin.cross_selection_tokens,
                            [](const Token& token) {
                                return token.text == "with";
                            });
                    });
        });
    const auto original_instance = has_cross_with
        ? std::optional<SystemVerilogCovergroupInstance> { instance }
        : std::nullopt;
    const auto original_diagnostic_count = diagnostics.size();
    if (!initialize_systemverilog_cross_inventory(
            instance, declaration, diagnostics)) {
        return result;
    }

    result.coverpoints.reserve(inputs.size());
    bool automatic_bins_created { };
    for (const auto& input : inputs) {
        if (declaration.coverage_declarations[input.coverage_declaration_index].kind
            != SystemVerilogCoverageDeclarationKind::Coverpoint) {
            continue;
        }
        result.coverpoints.push_back({ input.coverage_declaration_index,
            sample_systemverilog_coverpoint(
                instance,
                declaration,
                input.coverage_declaration_index,
                input.value,
                diagnostics,
                input.guards) });
        automatic_bins_created = automatic_bins_created
            || result.coverpoints.back().result.automatic_bins_created;
    }
    // A cross of automatic bins has its bins once they exist (19.6): the
    // inventory adds them, keeping every state it holds.
    if (automatic_bins_created) {
        instance.cross_inventory_initialized = false;
        if (!initialize_systemverilog_cross_inventory(
                instance, declaration, diagnostics)) {
            return result;
        }
    }

    for (const auto& cross : declaration.coverage_declarations) {
        if (cross.kind != SystemVerilogCoverageDeclarationKind::Cross)
            continue;
        const auto cross_input = std::ranges::find_if(
            inputs, [&](const SystemVerilogCovergroupSampleInput& input) {
                return &declaration.coverage_declarations[input.coverage_declaration_index]
                    == &cross;
            });
        const std::vector<bool> unguarded;
        const SampledGuards guards { cross,
            cross_input == inputs.end() ? unguarded : cross_input->guards };
        // A cross whose guard is false is ignored at this sample (19.6).
        if (!guards.allows(cross.iff_tokens))
            continue;
        std::vector<std::string> tuple;
        bool excluded { };
        bool complete { !cross.cross_operands.empty() };
        for (const auto& operand : cross.cross_operands) {
            if (!operand.resolved_declaration_index) {
                complete = false;
                break;
            }
            const auto sampled = std::ranges::find(
                result.coverpoints,
                *operand.resolved_declaration_index,
                &SystemVerilogCovergroupSampledCoverpoint::coverage_declaration_index);
            if (sampled == result.coverpoints.end()
                || !sampled->result.selected_bin_identity) {
                complete = false;
                break;
            }
            tuple.push_back(*sampled->result.selected_bin_identity);
            excluded = excluded || sampled->result.ignored || sampled->result.illegal;
        }
        if (!complete)
            continue;
        const SystemVerilogCoverageBin* regular_cross_bin { };
        const SystemVerilogCoverageBin* illegal_cross_bin { };
        const SystemVerilogCoverageBin* ignore_cross_bin { };
        for (const auto& bin : cross.bins) {
            if (!guards.allows(bin.iff_tokens))
                continue;
            bool work_exceeded { };
            if (!cross_selection_match(
                    bin.cross_selection_tokens, declaration, instance, cross, result,
                    inputs, work_exceeded)) {
                if (work_exceeded && original_instance) {
                    instance = *original_instance;
                    diagnostics.resize(original_diagnostic_count);
                    diagnostics.push_back(Diagnostic {
                        DiagnosticSeverity::Error,
                        "FSIM-SV-COV-005",
                        "coverage cross selection exceeds the governed exact "
                        "candidate-domain work budget",
                        bin.span,
                        { } });
                    return { };
                }
                continue;
            }
            if (bin.kind == SystemVerilogCoverageBinKind::Ignore) {
                if (!ignore_cross_bin)
                    ignore_cross_bin = &bin;
            } else if (bin.kind == SystemVerilogCoverageBinKind::Illegal) {
                if (!illegal_cross_bin)
                    illegal_cross_bin = &bin;
            } else if (!regular_cross_bin) {
                regular_cross_bin = &bin;
            }
        }
        const auto selected_cross_bin = ignore_cross_bin
            ? ignore_cross_bin
            : illegal_cross_bin ? illegal_cross_bin
                                : regular_cross_bin;
        if (!cross.bins.empty() && !selected_cross_bin
            && !declaration.effective_cross_retain_auto_bins)
            continue;
        const auto weight = selected_cross_bin
            ? selected_cross_bin->weight
            : cross.effective_weight;
        const auto goal = selected_cross_bin
            ? selected_cross_bin->goal
            : cross.effective_goal;
        const auto at_least = selected_cross_bin
            ? selected_cross_bin->at_least
            : cross.effective_at_least;
        excluded = excluded || (selected_cross_bin && selected_cross_bin->kind != SystemVerilogCoverageBinKind::Regular);
        const auto& origin = cross.origin_covergroup_identity.empty()
            ? declaration.canonical_identity
            : cross.origin_covergroup_identity;
        auto identity = selected_cross_bin
            ? coverage_bin_identity(
                  origin, cross.name, selected_cross_bin->name)
            : coverage_cross_tuple_identity(origin, cross.name, tuple.size(),
                  [&](const std::size_t index) -> const std::string& {
                      return tuple[index];
                  });
        auto state = std::ranges::find(
            instance.cross_bin_state,
            identity,
            &SystemVerilogCoverageCrossBinState::identity);
        if (state == instance.cross_bin_state.end()) {
            SystemVerilogCoverageCrossBinState created;
            created.coverage_declaration_index = cross.declaration_index;
            if (selected_cross_bin) {
                created.bin_declaration_index = selected_cross_bin->declaration_index;
            }
            created.identity = identity;
            created.operand_bin_identities = tuple;
            created.weight = weight;
            created.goal = goal;
            created.at_least = at_least;
            created.excluded = excluded;
            created.hit_count = excluded ? 0U : 1U;
            created.exclusion_count = excluded ? 1U : 0U;
            created.covered = !excluded && created.hit_count >= created.at_least;
            instance.cross_bin_state.push_back(std::move(created));
        } else if (excluded) {
            state->excluded = true;
            if (state->exclusion_count != std::numeric_limits<std::uint64_t>::max()) {
                ++state->exclusion_count;
            }
        } else {
            if (state->hit_count == std::numeric_limits<std::uint64_t>::max()) {
                diagnostics.push_back(Diagnostic {
                    DiagnosticSeverity::Error,
                    "FSIM-SV-COV-002",
                    "coverage hit count overflow for cross bin '" + identity + "'",
                    selected_cross_bin ? selected_cross_bin->span : cross.span,
                    { } });
                continue;
            }
            ++state->hit_count;
            state->covered = state->hit_count >= state->at_least;
        }
        if (excluded) {
            result.excluded_cross_bin_identities.push_back(std::move(identity));
        } else {
            result.hit_cross_bin_identities.push_back(std::move(identity));
        }
    }
    return result;
}

} // namespace fsim::frontend
