-- fsim: top=bf_vhdl_std_ulogic_string_ordering_forms(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Orderings of constant STD_LOGIC_VECTOR operands in forms held as strings
-- (slices whose bounds only run time gives, concatenations, unequal
-- lengths) are lexicographic by element position (U X 0 1 Z W L H -,
-- 9.2.3); MAXIMUM and MINIMUM of one STD_LOGIC_VECTOR take its greatest
-- and least element by position (5.3.2.4).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_std_ulogic_string_ordering_forms is
end entity;
architecture sim of bf_vhdl_std_ulogic_string_ordering_forms is
  function b(x : boolean) return string is
  begin
    if x then return "T"; else return "F"; end if;
  end function;
  function im(x : std_ulogic) return string is
  begin
    return std_ulogic'image(x)(2 to 2);
  end function;
  constant k4 : std_logic_vector(3 downto 0) := "0110";
  constant j4 : std_logic_vector(3 downto 0) := "0111";
  constant k5 : std_logic_vector(4 downto 0) := "00111";
  constant av : std_logic_vector(3 downto 0) := "X01Z";
  constant aw : std_logic_vector(3 downto 0) := "X01W";
  constant a3 : std_logic_vector(2 downto 0) := "X01";
  type ua is array (natural range <>) of std_ulogic;
  constant xa : ua(0 to 3) := "X01Z";
  constant xb : ua(0 to 3) := "X01W";
begin
  process
    variable p : integer := 1;
    variable vv : std_logic_vector(3 downto 0) := "X01Z";
    variable vw : std_logic_vector(2 downto 0) := "0Z1";
    variable failures : natural := 0;
    procedure check(got, want, tag : string) is
    begin
      if got /= want then
        report tag & ": got " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check(b(k4(p downto 0) < "11") & b(k4(p downto 0) < j4) & b(k4 < j4(p downto 0))
      & b(('0' & k4) < k5) & b((k4 & '1') < k5), "TFTTF", "slices and concatenations");
    check(b((av & av) < (av & aw)) & b((av & "Z") < (av & "W")) & b((a3 & 'Z') < (a3 & 'W'))
      & b((av & aw) >= (av & av)) & b(('Z' & a3) < ('W' & a3)) & b((xa & xa) < (xa & xb)),
      "TTTTTT", "concatenations with metavalues");
    check(b(av(p + 2 downto p) < aw(p + 2 downto p)) & b(av(p downto 0) < aw(p downto 0)),
      "FT", "run-time slices with metavalues");
    check(im(maximum(vv)) & im(minimum(vv)) & im(maximum(vw)) & im(minimum(vw))
      & im(maximum(std_logic_vector'("-H"))) & im(minimum(std_logic_vector'("1U"))),
      "ZXZ0-U", "maximum and minimum of one vector");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
