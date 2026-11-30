-- fsim: top=m43_record_element_constraint_lexical_steps(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 5.3.3, 16.2.3: f and \F\ are two record elements,
-- and a record constraint addresses each by its own identifier, so
-- v.f'LENGTH is 2 and v.\F\'LENGTH is 5 where elaboration evaluates them
-- (an array bound, an if-generate condition, 14.4.2) and in a process.
-- Vivado xsim 2025.2.1 prints w_f=2 w_x=5 gf=true gx=true.
entity m43_record_element_constraint_lexical_steps is
end entity;

architecture sim of m43_record_element_constraint_lexical_steps is
  type vec is array (natural range <>) of bit;
  type vrec is record
    f : vec;
    \F\ : vec;
  end record;
  subtype vrec_c is vrec(f(0 to 1), \F\(0 to 4));
  signal v : vrec_c;
  signal w_f : bit_vector(1 to v.f'length);
  signal w_x : bit_vector(1 to v.\F\'length);
  signal gf, gx : boolean := false;
begin
  g1 : if v.f'length = 2 generate
    gf <= true;
  end generate;
  g2 : if v.\F\'length = 5 generate
    gx <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert w_f'length = 2 report "FAIL: bound v.f'length" severity failure;
    assert w_x'length = 5 report "FAIL: bound v.\F\'length" severity failure;
    assert gf report "FAIL: generate v.f'length" severity failure;
    assert gx report "FAIL: generate v.\F\'length" severity failure;
    assert v.f'length = 2 and v.\F\'length = 5
      report "FAIL: process 'length" severity failure;
    report "w_f=" & integer'image(w_f'length) & " w_x="
      & integer'image(w_x'length) & " gf=" & boolean'image(gf)
      & " gx=" & boolean'image(gx);
    report "PASS";
    wait;
  end process;
end architecture;
