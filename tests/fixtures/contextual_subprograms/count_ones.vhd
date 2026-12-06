-- SPDX-License-Identifier: Apache-2.0
--
-- A package procedure reading a signal formal of mode in (IEEE 1076-2008
-- 4.2.2.3: the formal denotes the actual), called on several signals.
-- With FSIM_SHARED_SUBPROGRAMS=1 the calls on x and y (one shape) share one
-- contextual program and z (another width) has its own (REPLAN R3).
-- Reports verified on nvc 1.23.1.
package ctx_p is
  procedure count_ones(signal s : in bit_vector; variable n : out natural);
end package;
package body ctx_p is
  procedure count_ones(signal s : in bit_vector; variable n : out natural) is
    variable c : natural := 0;
  begin
    for i in s'range loop
      if s(i) = '1' then
        c := c + 1;
      end if;
    end loop;
    n := c;
  end procedure;
end package body;

use work.ctx_p.all;
entity tb is
end entity;
architecture a of tb is
  signal x : bit_vector(7 downto 0) := "10110000";
  signal y : bit_vector(7 downto 0) := "11111110";
  signal z : bit_vector(3 downto 0) := "0101";
  signal w : natural;
begin
  process
    variable n : natural;
  begin
    count_ones(x, n);
    report "ctx x=" & integer'image(n);
    wait for 1 ns;
    x <= "11110000";
    wait for 0 ns;
    count_ones(x, n);
    report "ctx x2=" & integer'image(n);
    report "ctx w0=" & integer'image(w);
    y <= "00000001";
    wait for 1 ns;
    report "ctx w1=" & integer'image(w);
    wait;
  end process;
  process
    variable n : natural;
  begin
    count_ones(y, n);
    report "ctx y=" & integer'image(n);
    count_ones(z, n);
    report "ctx z=" & integer'image(n);
    wait;
  end process;
  -- process (all) is sensitive to the actual of the procedure's signal
  -- formal (IEEE 1076-2008 11.3, 10.2).
  process (all)
    variable n : natural;
  begin
    count_ones(y, n);
    w <= n;
  end process;
end architecture;
