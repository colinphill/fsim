// SPDX-License-Identifier: Apache-2.0
// Included inside namespace fsim::runtime::simir by simir.hpp.

enum class ResolutionKind : std::uint8_t {
    none,
    sv_wire,
    std_logic,
    vhdl_user_or,
    vhdl_user_and,
    sv_wand,
    sv_wor,
    // A resolution function of the design's own run as the signal's
    // resolver program: a VHDL resolution function (IEEE 1076-2019
    // 14.7.3.2) or the function of a user-defined nettype (IEEE 1800-2023
    // 6.6.7).
    user_function,
};

enum class ValueKind : std::uint8_t {
  logic4,
  logic9,
};

/// IEEE 1364 strength rank used by the common resolved-driver kernel.
enum class StrengthRank : std::uint8_t {
  highz,
  small,
  medium,
  weak,
  large,
  pull,
  strong,
  supply,
};

struct DriveStrength {
  StrengthRank zero{StrengthRank::strong};
  StrengthRank one{StrengthRank::strong};

  friend bool operator==(
      const DriveStrength&, const DriveStrength&) = default;
};

/// The program that resolves a VHDL signal with a user resolution function
/// (IEEE 1076-2008 14.7.3.2). The runtime writes the driving values of
/// `drivers`, in order and leftmost first, to register `input` of `process`,
/// runs one pass of the program and takes the effective value from `output`.
/// A resolver program for a given number of connected drivers.
struct VhdlResolverVariant {
  ProcessId process{};
  RegisterId input{};
  RegisterId output{};

  friend bool operator==(
      const VhdlResolverVariant&, const VhdlResolverVariant&) = default;
};

/// A foreign architecture may create drivers of a user-resolved signal while
/// the simulation runs (IEEE 1076-2019 23.6). Its `variants` then hold, after
/// the entry for the declared drivers, one program for each of the first
/// `vhdl_resolver_static_created_drivers` created drivers (an invalid process
/// where none was built), and one last, count-independent program for any
/// larger number: its register `input` is followed by the register
/// `input + 1` that holds the driver count, and the runtime writes the
/// driving values of all the connected drivers, exactly count * element
/// width bits, to `input` (14.7.3.2).
inline constexpr std::size_t vhdl_resolver_static_created_drivers = 8U;

struct VhdlSignalResolver {
  ProcessId process{};
  RegisterId input{};
  RegisterId output{};
  std::vector<ProcessId> drivers;
  // A guarded signal (IEEE 1076-2008 6.4.2.3): 1 for a bus, 2 for a
  // register; 0 otherwise. Its drivers may be disconnected; variants[k]
  // resolves k connected drivers (k below the driver count).
  std::uint8_t guarded_kind{};
  std::vector<VhdlResolverVariant> variants{};
  // A bus's value with no connected driver: the resolution function's
  // result for a null array (14.7.3.2). The function is pure, so elaboration
  // evaluates it once; variants[0] then has no program.
  std::optional<PackedLogic4> null_value{};
  // A port-association conversion (IEEE 1076-2008 6.5.7.1): the program
  // reads these signals and runs, in the same simulation cycle, whenever
  // one of them changes. Such a signal has no drivers of its own, unless
  // it is an inout formal whose effective value comes from its actual.
  std::vector<SignalId> sources{};
  // For such an inout formal (IEEE 1076-2008 14.7.3.2, 14.7.3.3): the signal
  // that holds the formal's driving value, which the runtime sets from the
  // formal's drivers in the same simulation cycle; the formal's out-side
  // conversion reads it.
  std::optional<SignalId> driving_mirror{};
  // For an inout formal whose subtype has a resolution function (IEEE
  // 1076-2019 4.6, 14.7.3.2): the function's program over the formal's
  // drivers (`driving_drivers`, the first in the most significant position),
  // whose result is the formal's driving value, which the mirror holds.
  std::optional<VhdlResolverVariant> driving_resolver{};
  std::vector<ProcessId> driving_drivers{};
  // The function of a user-defined nettype (IEEE 1800-2023 6.6.7): every
  // driver is a source, and a released net takes the resolved value.
  bool systemverilog_nettype{};

  /// The program that serves a created-driver count the fixed variants do
  /// not (vhdl_resolver_static_created_drivers), or null.
  [[nodiscard]] const VhdlResolverVariant* dynamic_variant() const noexcept {
    const auto declared = driving_drivers.empty() ? drivers.size() : driving_drivers.size();
    const auto fixed = declared + vhdl_resolver_static_created_drivers + 1U;
    return variants.size() > fixed
            && variants[fixed].process != std::numeric_limits<ProcessId>::max()
        ? &variants[fixed]
        : nullptr;
  }

  friend bool operator==(
      const VhdlSignalResolver&, const VhdlSignalResolver&) = default;
};

/// A formal-side conversion that drives a resolved actual (IEEE 1076-2008
/// 6.5.7.1, 14.7.3.2): `program` reads `sources` and leaves the converted
/// driving value in `output`; the runtime runs it in the simulation cycle a
/// source changes and assigns the result to the driver of the halted
/// process `stub`, one source of the resolved signal among its others.
struct VhdlConversionDriver {
  ProcessId stub{};
  ProcessId program{};
  RegisterId output{};
  std::vector<SignalId> sources{};
  // The bit offset of the subelement the program's value drives; the whole
  // signal when absent.
  std::optional<std::uint32_t> offset{};

  friend bool operator==(
      const VhdlConversionDriver&, const VhdlConversionDriver&) = default;
};

/// `count` VHDL scalar subelements of `width` bits each, `stride` bits apart,
/// the first at bit `low` of the signal.
struct VhdlScalarRun {
  std::uint32_t low{};
  std::uint32_t width{};
  std::uint32_t count{};
  std::uint32_t stride{};

  friend bool operator==(
      const VhdlScalarRun&, const VhdlScalarRun&) = default;
};

/// A driver whose initial value is not its signal's default (IEEE 1076-2019
/// 14.7.2: a driver starts at the default value of its own signal). A driver
/// inside the instance of a formal port that shares its actual's storage is a
/// driver of the formal, so it starts at the port's default (6.5.2), the
/// innermost such port's where ports nest. Elaboration lists only the drivers
/// whose initial value differs from the signal's; the others start at the
/// signal's default.
struct VhdlDriverInitialValue {
  ProcessId process{};
  PackedLogic4 value;

  friend bool operator==(
      const VhdlDriverInitialValue&, const VhdlDriverInitialValue&) = default;
};

/// The expression a `$sampled` of a class object's property samples (IEEE
/// 1800-2023 16.5.1): at the start of each time slot after 0 the runtime
/// reads the handle in `receiver` (or, without one, the static property
/// `properties[0]`), follows each property but the last, and reads the last
/// one, `width` bits, as the property read does. The signal's value then is
/// that value in its low `width` bits and, in bit `width`, 1 when every
/// handle of the chain held an object (0 and the default value otherwise).
/// At time 0 the signal samples its declared value, the default sampled
/// value. Nothing else writes the signal.
struct SampledPropertyChain {
  std::optional<SignalId> receiver{};
  std::vector<std::string> properties{};
  std::uint32_t width{};

  friend bool operator==(
      const SampledPropertyChain&, const SampledPropertyChain&) = default;
};

struct Signal {
  std::string name;
  PackedLogic4 initial_value;
  ResolutionKind resolution{ResolutionKind::none};
  ValueKind value_kind{ValueKind::logic4};
  std::optional<Logic4> implicit_driver;
  DriveStrength implicit_drive_strength{
      StrengthRank::pull, StrengthRank::pull};
  std::optional<StrengthRank> charge_strength;
  std::optional<SimulationTick> charge_decay;
  SystemVerilogScalarKind systemverilog_scalar{
      SystemVerilogScalarKind::None};
  bool event_variable { };
  std::optional<VhdlSignalResolver> vhdl_resolver;
  // The scalar subelements wider than one bit of a VHDL signal, in bit order:
  // the bits of each keep or lose their projected transactions together
  // (IEEE 1076-2008 10.5.2.2). Every other bit is a scalar of its own.
  std::vector<VhdlScalarRun> vhdl_scalar_runs;
  std::vector<VhdlConversionDriver> vhdl_conversion_drivers;
  // A generated signal that samples an object's property (16.5.1).
  std::optional<SampledPropertyChain> sampled_property;
  // The drivers that start at another value than the signal's default
  // (VhdlDriverInitialValue), in process order; empty for most signals.
  std::vector<VhdlDriverInitialValue> vhdl_driver_initials;

  Signal() = default;
  Signal(
      std::string signal_name,
      PackedLogic4 signal_initial_value,
      ResolutionKind signal_resolution = ResolutionKind::none,
      ValueKind signal_value_kind = ValueKind::logic4,
      std::optional<Logic4> signal_implicit_driver = std::nullopt,
      DriveStrength signal_implicit_drive_strength = {
          StrengthRank::pull, StrengthRank::pull},
      std::optional<StrengthRank> signal_charge_strength = std::nullopt,
      std::optional<SimulationTick> signal_charge_decay = std::nullopt,
      SystemVerilogScalarKind signal_systemverilog_scalar =
          SystemVerilogScalarKind::None)
      : name(std::move(signal_name)),
        initial_value(std::move(signal_initial_value)),
        resolution(signal_resolution),
        value_kind(signal_value_kind),
        implicit_driver(signal_implicit_driver),
        implicit_drive_strength(signal_implicit_drive_strength),
        charge_strength(signal_charge_strength),
        charge_decay(signal_charge_decay),
        systemverilog_scalar(signal_systemverilog_scalar) {}
};

struct SystemVerilogScalarSignalSnapshot {
  SignalId signal{};
  std::string name;
  SystemVerilogScalarValue value;
};
