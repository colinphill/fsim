-- fsim: top=k3_user_boolean_type(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 12.4, 5.7, 16.2.2: a type a package declares with
-- the identifier of a STD.STANDARD type is a type of its own; its values
-- image by its own literals (a physical value in its own primary unit),
-- never as those of STANDARD.BOOLEAN, SEVERITY_LEVEL, FILE_OPEN_KIND,
-- CHARACTER, BIT or TIME.
package k3_user_boolean_pkg is
  type boolean is (no, maybe, yes);
  type severity_level is (low, high);
  type file_open_kind is ('r', 'w');
end package;

package k3_user_standard_names_pkg is
  type character is (lo, hi);
  type bit is (zero, one);
  type time is range 0 to 100
    units
      tick;
      tock = 10 tick;
    end units;
end package;

use work.k3_user_boolean_pkg.all;
use work.k3_user_standard_names_pkg.all;
entity k3_user_boolean_type is
end entity;

architecture a of k3_user_boolean_type is
  signal sig : work.k3_user_boolean_pkg.boolean := maybe;
begin
  process
    variable b : work.k3_user_boolean_pkg.boolean := yes;
    variable s : work.k3_user_boolean_pkg.severity_level := high;
    variable k : work.k3_user_boolean_pkg.file_open_kind := 'w';
    variable sb : std.standard.boolean := true;
    variable c : work.k3_user_standard_names_pkg.character := hi;
    variable u : work.k3_user_standard_names_pkg.bit := one;
    variable t : work.k3_user_standard_names_pkg.time := 3 tock;
  begin
    assert work.k3_user_boolean_pkg.boolean'image(b) = "yes"
      report "user boolean'image" severity failure;
    assert to_string(b) = "yes" report "to_string user boolean" severity failure;
    assert to_string(sig) = "maybe" report "to_string user boolean signal" severity failure;
    assert work.k3_user_boolean_pkg.boolean'pos(b) = 2
      report "user boolean'pos" severity failure;
    assert work.k3_user_boolean_pkg.severity_level'image(s) = "high"
      report "user severity_level'image" severity failure;
    assert to_string(s) = "high" report "to_string user severity_level" severity failure;
    assert work.k3_user_boolean_pkg.file_open_kind'image(k) = "'w'"
      report "user file_open_kind'image" severity failure;
    assert to_string(k) = "w" report "to_string user file_open_kind" severity failure;
    assert std.standard.boolean'image(sb) = "true"
      report "standard boolean'image" severity failure;
    assert to_string(sb) = "true" report "to_string standard boolean" severity failure;
    assert work.k3_user_standard_names_pkg.character'image(c) = "hi"
      report "user character'image" severity failure;
    assert to_string(c) = "hi" report "to_string user character" severity failure;
    assert work.k3_user_standard_names_pkg.bit'image(u) = "one"
      report "user bit'image" severity failure;
    assert to_string(u) = "one" report "to_string user bit" severity failure;
    assert work.k3_user_standard_names_pkg.time'image(t) = "30 tick"
      report "user time'image" severity failure;
    assert to_string(t) = "30 tick" report "to_string user time" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
