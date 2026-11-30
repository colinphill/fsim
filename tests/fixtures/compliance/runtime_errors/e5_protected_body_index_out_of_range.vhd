-- fsim-expect-run: top=e5_protected_body_index_out_of_range_tb std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: an index value belongs to the index range; the index 7
-- of a : BIT_VECTOR(3 downto 0) in a method of a protected type body is an
-- error of the evaluation of the indexed name, when the method executes
-- (o.run, at run time). A subprogram body is not evaluated by elaboration
-- (14.4.2.2) and 9.4.1's "can be evaluated during analysis" makes no error
-- of the analysis; owner decision 11-26 (before: rejected at compile,
-- FSIM-ELAB-VHARRAYSEL-003). Vivado xsim 2025.2.1 folds the call and
-- reports it at elaboration (VRFC 10-923), a data-flow analysis beyond the
-- LRM.
package e5_protected_body_index_out_of_range is
  type pt is protected
    procedure run;
  end protected;
end package;

package body e5_protected_body_index_out_of_range is
  type pt is protected body

    procedure run is
      variable a : bit_vector(3 downto 0);
      variable x : bit;
    begin
      x := a(7);
    end procedure;
  end protected body;
end package body;

entity e5_protected_body_index_out_of_range_tb is
end entity;

architecture a of e5_protected_body_index_out_of_range_tb is
begin
  process
    variable o : work.e5_protected_body_index_out_of_range.pt;
  begin
    o.run;
    wait;
  end process;
end architecture;
