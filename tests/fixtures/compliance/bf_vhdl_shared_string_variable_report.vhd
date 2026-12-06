-- fsim: top=bf_shared_string_report_tb(a) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.4, 10.3, 16.3 (gate BF found issue): an unprotected
-- shared variable of the predefined STRING type (the legacy form UVVM uses)
-- is a STRING value wherever it is named: a report expression of it alone
-- or concatenated, and its value after an element assignment.
package bf_shared_string_pkg is
  shared variable txt : string(1 to 5) := "empty";
end package bf_shared_string_pkg;

use work.bf_shared_string_pkg.all;
entity bf_shared_string_report_tb is
end entity bf_shared_string_report_tb;

architecture a of bf_shared_string_report_tb is
begin
  process
  begin
    report txt;
    report "txt=" & txt & ".";
    txt(2) := 'X';
    assert txt = "eXpty" report "FAIL element assignment" severity failure;
    assert txt'length = 5 report "FAIL length" severity failure;
    report "PASS";
    wait;
  end process;
end architecture a;
