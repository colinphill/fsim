-- fsim-expect: FSIM-ELAB-VHAGG-022 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3: a choice that is not locally static (here a
-- variable's value) is allowed only in an aggregate with a single element
-- association that has a single choice; this aggregate also has an others
-- choice. Its target's index range is known only at run time, so the
-- choice is not checked against a static index range. nvc 1.23.1 reports
-- the same error (1993, 2008); Vivado xsim 2025.2.1 accepts it.
entity aggregate_choice_not_locally_static is
end entity;

architecture a of aggregate_choice_not_locally_static is
begin
  process
    variable n : natural := 3;
    variable v : bit_vector(n + 4 downto 0);
  begin
    v := (n => '1', others => '0');
    wait;
  end process;
end architecture;
