-- fsim: top=v09_names_extended(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.5, 15.4.3: 'SIMPLE_NAME, 'PATH_NAME and
-- 'INSTANCE_NAME keep an extended identifier as written, its inner reverse
-- solidus doubled; a basic identifier is lower case; an instance of an
-- extended entity and architecture names both in 'INSTANCE_NAME. Gate BE
-- H6 LRM-risk probe v09 (found E1-E3). Vivado xsim 2025.2.1 deviates (it
-- leaves out case folding); the LRM values are asserted.
entity \Ext.E\ is
  generic (k : integer);
end entity;

architecture \A.x\ of \Ext.E\ is
  signal \a\\b\ : bit;
  signal MixedCase : bit;
  function label_of(n : integer) return string is
  begin
    case n is
      when 1 => return "\U.1\";
      when 2 => return "u2";
      when others => return "u3";
    end case;
  end function;
  constant l : string := label_of(k);
begin
  process
  begin
    assert \a\\b\'simple_name = "\a\\b\"
      report "FAIL: simple_name " & \a\\b\'simple_name severity failure;
    assert \a\\b\'path_name = ":v09_names_extended:" & l & ":\a\\b\"
      report "FAIL: path_name " & \a\\b\'path_name severity failure;
    assert \a\\b\'instance_name
        = ":v09_names_extended(t):" & l & "@\Ext.E\(\A.x\):\a\\b\"
      report "FAIL: instance_name " & \a\\b\'instance_name severity failure;
    assert MixedCase'simple_name = "mixedcase"
      report "FAIL: basic simple_name" severity failure;
    assert MixedCase'path_name = ":v09_names_extended:" & l & ":mixedcase"
      report "FAIL: basic path_name " & MixedCase'path_name severity failure;
    wait;
  end process;
end architecture;

entity v09_names_extended is
end entity;

architecture t of v09_names_extended is
begin
  \U.1\ : entity work.\Ext.E\ generic map (k => 1);
  U2 : entity work.\Ext.E\ generic map (k => 2);
  U3 : entity work.\Ext.E\(\A.x\) generic map (k => 3);
  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
