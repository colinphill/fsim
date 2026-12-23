// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/support/systemverilog_builtin_type.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::runtime {

using SystemVerilogClassHandle = std::uint64_t;

class RunStateArchive;
class SystemVerilogClassHeap;

enum class SystemVerilogClassContainerKind : std::uint8_t {
  FixedArray,
  DynamicArray,
  Queue,
  AssociativeArray,
  UnpackedAggregate,
};

struct SystemVerilogClassHandleContainerDescriptor {
  SystemVerilogClassContainerKind kind{
      SystemVerilogClassContainerKind::DynamicArray};
  std::string declared_element_type;
  std::size_t maximum_elements{
      std::numeric_limits<std::size_t>::max()};
  std::size_t initial_elements{};
  std::vector<std::string> aggregate_members;
  bool packed{};
  // Fixed and explicitly bounded containers reserve their full declared
  // budget. Language-unbounded source containers account their initial
  // descriptor storage and retain an addressability-derived element ceiling.
  bool reserve_maximum_storage{true};
  // An associative container's key type: string keys, or integral keys
  // of `key_width` bits ordered as signed or unsigned values (IEEE
  // 1800-2017 7.8).
  bool string_keys{};
  std::size_t key_width{32};
  bool signed_keys{true};
  // A multidimensional fixed-size array's bounds, outermost first; its
  // elements are stored with the rightmost dimension varying fastest
  // (IEEE 1800-2017 7.4.5).
  std::vector<std::pair<std::int64_t, std::int64_t>> dimensions{};
};

/// Value-semantic container storage for opaque class handles. The caller sets
/// a storage-derived maximum; no language-visible fixed ceiling is imposed.
class SystemVerilogClassHandleContainer final {
 public:
  SystemVerilogClassHandleContainer() = default;
  explicit SystemVerilogClassHandleContainer(
      SystemVerilogClassHandleContainerDescriptor descriptor);

  [[nodiscard]] SystemVerilogClassContainerKind kind() const noexcept {
    return descriptor_.kind;
  }
  [[nodiscard]] std::size_t size() const noexcept;
  [[nodiscard]] std::size_t maximum_elements() const noexcept {
    return descriptor_.maximum_elements;
  }
  [[nodiscard]] const SystemVerilogClassHandleContainerDescriptor&
  descriptor() const noexcept {
    return descriptor_;
  }
  [[nodiscard]] SystemVerilogClassHandle at(std::size_t index) const;
  void set(
      SystemVerilogClassHeap& heap,
      std::size_t index,
      SystemVerilogClassHandle handle);
  void resize(std::size_t size);
  void push_back(
      SystemVerilogClassHeap& heap,
      SystemVerilogClassHandle handle);
  [[nodiscard]] SystemVerilogClassHandle pop_front();
  [[nodiscard]] SystemVerilogClassHandle pop_back();
  [[nodiscard]] SystemVerilogClassHandle at(std::string_view key) const;
  [[nodiscard]] std::span<const SystemVerilogClassHandle>
  sequential_values() const noexcept {
    return sequential_;
  }
  [[nodiscard]] const std::map<std::string, SystemVerilogClassHandle>&
  keyed_values() const noexcept {
    return keyed_;
  }
  void set(
      SystemVerilogClassHeap& heap,
      std::string key,
      SystemVerilogClassHandle handle);
  [[nodiscard]] bool erase(std::string_view key);
  /// Replaces the elements with saved ones (a restart, IEEE 1800-2023 D.9).
  /// The handles are not checked against a heap: the heap section that
  /// holds their objects is restored separately.
  void restore_state(
      std::vector<SystemVerilogClassHandle> sequential,
      std::map<std::string, SystemVerilogClassHandle> keyed) {
    sequential_ = std::move(sequential);
    keyed_ = std::move(keyed);
  }

 private:
  void validate(
      SystemVerilogClassHeap& heap,
      SystemVerilogClassHandle handle) const;

  SystemVerilogClassHandleContainerDescriptor descriptor_;
  std::vector<SystemVerilogClassHandle> sequential_;
  std::map<std::string, SystemVerilogClassHandle> keyed_;
};

enum class SystemVerilogClassPropertyKind : std::uint8_t {
  Bit2,
  Logic4,
  Logic9,
  Integer,
  String,
  ClassHandle,
  Container,
};

enum class SystemVerilogClassRandomKind : std::uint8_t {
  None,
  Rand,
  Randc,
};

struct SystemVerilogClassRandomState {
  SystemVerilogClassRandomKind kind{SystemVerilogClassRandomKind::None};
  std::size_t width{};
  bool signed_value{};
  // A user-defined type's name; empty for a built-in type.
  std::string nominal_type;
  bool enabled{true};
  std::uint64_t revision{};
  std::uint64_t stream_seed{};
  std::uint64_t randc_domain_signature{};
  std::uint64_t randc_cycle{};
  std::vector<std::uint64_t> randc_used_values;
  /// A wide randc property no constraint references walks a keyed
  /// permutation of its values instead of recording them; this counts the
  /// values drawn in the current cycle.
  std::uint64_t randc_position{};
  /// The built-in data type (IEEE 1800-2023 6.11); none for a user type.
  support::SystemVerilogBuiltinType builtin{
      support::SystemVerilogBuiltinType::none};
};

struct SystemVerilogClassRandomStream {
  std::uint64_t simulation_seed{};
  std::uint64_t root_seed{};
  std::uint64_t object_seed{};
  std::uint64_t call_seed{};
  std::uint64_t state{};
  std::uint64_t call_ordinal{};

  [[nodiscard]] std::uint64_t next_u64() noexcept;
  [[nodiscard]] std::uint32_t next_u32() noexcept;
};

struct SystemVerilogClassPropertyDescriptor {
  SystemVerilogClassPropertyDescriptor() = default;
  SystemVerilogClassPropertyDescriptor(
      std::string property_name,
      const SystemVerilogClassPropertyKind property_kind,
      const std::size_t property_width,
      std::optional<SystemVerilogClassHandleContainerDescriptor>
          container = std::nullopt)
      : name(std::move(property_name)),
        kind(property_kind),
        width(property_width),
        handle_container(std::move(container)) {}

  std::string name;
  SystemVerilogClassPropertyKind kind{
      SystemVerilogClassPropertyKind::Logic4};
  std::size_t width{1};
  std::optional<SystemVerilogClassHandleContainerDescriptor> handle_container;
  std::optional<PackedLogic4> initial_packed;
  std::optional<std::string> initial_string;
  /// The value a fixed-size unpacked array property holds from
  /// construction: its elements with their type's default (IEEE 1800-2023
  /// 7.4, 8.7).
  std::optional<simir::ContainerValue> initial_container;
  SystemVerilogClassRandomKind random_kind{
      SystemVerilogClassRandomKind::None};
  bool signed_value{};
  /// A user-defined type's name (a class identity for a handle); empty for
  /// a built-in type.
  std::string nominal_type;
  /// A container of containers whose leaves are class handles, held as a
  /// nested value container (IEEE 1800-2017 7.4.5, 8.9).
  bool nested_handles{};
  /// The built-in data type (IEEE 1800-2023 6.11); none for a user type.
  support::SystemVerilogBuiltinType builtin{
      support::SystemVerilogBuiltinType::none};
};

struct SystemVerilogClassDescriptor {
  std::string declared_type;
  std::string dynamic_type;
  std::string specialization_identity;
  // Dynamic type followed by every legal base/interface handle view.
  std::vector<std::string> assignable_declared_types;
  std::vector<SystemVerilogClassPropertyDescriptor> properties;
  std::vector<std::pair<std::string, bool>> constraint_modes;
  std::string random_root_identity{"$api"};
};

struct SystemVerilogClassPropertyValue {
  SystemVerilogClassPropertyKind kind{
      SystemVerilogClassPropertyKind::Logic4};
  PackedLogic4 packed;
  std::string string;
  SystemVerilogClassHandle handle{};
  std::vector<SystemVerilogClassHandle> handles;
  std::optional<SystemVerilogClassHandleContainer> handle_container;
  // A value-container property (an unpacked array, queue or associative
  // array of values); empty until first written, when it reads as its
  // type's default value.
  std::optional<simir::ContainerValue> container;
  // The leaves of `container` are class handles.
  bool nested_handles{};
  // The sign of the declared type (IEEE 1800-2023 6.11.3).
  bool signed_value{};
  std::optional<SystemVerilogClassRandomState> random_state;
};

/// The properties a stretch of execution reached for writing, each with the
/// value it held at the first reach, so that the end of the stretch tells
/// whether one of them changed (a wait on a class property, IEEE 1800-2023
/// 9.4.2, 9.4.3).
class SystemVerilogClassValueWatch final {
 public:
  using Key = std::pair<std::uintptr_t, std::size_t>;

  void begin() {
    held_.clear();
    active_ = true;
  }
  [[nodiscard]] bool active() const noexcept { return active_; }
  void reach(Key key, const SystemVerilogClassPropertyValue& value);
  /// Ends the stretch; `current` gives a key's property now, null when its
  /// object is gone. True when a value differs from the one held.
  template <typename Current>
  [[nodiscard]] bool finish(Current&& current) {
    active_ = false;
    const auto held = std::exchange(held_, {});
    for (const auto& [key, value] : held) {
      const SystemVerilogClassPropertyValue* const now = current(key);
      if (now != nullptr && !same(value, *now)) return true;
    }
    return false;
  }

 private:
  struct Held {
    PackedLogic4 packed;
    SystemVerilogClassHandle handle{};
    std::string string;
    std::optional<SystemVerilogClassHandleContainer> handle_container;
    std::optional<simir::ContainerValue> container;
  };

  [[nodiscard]] static bool same(
      const Held& held, const SystemVerilogClassPropertyValue& now);

  std::map<Key, Held> held_;
  bool active_{};
};

struct SystemVerilogClassObject {
  std::string declared_type;
  std::string dynamic_type;
  std::string specialization_identity;
  std::vector<std::string> assignable_declared_types;
  std::vector<std::string> property_names;
  std::vector<SystemVerilogClassPropertyValue> properties;
  std::size_t accounted_bytes{};
  std::string random_root_identity;
  std::uint64_t random_root_seed{};
  std::uint64_t random_object_seed{};
  std::uint64_t random_object_ordinal{};
  std::map<std::string, std::uint64_t, std::less<>> random_call_ordinals;
  std::map<std::string, bool, std::less<>> constraint_modes;
};

/// A hash of names that finds by std::string_view.
struct SystemVerilogClassNameHash {
  using is_transparent = void;
  [[nodiscard]] std::size_t operator()(
      const std::string_view name) const noexcept {
    return std::hash<std::string_view>{}(name);
  }
};

/// The properties one allocation gives an object (its descriptor's, in
/// order) and the handle views it has, indexed once and shared by every
/// object with the same layout (F-K-SV68: no search per property access).
/// Properties a randomization appends after them for its duration (its
/// synthetic variables and the borrowed static ones) are indexed per object
/// by the heap (SystemVerilogClassHeap::append_property).
struct SystemVerilogClassPropertyLayout {
  using Names = std::unordered_map<std::string, std::uint32_t,
      SystemVerilogClassNameHash, std::equal_to<>>;
  using Members = std::unordered_map<std::string, std::vector<std::uint32_t>,
      SystemVerilogClassNameHash, std::equal_to<>>;
  std::vector<std::string> property_names;
  std::vector<std::string> assignable_declared_types;
  // Each property's position (its first, for a name given twice).
  Names slots;
  // Each handle view's position among assignable_declared_types.
  Names views;
  // The positions of the properties whose name's last `::` segment (the
  // member name of `Owner::member`) is the key, ascending.
  Members members;

  /// Adds the property `name` at `slot` to `slots` and `members`.
  static void index(Names& slots, Members& members, const std::string& name,
      std::uint32_t slot);

  [[nodiscard]] static std::shared_ptr<const SystemVerilogClassPropertyLayout>
  build(const SystemVerilogClassObject& object);
  [[nodiscard]] bool matches(
      const SystemVerilogClassObject& object) const noexcept;
};

struct SystemVerilogClassRandcStateUpdate {
  std::size_t property_index{};
  SystemVerilogClassRandomState state;
};

struct SystemVerilogClassHeapLimits {
  std::size_t maximum_live_objects{
      std::numeric_limits<std::size_t>::max()};
  std::size_t maximum_storage_bytes{
      std::numeric_limits<std::size_t>::max()};
};

/// Scheduler-owned, generation-safe heap for opaque SystemVerilog handles.
/// Zero is null. Handles encode a slot and generation but never a host address.
class SystemVerilogClassHeap final {
 public:
  using ConstructorStep = std::function<void(
      SystemVerilogClassHeap&, SystemVerilogClassHandle)>;

  explicit SystemVerilogClassHeap(
      SystemVerilogClassHeapLimits limits = {},
      std::uint64_t simulation_seed = 1);

  [[nodiscard]] SystemVerilogClassHandle allocate(
      const SystemVerilogClassDescriptor& descriptor);
  // Seeds the next allocated object's generator from its creating thread
  // (IEEE 1800-2017 18.14.1); without it the object seed derives from the
  // simulation seed and the class's allocation ordinal.
  void set_next_object_seed(std::optional<std::uint64_t> seed) noexcept {
    next_object_seed_ = seed;
  }
  [[nodiscard]] SystemVerilogClassHandle construct(
      const SystemVerilogClassDescriptor& descriptor,
      std::span<const ConstructorStep> constructor_steps);
  [[nodiscard]] bool release(SystemVerilogClassHandle handle) noexcept;
  void clear() noexcept;

  [[nodiscard]] bool contains(SystemVerilogClassHandle handle) const noexcept;
  [[nodiscard]] SystemVerilogClassObject& object(
      SystemVerilogClassHandle handle);
  [[nodiscard]] const SystemVerilogClassObject& object(
      SystemVerilogClassHandle handle) const;
  [[nodiscard]] SystemVerilogClassPropertyValue& property(
      SystemVerilogClassHandle handle,
      std::string_view name);
  [[nodiscard]] const SystemVerilogClassPropertyValue& property(
      SystemVerilogClassHandle handle,
      std::string_view name) const;
  // The property a simple name denotes in the object (IEEE 1800-2023 8.14:
  // a derived class's member hides the base's): `owner::name` of the
  // nearest class of the object's chain that declares it, searched from
  // the class `scope` (a method's class; empty: the object's own class)
  // up through its bases; none when no class does. property() takes only
  // the exact `owner::name` identity.
  [[nodiscard]] const SystemVerilogClassPropertyValue* member(
      SystemVerilogClassHandle handle,
      std::string_view name,
      std::string_view scope = {}) const;
  [[nodiscard]] SystemVerilogClassPropertyValue* member(
      SystemVerilogClassHandle handle,
      std::string_view name,
      std::string_view scope = {});
  [[nodiscard]] SystemVerilogClassRandomState& random_state(
      SystemVerilogClassHandle handle,
      std::string_view name);
  [[nodiscard]] const SystemVerilogClassRandomState& random_state(
      SystemVerilogClassHandle handle,
      std::string_view name) const;
  [[nodiscard]] SystemVerilogClassRandomStream random_stream(
      SystemVerilogClassHandle handle,
      std::string_view call_identity);
  [[nodiscard]] bool random_mode(
      SystemVerilogClassHandle handle,
      std::string_view property) const;
  void set_random_mode(
      SystemVerilogClassHandle handle,
      std::string_view property,
      bool enabled);
  [[nodiscard]] bool constraint_mode(
      SystemVerilogClassHandle handle,
      std::string_view constraint) const;
  // Object-level rand_mode(b) and constraint_mode(b).
  void set_all_random_modes(SystemVerilogClassHandle handle, bool enabled);
  void set_all_constraint_modes(
      SystemVerilogClassHandle handle, bool enabled);
  void set_constraint_mode(
      SystemVerilogClassHandle handle,
      std::string_view constraint,
      bool enabled);
  void reset_randc_cycle(
      SystemVerilogClassHandle handle,
      std::string_view property);
  void reseed_random(
      SystemVerilogClassHandle handle,
      std::uint64_t seed);
  void commit_randc_states(
      SystemVerilogClassHandle handle,
      std::vector<SystemVerilogClassRandcStateUpdate>& updates);
  // `new source` (IEEE 1800-2017 8.12): copies every property value and
  // random state, accounting the copied randc cycle state.
  void copy_properties(
      SystemVerilogClassHandle destination,
      SystemVerilogClassHandle source);
  [[nodiscard]] std::uint64_t simulation_seed() const noexcept {
    return simulation_seed_;
  }
  [[nodiscard]] SystemVerilogClassHandle checked_cast(
      SystemVerilogClassHandle handle,
      std::string_view declared_type) const;
  [[nodiscard]] static bool equal(
      SystemVerilogClassHandle left,
      SystemVerilogClassHandle right) noexcept {
    return left == right;
  }

  /// Records the properties reached for writing (property, member,
  /// watch_object) from now to end_value_watch, which tells whether one
  /// changed.
  void begin_value_watch() { value_watch_.begin(); }
  [[nodiscard]] bool end_value_watch();
  /// Reaches every property of the object, for a writer that takes the
  /// whole object (a randomization).
  void watch_object(SystemVerilogClassHandle handle);

  [[nodiscard]] std::size_t live_objects() const noexcept {
    return live_objects_;
  }
  [[nodiscard]] std::size_t storage_bytes() const noexcept {
    return storage_bytes_;
  }
  [[nodiscard]] std::vector<SystemVerilogClassHandle>
  live_handles() const;
  [[nodiscard]] const SystemVerilogClassHeapLimits& limits() const noexcept {
    return limits_;
  }
  /// The heap as a section of a run-state image: every slot with its
  /// generation, so a saved handle (slot and generation) names the same
  /// object after a restart (IEEE 1800-2023 D.9). Limits and the simulation
  /// seed come from the run's configuration and are not saved. Loading fails
  /// the archive, with the heap unchanged, when the bytes do not decode or the
  /// saved simulation seed differs from this run's.
  void run_state_io(RunStateArchive& archive);
  /// The layout of the live object `handle` (null for a null or stale one).
  [[nodiscard]] const SystemVerilogClassPropertyLayout* layout(
      SystemVerilogClassHandle handle) const noexcept;
  /// The position of property `name` of the live object `handle`: its
  /// layout's, else one a randomization appended; none when it has none.
  [[nodiscard]] std::optional<std::size_t> property_slot(
      SystemVerilogClassHandle handle, std::string_view name) const;
  /// The positions of the properties of the live object `handle` whose
  /// name's last `::` segment is `member`, ascending: its layout's, then
  /// those a randomization appended.
  [[nodiscard]] std::vector<std::size_t> member_slots(
      SystemVerilogClassHandle handle, std::string_view member) const;
  /// Appends the property `name` to the live object `handle` for the
  /// duration of a randomization (its synthetic variables and borrowed
  /// static ones; not accounted); returns its position.
  std::size_t append_property(SystemVerilogClassHandle handle,
      std::string name, SystemVerilogClassPropertyValue value);
  /// Drops the properties of the live object `handle` from position `count`
  /// on (never its layout's).
  void truncate_properties(SystemVerilogClassHandle handle, std::size_t count);

 private:
  struct Slot {
    std::uint32_t generation{1};
    bool occupied{};
    SystemVerilogClassObject object;
  };

  [[nodiscard]] static SystemVerilogClassHandle encode(
      std::uint32_t slot,
      std::uint32_t generation) noexcept;
  [[nodiscard]] static std::uint32_t slot_of(
      SystemVerilogClassHandle handle) noexcept;
  [[nodiscard]] static std::uint32_t generation_of(
      SystemVerilogClassHandle handle) noexcept;
  [[nodiscard]] const Slot* find(SystemVerilogClassHandle handle) const noexcept;
  [[nodiscard]] Slot* find(SystemVerilogClassHandle handle) noexcept;
  // The shared layout of `object`: one of the same dynamic type and
  // specialization with the same names, else a new one.
  [[nodiscard]] std::shared_ptr<const SystemVerilogClassPropertyLayout>
  shared_layout(const SystemVerilogClassObject& object);
  // Each occupied slot's layout, by slot; not part of the run-state image
  // (rebuilt from the objects when one is loaded).
  void rebuild_layouts();

  SystemVerilogClassHeapLimits limits_;
  std::vector<Slot> slots_;
  std::vector<std::shared_ptr<const SystemVerilogClassPropertyLayout>>
      layouts_;
  // Each slot's appended properties, indexed as a layout's are.
  struct PropertyTail {
    SystemVerilogClassPropertyLayout::Names slots;
    SystemVerilogClassPropertyLayout::Members members;
  };
  std::vector<PropertyTail> tails_;
  std::unordered_map<std::string,
      std::shared_ptr<const SystemVerilogClassPropertyLayout>,
      SystemVerilogClassNameHash, std::equal_to<>>
      layout_cache_;
  std::set<std::uint32_t> free_slots_;
  std::size_t live_objects_{};
  std::size_t storage_bytes_{};
  std::uint64_t simulation_seed_{1};
  std::map<std::string, std::uint64_t, std::less<>> next_object_ordinals_;
  std::optional<std::uint64_t> next_object_seed_;
  SystemVerilogClassValueWatch value_watch_;
};

}  // namespace fsim::runtime
