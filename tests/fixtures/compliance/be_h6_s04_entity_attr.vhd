-- fsim: top=s04_entity_attr(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.5, 15.4.3, 12.3: inside its architecture an extended
-- entity name denotes the entity; its 'SIMPLE_NAME is the name as written
-- and its 'PATH_NAME ends with the instance. Gate BE H6 LRM-risk probes
-- s04/s04c (found E5, E9).
entity \Ent.P\ is
end entity;

architecture a of \Ent.P\ is
begin
  process
  begin
    assert \Ent.P\'simple_name = "\Ent.P\"
      report "FAIL: simple_name " & \Ent.P\'simple_name severity failure;
    assert \Ent.P\'path_name = ":s04_entity_attr:u:"
      report "FAIL: path_name " & \Ent.P\'path_name severity failure;
    wait;
  end process;
end architecture;

entity \EntQ\ is
end entity;

architecture a of \EntQ\ is
begin
  process
  begin
    assert \EntQ\'simple_name = "\EntQ\"
      report "FAIL: simple_name " & \EntQ\'simple_name severity failure;
    assert \EntQ\'path_name = ":s04_entity_attr:u2:"
      report "FAIL: path_name " & \EntQ\'path_name severity failure;
    wait;
  end process;
end architecture;

entity s04_entity_attr is
end entity;

architecture t of s04_entity_attr is
begin
  U : entity work.\Ent.P\;
  U2 : entity work.\EntQ\;
  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
