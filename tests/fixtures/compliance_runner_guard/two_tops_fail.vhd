-- fsim: top=ga top=gb top=gc top=gd std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Guard of run_compliance.cmake's several-tops mode (test corpus consolidation,
-- 2026-12-20): top ga never prints PASS and top gb reports an error after it;
-- top gc's error is listed in the companion two_tops_fail.expected-errors and
-- passes; the companion lists a report for top gd that gd never prints. The
-- run must fail and name ga, gb and gd, and not gc.
-- ==== ga ====
entity ga is end entity;
architecture t of ga is begin
  process begin report "ga runs"; wait; end process;
end architecture;
-- ==== gb ====
entity gb is end entity;
architecture t of gb is begin
  process begin report "PASS"; report "gb fails" severity error; wait; end process;
end architecture;
-- ==== gc ====
entity gc is end entity;
architecture t of gc is begin
  process begin report "gc listed" severity error; report "PASS"; wait; end process;
end architecture;
-- ==== gd ====
entity gd is end entity;
architecture t of gd is begin
  process begin report "PASS"; wait; end process;
end architecture;
