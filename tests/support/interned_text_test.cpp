// SPDX-License-Identifier: Apache-2.0
// support::InternedText (analysis plan C3, audit R12-8): one pooled string
// per distinct text, equality by identity consistent with the text, ordering
// and hashing by the text (so a container orders and finds it as it did the
// std::string it replaced), and safe to intern from parallel threads.
#include "fsim/support/interned_text.hpp"

#include <cassert>
#include <compare>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using fsim::support::InternedText;

void test_identity_and_text()
{
    const InternedText empty;
    assert(empty.empty());
    assert(empty == InternedText { std::string_view { } });
    assert(empty.str().empty());

    const std::string path = "uvvm_util/src/methods_pkg.vhd";
    const InternedText first { path };
    const InternedText second { std::string_view { path } };
    const InternedText third { path.c_str() };
    // One pooled string per text.
    assert(&first.str() == &second.str());
    assert(&first.str() == &third.str());
    assert(first == second);
    assert(first == path);
    assert(first == std::string_view { path });
    assert(first == path.c_str());
    assert(first.size() == path.size());
    assert(std::string_view { first } == path);

    InternedText assigned;
    assigned = path;
    assert(assigned == first);
    assigned = "other.vhd";
    assert(assigned != first);
    assert(assigned == std::string { "other.vhd" });
}

void test_ordering_and_hash_follow_the_text()
{
    const std::vector<std::string> texts {
        "b.vhd", "a.vhd", "c/d.sv", "a.vhd", "", "a.vhdl" };
    std::set<std::string> by_string(texts.begin(), texts.end());
    std::set<InternedText> by_interned;
    for (const auto& text : texts) {
        by_interned.insert(InternedText { text });
    }
    assert(by_string.size() == by_interned.size());
    auto expected = by_string.begin();
    for (const auto& interned : by_interned) {
        assert(interned.str() == *expected);
        ++expected;
    }
    for (const auto& left : texts) {
        for (const auto& right : texts) {
            const InternedText a { left };
            const InternedText b { right };
            assert((a <=> b) == (left.compare(right) <=> 0));
            assert((a == b) == (left == right));
        }
    }
    assert(std::hash<InternedText> { }(InternedText { "x.sv" })
        == std::hash<std::string_view> { }("x.sv"));
}

void test_parallel_interning()
{
    constexpr int threads = 8;
    constexpr int names = 200;
    std::vector<std::vector<const std::string*>> seen(threads);
    std::vector<std::thread> workers;
    for (int thread = 0; thread < threads; ++thread) {
        workers.emplace_back([thread, &seen] {
            for (int index = 0; index < names; ++index) {
                const InternedText text {
                    "parallel/file_" + std::to_string(index) + ".vhd" };
                seen[static_cast<std::size_t>(thread)].push_back(&text.str());
            }
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }
    for (int thread = 1; thread < threads; ++thread) {
        assert(seen[static_cast<std::size_t>(thread)] == seen[0]);
    }
}

} // namespace

int main()
{
    test_identity_and_text();
    test_ordering_and_hash_follow_the_text();
    test_parallel_interning();
    return 0;
}
