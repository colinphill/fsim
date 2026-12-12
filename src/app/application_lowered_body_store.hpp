// SPDX-License-Identifier: Apache-2.0
#pragma once

// The workspace's persisted lowered-body cache (REPLAN R8d): the groups
// elaborate lowered, kept in one file of the cache directory and valid while
// the design's library objects and the fsim build that lowered them are the
// same (lowered_body_cache.hpp).

#include "fsim/app/built_project.hpp"
#include "fsim/elaboration/lowered_body_cache.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace fsim::app {

class WorkspaceLoweredBodyStore final : public elaboration::LoweredBodyStore {
public:
    /// Opens the cache of `cache_directory` for `project`'s objects (an
    /// empty cache when it is missing, unreadable or for other content).
    WorkspaceLoweredBodyStore(std::filesystem::path cache_directory,
        const CheckedProject& project);
    ~WorkspaceLoweredBodyStore() override;
    WorkspaceLoweredBodyStore(const WorkspaceLoweredBodyStore&) = delete;
    WorkspaceLoweredBodyStore& operator=(const WorkspaceLoweredBodyStore&) = delete;

    [[nodiscard]] std::shared_ptr<const elaboration::CachedBodyGroup> find(
        std::string_view key) override;
    void fill(elaboration::CachedBodyGroup group) override;
    [[nodiscard]] bool same(const elaboration::CachedBodyGroup& left,
        const elaboration::CachedBodyGroup& right) override;
    void count(std::string_view outcome) override;

    /// Writes the cache when this elaboration added to it; prints the
    /// outcomes under FSIM_PROFILE_PHASES.
    void save();

private:
    std::filesystem::path file_;
    std::string identity_;
    // Encoded groups by key, and those decoded.
    std::map<std::string, std::string, std::less<>> entries_;
    std::unordered_map<std::string, std::shared_ptr<const elaboration::CachedBodyGroup>>
        decoded_;
    std::size_t loaded_ { };
    std::size_t added_ { };
    std::map<std::string, std::size_t, std::less<>> outcomes_;
    bool saved_ { };
};

} // namespace fsim::app
