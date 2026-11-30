-- fsim: top=vhdl_null_slice_values(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5: a slice whose discrete range is a null range is a
-- null slice; its bounds need not belong to the index range of the prefix
-- (X(5 to 4) of an X(0 to 3)). A null slice is a value of no elements: as
-- the actual of an unconstrained formal it has LENGTH 0 (4.2.2.2), a
-- recursive call on V(V'LEFT + 1 to V'RIGHT) ends on it, and it adds no
-- element to a concatenation (9.2.5). Values from the LRM, confirmed on
-- Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_null_slice_values is
end entity;

architecture sim of vhdl_null_slice_values is
  function len(v : std_logic_vector) return natural is
  begin
    return v'length;
  end function;
  function ones(v : std_logic_vector) return natural is
  begin
    if v'length = 0 then
      return 0;
    end if;
    if v(v'left) = '1' then
      return 1 + ones(v(v'left + 1 to v'right));
    end if;
    return ones(v(v'left + 1 to v'right));
  end function;
  function total(v : integer_vector) return integer is
  begin
    if v'length = 0 then
      return 0;
    end if;
    return v(v'left) + total(v(v'left + 1 to v'right));
  end function;
begin
  process
    variable x : std_logic_vector(0 to 3) := "1011";
    variable d : std_logic_vector(7 downto 0) := "11001010";
    variable iv : integer_vector(1 to 4) := (1, 2, 3, 4);
    variable y : std_logic_vector(0 to 3);
    variable failures : natural := 0;
    procedure check(condition : boolean; what : string) is
    begin
      if not condition then
        report "FAIL " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    check(len(x(5 to 4)) = 0, "out-of-range null actual length");
    check(len(x(2 to 1)) = 0, "in-range null actual length");
    check(len(d(0 downto 1)) = 0, "descending null actual length");
    check(x(3 to 2)'length = 0, "null slice length");
    check(ones(x) = 3, "recursive ones");
    check(total(iv) = 10, "recursive total");
    check(total(iv(4 to 3)) = 0, "null actual total");
    y := x(0 to 1) & x(5 to 4) & x(2 to 3);
    check(y = "1011", "concatenation");
    x(3 to 2) := "";
    check(x = "1011", "after null assignment");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
