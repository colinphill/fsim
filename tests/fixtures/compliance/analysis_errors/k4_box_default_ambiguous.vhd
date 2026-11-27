-- fsim-expect: FSIM-VHDL-INST-004 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2, 6.5.7.2, 12.4, 12.5: the actual of a formal
-- generic subprogram denotes exactly one subprogram.
--   u_box   leaves F (`is <>`) unassociated. PA.F and PB.F are homographs
--           made potentially visible by two use clauses; being subprogram
--           declarations, neither hides the other and both are made
--           directly visible (12.4 c). Two distinct subprograms with the
--           designator F and a conforming profile are directly visible at
--           the generic association list, so the box default is ambiguous
--           (it is no choice between them: 12.5 allows one interpretation).
--   u_named associates F with the name F of the generic-mapped package
--           GP_INTEGERS (4.9): its two F, declared for T1 and T2, both take
--           INTEGER (both stay in the copy, 4.9), so the name denotes two
--           distinct subprograms that conform to the formal.
package k4_box_amb_pa is
  function f (x : integer) return integer;
end package;

package body k4_box_amb_pa is
  function f (x : integer) return integer is
  begin
    return x + 10;
  end function;
end package body;

package k4_box_amb_pb is
  function f (x : integer) return integer;
end package;

package body k4_box_amb_pb is
  function f (x : integer) return integer is
  begin
    return x + 20;
  end function;
end package body;

package k4_box_amb_gp is
  generic (type t1; type t2);
  function f (x : t1) return integer;
  function f (x : t2) return integer;
end package;

package body k4_box_amb_gp is
  function f (x : t1) return integer is
  begin
    return 1;
  end function;
  function f (x : t2) return integer is
  begin
    return 2;
  end function;
end package body;

package k4_box_amb_gp_integers is new work.k4_box_amb_gp
  generic map (t1 => integer, t2 => integer);

entity k4_box_amb_child is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_amb_child is
begin
  o <= f(1);
end architecture;

use work.k4_box_amb_pa.all;
use work.k4_box_amb_pb.all;
entity k4_box_default_ambiguous is
end entity;

architecture a of k4_box_default_ambiguous is
  signal s_box, s_named : integer;
begin
  u_box : entity work.k4_box_amb_child port map (o => s_box);
  u_named : entity work.k4_box_amb_child
    generic map (f => work.k4_box_amb_gp_integers.f)
    port map (o => s_named);
end architecture;
