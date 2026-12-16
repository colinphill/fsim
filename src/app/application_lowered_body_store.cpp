// SPDX-License-Identifier: Apache-2.0
#include "application_lowered_body_store.hpp"

#include "application_design_artifact_codec_internal.hpp"
#include "application_elaborator.hpp"
#include "application_workspace_store.hpp"
#include "fsim/platform/dynamic_library.hpp"
#include "fsim/compiler/cache_support.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <system_error>
#include <random>
#include <utility>
#include <vector>

namespace fsim::app {

namespace {

    constexpr std::string_view kMagic { "fsim lowered bodies v3\n" };
    // The file's size past which a save keeps only the entries that
    // elaboration used or added (settings and callers no longer in use
    // stop taking space; audit X7). cr_fc's 127 groups take ~4 MB.
    constexpr std::uint64_t kBudgetBytes = std::uint64_t { 256 } << 20U;

    // The build that lowers: the elaborator, the elaborated-design model
    // and this layer (its codec), by file, size and time.
    // The fsim build that lowered a cache's bodies: every fsim library in
    // the directories of the libraries lowering runs in (path, size and
    // modification time; audit F7). Empty when one cannot be read: the
    // cache is then not used.
    [[nodiscard]] std::string build_identity()
    {
        std::vector<std::filesystem::path> directories;
        for (const auto* address : { reinterpret_cast<const void*>(elaborator().elaborate),
                 reinterpret_cast<const void*>(
                     &elaboration::detail::LoweredBodyStoreScope::current),
                 reinterpret_cast<const void*>(&build_identity) }) {
            const auto path = platform::DynamicLibrary::module_path(address);
            if (path.empty()) {
                return { };
            }
            auto directory = path.parent_path();
            if (std::ranges::find(directories, directory) == directories.end()) {
                directories.push_back(std::move(directory));
            }
        }
        std::vector<std::string> lines;
        for (const auto& directory : directories) {
            std::error_code error;
            auto entries = support::native_fs::directory_iterator(directory, error);
            for (; !error && entries != std::filesystem::directory_iterator { };
                entries.increment(error)) {
                const auto& entry = *entries;
                const auto path = support::native_fs::ordinary_entry_path(directory, entry.path());
                // The fsim libraries (lib*.so*, *.dll, *.dylib).
                const auto name = support::path_to_utf8(path.filename());
                if (!name.starts_with("libfsim")
                    || (name.find(".so") == std::string::npos && !name.ends_with(".dll")
                        && !name.ends_with(".dylib"))) {
                    continue;
                }
                std::error_code stat_error;
                if (!entry.is_regular_file(stat_error) || stat_error) {
                    continue;
                }
                const auto size = support::native_fs::file_size(path, stat_error);
                const auto time = support::native_fs::last_write_time(path, stat_error);
                if (stat_error) {
                    return { };
                }
                // In nanoseconds as a 64-bit count: libc++'s file clock
                // counts in a 128-bit integer, which std::to_string does
                // not take.
                lines.push_back(support::path_to_utf8(path) + ';' + std::to_string(size)
                    + ';'
                    + std::to_string(static_cast<std::int64_t>(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(
                            time.time_since_epoch())
                            .count())));
            }
            if (error) {
                return { };
            }
        }
        if (lines.empty()) {
            return { };
        }
        std::ranges::sort(lines);
        std::string identity;
        for (const auto& line : lines) {
            identity += line;
            identity += '\n';
        }
        return identity;
    }

    // The content the design is linked from: every object's and mapped
    // library's digests.
    // What the entries' unit checksums do not cover: a design built from
    // sources. The units of objects and mapped libraries are checked per
    // entry (CheckedProject::unit_content_checksums), so recompiling one
    // keeps the entries that do not depend on it (REPLAN R8h).
    [[nodiscard]] std::string content_identity(const CheckedProject& project)
    {
        std::string text;
        // A design built from sources: every root and what it includes.
        for (const auto* sources :
            { &project.hdl_sources, &project.systemc_sources,
                &project.standard_sources }) {
            for (const auto& source : *sources) {
                if (source.compiled && sources == &project.hdl_sources) {
                    // Its units are checked per entry.
                    continue;
                }
                text += source.path.generic_string() + ';' + source.language + ';'
                    + source.standard + ';' + source.content_digest;
                for (const auto& dependency : source.dependencies) {
                    text += ';' + dependency.content_digest;
                }
                text += '\n';
            }
        }
        // The precompiled STD and IEEE packages (fsim's own, loaded apart
        // from the objects; their units carry no checksum).
        for (const auto& package : project.precompiled_vhdl_package_dependencies) {
            text += package.standard + ';' + package.predefined_environment + ';'
                + package.package + ';' + package.revision + ';'
                + package.source_digest + '\n';
        }
        return text;
    }

    // An entry's checksum (FNV-1a, 64 bits) over its key and its bytes
    // after the checksum: a changed byte is found before the entry is
    // decoded (audit F9, X6).
    [[nodiscard]] std::uint64_t entry_checksum(
        const std::string_view key, const std::string_view bytes) noexcept
    {
        std::uint64_t hash = 0xcbf2'9ce4'8422'2325ULL;
        for (const auto part : { key, bytes }) {
            for (const auto byte : part) {
                hash ^= static_cast<unsigned char>(byte);
                hash *= 0x0000'0100'0000'01b3ULL;
            }
        }
        return hash;
    }

    void append_word(std::string& bytes, const std::uint64_t value)
    {
        bytes.append(reinterpret_cast<const char*>(&value), sizeof value);
    }

    void append_text(std::string& bytes, const std::string_view text)
    {
        append_word(bytes, text.size());
        bytes.append(text);
    }

    [[nodiscard]] bool take_word(std::string_view& bytes, std::uint64_t& value)
    {
        if (bytes.size() < sizeof value) {
            return false;
        }
        std::memcpy(&value, bytes.data(), sizeof value);
        bytes.remove_prefix(sizeof value);
        return true;
    }

    [[nodiscard]] bool take_text(std::string_view& bytes, std::string_view& text)
    {
        std::uint64_t size { };
        if (!take_word(bytes, size) || bytes.size() < size) {
            return false;
        }
        text = bytes.substr(0U, static_cast<std::size_t>(size));
        bytes.remove_prefix(static_cast<std::size_t>(size));
        return true;
    }

    // A unit's checksum in this project; empty for a unit built from
    // sources (the store's identity covers those).
    [[nodiscard]] std::string_view unit_checksum(
        const CheckedProject& project, const std::string_view unit)
    {
        const auto found = project.unit_content_checksums.find(unit);
        return found == project.unit_content_checksums.end()
            ? std::string_view { }
            : std::string_view { found->second };
    }

    void write_text(std::ostream& output, const std::string_view text)
    {
        const auto size = static_cast<std::uint64_t>(text.size());
        output.write(reinterpret_cast<const char*>(&size), sizeof size);
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
    }

    // A size-prefixed field's size, when the file holds that many bytes
    // after it.
    [[nodiscard]] bool read_size(std::istream& input, const std::uint64_t end,
        std::uint64_t& size)
    {
        if (!input.read(reinterpret_cast<char*>(&size), sizeof size)) {
            return false;
        }
        const auto at = static_cast<std::uint64_t>(input.tellg());
        return at <= end && size <= end - at;
    }

    [[nodiscard]] bool read_bytes(std::istream& input, const std::uint64_t size,
        std::string& bytes)
    {
        bytes.resize(static_cast<std::size_t>(size));
        return static_cast<bool>(
            input.read(bytes.data(), static_cast<std::streamsize>(size)));
    }

    [[nodiscard]] std::string encode(const elaboration::CachedBodyGroup& group)
    {
        codec_detail::Writer writer;
        writer.write(group.units);
        writer.u64(group.requests.size());
        for (const auto& request : group.requests) {
            writer.write(request.object);
            writer.write(request.unit);
            writer.write(request.ordinal);
        }
        writer.u64(group.references.size());
        for (const auto& reference : group.references) {
            writer.write(static_cast<std::uint8_t>(reference.kind));
            writer.write(reference.text);
            writer.write(reference.index);
            writer.write(reference.ordinal);
            writer.write(reference.part);
        }
        writer.write(group.programs);
        writer.u64(group.records.size());
        for (const auto& record : group.records) {
            writer.write(record.interface);
            writer.write(record.reads);
            writer.write(record.instance_independent);
            writer.write(record.signal_slots);
            writer.write(record.slot_reads);
            writer.write(record.slot_drivers);
            writer.u64(record.container_slots.size());
            for (const auto& slot : record.container_slots) {
                writer.write(slot.owner);
                writer.write(slot.formal);
                writer.write(slot.member);
                writer.write(slot.heap_type);
                writer.write(slot.heap_handles);
                writer.write(slot.representative);
                writer.write(slot.alias);
            }
            writer.write(record.caller_heaps);
        }
        writer.u64(group.keys.size());
        for (const auto& key : group.keys) {
            writer.write(key.key);
            writer.write(key.program);
            writer.write(key.content_refused);
            writer.write(key.slots_refused);
            writer.write(key.instance_refused);
        }
        writer.u64(group.vpi_callees.size());
        for (const auto& callee : group.vpi_callees) {
            writer.write(callee.statement);
            writer.write(callee.site);
            writer.write(callee.declaration);
        }
        writer.u64(group.protected_storage.size());
        for (const auto& storage : group.protected_storage) {
            writer.write(storage.anchor);
            writer.u64(storage.members.size());
            for (const auto& member : storage.members) {
                writer.write(member.declaration);
                writer.write(member.nested_type);
                writer.write(member.type);
                writer.write(member.dimensions);
                writer.write(member.signed_value);
                writer.write(member.width);
            }
        }
        writer.u64(group.disable_labels.size());
        for (const auto& label : group.disable_labels) {
            writer.write(label.declared);
            writer.write(label.label);
            writer.write(label.found);
        }
        writer.u64(group.made_containers.size());
        for (const auto& made : group.made_containers) {
            writer.write(made.kind);
            writer.write(made.unit);
            writer.write(made.ordinal);
            writer.write(made.part);
            writer.write(made.owner);
            writer.write(made.type_name);
            writer.write(made.type);
            writer.write(made.source_name);
            writer.write(made.physical_source_name);
            for (const auto location : made.locations) {
                writer.write(location);
            }
        }
        if (!writer.complete()) {
            return { };
        }
        return std::move(writer).finish();
    }

    [[nodiscard]] std::unique_ptr<elaboration::CachedBodyGroup> decode(
        const std::string_view bytes)
    {
        auto group = std::make_unique<elaboration::CachedBodyGroup>();
        codec_detail::Reader reader { bytes };
        std::uint64_t count { };
        if (!reader.read(group->units) || !reader.u64(count)
            || count > reader.remaining()) {
            return nullptr;
        }
        group->requests.resize(count);
        for (auto& request : group->requests) {
            if (!reader.read(request.object) || !reader.read(request.unit)
                || !reader.read(request.ordinal)) {
                return nullptr;
            }
        }
        if (!reader.u64(count) || count > reader.remaining()) {
            return nullptr;
        }
        group->references.resize(count);
        for (auto& reference : group->references) {
            std::uint8_t kind { };
            if (!reader.read(kind)
                || kind > static_cast<std::uint8_t>(
                       elaboration::CachedBodyReference::Kind::made_container)
                || !reader.read(reference.text) || !reader.read(reference.index)
                || !reader.read(reference.ordinal) || !reader.read(reference.part)) {
                return nullptr;
            }
            reference.kind = static_cast<elaboration::CachedBodyReference::Kind>(kind);
        }
        if (!reader.read(group->programs) || !reader.u64(count)
            || count > reader.remaining()) {
            return nullptr;
        }
        group->records.resize(count);
        for (auto& record : group->records) {
            if (!reader.read(record.interface) || !reader.read(record.reads)
                || !reader.read(record.instance_independent)
                || !reader.read(record.signal_slots)
                || !reader.read(record.slot_reads)
                || !reader.read(record.slot_drivers) || !reader.u64(count)
                || count > reader.remaining()) {
                return nullptr;
            }
            record.container_slots.resize(count);
            for (auto& slot : record.container_slots) {
                if (!reader.read(slot.owner) || !reader.read(slot.formal)
                    || !reader.read(slot.member) || !reader.read(slot.heap_type)
                    || !reader.read(slot.heap_handles)
                    || !reader.read(slot.representative)
                    || !reader.read(slot.alias)) {
                    return nullptr;
                }
            }
            if (!reader.read(record.caller_heaps)) {
                return nullptr;
            }
        }
        if (!reader.u64(count) || count > reader.remaining()) {
            return nullptr;
        }
        group->keys.resize(count);
        for (auto& key : group->keys) {
            if (!reader.read(key.key) || !reader.read(key.program)
                || !reader.read(key.content_refused)
                || !reader.read(key.slots_refused)
                || !reader.read(key.instance_refused)) {
                return nullptr;
            }
        }
        if (!reader.u64(count) || count > reader.remaining()) {
            return nullptr;
        }
        group->vpi_callees.resize(count);
        for (auto& callee : group->vpi_callees) {
            if (!reader.read(callee.statement) || !reader.read(callee.site)
                || !reader.read(callee.declaration)) {
                return nullptr;
            }
        }
        if (!reader.u64(count) || count > reader.remaining()) {
            return nullptr;
        }
        group->protected_storage.resize(count);
        for (auto& storage : group->protected_storage) {
            if (!reader.read(storage.anchor) || !reader.u64(count)
                || count > reader.remaining()) {
                return nullptr;
            }
            storage.members.resize(count);
            for (auto& member : storage.members) {
                if (!reader.read(member.declaration) || !reader.read(member.nested_type)
                    || !reader.read(member.type) || !reader.read(member.dimensions)
                    || !reader.read(member.signed_value) || !reader.read(member.width)) {
                    return nullptr;
                }
            }
        }
        if (!reader.u64(count) || count > reader.remaining()) {
            return nullptr;
        }
        group->disable_labels.resize(count);
        for (auto& label : group->disable_labels) {
            if (!reader.read(label.declared) || !reader.read(label.label)
                || !reader.read(label.found)) {
                return nullptr;
            }
        }
        if (!reader.u64(count) || count > reader.remaining()) {
            return nullptr;
        }
        group->made_containers.resize(count);
        for (auto& made : group->made_containers) {
            if (!reader.read(made.kind) || made.kind > 2U || !reader.read(made.unit)
                || !reader.read(made.ordinal) || !reader.read(made.part)
                || !reader.read(made.owner) || !reader.read(made.type_name)
                || !reader.read(made.type)
                || !reader.read(made.source_name)
                || !reader.read(made.physical_source_name)) {
                return nullptr;
            }
            for (auto& location : made.locations) {
                if (!reader.read(location)) {
                    return nullptr;
                }
            }
        }
        if (reader.remaining() != 0U || group->programs.size() != group->records.size()) {
            return nullptr;
        }
        return group;
    }

} // namespace

WorkspaceLoweredBodyStore::WorkspaceLoweredBodyStore(
    std::filesystem::path cache_directory, const CheckedProject& project,
    std::string options, diagnostic::Engine* const warnings)
    : file_ { std::move(cache_directory) / "lowered-bodies.fsimcache" }
    , warnings_ { warnings }
    , project_ { &project }
{
    const auto build = build_identity();
    if (build.empty()) {
        count("refused unidentified build");
        return;
    }
    enabled_ = true;
    identity_ = build + content_identity(project);
    options_ = std::move(options);
    // This elaboration's own next file: elaborations of one workspace may
    // run at once (audit F6).
    std::random_device random;
    next_file_ = file_;
    next_file_ += "." + std::to_string(random()) + "-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
        + ".tmp";
    std::error_code size_error;
    const auto end = support::native_fs::file_size(file_, size_error);
    if (size_error || end == 0U) {
        return;
    }
    auto input = std::make_unique<std::ifstream>(
        support::native_fs::open_ifstream(file_, std::ios::binary));
    std::string text(kMagic.size(), '\0');
    std::uint64_t size { };
    if (!*input || !input->read(text.data(), static_cast<std::streamsize>(text.size()))
        || text != kMagic || !read_size(*input, end, size)
        || !read_bytes(*input, size, text) || text != identity_) {
        return;
    }
    // Only the entries' keys and places are read.
    std::map<std::string, Extent, std::less<>> entries;
    while (static_cast<std::uint64_t>(input->tellg()) < end) {
        std::string key;
        Extent extent;
        if (!read_size(*input, end, size) || !read_bytes(*input, size, key)
            || !read_size(*input, end, extent.size)) {
            return;
        }
        extent.offset = static_cast<std::uint64_t>(input->tellg());
        if (!input->seekg(static_cast<std::streamoff>(extent.size), std::ios::cur)) {
            return;
        }
        entries.insert_or_assign(std::move(key), extent);
    }
    std::error_code stamp_error;
    file_size_ = end;
    file_time_ = support::native_fs::last_write_time(file_, stamp_error);
    if (stamp_error) {
        return;
    }
    entries_ = std::move(entries);
    loaded_ = entries_.size();
}

bool WorkspaceLoweredBodyStore::read_entry(
    const Extent extent, std::string& bytes, bool& replaced)
{
    replaced = false;
    std::error_code error;
    const auto size = support::native_fs::file_size(file_, error);
    const auto time = error ? std::filesystem::file_time_type { }
                            : support::native_fs::last_write_time(file_, error);
    if (error || size != file_size_ || time != file_time_) {
        replaced = true;
        return false;
    }
    auto input = support::native_fs::open_ifstream(file_, std::ios::binary);
    return input && input.seekg(static_cast<std::streamoff>(extent.offset))
        && read_bytes(input, extent.size, bytes);
}

WorkspaceLoweredBodyStore::~WorkspaceLoweredBodyStore()
{
    // An elaboration that ended before save() leaves no partial file.
    if (next_) {
        next_.reset();
        std::error_code error;
        support::native_fs::remove(next_file_, error);
    }
}

void WorkspaceLoweredBodyStore::discard(const std::string_view key)
{
    count("entry unreadable");
    if (dropped_keys_.empty() && warnings_ != nullptr) {
        warnings_->warning("FSIM-CACHE-0002",
            "discarded a corrupt lowered-body cache entry in '"
                + support::path_to_utf8(file_) + "'; its body is lowered again");
    }
    dropped_keys_.emplace(key);
    if (const auto found = entries_.find(key); found != entries_.end()) {
        entries_.erase(found);
    }
}

std::unique_ptr<elaboration::CachedBodyGroup> WorkspaceLoweredBodyStore::find(
    const std::string_view key)
{
    if (!enabled_) {
        return nullptr;
    }
    const auto stored = std::string { key } + '\x1c' + options_;
    const auto found = entries_.find(stored);
    if (found == entries_.end()) {
        return nullptr;
    }
    std::string bytes;
    bool replaced { };
    if (!read_entry(found->second, bytes, replaced)) {
        if (replaced) {
            // Another elaboration replaced the file: its entries are not
            // where the index says.
            count("missed file replaced");
            entries_.clear();
            return nullptr;
        }
        discard(stored);
        return nullptr;
    }
    // Its checksum, its units' checksums, then the group.
    std::string_view rest { bytes };
    std::uint64_t entry_sum { };
    if (!take_word(rest, entry_sum) || entry_sum != entry_checksum(stored, rest)) {
        discard(stored);
        return nullptr;
    }
    std::uint64_t units { };
    if (!take_word(rest, units)) {
        discard(stored);
        return nullptr;
    }
    for (std::uint64_t index { }; index < units; ++index) {
        std::string_view unit;
        std::string_view checksum;
        if (!take_text(rest, unit) || !take_text(rest, checksum)) {
            discard(stored);
            return nullptr;
        }
        if (checksum != unit_checksum(*project_, unit)) {
            count("missed unit changed");
            return nullptr;
        }
    }
    auto group = decode(rest);
    if (!group) {
        discard(stored);
        return nullptr;
    }
    used_keys_.insert(stored);
    return group;
}

void WorkspaceLoweredBodyStore::fill(elaboration::CachedBodyGroup group)
{
    if (!enabled_ || group.keys.empty()) {
        return;
    }
    auto key = (group.store_key.empty() ? group.keys.front().key : group.store_key) + '\x1c'
        + options_;
    if (added_keys_.contains(key)) {
        // Elaborated again in this build (a VPI-registered system call):
        // the next file has it.
        return;
    }
    const auto encoded = encode(group);
    if (encoded.empty()) {
        count("refused encoding");
        return;
    }
    // Its units' checksums ahead of the group (find checks them). A design
    // of objects has a checksum for each unit but the precompiled STD and
    // IEEE ones (the identity covers those); a unit without one is not
    // checked, so the group is not kept.
    std::string bytes;
    append_word(bytes, group.validity_units.size());
    for (const auto& unit : group.validity_units) {
        const auto checksum = unit_checksum(*project_, unit);
        if (checksum.empty() && !project_->unit_content_checksums.empty()
            && !workspace::standard_library_name(
                std::string_view { unit }.substr(0U, unit.find('\x1f')))) {
            count("refused unit without a checksum");
            return;
        }
        append_text(bytes, unit);
        append_text(bytes, checksum);
    }
    bytes += encoded;
    std::string entry;
    append_word(entry, entry_checksum(key, bytes));
    entry += bytes;
    if (!next_ && !open_next()) {
        return;
    }
    write_text(*next_, key);
    write_text(*next_, entry);
    entries_.erase(key);
    added_keys_.insert(std::move(key));
    ++added_;
}

bool WorkspaceLoweredBodyStore::same(const elaboration::CachedBodyGroup& left,
    const elaboration::CachedBodyGroup& right)
{
    return encode(left) == encode(right);
}

void WorkspaceLoweredBodyStore::count(const std::string_view outcome)
{
    const auto found = outcomes_.find(outcome);
    if (found != outcomes_.end()) {
        ++found->second;
    } else {
        outcomes_.emplace(std::string { outcome }, 1U);
    }
}

void WorkspaceLoweredBodyStore::save()
{
    if (saved_) {
        return;
    }
    saved_ = true;
    if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
        std::cerr << "fsim-profile: lowered-body-cache loaded=" << loaded_
                  << " added=" << added_;
        for (const auto& [outcome, times] : outcomes_) {
            std::cerr << " [" << outcome << "]=" << times;
        }
        std::cerr << '\n';
    }
    // A corrupt entry found is not kept: the file is written again.
    if (!enabled_ || (!next_ && (dropped_keys_.empty() || !open_next()))) {
        return;
    }
    std::error_code error;
    const auto drop = [&] {
        next_.reset();
        std::error_code remove_error;
        support::native_fs::remove(next_file_, remove_error);
    };
    // One elaboration at a time replaces the file, keeping what the file
    // holds now (another elaboration's groups included) but the groups
    // this one wrote again or found corrupt (audit F6).
    const compiler::detail::CacheDirectoryLock lock {
        file_.parent_path() / "lowered-bodies.lock", error, std::chrono::seconds { 10 } };
    if (!lock.held()) {
        count("not saved: cache locked");
        return drop();
    }
    bool written = true;
    {
        std::error_code size_error;
        const auto end = support::native_fs::file_size(file_, size_error);
        auto current = support::native_fs::open_ifstream(file_, std::ios::binary);
        std::string text(kMagic.size(), '\0');
        std::uint64_t size { };
        if (!size_error && end != 0U && current
            && current.read(text.data(), static_cast<std::streamsize>(text.size()))
            && text == kMagic && read_size(current, end, size)
            && read_bytes(current, size, text) && text == identity_) {
            std::string key;
            std::string payload;
            // Past the budget, only what this elaboration used is kept.
            const auto written_bytes = static_cast<std::uint64_t>(next_->tellp());
            const bool over_budget = end + written_bytes > kBudgetBytes;
            if (over_budget) {
                count("pruned to the entries used");
            }
            while (static_cast<std::uint64_t>(current.tellg()) < end) {
                if (!read_size(current, end, size) || !read_bytes(current, size, key)
                    || !read_size(current, end, size) || !read_bytes(current, size, payload)) {
                    break;
                }
                if (added_keys_.contains(key) || dropped_keys_.contains(key)
                    || (over_budget && !used_keys_.contains(key))) {
                    continue;
                }
                write_text(*next_, key);
                write_text(*next_, payload);
            }
        }
    }
    next_->close();
    written = written && !next_->fail();
    next_.reset();
    if (!written || !compiler::detail::atomic_replace_file(next_file_, file_, error)) {
        return drop();
    }
}

bool WorkspaceLoweredBodyStore::open_next()
{
    std::error_code error;
    support::native_fs::create_directories(file_.parent_path(), error);
    next_ = std::make_unique<std::ofstream>(support::native_fs::open_ofstream(
        next_file_, std::ios::binary | std::ios::out | std::ios::trunc));
    if (!*next_) {
        next_.reset();
        return false;
    }
    next_->write(kMagic.data(), static_cast<std::streamsize>(kMagic.size()));
    write_text(*next_, identity_);
    return true;
}

} // namespace fsim::app
