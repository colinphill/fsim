// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/parallel_for.hpp"

#include <algorithm>
#include <thread>

namespace fsim::support {

namespace {

// One variable for every library (see ParallelJobsScope::jobs).
thread_local std::uint32_t current_jobs { 1U };

} // namespace

ParallelJobsScope::ParallelJobsScope(const std::uint32_t jobs) noexcept
    : previous_ { current_jobs }
{
    current_jobs = jobs != 0U
        ? jobs
        : std::max(1U, std::thread::hardware_concurrency());
}

ParallelJobsScope::~ParallelJobsScope() { current_jobs = previous_; }

std::uint32_t ParallelJobsScope::jobs() noexcept { return current_jobs; }

} // namespace fsim::support
