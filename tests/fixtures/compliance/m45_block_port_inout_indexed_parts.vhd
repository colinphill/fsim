-- fsim: top=m45_block_port_inout_indexed_parts(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.3, 6.5.7.1, 11.2, 14.7.3: ports of a block statement
-- (F-K-V24). An inout port associated element by element (v(0) => io(0),
-- v(1) => io(1)) drives each element's actual from its own driver; an in
-- port associated with open takes its default; an out port drives its
-- actual; an out port with a driver of one element (w(0) <= q) leaves the
-- other element at its default. Confirmed on Vivado xsim 2025.2.1.
entity m45_block_port_inout_indexed_parts is
end entity m45_block_port_inout_indexed_parts;

architecture t of m45_block_port_inout_indexed_parts is
  signal s : bit := '0';
  signal o : bit_vector(1 downto 0);
  signal io : bit_vector(1 downto 0) := "00";
begin
  blk : block
    port (p : in bit := '1'; q : out bit;
          v : inout bit_vector(1 downto 0); w : out bit_vector(1 downto 0));
    port map (p => open, q => s, v(0) => io(0), v(1) => io(1), w => o);
  begin
    q <= '1' after 1 ns;
    v <= "10";
    w(0) <= q;
    process
      variable failures : natural := 0;
    begin
      if p /= '1' then
        report "p = " & bit'image(p) & ", expected '1'" severity error;
        failures := failures + 1;
      end if;
      wait for 2 ns;
      if s /= '1' or io /= "10" or q /= '1' then
        report "s = " & bit'image(s) & " io = " & to_string(io) & " q = "
          & bit'image(q) & ", expected '1' 10 '1'" severity error;
        failures := failures + 1;
      end if;
      wait for 0 ns;
      if o /= "01" then
        report "o = " & to_string(o) & ", expected 01" severity error;
        failures := failures + 1;
      end if;
      if failures = 0 then
        report "PASS";
      else
        report "FAIL" severity error;
      end if;
      wait;
    end process;
  end block;
end architecture t;
