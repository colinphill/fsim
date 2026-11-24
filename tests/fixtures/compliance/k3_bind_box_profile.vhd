-- fsim: top=k3_bind_box_profile std=2019 bind=k3_bind_box_profile.u=vhdl:work.k3_bind_box_profile_b(rtl)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2: a formal generic subprogram with a box default
-- (`is <>`) left unassociated denotes the subprogram with the same designator
-- and a profile conforming to the formal's that is directly visible at the
-- place of the generic association list. The direct entity instantiation u
-- names entity k3_bind_box_profile_a, whose formal F takes and returns
-- INTEGER; the project binding of the workspace configuration
-- (`fsim::bind add k3_bind_box_profile.u -target
-- vhdl:work.k3_bind_box_profile_b(rtl)`), which compile reads, retargets it to
-- entity k3_bind_box_profile_b, whose formal F takes and returns REAL. The
-- default is decided for B's formal: the architecture's REAL F (x + 20.0), so
-- B's output INTEGER(F(1.0)) + 100 is 121 (A's INTEGER F would give 11).
entity k3_bind_box_profile_a is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k3_bind_box_profile_a is
begin
  o <= f(1);
end architecture;

entity k3_bind_box_profile_b is
  generic (function f (x : real) return real is <>);
  port (o : out integer);
end entity;

architecture rtl of k3_bind_box_profile_b is
begin
  o <= integer(f(1.0)) + 100;
end architecture;

entity k3_bind_box_profile is
end entity;

architecture t of k3_bind_box_profile is
  function f (x : integer) return integer is
  begin
    return x + 10;
  end function;
  function f (x : real) return real is
  begin
    return x + 20.0;
  end function;
  signal s : integer;
begin
  u : entity work.k3_bind_box_profile_a(rtl) port map (o => s);

  process
  begin
    wait for 1 ns;
    assert s = 121 report "u: " & integer'image(s) severity failure;
    if s = 121 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
