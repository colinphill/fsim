-- fsim: top=be_r5_vhdl_others_aggregate_large_fill(a) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 7.3.2.2, 8.5 (VHDL-93: a shared variable of any type):
-- `(others => v)` assigned to large arrays sets every element, with a
-- dynamic element value, a negative one, and
-- std_logic_vector elements of 7, 100 and 192 bits whose bits straddle
-- 64-bit words (including the weak 'W', 'L', 'H'); FMF s27kl0641 `Mem := (OTHERS =>
-- MaxData)` on 8M elements (gate BE R5). nvc 1.23.1 and Vivado xsim
-- 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_others_aggregate_large_fill is
end entity;
architecture a of be_r5_vhdl_others_aggregate_large_fill is
  type int_arr is array (0 to 4095) of integer range -1 to 300;
  type slv7_arr is array (0 to 999) of std_logic_vector(6 downto 0);
  type slv100_arr is array (0 to 299) of std_logic_vector(99 downto 0);
  type slv192_arr is array (0 to 99) of std_logic_vector(191 downto 0);
  shared variable mem : int_arr := (others => 255);
begin
  process
    variable s : slv7_arr := (others => "10Z0XLH");
    variable v : integer := 17;
    variable w100 : slv100_arr := (others => (others => 'H'));
    variable w192 : slv192_arr := (others => (others => '0'));
    variable e100 : std_logic_vector(99 downto 0);
    variable e192 : std_logic_vector(191 downto 0);
    variable bad : natural := 0;
  begin
    for i in mem'range loop
      if mem(i) /= 255 then bad := bad + 1; end if;
    end loop;
    for i in s'range loop
      if s(i) /= "10Z0XLH" then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL initial " & integer'image(bad) severity failure;
    mem(3) := 7; mem(4095) := 0; s(5) := "0000000"; s(999) := "1111111";
    wait for 1 ns;
    v := v + 283;
    mem := (others => v);
    s := (others => "1H0LZXW");
    for i in mem'range loop
      if mem(i) /= 300 then bad := bad + 1; end if;
    end loop;
    for i in s'range loop
      if s(i) /= "1H0LZXW" then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL dynamic " & integer'image(bad) severity failure;
    e100 := (99 => 'W', 50 => 'X', 0 => '1', others => 'L');
    e192 := (191 => '1', 128 => 'Z', 64 => '1', 63 => 'U', others => '0');
    w100(7) := (others => '1');
    w100 := (others => e100);
    w192 := (others => e192);
    for i in w100'range loop
      if w100(i) /= e100 then bad := bad + 1; end if;
    end loop;
    for i in w192'range loop
      if w192(i) /= e192 then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL wide " & integer'image(bad) severity failure;
    mem := (others => -1);
    for i in mem'range loop
      if mem(i) /= -1 then bad := bad + 1; end if;
    end loop;
    assert bad = 0 report "FAIL negative " & integer'image(bad) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
