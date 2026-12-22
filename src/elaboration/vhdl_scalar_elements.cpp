// SPDX-License-Identifier: Apache-2.0
#include "vhdl_scalar_elements.hpp"

#include "fsim/support/index_distance.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>

namespace fsim::elaboration {

namespace {

    using runtime::simir::VhdlScalarRun;

    /// Whether a type without subelements is one scalar and not a vector of
    /// one-bit elements.
    template<typename Type>
    bool scalar_type(const Type& type, const frontend::ValueDomain domain)
    {
        return type.vhdl_physical != nullptr || type.integer_range
            || !type.enumeration_literals.empty()
            // A net, of a built-in or user-defined net type, keeps the
            // type's name in systemverilog_net_type.
            || (domain == frontend::ValueDomain::Integer
                && type.systemverilog_net_type.empty()
                && type.systemverilog_scalar
                    == frontend::SystemVerilogScalarKind::None);
    }

    class ScalarElements {
    public:
        template<typename Type>
        void add(const Type& type, const frontend::ValueDomain domain,
            const std::uint64_t low, const std::optional<std::uint64_t> width)
        {
            if (type.vhdl_array != nullptr) {
                add_array(*type.vhdl_array, low, width);
            } else if (!type.packed_members.empty()) {
                add_record(type.packed_members, low);
            } else if (width && scalar_type(type, domain)) {
                add_scalar(low, *width);
            }
        }

        [[nodiscard]] std::vector<VhdlScalarRun> take()
        {
            std::ranges::sort(runs_, { }, &VhdlScalarRun::low);
            return std::move(runs_);
        }

    private:
        void add_scalar(const std::uint64_t low, const std::uint64_t width)
        {
            if (width <= 1U || low > limit || width > limit - low) {
                return;
            }
            runs_.push_back({ static_cast<std::uint32_t>(low),
                static_cast<std::uint32_t>(width), 1U,
                static_cast<std::uint32_t>(width) });
        }

        void add_record(const std::vector<PackedMemberMetadata>& members,
            const std::uint64_t low)
        {
            for (const auto& member : members) {
                if (!member.nested_types.empty()) {
                    const auto& type = member.nested_types.front();
                    add(type, type.domain, low + member.lsb_offset,
                        member.width());
                } else if (member.domain == frontend::ValueDomain::Integer) {
                    add_scalar(low + member.lsb_offset,
                        member.width().value_or(0U));
                }
            }
        }

        void add_array(const VhdlArrayMetadata& array, const std::uint64_t low,
            const std::optional<std::uint64_t> width)
        {
            std::uint64_t count = 1U;
            for (const auto& dimension : array.dimensions) {
                if (dimension.null || !dimension.range) {
                    return;
                }
                const auto length = support::index_distance(
                    dimension.range->left, dimension.range->right);
                if (length >= limit || count > limit / (length + 1U)) {
                    return;
                }
                count *= length + 1U;
            }
            if (!width || *width > limit || array.element_types.empty()
                || array.dimensions.empty() || *width % count != 0U) {
                return;
            }
            const auto stride = *width / count;
            ScalarElements element;
            element.add(array.element_types.front(),
                array.element_types.front().domain, 0U, stride);
            const auto runs = element.take();
            if (runs.size() == 1U
                && (runs.front().count == 1U
                    || runs.front().stride * std::uint64_t { runs.front().count }
                        == stride)) {
                // The same scalars at one distance through the whole array.
                auto run = runs.front();
                run.low += static_cast<std::uint32_t>(low);
                if (run.count == 1U) {
                    run.stride = static_cast<std::uint32_t>(stride);
                }
                run.count *= static_cast<std::uint32_t>(count);
                runs_.push_back(run);
                return;
            }
            for (std::uint64_t index = 0U; index < count; ++index) {
                for (auto run : runs) {
                    run.low += static_cast<std::uint32_t>(low + index * stride);
                    runs_.push_back(run);
                }
            }
        }

        static constexpr std::uint64_t limit
            = std::numeric_limits<std::uint32_t>::max();
        std::vector<VhdlScalarRun> runs_;
    };

} // namespace

std::vector<runtime::simir::VhdlScalarRun> vhdl_scalar_elements(
    const SignalInfo& signal)
{
    ScalarElements elements;
    elements.add(signal, signal.source_domain, 0U, signal.width);
    return elements.take();
}

} // namespace fsim::elaboration
