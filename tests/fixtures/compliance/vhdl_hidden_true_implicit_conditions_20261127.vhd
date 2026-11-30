-- fsim: top=vhdl_hidden_true_implicit_conditions(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.2.1, 12.3, 10.2, 10.10: TRUE is an identifier, so a
-- signal named TRUE hides BOOLEAN's literal in the architecture, and the
-- name TRUE written there denotes the signal. A loop statement without an
-- iteration scheme and a wait statement without a condition clause write no
-- identifier TRUE: the loop repeats until its EXIT, and the bare wait
-- suspends forever, whatever the region declares. TRUE as the value of a
-- record aggregate association with a choice list (9.3.3.2) denotes the
-- signal too. Values confirmed on Vivado xsim 2025.2.1 (loop n=3,
-- true=false, resumed=1 true=false, r.a=false r.b=false r.c=true).
entity vhdl_hidden_true_implicit_conditions is
end entity;

architecture sim of vhdl_hidden_true_implicit_conditions is
  signal true : boolean := false;
  signal resumed : natural := 0;
  signal loop_count : natural := 0;
  signal first_read : boolean := false;
  type flags_t is record
    a, b, c : boolean;
  end record;
  signal r : flags_t := (others => false);
begin
  run : process
    variable n : natural := 0;
  begin
    resumed <= resumed + 1;
    loop
      n := n + 1;
      exit when n = 3;
    end loop;
    loop_count <= n;
    first_read <= true;
    r <= (a | b => true, c => not true);
    wait;
  end process;

  toggle : process
  begin
    wait for 5 ns;
    true <= not true;
    wait for 5 ns;
    true <= not true;
    wait;
  end process;

  check : process
    variable failures : natural := 0;
  begin
    wait for 20 ns;
    if loop_count /= 3 then
      report "plain loop ran " & integer'image(loop_count) & " times" severity error;
      failures := failures + 1;
    end if;
    if first_read then
      report "TRUE did not denote the signal" severity error;
      failures := failures + 1;
    end if;
    if resumed /= 1 then
      report "bare wait resumed: " & integer'image(resumed) severity error;
      failures := failures + 1;
    end if;
    if true then
      report "signal TRUE is not FALSE after two toggles" severity error;
      failures := failures + 1;
    end if;
    if r.a or r.b or not r.c then
      report "aggregate choice list: TRUE did not denote the signal" severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;
