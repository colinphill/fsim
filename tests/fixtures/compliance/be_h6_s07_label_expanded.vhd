-- fsim: top=s07_label_expanded(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3, 15.4.3: an expanded name through an extended block,
-- process or generate label, and through the enclosing entity, selects the
-- declaration in that construct. Gate BE H6 LRM-risk probe s07 (found E6).
-- Vivado xsim 2025.2.1 passes the label forms.
entity s07_label_expanded is end entity;
architecture t of s07_label_expanded is
  signal \u\ : integer := 1;
begin
  \B.k\ : block is
    signal x : integer := 5;
  begin
    \P.q\ : process
      variable v : integer := 3;
    begin
      wait for 1 ns;
      if \B.k\.x = 5 and \P.q\.v = 3 and s07_label_expanded.\u\ = 1 then report "PASS"; else report "FAIL: expanded names" severity failure; end if;
      wait;
    end process;
  end block;
  \G.1\ : if true generate
    constant c : integer := 2;
  begin
    process begin
      if \G.1\.c = 2 then null; else report "FAIL: generate expanded name" severity failure; end if; wait;
    end process;
  end generate;
end architecture;
