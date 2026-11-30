-- fsim: top=vhdl_sequential_block_local_package_20261128(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.15, 11.3: the declarative part of a sequential block
-- statement is that of a process, so it may declare a package and its body
-- (4.7, 4.8). Its declarations are visible by selection in the block's
-- statements (12.3, 8.3): lp.base is 4 and lp.twice(lp.base) is 8, and a
-- use clause of the package in the block (12.4) makes twice directly
-- visible: twice(1) is 2. Vivado xsim 2025.2.1 does not simulate a VHDL-2019
-- sequential block statement (XSIM 43-5639); the values are those the LRM
-- rules above give.
entity vhdl_sequential_block_local_package_20261128 is
end entity;

architecture sim of vhdl_sequential_block_local_package_20261128 is
begin
  process
    variable r : integer := 0;
  begin
    blk : block is
      package lp is
        constant base : integer := 4;
        function twice(v : integer) return integer;
      end package;
      package body lp is
        function twice(v : integer) return integer is
        begin
          return v * 2;
        end function;
      end package body;
      use lp.all;
    begin
      r := lp.twice(lp.base) + twice(1);
    end block;
    assert r = 10 report "FAIL: r" severity failure;
    report "r=" & integer'image(r);
    report "PASS";
    wait;
  end process;
end architecture;
