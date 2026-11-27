-- fsim-expect: FSIM-VHDL-NAME-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 4.5.1: two subprograms immediately within the
-- declarative region of a block with the same designator and the same
-- parameter and result type profile are homographs (formal names are no
-- part of the profile).
entity k5_overloadable_homograph_block is
end entity;

architecture a of k5_overloadable_homograph_block is
begin
  b : block
    procedure p (x : integer) is
    begin
    end procedure;
    procedure p (y : integer) is
    begin
    end procedure;
  begin
  end block;
end architecture;
