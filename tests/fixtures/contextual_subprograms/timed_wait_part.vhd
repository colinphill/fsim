-- SPDX-License-Identifier: Apache-2.0
--
-- A timed wait on a record element while another element changes
-- (F-BF-VHDL-TIMER-DOUBLE-CYCLE): every event on r.x resumes the wait, and
-- the clock's events stay visible to the writer after the waiting thread's
-- timeouts (one update cycle per VHDL timer time, IEEE 1076-2019 16.2.4).
-- Reports verified on nvc 1.23.1.
library ieee; use ieee.std_logic_1164.all;
package kw is type pair is record x : std_logic_vector(7 downto 0); y : std_logic_vector(7 downto 0); end record; end package;
library ieee; use ieee.std_logic_1164.all; use work.kw.all;
entity tb is end entity;
architecture a of tb is
  signal r : pair := (x"00", x"00");
  signal clk : std_logic := '0';
begin
  clk <= not clk after 5 ns when now < 1 us else clk;
  stim : process (clk) begin
    if rising_edge(clk) then r.y <= r.y xor x"11"; end if;
    if falling_edge(clk) then r.x <= r.x xor x"03"; end if;
  end process;
  p : process variable n : natural := 0; begin
    for k in 1 to 50 loop
      wait on r.x for 7 ns;
      n := n + 1; if n <= 12 then report "ctx t" & integer'image(n) & "=" & integer'image(now / 1 ns); end if;
    end loop;
    report "ctx n=" & integer'image(n) & "_" & integer'image(now / 1 ns);
    wait;
  end process;
end architecture;
