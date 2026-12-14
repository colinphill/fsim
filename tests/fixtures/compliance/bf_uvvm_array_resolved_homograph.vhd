-- fsim: top=bf_uvvm_array_resolved_homograph(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.6, 6.3, 16.7: a subtype resolved by a user function
-- named `resolved` over a whole array of STD_ULOGIC (`resolved word`)
-- resolves with that function, never with STD_LOGIC_1164.RESOLVED, whose
-- name is visible too but which resolves STD_ULOGIC values only. The user
-- function ANDs its drivers bit by bit: "1100" and "1010" give "1000"
-- (the STD_LOGIC table would give "1XX0").
-- No reference simulator runs it: nvc 1.23.1 stops with SIGSEGV on any
-- resolution function of a constrained STD_ULOGIC array (also renamed, also
-- declared in the architecture), and Vivado xsim 2025.2.1 does not run
-- resolution functions returning a composite (XSIM 43-3239). The expected
-- value is the function's own result for the two drivers (4.6, 14.7.3.2).
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_array_resolved_homograph_pkg is
  type word is array (3 downto 0) of std_ulogic;
  type word_vec is array (natural range <>) of word;
  function resolved(s : word_vec) return word;
  subtype rword is resolved word;
end package;

package body bf_uvvm_array_resolved_homograph_pkg is
  function resolved(s : word_vec) return word is
    variable r : word := (others => '1');
  begin
    for i in s'range loop
      for b in word'range loop
        if s(i)(b) /= '1' then
          r(b) := '0';
        end if;
      end loop;
    end loop;
    return r;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_array_resolved_homograph_pkg.all;

entity bf_uvvm_array_resolved_homograph is
end entity;

architecture test of bf_uvvm_array_resolved_homograph is
  signal s : rword;
begin
  s <= "1100";
  s <= "1010";

  process
  begin
    wait for 1 ns;
    assert s = "1000" report "FAIL s=" & to_string(std_ulogic_vector(s))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
