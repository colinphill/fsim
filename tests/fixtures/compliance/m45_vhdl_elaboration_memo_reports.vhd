-- fsim: top=m45_vhdl_elaboration_memo_reports(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 10.3, 10.4: a signal's initial value is
-- evaluated when its declaration is elaborated, once per instance, and a
-- report statement or a failed assertion in that evaluation reports as it
-- would at run time. Two instances with the same generic values evaluate
-- the same initializer (F-K-V174P: fsim keeps the value and its reports
-- and issues the reports again for the second instance): each instance
-- prints its own note, and both W = 4 instances their warning, as the
-- .expected-errors file beside this fixture lists (count-exact). Vivado
-- xsim 2025.2.1 gives the same values (PASS) but prints none of the
-- initializers' reports, at xelab or at run time (a deviation from 10.3,
-- 10.4: the reports are part of the evaluation).
library ieee;
use ieee.std_logic_1164.all;

entity m45_vhdl_elaboration_memo_reports_c is
  generic (W : natural := 8);
  port (o : out std_logic_vector(W - 1 downto 0));
end entity;

architecture a of m45_vhdl_elaboration_memo_reports_c is
  type rom_t is array (0 to 3) of std_logic_vector(W - 1 downto 0);
  function init_rom return rom_t is
    variable r : rom_t := (others => (others => '0'));
  begin
    for i in 0 to 3 loop
      r(i) := (others => '1');
      r(i)(0) := '0';
    end loop;
    report "elaboration memo: init_rom evaluated" severity note;
    assert W /= 4 report "elaboration memo: init_rom W is four"
      severity warning;
    return r;
  end function;
  signal rom : rom_t := init_rom;
begin
  o <= rom(2);
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity m45_vhdl_elaboration_memo_reports is
end entity;

architecture t of m45_vhdl_elaboration_memo_reports is
  signal a, b : std_logic_vector(7 downto 0);
  signal c, d : std_logic_vector(3 downto 0);
begin
  u1 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 8)
    port map (o => a);
  u2 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 8)
    port map (o => b);
  u3 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 4)
    port map (o => c);
  u4 : entity work.m45_vhdl_elaboration_memo_reports_c generic map (W => 4)
    port map (o => d);
  process
  begin
    wait for 1 ns;
    assert a = "11111110" and b = "11111110"
      report "FAIL: W = 8 rom" severity failure;
    assert c = "1110" and d = "1110"
      report "FAIL: W = 4 rom" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
