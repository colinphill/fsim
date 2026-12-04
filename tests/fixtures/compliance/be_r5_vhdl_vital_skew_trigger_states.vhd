-- fsim: top=be_r5_vhdl_vital_skew_trigger_states(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 8.1.5: VitalInPhaseSkewCheck / VitalOutPhaseSkewCheck
-- report a skew violation when their Trigger has an event; the body
-- schedules `trigger <= TRANSPORT not (trigger) AFTER TriggerDelay`. A
-- Trigger left at 'U' stays 'U' (not 'U' = 'U'): it never has an event and
-- no violation is reported through it. A Trigger that starts at '0' toggles
-- and the violation is reported at 7 ns (Signal2 follows Signal1 3 ns
-- later, limit 2 ns). Vivado xsim 2025.2.1 and nvc 1.23.1 agree.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity be_r5_vhdl_vital_skew_trigger_states is
end entity;

architecture a of be_r5_vhdl_vital_skew_trigger_states is
  signal s1, s2, o2 : std_logic;
  signal tin, tout : std_logic;
  signal tin0, tout0 : std_logic := '0';
  signal in_u, out_u, in_0, out_0 : natural := 0;
  signal in_0_at, out_0_at : time := 0 ns;
begin
  stim : process
  begin
    s1 <= '0'; s2 <= '0'; o2 <= '1';
    wait for 5 ns; s1 <= '1';
    wait for 3 ns; s2 <= '1'; o2 <= '0';
    wait;
  end process;

  chk : process (s1, s2, o2, tin, tout, tin0, tout0)
    variable a, b, c, d : VitalSkewDataType := VitalSkewDataInit;
    variable va, vb, vc, vd : std_logic := '0';
  begin
    VitalInPhaseSkewCheck(Violation => va, SkewData => a, Signal1 => s1, Signal1Name => "s1",
      Signal2 => s2, Signal2Name => "s2", SkewS1S2RiseRise => 2 ns, SkewS2S1RiseRise => 2 ns,
      SkewS1S2FallFall => 2 ns, SkewS2S1FallFall => 2 ns, MsgOn => false, Trigger => tin);
    VitalOutPhaseSkewCheck(Violation => vb, SkewData => b, Signal1 => s1, Signal1Name => "s1",
      Signal2 => o2, Signal2Name => "o2", SkewS1S2RiseFall => 2 ns, SkewS2S1RiseFall => 2 ns,
      SkewS1S2FallRise => 2 ns, SkewS2S1FallRise => 2 ns, MsgOn => false, Trigger => tout);
    VitalInPhaseSkewCheck(Violation => vc, SkewData => c, Signal1 => s1, Signal1Name => "s1",
      Signal2 => s2, Signal2Name => "s2", SkewS1S2RiseRise => 2 ns, SkewS2S1RiseRise => 2 ns,
      SkewS1S2FallFall => 2 ns, SkewS2S1FallFall => 2 ns, MsgOn => false, Trigger => tin0);
    VitalOutPhaseSkewCheck(Violation => vd, SkewData => d, Signal1 => s1, Signal1Name => "s1",
      Signal2 => o2, Signal2Name => "o2", SkewS1S2RiseFall => 2 ns, SkewS2S1RiseFall => 2 ns,
      SkewS1S2FallRise => 2 ns, SkewS2S1FallRise => 2 ns, MsgOn => false, Trigger => tout0);
    if va = 'X' then in_u <= in_u + 1; end if;
    if vb = 'X' then out_u <= out_u + 1; end if;
    if vc = 'X' then in_0 <= in_0 + 1; in_0_at <= now; end if;
    if vd = 'X' then out_0 <= out_0 + 1; out_0_at <= now; end if;
  end process;

  check : process
  begin
    wait for 20 ns;
    assert in_u = 0 and out_u = 0 and tin = 'U' and tout = 'U'
      and in_0 = 1 and in_0_at = 7 ns and out_0 = 1 and out_0_at = 7 ns
      report "FAIL in_u " & integer'image(in_u) & " out_u " & integer'image(out_u)
        & " in_0 " & integer'image(in_0) & " " & time'image(in_0_at)
        & " out_0 " & integer'image(out_0) & " " & time'image(out_0_at)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
