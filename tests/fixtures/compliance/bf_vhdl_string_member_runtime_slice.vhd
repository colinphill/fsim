-- fsim: top=bf_vhdl_string_member_runtime_slice(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 10.6.2.1: a slice whose bounds are known only when
-- the statement runs, of a STRING element of a record element of an array
-- variable selected by a run-time index, as an assignment target: the
-- elements of the slice's range are replaced and the others are kept. A
-- null slice is assigned a null array. Found in gate BF P2 (UVVM
-- methods_pkg pattern `flags(k).flag_name(1 to k) := ...`): the
-- assignment was rejected at elaboration.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
entity bf_vhdl_string_member_runtime_slice is
end entity;

architecture t of bf_vhdl_string_member_runtime_slice is
  type t_flag is record
    flag_name : string(1 to 8);
    n         : integer;
  end record;
  type t_flags is array (natural range <>) of t_flag;
begin
  p : process is
    variable flags : t_flags(1 to 3) := (others => ((others => NUL), 0));
    variable s     : string(1 to 3) := "xyz";
    variable k     : integer := 2;
  begin
    flags(k).flag_name(1 to k) := s(1 to k);
    assert flags(2).flag_name = "xy" & (3 to 8 => NUL)
      report "FAIL prefix slice" severity failure;
    k := 3;
    flags(k - 2).flag_name(k + 1 to k + 3) := s;
    assert flags(1).flag_name = (1 to 3 => NUL) & "xyz" & (7 to 8 => NUL)
      report "FAIL middle slice" severity failure;
    flags(k).flag_name(k + 1 to k) := "";
    assert flags(3).flag_name = (1 to 8 => NUL)
      report "FAIL null slice" severity failure;
    assert flags(2).flag_name(1 to 2) = "xy" and flags(1).n = 0
      report "FAIL other elements" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
