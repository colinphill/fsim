// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/class_heap.hpp"
#include "fsim/semantic/lookup_verify.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace fsim::runtime {

namespace {

[[nodiscard]] std::uint64_t mixed(const std::uint64_t input) noexcept {
  auto value = input;
  value = (value ^ (value >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27U)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

[[nodiscard]] std::uint64_t identity_hash(
    const std::string_view identity) noexcept {
  auto value = UINT64_C(14695981039346656037);
  for (const auto character : identity) {
    value ^= static_cast<std::uint8_t>(character);
    value *= UINT64_C(1099511628211);
  }
  return value;
}

[[nodiscard]] std::uint64_t derived_seed(
    const std::uint64_t parent,
    const std::string_view identity,
    const std::uint64_t ordinal) noexcept {
  return mixed(
      parent ^ identity_hash(identity)
      ^ mixed(ordinal + UINT64_C(0x9e3779b97f4a7c15)));
}

[[nodiscard]] std::size_t checked_add(
    const std::size_t left,
    const std::size_t right,
    const std::string_view description) {
  if (right > std::numeric_limits<std::size_t>::max() - left) {
    throw std::length_error{
        std::string{description} + " exceeds addressable storage"};
  }
  return left + right;
}

[[nodiscard]] std::size_t packed_bytes(
    const std::size_t width,
    const std::size_t planes) {
  if (width > std::numeric_limits<std::size_t>::max() - 7U) {
    throw std::length_error{"class property width exceeds addressable storage"};
  }
  const auto bytes = (width + 7U) / 8U;
  if (planes != 0
      && bytes > std::numeric_limits<std::size_t>::max() / planes) {
    throw std::length_error{"class property storage size overflows"};
  }
  return bytes * planes;
}

[[nodiscard]] std::size_t property_bytes(
    const SystemVerilogClassPropertyDescriptor& descriptor) {
  std::size_t payload{};
  switch (descriptor.kind) {
    case SystemVerilogClassPropertyKind::Bit2:
      payload = packed_bytes(descriptor.width, 1U);
      break;
    case SystemVerilogClassPropertyKind::Logic4:
      payload = packed_bytes(descriptor.width, 2U);
      break;
    case SystemVerilogClassPropertyKind::Logic9:
      payload = packed_bytes(descriptor.width, 4U);
      break;
    case SystemVerilogClassPropertyKind::Integer:
      payload = sizeof(std::int64_t);
      break;
    case SystemVerilogClassPropertyKind::ClassHandle:
      payload = sizeof(SystemVerilogClassHandle);
      break;
    case SystemVerilogClassPropertyKind::Container:
      if (descriptor.handle_container) {
        const auto elements =
            descriptor.handle_container->reserve_maximum_storage
                ? descriptor.handle_container->maximum_elements
                : descriptor.handle_container->initial_elements;
        if (elements
            > std::numeric_limits<std::size_t>::max()
                / sizeof(SystemVerilogClassHandle)) {
          throw std::length_error{
              "class handle container storage size overflows"};
        }
        payload = elements * sizeof(SystemVerilogClassHandle);
      }
      break;
    case SystemVerilogClassPropertyKind::String:
      break;
  }
  if (descriptor.random_kind != SystemVerilogClassRandomKind::None) {
    constexpr auto fixed_random_state_bytes = sizeof(std::uint8_t)
        + 2U * sizeof(std::uint64_t) + sizeof(std::size_t) + 2U;
    payload = checked_add(
        payload, fixed_random_state_bytes, "class random state");
    payload = checked_add(
        payload, descriptor.nominal_type.size(), "class random state");
  }
  return payload;
}

[[nodiscard]] SystemVerilogClassObject make_object(
    const SystemVerilogClassDescriptor& descriptor) {
  if (descriptor.declared_type.empty()
      || descriptor.dynamic_type.empty()
      || descriptor.specialization_identity.empty()) {
    throw std::invalid_argument{
        "class allocation requires declared, dynamic, and specialization identities"};
  }
  SystemVerilogClassObject object;
  object.declared_type = descriptor.declared_type;
  object.dynamic_type = descriptor.dynamic_type;
  object.specialization_identity = descriptor.specialization_identity;
  object.assignable_declared_types = descriptor.assignable_declared_types;
  if (object.assignable_declared_types.empty()) {
    object.assignable_declared_types.push_back(object.dynamic_type);
  }
  if (std::ranges::find(
          object.assignable_declared_types,
          object.dynamic_type)
      == object.assignable_declared_types.end()) {
    throw std::invalid_argument{
        "class descriptor assignable types omit the dynamic type"};
  }
  if (std::ranges::find(
          object.assignable_declared_types,
          object.declared_type)
      == object.assignable_declared_types.end()) {
    throw std::invalid_argument{
        "class dynamic type is not assignable to its declared handle type"};
  }
  object.property_names.reserve(descriptor.properties.size());
  object.properties.reserve(descriptor.properties.size());
  std::set<std::string> property_names;
  for (const auto& descriptor_property : descriptor.properties) {
    if (descriptor_property.name.empty()) {
      throw std::invalid_argument{"class property name must not be empty"};
    }
    if (!property_names.insert(descriptor_property.name).second) {
      throw std::invalid_argument{
          "duplicate class property descriptor '"
          + descriptor_property.name + "'"};
    }
    object.accounted_bytes = checked_add(
        object.accounted_bytes,
        property_bytes(descriptor_property),
        "class object");
    SystemVerilogClassPropertyValue property;
    property.kind = descriptor_property.kind;
    property.nested_handles = descriptor_property.nested_handles;
    property.signed_value = descriptor_property.signed_value;
    const auto width = descriptor_property.kind
            == SystemVerilogClassPropertyKind::Integer
        ? std::size_t{64}
        : descriptor_property.width;
    if (descriptor_property.kind == SystemVerilogClassPropertyKind::Bit2) {
      property.packed = PackedLogic4(width, Logic4::zero);
    } else if (
        descriptor_property.kind == SystemVerilogClassPropertyKind::Logic4) {
      property.packed = PackedLogic4(width, Logic4::x);
    } else if (
        descriptor_property.kind == SystemVerilogClassPropertyKind::Logic9) {
      property.packed = PackedLogic4(width, Logic4::x).promoted_to_logic9();
    } else if (
        descriptor_property.kind == SystemVerilogClassPropertyKind::Integer) {
      property.packed = PackedLogic4(width, Logic4::zero);
    } else if (
        descriptor_property.kind == SystemVerilogClassPropertyKind::Container
        && descriptor_property.handle_container) {
      property.handle_container.emplace(
          *descriptor_property.handle_container);
    }
    if (descriptor_property.initial_packed) {
      if (property.packed.width()
          != descriptor_property.initial_packed->width()) {
        throw std::invalid_argument{
            "class property initializer width does not match its type"};
      }
      property.packed = *descriptor_property.initial_packed;
    }
    if (descriptor_property.initial_container) {
      if (descriptor_property.kind != SystemVerilogClassPropertyKind::Container
          || descriptor_property.handle_container) {
        throw std::invalid_argument{
            "class container default requires a value container property"};
      }
      property.container = *descriptor_property.initial_container;
    }
    if (descriptor_property.initial_string) {
      if (descriptor_property.kind
          != SystemVerilogClassPropertyKind::String) {
        throw std::invalid_argument{
            "class string initializer requires a string property"};
      }
      property.string = *descriptor_property.initial_string;
    }
    if (descriptor_property.random_kind
        != SystemVerilogClassRandomKind::None) {
      if (descriptor_property.nominal_type.empty()
          && descriptor_property.builtin
              == support::SystemVerilogBuiltinType::none) {
        throw std::invalid_argument{
            "random class property requires an exact nominal type"};
      }
      if (descriptor_property.random_kind
              == SystemVerilogClassRandomKind::Randc
          && (descriptor_property.kind
                  == SystemVerilogClassPropertyKind::String
              || descriptor_property.kind
                  == SystemVerilogClassPropertyKind::ClassHandle
              || descriptor_property.kind
                  == SystemVerilogClassPropertyKind::Container)) {
        throw std::invalid_argument{
            "randc class property requires an integral or enum profile"};
      }
      property.random_state = SystemVerilogClassRandomState{
          descriptor_property.random_kind,
          width,
          descriptor_property.signed_value,
          descriptor_property.nominal_type,
          true,
          0,
          0,
          0,
          0,
          {},
          0,
          descriptor_property.builtin};
    }
    object.property_names.push_back(descriptor_property.name);
    object.properties.push_back(std::move(property));
  }
  for (const auto& [identity, enabled] : descriptor.constraint_modes) {
    if (identity.empty()
        || !object.constraint_modes.emplace(identity, enabled).second) {
      throw std::invalid_argument{
          "class constraint mode requires a unique canonical identity"};
    }
    object.accounted_bytes = checked_add(
        object.accounted_bytes,
        identity.size() + sizeof(bool),
        "class constraint mode");
  }
  return object;
}

// The position of `name` among `names` from `first` on (the old search;
// verify mode and the properties past a layout).
[[nodiscard]] std::optional<std::size_t> searched_slot(
    const std::vector<std::string>& names, const std::string_view name,
    const std::size_t first = 0) {
  for (auto index = first; index < names.size(); ++index) {
    if (names[index] == name) return index;
  }
  return std::nullopt;
}

}  // namespace

// The last `::` segment of `name` (the member name of `Owner::member`).
[[nodiscard]] static std::string_view member_segment(const std::string_view name) {
  const auto separator = name.rfind("::");
  return separator == std::string_view::npos ? name
                                             : name.substr(separator + 2U);
}

void SystemVerilogClassPropertyLayout::index(Names& slots, Members& members,
    const std::string& name, const std::uint32_t slot) {
  slots.try_emplace(name, slot);
  auto& positions = members[std::string{member_segment(name)}];
  positions.push_back(slot);
}

std::shared_ptr<const SystemVerilogClassPropertyLayout>
SystemVerilogClassPropertyLayout::build(const SystemVerilogClassObject& object) {
  auto layout = std::make_shared<SystemVerilogClassPropertyLayout>();
  layout->property_names = object.property_names;
  layout->assignable_declared_types = object.assignable_declared_types;
  layout->slots.reserve(object.property_names.size());
  for (std::uint32_t index{}; index < object.property_names.size(); ++index) {
    SystemVerilogClassPropertyLayout::index(layout->slots, layout->members,
        object.property_names[index], index);
  }
  for (std::uint32_t index{};
       index < object.assignable_declared_types.size(); ++index) {
    layout->views.try_emplace(object.assignable_declared_types[index], index);
  }
  return layout;
}

bool SystemVerilogClassPropertyLayout::matches(
    const SystemVerilogClassObject& object) const noexcept {
  return property_names == object.property_names
      && assignable_declared_types == object.assignable_declared_types;
}

std::shared_ptr<const SystemVerilogClassPropertyLayout>
SystemVerilogClassHeap::shared_layout(const SystemVerilogClassObject& object) {
  auto key = object.dynamic_type;
  key += '\n';
  key += object.specialization_identity;
  if (const auto found = layout_cache_.find(key);
      found != layout_cache_.end() && found->second->matches(object)) {
    return found->second;
  }
  auto layout = SystemVerilogClassPropertyLayout::build(object);
  layout_cache_.insert_or_assign(std::move(key), layout);
  return layout;
}

void SystemVerilogClassHeap::rebuild_layouts() {
  layouts_.assign(slots_.size(), nullptr);
  tails_.assign(slots_.size(), PropertyTail{});
  // An image is saved between simulation steps, when no randomization has
  // appended properties: each object holds its descriptor's.
  for (std::size_t index{}; index < slots_.size(); ++index) {
    if (slots_[index].occupied) {
      layouts_[index] = shared_layout(slots_[index].object);
    }
  }
}

const SystemVerilogClassPropertyLayout* SystemVerilogClassHeap::layout(
    const SystemVerilogClassHandle handle) const noexcept {
  if (find(handle) == nullptr) return nullptr;
  const auto index = slot_of(handle);
  return index < layouts_.size() ? layouts_[index].get() : nullptr;
}

std::optional<std::size_t> SystemVerilogClassHeap::property_slot(
    const SystemVerilogClassHandle handle, const std::string_view name) const {
  const auto& value = object(handle);
  const auto* const indexed = layout(handle);
  return semantic::checked_find(
      "SystemVerilogClassHeap::property_slot",
      [&]() -> std::optional<std::size_t> {
        if (indexed == nullptr) {
          throw std::logic_error{"class object has no property layout"};
        }
        if (const auto found = indexed->slots.find(name);
            found != indexed->slots.end()) {
          return found->second;
        }
        const auto& tail = tails_[slot_of(handle)];
        if (const auto found = tail.slots.find(name);
            found != tail.slots.end()) {
          return found->second;
        }
        return std::nullopt;
      },
      [&] { return searched_slot(value.property_names, name); });
}

std::vector<std::size_t> SystemVerilogClassHeap::member_slots(
    const SystemVerilogClassHandle handle, const std::string_view member) const {
  const auto* const indexed = layout(handle);
  if (indexed == nullptr) {
    (void)object(handle);
    throw std::logic_error{"class object has no property layout"};
  }
  std::vector<std::size_t> result;
  if (const auto found = indexed->members.find(member);
      found != indexed->members.end()) {
    result.assign(found->second.begin(), found->second.end());
  }
  const auto& tail = tails_[slot_of(handle)];
  if (const auto found = tail.members.find(member);
      found != tail.members.end()) {
    result.insert(result.end(), found->second.begin(), found->second.end());
  }
  return result;
}

std::size_t SystemVerilogClassHeap::append_property(
    const SystemVerilogClassHandle handle, std::string name,
    SystemVerilogClassPropertyValue value) {
  auto& held = object(handle);
  const auto slot = held.properties.size();
  if (slot >= std::numeric_limits<std::uint32_t>::max()) {
    throw std::length_error{"SystemVerilog class property count overflows"};
  }
  auto& tail = tails_[slot_of(handle)];
  SystemVerilogClassPropertyLayout::index(
      tail.slots, tail.members, name, static_cast<std::uint32_t>(slot));
  held.property_names.push_back(std::move(name));
  held.properties.push_back(std::move(value));
  return slot;
}

void SystemVerilogClassHeap::truncate_properties(
    const SystemVerilogClassHandle handle, const std::size_t count) {
  auto& held = object(handle);
  const auto* const indexed = layout(handle);
  if (indexed == nullptr || count < indexed->property_names.size()) {
    throw std::logic_error{
        "class property truncation would drop a declared property"};
  }
  if (count >= held.property_names.size()) return;
  held.properties.resize(count);
  held.property_names.resize(count);
  auto& tail = tails_[slot_of(handle)];
  tail = {};
  for (auto slot = indexed->property_names.size(); slot < count; ++slot) {
    SystemVerilogClassPropertyLayout::index(tail.slots, tail.members,
        held.property_names[slot], static_cast<std::uint32_t>(slot));
  }
}

SystemVerilogClassHeap::SystemVerilogClassHeap(
    const SystemVerilogClassHeapLimits limits,
    const std::uint64_t simulation_seed)
    : limits_(limits), simulation_seed_(simulation_seed) {}

std::uint64_t SystemVerilogClassRandomStream::next_u64() noexcept {
  state += UINT64_C(0x9e3779b97f4a7c15);
  return mixed(state);
}

std::uint32_t SystemVerilogClassRandomStream::next_u32() noexcept {
  return static_cast<std::uint32_t>(next_u64() >> 32U);
}

SystemVerilogClassHandle SystemVerilogClassHeap::encode(
    const std::uint32_t slot,
    const std::uint32_t generation) noexcept {
  return (static_cast<std::uint64_t>(generation) << 32U)
      | (static_cast<std::uint64_t>(slot) + 1U);
}

std::uint32_t SystemVerilogClassHeap::slot_of(
    const SystemVerilogClassHandle handle) noexcept {
  const auto encoded = static_cast<std::uint32_t>(handle);
  return encoded == 0U
      ? std::numeric_limits<std::uint32_t>::max()
      : encoded - 1U;
}

std::uint32_t SystemVerilogClassHeap::generation_of(
    const SystemVerilogClassHandle handle) noexcept {
  return static_cast<std::uint32_t>(handle >> 32U);
}

const SystemVerilogClassHeap::Slot* SystemVerilogClassHeap::find(
    const SystemVerilogClassHandle handle) const noexcept {
  if (handle == 0) return nullptr;
  const auto slot = slot_of(handle);
  if (slot >= slots_.size()) return nullptr;
  const auto& candidate = slots_[slot];
  return candidate.occupied
          && candidate.generation == generation_of(handle)
      ? &candidate
      : nullptr;
}

SystemVerilogClassHeap::Slot* SystemVerilogClassHeap::find(
    const SystemVerilogClassHandle handle) noexcept {
  return const_cast<Slot*>(
      std::as_const(*this).find(handle));
}

SystemVerilogClassHandle SystemVerilogClassHeap::allocate(
    const SystemVerilogClassDescriptor& descriptor) {
  if (live_objects_ >= limits_.maximum_live_objects) {
    throw std::length_error{"SystemVerilog class live-object budget exceeded"};
  }
  auto object_value = make_object(descriptor);
  if (object_value.accounted_bytes
      > limits_.maximum_storage_bytes - storage_bytes_) {
    throw std::length_error{"SystemVerilog class storage budget exceeded"};
  }
  if (descriptor.random_root_identity.empty()) {
    throw std::invalid_argument{
        "class random root identity must not be empty"};
  }
  const auto ordinal_entry = next_object_ordinals_.find(
      descriptor.random_root_identity);
  const auto object_ordinal = ordinal_entry == next_object_ordinals_.end()
      ? std::uint64_t{}
      : ordinal_entry->second;
  if (object_ordinal == std::numeric_limits<std::uint64_t>::max()) {
    throw std::overflow_error{"class random object ordinal exhausted"};
  }
  object_value.random_root_identity = descriptor.random_root_identity;
  object_value.random_root_seed = derived_seed(
      simulation_seed_, descriptor.random_root_identity, 0);
  object_value.random_object_ordinal = object_ordinal;
  // An object created by `new` in a thread is seeded with the thread's next
  // random value (IEEE 1800-2023 18.14.1), and with nothing else: no text of
  // its class, so declarations added elsewhere leave it.
  // An object created outside every thread (by the tool, before the run)
  // takes the next value of its root's own stream.
  object_value.random_object_seed = next_object_seed_
      ? *next_object_seed_
      : derived_seed(object_value.random_root_seed, "unthreaded",
            object_ordinal);
  next_object_seed_.reset();
  for (std::size_t index = 0; index < object_value.properties.size(); ++index) {
    auto& state = object_value.properties[index].random_state;
    if (state) {
      // A randc property's cycle stream, by its place in the object.
      state->stream_seed = derived_seed(
          object_value.random_object_seed, "randc", index);
    }
  }

  std::uint32_t slot_index{};
  if (!free_slots_.empty()) {
    const auto free = free_slots_.begin();
    slot_index = *free;
    free_slots_.erase(free);
    auto& slot = slots_[slot_index];
    if (slot.generation == std::numeric_limits<std::uint32_t>::max()) {
      throw std::overflow_error{"SystemVerilog class handle generation exhausted"};
    }
    ++slot.generation;
    slot.object = std::move(object_value);
    slot.occupied = true;
    layouts_.resize(slots_.size());
    tails_.resize(slots_.size());
    layouts_[slot_index] = shared_layout(slot.object);
    tails_[slot_index] = {};
  } else {
    if (slots_.size() >= std::numeric_limits<std::uint32_t>::max()) {
      throw std::length_error{"SystemVerilog class handle slots exhausted"};
    }
    slot_index = static_cast<std::uint32_t>(slots_.size());
    Slot slot;
    slot.occupied = true;
    slot.object = std::move(object_value);
    slots_.push_back(std::move(slot));
    layouts_.resize(slots_.size());
    tails_.resize(slots_.size());
    layouts_[slot_index] = shared_layout(slots_[slot_index].object);
    tails_[slot_index] = {};
  }
  ++live_objects_;
  storage_bytes_ += slots_[slot_index].object.accounted_bytes;
  next_object_ordinals_[descriptor.random_root_identity] =
      object_ordinal + 1U;
  return encode(slot_index, slots_[slot_index].generation);
}

SystemVerilogClassHandle SystemVerilogClassHeap::construct(
    const SystemVerilogClassDescriptor& descriptor,
    const std::span<const ConstructorStep> constructor_steps) {
  const auto handle = allocate(descriptor);
  try {
    for (const auto& step : constructor_steps) {
      if (!step) {
        throw std::invalid_argument{"class constructor step is empty"};
      }
      step(*this, handle);
    }
  } catch (...) {
    (void)release(handle);
    throw;
  }
  return handle;
}

bool SystemVerilogClassHeap::release(
    const SystemVerilogClassHandle handle) noexcept {
  auto* slot = find(handle);
  if (slot == nullptr) return false;
  storage_bytes_ -= slot->object.accounted_bytes;
  slot->object = {};
  slot->occupied = false;
  if (slot_of(handle) < layouts_.size()) {
    layouts_[slot_of(handle)] = nullptr;
    tails_[slot_of(handle)] = {};
  }
  --live_objects_;
  if (slot->generation != std::numeric_limits<std::uint32_t>::max()) {
    free_slots_.insert(slot_of(handle));
  }
  return true;
}

void SystemVerilogClassHeap::clear() noexcept {
  for (std::uint32_t index = 0; index < slots_.size(); ++index) {
    auto& slot = slots_[index];
    if (!slot.occupied) continue;
    slot.object = {};
    slot.occupied = false;
    if (index < layouts_.size()) {
      layouts_[index] = nullptr;
      tails_[index] = {};
    }
    if (slot.generation != std::numeric_limits<std::uint32_t>::max()) {
      free_slots_.insert(index);
    }
  }
  live_objects_ = 0;
  storage_bytes_ = 0;
  next_object_ordinals_.clear();
}

bool SystemVerilogClassHeap::contains(
    const SystemVerilogClassHandle handle) const noexcept {
  return find(handle) != nullptr;
}

SystemVerilogClassObject& SystemVerilogClassHeap::object(
    const SystemVerilogClassHandle handle) {
  auto* slot = find(handle);
  if (slot == nullptr) {
    throw std::out_of_range{"null or stale SystemVerilog class handle"};
  }
  return slot->object;
}

const SystemVerilogClassObject& SystemVerilogClassHeap::object(
    const SystemVerilogClassHandle handle) const {
  const auto* slot = find(handle);
  if (slot == nullptr) {
    throw std::out_of_range{"null or stale SystemVerilog class handle"};
  }
  return slot->object;
}

void SystemVerilogClassValueWatch::reach(
    const Key key, const SystemVerilogClassPropertyValue& value) {
  if (!active_) return;
  const auto place = held_.lower_bound(key);
  if (place != held_.end() && place->first == key) return;
  held_.emplace_hint(place, key,
      Held{value.packed, value.handle, value.string, value.handle_container,
          value.container});
}

bool SystemVerilogClassValueWatch::same(
    const Held& held, const SystemVerilogClassPropertyValue& now) {
  if (held.packed != now.packed || held.handle != now.handle
      || held.string != now.string || held.container != now.container
      || held.handle_container.has_value()
          != now.handle_container.has_value()) {
    return false;
  }
  return !held.handle_container
      || (std::ranges::equal(
              held.handle_container->sequential_values(),
              now.handle_container->sequential_values())
          && held.handle_container->keyed_values()
              == now.handle_container->keyed_values());
}

bool SystemVerilogClassHeap::end_value_watch() {
  return value_watch_.finish(
      [this](const SystemVerilogClassValueWatch::Key& key)
          -> const SystemVerilogClassPropertyValue* {
        const auto handle = static_cast<SystemVerilogClassHandle>(key.first);
        if (!contains(handle)) return nullptr;
        const auto& properties = std::as_const(*this).object(handle).properties;
        return key.second < properties.size() ? &properties[key.second]
                                              : nullptr;
      });
}

void SystemVerilogClassHeap::watch_object(
    const SystemVerilogClassHandle handle) {
  if (!value_watch_.active()) return;
  const auto& properties = std::as_const(*this).object(handle).properties;
  for (std::size_t slot = 0U; slot < properties.size(); ++slot) {
    value_watch_.reach(
        {static_cast<std::uintptr_t>(handle), slot}, properties[slot]);
  }
}

SystemVerilogClassPropertyValue& SystemVerilogClassHeap::property(
    const SystemVerilogClassHandle handle,
    const std::string_view name) {
  auto& value = const_cast<SystemVerilogClassPropertyValue&>(
      std::as_const(*this).property(handle, name));
  if (value_watch_.active()) {
    value_watch_.reach({static_cast<std::uintptr_t>(handle),
        static_cast<std::size_t>(
            &value - std::as_const(*this).object(handle).properties.data())},
        value);
  }
  return value;
}

const SystemVerilogClassPropertyValue& SystemVerilogClassHeap::property(
    const SystemVerilogClassHandle handle,
    const std::string_view name) const {
  const auto& value = object(handle);
  const auto slot = property_slot(handle, name);
  if (!slot) {
    throw std::out_of_range{
        "SystemVerilog class property '" + std::string{name}
        + "' does not exist"};
  }
  return value.properties[*slot];
}

const SystemVerilogClassPropertyValue* SystemVerilogClassHeap::member(
    const SystemVerilogClassHandle handle,
    const std::string_view name,
    const std::string_view scope) const {
  const auto& value = object(handle);
  const auto* const indexed = layout(handle);
  // The chain lists the object's class first, then each base: the property
  // `Owner::name` of the first owner from `scope` (the object's class when
  // empty) that declares it.
  const auto old_scan = [&]() -> std::optional<std::size_t> {
    auto owner = value.assignable_declared_types.begin();
    if (!scope.empty()) {
      owner = std::ranges::find(value.assignable_declared_types, scope);
    }
    for (; owner != value.assignable_declared_types.end(); ++owner) {
      if (const auto found = searched_slot(
              value.property_names, *owner + "::" + std::string{name})) {
        return found;
      }
    }
    return std::nullopt;
  };
  const auto slot = semantic::checked_find("SystemVerilogClassHeap::member",
      [&]() -> std::optional<std::size_t> {
        if (indexed == nullptr) {
          throw std::logic_error{"class object has no property layout"};
        }
        std::size_t first{};
        if (!scope.empty()) {
          const auto view = indexed->views.find(scope);
          if (view == indexed->views.end()) return std::nullopt;
          first = view->second;
        }
        // Of the properties `Owner::name`, the one whose owner comes first
        // from `scope` (the first such property for a name given twice).
        std::optional<std::pair<std::size_t, std::size_t>> best;
        for (const auto slot : member_slots(handle, member_segment(name))) {
          const std::string_view property = value.property_names[slot];
          if (property.size() < name.size() + 2U
              || !property.ends_with(name)
              || property.substr(property.size() - name.size() - 2U, 2U)
                  != "::") {
            continue;
          }
          const auto view = indexed->views.find(
              property.substr(0U, property.size() - name.size() - 2U));
          if (view == indexed->views.end() || view->second < first) continue;
          if (!best || view->second < best->first) {
            best.emplace(view->second, slot);
          }
        }
        return best ? std::optional<std::size_t>{best->second} : std::nullopt;
      },
      old_scan);
  return slot ? &value.properties[*slot] : nullptr;
}

SystemVerilogClassPropertyValue* SystemVerilogClassHeap::member(
    const SystemVerilogClassHandle handle,
    const std::string_view name,
    const std::string_view scope) {
  auto* const value = const_cast<SystemVerilogClassPropertyValue*>(
      std::as_const(*this).member(handle, name, scope));
  if (value != nullptr && value_watch_.active()) {
    value_watch_.reach({static_cast<std::uintptr_t>(handle),
        static_cast<std::size_t>(
            value - std::as_const(*this).object(handle).properties.data())},
        *value);
  }
  return value;
}

SystemVerilogClassRandomState& SystemVerilogClassHeap::random_state(
    const SystemVerilogClassHandle handle,
    const std::string_view name) {
  auto& state = property(handle, name).random_state;
  if (!state || state->kind == SystemVerilogClassRandomKind::None) {
    throw std::invalid_argument{
        "SystemVerilog class property '" + std::string{name}
        + "' is not randomizable"};
  }
  return *state;
}

const SystemVerilogClassRandomState& SystemVerilogClassHeap::random_state(
    const SystemVerilogClassHandle handle,
    const std::string_view name) const {
  const auto& state = property(handle, name).random_state;
  if (!state || state->kind == SystemVerilogClassRandomKind::None) {
    throw std::invalid_argument{
        "SystemVerilog class property '" + std::string{name}
        + "' is not randomizable"};
  }
  return *state;
}

SystemVerilogClassRandomStream SystemVerilogClassHeap::random_stream(
    const SystemVerilogClassHandle handle,
    const std::string_view call_identity) {
  if (call_identity.empty()) {
    throw std::invalid_argument{
        "class random call identity must not be empty"};
  }
  auto& value = object(handle);
  auto [position, inserted] = value.random_call_ordinals.try_emplace(
      std::string{call_identity}, 0);
  (void)inserted;
  if (position->second == std::numeric_limits<std::uint64_t>::max()) {
    throw std::overflow_error{"class random call ordinal exhausted"};
  }
  const auto call_ordinal = position->second++;
  const auto call_seed = derived_seed(
      value.random_object_seed, call_identity, call_ordinal);
  return {
      simulation_seed_,
      value.random_root_seed,
      value.random_object_seed,
      call_seed,
      call_seed,
      call_ordinal};
}

bool SystemVerilogClassHeap::random_mode(
    const SystemVerilogClassHandle handle,
    const std::string_view property_name) const {
  return random_state(handle, property_name).enabled;
}

void SystemVerilogClassHeap::set_random_mode(
    const SystemVerilogClassHandle handle,
    const std::string_view property_name,
    const bool enabled) {
  random_state(handle, property_name).enabled = enabled;
}

bool SystemVerilogClassHeap::constraint_mode(
    const SystemVerilogClassHandle handle,
    const std::string_view constraint) const {
  const auto& modes = object(handle).constraint_modes;
  const auto found = modes.find(constraint);
  if (found == modes.end()) {
    throw std::out_of_range{
        "SystemVerilog class constraint '" + std::string{constraint}
        + "' does not exist"};
  }
  return found->second;
}

void SystemVerilogClassHeap::set_constraint_mode(
    const SystemVerilogClassHandle handle,
    const std::string_view constraint,
    const bool enabled) {
  auto& modes = object(handle).constraint_modes;
  const auto found = modes.find(constraint);
  if (found == modes.end()) {
    throw std::out_of_range{
        "SystemVerilog class constraint '" + std::string{constraint}
        + "' does not exist"};
  }
  found->second = enabled;
}

void SystemVerilogClassHeap::set_all_random_modes(
    const SystemVerilogClassHandle handle, const bool enabled) {
  for (auto& property : object(handle).properties) {
    if (property.random_state) property.random_state->enabled = enabled;
  }
}

void SystemVerilogClassHeap::set_all_constraint_modes(
    const SystemVerilogClassHandle handle, const bool enabled) {
  for (auto& entry : object(handle).constraint_modes) {
    entry.second = enabled;
  }
}

void SystemVerilogClassHeap::reset_randc_cycle(
    const SystemVerilogClassHandle handle,
    const std::string_view property_name) {
  auto& value = object(handle);
  auto& state = random_state(handle, property_name);
  if (state.kind != SystemVerilogClassRandomKind::Randc) {
    throw std::invalid_argument{
        "SystemVerilog class property '" + std::string{property_name}
        + "' is not randc"};
  }
  const auto released =
      state.randc_used_values.size() * sizeof(std::uint64_t);
  value.accounted_bytes -= released;
  storage_bytes_ -= released;
  state.randc_domain_signature = 0;
  state.randc_cycle = 0;
  state.randc_used_values.clear();
  state.randc_position = 0;
}

void SystemVerilogClassHeap::reseed_random(
    const SystemVerilogClassHandle handle,
    const std::uint64_t seed) {
  auto& value = object(handle);
  value.random_object_seed = seed;
  value.random_call_ordinals.clear();
  std::size_t released{};
  for (std::size_t index = 0; index < value.properties.size(); ++index) {
    auto& state = value.properties[index].random_state;
    if (!state) continue;
    state->stream_seed = derived_seed(seed, "randc", index);
    released += state->randc_used_values.size() * sizeof(std::uint64_t);
    state->randc_domain_signature = 0;
    state->randc_cycle = 0;
    state->randc_used_values.clear();
    state->randc_position = 0;
  }
  value.accounted_bytes -= released;
  storage_bytes_ -= released;
}

void SystemVerilogClassHeap::commit_randc_states(
    const SystemVerilogClassHandle handle,
    std::vector<SystemVerilogClassRandcStateUpdate>& updates) {
  auto& value = object(handle);
  std::set<std::size_t> indices;
  std::size_t old_bytes{};
  std::size_t new_bytes{};
  for (const auto& update : updates) {
    if (update.property_index >= value.properties.size()
        || !indices.insert(update.property_index).second) {
      throw std::invalid_argument{"randc state update has an invalid property index"};
    }
    const auto& current = value.properties[update.property_index].random_state;
    if (!current || current->kind != SystemVerilogClassRandomKind::Randc
        || update.state.kind != SystemVerilogClassRandomKind::Randc
        || update.state.width != current->width
        || update.state.nominal_type != current->nominal_type
        || update.state.builtin != current->builtin) {
      throw std::invalid_argument{"randc state update does not match its property"};
    }
    std::set<std::uint64_t> used;
    if (std::ranges::any_of(
            update.state.randc_used_values,
            [&](const auto index) { return !used.insert(index).second; })) {
      throw std::invalid_argument{"randc state update repeats a used value"};
    }
    old_bytes = checked_add(
        old_bytes,
        current->randc_used_values.size() * sizeof(std::uint64_t),
        "randc cycle state");
    new_bytes = checked_add(
        new_bytes,
        update.state.randc_used_values.size() * sizeof(std::uint64_t),
        "randc cycle state");
  }
  const auto retained_object_bytes = value.accounted_bytes - old_bytes;
  const auto retained_storage_bytes = storage_bytes_ - old_bytes;
  const auto updated_object_bytes = checked_add(
      retained_object_bytes, new_bytes, "randc cycle state");
  const auto updated_storage_bytes = checked_add(
      retained_storage_bytes, new_bytes, "randc cycle state");
  if (updated_storage_bytes > limits_.maximum_storage_bytes) {
    throw std::length_error{"SystemVerilog class storage budget exceeded"};
  }
  value.accounted_bytes = updated_object_bytes;
  storage_bytes_ = updated_storage_bytes;
  for (auto& update : updates) {
    value.properties[update.property_index].random_state =
        std::move(update.state);
  }
}

void SystemVerilogClassHeap::copy_properties(
    const SystemVerilogClassHandle destination,
    const SystemVerilogClassHandle source) {
  const auto randc_bytes = [](const SystemVerilogClassObject& value) {
    std::size_t bytes{};
    for (const auto& property : value.properties) {
      if (property.random_state) {
        bytes = checked_add(
            bytes,
            property.random_state->randc_used_values.size()
                * sizeof(std::uint64_t),
            "randc cycle state");
      }
    }
    return bytes;
  };
  const auto& from = object(source);
  auto& to = object(destination);
  if (from.properties.size() != to.properties.size()) {
    throw std::invalid_argument{"class copy has a different property layout"};
  }
  const auto old_bytes = randc_bytes(to);
  const auto new_bytes = randc_bytes(from);
  const auto updated_storage_bytes = checked_add(
      storage_bytes_ - old_bytes, new_bytes, "randc cycle state");
  if (updated_storage_bytes > limits_.maximum_storage_bytes) {
    throw std::length_error{"SystemVerilog class storage budget exceeded"};
  }
  to.properties = from.properties;
  to.accounted_bytes = to.accounted_bytes - old_bytes + new_bytes;
  storage_bytes_ = updated_storage_bytes;
}

SystemVerilogClassHandle SystemVerilogClassHeap::checked_cast(
    const SystemVerilogClassHandle handle,
    const std::string_view declared_type) const {
  if (handle == 0) return 0;
  const auto& value = object(handle);
  const auto* const indexed = layout(handle);
  const bool viewable = semantic::checked_find(
      "SystemVerilogClassHeap::checked_cast",
      [&] {
        if (indexed == nullptr) {
          throw std::logic_error{"class object has no property layout"};
        }
        return indexed->views.contains(declared_type);
      },
      [&] {
        return std::ranges::find(value.assignable_declared_types,
                   declared_type)
            != value.assignable_declared_types.end();
      });
  if (!viewable) {
    throw std::invalid_argument{
        "class object of dynamic type '" + value.dynamic_type
        + "' cannot be viewed as '" + std::string{declared_type} + "'"};
  }
  return handle;
}

std::vector<SystemVerilogClassHandle>
SystemVerilogClassHeap::live_handles() const {
  std::vector<SystemVerilogClassHandle> result;
  result.reserve(live_objects_);
  for (std::uint32_t index = 0; index < slots_.size(); ++index) {
    const auto& slot = slots_[index];
    if (slot.occupied) result.push_back(encode(index, slot.generation));
  }
  return result;
}

}  // namespace fsim::runtime
