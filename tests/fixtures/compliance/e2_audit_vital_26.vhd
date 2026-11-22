-- fsim: top=e2_audit_vital_26(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 13.4 concurrent VitalMUX4 with all select delays zero and
-- non-zero data delays. The printed body's misplaced ELSE (:23360-23690)
-- would leave q undriven (xsim: q stays 'U'); the owner ruled 11-21 for the
-- evident intent (docs/lrm-compliance-notes.md): the ordinary schedule model
-- with the data delays. Data "0100" with select "10" selects d(2) = '1' at
-- time 0, so q becomes '1' after the 3 ns data delay; d(2) falls at 6 ns, so
-- q becomes '0' at 9 ns.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_26 is
end entity;

architecture t of e2_audit_vital_26 is
  signal d : std_logic_vector(3 downto 0) := "UUUU";
  signal s : std_logic_vector(1 downto 0) := "UU";
  signal q : std_ulogic;
begin
  g : VitalMUX4(q, d, s,
                tpd_data_q => ((3 ns, 3 ns), (3 ns, 3 ns), (3 ns, 3 ns), (3 ns, 3 ns)),
                tpd_dsel_q => ((0 ns, 0 ns), (0 ns, 0 ns)));

  process
    variable ok : boolean := true;
    procedure chk (constant tag : in string; constant want : in std_ulogic) is
    begin
      if q /= want then
        ok := false;
        assert false report "vital-26: " & tag & " got " & std_ulogic'image(q)
          severity error;
      end if;
    end procedure;
  begin
    d <= "0100"; s <= "10";
    wait for 1 ns;  chk("q at 1 ns", 'U');
    wait for 5 ns;  chk("q at 6 ns", '1');
    d <= "0000";
    wait for 1 ns;  chk("q at 7 ns", '1');
    wait for 5 ns;  chk("q at 12 ns", '0');
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
