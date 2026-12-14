-- fsim: top=bf_uvvm_generate_named_procedure_call(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 11.4, 11.8: a concurrent procedure call in a generate
-- statement body may use named association. UVVM uvvm_assertions_tb calls
-- `assert_value(clk => clk, ena => ..., ...)` in an if-generate; fsim parsed
-- the call as an assignment target (FSIM-VHDL-PARSE-032).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_generate_named_procedure_call_pkg is
  procedure assert_value(signal clk : in bit; constant n : in integer;
                         signal total : inout integer);
end package;

package body bf_uvvm_generate_named_procedure_call_pkg is
  procedure assert_value(signal clk : in bit; constant n : in integer;
                         signal total : inout integer) is
  begin
    total <= n;
    wait;
  end procedure;
end package body;

use work.bf_uvvm_generate_named_procedure_call_pkg.all;

entity bf_uvvm_generate_named_procedure_call is
  generic (GC_TESTCASE : string := "assert_value");
end entity;

architecture test of bf_uvvm_generate_named_procedure_call is
  signal clk : bit;
  signal a, b, c : integer := 0;
begin
  g_if : if GC_TESTCASE = "assert_value" generate
    assert_value(
      clk   => clk,
      n     => 3,
      total => a);
  end generate;

  g_for : for i in 1 to 1 generate
    labelled : assert_value(clk => clk, n => 4 + i, total => b);
  end generate;

  assert_value(clk => clk, n => 7, total => c);

  check : process
  begin
    wait for 1 ns;
    assert a = 3 and b = 5 and c = 7
      report "FAIL a=" & integer'image(a) & " b=" & integer'image(b)
        & " c=" & integer'image(c)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
