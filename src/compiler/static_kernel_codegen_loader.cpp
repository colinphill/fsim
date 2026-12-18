// SPDX-License-Identifier: Apache-2.0
// The v4 kernel's native code generator is a module of its own
// (FSIM_STATIC_KERNEL_CODEGEN_MODULE, beside this library) that holds LLVM.
// It is loaded when a kernel first compiles a template or restores code
// built ahead of time, so commands and runs that do neither never load LLVM.
#include "fsim/compiler/static_kernel_codegen.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/platform/dynamic_library.hpp"
#include "fsim/support/host_cpu.hpp"
#include "fsim/support/native_filesystem.hpp"

#include "../runtime/simir_static_kernel_native.hpp"
#include "cached_object_linker.hpp"
#include "static_kernel_warm_manifest.hpp"

#include <cstdlib>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if !defined(FSIM_STATIC_KERNEL_CODEGEN_MODULE)
#error "FSIM_STATIC_KERNEL_CODEGEN_MODULE names the generator module"
#endif

#include <atomic>
#include <mutex>
#include <thread>

namespace fsim::compiler {
namespace {

using runtime::simir::StaticKernelCodegen;
using runtime::simir::StaticKernelCodegenCacheStatistics;
using runtime::simir::StaticKernelNativeEntry;
using runtime::simir::StaticKernelNativeHelpers;
using runtime::simir::StaticKernelTemplate;

using CreateCodegen = decltype(&fsim_static_kernel_codegen_create_v1);

/// An address in this library (DynamicLibrary::open_beside).
constexpr char module_anchor { };

/// The generator module's entry, loaded once per process. The module stays
/// loaded: generated code and the generators it made live in it.
[[nodiscard]] CreateCodegen generator_entry()
{
    static const CreateCodegen entry = [] {
        const auto& anchor = module_anchor;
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
        options_.warm_manifest_key = warm_manifest_key(options_);
    }
    /// A kernel that expects to compile (StaticKernel::compile_members):
    /// unless this cache holds native code (a later run restores or links
    /// it), the generator module loads on a thread while the members
    /// compile. generator_entry's static makes the first use wait for it;
    /// a failed load is that use's to report.
    void preload() override
    {
        if (options_.ahead_of_time || preload_.joinable() || loaded()
            || holds_native_code()) {
            return;
        }
        preload_ = std::jthread { [] {
            try {
                static_cast<void>(generator_entry());
            } catch (...) {
            }
        } };
    }
    void join_preload() noexcept override
    {
        if (preload_.joinable()) {
            preload_.join();
        }
    }

    [[nodiscard]] StaticKernelCodegenCacheStatistics
    cache_statistics() const noexcept override
    {
        const std::scoped_lock compiling { compile_mutex_ };
        const std::scoped_lock lock { mutex_ };
        auto statistics = generator_ != nullptr ? generator_->cache_statistics()
                                                : StaticKernelCodegenCacheStatistics { };
        statistics.hits += warm_hits_;
        return statistics;
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> compile(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers) override
    {
        const PriorityHold priority { priority_waiters_ };
        const std::scoped_lock compiling { compile_mutex_ };
        priority.acquired();
        if (!loaded()) {
            if (auto entries = late_available(templates, helpers)) {
                return std::move(*entries);
            }
        }
        return generator().compile(templates, helpers);
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> compile_on(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers, const std::uint32_t jobs) override
    {
        const PriorityHold priority { priority_waiters_ };
        const std::scoped_lock compiling { compile_mutex_ };
        priority.acquired();
        return generator().compile_on(templates, helpers, jobs);
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> compile_reporting(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers, std::string& report) override
    {
        // (The background compiler's: a compilation another thread waits
        // for goes first; the mutex alone is not fair, and the background
        // thread takes it again at once.)
        while (priority_waiters_.load(std::memory_order_acquire) != 0) {
            std::this_thread::yield();
        }
        const std::scoped_lock compiling { compile_mutex_ };
        return generator().compile_reporting(templates, helpers, report);
    }

    [[nodiscard]] std::vector<StaticKernelNativeEntry> available(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers) override
    {
        // Code a run listed in the warm manifest is linked here, without
        // the generator.
        if (!loaded()) {
            const std::scoped_lock compiling { compile_mutex_ };
            if (auto entries = warm_available(templates, helpers)) {
                return std::move(*entries);
            }
        }
        // Code stored by an earlier compilation (ahead of time or a run's)
        // is restored by the generator; a cache without the marker such a
        // compilation stores has none, as the generator would find.
        if (!loaded() && !holds_native_code()) {
            if (!options_.warm_manifest_key.empty() && !options_.ahead_of_time) {
                // The code this run compiles is listed for the next.
                const std::scoped_lock compiling { compile_mutex_ };
                warm_templates_.assign(templates.begin(), templates.end());
                warm_noted_ = true;
                warm_manifest_.clear();
            }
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
    /// The warm manifest's key (StaticKernelCodegenOptions
    /// ::warm_manifest_key): the kernel's canonical templates, this host's
    /// processor and the generator module that compiles for it. Empty when
    /// any is unknown.
    [[nodiscard]] static std::string warm_manifest_key(
        const StaticKernelCodegenOptions& options)
    {
        if (options.warm_manifest_key.empty() || options.cache_root.empty()) {
            return { };
        }
        const auto host = support::host_cpu_fingerprint();
        if (host.empty()) {
            return { };
        }
        const auto self = platform::DynamicLibrary::module_path(&module_anchor);
        const auto module = self.empty()
            ? std::filesystem::path { FSIM_STATIC_KERNEL_CODEGEN_MODULE }
            : self.parent_path() / FSIM_STATIC_KERNEL_CODEGEN_MODULE;
        std::error_code error;
        const auto size = support::native_fs::file_size(module, error);
        if (error) {
            return { };
        }
        const auto written = support::native_fs::last_write_time(module, error);
        if (error) {
            return { };
        }
        CacheKeyBuilder key;
        key.add("kind", std::string_view { warm_manifest::magic });
        key.add("templates", options.warm_manifest_key);
        key.add("host", host);
        // The generator's settings (its code differs under others).
        key.add("knobs", warm_manifest::knob_identity());
        key.add("generator", std::to_string(size) + ";"
                + std::to_string(
                // A stamp: libc++ counts file time in 128 bits.
                static_cast<long long>(written.time_since_epoch().count())));
        return key.finish();
    }

    /// The templates' code from the warm manifest, linked here; none when
    /// there is no manifest for them or any of it does not link (the
    /// generator then restores what it finds).
    [[nodiscard]] std::optional<std::vector<StaticKernelNativeEntry>> warm_available(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers)
    {
        if (options_.warm_manifest_key.empty() || options_.ahead_of_time
            || warm_noted_
            || std::getenv("FSIM_STATIC_KERNEL_PERF_MAP") != nullptr) {
            return std::nullopt;
        }
        const ObjectCache cache { options_.cache_root };
        std::error_code error;
        const auto text = cache.load_payload(options_.warm_manifest_key, error);
        if (!text) {
            return std::nullopt;
        }
        // A manifest that does not link here is reported (the generator
        // then restores the code).
        const auto refuse = [](const char* const reason)
            -> std::optional<std::vector<StaticKernelNativeEntry>> {
            if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
                std::cerr << "fsim-profile: static-kernel-codegen warm-link-refused="
                          << reason << '\n';
            }
            return std::nullopt;
        };
        const auto manifest = warm_manifest::read(text->text());
        if (!manifest || manifest->entries.size() != templates.size()) {
            return refuse("manifest");
        }
        std::vector<bool> used(manifest->objects.size(), false);
        for (std::size_t index = 0U; index < templates.size(); ++index) {
            const auto& entry = manifest->entries[index];
            // Only code that is linked needs the digest.
            if (entry.check
                != (entry.object ? warm_manifest::check(templates[index])
                                 : warm_manifest::shape_check(templates[index]))) {
                return refuse("check");
            }
            if (entry.object) {
                used[*entry.object] = true;
            }
        }
        std::unordered_map<std::string, const void*> imports;
        runtime::simir::enumerate_static_kernel_imports(helpers,
            [](void* const context, const char* const name, const void* const address) {
                static_cast<std::unordered_map<std::string, const void*>*>(context)
                    ->insert_or_assign(name, address);
            },
            &imports);
        auto linker = std::make_unique<CachedObjectLinker>(std::move(imports));
        std::size_t added = 0U;
        const auto add = [&](const std::string& key) {
            ++added;
            std::error_code load_error;
            const auto object = cache.load_payload(key, load_error);
            return object
                && linker->add(std::as_bytes(std::span { object->text().data(),
                    object->text().size() }));
        };
        for (const auto& [key, symbol] : manifest->automata) {
            if (!add(key)) {
                return refuse("object");
            }
        }
        for (std::size_t object = 0U; object < manifest->objects.size(); ++object) {
            if (used[object] && !add(manifest->objects[object])) {
                return refuse("object");
            }
        }
        // (A kernel whose templates all start without code links nothing:
        // the manifest still carries its late entries.)
        if (added == 0U) {
            linker.reset();
        } else if (!linker->link()) {
            return refuse("link");
        }
        std::vector<StaticKernelNativeEntry> entries(templates.size(), nullptr);
        std::size_t restored = 0U;
        for (std::size_t index = 0U; index < templates.size(); ++index) {
            const auto& entry = manifest->entries[index];
            if (!entry.object) {
                continue;
            }
            const auto* const code = linker->find(entry.symbol);
            if (code == nullptr) {
                return refuse("symbol");
            }
            entries[index] = reinterpret_cast<StaticKernelNativeEntry>(
                const_cast<void*>(code));
            ++restored;
        }
        // Committed: the two-state templates' resume points, as the
        // generator restores them.
        for (std::size_t index = 0U; index < templates.size(); ++index) {
            const auto& code = templates[index];
            if (manifest->entries[index].object && code.two_state
                && code.resume_points != nullptr) {
                *code.resume_points = manifest->entries[index].resume_points;
            }
        }
        warm_linker_ = std::move(linker);
        warm_templates_.assign(templates.begin(), templates.end());
        warm_noted_ = true;
        warm_manifest_.assign(text->text());
        late_.clear();
        for (const auto& entry : manifest->late) {
            late_.try_emplace(entry.check, Late { manifest->objects[*entry.object],
                                                entry.symbol, entry.resume_points });
        }
        {
            const std::scoped_lock lock { mutex_ };
            warm_hits_ = restored;
        }
        if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
            std::cerr << "fsim-profile: static-kernel-codegen restored=" << restored
                      << " of=" << templates.size() << '\n'
                      << "fsim-profile: static-kernel-codegen linked-without-generator="
                      << restored << " objects=" << manifest->objects.size() << '\n';
        }
        return entries;
    }

    [[nodiscard]] bool loaded() const
    {
        const std::scoped_lock lock { mutex_ };
        return generator_ != nullptr;
    }

    /// Templates compiled after the kernel's canonical ones in an earlier
    /// run (warm_manifest::Manifest::late), all found by their checks:
    /// their code linked here, without the generator; none when any is
    /// missing or does not link (the generator then restores or compiles).
    [[nodiscard]] std::optional<std::vector<StaticKernelNativeEntry>> late_available(
        std::span<const StaticKernelTemplate> templates,
        const StaticKernelNativeHelpers& helpers)
    {
        if (late_.empty() || templates.empty()) {
            return std::nullopt;
        }
        std::vector<const Late*> found;
        found.reserve(templates.size());
        for (const auto& code : templates) {
            const auto entry = late_.find(warm_manifest::check(code));
            if (entry == late_.end()) {
                return std::nullopt;
            }
            found.push_back(&entry->second);
        }
        const auto refuse = [](const char* const reason)
            -> std::optional<std::vector<StaticKernelNativeEntry>> {
            if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
                std::cerr << "fsim-profile: static-kernel-codegen late-link-refused="
                          << reason << '\n';
            }
            return std::nullopt;
        };
        const ObjectCache cache { options_.cache_root };
        std::unordered_map<std::string, const void*> imports;
        runtime::simir::enumerate_static_kernel_imports(helpers,
            [](void* const context, const char* const name, const void* const address) {
                static_cast<std::unordered_map<std::string, const void*>*>(context)
                    ->insert_or_assign(name, address);
            },
            &imports);
        auto linker = std::make_unique<CachedObjectLinker>(std::move(imports));
        std::unordered_set<std::string_view> added;
        for (const auto* entry : found) {
            if (!added.insert(entry->object).second) {
                continue;
            }
            std::error_code error;
            const auto object = cache.load_payload(entry->object, error);
            if (!object
                || !linker->add(std::as_bytes(std::span { object->text().data(),
                    object->text().size() }))) {
                return refuse("object");
            }
        }
        if (!linker->link()) {
            return refuse("link");
        }
        std::vector<StaticKernelNativeEntry> entries(templates.size(), nullptr);
        for (std::size_t index = 0U; index < templates.size(); ++index) {
            const auto* const code = linker->find(found[index]->symbol);
            if (code == nullptr) {
                return refuse("symbol");
            }
            entries[index] = reinterpret_cast<StaticKernelNativeEntry>(
                const_cast<void*>(code));
        }
        // Committed: two-state templates' resume points, as the generator
        // restores them.
        for (std::size_t index = 0U; index < templates.size(); ++index) {
            const auto& code = templates[index];
            if (code.two_state && code.resume_points != nullptr) {
                *code.resume_points = found[index]->resume_points;
            }
        }
        late_linkers_.push_back(std::move(linker));
        {
            const std::scoped_lock lock { mutex_ };
            warm_hits_ += templates.size();
        }
        if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
            std::cerr << "fsim-profile: static-kernel-codegen late-linked-without-generator="
                      << templates.size() << '\n';
        }
        return entries;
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
            if (warm_noted_) {
                // Its compilations keep the manifest current.
                generator_->adopt_warm_manifest(warm_templates_, warm_manifest_);
            }
        }
        return *generator_;
    }

    StaticKernelCodegenOptions options_;
    /// The generator compiles one batch at a time: a kernel's background
    /// compiler (StaticKernel::LazyCompiler) and any kernel's own compiles
    /// share it.
    mutable std::mutex compile_mutex_;
    /// Compilations waiting for compile_mutex_ that the background
    /// compiler's compile_reporting yields to.
    std::atomic<std::uint32_t> priority_waiters_ { };
    /// Counts a waiting compilation until it holds the mutex.
    struct PriorityHold {
        std::atomic<std::uint32_t>& waiters;
        mutable bool counted { true };
        explicit PriorityHold(std::atomic<std::uint32_t>& count) : waiters { count }
        {
            waiters.fetch_add(1U, std::memory_order_acq_rel);
        }
        void acquired() const noexcept
        {
            if (std::exchange(counted, false)) {
                waiters.fetch_sub(1U, std::memory_order_acq_rel);
            }
        }
        ~PriorityHold() { acquired(); }
        PriorityHold(const PriorityHold&) = delete;
        PriorityHold& operator=(const PriorityHold&) = delete;
    };
    mutable std::mutex mutex_;
    std::unique_ptr<StaticKernelCodegen> generator_;
    /// The code linked from the warm manifest (warm_available), the
    /// templates of the kernel's `available` answered without the
    /// generator, and the manifest (empty when there was none).
    std::unique_ptr<CachedObjectLinker> warm_linker_;
    std::vector<StaticKernelTemplate> warm_templates_;
    std::string warm_manifest_;
    /// The kernel's templates (possibly none) are in warm_templates_: the
    /// warm manifest is linked or this run's code is listed for the next.
    bool warm_noted_ { };
    std::uint64_t warm_hits_ { };
    /// The warm manifest's late entries, by check (late_available), and
    /// the linkers holding the code linked from them.
    struct Late {
        std::string object;
        std::string symbol;
        std::vector<std::uint32_t> resume_points;
    };
    std::unordered_map<std::string, Late> late_;
    std::vector<std::unique_ptr<CachedObjectLinker>> late_linkers_;
    /// Loads the generator module ahead of its first use (constructor);
    /// joined first on destruction.
    std::jthread preload_;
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
