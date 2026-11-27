-- fsim: top=vhdl_alias_package_signal(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2, 4.7: an object alias of a package signal, or of a
-- whole-object alias of one declared in the package, denotes that signal,
-- and an alias of an alias of a part of it denotes that part, with the
-- subtype of the alias it names, wherever it is declared (an architecture
-- or a process). Expected values from the LRM; not verified on a commercial
-- simulator.
package vhdl_alias_package_signal_pkg is
  signal s : bit_vector(7 downto 0) := x"5A";
  alias a1 is s;
  alias b4l : bit_vector(3 downto 0) is s(3 downto 0);
  -- a2(4 to 7) is s(3 downto 0), viewed as 3 downto 0.
  alias a2 : bit_vector(0 to 7) is s;
  alias b4r : bit_vector(3 downto 0) is a2(4 to 7);
end package;

use work.vhdl_alias_package_signal_pkg.all;
entity vhdl_alias_package_signal is
end entity;

architecture sim of vhdl_alias_package_signal is
  alias lo is s;
  alias l1 is a1;
  alias l4 is b4l;
  alias lr is b4r;
begin
  process
    alias pl is s;
    alias p4 is b4l;
  begin
    assert lo = x"5A" and l1 = x"5A" and pl = x"5A" severity failure;
    assert l4 = "1010" and p4 = "1010" and p4(1) = '1' severity failure;
    assert l4'left = 3 and l4'right = 0 and p4'length = 4 severity failure;
    assert lo(1) = '1' and l1(0) = '0' severity failure;
    -- An alias without a subtype indication has the subtype of the alias
    -- it names (6.6.2): lr'range is 3 downto 0, not a2's 4 to 7.
    assert lr = "1010" and lr'left = 3 and lr'right = 0 severity failure;
    assert lr(3) = '1' and lr(0) = '0' and lr'length = 4 severity failure;
    lo <= x"F0";
    wait for 1 ns;
    assert s = x"F0" and l1 = x"F0" and pl(7) = '1' severity failure;
    assert l4 = "0000" and p4 = "0000" and lr = "0000" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
