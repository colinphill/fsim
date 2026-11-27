-- fsim: top=vhdl_out_port_partial_actual_driving_value_20261126(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.7.1, 14.7.3.2, 14.7.5.2: an out port associated with a
-- slice, an element or a record element of an unresolved signal is the one
-- source of that subelement. Its driving value is the port's: at
-- initialization the port's default value (the initial value of its
-- driver, 14.7.2), not the actual's own initial value, and afterwards the
-- port's new value in the same simulation cycle as the port changes. The
-- subelements without a source keep the signal's initial value.
-- Verified on Vivado xsim 2025.2.1 (same values).
entity vopapdv_cell is
  port (o : out bit_vector(1 downto 0) := "10");
end entity;

architecture a of vopapdv_cell is
begin
end architecture;

entity vopapdv_bit is
  port (o : out bit := '1');
end entity;

architecture a of vopapdv_bit is
begin
end architecture;

entity vopapdv_driver is
  port (o : out bit_vector(1 downto 0) := "10");
end entity;

architecture a of vopapdv_driver is
begin
  process
  begin
    wait for 5 ns;
    o <= "01";
    wait on o;
    -- The actual's subelement takes the port's value in the same cycle.
    assert <<signal .vhdl_out_port_partial_actual_driving_value_20261126.s8 : bit_vector(3 downto 0)>> = "0100"
      report "FAIL: s8 does not follow its out port in the same cycle"
      severity failure;
    wait;
  end process;
end architecture;

entity vhdl_out_port_partial_actual_driving_value_20261126 is
end entity;

architecture sim of vhdl_out_port_partial_actual_driving_value_20261126 is
  type rec is record
    a : bit;
    b : bit_vector(1 downto 0);
  end record;
  signal s4 : bit_vector(3 downto 0) := "0000";
  signal s5 : bit_vector(3 downto 0) := "0000";
  signal s7 : rec := ('0', "00");
  signal s8 : bit_vector(3 downto 0) := "0000";
begin
  u4 : entity work.vopapdv_cell port map (o => s4(2 downto 1));
  u5 : entity work.vopapdv_bit port map (o => s5(2));
  u7 : entity work.vopapdv_cell port map (o => s7.b);
  u8 : entity work.vopapdv_driver port map (o => s8(3 downto 2));

  check : process
  begin
    assert s4 = "0100" and s5 = "0100" and s7.b = "10" and s7.a = '0'
      and s8 = "1000"
      report "FAIL: at initialization s4=" & to_string(s4) & " s5="
        & to_string(s5) & " s7.b=" & to_string(s7.b) & " s8="
        & to_string(s8)
      severity failure;
    wait on s8;
    assert now = 5 ns and s8 = "0100"
      report "FAIL: s8 changed at " & time'image(now) & " to "
        & to_string(s8)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
