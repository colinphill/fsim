-- fsim: top=be_r5_vhdl_record_subtype_port(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.3, 6.5.6.3, 6.5.7.1: a port whose type mark is a
-- subtype of a record type with an unconstrained INTEGER_VECTOR element
-- associates with an actual of that record subtype, in a block port map and
-- in an entity port map. A record has no whole-value signedness: its
-- elements are checked by their own subtypes (gate BE R5: the block form,
-- nvc issue950, and the entity form were rejected with a signedness mismatch,
-- FSIM-ELAB-VHBLOCK-003 / FSIM-ELAB-BIND-021). Vivado xsim 2025.2.1 and
-- nvc 1.23.1 print PASS.
package be_r5_rsp_pkg is
  type t_base is record
    f : integer_vector;
  end record;
  subtype t_rec is t_base;
end package;

use work.be_r5_rsp_pkg.all;
entity be_r5_rsp_child is
  port (p : inout t_rec);
end entity;

architecture rtl of be_r5_rsp_child is
begin
  p <= (f => (4, 5, 6));
end architecture;

use work.be_r5_rsp_pkg.all;
entity be_r5_vhdl_record_subtype_port is
end entity;

architecture sim of be_r5_vhdl_record_subtype_port is
  signal s : t_rec(f(1 to 3)) := (f => (others => -1));
  signal e : t_rec(f(1 to 3)) := (f => (others => -1));
begin
  b : block is
    port (p : inout t_rec);
    port map (s);
  begin
    p <= (f => (1, 2, 3));
  end block;

  u : entity work.be_r5_rsp_child port map (e);

  check : process
  begin
    wait for 1 ns;
    assert s.f = (1, 2, 3) and e.f = (4, 5, 6)
      report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
