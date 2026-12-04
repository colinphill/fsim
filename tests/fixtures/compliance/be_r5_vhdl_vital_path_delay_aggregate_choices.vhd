-- fsim: top=be_r5_vhdl_vital_path_delay_aggregate_choices(a) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 6.4.3.2 (VitalPathDelay01Z), IEEE 1076-1993 7.3.2.1: in a
-- model that is not VITAL level 1 the path delay of a VitalPathDelay01Z call
-- is any expression of VitalDelayType01Z, here aggregates with `others` and
-- named transitions; tr01 (rise) 2 ns, tr10 (fall) 1 ns (gate BE R5).
-- nvc 1.23.1 prints PASS; Vivado xelab 2025.2.1 crashes (XSIM 43-3316 SIGSEGV)
-- on this design, as on every IEEE VITAL_Timing design of the R5 sample.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
entity be_r5_vhdl_vital_path_delay_aggregate_choices is
end entity;
architecture a of be_r5_vhdl_vital_path_delay_aggregate_choices is
  signal d, q_named, q_others : std_ulogic := '0';
begin
  named : process (d)
    variable glitch : VitalGlitchDataType;
  begin
    VitalPathDelay01Z(OutSignal => q_named, OutSignalName => "q_named",
      OutTemp => d, GlitchData => glitch, Mode => VitalTransport,
      Paths => (0 => (InputChangeTime => d'last_event,
                      PathDelay => (tr01 => 2 ns, others => 1 ns),
                      PathCondition => true)));
  end process;
  all_same : process (d)
    variable glitch : VitalGlitchDataType;
  begin
    VitalPathDelay01Z(OutSignal => q_others, OutSignalName => "q_others",
      OutTemp => d, GlitchData => glitch, Mode => VitalTransport,
      Paths => (0 => (InputChangeTime => d'last_event,
                      PathDelay => (others => 3 ns),
                      PathCondition => true)));
  end process;
  stimulus : process
  begin
    wait for 10 ns;
    d <= '1';
    wait for 1.5 ns;
    assert q_named = '0' report "FAIL rise early" severity failure;
    wait for 1 ns;
    assert q_named = '1' report "FAIL rise late" severity failure;
    assert q_others = '0' report "FAIL others early" severity failure;
    wait for 1 ns;
    assert q_others = '1' report "FAIL others late" severity failure;
    wait for 6.5 ns;
    d <= '0';
    wait for 0.5 ns;
    assert q_named = '1' report "FAIL fall early" severity failure;
    wait for 1 ns;
    assert q_named = '0' report "FAIL fall late" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
