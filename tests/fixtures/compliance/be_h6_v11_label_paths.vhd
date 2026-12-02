-- fsim: top=v11_label_paths(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.5, 15.4.3: 'PATH_NAME and 'INSTANCE_NAME through
-- extended block, generate and instance labels keep each label as written;
-- a generate parameter value follows its label in parentheses; a basic
-- label is lower case. Gate BE H6 LRM-risk probe v11 (found E3). Vivado
-- xsim 2025.2.1 deviates (it leaves out blocks and wraps `\g(2)\`); the LRM
-- values are asserted.
entity v11_leaf is
end entity;

architecture a of v11_leaf is
  signal s : bit;
begin
  process
  begin
    assert s'path_name = ":v11_label_paths:\G.1\(1):\U.v\:s"
      report "FAIL: leaf path_name " & s'path_name severity failure;
    assert s'instance_name = ":v11_label_paths(t):\G.1\(1):\U.v\@v11_leaf(a):s"
      report "FAIL: leaf instance_name " & s'instance_name severity failure;
    wait;
  end process;
end architecture;

entity v11_label_paths is
end entity;

architecture t of v11_label_paths is
begin
  \B.k\ : block is
    signal x : bit;
  begin
    \P.q\ : process
    begin
      assert x'path_name = ":v11_label_paths:\B.k\:x"
        report "FAIL: block path_name " & x'path_name severity failure;
      assert x'instance_name = ":v11_label_paths(t):\B.k\:x"
        report "FAIL: block instance_name " & x'instance_name severity failure;
      wait;
    end process;
  end block;
  \G.1\ : for i in 1 to 1 generate
    \U.v\ : entity work.v11_leaf;
  end generate;
  Gm : if true generate
    signal y : bit;
  begin
    process
    begin
      assert y'path_name = ":v11_label_paths:gm:y"
        report "FAIL: generate path_name " & y'path_name severity failure;
      wait;
    end process;
  end generate;
  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
