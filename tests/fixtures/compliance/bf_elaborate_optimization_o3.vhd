-- fsim: top=bf_elaborate_optimization_o3(t) std=2008 optimization=O3
-- SPDX-License-Identifier: Apache-2.0
-- A design elaborated and simulated at optimization level O3 (fsim
-- --optimization): the snapshot records the tier it was built at, which
-- simulate accepts. Found in gate BF P2: elaborate at O1 or O3 failed
-- (FSIM-ART-0012 invalid design metadata) and, past that, simulate
-- rejected the snapshot (FSIM-ART-0014 provenance mismatch).
entity bf_elaborate_optimization_o3 is
end entity;

architecture t of bf_elaborate_optimization_o3 is
  signal clk : bit := '0';
  signal count : natural := 0;
begin
  clk <= not clk after 5 ns when now < 100 ns;

  counter : process (clk) is
  begin
    if clk'event and clk = '1' then
      count <= count + 1;
    end if;
  end process;

  check : process is
  begin
    wait for 200 ns;
    assert count = 10
      report "FAIL count " & integer'image(count) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
