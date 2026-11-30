-- fsim: top=vhdl_null_slice_dynamic_target_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.5, 10.5.2.1, 10.6.2.1: a slice whose bounds differ by a
-- constant that makes it null (`x(m to m - 1)`) is a null slice whatever
-- the run-time value of m; a null value ("") assigned to it, by a variable
-- or a signal assignment, matches its length and changes nothing. fsim used
-- to reject both assignments (FSIM-ELAB-HIR-001). Vivado xsim 2025.2.1
-- leaves x = "1011", s = "1011" and st = "abc".
entity vhdl_null_slice_dynamic_target_20261128 is
end entity;
architecture sim of vhdl_null_slice_dynamic_target_20261128 is
  signal s : bit_vector(0 to 3) := "1011";
  signal n : integer := 2;
begin
  process
    variable x : bit_vector(0 to 3) := "1011";
    variable m : integer := 1;
    variable st : string(1 to 3) := "abc";
  begin
    x(m to m - 1) := "";
    st(m + 1 to m) := "";
    s(n to n - 1) <= "";
    wait for 1 ns;
    report "x=" & to_string(x) & " st=" & st & " s=" & to_string(s);
    assert x = "1011" report "FAIL: variable null slice" severity failure;
    assert st = "abc" report "FAIL: string null slice" severity failure;
    assert s = "1011" report "FAIL: signal null slice" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
