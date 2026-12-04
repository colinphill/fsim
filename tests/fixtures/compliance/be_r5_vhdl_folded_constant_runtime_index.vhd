-- fsim: top=be_r5_vhdl_folded_constant_runtime_index(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2, 8.4, 14.4.2.5: an architecture constant whose
-- value is a pure call folded when it is elaborated (`To_StdLogicVector(INIT)`
-- of a generic, as Xilinx simprim X_LUT4 declares INIT_reg) is read at an
-- index known only at run time (gate BE R5, b27 corpus regression
-- F-BE-R5-CONSTFOLD-INDEX). nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_folded_constant_runtime_index is
  generic (INIT : bit_vector := X"00A5");
end entity;
architecture a of be_r5_vhdl_folded_constant_runtime_index is
  function slv_to_int(slv : std_logic_vector) return integer is
    variable n : integer := 0;
  begin
    for i in slv'high downto slv'low loop
      n := n * 2;
      if slv(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;
  function int_to_slv4(n : natural) return std_logic_vector is
    variable r : std_logic_vector(3 downto 0);
    variable v : natural := n;
  begin
    for i in 0 to 3 loop
      if v mod 2 = 1 then
        r(i) := '1';
      else
        r(i) := '0';
      end if;
      v := v / 2;
    end loop;
    return r;
  end function;
  function flip(b : bit_vector) return bit_vector is
    variable r : bit_vector(b'range);
  begin
    for i in b'range loop
      r(i) := not b(i);
    end loop;
    return r;
  end function;
  constant init_reg : std_logic_vector(15 downto 0) := To_StdLogicVector(INIT);
  constant literal_reg : std_logic_vector(15 downto 0)
    := To_StdLogicVector(bit_vector'(X"3C00"));
  constant flipped : bit_vector(15 downto 0) := flip(INIT);
  signal sel : integer := 0;
begin
  process
    variable address : std_logic_vector(3 downto 0);
    variable ones : integer := 0;
  begin
    for k in 0 to 15 loop
      sel <= k;
      wait for 1 ns;
      address := int_to_slv4(k);
      -- INIT is 0 to 15: init_reg(15 downto 0) takes it by position.
      assert init_reg(sel) = To_StdULogic(INIT(15 - k))
        report "init_reg(" & integer'image(k) & ")" severity failure;
      assert init_reg(slv_to_int(address)) = init_reg(k)
        report "init_reg(slv_to_int)" severity failure;
      assert flipped(sel) = not INIT(15 - k)
        report "flipped(" & integer'image(k) & ")" severity failure;
      if literal_reg(sel) = '1' then
        ones := ones + 1;
      end if;
    end loop;
    assert ones = 4 report "literal_reg ones" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
