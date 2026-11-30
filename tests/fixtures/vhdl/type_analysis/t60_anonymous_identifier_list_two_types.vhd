-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.4.2.1, 6.5.2: an interface declaration with an
-- identifier list is a sequence of single declarations, so LEFT and RIGHT
-- each have an anonymous type of their own and "+" (5.8.5: of one integer
-- incomplete type) has no interpretation for the pair. Vivado xsim 2025.2.1
-- deviates here: it takes the identifier list as one type and accepts this
-- source at analysis (it rejects the separate declarations
-- `left : type is range <>; right : type is range <>`, VRFC 10-724).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
entity t60 is
end entity;
architecture rtl of t60 is
  function pair(left, right : type is range <>) return integer is
  begin
    return integer(left + right);
  end function;
begin
end architecture;
