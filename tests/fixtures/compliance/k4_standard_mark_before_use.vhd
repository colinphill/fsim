-- fsim: top=k4_standard_mark_before_use(a) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 10.4, 1076-2019 12.4: the scope of a use clause begins at
-- the clause. The marks BIT written before `use work.k4_smbu_pkg.all`
-- denote STD.STANDARD.BIT (the package's BIT is not yet visible there), so
-- the objects, the function result and their literals are STANDARD BITs.
package k4_smbu_pkg is
  type BIT is ('0', '1');
end package;

entity k4_standard_mark_before_use is
end entity;

architecture a of k4_standard_mark_before_use is
  constant c : BIT := '1';
  signal s : BIT := '0';
  function f return BIT is
  begin
    return '1';
  end function;
  use work.k4_smbu_pkg.all;
begin
  check : process
  begin
    assert c = f report "c /= f" severity failure;
    assert s = std.standard.bit'('0') report "s /= '0'" severity failure;
    assert std.standard.bit'image(c) = "'1'" report "c is not a STANDARD BIT"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
