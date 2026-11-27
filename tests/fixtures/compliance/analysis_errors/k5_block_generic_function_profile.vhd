-- fsim-expect: FSIM-VHDL-INST-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.2: the actual of a formal generic subprogram
-- denotes a subprogram whose profile conforms to the formal's; WRONG
-- takes and returns BIT, the formal INTEGER.
entity k5_block_generic_function_profile is
end entity;
architecture rtl of k5_block_generic_function_profile is
  function wrong(x : bit) return bit is
  begin
    return x;
  end function;
begin
  blk: block is
    generic (function f(x : integer) return integer);
    generic map (f => wrong);
  begin
  end block blk;
end architecture;
