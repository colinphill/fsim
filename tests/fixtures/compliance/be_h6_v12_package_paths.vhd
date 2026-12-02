-- fsim: top=v12_package_paths(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.5, 15.4.3: 'PATH_NAME of an item of an extended-named
-- package starts at its library; of an item of a subprogram, the extended
-- subprogram name with its (empty) signature; of a process item, the
-- extended process label. Gate BE H6 LRM-risk probe v12 (found E3). Vivado
-- xsim 2025.2.1 deviates (no case folding); the LRM values are asserted.
package \Pk.x\ is
  constant c : integer := 1;
end package;

entity v12_package_paths is
end entity;

architecture t of v12_package_paths is
begin
  \P.q\ : process
    variable v : bit;
    procedure \Pr.c\ is
      variable w : bit;
    begin
      assert w'path_name = ":v12_package_paths:\P.q\:\Pr.c\[]:w"
        report "FAIL: subprogram path_name " & w'path_name severity failure;
    end procedure;
  begin
    assert v'path_name = ":v12_package_paths:\P.q\:v"
      report "FAIL: process path_name " & v'path_name severity failure;
    assert work.\Pk.x\.c'path_name = ":work:\Pk.x\:c"
      report "FAIL: package path_name " & work.\Pk.x\.c'path_name
      severity failure;
    \Pr.c\;
    report "PASS";
    wait;
  end process;
end architecture;
