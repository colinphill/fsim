// SPDX-License-Identifier: Apache-2.0
#pragma once

// Internal implementation fragment included by simir.hpp after all concrete
// operation alternatives have been defined.

template <typename... Alternatives>
struct OperationGroup {
    using Storage = std::variant<Alternatives...>;

    Storage storage;

    OperationGroup() = default;

    template <typename Alternative>
        requires(
            std::is_same_v<std::remove_cvref_t<Alternative>, Alternatives>
            || ...)
    OperationGroup(Alternative&& operation)
        : storage(std::forward<Alternative>(operation))
    {
    }
};

using ValueOperationGroup = OperationGroup<LoadConstant, CopyRegister, ConvertToTwoState, UnaryNot, LogicalNot,
    LogicalBinary, Reduction, CountOnes, CountBits, Shift,
    Extract, DynamicExtract, DynamicPartSelect, Concatenate,
    Binary, Insert, DynamicInsert, DynamicPartInsert,
    IntegerUnary, IntegerBinary, IntegerCheck,
    ConditionalSelect, RandomValue, RandomDistribution, ScopeRandomize,
    StochasticQueueOperation, SvaOperation, VhdlEnvironmentTime>;

using SignalOperationGroup = OperationGroup<ReadSignal, SignalEvent, SignalLastValue, SignalLastEvent,
    SignalActive,
    WriteBlocking, WriteUpdate, WriteAfter,
    WriteInertial, WriteProjected, WriteProjectedWaveform,
    WriteBlockingSlice, WriteUpdateSlice, WriteAfterSlice,
    WriteInertialSlice, WriteProjectedSlice,
    WriteProjectedWaveformSlice, WriteBlockingDynamicSlice,
    WriteUpdateDynamicSlice, WriteAfterDynamicSlice,
    WriteBlockingDynamicPartSlice,
    WriteUpdateDynamicPartSlice,
    WriteAfterDynamicPartSlice, ForceSignalSlice,
    ReleaseSignalSlice, WriteInertialDynamicSlice,
    WriteProjectedDynamicSlice,
    WriteProjectedWaveformDynamicSlice, SignalLastActive,
    SignalDriving, SignalDrivingValue, ReadSimulationTime,
    VitalDelay,
    WriteInertialDynamicPartSlice, WriteDelayed, WriteNetDelay,
    EventArrayElement>;

using StringOperationGroup = OperationGroup<LoadStringConstant, CopyStringRegister, ReadStringObject,
    WriteStringObject, ConcatenateStrings, CompareStrings,
    StringLength, StringIndex, StringReplaceByte,
    StringMethod, PlusArgSelect, SystemCommand, VcdControl,
    CoverageDatabaseControl, CoverageAccess, VhdlEnvironmentTimeToString,
    VhdlEnvironmentGetenv, VhdlEnvironmentCallPath, SignalStrengthText,
    RuntimeStringFormat>;

using ContainerOperationGroup = OperationGroup<SystemVerilogScalarBinary, SystemVerilogMath, ResizeContainer,
    CopyContainerRegister,
    ConditionalContainerSelect, CompareContainers,
    ReadContainerObject, WriteContainerObject, ContainerSize,
    ContainerReduction, OrderContainer, LocateContainer,
    ContainerRead, ContainerWrite,
    WriteContainerObjectElement,
    ContainerAggregateRead, ContainerAggregateWrite,
    CopyContainerAggregateElement, DeleteContainer,
    ContainerExists, TraverseContainer, LoadMemory,
    VitalMemoryDeclare,
    PushContainer, AppendContainer, PopContainer,
    ContainerStringRead, ContainerStringWrite, FormatContainerPattern,
    ContainerElementRead, ContainerElementWrite,
    VhdlEnvironmentDirectory, VhdlEnvironmentGetCallPath, PlaEvaluate,
    ContainerBitstream, VhdlShaped, WriteContainerObjectString>;

using FileOperationGroup = OperationGroup<FileOpen, FileClose, FileWriteLiteral, FileWriteFormatted,
    FileWriteString, FileReadLine, FileEndOfFile,
    FileErrorStatus, FileScan, FileBinaryRead, FilePosition,
    FileFlush>;

using SchedulingOperationGroup = OperationGroup<WaitFor, WaitRegion, WaitOn, WaitPla, WaitOrder, EventTriggered, EventAlias, WaitSensitivity, WaitForever, Yield, Fork,
    ForkEnd, WaitFork, DisableFork, DisableBlock, ProcessSelf,
    ProcessStatusQuery, ProcessAwait,
    ProcessKill, ProcessSuspend, ProcessResume,
    ProcessGetRandState, ProcessSetRandState, ProcessSrandom,
    MailboxCreate, MailboxPut, MailboxGet,
    MailboxNum, SemaphoreCreate, SemaphoreGet, SemaphorePut, DynamicEvent>;

using ControlOperationGroup = OperationGroup<Jump, Call, Return,
    CallableFramePush, CallableFramePop, Branch, DebugPoint, Assert, Report,
    Pause, Stop, Halt, InvokeSubprogram, ReturnSubprogram>;

using OutputOperationGroup = OperationGroup<Display, FormatDisplay, StringDisplay, StringReport,
    TimeDisplay, MonitorInstall, MonitorControl, TimeFormatControl,
    CoverageSample, CoverageQuery, CodeCoverageHit,
    CoverageControl,
    VhdlPslApi, VhdlAssertApi, VhdlReflectionApi, CodeCoverageToggle,
    HostRequest, CoverageOption, VhdlPslSample>;

using ClassOperationGroup = OperationGroup<
    ClassAllocate, ClassPropertyRead, ClassPropertyWrite,
    ClassPropertyContainerRead, ClassPropertyContainerWrite, ClassMethodCall,
    ClassStaticPropertyRead, ClassStaticPropertyWrite,
    ClassStaticMethodCall>;

// A VITAL timing check carries its limits, limit registers, element
// selections and report names (IEEE 1076.4-2000 8.2): boxed in a group of
// its own, so the signal operations' box keeps their size instead of the
// check's (gate BE F-BE-G-PERFGEN).
using VitalOperationGroup = OperationGroup<VitalTimingCheck>;

template <typename Alternative, typename Variant>
struct VariantContains;

template <typename Alternative, typename... Alternatives>
struct VariantContains<Alternative, std::variant<Alternatives...>>
    : std::bool_constant<
          (std::is_same_v<Alternative, Alternatives> || ...)> { };

template <typename Alternative, typename Group>
inline constexpr bool operation_group_contains_v = VariantContains<Alternative, typename Group::Storage>::value;

template <typename Alternative>
inline constexpr bool is_operation_alternative_v = operation_group_contains_v<Alternative, ValueOperationGroup>
    || operation_group_contains_v<Alternative, SignalOperationGroup>
    || operation_group_contains_v<Alternative, StringOperationGroup>
    || operation_group_contains_v<Alternative, ContainerOperationGroup>
    || operation_group_contains_v<Alternative, FileOperationGroup>
    || operation_group_contains_v<Alternative, SchedulingOperationGroup>
    || operation_group_contains_v<Alternative, ControlOperationGroup>
    || operation_group_contains_v<Alternative, OutputOperationGroup>
    || operation_group_contains_v<Alternative, ClassOperationGroup>
    || operation_group_contains_v<Alternative, VitalOperationGroup>;

template <typename Alternative>
struct OperationGroupSelector {
    using Type = std::remove_cvref_t<Alternative>;
    static_assert(
        is_operation_alternative_v<Type>,
        "unsupported SimIR operation alternative");
    using Group = std::conditional_t<
        operation_group_contains_v<Type, ValueOperationGroup>,
        ValueOperationGroup,
        std::conditional_t<
            operation_group_contains_v<Type, SignalOperationGroup>,
            SignalOperationGroup,
            std::conditional_t<
                operation_group_contains_v<Type, StringOperationGroup>,
                StringOperationGroup,
                std::conditional_t<
                    operation_group_contains_v<Type, ContainerOperationGroup>,
                    ContainerOperationGroup,
                    std::conditional_t<
                        operation_group_contains_v<Type, FileOperationGroup>,
                        FileOperationGroup,
                        std::conditional_t<
                            operation_group_contains_v<
                                Type, SchedulingOperationGroup>,
                            SchedulingOperationGroup,
                            std::conditional_t<
                                operation_group_contains_v<
                                    Type, ControlOperationGroup>,
                                ControlOperationGroup,
                                std::conditional_t<
                                    operation_group_contains_v<
                                        Type, OutputOperationGroup>,
                                    OutputOperationGroup,
                                    std::conditional_t<
                                        operation_group_contains_v<
                                            Type, ClassOperationGroup>,
                                        ClassOperationGroup,
                                        VitalOperationGroup>>>>>>>>>;
};

template <typename Alternative>
using OperationGroupFor =
    typename OperationGroupSelector<Alternative>::Group;

template <typename Group>
inline constexpr bool boxed_operation_group_v
    = std::is_same_v<Group, SignalOperationGroup>
    || std::is_same_v<Group, StringOperationGroup>
    || std::is_same_v<Group, ContainerOperationGroup>
    || std::is_same_v<Group, FileOperationGroup>
    || std::is_same_v<Group, OutputOperationGroup>
    || std::is_same_v<Group, ClassOperationGroup>
    || std::is_same_v<Group, VitalOperationGroup>;

template <typename Group>
struct BoxedOperationGroup {
    using boxed_group_type = Group;
    std::unique_ptr<Group> value;

    BoxedOperationGroup()
        : value(std::make_unique<Group>())
    {
    }

    template <typename Alternative>
    explicit BoxedOperationGroup(Alternative&& operation)
        : value(std::make_unique<Group>(
              std::forward<Alternative>(operation)))
    {
    }

    BoxedOperationGroup(const BoxedOperationGroup& other)
        : value(std::make_unique<Group>(*other.value))
    {
    }

    BoxedOperationGroup(BoxedOperationGroup&&) noexcept = default;

    BoxedOperationGroup& operator=(const BoxedOperationGroup& other)
    {
        if (this != &other) {
            *value = *other.value;
        }
        return *this;
    }

    BoxedOperationGroup& operator=(BoxedOperationGroup&&) noexcept = default;
};

template <typename Group>
using OperationStorageFor = std::conditional_t<
    boxed_operation_group_v<Group>, BoxedOperationGroup<Group>, Group>;

struct Operation {
    using Storage = std::variant<
        OperationStorageFor<ValueOperationGroup>,
        OperationStorageFor<SignalOperationGroup>,
        OperationStorageFor<StringOperationGroup>,
        OperationStorageFor<ContainerOperationGroup>,
        OperationStorageFor<FileOperationGroup>,
        OperationStorageFor<SchedulingOperationGroup>,
        OperationStorageFor<ControlOperationGroup>,
        OperationStorageFor<OutputOperationGroup>,
        OperationStorageFor<ClassOperationGroup>,
        OperationStorageFor<VitalOperationGroup>>;

    Storage storage;

    Operation() = default;
    Operation(const Operation&) = default;
    Operation(Operation&&) noexcept = default;
    Operation& operator=(const Operation&) = default;
    Operation& operator=(Operation&&) noexcept = default;

    template <typename Alternative>
        requires is_operation_alternative_v<
            std::remove_cvref_t<Alternative>>
    Operation(Alternative&& operation)
        : storage(
              std::in_place_type<OperationStorageFor<
                  OperationGroupFor<Alternative>>>,
              std::forward<Alternative>(operation))
    {
    }

    template <typename Alternative>
        requires is_operation_alternative_v<
            std::remove_cvref_t<Alternative>>
    Operation& operator=(Alternative&& operation)
    {
        using Group = OperationGroupFor<Alternative>;
        using Stored = OperationStorageFor<Group>;
        if (auto* stored = std::get_if<Stored>(&storage)) {
            auto* group = [&]() -> Group* {
                if constexpr (boxed_operation_group_v<Group>) {
                    return stored->value.get();
                } else {
                    return stored;
                }
            }();
            group->storage = std::forward<Alternative>(operation);
        } else {
            storage.emplace<Stored>(
                std::forward<Alternative>(operation));
        }
        return *this;
    }
};

template <typename Group>
[[nodiscard]] Group* operation_group_if(Operation* operation) noexcept
{
    if (operation == nullptr) {
        return nullptr;
    }
    using Stored = OperationStorageFor<Group>;
    auto* stored = std::get_if<Stored>(&operation->storage);
    if constexpr (boxed_operation_group_v<Group>) {
        return stored == nullptr ? nullptr : stored->value.get();
    } else {
        return stored;
    }
}

template <typename Group>
[[nodiscard]] const Group* operation_group_if(
    const Operation* operation) noexcept
{
    return operation_group_if<Group>(const_cast<Operation*>(operation));
}

template <typename Group>
Group& operation_emplace_group(Operation& operation)
{
    using Stored = OperationStorageFor<Group>;
    auto& stored = operation.storage.template emplace<Stored>();
    if constexpr (boxed_operation_group_v<Group>) {
        return *stored.value;
    } else {
        return stored;
    }
}

[[nodiscard]] inline std::size_t operation_group_index(
    const Operation& operation) noexcept
{
    return operation.storage.index();
}

[[nodiscard]] inline std::size_t operation_alternative_index(
    const Operation& operation) noexcept
{
    return std::visit(
        [](const auto& stored) {
            if constexpr (requires { typename std::decay_t<
                                          decltype(stored)>::boxed_group_type; }) {
                return stored.value->storage.index();
            } else {
                return stored.storage.index();
            }
        },
        operation.storage);
}

static_assert(
    std::variant_size_v<ValueOperationGroup::Storage>
        + std::variant_size_v<SignalOperationGroup::Storage>
        + std::variant_size_v<StringOperationGroup::Storage>
        + std::variant_size_v<ContainerOperationGroup::Storage>
        + std::variant_size_v<FileOperationGroup::Storage>
        + std::variant_size_v<SchedulingOperationGroup::Storage>
        + std::variant_size_v<ControlOperationGroup::Storage>
        + std::variant_size_v<OutputOperationGroup::Storage>
        + std::variant_size_v<ClassOperationGroup::Storage>
        + std::variant_size_v<VitalOperationGroup::Storage>
    == 209);

template <typename Alternative>
[[nodiscard]] Alternative* operation_get_if(Operation* operation) noexcept
{
    if (operation == nullptr) {
        return nullptr;
    }
    using Group = OperationGroupFor<Alternative>;
    auto* group = operation_group_if<Group>(operation);
    return group == nullptr
        ? nullptr
        : std::get_if<Alternative>(&group->storage);
}

template <typename Alternative>
[[nodiscard]] const Alternative* operation_get_if(
    const Operation* operation) noexcept
{
    if (operation == nullptr) {
        return nullptr;
    }
    using Group = OperationGroupFor<Alternative>;
    const auto* group = operation_group_if<Group>(operation);
    return group == nullptr
        ? nullptr
        : std::get_if<Alternative>(&group->storage);
}

template <typename Alternative>
[[nodiscard]] Alternative& operation_get(Operation& operation)
{
    using Group = OperationGroupFor<Alternative>;
    return std::get<Alternative>(operation_group_if<Group>(&operation)->storage);
}

template <typename Alternative>
[[nodiscard]] const Alternative& operation_get(
    const Operation& operation)
{
    using Group = OperationGroupFor<Alternative>;
    return std::get<Alternative>(operation_group_if<Group>(&operation)->storage);
}

template <typename Alternative>
[[nodiscard]] bool operation_holds(
    const Operation& operation) noexcept
{
    return operation_get_if<Alternative>(&operation) != nullptr;
}

template <typename Visitor, typename OperationType>
decltype(auto) visit_operation(
    Visitor&& visitor, OperationType&& operation)
{
    return std::visit(
        [&visitor](auto&& stored) -> decltype(auto) {
            auto&& group = [&]() -> decltype(auto) {
                using Stored = std::remove_reference_t<decltype(stored)>;
                if constexpr (requires {
                                  typename std::remove_cv_t<
                                      Stored>::boxed_group_type;
                              }) {
                    if constexpr (std::is_const_v<Stored>) {
                        return std::as_const(*stored.value);
                    } else {
                        return *stored.value;
                    }
                } else {
                    return std::forward<decltype(stored)>(stored);
                }
            }();
            return std::visit(
                visitor,
                std::forward<decltype(group)>(group).storage);
        },
        std::forward<OperationType>(operation).storage);
}

/// Calls visit(signal) for each design signal an operation names: its
/// signal operands (SignalRef fields, optional or listed) and SignalId
/// `signal` fields, under the field names operations use for signals (the
/// static kernel's body copies and the VHDL replay oracle, REPLAN R5).
template <typename Visit>
void visit_operation_signal_operands(const Operation& operation, Visit&& visit)
{
    visit_operation([&](const auto& op) {
        const auto field = [&](const auto& value) {
            using F = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<F, SignalRef>) {
                if (!value.is_slot()) {
                    visit(value.id());
                }
            } else if constexpr (std::is_same_v<F, std::optional<SignalRef>>) {
                if (value && !value->is_slot()) {
                    visit(value->id());
                }
            } else if constexpr (std::is_same_v<F, std::vector<SignalRef>>) {
                for (const auto ref : value) {
                    if (!ref.is_slot()) {
                        visit(ref.id());
                    }
                }
            }
        };
        if constexpr (requires { op.signal; }) {
            if constexpr (std::is_same_v<std::decay_t<decltype(op.signal)>, SignalId>) {
                visit(op.signal);
            } else {
                field(op.signal);
            }
        }
        if constexpr (requires { op.clock; }) { field(op.clock); }
        if constexpr (requires { op.gate; }) { field(op.gate); }
        if constexpr (requires { op.signals; }) { field(op.signals); }
        if constexpr (requires { op.events; }) { field(op.events); }
        if constexpr (requires { op.event; }) { field(op.event); }
        if constexpr (requires { op.target; }) { field(op.target); }
        if constexpr (requires { op.source; }) { field(op.source); }
        if constexpr (requires { op.elements; }) { field(op.elements); }
        if constexpr (requires { op.test_signal; }) { field(op.test_signal); }
        if constexpr (requires { op.reference_signal; }) { field(op.reference_signal); }
        if constexpr (requires { op.trigger_signal; }) { field(op.trigger_signal); }
        if constexpr (requires { op.shadow; }) { field(op.shadow); }
        if constexpr (requires { op.mirrors; }) { field(op.mirrors); }
        if constexpr (requires { op.output; }) { field(op.output); }
        if constexpr (requires { op.transaction_signal; }) { field(op.transaction_signal); }
    }, operation);
}

/// Copy-on-write SimIR program storage.
///
/// Elaborated instances commonly contain the same executable program with
/// only hierarchy-local signal and source metadata substitutions.  Keeping
/// the immutable body shared avoids retaining one full Operation vector per
/// instance.  Mutating users retain ordinary vector semantics: the first
/// non-const access materializes the instance-specific program.
struct Process;
struct Signal;
namespace operation_list_detail { struct ShareAccess; }

class OperationList {
public:
    using value_type = Operation;
    using Storage = std::vector<Operation>;
    using iterator = Storage::iterator;
    using size_type = Storage::size_type;
    class const_iterator {
    public:
        using iterator_category = std::random_access_iterator_tag;
        using iterator_concept = std::random_access_iterator_tag;
        using value_type = Operation;
        using difference_type = std::ptrdiff_t;
        using pointer = const Operation*;
        using reference = const Operation&;

        const_iterator() = default;
        reference operator*() const { return (*owner_)[index_]; }
        pointer operator->() const { return &**this; }
        reference operator[](const difference_type offset) const
        {
            return *(*this + offset);
        }
        const_iterator& operator++() { ++index_; return *this; }
        const_iterator operator++(int) { auto copy = *this; ++*this; return copy; }
        const_iterator& operator--() { --index_; return *this; }
        const_iterator operator--(int) { auto copy = *this; --*this; return copy; }
        const_iterator& operator+=(const difference_type offset)
        {
            index_ = static_cast<size_type>(
                static_cast<difference_type>(index_) + offset);
            return *this;
        }
        const_iterator& operator-=(const difference_type offset)
        {
            return *this += -offset;
        }
        friend const_iterator operator+(
            const_iterator iterator, const difference_type offset)
        {
            iterator += offset;
            return iterator;
        }
        friend const_iterator operator+(
            const difference_type offset, const_iterator iterator)
        {
            return iterator + offset;
        }
        friend const_iterator operator-(
            const_iterator iterator, const difference_type offset)
        {
            iterator -= offset;
            return iterator;
        }
        friend difference_type operator-(
            const const_iterator left, const const_iterator right)
        {
            return static_cast<difference_type>(left.index_)
                - static_cast<difference_type>(right.index_);
        }
        friend bool operator==(const const_iterator&, const const_iterator&)
            = default;
        friend auto operator<=>(
            const const_iterator& left, const const_iterator& right)
        {
            return left.index_ <=> right.index_;
        }

    private:
        const_iterator(const OperationList* owner, const size_type index)
            : owner_(owner), index_(index) { }
        const OperationList* owner_ { };
        size_type index_ { };
        friend class OperationList;
    };

    OperationList();
    OperationList(std::initializer_list<Operation> operations);
    OperationList(const Storage& operations);
    OperationList(Storage&& operations);
    OperationList(const OperationList&) = default;
    OperationList(OperationList&&) noexcept = default;
    OperationList& operator=(const OperationList&) = default;
    OperationList& operator=(OperationList&&) noexcept = default;
    OperationList& operator=(std::initializer_list<Operation> operations);
    OperationList& operator=(const Storage& operations);
    OperationList& operator=(Storage&& operations);

    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] size_type size() const noexcept
    {
        return storage_ ? storage_->size() : 0U;
    }
    [[nodiscard]] size_type capacity() const noexcept;
    [[nodiscard]] size_type max_size() const noexcept;

    // Not noexcept: the first read of a position a pending binding record
    // renames makes the record's operations.
    [[nodiscard]] const Operation& operator[](size_type index) const;
    [[nodiscard]] Operation& operator[](size_type index);
    [[nodiscard]] const Operation& at(size_type index) const;
    [[nodiscard]] Operation& at(size_type index);
    [[nodiscard]] const Operation& front() const;
    [[nodiscard]] Operation& front();
    [[nodiscard]] const Operation& back() const;
    [[nodiscard]] Operation& back();
    [[nodiscard]] const Operation* data() const noexcept;
    [[nodiscard]] Operation* data();

    /// Return the in-memory identity of the immutable program body. The
    /// pointer is only suitable for grouping objects that are alive at the
    /// same time; archives must assign their own deterministic identifiers.
    [[nodiscard]] const void* body_identity() const noexcept;

    /// Revision of the executable body and per-instance access metadata.
    /// A saturated revision is not suitable for an execution binding.
    [[nodiscard]] std::uint64_t access_revision() const noexcept
    {
        return access_revision_;
    }

    /// Return the sorted instruction overrides that expand this instance
    /// from its shared body. Signal and debug-scope remaps are materialized
    /// only for instructions that actually reference a remapped value.
    [[nodiscard]] std::vector<std::pair<size_type, Operation>>
    instance_operation_overrides() const;
    /// The stored operations when this list applies no instance fields or
    /// overrides (every expanded_ref is the stored operation), else null:
    /// a reader may share them (copy-on-write: this list copies before it
    /// writes storage another owner holds).
    [[nodiscard]] std::shared_ptr<const Storage> plain_storage() const noexcept;

    [[nodiscard]] const_iterator begin() const noexcept;
    [[nodiscard]] const_iterator end() const noexcept;
    [[nodiscard]] const_iterator cbegin() const noexcept;
    [[nodiscard]] const_iterator cend() const noexcept;
    [[nodiscard]] iterator begin();
    [[nodiscard]] iterator end();

    void clear();
    void reserve(size_type capacity);
    // Gives back growth slack of a finished list this one owns alone (its
    // body identity, the storage object, stays the same).
    void shrink_to_fit();
    void resize(size_type size);
    void push_back(const Operation& operation);
    void push_back(Operation&& operation);
    void replace(size_type index, Operation operation);
    // replace() for each (index, operation), indices strictly increasing.
    void replace_sorted(std::vector<std::pair<size_type, Operation>> operations);
    template <typename... Arguments>
    Operation& emplace_back(Arguments&&... arguments)
    {
        auto& storage = mutable_storage();
        return storage.emplace_back(
            std::forward<Arguments>(arguments)...);
    }
    template <typename... Arguments>
    iterator insert(const_iterator position, Arguments&&... arguments)
    {
        const auto offset = static_cast<size_type>(position - cbegin());
        auto& storage = mutable_storage();
        return storage.insert(
            storage.begin() + static_cast<std::ptrdiff_t>(offset),
            std::forward<Arguments>(arguments)...);
    }
    template <typename... Arguments>
    iterator insert(iterator position, Arguments&&... arguments)
    {
        auto& storage = mutable_storage();
        return storage.insert(
            position, std::forward<Arguments>(arguments)...);
    }

    /// Resolve a signal operand from the canonical program into this
    /// instance's elaborated signal identity.
    [[nodiscard]] SignalId signal(SignalId canonical) const noexcept;
    /// The operation as stored, before a pending binding record renames
    /// its signal operands: exact for everything else (kind, registers,
    /// constants), and reading it never applies the record.
    [[nodiscard]] const Operation& unbound(size_type index) const noexcept;
    /// `canonical` as this instance names it: through a pending binding
    /// record, else signal().
    [[nodiscard]] SignalId bound_signal(SignalId canonical) const noexcept;

    /// Return an artifact/debugger-visible operation with all per-instance
    /// metadata and signal operands restored.
    [[nodiscard]] Operation expanded(size_type index) const;
    /// expanded() without the copy: returns the stored operation by
    /// reference when no instance field applies to it, otherwise fills
    /// scratch with expanded(index) and returns scratch.
    [[nodiscard]] const Operation& expanded_ref(
        size_type index, Operation& scratch) const;
    /// expanded_ref() before a pending binding record renames signal
    /// operands: exact for a scan that never reads a signal operand, and
    /// it never applies the record.
    [[nodiscard]] const Operation& expanded_unbound_ref(
        size_type index, Operation& scratch) const;
    [[nodiscard]] const DebugPoint& debug_point(
        size_type index, const DebugPoint& canonical) const noexcept;
    [[nodiscard]] const InternedString& debug_scope(
        const InternedString& canonical) const noexcept;
    [[nodiscard]] Assert assertion(
        size_type index, const Assert& canonical) const;
    [[nodiscard]] ContainerObjectId container_object(
        size_type index, ContainerObjectId canonical) const noexcept;
    [[nodiscard]] ::fsim::runtime::CodeCoverageCounterId code_coverage_counter(
        size_type index,
        ::fsim::runtime::CodeCoverageCounterId canonical) const noexcept;

    [[nodiscard]] bool shares_body_with(
        const OperationList& other) const noexcept;
    /// True when some instruction of this instance replaces its shared-body
    /// operation, so the body alone does not determine operation kinds.
    [[nodiscard]] bool has_operation_overrides() const noexcept;
    /// True when no assertion, container-object or coverage-counter override
    /// applies to this instance: it differs from its shared body only in
    /// signal operands (the remap or operation overrides), debug points and
    /// debug scopes (StaticKernel::copy_compiled_body, REPLAN R5 E4).
    [[nodiscard]] bool instance_values_shared() const noexcept;
    /// Calls `visit(position)` for each position whose shared-body operation
    /// an operation override of this instance replaces, ascending (replace()
    /// keeps the overrides sorted).
    template <typename Visit>
    void visit_operation_override_positions(Visit&& visit) const
    {
        // Overrides and a pending binding record's positions never share a
        // position; both ascend.
        const auto& replaced = operation_overrides();
        const auto pending = pending_positions();
        auto left = replaced.begin();
        auto right = pending.begin();
        while (left != replaced.end() || right != pending.end()) {
            if (right == pending.end()
                || (left != replaced.end() && left->instruction < *right)) {
                visit(static_cast<size_type>(left->instruction));
                ++left;
            } else {
                visit(static_cast<size_type>(*right));
                ++right;
            }
        }
    }
    /// Always empty: an instance's renamed signals are operation overrides
    /// or a pending binding record (the list keeps no remap of its own).
    [[nodiscard]] const std::vector<std::pair<SignalId, SignalId>>&
    signal_remap() const noexcept;

private:
    struct DebugOverride {
        InstructionIndex instruction { };
        DebugPoint point;
    };
    struct AssertOverride {
        InstructionIndex instruction { };
        std::string message;
        SourceLocation source;
    };
    struct ContainerObjectOverride {
        InstructionIndex instruction { };
        ContainerObjectId object { };
    };
    struct OperationOverride {
        InstructionIndex instruction { };
        Operation operation;
    };
    struct CoverageHitOverride {
        InstructionIndex instruction { };
        ::fsim::runtime::CodeCoverageCounterId counter;
    };
    struct DebugScopeOverride {
        InternedString canonical;
        InternedString instance;
    };

    using OperationOverrideList = std::vector<OperationOverride>;
    /// A decoded binding record not applied yet (C4 run memory): the
    /// operations it renames are made on first read.
    struct PendingBinding;

    [[nodiscard]] const Storage& storage() const noexcept;
    [[nodiscard]] Storage& mutable_storage();
    [[nodiscard]] const OperationOverrideList&
    operation_overrides() const noexcept;
    void advance_access_revision() noexcept;
    void reset(Storage operations);
    void apply_instance_fields(Operation& operation, size_type index) const;
    [[nodiscard]] std::span<const InstructionIndex> pending_positions() const noexcept;
    /// Turns a pending binding record into operation overrides (before an
    /// edit).
    void settle_pending_binding();

    std::shared_ptr<Storage> storage_;
    std::vector<DebugOverride> debug_overrides_;
    std::vector<AssertOverride> assert_overrides_;
    std::vector<ContainerObjectOverride> container_object_overrides_;
    // Operation-list copies can share this immutable-by-convention payload.
    // replace() detaches before publishing an instance-specific mutation.
    std::shared_ptr<OperationOverrideList> operation_overrides_;
    std::vector<CoverageHitOverride> coverage_hit_overrides_;
    std::vector<DebugScopeOverride> debug_scope_overrides_;
    std::uint64_t operation_override_filter_ { };
    std::uint64_t access_revision_ { };
    // Immutable once made, so copies share it; its operations are made
    // once, on first read, from any thread.
    std::shared_ptr<const PendingBinding> pending_binding_;

    friend bool share_process_operations(
        const Process&, Process&, std::span<const Signal>, Storage*);
    friend struct operation_list_detail::ShareAccess;
};
