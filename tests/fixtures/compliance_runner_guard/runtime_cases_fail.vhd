-- fsim-expect-run: top=ra std=2008
-- fsim-expect-text: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=rb std=2008
-- fsim-expect-text: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=rc std=2008
-- fsim-expect-text: text that the error does not contain
-- SPDX-License-Identifier: Apache-2.0
-- Guard of run_runtime_error.cmake's several cases (test corpus
-- consolidation, 2026-12-20): case ra stops with the listed error and
-- passes; case rb runs without an error; case rc stops with an error whose
-- text is not the listed one. The run must fail naming rb and rc, not ra.
entity ra is end entity;
architecture t of ra is
  signal v : bit_vector(0 to 3);
begin
  process
    variable i : integer := 7;
  begin
    v(i) <= '1';
    wait;
  end process;
end architecture;
entity rb is end entity;
architecture t of rb is begin
  process begin report "rb runs"; wait; end process;
end architecture;
entity rc is end entity;
architecture t of rc is
  signal v : bit_vector(0 to 3);
begin
  process
    variable i : integer := 9;
  begin
    v(i) <= '1';
    wait;
  end process;
end architecture;
