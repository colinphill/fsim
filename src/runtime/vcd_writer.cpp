// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/vcd_writer.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <limits>
#include <ostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fsim::runtime {
namespace {

[[nodiscard]] bool valid_timescale(std::string_view timescale) {
  constexpr std::array units = {"s", "ms", "us", "ns", "ps", "fs"};
  constexpr std::array magnitudes = {"1", "10", "100"};
  for (const auto magnitude : magnitudes) {
    for (const auto unit : units) {
      if (timescale == std::string(magnitude) + unit) {
        return true;
      }
    }
  }
  return false;
}

[[nodiscard]] std::string make_identifier(std::uint32_t index) {
  // VCD identifiers are base-94 strings using the printable range ! through ~.
  std::string result;
  do {
    result.push_back(static_cast<char>('!' + (index % 94)));
    index /= 94;
  } while (index != 0);
  return result;
}

[[nodiscard]] std::string_view vcd_name(std::string_view value) {
  // A name is written as declared, as the FST trace spells it: a generate
  // iteration's index is not escaped. An escaped identifier keeps its
  // backslash; its terminating space is the token separator the caller
  // appends (IEEE 1800-2023 5.6.1, 21.7.2).
  if (value.size() > 1U && value.front() == '\\') {
    while (value.size() > 1U && value.back() == ' ') {
      value.remove_suffix(1U);
    }
  }
  return value;
}

[[nodiscard]] constexpr char vcd_char(Logic4 value) noexcept {
  switch (value) {
  case Logic4::zero:
    return '0';
  case Logic4::one:
    return '1';
  case Logic4::x:
    return 'x';
  case Logic4::z:
    return 'z';
  }
  return 'x';
}

[[nodiscard]] constexpr char vcd_char(Logic9 value) noexcept {
  switch (value) {
  case Logic9::zero:
  case Logic9::l:
    return '0';
  case Logic9::one:
  case Logic9::h:
    return '1';
  case Logic9::z:
    return 'z';
  case Logic9::u:
  case Logic9::x:
  case Logic9::w:
  case Logic9::dont_care:
    return 'x';
  }
  return 'x';
}

template <typename Number>
[[nodiscard]] bool encode_vcd_real(Number value, std::string& encoded) {
  std::array<char, 512> formatted{};
  const auto converted = std::to_chars(
      formatted.data(), formatted.data() + formatted.size(), value,
      std::chars_format::general,
      std::numeric_limits<Number>::max_digits10);
  if (converted.ec != std::errc{}) {
    return false;
  }
  encoded.assign(
      formatted.data(),
      static_cast<std::size_t>(converted.ptr - formatted.data()));
  return true;
}

[[nodiscard]] bool encode_vcd_real(
    const SystemVerilogScalarValue& value, std::string& encoded) {
  if (value.kind == SystemVerilogScalarKind::ShortReal) {
    const auto real = value.as_shortreal();
    return real && encode_vcd_real(*real, encoded);
  }
  if (value.kind == SystemVerilogScalarKind::Real
      || value.kind == SystemVerilogScalarKind::Realtime) {
    const auto real = value.as_real();
    return real && encode_vcd_real(*real, encoded);
  }
  return false;
}

struct Scope {
  std::string name;
  std::vector<std::uint32_t> declarations;
  std::vector<Scope> children;
  // A block in an instance (a generate or named block) rather than an
  // instance: written as a VCD `begin` scope (IEEE 1800-2023 21.7.2.1).
  bool block{};
};

Scope &find_or_add_scope(Scope &parent, std::string_view name) {
  const auto found = std::find_if(
      parent.children.begin(), parent.children.end(),
      [name](const Scope &scope) { return scope.name == name; });
  if (found != parent.children.end()) {
    return *found;
  }
  parent.children.push_back(Scope{std::string(name), {}, {}, false});
  return parent.children.back();
}

} // namespace

struct VcdWriter::Impl {
  struct Declaration {
    std::string hierarchical_name;
    std::string reference;
    std::string identifier;
    std::size_t width{};
    SystemVerilogScalarKind scalar_kind{SystemVerilogScalarKind::None};
    std::string last_value;
    bool has_value{};
    TraceVarKind var_kind{TraceVarKind::Wire};
    // A declaration of a trace model: its scopes, outermost first, by name
    // and whether each is a block (gate BE H5); the name is not split.
    bool structured{};
    std::vector<std::pair<std::string, bool>> scopes;
    // The value the open time increment last gave it, not yet dumped.
    std::string pending_value;
    bool pending{};
  };

  struct TraceSelection {
    std::uint64_t identity{};
    VcdSignal signal;
  };

  Impl(std::ostream &stream, std::string_view scale, std::size_t capacity)
      : output(stream), timescale(scale),
        buffer_capacity(std::max<std::size_t>(capacity, 256)) {
    if (!valid_timescale(scale)) {
      throw std::invalid_argument(
          "VCD timescale must be 1, 10, or 100 followed by s/ms/us/ns/ps/fs");
    }
  }

  std::ostream &output;
  std::string timescale;
  std::size_t buffer_capacity;
  std::string buffer;
  std::string encoded_value;
  std::vector<Declaration> declarations;
  bool started{};
  bool checkpoint_open{};
  SimulationTick current_time{};
  std::uint64_t byte_count{};
  std::optional<std::uint64_t> byte_limit;
  bool limit_reached{};
  std::optional<TraceEvent> last_event;
  std::optional<TraceSelection> selected_trace;
  std::unordered_map<std::uint64_t, TraceSelection> trace_signals;
  std::unordered_set<std::string> block_scopes;
  // Declarations changed in the open time increment, by first change.
  std::vector<std::size_t> pending_order;

  void append(std::string_view value) {
    buffer.append(value);
    byte_count += value.size();
    if (buffer.size() >= buffer_capacity) {
      flush();
    }
  }

  void append(char value) {
    buffer.push_back(value);
    ++byte_count;
    if (buffer.size() >= buffer_capacity) {
      flush();
    }
  }

  void flush() {
    if (!buffer.empty()) {
      output.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      buffer.clear();
      if (!output) {
        throw std::runtime_error("failed to write VCD output");
      }
    }
  }

  Declaration &get(VcdSignal signal) {
    if (signal.index >= declarations.size()) {
      throw std::out_of_range("invalid VCD signal handle");
    }
    return declarations[signal.index];
  }

  void emit_scope(const Scope &scope) {
    if (!scope.name.empty()) {
      append(scope.block ? "$scope begin " : "$scope module ");
      append(vcd_name(scope.name));
      append(" $end\n");
    }

    for (const auto index : scope.declarations) {
      const auto &declaration = declarations[index];
      append("$var ");
      append(trace_var_keyword(declaration.var_kind));
      append(" ");
      append(std::to_string(declaration.width));
      append(" ");
      append(declaration.identifier);
      append(" ");
      append(vcd_name(declaration.reference));
      append(" $end\n");
    }
    for (const auto &child : scope.children) {
      emit_scope(child);
    }
    if (!scope.name.empty()) {
      append("$upscope $end\n");
    }
  }

  void write_value(Declaration &declaration, const std::string_view value) {
    if (!started) {
      throw std::logic_error("VCD writer has not begun");
    }
    if (frontend::is_real_scalar_kind(declaration.scalar_kind)) {
      throw std::invalid_argument(
          "VCD real declarations require typed scalar changes");
    }
    if (value.size() != declaration.width) {
      throw std::invalid_argument("VCD value width does not match declaration");
    }
    if (!checkpoint_open) {
      hold(declaration, value);
      return;
    }
    declaration.last_value.assign(value.data(), value.size());
    declaration.has_value = true;
    emit(declaration);
  }

  // A change outside a checkpoint waits for the end of its time increment.
  void hold(Declaration& declaration, const std::string_view value) {
    if (limit_reached) {
      return;
    }
    if (!declaration.pending) {
      declaration.pending = true;
      pending_order.push_back(static_cast<std::size_t>(
          &declaration - declarations.data()));
    }
    declaration.pending_value.assign(value.data(), value.size());
  }

  // The end of a time increment: each variable whose value differs from the
  // last one dumped, and each event triggered in it, is written once (IEEE
  // 1800-2023 21.7.1.4, 21.7.2, 21.7.2.2).
  void commit() {
    std::ranges::sort(pending_order);
    for (const auto index : pending_order) {
      auto& declaration = declarations[index];
      declaration.pending = false;
      if (limit_reached) {
        continue;
      }
      if (declaration.var_kind != TraceVarKind::Event && declaration.has_value
          && declaration.last_value == declaration.pending_value) {
        continue;
      }
      declaration.last_value.swap(declaration.pending_value);
      declaration.has_value = true;
      emit(declaration);
      apply_limit();
    }
    pending_order.clear();
  }

  void append_comment(const std::string_view text) {
    append("$comment ");
    append(text);
    append(" $end\n");
  }

  void apply_limit() {
    if (started && !limit_reached && byte_limit && byte_count >= *byte_limit) {
      append_comment("dump limit reached");
      limit_reached = true;
    }
  }

  void emit(const Declaration& declaration) {
    if (frontend::is_real_scalar_kind(declaration.scalar_kind)) {
      append('r');
      append(declaration.last_value);
      append(' ');
      append(declaration.identifier);
      append('\n');
      return;
    }
    if (declaration.width == 1) {
      append(declaration.last_value.front());
      append(declaration.identifier);
      append('\n');
      return;
    }
    append('b');
    append(declaration.last_value);
    append(' ');
    append(declaration.identifier);
    append('\n');
  }

  void write_real(Declaration& declaration, const std::string_view value) {
    if (!started) {
      throw std::logic_error("VCD writer has not begun");
    }
    if (!checkpoint_open) {
      hold(declaration, value);
      return;
    }
    declaration.last_value.assign(value.data(), value.size());
    declaration.has_value = true;
    emit(declaration);
  }

  void encode_value(const PackedBit2& value) {
    const auto width = value.width();
    encoded_value.resize(width);
    for (std::size_t index = 0; index < width; ++index) {
      encoded_value[width - index - 1U] = value.get(index) ? '1' : '0';
    }
  }

  void encode_value(const PackedLogic4& value) {
    // A word of each plane at a time, decoded as get and get_logic9 do (a
    // code outside the nine values reads as x).
    const auto width = value.width();
    encoded_value.resize(width);
    char* const out = encoded_value.data() + width;
    if (!value.is_logic9()) {
      static constexpr std::array<char, 4> four{'0', '1', 'z', 'x'};
      const auto aval = value.aval_words();
      const auto bval = value.bval_words();
      for (std::size_t index = 0; index < width; ++index) {
        const auto word = index / 64U;
        const auto bit = index % 64U;
        const auto code = ((aval[word] >> bit) & 1U)
            | (((bval[word] >> bit) & 1U) << 1U);
        out[-1 - static_cast<std::ptrdiff_t>(index)] = four[code];
      }
      return;
    }
    static constexpr auto nine = [] {
      std::array<char, 16> table{};
      table.fill('x');
      for (std::uint8_t code = 0;
           code <= static_cast<std::uint8_t>(Logic9::dont_care); ++code) {
        table[code] = vcd_char(static_cast<Logic9>(code));
      }
      return table;
    }();
    const std::array planes{value.logic9_plane_words(0U),
                            value.logic9_plane_words(1U),
                            value.logic9_plane_words(2U),
                            value.logic9_plane_words(3U)};
    for (std::size_t index = 0; index < width; ++index) {
      const auto word = index / 64U;
      const auto bit = index % 64U;
      std::size_t code{};
      for (std::size_t plane = 0; plane < 4U; ++plane) {
        code |= ((planes[plane][word] >> bit) & 1U) << plane;
      }
      out[-1 - static_cast<std::ptrdiff_t>(index)] = nine[code];
    }
  }

  void encode_value(const PackedLogic9& value) {
    const auto width = value.width();
    encoded_value.resize(width);
    for (std::size_t index = 0; index < width; ++index) {
      encoded_value[width - index - 1U] = vcd_char(value.get(index));
    }
  }
};

VcdWriter::VcdWriter(std::ostream &output, std::string_view timescale,
                     std::size_t buffer_capacity)
    : impl_(std::make_unique<Impl>(output, timescale, buffer_capacity)) {}

VcdWriter::~VcdWriter() {
  if (!impl_) {
    return;
  }
  try {
    if (impl_->started) {
      impl_->commit();
    }
    impl_->flush();
  } catch (...) {
    // Destructors cannot reliably report stream errors. Explicit flush() does.
  }
}

VcdWriter::VcdWriter(VcdWriter &&) noexcept = default;
VcdWriter &VcdWriter::operator=(VcdWriter &&) noexcept = default;

VcdSignal VcdWriter::declare_signal(std::string_view hierarchical_name,
                                    std::size_t width,
                                    const TraceVarKind var_kind) {
  if (impl_->started) {
    throw std::logic_error("cannot declare a VCD signal after begin");
  }
  if (hierarchical_name.empty()) {
    throw std::invalid_argument("VCD signal name cannot be empty");
  }
  if (width == 0) {
    throw std::invalid_argument("VCD signal width must be greater than zero");
  }
  const auto index = static_cast<std::uint32_t>(impl_->declarations.size());
  if (static_cast<std::size_t>(index) != impl_->declarations.size()) {
    throw std::length_error("too many VCD signals");
  }
  const auto separator = hierarchical_name.find_last_of('.');
  const auto reference =
      separator == std::string_view::npos
          ? hierarchical_name
          : hierarchical_name.substr(separator + 1);
  if (reference.empty()) {
    throw std::invalid_argument("VCD signal name has an empty component");
  }
  impl_->declarations.push_back(
      {std::string(hierarchical_name), std::string(reference),
       make_identifier(index), width, SystemVerilogScalarKind::None, {}, false,
       var_kind, false, {}, {}, false});
  return VcdSignal{index};
}

VcdSignal VcdWriter::declare_systemverilog_scalar(
    const std::string_view hierarchical_name,
    const SystemVerilogScalarKind kind, const TraceVarKind var_kind) {
  const bool real = frontend::is_real_scalar_kind(kind);
  if (!real && kind != SystemVerilogScalarKind::Time
      && kind != SystemVerilogScalarKind::Chandle) {
    throw std::invalid_argument("unsupported SystemVerilog VCD scalar kind");
  }
  const auto signal = declare_signal(
      hierarchical_name, real ? 1U : 64U, var_kind);
  impl_->declarations[signal.index].scalar_kind = kind;
  return signal;
}

VcdSignal VcdWriter::declare_systemverilog_scalar(
    const std::string_view hierarchical_name,
    const SystemVerilogScalarKind kind) {
  return declare_systemverilog_scalar(hierarchical_name, kind,
      frontend::is_real_scalar_kind(kind) ? TraceVarKind::Real
                                          : TraceVarKind::Wire);
}

std::vector<VcdSignal> VcdWriter::declare_model(
    const TraceDeclarationModel& model) {
  struct PendingSelection {
    TraceSignalId identity;
    std::string_view hierarchical_name;
    std::size_t width{};
    SystemVerilogScalarKind scalar_kind{SystemVerilogScalarKind::None};
    bool is_scalar{};
    TraceVarKind var_kind{TraceVarKind::Wire};
    TraceScopeId scope;
    std::string_view reference;
  };
  // The model's scopes of a declaration, outermost first.
  const auto scope_chain = [&](TraceScopeId scope) {
    std::vector<std::pair<std::string, bool>> chain;
    const auto scopes = model.scopes();
    while (scope.value != 0U) {
      if (scope.value > scopes.size()) {
        throw std::invalid_argument("trace model scope is out of range");
      }
      const auto& declared = scopes[scope.value - 1U];
      chain.emplace_back(declared.name,
          declared.kind == TraceScopeKind::Block);
      scope = declared.parent;
    }
    std::ranges::reverse(chain);
    return chain;
  };

  const auto entries = model.entries();
  std::vector<PendingSelection> pending;
  pending.reserve(entries.size());
  for (const auto& entry : entries) {
    if (impl_->trace_signals.contains(entry.id.value)) {
      throw std::invalid_argument("duplicate trace model signal identity");
    }
    const TraceVariableDeclaration* variable = nullptr;
    std::string_view hierarchical_name;
    TraceVarKind var_kind{TraceVarKind::Wire};
    TraceScopeId scope;
    std::string_view reference;
    if (entry.kind == TraceDeclarationKind::Variable) {
      variable = &model.variable(entry.id);
      hierarchical_name = variable->hierarchical_name;
      var_kind = variable->var_kind;
      scope = variable->scope;
      reference = variable->reference;
    } else {
      const auto& alias = model.alias(entry.id);
      variable = &model.variable(alias.target);
      hierarchical_name = alias.hierarchical_name;
      var_kind = alias.var_kind;
      scope = alias.scope;
      reference = alias.reference;
    }
    const auto& type = model.type(variable->type);
    pending.push_back({
        entry.id, hierarchical_name, type.width, type.scalar_kind,
        type.kind == TraceTypeKind::SystemVerilogScalar, var_kind, scope,
        reference});
  }

  if (pending.size()
      > impl_->declarations.max_size() - impl_->declarations.size()) {
    throw std::length_error("too many VCD signals");
  }
  impl_->declarations.reserve(impl_->declarations.size() + pending.size());
  impl_->trace_signals.reserve(impl_->trace_signals.size() + pending.size());

  std::vector<VcdSignal> result;
  result.reserve(pending.size());
  for (const auto& selection : pending) {
    const auto signal = selection.is_scalar
        ? declare_systemverilog_scalar(selection.hierarchical_name,
              selection.scalar_kind, selection.var_kind)
        : declare_signal(selection.hierarchical_name, selection.width,
              selection.var_kind);
    auto& declared = impl_->declarations[signal.index];
    declared.structured = true;
    declared.scopes = scope_chain(selection.scope);
    declared.reference = std::string{selection.reference};
    impl_->trace_signals.emplace(
        selection.identity.value,
        Impl::TraceSelection{selection.identity.value, signal});
    result.push_back(signal);
  }
  for (const auto& scope : model.scopes()) {
    if (scope.kind == TraceScopeKind::Block) {
      declare_block_scope(scope.path.view());
    }
  }
  return result;
}

void VcdWriter::declare_block_scope(std::string_view hierarchical_path) {
  if (impl_->started) {
    throw std::logic_error("cannot declare a VCD scope after begin");
  }
  impl_->block_scopes.emplace(hierarchical_path);
}

void VcdWriter::begin(SimulationTick initial_time) {
  if (impl_->started) {
    throw std::logic_error("VCD writer has already begun");
  }

  Scope root;
  for (std::uint32_t index = 0; index < impl_->declarations.size(); ++index) {
    const auto &declaration = impl_->declarations[index];
    auto *scope = &root;
    if (declaration.structured) {
      for (const auto &[name, block] : declaration.scopes) {
        scope = &find_or_add_scope(*scope, name);
        scope->block = block;
      }
      scope->declarations.push_back(index);
      continue;
    }
    std::string_view remaining = declaration.hierarchical_name;
    while (true) {
      const auto separator = remaining.find('.');
      if (separator == std::string_view::npos) {
        break;
      }
      const auto component = remaining.substr(0, separator);
      if (component.empty()) {
        throw std::invalid_argument("VCD signal name has an empty scope");
      }
      scope = &find_or_add_scope(*scope, component);
      if (!impl_->block_scopes.empty()) {
        const auto path = std::string_view{declaration.hierarchical_name}.substr(
            0, static_cast<std::size_t>(remaining.data() - declaration.hierarchical_name.data()) + separator);
        scope->block = impl_->block_scopes.contains(std::string{path});
      }
      remaining.remove_prefix(separator + 1);
    }
    scope->declarations.push_back(index);
  }

  impl_->append("$version fsim $end\n");
  impl_->append("$timescale ");
  impl_->append(impl_->timescale);
  impl_->append(" $end\n");
  impl_->emit_scope(root);
  impl_->append("$enddefinitions $end\n");
  impl_->append("#");
  impl_->append(std::to_string(initial_time));
  impl_->append("\n");
  impl_->current_time = initial_time;
  impl_->started = true;
}

void VcdWriter::change(VcdSignal signal, Logic4 value) {
  auto &declaration = impl_->get(signal);
  impl_->encoded_value.assign(1U, vcd_char(value));
  impl_->write_value(declaration, impl_->encoded_value);
}

void VcdWriter::change(VcdSignal signal, Logic9 value) {
  auto &declaration = impl_->get(signal);
  impl_->encoded_value.assign(1U, vcd_char(value));
  impl_->write_value(declaration, impl_->encoded_value);
}

void VcdWriter::change(VcdSignal signal, const PackedBit2 &value) {
  auto &declaration = impl_->get(signal);
  impl_->encode_value(value);
  impl_->write_value(declaration, impl_->encoded_value);
}

void VcdWriter::change(VcdSignal signal, const PackedLogic4 &value) {
  auto &declaration = impl_->get(signal);
  impl_->encode_value(value);
  impl_->write_value(declaration, impl_->encoded_value);
}

void VcdWriter::change(VcdSignal signal, const PackedLogic9 &value) {
  auto &declaration = impl_->get(signal);
  impl_->encode_value(value);
  impl_->write_value(declaration, impl_->encoded_value);
}

void VcdWriter::change(
    const VcdSignal signal,
    const SystemVerilogScalarValue& value) {
  auto& declaration = impl_->get(signal);
  if (declaration.scalar_kind != value.kind) {
    throw std::invalid_argument("VCD scalar kind does not match declaration");
  }
  if (value.kind == SystemVerilogScalarKind::Time
      || value.kind == SystemVerilogScalarKind::Chandle) {
    const auto encoded = encode_systemverilog_scalar_payload(value);
    if (!encoded) {
      throw std::invalid_argument("invalid VCD exact scalar payload");
    }
    impl_->encode_value(encoded.value);
    impl_->write_value(declaration, impl_->encoded_value);
    return;
  }
  if (!encode_vcd_real(value, impl_->encoded_value)) {
    throw std::invalid_argument("invalid VCD real payload");
  }
  impl_->write_real(declaration, impl_->encoded_value);
}

void VcdWriter::begin_checkpoint(const std::string_view command) {
  if (!impl_->started) {
    throw std::logic_error("VCD writer has not begun");
  }
  if (impl_->checkpoint_open) {
    throw std::logic_error("VCD checkpoint is already open");
  }
  if (command != "dumpvars" && command != "dumpoff"
      && command != "dumpon" && command != "dumpall") {
    throw std::invalid_argument("invalid VCD checkpoint command");
  }
  impl_->commit();
  if (impl_->limit_reached) {
    throw std::logic_error("VCD checkpoint after the dump limit was reached");
  }
  impl_->append("$");
  impl_->append(command);
  impl_->append("\n");
  impl_->checkpoint_open = true;
}

void VcdWriter::end_checkpoint() {
  if (!impl_->checkpoint_open) {
    throw std::logic_error("VCD checkpoint is not open");
  }
  impl_->append("$end\n");
  impl_->checkpoint_open = false;
  impl_->apply_limit();
}

void VcdWriter::change_unknown(const VcdSignal signal) {
  auto& declaration = impl_->get(signal);
  if (frontend::is_real_scalar_kind(declaration.scalar_kind)) {
    impl_->write_real(declaration, "NaN");
    return;
  }
  impl_->encoded_value.assign(declaration.width, 'x');
  impl_->write_value(declaration, impl_->encoded_value);
}

void VcdWriter::comment(const std::string_view text) {
  if (!impl_->started) {
    throw std::logic_error("VCD writer has not begun");
  }
  impl_->commit();
  if (!impl_->limit_reached) {
    impl_->append_comment(text);
  }
}

void VcdWriter::set_byte_limit(const std::uint64_t bytes) {
  impl_->byte_limit = bytes;
  impl_->apply_limit();
}

bool VcdWriter::limit_reached() const noexcept { return impl_->limit_reached; }

void VcdWriter::set_time(SimulationTick time) {
  if (!impl_->started) {
    throw std::logic_error("VCD writer has not begun");
  }
  if (time < impl_->current_time) {
    throw std::invalid_argument("VCD time cannot move backwards");
  }
  if (time == impl_->current_time) {
    return;
  }
  impl_->commit();
  if (impl_->limit_reached) {
    return;
  }
  impl_->append("#");
  impl_->append(std::to_string(time));
  impl_->append("\n");
  impl_->current_time = time;
}

void VcdWriter::set_event(
    const TraceEvent& event,
    const SimulationTick tick_multiplier) {
  if (!impl_->started) {
    throw std::logic_error("VCD writer has not begun");
  }
  if (!impl_->selected_trace
      || impl_->selected_trace->identity != event.signal.value) {
    const auto selection = impl_->trace_signals.find(event.signal.value);
    if (selection == impl_->trace_signals.end()) {
      throw std::invalid_argument(
          "trace event signal identity is not declared");
    }
    impl_->selected_trace = selection->second;
  }
  if (impl_->selected_trace->signal.index >= impl_->declarations.size()) {
    throw std::invalid_argument("trace event signal identity is not declared");
  }
  if (tick_multiplier == 0
      || event.time > std::numeric_limits<SimulationTick>::max()
          / tick_multiplier) {
    throw std::overflow_error("VCD timestamp scaling overflow");
  }
  if (impl_->last_event && trace_event_precedes(event, *impl_->last_event)) {
    throw std::invalid_argument("trace event order moved backwards");
  }
  impl_->last_event = event;
  set_time(event.time * tick_multiplier);
}

void VcdWriter::end_increment() {
  if (impl_->started) {
    impl_->commit();
  }
}

void VcdWriter::flush() {
  if (impl_->started) {
    impl_->commit();
  }
  impl_->flush();
}
void VcdWriter::flush_ended_increments() { impl_->flush(); }
bool VcdWriter::begun() const noexcept { return impl_->started; }
SimulationTick VcdWriter::time() const noexcept { return impl_->current_time; }
std::uint64_t VcdWriter::bytes_written() const noexcept {
  return impl_->byte_count;
}

} // namespace fsim::runtime
