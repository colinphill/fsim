-- fsim: top=e2_audit_vital_16(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 clause 13.2 (VITAL_Timing package body): VitalPathDelay (scalar VitalDelayType paths; body 9923-9962)
-- with VitalSelectPathDelay 9493-9561 and VitalGlitch 9767-9921, in the four glitch modes. Model style: one process
-- sensitive to a, OutTemp = a, one path (InputChangeTime => a'last_event, PathDelay => 4 ns, PathCondition => true),
-- DefaultDelay 9 ns. Derivation: at time 0 a'last_event is TIME'HIGH, so InputAge = TIME'HIGH > PropDelay and the default
-- delay applies (9551-9552): z = '0' at 9 ns (z is 'U' before). Later events have InputChangeTime 0: PropDelay 4 ns.
-- a: '1' at 20, '0' at 40, a 2 ns pulse '1' at 60 / '0' at 62. Expected z: 8 ns U; 10 ns 0; 23 ns 0; 25 ns 1; 43 ns 1;
-- 45 ns 0; then per mode (VitalGlitch 9767-9921) at 63 / 65 / 67 ns:
--   OnEvent  : the second event is a new glitch (SchedValue /= NewValue, GlitchTime 64 > NOW): X at GlitchTime (64) and a
--              TRANSPORT 0 at 66: 0 / X / 0
--   OnDetect : X at once, then the transported 0 at 66: X / X / 0
--   VitalTransport : both transitions are transport-delayed: the 1 appears at 64 and the 0 at 66: 0 / 1 / 0
--   VitalInertial : plain inertial assignment, the 2 ns pulse is shorter than the 4 ns delay and is rejected: 0 / 0 / 0
-- Further: IgnoreDefaultDelay (prose 4795-4797: TRUE selects TIME'HIGH; owner 11-21 over the printed body 9531-9535), a disabled path and a path whose input changed earlier (9557).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity e2_audit_vital_16 is
end entity;

architecture t of e2_audit_vital_16 is

  procedure ckx(variable o : inout boolean; got : std_logic; exp : character; tg : string) is
  begin
    if std_ulogic'image(got)(2) /= exp then
      o := false;
      assert false report "vital-pd: " & tg & " got " & std_ulogic'image(got) & " expected " & exp severity error;
    end if;
  end procedure;
  signal a_a : std_logic := '0';
  signal z_a : std_logic := 'U';
  signal ok_a : boolean := true;
  signal a_b : std_logic := '0';
  signal z_b : std_logic := 'U';
  signal ok_b : boolean := true;
  signal a_c : std_logic := '0';
  signal z_c : std_logic := 'U';
  signal ok_c : boolean := true;
  signal a_d : std_logic := '0';
  signal z_d : std_logic := 'U';
  signal ok_d : boolean := true;
  signal a_e : std_logic := '0';
  signal z_e : std_logic := 'U';
  signal ok_e : boolean := true;
  signal a_f, b_f : std_logic := '0';
  signal z_f : std_logic := 'U';
  signal ok_f : boolean := true;
begin
  a_a <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_a : process (a_a)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_a, GlitchData => gd, OutSignalName => "z", OutTemp => a_a,
      Paths => (0 => (InputChangeTime => a_a'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => OnEvent, XOn => true, MsgOn => false);
  end process;
  samp_a : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_a, 'U', "A OnEvent t=8");
    wait for 2 ns; ckx(o, z_a, '0', "A OnEvent t=10");
    wait for 13 ns; ckx(o, z_a, '0', "A OnEvent t=23");
    wait for 2 ns; ckx(o, z_a, '1', "A OnEvent t=25");
    wait for 18 ns; ckx(o, z_a, '1', "A OnEvent t=43");
    wait for 2 ns; ckx(o, z_a, '0', "A OnEvent t=45");
    wait for 18 ns; ckx(o, z_a, '0', "A OnEvent t=63");
    wait for 2 ns; ckx(o, z_a, 'X', "A OnEvent t=65");
    wait for 2 ns; ckx(o, z_a, '0', "A OnEvent t=67");
    ok_a <= o; wait;
  end process;
  a_b <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_b : process (a_b)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_b, GlitchData => gd, OutSignalName => "z", OutTemp => a_b,
      Paths => (0 => (InputChangeTime => a_b'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => OnDetect, XOn => true, MsgOn => false);
  end process;
  samp_b : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_b, 'U', "B OnDetect t=8");
    wait for 2 ns; ckx(o, z_b, '0', "B OnDetect t=10");
    wait for 13 ns; ckx(o, z_b, '0', "B OnDetect t=23");
    wait for 2 ns; ckx(o, z_b, '1', "B OnDetect t=25");
    wait for 18 ns; ckx(o, z_b, '1', "B OnDetect t=43");
    wait for 2 ns; ckx(o, z_b, '0', "B OnDetect t=45");
    wait for 18 ns; ckx(o, z_b, 'X', "B OnDetect t=63");
    wait for 2 ns; ckx(o, z_b, 'X', "B OnDetect t=65");
    wait for 2 ns; ckx(o, z_b, '0', "B OnDetect t=67");
    ok_b <= o; wait;
  end process;
  a_c <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_c : process (a_c)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_c, GlitchData => gd, OutSignalName => "z", OutTemp => a_c,
      Paths => (0 => (InputChangeTime => a_c'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => VitalTransport, XOn => true, MsgOn => false);
  end process;
  samp_c : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_c, 'U', "C VitalTransport t=8");
    wait for 2 ns; ckx(o, z_c, '0', "C VitalTransport t=10");
    wait for 13 ns; ckx(o, z_c, '0', "C VitalTransport t=23");
    wait for 2 ns; ckx(o, z_c, '1', "C VitalTransport t=25");
    wait for 18 ns; ckx(o, z_c, '1', "C VitalTransport t=43");
    wait for 2 ns; ckx(o, z_c, '0', "C VitalTransport t=45");
    wait for 18 ns; ckx(o, z_c, '0', "C VitalTransport t=63");
    wait for 2 ns; ckx(o, z_c, '1', "C VitalTransport t=65");
    wait for 2 ns; ckx(o, z_c, '0', "C VitalTransport t=67");
    ok_c <= o; wait;
  end process;
  a_d <= '1' after 20 ns, '0' after 40 ns, '1' after 60 ns, '0' after 62 ns;
  model_d : process (a_d)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_d, GlitchData => gd, OutSignalName => "z", OutTemp => a_d,
      Paths => (0 => (InputChangeTime => a_d'last_event, PathDelay => 4 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => VitalInertial, XOn => true, MsgOn => false);
  end process;
  samp_d : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_d, 'U', "D VitalInertial t=8");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=10");
    wait for 13 ns; ckx(o, z_d, '0', "D VitalInertial t=23");
    wait for 2 ns; ckx(o, z_d, '1', "D VitalInertial t=25");
    wait for 18 ns; ckx(o, z_d, '1', "D VitalInertial t=43");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=45");
    wait for 18 ns; ckx(o, z_d, '0', "D VitalInertial t=63");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=65");
    wait for 2 ns; ckx(o, z_d, '0', "D VitalInertial t=67");
    ok_d <= o; wait;
  end process;
  a_e <= '1' after 20 ns, '0' after 50 ns;
  model_e : process (a_e)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
  begin
    VitalPathDelay(OutSignal => z_e, GlitchData => gd, OutSignalName => "z", OutTemp => a_e,
      Paths => (0 => (InputChangeTime => a_e'last_event, PathDelay => 4 ns, PathCondition => false)),
      DefaultDelay => 9 ns, Mode => OnEvent, XOn => true, MsgOn => false, IgnoreDefaultDelay => true);
  end process;
  samp_e : process
    variable o : boolean := true;
  begin
    wait for 8 ns; ckx(o, z_e, 'U', "E t=8: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 2 ns; ckx(o, z_e, 'U', "E t=10: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 15 ns; ckx(o, z_e, 'U', "E t=25: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 5 ns; ckx(o, z_e, 'U', "E t=30: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 25 ns; ckx(o, z_e, 'U', "E t=55: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    wait for 10 ns; ckx(o, z_e, 'U', "E t=65: no enabled path, IgnoreDefaultDelay true -> TIME'HIGH, z never driven (prose 4795-4797; owner 11-21: printed body 9531-9534 is a misprint)");
    ok_e <= o; wait;
  end process;
  a_f <= '1' after 20 ns;
  b_f <= '1' after 30 ns;
  model_f : process (a_f, b_f)
    variable gd : VitalGlitchDataType := (0 ns, 0 ns, 'U', 'U');
    variable ot : std_logic;
  begin
    ot := a_f and b_f;
    VitalPathDelay(OutSignal => z_f, GlitchData => gd, OutSignalName => "z", OutTemp => ot,
      Paths => ((InputChangeTime => a_f'last_event, PathDelay => 6 ns, PathCondition => true),
                (InputChangeTime => b_f'last_event, PathDelay => 3 ns, PathCondition => true)),
      DefaultDelay => 9 ns, Mode => OnEvent, XOn => true, MsgOn => false);
  end process;
  samp_f : process
    variable o : boolean := true;
  begin
    wait for 10 ns; ckx(o, z_f, '0', "F t=10: initial: both InputChangeTime TIME'HIGH, default 9 ns (9551)");
    wait for 22 ns; ckx(o, z_f, '0', "F t=32: b rose at 30, ot = 1: b is the most recent input (age 0), its delay 3 ns -> 33");
    wait for 2 ns; ckx(o, z_f, '1', "F t=34: 1 after 3 ns (9520-9526, 9557)");
    ok_f <= o; wait;
  end process;
  fin : process
  begin
    wait for 1 us;
    assert ok_a and ok_b and ok_c and ok_d and ok_e and ok_f report "vital-pd: FAIL" severity error;
    if ok_a and ok_b and ok_c and ok_d and ok_e and ok_f then report "PASS"; end if;
    wait;
  end process;
end architecture;
