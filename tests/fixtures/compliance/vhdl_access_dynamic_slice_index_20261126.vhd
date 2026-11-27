-- fsim: top=vhdl_access_dynamic_slice_index_20261126(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3, 8.4, 8.5: p(1 to i)(i) indexes a slice, with bounds
-- known only at run time, of the array an access value designates; the
-- index selects within the designated object and lies in the slice's index
-- range; so does p.all(1 to j)(j). Values verified on Vivado xsim 2025.2.1.
package vhdl_access_dynamic_slice_index_20261126_pkg is
  type a4 is array (0 to 3) of integer;
  type pa4 is access a4;
end package;

use work.vhdl_access_dynamic_slice_index_20261126_pkg.all;

entity vhdl_access_dynamic_slice_index_20261126 is
end entity;

architecture test of vhdl_access_dynamic_slice_index_20261126 is
begin
  process
    variable p : pa4 := new a4'(1, 2, 3, 4);
    variable i : integer := 2;
    variable j : integer := 3;
    variable x : integer;
  begin
    x := p(1 to i)(i);
    report "p(1 to i)(i)=" & integer'image(x);
    assert x = 3 report "wrong element of a dynamic access slice" severity failure;
    x := p(1 to j)(2) + p(i to j)(j);
    report "sum=" & integer'image(x);
    assert x = 7 report "wrong elements of dynamic access slices" severity failure;
    x := p.all(1 to j)(j);
    report "p.all(1 to j)(j)=" & integer'image(x);
    assert x = 4 report "wrong element of an explicit dereference slice"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
