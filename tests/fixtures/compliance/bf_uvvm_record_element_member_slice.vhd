-- fsim: top=bf_uvvm_record_element_member_slice(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of an element of a record that is itself an element of an array
-- (`v(i).proc_call(1 to n)`, IEEE 1076-2008 8.3, 8.5) as an assignment
-- target: its index range is the record element's (5.3.2.2), with static or
-- run-time bounds and a static or run-time index. UVVM func_cov_pkg
-- create_bin_single: v_ret(0).proc_call(1 to C_PROC_CALL_NORMALISED'length)
-- := C_PROC_CALL_NORMALISED.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_record_element_member_slice_pkg is
  constant C_MAX : natural := 12;
  type t_bin is record
    num : natural;
    proc_call : string(1 to C_MAX);
  end record;
  type t_bin_array is array (natural range <>) of t_bin;
  function mk(s : string) return t_bin_array;
end package;
package body bf_uvvm_record_element_member_slice_pkg is
  function mk(s : string) return t_bin_array is
    constant C_N : string(1 to s'length) := s;
    variable v : t_bin_array(0 to 0);
  begin
    v(0).num := 1;
    v(0).proc_call := (others => '.');
    if C_N'length > C_MAX then
      v(0).proc_call := C_N(1 to C_MAX - 3) & "...";
    else
      v(0).proc_call(1 to C_N'length) := C_N;
    end if;
    return v;
  end function;
end package body;
use work.bf_uvvm_record_element_member_slice_pkg.all;
entity bf_uvvm_record_element_member_slice is
end entity;
architecture t of bf_uvvm_record_element_member_slice is
begin
  process
    variable r : t_bin_array(0 to 0);
    variable v : t_bin_array(0 to 2);
    variable n : natural := 3;
    variable i : natural := 1;
  begin
    r := mk("abc");
    assert r(0).proc_call = "abc........."
      report "FAIL short " & r(0).proc_call severity failure;
    r := mk("abcdefghijklmnop");
    assert r(0).proc_call = "abcdefghi..."
      report "FAIL long " & r(0).proc_call severity failure;
    for k in v'range loop
      v(k).proc_call := (others => '.');
    end loop;
    v(0).proc_call(1 to 3) := "abc";
    v(0).proc_call(5 to n + 4) := "xyz";
    v(i).proc_call(2 to 4) := "def";
    v(i + 1).proc_call(n to n + 2) := "ghi";
    assert v(0).proc_call = "abc.xyz....."
      report "FAIL v0 " & v(0).proc_call severity failure;
    assert v(1).proc_call = ".def........"
      report "FAIL v1 " & v(1).proc_call severity failure;
    assert v(2).proc_call = "..ghi......."
      report "FAIL v2 " & v(2).proc_call severity failure;
    assert v(1).proc_call(2 to 4) = "def" and v(i).proc_call(n - 1 to n + 1) = "def"
      report "FAIL read" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
