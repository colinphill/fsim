// SPDX-License-Identifier: Apache-2.0
#include "fsim/artifact/container.hpp"

#include "container_format.hpp"

#include "fsim/compiler/cache_support.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/payload_checksum.hpp"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <map>
#include <memory>
#include <streambuf>
#include <utility>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fsim::artifact {
namespace {

namespace format = container_format;

// A file this size or smaller is read whole when it is opened (most
// objects); a larger one reads its index, then each chunk when asked.
constexpr std::uint64_t kWholeFileBytes = 1024U * 1024U;

std::atomic_uint64_t temporary_sequence { 0U };

std::filesystem::path temporary_path(const std::filesystem::path& destination)
{
#if defined(_WIN32)
    const auto process = static_cast<long long>(_getpid());
#else
    const auto process = static_cast<long long>(::getpid());
#endif
    const auto sequence = temporary_sequence.fetch_add(1U, std::memory_order_relaxed);
    return destination.parent_path()
        / ("." + support::path_to_utf8(destination.filename()) + ".tmp-"
            + std::to_string(process) + "-" + std::to_string(sequence));
}

std::string context_for(const std::filesystem::path& path)
{
    return "artifact '" + support::path_to_utf8(path) + "'";
}

} // namespace

struct ContainerReader::State {
    std::string context;
    std::uint64_t file_size {};
    // The whole file (small files), else empty and `file` is read.
    std::string bytes;
    std::ifstream file;
    // Positioned reads of `file` from several threads.
    std::mutex mutex;
    format::Index index;

    // `length` bytes at `offset` (bounds checked at index decode).
    [[nodiscard]] bool read_at(const std::uint64_t offset, const std::uint64_t length,
        std::string& out)
    {
        if (!bytes.empty()) {
            if (offset > bytes.size() || length > bytes.size() - offset) {
                return false;
            }
            out.assign(bytes, static_cast<std::size_t>(offset),
                static_cast<std::size_t>(length));
            return true;
        }
        out.resize(static_cast<std::size_t>(length));
        const std::scoped_lock lock { mutex };
        file.clear();
        file.seekg(static_cast<std::streamoff>(offset));
        file.read(out.data(), static_cast<std::streamsize>(length));
        return static_cast<std::uint64_t>(file.gcount()) == length;
    }

    [[nodiscard]] const format::Payload* payload(const std::string_view name) const
    {
        const auto found = std::ranges::lower_bound(index.payloads, name, { },
            [](const format::Payload& payload) -> std::string_view { return payload.name; });
        return found != index.payloads.end() && found->name == name ? &*found : nullptr;
    }
};

namespace {

class ChunkStreamBuffer final : public std::streambuf {
public:
    ChunkStreamBuffer(ContainerReader::State& state, const format::Payload& payload)
        : state_ { state }
        , payload_ { payload }
    {
    }

protected:
    int_type underflow() override
    {
        while (gptr() == egptr()) {
            if (next_ >= payload_.extents.size()) {
                return traits_type::eof();
            }
            const auto& extent = payload_.extents[next_++];
            if (!state_.read_at(extent.offset, extent.length, buffer_)) {
                next_ = payload_.extents.size();
                return traits_type::eof();
            }
            setg(buffer_.data(), buffer_.data(), buffer_.data() + buffer_.size());
        }
        return traits_type::to_int_type(*gptr());
    }

private:
    ContainerReader::State& state_;
    const format::Payload& payload_;
    std::size_t next_ {};
    std::string buffer_;
};

} // namespace

ContainerReader::ContainerReader(std::filesystem::path path, std::unique_ptr<State> state)
    : path_(std::move(path))
    , state_(std::move(state))
{
}

ContainerReader::ContainerReader(ContainerReader&&) noexcept = default;
ContainerReader& ContainerReader::operator=(ContainerReader&&) noexcept = default;
ContainerReader::~ContainerReader() = default;

std::optional<ContainerReader> ContainerReader::open(
    const std::filesystem::path& path, const std::string_view kind, std::string& error)
{
    auto state = std::make_unique<State>();
    state->context = context_for(path);
    state->file = support::native_fs::open_ifstream(path, std::ios::binary);
    if (!state->file) {
        error = state->context + ": cannot open";
        return std::nullopt;
    }
    state->file.seekg(0, std::ios::end);
    const auto end = state->file.tellg();
    if (end < 0) {
        error = state->context + ": cannot read";
        return std::nullopt;
    }
    state->file_size = static_cast<std::uint64_t>(end);
    state->file.seekg(0, std::ios::beg);
    const auto read = [&](const std::uint64_t offset, const std::uint64_t length,
                          std::string& out) {
        out.resize(static_cast<std::size_t>(length));
        state->file.clear();
        state->file.seekg(static_cast<std::streamoff>(offset));
        state->file.read(out.data(), static_cast<std::streamsize>(length));
        return static_cast<std::uint64_t>(state->file.gcount()) == length;
    };
    std::string header;
    if (state->file_size < format::kHeaderBytes || !read(0U, format::kHeaderBytes, header)) {
        error = state->context + " is not an fsim artifact";
        return std::nullopt;
    }
    const auto schema = format::header_schema(header);
    if (!schema) {
        error = state->context + " is not an fsim artifact";
        return std::nullopt;
    }
    if (*schema != format::kSchema) {
        error = state->context + " has container schema " + std::to_string(*schema)
            + "; this fsim reads schema " + std::to_string(format::kSchema)
            + ". Regenerate the artifact";
        return std::nullopt;
    }
    if (state->file_size < format::kHeaderBytes + format::kFooterBytes) {
        error = state->context + ": container is truncated";
        return std::nullopt;
    }
    if (state->file_size <= kWholeFileBytes) {
        // One read; the file closes now.
        if (!read(0U, state->file_size, state->bytes)) {
            error = state->context + ": cannot read";
            return std::nullopt;
        }
        state->file.close();
    }
    std::string footer_bytes;
    if (!state->read_at(state->file_size - format::kFooterBytes, format::kFooterBytes,
            footer_bytes)) {
        error = state->context + ": cannot read";
        return std::nullopt;
    }
    const auto footer = format::decode_footer(footer_bytes);
    // (Compared by subtraction: a crafted footer cannot wrap the sum.)
    if (!footer || footer->index_offset < format::kHeaderBytes
        || footer->index_size > format::kMaximumIndexBytes
        || footer->index_offset > state->file_size - format::kFooterBytes
        || footer->index_size
            != state->file_size - format::kFooterBytes - footer->index_offset) {
        error = state->context + ": container index is damaged";
        return std::nullopt;
    }
    std::string index_bytes;
    if (!state->read_at(footer->index_offset, footer->index_size, index_bytes)
        || support::Xxh64::digest(index_bytes) != footer->index_checksum) {
        error = state->context + ": container index is damaged";
        return std::nullopt;
    }
    auto index = format::decode_index(index_bytes, footer->index_offset);
    if (!index) {
        error = state->context + ": container index is damaged";
        return std::nullopt;
    }
    state->index = std::move(*index);
    ContainerReader reader { path, std::move(state) };
    const auto stored = reader.meta("kind", error);
    if (!stored)
        return std::nullopt;
    if (!kind.empty() && *stored != kind) {
        error = reader.state_->context + " is a '" + *stored + "' artifact, not '"
            + std::string { kind } + "'";
        return std::nullopt;
    }
    return reader;
}

std::optional<std::string> ContainerReader::read_kind(
    const std::filesystem::path& path, std::string& error)
{
    auto reader = open(path, { }, error);
    return reader ? reader->meta("kind", error) : std::nullopt;
}

std::optional<std::vector<std::pair<std::string, std::string>>> ContainerReader::meta_entries(
    std::string& /*error*/)
{
    return state_->index.meta;
}

std::optional<std::string> ContainerReader::meta(const std::string_view key, std::string& error)
{
    const auto& meta = state_->index.meta;
    const auto found = std::ranges::lower_bound(meta, key, { },
        [](const auto& entry) -> std::string_view { return entry.first; });
    if (found == meta.end() || found->first != key) {
        error = state_->context + " has no '" + std::string { key } + "' property";
        return std::nullopt;
    }
    return found->second;
}

std::optional<std::vector<ContainerEntry>> ContainerReader::entries(std::string& /*error*/)
{
    std::vector<ContainerEntry> result;
    result.reserve(state_->index.payloads.size());
    for (const auto& payload : state_->index.payloads) {
        result.push_back({ payload.name, payload.size, payload.checksum,
            payload.extents.size() });
    }
    return result;
}

std::optional<ContainerEntry> ContainerReader::entry(const std::string_view name, std::string& error)
{
    error.clear();
    const auto* payload = state_->payload(name);
    if (payload == nullptr) {
        return std::nullopt;
    }
    return ContainerEntry { payload->name, payload->size, payload->checksum,
        payload->extents.size() };
}

bool ContainerReader::read_chunks(const std::string_view name,
    const std::function<bool(std::string_view)>& consume, std::string& error)
{
    const auto* payload = state_->payload(name);
    if (payload == nullptr) {
        error = state_->context + " has no payload '" + std::string { name } + "'";
        return false;
    }
    support::PayloadChecksumVerifier verifier { payload->checksum };
    std::string chunk;
    std::uint64_t total = 0U;
    for (const auto& extent : payload->extents) {
        if (extent.length > payload->size - total) {
            error = state_->context + ": payload '" + std::string { name }
                + "' has a damaged chunk sequence";
            return false;
        }
        total += extent.length;
        std::string_view bytes;
        if (!state_->bytes.empty()) {
            bytes = std::string_view { state_->bytes }.substr(
                static_cast<std::size_t>(extent.offset), static_cast<std::size_t>(extent.length));
        } else {
            if (!state_->read_at(extent.offset, extent.length, chunk)) {
                error = state_->context + ": payload '" + std::string { name }
                    + "' has a damaged chunk sequence";
                return false;
            }
            bytes = chunk;
        }
        verifier.update(bytes);
        if (!consume(bytes))
            return false;
    }
    if (total != payload->size || !verifier.matches()) {
        error = state_->context + ": payload '" + std::string { name }
            + "' fails its checksum";
        return false;
    }
    return true;
}

std::unique_ptr<std::streambuf> ContainerReader::open_chunks(
    const std::string_view name, std::string& error)
{
    error.clear();
    const auto* payload = state_->payload(name);
    if (payload == nullptr) {
        error = state_->context + ": cannot read payload '" + std::string { name } + "'";
        return nullptr;
    }
    return std::make_unique<ChunkStreamBuffer>(*state_, *payload);
}

std::optional<std::string> ContainerReader::read(
    const std::string_view name, const std::uint64_t maximum_bytes, std::string& error)
{
    const auto* payload = state_->payload(name);
    if (payload == nullptr) {
        error = state_->context + " has no payload '" + std::string { name } + "'";
        return std::nullopt;
    }
    if (payload->size > maximum_bytes) {
        error = state_->context + ": payload '" + std::string { name }
            + "' exceeds its size limit";
        return std::nullopt;
    }
    std::string bytes;
    bytes.reserve(static_cast<std::size_t>(payload->size));
    if (!read_chunks(name, [&](const std::string_view chunk) {
            bytes.append(chunk);
            return true;
        }, error))
        return std::nullopt;
    return bytes;
}

struct ContainerWriter::State {
    std::string context;
    std::ofstream file;
    std::uint64_t offset {};
    std::mutex mutex;
    std::map<std::string, std::string, std::less<>> meta;
    // Chunks written so far by payload name, and the payloads put_entry
    // finished.
    std::map<std::string, std::vector<format::Extent>, std::less<>> chunks;
    std::map<std::string, format::Payload, std::less<>> payloads;
    bool failed {};
};

class ContainerWriter::ChunkBuffer final : public std::streambuf {
public:
    ChunkBuffer(ContainerWriter& writer, std::string_view name, std::string& error)
        : writer_(writer)
        , name_(name)
        , error_(error)
    {
        buffer_.resize(kContainerWriteChunkBytes);
        setp(buffer_.data(), buffer_.data() + buffer_.size());
    }

    [[nodiscard]] bool finish(ContainerEntry* const stored = nullptr)
    {
        if (failed_ || !flush_chunk())
            return false;
        ContainerEntry entry { name_, total_, support::payload_checksum(checksum_), ordinal_ };
        if (!writer_.put_entry(entry, error_))
            return false;
        if (stored != nullptr)
            *stored = std::move(entry);
        return true;
    }

protected:
    int_type overflow(const int_type character) override
    {
        if (!flush_chunk())
            return traits_type::eof();
        if (!traits_type::eq_int_type(character, traits_type::eof())) {
            *pptr() = traits_type::to_char_type(character);
            pbump(1);
        }
        return traits_type::not_eof(character);
    }

    int sync() override { return 0; }

private:
    [[nodiscard]] bool flush_chunk()
    {
        const auto size = static_cast<std::size_t>(pptr() - pbase());
        if (failed_)
            return false;
        if (size == 0U)
            return true;
        const std::string_view bytes { pbase(), size };
        checksum_.update(bytes);
        if (!writer_.put_chunk(name_, ordinal_, bytes, error_)) {
            failed_ = true;
            return false;
        }
        ++ordinal_;
        total_ += size;
        setp(buffer_.data(), buffer_.data() + buffer_.size());
        return true;
    }

    ContainerWriter& writer_;
    std::string name_;
    std::string& error_;
    std::string buffer_;
    support::Xxh64 checksum_;
    std::uint64_t ordinal_ {};
    std::uint64_t total_ {};
    bool failed_ {};
};

ContainerWriter::ContainerWriter(std::filesystem::path destination,
    std::filesystem::path temporary, std::unique_ptr<State> state)
    : destination_(std::move(destination))
    , temporary_(std::move(temporary))
    , state_(std::move(state))
{
}

ContainerWriter::ContainerWriter(ContainerWriter&& other) noexcept
    : destination_(std::move(other.destination_))
    , temporary_(std::move(other.temporary_))
    , state_(std::move(other.state_))
    , published_(std::exchange(other.published_, true))
{
}

ContainerWriter::~ContainerWriter()
{
    if (published_ || temporary_.empty())
        return;
    if (state_) {
        state_->file.close();
    }
    std::error_code code;
    support::native_fs::remove(temporary_, code);
}

std::optional<ContainerWriter> ContainerWriter::create(
    const std::filesystem::path& destination, const std::string_view kind,
    const ContainerPages /*pages*/, std::string& error)
{
    auto temporary = temporary_path(destination);
    auto state = std::make_unique<State>();
    state->context = context_for(destination);
    // The temporary file is private until the rename, so its writes need not
    // be durable before it.
    state->file = support::native_fs::open_ofstream(
        temporary, std::ios::binary | std::ios::trunc);
    if (!state->file) {
        error = state->context + ": cannot create its temporary file";
        return std::nullopt;
    }
    const auto header = format::encode_header();
    state->file.write(header.data(), static_cast<std::streamsize>(header.size()));
    state->offset = header.size();
    ContainerWriter writer { destination, std::move(temporary), std::move(state) };
    if (!writer.state_->file) {
        error = writer.state_->context + ": cannot write";
        return std::nullopt;
    }
    if (!writer.meta("kind", kind, error))
        return std::nullopt;
    return writer;
}

bool ContainerWriter::meta(const std::string_view key, const std::string_view value,
    std::string& /*error*/)
{
    const std::scoped_lock lock { state_->mutex };
    state_->meta.insert_or_assign(std::string { key }, std::string { value });
    return true;
}

bool ContainerWriter::put_chunk(const std::string_view name, const std::uint64_t ordinal,
    const std::string_view bytes, std::string& error)
{
    const std::scoped_lock lock { state_->mutex };
    auto& chunks = state_->chunks[std::string { name }];
    if (state_->failed || ordinal != chunks.size()) {
        error = state_->context + ": payload '" + std::string { name }
            + "' has a damaged chunk sequence";
        return false;
    }
    state_->file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!state_->file) {
        state_->failed = true;
        error = state_->context + ": cannot write payload '" + std::string { name } + "'";
        return false;
    }
    chunks.push_back({ state_->offset, bytes.size() });
    state_->offset += bytes.size();
    return true;
}

bool ContainerWriter::put_entry(const ContainerEntry& entry, std::string& error)
{
    const std::scoped_lock lock { state_->mutex };
    if (state_->payloads.contains(entry.name)) {
        error = state_->context + ": payload '" + entry.name + "' is written twice";
        return false;
    }
    auto chunks = state_->chunks.extract(entry.name);
    format::Payload payload { entry.name, entry.size, entry.checksum,
        chunks ? std::move(chunks.mapped()) : std::vector<format::Extent> { } };
    if (payload.extents.size() != entry.chunks) {
        error = state_->context + ": payload '" + entry.name
            + "' has a damaged chunk sequence";
        return false;
    }
    state_->payloads.emplace(entry.name, std::move(payload));
    return true;
}

bool ContainerWriter::put(const std::string_view name, const std::string_view bytes,
    std::string& error)
{
    std::uint64_t ordinal = 0U;
    for (std::size_t offset = 0U; offset < bytes.size(); offset += kContainerChunkBytes) {
        if (!put_chunk(name, ordinal++, bytes.substr(offset, kContainerChunkBytes), error))
            return false;
    }
    return put_entry({ std::string { name }, bytes.size(), support::payload_checksum(bytes),
                         ordinal },
        error);
}

bool ContainerWriter::put_stream(const std::string_view name,
    const std::function<bool(std::ostream&)>& produce, std::string& error)
{
    ContainerEntry stored;
    return put_stream(name, produce, stored, error);
}

bool ContainerWriter::put_stream(const std::string_view name,
    const std::function<bool(std::ostream&)>& produce, ContainerEntry& stored,
    std::string& error)
{
    ChunkBuffer buffer { *this, name, error };
    std::ostream stream { &buffer };
    if (!produce(stream))
        return false;
    stream.flush();
    if (!stream) {
        if (error.empty())
            error = state_->context + ": cannot write payload '" + std::string { name } + "'";
        return false;
    }
    return buffer.finish(&stored);
}

bool ContainerWriter::publish(std::string& error)
{
    if (published_) {
        error = state_->context + " is already published";
        return false;
    }
    {
        const std::scoped_lock lock { state_->mutex };
        // The index lists meta properties and payloads by name, so its bytes
        // do not depend on the order they were written in.
        format::Index index;
        index.meta.assign(state_->meta.begin(), state_->meta.end());
        index.payloads.reserve(state_->payloads.size());
        for (auto& [name, payload] : state_->payloads) {
            index.payloads.push_back(std::move(payload));
        }
        const auto index_bytes = format::encode_index(index);
        const auto footer = format::encode_footer({ state_->offset, index_bytes.size(),
            support::Xxh64::digest(index_bytes) });
        state_->file.write(index_bytes.data(), static_cast<std::streamsize>(index_bytes.size()));
        state_->file.write(footer.data(), static_cast<std::streamsize>(footer.size()));
        state_->file.close();
        if (state_->failed || !state_->file) {
            error = state_->context + ": cannot write";
            return false;
        }
    }
    std::error_code code;
    if (!compiler::detail::atomic_replace_file(temporary_, destination_, code)) {
        error = state_->context + ": cannot publish: " + code.message();
        return false;
    }
    published_ = true;
    return true;
}

} // namespace fsim::artifact
