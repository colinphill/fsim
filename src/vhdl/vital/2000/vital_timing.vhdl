-- SPDX-License-Identifier: Apache-2.0
--
-- Declarations of package IEEE.VITAL_Timing (IEEE Std 1076.4-2000, clause 13.1),
-- written by fsim from the standard's interface specification. fsim compiles
-- only these declarations; the subprograms are implemented natively by fsim
-- (the standard's package body is the formal definition of their semantics).

library IEEE;
use IEEE.Std_Logic_1164.all;

package VITAL_Timing is

  type VitalTransitionType is (tr01, tr10, tr0z, trz1, tr1z, trz0,
                               tr0X, trx1, tr1x, trx0, trxz, trzx);

  subtype VitalDelayType is time;
  type VitalDelayType01   is array (VitalTransitionType range tr01 to tr10) of time;
  type VitalDelayType01Z  is array (VitalTransitionType range tr01 to trz0) of time;
  type VitalDelayType01ZX is array (VitalTransitionType range tr01 to trzx) of time;

  type VitalDelayArrayType     is array (natural range <>) of VitalDelayType;
  type VitalDelayArrayType01   is array (natural range <>) of VitalDelayType01;
  type VitalDelayArrayType01Z  is array (natural range <>) of VitalDelayType01Z;
  type VitalDelayArrayType01ZX is array (natural range <>) of VitalDelayType01ZX;

  constant VitalZeroDelay     : VitalDelayType     := 0 ns;
  constant VitalZeroDelay01   : VitalDelayType01   := (0 ns, 0 ns);
  constant VitalZeroDelay01Z  : VitalDelayType01Z  := (others => 0 ns);
  constant VitalZeroDelay01ZX : VitalDelayType01ZX := (others => 0 ns);

  attribute VITAL_Level0 : boolean;
  attribute VITAL_Level1 : boolean;

  subtype std_logic_vector2 is std_logic_vector(1 downto 0);
  subtype std_logic_vector3 is std_logic_vector(2 downto 0);
  subtype std_logic_vector4 is std_logic_vector(3 downto 0);
  subtype std_logic_vector8 is std_logic_vector(7 downto 0);

  type VitalOutputMapType  is array (std_ulogic) of std_ulogic;
  type VitalResultMapType  is array (UX01) of std_ulogic;
  type VitalResultZMapType is array (UX01Z) of std_ulogic;

  constant VitalDefaultOutputMap  : VitalOutputMapType := "UX01ZWLH-";
  constant VitalDefaultResultMap  : VitalResultMapType := ('U', 'X', '0', '1');
  constant VitalDefaultResultZMap : VitalResultZMapType := ('U', 'X', '0', '1', 'Z');

  type VitalTimeArrayT   is array (integer range <>) of time;
  type VitalTimeArrayPT  is access VitalTimeArrayT;
  type VitalBoolArrayT   is array (integer range <>) of boolean;
  type VitalBoolArrayPT  is access VitalBoolArrayT;
  type VitalLogicArrayPT is access std_logic_vector;

  type VitalTimingDataType is record
    NotFirstFlag : boolean;
    RefLast      : X01;
    RefTime      : time;
    HoldEn       : boolean;
    TestLast     : std_ulogic;
    TestTime     : time;
    SetupEn      : boolean;
    TestLastA    : VitalLogicArrayPT;
    TestTimeA    : VitalTimeArrayPT;
    HoldEnA      : VitalBoolArrayPT;
    SetupEnA     : VitalBoolArrayPT;
  end record;

  function VitalTimingDataInit return VitalTimingDataType;

  type VitalPeriodDataType is record
    Last         : X01;
    Rise         : time;
    Fall         : time;
    NotFirstFlag : boolean;
  end record;

  constant VitalPeriodDataInit : VitalPeriodDataType := ('X', 0 ns, 0 ns, false);

  type VitalGlitchKindType is (OnEvent, OnDetect, VitalInertial, VitalTransport);

  type VitalGlitchDataType is record
    SchedTime  : time;
    GlitchTime : time;
    SchedValue : std_ulogic;
    LastValue  : std_ulogic;
  end record;

  type VitalGlitchDataArrayType is array (natural range <>) of VitalGlitchDataType;

  type VitalPathType is record
    InputChangeTime : time;
    PathDelay       : VitalDelayType;
    PathCondition   : boolean;
  end record;

  type VitalPath01Type is record
    InputChangeTime : time;
    PathDelay       : VitalDelayType01;
    PathCondition   : boolean;
  end record;

  type VitalPath01ZType is record
    InputChangeTime : time;
    PathDelay       : VitalDelayType01Z;
    PathCondition   : boolean;
  end record;

  type VitalPathArrayType    is array (natural range <>) of VitalPathType;
  type VitalPathArray01Type  is array (natural range <>) of VitalPath01Type;
  type VitalPathArray01ZType is array (natural range <>) of VitalPath01ZType;

  type VitalTableSymbolType is (
    '/', '\', 'P', 'N', 'r', 'f', 'p', 'n', 'R', 'F', '^', 'v',
    'E', 'A', 'D', '*', 'X', '0', '1', '-', 'B', 'Z', 'S');

  subtype VitalEdgeSymbolType is VitalTableSymbolType range '/' to '*';

  type VitalSkewExpectedType is (none, s1r, s1f, s2r, s2f);

  type VitalSkewDataType is record
    ExpectedType : VitalSkewExpectedType;
    Signal1Old1  : time;
    Signal2Old1  : time;
    Signal1Old2  : time;
    Signal2Old2  : time;
  end record;

  constant VitalSkewDataInit : VitalSkewDataType := (none, 0 ns, 0 ns, 0 ns, 0 ns);

  function VitalExtendToFillDelay (
    constant Delay : in VitalDelayType
  ) return VitalDelayType01Z;

  function VitalExtendToFillDelay (
    constant Delay : in VitalDelayType01
  ) return VitalDelayType01Z;

  function VitalExtendToFillDelay (
    constant Delay : in VitalDelayType01Z
  ) return VitalDelayType01Z;

  function VitalCalcDelay (
    constant NewVal : in std_ulogic := 'X';
    constant OldVal : in std_ulogic := 'X';
    constant Delay  : in VitalDelayType
  ) return time;

  function VitalCalcDelay (
    constant NewVal : in std_ulogic := 'X';
    constant OldVal : in std_ulogic := 'X';
    constant Delay  : in VitalDelayType01
  ) return time;

  function VitalCalcDelay (
    constant NewVal : in std_ulogic := 'X';
    constant OldVal : in std_ulogic := 'X';
    constant Delay  : in VitalDelayType01Z
  ) return time;

  procedure VitalPathDelay (
    signal   OutSignal          : out   std_logic;
    variable GlitchData         : inout VitalGlitchDataType;
    constant OutSignalName      : in    string;
    constant OutTemp            : in    std_logic;
    constant Paths              : in    VitalPathArrayType;
    constant DefaultDelay       : in    VitalDelayType      := VitalZeroDelay;
    constant Mode               : in    VitalGlitchKindType := OnEvent;
    constant XOn                : in    boolean             := true;
    constant MsgOn              : in    boolean             := true;
    constant MsgSeverity        : in    severity_level      := warning;
    constant NegPreemptOn       : in    boolean             := false;
    constant IgnoreDefaultDelay : in    boolean             := false
  );

  procedure VitalPathDelay01 (
    signal   OutSignal          : out   std_logic;
    variable GlitchData         : inout VitalGlitchDataType;
    constant OutSignalName      : in    string;
    constant OutTemp            : in    std_logic;
    constant Paths              : in    VitalPathArray01Type;
    constant DefaultDelay       : in    VitalDelayType01    := VitalZeroDelay01;
    constant Mode               : in    VitalGlitchKindType := OnEvent;
    constant XOn                : in    boolean             := true;
    constant MsgOn              : in    boolean             := true;
    constant MsgSeverity        : in    severity_level      := warning;
    constant NegPreemptOn       : in    boolean             := false;
    constant IgnoreDefaultDelay : in    boolean             := false;
    constant RejectFastPath     : in    boolean             := false
  );

  procedure VitalPathDelay01Z (
    signal   OutSignal          : out   std_logic;
    variable GlitchData         : inout VitalGlitchDataType;
    constant OutSignalName      : in    string;
    constant OutTemp            : in    std_logic;
    constant Paths              : in    VitalPathArray01ZType;
    constant DefaultDelay       : in    VitalDelayType01Z   := VitalZeroDelay01Z;
    constant Mode               : in    VitalGlitchKindType := OnEvent;
    constant XOn                : in    boolean             := true;
    constant MsgOn              : in    boolean             := true;
    constant MsgSeverity        : in    severity_level      := warning;
    constant OutputMap          : in    VitalOutputMapType  := VitalDefaultOutputMap;
    constant NegPreemptOn       : in    boolean             := false;
    constant IgnoreDefaultDelay : in    boolean             := false;
    constant RejectFastPath     : in    boolean             := false
  );

  procedure VitalWireDelay (
    signal   OutSig : out std_ulogic;
    signal   InSig  : in  std_ulogic;
    constant twire  : in  VitalDelayType
  );

  procedure VitalWireDelay (
    signal   OutSig : out std_ulogic;
    signal   InSig  : in  std_ulogic;
    constant twire  : in  VitalDelayType01
  );

  procedure VitalWireDelay (
    signal   OutSig : out std_ulogic;
    signal   InSig  : in  std_ulogic;
    constant twire  : in  VitalDelayType01Z
  );

  procedure VitalSignalDelay (
    signal   OutSig : out std_ulogic;
    signal   InSig  : in  std_ulogic;
    constant dly    : in  time
  );

  procedure VitalSetupHoldCheck (
    variable Violation          : out   X01;
    variable TimingData         : inout VitalTimingDataType;
    signal   TestSignal         : in    std_ulogic;
    constant TestSignalName     : in    string  := "";
    constant TestDelay          : in    time    := 0 ns;
    signal   RefSignal          : in    std_ulogic;
    constant RefSignalName      : in    string  := "";
    constant RefDelay           : in    time    := 0 ns;
    constant SetupHigh          : in    time    := 0 ns;
    constant SetupLow           : in    time    := 0 ns;
    constant HoldHigh           : in    time    := 0 ns;
    constant HoldLow            : in    time    := 0 ns;
    constant CheckEnabled       : in    boolean := true;
    constant RefTransition      : in    VitalEdgeSymbolType;
    constant HeaderMsg          : in    string  := " ";
    constant XOn                : in    boolean := true;
    constant MsgOn              : in    boolean := true;
    constant MsgSeverity        : in    severity_level := warning;
    constant EnableSetupOnTest  : in    boolean := true;
    constant EnableSetupOnRef   : in    boolean := true;
    constant EnableHoldOnRef    : in    boolean := true;
    constant EnableHoldOnTest   : in    boolean := true
  );

  procedure VitalSetupHoldCheck (
    variable Violation          : out   X01;
    variable TimingData         : inout VitalTimingDataType;
    signal   TestSignal         : in    std_logic_vector;
    constant TestSignalName     : in    string  := "";
    constant TestDelay          : in    time    := 0 ns;
    signal   RefSignal          : in    std_ulogic;
    constant RefSignalName      : in    string  := "";
    constant RefDelay           : in    time    := 0 ns;
    constant SetupHigh          : in    time    := 0 ns;
    constant SetupLow           : in    time    := 0 ns;
    constant HoldHigh           : in    time    := 0 ns;
    constant HoldLow            : in    time    := 0 ns;
    constant CheckEnabled       : in    boolean := true;
    constant RefTransition      : in    VitalEdgeSymbolType;
    constant HeaderMsg          : in    string  := " ";
    constant XOn                : in    boolean := true;
    constant MsgOn              : in    boolean := true;
    constant MsgSeverity        : in    severity_level := warning;
    constant EnableSetupOnTest  : in    boolean := true;
    constant EnableSetupOnRef   : in    boolean := true;
    constant EnableHoldOnRef    : in    boolean := true;
    constant EnableHoldOnTest   : in    boolean := true
  );

  procedure VitalRecoveryRemovalCheck (
    variable Violation          : out   X01;
    variable TimingData         : inout VitalTimingDataType;
    signal   TestSignal         : in    std_ulogic;
    constant TestSignalName     : in    string  := "";
    constant TestDelay          : in    time    := 0 ns;
    signal   RefSignal          : in    std_ulogic;
    constant RefSignalName      : in    string  := "";
    constant RefDelay           : in    time    := 0 ns;
    constant Recovery           : in    time    := 0 ns;
    constant Removal            : in    time    := 0 ns;
    constant ActiveLow          : in    boolean := true;
    constant CheckEnabled       : in    boolean := true;
    constant RefTransition      : in    VitalEdgeSymbolType;
    constant HeaderMsg          : in    string  := " ";
    constant XOn                : in    boolean := true;
    constant MsgOn              : in    boolean := true;
    constant MsgSeverity        : in    severity_level := warning;
    constant EnableRecOnTest    : in    boolean := true;
    constant EnableRecOnRef     : in    boolean := true;
    constant EnableRemOnRef     : in    boolean := true;
    constant EnableRemOnTest    : in    boolean := true
  );

  procedure VitalPeriodPulseCheck (
    variable Violation          : out   X01;
    variable PeriodData         : inout VitalPeriodDataType;
    signal   TestSignal         : in    std_ulogic;
    constant TestSignalName     : in    string  := "";
    constant TestDelay          : in    time    := 0 ns;
    constant Period             : in    time    := 0 ns;
    constant PulseWidthHigh     : in    time    := 0 ns;
    constant PulseWidthLow      : in    time    := 0 ns;
    constant CheckEnabled       : in    boolean := true;
    constant HeaderMsg          : in    string  := " ";
    constant XOn                : in    boolean := true;
    constant MsgOn              : in    boolean := true;
    constant MsgSeverity        : in    severity_level := warning
  );

  procedure VitalInPhaseSkewCheck (
    variable Violation          : out   X01;
    variable SkewData           : inout VitalSkewDataType;
    signal   Signal1            : in    std_ulogic;
    constant Signal1Name        : in    string  := "";
    constant Signal1Delay       : in    time    := 0 ns;
    signal   Signal2            : in    std_ulogic;
    constant Signal2Name        : in    string  := "";
    constant Signal2Delay       : in    time    := 0 ns;
    constant SkewS1S2RiseRise   : in    time    := time'high;
    constant SkewS2S1RiseRise   : in    time    := time'high;
    constant SkewS1S2FallFall   : in    time    := time'high;
    constant SkewS2S1FallFall   : in    time    := time'high;
    constant CheckEnabled       : in    boolean := true;
    constant XOn                : in    boolean := true;
    constant MsgOn              : in    boolean := true;
    constant MsgSeverity        : in    severity_level := warning;
    constant HeaderMsg          : in    string  := "";
    signal   Trigger            : inout std_ulogic
  );

  procedure VitalOutPhaseSkewCheck (
    variable Violation          : out   X01;
    variable SkewData           : inout VitalSkewDataType;
    signal   Signal1            : in    std_ulogic;
    constant Signal1Name        : in    string  := "";
    constant Signal1Delay       : in    time    := 0 ns;
    signal   Signal2            : in    std_ulogic;
    constant Signal2Name        : in    string  := "";
    constant Signal2Delay       : in    time    := 0 ns;
    constant SkewS1S2RiseFall   : in    time    := time'high;
    constant SkewS2S1RiseFall   : in    time    := time'high;
    constant SkewS1S2FallRise   : in    time    := time'high;
    constant SkewS2S1FallRise   : in    time    := time'high;
    constant CheckEnabled       : in    boolean := true;
    constant XOn                : in    boolean := true;
    constant MsgOn              : in    boolean := true;
    constant MsgSeverity        : in    severity_level := warning;
    constant HeaderMsg          : in    string  := "";
    signal   Trigger            : inout std_ulogic
  );

end VITAL_Timing;
