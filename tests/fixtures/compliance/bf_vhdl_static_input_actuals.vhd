-- fsim: top=bf_vhdl_static_input_actuals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An input port associated with a globally static expression has the expression's value from the
-- start, without an event (IEEE 1076-2008 6.5.6.3, 9.4.3).
package bf_vhdl_static_input_actuals_pkg is
  type rec is record
    a : integer;
    b : bit_vector(1 to 3);
  end record;
  type numbers is array (0 to 3) of integer;
  function bits(n : natural) return bit_vector;
  function sum(n : natural) return integer;
  function make(n : natural) return rec;
  function many(n : natural) return numbers;
end package;

package body bf_vhdl_static_input_actuals_pkg is
  function bits(n : natural) return bit_vector is
    variable result : bit_vector(n + 2 downto n) := "110";
  begin
    return result;
  end function;

  function sum(n : natural) return integer is
    variable result : integer := 0;
  begin
    for i in 1 to n loop
      result := result + i;
    end loop;
    return result;
  end function;

  function make(n : natural) return rec is
  begin
    return (a => sum(n), b => bits(n));
  end function;

  function many(n : natural) return numbers is
    variable result : numbers;
  begin
    for i in numbers'range loop
      result(i) := n + i;
    end loop;
    return result;
  end function;
end package body;

use work.bf_vhdl_static_input_actuals_pkg.all;

entity bf_vhdl_static_input_actuals_leaf is
  generic (v0 : bit_vector(1 to 3); i0, a0, m0 : integer; w0 : bit_vector(99 downto 0);
    x0 : real; t0 : time; s0 : string);
  port (v : in bit_vector(1 to 3); i : in integer; r : in rec; m : in numbers;
    w : in bit_vector(99 downto 0); x : in real; t : in time; s : in string(1 to 3));
end entity;

architecture test of bf_vhdl_static_input_actuals_leaf is
begin
  process
  begin
    assert v = v0 and i = i0 and r.a = a0 and r.b = "110" and m(3) = m0 and w = w0 and x = x0
      and t = t0 and s = s0
      report "initial values of " & integer'image(i0) severity failure;
    wait on v, i, r, m, w, x, t, s for 1 ns;
    assert now = 1 ns report "event of " & integer'image(i0) severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_static_input_actuals_pkg.all;

entity bf_vhdl_static_input_actuals is
end entity;

architecture test of bf_vhdl_static_input_actuals is
  constant wide : bit_vector(99 downto 0) := (99 => '1', 0 => '1', others => '0');
  constant record_value : rec := make(3);
  constant list : numbers := many(7);
  constant letters : string := "ab";
begin
  direct : entity work.bf_vhdl_static_input_actuals_leaf
    generic map ("110", 10, 3, 8, wide, 2.5, 3 ns, "xyz")
    port map (bits(2), sum(4), make(2), many(5), wide, 2.5, 3 ns, "xyz");

  computed : entity work.bf_vhdl_static_input_actuals_leaf
    generic map ("010", 11, 6, 10, not wide, 5.0, 6 ns, "abc")
    port map (bits(2) and "011", sum(4) + 1, record_value, list, not wide, 2.5 * 2.0, 3 ns * 2,
      letters & 'c');

  instances : for n in 1 to 3 generate
    each : entity work.bf_vhdl_static_input_actuals_leaf
      generic map (bits(2) xor bits(5), n, sum(n), n + 3, wide sll n, real(n), n * 1 ns, "xyz")
      port map (bits(2) xor bits(5), sum(n) - sum(n - 1), make(n), many(n), wide sll n,
        real(sum(n) - sum(n - 1)), n * 1 ns, "xyz");
  end generate;

  process
  begin
    wait for 2 ns;
    report "PASS";
    wait;
  end process;
end architecture;
