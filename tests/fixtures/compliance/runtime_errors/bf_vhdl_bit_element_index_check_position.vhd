-- fsim-expect-run: top=bf_vhdl_bit_element_index_check_position std=2008
-- fsim-expect-text: bf_vhdl_bit_element_index_check_position.vhd:16:7: fatal[FSIM-RUN-CHECK]: VHDL
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: v(n) with n = 200 outside the actual's index range
-- 199 downto 5 is an error, reported as a VHDL index check at the
-- statement that reads it: a function whose unconstrained std_logic_vector
-- formal a program copy holds as a packed register (audit r25 F4: an
-- internal error with no position).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_bit_element_index_check_position is end;
architecture sim of bf_vhdl_bit_element_index_check_position is
  function nth(v : std_logic_vector; n : integer) return std_logic is
    variable r : std_logic := '0';
  begin
    for k in 1 to 2 loop
      r := v(n); -- the read
    end loop;
    return r;
  end;
begin
  process
    variable w : std_logic_vector(199 downto 5);
    variable s : std_logic;
  begin
    for i in w'range loop w(i) := std_logic'val(i mod 9); end loop;
    s := nth(w, 10); report "ok " & std_logic'image(s);
    s := nth(w, 200);
    report "unreachable " & std_logic'image(s);
    wait;
  end process;
end;
