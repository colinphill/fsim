// SPDX-License-Identifier: Apache-2.0

#include "simir_internal.hpp"

#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/systemverilog_string.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <stdexcept>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include "simir_static_kernel_state.hpp"

namespace fsim::runtime::simir {
namespace {

constexpr std::uint64_t synchronization_handle_tag_mask =
    UINT64_C(0xffff000000000000);
constexpr std::uint64_t mailbox_handle_tag = UINT64_C(0x4d42000000000000);
constexpr std::uint64_t semaphore_handle_tag = UINT64_C(0x5345000000000000);
constexpr std::uint64_t event_handle_tag = UINT64_C(0x4556000000000000);
constexpr std::uint64_t synchronization_handle_payload_mask =
    UINT64_C(0x0000ffffffffffff);
constexpr std::size_t maximum_synchronization_objects = 1U << 20U;

[[nodiscard]] bool valid_mailbox_element_kind(
    const MailboxElementKind kind) noexcept {
  return kind == MailboxElementKind::packed
      || kind == MailboxElementKind::string
      || kind == MailboxElementKind::container;
}

// The storage a container message is charged while a mailbox holds it.
[[nodiscard]] std::size_t mailbox_container_bytes(
    const ContainerValue& value) {
  return container_value_storage_bytes(value);
}

[[nodiscard]] std::size_t mailbox_entry_storage_bytes(
    const std::uint32_t width) {
  const auto words = (static_cast<std::size_t>(width) + 63U) / 64U;
  return std::max<std::size_t>(1U, words * sizeof(std::uint64_t) * 2U);
}

// A string entry is charged its bytes when it enters the mailbox queue, so
// the capacity bound counts only the fixed part of each entry.
[[nodiscard]] constexpr std::size_t mailbox_string_entry_storage_bytes() {
  return sizeof(std::string);
}

}  // namespace

struct Interpreter::Impl::ProcessSynchronizationClient final
    : SynchronizationClient {
  ProcessSynchronizationClient(Impl& impl_value, ProcessState& process_value,
      const InstructionIndex instruction_value) noexcept
      : impl{impl_value}, process{process_value},
        instruction{instruction_value} {}
  [[nodiscard]] ProcessId self() const override { return process.id; }
  [[nodiscard]] PackedLogic4 read(const RegisterId id,
      const std::uint32_t width) override {
    return process.executor ? process.executor->read_register(id, width)
                            : impl.get_register(process, id);
  }
  [[nodiscard]] std::string read_string(const StringRegisterId id) override {
    return process.executor ? process.executor->read_string_register(id)
                            : impl.get_string_register(process, id);
  }
  void write(const RegisterId id, PackedLogic4 value) override {
    impl.write_process_register(process, id, std::move(value));
  }
  void write_string(const StringRegisterId id, std::string value) override {
    impl.write_process_string_register(process, id, std::move(value));
  }
  [[nodiscard]] ContainerValue read_container(
      const ContainerRegisterId id) override {
    return impl.read_container_register(process, id);
  }
  void write_container(const ContainerRegisterId id,
      ContainerValue value) override {
    impl.get_container_register(process, id) = std::move(value);
  }
  [[noreturn]] void fail(const std::string_view message) override {
    process.pc = instruction;
    impl.fail(process, std::string{message});
  }
  [[nodiscard]] SimulationTick now() const override {
    return impl.scheduler.now();
  }
  void wait(const Wait& wait) override {
    if (wait.mailbox_result) {
      process.cold().pending_mailbox_result = wait.mailbox_result;
    }
    if (wait.mailbox_string_result) {
      process.cold().pending_mailbox_string_result
          = wait.mailbox_string_result;
    }
    if (wait.mailbox_container_result) {
      process.cold().pending_mailbox_container_result
          = wait.mailbox_container_result;
    }
    if (wait.dynamic_event) {
      process.cold().pending_dynamic_event = wait.dynamic_event;
    }
    process.status = ProcessStatus::waiting;
    impl.notify_execution_point(
        process, instruction, ExecutionPointKind::process_suspend,
        process.cold().current_source);
  }
  [[nodiscard]] bool defer_trigger(Scheduler::Task trigger) override {
    if (impl.processes.program_view(process.id).scheduling_domain()
        != ProcessSchedulingDomain::systemverilog) {
      return false;
    }
    // `->>` triggers the event in the NBA region (IEEE 1800-2017 15.5.1,
    // 4.4).
    const auto origin = impl.capture_signal_change_origin(
        process.id, SignalUpdateDomain::systemverilog_nba);
    impl.scheduler.schedule_systemverilog(
        origin.phase, process.id, std::move(trigger));
    return true;
  }
  Impl& impl;
  ProcessState& process;
  InstructionIndex instruction;
};

[[nodiscard]] bool Interpreter::Impl::handle_synchronization_boundary(
    ProcessState& process,
    const InstructionIndex instruction,
    const Operation& operation) {
  ProcessSynchronizationClient client{*this, process, instruction};
  switch (run_synchronization(client, operation)) {
  case SynchronizationResult::other:
    return false;
  case SynchronizationResult::completed:
    process.status = ProcessStatus::running;
    return true;
  case SynchronizationResult::waiting:
    return true;
  }
  return false;
}

std::optional<SynchronizationObject>
Interpreter::synchronization_object(const std::uint64_t handle) const {
  const auto encoded = handle & synchronization_handle_payload_mask;
  if (encoded == 0U) {
    return std::nullopt;
  }
  const auto index = static_cast<std::size_t>(encoded - 1U);
  SynchronizationObject object;
  if ((handle & synchronization_handle_tag_mask) == mailbox_handle_tag) {
    if (index >= impl_->mailboxes.size()) {
      return std::nullopt;
    }
    const auto& mailbox = impl_->mailboxes[index];
    object.mailbox = true;
    using Kind = SynchronizationMessage::Kind;
    // A typed mailbox holds messages of its one kind; a typeless one keeps
    // each message's own kind, in the order they were put (15.4.9).
    for (const auto& entry : mailbox.entries) {
      object.messages.push_back({Kind::packed, entry, {}});
    }
    for (const auto& entry : mailbox.string_entries) {
      object.messages.push_back({Kind::string, {}, entry});
    }
    for (std::size_t entry = 0U; entry < mailbox.container_entries.size();
         ++entry) {
      object.messages.push_back({Kind::container, {}, {}});
    }
    for (const auto& message : mailbox.messages) {
      object.messages.push_back(message.string
              ? SynchronizationMessage{Kind::string, {}, message.string_value}
          : message.container
              ? SynchronizationMessage{Kind::container, {}, {}}
              : SynchronizationMessage{Kind::packed, message.value, {}});
    }
    for (const auto& reader : mailbox.readers) {
      object.waiting.push_back(reader.process);
    }
    for (const auto& writer : mailbox.writers) {
      object.waiting.push_back(writer.process);
    }
    return object;
  }
  if ((handle & synchronization_handle_tag_mask) == semaphore_handle_tag) {
    if (index >= impl_->semaphores.size()) {
      return std::nullopt;
    }
    for (const auto& waiter : impl_->semaphores[index].waiters) {
      object.waiting.push_back(waiter.process);
    }
    return object;
  }
  return std::nullopt;
}

bool Interpreter::Impl::synchronization_halted(const ProcessId id) {
  if (static_kernel && static_kernel->synchronization_thread(id)) {
    return !static_kernel->synchronization_live(id);
  }
  return get_process(id).halted;
}

void Interpreter::Impl::synchronization_deliver(const ProcessId id,
    const RegisterId destination, const PackedLogic4& value) {
  if (static_kernel && static_kernel->synchronization_thread(id)) {
    static_kernel->synchronization_deliver(id, destination, value);
    return;
  }
  auto& target = get_process(id);
  if (!target.halted) {
    write_process_register(target, destination, value);
  }
  if (target.cold().pending_mailbox_result == destination) {
    target.cold().pending_mailbox_result.reset();
  }
}

void Interpreter::Impl::synchronization_deliver(const ProcessId id,
    const StringRegisterId destination, const std::string& value) {
  if (static_kernel && static_kernel->synchronization_thread(id)) {
    static_kernel->synchronization_deliver(id, destination, value);
    return;
  }
  auto& target = get_process(id);
  if (!target.halted) {
    write_process_string_register(target, destination, value);
  }
  if (target.cold().pending_mailbox_string_result == destination) {
    target.cold().pending_mailbox_string_result.reset();
  }
}

void Interpreter::Impl::synchronization_deliver(const ProcessId id,
    const ContainerRegisterId destination, const ContainerValue& value) {
  if (static_kernel && static_kernel->synchronization_thread(id)) {
    static_kernel->synchronization_deliver(id, destination, value);
    return;
  }
  auto& target = get_process(id);
  if (!target.halted) {
    get_container_register(target, destination) = value;
  }
  if (target.cold().pending_mailbox_container_result == destination) {
    target.cold().pending_mailbox_container_result.reset();
  }
}

bool Interpreter::Impl::synchronization_wake(const ProcessId id) {
  if (static_kernel && static_kernel->synchronization_thread(id)) {
    return static_kernel->synchronization_wake(id);
  }
  auto& waiter = get_process(id);
  if (waiter.halted) return false;
  waiter.status = ProcessStatus::running;
  queue_active_current(id);
  return true;
}

bool Interpreter::trigger_dynamic_event(const std::uint64_t handle)
{
  if (handle == 0U
      || (handle & synchronization_handle_tag_mask) != event_handle_tag) {
    return false;
  }
  const auto encoded = handle & synchronization_handle_payload_mask;
  if (encoded == 0U || encoded > impl_->dynamic_events.size()) {
    return false;
  }
  impl_->trigger_event_object(
      static_cast<std::size_t>(encoded - 1U), impl_->scheduler.now());
  return true;
}

std::uint64_t Interpreter::create_dynamic_event()
{
  if (impl_->dynamic_events.size() >= maximum_synchronization_objects) {
    throw std::runtime_error { "event object limit is exhausted" };
  }
  impl_->dynamic_events.emplace_back();
  return event_handle_tag | impl_->dynamic_events.size();
}

std::uint64_t Interpreter::Impl::named_event_object(const SignalId signal)
{
  const auto identity = get_signal(signal).event_variable
      ? event_identities.at(signal)
      : std::optional<SignalId> { signal };
  if (!identity) {
    return 0U;
  }
  const auto [found, added]
      = event_objects.try_emplace(*identity, dynamic_events.size());
  if (added) {
    if (dynamic_events.size() >= maximum_synchronization_objects) {
      event_objects.erase(found);
      throw std::runtime_error { "event object limit is exhausted" };
    }
    dynamic_events.emplace_back();
    dynamic_events.back().signal = *identity;
  }
  return event_handle_tag | (found->second + 1U);
}

void Interpreter::Impl::trigger_event_object(
    const std::size_t index, const SimulationTick now)
{
  if (const auto signal = dynamic_events[index].signal) {
    // Any variable that names the event now; without one, only the object's
    // holders still know it (15.5.5.1).
    const auto& members = event_identity_members.at(*signal);
    if (!members.empty()) {
      const auto member = members.front();
      commit(member, unary_not(logical_signal_value(member)),
          SignalChangeOrigin {
              ProcessSchedulingDomain::generic, SchedulerPhase::active });
      if (static_kernel && started) {
        static_kernel->host_deposit(member);
      }
      return;
    }
  }
  wake_event_object(index, now);
}

void Interpreter::Impl::wake_event_object(
    const std::size_t index, const SimulationTick now)
{
  auto& state = dynamic_events[index];
  state.last_trigger = now;
  ++state.triggers;
  const bool counted = state.counted;
  const auto waiters = std::exchange(state.waiters, { });
  const auto handle = event_handle_tag | (index + 1U);
  for (const auto waiter : waiters) {
    synchronization_event_wake(waiter, handle);
  }
  if (counted && event_object_hook) {
    event_object_hook();
  }
}

void Interpreter::Impl::wake_signal_event_object(const SignalId signal)
{
  const auto identity = event_identities.at(signal);
  // Several variables may name the event; it is triggered once.
  if (!identity
      || (signal != *identity
          && event_identity_members.at(*identity).front() != signal)) {
    return;
  }
  if (const auto found = event_objects.find(*identity);
      found != event_objects.end()) {
    wake_event_object(static_cast<std::size_t>(found->second), scheduler.now());
  }
}

void Interpreter::Impl::synchronization_event_wake(const ProcessId id,
    const std::uint64_t handle) {
  if (static_kernel && static_kernel->synchronization_thread(id)) {
    static_kernel->synchronization_event_wake(id, handle);
    return;
  }
  auto& target = get_process(id);
  if (target.halted || target.status != ProcessStatus::waiting
      || target.cold().pending_dynamic_event != handle) {
    return;
  }
  target.cold().pending_dynamic_event.reset();
  target.status = ProcessStatus::running;
  queue_active_current(id);
}

namespace {

// A get or peek whose variable's type is not equivalent to the message's
// (IEEE 1800-2023 15.4.5, 15.4.7).
constexpr std::string_view typeless_mailbox_type_error =
    "mailbox message type is not equivalent to the type of the message "
    "variable (IEEE 1800-2023 15.4.5)";

} // namespace

Interpreter::Impl::SynchronizationResult
Interpreter::Impl::run_typeless_mailbox_put(SynchronizationClient& client,
    const MailboxPut& put, MailboxState& mailbox) {
  using Result = SynchronizationResult;
  if (put.message_type == 0U || !valid_mailbox_element_kind(put.element_kind)
      || (put.element_kind == MailboxElementKind::packed)
          == (put.element_width == 0U)) {
    client.fail("typeless mailbox put has no message type");
  }
  MailboxMessage message;
  message.type = put.message_type;
  message.string = put.element_kind == MailboxElementKind::string;
  message.container = put.element_kind == MailboxElementKind::container;
  if (message.container) {
    message.container_value = client.read_container(put.container_source);
    if (mailbox_container_bytes(message.container_value)
        > maximum_container_storage_bytes
            - std::min(mailbox.container_bytes,
                maximum_container_storage_bytes)) {
      client.fail("mailbox message storage exceeds the bounded storage limit");
    }
  } else if (message.string) {
    message.string_value = client.read_string(put.string_source);
    if (message.string_value.size() > maximum_string_bytes
        || message.string_value.size() > maximum_container_storage_bytes
                - std::min(mailbox.string_bytes,
                    maximum_container_storage_bytes)) {
      client.fail("mailbox string storage exceeds the bounded storage limit");
    }
  } else {
    message.value = client.read(put.source, put.element_width);
    if (message.value.width() != put.element_width) {
      client.fail("mailbox put value has the wrong element width");
    }
  }
  const auto write_result = [&](const bool value) {
    if (put.result) {
      client.write(*put.result,
          PackedLogic4::from_aval_bval(32, value ? 1U : 0U, 0));
    }
  };
  if (!mailbox.writers.empty()
      || (mailbox.readers.empty()
          && mailbox.messages.size() >= mailbox.capacity)) {
    if (put.result) {
      write_result(false);
      return Result::completed;
    }
    mailbox.writers.push_back({ client.self(), std::move(message.value),
        std::move(message.string_value), message.type, message.string,
        std::move(message.container_value), message.container });
    client.wait({});
    return Result::waiting;
  }
  // The waiting readers take the message in order; a get consumes it, a
  // peek leaves it for the next reader or the queue.
  bool consumed { };
  while (!mailbox.readers.empty()) {
    const auto reader = mailbox.readers.front();
    mailbox.readers.pop_front();
    if (synchronization_halted(reader.process)) {
      continue;
    }
    // The waiting get or peek receives a message of another type: the
    // run-time error of that get (15.4.5), reported at this put.
    if (reader.message_type != message.type) {
      client.fail(std::string { typeless_mailbox_type_error });
    }
    if (message.string) {
      synchronization_deliver(
          reader.process, reader.string_destination, message.string_value);
    } else if (message.container) {
      synchronization_deliver(reader.process, reader.container_destination,
          message.container_value);
    } else {
      synchronization_deliver(reader.process, reader.destination,
          message.value);
    }
    (void)synchronization_wake(reader.process);
    if (!reader.peek) {
      consumed = true;
      break;
    }
  }
  if (!consumed) {
    mailbox.string_bytes += message.string_value.size();
    mailbox.container_bytes += message.container
        ? mailbox_container_bytes(message.container_value)
        : 0U;
    mailbox.messages.push_back(std::move(message));
  }
  write_result(true);
  return Result::completed;
}

Interpreter::Impl::SynchronizationResult
Interpreter::Impl::run_typeless_mailbox_get(SynchronizationClient& client,
    const MailboxGet& get, MailboxState& mailbox) {
  using Result = SynchronizationResult;
  if (get.message_type == 0U || !valid_mailbox_element_kind(get.element_kind)
      || (get.element_kind == MailboxElementKind::packed)
          == (get.element_width == 0U)) {
    client.fail("typeless mailbox get has no message type");
  }
  const bool string = get.element_kind == MailboxElementKind::string;
  const bool container = get.element_kind == MailboxElementKind::container;
  if (!mailbox.messages.empty()) {
    auto& front = mailbox.messages.front();
    if (front.type != get.message_type) {
      // try_get/try_peek return a negative integer (15.4.6, 15.4.8).
      if (get.result) {
        client.write(*get.result,
            PackedLogic4::from_aval_bval(32, UINT32_MAX, 0));
        return Result::completed;
      }
      client.fail(std::string { typeless_mailbox_type_error });
    }
    if (string) {
      client.write_string(get.string_destination, front.string_value);
    } else if (container) {
      client.write_container(get.container_destination, front.container_value);
    } else {
      client.write(get.destination, front.value);
    }
    if (!get.peek) {
      mailbox.string_bytes -= front.string_value.size();
      mailbox.container_bytes -= front.container
          ? mailbox_container_bytes(front.container_value)
          : 0U;
      mailbox.messages.pop_front();
      while (!mailbox.writers.empty()) {
        auto writer = std::move(mailbox.writers.front());
        mailbox.writers.pop_front();
        if (!synchronization_wake(writer.process)) {
          continue;
        }
        mailbox.string_bytes += writer.string_value.size();
        mailbox.container_bytes += writer.container
            ? mailbox_container_bytes(writer.container_value)
            : 0U;
        mailbox.messages.push_back({ writer.message_type, writer.string,
            std::move(writer.value), std::move(writer.string_value),
            writer.container, std::move(writer.container_value) });
        break;
      }
    }
    if (get.result) {
      client.write(*get.result, PackedLogic4::from_aval_bval(32, 1U, 0));
    }
    return Result::completed;
  }
  if (get.result) {
    client.write(*get.result, PackedLogic4::from_aval_bval(32, 0U, 0));
    return Result::completed;
  }
  SynchronizationClient::Wait wait;
  if (string) {
    wait.mailbox_string_result = get.string_destination;
  } else if (container) {
    wait.mailbox_container_result = get.container_destination;
  } else {
    wait.mailbox_result = get.destination;
  }
  mailbox.readers.push_back({ client.self(), get.destination,
      get.string_destination, get.peek, get.message_type, string,
      get.container_destination, container });
  client.wait(wait);
  return Result::waiting;
}

Interpreter::Impl::SynchronizationResult Interpreter::Impl::run_synchronization(
    SynchronizationClient& client, const Operation& operation) {
  using Result = SynchronizationResult;
  const auto read_string_register = [&](const StringRegisterId id) {
    auto value = client.read_string(id);
    if (value.size() > maximum_string_bytes) {
      client.fail("mailbox string value exceeds the byte limit");
    }
    (void)systemverilog_string_length(value);
    return value;
  };
  const auto known_u32 = [&](const RegisterId id,
                             const std::string_view purpose) {
    const auto value = client.read(id, 32U).low_word();
    if (value.bval != 0 || value.aval > UINT32_MAX) {
      client.fail(std::string{purpose} + " must be a known 32-bit value");
    }
    return static_cast<std::uint32_t>(value.aval);
  };
  const auto known_i32 = [&](const RegisterId id,
                             const std::string_view purpose) {
    return std::bit_cast<std::int32_t>(known_u32(id, purpose));
  };
  const auto receiver_handle = [&](const RegisterId id) {
    const auto value = client.read(id, 64U).low_word();
    if (value.bval != 0) {
      client.fail("synchronization handle contains X or Z");
    }
    return value.aval;
  };
  const auto mailbox_from_handle = [&](const RegisterId id) -> MailboxState& {
    const auto handle = receiver_handle(id);
    if ((handle & synchronization_handle_tag_mask) != mailbox_handle_tag) {
      client.fail("mailbox handle is null or has the wrong kind");
    }
    const auto encoded = handle & synchronization_handle_payload_mask;
    if (encoded == 0 || encoded > mailboxes.size()) {
      client.fail("mailbox handle is outside the live object range");
    }
    return mailboxes[static_cast<std::size_t>(encoded - 1U)];
  };
  const auto semaphore_from_handle =
      [&](const RegisterId id) -> SemaphoreState& {
    const auto handle = receiver_handle(id);
    if ((handle & synchronization_handle_tag_mask)
        != semaphore_handle_tag) {
      client.fail("semaphore handle is null or has the wrong kind");
    }
    const auto encoded = handle & synchronization_handle_payload_mask;
    if (encoded == 0 || encoded > semaphores.size()) {
      client.fail("semaphore handle is outside the live object range");
    }
    return semaphores[static_cast<std::size_t>(encoded - 1U)];
  };
  const auto write_bool = [&](const RegisterId destination,
                              const bool value) {
    client.write(destination,
        PackedLogic4::from_aval_bval(32, value ? 1U : 0U, 0));
  };

  if (const auto* create = operation_get_if<MailboxCreate>(&operation)) {
    if ((!valid_mailbox_element_kind(create->element_kind)
            && create->element_kind != MailboxElementKind::dynamic)
        || (create->element_kind == MailboxElementKind::packed
            ? create->element_width == 0U
            : create->element_width != 0U)) {
      client.fail("mailbox has an invalid element kind or width");
    }
    if (mailboxes.size() >= maximum_synchronization_objects) {
      client.fail("mailbox object limit is exhausted");
    }
    const auto requested = known_u32(create->capacity, "mailbox capacity");
    // A typeless mailbox's messages are counted as string entries, the
    // larger of the two fixed entry costs; their values are bounded as
    // they arrive.
    const auto maximum = maximum_container_storage_bytes
        / (create->element_kind != MailboxElementKind::packed
                ? mailbox_string_entry_storage_bytes()
                : mailbox_entry_storage_bytes(create->element_width));
    if (maximum == 0 || (requested != 0 && requested > maximum)) {
      client.fail("mailbox capacity exceeds the bounded storage limit");
    }
    mailboxes.push_back(
        MailboxState{create->element_kind, create->element_width,
                     requested == 0 ? maximum : requested,
                     {}, {}, 0U, {}, {}, {}, {}, 0U});
    const auto handle = mailbox_handle_tag | mailboxes.size();
    client.write(create->destination,
        PackedLogic4::from_aval_bval(64, handle, 0));
    return Result::completed;
  }

  if (const auto* put = operation_get_if<MailboxPut>(&operation);
      put != nullptr
      && mailbox_from_handle(put->receiver).element_kind
          == MailboxElementKind::dynamic) {
    return run_typeless_mailbox_put(client, *put,
        mailbox_from_handle(put->receiver));
  }
  if (const auto* get = operation_get_if<MailboxGet>(&operation);
      get != nullptr
      && mailbox_from_handle(get->receiver).element_kind
          == MailboxElementKind::dynamic) {
    return run_typeless_mailbox_get(client, *get,
        mailbox_from_handle(get->receiver));
  }

  if (const auto* put = operation_get_if<MailboxPut>(&operation)) {
    auto& mailbox = mailbox_from_handle(put->receiver);
    if (!valid_mailbox_element_kind(put->element_kind)
        || put->element_kind != mailbox.element_kind
        || put->element_width != mailbox.element_width) {
      client.fail("mailbox put operation has the wrong element type");
    }
    const auto kind = mailbox.element_kind;
    PackedLogic4 packed_value;
    std::string string_value;
    ContainerValue container_value;
    if (kind == MailboxElementKind::packed) {
      packed_value = client.read(put->source, put->element_width);
      if (packed_value.width() != put->element_width) {
        client.fail("mailbox put value has the wrong element width");
      }
    } else if (kind == MailboxElementKind::string) {
      string_value = read_string_register(put->string_source);
      if (string_value.size() > maximum_container_storage_bytes
              - std::min(mailbox.string_bytes,
                  maximum_container_storage_bytes)) {
        client.fail("mailbox string storage exceeds the bounded storage limit");
      }
    } else {
      container_value = client.read_container(put->container_source);
      if (mailbox_container_bytes(container_value)
          > maximum_container_storage_bytes
              - std::min(mailbox.container_bytes,
                  maximum_container_storage_bytes)) {
        client.fail("mailbox message storage exceeds the bounded storage limit");
      }
    }
    const auto entry_count = kind == MailboxElementKind::string
        ? mailbox.string_entries.size()
        : kind == MailboxElementKind::container
        ? mailbox.container_entries.size()
        : mailbox.entries.size();
    const auto available = mailbox.writers.empty()
        && (!mailbox.readers.empty()
            || entry_count < mailbox.capacity);
    if (available) {
      // Hand the value to the waiting readers in order; a get consumes it,
      // a peek leaves it for the next reader or the mailbox queue.
      bool consumed{};
      while (!mailbox.readers.empty()) {
        const auto reader = mailbox.readers.front();
        mailbox.readers.pop_front();
        if (kind == MailboxElementKind::string) {
          synchronization_deliver(
              reader.process, reader.string_destination, string_value);
        } else if (kind == MailboxElementKind::container) {
          synchronization_deliver(
              reader.process, reader.container_destination, container_value);
        } else {
          synchronization_deliver(
              reader.process, reader.destination, packed_value);
        }
        if (synchronization_halted(reader.process)) {
          continue;
        }
        (void)synchronization_wake(reader.process);
        if (!reader.peek) {
          consumed = true;
          break;
        }
      }
      if (!consumed) {
        if (kind == MailboxElementKind::string) {
          mailbox.string_bytes += string_value.size();
          mailbox.string_entries.push_back(std::move(string_value));
        } else if (kind == MailboxElementKind::container) {
          mailbox.container_bytes += mailbox_container_bytes(container_value);
          mailbox.container_entries.push_back(std::move(container_value));
        } else {
          mailbox.entries.push_back(std::move(packed_value));
        }
      }
      if (put->result) write_bool(*put->result, true);
      return Result::completed;
    }
    if (put->result) {
      write_bool(*put->result, false);
      return Result::completed;
    }
    mailbox.writers.push_back({
        client.self(), std::move(packed_value), std::move(string_value),
        0U, false, std::move(container_value),
        kind == MailboxElementKind::container });
    client.wait({});
    return Result::waiting;
  }

  if (const auto* get = operation_get_if<MailboxGet>(&operation)) {
    auto& mailbox = mailbox_from_handle(get->receiver);
    if (!valid_mailbox_element_kind(get->element_kind)
        || get->element_kind != mailbox.element_kind
        || get->element_width != mailbox.element_width) {
      client.fail("mailbox get operation has the wrong element type");
    }
    const auto kind = mailbox.element_kind;
    const auto entry_count = kind == MailboxElementKind::string
        ? mailbox.string_entries.size()
        : kind == MailboxElementKind::container
        ? mailbox.container_entries.size()
        : mailbox.entries.size();
    if (entry_count != 0U) {
      if (kind == MailboxElementKind::string) {
        client.write_string(
            get->string_destination, mailbox.string_entries.front());
      } else if (kind == MailboxElementKind::container) {
        client.write_container(
            get->container_destination, mailbox.container_entries.front());
      } else {
        client.write(get->destination, mailbox.entries.front());
      }
      if (!get->peek) {
        if (kind == MailboxElementKind::string) {
          mailbox.string_bytes -= mailbox.string_entries.front().size();
          mailbox.string_entries.pop_front();
        } else if (kind == MailboxElementKind::container) {
          mailbox.container_bytes
              -= mailbox_container_bytes(mailbox.container_entries.front());
          mailbox.container_entries.pop_front();
        } else {
          mailbox.entries.pop_front();
        }
        while (!mailbox.writers.empty()) {
          auto writer = std::move(mailbox.writers.front());
          mailbox.writers.pop_front();
          if (!synchronization_wake(writer.process)) continue;
          if (kind == MailboxElementKind::string) {
            mailbox.string_bytes += writer.string_value.size();
            mailbox.string_entries.push_back(
                std::move(writer.string_value));
          } else if (kind == MailboxElementKind::container) {
            mailbox.container_bytes
                += mailbox_container_bytes(writer.container_value);
            mailbox.container_entries.push_back(
                std::move(writer.container_value));
          } else {
            mailbox.entries.push_back(std::move(writer.value));
          }
          break;
        }
      }
      if (get->result) write_bool(*get->result, true);
      return Result::completed;
    }
    if (get->result) {
      write_bool(*get->result, false);
      return Result::completed;
    }
    SynchronizationClient::Wait wait;
    if (kind == MailboxElementKind::string) {
      wait.mailbox_string_result = get->string_destination;
    } else if (kind == MailboxElementKind::container) {
      wait.mailbox_container_result = get->container_destination;
    } else {
      wait.mailbox_result = get->destination;
    }
    mailbox.readers.push_back(
        {client.self(), get->destination, get->string_destination,
            get->peek, 0U, false, get->container_destination,
            kind == MailboxElementKind::container});
    client.wait(wait);
    return Result::waiting;
  }

  if (const auto* event = operation_get_if<DynamicEvent>(&operation)) {
    // A null handle names no event: a trigger has no effect and a wait
    // never resumes (IEEE 1800-2017 15.5.5).
    const auto event_from_handle = [&](const RegisterId id)
        -> DynamicEventState* {
      const auto handle = receiver_handle(id);
      if (handle == 0U) {
        return nullptr;
      }
      if ((handle & synchronization_handle_tag_mask) != event_handle_tag) {
        client.fail("event handle has the wrong kind");
      }
      const auto encoded = handle & synchronization_handle_payload_mask;
      if (encoded == 0 || encoded > dynamic_events.size()) {
        client.fail("event handle is outside the live object range");
      }
      return &dynamic_events[static_cast<std::size_t>(encoded - 1U)];
    };
    switch (event->operation) {
    case DynamicEventOperation::create: {
      if (dynamic_events.size() >= maximum_synchronization_objects) {
        client.fail("event object limit is exhausted");
      }
      dynamic_events.emplace_back();
      client.write(event->destination,
          PackedLogic4::from_aval_bval(
              64, event_handle_tag | dynamic_events.size(), 0));
      return Result::completed;
    }
    case DynamicEventOperation::trigger: {
      const auto handle = receiver_handle(event->receiver);
      if (event_from_handle(event->receiver) != nullptr) {
        const auto index = static_cast<std::size_t>(
            (handle & synchronization_handle_payload_mask) - 1U);
        const auto trigger = [this, index](const SimulationTick now) {
          trigger_event_object(index, now);
        };
        if (!event->nonblocking
            || !client.defer_trigger([this, trigger](Scheduler&) {
                 trigger(scheduler.now());
               })) {
          trigger(client.now());
        }
      }
      return Result::completed;
    }
    case DynamicEventOperation::wait: {
      const auto handle = receiver_handle(event->receiver);
      if (auto* state = event_from_handle(event->receiver)) {
        state->waiters.push_back(client.self());
      }
      SynchronizationClient::Wait wait;
      wait.dynamic_event = handle;
      client.wait(wait);
      return Result::waiting;
    }
    case DynamicEventOperation::triggered: {
      const auto* state = event_from_handle(event->receiver);
      const bool triggered = state != nullptr
          && ((state->last_trigger && *state->last_trigger == client.now())
              || (state->signal && event_triggered_now(*state->signal)));
      client.write(event->destination,
          PackedLogic4::from_aval_bval(1, triggered ? 1U : 0U, 0));
      return Result::completed;
    }
    case DynamicEventOperation::count: {
      auto* state = event_from_handle(event->receiver);
      if (state != nullptr) {
        state->counted = true;
      }
      client.write(event->destination,
          PackedLogic4::from_aval_bval(
              64, state != nullptr ? state->triggers : 0U, 0));
      return Result::completed;
    }
    }
  }

  if (const auto* num = operation_get_if<MailboxNum>(&operation)) {
    const auto& mailbox = mailbox_from_handle(num->receiver);
    client.write(num->destination,
        PackedLogic4::from_aval_bval(
            32,
            static_cast<std::uint32_t>(
                mailbox.element_kind == MailboxElementKind::dynamic
                    ? mailbox.messages.size()
                    : mailbox.element_kind == MailboxElementKind::string
                    ? mailbox.string_entries.size()
                    : mailbox.entries.size()),
            0));
    return Result::completed;
  }

  if (const auto* create = operation_get_if<SemaphoreCreate>(&operation)) {
    if (semaphores.size() >= maximum_synchronization_objects) {
      client.fail("semaphore object limit is exhausted");
    }
    semaphores.push_back(
        SemaphoreState{known_i32(create->keys, "semaphore key count"), {}});
    const auto handle = semaphore_handle_tag | semaphores.size();
    client.write(create->destination,
        PackedLogic4::from_aval_bval(64, handle, 0));
    return Result::completed;
  }

  if (const auto* get = operation_get_if<SemaphoreGet>(&operation)) {
    auto& semaphore = semaphore_from_handle(get->receiver);
    const auto requested = known_i32(get->keys, "semaphore get count");
    if (requested < 0) {
      client.fail("semaphore get count cannot be negative");
    }
    const auto available = semaphore.waiters.empty()
        && semaphore.keys >= requested;
    if (available) {
      semaphore.keys -= requested;
      if (get->result) write_bool(*get->result, true);
      return Result::completed;
    }
    if (get->result) {
      write_bool(*get->result, false);
      return Result::completed;
    }
    semaphore.waiters.push_back({client.self(), requested});
    client.wait({});
    return Result::waiting;
  }

  if (const auto* put = operation_get_if<SemaphorePut>(&operation)) {
    auto& semaphore = semaphore_from_handle(put->receiver);
    const auto returned = known_i32(put->keys, "semaphore put count");
    if (returned < 0) {
      client.fail("semaphore put count cannot be negative");
    }
    if (semaphore.keys
        > std::numeric_limits<std::int64_t>::max()
            - static_cast<std::int64_t>(returned)) {
      client.fail("semaphore key count overflow");
    }
    semaphore.keys += returned;
    while (!semaphore.waiters.empty()) {
      const auto waiter = semaphore.waiters.front();
      if (synchronization_halted(waiter.process)) {
        semaphore.waiters.pop_front();
        continue;
      }
      if (waiter.keys > semaphore.keys) break;
      semaphore.waiters.pop_front();
      semaphore.keys -= waiter.keys;
      (void)synchronization_wake(waiter.process);
    }
    return Result::completed;
  }

  return Result::other;
}

}  // namespace fsim::runtime::simir
