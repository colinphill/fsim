// SPDX-License-Identifier: Apache-2.0
#include "plugin_compiler_internal.hpp"
#include "producer_fingerprint.hpp"

#include "fsim/support/native_filesystem.hpp"
#include "fsim/systemc/accellera.hpp"
#include "fsim/systemc/scv.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/project/project.hpp"
#include "fsim/systemc/plugin_compiler.hpp"
#include "fsim/systemc_abi.h"
#include "fsim/version.hpp"

#include <cstring>
#include <iterator>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <ios>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fsim::systemc {
using namespace plugin_detail;

namespace {

#if defined(_WIN32)
    // Concurrent cl.exe dependency scans and cache publication have exhibited
    // intermittent process failures on hosted Windows. Serialize the complete
    // plan/build/verify transaction in-process; the per-key directory lock still
    // provides cross-process publication safety.
    std::mutex windows_compile_mutex;
#endif

    std::filesystem::path accellera_runtime_library()
    {
#if defined(FSIM_SYSTEMC_ACCELERA_LIBRARY_PATH)
        auto result = std::filesystem::path { FSIM_SYSTEMC_ACCELERA_LIBRARY_PATH };
#if defined(FSIM_SYSTEMC_INSTALLED_ACCELERA_LIBRARY_PATH)
        std::error_code error;
        if (!support::native_fs::is_regular_file(result, error)) {
            result = FSIM_SYSTEMC_INSTALLED_ACCELERA_LIBRARY_PATH;
        }
#endif
        return result;
#else
        return { };
#endif
    }

    std::filesystem::path official_runtime_library()
    {
#if defined(FSIM_SYSTEMC_OFFICIAL_LIBRARY_PATH)
        auto result = std::filesystem::path { FSIM_SYSTEMC_OFFICIAL_LIBRARY_PATH };
#if defined(FSIM_SYSTEMC_INSTALLED_OFFICIAL_LIBRARY_PATH)
        std::error_code error;
        if (!support::native_fs::is_regular_file(result, error)) {
            result = FSIM_SYSTEMC_INSTALLED_OFFICIAL_LIBRARY_PATH;
        }
#endif
        return result;
#else
        return { };
#endif
    }

    std::filesystem::path scv_runtime_library()
    {
#if defined(FSIM_SCV_LIBRARY_PATH)
        auto result = std::filesystem::path { FSIM_SCV_LIBRARY_PATH };
#if defined(FSIM_INSTALLED_SCV_LIBRARY_PATH)
        std::error_code error;
        if (!support::native_fs::is_regular_file(result, error)) {
            result = FSIM_INSTALLED_SCV_LIBRARY_PATH;
        }
#endif
        return result;
#else
        return { };
#endif
    }

    void add_governed_runtime_library(project::SystemCSection& settings)
    {
        const auto runtime = accellera_runtime_library();
        if (!runtime.empty()) {
            settings.libraries.push_back(runtime.string());
        }
        const auto official_runtime = official_runtime_library();
        if (!official_runtime.empty()) {
            settings.libraries.push_back(official_runtime.string());
        }
        const auto scv_runtime = scv_runtime_library();
        if (!scv_runtime.empty()) {
            settings.libraries.push_back(scv_runtime.string());
        }
    }

    std::filesystem::path plugin_export_library()
    {
#if defined(FSIM_SYSTEMC_PLUGIN_EXPORT_LIBRARY_PATH)
        auto result
            = std::filesystem::path { FSIM_SYSTEMC_PLUGIN_EXPORT_LIBRARY_PATH };
#if defined(FSIM_SYSTEMC_INSTALLED_PLUGIN_EXPORT_LIBRARY_PATH)
        std::error_code error;
        if (!support::native_fs::is_regular_file(result, error)) {
            result = FSIM_SYSTEMC_INSTALLED_PLUGIN_EXPORT_LIBRARY_PATH;
        }
#endif
        return result;
#else
        return { };
#endif
    }

    void add_plugin_export_library(project::SystemCSection& settings)
    {
        const auto exports = plugin_export_library();
        if (!exports.empty()) {
            settings.libraries.insert(
                settings.libraries.begin(), exports.string());
        }
    }

} // namespace

std::string default_plugin_compiler()
{
    return default_compiler();
}

std::string_view to_string(const HostToolchain toolchain) noexcept
{
    switch (toolchain) {
    case HostToolchain::gcc_like:
        return "gcc-like";
    case HostToolchain::msvc:
        return "msvc";
    }
    return "unknown";
}

std::optional<std::string> plugin_host_fingerprint(
    const project::SystemCSection& settings,
    const std::filesystem::path& requested_working_directory,
    diagnostic::Engine& diagnostics)
{
    auto effective_settings = settings;
    add_default_compiler_settings(effective_settings);
#if defined(FSIM_SYSTEMC_HEADER_PATH)
    auto header_directory = std::filesystem::path { FSIM_SYSTEMC_HEADER_PATH };
#if defined(FSIM_SYSTEMC_INSTALLED_HEADER_PATH)
    std::error_code header_error;
    if (!support::native_fs::is_directory(header_directory, header_error)) {
        header_directory = FSIM_SYSTEMC_INSTALLED_HEADER_PATH;
    }
#endif
    effective_settings.include_directories.insert(
        effective_settings.include_directories.begin(), header_directory);
#endif
#if defined(FSIM_SYSTEMC_UPSTREAM_HEADER_PATH)
    auto upstream_header_directory
        = std::filesystem::path { FSIM_SYSTEMC_UPSTREAM_HEADER_PATH };
#if defined(FSIM_SYSTEMC_INSTALLED_UPSTREAM_HEADER_PATH)
    std::error_code upstream_header_error;
    if (!support::native_fs::is_directory(
            upstream_header_directory, upstream_header_error)) {
        upstream_header_directory = FSIM_SYSTEMC_INSTALLED_UPSTREAM_HEADER_PATH;
    }
#endif
    effective_settings.include_directories.insert(
        std::next(effective_settings.include_directories.begin()),
        upstream_header_directory);
#endif
#if defined(FSIM_SCV_HEADER_PATH)
    auto scv_header_directory = std::filesystem::path { FSIM_SCV_HEADER_PATH };
#if defined(FSIM_INSTALLED_SCV_HEADER_PATH)
    std::error_code scv_header_error;
    if (!support::native_fs::is_directory(
            scv_header_directory, scv_header_error)) {
        scv_header_directory = FSIM_INSTALLED_SCV_HEADER_PATH;
    }
#endif
    effective_settings.include_directories.push_back(scv_header_directory);
#endif
    add_plugin_export_library(effective_settings);
    add_governed_runtime_library(effective_settings);
    PluginCompileRequest request;
    request.working_directory = requested_working_directory;
    std::error_code error;
    const auto working_directory = effective_working_directory(request, error);
    if (error || working_directory.empty()) {
        report_error(
            diagnostics, "FSIM-SC-C001",
            "cannot resolve SystemC compiler working directory: "
                + error.message(),
            requested_working_directory);
        return std::nullopt;
    }
    const auto compiler_name = effective_settings.compiler.empty()
        ? default_compiler()
        : effective_settings.compiler;
    const auto toolchain = infer_toolchain(compiler_name);
    if (!validate_options(effective_settings, toolchain, diagnostics)) {
        return std::nullopt;
    }
    const auto resolved_compiler = resolve_executable(compiler_name, working_directory);
    compiler::CacheKeyBuilder builder;
    builder.add("kind", "fsim-systemc-host-v1");
    builder.add("build-configuration", FSIM_BUILD_CONFIGURATION);
    builder.add("source-language", "c++");
    builder.add("source-standard", "c++20");
    builder.add("runtime-abi", std::to_string(runtime_abi_version));
    builder.add("systemc-abi", std::to_string(FSIM_SYSTEMC_ABI_VERSION));
    builder.add("accellera-runtime", fsim_systemc_accellera_runtime_identity());
    builder.add(
        "accellera-compatibility",
        fsim_systemc_accellera_compatibility_identity());
    builder.add("scv-compatibility", fsim_scv_compatibility_identity());
    builder.add("toolchain", to_string(toolchain));
    if (toolchain == HostToolchain::msvc) {
        builder.add("msvc-runtime", msvc_runtime_option());
        builder.add("msvc-member-pointer-model", "/vmg");
    }
#if defined(_WIN32)
    builder.add("host-format", "windows-pe-x86-64");
#else
    builder.add("host-format", "linux-elf-x86-64");
#endif
    if (!add_compiler_identity(builder, compiler_name, resolved_compiler)) {
        report_dependency_cache_disabled(
            diagnostics,
            "the selected compiler executable identity could not be hashed",
            resolved_compiler.empty()
                ? std::filesystem::path { compiler_name }
                : resolved_compiler);
        return std::nullopt;
    }
    add_compiler_environment_to_key(builder, toolchain);
    add_sequence_to_key(builder, "define", effective_settings.defines);
    add_sequence_to_key(
        builder, "compile-option", effective_settings.compile_options);
    add_sequence_to_key(
        builder, "link-option", effective_settings.link_options);
    add_sequence_to_key(builder, "library", effective_settings.libraries);
    return builder.finish();
}

std::optional<std::string> plugin_producer_fingerprint(
    const project::SystemCSection& settings,
    const std::filesystem::path& working_directory,
    diagnostic::Engine& diagnostics)
{
    auto producer_settings = settings;
    plugin_detail::add_default_compiler_settings(producer_settings);
    producer_settings.include_directories.clear();
    producer_settings.defines.clear();
    producer_settings.compile_options.clear();
    producer_settings.link_options.clear();
    producer_settings.libraries.clear();
    return plugin_host_fingerprint(
        producer_settings, working_directory, diagnostics);
}

std::optional<PluginCompilePlan> plan_plugin_compile(
    const PluginCompileRequest& request,
    diagnostic::Engine& diagnostics)
{
    auto effective_settings = request.settings;
    add_default_compiler_settings(effective_settings);
#if defined(FSIM_SYSTEMC_HEADER_PATH)
    auto header_directory = std::filesystem::path { FSIM_SYSTEMC_HEADER_PATH };
#if defined(FSIM_SYSTEMC_INSTALLED_HEADER_PATH)
    std::error_code header_error;
    if (!support::native_fs::is_directory(header_directory, header_error)) {
        header_directory = FSIM_SYSTEMC_INSTALLED_HEADER_PATH;
    }
#endif
    effective_settings.include_directories.insert(
        effective_settings.include_directories.begin(), header_directory);
#endif
#if defined(FSIM_SYSTEMC_UPSTREAM_HEADER_PATH)
    auto upstream_header_directory
        = std::filesystem::path { FSIM_SYSTEMC_UPSTREAM_HEADER_PATH };
#if defined(FSIM_SYSTEMC_INSTALLED_UPSTREAM_HEADER_PATH)
    std::error_code upstream_header_error;
    if (!support::native_fs::is_directory(
            upstream_header_directory, upstream_header_error)) {
        upstream_header_directory = FSIM_SYSTEMC_INSTALLED_UPSTREAM_HEADER_PATH;
    }
#endif
    effective_settings.include_directories.insert(
        std::next(effective_settings.include_directories.begin()),
        upstream_header_directory);
#endif
#if defined(FSIM_SCV_HEADER_PATH)
    auto scv_header_directory = std::filesystem::path { FSIM_SCV_HEADER_PATH };
#if defined(FSIM_INSTALLED_SCV_HEADER_PATH)
    std::error_code scv_header_error;
    if (!support::native_fs::is_directory(
            scv_header_directory, scv_header_error)) {
        scv_header_directory = FSIM_INSTALLED_SCV_HEADER_PATH;
    }
#endif
    effective_settings.include_directories.push_back(scv_header_directory);
#endif
    add_plugin_export_library(effective_settings);
    add_governed_runtime_library(effective_settings);
    std::error_code error;
    const auto working_directory = effective_working_directory(request, error);
    if (error || working_directory.empty()) {
        report_error(
            diagnostics,
            "FSIM-SC-C001",
            "cannot resolve SystemC compiler working directory: " + error.message(),
            request.working_directory);
        return std::nullopt;
    }
    if (request.sources.empty()) {
        report_error(
            diagnostics, "FSIM-SC-C002", "SystemC source set contains no C++ source files");
        return std::nullopt;
    }

    std::vector<std::filesystem::path> sources;
    sources.reserve(request.sources.size());
    for (const auto& source : request.sources) {
        const auto absolute = make_absolute(source, working_directory);
        if (!source_extension_supported(absolute)) {
            report_error(
                diagnostics,
                "FSIM-SC-C003",
                "SystemC source must use a .cpp, .cc, or .cxx extension",
                absolute);
            return std::nullopt;
        }
        if (!support::native_fs::is_regular_file(absolute, error)) {
            const auto detail = error ? ": " + error.message() : std::string { };
            report_error(
                diagnostics,
                "FSIM-SC-C003",
                "SystemC source file does not exist" + detail,
                absolute);
            return std::nullopt;
        }
        error.clear();
        sources.push_back(absolute);
    }

    std::vector<std::filesystem::path> includes;
    includes.reserve(effective_settings.include_directories.size());
    for (const auto& include : effective_settings.include_directories) {
        includes.push_back(make_absolute(include, working_directory));
    }

    const auto compiler_name = effective_settings.compiler.empty()
        ? default_compiler()
        : effective_settings.compiler;
    const auto toolchain = infer_toolchain(compiler_name);
    if (!validate_options(effective_settings, toolchain, diagnostics)) {
        return std::nullopt;
    }
    const auto resolved_compiler = resolve_executable(compiler_name, working_directory);
    auto cache_directory = request.cache_directory.empty() ? std::filesystem::path { ".fsim-cache" }
                                                           : request.cache_directory;
    cache_directory = make_absolute(cache_directory, working_directory);

    compiler::CacheKeyBuilder key_builder;
    key_builder.add("kind", "fsim-systemc-shared-library-v1");
    key_builder.add("fingerprint-schema", "systemc-compiler-v2");
    key_builder.add("build-configuration", FSIM_BUILD_CONFIGURATION);
    key_builder.add("source-language", "c++");
    key_builder.add("source-standard", "c++20");
    key_builder.add("logical-library", request.logical_library);
    key_builder.add("runtime-abi", std::to_string(runtime_abi_version));
    key_builder.add("systemc-abi", std::to_string(FSIM_SYSTEMC_ABI_VERSION));
    key_builder.add(
        "accellera-runtime", fsim_systemc_accellera_runtime_identity());
    key_builder.add(
        "accellera-compatibility",
        fsim_systemc_accellera_compatibility_identity());
    key_builder.add("scv-compatibility", fsim_scv_compatibility_identity());
    key_builder.add("toolchain", to_string(toolchain));
    if (toolchain == HostToolchain::msvc) {
        key_builder.add("msvc-runtime", msvc_runtime_option());
        key_builder.add("msvc-member-pointer-model", "/vmg");
    }
#if defined(_WIN32)
    key_builder.add("host-format", "windows-pe-x86-64");
#else
    key_builder.add("host-format", "linux-elf-x86-64");
#endif
    const bool compiler_identity_complete = add_compiler_identity(
        key_builder, compiler_name, resolved_compiler);
    add_compiler_environment_to_key(key_builder, toolchain);
    if (!compiler_identity_complete) {
        report_dependency_cache_disabled(
            diagnostics,
            "the selected compiler executable identity could not be hashed",
            resolved_compiler.empty()
                ? std::filesystem::path { compiler_name }
                : resolved_compiler);
    }
    add_paths_to_key(key_builder, "include", includes);
    add_sequence_to_key(key_builder, "define", effective_settings.defines);
    add_sequence_to_key(
        key_builder, "compile-option", effective_settings.compile_options);
    add_sequence_to_key(
        key_builder, "link-option", effective_settings.link_options);
    add_sequence_to_key(key_builder, "library", effective_settings.libraries);

    compiler::CacheKeyBuilder host_builder;
    host_builder.add("kind", "fsim-systemc-host-v1");
    host_builder.add("build-configuration", FSIM_BUILD_CONFIGURATION);
    host_builder.add("source-language", "c++");
    host_builder.add("source-standard", "c++20");
    host_builder.add("runtime-abi", std::to_string(runtime_abi_version));
    host_builder.add(
        "systemc-abi", std::to_string(FSIM_SYSTEMC_ABI_VERSION));
    host_builder.add(
        "accellera-runtime", fsim_systemc_accellera_runtime_identity());
    host_builder.add(
        "accellera-compatibility",
        fsim_systemc_accellera_compatibility_identity());
    host_builder.add("scv-compatibility", fsim_scv_compatibility_identity());
    host_builder.add("toolchain", to_string(toolchain));
    if (toolchain == HostToolchain::msvc) {
        host_builder.add("msvc-runtime", msvc_runtime_option());
        host_builder.add("msvc-member-pointer-model", "/vmg");
    }
#if defined(_WIN32)
    host_builder.add("host-format", "windows-pe-x86-64");
#else
    host_builder.add("host-format", "linux-elf-x86-64");
#endif
    (void)add_compiler_identity(
        host_builder, compiler_name, resolved_compiler);
    add_compiler_environment_to_key(host_builder, toolchain);
    add_sequence_to_key(
        host_builder, "define", effective_settings.defines);
    add_sequence_to_key(
        host_builder, "compile-option", effective_settings.compile_options);
    add_sequence_to_key(
        host_builder, "link-option", effective_settings.link_options);
    add_sequence_to_key(
        host_builder, "library", effective_settings.libraries);
    const auto host_fingerprint = host_builder.finish();
    // Raw compiler/linker options can reference response files, plug-ins,
    // profiles, sysroots, forced includes, or other inputs with
    // toolchain-specific spelling. Keep supporting the literal argv contract,
    // but never claim a persistent hit unless all inputs came through the
    // structured manifest fields.
    bool cacheable = compiler_identity_complete
        && request.settings.compile_options.empty()
        && request.settings.link_options.empty();
    key_builder.add("source.count", std::to_string(sources.size()));
    for (std::size_t index = 0; index < sources.size(); ++index) {
        if (!key_builder.add_file(
                "source." + std::to_string(index), sources[index], error)) {
            report_error(
                diagnostics,
                "FSIM-SC-C003",
                "cannot read SystemC source file: " + error.message(),
                sources[index]);
            return std::nullopt;
        }
    }
    if (!add_compiler_dependencies_to_key(
            key_builder,
            toolchain,
            compiler_name,
            resolved_compiler,
            sources,
            includes,
            effective_settings,
            working_directory,
            cache_directory,
            cacheable,
            diagnostics)
        || !add_linked_library_contents_to_key(
            key_builder,
            effective_settings.libraries,
            working_directory,
            cacheable,
            diagnostics)) {
        return std::nullopt;
    }
    if (!cacheable) {
        const auto serial = uncached_plan_counter.fetch_add(1, std::memory_order_relaxed);
        key_builder.add(
            "uncached.nonce",
            std::to_string(
                std::chrono::system_clock::now().time_since_epoch().count())
                + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
                + "-" + std::to_string(serial));
    }
    const auto key = key_builder.finish();

    std::string directory_error;
    const auto build_directory = plugin_build_directory(directory_error);
    if (!build_directory) {
        report_error(diagnostics, "FSIM-SC-C005", std::move(directory_error));
        return std::nullopt;
    }
    const auto artifact_directory = *build_directory / key;
    PluginCompilePlan plan;
    plan.toolchain = toolchain;
    plan.cacheable = cacheable;
    plan.cache_key = key;
    plan.host_fingerprint = host_fingerprint;
    plan.cache_database = cache_directory / "systemc.objects";
    // The SQLite file an earlier fsim kept the cache in is never read again.
    compiler::remove_legacy_object_cache(cache_directory / "systemc.sqlite3");
    plan.library_path = artifact_directory / shared_library_filename();
    plan.build_path = artifact_directory
        / (std::filesystem::path { shared_library_filename() }.stem().string() + ".build"
            + std::filesystem::path { shared_library_filename() }.extension().string());
    plan.commands = build_commands(
        toolchain,
        compiler_name,
        resolved_compiler,
        sources,
        includes,
        effective_settings,
        plan.build_path,
        working_directory,
        plan.intermediate_paths);
    return plan;
}

PluginCompileResult compile_plugin(
    const PluginCompileRequest& request,
    diagnostic::Engine& diagnostics)
{
#if defined(_WIN32)
    const std::lock_guard compile_guard { windows_compile_mutex };
#endif
    PluginCompileResult result;
    const auto plan = plan_plugin_compile(request, diagnostics);
    if (!plan) {
        return result;
    }
    result.cache_key = plan->cache_key;
    result.host_fingerprint = plan->host_fingerprint;
    result.library_path = plan->library_path;

    const auto entry = lock_cache_entry(plan->cache_key);
    std::error_code error;
    const compiler::ObjectCache cache { plan->cache_database };
    std::optional<std::vector<std::byte>> cached;
    if (plan->cacheable) {
        // Every load verifies the entry's checksum; a bad entry is a miss.
        cached = cache.load(plan->cache_key, error);
        error.clear();
    }
    // A library this process built or restored may already be loaded from
    // its private path, so an intact copy is reused and never rewritten.
    if (cached && support::native_fs::is_regular_file(plan->library_path, error)
        && !error) {
        auto input = support::native_fs::open_ifstream(plan->library_path, std::ios::binary);
        const std::vector<char> existing {
            std::istreambuf_iterator<char> { input }, std::istreambuf_iterator<char> { } };
        if (input.good() || input.eof()) {
            if (existing.size() == cached->size()
                && std::memcmp(existing.data(), cached->data(), existing.size()) == 0) {
                result.success = true;
                result.cache_hit = true;
                result.compiler_exit_code = 0;
                return result;
            }
        }
    }
    error.clear();
    support::native_fs::create_directories(plan->library_path.parent_path(), error);
    if (error) {
        report_error(
            diagnostics,
            "FSIM-SC-C005",
            "cannot create SystemC plug-in build directory: " + error.message(),
            plan->library_path.parent_path());
        return result;
    }
    // Leftovers of an earlier failed build in this process.
    for (const auto& stale : plan->intermediate_paths) {
        support::native_fs::remove(stale, error);
    }
    support::native_fs::remove(plan->build_path, error);
    error.clear();

    // Restore a missing or damaged private copy from the cache.
    if (cached) {
        auto output = support::native_fs::open_ofstream(
            plan->build_path, std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(cached->data()),
            static_cast<std::streamsize>(cached->size()));
        output.close();
        if (output) {
            support::native_fs::rename(plan->build_path, plan->library_path, error);
            if (!error) {
                result.success = true;
                result.cache_hit = true;
                result.compiler_exit_code = 0;
                return result;
            }
        }
        support::native_fs::remove(plan->build_path, error);
        error.clear();
    }

    if (plan->commands.empty() || plan->commands.front().argv.empty()
        || resolve_executable(
            plan->commands.front().argv.front(),
            plan->commands.front().working_directory)
            .empty()) {
        report_error(
            diagnostics,
            "FSIM-SC-C007",
            "cannot find executable SystemC compiler '"
                + (plan->commands.empty() || plan->commands.front().argv.empty()
                        ? std::string { "<empty>" }
                        : plan->commands.front().argv.front())
                + "'");
        return result;
    }

    for (const auto& command : plan->commands) {
        const auto process = run_process(command);
        result.compiler_exit_code = process.exit_code;
        if (!process.output.empty()) {
            if (!result.compiler_output.empty()) {
                result.compiler_output.push_back('\n');
            }
            result.compiler_output += process.output;
        }
        if (!process.started) {
            report_error(
                diagnostics,
                "FSIM-SC-C007",
                "cannot start SystemC compiler '" + command.argv.front()
                    + "': " + process.start_error);
            return result;
        }
        if (!process.execution_error.empty()) {
            report_error(
                diagnostics,
                "FSIM-SC-C007",
                "SystemC compiler process failed after launch: "
                    + process.execution_error);
            support::native_fs::remove(plan->build_path, error);
            return result;
        }
        if (process.exit_code == 0) {
            continue;
        }
        diagnostic::Diagnostic diagnostic {};
        diagnostic.severity = diagnostic::Severity::error;
        diagnostic.code = "FSIM-SC-C007";
        diagnostic.message = "SystemC compiler exited with status " + std::to_string(process.exit_code);
        diagnostic.notes.push_back(
            { "argv: " + format_compiler_command(command), { } });
        if (!process.output.empty()) {
            diagnostic.notes.push_back({ "compiler output:\n" + process.output, { } });
        }
        diagnostics.report(std::move(diagnostic));
        support::native_fs::remove(plan->build_path, error);
        return result;
    }
    if (!support::native_fs::is_regular_file(plan->build_path, error)
        || support::native_fs::file_size(plan->build_path, error) == 0) {
        report_error(
            diagnostics,
            "FSIM-SC-C007",
            "SystemC compiler reported success but did not produce a shared library",
            plan->build_path);
        return result;
    }
    if (plan->cacheable) {
        const auto verified_plan = plan_plugin_compile(request, diagnostics);
        const bool inputs_unchanged = verified_plan && verified_plan->cacheable
            && verified_plan->cache_key == plan->cache_key;
        if (!inputs_unchanged) {
            diagnostic::Diagnostic diagnostic {};
            diagnostic.severity = diagnostic::Severity::error;
            diagnostic.code = "FSIM-SC-C013";
            diagnostic.message = "SystemC plug-in inputs or compiler identity changed during "
                                 "compilation; the unpublished output was discarded, retry "
                                 "the build";
            diagnostic.span = path_span(plan->build_path);
            diagnostic.notes.push_back(
                { "initial cache key: " + plan->cache_key, { } });
            diagnostic.notes.push_back(
                { "post-compile cache key: "
                        + (verified_plan
                                ? verified_plan->cache_key
                                : std::string { "<unavailable>" }),
                    { } });
            diagnostics.report(std::move(diagnostic));

            support::native_fs::remove(plan->build_path, error);
            error.clear();
            for (const auto& intermediate : plan->intermediate_paths) {
                support::native_fs::remove(intermediate, error);
                error.clear();
            }
            return result;
        }
    }
    if (plan->cacheable) {
        auto input = support::native_fs::open_ifstream(plan->build_path, std::ios::binary);
        const std::string bytes { std::istreambuf_iterator<char> { input },
            std::istreambuf_iterator<char> { } };
        // Failing to cache only costs a later rebuild.
        if (input.good() || input.eof()) {
            std::error_code ignored;
            static_cast<void>(cache.store(plan->cache_key,
                std::as_bytes(std::span { bytes.data(), bytes.size() }), ignored));
        }
    }
    support::native_fs::rename(plan->build_path, plan->library_path, error);
    if (error) {
        report_error(
            diagnostics,
            "FSIM-SC-C008",
            "cannot publish compiled SystemC plug-in: " + error.message(),
            plan->library_path);
        return result;
    }
    for (const auto& intermediate : plan->intermediate_paths) {
        support::native_fs::remove(intermediate, error);
        error.clear();
    }

    result.success = true;
    result.compiler_exit_code = 0;
    return result;
}

std::string format_compiler_command(const CompilerCommand& command)
{
    std::ostringstream result;
    for (std::size_t index = 0; index < command.argv.size(); ++index) {
        if (index != 0) {
            result << ' ';
        }
        result << quote_for_display(command.argv[index]);
    }
    return result.str();
}

} // namespace fsim::systemc
