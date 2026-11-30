-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_guarded_target_index_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.4: the driver of a signal assignment
-- is created at elaboration from the longest static prefix of its target,
-- whether or not the statement ever executes; s(4) of the last generate
-- iteration selects outside 3 downto 0 (F-K-V175). Verified on Vivado
-- xsim 2025.2.1: xelab rejects it.
entity m45_generate_guarded_target_index_outside is
end entity;

architecture a of m45_generate_guarded_target_index_outside is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 4 generate
    process
    begin
      if i < 4 then
        s(i) <= '1';
      end if;
      wait;
    end process;
  end generate;
end architecture;
