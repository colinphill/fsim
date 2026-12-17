-- fsim: top=bf_vhdl_protected_narrow_nine_valued(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.2, 16.7: a protected object's private arrays of
-- records of 64 bits or less with std_logic fields keep all nine values of
-- each element when its methods read and write one field (fsim reads and
-- writes such fields in place; audit r23 F1 found the narrow part reads
-- losing 'U' and the weak values), next to a wider record, an array of
-- vectors and a single record.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_protected_narrow_nine_valued_pkg is
  type inner is record a : std_logic; b : natural; d : std_logic_vector(2 downto 0); end record;
  type wide is record a : std_logic; b : natural; d : std_logic_vector(39 downto 0); end record;
  type carr is array (3 downto 1) of inner;
  type warr is array (3 downto 1) of wide;
  type sarr is array (3 downto 1) of std_logic_vector(3 downto 0);
  type pt is protected
    impure function g(k : natural) return string;
    procedure set(k : natural);
  end protected;
end package;

package body bf_vhdl_protected_narrow_nine_valued_pkg is
  type pt is protected body
    variable ca : carr := (others => (a => 'U', b => 0, d => "UUU"));
    variable ci : carr;
    variable wa : warr := (others => (a => 'U', b => 0, d => (others => 'U')));
    variable sa : sarr := (others => "UUUU");
    variable r : inner := ('U', 0, "UUU");
    impure function g(k : natural) return string is
    begin
      return "narrow " & std_logic'image(ca(k).a) & integer'image(ca(k).b) & std_logic'image(ca(k).d(2))
        & " init " & std_logic'image(ci(k).a) & integer'image(ci(k).b) & std_logic'image(ci(k).d(2))
        & " wide " & std_logic'image(wa(k).a) & integer'image(wa(k).b) & std_logic'image(wa(k).d(2))
        & " slv " & std_logic'image(sa(k)(2)) & " rec " & std_logic'image(r.a) & std_logic'image(r.d(1));
    end;
    procedure set(k : natural) is
    begin
      ca(k).a := 'H'; ca(k).d(2) := 'W'; ci(k).a := 'L'; ci(k).d(2) := '-';
      wa(k).a := 'H'; wa(k).d(2) := 'Z'; sa(k)(2) := 'L'; r.a := 'W'; r.d(1) := 'U';
    end;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_protected_narrow_nine_valued_pkg.all;

entity bf_vhdl_protected_narrow_nine_valued is
end entity;

architecture sim of bf_vhdl_protected_narrow_nine_valued is
  shared variable sp : pt;
begin
  process
    constant at_start : string := "narrow 'U'0'U' init 'U'0'U' wide 'U'0'U' slv 'U' rec 'U''U'";
    constant once_set : string := "narrow 'H'0'W' init 'L'0'-' wide 'H'0'Z' slv 'L' rec 'W''U'";
  begin
    -- (Many calls, so the methods' compiled code runs too.)
    for k in 1 to 300 loop
      assert sp.g(2) = at_start report "at start: " & sp.g(2) severity failure;
    end loop;
    sp.set(2);
    for k in 1 to 300 loop
      assert sp.g(2) = once_set report "once set: " & sp.g(2) severity failure;
      sp.set(2);
    end loop;
    -- Element 1 untouched (r is one record, set above).
    assert sp.g(1) = "narrow 'U'0'U' init 'U'0'U' wide 'U'0'U' slv 'U' rec 'W''U'"
      report "untouched: " & sp.g(1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
