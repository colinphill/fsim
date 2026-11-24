-- SPDX-License-Identifier: Apache-2.0
--
-- A buffer whose path-delay generic tpd_a_y is a user record of two TIME
-- values, not a VITAL delay type: it has the size of a VitalDelayType01 but an
-- SDF IOPATH for it is an error (FSIM-SDF-VITAL-003; IEEE 1076.4-2000 5.1.1,
-- 9.1: only VITAL delay types take SDF delays).
package record_delays is
  type time_pair is record
    rise : time;
    fall : time;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.record_delays.all;

entity vbuf is
  generic (tpd_a_y : time_pair := (1 ns, 2 ns));
  port (a : in std_logic; y : out std_logic);
end entity;

architecture rtl of vbuf is
begin
  y <= a after tpd_a_y.rise when a = '1' else a after tpd_a_y.fall;
end architecture;
