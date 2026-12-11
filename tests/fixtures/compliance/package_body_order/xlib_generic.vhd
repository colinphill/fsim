-- SPDX-License-Identifier: Apache-2.0
-- An uninstantiated package of library pbo_lib whose function reads a
-- declaration of its body only (IEEE 1076-2019 4.8, 4.9).
package pbo_gen is
  generic (n : natural);
  function scaled return natural;
end package;
