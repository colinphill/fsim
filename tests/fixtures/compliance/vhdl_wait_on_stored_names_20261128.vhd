-- fsim: top=vhdl_wait_on_stored_names_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.2, 6.6.2, 15.4.3: the sensitivity list of a wait
-- statement names signals by the declarations its names denote. The
-- extended identifier \S\ is not the basic identifier s (15.4.3): `wait on
-- \S\` resumes only on events on \S\. An alias of an element of a signal
-- denotes that element (6.6.2): `wait on av` resumes only on events on
-- v(2), not on another element of v. fsim used to look these names up by
-- their spelling (wakes 2 and 2). Vivado xsim 2025.2.1 gives the counts
-- checked below.
entity vhdl_wait_on_stored_names_20261128 is
end entity;
architecture sim of vhdl_wait_on_stored_names_20261128 is
  type rec_t is record
    f : integer;
    \F\ : integer;
  end record;
  signal r : rec_t := (0, 0);
  signal \S\ : integer := 0;
  signal s : integer := 0;
  signal v : bit_vector(0 to 3) := "0000";
  alias av : bit is v(2);
  alias whole : integer is s;
  signal wakes_f, wakes_xf, wakes_xs, wakes_s, wakes_v, wakes_av,
    wakes_alias, wakes_p : integer := 0;
  procedure waiter (signal p : in integer; signal n : out integer;
    count : integer) is
  begin
    for i in 1 to count loop
      wait on p;
      n <= i;
    end loop;
  end procedure;
begin
  stim : process
  begin
    wait for 1 ns; r.f <= 1;
    wait for 1 ns; r.\F\ <= 1;
    wait for 1 ns; \S\ <= 1;
    wait for 1 ns; s <= 1;
    wait for 1 ns; v(0) <= '1';
    wait for 1 ns; v(2) <= '1';
    wait for 1 ns; s <= 2;
    wait;
  end process;
  p1 : process begin wait on r.f; wakes_f <= wakes_f + 1; end process;
  p2 : process begin wait on r.\F\; wakes_xf <= wakes_xf + 1; end process;
  p3 : process begin wait on \S\; wakes_xs <= wakes_xs + 1; end process;
  p4 : process begin wait on s; wakes_s <= wakes_s + 1; end process;
  p5 : process begin wait on v(2); wakes_v <= wakes_v + 1; end process;
  p6 : process begin wait on av; wakes_av <= wakes_av + 1; end process;
  p7 : process begin wait on whole; wakes_alias <= wakes_alias + 1; end process;
  p8 : process begin waiter(s, wakes_p, 2); wait; end process;
  chk : process
  begin
    wait for 10 ns;
    report "f=" & integer'image(wakes_f) & " xf=" & integer'image(wakes_xf)
      & " xs=" & integer'image(wakes_xs) & " s=" & integer'image(wakes_s)
      & " v=" & integer'image(wakes_v) & " av=" & integer'image(wakes_av)
      & " alias=" & integer'image(wakes_alias) & " p=" & integer'image(wakes_p);
    assert wakes_f = 1 and wakes_xf = 1
      report "FAIL: record element waits" severity failure;
    assert wakes_xs = 1 and wakes_s = 2
      report "FAIL: extended and basic identifiers" severity failure;
    assert wakes_v = 1 and wakes_av = 1
      report "FAIL: element and element alias waits" severity failure;
    assert wakes_alias = 2 and wakes_p = 2
      report "FAIL: whole alias and signal parameter waits" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
