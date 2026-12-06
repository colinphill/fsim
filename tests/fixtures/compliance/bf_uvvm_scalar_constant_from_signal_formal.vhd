-- fsim: top=bf_uvvm_scalar_constant_from_signal_formal(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A constant's value is that of its initial value expression when the
-- declaration is elaborated (IEEE 1076-2008 6.4.2.2, 14.4.2.5): a scalar
-- constant of a subprogram initialized from a signal formal keeps the value
-- the signal had at the call, though the signal changes before the constant
-- is read. UVVM methods_pkg gen_pulse: constant C_INIT_VALUE : std_logic :=
-- target; ... target <= C_INIT_VALUE; (irqc_demo_tb's reset never ended).
-- The same for a vector constant whose index range is the formal's
-- (`std_logic_vector(target'range)`, 16.2.3): the formal's actual gives its
-- direction (4.2.2.2).
-- nvc 1.23.1 and xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
entity bf_uvvm_scalar_constant_from_signal_formal is end entity;
architecture t of bf_uvvm_scalar_constant_from_signal_formal is
  signal arst : std_logic := '0';
  signal flag : boolean := false;
  signal b : bit := '1';
  signal v : std_logic_vector(3 downto 0) := "0101";
  signal w : std_logic_vector(0 to 2) := "110";
  procedure pulse(signal target : inout std_logic; constant d : time) is
    constant C_INIT_VALUE : std_logic := target;
  begin
    target <= '1';
    wait for d;
    target <= C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
  procedure pulse(signal target : inout boolean; constant d : time) is
    constant C_INIT_VALUE : boolean := target;
  begin
    target <= not target;
    wait for d;
    target <= C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
  procedure pulse(signal target : inout bit; constant d : time) is
    constant C_INIT_VALUE : bit := not target;
  begin
    target <= '0';
    wait for d;
    target <= not C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
  procedure pulse(signal target : inout std_logic_vector; constant d : time) is
    constant C_INIT_VALUE : std_logic_vector(target'range) := target;
  begin
    target <= (target'range => '1');
    wait for d;
    target <= C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
begin
  process begin
    pulse(arst, 10 ns);
    assert arst = '0' report "FAIL std_logic " & std_logic'image(arst) severity failure;
    pulse(flag, 10 ns);
    assert not flag report "FAIL boolean" severity failure;
    pulse(b, 10 ns);
    assert b = '1' report "FAIL bit" severity failure;
    arst <= 'H';
    wait for 1 ns;
    pulse(arst, 5 ns);
    assert arst = 'H' report "FAIL std_logic H " & std_logic'image(arst) severity failure;
    pulse(v, 10 ns);
    assert v = "0101" report "FAIL vector " & to_string(v) severity failure;
    pulse(w, 10 ns);
    assert w = "110" report "FAIL ascending vector " & to_string(w) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
