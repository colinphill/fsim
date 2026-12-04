-- fsim: top=be_r5_vhdl_configuration_alternative_labels_cfg std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 3.4.2, 11.8: the generate specification of a block
-- configuration of an if or case generate statement is an alternative
-- label; the block configuration applies only to the block of that
-- alternative, and only if the alternative is chosen (a configuration of an
-- alternative that is not chosen is no error). One statement may have a
-- block configuration for each of its alternatives. The alternative label
-- follows `when` in a case generate alternative. Neither checker follows
-- 3.4.2 here: Vivado xsim 2025.2.1 accepts `for g (label)` but applies none
-- of these block configurations (FAIL 1 4 5 8 9); nvc 1.23.1 rejects it, and
-- with its own form `for label` (no VHDL syntax for an alternative) prints
-- PASS once the configurations of alternatives not chosen are removed (it
-- reports those labels as not visible).
entity be_r5_cfgalt_leaf is
  generic (v : integer := 0);
  port (o : out integer);
end entity;

architecture fast of be_r5_cfgalt_leaf is
begin
  o <= v + 100;
end architecture;

architecture other of be_r5_cfgalt_leaf is
begin
  o <= v + 200;
end architecture;

-- Analyzed last: the default binding (7.3.3) is also SLOW.
architecture slow of be_r5_cfgalt_leaf is
begin
  o <= v;
end architecture;

entity be_r5_vhdl_configuration_alternative_labels is
end entity;

architecture rtl of be_r5_vhdl_configuration_alternative_labels is
  component be_r5_cfgalt_leaf is
    generic (v : integer := 0);
    port (o : out integer);
  end component;
  signal case_o, if_o, else_o, nested_o, plain_o : integer;
begin
  case_gen : case 1 generate
    when selected_case : 1 =>
      c : be_r5_cfgalt_leaf generic map (v => 1) port map (o => case_o);
    when unused_case : others =>
      c : be_r5_cfgalt_leaf generic map (v => 2) port map (o => case_o);
  end generate;

  if_gen : if a1 : false generate
    c : be_r5_cfgalt_leaf generic map (v => 3) port map (o => if_o);
  elsif a2 : true generate
    c : be_r5_cfgalt_leaf generic map (v => 4) port map (o => if_o);
    inner : if true generate
      c : be_r5_cfgalt_leaf generic map (v => 5) port map (o => nested_o);
    end generate;
  else a3 : generate
    c : be_r5_cfgalt_leaf generic map (v => 6) port map (o => if_o);
  end generate;

  else_gen : if e1 : false generate
    c : be_r5_cfgalt_leaf generic map (v => 7) port map (o => else_o);
  else e2 : generate
    c : be_r5_cfgalt_leaf generic map (v => 8) port map (o => else_o);
  end generate;

  plain : be_r5_cfgalt_leaf generic map (v => 9) port map (o => plain_o);

  process
  begin
    wait for 1 ns;
    if case_o = 101 and if_o = 104 and nested_o = 205 and else_o = 208
        and plain_o = 9 then
      report "PASS";
    else
      report "FAIL " & integer'image(case_o) & " " & integer'image(if_o)
        & " " & integer'image(nested_o) & " " & integer'image(else_o)
        & " " & integer'image(plain_o) severity failure;
    end if;
    wait;
  end process;
end architecture;

configuration be_r5_vhdl_configuration_alternative_labels_cfg
    of be_r5_vhdl_configuration_alternative_labels is
  for rtl
    for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(slow); end for;
    for case_gen (selected_case)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(fast); end for;
    end for;
    for case_gen (unused_case)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
    for if_gen (a1)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
    for if_gen (a2)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(fast); end for;
      for inner
        for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
      end for;
    end for;
    for if_gen (a3)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
    for else_gen (e2)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
  end for;
end configuration;
