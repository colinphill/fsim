-- fsim-expect-run: top=bf_vhdl_wide_element_index_check_position std=2008
-- fsim-expect-text: bf_vhdl_wide_element_index_check_position.vhd:19:7: fatal[FSIM-RUN-CHECK]: VHDL
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: a(n) with n = 97 outside the actual's index range
-- -3 to 96 is an error, reported at the statement that reads it: a
-- package function whose unconstrained array formal of more than 64
-- integer elements a program copy holds as a packed register read by
-- element (audit r25 F3: the copy's appended check reported at the
-- function's return).
package bf_vhdl_wide_element_index_check_position_p is
  type int_arr is array (integer range <>) of integer;
  function nth(a : int_arr; n : integer) return integer;
end package;
package body bf_vhdl_wide_element_index_check_position_p is
  function nth(a : int_arr; n : integer) return integer is
    variable r : integer := 0;
  begin
    for k in 1 to 2 loop
      r := r + a(n); -- the read
    end loop;
    return r;
  end;
end package body;
use work.bf_vhdl_wide_element_index_check_position_p.all;
entity bf_vhdl_wide_element_index_check_position is end;
architecture sim of bf_vhdl_wide_element_index_check_position is
begin
  process
    variable ia : int_arr(-3 to 96);
    variable x : integer;
  begin
    for i in ia'range loop ia(i) := i; end loop;
    x := nth(ia, -3); report "ok " & integer'image(x);
    x := nth(ia, 97);
    report "unreachable " & integer'image(x);
    wait;
  end process;
end;
