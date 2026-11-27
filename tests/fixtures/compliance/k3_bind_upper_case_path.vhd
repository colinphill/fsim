-- fsim: top=k3_bind_upper_case_path std=2019 bind=K3_BIND_UPPER_CASE_PATH.U=vhdl:work.k3_bind_upper_b(rtl)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.2: a basic identifier is the same identifier whatever
-- the case of its letters. A project binding (`fsim::bind add
-- K3_BIND_UPPER_CASE_PATH.U -target vhdl:work.k3_bind_upper_b(rtl)`) whose
-- path parts are spelled in upper case names the instance u of the top
-- k3_bind_upper_case_path: its parts are VHDL basic identifiers, compared
-- ignoring case by the configuration, analysis and elaboration alike. The
-- direct entity instantiation u names entity k3_bind_upper_a; the binding
-- retargets it to k3_bind_upper_b, whose formal generic subprogram f has a
-- box default (6.5.6.2) that analysis decides at the instantiation: the
-- architecture's F (x + 10). So B's output F(1) + 100 is 111 (A's would be
-- 11; an unapplied binding is FSIM-ELAB-BIND-011).
entity k3_bind_upper_a is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k3_bind_upper_a is
begin
  o <= f(1);
end architecture;

entity k3_bind_upper_b is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k3_bind_upper_b is
begin
  o <= f(1) + 100;
end architecture;

entity k3_bind_upper_case_path is
end entity;

architecture t of k3_bind_upper_case_path is
  function f (x : integer) return integer is
  begin
    return x + 10;
  end function;
  signal s : integer;
begin
  U : entity work.k3_bind_upper_a(rtl) port map (o => s);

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
