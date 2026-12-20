-- fsim: top=ga top=gb std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Guard of run_compliance.cmake's several-tops mode (test corpus consolidation,
-- 2026-12-20): top ga never prints PASS and top gb reports an error after it,
-- so the run must fail and name both tops.
entity ga is end entity;
architecture t of ga is begin
  process begin report "ga runs"; wait; end process;
end architecture;
entity gb is end entity;
architecture t of gb is begin
  process begin report "PASS"; report "gb fails" severity error; wait; end process;
end architecture;
