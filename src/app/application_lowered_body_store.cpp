// SPDX-License-Identifier: Apache-2.0
#include "application_lowered_body_store.hpp"

#include "application_design_artifact_codec_internal.hpp"
#include "application_elaborator.hpp"
#include "fsim/platform/dynamic_library.hpp"
#include "fsim/support/sha256.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <system_error>
#include <utility>

namespace fsim::app {

namespace {

    constexpr std::string_view kMagic { "fsim lowered bodies v1\n" };

    // The build that lowers: the elaborator, the elaborated-design model
    // and this layer (its codec), by file, size and time.
    [[nodiscard]] std::string build_identity()
    {
        std::string identity;
        const auto add = [&](const void* address) {
            const auto path = platform::DynamicLibrary::module_path(address);
            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            const auto time = std::filesystem::last_write_time(path, error);
            identity += path.string();
            identity += ';';
            identity += std::to_string(error ? 0U : size);
            identity += ';';
            identity += std::to_string(
                error ? 0 : time.time_since_epoch().count());
            identity += '\n';
        };
        add(reinterpret_cast<const void*>(elaborator().elaborate));
        add(reinterpret_cast<const void*>(
            &elaboration::detail::LoweredBodyStoreScope::current));
        add(reinterpret_cast<const void*>(&build_identity));
        return identity;
    }

    // The content the design is linked from: every object's and mapped
    // library's digests.
    [[nodiscard]] std::string content_identity(const CheckedProject& project)
    {
        std::string text;
        for (const auto& object : project.objects) {
            text += object.library + ';' + object.metadata_digest + ';'
                + object.compilation_digest;
            for (const auto& unit : object.unit_checksums) {
                text += ';' + unit;
            }
            text += '\n';
        }
        // A design built from sources: every root and what it includes.
        for (const auto* sources :
            { &project.hdl_sources, &project.systemc_sources,
                &project.standard_sources }) {
            for (const auto& source : *sources) {
                text += source.path.generic_string() + ';' + source.language + ';'
                    + source.standard + ';' + source.content_digest;
                for (const auto& dependency : source.dependencies) {
                    text += ';' + dependency.content_digest;
                }
                text += '\n';
            }
        }
        for (const auto& mapped : project.mapped_libraries) {
            text += mapped.library + ';' + mapped.metadata_digest;
            for (const auto& unit : mapped.unit_checksums) {
                text += ';' + unit;
            }
            text += '\n';
        }
        return text;
    }

    void write_text(std::ostream& output, const std::string_view text)
    {
        const auto size = static_cast<std::uint64_t>(text.size());
        output.write(reinterpret_cast<const char*>(&size), sizeof size);
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
    }

    [[nodiscard]] bool read_view(std::string_view& input, std::string_view& text)
    {
        std::uint64_t size { };
        if (input.size() < sizeof size) {
            return false;
        }
        std::memcpy(&size, input.data(), sizeof size);
        input.remove_prefix(sizeof size);
        if (input.size() < size) {
            return false;
        }
        text = input.substr(0U, size);
        input.remove_prefix(size);
        return true;
    }

    [[nodiscard]] bool read_text(std::string_view& input, std::string& text)
    {
        std::uint64_t size { };
        if (input.size() < sizeof size) {
            return false;
        }
        std::memcpy(&size, input.data(), sizeof size);
        input.remove_prefix(sizeof size);
        if (input.size() < size) {
            return false;
        }
        text.assign(input.substr(0U, size));
        input.remove_prefix(size);
        return true;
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
        if (!writer.complete()) {
            return { };
        }
        return std::move(writer).finish();
    }

    [[nodiscard]] std::shared_ptr<const elaboration::CachedBodyGroup> decode(
        const std::string_view bytes)
    {
        auto group = std::make_shared<elaboration::CachedBodyGroup>();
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
                       elaboration::CachedBodyReference::Kind::made_member)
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
        if (reader.remaining() != 0U || group->programs.size() != group->records.size()) {
            return nullptr;
        }
        return group;
    }

} // namespace

WorkspaceLoweredBodyStore::WorkspaceLoweredBodyStore(
    std::filesystem::path cache_directory, const CheckedProject& project)
    : file_ { std::move(cache_directory) / "lowered-bodies.fsimcache" }
    , identity_ { build_identity() + content_identity(project) }
{
    std::ifstream input { file_, std::ios::binary };
    if (!input) {
        return;
    }
    // Entries are views of the file's bytes, read once.
    file_bytes_.assign(std::istreambuf_iterator<char> { input },
        std::istreambuf_iterator<char> { });
    std::string_view rest { file_bytes_ };
    std::string identity;
    if (!rest.starts_with(kMagic)) {
        file_bytes_.clear();
        return;
    }
    rest.remove_prefix(kMagic.size());
    if (!read_text(rest, identity) || identity != identity_) {
        file_bytes_.clear();
        return;
    }
    std::map<std::string, std::string_view, std::less<>> entries;
    while (!rest.empty()) {
        std::string key;
        std::string_view payload;
        if (!read_text(rest, key) || !read_view(rest, payload)) {
            file_bytes_.clear();
            return;
        }
        entries.insert_or_assign(std::move(key), payload);
    }
    entries_ = std::move(entries);
    loaded_ = entries_.size();
}

WorkspaceLoweredBodyStore::~WorkspaceLoweredBodyStore() = default;

std::shared_ptr<const elaboration::CachedBodyGroup> WorkspaceLoweredBodyStore::find(
    const std::string_view key)
{
    const auto found = entries_.find(key);
    if (found == entries_.end()) {
        return nullptr;
    }
    auto group = decode(found->second);
    if (!group) {
        count("entry unreadable");
        entries_.erase(found);
        return nullptr;
    }
    return group;
}

void WorkspaceLoweredBodyStore::fill(elaboration::CachedBodyGroup group)
{
    if (group.keys.empty()) {
        return;
    }
    auto bytes = encode(group);
    if (bytes.empty()) {
        count("refused encoding");
        return;
    }
    auto key = group.keys.front().key;
    auto& owned = added_bytes_[key];
    owned = std::move(bytes);
    entries_.insert_or_assign(std::move(key), std::string_view { owned });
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
    if (added_ == 0U) {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(file_.parent_path(), error);
    auto temporary = file_;
    temporary += ".tmp";
    {
        std::ofstream output { temporary, std::ios::binary | std::ios::trunc };
        if (!output) {
            return;
        }
        output.write(kMagic.data(), static_cast<std::streamsize>(kMagic.size()));
        write_text(output, identity_);
        for (const auto& [key, payload] : entries_) {
            write_text(output, key);
            write_text(output, payload);
        }
        if (!output) {
            output.close();
            std::filesystem::remove(temporary, error);
            return;
        }
    }
    std::filesystem::rename(temporary, file_, error);
    if (error) {
        std::filesystem::remove(temporary, error);
    }
}

} // namespace fsim::app
