-- fsim-expect: FSIM-VHDL-NAME-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 4.5.1: two functions immediately within the
-- declarative region of a generate statement whose parameter types have
-- the same base type (NATURAL is a subtype of INTEGER) and the same result
-- type are homographs.
entity k5_overloadable_homograph_generate is
end entity;

architecture a of k5_overloadable_homograph_generate is
begin
  g : for i in 0 to 1 generate
    function f (x : integer) return integer is
    begin
      return x;
    end function;
    function f (x : natural) return integer is
    begin
      return x + 1;
    end function;
  begin
  end generate;
end architecture;
