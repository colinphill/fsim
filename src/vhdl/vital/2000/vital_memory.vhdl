-- SPDX-License-Identifier: Apache-2.0
--
-- Declarations of package IEEE.VITAL_Memory (IEEE Std 1076.4-2000, clause 13.5),
-- written by fsim from the standard's interface specification. fsim compiles
-- only these declarations; the subprograms are implemented natively by fsim
-- (the standard's package body is the formal definition of their semantics).

LIBRARY IEEE;
USE     IEEE.STD_LOGIC_1164.ALL;
USE     IEEE.Vital_Timing.ALL;
USE     IEEE.Vital_Primitives.ALL;
LIBRARY STD;
USE     STD.TEXTIO.ALL;

PACKAGE Vital_Memory IS

  TYPE VitalMemoryArcType       IS (ParallelArc, CrossArc, SubwordArc);

  TYPE OutputRetainBehaviorType IS (BitCorrupt, WordCorrupt);

  TYPE VitalMemoryMsgFormatType IS (Vector, Scalar, VectorEnum);

  TYPE X01ArrayT IS ARRAY (NATURAL RANGE <> ) OF X01;

  TYPE X01ArrayPT IS ACCESS X01ArrayT;

  TYPE VitalMemoryViolationType IS ACCESS X01ArrayT;

  CONSTANT DefaultNumBitsPerSubword : INTEGER := -1;

  TYPE VitalMemoryScheduleDataType IS RECORD
    OutputData        : std_ulogic;
    NumBitsPerSubWord : INTEGER;
    ScheduleTime      : TIME;
    ScheduleValue     : std_ulogic;
    LastOutputValue   : std_ulogic;
    PropDelay         : TIME;
    OutputRetainDelay : TIME;
    InputAge          : TIME;
    END RECORD;

  TYPE VitalMemoryTimingDataType IS RECORD
    NotFirstFlag : BOOLEAN;
    RefLast      : X01;
    RefTime      : TIME;
    HoldEn       : BOOLEAN;
    TestLast     : std_ulogic;
    TestTime     : TIME;
    SetupEn      : BOOLEAN;
    TestLastA    : VitalLogicArrayPT;
    TestTimeA    : VitalTimeArrayPT;
    RefLastA     : X01ArrayPT;
    RefTimeA     : VitalTimeArrayPT;
    HoldEnA      : VitalBoolArrayPT;
    SetupEnA     : VitalBoolArrayPT;
    END RECORD;

  TYPE VitalPeriodDataArrayType IS ARRAY (NATURAL RANGE <>) OF
    VitalPeriodDataType;

  TYPE VitalMemoryScheduleDataVectorType IS ARRAY (NATURAL RANGE <> ) OF
    VitalMemoryScheduleDataType;

  TYPE VitalPortStateType IS (
    UNDEF,
    READ,
    WRITE,
    CORRUPT,
    HIGHZ
    );

  TYPE VitalPortFlagType IS RECORD
    MemoryCurrent   : VitalPortStateType;
    MemoryPrevious : VitalPortStateType;
    DataCurrent     : VitalPortStateType;
    DataPrevious    : VitalPortStateType;
    OutputDisable   : BOOLEAN;
    END RECORD;

  CONSTANT VitalDefaultPortFlag : VitalPortFlagType := (
    MemoryCurrent   => READ,
    MemoryPrevious => UNDEF,
    DataCurrent     => READ,
    DataPrevious    => UNDEF,
    OutputDisable   => FALSE
    );

  TYPE VitalPortFlagVectorType IS
    ARRAY (NATURAL RANGE <>) OF VitalPortFlagType;

  PROCEDURE VitalMemoryInitPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    VARIABLE OutputDataArray   : IN STD_LOGIC_VECTOR;
    CONSTANT NumBitsPerSubWord : IN INTEGER := DefaultNumBitsPerSubword
    );

  PROCEDURE VitalMemoryInitPathDelay (
    VARIABLE ScheduleData      : INOUT VitalMemoryScheduleDataType;
    VARIABLE OutputData        : IN STD_ULOGIC
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_ULOGIC;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTime      : INOUT Time;
    CONSTANT PathDelay            : IN VitalDelayType;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition     : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray: IN VitalBoolArrayT
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray    : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal          : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray    : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal          : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray   : IN VitalBoolArrayT
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_ULOGIC;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTime      : INOUT Time;
    CONSTANT PathDelay            : IN VitalDelayType01;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType01;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition     : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType01;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray: IN VitalBoolArrayT
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01;
    CONSTANT ArcType                          : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray               : IN VitalBoolArrayT
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_ULOGIC;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTime      : INOUT Time;
    CONSTANT PathDelay            : IN VitalDelayType01Z;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType01Z;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition     : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag : IN BOOLEAN := FALSE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType01Z;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray: IN VitalBoolArrayT;
    CONSTANT OutputRetainFlag : IN BOOLEAN := FALSE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01Z;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE;
    CONSTANT OutputRetainBehavior : IN OutputRetainBehaviorType := BitCorrupt
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01Z;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE;
    CONSTANT OutputRetainBehavior : IN OutputRetainBehaviorType := BitCorrupt
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01Z;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray   : IN VitalBoolArrayT;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE;
    CONSTANT OutputRetainBehavior : IN OutputRetainBehaviorType := BitCorrupt
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_ULOGIC;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTime      : INOUT Time;
    CONSTANT PathDelay            : IN VitalDelayType01ZX;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType01ZX;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition     : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag : IN BOOLEAN := FALSE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_ULOGIC;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTime   : INOUT Time;
    CONSTANT PathDelayArray    : IN VitalDelayArrayType01ZX;
    CONSTANT ArcType           : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray: IN VitalBoolArrayT;
    CONSTANT OutputRetainFlag : IN BOOLEAN := FALSE
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleData         : INOUT VitalMemoryScheduleDataType;
    SIGNAL   InputSignal          : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName     : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01ZX;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE;
    CONSTANT OutputRetainBehavior : IN OutputRetainBehaviorType := BitCorrupt
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01ZX;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathCondition        : IN BOOLEAN := TRUE;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE;
    CONSTANT OutputRetainBehavior : IN OutputRetainBehaviorType := BitCorrupt
    );

  PROCEDURE VitalMemoryAddPathDelay (
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType;
    SIGNAL   InputSignal       : IN STD_LOGIC_VECTOR;
    CONSTANT OutputSignalName : IN STRING := "";
    VARIABLE InputChangeTimeArray : INOUT VitalTimeArrayT;
    CONSTANT PathDelayArray       : IN VitalDelayArrayType01ZX;
    CONSTANT ArcType              : IN VitalMemoryArcType := CrossArc;
    CONSTANT PathConditionArray   : IN VitalBoolArrayT;
    CONSTANT OutputRetainFlag     : IN BOOLEAN := FALSE;
    CONSTANT OutputRetainBehavior : IN OutputRetainBehaviorType := BitCorrupt
    );

  PROCEDURE VitalMemorySchedulePathDelay (
    SIGNAL   OutSignal         : OUT std_logic_vector;
    CONSTANT OutputSignalName : IN STRING := "";
    CONSTANT PortFlag          : IN VitalPortFlagType := VitalDefaultPortFlag;
    CONSTANT OutputMap : IN VitalOutputMapType := VitalDefaultOutputMap;
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType
    );

  PROCEDURE VitalMemorySchedulePathDelay (
    SIGNAL   OutSignal         : OUT std_logic_vector;
    CONSTANT OutputSignalName : IN STRING := "";
    CONSTANT PortFlag          : IN VitalPortFlagVectorType;
    CONSTANT OutputMap : IN VitalOutputMapType := VitalDefaultOutputMap;
    VARIABLE ScheduleDataArray : INOUT VitalMemoryScheduleDataVectorType
    );

  PROCEDURE VitalMemorySchedulePathDelay (
    SIGNAL   OutSignal         : OUT std_ulogic;
    CONSTANT OutputSignalName : IN STRING := "";
    CONSTANT PortFlag          : IN VitalPortFlagType := VitalDefaultPortFlag;
    CONSTANT OutputMap : IN VitalOutputMapType := VitalDefaultOutputMap;
    VARIABLE ScheduleData      : INOUT VitalMemoryScheduleDataType
    );

  FUNCTION VitalMemoryTimingDataInit RETURN VitalMemoryTimingDataType;

  PROCEDURE VitalMemorySetupHoldCheck (
    VARIABLE Violation         : OUT    X01ArrayT;
    VARIABLE TimingData        : INOUT VitalMemoryTimingDataType;
    SIGNAL   TestSignal        : IN     std_ulogic;
    CONSTANT TestSignalName    : IN     STRING := "";
    CONSTANT TestDelay         : IN     TIME := 0 ns;
    SIGNAL   RefSignal         : IN     std_ulogic;
    CONSTANT RefSignalName     : IN     STRING := "";
    CONSTANT RefDelay          : IN     TIME := 0 ns;
    CONSTANT SetupHigh         : IN     VitalDelayType;
    CONSTANT SetupLow          : IN     VitalDelayType;
    CONSTANT HoldHigh          : IN     VitalDelayType;
    CONSTANT HoldLow           : IN     VitalDelayType;
    CONSTANT CheckEnabled      : IN     VitalBoolArrayT;
    CONSTANT RefTransition     : IN     VitalEdgeSymbolType;
    CONSTANT HeaderMsg         : IN     STRING := " ";
    CONSTANT XOn               : IN     BOOLEAN := TRUE;
    CONSTANT MsgOn             : IN     BOOLEAN := TRUE;
    CONSTANT MsgSeverity       : IN     SEVERITY_LEVEL := WARNING;
    CONSTANT EnableSetupOnTest : IN     BOOLEAN := TRUE;
    CONSTANT EnableSetupOnRef : IN      BOOLEAN := TRUE;
    CONSTANT EnableHoldOnRef   : IN     BOOLEAN := TRUE;
    CONSTANT EnableHoldOnTest : IN      BOOLEAN := TRUE
    );

  PROCEDURE VitalMemorySetupHoldCheck (
    VARIABLE Violation         : OUT    X01ArrayT;
    VARIABLE TimingData        : INOUT VitalMemoryTimingDataType;
    SIGNAL   TestSignal        : IN     std_logic_vector;
    CONSTANT TestSignalName    : IN     STRING := "";
    CONSTANT TestDelay         : IN     VitalDelayArrayType;
    SIGNAL   RefSignal         : IN     std_ulogic;
    CONSTANT RefSignalName     : IN     STRING := "";
    CONSTANT RefDelay          : IN     TIME := 0 ns;
    CONSTANT SetupHigh         : IN     VitalDelayArrayType;
    CONSTANT SetupLow          : IN     VitalDelayArrayType;
    CONSTANT HoldHigh          : IN     VitalDelayArrayType;
    CONSTANT HoldLow           : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled      : IN     BOOLEAN := TRUE;
    CONSTANT RefTransition     : IN     VitalEdgeSymbolType;
    CONSTANT HeaderMsg         : IN     STRING := " ";
    CONSTANT XOn               : IN     BOOLEAN := TRUE;
    CONSTANT MsgOn             : IN     BOOLEAN := TRUE;
    CONSTANT MsgSeverity       : IN     SEVERITY_LEVEL := WARNING;
    CONSTANT MsgFormat         : IN     VitalMemoryMsgFormatType;
    CONSTANT EnableSetupOnTest : IN     BOOLEAN := TRUE;
    CONSTANT EnableSetupOnRef : IN      BOOLEAN := TRUE;
    CONSTANT EnableHoldOnRef   : IN     BOOLEAN := TRUE;
    CONSTANT EnableHoldOnTest : IN      BOOLEAN := TRUE
    );

  PROCEDURE VitalMemorySetupHoldCheck (
    VARIABLE Violation         : OUT    X01ArrayT;
    VARIABLE TimingData        : INOUT VitalMemoryTimingDataType;
    SIGNAL   TestSignal        : IN     std_logic_vector;
    CONSTANT TestSignalName    : IN     STRING := "";
    CONSTANT TestDelay         : IN     VitalDelayArrayType;
    SIGNAL   RefSignal         : IN     std_ulogic;
    CONSTANT RefSignalName     : IN     STRING := "";
    CONSTANT RefDelay          : IN     TIME := 0 ns;
    CONSTANT SetupHigh         : IN     VitalDelayArrayType;
    CONSTANT SetupLow          : IN     VitalDelayArrayType;
    CONSTANT HoldHigh          : IN     VitalDelayArrayType;
    CONSTANT HoldLow           : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled      : IN     VitalBoolArrayT;
    CONSTANT RefTransition     : IN     VitalEdgeSymbolType;
    CONSTANT ArcType           : IN     VitalMemoryArcType := CrossArc;
    CONSTANT NumBitsPerSubWord : IN     INTEGER := 1;
    CONSTANT HeaderMsg         : IN     STRING := " ";
    CONSTANT XOn               : IN     BOOLEAN := TRUE;
    CONSTANT MsgOn             : IN     BOOLEAN := TRUE;
    CONSTANT MsgSeverity       : IN     SEVERITY_LEVEL := WARNING;
    CONSTANT MsgFormat         : IN     VitalMemoryMsgFormatType;
    CONSTANT EnableSetupOnTest : IN     BOOLEAN := TRUE;
    CONSTANT EnableSetupOnRef : IN      BOOLEAN := TRUE;
    CONSTANT EnableHoldOnRef   : IN     BOOLEAN := TRUE;
    CONSTANT EnableHoldOnTest             : IN         BOOLEAN := TRUE
    );

  PROCEDURE VitalMemorySetupHoldCheck (
    VARIABLE Violation         : OUT    X01ArrayT;
    VARIABLE TimingData        : INOUT VitalMemoryTimingDataType;
    SIGNAL   TestSignal        : IN     std_logic_vector;
    CONSTANT TestSignalName    : IN     STRING := "";
    CONSTANT TestDelay         : IN     VitalDelayArrayType;
    SIGNAL   RefSignal         : IN     std_logic_vector;
    CONSTANT RefSignalName     : IN     STRING := "";
    CONSTANT RefDelay          : IN     VitalDelayArrayType;
    CONSTANT SetupHigh         : IN     VitalDelayArrayType;
    CONSTANT SetupLow          : IN     VitalDelayArrayType;
    CONSTANT HoldHigh          : IN     VitalDelayArrayType;
    CONSTANT HoldLow           : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled      : IN     BOOLEAN := TRUE;
    CONSTANT RefTransition     : IN     VitalEdgeSymbolType;
    CONSTANT ArcType           : IN     VitalMemoryArcType := CrossArc;
    CONSTANT NumBitsPerSubWord : IN     INTEGER := 1;
    CONSTANT HeaderMsg         : IN     STRING := " ";
    CONSTANT XOn               : IN     BOOLEAN := TRUE;
    CONSTANT MsgOn             : IN     BOOLEAN := TRUE;
    CONSTANT MsgSeverity       : IN     SEVERITY_LEVEL := WARNING;
    CONSTANT MsgFormat         : IN     VitalMemoryMsgFormatType;
    CONSTANT EnableSetupOnTest : IN     BOOLEAN := TRUE;
    CONSTANT EnableSetupOnRef : IN      BOOLEAN := TRUE;
    CONSTANT EnableHoldOnRef   : IN     BOOLEAN := TRUE;
    CONSTANT EnableHoldOnTest : IN      BOOLEAN := TRUE
    );

  PROCEDURE VitalMemorySetupHoldCheck (
    VARIABLE Violation         : OUT    X01ArrayT;
    VARIABLE TimingData        : INOUT VitalMemoryTimingDataType;
    SIGNAL   TestSignal        : IN     std_logic_vector;
    CONSTANT TestSignalName    : IN     STRING := "";
    CONSTANT TestDelay         : IN     VitalDelayArrayType;
    SIGNAL   RefSignal         : IN     std_logic_vector;
    CONSTANT RefSignalName     : IN     STRING := "";
    CONSTANT RefDelay          : IN     VitalDelayArrayType;
    CONSTANT SetupHigh         : IN     VitalDelayArrayType;
    CONSTANT SetupLow          : IN     VitalDelayArrayType;
    CONSTANT HoldHigh          : IN     VitalDelayArrayType;
    CONSTANT HoldLow           : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled      : IN     VitalBoolArrayT;
    CONSTANT RefTransition     : IN     VitalEdgeSymbolType;
    CONSTANT ArcType           : IN     VitalMemoryArcType := CrossArc;
    CONSTANT NumBitsPerSubWord : IN     INTEGER := 1;
    CONSTANT HeaderMsg         : IN     STRING := " ";
    CONSTANT XOn               : IN     BOOLEAN := TRUE;
    CONSTANT MsgOn             : IN     BOOLEAN := TRUE;
    CONSTANT MsgSeverity       : IN     SEVERITY_LEVEL := WARNING;
    CONSTANT MsgFormat         : IN     VitalMemoryMsgFormatType;
    CONSTANT EnableSetupOnTest : IN     BOOLEAN := TRUE;
    CONSTANT EnableSetupOnRef : IN      BOOLEAN := TRUE;
    CONSTANT EnableHoldOnRef   : IN     BOOLEAN := TRUE;
    CONSTANT EnableHoldOnTest : IN      BOOLEAN := TRUE
    );

  PROCEDURE VitalMemorySetupHoldCheck (
    VARIABLE Violation         : OUT    X01;
    VARIABLE TimingData        : INOUT VitalMemoryTimingDataType;
    SIGNAL   TestSignal        : IN     std_logic_vector;
    CONSTANT TestSignalName    : IN     STRING := "";
    CONSTANT TestDelay         : IN     VitalDelayArrayType;
    SIGNAL   RefSignal         : IN     std_ulogic;
    CONSTANT RefSignalName     : IN     STRING := "";
    CONSTANT RefDelay          : IN     TIME := 0 ns;
    CONSTANT SetupHigh         : IN     VitalDelayArrayType;
    CONSTANT SetupLow          : IN     VitalDelayArrayType;
    CONSTANT HoldHigh          : IN     VitalDelayArrayType;
    CONSTANT HoldLow           : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled      : IN     BOOLEAN := TRUE;
    CONSTANT RefTransition     : IN     VitalEdgeSymbolType;
    CONSTANT HeaderMsg         : IN     STRING := " ";
    CONSTANT XOn               : IN     BOOLEAN := TRUE;
    CONSTANT MsgOn             : IN     BOOLEAN := TRUE;
    CONSTANT MsgSeverity       : IN     SEVERITY_LEVEL := WARNING;
    CONSTANT MsgFormat         : IN     VitalMemoryMsgFormatType;
    CONSTANT EnableSetupOnTest : IN                    BOOLEAN := TRUE;
    CONSTANT EnableSetupOnRef : IN                     BOOLEAN := TRUE;
    CONSTANT EnableHoldOnRef   : IN                    BOOLEAN := TRUE;
    CONSTANT EnableHoldOnTest : IN                     BOOLEAN := TRUE
    );

  PROCEDURE VitalMemorySetupHoldCheck (
    VARIABLE Violation         : OUT    X01;
    VARIABLE TimingData        : INOUT VitalMemoryTimingDataType;
    SIGNAL   TestSignal        : IN     std_logic_vector;
    CONSTANT TestSignalName    : IN     STRING := "";
    CONSTANT TestDelay         : IN     VitalDelayArrayType;
    SIGNAL   RefSignal         : IN     std_logic_vector;
    CONSTANT RefSignalName     : IN     STRING := "";
    CONSTANT RefDelay          : IN     VitalDelayArrayType;
    CONSTANT SetupHigh         : IN     VitalDelayArrayType;
    CONSTANT SetupLow          : IN     VitalDelayArrayType;
    CONSTANT HoldHigh          : IN     VitalDelayArrayType;
    CONSTANT HoldLow           : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled      : IN     BOOLEAN := TRUE;
    CONSTANT RefTransition     : IN     VitalEdgeSymbolType;
    CONSTANT HeaderMsg         : IN     STRING := " ";
    CONSTANT XOn               : IN     BOOLEAN := TRUE;
    CONSTANT MsgOn             : IN     BOOLEAN := TRUE;
    CONSTANT MsgSeverity       : IN     SEVERITY_LEVEL := WARNING;
    CONSTANT ArcType           : IN     VitalMemoryArcType := CrossArc;
    CONSTANT NumBitsPerSubWord : IN     INTEGER := 1;
    CONSTANT MsgFormat         : IN     VitalMemoryMsgFormatType;
    CONSTANT EnableSetupOnTest : IN     BOOLEAN := TRUE;
    CONSTANT EnableSetupOnRef : IN      BOOLEAN := TRUE;
    CONSTANT EnableHoldOnRef   : IN     BOOLEAN := TRUE;
    CONSTANT EnableHoldOnTest : IN      BOOLEAN := TRUE
    );

  PROCEDURE VitalMemoryPeriodPulseCheck (
    VARIABLE Violation      : OUT   X01ArrayT;
    VARIABLE PeriodData     : INOUT VitalPeriodDataArrayType;
    SIGNAL   TestSignal     : IN    std_logic_vector;
    CONSTANT TestSignalName : IN    STRING := "";
    CONSTANT TestDelay      : IN    VitalDelayArrayType;
    CONSTANT Period         : IN    VitalDelayArrayType;
    CONSTANT PulseWidthHigh : IN    VitalDelayArrayType;
    CONSTANT PulseWidthLow : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled   : IN    BOOLEAN := TRUE;
    CONSTANT HeaderMsg      : IN    STRING := " ";
    CONSTANT XOn            : IN    BOOLEAN := TRUE;
    CONSTANT MsgOn          : IN    BOOLEAN := TRUE;
    CONSTANT MsgSeverity    : IN    SEVERITY_LEVEL := WARNING;
    CONSTANT MsgFormat      : IN    VitalMemoryMsgFormatType
    );

  PROCEDURE VitalMemoryPeriodPulseCheck (
    VARIABLE Violation      : OUT   X01;
    VARIABLE PeriodData     : INOUT VitalPeriodDataArrayType;
    SIGNAL   TestSignal     : IN    std_logic_vector;
    CONSTANT TestSignalName : IN    STRING := "";
    CONSTANT TestDelay      : IN    VitalDelayArrayType;
    CONSTANT Period         : IN    VitalDelayArrayType;
    CONSTANT PulseWidthHigh : IN    VitalDelayArrayType;
    CONSTANT PulseWidthLow : IN     VitalDelayArrayType;
    CONSTANT CheckEnabled   : IN    BOOLEAN := TRUE;
    CONSTANT HeaderMsg      : IN    STRING := " ";
    CONSTANT XOn            : IN    BOOLEAN := TRUE;
    CONSTANT MsgOn          : IN    BOOLEAN := TRUE;
    CONSTANT MsgSeverity    : IN    SEVERITY_LEVEL := WARNING;
    CONSTANT MsgFormat      : IN    VitalMemoryMsgFormatType
    );

  TYPE MemoryWordType        IS ARRAY (NATURAL RANGE <>) OF UX01;

  TYPE MemoryWordPtr         IS ACCESS MemoryWordType;

  TYPE MemoryArrayType                 IS ARRAY (NATURAL RANGE <>) OF MemoryWordPtr;

  TYPE MemoryArrayPtrType              IS ACCESS MemoryArrayType;

  TYPE VitalMemoryArrayRecType IS
    RECORD
    NoOfWords           : POSITIVE;
    NoOfBitsPerWord     : POSITIVE;
    NoOfBitsPerSubWord : POSITIVE;
    NoOfBitsPerEnable   : POSITIVE;
    MemoryArrayPtr      : MemoryArrayPtrType;
    END RECORD;

  TYPE VitalMemoryDataType                IS ACCESS VitalMemoryArrayRecType;

  TYPE VitalTimingDataVectorType IS
    ARRAY (NATURAL RANGE <>) OF VitalTimingDataType;

  TYPE VitalMemoryViolFlagSizeType IS ARRAY (NATURAL RANGE <>) OF INTEGER;

  TYPE VitalMemorySymbolType IS (
    '/',
    '\',
    'P',
    'N',
    'r',
    'f',
    'p',
    'n',
    'R',
    'F',
    '^',
    'v',
    'E',
    'A',
    'D',
    '*',
    'X',
    '0',
    '1',
    '-',
    'B',
    'Z',
    'S',
    'g',
    'u',
    'i',
    'G',
    'U',
    'I',
    'w',
    's',
    'c',
    'l',
    'd',
    'e',
    'C',
    'L',
    'M',
    'm',
    't'
    );

  TYPE VitalMemoryTableType IS ARRAY ( NATURAL RANGE <>, NATURAL RANGE <> )
    OF VitalMemorySymbolType;

  TYPE VitalMemoryViolationSymbolType IS (
    'X',
    '0',
    '-'
    );

  TYPE VitalMemoryViolationTableType IS
    ARRAY ( NATURAL RANGE <>, NATURAL RANGE <> )
    OF VitalMemoryViolationSymbolType;

  TYPE VitalPortType IS (
    UNDEF,
    READ,
    WRITE,
    RDNWR
    );

  TYPE VitalCrossPortModeType IS (
    CpRead,
    WriteContention,
    ReadWriteContention,
    CpReadAndWriteContention,
    CpReadAndReadContention
    );

  SUBTYPE VitalAddressValueType IS INTEGER;

  TYPE VitalAddressValueVectorType IS
    ARRAY (NATURAL RANGE <>) OF VitalAddressValueType;

  FUNCTION VitalDeclareMemory (
    CONSTANT NoOfWords          : IN POSITIVE;
    CONSTANT NoOfBitsPerWord    : IN POSITIVE;
    CONSTANT NoOfBitsPerSubWord : IN POSITIVE;
    CONSTANT MemoryLoadFile     : IN string := "";
    CONSTANT BinaryLoadFile     : IN BOOLEAN := FALSE
    ) RETURN VitalMemoryDataType;

  FUNCTION VitalDeclareMemory (
    CONSTANT NoOfWords          : IN POSITIVE;
    CONSTANT NoOfBitsPerWord    : IN POSITIVE;
    CONSTANT MemoryLoadFile     : IN string := "";
    CONSTANT BinaryLoadFile     : IN BOOLEAN := FALSE
    ) RETURN VitalMemoryDataType;

  PROCEDURE VitalMemoryTable (
    VARIABLE DataOutBus     : INOUT std_logic_vector;
    VARIABLE MemoryData     : INOUT VitalMemoryDataType;
    VARIABLE PrevControls   : INOUT std_logic_vector;
    VARIABLE PrevDataInBus : INOUT std_logic_vector;
    VARIABLE PrevAddressBus : INOUT std_logic_vector;
    VARIABLE PortFlag       : INOUT VitalPortFlagVectorType;
    CONSTANT Controls       : IN std_logic_vector;
    CONSTANT DataInBus      : IN std_logic_vector;
    CONSTANT AddressBus     : IN std_logic_vector;
    VARIABLE AddressValue   : INOUT VitalAddressValueType;
    CONSTANT MemoryTable    : IN VitalMemoryTableType;
    CONSTANT PortType       : IN VitalPortType := UNDEF;
    CONSTANT PortName       : IN STRING := "";
    CONSTANT HeaderMsg      : IN STRING := "";
    CONSTANT MsgOn          : IN BOOLEAN := TRUE;
    CONSTANT MsgSeverity    : IN SEVERITY_LEVEL := WARNING
    );

  PROCEDURE VitalMemoryTable (
    VARIABLE DataOutBus     : INOUT std_logic_vector;
    VARIABLE MemoryData     : INOUT VitalMemoryDataType;
    VARIABLE PrevControls   : INOUT std_logic_vector;
    VARIABLE PrevEnableBus : INOUT std_logic_vector;
    VARIABLE PrevDataInBus : INOUT std_logic_vector;
    VARIABLE PrevAddressBus : INOUT std_logic_vector;
    VARIABLE PortFlagArray : INOUT VitalPortFlagVectorType;
    CONSTANT Controls       : IN std_logic_vector;
    CONSTANT EnableBus      : IN std_logic_vector;
    CONSTANT DataInBus      : IN std_logic_vector;
    CONSTANT AddressBus     : IN std_logic_vector;
    VARIABLE AddressValue   : INOUT VitalAddressValueType;
    CONSTANT MemoryTable    : IN VitalMemoryTableType;
    CONSTANT PortType       : IN VitalPortType := UNDEF;
    CONSTANT PortName       : IN STRING := "";
    CONSTANT HeaderMsg      : IN STRING := "";
    CONSTANT MsgOn          : IN BOOLEAN := TRUE;
    CONSTANT MsgSeverity    : IN SEVERITY_LEVEL := WARNING
    );

  PROCEDURE VitalMemoryCrossPorts (
    VARIABLE DataOutBus             : INOUT std_logic_vector;
    VARIABLE MemoryData             : INOUT VitalMemoryDataType;
    VARIABLE SamePortFlag           : INOUT VitalPortFlagVectorType;
    CONSTANT SamePortAddressValue   : IN VitalAddressValueType;
    CONSTANT CrossPortFlagArray     : IN VitalPortFlagVectorType;
    CONSTANT CrossPortAddressArray : IN VitalAddressValueVectorType;
    CONSTANT CrossPortMode          : IN VitalCrossPortModeType
    := CpReadAndWriteContention;
    CONSTANT PortName               : IN STRING := "";
    CONSTANT HeaderMsg              : IN STRING := "";
    CONSTANT MsgOn                  : IN BOOLEAN := TRUE
    ) ;

  PROCEDURE VitalMemoryCrossPorts (
    VARIABLE MemoryData             : INOUT VitalMemoryDataType;
    CONSTANT CrossPortFlagArray     : IN VitalPortFlagVectorType;
    CONSTANT CrossPortAddressArray : IN VitalAddressValueVectorType;
    CONSTANT HeaderMsg              : IN STRING := "";
    CONSTANT MsgOn                  : IN BOOLEAN := TRUE
    ) ;

  PROCEDURE VitalMemoryViolation (
    VARIABLE DataOutBus           : INOUT std_logic_vector;
    VARIABLE MemoryData           : INOUT VitalMemoryDataType;
    VARIABLE PortFlag             : INOUT VitalPortFlagVectorType;
    CONSTANT DataInBus            : IN std_logic_vector;
    CONSTANT AddressValue         : IN VitalAddressValueType;
    CONSTANT ViolationFlags       : IN std_logic_vector;
    CONSTANT ViolationFlagsArray : IN X01ArrayT;
    CONSTANT ViolationSizesArray : IN VitalMemoryViolFlagSizeType;
    CONSTANT ViolationTable       : IN VitalMemoryTableType;
    CONSTANT PortType             : IN VitalPortType;
    CONSTANT PortName             : IN STRING := "";
    CONSTANT HeaderMsg            : IN STRING := "";
    CONSTANT MsgOn                : IN BOOLEAN := TRUE;
    CONSTANT MsgSeverity          : IN SEVERITY_LEVEL := WARNING
    ) ;

  PROCEDURE VitalMemoryViolation (
    VARIABLE DataOutBus           : INOUT std_logic_vector;
    VARIABLE MemoryData           : INOUT VitalMemoryDataType;
    VARIABLE PortFlag             : INOUT VitalPortFlagVectorType;
    CONSTANT DataInBus            : IN std_logic_vector;
    CONSTANT AddressValue         : IN VitalAddressValueType;
    CONSTANT ViolationFlags       : IN std_logic_vector;
    CONSTANT ViolationTable       : IN VitalMemoryTableType;
    CONSTANT PortType             : IN VitalPortType;
    CONSTANT PortName             : IN STRING := "";
    CONSTANT HeaderMsg            : IN STRING := "";
    CONSTANT MsgOn                : IN BOOLEAN := TRUE;
    CONSTANT MsgSeverity          : IN SEVERITY_LEVEL := WARNING
    ) ;

END Vital_Memory;
    
