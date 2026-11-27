-- fsim: top=k4_config_generic_subprogram_cfg std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.3.2, 6.5.6.2, 6.5.7.2: the formal generic subprograms of
-- an entity bound to component instances by binding indications. Analysis
-- decides each actual where the binding's generic map is written (gate BD2
-- K4), as for an entity instantiation:
--   f       associated with a named actual of the binding (PLUS1, TIMES3);
--   g       `is <>`, left unassociated by the binding's generic map: the
--           subprogram with the formal's designator and a conforming profile
--           directly visible at the place of that generic association list
--           (the architecture's G, visible in the configuration declaration
--           as at the end of the architecture's declarative part, 3.4.2).
-- Instances:
--   by_cfg  bound by the configuration declaration's component
--           configuration;
--   spec    bound by the configuration specification of the architecture;
--   incr    bound by the same configuration specification (its primary
--           binding indication) and incrementally rebound by the
--           configuration declaration (7.3.2.1): the incremental generic map
--           rebinds the generic constant K; F and G keep the actuals the
--           primary binding indication decided.
-- Each output is G(F(K)) = F(K) + 20.
package k4_cgs_pkg is
  type word is range 0 to 100000;
end package;

use work.k4_cgs_pkg.all;
entity k4_cgs_child is
  generic (k : word := 1;
           function f (x : word) return word;
           function g (x : word) return word is <>);
  port (o : out word);
end entity;

architecture a of k4_cgs_child is
begin
  o <= g(f(k));
end architecture;

use work.k4_cgs_pkg.all;
entity k4_config_generic_subprogram is
end entity;

architecture t of k4_config_generic_subprogram is
  function g (x : word) return word is
  begin
    return x + 20;
  end function;
  function plus1 (x : word) return word is
  begin
    return x + 1;
  end function;
  function times3 (x : word) return word is
  begin
    return 3 * x;
  end function;
  component k4_cgs_comp is
    generic (k : word := 1);
    port (o : out word);
  end component;
  for spec, incr : k4_cgs_comp
    use entity work.k4_cgs_child(a)
      generic map (k => k, f => times3);
  signal s_cfg, s_spec, s_incr : word;
begin
  by_cfg : k4_cgs_comp generic map (k => 2) port map (o => s_cfg);
  spec : k4_cgs_comp generic map (k => 4) port map (o => s_spec);
  incr : k4_cgs_comp generic map (k => 5) port map (o => s_incr);

  -- Each check stops the run with severity failure when it fails.
  check : process
  begin
    wait for 1 ns;
    assert s_cfg = 23 report "configuration binding: " & word'image(s_cfg) severity failure;
    assert s_spec = 32 report "configuration specification: " & word'image(s_spec)
      severity failure;
    assert s_incr = 41 report "incremental binding: " & word'image(s_incr) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

configuration k4_config_generic_subprogram_cfg of k4_config_generic_subprogram is
  for t
    for by_cfg : k4_cgs_comp
      use entity work.k4_cgs_child(a)
        generic map (k => k, f => plus1);
    end for;
    for incr : k4_cgs_comp
      generic map (k => 7);
    end for;
  end for;
end configuration;
