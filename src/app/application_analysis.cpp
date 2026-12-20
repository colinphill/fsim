// SPDX-License-Identifier: Apache-2.0
#include "application_path_resolution.hpp"
#include "application_standard_library_artifact.hpp"
#include "application_systemc_bridge.hpp"
#include "application_internal.hpp"
#include "fsim/project/configuration.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/payload_checksum.hpp"
#include "fsim/support/trace.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace fsim::app::application_detail {

std::atomic_bool interrupt_requested{};

ApplicationSystemCFactoryProvider::ApplicationSystemCFactoryProvider(
      const std::span<const SystemCLibraryRegistry> registries,
      const std::span<
          const elaboration::SystemCInstanceDescription> eager_instances,
      std::vector<std::uint64_t>& lifecycle_roots)
      : registries_(registries.begin(), registries.end()),
        lifecycle_roots_(lifecycle_roots)  {
    for (const auto& instance : eager_instances) {
      const auto parsed = parse_binding_target(instance.target);
      const auto found = parsed
          ? std::ranges::find(
                registries_, parsed->qualifier,
                &SystemCLibraryRegistry::library)
          : registries_.end();
      if (found != registries_.end()) {
        record_handles(instance.path, instance, found->registry.get());
      }
    }
  }

std::shared_ptr<systemc::HierarchyRegistry>
ApplicationSystemCFactoryProvider::registry_for_handle(
    const std::uint64_t handle) const {
  const auto found = std::ranges::find_if(
      registries_, [&](const auto& entry) {
        return entry.registry->owns_handle(handle);
      });
  return found == registries_.end() ? nullptr : found->registry;
}

std::vector<elaboration::SystemCFactoryCandidate>
ApplicationSystemCFactoryProvider::candidates() const {
  std::vector<elaboration::SystemCFactoryCandidate> result;
  for (const auto& entry : registries_) {
    for (const auto& name : entry.registry->factory_names()) {
      result.push_back({
          entry.library,
          name,
          "systemc:" + entry.library + "." + name});
    }
  }
  return result;
}

std::vector<std::string>
ApplicationSystemCFactoryProvider::libraries() const {
  std::vector<std::string> result;
  result.reserve(registries_.size());
  for (const auto& entry : registries_) {
    result.push_back(entry.library);
  }
  return result;
}

std::optional<std::vector<
    elaboration::SystemCConstructionParameter>>
ApplicationSystemCFactoryProvider::schema(
    const std::string_view target,
    std::string& error)  {
    error.clear();
    const auto parsed = parse_binding_target(target);
    if (!parsed || parsed->language != "systemc"
        || parsed->qualifier.empty()) {
      error = "target must use systemc:plugin.factory spelling";
      return std::nullopt;
    }
    const auto registry = std::ranges::find(
        registries_, parsed->qualifier,
        &SystemCLibraryRegistry::library);
    if (registry == registries_.end()) {
      error = "logical library '" + parsed->qualifier
          + "' has no compiled SystemC plug-in";
      return std::nullopt;
    }
    const auto parameters =
        registry->registry->factory_parameters(parsed->unit);
    if (!parameters) {
      error = "factory '" + parsed->unit
          + "' was not registered";
      return std::nullopt;
    }
    std::vector<elaboration::SystemCConstructionParameter>
        result;
    result.reserve(parameters->size());
    for (const auto& parameter : *parameters) {
      result.push_back({
          parameter.name,
          parameter.type,
          parameter.default_value,
      });
    }
    return result;
  }

std::optional<elaboration::SystemCInstanceDescription>
ApplicationSystemCFactoryProvider::instantiate(
    const std::string_view path,
    const std::string_view target,
    const std::span<
        const std::pair<std::string, std::int64_t>>
        construction_values,
    std::string& error)  {
    error.clear();
    const auto parsed = parse_binding_target(target);
    if (!parsed || parsed->language != "systemc"
        || parsed->qualifier.empty()) {
      error = "target must use systemc:plugin.factory spelling";
      return std::nullopt;
    }
    const auto registry = std::ranges::find(
        registries_, parsed->qualifier,
        &SystemCLibraryRegistry::library);
    if (registry == registries_.end()) {
      error = "logical library '" + parsed->qualifier
          + "' has no compiled SystemC plug-in";
      return std::nullopt;
    }
    fsim_sc_handle_v1 parent = 0;
    if (const auto separator = path.rfind('.');
        separator != std::string_view::npos) {
      const auto found =
          handles_.find(std::string{path.substr(0, separator)});
      if (found != handles_.end()
          && found->second.registry == registry->registry.get()) {
        parent = found->second.handle;
      }
    }
    auto module = registry->registry->instantiate(
        parsed->unit,
        path,
        parent,
        construction_values,
        error);
    if (!module) {
      return std::nullopt;
    }
    record_handles(
        std::string{path}, *module, registry->registry.get());
    lifecycle_roots_.push_back(module->handle);
    return systemc_description(path, target, *module);
  }

void ApplicationSystemCFactoryProvider::record_handles(
      const std::string& path,
      const elaboration::SystemCInstanceDescription& description,
      systemc::HierarchyRegistry* registry)  {
    handles_.emplace(path, HandleOwner{description.handle, registry});
    for (const auto& child : description.native_children) {
      record_handles(child.path, child, registry);
    }
  }

void ApplicationSystemCFactoryProvider::record_handles(
    const std::string& path,
    const systemc::ModuleDescription& description,
    systemc::HierarchyRegistry* registry)  {
    handles_.emplace(path, HandleOwner{description.handle, registry});
    for (const auto& child : description.native_children) {
      record_handles(path + "." + child.instance, child, registry);
    }
  }

InterruptSignalGuard::InterruptSignalGuard() noexcept
     : previous_(std::signal(SIGINT, handle_interrupt))  {}

InterruptSignalGuard::~InterruptSignalGuard()  {
    if (previous_ != SIG_ERR) {
      (void)std::signal(SIGINT, previous_);
    }
  }

extern "C" void handle_interrupt(int)  {
  interrupt_requested.store(true, std::memory_order_relaxed);
}

diagnostic::SourcePosition position(const frontend::SourceLocation& source)  {
  const auto clamp = [](const std::size_t value) {
    return static_cast<std::uint32_t>(
        std::min<std::size_t>(value, std::numeric_limits<std::uint32_t>::max()));
  };
  return {clamp(source.line), clamp(source.column),
          static_cast<std::uint64_t>(source.offset)};
}

diagnostic::SourceSpan span(const frontend::SourceSpan& source)  {
  return {display_source_name(source.source_name), position(source.begin),
          position(source.end)};
}

diagnostic::SourceSpan compiled_source_span(
    const semantic::Model& model, const semantic::SourceSpanId source) {
  diagnostic::SourceSpan result;
  const auto* const span = semantic::find_source_span(model, source);
  if (span == nullptr) {
    return result;
  }
  const auto* const file = semantic::find_source_file(model, *span);
  result.path = display_source_name(
      !span->logical_name.empty() || file == nullptr
          ? span->logical_name
          : file->physical_name);
  result.begin = { span->begin.line, span->begin.column, span->begin.offset };
  result.end = { span->end.line, span->end.column, span->end.offset };
  return result;
}

void import_diagnostic(
    diagnostic::Engine& output,
    const frontend::Diagnostic& input)  {
  diagnostic::Diagnostic converted;
  switch (input.severity) {
    case frontend::DiagnosticSeverity::Note:
      converted.severity = diagnostic::Severity::note;
      break;
    case frontend::DiagnosticSeverity::Warning:
      converted.severity = diagnostic::Severity::warning;
      break;
    case frontend::DiagnosticSeverity::Error:
      converted.severity = diagnostic::Severity::error;
      break;
  }
  converted.code = input.code;
  converted.message = input.message;
  converted.span = span(input.span);
  converted.origin = input.origin;
  converted.notes.reserve(input.expansion_stack.size());
  for (const auto& expansion : input.expansion_stack) {
    converted.notes.push_back({display_expansion_description(expansion), {}});
  }
  output.report(std::move(converted));
}

frontend::Language frontend_language(const project::Language language)  {
  switch (language) {
    case project::Language::vhdl:
      return frontend::Language::Vhdl2008;
    case project::Language::verilog:
      return frontend::Language::Verilog2005;
    case project::Language::system_verilog:
      return frontend::Language::SystemVerilog2017;
    case project::Language::systemc:
      break;
  }
  return frontend::Language::SystemVerilog2017;
}

frontend::VhdlStandard frontend_vhdl_standard(
    const project::VhdlStandard standard)
{
    switch (standard) {
    case project::VhdlStandard::vhdl_1987:
        return frontend::VhdlStandard::Vhdl1987;
    case project::VhdlStandard::vhdl_1993:
        return frontend::VhdlStandard::Vhdl1993;
    case project::VhdlStandard::vhdl_2000:
        return frontend::VhdlStandard::Vhdl2000;
    case project::VhdlStandard::vhdl_2002:
        return frontend::VhdlStandard::Vhdl2002;
    case project::VhdlStandard::vhdl_2008:
        return frontend::VhdlStandard::Vhdl2008;
    case project::VhdlStandard::vhdl_2019:
        return frontend::VhdlStandard::Vhdl2019;
    }
    return frontend::VhdlStandard::Vhdl2008;
}

frontend::StandardRevision frontend_standard_revision(
    const project::Language language,
    const std::string_view standard)
{
    if (language == project::Language::vhdl) {
        const auto selected = project::parse_vhdl_standard(standard);
        switch (selected.value_or(project::VhdlStandard::vhdl_2008)) {
        case project::VhdlStandard::vhdl_1987:
            return frontend::StandardRevision::Vhdl1987;
        case project::VhdlStandard::vhdl_1993:
            return frontend::StandardRevision::Vhdl1993;
        case project::VhdlStandard::vhdl_2000:
            return frontend::StandardRevision::Vhdl2000;
        case project::VhdlStandard::vhdl_2002:
            return frontend::StandardRevision::Vhdl2002;
        case project::VhdlStandard::vhdl_2008:
            return frontend::StandardRevision::Vhdl2008;
        case project::VhdlStandard::vhdl_2019:
            return frontend::StandardRevision::Vhdl2019;
        }
    }
    if (language == project::Language::verilog) {
        const auto selected = project::parse_verilog_standard(standard);
        switch (selected.value_or(project::VerilogStandard::verilog_2005)) {
        case project::VerilogStandard::verilog_1995:
            return frontend::StandardRevision::Verilog1995;
        case project::VerilogStandard::verilog_2001:
            return frontend::StandardRevision::Verilog2001;
        case project::VerilogStandard::verilog_2001_noconfig:
            return frontend::StandardRevision::Verilog2001NoConfig;
        case project::VerilogStandard::verilog_2005:
            return frontend::StandardRevision::Verilog2005;
        }
    }
    if (language == project::Language::system_verilog) {
        const auto selected = project::parse_systemverilog_standard(standard);
        switch (selected.value_or(
            project::SystemVerilogStandard::systemverilog_2017)) {
        case project::SystemVerilogStandard::systemverilog_2005:
            return frontend::StandardRevision::SystemVerilog2005;
        case project::SystemVerilogStandard::systemverilog_2009:
            return frontend::StandardRevision::SystemVerilog2009;
        case project::SystemVerilogStandard::systemverilog_2012:
            return frontend::StandardRevision::SystemVerilog2012;
        case project::SystemVerilogStandard::systemverilog_2017:
            return frontend::StandardRevision::SystemVerilog2017;
        case project::SystemVerilogStandard::systemverilog_2023:
            return frontend::StandardRevision::SystemVerilog2023;
        }
    }
    return frontend::StandardRevision::SystemVerilog2017;
}

namespace {

// Source paths are compared many times while projecting compiled designs,
// and each uncached comparison costs several filesystem calls. Path identity
// cannot change within one command, so canonical spellings are resolved once
// per path and equivalence once per pair.
class SourcePathIdentityCache {
public:
    [[nodiscard]] bool same(const std::filesystem::path& left,
        const std::string& left_key, const std::filesystem::path& right,
        const std::string& right_key)
    {
        const std::scoped_lock lock { mutex_ };
        const auto pair = left_key < right_key
            ? std::pair { left_key, right_key }
            : std::pair { right_key, left_key };
        if (const auto found = equivalent_.find(pair);
            found != equivalent_.end()) {
            return found->second;
        }
        std::error_code equivalent_error;
        bool result = support::native_fs::equivalent(left, right, equivalent_error)
            && !equivalent_error;
        if (!result) {
            const auto& left_canonical = canonical(left, left_key);
            const auto& right_canonical = canonical(right, right_key);
            result = left_canonical && right_canonical
                && *left_canonical == *right_canonical;
        }
        equivalent_.emplace(pair, result);
        return result;
    }

private:
    struct PairHash {
        std::size_t operator()(
            const std::pair<std::string, std::string>& value) const noexcept
        {
            const auto first = std::hash<std::string> { }(value.first);
            return first ^ (std::hash<std::string> { }(value.second) + 0x9e3779b9U
                + (first << 6U) + (first >> 2U));
        }
    };

    [[nodiscard]] const std::optional<std::string>& canonical(
        const std::filesystem::path& path, const std::string& key)
    {
        if (const auto found = canonical_.find(key); found != canonical_.end()) {
            return found->second;
        }
        std::error_code error;
        const auto resolved = support::native_fs::weakly_canonical(path, error);
        std::optional<std::string> value;
        if (!error) {
            value = source_path_key(resolved);
        }
        return canonical_.emplace(key, std::move(value)).first->second;
    }

    std::mutex mutex_;
    std::unordered_map<std::string, std::optional<std::string>> canonical_;
    std::unordered_map<std::pair<std::string, std::string>, bool, PairHash>
        equivalent_;
};

// The identity of the file a path names (what std::filesystem::equivalent
// compares: POSIX device and inode, Windows volume serial and file index),
// or nothing when the file cannot be opened.
std::optional<std::string> source_file_identity(
    const std::filesystem::path& path)
{
#if defined(_WIN32)
    const HANDLE handle = CreateFileW(
        support::path_for_native_io(path).c_str(), 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }
    BY_HANDLE_FILE_INFORMATION information { };
    const bool ok = GetFileInformationByHandle(handle, &information) != 0;
    CloseHandle(handle);
    if (!ok) {
        return std::nullopt;
    }
    return std::to_string(information.dwVolumeSerialNumber) + ':'
        + std::to_string(information.nFileIndexHigh) + ':'
        + std::to_string(information.nFileIndexLow);
#else
    const auto native = support::path_for_native_io(path);
    struct stat information { };
    if (::stat(native.c_str(), &information) != 0) {
        return std::nullopt;
    }
    return std::to_string(static_cast<std::uintmax_t>(information.st_dev)) + ':'
        + std::to_string(static_cast<std::uintmax_t>(information.st_ino));
#endif
}

// The weakly canonical spelling the identity cache compares, if it resolves.
std::optional<std::string> source_canonical_key(
    const std::filesystem::path& path)
{
    std::error_code error;
    // (Once per directory in a command's scope: plan B1.)
    const auto resolved = resolved_weakly_canonical(path, error);
    if (error) {
        return std::nullopt;
    }
    return source_path_key(resolved);
}

} // namespace

void SourcePathIndex::add(const std::filesystem::path& path)
{
    const auto position = paths_.size();
    paths_.push_back(path);
    by_key_[source_path_key(path)].push_back(position);
    if (const auto file = source_file_identity(path)) {
        by_file_[*file].push_back(position);
    }
    if (const auto canonical = source_canonical_key(path)) {
        by_canonical_[*canonical].push_back(position);
    }
}

std::size_t SourcePathIndex::find(const std::filesystem::path& query) const
{
    return semantic::checked_find(
        "application_analysis.cpp:SourcePathIndex::find: first equivalent "
        "source path",
        [&]() -> std::size_t {
            std::vector<std::size_t> candidates;
            const auto gather = [&](const auto& table, const std::string& key) {
                if (const auto found = table.find(key); found != table.end()) {
                    candidates.insert(candidates.end(), found->second.begin(),
                        found->second.end());
                }
            };
            gather(by_key_, source_path_key(query));
            if (const auto file = source_file_identity(query)) {
                gather(by_file_, *file);
            }
            if (const auto canonical = source_canonical_key(query)) {
                gather(by_canonical_, *canonical);
            }
            std::ranges::sort(candidates);
            candidates.erase(std::unique(candidates.begin(), candidates.end()),
                candidates.end());
            for (const auto position : candidates) {
                if (same_source_path(paths_[position], query)) {
                    return position;
                }
            }
            return npos;
        },
        [&]() -> std::size_t {
            // The old loops: the first listed path equivalent to the query.
            for (std::size_t position = 0; position < paths_.size(); ++position) {
                if (same_source_path(paths_[position], query)) {
                    return position;
                }
            }
            return npos;
        });
}

bool same_source_path(
    const std::filesystem::path& left,
    const std::filesystem::path& right)
{
    const auto left_key = source_path_key(left);
    const auto right_key = source_path_key(right);
    if (left_key == right_key) {
        return true;
    }
    static SourcePathIdentityCache cache;
    return cache.same(left, left_key, right, right_key);
}

std::string source_path_key(const std::filesystem::path& path)
{
    auto result = support::path_to_utf8(path.lexically_normal());
#if defined(_WIN32)
    std::ranges::transform(result, result.begin(), [](const char character) {
        return character >= 'A' && character <= 'Z'
            ? static_cast<char>(character - 'A' + 'a')
            : character;
    });
#endif
    return result;
}

std::string compilation_unit_digest(
    const std::vector<frontend::PreprocessedRoot>& roots,
    const std::vector<frontend::PreprocessedDependency>& inputs,
    const std::string_view language,
    const std::string_view standard,
    const std::string_view compatibility_profile,
    const std::filesystem::path& base_directory)
{
    compiler::CacheKeyBuilder key;
    key.add(
        "compilation-unit-snapshot-schema",
        "fsim-hdl-compilation-unit-v4-relocatable");
    key.add("language", language);
    key.add("standard", standard);
    key.add("compatibility-profile", compatibility_profile);
    for (const auto& root : roots) {
        key.add(
            "root-path",
            stable_cache_source_name(root.path, base_directory));
    }
    for (const auto& input : inputs) {
        key.add(
            "input-path",
            stable_cache_source_name(input.path, base_directory));
        key.add(
            "input-content",
            support::Sha256::hex(
                support::Sha256::digest(input.contents)));
    }
    return key.finish();
}

void assign_class_source_metadata(
    frontend::SystemVerilogClassDeclaration& declaration,
    const std::string_view library,
    const std::string_view compilation_unit_identity,
    const frontend::StandardRevision standard_revision)
{
    declaration.library = library;
    declaration.compilation_unit_identity = compilation_unit_identity;
    declaration.standard_revision = standard_revision;
    for (auto& method : declaration.methods) {
        method.library = library;
        method.compilation_unit_identity = compilation_unit_identity;
        method.standard_revision = standard_revision;
    }
    for (auto& nested : declaration.nested_classes) {
        assign_class_source_metadata(
            nested, library, compilation_unit_identity, standard_revision);
    }
}

void assign_dpi_source_metadata(
    frontend::SystemVerilogDpiDeclaration& declaration,
    const std::string_view library,
    const std::string_view compilation_unit_identity,
    const frontend::StandardRevision standard_revision,
    const std::string_view compatibility_profile)
{
    declaration.library = library;
    declaration.compilation_unit_identity = compilation_unit_identity;
    declaration.standard_revision = standard_revision;
    declaration.verilog_compatibility_profile = compatibility_profile;
}

namespace {

// Only copies of one file's text are one unit (a package in a header that
// several files include); the same text in two files is two declarations of
// one name. The parser's digest covers the text; this adds the file, named
// by its resolved path the way cache keys name sources (relative to the
// project directory when it lies there), so every spelling that reaches it
// (relative, absolute, through a link) names it once and the digest is the
// same when the project moves.
void add_unit_file_to_digest(frontend::DesignUnit& unit,
    const std::filesystem::path& base_directory)
{
    if (unit.content_digest == 0U) {
        return;
    }
    const auto written
        = fsim::support::path_from_utf8(physical_source(unit.span));
    std::error_code error;
    const auto resolved = written.empty()
        ? written
        : support::native_fs::weakly_canonical(written, error);
    std::error_code base_error;
    const auto base = base_directory.empty()
        ? base_directory
        : support::native_fs::weakly_canonical(base_directory, base_error);
    const auto name = stable_cache_source_name(
        error ? written : resolved, base_error ? base_directory : base);
    support::Xxh64 state;
    const auto digest = unit.content_digest;
    std::array<std::byte, 8U> bytes { };
    for (std::size_t index = 0U; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>((digest >> (8U * index)) & 0xffU);
    }
    state.update(bytes);
    state.update(name);
    const auto combined = state.finish();
    unit.content_digest = combined == 0U ? 1U : combined;
}

void append_snapshot(ParsedSnapshot& into, ParsedSnapshot&& part)
{
  const auto append = [](auto& target, auto& source) {
    target.insert(target.end(), std::make_move_iterator(source.begin()),
        std::make_move_iterator(source.end()));
  };
  auto& design = into.result.design;
  auto& added = part.result.design;
  append(design.units, added.units);
  append(design.udp_declarations, added.udp_declarations);
  append(design.systemverilog_dpi_declarations,
      added.systemverilog_dpi_declarations);
  append(design.systemverilog_classes, added.systemverilog_classes);
  append(design.systemverilog_class_method_definitions,
      added.systemverilog_class_method_definitions);
  append(design.systemverilog_covergroup_instances,
      added.systemverilog_covergroup_instances);
  append(design.systemverilog_covergroup_instance_syntax,
      added.systemverilog_covergroup_instance_syntax);
  append(design.systemverilog_scope_prefixes,
      added.systemverilog_scope_prefixes);
  design.vhdl_profile_compatible
      = design.vhdl_profile_compatible && added.vhdl_profile_compatible;
  design.vhdl_token_count += added.vhdl_token_count;
  design.systemverilog_token_count += added.systemverilog_token_count;
  append(into.result.diagnostics, part.result.diagnostics);
  append(into.sources, part.sources);
  append(into.unit_source_orders, part.unit_source_orders);
  append(into.udp_source_orders, part.udp_source_orders);
  append(into.class_source_orders, part.class_source_orders);
  append(into.class_method_source_orders, part.class_method_source_orders);
}

} // namespace

std::optional<ParsedSnapshot> parse_independent_roots(
    const ParseGroup& group,
    const std::span<const frontend::PreprocessedRoot> roots)
{
  // A root that reads no state of the roots before it is a compilation unit
  // of its own (the grouping of files is the tool's, IEEE 1800-2023
  // 3.12.1), so its objects are the ones it has when compiled alone. The
  // first root that leaves state, and every root after it, stay one unit.
  if (group.inputs.size() < 2U || roots.size() != group.inputs.size()) {
    return std::nullopt;
  }
  const auto shared = static_cast<std::size_t>(std::distance(roots.begin(),
      std::ranges::find_if(roots, &frontend::PreprocessedRoot::exports_state)));
  if (shared == 0U) {
    return std::nullopt;
  }
  const auto joined = shared + 1U >= roots.size() ? roots.size() : shared;
  ParsedSnapshot snapshot;
  // A later root sees the packages of earlier ones as it would see them
  // compiled (IEEE 1800-2023 26.3), before the compiled packages.
  const auto earlier = std::make_shared<frontend::SystemVerilogPackageMembers>();
  const auto part = [&](const std::size_t first, const std::size_t last) {
    ParseGroup subgroup = group;
    subgroup.inputs.assign(group.inputs.begin() + static_cast<std::ptrdiff_t>(first),
        group.inputs.begin() + static_cast<std::ptrdiff_t>(last));
    subgroup.package_member_lookup = [earlier,
        fallback = group.package_member_lookup](
        const std::string_view package, const std::string_view member) {
      return earlier->find(package, member, fallback);
    };
    subgroup.package_assertion_lookup = [earlier,
        fallback = group.package_assertion_lookup](
        const std::string_view package) {
      return earlier->assertions(package, fallback);
    };
    auto parsed = parse_group_snapshot(subgroup);
    for (const auto& unit : parsed.result.design.units) {
      if (unit.kind == frontend::UnitKind::SystemVerilogPackage) {
        earlier->add(unit);
      }
    }
    append_snapshot(snapshot, std::move(parsed));
  };
  for (std::size_t index = 0; index < joined; ++index) {
    part(index, index + 1U);
  }
  if (joined < roots.size()) {
    part(joined, roots.size());
  }
  return snapshot;
}

ParsedSnapshot parse_group_snapshot(const ParseGroup& group)  {
  if (group.language == frontend::Language::Verilog2005
      || group.language == frontend::Language::SystemVerilog2017) {
    frontend::PreprocessorOptions options;
    options.include_directories = group.include_directories;
    options.defines = group.defines;
    options.default_timescale = group.default_timescale;
    options.standard_revision = group.standard_revision;
    std::vector<std::filesystem::path> paths;
    paths.reserve(group.inputs.size());
    for (const auto& input : group.inputs) {
      paths.push_back(input.path);
    }
    auto preprocessed =
        frontend::preprocess_verilog_compilation_unit(
            paths, group.language, options);
    if (auto split = parse_independent_roots(group, preprocessed.roots)) {
      return std::move(*split);
    }
    ParsedSnapshot snapshot;
    const auto unit_digest = compilation_unit_digest(
        preprocessed.roots, preprocessed.inputs,
        group.language == frontend::Language::Verilog2005
            ? std::string_view { "verilog" }
            : std::string_view { "systemverilog" },
        group.standard, group.compatibility_profile,
        group.base_directory);
    snapshot.sources.reserve(preprocessed.roots.size());
    for (std::size_t root_index = 0;
         root_index < preprocessed.roots.size(); ++root_index) {
      const auto& root = preprocessed.roots[root_index];
      CheckedSource source;
      source.path =
          root_index < group.inputs.size()
              ? group.inputs[root_index].path
              : root.path;
      source.language = group.language == frontend::Language::Verilog2005
          ? "verilog"
          : "systemverilog";
      source.standard = group.standard;
      source.standard_revision = group.standard_revision;
      source.content_digest = support::Sha256::hex(
          support::Sha256::digest(root.contents));
      source.dependencies.reserve(root.dependencies.size());
      for (const auto& dependency : root.dependencies) {
          source.dependencies.push_back({ dependency.path,
              support::Sha256::hex(
                  support::Sha256::digest(dependency.contents)),
              dependency.standard_revision });
      }
      source.compilation_unit_digest = unit_digest;
      snapshot.sources.push_back(std::move(source));
    }
    // The parser names a file's $unit package from the file; it is named the
    // way cache keys name sources (relative to the project when it lies
    // there), so the compiled bytes do not depend on where the project is,
    // and by the library it is compiled into (that of the first root that
    // reads it, as the units are assigned below), so units at one path
    // compiled into two libraries never share a name.
    std::map<std::string, std::string_view, std::less<>> file_libraries;
    for (std::size_t root_index = 0;
         root_index < preprocessed.roots.size()
         && root_index < group.inputs.size();
         ++root_index) {
      const auto& root = preprocessed.roots[root_index];
      const std::string_view library = group.inputs[root_index].library;
      file_libraries.try_emplace(support::path_to_utf8(root.path), library);
      for (const auto& dependency : root.dependencies) {
        file_libraries.try_emplace(
            support::path_to_utf8(dependency.path), library);
      }
    }
    const std::string_view default_library = group.inputs.empty()
        ? std::string_view { }
        : std::string_view { group.inputs.front().library };
    for (const auto& input : preprocessed.inputs) {
      auto name = support::path_to_utf8(input.path);
      const auto library = file_libraries.find(name);
      auto identity = std::string { library == file_libraries.end()
              ? default_library
              : library->second };
      identity += '\0';
      identity += stable_cache_source_name(input.path, group.base_directory);
      preprocessed.lexed.source_identities.insert_or_assign(
          std::move(name), std::move(identity));
    }
    snapshot.result = frontend::parse_verilog(
        std::move(preprocessed.lexed),
        group.standard_revision,
        group.compatibility_profile,
        group.package_member_lookup,
        group.package_assertion_lookup);
    for (auto& unit : snapshot.result.design.units) {
        add_unit_file_to_digest(unit, group.base_directory);
        const auto unit_source = fsim::support::path_from_utf8(physical_source(unit.span));
        auto source_order = group.inputs.empty()
            ? std::size_t { }
            : group.inputs.front().source_order;
        for (std::size_t root_index = 0;
            root_index < snapshot.sources.size()
            && root_index < group.inputs.size();
            ++root_index) {
            const auto& source = snapshot.sources[root_index];
            if (same_source_path(source.path, unit_source)
                || std::any_of(
                    source.dependencies.begin(),
                    source.dependencies.end(),
                    [&](const CheckedSource::Dependency& dependency) {
                        return same_source_path(
                            dependency.path, unit_source);
                    })) {
                unit.library = group.inputs[root_index].library;
                source_order = group.inputs[root_index].source_order;
                break;
            }
        }
        unit.compilation_unit_identity = unit_digest;
        unit.standard_revision = group.standard_revision;
        if (unit.kind == frontend::UnitKind::SystemVerilogBind) {
            unit.name = "$bind$" + unit_digest + unit.name;
        }
        for (auto& declaration : unit.systemverilog_classes) {
            assign_class_source_metadata(
                declaration, unit.library, unit_digest, group.standard_revision);
        }
        for (auto& declaration : unit.systemverilog_dpi_declarations) {
            assign_dpi_source_metadata(
                declaration, unit.library, unit_digest,
                group.standard_revision, group.compatibility_profile);
        }
        snapshot.unit_source_orders.push_back(source_order);
    }
    for (auto& udp : snapshot.result.design.udp_declarations) {
        const auto udp_source = fsim::support::path_from_utf8(physical_source(udp.span));
        auto source_order = group.inputs.empty()
            ? std::size_t { }
            : group.inputs.front().source_order;
        for (std::size_t root_index = 0;
            root_index < snapshot.sources.size()
            && root_index < group.inputs.size();
            ++root_index) {
            const auto& source = snapshot.sources[root_index];
            if (same_source_path(source.path, udp_source)
                || std::ranges::any_of(
                    source.dependencies,
                    [&](const CheckedSource::Dependency& dependency) {
                        return same_source_path(
                            dependency.path, udp_source);
                    })) {
                udp.library = group.inputs[root_index].library;
                source_order = group.inputs[root_index].source_order;
                break;
            }
        }
        snapshot.udp_source_orders.push_back(source_order);
        udp.standard_revision = group.standard_revision;
    }
    const auto source_metadata = [&](const frontend::SourceSpan& span) {
        const auto declaration_source = fsim::support::path_from_utf8(physical_source(span));
        std::string library = group.inputs.empty()
            ? std::string { "work" }
            : group.inputs.front().library;
        auto source_order = group.inputs.empty()
            ? std::size_t { }
            : group.inputs.front().source_order;
        for (std::size_t root_index = 0;
            root_index < snapshot.sources.size()
            && root_index < group.inputs.size();
            ++root_index) {
            const auto& source = snapshot.sources[root_index];
            if (same_source_path(source.path, declaration_source)
                || std::ranges::any_of(
                    source.dependencies,
                    [&](const CheckedSource::Dependency& dependency) {
                        return same_source_path(
                            dependency.path, declaration_source);
                    })) {
                library = group.inputs[root_index].library;
                source_order = group.inputs[root_index].source_order;
                break;
            }
        }
        return std::pair { std::move(library), source_order };
    };
    for (auto& declaration :
        snapshot.result.design.systemverilog_dpi_declarations) {
        auto library = source_metadata(declaration.span).first;
        assign_dpi_source_metadata(
            declaration, library, unit_digest, group.standard_revision,
            group.compatibility_profile);
    }
    for (auto& declaration :
        snapshot.result.design.systemverilog_classes) {
        auto [library, source_order] = source_metadata(declaration.span);
        assign_class_source_metadata(
            declaration, library, unit_digest, group.standard_revision);
        snapshot.class_source_orders.push_back(source_order);
    }
    for (auto& method :
        snapshot.result.design.systemverilog_class_method_definitions) {
        auto [library, source_order] = source_metadata(method.span);
        method.library = std::move(library);
        method.compilation_unit_identity = unit_digest;
        method.standard_revision = group.standard_revision;
        snapshot.class_method_source_orders.push_back(source_order);
    }
    return snapshot;
  }

  ParsedSnapshot snapshot;
  if (group.inputs.empty()) {
      return snapshot;
  }
  const auto& input = group.inputs.front();
  CheckedSource source;
  source.path = input.path;
  source.language = input.language == frontend::Language::Vhdl2008
      ? "vhdl"
      : "systemverilog";
  source.standard = input.standard;
  source.standard_revision = input.standard_revision;
  auto stream = support::native_fs::open_ifstream(input.path, std::ios::binary);
  if (!stream) {
      snapshot.result.diagnostics.push_back({
          frontend::DiagnosticSeverity::Error,
          "FSIM-FE-IO-001",
          "unable to open source file",
          { fsim::support::path_to_utf8(input.path), { }, { },
              fsim::support::path_to_utf8(input.path), { } },
          { },
      });
      return snapshot;
  }
  std::string text {
      std::istreambuf_iterator<char>(stream),
      std::istreambuf_iterator<char>()
  };
  if (!stream.good() && !stream.eof()) {
      snapshot.result.diagnostics.push_back({
          frontend::DiagnosticSeverity::Error,
          "FSIM-FE-IO-002",
          "failed while reading source file",
          { fsim::support::path_to_utf8(input.path), { }, { },
              fsim::support::path_to_utf8(input.path), { } },
          { },
      });
      return snapshot;
  }
  source.content_digest = support::Sha256::hex(
      support::Sha256::digest(text));
  compiler::CacheKeyBuilder key;
  key.add(
      "compilation-unit-snapshot-schema",
      "fsim-hdl-compilation-unit-v3-relocatable");
  key.add("language", source.language);
  key.add("standard", source.standard);
  if (group.language == frontend::Language::Vhdl2008
      && group.compatibility_profile != vhdl_compatibility_profile()) {
      key.add("compatibility-profile", group.compatibility_profile);
  }
  if (!group.vhdl_psl_comments) {
      key.add("vhdl-psl-comments", "off");
  }
  // VHDL definitions are conditional analysis identifiers (IEEE
  // 1076-2019 24.2).
  frontend::VhdlConditionalIdentifiers identifiers;
  if (group.language == frontend::Language::Vhdl2008) {
      for (const auto& define : group.defines) {
          const auto equals = define.find('=');
          identifiers.emplace_back(define.substr(0, equals),
              equals == std::string::npos ? std::string { }
                                          : define.substr(equals + 1U));
          key.add("conditional-identifier", define);
      }
  }
  key.add(
      "input-path",
      stable_cache_source_name(input.path, group.base_directory));
  key.add("input-content", source.content_digest);
  frontend::SourceText parse_source {
      fsim::support::path_to_utf8(input.path), std::move(text) };
  parse_source.vhdl_psl_comments = group.vhdl_psl_comments;
  snapshot.result = identifiers.empty()
      ? frontend::parse(
            std::move(parse_source), input.language, input.vhdl_standard)
      : frontend::parse_vhdl(
            std::move(parse_source), input.vhdl_standard, identifiers);
  source.compilation_unit_digest = key.finish();
  for (auto& unit : snapshot.result.design.units) {
      add_unit_file_to_digest(unit, group.base_directory);
      unit.library = input.library;
      unit.compilation_unit_identity = source.compilation_unit_digest;
      unit.standard_revision = input.standard_revision;
      if (group.language == frontend::Language::Vhdl2008) {
          unit.vhdl_compatibility_profile = group.compatibility_profile;
      }
      for (auto& declaration : unit.systemverilog_classes) {
          assign_class_source_metadata(
              declaration, input.library, source.compilation_unit_digest,
              input.standard_revision);
      }
      for (auto& declaration : unit.systemverilog_dpi_declarations) {
          assign_dpi_source_metadata(
              declaration, input.library, source.compilation_unit_digest,
              input.standard_revision, group.compatibility_profile);
      }
      snapshot.unit_source_orders.push_back(input.source_order);
  }
  for (auto& udp : snapshot.result.design.udp_declarations) {
      udp.library = input.library;
      udp.standard_revision = input.standard_revision;
      snapshot.udp_source_orders.push_back(input.source_order);
  }
  for (auto& declaration :
      snapshot.result.design.systemverilog_classes) {
      assign_class_source_metadata(
          declaration, input.library, source.compilation_unit_digest,
          input.standard_revision);
      snapshot.class_source_orders.push_back(input.source_order);
  }
  for (auto& declaration :
      snapshot.result.design.systemverilog_dpi_declarations) {
      assign_dpi_source_metadata(
          declaration, input.library, source.compilation_unit_digest,
          input.standard_revision, group.compatibility_profile);
  }
  for (auto& method :
      snapshot.result.design.systemverilog_class_method_definitions) {
      method.library = input.library;
      method.compilation_unit_identity = source.compilation_unit_digest;
      method.standard_revision = input.standard_revision;
      snapshot.class_method_source_orders.push_back(input.source_order);
  }
  snapshot.sources.push_back(std::move(source));
  return snapshot;
}

std::optional<systemc::PluginCompileRequest> systemc_request(
    const project::Config& config)  {
  systemc::PluginCompileRequest request;
  request.settings = config.systemc;
  request.working_directory = config.base_directory;
  request.cache_directory = config.build.cache_path;
  for (const auto& source_set : config.source_sets) {
    if (source_set.language != project::Language::systemc) {
      continue;
    }
    request.sources.insert(
        request.sources.end(),
        source_set.files.begin(),
        source_set.files.end());
    request.settings.include_directories.insert(
        request.settings.include_directories.end(),
        source_set.include_directories.begin(),
        source_set.include_directories.end());
    request.settings.defines.insert(
        request.settings.defines.end(),
        source_set.defines.begin(),
        source_set.defines.end());
  }
  return request.sources.empty()
      ? std::nullopt
      : std::optional{std::move(request)};
}

std::vector<SystemCLibraryCompileRequest> systemc_requests(
    const project::Config& config) {
  std::map<std::string, systemc::PluginCompileRequest> grouped;
  for (const auto& source_set : config.source_sets) {
    if (source_set.language != project::Language::systemc) {
      continue;
    }
    auto& request = grouped[source_set.library];
    request.logical_library = source_set.library;
    request.settings = config.systemc;
    request.working_directory = config.base_directory;
    request.cache_directory = config.build.cache_path;
    request.sources.insert(
        request.sources.end(),
        source_set.files.begin(),
        source_set.files.end());
    request.settings.include_directories.insert(
        request.settings.include_directories.end(),
        source_set.include_directories.begin(),
        source_set.include_directories.end());
    request.settings.defines.insert(
        request.settings.defines.end(),
        source_set.defines.begin(),
        source_set.defines.end());
  }
  std::vector<SystemCLibraryCompileRequest> result;
  result.reserve(grouped.size());
  for (auto& [library, request] : grouped) {
    result.push_back({std::move(library), std::move(request)});
  }
  return result;
}

std::shared_ptr<systemc::HierarchyRegistry> load_systemc_plugin(
    const std::filesystem::path& path,
    diagnostic::Engine& diagnostics)  {
  const auto normalized = path.lexically_normal();
  std::string error;
  auto registry = systemc_bridge().load_hierarchy(
      normalized, error, true);
  if (!registry) {
    diagnostics.error(
        "FSIM-SC-C009",
        "compiled SystemC plug-in failed ABI validation: " + error);
    return {};
  }
  if (registry->factory_count() == 0) {
    diagnostics.error(
        "FSIM-SC-A001",
        "compiled SystemC plug-in did not register a module factory");
    return {};
  }
  return std::shared_ptr<systemc::HierarchyRegistry>(
      std::move(registry));
}

namespace {

std::string vhdl_form_key(const std::string_view name, const bool extended)
{
  return std::string { extended ? "extended:" : "basic:" } + std::string { name };
}

} // namespace

std::string unit_key(const frontend::DesignUnit& unit)  {
  switch (unit.kind) {
    case frontend::UnitKind::VhdlEntity:
      return "vhdl:" + unit.library + ":entity:"
          + vhdl_form_key(unit.name, unit.vhdl_extended_name);
    case frontend::UnitKind::VhdlArchitecture:
      return "vhdl:" + unit.library + ":architecture:"
          + vhdl_form_key(unit.primary_name, unit.vhdl_extended_primary_name)
          + ':' + vhdl_form_key(unit.name, unit.vhdl_extended_name);
    case frontend::UnitKind::VhdlConfiguration:
      return "vhdl:" + unit.library + ":configuration:"
          + vhdl_form_key(unit.name, unit.vhdl_extended_name);
    case frontend::UnitKind::VhdlPackage:
      return "vhdl:" + unit.library
          + (unit.primary_name.empty()
                 ? ":package:"
                 : ":package-body:")
          + vhdl_form_key(unit.name, unit.vhdl_extended_name)
          + (unit.primary_name.empty() ? std::string { }
             : ':' + vhdl_form_key(
                   unit.primary_name, unit.vhdl_extended_primary_name));
    case frontend::UnitKind::VhdlContext:
      return "vhdl:" + unit.library + ":context:"
          + vhdl_form_key(unit.name, unit.vhdl_extended_name);
    case frontend::UnitKind::VhdlPslVerificationUnit:
      return "vhdl:" + unit.library + ":psl-verification-unit:"
          + vhdl_form_key(unit.name, unit.vhdl_extended_name);
    case frontend::UnitKind::SystemVerilogPackage:
      return "systemverilog:" + unit.library + ":package:"
          + unit.name;
    case frontend::UnitKind::SystemVerilogInterface:
        return "systemverilog:" + unit.library
            + (unit.systemverilog_extern ? ":extern-interface:"
                                         : ":interface:")
            + unit.name;
    case frontend::UnitKind::VerilogModule:
        return "verilog:" + unit.library
            + (unit.systemverilog_extern ? ":extern-module:"
                                         : ":module:")
            + unit.name;
    case frontend::UnitKind::SystemVerilogProgram:
        return "systemverilog:" + unit.library
            + (unit.systemverilog_extern ? ":extern-program:"
                                         : ":program:")
            + unit.name;
    case frontend::UnitKind::SystemVerilogConfiguration:
        return "systemverilog:" + unit.library + ":configuration:"
            + unit.name;
    case frontend::UnitKind::SystemVerilogBind:
        return "systemverilog:" + unit.library + ":bind:" + unit.name;
    }
  return {};
}

std::vector<library::UnitIndexEntry> compiled_unit_metadata_entries(
    const semantic::CompiledDesign& design,
    const std::string_view expected_library,
    std::vector<std::uint64_t>* const digests)
{
    std::vector<library::UnitIndexEntry> result;
    for (const auto& unit : design.systemverilog_hir.units()) {
        const auto library = unit.library.empty()
            ? std::string_view { "work" }
            : std::string_view { unit.library };
        if (library != expected_library
            || unit.kind == semantic::sv::UnitKind::compilation_unit) {
            continue;
        }
        const auto identity = design.find_unit(unit.id);
        if (!identity || identity->identity == nullptr) {
            continue;
        }
        const auto language
            = identity->identity->language == semantic::Language::verilog
            ? std::string { "verilog" }
            : std::string { "systemverilog" };
        const auto kind = [&]() -> std::string {
            switch (unit.kind) {
            case semantic::sv::UnitKind::module:
                return "module";
            case semantic::sv::UnitKind::package:
                return "package";
            case semantic::sv::UnitKind::interface:
                return "interface";
            case semantic::sv::UnitKind::program:
                return "program";
            case semantic::sv::UnitKind::configuration:
                return "configuration";
            case semantic::sv::UnitKind::bind:
                return "bind";
            case semantic::sv::UnitKind::compilation_unit:
                break;
            }
            return { };
        }();
        // An extern module, interface or program declaration is not the
        // definition, which owns the name (IEEE 1800-2023 23.2.1).
        result.push_back({ language,
            unit.external ? "extern-" + kind : kind, unit.name, { }, { },
            { }, { },
            unit.standard, unit.compatibility_profile });
        if (digests != nullptr) {
            digests->push_back(unit.content_digest);
        }
    }
    for (const auto& unit : design.vhdl_hir.units()) {
        const auto library = unit.library.empty()
            ? std::string_view { "work" }
            : std::string_view { unit.library };
        if (library != expected_library) {
            continue;
        }
        const auto kind = [&]() -> std::string {
            switch (unit.kind) {
            case semantic::vhdl::UnitKind::entity:
                return "entity";
            case semantic::vhdl::UnitKind::architecture:
                return "architecture";
            case semantic::vhdl::UnitKind::configuration:
                return "configuration";
            case semantic::vhdl::UnitKind::package:
                return "package";
            case semantic::vhdl::UnitKind::context:
                return "context";
            case semantic::vhdl::UnitKind::psl_verification_unit:
                return "psl-verification-unit";
            }
            return { };
        }();
        library::UnitIndexEntry entry { "vhdl", kind, unit.name, unit.primary_name,
            unit.kind == semantic::vhdl::UnitKind::architecture
                ? unit.name
                : std::string { },
            { }, { }, unit.standard, unit.compatibility_profile };
        entry.name_form = unit.extended_name
            ? library::VhdlIdentifierForm::extended
            : library::VhdlIdentifierForm::basic;
        entry.primary_name_form = unit.primary_name.empty()
            ? library::VhdlIdentifierForm::unknown
            : unit.extended_primary_name
                ? library::VhdlIdentifierForm::extended
                : library::VhdlIdentifierForm::basic;
        result.push_back(std::move(entry));
        if (digests != nullptr) {
            digests->push_back(0U);
        }
    }
    return result;
}

std::map<std::string, std::uint64_t> compiled_unit_content_digests(
    const semantic::CompiledDesign& design,
    const std::string_view library)
{
    std::map<std::string, std::uint64_t> result;
    std::vector<std::uint64_t> digests;
    const auto entries
        = compiled_unit_metadata_entries(design, library, &digests);
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (digests[index] != 0U) {
            result.emplace(compiled_unit_metadata_key(entries[index], library),
                digests[index]);
        }
    }
    // A class is one copy with the unit that declares it.
    for (const auto& declaration : design.systemverilog_hir.classes()) {
        const auto* const owner = compiled_class_owner(design, declaration);
        const auto entry
            = compiled_class_metadata_entry(design, declaration, library);
        if (owner != nullptr && entry && owner->content_digest != 0U) {
            result.emplace(compiled_unit_metadata_key(*entry, library),
                owner->content_digest);
        }
    }
    return result;
}

void record_unit_content_checksums(CheckedProject& checked,
    const semantic::CompiledDesign& design, const std::string_view checksum)
{
    for (const auto& unit : design.units()) {
        const auto [found, inserted] = checked.unit_content_checksums.try_emplace(
            semantic::logical_unit_key(unit), checksum);
        if (!inserted && found->second != checksum) {
            // One unit two inputs hold: an entry naming it checks both.
            found->second += ';';
            found->second += checksum;
        }
    }
}

std::string compiled_unit_metadata_key(
    const library::UnitIndexEntry& entry,
    const std::string_view library)
{
    return entry.language + ':' + std::string { library } + ':' + entry.kind
        + ':' + entry.primary_name + ':' + entry.name + ':'
        + entry.architecture + ':'
        + std::to_string(static_cast<std::uint8_t>(entry.name_form)) + ':'
        + std::to_string(static_cast<std::uint8_t>(entry.primary_name_form));
}

std::string compiled_udp_key(
    const semantic::sv::UdpDeclaration& declaration)
{
    const auto& library = declaration.library.empty()
        ? std::string { "work" }
        : declaration.library;
    return "udp:" + library + "." + declaration.name;
}

std::string_view compiled_udp_standard(
    const semantic::sv::UdpDeclaration& declaration)
{
    const auto prefix = declaration.language == semantic::Language::verilog
        ? std::string_view { "verilog-" }
        : std::string_view { "systemverilog-" };
    return declaration.standard.starts_with(prefix)
        ? std::string_view { declaration.standard }.substr(prefix.size())
        : std::string_view { declaration.standard };
}

bool compiled_udp_metadata_matches(
    const library::UnitIndexEntry& entry,
    const semantic::sv::UdpDeclaration& declaration,
    const std::string_view expected_library)
{
    const auto library = declaration.library.empty()
        ? std::string_view { "work" }
        : std::string_view { declaration.library };
    const auto language = declaration.language == semantic::Language::verilog
        ? std::string_view { "verilog" }
        : std::string_view { "systemverilog" };
    return library == expected_library
        && entry.language == language && entry.kind == "primitive"
        && entry.name == declaration.name && entry.primary_name.empty()
        && entry.architecture.empty()
        && entry.artifact.empty() && entry.checksum.empty()
        && entry.standard == compiled_udp_standard(declaration)
        && entry.compatibility_profile == declaration.compatibility_profile;
}

namespace {

// BD2 E1 R2: the classes (positions, table order) whose
// class_declaration_identity equals `identity` (hub index, exact).
std::vector<std::uint32_t> compiled_classes_with_declaration_identity(
    const semantic::CompiledDesign& design, const std::string_view identity)
{
    const auto positions
        = design.systemverilog_classes_with_declaration_identity(identity);
    return { positions.begin(), positions.end() };
}

} // namespace

const semantic::sv::UdpDeclaration* find_compiled_udp(
    const semantic::CompiledDesign& design,
    const std::string_view library,
    const std::string_view name)
{
    // BD2 E1 R2: the UDPs of this library and name (a declaration's library
    // is never empty once normalized, so an empty query matches none); one
    // match answers, two are ambiguous.
    if (library.empty()) {
        return nullptr;
    }
    const auto positions = design.systemverilog_udps_named(library, name);
    const auto* const result = positions.size() == 1U
        ? &design.systemverilog_hir.udps()[positions.front()]
        : nullptr;
    return result;
}

const semantic::sv::Unit* compiled_class_owner(
    const semantic::CompiledDesign& design,
    const semantic::sv::ClassDeclaration& declaration)
{
    if (!declaration.scope.valid()
        || declaration.scope.value() >= design.semantics.scopes().size()) {
        return nullptr;
    }
    const auto unit = design.find_unit(
        design.semantics.scopes()[declaration.scope.value()].unit);
    return unit && unit->systemverilog != nullptr
        ? unit->systemverilog
        : nullptr;
}

namespace {

const semantic::sv::ClassDeclaration* find_compiled_class_indexed(
    const semantic::CompiledDesign& design,
    const std::string_view library,
    const std::string_view canonical_identity)
{
    const semantic::sv::ClassDeclaration* result { };
    for (const auto position : compiled_classes_with_declaration_identity(
             design, canonical_identity)) {
        const auto& declaration = design.systemverilog_hir.classes()[position];
        const auto* owner = compiled_class_owner(design, declaration);
        const auto owner_library = owner == nullptr || owner->library.empty()
            ? std::string_view { "work" }
            : std::string_view { owner->library };
        if (owner == nullptr || owner_library != library) {
            continue;
        }
        if (result != nullptr) {
            return nullptr;
        }
        result = &declaration;
    }
    return result;
}

} // namespace

const semantic::sv::ClassDeclaration* find_compiled_class(
    const semantic::CompiledDesign& design,
    const std::string_view library,
    const std::string_view canonical_identity)
{
    return semantic::checked_find(
        "application_analysis.cpp:find_compiled_class: class by library and "
        "identity",
        [&] {
            return find_compiled_class_indexed(
                design, library, canonical_identity);
        },
        [&]() -> const semantic::sv::ClassDeclaration* {
            // The old loop over every class.
            const semantic::sv::ClassDeclaration* result { };
            for (const auto& declaration :
                design.systemverilog_hir.classes()) {
                if (semantic::sv::class_declaration_identity(declaration)
                    != canonical_identity) {
                    continue;
                }
                const auto* owner = compiled_class_owner(design, declaration);
                const auto owner_library = owner == nullptr
                        || owner->library.empty()
                    ? std::string_view { "work" }
                    : std::string_view { owner->library };
                if (owner == nullptr || owner_library != library) {
                    continue;
                }
                if (result != nullptr) {
                    return nullptr;
                }
                result = &declaration;
            }
            return result;
        });
}

std::optional<library::UnitIndexEntry> compiled_class_metadata_entry(
    const semantic::CompiledDesign& design,
    const semantic::sv::ClassDeclaration& declaration,
    const std::string_view expected_library)
{
    const auto* owner = compiled_class_owner(design, declaration);
    if (owner == nullptr) {
        return std::nullopt;
    }
    const auto owner_library = owner->library.empty()
        ? std::string_view { "work" }
        : std::string_view { owner->library };
    if (owner_library != expected_library || owner->standard.empty()
        || owner->compatibility_profile.empty()) {
        return std::nullopt;
    }
    return library::UnitIndexEntry {
        "systemverilog", "class",
        semantic::sv::class_declaration_identity(declaration),
        owner->compilation_unit_identity, { }, { }, { }, owner->standard,
        owner->compatibility_profile
    };
}

namespace {

std::string constraint_binding_text(
    const semantic::sv::ConstraintBinding& binding)
{
    using Kind = semantic::sv::ConstraintReferenceKind;
    std::ostringstream out;
    switch (binding.kind) {
    case Kind::property: out << "property"; break;
    case Kind::parameter: out << "parameter"; break;
    case Kind::local_variable: out << "iterator"; break;
    case Kind::method: out << "method"; break;
    case Kind::state: out << "state"; break;
    }
    out << ' ' << binding.specialization_identity << ' '
        << binding.canonical_identity;
    if (!binding.constant_value.empty()) {
        out << " =" << binding.constant_value;
    }
    const auto& type = binding.type;
    out << " form="
        << (type.value_form ? static_cast<int>(*type.value_form) : -1)
        << " container="
        << (type.container_form ? static_cast<int>(*type.container_form) : -1)
        << " builtin=" << support::systemverilog_builtin_type_name(type.builtin)
        << " width="
        << (type.executable_width ? std::to_string(*type.executable_width)
                                  : std::string { "-" })
        << (type.signed_value ? " signed" : "")
        << (type.four_state ? " 4state" : "") << " nominal="
        << type.target.spelling;
    if (type.packed_range && type.packed_range->left
        && type.packed_range->right) {
        out << " [" << *type.packed_range->left << ':'
            << *type.packed_range->right << ']';
    }
    if (binding.declaration) {
        out << " declaration";
    }
    return out.str();
}

std::vector<std::string> constraint_binding_texts(
    const semantic::sv::ConstraintExpression& expression)
{
    std::vector<std::string> texts;
    texts.reserve(expression.bindings.size());
    for (const auto& binding : expression.bindings) {
        texts.push_back(constraint_binding_text(binding));
    }
    std::ranges::sort(texts);
    return texts;
}

std::string joined_texts(const std::vector<std::string>& texts)
{
    std::string joined { "{" };
    for (const auto& text : texts) {
        if (joined.size() > 1U) {
            joined += "; ";
        }
        joined += text;
    }
    return joined + "}";
}

// The sv-constraint-binding records of one constraint expression: each name
// or call bound (or `unbound`), and each binding that differs from the one
// the compiled HIR held.
void trace_constraint_bindings(const std::string_view class_identity,
    const semantic::sv::ConstraintExpression* held,
    const semantic::sv::ConstraintExpression& bound)
{
    using Kind = semantic::sv::ConstraintExpressionKind;
    if (held != nullptr
        && (held->kind != bound.kind || held->text != bound.text
            || held->operands.size() != bound.operands.size())) {
        support::trace(support::TraceChannel::sv_constraint_binding,
            "class " + std::string { class_identity } + " shape differs: held '"
                + held->text + "' bound '" + bound.text + "'");
        held = nullptr;
    }
    const auto texts = constraint_binding_texts(bound);
    if (bound.kind == Kind::name || bound.kind == Kind::call) {
        support::trace(support::TraceChannel::sv_constraint_binding,
            "class " + std::string { class_identity } + " name '" + bound.text
                + "': " + (texts.empty() ? std::string { "unbound" }
                                         : joined_texts(texts)));
    }
    if (held != nullptr) {
        const auto held_texts = constraint_binding_texts(*held);
        if (held_texts != texts) {
            support::trace(support::TraceChannel::sv_constraint_binding,
                "class " + std::string { class_identity } + " differs '"
                    + bound.text + "': held " + joined_texts(held_texts)
                    + " bound " + joined_texts(texts));
        }
    }
    for (std::size_t operand = 0; operand < bound.operands.size();
        ++operand) {
        trace_constraint_bindings(class_identity,
            held == nullptr ? nullptr : &held->operands[operand],
            bound.operands[operand]);
    }
}

// The constraints the semantic class specializations bound (IEEE 1800-2023
// 18.5) replace the compiled HIR's.
void install_constraint_bindings(CheckedProject& checked,
    std::vector<semantic::sv::ClassConstraintBindings>& bindings)
{
    auto& classes = checked.systemverilog_hir.mutable_classes();
    const bool traced = support::trace_enabled(
        support::TraceChannel::sv_constraint_binding);
    for (auto& bound : bindings) {
        if (bound.class_position >= classes.size()) {
            continue;
        }
        auto& declaration = classes[bound.class_position];
        if (traced) {
            for (std::size_t constraint = 0;
                constraint < bound.constraints.size(); ++constraint) {
                const auto* held = constraint < declaration.constraints.size()
                    ? &declaration.constraints[constraint]
                    : nullptr;
                const auto& expressions
                    = bound.constraints[constraint].expressions;
                for (std::size_t expression = 0;
                    expression < expressions.size(); ++expression) {
                    trace_constraint_bindings(declaration.canonical_identity,
                        held != nullptr
                                && expression < held->expressions.size()
                            ? &held->expressions[expression]
                            : nullptr,
                        expressions[expression]);
                }
            }
        }
        declaration.constraints = std::move(bound.constraints);
    }
}

// "Only random variables are allowed, i.e., they shall be rand. randc
// variables are not allowed" in a solve-before ordering (IEEE 1800-2023
// 18.5.10): FSIM-SV-SEM-484 at each operand of a class constraint's
// ordering that binds no random property (a randc one is
// FSIM-SV-CLASS-030's). An element or slice of an
// array is the array; another operand form is not a variable named here.
void check_solve_before_variables(
    const CheckedProject& checked, diagnostic::Engine& diagnostics)
{
    using semantic::sv::ConstraintExpression;
    using semantic::sv::ConstraintExpressionKind;
    const auto& hir = checked.systemverilog_hir;
    std::unordered_map<std::string_view, semantic::sv::ClassRandomKind> random;
    for (const auto& declaration : hir.classes()) {
        for (const auto& property : declaration.properties) {
            random.emplace(property.canonical_identity, property.random_kind);
        }
    }
    std::set<std::pair<std::uint32_t, std::string_view>> reported;
    const auto check = [&](const ConstraintExpression& operand) {
        const ConstraintExpression* variable = &operand;
        while ((variable->kind == ConstraintExpressionKind::index
                   || variable->kind == ConstraintExpressionKind::slice)
            && !variable->operands.empty()) {
            variable = &variable->operands.front();
        }
        if (variable->kind != ConstraintExpressionKind::name) {
            return;
        }
        const auto* binding = variable->bindings.empty()
            ? nullptr
            : &variable->bindings.front();
        const auto found = binding != nullptr
                && binding->kind == semantic::sv::ConstraintReferenceKind::property
            ? random.find(binding->canonical_identity)
            : random.end();
        if (found != random.end()
            && found->second != semantic::sv::ClassRandomKind::none) {
            return;
        }
        if (!reported.emplace(variable->source.value(), variable->text).second) {
            return;
        }
        diagnostics.error("FSIM-SV-SEM-484",
            "'" + variable->text + "' in a solve-before ordering is not a "
                "random variable (IEEE 1800-2023 18.5.10)",
            compiled_source_span(checked.semantics, variable->source));
    };
    const auto visit = [&](const auto& self,
                           const ConstraintExpression& node) -> void {
        if (node.kind == ConstraintExpressionKind::solve_before) {
            for (const auto& side : node.operands) {
                if (side.kind == ConstraintExpressionKind::solve_list) {
                    for (const auto& operand : side.operands) {
                        check(operand);
                    }
                } else {
                    check(side);
                }
            }
            return;
        }
        for (const auto& operand : node.operands) {
            self(self, operand);
        }
    };
    for (const auto& declaration : hir.classes()) {
        for (const auto& constraint : declaration.constraints) {
            for (const auto& expression : constraint.expressions) {
                visit(visit, expression);
            }
        }
    }
}

// The code of a class specialization error the source causes; empty for
// an error of the compiled HIR itself (CLASS-033 names the class).
std::string_view class_specialization_error_code(
    const semantic::sv::ClassSpecializationErrorKind kind)
{
    using Kind = semantic::sv::ClassSpecializationErrorKind;
    switch (kind) {
    case Kind::unknown_parameter: return "FSIM-SV-CLASS-SPEC-001";
    case Kind::duplicate_parameter: return "FSIM-SV-CLASS-SPEC-002";
    case Kind::incompatible_actual: return "FSIM-SV-CLASS-SPEC-003";
    case Kind::nonconstant_actual: return "FSIM-SV-CLASS-SPEC-004";
    case Kind::mixed_parameter_style: return "FSIM-SV-CLASS-SPEC-005";
    case Kind::missing_parameter: return "FSIM-SV-CLASS-SPEC-006";
    case Kind::nonconstant_default: return "FSIM-SV-CLASS-SPEC-007";
    case Kind::inheritance_cycle: return "FSIM-SV-CLASS-SPEC-008";
    case Kind::infinite_layout: return "FSIM-SV-CLASS-SPEC-009";
    case Kind::layout_overflow: return "FSIM-SV-CLASS-SPEC-010";
    case Kind::slot_overflow: return "FSIM-SV-CLASS-SPEC-011";
    case Kind::ambiguous_interface: return "FSIM-SV-CLASS-SPEC-012";
    case Kind::duplicate_declaration:
    case Kind::unknown_declaration:
    case Kind::forward_declaration:
    case Kind::unresolved_constant:
    case Kind::unresolved_member:
    case Kind::incompatible_relation:
    case Kind::unsupported_parameterized_class_handle:
        break;
    }
    return { };
}

} // namespace

bool compiled_class_metadata_matches(
    const library::UnitIndexEntry& entry,
    const semantic::CompiledDesign& design,
    const semantic::sv::ClassDeclaration& declaration,
    const std::string_view expected_library)
{
    const auto expected = compiled_class_metadata_entry(
        design, declaration, expected_library);
    return expected && entry == *expected;
}

void install_compiled_class_specializations(
    CheckedProject& checked, diagnostic::Engine& diagnostics,
    const bool report_dropped)
{
    auto specialized
        = semantic::sv::specialize_classes_binding_constraints(checked);
    checked.compiled_systemverilog_class_specializations
        = std::move(specialized.specializations);
    install_constraint_bindings(checked, specialized.constraint_bindings);
    if (report_dropped) {
        check_solve_before_variables(checked, diagnostics);
    }
    // A class of the design (not of the UVM library) whose specialization the
    // specializer dropped cannot be allocated or extended by the runtime
    // adapter's rules; saying so beats a later "missing class" failure.
    // Always on for a complete design (task #188, owner Q17); the specializer
    // stays strict.
    // Each specialization error the source causes, with its code (IEEE
    // 1800-2023 8.25, 8.26.5, 6.20.2): the semantic specializer is the one
    // that checks class parameter actuals and layouts (owner Q-m45-25).
    std::unordered_set<std::string_view> reported_classes;
    if (report_dropped) {
        std::set<std::tuple<std::string_view, std::uint32_t, std::string_view>>
            reported;
        for (const auto& error : specialized.errors) {
            const auto code = class_specialization_error_code(error.kind);
            if (code.empty()
                || !reported.emplace(code, error.source.value(), error.message)
                        .second) {
                continue;
            }
            diagnostics.error(std::string { code }, error.message,
                compiled_source_span(checked.semantics, error.source));
            reported_classes.insert(error.declaration_identity);
        }
    }
    if (report_dropped) {
        // BD2 E1 R2: the specialized declaration identities, built once
        // (the specialization table is not written below).
        std::unordered_set<std::string_view> specialized_identities;
        for (const auto& specialization :
            checked.compiled_systemverilog_class_specializations) {
            specialized_identities.insert(specialization.declaration_identity);
        }
        // A class nested in a parameterized class exists in that class's
        // specializations only (IEEE 1800-2023 8.23, 8.25): none where
        // nothing specializes the enclosing class.
        std::unordered_map<std::uint32_t, const semantic::sv::ClassDeclaration*>
            parameterized_by_scope;
        for (const auto& declaration : checked.systemverilog_hir.classes()) {
            if (!declaration.forward_declaration
                && !declaration.parameters.empty()) {
                parameterized_by_scope.emplace(
                    declaration.scope.value(), &declaration);
            }
        }
        const auto in_unspecialized_class
            = [&](const semantic::sv::ClassDeclaration& nested) {
                  const auto scopes = checked.semantics.scopes();
                  for (auto current = scopes[nested.scope.value()].parent;
                      current && current->valid();
                      current = scopes[current->value()].parent) {
                      const auto enclosing
                          = parameterized_by_scope.find(current->value());
                      if (enclosing != parameterized_by_scope.end()
                          && !specialized_identities.contains(
                              semantic::sv::class_declaration_identity(
                                  *enclosing->second))) {
                          return true;
                      }
                  }
                  return false;
              };
        for (const auto& declaration : checked.systemverilog_hir.classes()) {
            const auto identity
                = semantic::sv::class_declaration_identity(declaration);
            // A forward declaration has no body to specialize. A class of a
            // conditional-generate alternative exists only when elaboration
            // selects that alternative (IEEE 1800-2023 27.5), so an
            // alternative not taken is not checked.
            if (support::uvm_library(declaration.uvm_role)
                || !declaration.parameters.empty()
                || declaration.forward_declaration
                || !declaration.alternative_discriminator.empty()) {
                continue;
            }
            if (specialized_identities.contains(identity)
                || reported_classes.contains(identity)
                || in_unspecialized_class(declaration)) {
                continue;
            }
            std::string reason = "the class or one of its bases has a member "
                                 "the specializer cannot resolve";
            for (const auto& error : specialized.errors) {
                if (error.declaration_identity == identity) {
                    reason = error.message;
                    break;
                }
            }
            diagnostics.error("FSIM-SV-CLASS-033",
                "class '" + identity + "' has no specialization: " + reason,
                compiled_source_span(checked.semantics, declaration.source));
        }
    }
    // A variable declared outside every class whose type names a
    // parameterized class without actuals needs that class's default
    // specialization (IEEE 1800-2023 8.25); a class property is checked by
    // the specializer above.
    if (report_dropped) {
        const auto& hir = checked.systemverilog_hir;
        std::set<std::uint32_t> class_scopes;
        for (const auto& declaration : hir.classes()) {
            class_scopes.insert(declaration.scope.value());
        }
        const auto inside_class = [&](const semantic::ScopeId scope) {
            for (auto current = std::optional<semantic::ScopeId> { scope };
                current && current->valid();
                current = checked.semantics.scopes()
                              .at(current->value()).parent) {
                if (class_scopes.contains(current->value())) {
                    return true;
                }
            }
            return false;
        };
        // The first class (forward or not) of an enclosing identity.
        const std::function<const semantic::sv::ClassDeclaration*(
            std::string_view)>
            class_for_identity = [&](const std::string_view identity)
            -> const semantic::sv::ClassDeclaration* {
            const auto positions
                = compiled_classes_with_declaration_identity(checked, identity);
            const auto* const answer = positions.empty()
                ? nullptr
                : &hir.classes()[positions.front()];
            return answer;
        };
        for (const auto& variable : hir.declarations()) {
            if (variable.form != semantic::sv::DeclarationForm::variable
                || !variable.type || variable.synthesized
                || variable.pattern_variable
                || support::uvm_library(variable.uvm_role)
                || variable.type->class_identity.empty()
                || variable.type->target.target.valid()
                || !variable.type->interface_parameter_actuals.empty()
                || inside_class(variable.scope)) {
                continue;
            }
            const auto& identity = variable.type->class_identity;
            const semantic::sv::ClassDeclaration* const named
                = semantic::checked_find(
                    "application_analysis.cpp:"
                    "install_compiled_class_specializations: variable class "
                    "by identity",
                    [&]() -> const semantic::sv::ClassDeclaration* {
                        for (const auto position :
                            compiled_classes_with_declaration_identity(
                                checked, identity)) {
                            if (!hir.classes()[position].forward_declaration) {
                                return &hir.classes()[position];
                            }
                        }
                        return nullptr;
                    },
                    [&]() -> const semantic::sv::ClassDeclaration* {
                        const auto old_named = std::ranges::find_if(
                            hir.classes(),
                            [&](const semantic::sv::ClassDeclaration&
                                    candidate) {
                                return !candidate.forward_declaration
                                    && semantic::sv::
                                        class_declaration_identity(candidate)
                                    == identity;
                            });
                        return old_named == hir.classes().end()
                            ? nullptr
                            : &*old_named;
                    });
            if (named == nullptr
                || semantic::sv::class_has_default_specialization(
                    class_for_identity, *named)) {
                continue;
            }
            diagnostics.error("FSIM-SV-CLASS-033",
                "variable '" + variable.name
                    + "' has the parameterized class-handle type '" + identity
                    + "', which has no default specialization (IEEE "
                      "1800-2023 8.25)",
                compiled_source_span(checked.semantics, variable.source));
        }
    }
    // A declaration of a package or of the compilation unit (its classes'
    // members and method locals included) names a declared type (IEEE
    // 1800-2023 6.18, 26.3): nothing elaborates it with parameters, so a
    // simple type name the analysis left without a target names nothing.
    // Module, interface and program declarations are checked with their
    // specialization at elaboration (FSIM-ELAB-SVTYPE-001).
    if (report_dropped) {
        const auto& hir = checked.systemverilog_hir;
        const auto& model = checked.semantics;
        std::unordered_set<std::string_view> special_names;
        for (const auto& unit : hir.units()) {
            for (const auto& covergroup : unit.coverage) {
                special_names.insert(covergroup.name);
            }
            if (unit.kind == semantic::sv::UnitKind::interface
                || unit.kind == semantic::sv::UnitKind::program) {
                special_names.insert(unit.name);
            }
        }
        // A class inherits the type parameters and typedefs of its base
        // classes (8.13, 8.25) and an interface class those of the interface
        // classes it extends (8.26.3), bound when the class is specialized.
        std::unordered_map<std::uint32_t, std::size_t> class_by_scope;
        for (std::size_t position = 0; position < hir.classes().size();
            ++position) {
            if (!hir.classes()[position].forward_declaration) {
                class_by_scope.try_emplace(
                    hir.classes()[position].scope.value(), position);
            }
        }
        const auto inherited_type = [&](const std::size_t derived,
                                        const std::string_view name) {
            std::vector<std::size_t> pending { derived };
            std::unordered_set<std::size_t> visited { derived };
            const auto push_relation
                = [&](const semantic::sv::ClassRelation& relation) {
                      for (const auto position :
                          compiled_classes_with_declaration_identity(
                              checked, relation.declaration_identity)) {
                          if (!hir.classes()[position].forward_declaration
                              && visited.insert(position).second) {
                              pending.push_back(position);
                          }
                      }
                  };
            while (!pending.empty()) {
                const auto& current = hir.classes()[pending.back()];
                const bool own = pending.back() == derived;
                pending.pop_back();
                if (!own) {
                    for (const auto& parameter : current.parameters) {
                        if (parameter.type_parameter && parameter.name == name) {
                            return true;
                        }
                    }
                    for (const auto alias : current.type_aliases) {
                        const auto* const record = hir.find_declaration(alias);
                        if (record != nullptr && record->name == name) {
                            return true;
                        }
                    }
                }
                if (current.base) {
                    // A base named by a type parameter (`extends B`) is
                    // bound by each specialization (8.25): any name may be
                    // its typedef.
                    if (std::ranges::any_of(current.parameters,
                            [&](const semantic::sv::ClassParameter& parameter) {
                                return parameter.type_parameter
                                    && current.base->name_components.empty()
                                    && parameter.name == current.base->name;
                            })) {
                        return true;
                    }
                    push_relation(*current.base);
                }
                for (const auto& relation : current.extended_interfaces) {
                    push_relation(relation);
                }
            }
            return false;
        };
        const auto inherited_in_scope = [&](const semantic::ScopeId scope,
                                            const std::string_view name) {
            for (auto current = std::optional { scope };
                 current && current->valid()
                 && current->value() < model.scopes().size();
                 current = model.scopes()[current->value()].parent) {
                if (const auto found = class_by_scope.find(current->value());
                    found != class_by_scope.end()
                    && inherited_type(found->second, name)) {
                    return true;
                }
            }
            return false;
        };
        std::unordered_set<std::uint32_t> reported_sources;
        for (const auto& declaration : hir.declarations()) {
            if (!declaration.type || declaration.synthesized
                || support::uvm_library(declaration.uvm_role)
                || !declaration.scope.valid()
                || declaration.scope.value() >= model.scopes().size()) {
                continue;
            }
            const auto owner = model.scopes()[declaration.scope.value()].unit;
            if (!owner.valid() || owner.value() >= model.units().size()
                || (model.units()[owner.value()].kind
                        != semantic::UnitKind::systemverilog_package
                    && model.units()[owner.value()].kind
                        != semantic::UnitKind::
                            systemverilog_compilation_unit)) {
                continue;
            }
            const auto& type = *declaration.type;
            const auto& name = type.target.spelling;
            if (type.implicit || !type.named || type.target.target.valid()
                || name.empty() || name == "constructor"
                || name.find_first_of(":.#$") != std::string::npos
                || type.type_of || !type.class_scope.empty()
                || type.builtin != support::SystemVerilogBuiltinType::none
                || type.net_kind != support::SystemVerilogNetKind::none
                || type.standard_class
                    != support::SystemVerilogStandardClass::none
                || !type.systemverilog_net_type.empty()
                || !type.interface_type.empty() || type.virtual_interface
                || !type.class_identity.empty()
                || special_names.contains(name)
                || checked.systemverilog_resolved_type_reference(
                    type.target.source, name)
                || inherited_in_scope(declaration.scope, name)) {
                continue;
            }
            const auto source = type.target.source.valid()
                ? type.target.source
                : declaration.source;
            if (!reported_sources.insert(source.value()).second) {
                continue;
            }
            diagnostics.error("FSIM-SV-SEM-418",
                "type '" + name + "' is not declared (IEEE 1800-2023 6.18)",
                compiled_source_span(checked.semantics, source));
        }
    }
    // This inventory is the parser-independent migration seam, not yet the
    // runtime's authority. Keep every specialization the compiled HIR can
    // currently materialize, while the explicit frontend runtime adapter
    // continues to cover residual class constructs. The standalone semantic
    // API retains its strict errors for callers which require full coverage.
}

std::vector<project::ProjectSection::TopLevel> selected_tops(
    const project::Config& config,
    const semantic::CompiledDesign& compiled,
    diagnostic::Engine& diagnostics)  {
  const auto default_alias = [](const std::string_view target) {
    if (const auto parsed = parse_binding_target(target);
        parsed && parsed->language == "vhdl") {
      return parsed->unit;
    }
    // A Verilog escaped identifier keeps its dots (IEEE 1800-2023 5.6.1).
    // Its name keeps one terminating space, as the parser's does.
    if (const auto escape = target.find('\\');
        escape != std::string_view::npos) {
      auto name = target.substr(escape);
      while (!name.empty() && name.back() == ' ') {
        name.remove_suffix(1U);
      }
      return std::string { name } + ' ';
    }
    auto spelling = target;
    if (const auto colon = spelling.find(':');
        colon != std::string_view::npos) {
      spelling.remove_prefix(colon + 1);
    }
    if (const auto dot = spelling.rfind('.');
        dot != std::string_view::npos) {
      spelling.remove_prefix(dot + 1);
    }
    if (const auto architecture = spelling.find('(');
        architecture != std::string_view::npos) {
      spelling = spelling.substr(0, architecture);
    }
    return std::string{spelling};
  };
  std::vector<project::ProjectSection::TopLevel> selected;
  if (!config.project.tops.empty()
      && (config.project.top.empty()
          || config.project.tops.size() != 1
          || config.project.tops.front().target == config.project.top)) {
    selected = config.project.tops;
  } else if (!config.project.top.empty()) {
    selected.push_back(
        {config.project.top, default_alias(config.project.top)});
  }
  if (selected.empty()) {
    std::vector<std::string> candidates;
    for (const auto& unit : compiled.systemverilog_hir.units()) {
      if (unit.kind == semantic::sv::UnitKind::module
          && !unit.external) {
        const auto library = unit.library.empty()
            ? std::string_view { "work" }
            : std::string_view { unit.library };
        candidates.push_back(
            "sv:" + std::string { library } + "." + unit.name);
      }
    }
    for (const auto& unit : compiled.vhdl_hir.units()) {
      if (unit.kind == semantic::vhdl::UnitKind::architecture) {
        const auto library = unit.library.empty()
            ? std::string_view { "work" }
            : std::string_view { unit.library };
        candidates.push_back(
            "vhdl:" + std::string { library } + "."
            + support::encode_vhdl_identifier(
                unit.primary_name, unit.extended_primary_name)
            + "(" + support::encode_vhdl_identifier(
                unit.name, unit.extended_name) + ")");
      }
    }
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()),
                     candidates.end());
    if (candidates.size() != 1) {
      diagnostics.error(
          "FSIM-ELAB-0001",
          candidates.empty()
              ? "the project has no executable HDL design unit"
              : "the project has multiple possible tops; set project.top, "
                "[[project.top]], or --top");
      return {};
    }
    selected.push_back(
        {candidates.front(), default_alias(candidates.front())});
  }
  std::unordered_set<std::string> aliases;
  for (auto& top : selected) {
    if (top.alias.empty() && selected.size() == 1) {
      top.alias = default_alias(top.target);
    }
    if (top.target.empty() || top.alias.empty()) {
      diagnostics.error(
          "FSIM-ELAB-0002",
          "every selected design top requires a non-empty target and alias");
      continue;
    }
    // An escaped Verilog identifier (`\$top`) is accepted as written; it
    // keeps one terminating space, as the parser's names do (5.6.1).
    if (top.alias.size() > 1U && top.alias.front() == '\\'
        && top.alias.back() != ' ') {
      top.alias.push_back(' ');
    }
    const bool escaped_alias = top.alias.size() > 2U
        && top.alias.front() == '\\'
        && std::ranges::all_of(
            std::string_view { top.alias }.substr(0U, top.alias.size() - 1U),
            [](const unsigned char character) {
              return std::isgraph(character) != 0;
            });
    const bool valid_alias = escaped_alias
        || support::vhdl_extended_target_alias(top.target, top.alias)
        || ((std::isalpha(static_cast<unsigned char>(top.alias.front())) != 0
             || top.alias.front() == '_')
            && std::ranges::all_of(
                top.alias,
                [](const unsigned char character) {
                  return std::isalnum(character) != 0 || character == '_';
                }));
    if (!valid_alias) {
      diagnostics.error(
          "FSIM-ELAB-0002",
          "top alias '" + top.alias
              + "' is not a portable hierarchy identifier");
    } else if (!aliases.insert(top.alias).second) {
      diagnostics.error(
          "FSIM-ELAB-0002",
          "duplicate top alias '" + top.alias + "'");
    }
  }
  return diagnostics.has_error()
      ? std::vector<project::ProjectSection::TopLevel>{}
      : selected;
}

std::optional<BindingTarget> parse_binding_target(std::string_view target)  {
  const auto colon = target.find(':');
  if (colon == std::string_view::npos || colon == 0 || colon + 1 == target.size()) {
    return std::nullopt;
  }
  BindingTarget result;
  result.language = std::string(target.substr(0, colon));
  auto remainder = target.substr(colon + 1);
  if (result.language == "vhdl") {
    support::VhdlTargetSpelling spelling;
    if (!support::split_vhdl_target(remainder, spelling)) {
      return std::nullopt;
    }
    if (spelling.has_architecture) {
      result.architecture_extended
          = support::is_extended_vhdl_identifier(spelling.architecture);
      result.architecture
          = support::decode_vhdl_identifier(spelling.architecture);
    }
    if (spelling.has_library) {
      result.qualifier = support::decode_vhdl_identifier(spelling.library);
    }
    result.unit_extended = support::is_extended_vhdl_identifier(spelling.unit);
    result.unit = support::decode_vhdl_identifier(spelling.unit);
    remainder = spelling.unit;
  } else {
    if (const auto dot = remainder.rfind('.'); dot != std::string_view::npos) {
      result.qualifier = std::string(remainder.substr(0, dot));
      remainder.remove_prefix(dot + 1);
    }
    if (const auto architecture = remainder.find('(');
        architecture != std::string_view::npos) {
      remainder = remainder.substr(0, architecture);
    }
    result.unit = std::string(remainder);
  }
  if (remainder.empty()) {
    return std::nullopt;
  }
  return result;
}

frontend::PortDirection systemc_direction(
    const fsim_sc_port_direction_v1 direction)  {
  switch (direction) {
    case FSIM_SC_INPUT:
      return frontend::PortDirection::Input;
    case FSIM_SC_OUTPUT:
      return frontend::PortDirection::Output;
    case FSIM_SC_INOUT:
      return frontend::PortDirection::Inout;
  }
  return frontend::PortDirection::Unknown;
}

elaboration::PackedTypeMetadata systemc_type(
    const fsim_sc_value_encoding_v1 encoding,
    const std::uint32_t width)  {
  elaboration::PackedTypeMetadata result;
  switch (encoding) {
    case FSIM_SC_BIT2:
      result.domain = frontend::ValueDomain::Bit2;
      result.spelling = "systemc.bit";
      break;
    case FSIM_SC_LOGIC4:
      result.domain = frontend::ValueDomain::Logic4;
      result.spelling = "systemc.logic";
      break;
    case FSIM_SC_SIGNED:
      result.domain = frontend::ValueDomain::Bit2;
      result.spelling = "systemc.signed";
      result.is_signed = true;
      break;
    case FSIM_SC_UNSIGNED:
      result.domain = frontend::ValueDomain::Bit2;
      result.spelling = "systemc.unsigned";
      break;
  }
  if (width > 1) {
    result.packed_range = frontend::PackedRange{
        static_cast<std::int64_t>(width - 1), 0, true};
  }
  return result;
}

PackedLogic4 systemc_value(
    const fsim_sc_value_encoding_v1 encoding,
    const std::uint32_t width,
    const std::span<const std::uint8_t> storage)  {
  const auto bytes =
      (static_cast<std::size_t>(width) + 7U) / 8U;
  const bool four_state = encoding != FSIM_SC_BIT2;
  if (width == 0
      || storage.size() != bytes * (four_state ? 2U : 1U)) {
    throw std::invalid_argument{
        "invalid packed SystemC initial value"};
  }
  PackedLogic4 result(width);
  for (std::size_t bit = 0; bit < width; ++bit) {
    const auto byte = bit / 8U;
    const auto mask =
        static_cast<std::uint8_t>(1U << (bit % 8U));
    const bool aval = (storage[byte] & mask) != 0;
    const bool bval = four_state
        && (storage[bytes + byte] & mask) != 0;
    result.set(
        bit,
        !bval
            ? (aval ? runtime::Logic4::one
                    : runtime::Logic4::zero)
            : (aval ? runtime::Logic4::x
                    : runtime::Logic4::z));
  }
  return result;
}

elaboration::SystemCInstanceDescription systemc_description(
    const std::string_view path,
    const std::string_view target,
    const systemc::ModuleDescription& module)  {
  elaboration::SystemCInstanceDescription result;
  result.path = path;
  result.target = target;
  result.handle = module.handle;
  result.parent = module.parent;
  result.construction_values =
      module.construction_values;
  result.ports.reserve(module.ports.size());
  for (const auto& port : module.ports) {
    result.ports.push_back({
        port.handle,
        port.name,
        systemc_type(port.encoding, port.width),
        systemc_direction(port.direction),
        port.bound_object,
    });
  }
  result.processes.reserve(module.processes.size());
  for (const auto& process : module.processes) {
    elaboration::ExternalProcess converted;
    converted.handle = process.handle;
    converted.name = process.name;
    converted.entry = process.entry;
    converted.user = process.user;
    converted.sensitivity.reserve(process.sensitivity.size());
    for (const auto& sensitivity : process.sensitivity) {
      converted.sensitivity.push_back(
          {sensitivity.object,
           static_cast<std::uint32_t>(sensitivity.edge)});
    }
    result.processes.push_back(std::move(converted));
  }
  result.internal_signals.reserve(module.internal_signals.size());
  for (const auto& signal : module.internal_signals) {
    result.internal_signals.push_back({
        signal.handle,
        signal.name,
        systemc_type(signal.encoding, signal.width),
        systemc_value(
            signal.encoding,
            signal.width,
            signal.initial_value),
    });
  }
  result.exports.reserve(module.exports.size());
  for (const auto& export_object : module.exports) {
    result.exports.push_back({
        export_object.handle,
        export_object.name,
        systemc_type(
            export_object.encoding, export_object.width),
        export_object.bound_object,
        export_object.writable,
    });
  }
  result.native_children.reserve(module.native_children.size());
  for (const auto& child : module.native_children) {
    const auto child_path =
        std::string{path} + "." + child.instance;
    result.native_children.push_back(
        systemc_description(child_path, target, child));
  }
  if (module.hdl) {
    result.hdl = elaboration::SystemCInstanceDescription::HdlChild{
        module.hdl->unit, module.hdl->actuals};
  }
  return result;
}

std::optional<std::vector<elaboration::SystemCInstanceDescription>>
construct_systemc_instances(
    const std::span<const project::ProjectSection::TopLevel> tops,
    const std::span<const SystemCLibraryRegistry> registries,
    diagnostic::Engine& diagnostics)  {
  struct Request {
    std::string path;
    std::string target;
    BindingTarget parsed;
  };
  std::vector<Request> requests;
  for (const auto& top : tops) {
    if (const auto parsed = parse_binding_target(top.target);
        parsed && parsed->language == "systemc") {
      requests.push_back({top.alias, top.target, *parsed});
    }
  }
  // HDL-bound SystemC instances are constructed on demand by the common
  // hierarchy walk after their source-language actuals are canonicalized.
  // Only a selected SystemC top has no HDL parent and is eager here.
  std::vector<Request> unique;
  for (auto& request : requests) {
    if (request.parsed.qualifier.empty()) {
      diagnostics.error(
          "FSIM-ELAB-BIND-0001",
          "SystemC target '" + request.target
              + "' must use systemc:plugin.factory spelling");
      continue;
    }
    const auto duplicate = std::find_if(
        unique.begin(), unique.end(),
        [&](const Request& candidate) {
          return candidate.path == request.path;
        });
    if (duplicate == unique.end()) {
      unique.push_back(std::move(request));
    } else if (duplicate->target != request.target) {
      diagnostics.error(
          "FSIM-SC-A005",
          "SystemC instance path '" + request.path
              + "' has conflicting factory targets");
    }
  }
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  if (!unique.empty() && registries.empty()) {
    diagnostics.error(
        "FSIM-SC-A002",
        "SystemC hierarchy requires a compiled plug-in");
    return std::nullopt;
  }

  std::vector<elaboration::SystemCInstanceDescription> result;
  std::map<std::string, std::pair<
      fsim_sc_handle_v1, systemc::HierarchyRegistry*>> handles;
  result.reserve(unique.size());
  for (const auto& request : unique) {
    const auto registry_entry = std::ranges::find(
        registries,
        request.parsed.qualifier,
        &SystemCLibraryRegistry::library);
    if (registry_entry == registries.end()) {
      diagnostics.error(
          "FSIM-SC-A002",
          "logical library '" + request.parsed.qualifier
              + "' has no compiled SystemC plug-in");
      continue;
    }
    auto* registry = registry_entry->registry.get();
    if (!registry->has_factory(request.parsed.unit)) {
      diagnostics.error(
          "FSIM-SC-A002",
          "SystemC factory '" + request.parsed.unit
              + "' was not registered by the compiled plug-in");
      continue;
    }
    fsim_sc_handle_v1 parent = 0;
    if (const auto separator = request.path.rfind('.');
        separator != std::string::npos) {
      const auto found = handles.find(request.path.substr(0, separator));
      if (found != handles.end() && found->second.second == registry) {
        parent = found->second.first;
      }
    }
    std::string error;
    auto module = registry->instantiate(
        request.parsed.unit, request.path, parent, error);
    if (!module) {
      diagnostics.error(
          "FSIM-SC-A004",
          "cannot construct SystemC instance '" + request.path
              + "': " + error);
      continue;
    }
    const auto record_handles =
        [&](const auto& self,
            const std::string& path,
            const systemc::ModuleDescription& description) -> void {
          handles.emplace(
              path, std::pair{description.handle, registry});
          for (const auto& child : description.native_children) {
            self(
                self,
                path + "." + child.instance,
                child);
          }
        };
    record_handles(record_handles, request.path, *module);
    result.push_back(systemc_description(
        request.path, request.target, *module));
  }
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  return result;
}

void validate_bindings(
    const project::Config& config,
    const semantic::CompiledDesign& compiled,
    const std::span<const SystemCLibraryRegistry> systemc_registries,
    diagnostic::Engine& diagnostics)  {
  for (const auto& binding : config.bindings) {
    if (!binding.target.has_value()) {
      continue;
    }
    const auto target = parse_binding_target(*binding.target);
    if (!target) {
      diagnostics.error(
          "FSIM-ELAB-BIND-0001",
          "binding target '" + *binding.target
              + "' must be language-qualified");
      continue;
    }
    bool found = false;
    if (target->language == "sv" || target->language == "verilog") {
      // BD2 E1 R2: units of this exact name, then the old predicate.
      found = semantic::checked_find(
          "application_analysis.cpp:validate_bindings: SystemVerilog binding "
          "target unit",
          [&] {
            return std::ranges::any_of(
                compiled.systemverilog_units_named(target->unit),
                [&](const std::uint32_t position) {
                  const auto& unit
                      = compiled.systemverilog_hir.units()[position];
                  return unit.kind == semantic::sv::UnitKind::module
                      && !unit.external && unit.name == target->unit;
                });
          },
          [&] {
            return std::ranges::any_of(compiled.systemverilog_hir.units(),
                [&](const semantic::sv::Unit& unit) {
                  return unit.kind == semantic::sv::UnitKind::module
                      && !unit.external && unit.name == target->unit;
                });
          });
    } else if (target->language == "vhdl") {
      found = semantic::checked_find(
          "application_analysis.cpp:validate_bindings: VHDL binding target "
          "unit",
          [&] {
            return std::ranges::any_of(
                compiled.vhdl_units_with_primary_name_ignoring_case(
                    target->unit),
                [&](const std::uint32_t position) {
                  const auto& unit = compiled.vhdl_hir.units()[position];
                  return unit.kind == semantic::vhdl::UnitKind::architecture
                      && unit.primary_name == target->unit
                      && unit.extended_primary_name == target->unit_extended;
                });
          },
          [&] {
            return std::ranges::any_of(compiled.vhdl_hir.units(),
                [&](const semantic::vhdl::Unit& unit) {
                  return unit.kind == semantic::vhdl::UnitKind::architecture
                      && unit.primary_name == target->unit
                      && unit.extended_primary_name == target->unit_extended;
                });
          });
    } else if (target->language == "systemc") {
      if (target->qualifier.empty()) {
        diagnostics.error(
            "FSIM-ELAB-BIND-0001",
            "SystemC target '" + *binding.target
                + "' must use systemc:plugin.factory spelling");
        continue;
      }
      const auto registry = std::ranges::find(
          systemc_registries,
          target->qualifier,
          &SystemCLibraryRegistry::library);
      found = registry != systemc_registries.end()
          && registry->registry->has_factory(target->unit);
    } else {
      diagnostics.error(
          "FSIM-ELAB-BIND-0002",
          "unsupported binding language '" + target->language + "'");
      continue;
    }
    if (!found) {
      diagnostics.error(
          "FSIM-ELAB-BIND-0003",
          "binding target unit '" + *binding.target + "' was not found");
    }
    if (binding.resolver
        && !project::parse_binding_resolver(*binding.resolver)) {
      diagnostics.error(
          "FSIM-ELAB-BIND-0004",
          "binding resolver must be 'std_logic' or 'sv_wire'");
    }
  }
}

std::string target_name()  {
#if defined(_WIN32) && defined(__MINGW32__)
  // LLVM-MinGW uses the GNU Windows ABI and triple. Keep that ABI distinct
  // from the retained MSVC-compatible source-build support in cache keys.
  return "x86_64-w64-windows-gnu";
#elif defined(_WIN32)
  // The cache identity includes the ABI environment, not only the object
  // format. Windows JIT code and native plug-ins use the MSVC x64 ABI even
  // when clang-cl is the C++ frontend.
  return "x86_64-pc-windows-msvc";
#elif defined(__linux__)
  return "x86_64-unknown-linux-gnu";
#else
  return "x86_64-unknown";
#endif
}

} // namespace fsim::app::application_detail
