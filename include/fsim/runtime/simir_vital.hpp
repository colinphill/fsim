// SPDX-License-Identifier: Apache-2.0
#pragma once

// Internal declaration fragment included by simir.hpp after common IDs and
// assertion metadata have been declared.

class ProcessExecutionContext;

struct VitalMemoryDeclare {
  RegisterId destination{};
  std::uint64_t word_count{};
  std::uint64_t word_width{};
  std::uint64_t subword_width{};
  StringRegisterId load_file{};
  bool binary{};
  bool embedded_load{};
  std::string embedded_load_text;
  SourceLocation source;
};

enum class VitalTimingCheckKind : std::uint8_t {
  setup_hold,
  recovery_removal,
  period_pulse,
  in_phase_skew,
  out_phase_skew,
};

[[nodiscard]] constexpr std::size_t vital_x01_ordinal(
    const Logic9 value) noexcept {
  if (value == Logic9::zero || value == Logic9::l) return 1U;
  if (value == Logic9::one || value == Logic9::h) return 2U;
  return 0U;
}

[[nodiscard]] constexpr std::uint16_t vital_edge_symbol_mask(
    const Logic9 previous,
    const Logic9 current) noexcept {
  constexpr std::array<std::array<std::uint16_t, 3>, 3> masks{{
      {{0U, 0xDA08U, 0xB504U}},
      {{0xA150U, 0U, 0x8145U}},
      {{0xC2A0U, 0x828AU, 0U}},
  }};
  return masks[vital_x01_ordinal(previous)][vital_x01_ordinal(current)];
}

[[nodiscard]] constexpr bool vital_edge_symbol_matches(
    const Logic9 previous,
    const Logic9 current,
    const std::uint16_t selected_symbols) noexcept {
  return (vital_edge_symbol_mask(previous, current)
          & selected_symbols) != 0U;
}

/// One intrinsic VITAL timing-check call site: the signals it reads as
/// passed and its constant actuals; its instruction index supplies the
/// stable per-call state identity.
struct VitalTimingCheck {
  RegisterId destination{};
  VitalTimingCheckKind kind{VitalTimingCheckKind::setup_hold};
  SignalRef test_signal{};
  std::uint32_t test_offset{};
  std::optional<SignalRef> reference_signal;
  std::uint32_t reference_offset{};
  std::optional<SignalRef> trigger_signal;
  /// An element actual of a signal formal (`TestSignal => s(1)`, IEEE
  /// 1076.4-2000 6.4; a static name, IEEE 1076-2008 6.5.7.1): the element
  /// of the signal the check sees. Its events are that element's (the
  /// interpreter's selection history), not the whole signal's; a Trigger
  /// element is written in place. test_offset and reference_offset are
  /// absolute positions in the signal either way. Set only where the
  /// check reads events or writes the signal (a setup/hold or
  /// recovery/removal check reads values only).
  std::optional<SignalSelection> test_selection;
  std::optional<SignalSelection> reference_selection;
  std::optional<SignalSelection> trigger_selection;
  /// The check's limits (SetupHigh, SetupLow, HoldHigh, HoldLow; Recovery,
  /// Removal; Period, PulseWidthHigh, PulseWidthLow; the four skew limits)
  /// in ticks, signed: VITAL timing constraints are TIME values and may be
  /// negative (negative setup or hold, IEEE 1076.4-2000 8.2.1); TIME'HIGH
  /// (an unconnected skew limit) is the largest value.
  std::array<std::int64_t, 4> limits{};
  /// A limit actual that is not static (a variable of the model): the
  /// 64-bit TIME register the process computes before each call (IEEE
  /// 1076-2008 4.2.2.2); it replaces that slot of `limits` at the call.
  std::array<std::optional<RegisterId>, 4> limit_registers{};
  /// TestDelay and RefDelay, or Signal1Delay and Signal2Delay: the bodies
  /// use them in their arithmetic (InternalTimingCheck's report values, the
  /// period check's detection time, the skew checks' expectations; IEEE
  /// 1076.4-2000 package body :10177-10342, :10720-10848, :10877-11600).
  std::array<SimulationTick, 2> delays{};
  /// The elements of a VitalSetupHoldCheck test signal (the
  /// std_logic_vector overload when more than one, :10455-10610), from the
  /// rightmost at test_offset, and the index of its leftmost element and
  /// its direction, which name an element in a report.
  std::uint32_t test_width{1};
  std::int64_t test_left_index{};
  bool test_descending{};
  std::uint16_t reference_edges{0xffffU};
  bool active_low{};
  bool check_enabled{true};
  /// A CheckEnabled actual that is not static (`CheckEnabled =>
  /// (To_X01(GSR) = '0')`): the BOOLEAN register the process computes
  /// before each call (an IN formal's actual is evaluated at each call,
  /// IEEE 1076-2008 4.2.2.2); the check is enabled when both it and
  /// check_enabled are TRUE.
  std::optional<RegisterId> check_enabled_register;
  std::array<bool, 4> enables{true, true, true, true};
  bool x_on{true};
  bool message_on{true};
  AssertionSeverity severity{AssertionSeverity::warning};
  /// HeaderMsg, and TestSignalName and RefSignalName (Signal1Name and
  /// Signal2Name), of the reports (ReportViolation :10133,
  /// ReportSkewViolation :10850).
  std::string message;
  std::string test_name;
  std::string reference_name;
  SourceLocation source;
};

/// SkewData.ExpectedType (VitalSkewExpectedType, IEEE 1076.4-2000 8.1.5).
enum class VitalSkewExpected : std::uint8_t { none, s1r, s1f, s2r, s2f };

struct VitalTimingState {
  bool initialized{};
  bool last_violation{};
  bool setup_enabled{};
  bool hold_enabled{};
  Logic9 test{Logic9::u};
  Logic9 reference{Logic9::u};
  std::optional<SimulationTick> test_event;
  std::optional<SimulationTick> reference_event;
  /// A VitalMemory period/pulse check's last rising and falling edges.
  std::array<std::optional<SimulationTick>, 2> test_direction;
  /// A vector VitalSetupHoldCheck's TimingData: TestLastA, TestTimeA (no
  /// value: TIME'LEFT, as the allocator leaves it), SetupEnA, HoldEnA and
  /// TestTime (:10455-10610).
  std::vector<Logic9> test_last_elements;
  std::vector<std::optional<SimulationTick>> test_times;
  std::vector<std::uint8_t> setup_enables;
  std::vector<std::uint8_t> hold_enables;
  SimulationTick test_time{};
  /// PeriodData.Rise and Fall (:10720-10848); they start negative.
  std::int64_t period_rise{};
  std::int64_t period_fall{};
  /// SkewData: ExpectedType and Signal1Old1, Signal1Old2, Signal2Old1,
  /// Signal2Old2.
  VitalSkewExpected skew_expected{VitalSkewExpected::none};
  std::array<SimulationTick, 4> skew_old{};
};

enum class VitalDelayKind : std::uint8_t { signal, wire, path, primitive };
enum class VitalDelayShape : std::uint8_t { single, delay01, delay01z };
enum class VitalGlitchMode : std::uint8_t {
  on_event,
  on_detect,
  inertial,
  transport,
};

struct VitalPathCandidate {
  RegisterId input_change_time{};
  RegisterId condition{};
  std::array<RegisterId, 6> delays{};
};

/// The function a concurrent VITAL logic primitive call evaluates (IEEE
/// 1076.4-2000 13.4: VitalAND .. VitalXNOR in the vector and 2/3/4 forms,
/// VitalBUF, VitalINV, VitalIDENT, VitalBUFIF0/1, VitalINVIF0/1,
/// VitalMUX/2/4/8, VitalDECODER/2/4/8). Plain codes, so the artifact codec
/// needs no enumeration range for them.
inline constexpr std::uint8_t vital_primitive_and = 1;
inline constexpr std::uint8_t vital_primitive_or = 2;
inline constexpr std::uint8_t vital_primitive_xor = 3;
inline constexpr std::uint8_t vital_primitive_nand = 4;
inline constexpr std::uint8_t vital_primitive_nor = 5;
inline constexpr std::uint8_t vital_primitive_xnor = 6;
inline constexpr std::uint8_t vital_primitive_buf = 7;
inline constexpr std::uint8_t vital_primitive_inv = 8;
inline constexpr std::uint8_t vital_primitive_ident = 9;
inline constexpr std::uint8_t vital_primitive_bufif0 = 10;
inline constexpr std::uint8_t vital_primitive_bufif1 = 11;
inline constexpr std::uint8_t vital_primitive_invif0 = 12;
inline constexpr std::uint8_t vital_primitive_invif1 = 13;
inline constexpr std::uint8_t vital_primitive_mux = 14;
inline constexpr std::uint8_t vital_primitive_decoder = 15;

/// One element of an input of a concurrent VITAL primitive call: the
/// register holding its current value (one std_ulogic element), the
/// registers of its propagation delays in VitalTransitionType order (tr01,
/// tr10, tr0z, trz1, tr1z, trz0; `delay_count` of them are valid) and
/// whether its first edge is taken from 'U' (an element of a vector formal:
/// the body's LastData starts all 'U') or is its level (a scalar formal:
/// GetEdge sees no event at initialization).
struct VitalPrimitiveInput {
  RegisterId value{};
  std::array<RegisterId, 6> delays{};
  std::uint8_t delay_count{};
  std::uint8_t from_unknown{};
};

/// A concurrent VITAL primitive procedure call (body 13.4 :20869-24409): the
/// inputs in the textual order of the formals, left to right inside a
/// vector (a decoder lists Data then Enable; a mux lists Data then dSel; a
/// 3-state buffer Data then Enable). The call's state (schedules, glitch
/// data) lives in VitalDelayState, one per call site.
struct VitalPrimitiveCall {
  std::uint8_t function{};
  /// The call's formals are vectors (VitalAND(q, Data, ...)), which changes
  /// how the schedules of the gates are folded.
  std::uint8_t vector_form{};
  std::uint32_t data_count{};
  std::uint32_t select_count{};
  std::uint32_t output_count{1};
  std::vector<VitalPrimitiveInput> inputs;
  /// VitalResultMapType (4 elements) or VitalResultZMapType (5), UX01[Z]
  /// from the left.
  RegisterId result_map{};
  std::uint8_t result_map_size{};
};

/// One source of a wire delay in the multiple source mode (IEEE 1076.4-2000
/// 5.2.7.1.5, 6.4.1): the shadow signal that carries what the source drives
/// onto the net, so an event on it says the source changed in this delta
/// cycle, and the location that holds the source's interconnect delays
/// (VitalDelayType, 01 or 01Z; the slots past the delay type's are zero), in
/// simulation ticks.
struct VitalWireSource {
  SignalRef shadow{};
  std::array<SimulationTick, 6> delays{};
};

/// The VitalWireDelay parts of a VitalDelay call site: few call sites have
/// them, so VitalDelay holds them through VitalWireCallBox and stays small
/// (it sizes every signal operation's storage).
struct VitalWireCall {
  /// The interconnect delay generic a VitalWireDelay call names (lower case),
  /// when its delay actual is that generic; empty otherwise.
  std::string wire_generic;
  /// The sources of the call in the multiple source mode; empty in the single
  /// source mode. On every event on the input, the delay of each source that
  /// changed in the delta cycle is selected by its own location and the
  /// minimum assigns the output (6.4.1).
  std::vector<VitalWireSource> wire_sources;
  /// Signals that every assignment of `output` also assigns, so that a
  /// source's shadow follows what the source drives (the dual write).
  std::vector<SignalRef> mirrors;
  /// A VitalWireDelay call that is one expansion of a generate over a bus
  /// (`VitalWireDelay(A_ipd(i), A(i), tipd_A(i))`, IEEE 1076.4-2000 6.4.1):
  /// the element of `output` (and of every mirror) that the call assigns, the
  /// element of the actual of InSig that it reads (offsets counted from the
  /// least significant element), and the index its delay actual
  /// `tipd_A(i)` selects in the vector interconnect delay generic. Empty for
  /// a scalar call.
  std::optional<std::uint32_t> output_offset;
  std::optional<std::uint32_t> input_offset;
  std::optional<std::int64_t> wire_index;
  /// The concurrent primitive call of a VitalDelayKind::primitive call.
  VitalPrimitiveCall primitive;
};

/// A copyable, nullable box of a VitalWireCall: reads of an empty box see an
/// empty call (single source mode, scalar, no generic).
class VitalWireCallBox {
public:
  VitalWireCallBox() = default;
  VitalWireCallBox(const VitalWireCallBox& other)
      : value_(other.value_ ? std::make_unique<VitalWireCall>(*other.value_)
                            : nullptr) {}
  VitalWireCallBox(VitalWireCallBox&&) noexcept = default;
  VitalWireCallBox& operator=(const VitalWireCallBox& other) {
    if (this != &other) {
      value_ = other.value_ ? std::make_unique<VitalWireCall>(*other.value_)
                            : nullptr;
    }
    return *this;
  }
  VitalWireCallBox& operator=(VitalWireCallBox&&) noexcept = default;
  ~VitalWireCallBox() = default;

  [[nodiscard]] bool has_value() const noexcept { return value_ != nullptr; }
  [[nodiscard]] const VitalWireCall& operator*() const noexcept {
    return value_ ? *value_ : empty();
  }
  [[nodiscard]] const VitalWireCall* operator->() const noexcept {
    return &**this;
  }
  /// The call, created empty on first use.
  [[nodiscard]] VitalWireCall& edit() {
    if (!value_) {
      value_ = std::make_unique<VitalWireCall>();
    }
    return *value_;
  }

private:
  [[nodiscard]] static const VitalWireCall& empty() noexcept {
    static const VitalWireCall none{};
    return none;
  }
  std::unique_ptr<VitalWireCall> value_;
};

/// One intrinsic VITAL signal, wire, or path-delay call site.
struct VitalDelay {
  VitalDelayKind kind{VitalDelayKind::signal};
  VitalDelayShape shape{VitalDelayShape::single};
  SignalRef output{};
  RegisterId source{};
  std::optional<RegisterId> glitch_data;
  std::vector<VitalPathCandidate> paths;
  std::array<RegisterId, 6> default_delays{};
  VitalGlitchMode mode{VitalGlitchMode::on_event};
  RegisterId output_map{};
  bool x_on{true};
  bool message_on{true};
  bool negative_preemption{};
  bool ignore_default_delay{};
  bool reject_fast_path{};
  AssertionSeverity severity{AssertionSeverity::warning};
  std::string message;
  SourceLocation source_location;
  /// The VitalWireDelay parts of the call (VitalWireCall).
  VitalWireCallBox wire;
};

/// The schedule of one input path of a primitive (body SchedType): absolute
/// times of the output change due to an input change to 0, 1 and X and of
/// the glitch due to a change to 0 and 1. Uninitialized variables hold
/// TIME'LEFT.
struct VitalPrimitiveSched {
  std::int64_t inp0{std::numeric_limits<std::int64_t>::min()};
  std::int64_t inp1{std::numeric_limits<std::int64_t>::min()};
  std::int64_t inpx{std::numeric_limits<std::int64_t>::min()};
  std::int64_t glch0{std::numeric_limits<std::int64_t>::min()};
  std::int64_t glch1{std::numeric_limits<std::int64_t>::min()};
};

/// Body GlitchDataType of one output element.
struct VitalPrimitiveGlitch {
  std::int64_t sched_time{std::numeric_limits<std::int64_t>::min()};
  std::int64_t glitch_time{std::numeric_limits<std::int64_t>::min()};
  Logic9 sched_value{Logic9::u};
  Logic9 current_value{Logic9::u};
};

struct VitalPrimitiveState {
  bool started{};
  /// The value of each input element at the previous evaluation.
  std::vector<Logic9> last;
  /// Two schedules per input element: the buffered and the inverted path
  /// (the enable paths of a 3-state primitive: schd1 and schd0).
  std::vector<VitalPrimitiveSched> sched;
  std::vector<VitalPrimitiveGlitch> glitch;
  /// VitalIDENT's NewValue variable (UX01Z, initially 'U').
  Logic9 ident_value{Logic9::u};
};

struct VitalDelayState {
  bool initialized{};
  bool last_glitch{};
  Logic9 last_value{Logic9::u};
  Logic9 scheduled_value{Logic9::u};
  SimulationTick scheduled_time{};
  SimulationTick glitch_time{};
  /// The state of a VitalDelayKind::primitive call.
  VitalPrimitiveState primitive;
};

/// One resource-governed VITAL memory object. Word width and depth are
/// language values; storage is bounded only by the common host-resource
/// budget and therefore has no fixed semantic width/depth ceiling.
struct VitalMemoryState {
  std::size_t word_count{};
  std::uint32_t word_width{};
  std::uint32_t subword_width{};
  std::uint32_t bits_per_enable{};
  /// Small memories use contiguous storage. Large logical memories leave this
  /// empty and materialize only words that differ from default_word.
  std::vector<PackedLogic4> words;
  PackedLogic4 default_word;
  std::unordered_map<std::size_t, PackedLogic4> sparse_words;
};

[[nodiscard]] VitalMemoryState make_vital_memory(
    std::uint64_t word_count,
    std::uint64_t word_width,
    std::uint64_t subword_width);

[[nodiscard]] const PackedLogic4& vital_memory_word(
    const VitalMemoryState& memory,
    std::size_t address);

[[nodiscard]] PackedLogic4& vital_memory_word(
    VitalMemoryState& memory,
    std::size_t address);

void load_vital_memory_text(
    VitalMemoryState& memory,
    std::string_view text,
    bool binary);

enum class VitalMemoryAddressState : std::uint8_t {
  good,
  unknown,
  invalid,
  good_transition,
  unknown_transition,
  invalid_transition,
};

struct VitalMemoryAddress {
  VitalMemoryAddressState state{VitalMemoryAddressState::unknown};
  std::optional<std::size_t> value;
};

/// Decode a packed VHDL address bus. Packed VHDL arrays store the rightmost
/// element at offset zero, so MSB-to-LSB traversal follows the declared range
/// from left to right for both ascending and descending ranges.
[[nodiscard]] VitalMemoryAddress decode_vital_memory_address(
    const PackedLogic4& previous,
    const PackedLogic4& current,
    std::size_t word_count);

struct VitalMemoryTableRow {
  std::vector<char> controls;
  std::vector<char> enables;
  char address{'-'};
  char data{'-'};
  char memory_action{'s'};
  char data_action{'S'};
};

struct VitalMemoryTableResult {
  char memory_action{'s'};
  char data_action{'S'};
  PackedLogic4 memory_corrupt_mask;
  PackedLogic4 data_corrupt_mask;
  std::optional<std::size_t> matched_row;
  bool invalid_input_symbol{};
};

[[nodiscard]] VitalMemoryTableResult lookup_vital_memory_table(
    const std::vector<VitalMemoryTableRow>& rows,
    const PackedLogic4& previous_controls,
    const PackedLogic4& controls,
    VitalMemoryAddressState address_state,
    VitalMemoryAddressState data_state,
    std::size_t word_width);

struct VitalMemorySubwordTableResult {
  std::vector<VitalMemoryTableResult> subwords;
};

[[nodiscard]] VitalMemorySubwordTableResult
lookup_vital_memory_subword_table(
    const std::vector<VitalMemoryTableRow>& rows,
    const PackedLogic4& previous_controls,
    const PackedLogic4& controls,
    const std::vector<PackedLogic4>& previous_enables,
    const std::vector<PackedLogic4>& enables,
    const PackedLogic4& previous_data,
    const PackedLogic4& data,
    VitalMemoryAddressState address_state,
    std::size_t word_width,
    std::size_t subword_width);

enum class VitalMemoryPortState : std::uint8_t {
  undefined,
  read,
  write,
  corrupt,
  high_z,
};

struct VitalMemoryPortFlag {
  VitalMemoryPortState memory_current{VitalMemoryPortState::undefined};
  VitalMemoryPortState memory_previous{VitalMemoryPortState::undefined};
  VitalMemoryPortState data_current{VitalMemoryPortState::undefined};
  VitalMemoryPortState data_previous{VitalMemoryPortState::undefined};
  bool output_disable{};
};

void apply_vital_memory_table_actions(
    VitalMemoryState& memory,
    PackedLogic4& data_output,
    const PackedLogic4& data_input,
    std::optional<std::size_t> address,
    std::size_t low_bit,
    std::size_t high_bit,
    const VitalMemoryTableResult& actions,
    VitalMemoryPortFlag& port_flag);

struct VitalMemoryTableState {
  bool initialized{};
  PackedLogic4 previous_controls;
  std::vector<PackedLogic4> previous_enables;
  PackedLogic4 previous_data;
  PackedLogic4 previous_address;
  std::vector<VitalMemoryPortFlag> port_flags;
};

[[nodiscard]] VitalMemoryAddress execute_vital_memory_word_table(
    VitalMemoryState& memory,
    VitalMemoryTableState& state,
    PackedLogic4& data_output,
    const PackedLogic4& controls,
    const PackedLogic4& data_input,
    const PackedLogic4& address_bus,
    const std::vector<VitalMemoryTableRow>& rows);

[[nodiscard]] VitalMemoryAddress execute_vital_memory_subword_table(
    VitalMemoryState& memory,
    VitalMemoryTableState& state,
    PackedLogic4& data_output,
    const PackedLogic4& controls,
    const std::vector<PackedLogic4>& enables,
    const PackedLogic4& data_input,
    const PackedLogic4& address_bus,
    const std::vector<VitalMemoryTableRow>& rows);

enum class VitalMemoryCrossPortMode : std::uint8_t {
  cross_read,
  write_contention,
  read_write_contention,
  cross_read_and_write_contention,
  cross_read_and_read_contention,
};

struct VitalMemoryCrossPort {
  std::optional<std::size_t> address;
  std::vector<VitalMemoryPortFlag> flags;
};

void apply_vital_memory_cross_ports(
    VitalMemoryState& memory,
    PackedLogic4& data_output,
    std::vector<VitalMemoryPortFlag>& same_port_flags,
    std::optional<std::size_t> same_port_address,
    const std::vector<VitalMemoryCrossPort>& cross_ports,
    VitalMemoryCrossPortMode mode);

void apply_vital_memory_write_contention(
    VitalMemoryState& memory,
    const std::vector<VitalMemoryCrossPort>& cross_ports);

enum class VitalMemoryPortType : std::uint8_t {
  undefined,
  read,
  write,
  read_write,
};

struct VitalMemoryViolationResult {
  VitalMemoryTableResult actions;
  bool violation{};
  bool message_requested{};
};

[[nodiscard]] VitalMemoryViolationResult lookup_vital_memory_violation(
    const std::vector<VitalMemoryTableRow>& rows,
    const PackedLogic4& scalar_flags,
    const PackedLogic4& vector_flags,
    const std::vector<std::size_t>& vector_flag_sizes,
    std::size_t word_width,
    std::size_t subword_width,
    bool message_on = true);

[[nodiscard]] VitalMemoryViolationResult apply_vital_memory_violation(
    VitalMemoryState& memory,
    PackedLogic4& data_output,
    std::vector<VitalMemoryPortFlag>& port_flags,
    const PackedLogic4& data_input,
    std::optional<std::size_t> address,
    const PackedLogic4& scalar_flags,
    const PackedLogic4& vector_flags,
    const std::vector<std::size_t>& vector_flag_sizes,
    const std::vector<VitalMemoryTableRow>& rows,
    VitalMemoryPortType port_type,
    bool message_on = true);

enum class VitalMemoryTimingArc : std::uint8_t {
  parallel,
  cross,
  subword,
};

enum class VitalMemoryMessageFormat : std::uint8_t {
  vector,
  scalar,
  vector_enumerated,
};

struct VitalMemorySetupHoldEntry {
  SimulationTick test_delay{};
  SimulationTick reference_delay{};
  std::array<SimulationTick, 4> limits{};
  bool check_enabled{true};
};

struct VitalMemoryVectorTimingState {
  std::vector<VitalTimingState> elements;
};

struct VitalMemoryVectorTimingResult {
  PackedLogic4 test_violations;
  PackedLogic4 reference_violations;
  bool violation{};
  bool message_requested{};
  std::vector<std::size_t> violated_checks;
};

[[nodiscard]] VitalMemoryVectorTimingResult
evaluate_vital_memory_setup_hold(
    VitalMemoryVectorTimingState& state,
    SimulationTick now,
    const PackedLogic4& test,
    const PackedLogic4& reference,
    const std::vector<VitalMemorySetupHoldEntry>& entries,
    VitalMemoryTimingArc arc,
    std::size_t bits_per_subword,
    std::uint16_t reference_edges,
    std::array<bool, 4> direction_enables = {true, true, true, true},
    bool x_on = true,
    bool message_on = true,
    VitalMemoryMessageFormat message_format =
        VitalMemoryMessageFormat::vector);

[[nodiscard]] PackedLogic4 aggregate_vital_memory_violations(
    const PackedLogic4& violations,
    std::size_t group_size);

struct VitalMemoryPeriodPulseEntry {
  SimulationTick test_delay{};
  SimulationTick period{};
  SimulationTick pulse_width_high{};
  SimulationTick pulse_width_low{};
  bool check_enabled{true};
};

[[nodiscard]] VitalMemoryVectorTimingResult
evaluate_vital_memory_period_pulse(
    VitalMemoryVectorTimingState& state,
    SimulationTick now,
    const PackedLogic4& test,
    const std::vector<VitalMemoryPeriodPulseEntry>& entries,
    bool x_on = true,
    bool message_on = true,
    VitalMemoryMessageFormat message_format =
        VitalMemoryMessageFormat::vector);

enum class VitalMemoryPathDelayShape : std::uint8_t {
  single,
  delay01,
  delay01z,
  delay01zx,
};

enum class VitalMemoryRetainBehavior : std::uint8_t {
  bit_corrupt,
  word_corrupt,
};

/// Normalized form of every scalar and vector VITAL memory path delay.
/// Values follow VitalTransitionType order (01, 10, 0Z, Z1, 1Z, Z0,
/// 0X, X1, 1X, X0, XZ, ZX); unused suffix elements are zero.
struct VitalMemoryPathDelay {
  VitalMemoryPathDelayShape shape{VitalMemoryPathDelayShape::single};
  std::array<SimulationTick, 12> values{};
};

struct VitalMemoryScheduleData {
  Logic9 output_data{Logic9::u};
  std::optional<std::size_t> bits_per_subword;
  SimulationTick schedule_time{};
  Logic9 schedule_value{Logic9::u};
  Logic9 last_output_value{Logic9::u};
  SimulationTick propagation_delay{
      std::numeric_limits<SimulationTick>::max()};
  SimulationTick output_retain_delay{
      std::numeric_limits<SimulationTick>::max()};
  SimulationTick input_age{
      std::numeric_limits<SimulationTick>::max()};
};

/// Initialize scalar or vector schedule data for one path-delay evaluation.
/// An absent subword size represents DefaultNumBitsPerSubword.
void initialize_vital_memory_path_delay(
    std::vector<VitalMemoryScheduleData>& schedule,
    const PackedLogic4& output_data,
    std::optional<std::size_t> bits_per_subword,
    SimulationTick now);

/// Add one normalized scalar/vector input path. Input change times are
/// absolute simulation timestamps, as maintained by the VITAL public
/// InputChangeTime variables. Conditions may be scalar, per output bit, or
/// per subword. Delay rows use output-major order inside each input group.
void add_vital_memory_path_delay(
    std::vector<VitalMemoryScheduleData>& schedule,
    const std::vector<SimulationTick>& input_change_times,
    const std::vector<VitalMemoryPathDelay>& delays,
    VitalMemoryTimingArc arc,
    const std::vector<bool>& conditions,
    SimulationTick now,
    bool output_retain = false,
    VitalMemoryRetainBehavior retain_behavior =
        VitalMemoryRetainBehavior::bit_corrupt);

struct VitalMemoryScheduledValue {
  std::size_t bit{};
  Logic9 value{Logic9::u};
  SimulationTick delay{};
};

/// Convert selected paths into transport waveform elements. Port flags may be
/// scalar, per bit, or per subword. The returned elements are ordered by bit
/// and then delay and can be passed directly to the projected-waveform
/// scheduler by the interpreter or JIT host callback.
[[nodiscard]] std::vector<VitalMemoryScheduledValue>
schedule_vital_memory_path_delay(
    std::vector<VitalMemoryScheduleData>& schedule,
    const std::vector<VitalMemoryPortFlag>& port_flags,
    const std::array<Logic9, 9>& output_map,
    SimulationTick now);

/// Schedule the selected per-bit waveforms through the kernel-owned projected
/// transport scheduler used by interpreter and alternate executors.
void project_vital_memory_path_delay(
    ProcessExecutionContext& context,
    SignalId output,
    std::vector<VitalMemoryScheduleData>& schedule,
    const std::vector<VitalMemoryPortFlag>& port_flags,
    const std::array<Logic9, 9>& output_map,
    SimulationTick now);

struct VitalPathRuntimeValue {
  // No prior event is represented by TIME'HIGH (the int64 max returned by
  // SignalLastEvent) or the legacy UINT64_MAX direct-runtime sentinel. Every
  // other value is interpreted as a real elapsed age.
  SimulationTick input_change_time{};
  bool condition{};
  std::array<SimulationTick, 6> delays{};
};

struct VitalDelayRuntimeValues {
  Logic9 source{Logic9::u};
  std::vector<VitalPathRuntimeValue> paths;
  std::array<SimulationTick, 6> default_delays{};
  std::array<Logic9, 9> output_map{};
  /// The locations of the sources that changed in this delta cycle, when the
  /// call is in the multiple source mode; the call's delay is then the
  /// minimum of the delays they select.
  std::vector<std::array<SimulationTick, 6>> source_delays;
};

// E2 K1: the semantic core of the VITAL operations, one implementation for
// the interpreter (Interpreter::Impl::execute_vital_*) and the static
// kernel's dedicated instructions (KOp::vital_delay, KOp::vital_check,
// KOp::vital_memory). The core takes the operation, its per-call state, its
// input values and the time, and returns what the call schedules and
// reports; each engine reads the inputs from its own registers and applies
// the result through its own signal and report paths.

/// A register of the executing process (an interpreter process, or the
/// reference-format registers of a kernel member).
using VitalRegisterReader = std::function<const PackedLogic4&(RegisterId)>;

/// One waveform a VITAL call schedules: the elements (value, delay from now)
/// of one projected-waveform assignment of the call's output (IEEE
/// 1076-2019 10.5.2.2), at `element` of it when the call writes one element.
struct VitalScheduledWaveform {
  std::vector<std::pair<Logic9, SimulationTick>> elements;
  SimulationTick rejection{};
  ProjectedDelayMode mode{ProjectedDelayMode::transport};
  std::optional<std::size_t> element;
};

/// A message of a concurrent primitive call (body 13.4).
struct VitalPrimitiveMessage {
  std::string text;
  AssertionSeverity severity{AssertionSeverity::warning};
};

/// What one evaluation of a VitalDelay call does: its glitch report (the
/// operation's message and severity), the primitive's messages, then the
/// waveforms in order. `to_mirrors`: every waveform also goes to each
/// mirror of the call (VitalWireCall::mirrors); a primitive writes only its
/// output.
struct VitalDelayStep {
  bool report{};
  bool to_mirrors{};
  std::vector<VitalPrimitiveMessage> messages;
  std::vector<VitalScheduledWaveform> waveforms;
};

/// The run-time values of a signal, wire or path delay call from its
/// registers (VitalDelayRuntimeValues without the multiple source delays,
/// which Interpreter::Impl::vital_wire_source_delays selects).
[[nodiscard]] VitalDelayRuntimeValues read_vital_delay_values(
    const VitalDelay& operation, const VitalRegisterReader& read);

/// VitalSignalDelay / VitalWireDelay / VitalPathDelay(01)(Z) (IEEE
/// 1076.4-2000 body 9493-9561, 10108-10118; prose 4795-4797): one call.
[[nodiscard]] VitalDelayStep step_vital_delay(
    const VitalDelay& operation,
    VitalDelayState& state,
    const VitalDelayRuntimeValues& values,
    SimulationTick now);

/// The current input values, propagation delays (VitalTransitionType
/// order) and result map of a concurrent primitive call.
struct VitalPrimitiveRuntimeValues {
  std::vector<Logic9> inputs;
  std::vector<std::array<std::int64_t, 6>> delays;
  std::array<Logic9, 5> result_map{Logic9::u, Logic9::x, Logic9::zero,
      Logic9::one, Logic9::z};
};

[[nodiscard]] VitalPrimitiveRuntimeValues read_vital_primitive_values(
    const VitalPrimitiveCall& call, const VitalRegisterReader& read);

/// One evaluation of a concurrent primitive procedure call (body 13.4
/// :20869-24409).
[[nodiscard]] VitalDelayStep step_vital_primitive(
    const VitalPrimitiveCall& call,
    VitalPrimitiveState& state,
    const VitalPrimitiveRuntimeValues& values,
    SimulationTick now);

/// The signal values a timing check call sees: the test and reference
/// elements, the elements of a vector test signal (leftmost first), a skew
/// check's Signal1 and Signal2 'LAST_VALUE, and the last event (time,
/// delta) of the test, reference and trigger signals.
struct VitalTimingCheckInputs {
  Logic9 test{Logic9::u};
  Logic9 reference{Logic9::u};
  /// The Trigger element's value (a skew check writes `not Trigger`).
  Logic9 trigger{Logic9::u};
  std::vector<Logic9> test_elements;
  Logic9 test_last_value{Logic9::u};
  Logic9 reference_last_value{Logic9::u};
  std::optional<std::pair<SimulationTick, std::uint64_t>> test_stamp;
  std::optional<std::pair<SimulationTick, std::uint64_t>> reference_stamp;
  std::optional<std::pair<SimulationTick, std::uint64_t>> trigger_stamp;
  /// The value of VitalTimingCheck::check_enabled_register at this call.
  bool check_enabled{true};
  /// The limits with VitalTimingCheck::limit_registers read at this call;
  /// unset when every limit is static.
  std::optional<std::array<std::int64_t, 4>> limits;
};

/// What one timing check call does: its result (the violation flag, 'X' or
/// '0'), the transport transaction it makes on its Trigger signal (value
/// and delay: `not Trigger` after a skew check's TriggerDelay, or Trigger's
/// own value after 0 ns, which cancels the pending one), and the reports
/// it makes, in order, at the operation's severity.
struct VitalTimingCheckStep {
  Logic9 result{Logic9::zero};
  std::optional<Logic9> trigger_value;
  SimulationTick trigger_delay{};
  std::vector<std::string> messages;
};

/// One timing check call at (now, delta), as the IEEE 1076.4-2000 package
/// body makes it: VitalSetupHoldCheck (:10355-10610) and
/// VitalRecoveryRemovalCheck (:10612-10717) over InternalTimingCheck
/// (:10177-10342), VitalPeriodPulseCheck (:10720-10848) from the values
/// they last saw, VitalInPhaseSkewCheck and VitalOutPhaseSkewCheck
/// (:10877-11600) from the signals' events of this delta. Report times are
/// written in ns (TEXTIO, ticks of `resolution_femtoseconds`).
[[nodiscard]] VitalTimingCheckStep step_vital_timing_check(
    const VitalTimingCheck& operation,
    VitalTimingState& state,
    const VitalTimingCheckInputs& inputs,
    SimulationTick now,
    std::uint64_t delta,
    std::uint64_t resolution_femtoseconds);

/// VitalDeclareMemory: the memory of a declaration with the text of its
/// load file (`text`; ignored for an embedded load, which uses the
/// operation's own text). `load` says whether any text is loaded.
[[nodiscard]] VitalMemoryState declare_vital_memory(
    const VitalMemoryDeclare& operation,
    bool load,
    std::string_view text);
