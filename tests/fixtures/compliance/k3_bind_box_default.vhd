-- fsim: top=k3_bind_box_default std=2019 bind=k3_bind_box_default.u=vhdl:work.k3_bind_box_b(rtl)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2: a formal generic subprogram with a box default
-- (`is <>`) left unassociated denotes the subprogram with the same designator
-- and a conforming profile directly visible at the place of the generic
-- association list. The direct entity instantiation u names entity
-- k3_bind_box_a; the project binding of the workspace configuration
-- (`fsim::bind add k3_bind_box_default.u -target vhdl:work.k3_bind_box_b(rtl)`)
-- retargets it to entity k3_bind_box_b, which declares the same generic. The
-- default is the architecture's F (x + 10), so B's output F(1) + 100 is 111
-- (A's would be 11).
entity k3_bind_box_a is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k3_bind_box_a is
begin
  o <= f(1);
end architecture;

entity k3_bind_box_b is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k3_bind_box_b is
begin
  o <= f(1) + 100;
end architecture;

entity k3_bind_box_default is
end entity;

architecture t of k3_bind_box_default is
  function f (x : integer) return integer is
  begin
    return x + 10;
  end function;
  signal s : integer;
begin
  u : entity work.k3_bind_box_a(rtl) port map (o => s);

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
