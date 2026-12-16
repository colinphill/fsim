-- fsim: top=bf_vhdl_null_range_string_signal(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 14.4.2.5: a signal of a null STRING subtype
-- (string(1 to n), generic n = 0) initialized by an OTHERS aggregate is the
-- null string.
entity bf_vhdl_null_range_string_signal is
  generic (n : natural := 0);
end entity;

architecture sim of bf_vhdl_null_range_string_signal is
  signal ss : string(1 to n) := (others => 'y');
  signal tt : string(1 to n + 2) := (others => 'z');
begin
  process
  begin
    if ss'length = 0 and ss = "" and tt = "zz" and ("[" & ss & "]") = "[]" then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;
