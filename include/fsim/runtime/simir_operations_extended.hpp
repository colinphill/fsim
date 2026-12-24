// SPDX-License-Identifier: Apache-2.0
#pragma once

// Internal implementation fragment included by simir.hpp after the core
// value, signal, and process-control operation declarations.

/// Optional integral ID (or signal operand) encoded in its otherwise-invalid
/// all-ones value (for a SignalRef: slot 2^31-1, never allocated). The
/// archive codec preserves the ordinary optional wire representation.
template <typename T>
    requires std::unsigned_integral<T> || std::same_as<T, SignalRef>
class RareOptionalId {
public:
    using rare_optional_value_type = T;

    constexpr RareOptionalId() noexcept = default;
    constexpr RareOptionalId(const std::nullopt_t) noexcept { }
    constexpr RareOptionalId(const T value) noexcept : value_(value) { }
    constexpr RareOptionalId& operator=(const std::nullopt_t) noexcept
    {
        reset();
        return *this;
    }
    constexpr RareOptionalId& operator=(const T value) noexcept
    {
        value_ = value;
        return *this;
    }
    [[nodiscard]] constexpr bool has_value() const noexcept
    {
        return value_ != absent;
    }
    [[nodiscard]] explicit constexpr operator bool() const noexcept
    {
        return has_value();
    }
    [[nodiscard]] constexpr T operator*() const noexcept { return value_; }
    [[nodiscard]] constexpr const T* operator->() const noexcept
    {
        return &value_;
    }
    [[nodiscard]] constexpr T value_or(const T fallback) const noexcept
    {
        return has_value() ? value_ : fallback;
    }
    constexpr void reset() noexcept { value_ = absent; }
    constexpr T& emplace()
    {
        value_ = T { };
        return value_;
    }

    friend constexpr bool operator==(
        const RareOptionalId&, const RareOptionalId&) noexcept = default;

private:
    static constexpr T absent_value() noexcept
    {
        if constexpr (std::same_as<T, SignalRef>) {
            return SignalRef::slot(SignalSlot { 0x7fff'ffffU });
        } else {
            return std::numeric_limits<T>::max();
        }
    }
    static constexpr T absent = absent_value();
    T value_ { absent };
};

enum class MailboxElementKind : std::uint8_t {
    packed,
    string,
    // A typeless mailbox (IEEE 1800-2023 15.4.9, `mailbox m = new;`): any
    // singular message, kept with its type; only MailboxCreate names it,
    // and the puts and gets name each message's own kind.
    dynamic,
    // An unpacked array, structure or union (15.4: a mailbox holds data of
    // any type): one whole container value per message.
    container,
};

/// Construct a typed mailbox. A zero capacity selects the bounded unbounded
/// form; nonzero capacities are exact maximum entry counts. String mailboxes
/// encode their element kind explicitly and use a zero packed width.
struct MailboxCreate {
    RegisterId destination { };
    RegisterId capacity { };
    std::uint32_t element_width { };
    MailboxElementKind element_kind { MailboxElementKind::packed };
};

/// Put one typed value. Packed messages use `source`; string messages use
/// `string_source`. A result register selects nonblocking `try_put` and
/// receives one on success; no result register selects blocking `put`.
struct MailboxPut {
    RegisterId receiver { };
    RegisterId source { };
    std::uint32_t element_width { };
    std::optional<RegisterId> result;
    MailboxElementKind element_kind { MailboxElementKind::packed };
    StringRegisterId string_source { };
    // The message's type (an equivalence class, IEEE 1800-2023 6.22.2) on
    // a typeless mailbox; zero on a parameterized one.
    std::uint64_t message_type { };
    // A container message's value.
    ContainerRegisterId container_source { };
};

/// Get or peek one typed value. Packed messages use `destination`; string
/// messages use `string_destination`. A result register selects the
/// corresponding nonblocking `try_*` form and receives one on success (a
/// negative one when a typeless mailbox's message has another type).
struct MailboxGet {
    RegisterId receiver { };
    RegisterId destination { };
    std::uint32_t element_width { };
    std::optional<RegisterId> result;
    bool peek { };
    MailboxElementKind element_kind { MailboxElementKind::packed };
    StringRegisterId string_destination { };
    // The receiving variable's type (an equivalence class, 6.22.2) on a
    // typeless mailbox; zero on a parameterized one.
    std::uint64_t message_type { };
    // Where a container message is received.
    ContainerRegisterId container_destination { };
};

struct MailboxNum {
    RegisterId destination { };
    RegisterId receiver { };
};

/// A SystemVerilog event that is a value rather than a module signal: an
/// automatic or class event, an event argument (IEEE 1800-2017 15.5). Its
/// 64-bit handle is copied by assignment, which shares the event (15.5.5);
/// 0 is null.
enum class DynamicEventOperation : std::uint8_t {
    // destination := a new event.
    create,
    // Trigger receiver's event (15.5.1); `->>` when nonblocking.
    trigger,
    // Suspend until receiver's event is next triggered (9.4.2).
    wait,
    // destination := whether receiver's event was triggered in the current
    // time step (15.5.3).
    triggered,
    // destination := how many times receiver's event has been triggered, 64
    // bits; 0 for null. Each later trigger is reported to the embedder
    // (Interpreter::set_event_object_hook), so a wait on several events, or on
    // an expression with a triggered state, resumes and compares the count.
    count,
};

struct DynamicEvent {
    DynamicEventOperation operation { DynamicEventOperation::create };
    RegisterId destination { };
    RegisterId receiver { };
    bool nonblocking { };
};

struct SemaphoreCreate {
    RegisterId destination { };
    RegisterId keys { };
};

/// Acquire keys. A result register selects nonblocking `try_get`.
struct SemaphoreGet {
    RegisterId receiver { };
    RegisterId keys { };
    std::optional<RegisterId> result;
};

struct SemaphorePut {
    RegisterId receiver { };
    RegisterId keys { };
};
struct Jump {
    InstructionIndex target { };
};

/// Persistent hidden-register storage used by resumable SimIR subroutines.
///
/// The stack pointer and each entry are 32-bit, two-state registers. The
/// lowering which owns the process must initialize all of them before the
/// first call. Keeping this state in ordinary process registers gives the
/// interpreter and generated code the same suspension-safe representation.
struct CallStack {
    RegisterId pointer { };
    RegisterId entries { };
    std::uint32_t capacity { };
};

/// Enter a non-suspending or resumable SimIR subroutine.
///
/// return_target is pushed before control transfers to target. A frontend is
/// may select a runtime-owned dynamic stack by leaving CallStack zeroed, or a
/// fixed-register stack for an explicitly bounded ABI.
struct Call {
    InstructionIndex target { };
    InstructionIndex return_target { };
    CallStack stack;
    /// The call is a function's returned value, converted into the result
    /// the function's own call gave it: a failed conversion inside the
    /// callee is the outer call's statement's (statement_source, F-K-V178).
    bool result_conversion { };
};

/// Return to the most recently pushed Call return_target.
struct Return {
    CallStack stack;
};

/// Save one automatic callable's invocation-owned registers before its
/// formals and locals are reused by a nested call. The runtime owns the
/// dynamically sized snapshot stack; the explicit register lists keep
/// lexical storage outside the callable shared exactly as before.
struct CallableFramePush {
    std::uint32_t identity { };
    RareVector<RegisterId> packed;
    RareVector<StringRegisterId> strings;
    RareVector<ContainerRegisterId> containers;
    // The elaborator assigns disjoint registers to each callable identity.
    // Optimized native lowering may therefore keep an acyclic call chain in
    // generated code without taking host-owned register snapshots. Hand-built
    // SimIR remains conservative unless it explicitly proves this property.
    bool native_isolated { };
};

/// Restore the most recently saved invocation of one automatic callable while
/// retaining call-result shuttle registers written by the completed callee.
struct CallableFramePop {
    std::uint32_t identity { };
    RareVector<RegisterId> preserve_packed;
    RareVector<StringRegisterId> preserve_strings;
    RareVector<ContainerRegisterId> preserve_containers;
};

/// A subprogram program of the design: a lowered subprogram body every
/// process calls, with a register frame of its own for each activation
/// (gate BF P1). Its program is an unscheduled Process.
using SubprogramId = std::uint32_t;

/// The register file a SubprogramCopy names its registers in.
enum class SubprogramRegisterKind : std::uint8_t {
    packed,
    string,
    container,
    last = container,
};

/// One register an InvokeSubprogram copies: into the callee before it runs,
/// or (`out`) back to the caller after it returns.
struct SubprogramCopy {
    SubprogramRegisterKind kind { SubprogramRegisterKind::packed };
    bool out { };
    std::uint32_t caller { };
    std::uint32_t callee { };
    /// A packed register's width when the lowering knows it (the formal's
    /// or result's subtype is constrained), else 0: the callee's register
    /// and the caller's take this width in every invocation.
    std::uint32_t width { };
    friend bool operator==(const SubprogramCopy&, const SubprogramCopy&)
        = default;
};

/// A window register of a subprogram program (REPLAN R4 static link): a
/// register of the program's frame that denotes, for the whole activation,
/// a register of the activation of the subprogram that encloses its body (a
/// variable, formal or captured bound declared there, which a nested
/// subprogram reads and writes by up-level reference: IEEE 1076-2008 4.2.1,
/// 4.3, 12.1). The invocation names that register (InvokeSubprogram::
/// windows); no copy is made, so the enclosing activation sees every write
/// at once and a debugger reading either frame sees one object.
/// `width` is a packed window's width when the lowering knows it (the
/// enclosing register's), else 0, as SubprogramCopy::width.
struct SubprogramWindow {
    SubprogramRegisterKind kind { SubprogramRegisterKind::packed };
    std::uint32_t reg { };
    std::uint32_t width { };
    friend bool operator==(const SubprogramWindow&, const SubprogramWindow&)
        = default;
};

/// Run subprogram program `callee` on a new frame of its own, to its
/// ReturnSubprogram, for the calling process: the caller remains the process
/// whose drivers its signal assignments use and whose reports it issues.
/// The copies give the callee its actuals and the caller the results and
/// the actuals of its out and inout formals (IEEE 1076-2008 4.2.2.2, 14.6;
/// IEEE 1800-2023 13.5). A program a process invokes never suspends.
/// `signals` binds the callee's signal slots (a contextual program, REPLAN
/// R3/R4: its signal formals): slot k denotes the signal the caller's
/// operand `signals[k]` denotes (a design signal, or a slot of the caller
/// when the caller is itself a contextual program), resolved when the
/// invocation starts (IEEE 1076-2008 4.2.2.3: the formal denotes the actual).
/// `containers` binds its container slots likewise (REPLAN R4: the private
/// variables of the protected object a method program runs on, IEEE
/// 1076-2008 5.6.2): slot k denotes the object the caller's operand
/// `containers[k]` denotes.
/// `windows` binds the callee's window registers (Process::windows): window
/// k denotes what the caller's register `windows[k]` (of the window's kind)
/// denotes: that register of the caller's frame, or, when it is a window of
/// the caller's own program, the register its binding denotes (a sibling
/// nested subprogram passes its windows on). Resolved when the invocation
/// starts.
struct InvokeSubprogram {
    SubprogramId callee { };
    RareVector<SubprogramCopy> copies;
    RareVector<SignalRef> signals;
    RareVector<ContainerRef> containers;
    RareVector<std::uint32_t> windows;
    // The invocation's value is the returned value of the function whose
    // body makes it, as Call::result_conversion (F-K-V178).
    bool result_conversion { };
};

/// End the activation of the subprogram program that is running; the
/// InvokeSubprogram that started it copies its results out.
struct ReturnSubprogram { };

enum class UnknownBranchPolicy : std::uint8_t {
    error,
    when_false,
};

/// Branch on a scalar one; zero selects when_false. X/Z handling follows the
/// operation's explicit language policy.
struct Branch {
    RegisterId condition { };
    InstructionIndex when_true { };
    InstructionIndex when_false { };
    UnknownBranchPolicy unknown_policy { UnknownBranchPolicy::error };
};

enum class AssertionSeverity : std::uint8_t {
    note,
    warning,
    error,
    failure,
};

/// Immutable, process-wide interned diagnostic text. Source paths and lexical
/// scopes are repeated at every DebugPoint; retaining one allocation per
/// distinct spelling avoids making debug provenance the dominant runtime
/// memory consumer while preserving its full text.
class InternedString {
public:
    InternedString() = default;
    InternedString(std::string value);
    InternedString(std::string_view value);
    InternedString(const char* value);

    InternedString& operator=(std::string value);
    InternedString& operator=(std::string_view value);
    InternedString& operator=(const char* value);

    [[nodiscard]] const std::string& str() const noexcept;
    [[nodiscard]] const char* c_str() const noexcept { return str().c_str(); }
    [[nodiscard]] bool empty() const noexcept { return str().empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return str().size(); }
    [[nodiscard]] auto begin() const noexcept { return str().begin(); }
    [[nodiscard]] auto end() const noexcept { return str().end(); }
    [[nodiscard]] auto find(
        const std::string_view value,
        const std::size_t offset = 0) const noexcept
    {
        return str().find(value, offset);
    }
    [[nodiscard]] bool starts_with(const std::string_view value) const noexcept
    {
        return str().starts_with(value);
    }
    [[nodiscard]] bool ends_with(const std::string_view value) const noexcept
    {
        return str().ends_with(value);
    }
    [[nodiscard]] operator std::string_view() const noexcept { return str(); }
    [[nodiscard]] operator std::string() const { return str(); }

    friend std::ostream& operator<<(
        std::ostream& output, const InternedString& value)
    {
        return output << value.str();
    }

    friend bool operator==(const InternedString& left,
        const InternedString& right) noexcept
    {
        return left.value_ == right.value_ || left.str() == right.str();
    }
    friend bool operator==(const InternedString& left,
        const std::string_view right) noexcept
    {
        return left.str() == right;
    }
    friend bool operator==(const InternedString& left,
        const std::string& right) noexcept
    {
        return left.str() == right;
    }
    friend bool operator==(const InternedString& left,
        const char* right) noexcept
    {
        return left.str() == right;
    }
    friend bool operator==(const std::string_view left,
        const InternedString& right) noexcept
    {
        return left == right.str();
    }
    friend bool operator==(const std::string& left,
        const InternedString& right) noexcept
    {
        return left == right.str();
    }
    friend bool operator==(const char* left,
        const InternedString& right) noexcept
    {
        return left == right.str();
    }
    friend std::string operator+(
        const InternedString& left, const std::string_view right)
    {
        return left.str() + std::string { right };
    }
    friend std::string operator+(
        const std::string_view left, const InternedString& right)
    {
        return std::string { left } + right.str();
    }

private:
    static std::shared_ptr<const std::string> intern(std::string value);
    // `owned`, when non-null, aliases `value` and is moved from on a miss.
    static std::shared_ptr<const std::string> intern(
        std::string_view value, std::string* owned);
    std::shared_ptr<const std::string> value_;
};

struct SourceLocation {
    InternedString path;
    std::uint32_t line { 1 };
    std::uint32_t column { 1 };

    friend bool operator==(const SourceLocation&,
        const SourceLocation&) = default;
};

#include "fsim/runtime/simir_vital.hpp"

enum class ExpressionSizingKind : std::uint8_t {
    self_determined,
    context_determined,
};

enum class ExpressionValueDomain : std::uint8_t {
    two_state,
    four_state,
    nine_state,
    integer,
    boolean,
};

/// Resolved source-expression profile retained independently of transient
/// host-C++ inference. Repeated source spans are intentional when distinct
/// control-flow paths lower the same lexical expression.
struct ExpressionProfile {
    SourceLocation source;
    std::uint32_t width { };
    bool is_signed { };
    ExpressionSizingKind sizing { ExpressionSizingKind::self_determined };
    ExpressionValueDomain domain { ExpressionValueDomain::four_state };

    friend bool operator==(
        const ExpressionProfile&, const ExpressionProfile&) = default;
};

/// Copy-on-write expression metadata. Generated hierarchy instances commonly
/// lower the same lexical process body; retain one immutable profile sequence
/// for those equivalent processes while preserving the serialized sequence.
class ExpressionProfileList {
public:
    using Storage = std::vector<ExpressionProfile>;
    using value_type = ExpressionProfile;
    using const_iterator = Storage::const_iterator;

    ExpressionProfileList() = default;
    ExpressionProfileList(std::initializer_list<ExpressionProfile> profiles)
        : storage_ { std::make_shared<Storage>(profiles) }
    {
    }
    explicit ExpressionProfileList(Storage storage)
        : storage_ { std::make_shared<Storage>(std::move(storage)) }
    {
    }

    ExpressionProfileList& operator=(
        std::initializer_list<ExpressionProfile> profiles)
    {
        storage_ = std::make_shared<Storage>(profiles);
        return *this;
    }

    [[nodiscard]] std::size_t size() const noexcept
    {
        return storage_ ? storage_->size() : 0U;
    }
    [[nodiscard]] bool empty() const noexcept { return size() == 0U; }
    [[nodiscard]] const_iterator begin() const noexcept
    {
        return storage().begin();
    }
    [[nodiscard]] const_iterator end() const noexcept
    {
        return storage().end();
    }
    void push_back(ExpressionProfile profile)
    {
        writable_storage().push_back(std::move(profile));
    }
    void share_from(const ExpressionProfileList& representative) noexcept
    {
        storage_ = representative.storage_;
    }
    [[nodiscard]] operator std::span<const ExpressionProfile>() const noexcept
    {
        return storage();
    }

    friend bool operator==(
        const ExpressionProfileList& left,
        const ExpressionProfileList& right)
    {
        return left.storage() == right.storage();
    }

private:
    [[nodiscard]] const Storage& storage() const noexcept
    {
        static const Storage empty_storage;
        return storage_ ? *storage_ : empty_storage;
    }
    Storage& writable_storage()
    {
        if (!storage_) {
            storage_ = std::make_shared<Storage>();
        } else if (storage_.use_count() != 1) {
            storage_ = std::make_shared<Storage>(*storage_);
        }
        return *storage_;
    }

    std::shared_ptr<Storage> storage_;
};

enum class DebugPointKind : std::uint8_t {
    statement,
    call,
    wait,
    assertion,
    process_entry,
    // Delimit a named block or task body that a disable statement in another
    // process may name; `scope` holds its hierarchical name.
    block_entry,
    block_exit,
    // A VHDL subprogram call's return, after the body completes and before
    // its result is used or its parameters are copied back (IEEE 1076-2019
    // 21.3.4.6).
    call_return,
    // A SystemVerilog callable body's first and last point: its frame is
    // activated once its automatic variables exist, and is about to end
    // (IEEE 1800-2023 37.43); `callee` names it. Only a run with the
    // execution probes (simulate --foreign-probes) executes them.
    frame_entry,
    frame_exit,
    // After a lowered class constructor completed (IEEE 1800-2023 38.36.1
    // cbCreateObj). Probe runs only.
    class_constructed,
    // The branch of an immediate or deferred assertion that follows a pass
    // or a failure of its condition (IEEE 1800-2023 39.4.1 cbAssertionSuccess
    // and cbAssertionFailure on an immediate assertion). Probe runs only.
    assertion_pass,
    assertion_fail,
    // After a system function with state returned ($random, $urandom,
    // $urandom_range, the $dist_ functions): the process's call-result table
    // names the register that holds the value (IEEE 1800-2023 38.15, 37.58).
    // Probe runs only.
    call_value,
};

struct DebugPoint {
    DebugPointKind kind { DebugPointKind::statement };
    SourceLocation source;
    // Canonical hierarchy-qualified lexical execution scope. This is metadata
    // rather than a scheduler operand, but remains part of native provenance.
    InternedString scope;
    // The callable a frame point belongs to; empty for other points.
    InternedString callee;
    // The callable's HIR declaration (its index plus one; 0 for other
    // points) and, for a task or function of another instance reached
    // through an interface port or virtual interface, the receiver path
    // the call names (IEEE 1800-2023 37.43, 38.36.1): a frame callback on
    // a task or function names that callable of that instance.
    std::uint32_t callee_declaration { };
    InternedString callee_receiver;
    // The receiver is the absolute path of an instance, not a name written
    // in the calling instance's scope.
    bool callee_receiver_instance { };
    // The invocation identity of the lowering of the callable a frame point
    // belongs to (0 for other points): the debug locals of that lowering
    // carry the same number.
    std::uint32_t callee_lowering { };

    DebugPoint() = default;
    DebugPoint(
        const DebugPointKind point_kind,
        SourceLocation point_source,
        InternedString point_scope = { },
        InternedString point_callee = { })
        : kind(point_kind)
        , source(std::move(point_source))
        , scope(std::move(point_scope))
        , callee(std::move(point_callee))
    {
    }
};

struct Assert {
    Assert() = default;
    Assert(
        const RegisterId assertion_condition,
        InternedString assertion_message,
        const AssertionSeverity assertion_severity,
        SourceLocation assertion_source,
        const RunTimeCheck assertion_check = RunTimeCheck::none)
        : source(std::move(assertion_source))
        , message(std::move(assertion_message))
        , condition(assertion_condition)
        , severity(assertion_severity)
        , check(assertion_check)
    {
    }

    SourceLocation source;
    InternedString message;
    RegisterId condition { };
    AssertionSeverity severity { AssertionSeverity::error };
    /// A language check (an access dereference) rather than a user
    /// assertion: its failure is a FSIM-RUN-CHECK error, not a report.
    RunTimeCheck check { RunTimeCheck::none };
    /// The length check converts a function's returned value into the
    /// result the call's context gave it: the calling statement's check
    /// (statement_source, F-K-V178).
    bool result_conversion { };
};

inline auto archive_fields(const Assert& assertion)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = assertion;
    return std::tie(
        assertion.condition, assertion.message,
        assertion.severity, assertion.source, assertion.check,
        assertion.result_conversion);
}

inline auto archive_fields(Assert& assertion)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = assertion;
    return std::tie(
        assertion.condition, assertion.message,
        assertion.severity, assertion.source, assertion.check,
        assertion.result_conversion);
}

/// Emit already-formatted language output synchronously on the simulation
/// thread. The embedding layer owns the destination stream.
struct Display {
    std::string text;
    bool newline { true };
    bool postponed { };
    /// The attempt-start report of a concurrent assertion evaluator (IEEE
    /// 1800-2023 39.4.2 cbAssertionStart): it does nothing until a library
    /// registers an attempt callback (Interpreter::bind_assertion_start_
    /// reports), so other runs pay nothing per attempt.
    bool inert { };
};

/// A display or report action a concurrent assertion replays when the end
/// of simulation resolves one of its attempts (IEEE 1800-2023 16.12.2).
struct SvaReplayedActionRecord {
    bool report { };
    AssertionSeverity severity { AssertionSeverity::error };
    bool newline { true };
    std::string text;
    SourceLocation source;
};

/// One outcome of a concurrent assertion monitor's attempt
/// (support::SvaMarkerKind::outcome; 16.14, 39.4.2).
struct SvaOutcomeRequest {
    support::SvaOutcome outcome { support::SvaOutcome::pass };
    support::SvaDirective directive { support::SvaDirective::assertion };
    std::uint32_t slot { };
    std::string name;
};

/// The actions replayed for an attempt the end of simulation resolves
/// (support::SvaMarkerKind::pending).
struct SvaPendingRequest {
    support::SvaOutcome outcome { support::SvaOutcome::failure };
    support::SvaDirective directive { support::SvaDirective::assertion };
    std::uint32_t slot { };
    std::string name;
    std::vector<SvaReplayedActionRecord> actions;
};

/// $printtimescale with a hierarchical name written as an argument (IEEE
/// 1800-2023 20.4.1), resolved by the host from the calling instance.
struct PrintTimescaleRequest {
    std::string target;
};

enum class ScopeTaskKind : std::uint8_t {
    scope,
    showscopes,
    showvars,
};

/// $scope, $showscopes and $showvars (IEEE 1800-2023 D.11-D.13).
struct ScopeTaskRequest {
    ScopeTaskKind task { ScopeTaskKind::scope };
    // The enclosing task and named blocks of the call, outermost first,
    // dot-separated (23.8).
    std::string lexical_scope;
    // $scope: the name written.
    std::string name;
    // $showscopes: a nonzero argument.
    bool all_levels { };
    // $showvars: the names written, a select naming its whole vector.
    std::vector<std::string> variables;
};

enum class SimulationControlKind : std::uint8_t {
    save,
    incsave,
    restart,
    reset,
};

/// $save, $incsave, $restart and $reset (IEEE 1800-2023 D.8, D.9); $reset's
/// stop_value, reset_value and diagnostics_value are the request's
/// arguments 0 to 2.
struct SimulationControlRequest {
    SimulationControlKind kind { SimulationControlKind::save };
    std::string file;
};

enum class AssertionControlTask : std::uint8_t {
    assertcontrol,
    asserton,
    assertoff,
    assertkill,
    assertpasson,
    assertpassoff,
    assertfailon,
    assertfailoff,
    assertnonvacuouson,
    assertvacuousoff,
};

/// $assertcontrol and the convenience tasks (IEEE 1800-2023 20.11). The
/// integer arguments are the request's arguments: control_type 0,
/// assertion_type 1, directive_type 2 and levels 3.
struct AssertionControlRequest {
    AssertionControlTask task { AssertionControlTask::assertcontrol };
    // The call's list of scopes and assertions, by its number in the
    // calling design process's assertion controls (DesignIR
    // ProcessAssertionControls, resolved at elaboration; gate BE R5); none
    // for a call without a list.
    std::optional<std::uint32_t> list;
    // Where the host reports a control_type outside Table 20-5 or a
    // negative levels argument.
    SourceLocation call;
};

/// A covergroup instance's start() or stop() (IEEE 1800-2023 19.8). An
/// object of a class's covergroup has no identity: argument 0 is its handle.
struct CoverageControlRequest {
    bool start { };
    std::string identity;
};

using HostRequestRecord = std::variant<SvaOutcomeRequest, SvaPendingRequest,
    PrintTimescaleRequest, ScopeTaskRequest, SimulationControlRequest,
    AssertionControlRequest, CoverageControlRequest>;

/// One integer argument of a host request: a 32-bit register read as a
/// signed value when the request runs.
struct HostRequestArgument {
    std::uint8_t position { };
    RegisterId source { };
};

/// A request a process makes of the embedding layer, which owns the state
/// it acts on: the assertion and coverage reports, the assertion API,
/// interactive scope, save and restart.
struct HostRequest {
    HostRequestRecord request;
    std::vector<HostRequestArgument> arguments;
    /// An attempt-start report of an evaluator (as Display::inert): it does
    /// nothing until a library registers an attempt callback.
    bool inert { };
};

/// The most arguments a host request carries.
inline constexpr std::size_t host_request_argument_limit = 4U;

enum class OutputFormat : std::uint8_t {
    binary,
    hexadecimal,
    octal,
    decimal,
    character,
    string,
    real_scientific,
    real_fixed,
    real_general,
    time,
    unformatted2,
    unformatted4,
    // VHDL CHARACTER positions held as packed bytes, leftmost first (a
    // STRING element of a composite, IEEE 1076-2008 5.3.2.1): each byte is
    // one character as it is, NUL included (`string` is the SystemVerilog
    // display conversion, which shows a zero byte as a space).
    vhdl_characters,
};

/// Format one runtime value between literal prefix/suffix text.
struct FormatDisplay {
    RegisterId source { };
    OutputFormat format { OutputFormat::binary };
    std::string prefix;
    std::string suffix;
    bool newline { true };
    bool postponed { };
    bool signed_decimal { };
    bool suppress_leading_zero { };
    std::uint32_t minimum_width { };
    bool left_justify { };
    bool zero_pad { };
    SystemVerilogScalarKind scalar_kind { SystemVerilogScalarKind::None };
    // %e/%f/%g digits after the point; the maximum value is automatic.
    std::uint32_t precision { std::numeric_limits<std::uint32_t>::max() };
    // For %t of an integral value: its time unit (IEEE 1800-2017
    // 21.2.1.3); zero when unknown.
    std::uint64_t time_unit_femtoseconds { };
};

struct StringDisplay {
    StringRegisterId source { };
    std::string prefix;
    std::string suffix;
    bool newline { true };
    bool postponed { };
};

/// Emit the current global simulation tick between literal prefix/suffix
/// text. The tick is captured when this operation executes.
struct TimeDisplay {
    std::string prefix;
    std::string suffix;
    bool newline { true };
    bool postponed { };
    std::uint32_t minimum_width { };
    bool left_justify { };
    bool zero_pad { };
    bool use_timeformat_width { };
};

enum class MonitorValueKind : std::uint8_t {
    signal,
    time,
    // $time, $stime, or $realtime evaluated when the monitor prints; a time
    // change alone does not trigger it (IEEE 1800-2017 21.2.3).
    simulation_time,
};

struct MonitorValue {
    MonitorValueKind kind { MonitorValueKind::signal };
    SignalRef signal { };
    OutputFormat format { OutputFormat::decimal };
    std::string prefix;
    bool signed_decimal { };
    bool suppress_leading_zero { };
    std::uint32_t minimum_width { };
    bool left_justify { };
    bool zero_pad { };
    SystemVerilogScalarKind scalar_kind { SystemVerilogScalarKind::None };
    bool use_timeformat_width { };
    ::fsim::runtime::SystemVerilogTimeFunction time_function {
        ::fsim::runtime::SystemVerilogTimeFunction::Time
    };
    std::uint64_t time_unit_femtoseconds { };
    std::uint64_t time_precision_femtoseconds { };
    // `%v`: the signal's strength text instead of its formatted value.
    bool strength { };
};

/// Replace the global Verilog/SystemVerilog monitor registration and publish
/// its current value once in the postponed phase.
struct MonitorInstall {
    std::vector<MonitorValue> values;
    std::string trailing_text;
    bool newline { true };
    bool one_shot { };
    std::optional<RegisterId> file_handle;
};

/// Enable or disable the current monitor without discarding its registration.
struct MonitorControl {
    bool enabled { };
};

/// Replace the simulation-wide SystemVerilog %t formatting profile. Units is
/// the decimal exponent relative to seconds (-15 through 0), precision is the
/// number of fractional digits, and minimum_width includes the suffix.
struct TimeFormatControl {
    RegisterId units { };
    RegisterId precision { };
    StringRegisterId suffix { };
    RegisterId minimum_width { };
};

/// Query the ordered simulation command line for a plusarg. The query is a
/// byte string without the leading '+'. When selected is present, the first
/// matching complete plusarg is copied there for a following formatted scan.
struct PlusArgSelect {
    RegisterId destination { };
    StringRegisterId query { };
    std::optional<StringRegisterId> selected;
    // `query` is a $value$plusargs user string whose plusarg string precedes
    // its one conversion (IEEE 1800-2017 21.6).
    bool format_query { };
    /// Not a plusarg query: the destination reads a value the host keeps for
    /// the running design. 1 is $reset_count and 2 is $reset_value (IEEE
    /// 1800-2023 D.8); `query` is unused then. Zero is the plusarg query.
    std::uint8_t host_value { };
};

/// Execute the standard SystemVerilog $system host boundary. An absent command
/// preserves the C system(NULL) query, while an absent destination represents
/// task use where the raw C int return value is discarded.
struct SystemCommand {
    std::optional<StringRegisterId> command;
    std::optional<RegisterId> destination;
};

enum class VcdControlKind : std::uint8_t {
    file,
    variables,
    begin_variables,
    off,
    on,
    all,
    limit,
    flush,
    ports,
    begin_ports,
    ports_off,
    ports_on,
    ports_all,
    ports_limit,
    ports_flush,
};

/// Control the IEEE four-state value-change dump owned by the HDL model.
/// Hierarchy selections retain their source spelling and are resolved by the
/// application against DesignIR when all same-time $dumpvars calls have run.
struct VcdControl {
    VcdControlKind kind { VcdControlKind::variables };
    std::optional<StringRegisterId> filename;
    std::optional<RegisterId> value;
    std::vector<std::string> selections;
    std::string scope;
};

struct VcdControlEvent {
    VcdControlKind kind { VcdControlKind::variables };
    std::string filename;
    std::uint64_t value { };
    std::vector<std::string> selections;
    std::string scope;
    SimulationTick time { };
    std::uint64_t delta { };
};

enum class CoverageDatabaseControlKind : std::uint8_t {
    set_name,
    load,
};

/// Select the final functional-coverage database or merge a previously saved
/// database into the live elaborated coverage state.
struct CoverageDatabaseControl {
    CoverageDatabaseControlKind kind {
        CoverageDatabaseControlKind::set_name
    };
    StringRegisterId filename { };
};

struct CoverageDatabaseControlEvent {
    CoverageDatabaseControlKind kind {
        CoverageDatabaseControlKind::set_name
    };
    std::string filename;
};

enum class StochasticQueueKind : std::uint8_t {
    initialize,
    add,
    remove,
    full,
    examine,
};

/// Execute one IEEE stochastic queue operation. All operands use the standard
/// 32-bit signed integer profile. Optional fields are present only for the
/// operation kinds which consume or produce them.
struct StochasticQueueOperation {
    StochasticQueueKind kind { StochasticQueueKind::initialize };
    RegisterId queue_id { };
    RareOptionalId<RegisterId> queue_type;
    RareOptionalId<RegisterId> maximum_length;
    RareOptionalId<RegisterId> job_id;
    RareOptionalId<RegisterId> information_id;
    RareOptionalId<RegisterId> statistic_code;
    RareOptionalId<RegisterId> statistic_value;
    RegisterId status { };
    RareOptionalId<RegisterId> result;
};

enum class SvaKind : std::uint8_t {
    // Advance the monitor one clock tick; result := the number of outcomes.
    tick,
    // result := the next outcome (runtime::sva::Outcome).
    outcome,
    // result := the assertion control word (semantic::sva::control_on and
    // the others, IEEE 1800-2023 20.11) of the process's control site
    // `site`; `plan` describes the site (`type|directive|name`). It reads
    // no signal and creates no monitor.
    control,
    // The local-variable requests of the monitor of `site` (IEEE 1800-2023
    // 16.10; sva::Monitor::pending_requests): after a tick that returned
    // -n, request r (0 <= r < n, the 32-bit register `start`) asks for the
    // value of one expression for one thread's valuation of the locals.
    // request: result (32 bits) := the expression's number.
    request,
    // local: result := the value of local `guard_count` in the valuation
    // of request `start` (the local's width, four-state).
    local,
    // answer: the value of request `start` := register `guards`
    // (`guard_count` bits); result (32 bits) := 0.
    answer,
    // The next subroutine call attached to a sequence that the last
    // completed tick queued (IEEE 1800-2023 16.11; sva::Monitor::take_call):
    // result (32 bits) := its number plus one, 0 when none is left. Its
    // local variables are then read with `local` at request 0xffffffff.
    call,
};

/// The concurrent-property monitor of one assertion directive (IEEE
/// 1800-2017 16.14). The process owning the operation owns the monitor; the
/// first tick creates it from `plan` (an encoded semantic::sva::Plan) and the
/// per-instance `bounds`. `guards` packs the sampled guard values, guard i in
/// bit i; `start` and `disabled` are 1-bit flags. `result` is 32 bits. A
/// control read (SvaKind::control) uses only `site`, `plan` and `result`;
/// its sites are numbered apart from the monitors' sites.
/// `disable_signal`, on a directive's tick, is the 1-bit signal its
/// `disabled` operand reads: the disable condition's truth with current
/// values (IEEE 1800-2023 16.12). The host watches it through its commit
/// path, and each time it becomes 1 the running attempts of the monitor end
/// in the disabled state at once, between the ticks too (Monitor::
/// disable_running); the tick still disables the attempt that starts while
/// it is 1.
/// `wake_signal`, on the tick of a monitor that also evaluates at time steps
/// without a tick of its clock (its plan reads its one clock's tick as a
/// guard, as a multiclocked plan does), is the 1-bit signal the process waits
/// for besides its clock: the host toggles it at the start of such a time
/// step while an attempt of the monitor is in progress, after
/// `abort_signal` (the truth of its asynchronous abort conditions, IEEE
/// 1800-2023 16.12.14) changed in an earlier time step, or at every time
/// step with semantic::sva::monitor_every_step in `monitor_flags` (a disable
/// or abort condition no net follows, 16.12). The tick of such an
/// evaluation applies only the asynchronous aborts, with sampled values,
/// and the disable condition. semantic::sva::monitor_expect marks an expect
/// statement's monitor (16.17): an attempt its disable net ends between the
/// ticks reports the disabled outcome, which ends the statement.
/// A tick of a plan with local variables (16.10) gives -n when it needs n
/// values of local-variable expressions it was not given: the attempt state
/// is unchanged, and the process answers each request (SvaKind::request,
/// local, answer) and runs the tick again. The local read takes the request
/// in `start` and the local's number in `guard_count`; its result has the
/// local's width. The answer takes the request in `start` and the value in
/// `guards`, `guard_count` bits wide.
struct SvaOperation {
    SvaKind kind { SvaKind::tick };
    std::uint32_t site { };
    std::string plan;
    RegisterId guards { };
    std::uint32_t guard_count { };
    RegisterId start { };
    RegisterId disabled { };
    std::vector<RegisterId> bounds;
    RegisterId result { };
    RareOptionalId<SignalRef> disable_signal;
    RareOptionalId<SignalRef> wake_signal;
    RareOptionalId<SignalRef> abort_signal;
    std::uint8_t monitor_flags { };
};

enum class PlaLogicKind : std::uint8_t {
    and_logic,
    nand_logic,
    or_logic,
    nor_logic,
};

/// Evaluate one IEEE programmable-logic-array personality. The fixed memory
/// contains one input-width word per output bit in declared array order.
struct PlaEvaluate {
    ContainerObjectId memory { };
    RegisterId input { };
    RegisterId output { };
    std::uint32_t input_width { };
    std::uint32_t output_width { };
    PlaLogicKind logic { PlaLogicKind::and_logic };
    bool plane { };
};

/// Sample one resolved SystemVerilog covergroup instance through the host
/// coverage service. Packed actuals retain their complete four/nine-state
/// register values; signed_actuals carries only source sizing semantics.
enum class CoverageSampleTrigger : std::uint8_t {
    explicit_sample,
    procedural,
    event
};

struct CoverageSample {
    std::string instance_identity;
    std::vector<RegisterId> actuals;
    std::vector<std::uint32_t> actual_widths;
    std::vector<std::uint8_t> signed_actuals;
    std::vector<frontend::SystemVerilogScalarKind> scalar_kinds;
    CoverageSampleTrigger trigger { CoverageSampleTrigger::explicit_sample };
    // Per actual, the named values of its enumeration type at the type's
    // width, or none: the automatic bins of an enumeration coverpoint
    // (IEEE 1800-2023 19.5.3). Empty when no actual is an enumeration.
    std::vector<std::vector<std::uint64_t>> enum_values;
};

enum class CoverageQueryKind : std::uint8_t {
    // `$get_coverage()`: the overall coverage of every covergroup type
    // (IEEE 1800-2023 19.9).
    overall_type,
    // `get_coverage()` of a covergroup variable: the coverage of the
    // covergroup type named by `identity` (IEEE 1800-2023 19.8).
    covergroup_type,
    // `get_inst_coverage()` of a covergroup variable: the coverage of the
    // instance whose runtime identity is `identity` (IEEE 1800-2023 19.8).
    covergroup_instance,
    // `new` of a class's covergroup (IEEE 1800-2023 19.4): constructs an
    // object of the covergroup whose declaration identity is `identity`; the
    // destination receives its 64-bit handle, never 0 (null).
    covergroup_new,
    // `get_inst_coverage()` of the covergroup object whose handle the
    // `object` register holds.
    covergroup_object,
};

/// Query the simulation-owned functional coverage. The destination
/// receives the exact 64-bit SystemVerilog real payload for a percentage in
/// the inclusive range 0 through 100. The covergroup kinds name their
/// subject by `identity`; the overall kinds leave it empty. `item` selects,
/// for a covergroup kind, the covergroup (0) or its coverage declaration
/// item - 1, a coverpoint or cross whose get_coverage() or
/// get_inst_coverage() it is (IEEE 1800-2023 19.9, Table 19-5).
struct CoverageQuery {
    RegisterId destination { };
    CoverageQueryKind kind { CoverageQueryKind::overall_type };
    std::string identity { };
    std::uint32_t item { };
    RegisterId object { };
    /// For covergroup_type and covergroup_new of a covergroup of a
    /// parameterized class: the specialization of the class (8.25).
    std::string class_specialization { };

    /// Whether the kind reads `object`.
    [[nodiscard]] bool of_object() const noexcept
    {
        return kind == CoverageQueryKind::covergroup_object;
    }

    /// Whether the kind names its subject as it must.
    [[nodiscard]] bool valid() const noexcept
    {
        switch (kind) {
        case CoverageQueryKind::covergroup_type:
        case CoverageQueryKind::covergroup_instance:
        case CoverageQueryKind::covergroup_new:
            return !identity.empty();
        case CoverageQueryKind::overall_type:
        case CoverageQueryKind::covergroup_object:
            return true;
        default:
            return kind < CoverageQueryKind::covergroup_type;
        }
    }
};

/// A read (`write` false) or procedural assignment of one instance option
/// (IEEE 1800-2023 19.7) of the covergroup instance whose runtime identity
/// is `identity`, or, when `type_scope`, of one type option (19.7.1) of the
/// covergroup type whose declaration identity is `identity`: the
/// covergroup's own option (item 0) or that of its coverage declaration
/// item - 1. An integral option's value is the 32-bit `value` register, a
/// signed `int` (a `bit` option is its low bit); a string option's (name,
/// comment) is the `text` register. A `nonblocking` assignment (`<=`)
/// takes the value it evaluates when it executes and sets the option in the
/// NBA region (10.4.2).
struct CoverageOption {
    bool write { };
    support::CoverageOption option { support::CoverageOption::weight };
    std::uint32_t item { };
    std::string identity { };
    RegisterId value { };
    StringRegisterId text { };
    bool nonblocking { };
    bool type_scope { };
    /// The handle of the covergroup object, when of_object().
    RegisterId object { };
    /// For a type option of a covergroup of a parameterized class: the
    /// specialization of the class (8.25).
    std::string class_specialization { };

    /// Whether the option is one of an object of a class's covergroup, which
    /// has no identity.
    [[nodiscard]] bool of_object() const noexcept { return identity.empty(); }
};

/// One VHDL-2019 STD.ENV PSL query or control request. Queries own a
/// destination, SET_PSL_COVER_ASSERT owns an enable operand, and
/// CLEAR_PSL_STATE owns neither. The scheduler-owned PSL engine remains the
/// single state authority for interpreted and compiled execution.
enum class VhdlPslApiKind : std::uint8_t {
    assert_failed,
    is_covered,
    get_cover_assert,
    is_assert_covered,
    set_cover_assert,
    clear_state,
};

struct VhdlPslApi {
    VhdlPslApiKind kind { VhdlPslApiKind::assert_failed };
    std::optional<RegisterId> destination;
    std::optional<RegisterId> enable;

    friend bool operator==(const VhdlPslApi&, const VhdlPslApi&) = default;
};

inline auto archive_fields(const VhdlPslApi& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.kind, operation.destination, operation.enable);
}

inline auto archive_fields(VhdlPslApi& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.kind, operation.destination, operation.enable);
}

/// The sampling of the PSL directives of one clock of a VHDL unit (gate BD2
/// F-K-V123; IEEE 1850-2010 5.3, 6.1.1.1): `leaves` hold the group's leaf
/// truths (1-bit conditions, IEEE 1076-2019 9.2.9), the first at position
/// `leaf_base` of sampling group `group` of the running process's unit, and
/// `reports` the group's report Strings (1850 5.1.5). `asynchronous`: the
/// condition of an async_abort (1850 6.2.1.5.1) sampled when it changes,
/// not a tick. The application's PSL engine runs the monitors.
struct VhdlPslSample {
    std::uint32_t group { };
    std::uint32_t leaf_base { };
    bool asynchronous { };
    std::vector<RegisterId> leaves;
    std::vector<StringRegisterId> reports;

    friend bool operator==(const VhdlPslSample&, const VhdlPslSample&) = default;
};

inline auto archive_fields(const VhdlPslSample& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4] = operation;
    return std::tie(operation.group, operation.leaf_base,
        operation.asynchronous, operation.leaves, operation.reports);
}

inline auto archive_fields(VhdlPslSample& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4] = operation;
    return std::tie(operation.group, operation.leaf_base,
        operation.asynchronous, operation.leaves, operation.reports);
}

/// Scheduler-owned VHDL-2019 report/assert control and query service.
enum class VhdlAssertApiKind : std::uint8_t {
    is_failed,
    get_count,
    clear,
    set_enable,
    get_enable,
    set_format,
    get_format,
    set_read_severity,
    get_read_severity,
    record_read_failure,
};

struct VhdlAssertApi {
    VhdlAssertApiKind kind { VhdlAssertApiKind::is_failed };
    std::optional<RegisterId> destination;
    std::optional<StringRegisterId> string_destination;
    std::optional<RegisterId> level;
    std::optional<RegisterId> enable;
    std::optional<StringRegisterId> format;
    std::optional<RegisterId> valid;
    SourceLocation source;

    friend bool operator==(const VhdlAssertApi&, const VhdlAssertApi&) = default;
};

inline auto archive_fields(const VhdlAssertApi& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7] = operation;
    return std::tie(operation.kind, operation.destination,
        operation.string_destination, operation.level, operation.enable,
        operation.format, operation.valid, operation.source);
}

inline auto archive_fields(VhdlAssertApi& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7] = operation;
    return std::tie(operation.kind, operation.destination,
        operation.string_destination, operation.level, operation.enable,
        operation.format, operation.valid, operation.source);
}

/// Immutable VHDL-2019 reflection metadata carried by the executable design.
/// Runtime mirror objects copy this descriptor and the reflected value; they
/// never retain frontend pointers or expose host addresses.
enum class VhdlReflectionClass : std::uint8_t {
    enumeration,
    integer,
    floating,
    physical,
    record,
    array,
    access,
    file,
    protected_type,
};

struct VhdlReflectionRange {
    std::int64_t left { };
    std::int64_t right { };
    bool ascending { };

    friend bool operator==(
        const VhdlReflectionRange&, const VhdlReflectionRange&) = default;
};

inline auto archive_fields(const VhdlReflectionRange& range)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = range;
    return std::tie(range.left, range.right, range.ascending);
}

inline auto archive_fields(VhdlReflectionRange& range)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = range;
    return std::tie(range.left, range.right, range.ascending);
}

struct VhdlReflectionType {
    VhdlReflectionClass type_class { VhdlReflectionClass::integer };
    std::string simple_name;
    std::uint32_t packed_width { };
    bool signed_value { };
    std::uint64_t lsb_offset { };
    std::vector<VhdlReflectionRange> ranges;
    std::vector<std::string> names;
    std::vector<std::uint64_t> scales;
    std::vector<VhdlReflectionType> children;

    friend bool operator==(
        const VhdlReflectionType&, const VhdlReflectionType&) = default;
};

inline auto archive_fields(const VhdlReflectionType& type)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8] = type;
    return std::tie(type.type_class, type.simple_name, type.packed_width,
        type.signed_value, type.lsb_offset, type.ranges, type.names,
        type.scales, type.children);
}

inline auto archive_fields(VhdlReflectionType& type)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8] = type;
    return std::tie(type.type_class, type.simple_name, type.packed_width,
        type.signed_value, type.lsb_offset, type.ranges, type.names,
        type.scales, type.children);
}

enum class VhdlReflectionApiKind : std::uint8_t {
    create_subtype,
    create_value,
    get_type_class,
    get_subtype_mirror,
    convert,
    convert_generic,
    simple_name,
    enumeration_literal,
    pos,
    image,
    left,
    right,
    low,
    high,
    length,
    ascending,
    value,
    units_length,
    unit_name,
    unit_index,
    scale,
    record_element_name,
    record_element_index,
    record_element_subtype,
    aggregate_get,
    dimensions,
    array_index_subtype,
    array_element_subtype,
    access_get,
    is_null,
    designated_subtype,
    file_logical_name,
    file_open_kind,
};

/// One exact STD.REFLECTION mirror creation or protected-method query.
/// Mirror handles are bounded 32-bit access values. `source` is copied when a
/// value mirror is created; query arguments are either packed or string and
/// results are written to exactly one destination family.
struct VhdlReflectionApi {
    VhdlReflectionApiKind kind { VhdlReflectionApiKind::create_subtype };
    std::optional<RegisterId> destination;
    std::optional<StringRegisterId> string_destination;
    std::optional<RegisterId> receiver;
    std::optional<RegisterId> source;
    std::optional<ContainerRegisterId> access_heap;
    RareVector<RegisterId> arguments;
    std::optional<StringRegisterId> string_argument;
    std::uint32_t result_width { };
    VhdlReflectionType type;
    SourceLocation source_location;

    friend bool operator==(
        const VhdlReflectionApi&, const VhdlReflectionApi&) = default;
};

inline auto archive_fields(const VhdlReflectionApi& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10] = operation;
    return std::tie(operation.kind, operation.destination,
        operation.string_destination, operation.receiver, operation.source,
        operation.access_heap, operation.arguments, operation.string_argument,
        operation.result_width,
        operation.type,
        operation.source_location);
}

inline auto archive_fields(VhdlReflectionApi& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10] = operation;
    return std::tie(operation.kind, operation.destination,
        operation.string_destination, operation.receiver, operation.source,
        operation.access_heap, operation.arguments, operation.string_argument,
        operation.result_width,
        operation.type,
        operation.source_location);
}

enum class SystemVerilogCoverageCommand : std::int32_t {
    start = 0,
    stop = 1,
    reset = 2,
    check = 3,
};

enum class SystemVerilogCoverageScope : std::int32_t {
    module = 10,
    hierarchy = 11,
};

enum class SystemVerilogCoverageType : std::int32_t {
    assertion = 20,
    fsm_state = 21,
    statement = 22,
    toggle = 23,
};

enum class SystemVerilogCoverageStatus : std::int32_t {
    overflow = -2,
    error = -1,
    no_coverage = 0,
    ok = 1,
    partial = 2,
};

struct CoverageControlEvent {
    std::int32_t command { };
    std::int32_t coverage_type { };
    std::int32_t scope { };
    std::string selector;
    std::string instance_context;
    bool selector_is_instance { };
};

/// Execute the standardized SystemVerilog coverage control for one module
/// definition name or one elaborated instance path.
struct CoverageControl {
    RegisterId destination { };
    RegisterId command { };
    RegisterId coverage_type { };
    RegisterId scope { };
    StringRegisterId selector { };
    std::string instance_context;
    bool selector_is_instance { };
};

enum class SystemVerilogCoverageAccessKind : std::uint8_t {
    get,
    get_max,
    merge,
    save,
};

struct CoverageAccessEvent {
    SystemVerilogCoverageAccessKind kind {
        SystemVerilogCoverageAccessKind::get
    };
    std::int32_t coverage_type { };
    std::optional<std::int32_t> scope;
    std::string selector;
    std::string instance_context;
    bool selector_is_instance { };
    std::string filename;
};

/// Query one selected standardized coverage view, or persist the aggregate
/// database for one coverage family.
struct CoverageAccess {
    RegisterId destination { };
    SystemVerilogCoverageAccessKind kind {
        SystemVerilogCoverageAccessKind::get
    };
    RegisterId coverage_type { };
    std::optional<RegisterId> scope;
    std::optional<StringRegisterId> selector;
    std::string instance_context;
    bool selector_is_instance { };
    std::optional<StringRegisterId> filename;
};

/// Record one hit against the exact code-coverage point and dense counter
/// owned by the elaborated design instance. This operation intentionally has
/// no register, signal, object, or scheduling operand.
struct CodeCoverageHit {
    ::fsim::runtime::CodeCoveragePointId point;
    ::fsim::runtime::CodeCoverageMetric metric {
        ::fsim::runtime::CodeCoverageMetric::Statement
    };
    ::fsim::runtime::CodeCoverageCounterId counter;

    friend constexpr bool operator==(
        const CodeCoverageHit&, const CodeCoverageHit&) = default;
};

/// Count the bit transitions of one toggle-covered object between two
/// samples of its value. `points` and `counters` hold, per bit from the
/// least significant, its rise point then its fall point; elaboration binds
/// `counters` to the owning instance's inventory.
struct CodeCoverageToggle {
    RegisterId previous { };
    RegisterId current { };
    std::vector<::fsim::runtime::CodeCoveragePointId> points;
    std::vector<::fsim::runtime::CodeCoverageCounterId> counters;

    friend bool operator==(
        const CodeCoverageToggle&, const CodeCoverageToggle&) = default;
};

enum class RandomKind : std::uint8_t {
    urandom,
    random,
    urandom_range,
};

/// Produce one deterministic 32-bit random value from the current process's
/// project-seeded stream.
struct RandomValue {
    RegisterId destination { };
    RandomKind kind { RandomKind::urandom };
    std::optional<RegisterId> maximum;
    std::optional<RegisterId> minimum;
};

enum class RandomDistributionKind : std::uint8_t {
    uniform,
    normal,
    exponential,
    poisson,
    chi_square,
    student_t,
    erlang,
};

/// Evaluate one IEEE random-distribution system function. Seed is an inout
/// 32-bit signed integer; first and optional second are the distribution
/// parameters after the seed argument.
struct RandomDistribution {
    RegisterId destination { };
    RegisterId seed { };
    RandomDistributionKind kind { RandomDistributionKind::uniform };
    RegisterId first { };
    std::optional<RegisterId> second;
    SourceLocation source;
};

/// One scheduler-owned VHDL-2019 STD.ENV data/time operation. REAL values use
/// the existing binary64 scalar payload; TIME_RECORD uses its exact 515-bit
/// packed record layout. Optional operands distinguish the standardized
/// overloads without embedding host time or timezone data in persisted SimIR.
enum class VhdlEnvironmentTimeKind : std::uint8_t {
    current_local,
    current_utc,
    current_epoch,
    local_from_epoch,
    utc_from_epoch,
    epoch_from_local,
    local_from_utc_record,
    utc_from_local_record,
    add_seconds,
    subtract_seconds,
    reverse_subtract_seconds,
    difference_seconds,
    time_to_seconds,
    seconds_to_time,
};

struct VhdlEnvironmentTime {
    VhdlEnvironmentTimeKind kind { VhdlEnvironmentTimeKind::current_local };
    RegisterId destination { };
    std::optional<RegisterId> first;
    std::optional<RegisterId> second;

    friend bool operator==(const VhdlEnvironmentTime&,
        const VhdlEnvironmentTime&) = default;
};

inline auto archive_fields(const VhdlEnvironmentTime& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3] = operation;
    return std::tie(operation.kind, operation.destination,
        operation.first, operation.second);
}

inline auto archive_fields(VhdlEnvironmentTime& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3] = operation;
    return std::tie(operation.kind, operation.destination,
        operation.first, operation.second);
}

struct VhdlEnvironmentTimeToString {
    StringRegisterId destination { };
    RegisterId record { };
    RegisterId fractional_digits { };

    friend bool operator==(const VhdlEnvironmentTimeToString&,
        const VhdlEnvironmentTimeToString&) = default;
};

inline auto archive_fields(const VhdlEnvironmentTimeToString& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.destination, operation.record,
        operation.fractional_digits);
}

inline auto archive_fields(VhdlEnvironmentTimeToString& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.destination, operation.record,
        operation.fractional_digits);
}

/// One bounded VHDL-2019 STD.ENV directory operation. Directory values use a
/// string container whose first element is the canonical name and whose
/// remaining elements are the deterministically ordered item names.
enum class VhdlEnvironmentDirectoryKind : std::uint8_t {
    open,
    close,
    item_exists,
    item_is_directory,
    item_is_file,
    set_working_directory,
    get_working_directory,
    separator,
    create_directory,
    delete_directory,
    delete_file,
};

struct VhdlEnvironmentDirectory {
    VhdlEnvironmentDirectoryKind kind {
        VhdlEnvironmentDirectoryKind::item_exists
    };
    std::optional<RegisterId> result;
    std::optional<StringRegisterId> string_result;
    std::optional<ContainerRegisterId> directory;
    std::optional<StringRegisterId> path;
    std::optional<RegisterId> option;

    friend bool operator==(const VhdlEnvironmentDirectory&,
        const VhdlEnvironmentDirectory&) = default;
};

inline auto archive_fields(const VhdlEnvironmentDirectory& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = operation;
    return std::tie(operation.kind, operation.result,
        operation.string_result, operation.directory,
        operation.path, operation.option);
}

inline auto archive_fields(VhdlEnvironmentDirectory& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = operation;
    return std::tie(operation.kind, operation.result,
        operation.string_result, operation.directory,
        operation.path, operation.option);
}

/// Runtime query for one VHDL-2019 STD.ENV environment variable. Tool and
/// language identity functions lower to deterministic string constants.
struct VhdlEnvironmentGetenv {
    StringRegisterId destination { };
    StringRegisterId name { };
    // '1' when the variable (or conditional analysis identifier) is
    // defined: the LINE form returns null otherwise (IEEE 1076-2019 16.5.6).
    std::optional<RegisterId> defined;

    friend bool operator==(const VhdlEnvironmentGetenv&,
        const VhdlEnvironmentGetenv&) = default;
};

inline auto archive_fields(const VhdlEnvironmentGetenv& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.destination, operation.name, operation.defined);
}

inline auto archive_fields(VhdlEnvironmentGetenv& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.destination, operation.name, operation.defined);
}

/// One value of a run-time format: a string register, or a packed register
/// of `width` bits with its signedness and scalar kind.
struct RuntimeFormatArgument {
    std::uint32_t value { };
    bool string { };
    std::uint32_t width { };
    bool is_signed { };
    SystemVerilogScalarKind scalar_kind { SystemVerilogScalarKind::None };
    // `$time` itself, which %t shows as the current time.
    bool current_time { };

    friend bool operator==(const RuntimeFormatArgument&,
        const RuntimeFormatArgument&) = default;
};

inline auto archive_fields(const RuntimeFormatArgument& argument)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = argument;
    return std::tie(argument.value, argument.string, argument.width,
        argument.is_signed, argument.scalar_kind, argument.current_time);
}

inline auto archive_fields(RuntimeFormatArgument& argument)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = argument;
    return std::tie(argument.value, argument.string, argument.width,
        argument.is_signed, argument.scalar_kind, argument.current_time);
}

/// $sformat, $sformatf or $swrite whose format is known only at run time
/// (IEEE 1800-2017 21.3.3): the format is parsed as it executes and its
/// conversions take `arguments` in order; `%m` shows `hierarchy` and `%l`
/// `library_cell`.
struct RuntimeStringFormat {
    StringRegisterId destination { };
    StringRegisterId format { };
    std::vector<RuntimeFormatArgument> arguments;
    std::uint64_t time_unit_femtoseconds { };
    std::string hierarchy;
    std::string library_cell;

    friend bool operator==(const RuntimeStringFormat&,
        const RuntimeStringFormat&) = default;
};

inline auto archive_fields(const RuntimeStringFormat& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = operation;
    return std::tie(operation.destination, operation.format,
        operation.arguments, operation.time_unit_femtoseconds,
        operation.hierarchy, operation.library_cell);
}

inline auto archive_fields(RuntimeStringFormat& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = operation;
    return std::tie(operation.destination, operation.format,
        operation.arguments, operation.time_unit_femtoseconds,
        operation.hierarchy, operation.library_cell);
}

/// The `%v` text of a net: each bit's strength and value
/// (IEEE 1800-2017 21.2.1.5).
struct SignalStrengthText {
    StringRegisterId destination { };
    SignalRef signal { };
    // A constant bit or part select (`%v` of `w[2]`): its least
    // significant bit and bit count; zero width is the whole signal.
    std::uint32_t offset { };
    std::uint32_t width { };

    friend bool operator==(const SignalStrengthText&,
        const SignalStrengthText&) = default;
};

inline auto archive_fields(const SignalStrengthText& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3] = operation;
    return std::tie(operation.destination, operation.signal,
        operation.offset, operation.width);
}

inline auto archive_fields(SignalStrengthText& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3] = operation;
    return std::tie(operation.destination, operation.signal,
        operation.offset, operation.width);
}

/// Materialize the VHDL-2019 call path visible at one exact source-level call
/// as a CALL_PATH_VECTOR_PTR-compatible container value.
struct VhdlEnvironmentGetCallPath {
    ContainerRegisterId destination { };
    SourceLocation source;
    InternedString scope;

    friend bool operator==(const VhdlEnvironmentGetCallPath&,
        const VhdlEnvironmentGetCallPath&) = default;
};

inline auto archive_fields(const VhdlEnvironmentGetCallPath& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.destination, operation.source, operation.scope);
}

inline auto archive_fields(VhdlEnvironmentGetCallPath& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2] = operation;
    return std::tie(operation.destination, operation.source, operation.scope);
}

/// Format either the call path visible at one exact source-level call or a
/// previously materialized CALL_PATH_VECTOR_PTR-compatible container.
struct VhdlEnvironmentCallPath {
    StringRegisterId destination { };
    StringRegisterId separator { };
    std::optional<ContainerRegisterId> source_value;
    std::optional<RegisterId> source_index;
    SourceLocation source;
    InternedString scope;

    friend bool operator==(const VhdlEnvironmentCallPath&,
        const VhdlEnvironmentCallPath&) = default;
};

inline auto archive_fields(const VhdlEnvironmentCallPath& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = operation;
    return std::tie(operation.destination, operation.separator,
        operation.source_value, operation.source_index,
        operation.source, operation.scope);
}

inline auto archive_fields(VhdlEnvironmentCallPath& operation)
{
    // Every member is listed: one added and not listed fails the build.
    [[maybe_unused]] auto& [m0, m1, m2, m3, m4, m5] = operation;
    return std::tie(operation.destination, operation.separator,
        operation.source_value, operation.source_index,
        operation.source, operation.scope);
}
#include "fsim/runtime/simir_randomize.hpp"
/// Emit a nonfatal VHDL report with retained severity and source metadata.
struct Report {
    InternedString message;
    AssertionSeverity severity { AssertionSeverity::note };
    SourceLocation source;
    /// A failed language check the lowerer reports (a length or slice
    /// check): a FSIM-RUN-CHECK error, not a report statement.
    RunTimeCheck check { RunTimeCheck::none };
    /// The length check converts a function's returned value into the
    /// result the call's context gave it: the calling statement's check
    /// (statement_source, F-K-V178).
    bool result_conversion { };
};

/// Emit a VHDL assertion/report whose message and severity were evaluated at
/// the statement execution point.
struct StringReport {
    StringRegisterId message { };
    RegisterId severity { };
    SourceLocation source;
    bool standalone { };
};

/// Stop the complete simulation, as requested by `$finish` or an equivalent
/// language construct.
struct Stop {
  /// Optional language-level process status. The scheduler never interprets
  /// it; the embedding application decides how to map it to a host status.
  std::optional<RegisterId> status;

  friend bool operator==(const Stop&, const Stop&) = default;
};

inline auto archive_fields(const Stop& operation) {
  return std::tie(operation.status);
}

inline auto archive_fields(Stop& operation) {
  return std::tie(operation.status);
}

/// Pause simulation at a resumable boundary, as requested by `$stop`.
struct Pause {
  /// Optional language-level process status retained at the safe boundary.
  std::optional<RegisterId> status;

  friend bool operator==(const Pause&, const Pause&) = default;
};

inline auto archive_fields(const Pause& operation) {
  return std::tie(operation.status);
}

inline auto archive_fields(Pause& operation) {
  return std::tie(operation.status);
}

struct Halt {
    bool program_exit { };
};

#include "fsim/runtime/simir_class.hpp"
#include "fsim/runtime/simir_operation_storage.hpp"
