-- fsim: top=bf_uvvm_range_attribute_slice(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- A slice whose discrete range is a range attribute (`a(r'RANGE)`,
-- `a(r'REVERSE_RANGE)`, IEEE 1076-2008 8.5): its index range and direction
-- are those of the range the attribute denotes, as a value and as a target,
-- of a variable, of a member of an array element selected by a static or a
-- run-time index, and through a STRING formal. UVVM methods_pkg
-- find_or_add_sync_flag: shared_flag_array(i).flag_name(flag_name'range).
-- nvc 1.23.1 (--relaxed, for the unprotected shared variable) and Vivado
-- xsim 2025.2.1 pass.
package bf_uvvm_range_attribute_slice_pkg is
  type t_flag is record
    flag_name : string(1 to 8);
    is_blocked : boolean;
  end record;
  type t_flags is array (natural range <>) of t_flag;
  constant C_DEF : t_flag := (flag_name => (others => NUL), is_blocked => false);
  shared variable shared_flags : t_flags(1 to 3) := (others => C_DEF);
  impure function find_or_add(name : string) return integer;
end package;
package body bf_uvvm_range_attribute_slice_pkg is
  impure function find_or_add(name : string) return integer is
    variable v_idx : integer := 0;
  begin
    for i in shared_flags'range loop
      if (shared_flags(i).flag_name = (shared_flags(i).flag_name'range => NUL)) then
        shared_flags(i).flag_name(name'range) := name;
      end if;
      if (shared_flags(i).flag_name(name'range) = name) then
        v_idx := i;
        exit;
      end if;
    end loop;
    return v_idx;
  end function;
end package body;
use work.bf_uvvm_range_attribute_slice_pkg.all;
entity bf_uvvm_range_attribute_slice is
end entity;
architecture t of bf_uvvm_range_attribute_slice is
begin
  process
    variable w : string(1 to 8) := "abcdefgh";
    variable d : bit_vector(7 downto 0) := "10110001";
    variable v : t_flags(1 to 3) := (others => C_DEF);
    variable i : natural := 2;
    constant nm : string(2 to 4) := "xyz";
    constant hi : bit_vector(7 downto 4) := "0000";
    constant lo : bit_vector(0 to 3) := "0000";
    variable a, b, c : integer;
  begin
    assert w(nm'range) = "bcd" report "FAIL read" severity failure;
    assert d(hi'range) = "1011" report "FAIL read downto" severity failure;
    assert d(lo'reverse_range) = "0001" report "FAIL reverse_range" severity failure;
    w(nm'range) := nm;
    assert w = "axyzefgh" report "FAIL write " & w severity failure;
    d(hi'range) := "0101";
    assert d = "01010001" report "FAIL write downto" severity failure;
    d(lo'reverse_range) := "1110";
    assert d = "01011110" report "FAIL write reverse_range" severity failure;
    v(2).flag_name(nm'range) := nm;
    assert v(2).flag_name(nm'range) = "xyz" report "FAIL static element" severity failure;
    v(i).flag_name(nm'range) := "pqr";
    assert v(i).flag_name(nm'range) = "pqr" report "FAIL run-time element" severity failure;
    assert v(i).flag_name(1 to 5) = NUL & "pqr" & NUL report "FAIL run-time element whole" severity failure;
    a := find_or_add("ab");
    b := find_or_add("cde");
    c := find_or_add("ab");
    assert a = 1 and b = 2 and c = 1
      report "FAIL find " & integer'image(a) & integer'image(b) & integer'image(c) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
