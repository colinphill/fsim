-- fsim: top=k3_use_instance_subtype std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.9, 6.3, 12.4: subtype declarations of an architecture
-- constrain subtypes that use clauses make visible: those of a package
-- instance (`L.P.all`) and one of a package (`L.P.X`); each derived range
-- lies within its base subtype's.
package k3_uis_generic_pkg is
  generic (LIMIT : natural);
  subtype level_t is integer range 0 to LIMIT;
  type mode_t is (idle, run, stop);
  subtype busy_mode_t is mode_t range run to stop;
end package;

package k3_uis_pkg is new work.k3_uis_generic_pkg generic map (LIMIT => 9);

package k3_uis_plain_pkg is
  subtype byte_t is integer range 0 to 255;
end package;

use work.k3_uis_pkg.all;
use work.k3_uis_plain_pkg.byte_t;
entity k3_use_instance_subtype is
end entity;

architecture sim of k3_use_instance_subtype is
  subtype low_level_t is level_t range 0 to 4;
  subtype final_mode_t is busy_mode_t range stop to stop;
  subtype nibble_t is byte_t range 0 to 15;
  signal level : low_level_t := 4;
  signal mode : final_mode_t := stop;
  signal nibble : nibble_t := 15;
begin
  check : process
  begin
    assert level_t'high = 9
      report "FAIL: level_t'high is not the instance's LIMIT"
      severity failure;
    assert low_level_t'high = 4 and level = 4
      report "FAIL: low_level_t"
      severity failure;
    assert final_mode_t'low = stop and mode = stop
        and busy_mode_t'low = run
      report "FAIL: final_mode_t"
      severity failure;
    assert nibble_t'high = 15 and byte_t'high = 255 and nibble = 15
      report "FAIL: nibble_t"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
