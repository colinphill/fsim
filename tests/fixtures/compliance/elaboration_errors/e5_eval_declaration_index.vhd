-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=e5_eval_declaration_index std=2008
-- fsim-expect-text: VHDL array index is outside its selected source dimension
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.1, 14.4.2.5 b), 8.4: the elaboration of the constant
-- declaration of the architecture evaluates its initial value; with N => 1
-- the index 3 does not belong to the index range 1 downto 0 of a, which is
-- an error. The architecture is legal when analyzed (N is not known). The
-- error is reported when the design is elaborated, before the process runs.
-- Vivado xsim 2025.2.1: xvhdl accepts it, xelab reports VRFC 10-923.
entity e5_eval_declaration_index_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_declaration_index_child is
  constant a : bit_vector(N downto 0) := (others => '0');
  constant k : bit := a(3);
begin
  process
  begin
    report "ran";
    wait;
  end process;
end architecture;

entity e5_eval_declaration_index is
end entity;

architecture test of e5_eval_declaration_index is
begin
  u : entity work.e5_eval_declaration_index_child generic map (N => 1);
end architecture;
