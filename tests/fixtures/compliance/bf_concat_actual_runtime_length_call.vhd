-- fsim: top=bf_concat_actual_runtime_length_call(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A concatenation one of whose operands is a function result of a length
-- known only at run time (IEEE 1076-2008 9.2.5, 4.2.1), as the actual of a
-- formal of an unconstrained array type (4.2.2.2, 6.5.7.1): the formal takes
-- the concatenation's index range, its left bound the index subtype's left
-- bound when the left operand is a value of the array type. Also a STRING
-- concatenation of a STRING function result, which keeps its text.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
package bf_concat_actual_runtime_length_call_pkg is
  function len(val : std_logic_vector) return natural;
  function img(val : std_logic_vector) return string;
  function ints(val : integer_vector) return natural;
  function txt(s : string) return string;
end package;
package body bf_concat_actual_runtime_length_call_pkg is
  function len(val : std_logic_vector) return natural is
  begin
    return val'length;
  end function;
  function img(val : std_logic_vector) return string is
  begin
    return to_string(val);
  end function;
  function ints(val : integer_vector) return natural is
    variable sum : natural := 0;
  begin
    for i in val'range loop
      sum := sum + val(i);
    end loop;
    return sum;
  end function;
  function txt(s : string) return string is
  begin
    return "<" & s & ">";
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_concat_actual_runtime_length_call_pkg.all;
entity bf_concat_actual_runtime_length_call is
end entity;
architecture a of bf_concat_actual_runtime_length_call is
  signal vv : integer := 8;
  impure function mk(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := '1';
    r(0) := '1';
    return r;
  end function;
  impure function mi(n : natural) return integer_vector is
    variable r : integer_vector(1 to n);
  begin
    for i in r'range loop
      r(i) := i;
    end loop;
    return r;
  end function;
  impure function ms(n : natural) return string is
    variable r : string(1 to n) := (others => 'q');
  begin
    return r;
  end function;
begin
  process
  begin
    wait for 1 ns;
    assert len(x"A" & mk(vv)) = 12 report "FAIL len left literal" severity failure;
    assert len(mk(vv) & x"A") = 12 report "FAIL len right literal" severity failure;
    assert len(mk(vv) & mk(vv - 2)) = 14 report "FAIL len two calls" severity failure;
    assert len(mk(vv) & '1') = 9 report "FAIL len element" severity failure;
    assert img("01" & mk(vv - 4)) = "011001"
      report "FAIL img " & img("01" & mk(vv - 4)) severity failure;
    assert ints(mi(vv - 5) & 10) = 16
      report "FAIL ints " & integer'image(ints(mi(vv - 5) & 10)) severity failure;
    assert txt("a" & ms(vv - 6)) = "<aqq>"
      report "FAIL txt " & txt("a" & ms(vv - 6)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
