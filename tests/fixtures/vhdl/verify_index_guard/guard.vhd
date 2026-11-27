-- SPDX-License-Identifier: Apache-2.0
-- A package, a component instance, a block with a loop and a protected type,
-- for the owner guards of verify mode (FSIM_VERIFY_LOOKUP_CORRUPT,
-- fsim.verify-index-guard-*): the VHDL HIR builders' unit, declaration, scope
-- and instance indexes all have entries here.
package guard_pkg is
  type word_t is range 0 to 255;
  function twice(x : word_t) return word_t;
end package;

package body guard_pkg is
  function twice(x : word_t) return word_t is
  begin
    return x + x;
  end function;
end package body;

entity child is
  port (a : in bit; y : out bit);
end entity;

architecture rtl of child is
begin
  y <= not a;
end architecture;

use work.guard_pkg.all;

entity top is
end entity;

architecture sim of top is
  type counter_t is protected
    procedure bump;
    impure function get return integer;
  end protected;
  type counter_t is protected body
    variable n : integer := 0;
    procedure bump is
    begin
      n := n + 1;
    end procedure;
    impure function get return integer is
    begin
      return n;
    end function;
  end protected body;
  shared variable counter : counter_t;
  signal a, y : bit;
  component child
    port (a : in bit; y : out bit);
  end component;
begin
  u : child port map (a => a, y => y);
  blk : block
    signal s : word_t := 3;
  begin
    p : process
      variable w : word_t;
    begin
      for i in 0 to 2 loop
        counter.bump;
        w := twice(s);
      end loop;
      a <= '1';
      wait for 1 ns;
      assert counter.get = 3;
      report "done";
      wait;
    end process;
  end block;
end architecture;
