-- fsim: top=bf_uvvm_aggregate_alias_choice(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.4.2 b), d): a constant initialized with a locally static
-- expression is a locally static primary, and so is an alias whose aliased
-- name is one, so an array aggregate with an others choice may use it as a
-- choice (9.3.3.3). UVVM rand_pkg: `alias C_MAX_LENGTH is
-- C_RAND_MM_MAX_LONG_VECTOR_LENGTH;` then `(C_MAX_LENGTH => '1', others =>
-- '0')`.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_aggregate_alias_choice_pkg is
  constant C_LEN : natural := 8;
end package;

use work.bf_uvvm_aggregate_alias_choice_pkg.all;

entity bf_uvvm_aggregate_alias_choice is
end entity;

architecture test of bf_uvvm_aggregate_alias_choice is
begin
  process
    alias C_ALIAS is C_LEN;
    alias C_ALIAS_OF_ALIAS is C_ALIAS;
    constant c_direct : bit_vector(C_LEN downto 0) := (C_LEN => '1', others => '0');
    constant c_via_alias : bit_vector(C_ALIAS downto 0) := (C_ALIAS => '1', others => '0');
    variable v : bit_vector(C_ALIAS downto 0);
  begin
    assert c_direct = "100000000" report "FAIL direct" severity failure;
    assert c_via_alias = "100000000" report "FAIL alias" severity failure;
    v := (C_ALIAS_OF_ALIAS => '1', 0 => '1', others => '0');
    assert v = "100000001" report "FAIL alias of an alias" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
