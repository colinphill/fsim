-- fsim: top=be_r5_vhdl_generate_alternative_path_names(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.5.3, 16.2.5: the block an if or case generate statement
-- elaborates to is labeled with the generate statement's label, whichever
-- alternative (if, elsif, else or a case alternative, labeled or not) is
-- chosen; an alternative label is declared inside that block and is no
-- path element (gate BE R5, F-BE-H6-ALTLABEL). nvc 1.23.1 names the block
-- by the alternative label (:..:w1:q) and Vivado xsim 2025.2.1 leaves the
-- generate level out (:..:q); both differ from 14.5.3.
entity be_r5_vhdl_generate_alternative_path_names is end entity;
architecture a of be_r5_vhdl_generate_alternative_path_names is
  constant c : integer := 3;
  signal done : bit_vector(1 to 5) := (others => '0');
begin
  g1 : if a1 : c = 1 generate
  elsif a2 : c = 3 generate
    signal s1 : bit;
  begin
    process begin
      assert s1'path_name = ":be_r5_vhdl_generate_alternative_path_names:g1:s1"
        report "elsif " & s1'path_name severity error;
      done(1) <= '1'; wait;
    end process;
  end a2;
  else a3 : generate
  end generate g1;
  g2 : if c = 1 generate
  else generate
    signal s2 : bit;
  begin
    process begin
      assert s2'path_name = ":be_r5_vhdl_generate_alternative_path_names:g2:s2"
        report "else " & s2'path_name severity error;
      done(2) <= '1'; wait;
    end process;
  end generate g2;
  g3 : case c generate
    when w1 : 3 =>
      signal s3 : bit;
    begin
      process begin
        assert s3'path_name = ":be_r5_vhdl_generate_alternative_path_names:g3:s3"
          report "case " & s3'path_name severity error;
        assert s3'instance_name
            = ":be_r5_vhdl_generate_alternative_path_names(a):g3:s3"
          report "case instance " & s3'instance_name severity error;
        done(3) <= '1'; wait;
      end process;
    end w1;
    when others =>
  end generate g3;
  g4 : case c generate
    when 3 =>
      signal s4 : bit;
    begin
      process begin
        assert s4'path_name = ":be_r5_vhdl_generate_alternative_path_names:g4:s4"
          report "case unlabeled " & s4'path_name severity error;
        done(4) <= '1'; wait;
      end process;
    when others =>
  end generate g4;
  g5 : if t1 : c = 3 generate
    signal s5 : bit;
  begin
    process begin
      assert s5'path_name = ":be_r5_vhdl_generate_alternative_path_names:g5:s5"
        report "if " & s5'path_name severity error;
      done(5) <= '1'; wait;
    end process;
  end t1;
  end generate g5;
  process begin
    wait for 1 ns;
    if done = "11111" then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;
