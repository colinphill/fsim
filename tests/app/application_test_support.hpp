// SPDX-License-Identifier: Apache-2.0
#pragma once


#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <source_location>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace fsim::test {

template <typename Runner>
[[nodiscard]] auto run_interpreter_compiled_pair(
    app::BuiltProject project, Runner runner)
{
  auto compiled_project = project;
  auto reference = runner(
      std::move(project), app::SimulationEngine::interpreter);
  auto compiled = runner(
      std::move(compiled_project), app::SimulationEngine::compiled);
  return std::pair { std::move(reference), std::move(compiled) };
}

struct CapturedSimulation {
  runtime::RunResult result;
  std::vector<std::tuple<
      runtime::simir::SignalId,
      std::string,
      runtime::SimulationTick,
      std::uint64_t>> changes;
  std::vector<std::string> final_values;
  std::string normalized_vcd;
  app::NativeCacheStatistics native_cache;
  std::size_t compiled_processes{};
  std::size_t compiled_modules{};
  std::size_t process_count{};
};

struct ParameterRun {
  std::vector<std::pair<std::string, std::string>> keys;
  CapturedSimulation simulation;
};

class InterruptingOutputBuffer final : public std::stringbuf {
 protected:
  std::streamsize xsputn(
      const char* value,
      std::streamsize count) override;

 private:
  bool raised_{};
};

// Runs a scope from `path`, created if missing. A command-line compile
// outside a workspace takes the current directory as its source root, which
// must reach the sources: on Windows, a test directory under TEMP may be on
// another drive than the build tree.
class ScopedCurrentDirectory final {
 public:
  explicit ScopedCurrentDirectory(const std::filesystem::path& path)
      : previous_{std::filesystem::current_path()} {
    std::filesystem::create_directories(path);
    std::filesystem::current_path(path);
  }

  ScopedCurrentDirectory(const ScopedCurrentDirectory&) = delete;
  ScopedCurrentDirectory& operator=(const ScopedCurrentDirectory&) = delete;

  ~ScopedCurrentDirectory() {
    std::error_code error;
    std::filesystem::current_path(previous_, error);
  }

 private:
  std::filesystem::path previous_;
};

extern volatile std::sig_atomic_t restored_interrupt_count;
extern "C" void record_restored_interrupt(int);

class ApplicationTestFixture {
 public:
  ApplicationTestFixture();
  ~ApplicationTestFixture();

  ApplicationTestFixture(const ApplicationTestFixture&) = delete;
  ApplicationTestFixture& operator=(const ApplicationTestFixture&) = delete;

  void test_systemc_integration();
  // The parts of test_systemc_integration(), each runnable on its own.
  void test_systemc_matrix_core();
  void test_systemc_matrix_hierarchy_1();
  void test_systemc_matrix_hierarchy_2();
  void test_systemc_matrix_hierarchy_3();
  void test_systemc_matrix_hierarchy_4();
  void test_systemc_matrix_lifecycle();
  void test_systemc_matrix_named_objects();
  void test_systemc_matrix_threads_methods();
  void test_systemc_matrix_method_tops();
  void test_systemc_matrix_event_channels();
  void test_systemc_scheduling_matrix();
  void test_simulation_semantics();
  void test_hir_first_class_visibility();
  void test_class_hir_failure_routes();
  void test_class_hir_report_exceptions();
  void test_class_simulation_integration();
  // The parts of test_class_simulation_integration, each its own CTest
  // case (fsim.application.classes, classes_native_cache,
  // classes_artifacts, classes_multiple_roots).
  fsim::project::Config class_simulation_config();
  void test_class_simulation_engines();
  void test_class_native_cache();
  void test_class_artifacts();
  void test_class_multiple_roots();
  void test_specialization_and_packages();
  void test_mixed_language_and_generate();
  void test_multiple_roots();
  void test_preprocessing_debug_and_cli();
  void test_non_project_cli();
  void test_artifact_phase_semantics();

 private:
  void test_cli_trace_and_timescale();
  void test_cli_trace_vhdl_hierarchy();
  void test_verilog_artifact_matrix(fsim::cli::Services& services);
  void create_common_sources();
  void create_mixed_language_sources();
  void create_systemc_sources();
  [[nodiscard]] project::Config systemc_hdl_config() const;
  [[nodiscard]] project::Config systemc_method_host_config() const;
  [[nodiscard]] project::Config systemc_hdl_mixed_config() const;
  void run_systemc_hdl_hierarchy_cases(
      std::size_t first, std::size_t last) const;
  void run_systemc_hdl_hierarchy_failures() const;
  void write_provenance_source(std::string_view comment);
  void write_unused_source(std::string_view comment);
  void write_parameter_top(std::uint64_t narrow_value);
  void write_vhdl_generic_entity(std::string_view revision);
  void write_vhdl_generic_top(std::uint64_t narrow_value);

  [[nodiscard]] project::Config base_config() const;
  [[nodiscard]] CapturedSimulation capture_simulation(
      app::BuiltProject project,
      app::SimulationEngine engine,
      std::optional<runtime::SimulationTick> until = std::nullopt) const;
  static void compare_captures(
      const CapturedSimulation& reference,
      const CapturedSimulation& hybrid,
      std::source_location location = std::source_location::current());

  std::filesystem::path directory;
  std::filesystem::path source;
  std::filesystem::path scheduled_source;
  std::filesystem::path class_source;
  std::filesystem::path sensitivity_source;
  std::filesystem::path vhdl_wait_source;
  std::filesystem::path wildcard_source;
  std::filesystem::path case_source;
  std::filesystem::path conditional_source;
  std::filesystem::path comparison_source;
  std::filesystem::path logical_source;
  std::filesystem::path arithmetic_source;
  std::filesystem::path select_concat_source;
  std::filesystem::path vhdl_select_concat_source;
  std::filesystem::path vhdl_signed_source;
  std::filesystem::path vhdl_signed_without_product_source;
  std::filesystem::path conditional_statement_source;
  std::filesystem::path vhdl_conditional_statement_source;
  std::filesystem::path partial_group_source;
  std::filesystem::path assertion_source;
  std::filesystem::path provenance_source;
  std::filesystem::path unused_source;
  std::filesystem::path parameter_child_source;
  std::filesystem::path parameter_top_source;
  std::filesystem::path vhdl_generic_entity_source;
  std::filesystem::path vhdl_generic_architecture_source;
  std::filesystem::path vhdl_generic_top_source;
  std::filesystem::path mixed_actual_sv_top_source;
  std::filesystem::path mixed_actual_sv_child_source;
  std::filesystem::path mixed_actual_vhdl_top_source;
  std::filesystem::path generated_mixed_sv_top_source;
  std::filesystem::path generated_loop_vhdl_source;
  std::filesystem::path generated_loop_sv_top_source;
  std::filesystem::path generated_case_sv_top_source;
  std::filesystem::path generated_behavior_sv_source;
  std::filesystem::path generated_behavior_vhdl_source;
  std::filesystem::path generated_enum_behavior_vhdl_source;
  std::filesystem::path vhdl_statement_behavior_source;
  std::filesystem::path generated_static_behavior_sv_source;
  std::filesystem::path generated_implicit_behavior_sv_source;
  std::filesystem::path generated_block_behavior_vhdl_source;
  std::filesystem::path systemc_source;
  std::filesystem::path systemc_boundary_source;
  std::filesystem::path systemc_method_vhdl_source;
};

}  // namespace fsim::test
