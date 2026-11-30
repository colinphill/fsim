-- fsim: top=m45_port_formal_own_index_range(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.3, 6.5.7.1, 8.4: a port formal of a constrained
-- subtype has its own index ranges, whatever the ranges of its actual: the
-- element p(9) of p : bit_vector(11 downto 8) associated with s(3 downto 0)
-- is s(1), matched by position (F-K-V25: a run-time range check of 9
-- against 3 downto 0 failed). Writes and reads of out, inout and in
-- formals, a constant and a run-time index, an ascending formal associated
-- with a descending slice, and an alias of the formal with other ranges
-- (6.6.2). Confirmed on Vivado xsim 2025.2.1.
entity m45_port_formal_own_index_range_out is
  port (p : out bit_vector(11 downto 8); u : inout bit_vector(0 to 3));
end entity;

architecture a of m45_port_formal_own_index_range_out is
  alias q : bit_vector(1 to 4) is u;
  signal i : integer := 10;
begin
  process
  begin
    p(9) <= '1';
    p(i) <= '1';
    u(0) <= '1';
    q(4) <= '1';
    wait;
  end process;
end architecture;

entity m45_port_formal_own_index_range_in is
  port (r : in bit_vector(20 downto 17); seen : out bit_vector(1 downto 0));
end entity;

architecture a of m45_port_formal_own_index_range_in is
  signal j : integer := 18;
begin
  seen <= r(20) & r(j);
end architecture;

entity m45_port_formal_own_index_range is
end entity;

architecture t of m45_port_formal_own_index_range is
  signal s : bit_vector(3 downto 0) := "0000";
  signal w : bit_vector(7 downto 0) := "00000000";
  signal k : bit_vector(3 downto 0) := "1011";
  signal seen : bit_vector(1 downto 0);
begin
  writer : entity work.m45_port_formal_own_index_range_out
    port map (p => s, u => w(7 downto 4));
  reader : entity work.m45_port_formal_own_index_range_in
    port map (r => k, seen => seen);
  process
    variable failures : natural := 0;
  begin
    wait for 1 ns;
    if s /= "0110" then
      report "s = " & to_string(s) & ", expected 0110" severity error;
      failures := failures + 1;
    end if;
    if w /= "10010000" then
      report "w = " & to_string(w) & ", expected 10010000" severity error;
      failures := failures + 1;
    end if;
    if seen /= "11" then
      report "seen = " & to_string(seen) & ", expected 11" severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;
