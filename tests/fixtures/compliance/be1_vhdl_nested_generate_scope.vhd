-- fsim: top=be1_vhdl_nested_generate_scope(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.5.3, 11.8, 12.1: a generate statement body nested in
-- another sees the declarations of the enclosing body of its own iteration
-- (each iteration elaborates its declarations afresh).
entity be1_vhdl_nested_generate_scope is
end entity be1_vhdl_nested_generate_scope;

architecture a of be1_vhdl_nested_generate_scope is
  type int_array is array (natural range <>) of integer;
  signal results : int_array(0 to 5) := (others => -1);
begin
  outer : for i in 0 to 2 generate
    constant base : integer := i * 100;
    signal s : integer := i * 10;
  begin
    picked : if i mod 2 = 0 generate
      inner : for j in 0 to 1 generate
        constant c : integer := base + j;
      begin
        results(i * 2 + j) <= c + s;
      end generate inner;
    else generate
      inner2 : for j in 0 to 1 generate
      begin
        results(i * 2 + j) <= base + s + j + 1000;
      end generate inner2;
    end generate picked;
  end generate outer;

  process
  begin
    wait for 1 ns;
    if results = (0, 1, 1110, 1111, 220, 221) then
      report "PASS";
    else
      report "FAIL: " & integer'image(results(0)) & " "
        & integer'image(results(1)) & " " & integer'image(results(2)) & " "
        & integer'image(results(3)) & " " & integer'image(results(4)) & " "
        & integer'image(results(5)) severity failure;
    end if;
    wait;
  end process;
end architecture a;
