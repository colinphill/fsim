// SPDX-License-Identifier: Apache-2.0
#pragma once

// The workspace's persisted lowered-body cache (REPLAN R8d): the groups
// elaborate lowered, kept in one file of the cache directory and valid while
// the design's library objects and the fsim build that lowered them are the
// same (lowered_body_cache.hpp).

#include "fsim/app/built_project.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/elaboration/lowered_body_cache.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>

namespace fsim::app {

class WorkspaceLoweredBodyStore final : public elaboration::LoweredBodyStore {
public:
    /// Opens the cache of `cache_directory` for `project`'s objects (an
    /// empty cache when it is missing, unreadable or for other content;
    /// none at all when the fsim libraries cannot be identified). Entries
    /// are kept and found under the elaboration settings `options` spells,
    /// so a workspace keeps those of several settings. A corrupt entry is
    /// reported to `warnings` (FSIM-CACHE-0002) and dropped.
    WorkspaceLoweredBodyStore(std::filesystem::path cache_directory,
        const CheckedProject& project, std::string options,
        diagnostic::Engine* warnings);
    ~WorkspaceLoweredBodyStore() override;
    WorkspaceLoweredBodyStore(const WorkspaceLoweredBodyStore&) = delete;
    WorkspaceLoweredBodyStore& operator=(const WorkspaceLoweredBodyStore&) = delete;

    [[nodiscard]] std::unique_ptr<elaboration::CachedBodyGroup> find(
        std::string_view key) override;
    void fill(elaboration::CachedBodyGroup group) override;
    [[nodiscard]] bool same(const elaboration::CachedBodyGroup& left,
        const elaboration::CachedBodyGroup& right) override;
    void count(std::string_view outcome) override;

    /// Writes the cache when this elaboration added to it or dropped a
    /// corrupt entry, under the cache directory's lock, keeping the entries
    /// another elaboration wrote meanwhile; prints the outcomes under
    /// FSIM_PROFILE_PHASES.
    void save();

private:
    std::filesystem::path file_;
    // No fsim library identity: nothing is found or kept.
    bool enabled_ { };
    diagnostic::Engine* warnings_ { };
    // The build and the content outside objects and mapped libraries
    // (sources); an entry carries its own units' checksums (REPLAN R8h).
    std::string identity_;
    // The elaboration settings, part of every entry's key.
    std::string options_;
    // The file's size and modification time when its index was read: an
    // entry is read from it only while it is that file (another
    // elaboration may replace it; the file is not held open, audit X5).
    std::uintmax_t file_size_ { };
    std::filesystem::file_time_type file_time_ { };
    const CheckedProject* project_;
    // The file, open, and where each of its encoded groups lies, by key. A
    // group is read and decoded when it is found and not kept (an
    // elaboration finds a key once): the store holds no group's bytes.
    struct Extent {
        std::uint64_t offset { };
        std::uint64_t size { };
    };
    // Reads an entry's bytes from the file; false, `replaced` set, when the
    // file is no longer the one its index was read from.
    [[nodiscard]] bool read_entry(Extent extent, std::string& bytes, bool& replaced);
    std::map<std::string, Extent, std::less<>> entries_;
    // A group this elaboration adds is written to the next file at once
    // and not kept (its key replaces the file's entry); save() appends the
    // file's other entries and replaces the file with it.
    std::filesystem::path next_file_;
    std::unique_ptr<std::ofstream> next_;
    // Opens the next file (this elaboration's own name).
    bool open_next();
    std::set<std::string, std::less<>> added_keys_;
    // Corrupt entries found: not written again.
    std::set<std::string, std::less<>> dropped_keys_;
    // Entries this elaboration found (the ones a save past the cache's
    // size budget keeps, with the ones it added; audit X7).
    std::set<std::string, std::less<>> used_keys_;
    // Drops entry `key`, reported once per elaboration.
    void discard(std::string_view key);
    std::size_t loaded_ { };
    std::size_t added_ { };
    std::map<std::string, std::size_t, std::less<>> outcomes_;
    bool saved_ { };
};

} // namespace fsim::app
