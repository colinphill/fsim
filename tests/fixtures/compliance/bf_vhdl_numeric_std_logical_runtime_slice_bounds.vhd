-- fsim: top=bf_vhdl_numeric_std_logical_runtime_slice_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- NUMERIC_STD's logical operators of UNSIGNED and SIGNED return a value whose
-- range is L'LENGTH-1 downto 0 (16.8.5), also of slices whose bounds only run
-- time gives; STD_LOGIC_1164's return 1 to L'LENGTH (16.7).
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_vhdl_numeric_std_logical_runtime_slice_bounds is end;
architecture sim of bf_vhdl_numeric_std_logical_runtime_slice_bounds is
  function lu(s : unsigned) return integer is begin return s'left * 10 + s'right; end;
  function lg(s : signed) return integer is begin return s'left * 10 + s'right; end;
  function ll(s : std_ulogic_vector) return integer is begin return s'left * 10 + s'right; end;
begin
  process
    variable u8 : unsigned(7 downto 0) := x"B4"; variable g8 : signed(7 downto 0) := x"B4";
    variable l8 : std_ulogic_vector(7 downto 0) := x"B4";
    variable k : integer := 1; variable m : integer := 3; variable p : integer := 5; variable q : integer := 7;
    variable r : unsigned(2 downto 0);
  begin
    assert lu(u8(q downto p) and u8(m downto k)) = 20 report "unsigned and" severity failure;
    assert lu(not u8(q downto p)) = 20 report "unsigned not" severity failure;
    assert lg(g8(q downto p) or g8(m downto k)) = 20 report "signed or" severity failure;
    assert lg(not g8(q downto p)) = 20 report "signed not" severity failure;
    assert ll(l8(q downto p) xor l8(m downto k)) = 13 report "1164 xor" severity failure;
    r := u8(q downto p) xor u8(m downto k);
    assert r = "111" report "unsigned xor value" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
