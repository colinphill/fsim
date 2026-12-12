// SPDX-License-Identifier: Apache-2.0
// ZeroedRegisterAllocator (Q-C2-5): zero values constructed in a fresh page
// block are neither written nor read, and every vector operation still
// sees the values it should: a shrink or clear makes the block's storage
// hold values, a copy starts on its own storage, and move and swap carry
// the block's state with it.
#include "../../src/runtime/zeroed_register_allocator.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace {

using fsim::runtime::simir::static_kernel_detail::ZeroedRegisterAllocator;
using Words = std::vector<std::uint64_t, ZeroedRegisterAllocator<std::uint64_t>>;

int failures = 0;

void check(const bool condition, const std::string& what)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures;
    }
}

bool all_zero(const Words& words, const std::size_t from = 0U)
{
    for (std::size_t index = from; index < words.size(); ++index) {
        if (words[index] != 0U) {
            return false;
        }
    }
    return true;
}

// Past ZeroedRegisterAllocator::page_bytes: page-backed storage.
constexpr std::size_t large = 1U << 15U;

} // namespace

int main()
{
    {
        Words words(large);
        check(words.size() == large && all_zero(words), "a fresh large vector is zero");
        words[5] = 7U;
        words.resize(3U);
        words.resize(large);
        check(words[5] == 0U && all_zero(words), "a shrink then a grow value-initializes");
        words[9] = 9U;
        words.clear();
        words.resize(16U);
        check(all_zero(words), "a clear then a grow value-initializes");
        words.resize(large);
        words[100] = 1U;
        words.pop_back();
        words.push_back(0U);
        words.emplace_back();
        check(words.back() == 0U && words[large - 1U] == 0U && words[100] == 1U,
            "pop_back then push_back and emplace_back hold their values");
    }
    {
        Words source(large);
        source[1] = 11U;
        source[large - 1U] = 13U;
        Words copy { source };
        check(copy.size() == large && copy[1] == 11U && copy[large - 1U] == 13U
                && copy[2] == 0U,
            "a copy holds the source's values");
        copy[2] = 5U;
        copy.resize(1U);
        copy.resize(large);
        check(copy[1] == 0U && copy[2] == 0U, "a copy's shrink then grow value-initializes");
        check(source[1] == 11U && source[2] == 0U, "the source is unchanged");
    }
    {
        Words first(large);
        Words second(large);
        first[3] = 3U;
        second[4] = 4U;
        first.swap(second);
        check(first[4] == 4U && second[3] == 3U, "swap exchanges the storage");
        // Each now holds the other's former block; a shrink and a grow
        // value-initialize, twice swapped back.
        first.resize(1U);
        first.resize(large);
        check(first[4] == 0U, "a swapped vector's shrink then grow value-initializes");
        first.swap(second);
        second.resize(1U);
        second.resize(large);
        check(second[4] == 0U && first[3] == 3U, "swapped back, values stay right");
        first[6] = 6U;
        first.resize(1U);
        first.resize(large);
        check(first[6] == 0U, "swapped back, a shrink then grow value-initializes");
    }
    {
        Words source(large);
        source[8] = 8U;
        Words moved { std::move(source) };
        moved[9] = 9U;
        moved.resize(1U);
        moved.resize(large);
        check(moved[8] == 0U && moved[9] == 0U, "a moved vector's shrink then grow value-initializes");
        Words target(large);
        target[10] = 10U;
        target = std::move(moved);
        target[11] = 11U;
        target.resize(1U);
        target.resize(large);
        check(target[10] == 0U && target[11] == 0U, "move assignment keeps value-initialization right");
        Words assigned(4U);
        assigned = target;
        assigned[12] = 12U;
        assigned.resize(1U);
        assigned.resize(large);
        check(all_zero(assigned), "copy assignment keeps value-initialization right");
    }
    {
        // Small storage (calloc) behaves alike.
        Words small(16U);
        small[2] = 2U;
        small.resize(1U);
        small.resize(16U);
        check(all_zero(small), "small storage: a shrink then a grow value-initializes");
        small.reserve(large);
        small[3] = 3U;
        small.resize(2U);
        small.resize(large);
        check(small[3] == 0U && all_zero(small, 2U), "a reserve then a shrink and grow value-initializes");
    }
    {
        // The operations that hand storage over without the allocator, or
        // shift values in place.
        Words words(large);
        words[5] = 5U;
        words.assign(large * 2U, 0U);
        check(words.size() == large * 2U && all_zero(words),
            "assign of more than the capacity value-initializes");
        words[7] = 7U;
        words.resize(1U);
        words.resize(large * 2U);
        check(all_zero(words), "after assign, a shrink then grow value-initializes");
        words.assign(large, 3U);
        words.assign(large, 0U);
        check(all_zero(words), "assign within the capacity writes zeros over values");
        words[20] = 20U;
        words.insert(words.begin(), 4U, 0U);
        check(words[24] == 20U && words[0] == 0U && all_zero(words, 25U),
            "insert shifts values and fills zeros");
        words.erase(words.begin(), words.begin() + 10);
        check(words[14] == 20U && words[0] == 0U, "erase shifts values");
        words.resize(15U);
        words.shrink_to_fit();
        words.resize(large);
        check(words[14] == 20U && all_zero(words, 15U),
            "shrink_to_fit then a grow value-initializes");
        Words moved { std::move(words), ZeroedRegisterAllocator<std::uint64_t> { } };
        moved[30] = 30U;
        moved.resize(16U);
        moved.resize(large);
        check(moved[14] == 20U && all_zero(moved, 15U),
            "the allocator-extended move keeps value-initialization right");
    }
    if (failures == 0) {
        std::puts("zeroed register allocator: ok");
    }
    return failures == 0 ? 0 : 1;
}
