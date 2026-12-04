-- fsim: top=be_r5_vhdl_component_string_generic_default(a)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.2, 9.4.3, IEEE 1076.4-2000: a STRING generic left at
-- the component declaration's default ("*") gives the instance its index
-- range, and the VITAL HeaderMsg `InstancePath & "/DFFE"` stays a globally
-- static string (as the Altera cyclone_dffe component instances use it;
-- gate BE R5, b27 corpus regression F-BE-R5-STRING-SHAPE-ID).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
entity be_r5_string_generic_cell is
  generic (TimingChecksOn : boolean := true; InstancePath : string := "*";
           tsetup : VitalDelayType := 1 ns);
  port (d, clk : in std_ulogic; q : out std_ulogic := '0');
end entity;
architecture vital of be_r5_string_generic_cell is
begin
  process (d, clk)
    variable tviol : X01 := '0';
    variable tinfo : VitalTimingDataType;
  begin
    if TimingChecksOn then
      VitalSetupHoldCheck(
        Violation => tviol, TimingData => tinfo,
        TestSignal => d, TestSignalName => "D",
        RefSignal => clk, RefSignalName => "CLK",
        SetupHigh => tsetup, SetupLow => tsetup,
        HoldHigh => 0 ns, HoldLow => 0 ns,
        CheckEnabled => true, RefTransition => '/',
        HeaderMsg => InstancePath & "/DFFE",
        XOn => true, MsgOn => true, MsgSeverity => WARNING);
    end if;
    if rising_edge(clk) then
      q <= d;
    end if;
  end process;
end architecture;
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
entity be_r5_vhdl_component_string_generic_default is end entity;
architecture a of be_r5_vhdl_component_string_generic_default is
  component be_r5_string_generic_cell
    generic (TimingChecksOn : boolean := true; InstancePath : string := "*";
             tsetup : VitalDelayType := 1 ns);
    port (d, clk : in std_ulogic; q : out std_ulogic := '0');
  end component;
  signal d, clk, q1, q2 : std_ulogic := '0';
begin
  u1 : be_r5_string_generic_cell port map (d => d, clk => clk, q => q1);
  u2 : be_r5_string_generic_cell
    generic map (InstancePath => "top/u2")
    port map (d => d, clk => clk, q => q2);
  process
  begin
    d <= '1';
    wait for 5 ns;
    clk <= '1';
    wait for 5 ns;
    assert q1 = '1' and q2 = '1' report "q" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
