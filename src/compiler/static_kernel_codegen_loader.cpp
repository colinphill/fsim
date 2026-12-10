// SPDX-License-Identifier: Apache-2.0
// The v4 kernel's native code generator is a module of its own
// (FSIM_STATIC_KERNEL_CODEGEN_MODULE, beside this library) that holds LLVM.
// It is loaded when a kernel first compiles a template or restores code
// built ahead of time, so commands and runs that do neither never load LLVM.
#include "fsim/compiler/static_kernel_codegen.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/platform/dynamic_library.hpp"

#include "../runtime/simir_static_kernel_native.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#if !defined(FSIM_STATIC_KERNEL_CODEGEN_MODULE)
#error "FSIM_STATIC_KERNEL_CODEGEN_MODULE names the generator module"
#endif

namespace fsim::compiler {
namespace {

using runtime::simir::StaticKernelCodegen;
using runtime::simir::StaticKernelCodegenCacheStatistics;
using runtime::simir::StaticKernelNativeEntry;
using runtime::simir::StaticKernelNativeHelpers;
using runtime::simir::StaticKernelTemplate;

using CreateCodegen = decltype(&fsim_static_kernel_codegen_create_v1);

/// The generator module's entry, loaded once per process. The module stays
/// loaded: generated code and the generators it made live in it.
[[nodiscard]] CreateCodegen generator_entry()
{
    static const CreateCodegen entry = [] {
        static constexpr char anchor { };
        std::string error;
        auto* const symbol = platform::DynamicLibrary::open_beside(&anchor,
            FSIM_STATIC_KERNEL_CODEGEN_MODULE,
            "fsim_static_kernel_codegen_create_v1", error);
        if (symbol == nullptr) {
            throw std::runtime_error {
                "cannot load the native code generator: " + error };
        }
        // The loader's symbol address is the entry's (dlsym/GetProcAddress).
        return reinterpret_cast<CreateCodegen>(symbol);
    }();
    return entry;
}

/// Stands for the generator until a kernel needs it.
class OnDemandStaticKernelCodegen final : public StaticKernelCodegen {
public:
    explicit OnDemandStaticKernelCodegen(StaticKernelCodegenOptions options)
        : options_ { std::move(options) }
    {
    }

    [[nodiscard]] StaticKernelCodegenCacheStatistics
    cache_statistics() const noexcept override
    {
        const std::scoped_lock compiling { compile_mutex_ };
        const std::scoped_lock lock { mutex_ };
        return generator_ != nullptr ? generator_->cache_statistics()
                                     : StaticKernelCodegenCacheStatistics { };
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> compile(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers) override
    {
        const std::scoped_lock compiling { compile_mutex_ };
        return generator().compile(templates, helpers);
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> compile_on(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers, const std::uint32_t jobs) override
    {
        const std::scoped_lock compiling { compile_mutex_ };
        return generator().compile_on(templates, helpers, jobs);
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> compile_reporting(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers, std::string& report) override
    {
        const std::scoped_lock compiling { compile_mutex_ };
        return generator().compile_reporting(templates, helpers, report);
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> available(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers) override
    {
        // Code stored by an earlier compilation (ahead of time or a run's)
        // is restored by the generator; a cache without the marker such a
        // compilation stores has none, as the generator would find.
        if (!loaded() && !holds_native_code()) {
            if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
                std::cerr << "fsim-profile: static-kernel-codegen restored=0 of="
                          << templates.size() << '\n';
            }
            return std::vector<StaticKernelNativeEntry>(templates.size(), nullptr);
        }
        const std::scoped_lock compiling { compile_mutex_ };
        return generator().available(templates, helpers);
    }

    [[nodiscard]] bool ahead_of_time() const noexcept override
    {
        return options_.ahead_of_time;
    }

private:
    [[nodiscard]] bool loaded() const
    {
        const std::scoped_lock lock { mutex_ };
        return generator_ != nullptr;
    }

    [[nodiscard]] bool holds_native_code() const
    {
        if (options_.cache_root.empty()) {
            return false;
        }
        std::error_code error;
        const ObjectCache cache { options_.cache_root };
        // A failed read (not a miss) is the generator's to count.
        return cache.load(static_kernel_index_marker_key(), error).has_value()
            || (error && error != std::errc::no_such_file_or_directory);
    }

    [[nodiscard]] StaticKernelCodegen& generator()
    {
        const std::scoped_lock lock { mutex_ };
        if (generator_ == nullptr) {
            generator_.reset(generator_entry()(&options_));
            if (generator_ == nullptr) {
                throw std::runtime_error {
                    "the native code generator did not start" };
            }
        }
        return *generator_;
    }

    StaticKernelCodegenOptions options_;
    /// The generator compiles one batch at a time: a kernel's background
    /// compiler (StaticKernel::LazyCompiler) and any kernel's own compiles
    /// share it.
    mutable std::mutex compile_mutex_;
    mutable std::mutex mutex_;
    std::unique_ptr<StaticKernelCodegen> generator_;
};

thread_local std::size_t ahead_of_time_scopes { };
thread_local std::uint32_t ahead_of_time_jobs { 1U };

} // namespace

std::shared_ptr<StaticKernelCodegen> make_static_kernel_codegen(
    StaticKernelCodegenOptions options)
{
    return std::make_shared<OnDemandStaticKernelCodegen>(std::move(options));
}

StaticKernelAheadOfTimeScope::StaticKernelAheadOfTimeScope(
    const std::uint32_t jobs) noexcept
    : previous_jobs_ { ahead_of_time_jobs }
{
    ++ahead_of_time_scopes;
    ahead_of_time_jobs = jobs;
}

StaticKernelAheadOfTimeScope::~StaticKernelAheadOfTimeScope()
{
    --ahead_of_time_scopes;
    ahead_of_time_jobs = previous_jobs_;
}

bool StaticKernelAheadOfTimeScope::active() noexcept
{
    return ahead_of_time_scopes != 0U;
}

std::uint32_t StaticKernelAheadOfTimeScope::jobs() noexcept
{
    return ahead_of_time_jobs;
}

} // namespace fsim::compiler
