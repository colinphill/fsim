-- SPDX-License-Identifier: Apache-2.0
--
-- A VITAL register of two data bits with one setup/hold check per bit
-- (IEEE 1076.4-2000 8.1): each check's test signal is one element of the
-- delayed bus d_ipd and its limits are the matching element of a vector
-- timing generic (VitalDelayArrayType, 5.2.7.3.3). The header message is
-- the globally static InstancePath & "/vbit: "; MsgOn is false, so the
-- trace is the model's own reports.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity vbit is
  generic (
    tipd_d : VitalDelayArrayType01(1 downto 0) := (others => (0 ns, 0 ns));
    tipd_clk : VitalDelayType01 := (0 ns, 0 ns);
    tsetup_d_clk_noedge_posedge : VitalDelayArrayType(1 downto 0)
      := (2 ns, 1 ns);
    thold_d_clk_noedge_posedge : VitalDelayArrayType(1 downto 0)
      := (others => 0 ns);
    InstancePath : string := "u";
    TimingChecksOn : boolean := true;
    XOn : boolean := true;
    MsgOn : boolean := false);
  port (d : in std_logic_vector(1 downto 0); clk : in std_logic);
  attribute VITAL_LEVEL0 of vbit : entity is true;
end entity;

architecture vital_behavior of vbit is
  attribute VITAL_LEVEL1 of vital_behavior : architecture is true;
  signal d_ipd : std_logic_vector(1 downto 0) := (others => 'U');
  signal clk_ipd : std_logic := 'U';
begin
  WireDelay : block
  begin
    w_d : for i in 1 downto 0 generate
      w_1 : VitalWireDelay(d_ipd(i), d(i), tipd_d(i));
    end generate;
    w_2 : VitalWireDelay(clk_ipd, clk, tipd_clk);
  end block;

  VitalBehavior : process (d_ipd, clk_ipd)
    variable tviol_0, tviol_1 : std_ulogic := '0';
    variable timing_0, timing_1 : VitalTimingDataType := VitalTimingDataInit;
  begin
    if TimingChecksOn then
      VitalSetupHoldCheck(
        Violation => tviol_0, TimingData => timing_0,
        TestSignal => d_ipd(0), TestSignalName => "d(0)", TestDelay => 0 ns,
        RefSignal => clk_ipd, RefSignalName => "clk", RefDelay => 0 ns,
        SetupHigh => tsetup_d_clk_noedge_posedge(0),
        SetupLow => tsetup_d_clk_noedge_posedge(0),
        HoldHigh => thold_d_clk_noedge_posedge(0),
        HoldLow => thold_d_clk_noedge_posedge(0),
        CheckEnabled => true, RefTransition => '/',
        HeaderMsg => InstancePath & "/vbit: ", XOn => XOn, MsgOn => MsgOn,
        MsgSeverity => warning);
      VitalSetupHoldCheck(
        Violation => tviol_1, TimingData => timing_1,
        TestSignal => d_ipd(1), TestSignalName => "d(1)", TestDelay => 0 ns,
        RefSignal => clk_ipd, RefSignalName => "clk", RefDelay => 0 ns,
        SetupHigh => tsetup_d_clk_noedge_posedge(1),
        SetupLow => tsetup_d_clk_noedge_posedge(1),
        HoldHigh => thold_d_clk_noedge_posedge(1),
        HoldLow => thold_d_clk_noedge_posedge(1),
        CheckEnabled => true, RefTransition => '/',
        HeaderMsg => InstancePath & "/vbit: ", XOn => XOn, MsgOn => MsgOn,
        MsgSeverity => warning);
    end if;
    if tviol_0 = 'X' then
      report "TRACE bit 0 setup/hold violation @" & time'image(now);
    end if;
    if tviol_1 = 'X' then
      report "TRACE bit 1 setup/hold violation @" & time'image(now);
    end if;
  end process;
end architecture;

--
-- The two-bit register vbit. Its setup limits are d(1) 2 ns, d(0) 1 ns;
-- vbit_30.sdf sets d[1] to 4 ns and leaves d(0) at its default.
--   d becomes "11" at 17 ns and clk rises at 20 ns: 3 ns of setup on both
--   bits, a violation only where the limit is 4 ns (d(1) with the SDF).
--   d becomes "00" at 38.5 ns and clk rises at 40 ns: 1.5 ns of setup, a
--   violation of d(1) (2 ns, or 4 ns with the SDF), none of d(0) (1 ns).
-- Without SDF, nvc 1.23.1 and xsim 2025.2.1 report bit 1 at 40 ns only.
-- With vbit_30.sdf xsim also annotates d(0) with 4 ns; 1076.4-2000
-- 5.2.7.3.3.1 maps the SDF index c = 1 to the one generic element
-- x = g2 + abs(c - j2) = 1, so d(0) keeps 1 ns.
library ieee;
use ieee.std_logic_1164.all;

entity tb_vbit is end entity;

architecture t of tb_vbit is
  component vbit
    port (d : in std_logic_vector(1 downto 0); clk : in std_logic);
  end component;
  signal d : std_logic_vector(1 downto 0) := "00";
  signal clk : std_logic := '0';
begin
  u : vbit port map (d, clk);

  stim : process
  begin
    wait for 17 ns;
    d <= "11";        -- 17
    wait for 3 ns;
    clk <= '1';       -- 20: setup 3 ns
    wait for 10 ns;
    clk <= '0';       -- 30
    wait for 8.5 ns;
    d <= "00";        -- 38.5
    wait for 1.5 ns;
    clk <= '1';       -- 40: setup 1.5 ns
    wait;
  end process;
end architecture;
