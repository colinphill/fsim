// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <utility>

namespace fsim::support {
/// Appends `site` and the command line to $FSIM_VERIFY_MISMATCH_LOG, when
/// set (native file I/O, support/trace.cpp).
void append_lookup_mismatch_log(const char* site) noexcept;
} // namespace fsim::support

namespace fsim::semantic {

// Verify mode of the scan-free lookups (FSIM_VERIFY_LOOKUP_INDEXES=1, owner
// 11-21; one verify layer, gate BD2 K6). Production code keeps a superset
// index plus the old predicate and never scans. Verify mode
// - checks an index that is kept or caught up across changes against a
//   fresh build of it, once per build or change (verify_index), and
// - compares a composite answer (an index bucket filtered or ordered by the
//   production predicate) with the old whole-table scan (checked_find).
// A difference aborts and names the site.

/// Whether FSIM_VERIFY_LOOKUP_INDEXES=1 (read once).
[[nodiscard]] inline bool lookup_verify_enabled() noexcept
{
    static const bool enabled = [] {
        const char* value = std::getenv("FSIM_VERIFY_LOOKUP_INDEXES");
        return value != nullptr && value[0] == '1';
    }();
    return enabled;
}

/// Whether FSIM_VERIFY_KEEP_GOING=1 (read once): a mismatch is reported
/// and the run goes on, so one run lists every mismatch (gate BE R4).
[[nodiscard]] inline bool lookup_keep_going() noexcept
{
    static const bool enabled = [] {
        const char* value = std::getenv("FSIM_VERIFY_KEEP_GOING");
        return value != nullptr && value[0] == '1';
    }();
    return enabled;
}

/// Names the site whose index disagrees with a fresh search and aborts,
/// or, with FSIM_VERIFY_KEEP_GOING=1, returns to the caller, which goes on
/// with its production answer.
inline void lookup_mismatch(const char* site) noexcept
{
    std::fprintf(stderr,
        "FSIM_VERIFY_LOOKUP_INDEXES: %s disagrees with a fresh search\n",
        site);
    if (lookup_keep_going()) {
        // Tests that run fsim through a script keep its output only when
        // they fail, and a reported mismatch no longer fails them: the
        // mismatch also goes to $FSIM_VERIFY_MISMATCH_LOG with the command
        // line, so a sweep's log lists it.
        support::append_lookup_mismatch_log(site);
        return;
    }
    std::abort();
}

/// `indexed()`; in verify mode also `old_scan()`, and a mismatch (by `same`,
/// default ==) aborts naming `site`. The old scan runs in verify mode only.
template <typename Indexed, typename OldScan, typename Same = std::equal_to<>>
[[nodiscard]] auto checked_find(const char* site, Indexed&& indexed,
    OldScan&& old_scan, Same&& same = Same { })
{
    auto result = std::forward<Indexed>(indexed)();
    if (lookup_verify_enabled()
        && !std::invoke(std::forward<Same>(same), std::as_const(result),
            std::forward<OldScan>(old_scan)())) {
        lookup_mismatch(site);
    }
    return result;
}

/// In verify mode: `fresh()` (the index built again from its records) must
/// equal `index`, bucket by bucket; else abort naming `site`.
template <typename Index, typename Fresh>
void verify_index(const char* site, const Index& index, Fresh&& fresh)
{
    if (lookup_verify_enabled() && !(std::forward<Fresh>(fresh)() == index)) {
        lookup_mismatch(site);
    }
}

/// Test hook of the owner guards (fsim.verify-index-guard-*): whether
/// FSIM_VERIFY_LOOKUP_CORRUPT names `owner`. Consulted in verify mode only.
[[nodiscard]] inline bool lookup_corrupt_requested(const char* owner) noexcept
{
    if (!lookup_verify_enabled()) {
        return false;
    }
    static const char* const value = std::getenv("FSIM_VERIFY_LOOKUP_CORRUPT");
    return value != nullptr && std::strcmp(value, owner) == 0;
}

/// verify_index for an index an owner holds: when the guard test names
/// `owner`, `corrupt(index)` first empties or perturbs the built index, as a
/// faulty builder would, so that the check must abort.
template <typename Index, typename Fresh, typename Corrupt>
void verify_index(const char* site, const char* owner, Index& index,
    Fresh&& fresh, Corrupt&& corrupt)
{
    if (!lookup_verify_enabled()) {
        return;
    }
    if (lookup_corrupt_requested(owner)) {
        std::forward<Corrupt>(corrupt)(index);
    }
    verify_index(site, std::as_const(index), std::forward<Fresh>(fresh));
}

/// In verify mode, once per build of a first-match index (each key -> the
/// first record of `records`, in table order, with that key): for every
/// record `r` with `in_index(r)`, `first_of(key_of(r))` is a record with
/// r's key at or before `r`, and the index holds `index_size` keys, one per
/// distinct key. Else abort naming `site`.
template <typename Records, typename InIndex, typename KeyOf, typename FirstOf>
void verify_first_match_index(const char* site, const Records& records,
    const std::size_t index_size, InIndex&& in_index, KeyOf&& key_of,
    FirstOf&& first_of)
{
    if (!lookup_verify_enabled()) {
        return;
    }
    std::size_t keys { };
    for (const auto& record : records) {
        if (!in_index(record)) {
            continue;
        }
        const auto key = key_of(record);
        const auto* const first = first_of(key);
        if (first == nullptr || first > &record || !in_index(*first)
            || !(key_of(*first) == key)) {
            lookup_mismatch(site);
        }
        keys += first == &record ? 1U : 0U;
    }
    if (keys != index_size) {
        lookup_mismatch(site);
    }
}

} // namespace fsim::semantic
