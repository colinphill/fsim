-- fsim: top=bf_uvvm_element_targets(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Variable assignment targets that select a part of an object, as UVVM's
-- generic_queue_pkg and ti_vvc_framework_support_pkg write them:
-- * `r.f := (others => x)`: the target `r.f` is a selected name (8.3) whose
--   subtype is the element's; it is the aggregate's context (9.3.3.1,
--   10.6.2.1), so OTHERS stands for the element's index range, not for
--   elements of the record r.
-- * `a(i)(1 to n) := s`: a slice (8.5) of an indexed element of an array of
--   STRING; its bounds are checked when the assignment executes.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_element_targets_p is
  type t_cmd is record
    op  : integer;
    msg : string(1 to 8);
    raw : bit_vector(1 to 4);
  end record;
  type t_outer is record
    tag : character;
    cmd : t_cmd;
  end record;
  type t_names is array (integer range 0 to 3) of string(1 to 8);
  type t_store is protected
    procedure set(constant idx : integer; constant name : string);
    impure function get(constant idx : integer) return string;
  end protected;
end package;

package body bf_uvvm_element_targets_p is
  type t_store is protected body
    variable names : t_names := (others => (others => NUL));
    procedure set(constant idx : integer; constant name : string) is
      constant N : string(1 to name'length) := name;
    begin
      names(idx) := (others => NUL);
      names(idx)(1 to N'length) := N;
    end procedure;
    impure function get(constant idx : integer) return string is
    begin
      return names(idx);
    end function;
  end protected body;
end package body;

use work.bf_uvvm_element_targets_p.all;
entity bf_uvvm_element_targets is
end entity;

architecture t of bf_uvvm_element_targets is
  shared variable store : t_store;
begin
  process
    variable cmd   : t_cmd;
    variable outer : t_outer;
    variable names : t_names := (others => (others => 'z'));
    constant ab    : string := "ab";
  begin
    cmd.msg := (others => 'x');
    cmd.raw := (others => '1');
    cmd.msg(1 to ab'length) := ab;
    assert cmd.msg = "abxxxxxx" and cmd.raw = "1111"
      report "FAIL: record element aggregate" severity failure;
    outer.cmd.msg := (others => NUL);
    outer.cmd.raw := (2 => '1', others => '0');
    assert outer.cmd.msg(8) = NUL and outer.cmd.raw = "0100"
      report "FAIL: nested record element aggregate" severity failure;
    names(2) := (others => NUL);
    names(2)(1 to ab'length) := ab;
    assert names(2)(1 to 2) = "ab" and names(2)(3) = NUL and names(1)(1) = 'z'
      report "FAIL: slice of a STRING element" severity failure;
    store.set(1, "abc");
    assert store.get(1)(1 to 3) = "abc" and store.get(1)(4) = NUL
      report "FAIL: protected body slice of a STRING element" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
