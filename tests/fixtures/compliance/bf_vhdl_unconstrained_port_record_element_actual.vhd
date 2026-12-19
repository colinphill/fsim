-- fsim: top=bf_vhdl_unconstrained_port_record_element_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An unconstrained array port associated in whole with an element of a
-- record signal takes that element's index ranges (IEEE 1076-2008 6.5.6.3,
-- 6.5.7.1), whether the record's type or an element constraint of the
-- signal's subtype constrains it (5.3.3, 6.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_port_record_element_child is
  port (p : in std_logic_vector; q : out std_logic_vector;
        pl, pr, ql, qr : out integer);
end entity;

architecture sim of bf_vhdl_unconstrained_port_record_element_child is
begin
  q <= p;
  pl <= p'left;
  pr <= p'right;
  ql <= q'left;
  qr <= q'right;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_unconstrained_port_record_element_actual is
end entity;

architecture sim of bf_vhdl_unconstrained_port_record_element_actual is
  type open_rec is record
    a : std_logic_vector;
    b : std_logic;
    c : std_logic_vector;
  end record;
  type fixed_rec is record
    a : std_logic_vector(5 downto 2);
    c : std_logic_vector(1 to 4);
  end record;
  constant k : integer := 2;
  signal r : open_rec(a(0 to k), c(k downto 0));
  signal f : fixed_rec;
  signal rpl, rpr, rql, rqr, fpl, fpr, fql, fqr : integer;
begin
  r.a <= "011";
  r.b <= '1';
  f.a <= "1100";
  u_open : entity work.bf_vhdl_unconstrained_port_record_element_child
    port map (p => r.a, q => r.c, pl => rpl, pr => rpr, ql => rql, qr => rqr);
  u_fixed : entity work.bf_vhdl_unconstrained_port_record_element_child
    port map (p => f.a, q => f.c, pl => fpl, pr => fpr, ql => fql, qr => fqr);

  process
  begin
    wait for 1 ns;
    assert r.c = "011" report "r.c = " & to_string(r.c) severity failure;
    assert (rpl, rpr, rql, rqr) = integer_vector'(0, 2, 2, 0)
      report "open ranges " & integer'image(rpl) & integer'image(rpr)
        & integer'image(rql) & integer'image(rqr) severity failure;
    assert f.c = "1100" report "f.c = " & to_string(f.c) severity failure;
    assert (fpl, fpr, fql, fqr) = integer_vector'(5, 2, 1, 4)
      report "fixed ranges " & integer'image(fpl) & integer'image(fpr)
        & integer'image(fql) & integer'image(fqr) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
