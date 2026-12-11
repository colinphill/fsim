// SPDX-License-Identifier: Apache-2.0
//
// Run-state save and restore of a whole simulation on the reference evaluator
// and on engine v4 (#128; IEEE 1800-2023 D.9, IEEE 1076-2019 20.7-20.9). A run
// is stopped in the middle, saved, restored into a second simulation of the
// same design, and both continue; the saved run and the restored one must end
// in the same state. Lines marked "unverified" depend on scheduler and
// kernel code this test does not read.
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/runtime/simir.hpp"

#include "fsim/runtime/run_state_image.hpp"
#include "../../src/app/application_foreign_run_state.hpp"
#include "../../src/app/application_simulation_internal.hpp"
#include "../../src/runtime/run_state_archive.hpp"
#include "../../src/runtime/run_state_value_codecs.hpp"
#include "fsim/runtime/run_state_sections.hpp"
#include "fsim/runtime/scheduler_events.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/vhdl_psl.hpp"
#include "fsim/runtime/vpi_callback.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace fsim::runtime::simir {

// The test reaches the interpreter of a simulation through the friend the
// application already grants for tests.
struct RunStateTestAccess {
  [[nodiscard]] static Interpreter& interpreter(fsim::app::Simulation& simulation) {
    return *simulation.impl_->interpreter;
  }
};

}  // namespace fsim::runtime::simir

namespace {

using fsim::runtime::simir::RunStateTestAccess;

struct TemporaryDirectory {
  std::filesystem::path path;

  ~TemporaryDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
};

fsim::project::Config make_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& source,
    const fsim::project::Language language,
    const std::string& top) {
  fsim::project::Config config;
  config.base_directory = directory;
  config.project.name = "run-state";
  config.project.top = top;
  config.project.time_resolution = language == fsim::project::Language::vhdl
      ? "auto" : "1ns";
  config.build.optimization = fsim::project::Optimization::o0;
  config.build.cache_path = directory / "cache";
  config.run.max_deltas = 1000;
  fsim::project::SourceSet sources;
  sources.language = language;
  if (language == fsim::project::Language::vhdl) {
    sources.standard = "2008";
  } else {
    sources.standard = "2017";
    sources.compilation_unit = "file";
  }
  sources.library = "work";
  sources.files.push_back(source);
  config.source_sets.push_back(std::move(sources));
  return config;
}

std::unique_ptr<fsim::app::Simulation> make_simulation(
    const fsim::project::Config& config, const fsim::app::SimulationEngine engine) {
  fsim::diagnostic::Engine diagnostics;
  auto project = fsim::app::build_project(config, diagnostics);
  if (!project) {
    for (const auto& diagnostic : diagnostics.diagnostics()) {
      std::cerr << diagnostic.code << ": " << diagnostic.message << '\n';
    }
  }
  assert(project);
  return std::make_unique<fsim::app::Simulation>(
      std::move(*project), config.run.max_deltas, engine);
}

std::uint64_t value_of(
    fsim::app::Simulation& simulation, const std::string& path) {
  const auto signal = simulation.find_signal(path);
  assert(signal);
  const auto value = simulation.read_signal(*signal).known_unsigned_value();
  assert(value);
  return *value;
}

// Runs `design` to `save_at`, saves, restores into a second simulation, runs
// both to `finish_at` and compares them.
void round_trip(const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine, const std::string& signal,
    const fsim::runtime::SimulationTick save_at,
    const fsim::runtime::SimulationTick finish_at,
    const std::uint64_t value_at_save) {
  auto original = make_simulation(config, engine);
  static_cast<void>(original->run(save_at));
  assert(value_of(*original, signal) == value_at_save);

  auto& source = RunStateTestAccess::interpreter(*original);
  fsim::runtime::RunStateImage image { "run-state-application-test" };
  fsim::runtime::simir::RunStateReport report;
  const bool saved = source.record_run_state(image, report);
  for (const auto& message : report.messages) {
    std::cerr << message << '\n';
  }
  assert(saved);
  const auto hash = source.run_state_hash();
  assert(hash != 0U);
  fsim::runtime::RunStateImage second { "run-state-application-test" };
  assert(source.record_run_state(second, report));
  assert(second.serialize() == image.serialize());

  fsim::runtime::RunStateImageError parse_error { };
  const auto parsed = fsim::runtime::RunStateImage::parse(
      image.serialize(), parse_error);
  assert(parsed);

  auto restored = make_simulation(config, engine);
  restored->start();
  auto& target = RunStateTestAccess::interpreter(*restored);
  fsim::runtime::simir::RunStateReport restore_report;
  const bool ok = target.restore_run_state(*parsed, restore_report);
  for (const auto& message : restore_report.messages) {
    std::cerr << message << '\n';
  }
  assert(ok);
  if (target.run_state_hash() != hash) {
    // Name the sections the restore did not reproduce.
    fsim::runtime::RunStateImage after { "run-state-application-test" };
    fsim::runtime::simir::RunStateReport after_report;
    static_cast<void>(target.record_run_state(after, after_report));
    for (const auto& section : image.sections()) {
      const auto match = std::ranges::find_if(after.sections(),
          [&](const auto& candidate) { return candidate.name == section.name; });
      if (match == after.sections().end() || match->bytes != section.bytes) {
        std::cerr << signal << " engine " << static_cast<int>(engine)
                  << ": section " << section.name << " differs after restore\n";
        if (section.name == "sched.state" && match != after.sections().end()) {
          const auto dump = [](const std::string& raw) {
            std::string inner;
            auto reader = fsim::runtime::RunStateArchive::reader(raw);
            reader.io(inner);
            fsim::runtime::SchedulerSavedState state;
            std::string error;
            if (!fsim::runtime::deserialize_scheduler_state(
                    std::as_bytes(std::span { inner.data(), inner.size() }),
                    state, error)) {
              std::cerr << "  (unreadable: " << error << ")\n";
              return;
            }
            std::cerr << "  now=" << state.now << " cycles=" << state.cycles
                      << " callbacks=" << state.callbacks
                      << " next_sequence=" << state.next_sequence
                      << " events=" << state.events.size() << '\n';
            for (const auto& event : state.events) {
              std::cerr << "    " << event.kind << " t=" << event.time
                        << " seq=" << event.sequence << " bytes="
                        << event.payload.size() << '\n';
            }
          };
          dump(section.bytes);
          dump(match->bytes);
        }
      }
    }
  }
  assert(target.run_state_hash() == hash);
  assert(value_of(*restored, signal) == value_at_save);

  static_cast<void>(original->run(finish_at));
  static_cast<void>(restored->run(finish_at));
  assert(value_of(*original, signal) == value_of(*restored, signal));
  assert(original->now() == restored->now());
  if (RunStateTestAccess::interpreter(*original).run_state_hash()
      != RunStateTestAccess::interpreter(*restored).run_state_hash()) {
    // Name the sections the two runs disagree in.
    fsim::runtime::RunStateImage left { "run-state-application-test" };
    fsim::runtime::RunStateImage right { "run-state-application-test" };
    fsim::runtime::simir::RunStateReport ignored;
    static_cast<void>(RunStateTestAccess::interpreter(*original)
                          .record_run_state(left, ignored));
    static_cast<void>(RunStateTestAccess::interpreter(*restored)
                          .record_run_state(right, ignored));
    for (const auto& section : left.sections()) {
      const auto* const other = right.find(section.name);
      if (other == nullptr || other->bytes != section.bytes) {
        std::size_t at = 0U;
        if (other != nullptr) {
          while (at < section.bytes.size() && at < other->bytes.size()
              && section.bytes[at] == other->bytes[at]) {
            ++at;
          }
        }
        std::cerr << "round_trip: section " << section.name
                  << " differs at byte " << at << " of "
                  << section.bytes.size() << '\n';
      }
    }
  }
  assert(RunStateTestAccess::interpreter(*original).run_state_hash()
      == RunStateTestAccess::interpreter(*restored).run_state_hash());
}

// VHDL PSL directives across a save and a restart (gate BD2 F-K-V123; IEEE
// 1076-2019 20.7-20.9, IEEE 1850-2010 5.2.3.1, 6.2.1, 7.1.1). The rising edges
// of clk are at 5, 15, 25, ... ns; the edges sample req = '1' at 25 and 65 ns
// and ack = '1' at 45 ns. `handshake` passes for the request sampled at 25 ns
// (ack two ticks later, at 45 ns) and fails for the one at 65 ns (none at
// 85 ns); `follow` fails at 35 and 75 ns, where prev(req) is '1' and ack is
// not. The save at 30 ns holds the handshake attempt begun at 25 ns, in the
// middle of its next[2], and prev(req) = '1' sampled at 25 ns, which `follow`
// reads at 35 ns. The completed attempts of the run saved and restarted equal
// those of the run that is never interrupted, report Strings included.
void vhdl_psl_round_trip(const std::filesystem::path& directory,
    const fsim::app::SimulationEngine engine) {
  const auto source = directory / "run_state_psl.vhd";
  {
    std::ofstream output(source, std::ios::binary);
    output << R"(
library ieee;
use ieee.std_logic_1164.all;

entity run_state_psl is
end entity;

architecture rtl of run_state_psl is
  signal clk : std_logic := '0';
  signal req, ack : std_logic := '0';
  signal count : integer := 0;
  -- psl default clock is rising_edge(clk);
begin
  clk <= not clk after 5 ns;
  -- psl handshake : assert always (req = '1' -> next[2] (ack = '1'))
  -- psl   report "no acknowledge at tick " & integer'image(count);
  -- psl follow : assert always (prev(req) = '1' -> ack = '1')
  -- psl   report "request not followed at tick " & integer'image(count);
  stimulus : process (clk)
  begin
    if rising_edge(clk) then
      count <= count + 1;
      case count is
        when 1 => req <= '1';
        when 2 => req <= '0';
        when 3 => ack <= '1';
        when 4 => ack <= '0';
        when 5 => req <= '1';
        when 6 => req <= '0';
        when others => null;
      end case;
    end if;
  end process;
end architecture;
)";
  }
  const auto config = make_config(directory, source,
      fsim::project::Language::vhdl, "vhdl:work.run_state_psl(rtl)");
  using Completed = std::tuple<std::string, std::uint64_t,
      fsim::runtime::VhdlPslAttemptOutcome, fsim::runtime::SimulationTick,
      fsim::runtime::SimulationTick, std::optional<std::string>>;
  const auto observe = [](fsim::app::Simulation& simulation,
                           std::vector<Completed>& completed) {
    simulation.set_vhdl_psl_attempt_hook(
        [&completed](const fsim::runtime::VhdlPslAttemptSnapshot& attempt) {
          completed.emplace_back(attempt.monitor, attempt.attempt,
              attempt.outcome, attempt.start_time, attempt.end_time,
              attempt.report);
        });
  };
  constexpr fsim::runtime::SimulationTick save_at = 30'000'000;
  constexpr fsim::runtime::SimulationTick finish_at = 100'000'000;

  std::vector<Completed> uninterrupted;
  {
    auto simulation = make_simulation(config, engine);
    observe(*simulation, uninterrupted);
    static_cast<void>(simulation->run(finish_at));
  }
  const auto failures = [](const std::vector<Completed>& completed) {
    std::vector<std::string> result;
    for (const auto& item : completed) {
      if (std::get<2>(item) == fsim::runtime::VhdlPslAttemptOutcome::failure) {
        result.push_back(std::get<5>(item).value_or(""));
      }
    }
    std::ranges::sort(result);
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
  };
  // The attempts that fail, by report String (each tick begins an attempt
  // of `always`, so one failing tick ends several). count is read where
  // the tick samples it: 8 at 85 ns, 3 at 35 ns and 7 at 75 ns.
  const auto expected_failures = std::vector<std::string> {
    "no acknowledge at tick 8",
    "request not followed at tick 3",
    "request not followed at tick 7",
  };
  if (failures(uninterrupted) != expected_failures) {
    for (const auto& text : failures(uninterrupted)) {
      std::cerr << "vhdl_psl_round_trip: failure '" << text << "'\n";
    }
  }
  assert(failures(uninterrupted) == expected_failures);

  std::vector<Completed> resumed;
  const auto state = directory
      / (engine == fsim::app::SimulationEngine::v4 ? "psl_v4.state"
                                                   : "psl_interpreter.state");
  {
    auto original = make_simulation(config, engine);
    observe(*original, resumed);
    static_cast<void>(original->run(save_at));
    const auto saved = original->save_state(state, false);
    if (!saved.ok) {
      std::cerr << saved.error << '\n';
    }
    assert(saved.ok);
  }
  // The attempt of `handshake` begun at 25 ns is active at the save.
  assert(std::ranges::none_of(resumed, [](const Completed& item) {
    return std::get<0>(item) == "work:rtl:handshake"
        && std::get<3>(item) == 25'000'000;
  }));
  {
    auto restored = make_simulation(config, engine);
    observe(*restored, resumed);
    const auto result = restored->restore_state(state);
    if (!result.ok) {
      std::cerr << result.error << '\n';
    }
    assert(result.ok);
    static_cast<void>(restored->run(finish_at));
  }
  if (resumed != uninterrupted) {
    std::cerr << "vhdl_psl_round_trip: engine " << static_cast<int>(engine)
              << ": " << resumed.size() << " completed attempts after the "
              << "restart, " << uninterrupted.size() << " uninterrupted\n";
  }
  assert(resumed == uninterrupted);
}

// The values a client reads are not run state of the kernel: a run that took
// a value reference (read_signal) before the save, or one that takes it only
// after, and a restored run that took one before the restore, all restore the
// same file (#128; the watches an observer asks for are the observers', and a
// restored run's observers ask again). The restored run that read `signal` at
// time zero holds the saved value after the restore, and both runs continue
// alike.
void restore_with_other_reads(const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine, const std::string& signal,
    const fsim::runtime::SimulationTick save_at,
    const fsim::runtime::SimulationTick finish_at,
    const std::uint64_t value_at_save) {
  auto original = make_simulation(config, engine);
  static_cast<void>(original->run(save_at));
  fsim::runtime::RunStateImage image { "run-state-application-test" };
  fsim::runtime::simir::RunStateReport report;
  const bool saved =
      RunStateTestAccess::interpreter(*original).record_run_state(image, report);
  for (const auto& message : report.messages) {
    std::cerr << message << '\n';
  }
  assert(saved);

  auto restored = make_simulation(config, engine);
  restored->start();
  // Read before the restore: the value at time zero.
  assert(value_of(*restored, signal) == 0U);
  fsim::runtime::simir::RunStateReport restore_report;
  const bool ok = RunStateTestAccess::interpreter(*restored)
                      .restore_run_state(image, restore_report);
  for (const auto& message : restore_report.messages) {
    std::cerr << message << '\n';
  }
  assert(ok);
  assert(value_of(*restored, signal) == value_at_save);
  assert(value_of(*original, signal) == value_at_save);

  static_cast<void>(original->run(finish_at));
  static_cast<void>(restored->run(finish_at));
  assert(value_of(*original, signal) == value_of(*restored, signal));
  assert(original->now() == restored->now());
}

// The foreign sections: the data sets by id, the highest id and the restart
// callback registrations survive the archive, and the sections register as
// optional ones (a run without that interface writes none).
void foreign_state_round_trip() {
  using fsim::app::application_detail::ForeignCallbackRecord;
  using fsim::app::application_detail::ForeignRunState;
  ForeignRunState state;
  state.data[1] = std::string("\x07\0\0\0\x09\0\0\0", 8);
  state.data[4] = "later";
  state.last_id = 4;
  state.callbacks.push_back({6, "libplugin.so", 0x1234U, 1U, 0});
  std::string bytes;
  auto writer = fsim::runtime::RunStateArchive::writer(bytes);
  writer.io(state);
  assert(writer.ok());
  ForeignRunState back;
  auto reader = fsim::runtime::RunStateArchive::reader(bytes);
  reader.io(back);
  assert(reader.finished());
  assert(back.data == state.data && back.last_id == 4);
  assert(back.callbacks.size() == 1U && back.callbacks[0].module == "libplugin.so"
         && back.callbacks[0].offset == 0x1234U && back.callbacks[0].user_data == 1U);

  fsim::runtime::RunStateSectionRegistry registry;
  fsim::app::application_detail::register_foreign_run_state_sections(
      registry, nullptr, nullptr);
  assert(registry.owners().empty());
}

// A restart-callback routine is a module path and an offset (IEEE 1076-2019
// 20.7, IEEE 1800-2023 38.36.3): a routine of the C library (a shared module
// on every platform the tree builds for; getenv is not an indirect function)
// encodes and decodes to the same address with the Linux, macOS or Windows
// lookup, and a module that is not loaded decodes to null, which the restart
// reports as FSIM-SAVE-0016.
void callback_routine_round_trip() {
  using fsim::app::application_detail::decode_callback_routine;
  using fsim::app::application_detail::encode_callback_routine;
  const void* const routine = reinterpret_cast<const void*>(&std::getenv);
  const auto where = encode_callback_routine(routine);
  assert(where.has_value() && !where->first.empty());
  assert(decode_callback_routine(where->first, where->second)
         == const_cast<void*>(routine));
  assert(!encode_callback_routine(nullptr).has_value());
  assert(decode_callback_routine("/no/such/fsim-module.so", 16U) == nullptr);
}

// The save audit (#128, FSIM-SAVE-0011): an owner reports each class S member
// that is not at rest, the registry collects the lines of every owner (also of
// one that keeps no section), and clear_all calls every owner's clear.
void section_audit() {
  fsim::runtime::RunStateSectionRegistry registry;
  bool busy = false;
  int cleared = 0;
  fsim::runtime::RunStateSectionOwner owner;
  owner.name = "test.audit";
  owner.version = 1U;
  owner.audit = [&busy](std::vector<std::string>& messages) {
    if (busy) {
      messages.push_back("FSIM-SAVE-0011: the test member is not at rest at "
                         "the save point");
    }
  };
  owner.clear = [&cleared] { ++cleared; };
  registry.add(std::move(owner));
  std::vector<std::string> errors;
  assert(registry.audit(errors) && errors.empty());
  busy = true;
  assert(!registry.audit(errors));
  assert(errors.size() == 1U && errors.front().starts_with("FSIM-SAVE-0011"));
  registry.clear_all();
  assert(cleared == 1);
}

// A restore is not a start of simulation (IEEE 1800-2023 38.36.3; owner
// decision 2026-11-07): a callback of a host service (the kind the VHPI bridge
// registers) for cbStartOfSimulation hears the start of a run but not the
// restore of one. unverified: run(27) leaves the scheduler at a save point.
void restore_fires_no_start_callbacks(const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine,
    const std::filesystem::path& state) {
  const auto counting = [](fsim::app::Simulation& simulation, int& count) {
    fsim::runtime::SystemVerilogVpiCallbackRegistration registration;
    registration.kind =
        fsim::runtime::SystemVerilogVpiCallbackKind::StartOfSimulation;
    registration.host_service = true;
    registration.callback =
        [&count](const fsim::runtime::SystemVerilogVpiCallbackEvent&) {
          ++count;
        };
    const auto registered =
        simulation.systemverilog_vpi_callbacks().register_callback(
            std::move(registration));
    assert(registered);
  };
  int started = 0;
  auto original = make_simulation(config, engine);
  counting(*original, started);
  static_cast<void>(original->run(27));
  assert(started == 1);
  const auto saved = original->save_state(state, false);
  assert(saved.ok);

  int restored_count = 0;
  auto restored = make_simulation(config, engine);
  counting(*restored, restored_count);
  const auto result = restored->restore_state(state);
  if (!result.ok) {
    std::cerr << result.error << '\n';
  }
  assert(result.ok);
  static_cast<void>(restored->run(60));
  assert(restored_count == 0);
}

// A reset keeps the structure a foreign interface created: a driver owner
// process (vhpi_create of a process or a driver of no process) or a host
// driver (IEEE 1076-2019 20.9, 23.6). The engine journals both and the
// reset's twin makes them again, so neither refuses a reset. A run restored
// from a file journals them again from the file's "host.foreign_plan"
// section, so it does not refuse a reset either (gate BE NGF 5).
void reset_refused_for_foreign_structure(const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine,
    const std::filesystem::path& state) {
  const auto created = [](const std::string& refusal) {
    return refusal.starts_with("FSIM-SAVE-0018")
        && refusal.find("structure a foreign interface created")
            != std::string::npos;
  };
  auto owner_run = make_simulation(config, engine);
  static_cast<void>(owner_run->run(7));
  assert(!created(owner_run->reset_refusal()));
  static_cast<void>(owner_run->add_foreign_driver_owner(0));
  assert(!created(owner_run->reset_refusal()));

  auto driver_run = make_simulation(config, engine);
  const auto signal = driver_run->find_signal("run_state_counter.count");
  assert(signal);
  assert(!created(driver_run->reset_refusal()));
  driver_run->add_foreign_driver(0, *signal);
  assert(!created(driver_run->reset_refusal()));

  // The file carries the journal: a restored run keeps it, and so it can be
  // saved and restored again with it.
  static_cast<void>(driver_run->run(7));
  assert(driver_run->save_state(state, false).ok);
  auto restored = make_simulation(config, engine);
  assert(!created(restored->reset_refusal()));
  const auto result = restored->restore_state(state);
  if (!result.ok) {
    std::cerr << result.error << '\n';
  }
  assert(result.ok);
  assert(!created(restored->reset_refusal()));
  assert(restored->save_state(state, false).ok);
  auto again = make_simulation(config, engine);
  assert(again->restore_state(state).ok);
  assert(!created(again->reset_refusal()));

  // The same for a driver owner process made after start.
  static_cast<void>(owner_run->run(9));
  assert(owner_run->save_state(state, false).ok);
  auto restored_owner = make_simulation(config, engine);
  assert(restored_owner->restore_state(state).ok);
  assert(!created(restored_owner->reset_refusal()));
}

}  // namespace

int main() {
  foreign_state_round_trip();
  callback_routine_round_trip();
  section_audit();
  const auto nonce =
      std::chrono::steady_clock::now().time_since_epoch().count();
  TemporaryDirectory directory{
      std::filesystem::temp_directory_path()
      / ("fsim-run-state-test-" + std::to_string(nonce))};
  std::filesystem::create_directories(directory.path);

  // SystemVerilog. clk starts at 0 and toggles at 5, 10, 15, ...; the always
  // block adds one to count (non-blocking) at each rising edge: 5, 15, 25,
  // 35, ... (IEEE 1800-2023 9.4.2, 4.7). count is 3 after time 25 and still 3
  // at 27; the run to 60 adds the edges at 35, 45 and 55: 6.
  const auto sv_source = directory.path / "run_state_top.sv";
  {
    std::ofstream output(sv_source, std::ios::binary);
    output << R"(
module run_state_top;
  logic clk = 1'b0;
  logic [7:0] count = 8'd0;
  always #5 clk = ~clk;
  always @(posedge clk) count <= count + 8'd1;
endmodule
)";
  }
  const auto sv_config = make_config(directory.path, sv_source,
      fsim::project::Language::system_verilog, "sv:work.run_state_top");
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    // unverified: run(27) leaves the scheduler at a save point.
    round_trip(sv_config, engine, "run_state_top.count", 27, 60, 3);
    restore_with_other_reads(sv_config, engine, "run_state_top.count", 27, 60, 3);
  }
  // Class specializations made at run time. holder#(P) in maker#(4)'s
  // post_randomize reads the running specialization's P, so the design names
  // no holder#(4) and the run makes it on the first randomize at 5 (IEEE
  // 1800-2023 8.25, 18.6.1), with static storage of its own: count is 4 at
  // the save at 10. The restored run makes holder#(4) again before its
  // statics come back, and the randomize at 25 adds 4 more: 8 at 40.
  const auto specialization_source
      = directory.path / "run_state_specializations.sv";
  {
    std::ofstream output(specialization_source, std::ios::binary);
    output << R"(
class holder #(int P = 1);
  static int count;
  static function int touch();
    count = count + P;
    return count;
  endfunction
endclass

class maker #(int P = 1);
  rand bit [3:0] x;
  int last;
  function void post_randomize();
    void'(holder #(P)::touch());
    last = holder #(P)::count;
  endfunction
endclass

module run_state_specializations;
  maker #(4) m;
  logic [7:0] observed = 8'd0;
  initial begin
    m = new;
    #5;
    void'(m.randomize());
    observed = m.last;
    #20;
    void'(m.randomize());
    observed = m.last;
  end
endmodule
)";
  }
  const auto specialization_config = make_config(directory.path,
      specialization_source, fsim::project::Language::system_verilog,
      "sv:work.run_state_specializations");
  // The class heap, the made specializations and the class statics are
  // sections of the application (app.class_*), so the case saves and
  // restores through the state file, not the interpreter's image alone.
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    const auto state = directory.path / "run_state_specializations.state";
    auto original = make_simulation(specialization_config, engine);
    static_cast<void>(original->run(10));
    assert(value_of(*original, "run_state_specializations.observed") == 4U);
    const auto saved = original->save_state(state, false);
    if (!saved.ok) {
      std::cerr << saved.error << '\n';
    }
    assert(saved.ok);
    auto restored = make_simulation(specialization_config, engine);
    const auto result = restored->restore_state(state);
    if (!result.ok) {
      std::cerr << result.error << '\n';
    }
    assert(result.ok);
    assert(value_of(*restored, "run_state_specializations.observed") == 4U);
    static_cast<void>(restored->run(40));
    assert(value_of(*restored, "run_state_specializations.observed") == 8U);
  }
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    restore_fires_no_start_callbacks(sv_config, engine,
        directory.path / (engine == fsim::app::SimulationEngine::v4
                                 ? "start_v4.state" : "start_interpreter.state"));
  }

  // VHDL. The process adds one to count every 5 ns (IEEE 1076-2019 10.2, the
  // signal updates in the cycle that follows the wait): 5, 10 and 15 ns give
  // 3 at 17 ns; 20 through 30 ns add three more (unverified: inclusive end).
  const auto vhdl_source = directory.path / "run_state_counter.vhd";
  {
    std::ofstream output(vhdl_source, std::ios::binary);
    output << R"(
entity run_state_counter is
end entity;

architecture rtl of run_state_counter is
  signal count : integer := 0;
begin
  process
  begin
    wait for 5 ns;
    count <= count + 1;
  end process;
end architecture;
)";
  }
  const auto vhdl_config = make_config(directory.path, vhdl_source,
      fsim::project::Language::vhdl, "vhdl:work.run_state_counter(rtl)");
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    // The auto resolution of a VHDL design is 1 fs: 17 ns and 30 ns.
    round_trip(vhdl_config, engine, "run_state_counter.count",
        17'000'000, 30'000'000, 3);
    restore_with_other_reads(vhdl_config, engine, "run_state_counter.count",
        17'000'000, 30'000'000, 3);
  }
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    vhdl_psl_round_trip(directory.path, engine);
  }
  // A process suspended three procedure calls deep (IEEE 1076-2008 10.2: a
  // wait in a procedure suspends the calling process): the save at 4 ns
  // holds the call stack with each level's local_v; acc ends 10111213 at
  // 9 ns (nvc 1.23.1 agrees). The compiled body may still hold the stack
  // (Thread::stack_resident, F-BF-K-RSSTACK).
  const auto nested_source = directory.path / "run_state_nested_wait.vhd";
  {
    std::ofstream output(nested_source, std::ios::binary);
    output << R"(
entity run_state_nested_wait is
end entity;

architecture rtl of run_state_nested_wait is
  signal acc : integer := 0;
  procedure deep(n : natural; signal s : inout integer) is
    variable local_v : natural;
  begin
    local_v := 10 + n;
    if n > 0 then
      wait for 3 ns;
      deep(n - 1, s);
    end if;
    s <= s * 100 + local_v;
    wait for 0 ns;
  end procedure;
begin
  process
  begin
    deep(3, acc);
    wait;
  end process;
end architecture;
)";
  }
  const auto nested_config = make_config(directory.path, nested_source,
      fsim::project::Language::vhdl, "vhdl:work.run_state_nested_wait(rtl)");
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    round_trip(nested_config, engine, "run_state_nested_wait.acc",
        4'000'000, 20'000'000, 0);
    auto finished = make_simulation(nested_config, engine);
    static_cast<void>(finished->run(20'000'000));
    assert(value_of(*finished, "run_state_nested_wait.acc") == 10111213U);
  }
  // The same calls through a package procedure with a variable formal, which
  // FSIM_SHARED_SUBPROGRAMS=1 lowers as a shared subprogram program (gate BF
  // P1): the save at 4 ns, with the process suspended inside the program
  // three activations deep, round-trips on both engines with or without
  // shared programs (the image holds the activations, F-BF-P1-SAVE).
  // acc = 10111213 (nvc 1.23.1).
  const auto shared_source = directory.path / "run_state_shared_wait.vhd";
  {
    std::ofstream output(shared_source, std::ios::binary);
    output << R"(
package run_state_shared_pkg is
  procedure deep(n : natural; v : inout integer);
end package;
package body run_state_shared_pkg is
  procedure deep(n : natural; v : inout integer) is
    variable local_v : natural;
  begin
    local_v := 10 + n;
    if n > 0 then
      wait for 3 ns;
      deep(n - 1, v);
    end if;
    v := v * 100 + local_v;
  end procedure;
end package body;

use work.run_state_shared_pkg.all;
entity run_state_shared_wait is
end entity;

architecture rtl of run_state_shared_wait is
  signal acc : integer := 0;
begin
  process
    variable a : integer := 0;
  begin
    deep(3, a);
    acc <= a;
    wait;
  end process;
end architecture;
)";
  }
  const auto shared_config = make_config(directory.path, shared_source,
      fsim::project::Language::vhdl, "vhdl:work.run_state_shared_wait(rtl)");
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    round_trip(shared_config, engine, "run_state_shared_wait.acc",
        4'000'000, 20'000'000, 0);
    // And after the call (12 ns), with no activation left.
    round_trip(shared_config, engine, "run_state_shared_wait.acc",
        12'000'000, 20'000'000, 10111213);
    auto finished = make_simulation(shared_config, engine);
    static_cast<void>(finished->run(20'000'000));
    assert(value_of(*finished, "run_state_shared_wait.acc") == 10111213U);
  }
  // A protected object's variables (an array and an access-type heap) held
  // by the kernel as shared values (REPLAN C3a, Fable C3 audit S4): saved
  // between method calls at 7 ns and 13 ns, restored, and both runs end
  // alike. acc = total * 1000 + heap total: 16030 at 7 ns, 25100 at 13 ns,
  // 31150 at the end (nvc 1.23.1 and Vivado xsim 2025.2.1).
  const auto protected_source = directory.path / "run_state_protected.vhd";
  {
    std::ofstream output(protected_source, std::ios::binary);
    output << R"(
package run_state_store_pkg is
  type int_arr is array (0 to 3) of integer;
  type store_t is protected
    procedure bump(i : natural; by : integer);
    impure function total return integer;
    procedure push(v : integer);
    impure function heap_total return integer;
  end protected store_t;
end package;
package body run_state_store_pkg is
  type store_t is protected body
    type node;
    type node_ptr is access node;
    type node is record
      value : integer;
      next_node : node_ptr;
    end record;
    variable arr : int_arr := (1, 2, 3, 4);
    variable head : node_ptr := null;
    procedure bump(i : natural; by : integer) is
    begin
      arr(i) := arr(i) + by;
    end procedure;
    impure function total return integer is
      variable t : integer := 0;
    begin
      for k in arr'range loop
        t := t + arr(k);
      end loop;
      return t;
    end function;
    procedure push(v : integer) is
    begin
      head := new node'(v, head);
    end procedure;
    impure function heap_total return integer is
      variable p : node_ptr := head;
      variable t : integer := 0;
    begin
      while p /= null loop
        t := t + p.value;
        p := p.next_node;
      end loop;
      return t;
    end function;
  end protected body store_t;
end package body;

use work.run_state_store_pkg.all;
entity run_state_protected is
end entity;

architecture rtl of run_state_protected is
  shared variable store : store_t;
  signal acc : integer := 0;
begin
  process
  begin
    for k in 0 to 5 loop
      store.bump(k mod 4, k + 1);
      store.push(k * 10);
      acc <= store.total * 1000 + store.heap_total;
      wait for 3 ns;
    end loop;
    wait;
  end process;
end architecture;
)";
  }
  const auto protected_config = make_config(directory.path, protected_source,
      fsim::project::Language::vhdl, "vhdl:work.run_state_protected(rtl)");
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    round_trip(protected_config, engine, "run_state_protected.acc",
        7'000'000, 20'000'000, 16030);
    round_trip(protected_config, engine, "run_state_protected.acc",
        13'000'000, 20'000'000, 25100);
    auto finished = make_simulation(protected_config, engine);
    static_cast<void>(finished->run(20'000'000));
    assert(value_of(*finished, "run_state_protected.acc") == 31150U);
  }
  // unverified: add_host_driver on process 0 of this design (the process that
  // drives count) and save_state after run(7) at a save point.
  for (const auto engine : { fsim::app::SimulationEngine::interpreter,
           fsim::app::SimulationEngine::v4 }) {
    reset_refused_for_foreign_structure(vhdl_config, engine,
        directory.path / (engine == fsim::app::SimulationEngine::v4
                                 ? "foreign_v4.state"
                                 : "foreign_interpreter.state"));
  }
  return 0;
}
