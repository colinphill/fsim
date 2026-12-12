// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/compiler/object_cache.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace fsim::runtime::simir {
class StaticKernelCodegen;
}

namespace fsim::compiler {

struct StaticKernelCodegenOptions {
    /// Object cache for code built ahead of time (empty: none).
    std::filesystem::path cache_root;
    /// Compile every template now and store it in the cache (elaborate
    /// --aot); otherwise templates found in the cache are loaded instead of
    /// compiled.
    bool ahead_of_time { };
    /// Threads a batch of templates compiles on (0: one per hardware
    /// thread).
    std::uint32_t jobs { 1U };
    /// The cache key of the kernel's canonical templates (the "native"
    /// plan slot; empty: none). Code restored for them is listed under a
    /// key made from it (the warm manifest), so a later run links that code
    /// without loading the generator.
    std::string warm_manifest_key;
};

/// LLVM native code generator for engine v4 static kernel templates. The
/// generator (and LLVM) is loaded on first use: a run that compiles no
/// template and finds no code built ahead of time never loads it.
[[nodiscard]] std::shared_ptr<runtime::simir::StaticKernelCodegen>
make_static_kernel_codegen(StaticKernelCodegenOptions options = { });

/// The entry an ahead-of-time build stores in its object cache beside its
/// index: a run finds whether the cache holds native code without loading
/// the generator (whose keys name the host it targets).
[[nodiscard]] inline std::string static_kernel_index_marker_key()
{
    CacheKeyBuilder key;
    key.add("kind", "fsim-static-kernel-index-marker-v1");
    return key.finish();
}

/// While one exists, simulations set up on this thread build their static
/// kernel code ahead of time (elaborate --aot), on `jobs` threads (0: one
/// per hardware thread).
class StaticKernelAheadOfTimeScope final {
public:
    explicit StaticKernelAheadOfTimeScope(std::uint32_t jobs = 1U) noexcept;
    ~StaticKernelAheadOfTimeScope();
    StaticKernelAheadOfTimeScope(const StaticKernelAheadOfTimeScope&) = delete;
    StaticKernelAheadOfTimeScope& operator=(
        const StaticKernelAheadOfTimeScope&) = delete;

    [[nodiscard]] static bool active() noexcept;
    /// The innermost scope's job count (1 outside any).
    [[nodiscard]] static std::uint32_t jobs() noexcept;

private:
    std::uint32_t previous_jobs_;
};

} // namespace fsim::compiler

/// The generator module's entry (version 1 of the boundary): a new
/// generator, which the caller owns.
extern "C" fsim::runtime::simir::StaticKernelCodegen*
fsim_static_kernel_codegen_create_v1(
    const fsim::compiler::StaticKernelCodegenOptions* options);
