// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <type_traits>
#include <vector>

// The linker's table append (analysis plan C2), in its own header so its
// cases are tested directly (tests/semantic/linker_append_test.cpp; audit
// R12-3).
namespace fsim::semantic::linker_detail {

// Appends `source`'s records after `destination`'s. A source whose buffer
// has room for the destination's records (a compile's own HIR, sized for its
// link) takes them in front of its own, in place: the linked table is then
// not a second buffer the size of the compile's beside it. The records end
// in the same order either way; `source` is left empty or moved-from.
template <typename T>
void append_records_hosted(std::vector<T>& destination, std::vector<T>& source)
{
    if constexpr (std::is_default_constructible_v<T>) {
        if (destination.capacity() - destination.size() < source.size()
            && source.capacity() - source.size() >= destination.size()) {
            const auto before = destination.size();
            const auto count = source.size();
            // With nothing in front the source's records stay where they
            // are (shifting them by zero would move each onto itself, which
            // empties a std::string).
            if (before != 0U) {
                source.resize(before + count);
                std::move_backward(source.begin(),
                    source.begin() + static_cast<std::ptrdiff_t>(count),
                    source.end());
                std::move(destination.begin(), destination.end(), source.begin());
            }
            destination = std::move(source);
            source.clear();
            return;
        }
    }
    destination.insert(
        destination.end(),
        std::make_move_iterator(source.begin()),
        std::make_move_iterator(source.end()));
}

} // namespace fsim::semantic::linker_detail
