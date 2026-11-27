-- fsim: top=e5_vhdl2019_time_array_ordering(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.2.3: the ordinary ordering operators are defined for any
-- scalar array type, a one-dimensional array of a scalar type: an array of
-- TIME is ordered element by element from the left. Expected values
-- derived from the LRM, not verified on a commercial simulator (Vivado
-- xsim 2025.2.1 with --2019 keeps the VHDL-2008 discrete-array rule and
-- rejects the operators, VRFC 10-724):
--   (1 ns, 2 ns) < (1 ns, 3 ns) = TRUE, <= TRUE, > FALSE, >= FALSE
--   (2 ns, 0 ns) > (1 ns, 9 ns) = TRUE
entity e5_vhdl2019_time_array_ordering is
end entity;

architecture test of e5_vhdl2019_time_array_ordering is
  type times is array (0 to 1) of time;
begin
  process
    variable x : times := (1 ns, 2 ns);
    variable y : times := (1 ns, 3 ns);
    variable z : times := (2 ns, 0 ns);
    variable w : times := (1 ns, 9 ns);
  begin
    assert x < y and x <= y and not (x > y) and not (x >= y) and z > w
      report "TIME array ordering" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
