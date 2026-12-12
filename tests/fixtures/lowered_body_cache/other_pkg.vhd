-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8h): a package the design does not
-- use. Recompiling it keeps every cached body of the design.
package other_pkg is
  constant Z : integer := 1;
end package;
