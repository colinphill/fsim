// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_standard_package_form.hpp"
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/semantic/vhdl_hir.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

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
    const std::string& top,
    const fsim::project::Optimization optimization) {
  fsim::project::Config config;
  config.base_directory = directory;
  config.project.name = top;
  config.project.top = "vhdl:work." + top + "(rtl)";
  config.project.time_resolution = "1ns";
  config.build.optimization = optimization;
  config.build.cache_path = directory / (
      top + (optimization == fsim::project::Optimization::o0 ? "-o0" : "-o2"));
  config.run.max_deltas = 1000;
  fsim::project::SourceSet sources;
  sources.language = fsim::project::Language::vhdl;
  sources.standard = "2008";
  sources.library = "work";
  sources.files.push_back(source);
  config.source_sets.push_back(std::move(sources));
  return config;
}

struct Capture {
  fsim::runtime::RunResult result;
  std::vector<std::string> values;
  std::size_t compiled_processes{};
  std::size_t compiled_modules{};
  fsim::app::NativeCacheStatistics native_cache;
};

Capture run_once(
    const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine,
    const std::vector<std::string>& names) {
  fsim::diagnostic::Engine diagnostics;
  auto project = fsim::app::build_project(config, diagnostics);
  if (!project) {
    for (const auto& diagnostic : diagnostics.diagnostics()) {
      std::cerr << diagnostic.code << ": " << diagnostic.message << '\n';
    }
  }
  assert(project);
  fsim::app::Simulation simulation{
      std::move(*project), config.run.max_deltas, engine};
  Capture capture;
  capture.compiled_processes = simulation.compiled_process_count();
  capture.compiled_modules = simulation.compiled_module_count();
  capture.native_cache = simulation.native_cache_statistics();
  capture.result = simulation.run();
  for (const auto& name : names) {
    const auto signal = simulation.find_signal(name);
    assert(signal);
    capture.values.push_back(
        simulation.read_signal(*signal).to_msb_string());
  }
  return capture;
}

void verify_projection(const fsim::project::Config& config) {
  fsim::diagnostic::Engine diagnostics;
  const auto checked = fsim::app::check_project(config, diagnostics);
  assert(checked);
  assert(!diagnostics.has_error());
  assert(checked->source_count == 1);
  assert(checked->hdl_sources.size() == 1);
  // Every IEEE package the design needs (STD_LOGIC_1164, NUMERIC_STD,
  // MATH_REAL and the fixed/float packages) comes from the precompiled
  // standard library of the edition (gate BD2 E2), not from projected
  // sources.
  assert(checked->standard_sources.empty());
  for (const std::string_view package :
       {"ieee.std_logic_1164", "ieee.numeric_std", "ieee.math_real",
        "ieee.fixed_float_types", "ieee.fixed_generic_pkg",
        "ieee.fixed_pkg",
        "ieee.float_generic_pkg", "ieee.float_pkg"}) {
    assert(std::ranges::any_of(
        checked->precompiled_vhdl_package_dependencies,
        [&](const fsim::library::VhdlPackageDependency& dependency) {
          return dependency.package == package
              && dependency.revision.starts_with("fsim-stdlib:");
        }));
  }
  const auto& hir = checked->vhdl_hir;
  const auto package = std::ranges::find_if(
      hir.units(),
      [](const fsim::semantic::vhdl::Unit& unit) {
        return unit.kind == fsim::semantic::vhdl::UnitKind::package
            && unit.library == "ieee" && unit.name == "float_pkg"
            && unit.primary_name.empty();
      });
  assert(package != hir.units().end());
  assert(package->standard_package_revision.starts_with("fsim-stdlib:"));
  assert(package->standard_package_form
         == fsim::support::VhdlStandardPackageForm::artifact);
  // float_pkg is the IEEE instance of FLOAT_GENERIC_PKG (G.5): its declarations are the
  // template's, native-stamped (gate BD2 E2).
  for (const std::string_view name : {"float32", "isnan"}) {
    assert(std::ranges::any_of(package->declarations, [&](const auto id) {
      const auto* declaration = hir.find_declaration(id);
      return declaration != nullptr
          && fsim::support::ascii_lower(declaration->name) == name
          && fsim::semantic::vhdl_native_of(*declaration) != nullptr;
    }));
  }
  const auto entity = std::ranges::find_if(
      hir.units(),
      [](const fsim::semantic::vhdl::Unit& unit) {
        return unit.kind == fsim::semantic::vhdl::UnitKind::entity;
      });
  assert(entity != hir.units().end());
  const auto port_id = std::ranges::find_if(
      entity->declarations, [&](const auto id) {
        return hir.declarations()[id.value()].form
            == fsim::semantic::vhdl::DeclarationForm::port;
      });
  assert(port_id != entity->declarations.end());
  const auto& port = hir.declarations()[port_id->value()];
  assert(port.subtype);
  assert(port.subtype->domain == fsim::semantic::vhdl::ValueDomain::logic9);
  assert(!port.subtype->constraints.empty());
  assert(port.subtype->constraints.front().left == 8);
  assert(port.subtype->constraints.front().right == -23);
}

void verify_runs(
    const fsim::project::Config& config,
    const std::vector<std::string>& names,
    const std::vector<std::string>& expected) {
  const auto reference = run_once(
      config, fsim::app::SimulationEngine::interpreter, names);
  const auto compiled = run_once(
      config, fsim::app::SimulationEngine::compiled, names);
  const auto warm = run_once(
      config, fsim::app::SimulationEngine::compiled, names);
  assert(reference.result.status == fsim::runtime::RunStatus::completed);
  assert(reference.values == expected);
  assert(reference.values == compiled.values);
  assert(reference.values == warm.values);
#if defined(FSIM_HAS_LLVM)
  assert(compiled.native_cache.misses == compiled.compiled_modules);
  assert(compiled.native_cache.stores == compiled.compiled_modules);
  assert(warm.native_cache.hits == warm.compiled_modules);
  assert(warm.native_cache.misses == 0);
#endif
}

}  // namespace

int main() {
  const auto serial =
      std::chrono::steady_clock::now().time_since_epoch().count();
  TemporaryDirectory directory{
      std::filesystem::temp_directory_path()
      / ("fsim-vhdl-float-" + std::to_string(serial))};
  std::filesystem::create_directories(directory.path);

  const auto source = directory.path / "float_app.vhd";
  {
    std::ofstream output{source};
    output << R"(
library ieee;
use ieee.float_pkg.all;
library ieee; use ieee.std_logic_1164.all; entity float_app is
  port (seed : in float(8 downto -23));
end entity;
library ieee;
use ieee.float_pkg.all;
architecture rtl of float_app is
  signal one, sum, difference, product, quotient, root, magnitude : float(8 downto -23);
  signal positive_infinity, quiet_nan, negative_zero : float(8 downto -23);
  signal infinity_bits : std_logic_vector(31 downto 0);
  signal finite_one, finite_infinity, nan_value, unordered_value : boolean;
  signal negative_value, compared : boolean;
  signal rounded_integer, saturated_integer : integer;
begin
  one <= to_float(1, 8, 23);
  sum <= add(to_float(1, 8, 23), to_float(2, 8, 23));
  difference <= subtract(to_float(5, 8, 23), to_float(2, 8, 23));
  product <= multiply(to_float(3, 8, 23), to_float(2, 8, 23));
  quotient <= divide(to_float(7, 8, 23), to_float(2, 8, 23));
  root <= sqrt(to_float(9, 8, 23));
  magnitude <= subtract(to_float(0, 8, 23), to_float(-2, 8, 23));
  positive_infinity <= pos_inffp(8, 23);
  quiet_nan <= qnanfp(8, 23);
  negative_zero <= neg_zerofp(8, 23);
  infinity_bits <= to_slv(pos_inffp(8, 23));
  finite_one <= finite(to_float(1, 8, 23));
  finite_infinity <= finite(pos_inffp(8, 23));
  nan_value <= isnan(qnanfp(8, 23));
  unordered_value <= unordered(qnanfp(8, 23), to_float(1, 8, 23));
  negative_value <= is_negative(neg_zerofp(8, 23));
  compared <= gt(to_float(3, 8, 23), to_float(2, 8, 23));
  rounded_integer <= to_integer(divide(to_float(7, 8, 23), to_float(2, 8, 23)));
  saturated_integer <= to_integer(pos_inffp(8, 23));
end architecture;
)";
    assert(output.good());
  }

  const auto invalid = directory.path / "float_invalid.vhd";
  {
    std::ofstream output{invalid};
    output << R"(
library ieee;
use ieee.float_pkg.all;
entity float_invalid is end entity;
library ieee;
use ieee.float_pkg.all;
architecture rtl of float_invalid is
  signal dynamic_integer : integer;
  signal wrong_range : float(5 downto -10);
  signal dynamic_float : float(8 downto -23);
begin
  wrong_range <= to_float(1, 8, 23);
  dynamic_float <= to_float(dynamic_integer, 8, 23);
end architecture;
)";
    assert(output.good());
  }

  const std::vector<std::string> names{
      "float_app.one", "float_app.sum", "float_app.difference",
      "float_app.product", "float_app.quotient", "float_app.root",
      "float_app.magnitude", "float_app.positive_infinity",
      "float_app.quiet_nan", "float_app.negative_zero",
      "float_app.infinity_bits", "float_app.finite_one",
      "float_app.finite_infinity", "float_app.nan_value",
      "float_app.unordered_value", "float_app.negative_value",
      "float_app.compared", "float_app.rounded_integer",
      "float_app.saturated_integer"};
  const std::vector<std::string> expected{
      "00111111100000000000000000000000",
      "01000000010000000000000000000000",
      "01000000010000000000000000000000",
      "01000000110000000000000000000000",
      "01000000011000000000000000000000",
      "01000000010000000000000000000000",
      "01000000000000000000000000000000",
      "01111111100000000000000000000000",
      // qnanfp sets the fraction's LSB (float_generic_pkg-body :4963-4976).
      "01111111100000000000000000000001",
      "10000000000000000000000000000000",
      "01111111100000000000000000000000",
      // finite is TRUE only for +/-inf (float_generic_pkg-body :4905-4916,
      // owner 11-21: the body wins over G.5.4.4).
      "0", "1", "1", "1", "1", "1",
      "00000000000000000000000000000100",
      // to_integer(+inf) = INTEGER'high (body :3172-3177).
      "01111111111111111111111111111111"};
  for (const auto optimization : {
           fsim::project::Optimization::o0,
           fsim::project::Optimization::o2}) {
    const auto config = make_config(
        directory.path, source, "float_app", optimization);
    verify_projection(config);
    verify_runs(config, names, expected);
  }

  fsim::diagnostic::Engine diagnostics;
  const auto invalid_project = fsim::app::build_project(
      make_config(
          directory.path, invalid, "float_invalid",
          fsim::project::Optimization::o0),
      diagnostics);
  assert(!invalid_project);
  // A dynamic to_float operand lowers (no FSIM-ELAB-VHFLT-001); a
  // float(8 downto -23) result into a float(5 downto -10) target is a
  // length mismatch (IEEE 1076-2019 10.6.2.1, 14.7.3.4), never resized.
  for (const std::string_view code : {"FSIM-ELAB-VHARRAY-006"}) {
    assert(std::ranges::any_of(
        diagnostics.diagnostics(),
        [&](const fsim::diagnostic::Diagnostic& diagnostic) {
          return diagnostic.code == code;
        }));
  }
  return 0;
}
