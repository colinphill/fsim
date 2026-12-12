// SPDX-License-Identifier: Apache-2.0
#include "simir_internal.hpp"
#include "simir_operation_list_sharing.hpp"

#include <cstdlib>
#include <cstdio>
#include <array>
#include <atomic>
#include <mutex>
#include <utility>

namespace fsim::runtime::simir {

namespace {

std::uint64_t next_operation_list_access_revision() noexcept
{
    static std::atomic_uint64_t next { 1U };
    auto candidate = next.load(std::memory_order_relaxed);
    for (;;) {
        if (candidate == std::numeric_limits<std::uint64_t>::max()) {
            return candidate;
        }
        if (next.compare_exchange_weak(candidate, candidate + 1U,
                std::memory_order_relaxed, std::memory_order_relaxed)) {
            return candidate;
        }
    }
}

/// One shard of the intern pool: an open-addressed table of (hash, string)
/// entries. Each string is hashed once per lookup, keys are the pooled
/// strings themselves (no copies), and growth reuses the stored hashes.
struct InternedStringBucket {
    struct Entry {
        std::size_t hash { };
        std::weak_ptr<const std::string> value;
        bool used { };
    };
    std::mutex mutex;
    std::vector<Entry> entries;
    std::size_t used { };

    [[nodiscard]] std::shared_ptr<const std::string> find(
        const std::size_t hash, const std::string_view value) const
    {
        if (entries.empty()) {
            return { };
        }
        const auto mask = entries.size() - 1U;
        for (auto at = hash & mask;; at = (at + 1U) & mask) {
            const auto& entry = entries[at];
            if (!entry.used) {
                return { };
            }
            if (entry.hash == hash) {
                if (auto existing = entry.value.lock();
                    existing && *existing == value) {
                    return existing;
                }
            }
        }
    }

    void insert(const std::size_t hash,
        const std::shared_ptr<const std::string>& value)
    {
        if (2U * (used + 1U) > entries.size()) {
            // Rebuild without the strings no one holds any more, doubling
            // when live strings still fill half the table.
            std::vector<Entry> live;
            live.reserve(used);
            for (auto& entry : entries) {
                if (entry.used && !entry.value.expired()) {
                    live.push_back(std::move(entry));
                }
            }
            auto size = std::max<std::size_t>(entries.size(), 64U);
            while (2U * (live.size() + 1U) > size / 2U) {
                size *= 2U;
            }
            entries.assign(size, Entry { });
            used = 0U;
            for (auto& entry : live) {
                place(std::move(entry));
            }
        }
        place(Entry { hash, value, true });
    }

    void place(Entry entry)
    {
        const auto mask = entries.size() - 1U;
        auto at = entry.hash & mask;
        while (entries[at].used) {
            at = (at + 1U) & mask;
        }
        entries[at] = std::move(entry);
        ++used;
    }
};

std::array<InternedStringBucket, 64>& interned_string_buckets()
{
    // Never destroyed: tearing the pool down at exit only frees memory, and
    // interned strings may outlive static destruction order.
    static auto* const buckets = new std::array<InternedStringBucket, 64>;
    return *buckets;
}

} // namespace

void signal_slot_unresolved(const SignalSlot slot)
{
    std::fprintf(stderr,
        "fsim internal error: signal slot %u of a contextual body reached a "
        "consumer without a binding (REPLAN R3)\n",
        static_cast<unsigned>(slot.index));
    std::abort();
}

void container_slot_unresolved(const ContainerSlot slot)
{
    std::fprintf(stderr,
        "fsim internal error: container slot %u of a contextual body reached "
        "a consumer without a binding (REPLAN R4)\n",
        static_cast<unsigned>(slot.index));
    std::abort();
}

ExecutionPoint::ExecutionPoint(const ProcessId execution_process,
    const ProcessId source_process,
    const InstructionIndex execution_instruction,
    const ExecutionPointKind execution_kind, SourceLocation execution_source,
    std::string execution_scope, std::string execution_language_standard,
    std::string execution_compatibility_profile, std::string execution_callee,
    std::optional<ProcessId> execution_parent)
    : process(execution_process)
    , design_process(source_process)
    , instruction(execution_instruction)
    , kind(execution_kind)
    , source(std::move(execution_source))
    , scope(std::move(execution_scope))
    , language_standard(std::move(execution_language_standard))
    , compatibility_profile(std::move(execution_compatibility_profile))
    , callee(std::move(execution_callee))
    , parent_process(execution_parent)
{
}

ProcessExecutorProgramBinding::ProcessExecutorProgramBinding(
    const Process& registered_program,
    const Process& generated_program,
    const ProcessId executor_generated_process,
    std::shared_ptr<const ProcessSignalRemap> signal_remap)
    : registered_process_(registered_program.id)
    , registered_body_(registered_program.operations.body_identity())
    , registered_revision_(registered_program.operations.access_revision())
    , generated_process_(executor_generated_process)
    , generated_program_id_(generated_program.id)
    , generated_body_(generated_program.operations.body_identity())
    , generated_revision_(generated_program.operations.access_revision())
    , signal_remap_(std::move(signal_remap))
{
}

bool ProcessExecutorProgramBinding::matches_registered_program(
    const ProcessId process, const Process& program) const noexcept
{
    return valid() && process == registered_process_
        && program.id == registered_process_
        && program.operations.body_identity() == registered_body_
        && program.operations.access_revision() == registered_revision_;
}

bool ProcessExecutorProgramBinding::matches_forked_program(
    const ProcessId process, const Process& program) const noexcept
{
    if (!valid() || program.id != process
        || program.operations.body_identity() != registered_body_
        || program.operations.access_revision() != registered_revision_) {
        return false;
    }
    return true;
}

bool ProcessExecutorProgramBinding::same_execution_binding(
    const ProcessExecutorProgramBinding& other) const noexcept
{
    if (!valid() || !other.valid()
        || registered_process_ != other.registered_process_
        || registered_body_ != other.registered_body_
        || registered_revision_ != other.registered_revision_
        || generated_process_ != other.generated_process_
        || generated_program_id_ != other.generated_program_id_
        || generated_body_ != other.generated_body_
        || generated_revision_ != other.generated_revision_) {
        return false;
    }
    if (!signal_remap_) {
        return !other.signal_remap_ || other.signal_remap_->empty();
    }
    if (!other.signal_remap_) {
        return signal_remap_->empty();
    }
    return *signal_remap_ == *other.signal_remap_;
}

bool ProcessExecutorProgramBinding::valid() const noexcept
{
    constexpr auto invalid_revision
        = std::numeric_limits<std::uint64_t>::max();
    return registered_body_ != nullptr && generated_body_ != nullptr
        && registered_revision_ != 0U && generated_revision_ != 0U
        && registered_revision_ != invalid_revision
        && generated_revision_ != invalid_revision
        && generated_process_ == generated_program_id_;
}

std::shared_ptr<const std::string> InternedString::intern(
    const std::string_view value, std::string* const owned)
{
    if (value.empty()) {
        return { };
    }
    auto& buckets = interned_string_buckets();
    const auto hash = std::hash<std::string_view> { }(value);
    // The low bits pick the shard; the table probes from the rest.
    auto& bucket = buckets[hash % buckets.size()];
    const auto probe = hash / buckets.size();
    const std::lock_guard lock { bucket.mutex };
    if (auto existing = bucket.find(probe, value)) {
        return existing;
    }
    // Only a miss allocates; reuse the caller's string when it has one.
    auto result = owned != nullptr
        ? std::make_shared<const std::string>(std::move(*owned))
        : std::make_shared<const std::string>(value);
    bucket.insert(probe, result);
    return result;
}

std::shared_ptr<const std::string> InternedString::intern(std::string value)
{
    return intern(std::string_view { value }, &value);
}

InternedString::InternedString(std::string value)
    : value_(intern(std::move(value)))
{
}

InternedString::InternedString(const std::string_view value)
    : value_(intern(value, nullptr))
{
}

InternedString::InternedString(const char* const value)
    : InternedString(value == nullptr ? std::string { } : std::string { value })
{
}

InternedString& InternedString::operator=(std::string value)
{
    value_ = intern(std::move(value));
    return *this;
}

InternedString& InternedString::operator=(const std::string_view value)
{
    value_ = intern(value, nullptr);
    return *this;
}

InternedString& InternedString::operator=(const char* const value)
{
    return *this = value == nullptr ? std::string { } : std::string { value };
}

const std::string& InternedString::str() const noexcept
{
    static const std::string empty;
    return value_ ? *value_ : empty;
}

namespace {

template <typename Mapper>
void remap_program_signals(Operation& operation, Mapper&& mapper)
{
    // A slot operand is rebound per activation, never renamed
    // (rewrite_signal leaves it).
    const auto remap = [&](SignalRef& ref) {
        rewrite_signal(ref, [&](SignalId& signal) { signal = mapper(signal); });
    };
    visit_operation(
        [&](auto& value) {
            using Type = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Type, ReadSignal>) {
                remap(value.signal);
                if (value.clock) {
                    remap(*value.clock);
                }
                if (value.gate) {
                    remap(*value.gate);
                }
            } else if constexpr (
                std::is_same_v<Type, WriteBlocking>
                || std::is_same_v<Type, WriteUpdate>
                || std::is_same_v<Type, WriteProjected>
                || std::is_same_v<Type, WriteBlockingSlice>
                || std::is_same_v<Type, WriteUpdateSlice>
                || std::is_same_v<Type, WriteProjectedSlice>
                || std::is_same_v<Type, WriteUpdateDynamicPartSlice>) {
                remap(value.signal);
            }
        },
        operation);
}

template <typename Override>
const Override* find_override(
    const std::vector<Override>& overrides,
    const OperationList::size_type index) noexcept
{
    const auto found = std::ranges::lower_bound(
        overrides,
        static_cast<InstructionIndex>(index),
        { },
        &Override::instruction);
    return found != overrides.end() && found->instruction == index
        ? &*found
        : nullptr;
}

} // namespace

OperationList::OperationList()
    : storage_(std::make_shared<Storage>())
{
    advance_access_revision();
}

OperationList::OperationList(std::initializer_list<Operation> operations)
    : storage_(std::make_shared<Storage>(operations))
{
    advance_access_revision();
}

OperationList::OperationList(const Storage& operations)
    : storage_(std::make_shared<Storage>(operations))
{
    advance_access_revision();
}

OperationList::OperationList(Storage&& operations)
    : storage_(std::make_shared<Storage>(std::move(operations)))
{
    advance_access_revision();
}

OperationList& OperationList::operator=(
    std::initializer_list<Operation> operations)
{
    reset(Storage { operations });
    return *this;
}

OperationList& OperationList::operator=(const Storage& operations)
{
    reset(operations);
    return *this;
}

OperationList& OperationList::operator=(Storage&& operations)
{
    reset(std::move(operations));
    return *this;
}

struct OperationList::PendingBinding {
    std::vector<std::pair<SignalId, SignalId>> remap;
    std::vector<InstructionIndex> positions;
    mutable std::once_flag once;
    mutable std::vector<Operation> bound;

    /// The renamed operation at `index`, or null when the record renames
    /// none there.
    [[nodiscard]] const Operation* find(
        size_type index, const Storage& stored) const;
    void make(const Storage& stored) const;
};

std::span<const InstructionIndex> OperationList::pending_positions() const noexcept
{
    if (!pending_binding_) {
        return { };
    }
    return pending_binding_->positions;
}

const Operation& OperationList::unbound(const size_type index) const noexcept
{
    if ((operation_override_filter_
            & (UINT64_C(1) << (index & 63U))) != 0U) {
        if (const auto* override = find_override(
                operation_overrides(), index)) {
            return override->operation;
        }
    }
    return storage()[index];
}

SignalId OperationList::bound_signal(const SignalId canonical) const noexcept
{
    if (pending_binding_) {
        const auto& remap = pending_binding_->remap;
        const auto found = std::ranges::lower_bound(remap, canonical, { },
            &std::pair<SignalId, SignalId>::first);
        return found != remap.end() && found->first == canonical
            ? found->second
            : canonical;
    }
    return signal(canonical);
}

void OperationList::settle_pending_binding()
{
    if (!pending_binding_) {
        return;
    }
    const auto pending = std::move(pending_binding_);
    pending_binding_.reset();
    pending->make(storage());
    for (std::size_t at = 0U; at < pending->positions.size(); ++at) {
        replace(pending->positions[at], pending->bound[at]);
    }
}

const OperationList::Storage& OperationList::storage() const noexcept
{
    static const Storage empty;
    return storage_ ? *storage_ : empty;
}

const OperationList::OperationOverrideList&
OperationList::operation_overrides() const noexcept
{
    static const OperationOverrideList empty;
    return operation_overrides_ ? *operation_overrides_ : empty;
}

void OperationList::reset(Storage operations)
{
    storage_ = std::make_shared<Storage>(std::move(operations));
    debug_overrides_.clear();
    assert_overrides_.clear();
    container_object_overrides_.clear();
    operation_overrides_.reset();
    coverage_hit_overrides_.clear();
    debug_scope_overrides_.clear();
    operation_override_filter_ = 0;
    pending_binding_.reset();
    advance_access_revision();
}

void OperationList::advance_access_revision() noexcept
{
    access_revision_ = next_operation_list_access_revision();
}

OperationList::Storage& OperationList::mutable_storage()
{
    if (!storage_) {
        storage_ = std::make_shared<Storage>();
    }
    if (storage_.use_count() != 1
        || !debug_overrides_.empty() || !assert_overrides_.empty()
        || !container_object_overrides_.empty()
        || !operation_overrides().empty()
        || !coverage_hit_overrides_.empty()
        || !debug_scope_overrides_.empty() || pending_binding_) {
        Storage expanded;
        expanded.reserve(size());
        for (size_type index = 0; index < size(); ++index) {
            expanded.push_back(this->expanded(index));
        }
        reset(std::move(expanded));
    } else {
        advance_access_revision();
    }
    return *storage_;
}

bool OperationList::empty() const noexcept { return storage().empty(); }
OperationList::size_type OperationList::capacity() const noexcept { return storage().capacity(); }
OperationList::size_type OperationList::max_size() const noexcept { return storage().max_size(); }
const Operation& OperationList::operator[](const size_type index) const
{
    if ((operation_override_filter_
            & (UINT64_C(1) << (index & 63U))) != 0U) {
        if (const auto* override = find_override(
                operation_overrides(), index)) {
            return override->operation;
        }
        if (pending_binding_) {
            if (const auto* bound = pending_binding_->find(index, storage())) {
                return *bound;
            }
        }
    }
    return storage()[index];
}
Operation& OperationList::operator[](const size_type index) { return mutable_storage()[index]; }
const Operation& OperationList::at(const size_type index) const
{
    if (index >= size()) {
        throw std::out_of_range { "SimIR operation index is out of range" };
    }
    return (*this)[index];
}
Operation& OperationList::at(const size_type index) { return mutable_storage().at(index); }
const Operation& OperationList::front() const { return at(0); }
Operation& OperationList::front() { return mutable_storage().front(); }
const Operation& OperationList::back() const { return at(size() - 1U); }
Operation& OperationList::back() { return mutable_storage().back(); }
const Operation* OperationList::data() const noexcept { return storage().data(); }
Operation* OperationList::data() { return mutable_storage().data(); }
const void* OperationList::body_identity() const noexcept
{
    return storage_.get();
}

std::vector<std::pair<OperationList::size_type, Operation>>
OperationList::instance_operation_overrides() const
{
    std::vector<size_type> indices;
    indices.reserve(debug_overrides_.size() + assert_overrides_.size()
        + container_object_overrides_.size() + operation_overrides().size()
        + coverage_hit_overrides_.size());
    const auto add_overrides = [&indices](const auto& overrides) {
        for (const auto& override : overrides) {
            indices.push_back(override.instruction);
        }
    };
    add_overrides(debug_overrides_);
    add_overrides(assert_overrides_);
    add_overrides(container_object_overrides_);
    add_overrides(operation_overrides());
    add_overrides(coverage_hit_overrides_);
    for (const auto position : pending_positions()) {
        indices.push_back(position);
    }

    if (!debug_scope_overrides_.empty()) {
        for (size_type index = 0; index < size(); ++index) {
            const auto* const point = operation_get_if<DebugPoint>(&storage()[index]);
            if (point != nullptr && debug_scope(point->scope) != point->scope) {
                indices.push_back(index);
            }
        }
    }

    std::ranges::sort(indices);
    const auto unique_end = std::ranges::unique(indices).begin();
    indices.erase(unique_end, indices.end());

    std::vector<std::pair<size_type, Operation>> result;
    result.reserve(indices.size());
    for (const auto index : indices) {
        result.emplace_back(index, expanded(index));
    }
    return result;
}
OperationList::const_iterator OperationList::begin() const noexcept { return { this, 0U }; }
OperationList::const_iterator OperationList::end() const noexcept { return { this, size() }; }
OperationList::const_iterator OperationList::cbegin() const noexcept { return begin(); }
OperationList::const_iterator OperationList::cend() const noexcept { return end(); }
OperationList::iterator OperationList::begin() { return mutable_storage().begin(); }
OperationList::iterator OperationList::end() { return mutable_storage().end(); }
void OperationList::clear() { mutable_storage().clear(); }
void OperationList::reserve(const size_type capacity) { mutable_storage().reserve(capacity); }
void OperationList::shrink_to_fit()
{
    // Below an eighth of slack the copy costs more than it frees.
    if (storage_ && storage_.use_count() == 1
        && storage_->capacity() - storage_->size() > storage_->size() / 8U) {
        storage_->shrink_to_fit();
    }
}
void OperationList::resize(const size_type size) { mutable_storage().resize(size); }
void OperationList::push_back(const Operation& operation) { mutable_storage().push_back(operation); }
void OperationList::push_back(Operation&& operation) { mutable_storage().push_back(std::move(operation)); }

void OperationList::replace(const size_type index, Operation operation)
{
    if (index >= size()) {
        throw std::out_of_range { "SimIR operation index is out of range" };
    }
    settle_pending_binding();
    auto* overrides = operation_overrides_.get();
    std::shared_ptr<OperationOverrideList> detached;
    if (!operation_overrides_ || operation_overrides_.use_count() > 1) {
        detached = operation_overrides_
            ? std::make_shared<OperationOverrideList>(
                  *operation_overrides_)
            : std::make_shared<OperationOverrideList>();
        overrides = detached.get();
    }
    const auto found = std::ranges::lower_bound(
        *overrides,
        static_cast<InstructionIndex>(index),
        { },
        &OperationOverride::instruction);
    if (found != overrides->end()
        && found->instruction == index) {
        found->operation = std::move(operation);
    } else {
        overrides->insert(found,
            { static_cast<InstructionIndex>(index),
                std::move(operation) });
    }
    if (detached) {
        operation_overrides_ = std::move(detached);
    }
    operation_override_filter_
        |= UINT64_C(1) << (index & 63U);
    advance_access_revision();
}

void OperationList::replace_sorted(
    std::vector<std::pair<size_type, Operation>> operations)
{
    if (operations.empty()) {
        return;
    }
    if ((operation_overrides_ && !operation_overrides_->empty())
        || pending_binding_) {
        for (auto& [index, operation] : operations) {
            replace(index, std::move(operation));
        }
        return;
    }
    auto overrides = std::make_shared<OperationOverrideList>();
    overrides->reserve(operations.size());
    auto filter = operation_override_filter_;
    for (auto& [index, operation] : operations) {
        if (index >= size()) {
            throw std::out_of_range { "SimIR operation index is out of range" };
        }
        if (!overrides->empty() && index <= overrides->back().instruction) {
            throw std::invalid_argument { "SimIR operation overrides are not sorted" };
        }
        overrides->push_back({ static_cast<InstructionIndex>(index),
            std::move(operation) });
        filter |= UINT64_C(1) << (index & 63U);
    }
    operation_overrides_ = std::move(overrides);
    operation_override_filter_ = filter;
    advance_access_revision();
}

SignalId OperationList::signal(const SignalId canonical) const noexcept
{
    return canonical;
}

const DebugPoint& OperationList::debug_point(
    const size_type index, const DebugPoint& canonical) const noexcept
{
    if (const auto* override = find_override(debug_overrides_, index)) {
        return override->point;
    }
    return canonical;
}

const InternedString& OperationList::debug_scope(
    const InternedString& canonical) const noexcept
{
    const auto found = std::ranges::find(
        debug_scope_overrides_, canonical,
        &DebugScopeOverride::canonical);
    return found == debug_scope_overrides_.end()
        ? canonical
        : found->instance;
}

Assert OperationList::assertion(
    const size_type index, const Assert& canonical) const
{
    auto result = canonical;
    if (const auto* override = find_override(assert_overrides_, index)) {
        result.message = override->message;
        result.source = override->source;
    }
    return result;
}

ContainerObjectId OperationList::container_object(
    const size_type index, const ContainerObjectId canonical) const noexcept
{
    if (const auto* override = find_override(
            container_object_overrides_, index)) {
        return override->object;
    }
    return canonical;
}

::fsim::runtime::CodeCoverageCounterId OperationList::code_coverage_counter(
    const size_type index,
    const ::fsim::runtime::CodeCoverageCounterId canonical) const noexcept
{
    if ((operation_override_filter_
            & (UINT64_C(1) << (index & 63U))) != 0U
        && find_override(operation_overrides(), index) != nullptr) {
        return canonical;
    }
    if (const auto* override = find_override(
            coverage_hit_overrides_, index)) {
        return override->counter;
    }
    return canonical;
}

void OperationList::apply_instance_fields(
    Operation& operation, const size_type index) const
{
    remap_program_signals(operation,
        [&](const SignalId canonical) { return signal(canonical); });
    if (auto* point = operation_get_if<DebugPoint>(&operation)) {
        *point = debug_point(index, *point);
        point->scope = debug_scope(point->scope);
    } else if (auto* assertion = operation_get_if<Assert>(&operation)) {
        *assertion = this->assertion(index, *assertion);
    } else if (auto* read = operation_get_if<ReadContainerObject>(&operation)) {
        // (A contextual program's slot is bound per activation.)
        if (!read->object.is_slot()) {
            read->object = ContainerRef::direct(
                container_object(index, read->object.id()));
        }
    } else if (auto* hit = operation_get_if<CodeCoverageHit>(&operation)) {
        hit->counter = code_coverage_counter(index, hit->counter);
    }
}

Operation OperationList::expanded(const size_type index) const
{
    auto result = at(index);
    apply_instance_fields(result, index);
    return result;
}

const Operation& OperationList::expanded_ref(
    const size_type index, Operation& scratch) const
{
    const auto& stored = at(index);
    // apply_instance_fields rewrites four alternatives through their
    // override tables; an operation override (or a pending binding record)
    // already replaced the stored operation above.
    const bool unchanged = (!operation_holds<DebugPoint>(stored)
            || (debug_overrides_.empty() && debug_scope_overrides_.empty()))
        && (!operation_holds<Assert>(stored) || assert_overrides_.empty())
        && (!operation_holds<ReadContainerObject>(stored)
            || container_object_overrides_.empty())
        && (!operation_holds<CodeCoverageHit>(stored)
            || coverage_hit_overrides_.empty());
    if (unchanged) {
        return stored;
    }
    scratch = expanded(index);
    return scratch;
}

const Operation& OperationList::expanded_unbound_ref(
    const size_type index, Operation& scratch) const
{
    if (!pending_binding_
        || !std::ranges::binary_search(pending_binding_->positions,
            static_cast<InstructionIndex>(index))) {
        return expanded_ref(index, scratch);
    }
    // A renamed position holds a signal read or write, which no instance
    // field rewrites.
    return storage()[index];
}

bool OperationList::shares_body_with(const OperationList& other) const noexcept
{
    return storage_ == other.storage_;
}

std::shared_ptr<const OperationList::Storage> OperationList::plain_storage() const noexcept
{
    if (!storage_ || !debug_overrides_.empty()
        || !assert_overrides_.empty() || !container_object_overrides_.empty()
        || !operation_overrides().empty() || !coverage_hit_overrides_.empty()
        || !debug_scope_overrides_.empty() || pending_binding_) {
        return nullptr;
    }
    return storage_;
}

bool OperationList::has_operation_overrides() const noexcept
{
    return !operation_overrides().empty() || !pending_positions().empty();
}

bool OperationList::instance_values_shared() const noexcept
{
    return assert_overrides_.empty() && container_object_overrides_.empty()
        && coverage_hit_overrides_.empty();
}

const std::vector<std::pair<SignalId, SignalId>>&
OperationList::signal_remap() const noexcept
{
    static const std::vector<std::pair<SignalId, SignalId>> none;
    return none;
}

bool operation_list_detail::ShareAccess::shareable(
    const OperationList& operations)
{
    return std::ranges::all_of(operations, &shareable_operation);
}

bool operation_list_detail::ShareAccess::comparable(
    const OperationList& operations)
{
    return std::ranges::all_of(operations, &comparable_operation);
}

bool operation_list_detail::ShareAccess::comparable_operation(
    const Operation& operation)
{
    // An invocation names a design subprogram program by its id (one
    // program per id) and binds its slots to operands compared as the
    // process's own; a return has no operands.
    return shareable_operation(operation)
        || operation_holds<InvokeSubprogram>(operation)
        || operation_holds<ReturnSubprogram>(operation);
}

bool operation_list_detail::ShareAccess::shareable_operation(
    const Operation& operation)
{
    return [&] {
            bool shareable = false;
            visit_operation(
                [&](const auto& value) {
                    using Type = std::decay_t<decltype(value)>;
                    shareable = std::is_same_v<Type, DebugPoint>
                        || std::is_same_v<Type, ReadSignal>
                        || std::is_same_v<Type, WriteBlocking>
                        || std::is_same_v<Type, WriteUpdate>
                        || std::is_same_v<Type, WriteBlockingSlice>
                        || std::is_same_v<Type, WriteUpdateSlice>
                        || std::is_same_v<
                            Type, WriteUpdateDynamicPartSlice>
                        || std::is_same_v<Type, CopyRegister>
                        || std::is_same_v<Type, IntegerCheck>
                        || std::is_same_v<Type, LoadConstant>
                        || std::is_same_v<Type, DynamicInsert>
                        || std::is_same_v<Type, DynamicPartInsert>
                        || std::is_same_v<Type, DynamicPartSelect>
                        || std::is_same_v<Type, IntegerBinary>
                        || std::is_same_v<Type, DynamicExtract>
                        || std::is_same_v<Type, ReadContainerObject>
                        || std::is_same_v<Type, ContainerRead>
                        || std::is_same_v<Type, WriteProjected>
                        || std::is_same_v<Type, WriteProjectedSlice>
                        || std::is_same_v<Type, WaitSensitivity>
                        || std::is_same_v<Type, CallableFramePop>
                        || std::is_same_v<Type, CallableFramePush>
                        || std::is_same_v<Type, Call>
                        || std::is_same_v<Type, Jump>
                        || std::is_same_v<Type, Halt>
                        || std::is_same_v<Type, Binary>
                        || std::is_same_v<Type, Assert>
                        || std::is_same_v<Type, Report>
                        || std::is_same_v<Type, UnaryNot>
                        || std::is_same_v<Type, LogicalNot>
                        || std::is_same_v<Type, LogicalBinary>
                        || std::is_same_v<Type, Reduction>
                        || std::is_same_v<Type, Shift>
                        || std::is_same_v<Type, Concatenate>
                        || std::is_same_v<Type, ConditionalSelect>
                        || std::is_same_v<Type, Branch>
                        || std::is_same_v<Type, Insert>
                        || std::is_same_v<Type, Return>
                        || std::is_same_v<Type, Extract>
                        || std::is_same_v<Type, CodeCoverageHit>
                        || std::is_same_v<Type, CoverageControl>
                        || std::is_same_v<Type, CoverageAccess>;
                },
                operation);
            return shareable;
        }();
}

std::vector<OperationList::size_type>
operation_list_detail::ShareAccess::instance_override_indices(
    const OperationList& operations)
{
    std::vector<OperationList::size_type> indices;
    indices.reserve(operations.debug_overrides_.size()
        + operations.assert_overrides_.size()
        + operations.container_object_overrides_.size()
        + operations.operation_overrides().size()
        + operations.coverage_hit_overrides_.size());
    const auto add_overrides = [&indices](const auto& overrides) {
        for (const auto& override : overrides) {
            indices.push_back(override.instruction);
        }
    };
    add_overrides(operations.debug_overrides_);
    add_overrides(operations.assert_overrides_);
    add_overrides(operations.container_object_overrides_);
    add_overrides(operations.operation_overrides());
    add_overrides(operations.coverage_hit_overrides_);
    for (const auto position : operations.pending_positions()) {
        indices.push_back(position);
    }
    std::ranges::sort(indices);
    indices.erase(std::ranges::unique(indices).begin(), indices.end());
    return indices;
}

std::size_t operation_list_detail::ShareAccess::debug_scope_count(
    const OperationList& operations) noexcept
{
    return operations.debug_scope_overrides_.size();
}

const InternedString& operation_list_detail::ShareAccess::debug_scope_canonical(
    const OperationList& operations, const std::size_t index)
{
    return operations.debug_scope_overrides_.at(index).canonical;
}

const InternedString& operation_list_detail::ShareAccess::debug_scope_instance(
    const OperationList& operations, const std::size_t index)
{
    return operations.debug_scope_overrides_.at(index).instance;
}

InternedString& operation_list_detail::ShareAccess::debug_scope_instance(
    OperationList& operations, const std::size_t index)
{
    return operations.debug_scope_overrides_.at(index).instance;
}

bool operation_list_detail::ShareAccess::has_instruction_override(
    const OperationList& operations, const OperationList::size_type index)
{
    const auto has = [&](const auto& overrides) {
        return std::ranges::any_of(overrides, [&](const auto& override) {
            return override.instruction == index;
        });
    };
    return has(operations.debug_overrides_)
        || has(operations.operation_overrides())
        || std::ranges::binary_search(operations.pending_positions(),
            static_cast<InstructionIndex>(index));
}

void operation_list_detail::ShareAccess::remap_debug_scope(
    OperationList& operations, const InternedString& canonical,
    InternedString instance)
{
    const auto found = std::ranges::find(operations.debug_scope_overrides_,
        canonical, &OperationList::DebugScopeOverride::canonical);
    if (found != operations.debug_scope_overrides_.end()) {
        found->instance = std::move(instance);
    } else {
        operations.debug_scope_overrides_.push_back(
            { canonical, std::move(instance) });
    }
    operations.advance_access_revision();
}

bool operation_list_detail::ShareAccess::set_debug_scopes(
    OperationList& operations,
    std::vector<std::pair<InternedString, InternedString>> scopes)
{
    std::vector<OperationList::DebugScopeOverride> overrides;
    overrides.reserve(scopes.size());
    for (auto& [canonical, instance] : scopes) {
        if (canonical.empty()
            || std::ranges::any_of(overrides,
                [&](const OperationList::DebugScopeOverride& existing) {
                    return existing.canonical == canonical;
                })) {
            return false;
        }
        overrides.push_back({ std::move(canonical), std::move(instance) });
    }
    operations.debug_scope_overrides_ = std::move(overrides);
    operations.advance_access_revision();
    return true;
}

namespace {
bool signal_remap_operation(const Operation& operation);
} // namespace

template<typename SignalRecord>
bool operation_list_detail::ShareAccess::share_impl(
    const OperationList& representative, OperationList& candidate,
    const std::span<const SignalRecord> signals,
    OperationList::Storage* const recycled_operations,
    const bool shareable_checked,
    std::map<SignalId, SignalId>* const assigned_signals,
    const bool check_signal_layouts)
{
    if (representative.size() != candidate.size()
        || (!shareable_checked
            && (!shareable(representative) || !shareable(candidate)))) {
        return false;
    }
    std::map<SignalId, SignalId> assigned;
    const auto map_signal = [&](const SignalId source,
                                const SignalId target) {
        if (check_signal_layouts
            && (source >= signals.size() || target >= signals.size()
                || signals[source].initial_value.width()
                    != signals[target].initial_value.width()
                || signals[source].value_kind != signals[target].value_kind)) {
            return false;
        }
        const auto [found, inserted] = assigned.try_emplace(source, target);
        return inserted || found->second == target;
    };

    // Unshare once, then read through the const view: the mutable
    // subscript re-checks copy-on-write state on every access.
    (void)candidate.mutable_storage();
    const auto& candidate_view = std::as_const(candidate);
    std::vector<OperationList::DebugOverride> debug_overrides;
    std::vector<OperationList::AssertOverride> assert_overrides;
    std::vector<OperationList::ContainerObjectOverride>
        container_object_overrides;
    std::vector<OperationList::OperationOverride> operation_overrides;
    std::vector<OperationList::CoverageHitOverride> coverage_hit_overrides;
    std::vector<OperationList::DebugScopeOverride> debug_scope_overrides;
    for (std::size_t index = 0;
         index < representative.size(); ++index) {
        bool compatible = true;
        visit_operation(
            [&](const auto& left) {
                using Type = std::decay_t<decltype(left)>;
                const auto* right = operation_get_if<Type>(
                    &candidate_view[index]);
                if (right == nullptr) {
                    compatible = false;
                    return;
                }
                if constexpr (requires { left.domain; right->domain; }) {
                    using Domain
                        = std::remove_cvref_t<decltype(left.domain)>;
                    if constexpr (std::is_same_v<
                                      Domain, SignalUpdateDomain>) {
                        if (left.domain != right->domain) {
                            compatible = false;
                            return;
                        }
                    }
                }
                if constexpr (std::is_same_v<Type, DebugPoint>) {
                    if (left.kind != right->kind
                        || left.source != right->source
                        || left.callee_declaration
                            != right->callee_declaration
                        || left.callee_receiver != right->callee_receiver
                        || left.callee_receiver_instance
                            != right->callee_receiver_instance) {
                        debug_overrides.push_back(
                            { static_cast<InstructionIndex>(index), *right });
                    } else if (left.scope != right->scope) {
                        const auto found = std::ranges::find(
                            debug_scope_overrides, left.scope,
                            &OperationList::DebugScopeOverride::canonical);
                        if (found == debug_scope_overrides.end()) {
                            debug_scope_overrides.push_back(
                                { left.scope, right->scope });
                        } else if (found->instance != right->scope) {
                            compatible = false;
                        }
                    }
                } else if constexpr (
                    std::is_same_v<Type, WaitSensitivity>) {
                    // All sensitivity identities remain process-local in the
                    // Process::static_sensitivity vector.
                } else if constexpr (std::is_same_v<Type, ReadSignal>) {
                    compatible = left.destination == right->destination
                        && left.kind == right->kind
                        && left.ticks == right->ticks
                        && left.clock.has_value()
                            == right->clock.has_value()
                        && left.clock_edge == right->clock_edge
                        && left.gate.has_value() == right->gate.has_value()
                        && map_signal(left.signal.id(), right->signal.id());
                    if (compatible && left.clock) {
                        compatible = map_signal(left.clock->id(), right->clock->id());
                    }
                    if (compatible && left.gate) {
                        compatible = map_signal(left.gate->id(), right->gate->id());
                    }
                    if (compatible
                        && (left.signal != right->signal
                            || left.clock != right->clock
                            || left.gate != right->gate)) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                candidate_view[index] });
                    }
                } else if constexpr (
                    std::is_same_v<Type, WriteProjected>) {
                    compatible = left.source == right->source
                        && left.delay == right->delay
                        && left.rejection == right->rejection
                        && left.mode == right->mode
                        && map_signal(left.signal.id(), right->signal.id());
                    if (compatible && left.signal != right->signal) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                candidate_view[index] });
                    }
                } else if constexpr (
                    std::is_same_v<Type, WriteProjectedSlice>) {
                    compatible = left.source == right->source
                        && left.offset == right->offset
                        && left.delay == right->delay
                        && left.rejection == right->rejection
                        && left.mode == right->mode
                        && map_signal(left.signal.id(), right->signal.id());
                    if (compatible && left.signal != right->signal) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                candidate_view[index] });
                    }
                } else if constexpr (
                    std::is_same_v<Type, WriteBlocking>
                    || std::is_same_v<Type, WriteUpdate>) {
                    compatible = left.source == right->source
                        && map_signal(left.signal.id(), right->signal.id());
                    if (compatible && left.signal != right->signal) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                candidate_view[index] });
                    }
                } else if constexpr (
                    std::is_same_v<Type, WriteBlockingSlice>
                    || std::is_same_v<Type, WriteUpdateSlice>) {
                    compatible = left.source == right->source
                        && left.offset == right->offset
                        && map_signal(left.signal.id(), right->signal.id());
                    if (compatible && left.signal != right->signal) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                candidate_view[index] });
                    }
                } else if constexpr (
                    std::is_same_v<Type, WriteUpdateDynamicPartSlice>) {
                    compatible = left.source == right->source
                        && left.selection == right->selection
                        && map_signal(left.signal.id(), right->signal.id());
                    if (compatible && left.signal != right->signal) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                candidate_view[index] });
                    }
                } else if constexpr (std::is_same_v<Type, LoadConstant>) {
                    compatible = left.destination == right->destination
                        && left.value == right->value;
                } else if constexpr (std::is_same_v<Type, CopyRegister>
                    || std::is_same_v<Type, UnaryNot>
                    || std::is_same_v<Type, LogicalNot>) {
                    compatible = left.destination == right->destination
                        && left.source == right->source;
                } else if constexpr (std::is_same_v<Type, IntegerCheck>) {
                    compatible = left.source == right->source
                        && left.lower == right->lower
                        && left.upper == right->upper
                        && left.check == right->check;
                } else if constexpr (std::is_same_v<Type, DynamicInsert>
                    || std::is_same_v<Type, DynamicPartInsert>) {
                    compatible = left.destination == right->destination
                        && left.target == right->target
                        && left.source == right->source
                        && left.selection == right->selection;
                } else if constexpr (
                    std::is_same_v<Type, DynamicPartSelect>) {
                    compatible = left.destination == right->destination
                        && left.source == right->source
                        && left.base == right->base
                        && left.left == right->left
                        && left.right == right->right
                        && left.width == right->width
                        && left.increasing == right->increasing
                        && left.source_descending
                            == right->source_descending
                        && left.two_state == right->two_state
                        && left.base_offset == right->base_offset;
                } else if constexpr (std::is_same_v<Type, IntegerBinary>
                    || std::is_same_v<Type, Binary>
                    || std::is_same_v<Type, LogicalBinary>) {
                    compatible = left.operation == right->operation
                        && left.destination == right->destination
                        && left.lhs == right->lhs
                        && left.rhs == right->rhs;
                } else if constexpr (std::is_same_v<Type, DynamicExtract>) {
                    compatible = left.destination == right->destination
                        && left.source == right->source
                        && left.selection == right->selection;
                } else if constexpr (
                    std::is_same_v<Type, ReadContainerObject>) {
                    compatible = left.destination == right->destination;
                    if (left.object != right->object) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                Operation { *right } });
                    }
                } else if constexpr (std::is_same_v<Type, ContainerRead>) {
                    compatible = left.destination == right->destination
                        && left.source == right->source
                        && left.index == right->index
                        && left.signed_index == right->signed_index
                        && left.linear_index == right->linear_index
                        && left.string_index == right->string_index;
                } else if constexpr (
                    std::is_same_v<Type, CallableFramePop>) {
                    compatible = left.identity == right->identity
                        && left.preserve_packed == right->preserve_packed
                        && left.preserve_strings == right->preserve_strings
                        && left.preserve_containers
                            == right->preserve_containers;
                } else if constexpr (
                    std::is_same_v<Type, CallableFramePush>) {
                    compatible = left.identity == right->identity
                        && left.packed == right->packed
                        && left.strings == right->strings
                        && left.containers == right->containers
                        && left.native_isolated == right->native_isolated;
                } else if constexpr (std::is_same_v<Type, Call>) {
                    compatible = left.target == right->target
                        && left.return_target == right->return_target
                        && left.stack.pointer == right->stack.pointer
                        && left.stack.entries == right->stack.entries
                        && left.stack.capacity == right->stack.capacity;
                } else if constexpr (std::is_same_v<Type, Jump>) {
                    compatible = left.target == right->target;
                } else if constexpr (std::is_same_v<Type, Halt>) {
                    compatible = left.program_exit == right->program_exit;
                } else if constexpr (std::is_same_v<Type, Assert>) {
                    compatible = left.condition == right->condition
                        && left.severity == right->severity
                        && left.check == right->check;
                    if (left.message != right->message
                        || left.source != right->source) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                Operation { *right } });
                    }
                } else if constexpr (std::is_same_v<Type, Report>) {
                    compatible = left.severity == right->severity
                        && left.check == right->check;
                    if (left.message != right->message
                        || left.source != right->source) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                Operation { *right } });
                    }
                } else if constexpr (std::is_same_v<Type, Reduction>) {
                    compatible = left.operation == right->operation
                        && left.destination == right->destination
                        && left.source == right->source;
                } else if constexpr (std::is_same_v<Type, Shift>) {
                    compatible = left.operation == right->operation
                        && left.destination == right->destination
                        && left.value == right->value
                        && left.amount == right->amount
                        && left.signed_amount == right->signed_amount;
                } else if constexpr (std::is_same_v<Type, Concatenate>) {
                    compatible = left.destination == right->destination
                        && left.operands == right->operands
                        && left.width == right->width;
                } else if constexpr (
                    std::is_same_v<Type, ConditionalSelect>) {
                    compatible = left.destination == right->destination
                        && left.condition == right->condition
                        && left.when_true == right->when_true
                        && left.when_false == right->when_false;
                } else if constexpr (std::is_same_v<Type, Branch>) {
                    compatible = left.condition == right->condition
                        && left.when_true == right->when_true
                        && left.when_false == right->when_false
                        && left.unknown_policy == right->unknown_policy;
                } else if constexpr (std::is_same_v<Type, Insert>) {
                    compatible = left.destination == right->destination
                        && left.target == right->target
                        && left.source == right->source
                        && left.offset == right->offset;
                } else if constexpr (std::is_same_v<Type, InvokeSubprogram>) {
                    // Only lists ShareAccess::comparable admits hold one.
                    compatible = left.callee == right->callee
                        && left.result_conversion == right->result_conversion
                        && left.copies == right->copies
                        && left.containers == right->containers
                        && left.windows == right->windows
                        && left.signals.size() == right->signals.size();
                    for (std::size_t operand = 0U;
                         compatible && operand < left.signals.size();
                         ++operand) {
                        const auto own = left.signals[operand];
                        const auto other = right->signals[operand];
                        compatible = own.is_slot() || other.is_slot()
                            ? own == other
                            : map_signal(own.id(), other.id());
                    }
                    if (compatible && !(left.signals == right->signals)) {
                        operation_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                candidate_view[index] });
                    }
                } else if constexpr (
                    std::is_same_v<Type, ReturnSubprogram>) {
                } else if constexpr (std::is_same_v<Type, Return>) {
                    compatible = left.stack.pointer == right->stack.pointer
                        && left.stack.entries == right->stack.entries
                        && left.stack.capacity == right->stack.capacity;
                } else if constexpr (std::is_same_v<Type, Extract>) {
                    compatible = left.destination == right->destination
                        && left.source == right->source
                        && left.offset == right->offset
                        && left.width == right->width;
                } else if constexpr (
                    std::is_same_v<Type, CodeCoverageHit>) {
                    compatible = left.point == right->point
                        && left.metric == right->metric;
                    const auto right_counter
                        = candidate.code_coverage_counter(
                            index, right->counter);
                    if (compatible && left.counter != right_counter) {
                        coverage_hit_overrides.push_back(
                            { static_cast<InstructionIndex>(index),
                                right_counter });
                    }
                } else if constexpr (
                    std::is_same_v<Type, CoverageControl>) {
                    compatible = left.destination == right->destination
                        && left.command == right->command
                        && left.coverage_type == right->coverage_type
                        && left.scope == right->scope
                        && left.selector == right->selector
                        && left.instance_context == right->instance_context
                        && left.selector_is_instance
                            == right->selector_is_instance;
                } else if constexpr (
                    std::is_same_v<Type, CoverageAccess>) {
                    compatible = left.destination == right->destination
                        && left.kind == right->kind
                        && left.coverage_type == right->coverage_type
                        && left.scope == right->scope
                        && left.selector == right->selector
                        && left.instance_context == right->instance_context
                        && left.selector_is_instance
                            == right->selector_is_instance
                        && left.filename == right->filename;
                } else {
                    // Never share an operation whose instance-dependent
                    // fields have not been audited explicitly.
                    compatible = false;
                }
            },
            representative[index]);
        if (!compatible) {
            return false;
        }
    }

    // A signal operation that differs only by a renamed signal stays
    // pending, made from the shared body on first read (C4 SV elaborate:
    // copying them cost rs_thru_tb ~90 ms, and the snapshot stores them as
    // a binding record anyway). Only over a body with no overrides of its
    // own: the record renames the body's operations.
    std::shared_ptr<OperationList::PendingBinding> pending_binding;
    if (!operation_overrides.empty() && representative.storage_
        && !representative.pending_binding_
        && representative.operation_overrides().empty()) {
        std::vector<InstructionIndex> positions;
        std::erase_if(operation_overrides,
            [&](const OperationList::OperationOverride& override) {
                if (!signal_remap_operation(override.operation)) {
                    return false;
                }
                positions.push_back(override.instruction);
                return true;
            });
        if (!positions.empty()) {
            pending_binding = std::make_shared<OperationList::PendingBinding>();
            for (const auto& [canonical_signal, instance_signal] : assigned) {
                if (canonical_signal != instance_signal) {
                    pending_binding->remap.emplace_back(
                        canonical_signal, instance_signal);
                }
            }
            pending_binding->positions = std::move(positions);
        }
    }
    std::shared_ptr<OperationList::OperationOverrideList>
        shared_operation_overrides;
    if (!operation_overrides.empty()) {
        shared_operation_overrides
            = std::make_shared<OperationList::OperationOverrideList>(
                std::move(operation_overrides));
    }

    if (recycled_operations != nullptr
        && candidate.storage_
        && candidate.storage_.use_count() == 1) {
        *recycled_operations
            = std::move(*candidate.storage_);
    }
    candidate.storage_ = representative.storage_;
    candidate.pending_binding_ = std::move(pending_binding);
    candidate.debug_overrides_ = std::move(debug_overrides);
    candidate.assert_overrides_ = std::move(assert_overrides);
    candidate.container_object_overrides_
        = std::move(container_object_overrides);
    candidate.operation_overrides_
        = std::move(shared_operation_overrides);
    candidate.coverage_hit_overrides_
        = std::move(coverage_hit_overrides);
    candidate.debug_scope_overrides_
        = std::move(debug_scope_overrides);
    candidate.operation_override_filter_ = 0;
    for (const auto& override : candidate.operation_overrides()) {
        candidate.operation_override_filter_
            |= UINT64_C(1) << (override.instruction & 63U);
    }
    for (const auto position : candidate.pending_positions()) {
        candidate.operation_override_filter_
            |= UINT64_C(1) << (position & 63U);
    }
    candidate.advance_access_revision();
    if (assigned_signals != nullptr) {
        *assigned_signals = std::move(assigned);
    }
    return true;
}

namespace {

// The operations remap_program_signals rewrites (their signal operands are
// the ones share_impl maps; any other difference makes an override).
bool signal_remap_operation(const Operation& operation)
{
    return operation_holds<ReadSignal>(operation)
        || operation_holds<WriteBlocking>(operation)
        || operation_holds<WriteUpdate>(operation)
        || operation_holds<WriteProjected>(operation)
        || operation_holds<WriteBlockingSlice>(operation)
        || operation_holds<WriteUpdateSlice>(operation)
        || operation_holds<WriteProjectedSlice>(operation)
        || operation_holds<WriteUpdateDynamicPartSlice>(operation);
}

} // namespace

bool operation_list_detail::ShareAccess::binding_record(
    const OperationList& operations,
    std::vector<std::pair<SignalId, SignalId>>& remap,
    std::vector<OperationList::size_type>& unexplained)
{
    remap.clear();
    unexplained.clear();
    const auto indices = instance_override_indices(operations);
    if (indices.empty() || !operations.storage_) {
        unexplained = indices;
        return true;
    }
    if (operations.pending_binding_) {
        // Sharing (or loading) already found the remap; the signal
        // operations it renames are the pending positions. (A list with a
        // pending record holds operation overrides only where the body's
        // operation is not a signal one: replace() settles the record.)
        remap = operations.pending_binding_->remap;
        const auto& body = *operations.storage_;
        for (const auto index : indices) {
            if (!signal_remap_operation(body[index])) {
                unexplained.push_back(index);
            }
        }
        return true;
    }
    // The body alone, and the instance spelled out; share_impl compares
    // them as it compares two elaborated instances, and the signals it
    // assigns are the remap. (Layouts are the elaborator's to check: both
    // signals already exist.)
    OperationList canonical;
    canonical.storage_ = operations.storage_;
    OperationList::Storage spelled;
    spelled.reserve(operations.size());
    for (OperationList::size_type index = 0; index < operations.size(); ++index) {
        spelled.push_back(operations.expanded(index));
    }
    OperationList candidate { std::move(spelled) };
    std::map<SignalId, SignalId> assigned;
    if (!share_impl(canonical, candidate, std::span<const Signal> { }, nullptr,
            false, &assigned, false)) {
        return false;
    }
    for (const auto& [canonical_signal, instance_signal] : assigned) {
        if (canonical_signal != instance_signal) {
            remap.emplace_back(canonical_signal, instance_signal);
        }
    }
    // A remapped signal operand is the only difference share_impl lets a
    // signal operation's override have; every other override stays.
    const auto& body = *operations.storage_;
    for (const auto index : indices) {
        if (!signal_remap_operation(body[index])) {
            unexplained.push_back(index);
        }
    }
    return true;
}

bool operation_list_detail::ShareAccess::same_operations(
    const OperationList& first, const OperationList& second)
{
    if (!comparable(first) || !comparable(second)) {
        return false;
    }
    auto candidate = second;
    std::map<SignalId, SignalId> assigned;
    // (comparable above admits invocations of programs, which share_impl
    // compares; its own shareable check would refuse every list holding one.)
    return share_impl(first, candidate, std::span<const Signal> { }, nullptr,
               true, &assigned, false)
        && std::ranges::all_of(assigned, [](const auto& pair) {
               return pair.first == pair.second;
           });
}

bool operation_list_detail::ShareAccess::apply_binding_record(
    OperationList& operations,
    const std::vector<std::pair<SignalId, SignalId>>& remap,
    std::vector<std::pair<OperationList::size_type, Operation>> unexplained)
{
    for (std::size_t at = 1U; at < remap.size(); ++at) {
        if (remap[at - 1U].first >= remap[at].first) {
            return false;
        }
    }
    for (std::size_t at = 0U; at < unexplained.size(); ++at) {
        if (unexplained[at].first >= operations.size()
            || (at != 0U && unexplained[at - 1U].first >= unexplained[at].first)) {
            return false;
        }
    }
    // A record already pending is applied first: this one renames what
    // that one bound.
    operations.settle_pending_binding();
    // The record stays pending (C4 run memory: a restored kernel member's
    // process list is never read whole, and applying every instance's
    // record copied 218k operations on SV rs_thru_tb): only the positions
    // it renames are found here; their operations are made on first read.
    std::vector<std::pair<OperationList::size_type, Operation>> overrides;
    overrides.reserve(unexplained.size());
    std::vector<InstructionIndex> positions;
    Operation scratch;
    auto next = unexplained.begin();
    for (OperationList::size_type index = 0;
         index < operations.size(); ++index) {
        if (next != unexplained.end() && next->first == index) {
            overrides.push_back(std::move(*next));
            ++next;
            continue;
        }
        const auto& stored = std::as_const(operations)[index];
        if (remap.empty() || !signal_remap_operation(stored)) {
            continue;
        }
        scratch = stored;
        bool changed { };
        remap_program_signals(scratch, [&](const SignalId canonical) {
            const auto found = std::ranges::lower_bound(remap, canonical, { },
                &std::pair<SignalId, SignalId>::first);
            if (found == remap.end() || found->first != canonical) {
                return canonical;
            }
            changed = true;
            return found->second;
        });
        if (changed) {
            positions.push_back(static_cast<InstructionIndex>(index));
        }
    }
    operations.replace_sorted(std::move(overrides));
    if (!positions.empty()) {
        auto pending = std::make_shared<OperationList::PendingBinding>();
        pending->remap = remap;
        for (const auto position : positions) {
            operations.operation_override_filter_
                |= UINT64_C(1) << (position & 63U);
        }
        pending->positions = std::move(positions);
        operations.pending_binding_ = std::move(pending);
    }
    return true;
}

const Operation* OperationList::PendingBinding::find(
    const size_type index, const Storage& stored) const
{
    const auto found = std::ranges::lower_bound(
        positions, static_cast<InstructionIndex>(index));
    if (found == positions.end() || *found != index) {
        return nullptr;
    }
    make(stored);
    return &bound[static_cast<std::size_t>(found - positions.begin())];
}

void OperationList::PendingBinding::make(const Storage& stored) const
{
    std::call_once(once, [&] {
        std::vector<Operation> made;
        made.reserve(positions.size());
        for (const auto position : positions) {
            auto operation = stored[position];
            remap_program_signals(operation, [&](const SignalId canonical) {
                const auto found = std::ranges::lower_bound(remap, canonical, { },
                    &std::pair<SignalId, SignalId>::first);
                return found != remap.end() && found->first == canonical
                    ? found->second
                    : canonical;
            });
            made.push_back(std::move(operation));
        }
        bound = std::move(made);
    });
}

bool operation_list_detail::ShareAccess::share(
    const OperationList& representative, OperationList& candidate,
    const std::span<const Signal> signals,
    OperationList::Storage* const recycled_operations,
    const bool shareable_checked)
{
    return share_impl(representative, candidate, signals, recycled_operations,
        shareable_checked);
}

bool operation_list_detail::ShareAccess::share(
    const OperationList& representative, OperationList& candidate,
    const std::span<const SignalHot> signals,
    OperationList::Storage* const recycled_operations,
    const bool shareable_checked)
{
    return share_impl(representative, candidate, signals, recycled_operations,
        shareable_checked);
}

bool share_process_operations(
    const Process& representative,
    Process& candidate,
    const std::span<const Signal> signals,
    OperationList::Storage* const recycled_operations)
{
    const ProcessProgramView representative_view { representative };
    return process_program_detail::share_operations(
        representative_view, candidate, signals, recycled_operations);
}

bool process_program_detail::operation_list_shareable(
    const OperationList& operations)
{
    return operation_list_detail::ShareAccess::shareable(operations);
}

bool process_program_detail::share_operations(
    const ProcessProgramView& representative,
    Process& candidate,
    const std::span<const Signal> signals,
    OperationList::Storage* const recycled_operations,
    const bool shareable_checked)
{
    if (!representative.valid()
        || representative.operations().size() != candidate.operations.size()
        || representative.scheduling_domain()
            != candidate.scheduling_domain
        || representative.register_count() != candidate.register_count
        || representative.register_value_kinds()
            != candidate.register_value_kinds
        || representative.string_register_count()
            != candidate.string_register_count
        || representative.container_register_count()
            != candidate.container_register_count
        || representative.container_register_types()
            != candidate.container_register_types) {
        return false;
    }
    if (!operation_list_detail::ShareAccess::share(
            representative.operations(), candidate.operations, signals,
            recycled_operations, shareable_checked)) {
        return false;
    }
    if (representative.expression_profiles()
        == candidate.expression_profiles) {
        candidate.expression_profiles.share_from(
            representative.expression_profiles());
    }
    if (process_layout_detail::ProcessLayoutAccess::can_share(
            candidate.register_value_kinds,
            representative.register_value_kinds())) {
        process_layout_detail::ProcessLayoutAccess::share(
            candidate.register_value_kinds,
            representative.register_value_kinds());
    }
    if (process_layout_detail::ProcessLayoutAccess::can_share(
            candidate.container_register_types,
            representative.container_register_types())) {
        process_layout_detail::ProcessLayoutAccess::share(
            candidate.container_register_types,
            representative.container_register_types());
    }
    if (candidate.static_trigger_regions
            == representative.static_trigger_regions()
        && process_layout_detail::ProcessLayoutAccess::can_share(
            candidate.static_trigger_regions,
            representative.static_trigger_regions())) {
        process_layout_detail::ProcessLayoutAccess::share(
            candidate.static_trigger_regions,
            representative.static_trigger_regions());
    }
    return true;
}

bool process_program_detail::share_operations(
    const ProcessProgramView& representative,
    const ProcessProgramTemplate& candidate_common,
    ProcessInstanceProgram& candidate,
    const std::span<const Signal> signals,
    OperationList::Storage* const recycled_operations,
    const bool shareable_checked)
{
    // A view of the same template object matches it trivially.
    const bool same_template = &representative.language_standard()
        == &candidate_common.language_standard;
    if (!representative.valid()
        || (!same_template && !candidate_common.matches(representative))
        || representative.operations().size() != candidate.operations.size()) {
        return false;
    }
    return operation_list_detail::ShareAccess::share(
        representative.operations(), candidate.operations, signals,
        recycled_operations, shareable_checked);
}

bool process_operations_shareable(const Process& process)
{
    return operation_list_detail::ShareAccess::shareable(
        process.operations);
}

std::optional<SimulationTick> transition_delay(
    const PackedLogic4& current,
    const PackedLogic4& next,
    const TransitionDelays& delays) {
  if (current.width() == 0 || current.width() != next.width()) {
    throw std::invalid_argument(
        "transition-delay values must have the same non-zero width");
  }
  // A delay applies to the whole new value (IEEE 1800-2017 10.3.3): a
  // change to 0 takes the fall delay, to z the turn-off delay, to a value
  // with x the smallest delay, and any other change the rise delay.
  bool changed { };
  bool all_zero { true };
  bool all_z { true };
  bool any_x { };
  for (std::size_t bit = 0; bit < current.width(); ++bit) {
    const auto value = next.get(bit);
    changed = changed || current.get(bit) != value;
    all_zero = all_zero && value == Logic4::zero;
    all_z = all_z && value == Logic4::z;
    any_x = any_x || value == Logic4::x;
  }
  if (!changed) {
    return std::nullopt;
  }
  if (all_zero) {
    return delays.fall;
  }
  if (all_z) {
    return delays.turnoff;
  }
  if (any_x) {
    return std::min({delays.rise, delays.fall, delays.turnoff});
  }
  return delays.rise;
}

namespace {

// The check of the exception being handled (InterpreterError): a helper's
// RunTimeCheckError, or an InterpreterError rewrapped by an operation.
[[nodiscard]] RunTimeCheck handled_run_time_check() noexcept
{
    const auto handled = std::current_exception();
    if (!handled) {
        return RunTimeCheck::none;
    }
    try {
        std::rethrow_exception(handled);
    } catch (const RunTimeCheckError& error) {
        return error.check();
    } catch (const InterpreterError& error) {
        return error.check();
    } catch (...) {
    }
    return RunTimeCheck::none;
}

} // namespace

bool result_conversion(const Process& program,
    const InstructionIndex instruction, const RunTimeCheck check)
{
    return result_conversion(program.operations, instruction, check);
}

bool result_conversion(const OperationList& operations,
    const InstructionIndex instruction, const RunTimeCheck check)
{
    if (instruction >= operations.size()) {
        return false;
    }
    const auto& operation = operations[instruction];
    if (const auto* shaped = operation_get_if<VhdlShaped>(&operation)) {
        return shaped->operation == VhdlShapedOperation::to_result
            || (shaped->operation == VhdlShapedOperation::slice_result
                && check == RunTimeCheck::length);
    }
    if (const auto* report = operation_get_if<Report>(&operation)) {
        return report->result_conversion;
    }
    if (const auto* assertion = operation_get_if<Assert>(&operation)) {
        return assertion->result_conversion;
    }
    if (const auto* call = operation_get_if<Call>(&operation)) {
        return call->result_conversion;
    }
    if (const auto* invocation = operation_get_if<InvokeSubprogram>(&operation)) {
        return invocation->result_conversion;
    }
    return false;
}

std::optional<SourceLocation> statement_source(
    const Process& program, const InstructionIndex instruction,
    const std::span<const InstructionIndex> call_sites,
    const RunTimeCheck check)
{
    return statement_source(program.operations, instruction, call_sites, check);
}

std::optional<SourceLocation> statement_source(
    const OperationList& operations, const InstructionIndex instruction,
    const std::span<const InstructionIndex> call_sites,
    const RunTimeCheck check)
{
    if (operations.size() == 0U) {
        return std::nullopt;
    }
    // A function result's conversion into the result its call's context
    // gave it is the calling statement's check (IEEE 1076-2008 10.6.2.1):
    // climb to the caller's Call, and on while that call is itself the
    // returned value of the function that makes it (F-K-V178).
    auto at = instruction;
    auto callers = call_sites.size();
    while (callers != 0U && result_conversion(operations, at, check)) {
        at = call_sites[--callers];
    }
    const auto start = std::min<std::size_t>(at, operations.size() - 1U);
    // At a Call the source is the statement that makes the call, not the
    // call or another call of that statement; likewise at an invocation of
    // a shared program (gate BF P1).
    const bool call_site = operation_get_if<Call>(&operations[start]) != nullptr
        || operation_get_if<InvokeSubprogram>(&operations[start]) != nullptr;
    for (auto index = start + 1U; index-- > 0U;) {
        const auto* const point = operation_get_if<DebugPoint>(&operations[index]);
        if (point == nullptr) {
            continue;
        }
        switch (point->kind) {
        case DebugPointKind::call:
        case DebugPointKind::call_return:
            if (call_site) {
                break;
            }
            [[fallthrough]];
        case DebugPointKind::statement:
        case DebugPointKind::wait:
        case DebugPointKind::assertion:
            if (const auto& source = operations.debug_point(index, *point).source;
                !source.path.empty()) {
                return source;
            }
            break;
        default:
            break;
        }
    }
    return std::nullopt;
}

std::optional<CheckFrame> check_frame(
    const InterpreterError& error,
    const std::function<const OperationList*(std::optional<SubprogramId>)>&
        program_of)
{
    const auto check = error.check();
    const auto* program = program_of(error.program());
    if (program == nullptr) {
        return std::nullopt;
    }
    auto at = error.instruction();
    auto sites = error.call_sites();
    for (const auto& invocation : error.invocations()) {
        auto callers = sites.size();
        auto here = at;
        while (callers != 0U && result_conversion(*program, here, check)) {
            here = sites[--callers];
        }
        // The frame's returned value, the invoking statement's check: the
        // climb passed every call of the frame (the interpreter's first is
        // the program's call of its own body), or, with none known (the
        // kernel's program frames), the check is a result conversion.
        const bool own_result = callers == 0U
            && (!sites.empty() || result_conversion(*program, here, check));
        if (!own_result) {
            break;
        }
        const auto* const invoking = program_of(invocation.program);
        if (invoking == nullptr) {
            break;
        }
        program = invoking;
        at = invocation.invoke;
        sites = invocation.call_sites;
    }
    return CheckFrame { program, at, sites };
}

std::optional<SourceLocation> check_statement_source(
    const InterpreterError& error,
    const std::function<const OperationList*(std::optional<SubprogramId>)>&
        program_of)
{
    const auto frame = check_frame(error, program_of);
    if (!frame) {
        return std::nullopt;
    }
    return statement_source(*frame->operations, frame->instruction,
        frame->call_sites, error.check());
}

InterpreterError::InterpreterError(ProcessId process,
                                   InstructionIndex instruction,
                                   std::string message)
    : InterpreterError(process, instruction, std::move(message),
          handled_run_time_check()) {}

InterpreterError::InterpreterError(ProcessId process,
                                   InstructionIndex instruction,
                                   std::string message,
                                   const RunTimeCheck check)
    : std::runtime_error(error_text(process, instruction, message)),
      process_(process), instruction_(instruction), check_(check),
      message_(std::move(message)) {}

AssertionError::AssertionError(ProcessId process,
                               InstructionIndex instruction,
                               std::string message,
                               AssertionSeverity severity,
                               SourceLocation source,
                               const bool reported,
                               const RunTimeCheck check)
    : InterpreterError(
          process, instruction,
          message.empty() ? "assertion failed" : std::move(message), check),
      severity_(severity), source_(std::move(source)),
      reported_(reported) {}


} // namespace fsim::runtime::simir
