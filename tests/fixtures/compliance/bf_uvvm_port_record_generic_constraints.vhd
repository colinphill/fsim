-- fsim: top=bf_uvvm_port_record_generic_constraints(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A port of a record type with unconstrained array elements, constrained in
-- the port declaration by the entity's generics, associated element by
-- element (IEEE 1076-2008 6.5.6.3, 6.5.7.1): the element constraints are
-- those the instance's generic map gives (6.5.6.2, 14.3.2), not the
-- generics' defaults. UVVM sbi_vvc: sbi_vvc_master_if : inout
-- t_sbi_if(addr(GC_ADDR_WIDTH - 1 downto 0), ...) := init_sbi_if_signals(..),
-- mapped as sbi_vvc_master_if.addr => addr, ... with GC_ADDR_WIDTH => 3.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_uvvm_port_record_generic_constraints_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
    rdata : std_logic_vector;
  end record;
  function init_if(aw, dw : natural) return t_if;
end package;
package body bf_uvvm_port_record_generic_constraints_pkg is
  function init_if(aw, dw : natural) return t_if is
    variable r : t_if(addr(aw - 1 downto 0), wdata(dw - 1 downto 0),
                      rdata(dw - 1 downto 0));
  begin
    r.cs := '0';
    r.addr := (others => '0');
    r.wdata := (others => '0');
    r.rdata := (others => 'Z');
    return r;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_port_record_generic_constraints_pkg.all;
entity bf_uvvm_port_record_generic_constraints_vvc is
  generic (AW : natural := 8; DW : natural := 32);
  port (clk : in std_logic;
        m : inout t_if(addr(AW - 1 downto 0), wdata(DW - 1 downto 0),
                       rdata(DW - 1 downto 0)) := init_if(AW, DW));
end entity;
architecture a of bf_uvvm_port_record_generic_constraints_vvc is
begin
  process
  begin
    assert m.addr'length = AW and m.wdata'length = DW and m.rdata'length = DW
      report "FAIL lengths" severity failure;
    m <= init_if(AW, DW);
    wait for 1 ns;
    m.cs <= '1';
    m.addr <= "101";
    m.wdata <= "1" & x"5A";
    wait for 1 ns;
    assert m.rdata = "0" & x"C3"
      report "FAIL rdata " & to_string(m.rdata) severity failure;
    wait;
  end process;
end architecture;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_uvvm_port_record_generic_constraints is
end entity;
architecture t of bf_uvvm_port_record_generic_constraints is
  signal clk, cs : std_logic;
  signal addr : unsigned(2 downto 0);
  signal wdata, rdata : std_logic_vector(8 downto 0);
begin
  u : entity work.bf_uvvm_port_record_generic_constraints_vvc
    generic map (AW => 3, DW => 9)
    port map (clk => clk, m.cs => cs, m.addr => addr, m.wdata => wdata,
              m.rdata => rdata);
  rdata <= "0" & x"C3";
  process
  begin
    wait for 3 ns;
    assert cs = '1' and addr = "101" and wdata = "101011010"
      report "FAIL actuals cs=" & to_string(cs) & " addr=" & to_string(addr)
        & " wdata=" & to_string(wdata) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
