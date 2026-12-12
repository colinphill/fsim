-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8h): a package whose constant the
-- calc_pkg body folds. Editing it drops the bodies that depend on it.
package dep_pkg is
  constant M : integer := 1;
end package;
