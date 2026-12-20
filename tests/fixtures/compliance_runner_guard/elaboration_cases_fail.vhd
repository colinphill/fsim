-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=ea std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=eb std=2008
-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=ec std=2008
-- fsim-expect-text: text that the diagnostic does not contain
-- fsim-expect: FSIM-ELAB-NOT-THIS-CODE top=ed std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Guard of run_elaboration_error.cmake's several cases (test corpus
-- consolidation, 2026-12-20): case ea fails elaboration with the listed code
-- and text and passes; eb elaborates; ec's text and ed's code are not the
-- ones reported. The run must fail naming eb, ec and ed, not ea.
entity ea is end entity;
architecture a of ea is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 4 generate
    s(i) <= '1';
  end generate;
end architecture;
entity eb is end entity;
architecture a of eb is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 3 generate
    s(i) <= '1';
  end generate;
end architecture;
entity ec is end entity;
architecture a of ec is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 4 generate
    s(i) <= '1';
  end generate;
end architecture;
entity ed is end entity;
architecture a of ed is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 4 generate
    s(i) <= '1';
  end generate;
end architecture;
