-- fsim: top=bf_uvvm_to_hstring_runtime_length(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- TO_HSTRING and TO_OSTRING (IEEE 1076-2008 16.7, STD_LOGIC_1164) of a
-- formal of an unconstrained array type whose actual's length is known only
-- at run time (4.2.2.2), directly and through an alias with its own index
-- range (6.6.2): the value is padded on the left to whole digits with '0'
-- ('Z' after a leftmost 'Z'; NUMERIC_STD SIGNED, 16.8.1, with its sign
-- bit); a digit of all 'Z' is 'Z', one with another metavalue 'X'. IS_X
-- of such a value is TRUE when an element is neither '0', '1', 'L' nor 'H'.
-- UVVM string_methods_pkg to_string(val, HEX / HEX_BIN_IF_INVALID):
-- alias a_val : std_logic_vector(val'length - 1 downto 0) is val;
-- to_hstring(a_val).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_uvvm_to_hstring_runtime_length_pkg is
  function hx(val : std_logic_vector) return string;
  function ox(val : std_logic_vector) return string;
  function hs(val : signed) return string;
  function os(val : signed) return string;
  function ix(val : std_logic_vector) return boolean;
end package;
package body bf_uvvm_to_hstring_runtime_length_pkg is
  function hx(val : std_logic_vector) return string is
    alias a_val : std_logic_vector(val'length - 1 downto 0) is val;
  begin
    if val'length = 0 then
      return "";
    end if;
    return to_hstring(a_val);
  end function;
  function ox(val : std_logic_vector) return string is
  begin
    return to_ostring(val);
  end function;
  function hs(val : signed) return string is
  begin
    return to_hstring(val);
  end function;
  function os(val : signed) return string is
  begin
    return to_ostring(val);
  end function;
  function ix(val : std_logic_vector) return boolean is
    alias a_val : std_logic_vector(val'length - 1 downto 0) is val;
  begin
    return is_x(a_val);
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_to_hstring_runtime_length_pkg.all;
entity bf_uvvm_to_hstring_runtime_length is end entity;
architecture a of bf_uvvm_to_hstring_runtime_length is
  signal vv : integer := 10;
  impure function mk(n : natural; x : boolean) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := '1';
    r(0) := '1';
    if x then
      r(n / 2) := 'X';
    end if;
    return r;
  end function;
  -- SIGNED 1_0101 of length n.
  impure function mks(n : natural) return signed is
    variable r : signed(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := '1';
    r(n - 3) := '1';
    r(0) := '1';
    return r;
  end function;
  -- Z_0101 of length n.
  impure function mkz(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := 'Z';
    r(n - 3) := '1';
    r(0) := '1';
    return r;
  end function;
  -- 11LH of length n.
  impure function mklh(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    r(1) := 'L';
    r(0) := 'H';
    return r;
  end function;
begin
  process
  begin
    wait for 1 ns;
    -- 10 bits 10_0000_0001: hex 201, octal 1001.
    assert hx(mk(vv, false)) = "201" report "FAIL hex " & hx(mk(vv, false)) severity failure;
    assert ox(mk(vv, false)) = "1001" report "FAIL oct " & ox(mk(vv, false)) severity failure;
    -- 10 bits with bit 5 'X': 10_00X0_0001 -> "2X1".
    assert hx(mk(vv, true)) = "2X1" report "FAIL hex X " & hx(mk(vv, true)) severity failure;
    -- 8 bits 1000_0001: 81.
    assert hx(mk(vv - 2, false)) = "81" report "FAIL hex 8 " & hx(mk(vv - 2, false)) severity failure;
    assert to_hstring(mk(vv + 2, false)) = "801" report "FAIL direct" severity failure;
    -- SIGNED 1_0101 extends its sign: 1111_0101 -> F5, 110_101 -> 65.
    assert hs(mks(vv - 5)) = "F5" report "FAIL signed hex " & hs(mks(vv - 5)) severity failure;
    assert os(mks(vv - 5)) = "65" report "FAIL signed oct " & os(mks(vv - 5)) severity failure;
    -- Z_0101 pads with 'Z': ZZZZ_0101 -> Z5; ZZ0_101 -> X5 (a digit mixing Z).
    assert hx(mkz(vv - 5)) = "Z5" report "FAIL z hex " & hx(mkz(vv - 5)) severity failure;
    assert ox(mkz(vv - 5)) = "X5" report "FAIL z oct " & ox(mkz(vv - 5)) severity failure;
    -- L and H read as 0 and 1 (To_X01Z): 11LH -> D.
    assert hx(mklh(vv - 6)) = "D" report "FAIL lh " & hx(mklh(vv - 6)) severity failure;
    assert ix(mk(vv, true)) and ix(mkz(vv - 5)) report "FAIL is_x true" severity failure;
    assert not ix(mk(vv, false)) and not ix(mklh(vv - 6))
      report "FAIL is_x false" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
