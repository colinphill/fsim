-- SPDX-License-Identifier: Apache-2.0
-- Declarations of package IEEE.VITAL_Primitives (IEEE Std 1076.4-1995, clause 10.2), written by fsim from the
-- standard's interface specification. fsim compiles only these declarations; the subprograms are implemented
-- natively by fsim (the standard's package body is the formal definition of their semantics).

library IEEE;
use IEEE.std_logic_1164.all;
use IEEE.VITAL_Timing.all;

package VITAL_Primitives is

  -- Table symbol subtypes and table types
  subtype VitalTruthSymbolType is VitalTableSymbolType range 'X' to 'Z';
  subtype VitalStateSymbolType is VitalTableSymbolType range '/' to 'S';
  type VitalTruthTableType is array (Natural range <>, Natural range <>) of VitalTruthSymbolType;
  type VitalStateTableType is array (Natural range <>, Natural range <>) of VitalStateSymbolType;

  -- Default delay parameters (values given in the package body)
  constant VitalDefDelay01  : VitalDelayType01;
  constant VitalDefDelay01Z : VitalDelayType01Z;


  -- Logic primitive functions

  function VitalAND (
    constant Data : in std_logic_vector;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalOR (
    constant Data : in std_logic_vector;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXOR (
    constant Data : in std_logic_vector;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNAND (
    constant Data : in std_logic_vector;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNOR (
    constant Data : in std_logic_vector;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXNOR (
    constant Data : in std_logic_vector;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalAND2 (
    constant a, b : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalOR2 (
    constant a, b : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXOR2 (
    constant a, b : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNAND2 (
    constant a, b : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNOR2 (
    constant a, b : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXNOR2 (
    constant a, b : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalAND3 (
    constant a, b, c : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalOR3 (
    constant a, b, c : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXOR3 (
    constant a, b, c : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNAND3 (
    constant a, b, c : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNOR3 (
    constant a, b, c : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXNOR3 (
    constant a, b, c : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalAND4 (
    constant a, b, c, d : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalOR4 (
    constant a, b, c, d : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXOR4 (
    constant a, b, c, d : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNAND4 (
    constant a, b, c, d : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalNOR4 (
    constant a, b, c, d : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalXNOR4 (
    constant a, b, c, d : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalBUF (
    constant Data : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalBUFIF0 (
    constant Data, Enable : in std_ulogic;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  ) return std_ulogic;

  function VitalBUFIF1 (
    constant Data, Enable : in std_ulogic;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  ) return std_ulogic;

  function VitalIDENT (
    constant Data : in std_ulogic;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  ) return std_ulogic;

  function VitalINV (
    constant Data : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalINVIF0 (
    constant Data, Enable : in std_ulogic;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  ) return std_ulogic;

  function VitalINVIF1 (
    constant Data, Enable : in std_ulogic;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  ) return std_ulogic;

  function VitalMUX2 (
    constant Data1, Data0 : in std_ulogic;
    constant dSelect : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalMUX4 (
    constant Data : in std_logic_vector4;
    constant dSelect : in std_logic_vector2;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalMUX8 (
    constant Data : in std_logic_vector8;
    constant dSelect : in std_logic_vector3;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalMUX (
    constant Data : in std_logic_vector;
    constant dSelect : in std_logic_vector;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_ulogic;

  function VitalDECODER2 (
    constant Data : in std_ulogic;
    constant Enable : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_logic_vector2;

  function VitalDECODER4 (
    constant Data : in std_logic_vector2;
    constant Enable : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_logic_vector4;

  function VitalDECODER8 (
    constant Data : in std_logic_vector3;
    constant Enable : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_logic_vector8;

  function VitalDECODER (
    constant Data : in std_logic_vector;
    constant Enable : in std_ulogic;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  ) return std_logic_vector;

  -- Logic primitive concurrent procedures

  procedure VitalAND (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalOR (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXOR (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNAND (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNOR (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXNOR (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalAND2 (
    signal q : out std_ulogic;
    signal a, b : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalOR2 (
    signal q : out std_ulogic;
    signal a, b : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNAND2 (
    signal q : out std_ulogic;
    signal a, b : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNOR2 (
    signal q : out std_ulogic;
    signal a, b : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXOR2 (
    signal q : out std_ulogic;
    signal a, b : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXNOR2 (
    signal q : out std_ulogic;
    signal a, b : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalAND3 (
    signal q : out std_ulogic;
    signal a, b, c : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalOR3 (
    signal q : out std_ulogic;
    signal a, b, c : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNAND3 (
    signal q : out std_ulogic;
    signal a, b, c : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNOR3 (
    signal q : out std_ulogic;
    signal a, b, c : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXOR3 (
    signal q : out std_ulogic;
    signal a, b, c : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXNOR3 (
    signal q : out std_ulogic;
    signal a, b, c : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalAND4 (
    signal q : out std_ulogic;
    signal a, b, c, d : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_d_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalOR4 (
    signal q : out std_ulogic;
    signal a, b, c, d : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_d_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNAND4 (
    signal q : out std_ulogic;
    signal a, b, c, d : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_d_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalNOR4 (
    signal q : out std_ulogic;
    signal a, b, c, d : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_d_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXOR4 (
    signal q : out std_ulogic;
    signal a, b, c, d : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_d_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalXNOR4 (
    signal q : out std_ulogic;
    signal a, b, c, d : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_b_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_c_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_d_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalBUF (
    signal q : out std_ulogic;
    signal a : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalBUFIF1 (
    signal q : out std_ulogic;
    signal Data : in std_ulogic;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_enable_q : in VitalDelayType01Z := VitalDefDelay01Z;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  );

  procedure VitalBUFIF0 (
    signal q : out std_ulogic;
    signal Data : in std_ulogic;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_enable_q : in VitalDelayType01Z := VitalDefDelay01Z;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  );

  procedure VitalIDENT (
    signal q : out std_ulogic;
    signal a : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01Z := VitalDefDelay01Z;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  );

  procedure VitalINV (
    signal q : out std_ulogic;
    signal a : in std_ulogic;
    constant tpd_a_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalINVIF1 (
    signal q : out std_ulogic;
    signal Data : in std_ulogic;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_enable_q : in VitalDelayType01Z := VitalDefDelay01Z;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  );

  procedure VitalINVIF0 (
    signal q : out std_ulogic;
    signal Data : in std_ulogic;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_enable_q : in VitalDelayType01Z := VitalDefDelay01Z;
    constant ResultMap : in VitalResultZMapType := VitalDefaultResultZMap
  );

  procedure VitalMUX2 (
    signal q : out std_ulogic;
    signal d1, d0 : in std_ulogic;
    signal dSel : in std_ulogic;
    constant tpd_d1_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_d0_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_dsel_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalMUX4 (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector4;
    signal dSel : in std_logic_vector2;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant tpd_dsel_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalMUX8 (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector8;
    signal dSel : in std_logic_vector3;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant tpd_dsel_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalMUX (
    signal q : out std_ulogic;
    signal Data : in std_logic_vector;
    signal dSel : in std_logic_vector;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant tpd_dsel_q : in VitalDelayArrayType01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalDECODER2 (
    signal q : out std_logic_vector2;
    signal Data : in std_ulogic;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayType01 := VitalDefDelay01;
    constant tpd_enable_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalDECODER4 (
    signal q : out std_logic_vector4;
    signal Data : in std_logic_vector2;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant tpd_enable_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalDECODER8 (
    signal q : out std_logic_vector8;
    signal Data : in std_logic_vector3;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant tpd_enable_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  procedure VitalDECODER (
    signal q : out std_logic_vector;
    signal Data : in std_logic_vector;
    signal Enable : in std_ulogic;
    constant tpd_data_q : in VitalDelayArrayType01;
    constant tpd_enable_q : in VitalDelayType01 := VitalDefDelay01;
    constant ResultMap : in VitalResultMapType := VitalDefaultResultMap
  );

  -- Table primitives

  function VitalTruthTable (
    constant TruthTable : in VitalTruthTableType;
    constant DataIn : in std_logic_vector
  ) return std_logic_vector;

  function VitalTruthTable (
    constant TruthTable : in VitalTruthTableType;
    constant DataIn : in std_logic_vector
  ) return std_logic;

  procedure VitalTruthTable (
    signal Result : out std_logic_vector;
    constant TruthTable : in VitalTruthTableType;
    constant DataIn : in std_logic_vector
  );

  procedure VitalTruthTable (
    signal Result : out std_logic;
    constant TruthTable : in VitalTruthTableType;
    constant DataIn : in std_logic_vector
  );

  procedure VitalStateTable (
    variable Result : inout std_logic_vector;
    variable PreviousDataIn : inout std_logic_vector;
    constant StateTable : in VitalStateTableType;
    constant DataIn : in std_logic_vector;
    constant NumStates : in NATURAL
  );

  procedure VitalStateTable (
    variable Result : inout std_logic;
    variable PreviousDataIn : inout std_logic_vector;
    constant StateTable : in VitalStateTableType;
    constant DataIn : in std_logic_vector
  );

  procedure VitalStateTable (
    signal Result : inout std_logic_vector;
    constant StateTable : in VitalStateTableType;
    signal DataIn : in std_logic_vector;
    constant NumStates : in NATURAL
  );

  procedure VitalStateTable (
    signal Result : inout std_logic;
    constant StateTable : in VitalStateTableType;
    signal DataIn : in std_logic_vector
  );

  -- Resolution

  procedure VitalResolve (
    signal q : out std_ulogic;
    constant Data : in std_logic_vector
  );

end VITAL_Primitives;
