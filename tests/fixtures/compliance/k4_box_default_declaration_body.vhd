-- fsim: top=k4_box_default_declaration_body(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.1, 4.10, 6.5.6.2, 6.5.7.2, 12.5: a subprogram
-- declaration and the body that completes it are one subprogram. The
-- architecture declares F and P first and gives their bodies later in the
-- same declarative part, so at each generic association list both the
-- declaration and the body of F (and of P) are directly visible; they denote
-- one subprogram, so every actual below is that subprogram, not an ambiguity
-- (FSIM-VHDL-INST-004 is for distinct subprograms only):
--   u_box    F `is <>` unassociated at an entity instantiation;
--   u_named  F associated with the name F;
--   u_open   F `is <>` associated with open;
--   b        the box default of a block header's F (11.2: the actuals are
--            read in the enclosing declarative region);
--   u_proc   the box default of a formal generic procedure P.
-- K4_BOX_DECL_PKG.G is declared in a package and completed in its body;
-- outside the package body only the declaration is visible (u_pkg).
package k4_box_decl_pkg is
  function g (x : integer) return integer;
end package;

package body k4_box_decl_pkg is
  function g (x : integer) return integer is
  begin
    return x + 40;
  end function;
end package body;

entity k4_box_decl_child is
  generic (function f (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_decl_child is
begin
  o <= f(1);
end architecture;

entity k4_box_decl_g_child is
  generic (function g (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_decl_g_child is
begin
  o <= g(1);
end architecture;

entity k4_box_decl_proc_child is
  generic (procedure p (x : in integer; variable y : out integer) is <>);
  port (o : out integer);
end entity;

architecture rtl of k4_box_decl_proc_child is
begin
  run : process
    variable v : integer;
  begin
    p(5, v);
    o <= v;
    wait;
  end process;
end architecture;

use work.k4_box_decl_pkg.all;
entity k4_box_default_declaration_body is
end entity;

architecture a of k4_box_default_declaration_body is
  function f (x : integer) return integer;
  procedure p (x : in integer; variable y : out integer);
  function f (x : integer) return integer is
  begin
    return x + 10;
  end function;
  procedure p (x : in integer; variable y : out integer) is
  begin
    y := x * 3;
  end procedure;
  signal s_box, s_named, s_open, s_block, s_proc, s_pkg : integer := 0;
begin
  u_box : entity work.k4_box_decl_child port map (o => s_box);
  u_named : entity work.k4_box_decl_child generic map (f => f) port map (o => s_named);
  u_open : entity work.k4_box_decl_child generic map (f => open) port map (o => s_open);
  u_proc : entity work.k4_box_decl_proc_child port map (o => s_proc);
  u_pkg : entity work.k4_box_decl_g_child port map (o => s_pkg);

  b : block is
    generic (function f (x : integer) return integer is <>);
  begin
    s_block <= f(2);
  end block;

  -- Each check stops the run with severity failure when it fails.
  check : process
  begin
    wait for 1 ns;
    assert s_box = 11 report "box default: " & integer'image(s_box) severity failure;
    assert s_named = 11 report "named actual: " & integer'image(s_named) severity failure;
    assert s_open = 11 report "open box default: " & integer'image(s_open) severity failure;
    assert s_block = 12 report "block box default: " & integer'image(s_block)
      severity failure;
    assert s_proc = 15 report "procedure box default: " & integer'image(s_proc)
      severity failure;
    assert s_pkg = 41 report "package box default: " & integer'image(s_pkg) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
