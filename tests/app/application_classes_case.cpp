// SPDX-License-Identifier: Apache-2.0
#include "application_test_support.hpp"

#include <iostream>

int main() {
  fsim::test::ApplicationTestFixture fixture;
  fixture.test_hir_first_class_visibility();
  // The native cache, artifact and multiple-root parts run as their own
  // CTest cases (fsim.application.classes_*).
  fixture.test_class_simulation_engines();
  std::cout << "application class integration tests passed\n";
  return 0;
}
