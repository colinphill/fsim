-- fsim: top=k3_bind_box_added_generic std=2019 bind=k3_bind_box_added_generic.u=vhdl:work.k3_bind_box_added_generic_b(rtl)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2: a formal generic subprogram with a box default
-- (`is <>`) left unassociated denotes the subprogram with the same designator
-- and a conforming profile directly visible at the place of the generic
-- association list. The direct entity instantiation u names entity
-- k3_bind_box_added_generic_a, which has no generic clause; the project
-- binding of the workspace configuration (`fsim::bind add
-- k3_bind_box_added_generic.u -target
-- vhdl:work.k3_bind_box_added_generic_b(rtl)`), which compile reads,
-- retargets it to entity k3_bind_box_added_generic_b, whose formal generic
-- function F has a box default. Its actual is decided at the instantiation:
-- the architecture's F (x + 10), so B's output F(1) + 100 is 111 (A drives 5).
entity k3_bind_box_added_generic_a is
  port (o : out integer);
end entity;

architecture rtl of k3_bind_box_added_generic_a is
begin
  o <= 5;
end architecture;

entity k3_bind_box_added_generic_b is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k3_bind_box_added_generic_b is
begin
  o <= f(1) + 100;
end architecture;

entity k3_bind_box_added_generic is
end entity;

architecture t of k3_bind_box_added_generic is
  function f (x : integer) return integer is
  begin
    return x + 10;
  end function;
  signal s : integer;
begin
  u : entity work.k3_bind_box_added_generic_a(rtl) port map (o => s);

  process
  begin
    wait for 1 ns;
    assert s = 111 report "u: " & integer'image(s) severity failure;
    if s = 111 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
