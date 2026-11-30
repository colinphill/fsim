-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 5.8.5, 12.5: the formal VALUE written with an
-- unspecified type indication has an anonymous type of its own (the type
-- of the formal generic type 6.5.2 adds), not INTEGER, so a return
-- statement of an INTEGER function cannot return it. Vivado xsim 2025.2.1
-- rejects it at analysis (VRFC 10-1471; its xelab stops with SIGSEGV on
-- every subprogram with an unspecified-type parameter, so only analysis
-- results are compared).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
entity t57 is
end entity;
architecture rtl of t57 is
  function same(value : type is range <>) return integer is
  begin
    return value;
  end function;
begin
end architecture;
