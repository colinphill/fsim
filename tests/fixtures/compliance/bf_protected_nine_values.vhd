-- fsim: top=bf_protected_nine_values(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.6.2, 16.7: a protected type's private variables of
-- std_ulogic-based types keep all nine values: 'U' until written (their
-- initial values), and 'W', 'L', 'H', '-' as written, in a scalar, a
-- vector, an array of vectors and a wide array. fsim stored them as their
-- Logic4 projection ('U' read 'X', 'L' and 'H' read '0' and '1'). (Each
-- member has an explicit 'U' initial value: a std_ulogic-based private
-- variable without one is still refused, KF-1215-4.)
-- Checked on nvc 1.23.1 and Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

package bf_protected_nine_values_pkg is
  type t_rows is array (0 to 1) of std_logic_vector(3 downto 0);
  type t_wide is array (0 to 1) of std_logic_vector(129 downto 0);
  type t_store is protected
    impure function scalar return std_logic;
    impure function vector return std_logic_vector;
    impure function row(constant i : in natural) return std_logic_vector;
    impure function wide(constant i : in natural) return std_logic_vector;
    procedure set_scalar(constant v : in std_logic);
    procedure set_vector(constant x : in std_logic_vector(3 downto 0));
    procedure set_row(constant i : in natural; constant v : in std_logic_vector(3 downto 0));
    procedure set_wide(constant i : in natural; constant v : in std_logic_vector(129 downto 0));
  end protected;
end package;

package body bf_protected_nine_values_pkg is
  type t_store is protected body
    variable s : std_logic := 'U';
    variable v : std_logic_vector(3 downto 0) := (others => 'U');
    variable r : t_rows := (others => (others => 'U'));
    variable w : t_wide := (others => (others => 'U'));
    impure function scalar return std_logic is begin return s; end function;
    impure function vector return std_logic_vector is begin return v; end function;
    impure function row(constant i : in natural) return std_logic_vector is
    begin
      return r(i);
    end function;
    impure function wide(constant i : in natural) return std_logic_vector is
    begin
      return w(i);
    end function;
    procedure set_scalar(constant v : in std_logic) is begin s := v; end procedure;
    procedure set_vector(constant x : in std_logic_vector(3 downto 0)) is
    begin
      v := x;
    end procedure;
    procedure set_row(constant i : in natural; constant v : in std_logic_vector(3 downto 0)) is
    begin
      r(i) := v;
    end procedure;
    procedure set_wide(constant i : in natural; constant v : in std_logic_vector(129 downto 0)) is
    begin
      w(i) := v;
    end procedure;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_protected_nine_values_pkg.all;

entity bf_protected_nine_values is
end entity;

architecture test of bf_protected_nine_values is
  shared variable store : t_store;
begin
  process
    variable wide_value : std_logic_vector(129 downto 0);
  begin
    -- Initial values: 'U' (std_ulogic'LEFT) everywhere.
    assert store.scalar = 'U' report "FAIL scalar initial" severity failure;
    assert store.vector = "UUUU" report "FAIL vector initial" severity failure;
    assert store.row(1) = "UUUU" report "FAIL row initial" severity failure;
    assert store.wide(0)(129 downto 126) = "UUUU" report "FAIL wide initial" severity failure;
    store.set_scalar('H');
    assert store.scalar = 'H' report "FAIL scalar H" severity failure;
    store.set_scalar('L');
    assert store.scalar = 'L' report "FAIL scalar L" severity failure;
    store.set_vector("WLH-");
    assert store.vector = "WLH-" report "FAIL vector" severity failure;
    store.set_row(1, "U-WL");
    assert store.row(1) = "U-WL" and store.row(0) = "UUUU" report "FAIL row" severity failure;
    wide_value := (others => '0');
    wide_value(129 downto 120) := "UX01ZWLH-U";
    wide_value(3 downto 0) := "HLW-";
    store.set_wide(1, wide_value);
    assert store.wide(1) = wide_value report "FAIL wide" severity failure;
    assert store.wide(0)(5 downto 0) = "UUUUUU" report "FAIL wide other row" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
