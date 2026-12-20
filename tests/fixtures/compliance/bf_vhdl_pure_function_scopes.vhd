-- fsim: top=bf_vhdl_pure_function_scopes std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.3: a pure function may use its formals, its own variables and those of the subprograms it
-- declares, constants of any region and the bounds of any object; an impure function may use outer variables.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_pure_function_scopes is
end entity;

architecture sim of bf_vhdl_pure_function_scopes is
  constant scale : integer := 3;
  signal r : std_logic register;
  signal b : std_logic_vector(1 downto 0) bus;
  type node is record
    value : integer;
  end record;
begin
  process
    variable outer : integer := 5;
    variable bits : bit_vector(6 downto 0);
    variable entry : node := (value => 4);
    function pure_sum(n : integer; e : node) return integer is
      variable total : integer := 0;
      variable value : integer := 0;
      procedure add(k : integer) is
        variable step : integer := k * scale;
      begin
        total := total + step;
      end procedure;
      function doubled(x : integer) return integer is
        variable outer : integer := x;
      begin
        return outer * 2;
      end function;
    begin
      for i in 1 to n loop
        add(i);
      end loop;
      value := e.value;
      return doubled(total) + bits'length + b'length + value;
    end function;
    impure function next_outer return integer is
    begin
      outer := outer + 1;
      return outer;
    end function;
  begin
    r <= '1';
    b <= "10";
    wait for 1 ns;
    assert pure_sum(3, entry) = 49 report "pure " & integer'image(pure_sum(3, entry)) severity failure;
    assert next_outer = 6 and next_outer = 7 report "impure" severity failure;
    assert r = '1' and b = "10" report "guarded" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
