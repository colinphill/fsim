-- fsim: top=bf_r5_equal_instances_path_names(tb) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Instances with equal generic actuals share their specialization's
-- resolutions (gate BF R5 S1), but 'PATH_NAME and 'INSTANCE_NAME name each
-- instance (IEEE 1076-2008 16.2.5), and so do the subtypes and signals sized
-- by them: u0 and u10 differ in path length, the generate iterations in
-- their index; a signal assignment and a pure function call read s'LENGTH.
-- Values: nvc 1.23.1 prints the same paths and lengths.
entity bf_r5_equal_instances_path_names_leaf is
  generic (W : positive := 8);
  port (path_length, call_length : out natural);
end entity;
architecture rtl of bf_r5_equal_instances_path_names_leaf is
  pure function ident(n : natural) return natural is
  begin
    return n;
  end function;
  constant me : string := bf_r5_equal_instances_path_names_leaf'path_name;
  subtype name_t is string(1 to bf_r5_equal_instances_path_names_leaf'instance_name'length);
  constant inst : name_t := bf_r5_equal_instances_path_names_leaf'instance_name;
  signal s : bit_vector(me'length - 1 downto 0);
begin
  path_length <= s'length;
  call_length <= ident(s'length);
  process begin
    assert inst'length = bf_r5_equal_instances_path_names_leaf'instance_name'length severity failure;
    report "path=" & me & " len=" & integer'image(s'length);
    wait;
  end process;
end architecture;
entity bf_r5_equal_instances_path_names is end entity;
architecture tb of bf_r5_equal_instances_path_names is
  type lengths_t is array (0 to 3) of natural;
  signal lengths, calls : lengths_t;
begin
  u0 : entity work.bf_r5_equal_instances_path_names_leaf generic map (W => 8) port map (lengths(0), calls(0));
  u10 : entity work.bf_r5_equal_instances_path_names_leaf generic map (W => 8) port map (lengths(1), calls(1));
  g : for i in 0 to 1 generate
    ux : entity work.bf_r5_equal_instances_path_names_leaf generic map (W => 8) port map (lengths(2 + i), calls(2 + i));
  end generate;
  process begin
    wait for 1 ns;
    assert lengths(0) = 37
      report "u0 " & integer'image(lengths(0)) severity failure;
    assert lengths(1) = 38
      report "u10 " & integer'image(lengths(1)) severity failure;
    assert lengths(2) = 42
      report "g(0) " & integer'image(lengths(2)) severity failure;
    assert lengths(3) = 42
      report "g(1) " & integer'image(lengths(3)) severity failure;
    assert calls = lengths report "calls " & integer'image(calls(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
