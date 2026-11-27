-- fsim: top=vhdl_local_package_instance_variables(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 4.7, 4.8, 14.4.2.1, 14.6: a package instance declared in
-- a process is elaborated in its place in the declarative part, with the
-- declarations of its generic-mapped package and of the copy of its package
-- body; its (non-shared) variables are variables of the process, each
-- instance holding its own, initialized from its generic actuals, and they
-- keep their values between resumptions. An instance in an architecture
-- holds a protected shared variable and a signal of its own as well.
-- Expected values come from the LRM (Vivado xsim 2025.2.1 does not support a
-- package instantiation in an architecture body or process).
package shared_counter is
  generic (w : integer := 4);
  type counter is protected
    procedure bump;
    impure function get return integer;
  end protected;
  shared variable sv : counter;
  signal sg : integer := w + 1;
  constant gc : integer := w * 2;
end package;

package body shared_counter is
  type counter is protected body
    variable n : integer := w;
    procedure bump is begin n := n + 1; end procedure;
    impure function get return integer is begin return n; end function;
  end protected body;
end package body;

entity vhdl_local_package_instance_variables is end entity;

architecture t of vhdl_local_package_instance_variables is
  package ia is new work.shared_counter generic map (w => 7);
  package ib is new work.shared_counter generic map (w => 20);
begin
  arch_level : process
  begin
    ia.sv.bump;
    ib.sv.bump;
    ib.sv.bump;
    assert ia.sv.get = 8 report "ia.sv" severity failure;
    assert ib.sv.get = 22 report "ib.sv" severity failure;
    assert ia.sg = 8 and ib.sg = 21 report "initial sg" severity failure;
    assert ia.gc = 14 and ib.gc = 40 report "gc" severity failure;
    ia.sg <= 100;
    wait for 1 ns;
    assert ia.sg = 100 and ib.sg = 21 report "sg" severity failure;
    wait;
  end process;

  proc_level : process
    package gp is
      generic (init : integer);
      variable gv : integer := init;
      variable gw : integer := init * 2;
      constant gc : integer := init + 100;
      impure function next_b return integer;
    end package;
    package body gp is
      variable bv : integer := init + 1000;
      impure function next_b return integer is
      begin
        bv := bv + 1;
        return bv;
      end function;
    end package body;
    package ip is new gp generic map (init => 7);
    package iq is new gp generic map (init => 3);
    variable pass : natural := 0;
    variable b : integer;
  begin
    ip.gv := ip.gv + 1;
    iq.gw := iq.gw + ip.gv;
    b := ip.next_b;
    if pass = 0 then
      assert ip.gv = 8 report "ip.gv" severity failure;
      assert iq.gv = 3 report "iq.gv" severity failure;
      assert ip.gw = 14 report "ip.gw" severity failure;
      assert iq.gw = 14 report "iq.gw" severity failure;
      assert b = 1008 and iq.next_b = 1004 report "bv" severity failure;
      assert ip.gc = 107 and iq.gc = 103 report "gc" severity failure;
    else
      assert ip.gv = 9 report "ip.gv again" severity failure;
      assert iq.gw = 23 report "iq.gw again" severity failure;
      assert b = 1009 and iq.next_b = 1005 report "bv again" severity failure;
      report "PASS";
      wait;
    end if;
    pass := pass + 1;
    wait for 1 ns;
  end process;
end architecture;
