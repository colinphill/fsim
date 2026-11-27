-- fsim-expect: FSIM-VHDL-NAME-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 4.5.1: two functions with one profile immediately
-- within the declarative region of a process are homographs.
entity k5_overloadable_homograph_process is
end entity;

architecture a of k5_overloadable_homograph_process is
begin
  process
    function f (x : integer) return integer is
    begin
      return x;
    end function;
    function f (y : integer) return integer is
    begin
      return y;
    end function;
  begin
    wait;
  end process;
end architecture;
